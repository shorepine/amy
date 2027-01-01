// Tests the hooks that let a host take over wire commands and run code of
// its own inside AMY: claim a message, claim a 'z' command, block start,
// reset, SPSS sysex, MIDI realtime.
//
// Build/run with `make ctest`.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "amy.h"
#include "amy_midi.h"

// The platform hook the test binary has to supply.
void delay_ms(uint32_t ms) { (void)ms; }

static int failures = 0;

#define CHECK(cond, fmt, ...) do {                                        \
    if (cond) { printf("  ok   " fmt "\n", ##__VA_ARGS__); }              \
    else { printf("  FAIL " fmt "\n", ##__VA_ARGS__); failures++; }       \
} while (0)

extern void set_event_for_osc(int base_osc, int rel_osc, struct amy_event *event);
extern uint8_t *sysex_buffer;

#define MS_PER_BLOCK ((AMY_BLOCK_SIZE * 1000.0f) / AMY_SAMPLE_RATE)

static void wire(const char *m) {
    char buf[256];
    snprintf(buf, sizeof(buf), "%s", m);
    amy_add_message(buf);
}

static void render_ms(int ms) {
    int blocks = (int)(ms / MS_PER_BLOCK) + 1;
    for (int i = 0; i < blocks; ++i)  amy_simple_fill_buffer();
}

// An osc's wave as the readout reports it: -1 while still the default.
static int osc_wave(int osc) {
    amy_event e;
    amy_clear_event(&e);
    set_event_for_osc(osc, 0, &e);
    return AMY_IS_SET(e.wave) ? (int)e.wave : -1;
}

static void restart(amy_config_t c) {
    amy_stop();
    c.features.startup_bleep = 0;
    amy_start(c);
    amy_simple_fill_buffer();
}

static int message_hook_calls, block_start_calls, realtime_calls, sysex_calls, zcmd_calls;
static char last_message[64], last_zcmd[64];
static uint8_t last_realtime, last_sysex[16];
static uint16_t last_sysex_len;
static bool add_in_block_start;

static bool message_hook(char *message, bool from_sysex) {
    (void)from_sysex;
    if (message[0] != 'H') return false;   // a host sequencer's command
    ++message_hook_calls;
    snprintf(last_message, sizeof(last_message), "%s", message);
    return true;
}

static int reset_hook_calls;
static uint32_t reset_hook_flags_seen;
static void reset_hook(uint32_t flags) {
    ++reset_hook_calls;
    reset_hook_flags_seen = flags;
}

static int zy_calls, zy_value = -1;
static uint16_t zcmd_hook(char *arg) {
    if (arg[0] == 'Y') {   // one of AMY's own: the host takes it first
        ++zy_calls;
        zy_value = arg[1] - '0';
        return 2;
    }
    if (arg[0] != 'B') return 0;
    ++zcmd_calls;
    snprintf(last_zcmd, sizeof(last_zcmd), "%s", arg);
    return 2;   // the letter and one digit
}

static uint64_t block_start_time;
static void block_start_hook(uint64_t sample_time) {
    ++block_start_calls;
    block_start_time = sample_time;
    if (add_in_block_start) {
        add_in_block_start = false;
        char m[32];
        snprintf(m, sizeof(m), "v2w%dZ", SAW_UP);
        amy_add_message(m);
    }
}

static bool sysex_hook(uint8_t *payload, uint16_t len, uint8_t port) {
    (void)port;
    if (len < 2 || payload[0] != 'z' || payload[1] != 'I') return false;
    ++sysex_calls;
    last_sysex_len = len;
    memcpy(last_sysex, payload, len < sizeof(last_sysex) ? len : sizeof(last_sysex));
    return true;
}

static void realtime_hook(uint8_t byte, uint8_t port) {
    (void)port;
    ++realtime_calls;
    last_realtime = byte;
}

static void test_hooks(void) {
    printf("host hooks\n");
    amy_config_t c = amy_default_config();
    c.amy_external_message_hook = message_hook;
    c.amy_external_wire_command_hook = zcmd_hook;
    c.amy_external_block_start_hook = block_start_hook;
    c.amy_external_sysex_hook = sysex_hook;
    c.amy_external_midi_realtime_hook = realtime_hook;
    c.amy_external_reset_hook = reset_hook;
    restart(c);

    // message hook: claims 'H', leaves the rest to AMY
    char m[64];
    snprintf(m, sizeof(m), "H12,48,3v0w%dZ", SAW_UP);
    wire(m);
    render_ms(1500);
    CHECK(message_hook_calls == 1 && strcmp(last_message, m) == 0,
          "the message hook was handed the H message");
    CHECK(osc_wave(0) == -1, "...and AMY's own sequencer never played it");
    snprintf(m, sizeof(m), "v1w%dZ", TRIANGLE);
    wire(m);
    amy_simple_fill_buffer();
    CHECK(osc_wave(1) == TRIANGLE, "a message the hook declines plays as usual");

    // block start hook: once a block, and what it adds plays in that block
    int before = block_start_calls;
    for (int i = 0; i < 10; ++i) amy_simple_fill_buffer();
    CHECK(block_start_calls - before == 10, "block start hook ran once per block (%d in 10)",
          block_start_calls - before);
    uint64_t t0 = block_start_time;
    for (int i = 0; i < 10; ++i) amy_simple_fill_buffer();
    CHECK(block_start_time - t0 == 10 * AMY_BLOCK_SIZE,
          "...and its sample time moved on by 10 blocks (%u samples)", (unsigned)(block_start_time - t0));
    uint32_t clock_ms = amy_sysclock();   // the clock as the next block starts
    amy_simple_fill_buffer();
    CHECK(block_start_time * 1000 / AMY_SAMPLE_RATE == clock_ms,
          "...and is amy_sysclock(), in samples");
    add_in_block_start = true;
    amy_simple_fill_buffer();
    CHECK(osc_wave(2) == SAW_UP, "a message added from the hook played in the same block");

    // unknown z command
    snprintf(m, sizeof(m), "zB1v3w%dZ", TRIANGLE);
    wire(m);
    amy_simple_fill_buffer();
    CHECK(zcmd_calls == 1 && last_zcmd[0] == 'B' && last_zcmd[1] == '1',
          "the wire command hook got the unknown z code (\"%.2s\")", last_zcmd);
    CHECK(osc_wave(3) == TRIANGLE, "...and the rest of the message still parsed");

    // a z command AMY has itself goes to the hook first
    snprintf(m, sizeof(m), "zY0v4w%dZ", SAW_UP);
    wire(m);
    amy_simple_fill_buffer();
    CHECK(zy_calls == 1 && zy_value == 0, "the wire command hook took AMY's own zY");
    CHECK(osc_wave(4) == SAW_UP, "...and the rest of that message still parsed");

    // reset hook: told the flags of a reset once it has played
    amy_event re = amy_default_event();
    re.reset_osc = RESET_SEQUENCER | RESET_ALL_NOTES;
    amy_add_event(&re);
    CHECK(reset_hook_calls == 0, "the reset hook is not called when a reset is sent");
    amy_simple_fill_buffer();
    amy_simple_fill_buffer();
    CHECK(reset_hook_calls == 1 && reset_hook_flags_seen == (RESET_SEQUENCER | RESET_ALL_NOTES),
          "...but once it has played, with its flags (0x%x)", (unsigned)reset_hook_flags_seen);
    re = amy_default_event();
    re.reset_osc = 5;   // one osc: not a flag reset
    amy_add_event(&re);
    amy_simple_fill_buffer();
    amy_simple_fill_buffer();
    CHECK(reset_hook_calls == 1, "resetting one osc does not call it");

    // sysex and realtime, through the MIDI byte parser
    if (sysex_buffer == NULL) sysex_buffer = (uint8_t *)malloc(MAX_SYSEX_BYTES);
    uint8_t ping[] = { 0xF0, 0x00, 0x03, 0x45, 'z', 'I', 0xF7 };
    convert_midi_bytes_to_messages_port(ping, sizeof(ping), 0, AMY_MIDI_PORT_UART);
    CHECK(sysex_calls == 1 && last_sysex_len == 2 && last_sysex[0] == 'z' && last_sysex[1] == 'I',
          "the sysex hook got the payload without id or framing (%d bytes)", last_sysex_len);
    uint8_t wire_sysex[32];
    int n = snprintf((char *)wire_sysex, sizeof(wire_sysex), "\xF0%c\x03\x45v4w%dZ\xF7", 0, SAW_UP);
    convert_midi_bytes_to_messages_port(wire_sysex, (size_t)n, 0, AMY_MIDI_PORT_UART);
    amy_simple_fill_buffer();
    CHECK(sysex_calls == 1 && osc_wave(4) == SAW_UP,
          "a sysex the hook declines is still played as a wire message");
    uint8_t clock[] = { 0xF8 }, start[] = { 0xFA };
    convert_midi_bytes_to_messages_port(clock, 1, 0, AMY_MIDI_PORT_UART);
    CHECK(realtime_calls == 1 && last_realtime == 0xF8, "the realtime hook got a clock byte");
    convert_midi_bytes_to_messages_port(start, 1, 0, AMY_MIDI_PORT_UART);
    CHECK(realtime_calls == 2 && last_realtime == 0xFA, "...and a start byte");

    // last, as it is a flag reset too: the block start hook's clock restarts
    amy_event te = amy_default_event();
    te.reset_osc = RESET_TIMEBASE;
    amy_add_event(&te);
    t0 = block_start_time;
    for (int i = 0; i < 3; ++i) amy_simple_fill_buffer();
    CHECK(block_start_time < t0, "the block start hook's sample time goes back with RESET_TIMEBASE");
}

int main(void) {
    amy_config_t c = amy_default_config();
    c.features.startup_bleep = 0;
    amy_start(c);

    test_hooks();

    amy_stop();
    if (failures) { printf("%d FAILURES\n", failures); return 1; }
    printf("all ok\n");
    return 0;
}
