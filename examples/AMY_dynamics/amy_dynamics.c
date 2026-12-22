// amy_dynamics.c - see amy_dynamics.h and docs/dynamics.md.
//
// Every stage works once per 32-frame sub-block in the log2 domain (1.0 is
// 6.02 dB), and ramps its gain linearly across the sub-block's samples. The
// code uses AMY's SAMPLE macros only, so it builds with fixed-point and with
// float SAMPLEs alike.

#include <stdio.h>
#include <string.h>
#include <math.h>
#include "amy_dynamics.h"

#define DYN_SUB    32                            // frames per gain update
#define DYN_NSUB   (AMY_BLOCK_SIZE / DYN_SUB)    // AMY_BLOCK_SIZE is a power of 2, >= 32
#define DYN_SUB_MS (DYN_SUB * 1000.0f / AMY_SAMPLE_RATE)
#define DB_TO_LOG2 0.16609640f                   // log2(10) / 20

_Static_assert(DYN_TRIGGER_CV < AMY_MAX_CV_OUT && DYN_PARK_CV < AMY_MAX_CV_OUT,
               "the trigger's control outputs must exist");

// ---- settings, as the render uses them ---------------------------------

typedef struct {
    SAMPLE att, rel;     // one-pole coefficients per sub-block
    int hold_subs;
} env_k_t;

typedef struct {
    uint8_t on;
    int8_t key;          // key bus
    SAMPLE thr, half_knee, inv_2knee, slope, makeup;   // log2 units; slope = 1/ratio - 1
    env_k_t env;
} comp_k_t;

typedef struct {
    uint8_t on, gate, velocity;
    uint32_t mask;
    SAMPLE depth;        // log2 units, >= 0
    int attack_subs;     // sub-blocks a hit keeps the attack's target, >= 1
    env_k_t env;
} duck_k_t;

// Written by the setters under amy_grab_lock(); copied by the render.
static struct {
    comp_k_t comp[DYN_BUSES];
    duck_k_t duck;
    volatile uint8_t dirty;
} pending;

// ---- render state ------------------------------------------------------

typedef struct {
    SAMPLE r;            // gain reduction, log2 units, <= 0
    int hold_left;
} env_t;

static comp_k_t comp_k[DYN_BUSES];
static duck_k_t duck_k;
static struct {
    env_t env;
    SAMPLE gain;                 // gain at the end of the last sub-block
    SAMPLE level[DYN_NSUB];      // this block's key level per sub-block, log2
} comp_s[DYN_BUSES];
static volatile SAMPLE comp_gr[DYN_BUSES];   // env.r as of the last block, for the meter
static struct {
    env_t env;
    int window;                  // sub-blocks left with the hit's target
    SAMPLE target, stop;         // the attack heads for target and stops at stop
    SAMPLE gain[DYN_BUSES];
    uint32_t hits_seen;
} duck_s;

// The trigger: (hit count << 8) | velocity 1..127. One aligned 32-bit word,
// written by dyn_cv_output and read once per block by the render. Two threads
// adding trigger notes at once can lose one hit, never invent one.
static volatile uint32_t hit_word;

// ---- shared pieces -----------------------------------------------------

// One-pole coefficient that covers 90 % of a step in t90_ms.
static SAMPLE one_pole(float t90_ms) {
    if (t90_ms <= 0.0f) return F2S(1.0f);
    return F2S(1.0f - expf(-DYN_SUB_MS * 2.3025851f / t90_ms));
}

static env_k_t env_coefs(float attack_ms, float hold_ms, float release_ms) {
    env_k_t k;
    k.att = one_pole(attack_ms);
    k.rel = one_pole(release_ms);
    k.hold_subs = (int)(hold_ms / DYN_SUB_MS + 0.5f);
    return k;
}

// One sub-block of the envelope toward target t (<= 0). Attack while t is at
// or below r, which also restarts the hold for a target below 0; otherwise
// the hold runs out, then the release. Returns true on the attack branch.
static bool env_step(env_t *e, const env_k_t *k, SAMPLE t) {
    SAMPLE a;
    bool attack = t <= e->r;
    if (attack) {
        if (t < 0) e->hold_left = k->hold_subs;
        a = k->att;
    } else if (e->hold_left > 0) {
        e->hold_left--;
        return false;
    } else {
        a = k->rel;
    }
    // Land on t once the step no longer moves r, or r would sit a hair
    // below 0 for ever and the bus would never get back to exact unity.
    SAMPLE d = SMULR6(a, t - e->r);
    SAMPLE gap = t - e->r;
    if (d == 0 || (gap < F2S(0.0001f) && gap > -F2S(0.0001f))) e->r = t;
    else e->r += d;
    return attack;
}

// In place over one sub-block of both channels (left at x, right at
// x + AMY_BLOCK_SIZE): gain g0 at the first frame, ramping so the next
// sub-block can start at g1.
static void ramp(SAMPLE *x, SAMPLE g0, SAMPLE g1) {
    SAMPLE step = (g1 - g0) / DYN_SUB;
    for (int c = 0; c < AMY_NCHANS; c++) {
        SAMPLE *p = x + c * AMY_BLOCK_SIZE, g = g0;
        for (int i = 0; i < DYN_SUB; i++) {
            p[i] = SMULR6(p[i], g);
            g += step;
        }
    }
}

// Peak over one sub-block of both channels.
static SAMPLE peak(const SAMPLE *x) {
    SAMPLE m = 0;
    for (int c = 0; c < AMY_NCHANS; c++) {
        const SAMPLE *p = x + c * AMY_BLOCK_SIZE;
        for (int i = 0; i < DYN_SUB; i++) {
            SAMPLE a = p[i] < 0 ? -p[i] : p[i];
            if (a > m) m = a;
        }
    }
    return m;
}

// ---- compressor --------------------------------------------------------

// Static curve: the gain reduction (<= 0) for a level, both log2.
static SAMPLE gain_computer(const comp_k_t *k, SAMPLE level) {
    SAMPLE over = level - k->thr;
    if (k->half_knee > 0) {
        SAMPLE t = over + k->half_knee;
        if (t <= 0) return 0;
        if (over < k->half_knee)   // inside the knee: slope * t^2 / (2 knee)
            return SMULR6(SMULR6(SMULR6(t, t), k->inv_2knee), k->slope);
    } else if (over <= 0) {
        return 0;
    }
    return SMULR6(over, k->slope);
}

// Every compressor's key level, read before any stage changes a block.
static void comp_detect(SAMPLE **bufs, int nb) {
    for (int b = 0; b < nb; b++) {
        if (!comp_k[b].on) continue;
        int key = comp_k[b].key;
        for (int s = 0; s < DYN_NSUB; s++)   // a key bus not rendering yet is silence
            comp_s[b].level[s] = key < nb ? log2_lut(peak(bufs[key] + s * DYN_SUB)) : log2_lut(0);
    }
}

static void comp_apply(SAMPLE **bufs, int nb) {
    for (int b = 0; b < nb; b++) {
        const comp_k_t *k = &comp_k[b];
        SAMPLE unity = F2S(1.0f);
        if (!k->on) {
            if (comp_s[b].gain != unity) {   // turned off: back to unity
                ramp(bufs[b], comp_s[b].gain, unity);
                comp_s[b].gain = unity;
            }
            comp_gr[b] = 0;
            continue;
        }
        for (int s = 0; s < DYN_NSUB; s++) {
            env_step(&comp_s[b].env, &k->env, gain_computer(k, comp_s[b].level[s]));
            SAMPLE x = comp_s[b].env.r + k->makeup;
            SAMPLE g = x ? exp2_lut(x) : unity;
            if (g != unity || comp_s[b].gain != unity)
                ramp(bufs[b] + s * DYN_SUB, comp_s[b].gain, g);
            comp_s[b].gain = g;
        }
        comp_gr[b] = comp_s[b].env.r;
    }
}

// ---- duck / gate -------------------------------------------------------

static void duck_apply(SAMPLE **bufs, int nb, bool hit, int velocity) {
    const duck_k_t *k = &duck_k;
    SAMPLE unity = F2S(1.0f);
    if (hit && k->on) {
        // The attack heads for depth / 0.9 and stops at depth: a one-pole
        // covers 90 % of its step in the attack time, so it reaches depth
        // exactly then, however deep the duck is.
        SAMPLE depth = k->velocity ? k->depth / 127 * velocity : k->depth;
        duck_s.window = k->attack_subs;
        duck_s.stop = -depth;
        duck_s.target = -(depth + depth / 9);
    }
    if (!k->on) {
        duck_s.env.r = 0;
        duck_s.env.hold_left = 0;
        duck_s.window = 0;
    }
    for (int s = 0; s < DYN_NSUB; s++) {
        SAMPLE t = 0;
        if (duck_s.window) { duck_s.window--; t = duck_s.target; }
        SAMPLE r0 = duck_s.env.r;
        if (env_step(&duck_s.env, &k->env, t)) {
            // Stop at depth; a softer hit during a deeper release does not pull r back up.
            SAMPLE lo = r0 < duck_s.stop ? r0 : duck_s.stop;
            if (duck_s.env.r < lo) duck_s.env.r = lo;
        }
        // Duck: down by r. Gate: down by depth, opened back up by r.
        SAMPLE x = duck_s.env.r;
        if (k->gate) {
            x = k->on ? -k->depth - duck_s.env.r : 0;
            if (x > 0) x = 0;
        }
        SAMPLE g = x ? exp2_lut(x) : unity;
        for (int b = 0; b < nb; b++) {
            SAMPLE gb = (k->mask & (1u << b)) ? g : unity;
            if (gb == unity && duck_s.gain[b] == unity) continue;
            ramp(bufs[b] + s * DYN_SUB, duck_s.gain[b], gb);
            duck_s.gain[b] = gb;
        }
    }
}

// ---- the hooks ---------------------------------------------------------

static void take_settings(void) {
    if (!pending.dirty) return;
    amy_grab_lock();
    for (int b = 0; b < DYN_BUSES; b++) {
        if (pending.comp[b].on && !comp_k[b].on) {
            comp_s[b].env.r = 0;
            comp_s[b].env.hold_left = 0;
        }
        comp_k[b] = pending.comp[b];
    }
    duck_k = pending.duck;
    pending.dirty = 0;
    amy_release_lock();
}

// AMY calls this for each bus from 0 up to highest_bus, after the bus's FX
// and before the mixdown. A compressor can be keyed by a bus later in the
// walk, so the stages run at the last bus, on every block still in view:
// AMY mixes the blocks only after the walk.
static void dyn_bus_hook(uint16_t bus, SAMPLE *buf, uint16_t len) {
    static SAMPLE *bufs[DYN_BUSES];
    static bool done;
    if (bus == 0) done = false;
    // A hook that loads a patch can raise highest_bus during a walk: a bus that
    // turns up after the stages ran passes untouched this block.
    if (done || bus >= DYN_BUSES) return;
    bufs[bus] = buf;
    uint16_t last = amy_global.highest_bus < DYN_BUSES ? amy_global.highest_bus : DYN_BUSES - 1;
    if (bus != last) return;
    done = true;

    take_settings();
    uint32_t w = hit_word;
    bool hit = (w >> 8) != duck_s.hits_seen;
    duck_s.hits_seen = w >> 8;

    int nb = bus + 1;
    comp_detect(bufs, nb);
    duck_apply(bufs, nb, hit, (int)(w & 0x7F));
    comp_apply(bufs, nb);
}

// A note-on of the trigger synth puts velocity x DYN_TRIGGER_VOLTS on
// DYN_TRIGGER_CV (dyn_trigger_wire sets that gate voltage). AMY calls this on whichever
// thread adds the note event, possibly with its queue lock held.
void dyn_cv_output(uint8_t channel, float volts) {
    if (channel != DYN_TRIGGER_CV || !(volts > 0.0f)) return;
    int v = (int)(volts * (127.0f / DYN_TRIGGER_VOLTS) + 0.5f);
    v = v < 1 ? 1 : (v > 127 ? 127 : v);
    uint32_t w = hit_word;
    hit_word = (((w >> 8) + 1) << 8) | (uint32_t)v;
}

void dyn_install(amy_config_t *c) {
    memset(&pending, 0, sizeof(pending));
    memset(comp_k, 0, sizeof(comp_k));
    memset(&duck_k, 0, sizeof(duck_k));
    memset(comp_s, 0, sizeof(comp_s));
    memset(&duck_s, 0, sizeof(duck_s));
    for (int b = 0; b < DYN_BUSES; b++) {
        comp_gr[b] = 0;
        comp_s[b].gain = F2S(1.0f);
        duck_s.gain[b] = F2S(1.0f);
    }
    duck_s.hits_seen = hit_word >> 8;
    c->amy_external_bus_postprocess_hook = dyn_bus_hook;
    c->amy_external_cv_output_hook = dyn_cv_output;
}

// ---- settings ----------------------------------------------------------

void dyn_set_comp(uint8_t bus, const dyn_comp_t *p) {
    if (bus >= DYN_BUSES) return;
    comp_k_t k = { 0 };
    if (p) {
        // Under 0.1 dB the knee is hard: 1 / (2 knee) must stay inside a SAMPLE.
        float knee = p->knee_db > 0.1f ? p->knee_db * DB_TO_LOG2 : 0.0f;
        k.on = 1;
        k.key = (p->key_bus >= 0 && p->key_bus < DYN_BUSES) ? (int8_t)p->key_bus : (int8_t)bus;
        k.thr = F2S(p->threshold_db * DB_TO_LOG2);
        k.half_knee = F2S(knee / 2.0f);
        k.inv_2knee = knee > 0.0f ? F2S(1.0f / (2.0f * knee)) : 0;
        k.slope = F2S(p->ratio <= 0.0f ? -1.0f : p->ratio < 1.0f ? 0.0f : 1.0f / p->ratio - 1.0f);
        k.makeup = F2S(p->makeup_db * DB_TO_LOG2);
        k.env = env_coefs(p->attack_ms, 0.0f, p->release_ms);
    }
    amy_grab_lock();
    pending.comp[bus] = k;
    pending.dirty = 1;
    amy_release_lock();
}

void dyn_set_duck(const dyn_duck_t *p) {
    duck_k_t k = { 0 };
    if (p) {
        int subs = (int)ceilf(p->attack_ms / DYN_SUB_MS);
        k.on = 1;
        k.gate = p->gate;
        k.velocity = p->velocity;
        k.mask = p->bus_mask;
        k.depth = F2S(p->depth_db * DB_TO_LOG2);
        k.attack_subs = subs > 0 ? subs : 1;
        k.env = env_coefs(p->attack_ms, p->hold_ms, p->release_ms);
    }
    amy_grab_lock();
    pending.duck = k;
    pending.dirty = 1;
    amy_release_lock();
}

float dyn_comp_reduction_db(uint8_t bus) {
    if (bus >= DYN_BUSES) return 0.0f;
    return -S2F(comp_gr[bus]) / DB_TO_LOG2;
}

void dyn_trigger_wire(char *buf, uint8_t synth) {
    snprintf(buf, 32, "i%diG%d,%d,%d,%d,12,24,%d", synth, NOTE_OUTPUT_CV_GATE,
             DYN_PARK_CV, DYN_PARK_CV, DYN_TRIGGER_CV, DYN_TRIGGER_VOLTS);
}
