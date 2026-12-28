// Tests what AMY keeps and gains as the sequencer moves out to hosts:
//
//   1. One-off scheduling on the wire: a message that starts with 't<ms>'
//      (absolute, on the amy_sysclock() clock) or 'q<ms>' (relative to now)
//      is parked unparsed and played when due.
//   2. tempo at three scopes -- an osc's own, its bus's, the global one --
//      which is what PCM fit times a note against.
//   3. The host hooks: claim a message, claim a 'z' command, block start,
//      SPSS sysex, MIDI realtime.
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

// Render a block at a time until the osc's wave is `wave`; returns the clock
// then, or -1 if it never was within max_ms.
static int64_t render_until_wave(int osc, int wave, int max_ms) {
    int blocks = (int)(max_ms / MS_PER_BLOCK) + 1;
    for (int i = 0; i < blocks; ++i) {
        amy_simple_fill_buffer();
        if (osc_wave(osc) == wave)  return (int64_t)amy_sysclock();
    }
    return -1;
}

static void restart(amy_config_t c) {
    amy_stop();
    c.features.startup_bleep = 0;
    amy_start(c);
    amy_simple_fill_buffer();
}

// ---- 1. scheduling ------------------------------------------------------

static void test_absolute_time(void) {
    printf("t<ms> plays a message at an absolute time\n");
    restart(amy_default_config());
    render_ms(100);
    uint32_t when = amy_sysclock() + 200;
    char m[64];
    snprintf(m, sizeof(m), "t%" PRIu32 "v0w%dZ", when, SAW_UP);
    wire(m);
    CHECK(amy_scheduled_count() == 1, "one message pending (%" PRIu32 ")", amy_scheduled_count());
    amy_simple_fill_buffer();
    CHECK(osc_wave(0) == -1, "not played a block later");
    int64_t at = render_until_wave(0, SAW_UP, 1000);
    CHECK(at >= (int64_t)when && at <= (int64_t)when + 2 * MS_PER_BLOCK + 1,
          "played at %lld ms, asked for %" PRIu32, (long long)at, when);
    CHECK(amy_scheduled_count() == 0, "nothing left pending");
}

static void test_relative_time(void) {
    printf("q<ms> plays a message that long after it was sent\n");
    restart(amy_default_config());
    render_ms(150);
    uint32_t sent = amy_sysclock();
    char m[64];
    snprintf(m, sizeof(m), "q300v0w%dZ", TRIANGLE);
    wire(m);
    int64_t at = render_until_wave(0, TRIANGLE, 1000);
    CHECK(at >= (int64_t)sent + 300 && at <= (int64_t)sent + 300 + 2 * MS_PER_BLOCK + 1,
          "played %lld ms after it was sent, asked for 300", (long long)(at - sent));
}

static void test_due_or_past_plays_now(void) {
    printf("a time that is now or past plays at once\n");
    restart(amy_default_config());
    render_ms(200);
    char m[64];
    snprintf(m, sizeof(m), "t%" PRIu32 "v0w%dZ", amy_sysclock() - 50, SAW_UP);
    wire(m);
    CHECK(amy_scheduled_count() == 0, "a past time is not parked");
    amy_simple_fill_buffer();
    CHECK(osc_wave(0) == SAW_UP, "...and it played");
    snprintf(m, sizeof(m), "q0v1w%dZ", TRIANGLE);
    wire(m);
    amy_simple_fill_buffer();
    CHECK(amy_scheduled_count() == 0 && osc_wave(1) == TRIANGLE, "q0 plays at once");
}

static void test_order_and_arrival(void) {
    printf("messages play in time order whatever order they were sent in\n");
    restart(amy_default_config());
    char m[64];
    snprintf(m, sizeof(m), "q200v0w%dZ", TRIANGLE);   // later, sent first
    wire(m);
    snprintf(m, sizeof(m), "q100v0w%dZ", SAW_UP);     // earlier, sent second
    wire(m);
    CHECK(amy_scheduled_count() == 2, "two pending");
    int64_t first = render_until_wave(0, SAW_UP, 1000);
    int64_t second = render_until_wave(0, TRIANGLE, 1000);
    CHECK(first >= 0 && second > first, "the earlier one played first (%lld then %lld ms)",
          (long long)first, (long long)second);
}

static void test_only_as_first_command(void) {
    printf("t and q are scheduling commands only at the start of a message\n");
    restart(amy_default_config());
    char m[64];
    snprintf(m, sizeof(m), "v0w%dq500Z", SAW_UP);
    wire(m);
    CHECK(amy_scheduled_count() == 0, "a q later in the message parks nothing");
    amy_simple_fill_buffer();
    CHECK(osc_wave(0) == SAW_UP, "...and the message plays now");
}

static void test_reset_events_clears(void) {
    printf("RESET_EVENTS drops what is pending\n");
    restart(amy_default_config());
    char m[64];
    snprintf(m, sizeof(m), "q200v0w%dZ", SAW_UP);
    wire(m);
    snprintf(m, sizeof(m), "S%dZ", RESET_EVENTS);
    wire(m);
    CHECK(amy_scheduled_count() == 0, "nothing pending after the reset");
    render_ms(400);
    CHECK(osc_wave(0) == -1, "...and it never played");
}

static void test_timebase_reset_keeps_relative_time(void) {
    printf("RESET_TIMEBASE keeps a pending message as far ahead as it was\n");
    restart(amy_default_config());
    render_ms(2000);
    char m[64];
    snprintf(m, sizeof(m), "q300v0w%dZ", SAW_UP);
    wire(m);
    snprintf(m, sizeof(m), "S%dZ", RESET_TIMEBASE);
    wire(m);
    int64_t at = render_until_wave(0, SAW_UP, 1500);
    CHECK(at >= 300 - 2 * MS_PER_BLOCK && at <= 300 + 3 * MS_PER_BLOCK + 1,
          "played at %lld ms on the new clock, asked for 300 from the reset", (long long)at);
}

static void test_sequenced_message_with_delta(void) {
    printf("a q inside a sequenced message counts from when the sequencer fires it\n");
    restart(amy_default_config());
    // Tick 24 at the default 108 bpm is about 278 ms in; the payload then
    // waits another 200 ms.
    char m[64];
    snprintf(m, sizeof(m), "H24q200v0w%dZ", SAW_UP);
    wire(m);
    int64_t at = render_until_wave(0, SAW_UP, 2000);
    CHECK(at >= 278 + 200 - 2 * MS_PER_BLOCK && at <= 278 + 200 + 4 * MS_PER_BLOCK,
          "played at %lld ms, expected about 478", (long long)at);
}

static void test_note_off_with_the_note_on(void) {
    printf("a note-off sent with its note-on ends the note on time\n");
    restart(amy_default_config());
    wire("v0w0f440Z");
    wire("v0l1Z");
    wire("q250v0l0Z");
    amy_simple_fill_buffer();
    CHECK(synth[0]->status == SYNTH_AUDIBLE, "the note is sounding");
    render_ms(150);
    CHECK(AMY_IS_UNSET(synth[0]->note_off_clock), "still held 150 ms in");
    render_ms(150);
    CHECK(AMY_IS_SET(synth[0]->note_off_clock), "released by 300 ms");
}

static void test_c_event_is_parked_as_wire(void) {
    printf("a C event for a future time is parked, not converted, until due\n");
    restart(amy_default_config());
    render_ms(100);
    amy_event e = amy_default_event();
    e.osc = 0;
    e.wave = SAW_UP;
    e.time = amy_sysclock() + 200;
    uint32_t when = e.time;
    amy_add_event(&e);
    CHECK(amy_scheduled_count() == 1 && amy_global.delta_qsize == 0,
          "parked, with no deltas queued (%" PRIu32 " pending, %d deltas)",
          amy_scheduled_count(), (int)amy_global.delta_qsize);
    int64_t at = render_until_wave(0, SAW_UP, 1000);
    CHECK(at >= (int64_t)when && at <= (int64_t)when + 2 * MS_PER_BLOCK + 1,
          "played at %lld ms, asked for %" PRIu32, (long long)at, when);

    e = amy_default_event();
    e.osc = 1;
    e.wave = TRIANGLE;
    e.time_delta = 150;
    uint32_t sent = amy_sysclock();
    amy_add_event(&e);
    CHECK(amy_scheduled_count() == 1, "time_delta parks too");
    at = render_until_wave(1, TRIANGLE, 1000);
    CHECK(at >= (int64_t)sent + 150 && at <= (int64_t)sent + 150 + 2 * MS_PER_BLOCK + 1,
          "played %lld ms after it was added, asked for 150", (long long)(at - sent));
}

static void test_full_store_drops(void) {
    printf("a full store drops new messages and keeps what it has\n");
    restart(amy_default_config());
    char m[64];
    for (int i = 0; i < AMY_MAX_SCHEDULED + 10; ++i) {
        snprintf(m, sizeof(m), "q%dv0w%dZ", 1000 + i, SAW_UP);
        wire(m);
    }
    CHECK(amy_scheduled_count() == AMY_MAX_SCHEDULED, "holds %d (%" PRIu32 ")",
          AMY_MAX_SCHEDULED, amy_scheduled_count());
    amy_scheduled_reset();
    CHECK(amy_scheduled_count() == 0, "reset empties it");
}

// ---- 2. tempo scopes ----------------------------------------------------

static uint32_t us_at(float bpm) {
    return (uint32_t)(60000000.0f / (bpm * (float)AMY_SEQUENCER_PPQ));
}

static void test_tempo_scopes(void) {
    printf("tempo is per osc, then per bus, then global\n");
    restart(amy_default_config());
    char m[96];
    // Two PCM players, osc 0 on bus 0 and osc 1 on bus 1.
    snprintf(m, sizeof(m), "v0w%dp0Z", PCM);    wire(m);
    snprintf(m, sizeof(m), "v1w%dp0y1Z", PCM);  wire(m);
    wire("j120Z");
    amy_simple_fill_buffer();
    CHECK(amy_us_per_tick_for_osc(0) == us_at(120) && amy_us_per_tick_for_osc(1) == us_at(120),
          "both follow the global tempo (%" PRIu32 " us/tick)", amy_us_per_tick_for_osc(0));

    wire("y1j87Z");   // bus 1
    amy_simple_fill_buffer();
    CHECK(amy_us_per_tick_for_osc(1) == us_at(87), "the osc on bus 1 follows the bus (%" PRIu32 ")",
          amy_us_per_tick_for_osc(1));
    CHECK(amy_us_per_tick_for_osc(0) == us_at(120), "the osc on bus 0 does not");
    CHECK(amy_global.tempo == 120.0f, "the global tempo is untouched (%.1f)", amy_global.tempo);

    wire("v1j140Z");  // osc 1's own
    amy_simple_fill_buffer();
    CHECK(amy_us_per_tick_for_osc(1) == us_at(140), "an osc's own tempo wins over its bus (%" PRIu32 ")",
          amy_us_per_tick_for_osc(1));
    CHECK(amy_global.tempo == 120.0f && amy_us_per_tick_for_osc(0) == us_at(120),
          "and reaches nothing else");

    wire("v1j0Z");    // clear osc 1's
    amy_simple_fill_buffer();
    CHECK(amy_us_per_tick_for_osc(1) == us_at(87), "clearing it falls back to the bus");
    wire("y1j0Z");    // clear bus 1's
    amy_simple_fill_buffer();
    CHECK(amy_us_per_tick_for_osc(1) == us_at(120), "clearing the bus falls back to global");
}

static void test_tempo_on_a_synth(void) {
    printf("tempo on a synth sets its PCM voices, not the global tempo\n");
    restart(amy_default_config());
    char m[96];
    snprintf(m, sizeof(m), "i5iv2in1Z");        wire(m);   // synth 5: 2 voices, 1 osc each
    snprintf(m, sizeof(m), "i5v0w%dp0Z", PCM);  wire(m);
    amy_simple_fill_buffer();
    float global_before = amy_global.tempo;
    wire("i5j93Z");
    amy_simple_fill_buffer();
    extern int instrument_get_num_voices(int instrument_number, uint16_t *amy_voices);
    extern uint16_t *voice_to_base_osc;
    uint16_t voices[MAX_VOICES_PER_INSTRUMENT];
    int n = instrument_get_num_voices(5, voices);
    int ok = (n == 2);
    for (int i = 0; i < n; ++i)
        ok = ok && amy_us_per_tick_for_osc(voice_to_base_osc[voices[i]]) == us_at(93);
    CHECK(ok, "both voices run at 93 bpm");
    CHECK(amy_global.tempo == global_before, "global tempo unchanged (%.1f)", amy_global.tempo);
}

// ---- 3. hooks -----------------------------------------------------------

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

static void block_start_hook(void) {
    ++block_start_calls;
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
}

int main(void) {
    amy_config_t c = amy_default_config();
    c.features.startup_bleep = 0;
    amy_start(c);

    test_absolute_time();
    test_relative_time();
    test_due_or_past_plays_now();
    test_order_and_arrival();
    test_only_as_first_command();
    test_reset_events_clears();
    test_timebase_reset_keeps_relative_time();
    test_sequenced_message_with_delta();
    test_note_off_with_the_note_on();
    test_c_event_is_parked_as_wire();
    test_full_store_drops();
    test_tempo_scopes();
    test_tempo_on_a_synth();
    test_hooks();

    amy_stop();
    if (failures) { printf("%d FAILURES\n", failures); return 1; }
    printf("all ok\n");
    return 0;
}
