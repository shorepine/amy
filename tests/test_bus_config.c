// Tests for the runtime bus count (amy_config.max_buses) and bus range checks.
//
// The bus count used to be a compile-time 4; it's now amy_config.max_buses,
// with no compile-time ceiling at all -- every bus-indexed table is allocated
// from it, and a bus-directed delta names its bus in the uint16_t delta.osc.
// Three things are worth pinning down, none of which the audio-rendering
// suite can see:
//
//  - the configured count is honored, including counts far past any ceiling
//    AMY used to have;
//  - a bus number outside the configured range is refused. Bus numbers come
//    in unchecked from the API and the wire protocol ('y9' is an atoi), and
//    every one of them subscripts amy_global.bus[] and fbl[], so before the
//    range check "y9" on a 4-bus build wrote off the end of both;
//  - volume ("bus=N, volume=X", "yNVX" on the wire) lands on the addressed
//    bus, since a VOLUME delta now names its bus in delta.osc;
//  - a bus joins when the delta that first touches it plays, so between blocks:
//    highest_bus is read in several loops of a block, and by the host's bus
//    hook, and they have to agree.
//
// Build/run with `make ctest`.

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include "amy.h"

static int failures = 0;
extern uint16_t *voice_to_base_osc;   // patches.c

#define CHECK(cond, fmt, ...) do {                                        \
    if (cond) { printf("  ok   " fmt "\n", ##__VA_ARGS__); }              \
    else { printf("  FAIL " fmt "\n", ##__VA_ARGS__); failures++; }       \
} while (0)

static void restart_with_buses(int max_buses) {
    amy_stop();
    amy_config_t c = amy_default_config();
    c.features.startup_bleep = 0;
    c.max_buses = max_buses;
    amy_start(c);
}

static void render_a_bit(void) {
    for (int i = 0; i < 64; ++i) amy_simple_fill_buffer();
}

// Park an osc on a bus and see where it actually landed.
static int osc_bus_after_send(int osc, int bus) {
    amy_event e = amy_default_event();
    e.osc = osc;
    e.bus = bus;
    e.wave = SINE;
    e.velocity = 1.0f;
    e.midi_note = 60;
    amy_add_event(&e);
    amy_execute_deltas();
    return synth[osc] == NULL ? -1 : synth[osc]->bus;
}

#define LOTS_OF_BUSES 300   // Well past the 33 the old param ids could express.

static void test_config_is_honored(void) {
    printf("max_buses is honored, with no compile-time ceiling\n");

    restart_with_buses(AMY_DEFAULT_NUM_BUSES);
    CHECK(amy_global.config.max_buses == AMY_DEFAULT_NUM_BUSES,
          "the default is %d buses", AMY_DEFAULT_NUM_BUSES);

    restart_with_buses(1);
    CHECK(amy_global.config.max_buses == 1, "max_buses = 1 is taken as-is");

    // The point of the exercise: a count no compile-time constant allows for.
    restart_with_buses(LOTS_OF_BUSES);
    CHECK(amy_global.config.max_buses == LOTS_OF_BUSES, "max_buses = %d is taken as-is", LOTS_OF_BUSES);
    for (int bus = 0; bus < LOTS_OF_BUSES; ++bus)
        if (amy_global.bus[bus] == NULL) {
            CHECK(false, "bus %d state is allocated", bus);
            break;
        }
    CHECK(amy_global.bus[LOTS_OF_BUSES - 1] != NULL,
          "every one of %d bus states is allocated", LOTS_OF_BUSES);

    // A hand-rolled config that never set the field still gets a working AMY.
    restart_with_buses(0);
    CHECK(amy_global.config.max_buses == AMY_DEFAULT_NUM_BUSES,
          "0 (e.g. a config not built from amy_default_config) falls back to the default");
}

// Volume is a scalar addressed at a bus ("bus=N, volume=X"); the delta
// carries the bus in delta.osc, so this is where a mixup in that plumbing
// would show up.
static void test_volume_per_bus(void) {
    restart_with_buses(4);
    printf("volume lands on the addressed bus\n");

    amy_add_message("V0.25Z");  // No bus given: the default bus, 0.
    amy_add_message("y2V0.5Z");
    amy_execute_deltas();
    CHECK(amy_global.volume[0] == 0.25f, "V with no bus set volume[0] (%.2f)", amy_global.volume[0]);
    CHECK(amy_global.volume[2] == 0.5f, "V from bus 2 set volume[2] (%.2f)", amy_global.volume[2]);
    CHECK(amy_global.volume[1] == 1.0f, "...and left volume[1] alone (%.2f)", amy_global.volume[1]);

    // A volume on a high bus: every bus is reachable this way.
    restart_with_buses(LOTS_OF_BUSES);
    amy_add_message("y250V0.6Z");
    amy_execute_deltas();
    CHECK(amy_global.volume[250] == 0.6f, "bus 250 took its volume (%.2f)", amy_global.volume[250]);
    render_a_bit();
    CHECK(amy_get_oom_count() == 0, "no allocation failures");
}

static void test_bus_range_is_enforced(void) {
    restart_with_buses(2);
    printf("bus numbers are range-checked (max_buses = %d)\n", amy_global.config.max_buses);

    CHECK(osc_bus_after_send(0, 0) == 0, "osc on bus 0 stays on bus 0");
    CHECK(osc_bus_after_send(1, 1) == 1, "osc on bus 1 stays on bus 1");
    // Bus 2 is one past the end of every table allocated for this config.
    CHECK(osc_bus_after_send(2, 2) == AMY_DEFAULT_BUS,
          "osc on out-of-range bus 2 falls back to bus %d", AMY_DEFAULT_BUS);
    CHECK(osc_bus_after_send(3, 9999) == AMY_DEFAULT_BUS,
          "osc on a far-out bus falls back to bus %d", AMY_DEFAULT_BUS);

    // Same over the wire, which is how a bad bus number usually arrives.
    amy_add_message("v4y9w0n64l1Z");
    amy_execute_deltas();
    CHECK(synth[4] != NULL && synth[4]->bus == AMY_DEFAULT_BUS,
          "wire 'y9' falls back to bus %d", AMY_DEFAULT_BUS);

    // Bus-directed FX for a bus that doesn't exist must not write through a
    // null bus_state pointer. Rendering afterwards proves nothing tripped.
    amy_add_message("y5h1Z");   // reverb on bus 5
    amy_add_message("y5M0.5Z"); // echo on bus 5
    amy_execute_deltas();
    render_a_bit();
    CHECK(amy_global.highest_bus < amy_global.config.max_buses,
          "highest_bus (%d) stays inside the configured range", amy_global.highest_bus);

    // An instrument's bus is stored and read back later to index the bus
    // tables (set_event_for_bus_fx), so it gets checked on the way in too --
    // both when the instrument is created and when its bus is changed.
    amy_event e = amy_default_event();
    e.synth = 1;
    e.num_voices = 2;
    e.patch_number = 0;
    e.bus = 6;                    // new synth 1, on a bus that doesn't exist
    amy_add_event(&e);
    amy_execute_deltas();
    CHECK(instrument_get_bus(1) == AMY_DEFAULT_BUS,
          "a synth created on out-of-range bus 6 gets bus %d", AMY_DEFAULT_BUS);
    e = amy_default_event();
    e.synth = 1;
    e.bus = 7;                    // ...and move it to another one
    amy_add_event(&e);
    amy_execute_deltas();
    CHECK(instrument_get_bus(1) == AMY_DEFAULT_BUS,
          "moving that synth to out-of-range bus 7 leaves it on bus %d", AMY_DEFAULT_BUS);
    render_a_bit();
}

// Every configured bus has to survive a real render with its FX switched on:
// this is what would fall over if the per-bus tables and the allocation loops
// ever disagreed about how many buses there are.
static void test_all_buses_render(void) {
    restart_with_buses(64);
    printf("all %d buses render with FX on\n", amy_global.config.max_buses);

    for (int bus = 0; bus < amy_global.config.max_buses; ++bus) {
        char msg[128];
        snprintf(msg, sizeof(msg), "v%dy%dw0n%dl1Z", bus, bus, 60 + bus);
        amy_add_message(msg);
        snprintf(msg, sizeof(msg), "y%dh0.5k0.5M0.3Z", bus);  // reverb, chorus, echo
        amy_add_message(msg);
    }
    amy_execute_deltas();
    render_a_bit();

    CHECK(amy_global.highest_bus == amy_global.config.max_buses - 1,
          "highest_bus reached the top bus (%d)", amy_global.config.max_buses - 1);
    for (int bus = 0; bus < amy_global.config.max_buses; ++bus)
        CHECK(amy_global.bus[bus]->reverb.level > 0, "bus %d kept its reverb", bus);
    CHECK(amy_get_oom_count() == 0, "no allocation failures");
}

static int oscs_on_bus(int bus) {
    int n = 0;
    for (int i = 0; i < amy_global.config.max_oscs; ++i)
        if (synth[i] != NULL && synth[i]->bus == bus) ++n;
    return n;
}

// Loading a patch rebuilds the voices' oscs, and it used to rebuild them
// on bus 0: a patch change that didn't re-state the bus dropped the synth
// out of its own mix and into everybody's FX -- reported from Tulip as a
// drum machine picking up its neighbour's chorus after a sample change.
static void test_repatch_keeps_bus(void) {
    restart_with_buses(4);
    printf("a re-patch keeps the synth on its bus\n");

    amy_event e = amy_default_event();
    e.synth = 5;
    e.num_voices = 1;
    e.patch_number = 2;      // Juno Trumpet: k0, keeps chorus out of this
    e.bus = 2;
    amy_add_event(&e);
    amy_execute_deltas();
    CHECK(instrument_get_bus(5) == 2, "setup put synth 5 on bus 2");
    int before = oscs_on_bus(2);
    CHECK(before > 0, "its oscs render into bus 2 (%d there)", before);

    e = amy_default_event();
    e.synth = 5;
    e.patch_number = 3;      // the re-patch: no bus named
    amy_add_event(&e);
    amy_execute_deltas();
    CHECK(instrument_get_bus(5) == 2, "re-patch kept the instrument's bus");
    int after = oscs_on_bus(2);
    CHECK(after > 0, "...and its rebuilt oscs (%d on bus 2)", after);
    render_a_bit();
    CHECK(amy_get_oom_count() == 0, "no allocation failures");
}

// A patch's own FX settings (a Juno patch's chorus, "k1" in its string --
// 127 of the ROM Juno patches carry one) belong to the synth being loaded.
// They used to fall to bus 0, since the 'v' messages carrying them have no
// synth attached: chorus configured on a bus the loading synth isn't on
// colours whoever IS there and leaves the patch itself dry.
static void test_patch_fx_on_synth_bus(void) {
    restart_with_buses(4);
    printf("a patch's chorus lands on the loading synth's bus\n");

    SAMPLE bus0_before = amy_global.bus[0]->chorus.level;
    amy_event e = amy_default_event();
    e.synth = 5;
    e.num_voices = 1;
    e.patch_number = 0;      // Juno Brass Set 1 carries "k1"
    e.bus = 2;
    amy_add_event(&e);
    amy_execute_deltas();
    CHECK(amy_global.bus[2]->chorus.level > 0,
          "bus 2 chorus is on (level %.2f)",
          S2F(amy_global.bus[2]->chorus.level));
    CHECK(amy_global.bus[0]->chorus.level == bus0_before,
          "bus 0 chorus untouched");
    render_a_bit();
    CHECK(amy_get_oom_count() == 0, "no allocation failures");
}

// A user patch is copied into each voice with the voice's base osc added to
// delta.osc.  In a bus setting delta.osc is the bus, so the patch's volume and
// chorus used to land on bus + base osc as well.
static void test_user_patch_fx_bus(void) {
    amy_stop();
    amy_config_t c = amy_default_config();
    c.features.startup_bleep = 0;
    c.max_buses = 4;
    c.platform.multicore = 0;   // packs voices from osc 0, where base oscs look like buses
    amy_start(c);
    printf("a user patch's bus settings stay on their bus\n");

    amy_add_message("K1030uv0w0Zk0.5V0.3Z");
    amy_add_message("i1iv4K1030Z");
    render_a_bit();
    CHECK(amy_global.bus[0]->chorus.level > 0 && amy_global.volume[0] == 0.3f,
          "bus 0 has the patch's chorus and volume (%.2f)", amy_global.volume[0]);
    for (int bus = 1; bus < 4; ++bus)
        CHECK(amy_global.bus[bus]->chorus.level == 0 && amy_global.volume[bus] == 1.0f,
              "bus %d has neither (volume %.2f)", bus, amy_global.volume[bus]);
    CHECK(amy_global.highest_bus == 0, "and only bus 0 is processed (%d)", amy_global.highest_bus);

    amy_add_message("K1031uv0w0Zy2k0.5Z");
    amy_add_message("i2iv2K1031Z");
    render_a_bit();
    CHECK(amy_global.bus[2]->chorus.level > 0 && amy_global.bus[1]->chorus.level == 0,
          "a patch that names bus 2 sets bus 2");
    CHECK(voice_to_base_osc[5] - voice_to_base_osc[4] == 1, "and its voices have one osc each (%d)",
          voice_to_base_osc[5] - voice_to_base_osc[4]);
}

static int bus_calls;            // calls of bus_hook in the block
static int highest_seen;         // highest_bus at the last of them
static bool add_note_in_walk;

// Stands in for a thread adding events while the render walks the buses.
static void bus_hook(uint16_t bus, SAMPLE *buf, uint16_t len) {
    (void)buf; (void)len;
    bus_calls++;
    if (bus == 0 && add_note_in_walk) {
        add_note_in_walk = false;
        amy_add_message("y3V0.1Z");
        amy_add_message("v1y3w0f1000l1Z");
    }
    highest_seen = amy_global.highest_bus;
}

static int block_peak(void) {
    bus_calls = 0;
    int16_t *out = amy_simple_fill_buffer();
    int peak = 0;
    for (int i = 0; i < AMY_BLOCK_SIZE * AMY_NCHANS; ++i)
        if (abs(out[i]) > peak) peak = abs(out[i]);
    return peak;
}

static void restart_with_hook(void) {
    amy_stop();
    amy_config_t c = amy_default_config();
    c.features.startup_bleep = 0;
    c.amy_external_bus_postprocess_hook = bus_hook;
    amy_start(c);
}

static void test_bus_joins_between_blocks(void) {
    restart_with_hook();
    printf("a bus first touched during a block joins at the next one\n");

    block_peak();
    add_note_in_walk = true;
    int peak = block_peak();
    CHECK(bus_calls == 1 && highest_seen == 0, "the block keeps its one bus (%d calls, highest_bus %d)",
          bus_calls, highest_seen);
    CHECK(peak == 0, "and is silent (peak %d)", peak);
    int first = block_peak();
    CHECK(bus_calls == 4 && highest_seen == 3, "the next one has four (%d calls, highest_bus %d)",
          bus_calls, highest_seen);
    // Mixed at volume 1 before, the bus would ramp down to 0.1 across this block.
    block_peak();
    int steady = block_peak();
    CHECK(first > 0 && first <= steady + steady / 10, "the note starts at its bus's volume (peak %d, then %d)",
          first, steady);
}

static void test_bus_joins_when_its_delta_plays(void) {
    restart_with_hook();
    printf("a bus joins when its delta plays\n");

    amy_add_message("v0w0f1000l1Z");
    block_peak();
    amy_event e = amy_default_event();
    e.time = amy_sysclock() + 100;
    e.osc = 0;
    e.bus = 3;
    amy_add_event(&e);
    int blocks = 0, silent = 0;
    do {
        if (block_peak() < 1000) silent++;
    } while (bus_calls == 1 && ++blocks < 1000);
    int ms = blocks * AMY_BLOCK_SIZE * 1000 / AMY_SAMPLE_RATE;
    CHECK(ms > 80 && ms < 120, "an osc's move in 100 ms adds the bus after %d ms", ms);
    CHECK(synth[0]->bus == 3 && bus_calls == 4, "the osc is on bus 3 and four buses are processed (%d)", bus_calls);
    CHECK(silent == 0, "the osc is heard in every block (%d silent)", silent);

    // Every kind of bus setting brings its bus in.
    const char *settings[] = {"V0.5", "x3,0,0", "x,3,0", "x,,3", "M0.3", "k0.5", "h0.5", "GC1", "GM0.5", "Gf200"};
    for (size_t i = 0; i < sizeof(settings) / sizeof(settings[0]); ++i) {
        restart_with_hook();
        char msg[32];
        snprintf(msg, sizeof(msg), "y2%sZ", settings[i]);
        amy_add_message(msg);
        block_peak();
        CHECK(bus_calls == 3, "'y2%s' brings in bus 2 (%d buses)", settings[i], bus_calls);
    }
}

// examples.c calls this; the platform normally provides it.
void delay_ms(uint32_t ms) { (void)ms; }

int main(void) {
    amy_config_t c = amy_default_config();
    c.features.startup_bleep = 0;
    amy_start(c);

    test_config_is_honored();
    test_volume_per_bus();
    test_bus_range_is_enforced();
    test_all_buses_render();
    test_repatch_keeps_bus();
    test_patch_fx_on_synth_bus();
    test_user_patch_fx_bus();
    test_bus_joins_between_blocks();
    test_bus_joins_when_its_delta_plays();

    if (failures) {
        printf("\n%d check(s) FAILED\n", failures);
        return 1;
    }
    printf("\nall bus config checks passed\n");
    return 0;
}
