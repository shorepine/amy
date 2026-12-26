// Tests that a stored (user) patch is its wire string, and loads as a built-in
// patch does.
//
// User patches used to be parsed into deltas when they were stored and copied
// into each voice when they were loaded. A delta has nowhere to keep a
// synth-level command, so a drum kit stored as a user patch lost its note
// mappings, and the bus was fixed before any synth had loaded the patch, so a
// Juno patch's chorus went to bus 0 whatever bus the synth was on.
//
// Build/run with `make ctest`.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "amy.h"
// patches.c already defines patch_oscs.
#define patch_oscs test_patch_oscs
#include "patches.h"

static int failures = 0;

#define CHECK(cond, fmt, ...) do {                                        \
    if (cond) { printf("  ok   " fmt "\n", ##__VA_ARGS__); }              \
    else { printf("  FAIL " fmt "\n", ##__VA_ARGS__); failures++; }       \
} while (0)

extern char **memory_patch_wire;
extern uint16_t *memory_patch_oscs;
extern uint16_t *voice_to_base_osc;
extern int instrument_get_num_voices(int instrument_number, uint16_t *amy_voices);
extern int instrument_get_patch_number(int instrument_number);
extern int instrument_get_bus(int instrument_number);
extern int num_oscs_for_voice(int voice);
extern void set_event_for_osc(int base_osc, int rel_osc, struct amy_event *event);
extern int32_t delta_num_free(void);

#define NUM_BUILTIN ((int)(sizeof(patch_commands) / sizeof(patch_commands[0])))
#define PIANO 256
#define NUM_BLOCKS 40
#define NUM_SAMPLES (NUM_BLOCKS * AMY_BLOCK_SIZE * AMY_NCHANS)
#define CONFIG_LEN 65536

static void restart(void) {
    amy_stop();
    amy_config_t c = amy_default_config();
    c.audio = AMY_AUDIO_IS_NONE;
    c.midi = AMY_MIDI_IS_NONE;
    c.features.startup_bleep = 0;
    c.features.default_synths = 0;
    c.platform.multicore = 0;
    c.platform.multithread = 0;
    amy_start(c);
}

static void send(const char *m) {
    // The parser takes a char *, and a string literal must not be written to.
    char *copy = strdup(m);
    amy_add_message(copy);
    free(copy);
    for (int i = 0; i < 2; ++i) amy_simple_fill_buffer();
}

static void append_line(char *config, const char *line) {
    if (line[0] == '\0')  return;
    strncat(config, line, CONFIG_LEN - strlen(config) - 1);
    strncat(config, "\n", CONFIG_LEN - strlen(config) - 1);
}

// Everything about synth 1: its own readout, every osc of every voice, and
// the settings of every bus.
static void read_config(char *config) {
    char line[2 * MAX_MESSAGE_LEN];
    config[0] = '\0';
    void *state = NULL;
    do {
        line[0] = '\0';
        state = yield_synth_commands(1, line, sizeof(line), false, state);
        append_line(config, line);
    } while (state);
    uint16_t voices[MAX_VOICES_PER_INSTRUMENT];
    int num_voices = instrument_get_num_voices(1, voices);
    for (int v = 0; v < num_voices; ++v) {
        for (int osc = 0; osc < num_oscs_for_voice(voices[v]); ++osc) {
            amy_event e = amy_default_event();
            e.osc = osc;
            set_event_for_osc(voice_to_base_osc[voices[v]], osc, &e);
            sprint_event(&e, line, sizeof(line), true);
            append_line(config, line);
        }
    }
    for (int bus = 0; bus < amy_global.config.max_buses; ++bus) {
        if (amy_global.bus[bus] == NULL)  continue;
        amy_event e = amy_default_event();
        set_event_for_bus_fx(&e, bus, &amy_global);
        sprint_event(&e, line, sizeof(line), true);
        append_line(config, line);
    }
}

static void load_and_play(const char *load, char *config, int16_t *audio) {
    send(load);
    read_config(config);
    send("i1n60l1Z");
    send("i1n38l1Z");
    for (int i = 0; i < NUM_BLOCKS; ++i)
        memcpy(audio + i * AMY_BLOCK_SIZE * AMY_NCHANS, amy_simple_fill_buffer(),
               AMY_BLOCK_SIZE * AMY_NCHANS * sizeof(int16_t));
}

enum { NUMBERED, DIRECT, NUM_WAYS };

static void test_same_as_builtin(void) {
    printf("every built-in patch loads the same from ROM and as a user patch\n");
    char *rom_config = malloc(CONFIG_LEN), *user_config = malloc(CONFIG_LEN);
    int16_t *rom_audio = malloc(NUM_SAMPLES * sizeof(int16_t));
    int16_t *user_audio = malloc(NUM_SAMPLES * sizeof(int16_t));
    char *message = malloc(CONFIG_LEN);
    char load[64];
    int num_patches = 0, num_silent = 0;
    int config_diffs[NUM_WAYS] = {0, 0}, audio_diffs[NUM_WAYS] = {0, 0};
    for (int patch = 0; patch < NUM_BUILTIN; ++patch) {
        if (patch_commands[patch] == NULL)  continue;
        ++num_patches;
        // The piano's string leaves its size to the ROM table.
        const char *size = (patch == PIANO) ? "in25Z" : "";
        for (int bus = 0; bus < 2; ++bus) {
            restart();
            snprintf(load, sizeof(load), "i1iv2y%dK%dZ", bus, patch);
            load_and_play(load, rom_config, rom_audio);
            bool silent = true;
            for (int i = 0; i < NUM_SAMPLES; ++i)  if (rom_audio[i]) silent = false;
            num_silent += silent;
            for (int way = 0; way < NUM_WAYS; ++way) {
                restart();
                if (way == NUMBERED) {
                    snprintf(message, CONFIG_LEN, "K1024u%s%s", size, patch_commands[patch]);
                    send(message);
                    snprintf(message, CONFIG_LEN, "i1iv2y%dK1024Z", bus);
                } else {
                    snprintf(message, CONFIG_LEN, "i1iv2y%du%s%s", bus, size, patch_commands[patch]);
                }
                load_and_play(message, user_config, user_audio);
                if (strcmp(rom_config, user_config) != 0) {
                    if (config_diffs[way]++ < 3)  printf("    patch %d bus %d way %d: config differs\n", patch, bus, way);
                }
                if (memcmp(rom_audio, user_audio, NUM_SAMPLES * sizeof(int16_t)) != 0) {
                    if (audio_diffs[way]++ < 3)  printf("    patch %d bus %d way %d: audio differs\n", patch, bus, way);
                }
            }
        }
    }
    CHECK(num_patches > 250, "%d patches compared, each on 2 buses", num_patches);
    CHECK(num_silent < num_patches / 10, "and they make sound (%d silent)", num_silent);
    CHECK(config_diffs[NUMBERED] == 0 && audio_diffs[NUMBERED] == 0,
          "stored by number: %d configs and %d renders differ", config_diffs[NUMBERED], audio_diffs[NUMBERED]);
    CHECK(config_diffs[DIRECT] == 0 && audio_diffs[DIRECT] == 0,
          "sent as patch_string: %d configs and %d renders differ", config_diffs[DIRECT], audio_diffs[DIRECT]);
    free(rom_config); free(user_config); free(rom_audio); free(user_audio); free(message);
}

static void check_oscs(const char *patch, int want) {
    char m[256];
    snprintf(m, sizeof(m), "K1024u%s", patch);
    send(m);
    CHECK(memory_patch_oscs[0] == want, "\"%s\" needs %d oscs (%d)", patch, want, memory_patch_oscs[0]);
}

static void test_osc_count(void) {
    printf("the osc count comes from the commands, not from text inside them\n");
    restart();
    check_oscs("w1Z", 1);
    check_oscs("k1Z", 1);
    check_oscs("v0w1Zv3w1Z", 4);
    check_oscs("in6Zv0w1Z", 6);
    check_oscs("iV0.5Zv1w1Z", 2);
    check_oscs("v0w1Zic7,0,0,1,0,i%iv9a%vZi%iv12a%vZZv1w1Z", 2);
    check_oscs("v0w1Zio35,0,0,4,0,v20n60l%vi%iZZ", 1);
    check_oscs("v0w1Zic7Zv2w1Z", 3);
    check_oscs("", 0);
}

static void test_storing_does_nothing(void) {
    printf("storing a patch changes nothing until it is loaded\n");
    restart();
    send("i1iv1in1Z");
    static char before[CONFIG_LEN], after[CONFIG_LEN];
    read_config(before);
    int32_t free_deltas = delta_num_free();
    send("K1024ui1ic7,0,0,1,0,v0a%vZZi1iv3Zv0w1f220Zk1Z");
    amy_event e = amy_default_event();   // and the same for adding to one
    e.patch_number = 1024;
    e.chorus_level = 0.5f;
    e.volume = 0.2f;
    amy_add_event(&e);
    amy_simple_fill_buffer();
    CHECK(e.patch_number == 1024, "the caller's event keeps its patch number");
    read_config(after);
    CHECK(strcmp(before, after) == 0, "synth 1 and the buses are as they were");
    CHECK(delta_num_free() == free_deltas, "and no deltas are held");
}

static void test_append(void) {
    printf("events with a patch number add to the stored patch\n");
    restart();
    send("K1024v0w1a0.00049Z");
    send("K1024v1w7ww2p3Z");
    send("K1024k0.5Z");
    CHECK(memory_patch_oscs[0] == 2, "two oscs (%d)", memory_patch_oscs[0]);
    CHECK(strstr(memory_patch_wire[0], "v0w1a0.00049Z") && strstr(memory_patch_wire[0], "v1w7ww2p3Z"),
          "stored as \"%s\"", memory_patch_wire[0]);
    send("i1iv2y1K1024Z");
    CHECK(amy_global.bus[1]->chorus.level > 0 && amy_global.bus[0]->chorus.level == 0,
          "its chorus is on the synth's bus, not bus 0");
    // Adding after a MIDI mapping must not become part of its template.
    send("K1025uv0w1Zic7,0,0,1,0,v0a%vZ");
    send("K1025v2w3Z");
    CHECK(memory_patch_oscs[1] == 3, "an osc added after a mapping counts (%d)", memory_patch_oscs[1]);
    // The breakpoint flags have no wire form.
    send("K1026v0A0,1,100,0Z");
    CHECK(strcmp(memory_patch_wire[2], "v0A0,1,100,0Z") == 0, "breakpoints store as \"%s\"", memory_patch_wire[2]);
    // Saved synth state goes in the same way, and the synth that loads it
    // still chooses how many voices it wants.
    send("K1027iv4in2Z");
    send("K1027v0w1Z");
    send("K1027v1w2Z");
    send("i2iv6K1027Z");
    CHECK(instrument_get_num_voices(2, NULL) == 6, "6 voices asked for, 6 made (%d)", instrument_get_num_voices(2, NULL));
}

static bool all_voices_have(uint8_t synth, int rel_osc, int wave) {
    uint16_t voices[MAX_VOICES_PER_INSTRUMENT];
    int num_voices = instrument_get_num_voices(synth, voices);
    for (int v = 0; v < num_voices; ++v) {
        amy_event e = amy_default_event();
        set_event_for_osc(voice_to_base_osc[voices[v]], rel_osc, &e);
        if (e.wave != wave)  return false;
    }
    return num_voices > 0;
}

static void test_voice_count_in_patch(void) {
    printf("a patch can lower its synth's voice count, but not raise it\n");
    restart();
    send("K1024uiv3in2Zv0w1Zv1w2Z");
    int want[] = {1, 2, 3, 3, 3};
    for (int asked = 1; asked <= 5; ++asked) {
        char m[64];
        snprintf(m, sizeof(m), "i1iv0Zi1iv%dK1024Z", asked);
        send(m);
        int got = instrument_get_num_voices(1, NULL);
        CHECK(got == want[asked - 1] && all_voices_have(1, 0, 1) && all_voices_have(1, 1, 2),
              "asked for %d: %d voices, all configured", asked, got);
    }
    // The rebuilt voices are not the ones the load started with.
    send("i1iv0Zi3iv1in1Zi1iv5in1Zi3iv0Zi1iv5K1024Z");
    CHECK(instrument_get_num_voices(1, NULL) == 3 && all_voices_have(1, 0, 1) && all_voices_have(1, 1, 2),
          "and when the synth moves to other voices");
    send("K1025uiv0Zv0w1Z");
    send("i2iv2K1025Z");
    CHECK(instrument_get_num_voices(2, NULL) == 2 && all_voices_have(2, 0, 1), "iv0 can't delete the synth loading it");
}

static void test_patch_naming_patches(void) {
    printf("a patch that names a patch, even itself, loads and stops\n");
    restart();
    send("K1024uv0w1Zi1K1024Zi1iv1K1024ZK1024v5w1Z");
    send("i1iv2K1024Z");
    CHECK(all_voices_have(1, 0, 1), "loaded");
    CHECK(strstr(memory_patch_wire[0], "ZZ") == NULL, "and did not add to itself");
    // The string being read is replaced by the string being read.
    send("K1025uv0w2ZK1025uv0w3Z");
    send("i2iv2K1025Z");
    CHECK(all_voices_have(2, 0, 2), "a patch that re-stores itself loads what it was");
}

static void test_explicit_bus(void) {
    printf("a patch that names a bus sets that bus and leaves the synth on its own\n");
    restart();
    send("K1024uv0w1Zy0k0.5Z");
    send("i1iv1y1K1024Z");
    CHECK(amy_global.bus[0]->chorus.level > 0 && amy_global.bus[1]->chorus.level == 0, "bus 0 has the chorus");
    CHECK(instrument_get_bus(1) == 1, "synth 1 is still on bus 1 (%d)", instrument_get_bus(1));
}

// AMY calls these; the test binary has to provide them.
void delay_ms(uint32_t ms) { (void)ms; }

int main(void) {
    test_same_as_builtin();
    test_osc_count();
    test_storing_does_nothing();
    test_append();
    test_voice_count_in_patch();
    test_patch_naming_patches();
    test_explicit_bus();

    if (failures) { printf("%d FAILURES\n", failures); return 1; }
    printf("all ok\n");
    return 0;
}
