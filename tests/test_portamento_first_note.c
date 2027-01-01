// With portamento on, an osc glides to a new note from the pitch it had last.
// An osc that has not played since it was allocated or reset has no such
// pitch, and its first note must start on the note.
//
// The glide starts from msynth[osc]->last_logfreq.  Nothing set it for a new
// or reset osc, so the first note slid in from whatever the heap held, or
// from the pitch the osc had before the reset.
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

#define OCTAVE_TOLERANCE 1e-4f

static void restart(void) {
    amy_stop();
    amy_config_t c = amy_default_config();
    c.features.startup_bleep = 0;
    amy_start(c);
}

static void render(int blocks) {
    for (int b = 0; b < blocks; ++b) amy_simple_fill_buffer();
}

// Pitch of osc 0, in octaves, one block after the message.
static float pitch_after(const char *msg) {
    amy_add_message((char *)msg);
    render(1);
    return msynth[0]->logfreq;
}

// A second apart, so a block is a small step of the glide.
#define LOW_NOTE "v0w0m1000n48l1"
#define HIGH_NOTE "v0w0m1000n72l1"

int main(void) {
    // Before the notes below, so that no block on the heap holds their pitch.
    printf("a new osc starts its first note on the note\n");
    restart();
    float first = pitch_after(LOW_NOTE);
    restart();
    float low = pitch_after("v0w0n48l1");
    restart();
    float high = pitch_after("v0w0n72l1");
    CHECK(fabsf(first - low) < OCTAVE_TOLERANCE, "%.4f octaves from the note", first - low);

    printf("so does an osc that was reset\n");
    restart();
    pitch_after(LOW_NOTE);
    render(50);
    amy_add_message("S0");
    float after_reset = pitch_after(HIGH_NOTE);
    CHECK(fabsf(after_reset - high) < OCTAVE_TOLERANCE, "%.4f octaves from the note", after_reset - high);

    // The low note without portamento, so it is on its pitch from the start.
    printf("an osc that has played still glides, also after falling silent\n");
    restart();
    pitch_after("v0w0n48l1");
    float legato = pitch_after(HIGH_NOTE);
    CHECK(legato > low && legato < low + 0.1f, "legato: %.4f octaves above the last note of 2", legato - low);

    restart();
    pitch_after("v0w0n48l1");
    amy_add_message("v0l0");
    int blocks = 0;
    while (synth[0]->status == SYNTH_AUDIBLE && blocks++ < 1000) render(1);
    CHECK(synth[0]->status != SYNTH_AUDIBLE, "silent %d blocks after note-off", blocks);
    float after_silence = pitch_after(HIGH_NOTE);
    CHECK(after_silence > low && after_silence < low + 0.1f,
          "after silence: %.4f octaves above the last note of 2", after_silence - low);

    if (failures) {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    printf("all ok\n");
    return 0;
}
