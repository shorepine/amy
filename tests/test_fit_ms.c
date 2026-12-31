// Tests fit_ms (wire 'pM'): PCM fit to a duration in milliseconds, for a
// host that keeps its own tempo.  fit ('pF', in ticks at AMY's tempo) is
// unchanged beside it.
//
// Build/run with `make ctest`.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "amy.h"

// The platform hook the test binary has to supply.
void delay_ms(uint32_t ms) { (void)ms; }

static int failures = 0;
#define CHECK(cond, fmt, ...) do {                                        \
    if (cond) { printf("  ok   " fmt "\n", ##__VA_ARGS__); }              \
    else { printf("  FAIL " fmt "\n", ##__VA_ARGS__); failures++; }       \
} while (0)

#define MS_PER_BLOCK ((AMY_BLOCK_SIZE * 1000.0f) / AMY_SAMPLE_RATE)

static void wire(const char *m) {
    char buf[256];
    snprintf(buf, sizeof(buf), "%s", m);
    amy_add_message(buf);
}

static void render_ms(int ms) {
    int blocks = (int)(ms / MS_PER_BLOCK) + 1;
    for (int i = 0; i < blocks; ++i)  amy_simple_fill_buffer();
}

// Render ms and return the loudest sample seen.
static int peak_ms(int ms) {
    int blocks = (int)(ms / MS_PER_BLOCK) + 1, peak = 0;
    for (int i = 0; i < blocks; ++i) {
        int16_t *out = amy_simple_fill_buffer();
        for (int j = 0; j < AMY_BLOCK_SIZE * AMY_NCHANS; ++j) {
            int v = out[j] < 0 ? -out[j] : out[j];
            if (v > peak) peak = v;
        }
    }
    return peak;
}

int main(void) {
    amy_config_t c = amy_default_config();
    c.features.startup_bleep = 0;
    amy_start(c);
    amy_simple_fill_buffer();

    // A 100 ms square wave in memory.
    enum { FRAMES = 4410 };
    static int16_t src[FRAMES];
    for (int i = 0; i < FRAMES; ++i) src[i] = ((i / 50) & 1) ? -20000 : 20000;
    CHECK(amy_pcm_alloc(1500, FRAMES, 44100, 1, 60, 0, 0) >= 0, "a 100 ms preset");
    amy_pcm_write((const uint8_t *)src, sizeof(src), 1500, 0);
    char m[96];
    snprintf(m, sizeof(m), "v0w%dp1500Z", PCM);  wire(m);

    printf("fit_ms stretches a sample to a time in ms\n");
    wire("v0n60l1Z");                 // as recorded: 100 ms
    render_ms(40);
    CHECK(peak_ms(40) > 1000, "unstretched, it sounds at 40-80 ms");
    render_ms(60);
    CHECK(peak_ms(100) < 50, "...and is over by 140 ms");

    wire("v0pM400Z");
    wire("v0n60l1Z");
    render_ms(250);
    CHECK(peak_ms(100) > 1000, "fit_ms=400 is still sounding at 250-350 ms");
    render_ms(120);
    CHECK(peak_ms(100) < 50, "...and is over by 470 ms");
    CHECK(synth[0]->fit_ms == 400.0f, "the osc holds 400 ms (%.1f)", synth[0]->fit_ms);

    wire("v0pM50Z");
    wire("v0n60l1Z");
    render_ms(70);
    CHECK(peak_ms(60) < 50, "fit_ms=50 is over by 70 ms");

    printf("AMY's tempo does not move it\n");
    wire("j216Z");                    // twice the default tempo
    wire("v0pM400Z");
    wire("v0n60l1Z");
    render_ms(250);
    CHECK(peak_ms(100) > 1000, "at 216 bpm fit_ms=400 is still sounding at 250-350 ms");
    render_ms(120);
    CHECK(peak_ms(100) < 50, "...and over by 470 ms");
    wire("v0n60l1Z");
    render_ms(100);
    wire("j54Z");                     // a tempo change mid-note
    render_ms(150);
    CHECK(peak_ms(100) > 1000, "a tempo change mid-note leaves it sounding at 250-350 ms");
    render_ms(120);
    CHECK(peak_ms(100) < 50, "...and over by 470 ms");

    printf("fit in ticks is unchanged beside it\n");
    wire("j108Z");
    wire("v0pM0Z");                   // give up the ms target
    wire("v0pF48Z");                  // 48 ticks at 108 bpm: 555 ms
    wire("v0n60l1Z");
    render_ms(400);
    CHECK(peak_ms(100) > 1000, "fit=48 at 108 bpm is still sounding at 400-500 ms");
    render_ms(120);
    CHECK(peak_ms(100) < 50, "...and is over by 620 ms");
    wire("v0pM200Z");                 // with both set, the ms target is used
    wire("v0n60l1Z");
    render_ms(230);
    CHECK(peak_ms(100) < 50, "with fit and fit_ms both set, fit_ms=200 wins");

    amy_stop();
    if (failures) { printf("%d FAILURES\n", failures); return 1; }
    printf("all ok\n");
    return 0;
}
