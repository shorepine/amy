// Parsing an overlong breakpoint parameter list ('A' or 'B') must not overflow
// the stack buffer bp_msg[MAX_PARAM_LEN] in amy_parse_message().
//
// Build/run with `make ctest` (and ideally under ASan/UBSan).

#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "amy.h"

static int failures = 0;

#define CHECK(cond, fmt, ...) do {                                        \
    if (cond) { printf("  ok   " fmt "\n", ##__VA_ARGS__); }              \
    else { printf("  FAIL " fmt "\n", ##__VA_ARGS__); failures++; }       \
} while (0)

void delay_ms(uint32_t ms) { (void)ms; }
extern float atoff(const char *s);
extern char *copy_with_trim(char *dest, size_t dest_len, const char *src, size_t src_len);

static void build_overlong_bp_message(char *out, size_t out_len, char cmd) {
    // Prefix with valid breakpoints, pad well past MAX_PARAM_LEN (256) with
    // characters accepted by copy_param_list_substring(), then follow with a
    // valid command ("n60Z") to verify the outer parser still recovers cleanly.
    int n = snprintf(out, out_len, "v0%c10,1.0,20,0.5,", cmd);
    size_t pos = (size_t)n;
    size_t target = (size_t)MAX_PARAM_LEN + 128;
    while (pos < target && pos + 8 < out_len) {
        out[pos++] = ' ';
    }
    snprintf(out + pos, out_len - pos, "n60Z");
}

int main(void) {
    printf("overlong A/B breakpoint arguments are bounded to MAX_PARAM_LEN\n");

    char msg[MAX_MESSAGE_LEN];

    build_overlong_bp_message(msg, sizeof(msg), 'A');
    amy_event e0 = amy_default_event();
    int consumed0 = amy_parse_message(msg, &e0);
    CHECK(consumed0 == (int)strlen(msg),
          "A: consumed full message (%d == %zu)", consumed0, strlen(msg));
    CHECK(e0.bp_is_set[0] == 1, "A: bp_is_set[0] is set");
    CHECK(e0.eg0_times[0] == 10 && fabsf(e0.eg0_values[0] - 1.0f) < 1e-4f,
          "A: first breakpoint parsed (t=%u v=%f)",
          (unsigned)e0.eg0_times[0], (double)e0.eg0_values[0]);
    CHECK(e0.eg0_times[1] == 20 && fabsf(e0.eg0_values[1] - 0.5f) < 1e-4f,
          "A: second breakpoint parsed (t=%u v=%f)",
          (unsigned)e0.eg0_times[1], (double)e0.eg0_values[1]);
    CHECK(AMY_IS_SET(e0.midi_note) && fabsf(e0.midi_note - 60.0f) < 1e-4f,
          "A: trailing n60 parsed (midi_note=%f)", (double)e0.midi_note);

    build_overlong_bp_message(msg, sizeof(msg), 'B');
    amy_event e1 = amy_default_event();
    int consumed1 = amy_parse_message(msg, &e1);
    CHECK(consumed1 == (int)strlen(msg),
          "B: consumed full message (%d == %zu)", consumed1, strlen(msg));
    CHECK(e1.bp_is_set[1] == 1, "B: bp_is_set[1] is set");
    CHECK(e1.eg1_times[0] == 10 && fabsf(e1.eg1_values[0] - 1.0f) < 1e-4f,
          "B: first breakpoint parsed (t=%u v=%f)",
          (unsigned)e1.eg1_times[0], (double)e1.eg1_values[0]);
    CHECK(e1.eg1_times[1] == 20 && fabsf(e1.eg1_values[1] - 0.5f) < 1e-4f,
          "B: second breakpoint parsed (t=%u v=%f)",
          (unsigned)e1.eg1_times[1], (double)e1.eg1_values[1]);
    CHECK(AMY_IS_SET(e1.midi_note) && fabsf(e1.midi_note - 60.0f) < 1e-4f,
          "B: trailing n60 parsed (midi_note=%f)", (double)e1.midi_note);

    CHECK(fabsf(atoff("+1.5") - 1.5f) < 1e-5f, "atoff(+1.5) == 1.5 (got %f)", (double)atoff("+1.5"));
    CHECK(fabsf(atoff("+0.25") - 0.25f) < 1e-5f, "atoff(+0.25) == 0.25 (got %f)", (double)atoff("+0.25"));
    CHECK(fabsf(atoff("+.5") - 0.5f) < 1e-5f, "atoff(+.5) == 0.5 (got %f)", (double)atoff("+.5"));
    CHECK(fabsf(atoff("-0.75") - (-0.75f)) < 1e-5f, "atoff(-0.75) == -0.75 (got %f)", (double)atoff("-0.75"));
    CHECK(fabsf(atoff("1.5e3") - 1.5f) < 1e-5f, "atoff(1.5e3) stops at e (got %f)", (double)atoff("1.5e3"));

    char zero_buf[4] = "xyz";
    char *end = copy_with_trim(zero_buf, 0, "  abc  ", 7);
    CHECK(end != NULL && strcmp(zero_buf, "xyz") == 0,
          "copy_with_trim with dest_len==0 leaves buffer untouched");

    if (failures) { printf("%d FAILED\n", failures); return 1; }
    printf("all ok\n");
    return 0;
}
