// CV triggers with a pitch_cv must not dereference a NULL
// amy_external_coef_hook, and set_cv_from_osc() must reject out-of-range
// CV channels without writing past osc_for_cv[AMY_MAX_CV_IN].
//
// Build/run with `make ctest` (and ideally under ASan/UBSan).

#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include "amy.h"

extern void cv_trigger_generate_events(float *cv_inputs);

static int failures = 0;

#define CHECK(cond, fmt, ...) do {                                        \
    if (cond) { printf("  ok   " fmt "\n", ##__VA_ARGS__); }              \
    else { printf("  FAIL " fmt "\n", ##__VA_ARGS__); failures++; }       \
} while (0)

void delay_ms(uint32_t ms) { (void)ms; }

int main(void) {
    printf("cv_trigger pitch_cv fallback when external hook is NULL and set_cv_from_osc bounds\n");

    amy_config_t cfg = amy_default_config();
    cfg.features.default_synths = 0;
    cfg.features.startup_bleep = 0;
    cfg.amy_external_coef_hook = NULL;
    amy_start(cfg);

    // Out-of-range CV channels must be ignored rather than writing past osc_for_cv[].
    set_cv_from_osc(-1, 0);
    set_cv_from_osc(AMY_MAX_CV_IN, 0);
    CHECK(amy_global.config.amy_external_coef_hook == NULL,
          "out-of-range set_cv_from_osc leaves external hook NULL");

    cv_trigger_new(0, 0.5f, 0.2f, 1, 1.0f, 0.0f, "v0n%vl1Z");

    float low_cv[AMY_MAX_CV_IN] = {0};
    float high_cv[AMY_MAX_CV_IN] = {0};
    high_cv[0] = 1.0f;
    if (AMY_MAX_CV_IN > 1) {
        high_cv[1] = 1.0f;
    }

    // Arm (transition below thresh_reset), then cross thresh_trigger for 2 frames to fire.
    cv_trigger_generate_events(low_cv);
    cv_trigger_generate_events(high_cv);
    cv_trigger_generate_events(high_cv);

    amy_simple_fill_buffer();

    float expected_note = midi_note_for_logfreq(AMY_MAX_CV_IN > 1 ? 1.0f : 0.0f);
    CHECK(synth[0] != NULL, "trigger queued and allocated osc 0");
    if (synth[0] != NULL) {
        CHECK(fabsf(synth[0]->midi_note - expected_note) < 0.05f,
              "pitch_cv fallback computed expected MIDI note (got %.3f, want %.3f)",
              (double)synth[0]->midi_note, (double)expected_note);
        CHECK(synth[0]->velocity > 0.5f,
              "trigger set note velocity (got %.3f)", (double)synth[0]->velocity);
    }

    amy_stop();

    if (failures) { printf("%d FAILED\n", failures); return 1; }
    printf("all ok\n");
    return 0;
}
