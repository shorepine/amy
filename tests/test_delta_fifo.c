// Tests the way deltas get from the threads that send them to the render thread.
//
// Senders write deltas to a ring; whoever holds the render lock (normally the
// render thread) moves them to the sorted queue and plays them. Nothing may be
// lost, repeated or put out of order, a full ring must not stop a program that
// isn't rendering, and playing deltas must not hold up a sender.
//
// Build/run with `make ctest`.

#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "amy.h"
#ifndef _WIN32
#include <pthread.h>
#include <unistd.h>
#endif

static int failures = 0;

#define CHECK(cond, fmt, ...) do {                                        \
    if (cond) { printf("  ok   " fmt "\n", ##__VA_ARGS__); }              \
    else { printf("  FAIL " fmt "\n", ##__VA_ARGS__); failures++; }       \
} while (0)

void delay_ms(uint32_t ms) { (void)ms; }

static void add_delta(uint32_t time, uint16_t osc, uint32_t value) {
    // A param that makes no sound.
    struct delta d = { .time = time, .osc = osc, .param = NOTE_SOURCE_CHANNEL, .data.i = value, .next = NULL };
    add_delta_to_queue(&d);
}

static void test_more_than_fits(void) {
    printf("sending more than the ring holds, with nothing rendering, loses nothing\n");
    const uint32_t n = 5000;
    uint32_t later = amy_sysclock() + 1000;
    for (uint32_t i = 0; i < n; ++i) add_delta(later, 0, i);
    amy_collect_deltas();
    uint32_t got = 0;
    bool in_order = true;
    for (struct delta *d = amy_global.delta_queue; d != NULL; d = d->next) in_order = in_order && d->data.i == got++;
    CHECK(got == n && in_order, "%d sent, %d queued, in order", (int)n, (int)got);
    amy_deltas_reset();
}

static void test_reset_events(void) {
    printf("RESET_EVENTS drops deltas still in the ring\n");
    for (int i = 0; i < 100; ++i) add_delta(amy_sysclock() + 1000, 0, i);
    amy_add_message((char *)"S65536Z");
    amy_collect_deltas();
    CHECK(amy_global.delta_queue == NULL && amy_global.delta_qsize == 0, "none left");
}

static void test_order_with_the_render_lock(void) {
    printf("deltas sent with and without the render lock stay in order\n");
    uint32_t later = amy_sysclock() + 1000;
    add_delta(later, 0, 0);
    amy_grab_render_lock();
    add_delta(later, 0, 1);  // does not go through the ring
    amy_release_render_lock();
    add_delta(later, 0, 2);
    amy_collect_deltas();
    struct delta *d = amy_global.delta_queue;
    bool ok = true;
    for (uint32_t i = 0; i < 3; ++i, d = d ? d->next : NULL) ok = ok && d != NULL && d->data.i == i;
    CHECK(ok, "first sent, first queued");
    amy_deltas_reset();
}

static void test_timebase_reset(void) {
    printf("a timebase reset re-times deltas still in the ring\n");
    for (int i = 0; i < 200; ++i) amy_simple_fill_buffer();
    uint32_t before = amy_sysclock();
    amy_reset_sysclock();
    amy_grab_render_lock();     // As a render between its flush and its end,
    amy_release_render_lock();  // when a sender can still add to the ring.
    add_delta(before + 500, 0, 7);
    amy_fill_buffer();
    amy_collect_deltas();
    struct delta *d = amy_global.delta_queue;
    CHECK(d != NULL && d->time <= 501 && d->time >= 490, "due in 500 ms, now at %d", d ? (int)d->time : -1);
    amy_deltas_reset();
}

#ifndef _WIN32

#define SENDERS 3
#define PER_SENDER 60000

static void *send_many(void *arg) {
    uint16_t osc = (uint16_t)(intptr_t)arg;
    for (uint32_t i = 0; i < PER_SENDER; ++i) add_delta(0x40000000, osc, i);
    return NULL;
}

static void test_many_senders(void) {
    printf("%d threads sending at once lose nothing and each stays in order\n", SENDERS);
    pthread_t t[SENDERS];
    for (intptr_t i = 0; i < SENDERS; ++i) pthread_create(&t[i], NULL, send_many, (void *)i);
    uint32_t next[SENDERS] = {0};
    uint32_t total = 0;
    bool in_order = true;
    alarm(30);
    while (total < SENDERS * PER_SENDER && in_order) {
        amy_grab_render_lock();
        amy_collect_deltas();
        for (struct delta *d = amy_global.delta_queue; d != NULL; d = d->next) {
            in_order = in_order && d->osc < SENDERS && d->data.i == next[d->osc];
            if (d->osc < SENDERS) ++next[d->osc];
            ++total;
        }
        // Only what we have looked at: amy_deltas_reset() would take what has
        // been sent since as well.
        delta_release_list(amy_global.delta_queue);
        amy_global.delta_queue = amy_global.delta_last_added = NULL;
        amy_global.delta_qsize = 0;
        amy_release_render_lock();
        usleep(20);
    }
    for (int i = 0; i < SENDERS; ++i) pthread_join(t[i], NULL);
    alarm(0);
    CHECK(total == SENDERS * PER_SENDER && in_order, "%d of %d arrived", (int)total, SENDERS * PER_SENDER);
}

static volatile bool hook_ran = false;
static volatile bool sent_from_hook = false;

static void *send_one(void *arg) {
    (void)arg;
    add_delta(amy_sysclock() + 1000, 0, 1);
    return NULL;
}

// Called while a note's deltas play. Wait for another thread to send one.
static void cv_hook(uint8_t channel, float volts) {
    (void)channel; (void)volts;
    if (hook_ran) return;
    hook_ran = true;
    pthread_t t;
    pthread_create(&t, NULL, send_one, NULL);
    pthread_join(t, NULL);
    add_delta(amy_sysclock() + 1000, 0, 2);  // and one from in here
    sent_from_hook = true;
}

static void test_sending_while_deltas_play(void) {
    printf("a sender is not held up while deltas play\n");
    amy_add_message((char *)"i3iG1,0,1Z");
    amy_add_message((char *)"i3n60l1Z");
    alarm(20);
    amy_simple_fill_buffer();
    alarm(0);
    amy_collect_deltas();
    CHECK(sent_from_hook, "another thread sent one from inside a CV hook");
    CHECK(amy_global.delta_qsize == 2, "both are queued (%d)", (int)amy_global.delta_qsize);
    amy_deltas_reset();
}
#endif

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    amy_config_t c = amy_default_config();
    c.features.startup_bleep = 0;
    c.features.default_synths = 0;
#ifndef _WIN32
    c.amy_external_cv_output_hook = cv_hook;
#endif
    amy_start(c);
    amy_simple_fill_buffer();
    amy_deltas_reset();

    test_more_than_fits();
    test_reset_events();
    test_order_with_the_render_lock();
    test_timebase_reset();
#ifndef _WIN32
    test_many_senders();
    test_sending_while_deltas_play();
#endif

    amy_stop();
    if (failures) { printf("%d FAILURES\n", failures); return 1; }
    printf("all ok\n");
    return 0;
}
