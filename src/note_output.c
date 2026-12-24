// note_output.c
//
// Send a synth's NOTE EVENTS somewhere other than its oscillators:
// out to CV/gate jacks as 1V/oct plus a gate, or out of a MIDI port as
// note-on/note-off with velocity.
//
// This is the mirror of cv_trigger.c. That turns a CV INPUT crossing a
// threshold into an AMY event; this turns an AMY note event into a CV
// output, using the same pitch scale and offset spelled the same way --
// so a host that patches an output back into an input with matching
// numbers gets the note back unchanged.
//
// WHY THIS IS A SYNTH PROPERTY AND NOT A WAVE. It used to be a wave
// (AMY_MIDI, wave 16): an oscillator with that wave sent a note-on out
// the MIDI port. That could not hold a channel -- the status byte was a
// hardcoded 0x90, so channel 1 always -- because the thing carrying the
// setting was an OSCILLATOR, and an oscillator has no channel. It also
// spent an osc to make no sound. "Where do this synth's notes go" is a
// question about a synth, so it lives on the synth.
//
// The note goes out IN ADDITION to reaching the synth's own voices,
// which play as they always did. A synth that should be silent inside
// AMY is simply one with no voices: that costs no oscillators and needs
// no flag to ask for.

#include "amy.h"

// How many held notes we track for mono last-note priority.  A player
// with more than this many fingers down gets the oldest forgotten,
// which is a better failure than a stuck gate.
#define NOTE_OUTPUT_HELD 8

typedef struct note_output {
    uint8_t mode;            // NOTE_OUTPUT_*
    // CV_GATE
    uint8_t pitch_cv;        // control output carrying 1V/oct
    uint8_t gate_cv;         // ...the gate
    uint8_t vel_cv;          // ...velocity, optional
    float pitch_scale;       // semitones per volt
    float pitch_offset;      // MIDI note at 0 V
    float gate_volts;        // what "gate high" means
    // MIDI_OUT
    uint8_t midi_channel;    // 1..16 as every DAW shows it
    uint8_t forward_midi_in; // forward notes that arrived over MIDI?
    // Mono state (CV_GATE only; MIDI is polyphonic and needs none)
    uint8_t held[NOTE_OUTPUT_HELD];
    uint8_t num_held;
    uint8_t note;            // the note the next velocity delta plays, if any
} note_output_t;

/* Indexed by synth number, because the lookup is on the path of EVERY
 * event that names a synth -- a list walk there would be a cost the
 * whole machine pays so that a couple of synths can have note outputs.
 *
 * Allocated on the first note output anyone asks for, and freed with
 * the last: a machine that never uses the feature spends nothing, and
 * one that does spends a pointer per synth (256 bytes at the default 64)
 * plus the entries themselves. */
static note_output_t **note_outputs = NULL;
static uint32_t note_outputs_len = 0;

static note_output_t *note_output_find(uint8_t synth) {
    if (note_outputs == NULL || synth >= note_outputs_len) return NULL;
    return note_outputs[synth];
}

uint8_t note_output_mode_for(uint8_t synth) {
    note_output_t *n = note_output_find(synth);
    return n ? n->mode : NOTE_OUTPUT_OFF;
}

// ---------------------------------------------------------------- output

// AMY has NO OPINION about what a control output physically is. It hands
// the host an index and a voltage; whether that index is a DAC channel,
// a GPIO driven to 0 or 5 V, or something else entirely is the host's
// business. That is what makes "use a CV output as a gate" free rather
// than a feature -- a gate IS a control output driven to a voltage.
static void cv_output(uint8_t channel, float volts) {
    if (AMY_IS_UNSET(channel)) return;
    if (channel >= AMY_MAX_CV_OUT) {
        fprintf(stderr, "note_output: cv channel %d out of range 0..%d\n",
                channel, AMY_MAX_CV_OUT - 1);
        return;
    }
    if (amy_global.config.amy_external_cv_output_hook)
        amy_global.config.amy_external_cv_output_hook(channel, volts);
}

static void midi_note_output(note_output_t *n, uint8_t note, uint8_t velocity) {
    uint8_t bytes[3];
    // Note-off goes out as a note-on with velocity 0, which is what the
    // wave-type implementation did and what most keyboards send.
    bytes[0] = 0x90 | ((n->midi_channel - 1) & 0x0F);
    bytes[1] = note & 0x7F;
    bytes[2] = velocity & 0x7F;
    midi_out(bytes, 3);
}

// midi_cc_output sends a synth's parameter changes on the same channel as
// its notes, and follows the same forwarding rule, so a synth's MIDI output
// is configured in one place.
bool note_output_midi_channel(uint8_t synth, uint8_t *channel, bool *forward_midi_in) {
    note_output_t *n = note_output_find(synth);
    if (n == NULL || n->mode != NOTE_OUTPUT_MIDI_OUT) return false;
    *channel = n->midi_channel;
    *forward_midi_in = n->forward_midi_in != 0;
    return true;
}

// ---------------------------------------------------------------- notes

static void cv_pitch_for(note_output_t *n, uint8_t note) {
    // volts = (note - offset) / scale, in SEMITONES. NOTE THAT cv_trigger
    // is not spelled the same way: its scale and offset are in
    // log-frequency units (octaves, 0 at ZERO_MIDI_NOTE), since it feeds
    // them through midi_note_for_logfreq -- a host that wants a loopback
    // to round-trip converts (scale / 12, (offset - ZERO_MIDI_NOTE) / 12)
    // on the trigger side.
    float volts = (n->pitch_scale != 0)
        ? ((float)note - n->pitch_offset) / n->pitch_scale : 0;
    cv_output(n->pitch_cv, volts);
}

static void note_output_on(note_output_t *n, uint8_t note, float velocity) {
    if (n->mode == NOTE_OUTPUT_MIDI_OUT) {
        midi_note_output(n, note, (uint8_t)MIN(127, 127.1f * velocity));
        return;
    }
    // CV_GATE is monophonic with LAST-NOTE PRIORITY: one pitch output
    // carries one note. A note-on while another is held moves the pitch
    // and LEAVES THE GATE HIGH, which is how a mono synth gives you a
    // slide for free; the gate falls only when the last held note goes.
    // A REPEATED NOTE-ON RETRIGGERS, it does not stack. Two note-ons for
    // one note would otherwise need two note-offs to let the gate fall,
    // so a doubled note-on -- which a re-sent sequencer slot or a
    // stuttering controller produces easily -- would strand the gate
    // high. Real synths retrigger; so does this.
    for (uint8_t i = 0; i < n->num_held; ++i) {
        if (n->held[i] != note) continue;
        for (uint8_t j = i + 1; j < n->num_held; ++j) n->held[j - 1] = n->held[j];
        n->num_held--;
        break;
    }
    bool was_held = (n->num_held > 0);
    if (n->num_held == NOTE_OUTPUT_HELD) {
        // Drop the oldest rather than refusing the newest: a lost
        // note-off is a stuck gate, and a stuck gate is the worse of the
        // two failures by a long way.
        for (uint8_t i = 1; i < NOTE_OUTPUT_HELD; ++i) n->held[i - 1] = n->held[i];
        n->num_held--;
    }
    n->held[n->num_held++] = note;
    // PITCH FIRST, THEN THE GATE, so nothing downstream is ever told to
    // look at a voltage that is still moving.
    cv_pitch_for(n, note);
    if (AMY_IS_SET(n->vel_cv))
        cv_output(n->vel_cv, velocity * n->gate_volts);
    if (!was_held)
        cv_output(n->gate_cv, n->gate_volts);
}

static void note_output_off(note_output_t *n, uint8_t note) {
    if (n->mode == NOTE_OUTPUT_MIDI_OUT) {
        midi_note_output(n, note, 0);
        return;
    }
    // Remove it from the stack wherever it is. A note-off for something
    // that is not the sounding note changes nothing audible -- it just
    // stops that note being fallen back to.
    uint8_t found = 0;
    for (uint8_t i = 0; i < n->num_held; ++i) {
        if (n->held[i] == note && !found) { found = 1; continue; }
        n->held[i - found] = n->held[i];
    }
    if (!found) return;
    n->num_held--;
    if (n->num_held) {
        // Fall back to the note under it, gate still high: legato.
        cv_pitch_for(n, n->held[n->num_held - 1]);
    } else {
        // THE PITCH IS HELD, deliberately. Dropping it to zero would put
        // a click on every release and would make a slide into the next
        // note impossible; holding it is what hardware does.
        cv_output(n->gate_cv, 0);
    }
}

void note_output_all_off(uint8_t synth) {
    note_output_t *n = note_output_find(synth);
    if (n == NULL) return;
    n->num_held = 0;
    if (n->mode == NOTE_OUTPUT_CV_GATE) cv_output(n->gate_cv, 0);
}

// Queue a CV_GATE note for the event's playback time: its note, then the
// velocity that plays it. delta.osc holds the synth. All notes off has no
// note (NULL) and queues the velocity alone.
// TODO: two deltas and a pending note, because a delta has room for one
// target and one value and a note is a synth, a note and a velocity. An
// event with a time waits as deltas; if it waited as its wire string, as a
// ticks event does, the note would not have to fit in a delta (#1300).
static void note_output_schedule(amy_event *e, const uint8_t *note, float velocity) {
    struct delta d = {
        .time = AMY_IS_UNSET(e->time) ? 0 : e->time,
        .osc = e->synth,
        .param = NOTE_OUTPUT_NOTE,
        .next = NULL,
    };
    // The voices get the same delay in patches_voices_for_event. A voiceless
    // synth has none, and asking would print "not defined" on every note.
    uint16_t delay_ms = instrument_number_exists(e->synth, NULL)
        ? instrument_noteon_delay_ms(e->synth) : 0;
    if (delay_ms) {
        d.time = AMY_IS_SET(e->time) ? e->time : amy_sysclock();
        d.time += delay_ms;
        if (AMY_IS_UNSET(d.time)) d.time++;
    }
    if (note != NULL) {
        d.data.i = *note;
        add_delta_to_queue(&d, &amy_global.delta_queue);
    }
    d.param = NOTE_OUTPUT_VELOCITY;
    d.data.f = velocity;
    add_delta_to_queue(&d, &amy_global.delta_queue);
}

// Called from patches_event_has_voices. Returns true if this event was a
// note for a note-output synth and has been dealt with. A CV_GATE note is
// queued for its play time and sent by note_output_play_delta, so it lands
// on the block the note plays in. A MIDI_OUT note is sent here: midi_out()
// cannot run on the render thread on every host (the web AudioWorklet
// cannot reach WebMIDI).
//
// `live` is false when the event is being STORED -- parsed into a patch's
// delta list by patches_store_patch -- rather than played. A note in a
// patch string is not a note being played, and before this a stored
// "i1n60l1" sent a real note-on out of the port (or raised a gate) at the
// moment the patch was saved. Such a note is still claimed, so a voiceless
// note-output synth skips the voice path exactly as when it plays, but
// nothing is sent and no held-note state changes.
// TODO: `live` can go if patches are stored as their wire strings instead
// of in a delta queue of their own (#1300).
bool note_output_handle_event(amy_event *e, bool live) {
    if (AMY_IS_UNSET(e->synth)) return false;
    note_output_t *n = note_output_find(e->synth);
    if (n == NULL || n->mode == NOTE_OUTPUT_OFF) return false;
    // ALL NOTES OFF -- a velocity of 0 with no note, patches.c's own
    // convention -- MUST reach a note output, and this is the fix for the
    // worst failure this feature has. A note-on whose note-off never
    // arrives (a sequencer wiped mid-note, a pattern rewritten under a
    // sounding step) leaves the note on the held stack for ever: the gate
    // stays high, every later note-on sees a held note and so raises no
    // edge at all, and on a modular that is a stuck note that nothing in
    // the API could clear. Panic has to reach here or it is not panic.
    if (AMY_IS_UNSET(e->midi_note) && AMY_IS_SET(e->velocity)
        && e->velocity == 0) {
        if (live) {
            if (n->mode == NOTE_OUTPUT_CV_GATE) note_output_schedule(e, NULL, 0);
            else note_output_all_off(e->synth);
        }
        return false;   // ...and the synth's own voices still get it
    }
    // ONLY NOTE EVENTS ARE CLAIMED. Anything else addressed to this synth
    // -- a level, a bus, a patch that redefines it as an ordinary synth --
    // carries on down the normal path, because swallowing it here would
    // make a note-output synth a synth you cannot change.
    if (AMY_IS_UNSET(e->midi_note)) return false;
    if (!live) return true;
    // A note that arrived over MIDI is not sent back out over MIDI by
    // default: without this a thru-patched port is a feedback loop. The
    // wave-type implementation guarded on the same thing. A CV/gate
    // output has no such loop to fall into, so a MIDI keyboard drives
    // the rack through it exactly as a sequenced note does -- the first
    // cut guarded both modes and a MIDI note never moved a jack.
    if (AMY_IS_SET(e->note_source_channel) && n->mode == NOTE_OUTPUT_MIDI_OUT
        && !n->forward_midi_in) return true;
    float velocity = AMY_IS_SET(e->velocity) ? e->velocity : 1.0f;
    uint8_t note = (uint8_t)(0x7F & (int)roundf(e->midi_note));
    if (n->mode == NOTE_OUTPUT_CV_GATE) note_output_schedule(e, &note, velocity);
    else if (velocity > 0) note_output_on(n, note, velocity);
    else                   note_output_off(n, note);
    return true;
}

// A note output's delta, now due. The synth's output is looked up again: it
// may have been turned off or changed since the note was added.
void note_output_play_delta(struct delta *d) {
    uint8_t synth = (uint8_t)d->osc;
    note_output_t *n = note_output_find(synth);
    if (n == NULL || n->mode != NOTE_OUTPUT_CV_GATE) return;
    if (d->param == NOTE_OUTPUT_NOTE) {
        n->note = (uint8_t)d->data.i;
        return;
    }
    uint8_t note = n->note;
    AMY_UNSET(n->note);
    if (AMY_IS_SET(note) && d->data.f > 0) note_output_on(n, note, d->data.f);
    else if (AMY_IS_SET(note))             note_output_off(n, note);
    else if (d->data.f == 0)               note_output_all_off(synth);
}

// ---------------------------------------------------------------- config

// iG<mode>[,...]:  CV_GATE  1,<pitch>,<gate>[,<vel>[,<scale>[,<offset>[,<gate_volts>]]]]
//                  MIDI_OUT 2,<channel 1..16>[,<forward_midi_in>]
//                  OFF      0
void note_output_config(uint8_t synth, int mode, float *args, int num_args) {
    note_output_t *n = note_output_find(synth);
    if (mode == NOTE_OUTPUT_OFF) {
        if (n) { note_output_all_off(synth); n->mode = NOTE_OUTPUT_OFF; }
        return;
    }
    if (mode != NOTE_OUTPUT_CV_GATE && mode != NOTE_OUTPUT_MIDI_OUT) {
        fprintf(stderr, "note_output: unknown mode %d\n", mode);
        return;
    }
    if (n == NULL) {
        if (note_outputs == NULL) {
            note_outputs_len = amy_global.config.max_synths;
            note_outputs = (note_output_t **)malloc_caps(
                note_outputs_len * sizeof(note_output_t *),
                amy_global.config.ram_caps_synth);
            if (note_outputs == NULL) {
                note_outputs_len = 0;
                amy_oom("note_output: out of memory for the synth table\n");
                return;
            }
            memset(note_outputs, 0, note_outputs_len * sizeof(note_output_t *));
        }
        if (synth >= note_outputs_len) {
            fprintf(stderr, "note_output: synth %d out of range 0..%d\n",
                    synth, (int)note_outputs_len - 1);
            return;
        }
        n = (note_output_t *)malloc_caps(sizeof(note_output_t), amy_global.config.ram_caps_synth);
        if (n == NULL) { amy_oom("note_output: out of memory\n"); return; }
        note_outputs[synth] = n;
    } else {
        // Changing an output takes the old one down first, or a gate
        // left high on the previous channel is high for ever.
        note_output_all_off(synth);
    }
    n->num_held = 0;
    AMY_UNSET(n->note);
    n->mode = mode;
    n->forward_midi_in = 0;
    if (mode == NOTE_OUTPUT_CV_GATE) {
        AMY_UNSET(n->vel_cv);
        n->pitch_cv = (num_args > 0 && AMY_IS_SET(args[0])) ? (uint8_t)args[0] : 0;
        n->gate_cv  = (num_args > 1 && AMY_IS_SET(args[1])) ? (uint8_t)args[1] : 1;
        // an EMPTY field ("1,0,2,,12,24") arrives unset and must stay
        // so: cast to a uint8 it read as channel 0, and every note-on
        // then wrote its velocity over the pitch output
        if (num_args > 2 && AMY_IS_SET(args[2])) n->vel_cv = (uint8_t)args[2];
        n->pitch_scale  = (num_args > 3 && AMY_IS_SET(args[3])) ? args[3] : 12.0f;
        n->pitch_offset = (num_args > 4 && AMY_IS_SET(args[4])) ? args[4] : 24.0f;
        n->gate_volts   = (num_args > 5 && AMY_IS_SET(args[5])) ? args[5] : 5.0f;
        n->midi_channel = 1;
    } else {
        n->midi_channel = (num_args > 0 && AMY_IS_SET(args[0])) ? (uint8_t)args[0] : 1;
        if (n->midi_channel < 1 || n->midi_channel > 16) {
            fprintf(stderr, "note_output: midi channel %d out of range 1..16\n", n->midi_channel);
            n->midi_channel = 1;
        }
        if (num_args > 1 && AMY_IS_SET(args[1])) n->forward_midi_in = (args[1] != 0);
        n->pitch_scale = 12.0f; n->pitch_offset = 24.0f; n->gate_volts = 5.0f;
        n->pitch_cv = 0; n->gate_cv = 1; AMY_UNSET(n->vel_cv);
    }
}

/* Every note output's gate down, whoever owns it.
 *
 * all_notes_off()'s half of the panic. A host reaching for
 * RESET_ALL_NOTES means "stop everything", and a gate is the one thing
 * here that can stay stuck without being audible on this machine at
 * all -- the noise it makes is in somebody's rack. */
void note_output_all_gates_off(void) {
    for (uint32_t i = 0; i < note_outputs_len; ++i) {
        note_output_t *n = note_outputs[i];
        if (n == NULL) continue;
        n->num_held = 0;
        if (n->mode == NOTE_OUTPUT_CV_GATE) cv_output(n->gate_cv, 0);
    }
}

void note_output_reset(void) {
    for (uint32_t i = 0; i < note_outputs_len; ++i) {
        note_output_t *n = note_outputs[i];
        if (n == NULL) continue;
        if (n->mode == NOTE_OUTPUT_CV_GATE) cv_output(n->gate_cv, 0);
        free(n);
    }
    free(note_outputs);
    note_outputs = NULL;
    note_outputs_len = 0;
}

// v with six significant digits and no trailing zeros, as %g writes it for
// values from 1e-4 to 1e6, without passing a float to printf.
static void float_g(char *s, float v) {
    float a = fabsf(v);
    int decimals = 5;
    if (a == 0.0f) decimals = 0;
    for (; a >= 10.0f && decimals > 0; a *= 0.1f) --decimals;
    for (; a > 0.0f && a < 1.0f && decimals < 9; a *= 10.0f) ++decimals;
    amy_snprint_float(s, 24, v, decimals, true);
}

// The wire command that reconstructs this synth's note output, for
// amy_dump_state -- a note output that did not survive a state round
// trip would be a synth that came back silently pointed at oscillators.
int note_output_emit_command(uint8_t synth, char *buf, size_t len) {
    note_output_t *n = note_output_find(synth);
    if (n == NULL || n->mode == NOTE_OUTPUT_OFF) return 0;
    if (n->mode == NOTE_OUTPUT_MIDI_OUT)
        return snprintf(buf, len, "i%diG%d,%d,%d", synth, n->mode,
                        n->midi_channel, n->forward_midi_in);
    char f[3][24];
    float_g(f[0], n->pitch_scale);
    float_g(f[1], n->pitch_offset);
    float_g(f[2], n->gate_volts);
    char vel_s[8];
    if (AMY_IS_SET(n->vel_cv))
        snprintf(vel_s, sizeof(vel_s), "%d", n->vel_cv);
    else
        vel_s[0] = '\0';
    return snprintf(buf, len, "i%diG%d,%d,%d,%s,%s,%s,%s", synth, n->mode,
                    n->pitch_cv, n->gate_cv, vel_s, f[0], f[1], f[2]);
}
