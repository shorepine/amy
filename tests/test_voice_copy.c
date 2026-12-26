// Tests that a patch load gives every voice of a synth the same oscs.
//
// A load parses the patch for the first voice only, then copies that voice's
// oscs to the others with one CLONE_OSC delta each. A copy has to be what
// parsing the patch again would have made: its references to other oscs moved
// to its own voice, its own envelopes and distortion, and no note in progress.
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

extern uint16_t *voice_to_base_osc;
extern int instrument_get_num_voices(int instrument_number, uint16_t *amy_voices);
extern int num_oscs_for_voice(uint16_t voice);
extern void play_delta(struct delta *d);

void delay_ms(uint32_t ms) { (void)ms; }

static void add(const char *m) { amy_add_message((char *)m); }
static void blocks(int n) { while (n-- > 0) amy_simple_fill_buffer(); }

static void start_clean(void) {
    blocks(2);
    add("S8192Z");
    blocks(2);
}

static int base_of(int synth_num, int voice) {
    uint16_t voices[MAX_VOICES_PER_INSTRUMENT];
    if (voice >= instrument_get_num_voices(synth_num, voices)) return -1;
    return AMY_IS_SET(voice_to_base_osc[voices[voice]]) ? voice_to_base_osc[voices[voice]] : -1;
}

static int voice_size(int synth_num) {
    uint16_t voices[MAX_VOICES_PER_INSTRUMENT];
    return instrument_get_num_voices(synth_num, voices) > 0 ? num_oscs_for_voice(voices[0]) : 0;
}

// The name of the first thing that differs between two oscs, or NULL. The
// whole struct is compared, so a field added to synthinfo is covered too.
static const char *osc_difference(int a, int base_a, int b, int base_b) {
    if (synth[a] == NULL || synth[b] == NULL)
        return synth[a] == synth[b] ? NULL : "allocation";
    struct synthinfo x, y;
    memcpy(&x, synth[a], sizeof(x));
    memcpy(&y, synth[b], sizeof(y));
    if (x.osc != a || y.osc != b) return "osc";
    x.osc = y.osc = 0;
    for (int s = 0; s < MAX_BREAKPOINT_SETS; ++s) {
        if (x.breakpoint_times[s] == y.breakpoint_times[s]) return "shared breakpoints";
        int n = MAX(x.max_num_breakpoints[s], y.max_num_breakpoints[s]);
        for (int i = 0; i < n; ++i) {
            uint32_t tx, ty;
            float vx, vy;
            AMY_UNSET(tx); AMY_UNSET(ty); AMY_UNSET(vx); AMY_UNSET(vy);
            if (i < x.max_num_breakpoints[s]) { tx = x.breakpoint_times[s][i]; vx = x.breakpoint_values[s][i]; }
            if (i < y.max_num_breakpoints[s]) { ty = y.breakpoint_times[s][i]; vy = y.breakpoint_values[s][i]; }
            if (tx != ty || memcmp(&vx, &vy, sizeof(vx))) return "breakpoints";
        }
        x.breakpoint_times[s] = y.breakpoint_times[s] = NULL;
        x.breakpoint_values[s] = y.breakpoint_values[s] = NULL;
        x.max_num_breakpoints[s] = y.max_num_breakpoints[s] = 0;
    }
    if ((x.dist == NULL) != (y.dist == NULL)) return "dist allocation";
    if (x.dist != NULL) {
        if (x.dist == y.dist) return "shared dist";
        if (memcmp(x.dist, y.dist, sizeof(*x.dist))) return "dist";
        x.dist = y.dist = NULL;
    }
    // From here, osc numbers relative to the voice.
    if (AMY_IS_SET(x.chained_osc)) x.chained_osc -= base_a;
    if (AMY_IS_SET(y.chained_osc)) y.chained_osc -= base_b;
    if (x.chained_osc != y.chained_osc) return "chained_osc";
    for (int i = 0; i < NUM_MOD_SOURCES; ++i) {
        if (AMY_IS_SET(x.mod_source[i])) x.mod_source[i] -= base_a;
        if (AMY_IS_SET(y.mod_source[i])) y.mod_source[i] -= base_b;
        if (x.mod_source[i] != y.mod_source[i]) return "mod_source";
    }
    if (x.wave_kind != y.wave_kind) return "wave_kind";
    if (x.wave_kind == WAVE_KIND_ALGO) {
        for (int i = 0; i < MAX_ALGO_OPS; ++i) {
            if (AMY_IS_SET(x.algo_source[i])) x.algo_source[i] -= base_a;
            if (AMY_IS_SET(y.algo_source[i])) y.algo_source[i] -= base_b;
            if (x.algo_source[i] != y.algo_source[i]) return "algo_source";
        }
    } else if (x.wave_kind == WAVE_KIND_NONE) {
        // Nothing reads the union.
        memset(&x.algorithm, 0, offsetof(struct synthinfo, terminate_on_silence) - offsetof(struct synthinfo, algorithm));
        memset(&y.algorithm, 0, offsetof(struct synthinfo, terminate_on_silence) - offsetof(struct synthinfo, algorithm));
    }
    if (x.role != y.role) return "role";
    if (x.lut != y.lut) return "lut";
    if (memcmp(&x, &y, sizeof(x))) {
        static char where[40];
        size_t i = 0;
        while (((uint8_t *)&x)[i] == ((uint8_t *)&y)[i]) ++i;
        snprintf(where, sizeof(where), "byte %d of synthinfo", (int)i);
        return where;
    }
    return NULL;
}

// NULL if every voice of the synth matches its first.
static const char *voices_difference(int synth_num, int num_voices) {
    static char what[100];
    int base = base_of(synth_num, 0), size = voice_size(synth_num);
    if (base < 0 || size < 1) return "no first voice";
    for (int v = 1; v < num_voices; ++v) {
        int other = base_of(synth_num, v);
        if (other < 0) return "a voice is missing";
        for (int i = 0; i < size; ++i) {
            const char *d = osc_difference(base + i, base, other + i, other);
            if (d != NULL) {
                snprintf(what, sizeof(what), "voice %d osc %d: %s", v, i, d);
                return what;
            }
        }
    }
    return NULL;
}

static void check_voices(int synth_num, int num_voices, const char *what) {
    const char *d = voices_difference(synth_num, num_voices);
    CHECK(d == NULL, "%s%s%s", what, d ? ": " : "", d ? d : "");
}

static void test_built_in_patches(void) {
    printf("every built-in patch gives its voices the same oscs\n");
    int bad = 0, tried = 0;
    for (int p = 0; p < 391; ++p) {
        char m[32];
        start_clean();
        snprintf(m, sizeof(m), "i3iv3K%dZ", p);
        add(m);
        amy_settle_deltas();
        int n = instrument_get_num_voices(3, NULL);
        if (n < 2) continue;  // the drum kits have one voice
        ++tried;
        const char *d = voices_difference(3, n);
        if (d != NULL && bad++ < 5) printf("       patch %d %s\n", p, d);
    }
    CHECK(bad == 0 && tried > 200, "%d patches, %d with a difference", tried, bad);
}

static void store_unusual_patch(void) {
    // Distortion, unison with random phases, a chain, two modulators, one of
    // them modulated itself, a long envelope, a Karplus-Strong osc, a bus.
    add("K1041uv0w1c1L2A0,1,10,.9,20,.8,30,.7,40,.6,50,.5,60,.4,70,.3,80,.2,90,.1,100,0y1Z");
    add("K1041v1w6Z");
    add("K1041v2w4f3L3Z");
    add("K1041v3w0f.2P.25Z");
    amy_event e = amy_default_event();
    e.patch_number = 1041;
    e.osc = 0;
    e.dist_clip = 1;
    e.dist_drive_coefs[COEF_CONST] = 3.0f;
    e.unison_count = 4;
    e.unison_spacing = 0.01f;
    amy_add_event(&e);
}

static void test_settings_no_built_in_patch_uses(void) {
    printf("the settings the built-in patches do not use are copied too\n");
    start_clean();
    store_unusual_patch();
    add("i3iv4K1041Z");
    amy_settle_deltas();
    int base = base_of(3, 0);
    CHECK(base >= 0 && synth[base] != NULL && synth[base]->dist != NULL && synth[base]->unison_count == 4
          && AMY_IS_SET(synth[base]->chained_osc) && AMY_IS_SET(synth[base]->mod_source[0]),
          "the first voice has them");
    check_voices(3, 4, "so do the rest");
}

static void test_copies_are_independent(void) {
    printf("changing a copied voice leaves the others alone\n");
    int a = base_of(3, 0), b = base_of(3, 1);
    float old_drive = synth[a]->dist->logdrive_coefs[COEF_CONST];
    uint32_t old_time = synth[a]->breakpoint_times[0][1];
    amy_event e = amy_default_event();
    e.osc = b;
    e.dist_drive_coefs[COEF_CONST] = 9.0f;
    e.eg0_times[0] = 0;  // AMY takes the rest only if this is set
    e.eg0_times[1] = 777;
    amy_add_event(&e);
    amy_settle_deltas();
    CHECK(synth[b]->breakpoint_times[0][1] == ms_to_samples(777)
          && synth[b]->dist->logdrive_coefs[COEF_CONST] != old_drive, "the copy changed");
    CHECK(synth[a]->breakpoint_times[0][1] == old_time
          && synth[a]->dist->logdrive_coefs[COEF_CONST] == old_drive, "the first voice did not");
}

// Hash of 60 blocks of a note on one voice of a freshly loaded patch.
static uint32_t sound_of_voice(const char *load, int voice, bool *silent) {
    start_clean();
    store_unusual_patch();
    add(load);
    add("k0Z");  // The chorus delay line remembers the run before.
    blocks(1);
    int base = base_of(3, voice), size = voice_size(3);
    for (int i = 0; i < size; ++i) {
        amy_event e = amy_default_event();
        e.osc = base + i;
        e.midi_note = 57;
        e.velocity = 0.8f;
        amy_add_event(&e);
    }
    uint32_t h = 2166136261u;
    *silent = true;
    for (int b = 0; b < 60; ++b) {
        int16_t *out = amy_simple_fill_buffer();
        for (int i = 0; i < AMY_BLOCK_SIZE * AMY_NCHANS; ++i) {
            if (out[i] != 0) *silent = false;
            h = (h ^ (uint16_t)out[i]) * 16777619u;
        }
    }
    return h;
}

static void test_copies_sound_the_same(void) {
    printf("a copied voice sounds exactly like the first\n");
    static const char *loads[] = { "i3iv3K0Z", "i3iv3K20Z", "i3iv3K128Z", "i3iv3K200Z", "i3iv3K256Z", "i3iv3K1041Z" };
    for (size_t i = 0; i < sizeof(loads) / sizeof(loads[0]); ++i) {
        bool silent_first, silent_last;
        uint32_t first = sound_of_voice(loads[i], 0, &silent_first);
        uint32_t last = sound_of_voice(loads[i], 2, &silent_last);
        CHECK(first == last && !silent_first && !silent_last, "%s", loads[i]);
    }
}

static void test_copy_of_a_playing_voice(void) {
    printf("a copy of a voice that has started playing is not playing\n");
    start_clean();
    add("i3iv2K0Z");
    blocks(1);
    int a = base_of(3, 0), b = base_of(3, 1), n = voice_size(3);
    add("i3n60l1Z");
    blocks(20);
    bool a_plays = false, b_plays = false;
    for (int i = 0; i < n; ++i) {
        a_plays |= synth[a + i] != NULL && synth[a + i]->status == SYNTH_AUDIBLE;
        b_plays |= synth[b + i] != NULL && synth[b + i]->status == SYNTH_AUDIBLE;
    }
    if (b_plays) { int t = a; a = b; b = t; a_plays = true; }
    struct delta d = { .param = CLONE_OSC, .osc = b, .data.i = a | ((uint32_t)n << 16) };
    play_delta(&d);
    bool clean = true;
    for (int i = 0; i < n; ++i)
        clean = clean && (synth[b + i] == NULL || (synth[b + i]->status == SYNTH_OFF && synth[b + i]->velocity == 0
                          && AMY_IS_UNSET(synth[b + i]->midi_note)));
    CHECK(a_plays && clean, "no note, velocity or sound");
    bool still = false;
    for (int i = 0; i < n; ++i) still |= synth[a + i] != NULL && synth[a + i]->status == SYNTH_AUDIBLE;
    CHECK(still, "and the first still is");
}

static void test_strings_that_do_more(void) {
    printf("a patch string that does more than set up oscs still reaches every voice\n");
    start_clean();
    add("K1042uv0w1n60l1Z");
    add("i3iv3K1042Z");
    amy_settle_deltas();
    int sounding = 0;
    for (int v = 0; v < 3; ++v) {
        int b = base_of(3, v);
        sounding += b >= 0 && synth[b] != NULL && synth[b]->status == SYNTH_AUDIBLE;
    }
    CHECK(sounding == 3, "a note in the string plays on all 3 voices (%d)", sounding);
}

static void test_growing_a_synth(void) {
    printf("a synth keeps its edits in every voice when it grows\n");
    start_clean();
    add("i3iv2K128Z");
    add("i3v0F1234Z");
    blocks(2);
    add("i3iv5Z");
    amy_settle_deltas();
    check_voices(3, 5, "5 voices match");
}

static int num_queued(void) {
    amy_collect_deltas();
    return amy_global.delta_qsize;
}

static void test_number_of_deltas(void) {
    printf("more voices add few deltas\n");
    start_clean();
    int before = num_queued();
    add("i3iv1K128Z");
    int one = num_queued() - before;
    start_clean();
    before = num_queued();
    add("i3iv11K128Z");
    int eleven = num_queued() - before;
    int extra = (eleven - one) / 10;
    // A reset and the synth's bus for each osc, and the copy.
    int most = 2 * voice_size(3) + 2;
    CHECK(extra <= most, "1 voice: %d, 11 voices: %d, so %d for each more (limit %d)", one, eleven, extra, most);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    amy_config_t c = amy_default_config();
    c.features.startup_bleep = 0;
    c.features.default_synths = 0;
    amy_start(c);

    test_built_in_patches();
    test_settings_no_built_in_patch_uses();
    test_copies_are_independent();
    test_copies_sound_the_same();
    test_copy_of_a_playing_voice();
    test_strings_that_do_more();
    test_growing_a_synth();
    test_number_of_deltas();

    amy_stop();
    if (failures) { printf("%d FAILURES\n", failures); return 1; }
    printf("all ok\n");
    return 0;
}
