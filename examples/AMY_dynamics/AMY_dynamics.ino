// AMY_dynamics - a held pad shaped by a drum pattern, three ways.
// see https://github.com/shorepine/amy/blob/main/docs/dynamics.md
//
// amy_dynamics.c (beside this sketch) adds a compressor on each bus and a
// duck/gate keyed by notes, through AMY's bus postprocess and CV output hooks.
// Here the drums play on bus 1 and a pad on bus 0. Pick one with EXAMPLE:
//   EXAMPLE_SIDECHAIN: bus 0's compressor listens to bus 1 (the drums), so
//     the pad dips on every kick.
//   EXAMPLE_DUCK: synth 11, which has no voices, plays a note on every kick;
//     its note output pulls the pad 24 dB down, and it swells back over
//     300 ms: a fixed-shape pump that the drum sound itself does not change.
//   EXAMPLE_GATE: the same settings reversed. The pad sits 24 dB down, each
//     kick opens it, and it closes again over 300 ms.
// The note trigger takes control outputs 2 and 3 (DYN_PARK_CV, DYN_TRIGGER_CV
// in amy_dynamics.h); move them if your board drives real CV jacks there.

#include <AMY-Arduino.h>
#include "amy_dynamics.h"

#define EXAMPLE_SIDECHAIN 1
#define EXAMPLE_DUCK      2
#define EXAMPLE_GATE      3
#define EXAMPLE EXAMPLE_SIDECHAIN

#define PAD_SYNTH     1
#define DRUM_SYNTH    10   // the default General MIDI drum kit
#define TRIGGER_SYNTH 11   // no voices: a note output only
#define KICK  35
#define HAT   42

// A repeating note: every `period` ticks (48 per quarter note), starting at
// tick `offset`, on sequencer tag `tag`.
void sequence_note(int synth, int note, int offset, int period, int tag) {
  amy_event e = amy_default_event();
  e.synth = synth;
  e.midi_note = note;
  e.velocity = 1.0f;
  e.ticks[0] = offset;
  e.ticks[1] = period;
  e.ticks[2] = tag;
  amy_add_event(&e);
}

void setup() {
  amy_config_t amy_config = amy_default_config();
  amy_config.features.startup_bleep = 0;
  // Install the default synths on synths (MIDI chans) 1, 2 and 10.
  amy_config.features.default_synths = 1;

  // If running an AMYboard, we set these parameters for you automatically.
  // For your own boards, set the pins and features you want.
  #ifndef AMYBOARD_ARDUINO
  amy_config.audio = AMY_AUDIO_IS_I2S;
  // Pins for i2s board
  amy_config.i2s_bclk = 8;
  amy_config.i2s_lrc = 9;
  amy_config.i2s_dout = 10;
  #endif

  // Before amy_start: the dynamics install their hooks in the config.
  dyn_install(&amy_config);
  amy_start(amy_config);

  // Drums on their own bus, so they can key the pad's bus and stay unducked.
  amy_event e = amy_default_event();
  e.synth = DRUM_SYNTH;
  e.bus = 1;
  amy_add_event(&e);

  // A held pad chord on bus 0.
  e = amy_default_event();
  e.synth = PAD_SYNTH;
  e.patch_number = 5;  // Juno A16 Brass & Strings
  e.num_voices = 4;
  amy_add_event(&e);
  int chord[] = { 48, 55, 60, 64 };
  for (int i = 0; i < 4; i++) {
    e = amy_default_event();
    e.synth = PAD_SYNTH;
    e.midi_note = chord[i];
    e.velocity = 0.6f;
    amy_add_event(&e);
  }

  // Four on the floor with offbeat hats.
  sequence_note(DRUM_SYNTH, KICK, 0, 48, 1);
  sequence_note(DRUM_SYNTH, HAT, 24, 48, 2);

#if EXAMPLE == EXAMPLE_SIDECHAIN
  // Bus 0 compressed by the level of bus 1. The threshold is re the bus before
  // its volume, where this kit's kick peaks near +11 dB and the hats near +5:
  // between the two, only the kick pumps the pad. Lower it to hear the hats
  // join in.
  dyn_comp_t sc = {};
  sc.threshold_db = 6;
  sc.ratio = 10;
  sc.knee_db = 0;
  sc.attack_ms = 1;
  sc.release_ms = 150;
  sc.makeup_db = 0;
  sc.key_bus = 1;
  dyn_set_comp(0, &sc);
#else
  // Synth 11's note-ons are the trigger.
  char wire[32];
  dyn_trigger_wire(wire, TRIGGER_SYNTH);
  amy_add_message(wire);

  // On the kick's ticks.
  sequence_note(TRIGGER_SYNTH, KICK, 0, 48, 3);

  dyn_duck_t duck = {};
  duck.depth_db = 24;
  duck.attack_ms = 2;
  duck.hold_ms = 30;
  duck.release_ms = 300;
  duck.bus_mask = 1u << 0;
  duck.gate = (EXAMPLE == EXAMPLE_GATE);
  duck.velocity = 0;
  dyn_set_duck(&duck);
#endif
}

void loop() {
  // Let amy do its processing for this moment.
  amy_update();
}
