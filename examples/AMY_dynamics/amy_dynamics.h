// amy_dynamics.h - example bus dynamics for AMY: a compressor on each bus,
// keyed by its own bus or by another one (sidechain), and a duck/gate keyed by
// the notes of one synth. Built on two host hooks and nothing else; see
// docs/dynamics.md for the walk-through.
//
// Setup, before amy_start():
//
//     amy_config_t c = amy_default_config();
//     dyn_install(&c);
//     amy_start(c);
//
// Settings are published with dyn_set_comp() and dyn_set_duck() from any
// thread; the render applies them at its next block.

#ifndef AMY_DYNAMICS_H
#define AMY_DYNAMICS_H

#ifdef __cplusplus
extern "C" {
#endif

#include "amy.h"

// Buses this example processes (0 .. DYN_BUSES-1). Buses above it pass
// through untouched.
#define DYN_BUSES 4

// The control output a trigger synth puts its velocity on, and the one its
// pitch and gate are parked on (see dyn_trigger_wire). Both must be below
// AMY_MAX_CV_OUT; a host that drives real CV jacks picks two it does not use.
#define DYN_TRIGGER_CV 3
#define DYN_PARK_CV    2
// The note output's gate voltage, which also scales its velocity output.
#define DYN_TRIGGER_VOLTS 5

typedef struct {
    float threshold_db;  // re a full-scale bus sample (1.0), before the bus volume
    float ratio;         // 1 and up (below 1 is 1); 0 is infinity (a level above the threshold comes out at it)
    float knee_db;       // soft-knee width centred on the threshold; 0 is a hard knee
    float attack_ms;     // time to cover 90 % of a step in gain reduction
    float release_ms;
    float makeup_db;
    int   key_bus;       // the bus whose level drives this compressor; -1 for its own
} dyn_comp_t;

typedef struct {
    float depth_db;      // duck: how far a hit pulls the buses down; gate: how far they sit down between hits
    float attack_ms;     // time to reach depth (duck) or to open fully (gate)
    float hold_ms;       // time held after the attack before the release starts
    float release_ms;    // time to cover 90 % of the way back
    uint32_t bus_mask;   // bit b set: the stage acts on bus b
    uint8_t gate;        // 0 duck, 1 gate
    uint8_t velocity;    // 1: the depth is scaled by the hit's velocity
} dyn_duck_t;

// Puts the bus hook and the CV hook into *c and turns every stage off,
// envelopes included; settings are published again after it. A host that
// already uses amy_external_cv_output_hook calls dyn_cv_output() from its own
// hook instead of letting dyn_install() take the slot. The state is static:
// one instance per process.
void dyn_install(amy_config_t *c);

// Publish the settings of bus's compressor, or of the duck/gate; NULL turns the
// stage off. Any thread except inside an AMY hook: takes amy_grab_lock() for a
// struct copy. A stage turned off returns its buses to unity over one 32-frame
// ramp.
void dyn_set_comp(uint8_t bus, const dyn_comp_t *p);
void dyn_set_duck(const dyn_duck_t *p);

// Gain reduction of bus's compressor in dB (>= 0), as of the last block.
// Any thread; for a meter.
float dyn_comp_reduction_db(uint8_t bus);

// The wire message that makes synth's note-ons the duck/gate's trigger:
// a CV/gate note output with the velocity on DYN_TRIGGER_CV. Pass it to
// amy_add_message(); "i<synth>iG0" turns it off. The synth keeps playing.
// buf needs 32 bytes.
void dyn_trigger_wire(char *buf, uint8_t synth);

// For hosts with their own CV hook (see dyn_install).
void dyn_cv_output(uint8_t channel, float volts);

#ifdef __cplusplus
}
#endif

#endif
