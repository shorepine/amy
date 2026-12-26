// Tests that reading a synth's configuration back never dereferences an
// oscillator that was never allocated.
//
// synth[] is an array of POINTERS, NULL until ensure_osc_allocd() allocates
// one, and a voice can legitimately own oscs that nothing ever touched -- a
// synth configured with oscs_per_voice= and no patch reserves its oscs
// (osc_to_voice / voice_to_base_osc) without allocating a single synthinfo,
// and a patch_string only allocates the oscs it actually mentions.
//
// set_event_for_osc() read synth[osc]->max_num_breakpoints on its first line,
// with no check. So amy_get_synth_commands() and amy_dump_state() -- which
// both walk every osc of every voice through it -- segfaulted on any such
// synth. Not an obscure shape: `oscs_per_voice=N` with no patch is the plain
// way to make a synth, and it crashed 100% of the time.
//
// Reading an unallocated osc is not an error. It is at its defaults, so there
// is simply nothing to emit for it.
//
// Build/run with `make ctest`.

#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "amy.h"

static int failures = 0;

#define CHECK(cond, fmt, ...) do {                                        \
    if (cond) { printf("  ok   " fmt "\n", ##__VA_ARGS__); }              \
    else { printf("  FAIL " fmt "\n", ##__VA_ARGS__); failures++; }       \
} while (0)

static void render_a_bit(void) {
    for (int i = 0; i < 16; ++i) amy_simple_fill_buffer();
}

static void send(const char *m) {
    amy_add_message((char *)m);
    render_a_bit();
}

// Walk the whole generator the way amy_get_synth_commands() does. Returns the
// number of command strings yielded. Before the guard this did not return at
// all -- it took the process down.
static int read_back(uint8_t instr) {
    char buf[MAX_MESSAGE_LEN];
    void *state = NULL;
    int n = 0;
    do {
        state = yield_synth_commands(instr, buf, sizeof(buf), true, state);
        if (buf[0] != '\0') ++n;
    } while (state);
    return n;
}

static void test_oscs_per_voice_no_patch(void) {
    printf("a synth made with oscs_per_voice and no patch can be read back\n");
    send("i20iv1in1Z");
    CHECK(read_back(20) > 0, "oscs_per_voice=1, 1 voice yields commands");
    send("i21iv2in4Z");
    CHECK(read_back(21) > 0, "oscs_per_voice=4, 2 voices yields commands");
}

static void test_patch_string_partial_oscs(void) {
    printf("a patch_string that leaves oscs untouched can be read back\n");
    // Two oscs named, but the voice is sized by the patch, and nothing
    // allocates the oscs the patch never mentions.
    send("i22iv1uv0w2f220Zv1w0f330Z");
    CHECK(read_back(22) > 0, "2-osc patch_string yields commands");
}

static void test_builtin_still_works(void) {
    printf("the previously-working shapes still work\n");
    send("i23iv1K0Z");
    CHECK(read_back(23) > 0, "built-in patch 0 yields commands");
}

static void test_undefined_synth_is_empty(void) {
    printf("an undefined synth yields nothing, quietly\n");
    CHECK(read_back(60) == 0, "no commands for a synth that does not exist");
}

// Concatenate everything the generator yields for a synth.
static void read_text(uint8_t instr, char *out, size_t len) {
    char buf[MAX_MESSAGE_LEN];
    void *state = NULL;
    out[0] = '\0';
    do {
        state = yield_synth_commands(instr, buf, sizeof(buf), false, state);
        strncat(out, buf, len - strlen(out) - 1);
    } while (state);
}

static void check_reads_back(uint8_t instr, const char *want) {
    char text[4096];
    read_text(instr, text, sizeof(text));
    CHECK(strstr(text, want) != NULL, "synth %d has \"%s\" in \"%s\"", instr, want, text);
}

static void test_mode_reads_back(void) {
    printf("the wave submode (ww) is part of an osc's config\n");
    char text[4096];
    send("i24iv1in2Z");
    send("i24v0w7ww2p3Z");
    check_reads_back(24, "v0w7ww2p3Z");
    // A command carrying nothing but the mode still reaches the voices.
    send("i24v0ww4Z");
    check_reads_back(24, "v0w7ww4p3Z");
    // Growing a synth copies its voice through the same readout.
    send("i24iv2Z");
    check_reads_back(24, "v0w7ww4p3Z");
    // A default mode is not worth saying.
    send("i25iv1in1Z");
    send("i25v0w7p3Z");
    read_text(25, text, sizeof(text));
    CHECK(strstr(text, "ww") == NULL, "no ww for the default mode in \"%s\"", text);
}

static void test_event_mode_prints(void) {
    printf("sprint_event carries the mode, as a scheduled C event needs\n");
    char wire[MAX_MESSAGE_LEN];
    amy_event e = amy_default_event();
    e.osc = 0;
    e.mode = 2;
    sprint_event(&e, wire, sizeof(wire), /* wirecode= */ true);
    CHECK(strcmp(wire, "v0ww2Z") == 0, "\"%s\"", wire);
}

static void test_float_precision(void) {
    printf("floats keep the precision they were sent with, and no noise\n");
    static const struct { float val; const char *want; } cases[] = {
        {0.00049f, "a0.00049Z"}, {0.123456f, "a0.123456Z"}, {0.01f, "a0.01Z"},
        {-0.015f, "a-0.015Z"}, {1.23456f, "a1.23456Z"}, {55.1234f, "a55.1234Z"},
        {440.123f, "a440.123Z"}, {12345.678f, "a12345.678Z"}, {100.0f, "a100Z"},
        {0.0f, "a0Z"}, {0.9999999f, "a1Z"},
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        char wire[MAX_MESSAGE_LEN];
        amy_event e = amy_default_event();
        e.amp_coefs[0] = cases[i].val;
        sprint_event(&e, wire, sizeof(wire), /* wirecode= */ true);
        CHECK(strcmp(wire, cases[i].want) == 0, "\"%s\" (want \"%s\")", wire, cases[i].want);
    }
    // And all the way through an osc.
    send("i26iv1in1Z");
    send("i26v0a0.00049f880R0.70711Z");
    check_reads_back(26, "a0.00049f880R0.70711Z");
}

// AMY calls these; the test binary has to provide them.
void delay_ms(uint32_t ms) { (void)ms; }

int main(void) {
    amy_config_t c = amy_default_config();
    c.features.startup_bleep = 0;
    amy_start(c);
    render_a_bit();

    test_oscs_per_voice_no_patch();
    test_patch_string_partial_oscs();
    test_builtin_still_works();
    test_undefined_synth_is_empty();
    test_mode_reads_back();
    test_event_mode_prints();
    test_float_precision();

    if (failures) { printf("%d FAILURES\n", failures); return 1; }
    printf("all ok\n");
    return 0;
}
