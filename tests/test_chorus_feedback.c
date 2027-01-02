// The chorus's feedback: how loud the loop can get, what the sign does, where
// a static comb is tuned, and how the fifth value of the k list is carried.
//
// Build/run with `make ctest`.

#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "amy.h"
#include "delay.h"

static int failures = 0;

#define CHECK(cond, fmt, ...) do {                                        \
    if (cond) { printf("  ok   " fmt "\n", ##__VA_ARGS__); }              \
    else { printf("  FAIL " fmt "\n", ##__VA_ARGS__); failures++; }       \
} while (0)

void delay_ms(uint32_t ms) { (void)ms; }

static void restart(void) {
    amy_stop();
    amy_config_t c = amy_default_config();
    c.features.startup_bleep = 0;
    amy_start(c);
}

static float impulse(uint32_t n) { return n == 0; }
static float constant(uint32_t n) { (void)n; return 1.0f; }
static float square_200(uint32_t n) { return (n / 100) & 1 ? -1.0f : 1.0f; }

#define N 4096
static float out[N];

// Run the effect on a line of its own, the tap moved by a triangle of the
// given depth and period in samples.  Returns the largest output.
static float run(float (*input)(uint32_t), float gain, int max_delay, float depth, uint32_t period, float feedback, uint32_t samples) {
    delay_line_t *line = new_delay_line(DELAY_LINE_LEN, max_delay / 2, 0);
    SAMPLE block[AMY_BLOCK_SIZE], mod[AMY_BLOCK_SIZE];
    float peak = 0;
    for (uint32_t n = 0; n < samples; n += AMY_BLOCK_SIZE) {
        for (uint32_t i = 0; i < AMY_BLOCK_SIZE; ++i) {
            float t = (float)((n + i) % period) / period;
            block[i] = F2S(gain * input(n + i));
            mod[i] = F2S(depth * (period == 1 ? 1.0f : 4 * fabsf(t - 0.5f) - 1));
        }
        apply_variable_delay(block, line, mod, F2S(1.0f), F2S(1.0f), F2S(feedback));
        for (uint32_t i = 0; i < AMY_BLOCK_SIZE; ++i) {
            peak = MAX(peak, fabsf(S2F(block[i])));
            if (n + i < N) out[n + i] = S2F(block[i]);
        }
    }
    free_delay_line(line);
    return peak;
}

static void test_headroom(void) {
    float fb = CHORUS_MAX_FEEDBACK, bound = 1 + 1 / (1 - fb);
    printf("full-scale input on the peaks stays within 1 + 1 / (1 - feedback) = %.0f\n", (double)bound);
    float held = run(constant, 1.0f, 200, 0, 1, fb, 65536);
    CHECK(held > 0.98f * bound && held < 1.001f * bound, "positive, held: %.2f", (double)held);
    held = run(square_200, 1.0f, 200, 0, 1, -fb, 65536);
    CHECK(held > 0.98f * bound && held < 1.001f * bound, "negative, held: %.2f", (double)held);
    static const uint32_t periods[] = { 300, 2400, 48000 };
    for (int i = 0; i < 3; ++i) {
        float pos = run(constant, 1.0f, 512, 1.0f, periods[i], fb, 262144);
        float neg = run(square_200, 1.0f, 512, 1.0f, periods[i], -fb, 262144);
        CHECK(pos < 1.001f * bound && neg < 1.001f * bound, "swept over %d samples: %.2f, %.2f",
              (int)periods[i], (double)pos, (double)neg);
    }
    float loud = run(constant, 20.0f, 200, 0, 1, fb, 65536);
    CHECK(loud > 19.6f * bound && loud < 20.02f * bound, "20 times full scale does not wrap: %.0f", (double)loud);
}

static void test_response(void) {
    printf("a static tap is a comb at max_delay / 2 samples\n");
    run(impulse, 1.0f, 218, 0, 1, 0, N);
    CHECK(fabsf(out[109] - 1) < 0.001f && fabsf(out[218]) < 0.001f, "one echo without feedback");
    run(impulse, 1.0f, 218, 0, 1, 0.8f, N);
    float worst = 0, between = 0;
    for (int k = 1; k <= 10; ++k) worst = MAX(worst, fabsf(out[109 * k] - powf(0.8f, k - 1)));
    for (int i = 1; i < 109; ++i) between = MAX(between, fabsf(out[i]));
    CHECK(worst < 0.001f && between < 0.001f, "echoes 109 samples apart, each 0.8 of the last (off by %.5f)", (double)worst);
    static float positive[N];
    memcpy(positive, out, sizeof out);
    run(impulse, 1.0f, 218, 0, 1, -0.8f, N);
    worst = 0;
    for (int k = 1; k <= 10; ++k)
        worst = MAX(worst, fabsf(out[109 * k] - ((k & 1) ? -1 : 1) * positive[109 * k]));
    CHECK(worst < 0.001f, "negative feedback flips every other echo, the first included (off by %.5f)", (double)worst);

    printf("the shortest delay is one sample, not a whole line\n");
    run(impulse, 1.0f, 400, -1.0f, 1, 0.5f, N);
    float late = 0;
    for (int i = 100; i < N; ++i) late = MAX(late, fabsf(out[i]));
    CHECK(fabsf(out[1] - 1) < 0.001f && late < 0.001f, "first echo %.3f, %.4f after 100 samples", (double)out[1], (double)late);
}

static float feedback_of(int bus) { return S2F(amy_global.bus[bus]->chorus.feedback); }

static void send(const char *message) {
    amy_add_message((char *)message);
    amy_simple_fill_buffer();
}

static void test_parameter(void) {
    printf("the fifth value of the k list\n");
    restart();
    CHECK(feedback_of(0) == 0, "off by default");
    send("k1,300,0.3,0.4,0.7");
    CHECK(fabsf(feedback_of(0) - 0.7f) < 1e-5f && amy_global.bus[0]->chorus.max_delay == 300, "set");
    send("k1,,0.5,0.5");
    CHECK(fabsf(feedback_of(0) - 0.7f) < 1e-5f, "kept by a list without it");
    send("y1k1,,,,-0.4");
    CHECK(fabsf(feedback_of(1) + 0.4f) < 1e-5f && fabsf(feedback_of(0) - 0.7f) < 1e-5f, "per bus");

    char saved[4][MAX_MESSAGE_LEN] = {{0}};
    int lines = 0;
    void *state = NULL;
    do { state = yield_bus_commands(saved[lines], MAX_MESSAGE_LEN, state); if (saved[lines][0]) ++lines; } while (state != NULL && lines < 4);
    send("k,,,,0");
    CHECK(feedback_of(0) == 0, "and turned off");
    send("y1k,,,,0.9");
    for (int i = 0; i < lines; ++i) send(saved[i]);
    CHECK(fabsf(feedback_of(0) - 0.7f) < 1e-5f && fabsf(feedback_of(1) + 0.4f) < 1e-5f,
          "a dump of the buses restores it (%.2f, %.2f)", (double)feedback_of(0), (double)feedback_of(1));

    restart();
    send("K1030uv0w0Zy2k0.5,,,,0.6Z");
    send("i1iv4K1030Z");
    CHECK(fabsf(feedback_of(2) - 0.6f) < 1e-5f && feedback_of(0) == 0, "a stored patch sets it on the bus it names");

    // Juno patch 0 has the chorus on; Juno patch 2, the piano and the AMYboard default have it off.
    static const int built_in[] = {0, 2, 256, 257};
    for (int i = 0; i < 4; ++i) {
        char load[32];
        snprintf(load, sizeof(load), "i1iv1K%dZ", built_in[i]);
        restart();
        send("k1,,,,0.8");
        send(load);
        CHECK(feedback_of(0) == 0 && (amy_global.bus[0]->chorus.level != 0) == (built_in[i] == 0),
              "built-in patch %d turns it off (%.2f)", built_in[i], (double)feedback_of(0));
    }

    send("k,,,,3");
    float high = feedback_of(0);
    send("k,,,,-3");
    CHECK(fabsf(high - 0.9f) < 1e-5f && fabsf(feedback_of(0) + 0.9f) < 1e-5f, "limited to +-0.9");
}

// Loudest sample after the chorus comes back on, with nothing playing.
static void test_restart(void) {
    printf("the lines start empty when the chorus comes back on\n");
    restart();
    send("k1,300,0.3,0.4,0.9");
    send("v0w2f110l1");
    for (int b = 0; b < 40; ++b) amy_simple_fill_buffer();
    send("k0");
    send("v0l0");
    for (int b = 0; b < 200; ++b) amy_simple_fill_buffer();
    send("k1");
    int peak = 0;
    for (int b = 0; b < 8; ++b) {
        int16_t *buf = amy_simple_fill_buffer();
        for (int i = 0; i < AMY_BLOCK_SIZE * AMY_NCHANS; ++i) peak = MAX(peak, abs(buf[i]));
    }
    CHECK(peak <= 1, "peak %d", peak);
}

static void test_silence(void) {
    printf("the loop dies away after the input stops\n");
    delay_line_t *line = new_delay_line(DELAY_LINE_LEN, 57, 0);
    SAMPLE block[AMY_BLOCK_SIZE], mod[AMY_BLOCK_SIZE];
    for (int n = 0; n < 192000; n += AMY_BLOCK_SIZE) {
        for (int i = 0; i < AMY_BLOCK_SIZE; ++i) {
            block[i] = (n < 48000) ? F2S(0.1f * square_200(n + i)) : 0;
            mod[i] = F2S(0.8f * (4 * fabsf((float)((n + i) % 96000) / 96000 - 0.5f) - 1));
        }
        apply_variable_delay(block, line, mod, F2S(1.0f), F2S(1.0f), F2S(CHORUS_MAX_FEEDBACK));
    }
    float left = 0;
    for (int i = 0; i < AMY_BLOCK_SIZE; ++i) left = MAX(left, fabsf(S2F(block[i])));
    CHECK(left < 1e-5f, "%.1e left after three seconds", (double)left);
    free_delay_line(line);
}

int main(void) {
    amy_config_t c = amy_default_config();
    amy_start(c);
    test_headroom();
    test_response();
    test_silence();
    test_parameter();
    test_restart();
    amy_stop();
    if (failures) { printf("%d FAILURES\n", failures); return 1; }
    printf("all ok\n");
    return 0;
}
