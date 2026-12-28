// Tests for synth NOTE OUTPUTS: a synth whose note events go to CV/gate
// jacks or out a MIDI channel instead of to its oscillators
// (src/note_output.c, the `iG` wire command).
//
// None of this is visible to the audio-rendering suite, because the
// whole point of the feature is that it makes no audio. What is worth
// pinning down:
//
//  - the voltages. 1V/oct out is the exact inverse of cv_trigger's
//    1V/oct in, and the two sharing a scale and offset is what makes a
//    host's loopback patch round-trip a note unchanged. That identity is
//    asserted here directly, because it is the property the whole design
//    hangs on and it would otherwise only be checkable on hardware.
//  - the ORDER. Pitch is written before the gate rises, so nothing
//    downstream is ever told to look at a voltage that is still moving.
//  - mono last-note priority and legato: a note-on over a held note
//    moves the pitch and leaves the gate high (which is what gives a
//    mono synth its slide), and the gate falls only on the last release.
//  - that a note-output synth allocates NO OSCILLATORS. It is intercepted
//    before voices are allocated, and if that ever stops being true the
//    feature silently starts costing an osc per synth again -- which is
//    exactly what the wave-type implementation it replaced did wrong.
//
// Build/run with `make ctest`.

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "amy.h"

// The example mains define this; a ctest links the library without one.
void delay_ms(uint32_t ms) { (void)ms; }

static int failures = 0;

#define CHECK(cond, fmt, ...) do {                                        \
    if (cond) { printf("  ok   " fmt "\n", ##__VA_ARGS__); }              \
    else { printf("  FAIL " fmt "\n", ##__VA_ARGS__); failures++; }       \
} while (0)

// ---- what the host saw -------------------------------------------------

#define LOG_MAX 64
typedef struct { uint8_t ch; float v; } cv_write_t;
static cv_write_t cv_log[LOG_MAX];
static int cv_writes = 0;

static uint8_t midi_log[LOG_MAX][3];
static int midi_writes = 0;

static void test_cv_hook(uint8_t channel, float volts) {
    if (cv_writes < LOG_MAX) { cv_log[cv_writes].ch = channel; cv_log[cv_writes].v = volts; }
    cv_writes++;
}

static void test_midi_hook(uint8_t *bytes, uint16_t len) {
    if (midi_writes < LOG_MAX && len >= 3)
        memcpy(midi_log[midi_writes], bytes, 3);
    midi_writes++;
}

static void clear_log(void) { cv_writes = 0; midi_writes = 0; }

// Last voltage written to a channel, or NAN if it was never written.
static float last_on(uint8_t ch) {
    for (int i = cv_writes - 1; i >= 0; --i)
        if (cv_log[i].ch == ch) return cv_log[i].v;
    return NAN;
}

static int writes_on(uint8_t ch) {
    int n = 0;
    for (int i = 0; i < cv_writes; ++i) if (cv_log[i].ch == ch) ++n;
    return n;
}

static int gate_went_high(void) {
    for (int i = 0; i < cv_writes && i < LOG_MAX; ++i)
        if (cv_log[i].ch == 1 && cv_log[i].v > 0) return 1;
    return 0;
}

// ---- driving -----------------------------------------------------------

static void restart(void) {
    amy_stop();
    amy_config_t c = amy_default_config();
    c.features.startup_bleep = 0;
    c.features.default_synths = 0;
    c.amy_external_cv_output_hook = test_cv_hook;
    c.amy_external_midi_output_hook = test_midi_hook;
    amy_start(c);
}

static void wire(const char *s) {
    char buf[256];
    strncpy(buf, s, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = 0;
    amy_play_message(buf);
    // Deltas are applied at render time, so a note has to be rendered
    // before anything has happened at all.
    for (int i = 0; i < 4; ++i) amy_simple_fill_buffer();
}

static int oscs_in_use(void) {
    int n = 0;
    for (uint16_t i = 0; i < amy_global.config.max_oscs; ++i)
        if (synth[i] != NULL) ++n;
    return n;
}

// ---- tests -------------------------------------------------------------

static void test_cv_gate_voltages(void) {
    printf("CV_GATE voltages\n");
    restart();
    // pitch on control out 0, gate on 1; defaults 12 semitones/volt, note
    // 24 at 0 V, gate high 5 V.
    wire("i1iG1,0,1");
    clear_log();
    wire("i1n60l1");     // note 60, velocity 1
    CHECK(fabsf(last_on(0) - 3.0f) < 1e-4, "note 60 is 3.000 V (got %.4f)", last_on(0));
    CHECK(fabsf(last_on(1) - 5.0f) < 1e-4, "gate high is 5.000 V (got %.4f)", last_on(1));
    // THE ORDER MATTERS: pitch must be written before the gate rises.
    int pitch_at = -1, gate_at = -1;
    for (int i = 0; i < cv_writes; ++i) {
        if (cv_log[i].ch == 0 && pitch_at < 0) pitch_at = i;
        if (cv_log[i].ch == 1 && gate_at < 0) gate_at = i;
    }
    CHECK(pitch_at >= 0 && gate_at > pitch_at, "pitch is written before the gate rises");

    clear_log();
    wire("i1n60l0");     // note off
    CHECK(fabsf(last_on(1)) < 1e-4, "gate falls to 0 (got %.4f)", last_on(1));
    CHECK(writes_on(0) == 0, "the pitch is HELD on note-off, not zeroed");
}

static void test_loopback_identity(void) {
    printf("1V/oct round trip\n");
    restart();
    wire("i1iG1,0,1");
    // The inverse of cv_trigger's note = volts * scale + offset, with the
    // same defaults. A host patching an output into an input gets the
    // note back; that is the property, so assert it over a whole range.
    for (int note = 24; note <= 108; note += 12) {
        clear_log();
        char msg[64];
        snprintf(msg, sizeof(msg), "i1n%dl1", note);
        wire(msg);
        float volts = last_on(0);
        float back = volts * 12.0f + 24.0f;
        CHECK(fabsf(back - note) < 1e-3, "note %d -> %.4f V -> note %.4f", note, volts, back);
        snprintf(msg, sizeof(msg), "i1n%dl0", note);
        wire(msg);
    }
}

static void test_mono_legato(void) {
    printf("mono last-note priority\n");
    restart();
    wire("i1iG1,0,1");
    wire("i1n60l1");
    clear_log();
    wire("i1n67l1");             // a second note while the first is held
    CHECK(fabsf(last_on(0) - 3.5833f) < 1e-3, "pitch moves to the new note (%.4f V)", last_on(0));
    CHECK(writes_on(1) == 0, "the gate is NOT retriggered: legato");
    clear_log();
    wire("i1n67l0");             // release the top one
    CHECK(fabsf(last_on(0) - 3.0f) < 1e-3, "pitch falls back to the held note (%.4f V)", last_on(0));
    CHECK(writes_on(1) == 0, "the gate is still not touched");
    clear_log();
    wire("i1n60l0");             // release the last one
    CHECK(fabsf(last_on(1)) < 1e-4, "gate falls only on the last release");
}

static void test_midi_out(void) {
    printf("MIDI_OUT\n");
    restart();
    wire("i2iG2,6");             // MIDI channel 6
    clear_log();
    wire("i2n60l0.8");
    CHECK(midi_writes >= 1, "a note-on reached the MIDI port (%d writes)", midi_writes);
    if (midi_writes >= 1) {
        CHECK(midi_log[0][0] == 0x95, "status is 0x95 (note-on, channel 6), got 0x%02x", midi_log[0][0]);
        CHECK(midi_log[0][1] == 60, "note is 60, got %d", midi_log[0][1]);
        CHECK(midi_log[0][2] > 90 && midi_log[0][2] < 110, "velocity ~102, got %d", midi_log[0][2]);
    }
    clear_log();
    wire("i2n60l0");
    CHECK(midi_writes >= 1 && midi_log[0][2] == 0, "note-off is velocity 0");
    // MIDI is polyphonic: a second note does not displace the first.
    clear_log();
    wire("i2n60l1");
    wire("i2n64l1");
    CHECK(midi_writes == 2, "two note-ons go out, not one (got %d)", midi_writes);
}

static int render_peak(int blocks) {
    int peak = 0;
    for (int b = 0; b < blocks; ++b) {
        int16_t *buf = amy_simple_fill_buffer();
        for (int i = 0; i < AMY_BLOCK_SIZE * AMY_NCHANS; ++i) {
            int v = buf[i] < 0 ? -buf[i] : buf[i];
            if (v > peak) peak = v;
        }
    }
    return peak;
}

static void test_echo_not_diversion(void) {
    printf("a voiced synth plays AND echoes\n");
    restart();
    wire("K0i1iv1");             // synth 1, one voice, Juno patch 0
    wire("i1iG1,0,1");
    clear_log();
    amy_play_message((char[]){"n60l1i1"});
    int peak = render_peak(64);
    CHECK(peak > 0, "the synth's own voices still sound (peak %d)", peak);
    CHECK(fabsf(last_on(0) - 3.0f) < 1e-4, "...and the note also reached CV (%.4f V)", last_on(0));
    CHECK(fabsf(last_on(1) - 5.0f) < 1e-4, "...and the gate (%.4f V)", last_on(1));
    CHECK(oscs_in_use() > 0, "it is using oscillators, because it was given voices");
}

static void test_costs_no_oscs(void) {
    printf("a synth with no voices costs no oscillators\n");
    restart();
    // Silent inside AMY is not a mode -- it is simply a synth nobody
    // gave voices to, which is what makes a pure CV/gate interface cost
    // nothing and needs no flag to ask for.
    int before = oscs_in_use();
    wire("i1iG1,0,1");
    wire("i1n60l1");
    wire("i1n64l1");
    wire("i1n67l1");
    int after = oscs_in_use();
    CHECK(after == before, "oscs in use unchanged: %d -> %d", before, after);
}

static void test_off_restores(void) {
    printf("turning it off\n");
    restart();
    wire("i1iG1,0,1");
    wire("i1n60l1");
    clear_log();
    wire("i1iG0");
    CHECK(fabsf(last_on(1)) < 1e-4, "switching off drops the gate rather than leaving it high");
    clear_log();
    wire("i1n72l1");
    CHECK(cv_writes == 0, "notes no longer reach the CV outputs");
}

static void test_state_round_trip(void) {
    printf("it survives a state dump\n");
    restart();
    wire("i1iG1,0,1,2");
    // A note output that did not come back from amy_dump_state would be a
    // synth that reappears silently pointed at oscillators -- audible, and
    // nothing in the audio suite would catch it.
    void *state = NULL;
    char s[MAX_MESSAGE_LEN];
    int found = 0;
    do {
        state = yield_synth_commands(1, s, MAX_MESSAGE_LEN, true, state);
        if (strstr(s, "iG1,0,1,2") != NULL) found = 1;
    } while (state != NULL);
    CHECK(found, "the iG command is in the synth's dumped state");

    restart();
    wire("i1iG1,0,1");
    state = NULL;
    char saved[MAX_MESSAGE_LEN];
    saved[0] = '\0';
    do {
        state = yield_synth_commands(1, s, MAX_MESSAGE_LEN, true, state);
        if (strstr(s, "iG1,") != NULL) {
            strncpy(saved, s, sizeof(saved) - 1);
            saved[sizeof(saved) - 1] = '\0';
        }
    } while (state != NULL);
    CHECK(saved[0] != '\0', "unset vel_cv iG command is emitted (%s)", saved);
    restart();
    wire(saved);
    clear_log();
    wire("i1n60l1");
    CHECK(writes_on(0) == 1 && fabsf(last_on(0) - 3.0f) < 1e-4,
          "replaying dumped state keeps vel_cv unset and does not clobber pitch CV 0 (writes=%d, last=%.4f)",
          writes_on(0), last_on(0));

    restart();
    wire("i1iG1,0,1,,,,10");
    clear_log();
    wire("i1n60l1");
    CHECK(fabsf(last_on(0) - 3.0f) < 1e-4 && fabsf(last_on(1) - 10.0f) < 1e-4,
          "omitted scale/offset fields keep defaults (pitch=%.4f, gate=%.4f)",
          last_on(0), last_on(1));
}

static void test_bad_mode_is_refused(void) {
    printf("a non-numeric mode is refused, not read as OFF\n");
    restart();
    // The friendly name is a Python convenience; a binding that passes it
    // through unmapped must not have it read as 0 (= OFF), which would be
    // silence with no complaint. (This prints a complaint; that is the point.)
    wire("i1iGCV_GATE,0,1");
    clear_log();
    wire("i1n60l1");
    CHECK(cv_writes == 0, "nothing was configured, so nothing was written");
}

static void test_lost_note_off_is_recoverable(void) {
    printf("a lost note-off does not strand the gate for ever\n");
    restart();
    wire("i1iG1,0,1");
    wire("i1n60l1");
    CHECK(fabsf(last_on(1) - 5.0f) < 1e-4, "gate is up");
    // ...and the note-off never comes: a sequencer wiped mid-note, or a
    // pattern rewritten under a sounding step. Found on hardware, where
    // it left a modular holding a note that NOTHING in the API could
    // clear -- every later note-on saw a held note and raised no edge.
    wire("l0i1");                       // all notes off: velocity 0, no note
    CHECK(fabsf(last_on(1)) < 1e-4, "all-notes-off puts it down");
    clear_log();
    wire("i1n64l1");
    CHECK(fabsf(last_on(1) - 5.0f) < 1e-4, "and the next note still gates");
    CHECK(fabsf(last_on(0) - 3.3333f) < 1e-3, "...at its own pitch (%.4f V)", last_on(0));
}

static void test_repeated_note_on_retriggers(void) {
    printf("a doubled note-on does not need two note-offs\n");
    restart();
    wire("i1iG1,0,1");
    wire("i1n60l1");
    wire("i1n60l1");                    // the same note again, unreleased
    wire("i1n60l0");                    // ONE note-off
    CHECK(fabsf(last_on(1)) < 1e-4, "one note-off is enough to drop the gate");
}

// A patch string can hold a segment like "i1n60l1", which names a synth and
// a note. That is a note being SAVED, not played: it used to go out of the port (or raise the gate) the
// moment the patch was stored. Pinned for both modes, and for a stored
// panic, which must not drop a gate that a real note is holding up.
static void test_storing_a_patch_sends_nothing(void) {
    printf("storing a patch that contains a note sends nothing\n");
    restart();
    wire("i1iG2,1");
    clear_log();
    wire("K1024ui1n60l1");
    CHECK(midi_writes == 0, "MIDI: nothing sent while storing (%d)", midi_writes);
    wire("i1n62l1");
    CHECK(midi_writes == 1 && midi_log[0][0] == 0x90 && midi_log[0][1] == 62,
          "MIDI: a played note still goes out (%d sent)", midi_writes);

    restart();
    wire("i1iG1,0,1");
    clear_log();
    wire("K1025ui1n60l1");
    CHECK(cv_writes == 0, "CV: no voltage written while storing (%d writes)", cv_writes);
    // Had the stored note been pushed onto the held stack, this note-on
    // would be legato over it and raise no gate edge at all.
    wire("i1n48l1");
    CHECK(fabsf(last_on(1) - 5.0f) < 1e-4 && fabsf(last_on(0) - 2.0f) < 1e-4,
          "CV: the next played note raises the gate at its own pitch (gate %.2f, pitch %.3f)",
          last_on(1), last_on(0));
    clear_log();
    wire("K1026ui1l0");   // a stored ALL NOTES OFF
    CHECK(writes_on(1) == 0, "CV: a stored panic leaves the held gate alone (%d gate writes)", writes_on(1));
    wire("i1l0");         // the real one
    CHECK(fabsf(last_on(1)) < 1e-4, "CV: a played panic still drops it (%.2f)", last_on(1));
}

// ---- timing: a CV_GATE note goes out when it PLAYS ----------------------

#define SCHEDULE_MS 100

// The block, counted from the add, a note SCHEDULE_MS out becomes due in.
static int due_block(void) {
    float block_ms = (float)AMY_BLOCK_SIZE * 1000.0f / (float)AMY_SAMPLE_RATE;
    return (int)ceilf((float)SCHEDULE_MS / block_ms);
}

// Render one block at a time until something is written to ch; returns the
// block index, or -1 if nothing was within twice the expected wait.
static int render_until_write(int ch) {
    for (int b = 0; b < 2 * due_block() + 4; ++b) {
        amy_simple_fill_buffer();
        if (ch < 0 ? cv_writes > 0 : writes_on((uint8_t)ch) > 0) return b;
    }
    return -1;
}

static void add_note(uint8_t synth, float note, float velocity, uint32_t time) {
    amy_event e = amy_default_event();
    e.synth = synth;
    if (note >= 0) e.midi_note = note;
    e.velocity = velocity;
    if (AMY_IS_SET(time)) e.time = time;
    amy_add_event(&e);
}

static void test_scheduled_note_goes_out_when_due(void) {
    printf("a CV note with a future time goes out when it plays\n");
    restart();
    wire("i1iG1,0,1");
    clear_log();
    add_note(1, 60, 1, amy_sysclock() + SCHEDULE_MS);
    CHECK(cv_writes == 0, "nothing written when the note is added (%d writes)", cv_writes);
    int b = render_until_write(-1);
    CHECK(b >= 0 && abs(b - due_block()) <= 1,
          "first CV write in block %d, due in block %d", b, due_block());
    CHECK(fabsf(last_on(0) - 3.0f) < 1e-4 && fabsf(last_on(1) - 5.0f) < 1e-4,
          "...and it is the note (pitch %.4f, gate %.4f)", last_on(0), last_on(1));
}

static void test_latency_delays_the_note(void) {
    printf("latency_ms delays a CV note by the same amount as the voices\n");
    restart();
    wire("i1iG1,0,1");
    wire("N100");                       // latency_ms=100, applied by the render
    clear_log();
    uint32_t no_time;
    AMY_UNSET(no_time);
    add_note(1, 60, 1, no_time);
    CHECK(cv_writes == 0, "nothing written when the note is added (%d writes)", cv_writes);
    int b = render_until_write(-1);
    CHECK(b >= 0 && abs(b - due_block()) <= 1,
          "first CV write in block %d, due in block %d", b, due_block());
}

static void test_midi_out_sends_when_due(void) {
    printf("a MIDI note with a future time goes out when it is due\n");
    restart();
    wire("i2iG2,6");
    clear_log();
    // An event for a future time is parked unparsed, so nothing about it --
    // the MIDI note included -- happens until then.  It then goes out from
    // the render thread, as a sequenced note does.
    add_note(2, 60, 1, amy_sysclock() + SCHEDULE_MS);
    CHECK(midi_writes == 0, "nothing sent when the note is added (%d writes)", midi_writes);
    int b = -1;
    for (int i = 0; i < 2 * due_block() + 4 && b < 0; ++i) {
        amy_simple_fill_buffer();
        if (midi_writes > 0) b = i;
    }
    CHECK(b >= 0 && abs(b - due_block()) <= 1,
          "first MIDI write in block %d, due in block %d", b, due_block());
    CHECK(midi_writes == 1 && midi_log[0][0] == 0x95 && midi_log[0][1] == 60,
          "...and it is the note-on (%d writes)", midi_writes);
}

static void test_scheduled_all_off_waits(void) {
    printf("a scheduled all-notes-off drops the gate when it is due\n");
    restart();
    wire("i1iG1,0,1");
    wire("i1n60l1");
    CHECK(fabsf(last_on(1) - 5.0f) < 1e-4, "gate is up");
    clear_log();
    add_note(1, -1, 0, amy_sysclock() + SCHEDULE_MS);   // velocity 0, no note
    CHECK(writes_on(1) == 0, "the gate is not touched when the panic is added");
    int b = render_until_write(1);
    CHECK(b >= 0 && abs(b - due_block()) <= 1,
          "the gate falls in block %d, due in block %d", b, due_block());
    CHECK(fabsf(last_on(1)) < 1e-4, "...to 0 (%.4f)", last_on(1));
}

static void test_turned_off_before_it_plays(void) {
    printf("a note output turned off before the note plays sends nothing\n");
    restart();
    wire("i1iG1,0,1");
    clear_log();
    add_note(1, 60, 1, amy_sysclock() + SCHEDULE_MS);
    wire("i1iG0");                      // switching off writes gate 0, nothing else
    for (int b = 0; b < 2 * due_block(); ++b) amy_simple_fill_buffer();
    CHECK(writes_on(0) == 0, "no pitch was written (%d writes)", writes_on(0));
    CHECK(!gate_went_high(), "no gate-high write at all");
}

static void voiced_cv_synth_with_delay(void) {
    restart();
    wire("K0i1iv1");                    // synth 1, one voice, Juno patch 0
    wire("i1iG1,0,1");
    wire("i1id100");                    // synth_delay: 100 ms
    clear_log();
}

static void test_synth_delay_delays_the_note(void) {
    printf("synth_delay delays a CV note as it delays the voices\n");
    voiced_cv_synth_with_delay();
    uint32_t no_time;
    AMY_UNSET(no_time);
    add_note(1, 60, 1, no_time);
    CHECK(cv_writes == 0, "nothing written when the note is added (%d writes)", cv_writes);
    int b = render_until_write(-1);
    CHECK(b >= 0 && abs(b - due_block()) <= 1,
          "first CV write in block %d, due in block %d", b, due_block());
}

static void test_synth_delay_delays_the_note_off_too(void) {
    printf("synth_delay delays a CV note-off too, so a short note does not stick\n");
    voiced_cv_synth_with_delay();
    uint32_t t = amy_sysclock();
    add_note(1, 60, 1, t);
    add_note(1, 60, 0, t + 50);         // released before the delayed note-on plays
    for (int b = 0; b < 3 * due_block(); ++b) amy_simple_fill_buffer();
    CHECK(gate_went_high(), "the gate rose");
    CHECK(fabsf(last_on(1)) < 1e-4, "...and is low again (last gate write %.4f)", last_on(1));
}

static void test_scheduled_notes_keep_their_note_and_velocity(void) {
    printf("CV notes added out of order each play with their own note and velocity\n");
    restart();
    wire("i1iG1,0,1,2");                // velocity on control out 2
    clear_log();
    uint32_t t = amy_sysclock();
    add_note(1, 72, 0.25f, t + 2 * SCHEDULE_MS);
    add_note(1, 60, 0.5f, t + SCHEDULE_MS);
    for (int b = 0; b < due_block() + 2; ++b) amy_simple_fill_buffer();
    CHECK(fabsf(last_on(0) - 3.0f) < 1e-4 && fabsf(last_on(2) - 2.5f) < 1e-4,
          "the earlier note plays first (pitch %.4f, velocity %.4f)", last_on(0), last_on(2));
    for (int b = 0; b < due_block() + 2; ++b) amy_simple_fill_buffer();
    CHECK(fabsf(last_on(0) - 4.0f) < 1e-4 && fabsf(last_on(2) - 1.25f) < 1e-4,
          "then the later one (pitch %.4f, velocity %.4f)", last_on(0), last_on(2));
}

int main(void) {
    test_cv_gate_voltages();
    test_loopback_identity();
    test_mono_legato();
    test_midi_out();
    test_costs_no_oscs();
    test_off_restores();
    test_state_round_trip();
    test_bad_mode_is_refused();
    test_echo_not_diversion();
    test_lost_note_off_is_recoverable();
    test_repeated_note_on_retriggers();
    test_storing_a_patch_sends_nothing();
    test_scheduled_note_goes_out_when_due();
    test_latency_delays_the_note();
    test_midi_out_sends_when_due();
    test_scheduled_all_off_waits();
    test_turned_off_before_it_plays();
    test_synth_delay_delays_the_note();
    test_synth_delay_delays_the_note_off_too();
    test_scheduled_notes_keep_their_note_and_velocity();
    printf("%s: %d failure%s\n", failures ? "FAILED" : "PASSED",
           failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
