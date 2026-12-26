// The phaser's notch count: where each count puts its notches and peaks, a
// change of count on a sounding osc, and how the value is carried.
//
// Build/run with `make ctest`.

#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "amy.h"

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

static void send(const char *message) {
    amy_add_message((char *)message);
    amy_simple_fill_buffer();
}

static float render_rms(int blocks) {
    double sum = 0;
    for (int b = 0; b < blocks; ++b) {
        int16_t *buf = amy_simple_fill_buffer();
        for (int i = 0; i < AMY_BLOCK_SIZE * AMY_NCHANS; ++i) sum += (double)buf[i] * buf[i];
    }
    return (float)sqrt(sum / (blocks * AMY_BLOCK_SIZE * AMY_NCHANS));
}

static float render_peak(int blocks) {
    int peak = 0;
    for (int b = 0; b < blocks; ++b) {
        int16_t *buf = amy_simple_fill_buffer();
        for (int i = 0; i < AMY_BLOCK_SIZE * AMY_NCHANS; ++i) peak = MAX(peak, abs(buf[i]));
    }
    return (float)peak;
}

#define CUTOFF 1000.0f

// Level of a sine through the phaser, relative to the sine alone.
static float gain_at(float freq, int notches) {
    float level[2];
    for (int on = 0; on < 2; ++on) {
        char msg[80];
        restart();
        snprintf(msg, sizeof msg, "v0w0f%.3fG%dGN%dF%.1fR0.51l0.5", (double)freq, on ? FILTER_PHASER : FILTER_NONE, notches, (double)CUTOFF);
        send(msg);
        render_rms(40);
        level[on] = render_rms(80);
    }
    return level[1] / level[0];
}

// Each stage turns the phase by 2 atan(r), r = tan(pi f / fs) / tan(pi cutoff / fs),
// so 2n stages reach step * 90 degrees at r = tan(step * 90 / 4n).
static float freq_of_step(int step, int notches) {
    float r = tanf((float)M_PI * step / (4 * notches));
    return AMY_SAMPLE_RATE / (float)M_PI * atanf(r * tanf((float)M_PI * CUTOFF / AMY_SAMPLE_RATE));
}

static void test_positions(void) {
    printf("n notches, with n - 1 peaks between them\n");
    for (int n = 1; n <= PHASER_MAX_NOTCHES; ++n) {
        float notch = 0, peak = 10;
        for (int k = 0; k < n; ++k) notch = MAX(notch, gain_at(freq_of_step(2 * k + 1, n), n));
        for (int k = 1; k < n; ++k) peak = MIN(peak, gain_at(freq_of_step(2 * k, n), n));
        if (n == 1) peak = gain_at(30.0f, n);
        CHECK(notch < 0.02f && peak > 0.98f, "%d: at most %.4f in a notch, at least %.4f on a peak", n, (double)notch, (double)peak);
    }
}

static bool filter_is_at_rest(void) {
    for (int i = 0; i < FILTER_DELAY_WORDS; ++i) if (synth[0]->filter_delay[i] != 0) return false;
    return true;
}

static void test_change(void) {
    printf("a change of count on a sounding osc\n");
    float worst = 0;
    for (int from = 1; from <= PHASER_MAX_NOTCHES; ++from) for (int to = 1; to <= PHASER_MAX_NOTCHES; ++to) {
        char msg[80];
        restart();
        snprintf(msg, sizeof msg, "v0w2f60G6GN%dF200R8l0.05", from);
        send(msg);
        render_rms(60);
        float before = render_peak(20);
        snprintf(msg, sizeof msg, "v0GN%d", to);
        amy_add_message(msg);
        float change = render_peak(12);
        render_rms(60);
        worst = MAX(worst, change / MAX(before, render_peak(20)));
    }
    CHECK(worst < 1.5f, "peaks at no more than %.2f times the louder of the two counts", (double)worst);

    restart();
    send("v0w2f60G6GN4F200R8l0.5A0,1,20,0");
    render_rms(4);
    send("v0GN1");
    send("v0l0");
    render_rms(400);
    CHECK(filter_is_at_rest(), "no state is left behind in the words the lower count does not run");
}

static void test_parameter(void) {
    printf("GN\n");
    restart();
    send("v0w2G6");
    CHECK(synth[0]->phaser_notches == 3, "3 by default");
    send("v0GN4R2");
    CHECK(synth[0]->phaser_notches == 4 && synth[0]->filter_type == FILTER_PHASER && synth[0]->resonance == 2.0f,
          "set, with the filter type kept and the rest of the message read");
    send("v0l1");
    render_rms(4);
    SAMPLE before[FILTER_DELAY_WORDS];
    memcpy(before, synth[0]->filter_delay, sizeof before);
    amy_event e = amy_default_event();
    e.osc = 0;
    e.phaser_notches = 4;
    amy_add_event(&e);
    amy_execute_deltas();
    CHECK(memcmp(before, synth[0]->filter_delay, sizeof before) == 0, "the same count again leaves the filter running");
    e.phaser_notches = 2;
    amy_add_event(&e);
    amy_execute_deltas();
    CHECK(memcmp(before, synth[0]->filter_delay, 5 * sizeof(SAMPLE)) == 0 && synth[0]->filter_delay[5] == 0, "a lower count clears the stages it drops, and those only");
    send("v0GN9");
    int high = synth[0]->phaser_notches;
    send("v0GN0");
    CHECK(high == PHASER_MAX_NOTCHES && synth[0]->phaser_notches == 1, "limited to 1..%d", PHASER_MAX_NOTCHES);

    char s[MAX_MESSAGE_LEN];
    e = amy_default_event();
    e.osc = 0;
    e.phaser_notches = 4;
    sprint_event(&e, s, sizeof s, true);
    CHECK(strstr(s, "GN4") != NULL, "printed as %s", s);
}

int main(void) {
    amy_config_t c = amy_default_config();
    amy_start(c);
    test_positions();
    test_change();
    test_parameter();
    amy_stop();
    if (failures) { printf("%d FAILURES\n", failures); return 1; }
    printf("all ok\n");
    return 0;
}
