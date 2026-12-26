// Tests the order of the delta queue, and that adding to it stays cheap.
//
// The queue is sorted by time, and deltas with the same time play in the order
// they were added. Each add used to walk the queue from its head, so a patch
// load, thousands of deltas with one time, cost the square of its size.
//
// Build/run with `make ctest`.

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "amy.h"

static int failures = 0;

#define CHECK(cond, fmt, ...) do {                                        \
    if (cond) { printf("  ok   " fmt "\n", ##__VA_ARGS__); }              \
    else { printf("  FAIL " fmt "\n", ##__VA_ARGS__); failures++; }       \
} while (0)

void delay_ms(uint32_t ms) { (void)ms; }

// What the queue should hold: a plain array, kept in order the slow way.
#define MODEL_MAX 1024
static struct { uint32_t time, id; } model[MODEL_MAX];
static int model_len = 0;
static uint32_t next_id = 0;

static void add_delta(uint32_t time, uint32_t id) {
    // A param that makes no sound; its value is how we recognize the delta.
    struct delta d = { .time = time, .osc = 0, .param = NOTE_SOURCE_CHANNEL, .data.i = id, .next = NULL };
    add_delta_to_queue(&d);
}

static void add_both(uint32_t time) {
    int pos = model_len;
    while (pos > 0 && !AMY_TIME_GEQ(time, model[pos - 1].time)) {
        model[pos] = model[pos - 1];
        --pos;
    }
    model[pos].time = time;
    model[pos].id = next_id;
    ++model_len;
    add_delta(time, next_id++);
}

static bool queue_matches_model(void) {
    amy_collect_deltas();
    struct delta *d = amy_global.delta_queue;
    for (int i = 0; i < model_len; ++i, d = d->next)
        if (d == NULL || d->time != model[i].time || d->data.i != model[i].id) return false;
    return d == NULL && amy_global.delta_qsize == model_len;
}

static void play_due(void) {
    uint32_t now = amy_sysclock();
    amy_settle_deltas();
    int n = 0;
    while (n < model_len && AMY_TIME_GEQ(now, model[n].time)) ++n;
    memmove(model, model + n, (model_len - n) * sizeof(model[0]));
    model_len -= n;
}

static void test_order(void) {
    printf("deltas stay in time order, and in the order added within a time\n");
    srand(1);
    bool ok = true;
    int most = 0;
    for (int i = 0; ok && i < 20000; ++i) {
        // Mostly runs of one time, as events make, among a few other times.
        static uint32_t time = 0;
        if (rand() % 4 == 0) time = amy_sysclock() + rand() % 40;
        if (model_len < MODEL_MAX) add_both(time);
        ok = queue_matches_model();
        if (ok && rand() % 50 == 0) {
            amy_simple_fill_buffer();   // moves the clock; plays what was due before
            play_due();
            ok = queue_matches_model();
        }
        if (model_len > most) most = model_len;
    }
    CHECK(ok, "20000 adds, with some played along the way (up to %d queued)", most);
}

static void test_order_after_emptying(void) {
    printf("the queue starts afresh after being emptied\n");
    add_both(amy_sysclock() + 500);
    amy_deltas_reset();
    model_len = 0;
    uint32_t now = amy_sysclock();
    add_both(now + 600);
    add_both(now + 300);
    add_both(now + 600);
    CHECK(queue_matches_model(), "after amy_deltas_reset()");
    amy_deltas_reset();
    model_len = 0;

    amy_config_t c = amy_global.config;
    add_both(amy_sysclock() + 500);
    amy_stop();
    amy_start(c);
    amy_deltas_reset();
    model_len = 0;
    now = amy_sysclock();
    add_both(now + 600);
    add_both(now + 300);
    CHECK(queue_matches_model(), "after a restart");
    amy_deltas_reset();
    model_len = 0;
}

static void test_order_across_rollover(void) {
    printf("the order holds where the clock rolls over\n");
    static const int offsets[] = { 0, 60, 60, -20, 10, 60, -20, 0, 70, 10 };
    for (size_t i = 0; i < sizeof(offsets) / sizeof(offsets[0]); ++i)
        add_both(UINT32_MAX - 30 + (uint32_t)offsets[i]);
    CHECK(queue_matches_model(), "times either side of 2^32 ms");
    amy_deltas_reset();
    model_len = 0;
}

// Seconds to add 1000 deltas due now to a queue already holding `queued` of
// them, with a later one waiting behind.
static double add_cost(int queued) {
    uint32_t now = amy_sysclock();
    add_delta(now + 1000, 0);
    for (int i = 0; i < queued; ++i) add_delta(now, 0);
    amy_collect_deltas();
    clock_t c = clock();
    for (int i = 0; i < 1000; ++i) add_delta(now, 0);
    amy_collect_deltas();
    c = clock() - c;
    amy_deltas_reset();
    return (double)c / CLOCKS_PER_SEC;
}

static void test_cost(void) {
    printf("adding to a long queue costs no more than to a short one\n");
    // Best of alternating runs, as in test_sequencer_edit_cost. The first run
    // of each also grows the delta pool.
    double few = 0, many = 0;
    for (int r = 0; r < 15; ++r) {
        double f = add_cost(100), m = add_cost(16000);
        if (r == 0 || f < few) few = f;
        if (r == 0 || m < many) many = m;
    }
    printf("       100 queued: %.0f us   16000 queued: %.0f us\n", few * 1e6, many * 1e6);
    // Walking the queue made this ratio about 30 or more.
    CHECK(many < few * 5.0 + 20e-6, "about the same");
}

int main(void) {
    amy_config_t c = amy_default_config();
    c.features.startup_bleep = 0;
    c.features.default_synths = 0;
    amy_start(c);
    amy_simple_fill_buffer();
    amy_deltas_reset();

    test_order();
    amy_deltas_reset();
    model_len = 0;
    test_order_after_emptying();
    test_order_across_rollover();
    test_cost();

    amy_stop();
    if (failures) { printf("%d FAILURES\n", failures); return 1; }
    printf("all ok\n");
    return 0;
}
