// A DX7 envelope that rises again after its first stage must start that stage
// where the previous one ended, and approach its target from below.
//
// compute_breakpoint_scale() evaluated the DX7 attack curve at the time since
// note-on instead of the time since the stage began. That is the same thing for
// the first stage only; a later rising stage jumped past its target as soon as
// it began, and dropped back when it ended.
//
// Build/run with `make ctest`.

#include <stdio.h>
#include <stdint.h>
#include "amy.h"

static int failures = 0;

#define CHECK(cond, fmt, ...) do {                                        \
    if (cond) { printf("  ok   " fmt "\n", ##__VA_ARGS__); }              \
    else { printf("  FAIL " fmt "\n", ##__VA_ARGS__); failures++; }       \
} while (0)

void delay_ms(uint32_t ms) { (void)ms; }

int main(void) {
    printf("a later rising stage of a DX7 envelope starts at its own beginning\n");
    amy_config_t c = amy_default_config();
    c.features.startup_bleep = 0;
    amy_start(c);

    // Up to 1 in 50 ms, down to 0.1 in 200 ms, up to 0.5 in 400 ms, hold.
    amy_event e = amy_default_event();
    e.osc = 0;
    e.wave = SINE;
    e.eg_type[0] = ENVELOPE_DX7;
    e.eg0_times[0] = 0;    e.eg0_values[0] = 0;
    e.eg0_times[1] = 50;   e.eg0_values[1] = 1.0f;
    e.eg0_times[2] = 200;  e.eg0_values[2] = 0.1f;
    e.eg0_times[3] = 400;  e.eg0_values[3] = 0.5f;
    e.eg0_times[4] = 100;  e.eg0_values[4] = 0;
    e.midi_note = 60;
    e.velocity = 1;
    amy_add_event(&e);

    const float block_ms = 1000.0f * AMY_BLOCK_SIZE / AMY_SAMPLE_RATE;
    float first = -1, peak = 0, last = 0;
    for (float ms = 0; ms < 900; ms += block_ms) {
        amy_simple_fill_buffer();
        last = S2F(synth[0]->last_scale[0]);
        // The rising stage runs from 250 to 650 ms.
        if (ms > 250 && ms < 650) {
            if (first < 0) first = last;
            if (last > peak) peak = last;
        }
    }
    CHECK(first > 0.09f && first < 0.15f, "rise starts from 0.1 (got %f)", (double)first);
    CHECK(peak < 0.51f, "rise does not pass its target of 0.5 (peak %f)", (double)peak);
    CHECK(last > 0.49f && last < 0.51f, "holds at 0.5 (got %f)", (double)last);

    amy_stop();
    if (failures) { printf("%d FAILED\n", failures); return 1; }
    printf("all ok\n");
    return 0;
}
