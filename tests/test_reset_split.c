// Tests that a reset clears AMY's tables when it is sent, and its oscs when it
// plays.
//
// RESET_ALL_OSCS used to do both when its delta played. Synths, patches and
// mappings set up after the reset was sent but before it played -- with
// latency_ms -- were wiped along with the old ones.  (A reset sent with a
// time is not parsed until it is due, so it does all of it then.)
//
// Clearing at once also means a reset can arrive from inside something that is
// using a table: a MIDI mapping or CV trigger whose message is a reset.
//
// Build/run with `make ctest`.

#include <stdio.h>
#include <string.h>
#include <stdint.h>
#ifndef _WIN32
#include <unistd.h>
#endif
#include "amy.h"

static int failures = 0;

#define CHECK(cond, fmt, ...) do {                                        \
    if (cond) { printf("  ok   " fmt "\n", ##__VA_ARGS__); }              \
    else { printf("  FAIL " fmt "\n", ##__VA_ARGS__); failures++; }       \
} while (0)

extern char **memory_patch_wire;
extern uint16_t *voice_to_base_osc;
extern int instrument_get_num_voices(int instrument_number, uint16_t *amy_voices);
extern void cv_trigger_generate_events(float *cv_inputs);

#define FIRST_USER 1024
#define LATENCY_MS 100

void delay_ms(uint32_t ms) { (void)ms; }

static void render_ms(uint32_t ms) {
    uint32_t end = amy_sysclock() + ms;
    while (amy_sysclock() < end) amy_simple_fill_buffer();
}

static void add(const char *m) { amy_add_message((char *)m); }

static void add_reset(uint32_t mask) {
    char m[32];
    snprintf(m, sizeof(m), "S%" PRIu32 "Z", mask);
    add(m);
}

static void start_clean(void) {
    amy_global.latency_ms = 0;
    render_ms(20);
    add_reset(RESET_ALL_OSCS);
    render_ms(20);
}

static int base_osc_of(int synth_num) {
    uint16_t voices[MAX_VOICES_PER_INSTRUMENT];
    if (instrument_get_num_voices(synth_num, voices) < 1) return -1;
    return AMY_IS_SET(voice_to_base_osc[voices[0]]) ? voice_to_base_osc[voices[0]] : -1;
}

static void set_up_everything(void) {
    add("K1024uv0w3Z");
    add("i3iv2K1024Z");
    add("i3ic70,0,0,1,0,i%iV%vZZ");
    add("i3iG1,0,1Z");
}

static void check_everything(bool there, const char *when) {
    CHECK((memory_patch_wire[0] != NULL) == there, "%s: patch %s", when, there ? "kept" : "cleared");
    CHECK((instrument_get_num_voices(3, NULL) == 2) == there, "%s: synth %s", when, there ? "kept" : "cleared");
    CHECK(midi_mappings_exist_for_channel(3) == there, "%s: MIDI mapping %s", when, there ? "kept" : "cleared");
    CHECK((note_output_mode_for(3) == NOTE_OUTPUT_CV_GATE) == there, "%s: note output %s", when, there ? "kept" : "cleared");
}

// An event for a future time is parked unparsed (see amy_add_event), so a
// reset sent with one does nothing at all -- tables included -- until it is
// due.  The split this file is about, tables at send and oscs at play, is
// what latency_ms produces; the tests below cover it.
static void test_timed_reset_waits_for_its_time(void) {
    printf("a reset with a future time does nothing until it is due\n");
    start_clean();
    set_up_everything();
    render_ms(20);
    int osc = base_osc_of(3);
    check_everything(true, "before");
    amy_event e = amy_default_event();
    e.time = amy_sysclock() + 200;
    e.reset_osc = RESET_ALL_OSCS;
    amy_add_event(&e);
    check_everything(true, "sent, due in 200 ms");
    render_ms(100);
    check_everything(true, "at +100 ms");
    CHECK(osc >= 0 && synth[osc] != NULL, "its osc is still there at +100 ms");
    render_ms(150);
    check_everything(false, "at +250 ms");
    CHECK(osc >= 0 && synth[osc] == NULL, "and its osc is gone at +250 ms");
}

static void test_setup_after_a_late_reset(void) {
    printf("what is set up after a reset survives it, with latency_ms\n");
    start_clean();
    amy_global.latency_ms = LATENCY_MS;
    add_reset(RESET_ALL_OSCS);
    set_up_everything();
    render_ms(2 * LATENCY_MS);
    check_everything(true, "after the reset played");
    int osc = base_osc_of(3);
    CHECK(osc >= 0 && synth[osc] != NULL && synth[osc]->wave == 3, "and the synth's osc has its wave");
    amy_global.latency_ms = 0;
}

static void test_notes_off_with_unplayed_load(void) {
    printf("a late reset with notes off copes with a synth not yet set up\n");
    start_clean();
    amy_global.latency_ms = LATENCY_MS;
    add_reset(RESET_ALL_OSCS | RESET_ALL_NOTES);
    add("i3iv2K1Z");
    render_ms(2 * LATENCY_MS);
    CHECK(instrument_get_num_voices(3, NULL) == 2, "no crash, synth kept");
    amy_global.latency_ms = 0;
}

static void test_notes_off_with_all_patches(void) {
    printf("RESET_ALL_NOTES still silences a synth when RESET_PATCH clears its voices\n");
    start_clean();
    add("i3iv1in1Z");
    add("i3v0w1a1Z");
    add("i3n60l1Z");
    render_ms(20);
    int osc = base_osc_of(3);
    CHECK(osc >= 0 && synth[osc] != NULL && synth[osc]->status == SYNTH_AUDIBLE, "sounding");
    add_reset(RESET_ALL_NOTES | RESET_PATCH);
    render_ms(20);
    CHECK(osc >= 0 && (synth[osc] == NULL || synth[osc]->status != SYNTH_AUDIBLE), "silenced");
}

static void test_reset_from_a_midi_mapping(void) {
    printf("a MIDI mapping can send a reset\n");
    start_clean();
    add("i3iv1K1Z");
    add("i3ic70,0,0,1,0,S8192Zv5w2ZZ");
    render_ms(20);
    uint8_t cc[3] = {0xB2, 70, 127};
#ifndef _WIN32
    alarm(20);  // A mapping lost halfway used to mean a loop with no end.
#endif
    midi_msg_handler(cc, 3, 0, UINT32_MAX /* no time: now */);
#ifndef _WIN32
    alarm(0);
#endif
    render_ms(20);
    CHECK(instrument_get_num_voices(3, NULL) == 0, "the synth is gone");
    CHECK(!midi_mappings_exist_for_channel(3), "so is the mapping");
    CHECK(synth[5] != NULL && synth[5]->wave == 2, "the rest of its message still ran");
}

static void test_reset_from_a_cv_trigger(void) {
    printf("a CV trigger can send a reset\n");
    start_clean();
    float low[AMY_MAX_CV_IN] = {0};
    float high[AMY_MAX_CV_IN] = {0};
    high[0] = 1.0f;
    cv_trigger_new(0, 0.5f, 0.2f, 0xFF, 1.0f, 0.0f, "v7w2Z");  // walked second
    cv_trigger_new(0, 0.5f, 0.2f, 0xFF, 1.0f, 0.0f, "S8192Z");
    cv_trigger_generate_events(low);
    cv_trigger_generate_events(high);
    cv_trigger_generate_events(high);
    render_ms(20);
    add("v7w1Z");
    cv_trigger_generate_events(low);
    cv_trigger_generate_events(high);
    cv_trigger_generate_events(high);
    render_ms(20);
    CHECK(synth[7] != NULL && synth[7]->wave == 1, "no crash, and the triggers are gone");
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    amy_config_t c = amy_default_config();
    c.features.startup_bleep = 0;
    amy_start(c);

    test_timed_reset_waits_for_its_time();
    test_setup_after_a_late_reset();
    test_notes_off_with_unplayed_load();
    test_notes_off_with_all_patches();
    test_reset_from_a_midi_mapping();
    test_reset_from_a_cv_trigger();

    amy_stop();
    if (failures) { printf("%d FAILURES\n", failures); return 1; }
    printf("all ok\n");
    return 0;
}
