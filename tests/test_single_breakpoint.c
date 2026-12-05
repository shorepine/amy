// A single-breakpoint (release-only) envelope must not read before
// breakpoint_values[bp_set][0] during note-on sustain.
//
// In compute_breakpoint_scale(), the last set breakpoint (bp_r) is the release
// segment. bp1 starts completely unset on a fresh oscillator, so sending a
// single pair such as B100,0 leaves bp_r == 0. During note-on sustain there is
// no segment before release; indexing breakpoint_values[bp_set][bp_r - 1] reads
// index -1 (the last uint32_t of breakpoint_times[bp_set], which is unset
// 0xffffffff / NaN as float). Sustain should hold at the default scale (1.0)
// and note-off should ramp from there to breakpoint_values[bp_set][0].
//
// Build/run with `make ctest`.

#include <math.h>
#include <stdio.h>
#include <stdint.h>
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

int main(void) {
    printf("single-breakpoint (release-only) envelope sustains at 1.0 and releases to target\n");
    restart();

    // bp1 starts all-unset after reset_osc(); B100,0 defines only slot 0 (bp_r == 0).
    // Route bp1 to amp (a1,0,0,0,1) so audio rendering exercises bp1 too.
    amy_add_message("v0w0n60B100,0a1,0,0,0,1l1Z");
    int16_t *buf = amy_simple_fill_buffer();
    float sustain = S2F(synth[0]->last_scale[1]);
    CHECK(isfinite(sustain) && fabsf(sustain - 1.0f) < 1e-4f,
          "bp1 sustain scale is 1.0 (got %f)", (double)sustain);

    // Confirm rendered audio during note-on is non-zero and not clipped to full scale.
    int32_t peak = 0;
    for (int i = 0; i < AMY_BLOCK_SIZE * AMY_NCHANS; ++i) {
        int32_t v = buf[i] < 0 ? -(int32_t)buf[i] : (int32_t)buf[i];
        if (v > peak) peak = v;
    }
    CHECK(peak > 100 && peak < 32767,
          "note-on audio is clean and unclipped (peak=%d)", (int)peak);

    // Trigger note-off and render past the 100ms release (~18 blocks of 256 at 44.1kHz).
    amy_add_message("v0l0Z");
    for (int b = 0; b < 30; ++b) {
        amy_simple_fill_buffer();
    }
    float after_release = S2F(synth[0]->last_scale[1]);
    CHECK(isfinite(after_release) && fabsf(after_release) < 1e-4f,
          "bp1 scale reaches 0.0 after release (got %f)", (double)after_release);

    amy_stop();
    if (failures) { printf("%d FAILED\n", failures); return 1; }
    printf("all ok\n");
    return 0;
}
