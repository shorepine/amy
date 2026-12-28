#ifndef __AMY_H
#define __AMY_H

#ifdef ESP_PATFORM
#pragma GCC optimize ("O2")  // #779: Arduino esp32 core builds libs at -Os with no opt menu.
#endif

#include <stdio.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#include <intrin.h>
#define bzero(b,len) memset((b), 0, (len))
#define bcopy(src,dest,len) memmove((dest), (src), (len))
#define srand48(x) srand((unsigned int)(x))
#define drand48() ((double)rand() / RAND_MAX)
#ifdef _MSC_VER // clang provides its builtins even on Windows
static inline int __builtin_clz(unsigned int x) {
    unsigned long index;
    return _BitScanReverse(&index, x) ? (31 - (int)index) : 32;
}
#endif
#else
#include <unistd.h>
#include <strings.h>  // POSIX-only (strcasecmp, bzero, ...); absent on MSVC, which uses the bzero/bcopy shims above
#endif
#include <inttypes.h>

#ifndef __EMSCRIPTEN__
#ifdef _WIN32
#include <windows.h>
extern CRITICAL_SECTION amy_queue_lock;
#elif defined _POSIX_THREADS
#include <pthread.h>
extern pthread_mutex_t amy_queue_lock;
#endif
#endif

#if defined(_MSC_VER)
#define AMY_NOINLINE __declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
#define AMY_NOINLINE __attribute__((noinline))
#else
#define AMY_NOINLINE
#endif

#ifdef ESP_PLATFORM
// PRIu8 is normally hu, but the clang we're using doesn't seem to understand it.
#undef PRIu8
#define PRIu8 "u"
#endif


// This is for baked in samples that come with AMY. The header file written by `amy/headers.py` writes this.
typedef struct {
    uint32_t offset;
    uint32_t length;
    uint32_t loopstart;
    uint32_t loopend;
    uint8_t midinote;
} pcm_map_t;


// Built-in PCM data declarations (provided by src/pcm_tiny.h).
extern const int16_t pcm[];
extern const pcm_map_t pcm_map[];
extern const uint16_t pcm_samples;
extern const uint16_t pcm_wavetable_base;
extern const uint16_t pcm_wavetable_samples;
extern const uint32_t pcm_wavetable_len;

#if (defined(ESP_PLATFORM) || defined(PICO_ON_DEVICE) || defined(ARDUINO) || defined(__IMXRT1062__) || defined(ARDUINO_ARCH_RP2040) ||defined(ARDUINO_ARCH_RP2350))
#define AMY_MCU
#endif

#define MAX_FILENAME_LEN 127



// Set block size and SR. We try for 256/44100, but some platforms don't let us.
// The block is a POWER OF TWO -- the per-block amplitude and pan ramps are
// SHIFTR(delta, BLOCK_SIZE_BITS), not a divide -- so a host chooses it in
// BITS, at compile time: -DBLOCK_SIZE_BITS=7 is a 128-sample block, 6 is 64.
// Left alone it is 8 (256 samples), or 7 (128) on Daisy, exactly as before.
#ifndef BLOCK_SIZE_BITS
#ifdef AMY_DAISY
#define BLOCK_SIZE_BITS 7
#else
#define BLOCK_SIZE_BITS 8
#endif
#endif
#if BLOCK_SIZE_BITS < 5 || BLOCK_SIZE_BITS > 10
#error "BLOCK_SIZE_BITS must be 5..10 (a block of 32..1024 samples)"
#endif
#define AMY_BLOCK_SIZE (1 << BLOCK_SIZE_BITS)

// The sample rate likewise: a board whose codec is clocked at some other rate
// builds with -DAMY_SAMPLE_RATE=48000. It is a compile-time constant on
// purpose -- a runtime one costs polyphony on the smaller chips.
#ifndef AMY_SAMPLE_RATE
#ifdef AMY_DAISY
#define AMY_SAMPLE_RATE 48000
#elif defined __EMSCRIPTEN__
#define AMY_SAMPLE_RATE 48000
#else
#define AMY_SAMPLE_RATE 44100 
#endif
#endif

#define PCM_AMY_SAMPLE_RATE 22050

// Transfer types.
#define AMY_TRANSFER_TYPE_NONE 0
#define AMY_TRANSFER_TYPE_AUDIO 1
#define AMY_TRANSFER_TYPE_FILE 2
#define AMY_TRANSFER_TYPE_SAMPLE 3

#define AMY_PCM_TYPE_ROM 0
#define AMY_PCM_TYPE_FILE 1
#define AMY_PCM_TYPE_MEMORY 2
#define AMY_PCM_TYPE_GAMMA 3

#ifdef GAMMA9001
// The Gamma9001 drum banks: presets GAMMA9001_PRESET_BASE and up, resolved
// from a raw int16 blob (drums.bin) that the platform provides at boot --
// linked into the binary on web, mmapped from a flash partition on ESP32-S3.
// Until the pointer is set those presets are silently unavailable.
extern const int16_t * gamma9001_pcm;
extern void amy_set_gamma9001_pcm(const int16_t * data);
#endif

// File-streaming buffer size multiplier (in blocks).
#define PCM_FILE_BUFFER_MULT 8

// Values used to indicate sampling source
#define SAMPLE_FROM_OUTPUT 1
#define SAMPLE_FROM_AUDIO_IN 2

// Each bus has separate FX (EQ, chorus, reverb, echo).  How many buses AMY
// actually runs is a runtime setting, amy_config.max_buses, so a host can
// trade RAM for buses without rebuilding.
//
// There is no compile-time ceiling.  Everything indexed by bus is allocated
// from max_buses at amy_start, and a bus-directed parameter carries its bus
// in the delta's uint16_t osc field (see amy_event_to_deltas_queue), so the
// only limits are RAM and what that field holds.
#define AMY_DEFAULT_NUM_BUSES 4
#define AMY_DEFAULT_BUS 0

// How many external CV inputs to contemplate: the channels
// update_external_cv_in asks amy_external_coef_hook for, 0..N-1, and
// the range a cv_trigger may name. A host may raise it at build time
// (-DAMY_MAX_CV_IN=3). What a channel physically is -- an ADC, a GPIO,
// anything the hook answers for -- is the host's business; AMY only
// knows the count.
#ifndef AMY_MAX_CV_IN
#define AMY_MAX_CV_IN 2
#endif

// How many external CONTROL OUTPUTS a host can offer (note_output.c).
// AMY has no opinion about what one physically is -- a DAC channel, a
// GPIO driven to 0 or 5 V -- which is what makes using a CV output as a
// gate free rather than a feature. Hosts with more outputs raise this.
#ifndef AMY_MAX_CV_OUT
#define AMY_MAX_CV_OUT 4
#endif

// Fixed-point SAMPLEs unless the build defines AMY_FLOAT_SAMPLES
// (`make test AMY_FLOAT_SAMPLES=1`).
#ifndef AMY_FLOAT_SAMPLES
#define AMY_USE_FIXEDPOINT
#endif


// upper bounds for static arrays.
#define AMY_MAX_CORES 2          
#define AMY_MAX_CHANNELS 2
// Most copies one osc can render as a unison cluster (unison_count).
#define AMY_UNISON_MAX 8
// Range of unison_spacing, unison_offset and the group intervals; keeps every
// copy's step finite.
#define AMY_UNISON_MAX_OCTAVES 4.0f
// Most groups a unison cluster deals its copies into (unison_groups).
#define AMY_UNISON_GROUPS_MAX 4

// Always use 2 channels. Clients that want mono can deinterleave
#define AMY_NCHANS 2

// Use dual cores on supported platforms
#if (defined (ESP_PLATFORM) || defined (ARDUINO_ARCH_RP2040) ||defined(ARDUINO_ARCH_RP2350))
#define AMY_DUALCORE
#define AMY_CORES 2
#else
#define AMY_CORES 1
#endif

#define AMY_HAS_STARTUP_BLEEP (amy_global.config.features.startup_bleep)
#define AMY_HAS_REVERB (amy_global.config.features.reverb)
#define AMY_HAS_AUDIO_IN (amy_global.config.features.audio_in)
#define AMY_HAS_I2S (amy_global.config.audio == AMY_AUDIO_IS_I2S)
#define AMY_HAS_DEFAULT_SYNTHS (amy_global.config.features.default_synths)
#define AMY_HAS_CHORUS (amy_global.config.features.chorus)
#define AMY_HAS_ECHO (amy_global.config.features.echo)
#define AMY_KS_OSCS amy_global.config.ks_oscs
#define AMY_HAS_PARTIALS  (amy_global.config.features.partials)
#define AMY_HAS_CUSTOM  (amy_global.config.features.custom)
#define AMY_OSCS amy_global.config.max_oscs

// On which MIDI channel to install the default MIDI drums handler.
#define AMY_MIDI_CHANNEL_DRUMS 10

// Default length of char buffer for building wire commands (e.g. in midi_mapping)
#define AMY_WIRE_COMMAND_LEN 256


#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#endif

#if defined(ESP_PLATFORM) && !defined(TULIP)
// From github.com/rt-rtos/S3-Amysynth: Place the render hot path in internal
// IRAM. Use IRAM_ATTR (per-symbol) rather than a linker fragment because this
// build uses GCC LTO: .text.* section names are rewritten in ltrans, so
// object/symbol-granularity `noflash` rules silently miss. IRAM_ATTR rides the
// symbol itself (.iram1.*) and survives LTO. No-op on non-ESP platforms.
// Not on Tulip: its S3 image (display + USB host + MicroPython) doesn't have
// the spare internal IRAM/DRAM, and the placement hangs boot (tulipcc PR #1164).
#define AMY_IRAM_ATTR IRAM_ATTR
// Pin the clipping lookup table
// (~9.6 KB) to internal DRAM. Read on every output sample; in flash .rodata it
// is served via the PSRAM XIP cache and incurs cache-miss stalls. DRAM_ATTR
// places it in fast internal SRAM (data-safe section, NOT IRAM). No-op off ESP.
#define AMY_DRAM_ATTR DRAM_ATTR
#else
#define AMY_IRAM_ATTR
#define AMY_DRAM_ATTR
#endif

#ifndef MALLOC_CAP_DEFAULT
#define MALLOC_CAP_DEFAULT 0
#endif


// 0.5 Hz modulation at 50% depth of 512 samples (i.e., 128..384 samples = 3..9 ms), mix at 0 (inaudible).
#define CHORUS_DEFAULT_LFO_FREQ 0.5
#define CHORUS_DEFAULT_MOD_DEPTH 0.5
#define CHORUS_DEFAULT_LEVEL 0
#define CHORUS_DEFAULT_MAX_DELAY 512
// Per-bus choruses get modulators from a special osc one beyond the normal range.
#define CHORUS_MOD_SOURCE AMY_OSCS

// center frequencies for the EQ
#define EQ_CENTER_LOW 800.0
#define EQ_CENTER_MED 2500.0
#define EQ_CENTER_HIGH 7000.0

// reverb setup
#define REVERB_DEFAULT_LEVEL 0
#define REVERB_DEFAULT_LIVENESS 0.85f
#define REVERB_DEFAULT_DAMPING 0.5f
#define REVERB_DEFAULT_XOVER_HZ 3000.0f

// echo setup,  Levels etc are SAMPLE (fxpoint), delays are in samples.
#define ECHO_DEFAULT_LEVEL 0
#define ECHO_DEFAULT_DELAY_MS  500.f
// Delay line allocates in 2^n samples at 44k; 743ms is just under 32768 samples.
#define ECHO_DEFAULT_MAX_DELAY_MS 743.039f
#define ECHO_DEFAULT_FEEDBACK 0
#define ECHO_DEFAULT_FILTER_COEF 0

#define AMY_SEQUENCER_PPQ 48

#define DELAY_LINE_LEN 512  // 11 ms @ 44 kHz

// D is how close the sample gets to the clip limit before the nonlinearity engages.  
// So D=0.1 means output is linear for -0.9..0.9, then starts clipping.
#define CLIP_D 0.1f

#define MAX_VOLUME 11.0

#define AMP_THRESH 0.001f
// A little bit more than 0.001 to avoid FP issues with exactly 0.001.
#define AMP_THRESH_PLUS 0.0011f

// Rest of amy setup
#define SAMPLE_MAX 32767
#define MAX_ALGO_OPS 6 
#define DEFAULT_NUM_BREAKPOINTS 8
// We need a max on the number of breakpoints to lay out the params enum statically.  Otherwise, it's dynamic.
#define MAX_BREAKPOINTS 24
#define MAX_BPS MAX_BREAKPOINTS
#define MAX_BREAKPOINT_SETS 2
#define THREAD_USLEEP 500
#define AMY_BYTES_PER_SAMPLE 2
// We need some fixed vectors of per-instrument vectors.
#define MAX_VOICES_PER_INSTRUMENT 32

// Constants for filters.c, needed for synth structure.
#define FILT_NUM_DELAYS  4    // Need 4 memories for DFI filters, if used (only 2 for DFII).

typedef int16_t output_sample_type;

// Magic value for "0 Hz" in log-scale.
#define ZERO_HZ_LOG_VAL -99.0f
// Frequency of Midi note 0, used to make logfreq scales.
// Have 0 be midi 69, A4, 440.0
#define ZERO_LOGFREQ_IN_HZ 440.0f  // 261.63
#define ZERO_MIDI_NOTE 69  // 60
#define MIN_FILTER_LOGFREQ -2.75f  // -2.0  // LPF cutoff cannot go below w = 0.01 rad/samp in filters.c = 72 Hz, so clip it here at ~65 Hz.

// How many modulating oscillators each osc can have.  Each one gets its own
// ctrl_input column (COEF_MOD0, COEF_MOD1), so this and NUM_COMBO_COEFS move
// together.
#define NUM_MOD_SOURCES 2

#define NUM_COMBO_COEFS 10  // 10 control-mixing params: const, note, velocity, env1, env2, mod0, pitchbend, ext0, ext1, mod1
enum coefs{
    COEF_CONST = 0,
    COEF_NOTE = 1,
    COEF_VEL = 2,
    COEF_EG0 = 3,
    COEF_EG1 = 4,
    COEF_MOD0 = 5,
    COEF_BEND = 6,
    COEF_EXT0 = 7,
    COEF_EXT1 = 8,
    // The second mod source is appended rather than slotted in next to the
    // first, so that every coef index before it keeps its value: a stored patch
    // string is a positional list, so inserting a column mid-way would silently
    // re-read every saved "bend" as a modulator depth.
    COEF_MOD1 = 9,
};
// Before there were two mod sources there was just COEF_MOD; it names the first.
#define COEF_MOD COEF_MOD0

#define MAX_MESSAGE_LEN 1024
#define MAX_PARAM_LEN 256
// synth[].filter_type values
#define FILTER_NONE 0
#define FILTER_LPF 1
#define FILTER_BPF 2
#define FILTER_HPF 3
#define FILTER_LPF24 4
#define FILTER_NOTCH 5
#define FILTER_PHASER 6
// synth[].dist.stages bits - each stage toggles independently and enabled
// stages stack in clip -> fold -> crush order.
#define DIST_CLIP 1
#define DIST_FOLD 2
#define DIST_CRUSH 4
// Pre-gain ceiling, = 2^MAX_DIST_LOGDRIVE: the top of the drive coef rail.
#define DIST_MAX_DRIVE 16.0f
// synth[].wave values
#define SINE 0
#define PULSE 1
#define SAW_DOWN 2
#define SAW_UP 3
#define TRIANGLE 4
#define NOISE 5
#define KS 6
#define PCM 7
#define ALGO 8
#define PARTIAL 9
#define BYO_PARTIALS 10
#define INTERP_PARTIALS 11
#define AUDIO_IN0 12
#define AUDIO_IN1 13
#define AUDIO_EXT0 14
#define AUDIO_EXT1 15
// 16 reserved, was AMY_MIDI -- see below
#define PCM_LEFT 17
#define PCM_RIGHT 18
#define PCM_MIX 7 // same as PCM
#define WAVETABLE 19
#define SILENT 20  // A control osc for applying filte and env without contributing waveform
#define CUSTOM 21
#define WAVE_OFF 22
// 16 (AMY_MIDI) was an osc that sent a note-on out the MIDI port. It is
// superseded by synth note outputs (note_output.c), which can hold a
// channel and cost no oscillator. THE NUMBER STAYS RESERVED AND UNUSED
// rather than being recycled: a reused wave number is a silent wrong
// sound in every stored patch and wire string that still names it.

// note_output values -- where a synth's NOTE EVENTS go (note_output.c).
#define NOTE_OUTPUT_OFF 0
#define NOTE_OUTPUT_CV_GATE 1
#define NOTE_OUTPUT_MIDI_OUT 2
// wave mode values, depend on wave type
#define MODE_NONE 0
#define PCM_PLAY_STOP 0
#define PCM_PLAY 1
#define PCM_LOOP 2
#define PCM_LOOP_STOP 3
#define PCM_LOOP_FOREVER 4

#define AMY_WAVE_IS_PCM(w) ((w) == PCM || (w) == PCM_LEFT || (w) == PCM_RIGHT)

// synth[].status values
#define SYNTH_OFF 0
#define SYNTH_AUDIBLE 1
#define SYNTH_INAUDIBLE 2
// synth[].role values
#define SYNTH_IS_NORMAL 0
#define SYNTH_IS_MOD_SOURCE 1
#define SYNTH_IS_ALGO_SOURCE 2
#define SYNTH_IS_CHAINED 3

// Envelope generator types (for synth[osc].env_type[eg]).
#define ENVELOPE_NORMAL 0
#define ENVELOPE_LINEAR 1
#define ENVELOPE_DX7 2
#define ENVELOPE_TRUE_EXPONENTIAL 3

// Ticks enum
#define TICKS_TICK 0
#define TICKS_PERIOD 1
#define TICKS_TAG 2

// Reset masks
#define RESET_SEQUENCER 4096
#define RESET_ALL_OSCS 8192
#define RESET_TIMEBASE 16384
#define RESET_AMY 32768
#define RESET_EVENTS 65536
#define RESET_ALL_NOTES 131072
// DEPRECATED alias for RESET_ALL_OSCS, kept so wire strings and sketches that
// already say 262144 keep working.  See docs/api.md.
#define RESET_SYNTHS 262144
#define RESET_PATCH 524288  // Clear one patch if patch_number provided, otherwise clear all patches.
#define RESET_QUEUE 1048576 // resets the amy queue

// Bits for synth_flags=
#define SYNTH_FLAGS_NOTES_VIA_MIDI 1    // Note-on/off events are routed through the MIDI interface (to pick up MIDI note cmds)
#define SYNTH_FLAGS_IGNORE_NOTE_OFFS 2  // Note offs are ignored (for drums with long decays)
#define SYNTH_FLAGS_NEGATE_PEDAL 4      // Flip interpretation of MIDI pedals
#define SYNTH_FLAGS_NO_NOTE_WARNINGS 8  // Don't print note-on/off warnings (unmatched note-off etc). For hosts where a sequencer joining mid-bar makes them by design, and stderr is a slow UART in the audio path.

#define true 1
#define false 0

#define AMY_OK 0
typedef int amy_err_t;

#ifndef MAX
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#endif

#ifndef MIN
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#endif


#include "amy_fixedpoint.h"

#if defined ARDUINO && !defined TLONG && !defined ESP_PLATFORM
#include "avr/pgmspace.h" // for PROGMEM, DMAMEM, FASTRUN
#else
#define PROGMEM 
#endif


enum params{
    WAVE, PRESET, MIDI_NOTE,              // 0, 1, 2
    AMP,                                 // 3..12
    DUTY=AMP + NUM_COMBO_COEFS,          // 13..22
    FEEDBACK=DUTY + NUM_COMBO_COEFS,     // 23
    FREQ,                                // 24..33
    VELOCITY=FREQ + NUM_COMBO_COEFS,     // 34
    PHASE, DETUNE, PITCH_BEND,           // 35, 36, 37
    PAN,                                 // 38..47
    FILTER_FREQ=PAN + NUM_COMBO_COEFS,   // 48..57
    RATIO=FILTER_FREQ + NUM_COMBO_COEFS, // 58
    RESONANCE, PORTAMENTO, CHAINED_OSC,  // 59, 60, 61
    // One id per mod source, indexed as MOD_SOURCE_START + slot, exactly like
    // ALGO_SOURCE_START below.  MOD_SOURCE names slot 0, for the code (and the
    // callers) that only ever mean the first one.
    MOD_SOURCE_START,                    // 62..63
    MOD_SOURCE_END = MOD_SOURCE_START + NUM_MOD_SOURCES,  // 64
    FILTER_TYPE = MOD_SOURCE_END,        // 64
    EQ_L, EQ_M, EQ_H,                    // 65, 66, 67
    ALGORITHM, LATENCY, TEMPO,           // 68, 69, 70
    // One id, not one per bus: like every other bus-directed param (EQ_*,
    // ECHO_*, REVERB_*), a VOLUME delta names its bus in delta.osc.  It used
    // to be VOLUME_BASE..VOLUME_BASE+n, which is what capped the bus count --
    // the ids would have run into MODE below.  77..98 are now free.
    VOLUME,                              // 71
    // Per-osc distortion stage (see dist_process); one enable per stage.
    // Drive and mix are modulatable, so each claims a full coef vector out
    // of the free block; 97..98 remain.
    DIST_CLIP_EN,                        // 72
    DIST_FOLD_EN, DIST_CRUSH_EN,         // 73, 74
    DIST_BITS, DIST_RATE,                // 75, 76
    DIST_LOGDRIVE,                       // 77..86
    DIST_MIX=DIST_LOGDRIVE + NUM_COMBO_COEFS,  // 87..96
    MODE=99,                             // 99
    ALGO_SOURCE_START=100,               // 100..105
    ALGO_SOURCE_END=100+MAX_ALGO_OPS,    // 106
    BP_START=ALGO_SOURCE_END + 1,        // 107..202
    BP_END=BP_START + (MAX_BREAKPOINT_SETS * MAX_BREAKPOINTS * 2), // 203
    EG0_TYPE, EG1_TYPE,                  // 204, 205
    CLONE_OSC,                           // 206: make a voice's oscs copies of another's (clone_oscs())
    RESET_OSC,                           // 207
    FREE_OSC,                            // 208: like RESET_OSC, but returns the osc's storage to the heap
    NOTE_SOURCE_CHANNEL,                 // 209
    ECHO_LEVEL,
    ECHO_DELAY_MS,
    ECHO_MAX_DELAY_MS,
    ECHO_FEEDBACK,
    ECHO_FILTER_COEF,
    CHORUS_LEVEL,
    CHORUS_MAX_DELAY,
    CHORUS_LFO_FREQ,
    CHORUS_DEPTH,
    REVERB_LEVEL,
    REVERB_LIVENESS,
    REVERB_DAMPING,
    REVERB_XOVER_HZ,
    // Per-bus distortion stage; bus in delta.osc like the params above.
    // Same per-stage enables as the per-osc stage, and the same event fields
    // feed both - which of the two an event reaches is its own scope, but the
    // deltas stay distinct because their targets are.  Drive and mix are
    // scalar here: a bus has no per-note modulation sources.
    BUS_DIST_CLIP_EN,
    BUS_DIST_FOLD_EN, BUS_DIST_CRUSH_EN,
    BUS_DIST_DRIVE, BUS_DIST_BITS,
    BUS_DIST_RATE, BUS_DIST_MIX,
    BUS,
    SAMPLE_OFFSET,              // PCM note-on start offset in samples within its block
    FIT,                        // PCM time-stretch/pitch-shift target in sequencer ticks
    FIT_SEARCH,                 // PCM fit engine: WSOLA correlation search half-width, in frames
    UNISON_COUNT,               // Unison cluster (synthinfo.unison_*): copies rendered by the osc
    UNISON_SPACING,             // octaves between adjacent copies
    UNISON_OFFSET,              // octaves from the osc's pitch to copy 0
    UNISON_BLEND,               // weight of the outer copies, 1 = equal
    UNISON_GROUPS,              // groups the copies are dealt into
    UNISON_INTERVAL1,           // octaves from the osc's pitch to group 1
    UNISON_INTERVAL2,           // octaves from the osc's pitch to group 2
    UNISON_INTERVAL3,           // octaves from the osc's pitch to group 3
    UNISON_RANDOM,              // 1 = random start phases for copies 1..n-1
    DX7_SCALE,                  // DX7 per-operator key/velocity scaling, packed (see DX7_SCALE_* below)
    FX_LOWCUT_HZ,               // Per-bus (bus in delta.osc): low cut on what chorus/echo/reverb add
    UNISON_FRAME_SPREAD,        // WAVETABLE: the fraction of the table a group's copies fan over
    NOTE_OUTPUT_NOTE,           // A synth's CV_GATE note output (synth in delta.osc): the note the next velocity plays
    NOTE_OUTPUT_VELOCITY,       // ...and the velocity that plays it; 0 with no note is all notes off
    OSC_TEMPO,                  // This osc's own tempo for PCM fit (bpm; <= 0 clears it)
    BUS_TEMPO,                  // Per-bus (bus in delta.osc): tempo for PCM fit players on the bus (bpm; <= 0 clears it)
    NO_PARAM                    // 212
};
// Before there were two mod sources there was just MOD_SOURCE; it names slot 0.
#define MOD_SOURCE MOD_SOURCE_START

///////////////////////////////////////
// Profiler setup

#ifdef AMY_DEBUG
      
enum itags{
    RENDER_OSC_WAVE, COMPUTE_BREAKPOINT_SCALE, HOLD_AND_MODIFY, FILTER_PROCESS, FILTER_PROCESS_STAGE0,
    FILTER_PROCESS_STAGE1, DIST_PROCESS, ADD_DELTA_TO_QUEUE, AMY_ADD_DELTA, PLAY_DELTA,  MIX_WITH_PAN, AMY_RENDER, 
    AMY_EXECUTE_DELTAS, AMY_FILL_BUFFER, RENDER_LUT_FM, RENDER_LUT_FB, RENDER_LUT, 
    RENDER_LUT_CUB, RENDER_LUT_FM_FB, RENDER_LPF_LUT, DSPS_BIQUAD_F32_ANSI_SPLIT_FB, DSPS_BIQUAD_F32_ANSI_SPLIT_FB_TWICE, DSPS_BIQUAD_F32_ANSI_COMMUTED, 
    PARAMETRIC_EQ_PROCESS, HPF_BUF, SCAN_MAX, DSPS_BIQUAD_F32_ANSI, BLOCK_NORM, CALIBRATE, AMY_ESP_FILL_BUFFER, NO_TAG
};
struct profile {
    uint32_t calls;
    uint64_t us_total;
    uint64_t start;
};

extern uint64_t profile_start_us;

#define AMY_PROFILE_INIT(tag) \
    profiles[tag].start = 0; \
    profiles[tag].calls = 0; \
    profiles[tag].us_total = 0; \
    profile_start_us = amy_get_us();

#define AMY_PROFILE_START(tag) \
    profiles[tag].start = amy_get_us();

#define AMY_PROFILE_STOP(tag) \
    profiles[tag].us_total += (amy_get_us()-profiles[tag].start); \
    profiles[tag].calls++;

#define AMY_PROFILE_PRINT(tag) \
    if(profiles[tag].calls) {\
        fprintf(stderr,"%40s: %10"PRIu32" calls %10"PRIu64"us total [%6.2f%% wall %6.2f%% render] %9"PRIu64"us per call\n", \
        profile_tag_name(tag), profiles[tag].calls, profiles[tag].us_total, \
        (double)((float)(profiles[tag].us_total) / (float)(amy_get_us() - profile_start_us) * 100.0f), \
        (double)((float)(profiles[tag].us_total) / (float)(profiles[AMY_RENDER].us_total) * 100.0f), \
        (profiles[tag].us_total)/profiles[tag].calls);\
    }

extern struct profile profiles[NO_TAG];

#else
#define AMY_PROFILE_START(tag)
#define AMY_PROFILE_STOP(tag)

#endif // AMY_DEBUG

extern int64_t amy_get_us();

// Wall-clock duration of one render block, for computing render load.
#define AMY_BLOCK_US ((uint32_t)((AMY_BLOCK_SIZE * 1000000ULL) / AMY_SAMPLE_RATE))

extern void amy_profiles_init();
extern void amy_profiles_print();

///////////////////////////////////////
// Default values setup

#include <limits.h>
static inline int isnan_c11(float test)
{
    return isnan(test);
}


#define AMY_UNSET_FLOAT nanf("")

// UNSET for int32_t should be the same as uint32_t.
#define AMY_UNSET_VALUE(var) _Generic((var),    \
    float: AMY_UNSET_FLOAT, \
    int32_t: INT32_MIN,   \
    uint32_t: UINT32_MAX, \
    uint16_t: UINT16_MAX, \
    int16_t: SHRT_MAX, \
    uint8_t: UINT8_MAX, \
    int8_t: SCHAR_MAX \
)

#define AMY_UNSET(var) var = AMY_UNSET_VALUE(var)

#define AMY_IS_UNSET(var) _Generic((var), \
    float: isnan_c11(var), \
    default: var==AMY_UNSET_VALUE(var) \
)
//    char*: *(uint8_t *)var == 0,

#define AMY_IS_SET(var) !AMY_IS_UNSET(var)

// Helpers to identify if param is in a range.
#define PARAM_IS_COMBO_COEF(param, base)   ((param) >= (base) && (param) < (base) + NUM_COMBO_COEFS)
#define PARAM_IS_BP_COEF(param)    ((param) >= BP_START && (param) < BP_END)
// The params whose delta names a bus in delta.osc.
#define PARAM_IS_BUS_DIRECTED(param) (((param) >= EQ_L && (param) <= EQ_H) || (param) == VOLUME \
    || ((param) >= ECHO_LEVEL && (param) <= BUS_DIST_MIX) || (param) == FX_LOWCUT_HZ || (param) == BUS_TEMPO)


///////////////////////////////////////
// Events & deltas


// Delta holds the individual changes from an event, it's sorted in order of playback time 
// this is more efficient in memory than storing entire events per message 
struct delta {
    union d {
        uint32_t i;
        float f;
    } data;
    enum params param; // which parameter is being changed
    uint32_t time; // what time to play / change this parameter
    uint16_t osc; // which oscillator it impacts
    struct delta * next; // the next delta, in time 
};


// API accessible events, are converted to delta types for the synth to play back 
typedef struct amy_event {
    uint32_t time;  // event only
    uint16_t osc;
    uint16_t wave;
    uint16_t mode;   // sub-mode within wave
    int16_t preset;  // Negative preset is voice count for build-your-own PARTIALS
    float midi_note;
    uint16_t patch_number;  // event only
    float amp_coefs[NUM_COMBO_COEFS];
    float freq_coefs[NUM_COMBO_COEFS];  // synth is log
    float filter_freq_coefs[NUM_COMBO_COEFS];  // synth is log
    float duty_coefs[NUM_COMBO_COEFS];
    float pan_coefs[NUM_COMBO_COEFS];
    float feedback;
    float velocity;
    float trigger_phase;
    // Unison cluster: the unison_count copies are dealt into unison_groups
    // groups; copy j of group g renders at the osc's pitch + unison_offset
    // + j * unison_spacing octaves + the group's interval.
    float unison_spacing;  // octaves between adjacent copies, default 0
    float unison_offset;  // octaves from the osc's pitch to copy 0, default 0
    float unison_blend;  // weight of the outer copies, 0..1, default 1 (equal weights)
    float unison_interval1;  // octaves from the osc's pitch to group 1, default 0
    float unison_interval2;  // octaves from the osc's pitch to group 2, default 0
    float unison_interval3;  // octaves from the osc's pitch to group 3, default 0
    float unison_frame_spread;  // WAVETABLE: fraction of the table a group's copies fan over, 0..1, default 0
    uint8_t unison_random;  // 1 = copies 1..n-1 start at random phases, default 0
    int32_t dx7_scale;  // DX7 operator scaling, packed by dx7_scale_pack(); 0 = none
    uint16_t sample_offset;  // PCM: start this note-on at a sample offset within its block (0..AMY_BLOCK_SIZE-1)
    float fit_ticks;  // PCM: >0 = time-stretch to this many sequencer ticks; 0 = pitch-shift at original length; <0 = off
    uint16_t fit_search;  // PCM fit engine: grain alignment search half-width in frames (0 = off, unset = PCM_STRETCH_SEARCH)
    // unison_count and unison_groups (see the unison block above) sit here to
    // fill fit_search's padding before the next float.
    uint8_t unison_count;  // 1..AMY_UNISON_MAX copies, default 1
    uint8_t unison_groups;  // 1..AMY_UNISON_GROUPS_MAX groups, default 1
    float volume;  // event_only; the mixdown volume of `bus` (default bus 0)
    float pitch_bend;  // event_only
    float tempo;  // global with no osc, synth or bus named; else that osc's or bus's tempo for PCM fit
    uint32_t time_delta;  // event_only: play this many ms from now (time = amy_sysclock() + time_delta)
    uint16_t latency_ms;  // event_only
    float ratio;  // synth is log
    float resonance;
    uint16_t portamento_ms;  // synth is alpha
    uint16_t chained_osc;
    uint16_t mod_source[NUM_MOD_SOURCES];
    uint8_t algorithm;
    uint8_t filter_type;
    // Distortion ('G' distortion sub-commands on the wire).  One enable per
    // stage, so an event can toggle one stage without naming the others.
    // Scope comes from the event, not from the field: an event that names an
    // osc shapes that osc, one that names none shapes the bus it addresses
    // (bus=, else the synth's bus, else AMY_DEFAULT_BUS) - the rule
    // event_addresses_bus()/event_addresses_oscs() apply.  A bus has no
    // per-note modulation sources, so at bus scope only the CONST coef of
    // dist_drive_coefs/dist_mix_coefs is read.
    uint8_t dist_clip;
    uint8_t dist_fold;
    uint8_t dist_crush;
    uint8_t dist_bits;
    uint16_t dist_rate;
    // Like freq_coefs, the CONST coef is in the natural unit -- linear drive,
    // 1 = unity -- and the modulation coefs are octaves of it.
    float dist_drive_coefs[NUM_COMBO_COEFS];
    float dist_mix_coefs[NUM_COMBO_COEFS];
    float eq_l;  // not in synth
    float eq_m;  // not in synth
    float eq_h;  // not in synth
    uint16_t bp_is_set[MAX_BREAKPOINT_SETS];
    // Convert these two at least to vectors of ints, save several hundred bytes
    int16_t algo_source[MAX_ALGO_OPS];
    uint32_t eg0_times[MAX_BPS];
    float eg0_values[MAX_BPS];
    uint32_t eg1_times[MAX_BPS];
    float eg1_values[MAX_BPS];
    uint8_t eg_type[MAX_BREAKPOINT_SETS];
    // Instrument-layer values.
    uint8_t synth;
    uint32_t synth_flags;  // Special flags to set when defining instruments.
    float synth_level;  // Per-instrument level (iV): scales every osc of the synth at render, default 1.
    uint16_t synth_delay_ms;  // Extra delay added to synth note-ons to allow decay on voice-stealing.
    uint8_t to_synth;  // For moving setup between synth numbers.
    uint8_t grab_midi_notes;  // To enable/disable automatic MIDI note-on/off generating note-on/off.
    uint8_t pedal;  // MIDI pedal value.
    uint16_t num_voices;
    uint8_t oscs_per_voice;  // Used when initializing a synth without a patch.
    //
    uint32_t ticks[3]; // tick, period, tag
    //
    uint8_t note_source_channel;  // .. to mark the channel of events that come from MIDI so we don't send them back out again.
    uint32_t reset_osc;
    // Global effects
    uint16_t bus;  // Which bus this osc ends up on / Prefix for global FX params
    float echo_level;
    float echo_delay_ms;
    float echo_max_delay_ms;
    float echo_feedback;
    float echo_filter_coef;
    float fx_lowcut_hz;
    float chorus_level;
    float chorus_max_delay;
    float chorus_lfo_freq;
    float chorus_depth;
    float reverb_level;
    float reverb_liveness;
    float reverb_damping;
    float reverb_xover_hz;
} amy_event;

// Distortion stage.  Split from synthinfo so the same shaper can run at any
// summing scope: per-osc (timbral, inside the envelope/filter chain) and, on a
// chained-osc head, per-voice.  Config is what the caller sets; state is what
// DIST_CRUSH carries between blocks - its sample-and-hold plus the DC blocker
// that follows it - and each independent signal path needs its own.
typedef struct dist_config {
    uint8_t stages;  // DIST_ stage bits; 0 = no stage enabled, distortion bypassed.
    float drive;     // Pre-gain, 2^-4..2^4 (fold depth for DIST_FOLD), shared.
    uint8_t bits;    // DIST_CRUSH bit depth; >= 24 disables quantization.
    uint16_t rate;   // DIST_CRUSH sample-hold length in samples; 1 disables.
    float mix;       // Wet/dry per pass, 0..1, shared.
} dist_config_t;

typedef struct dist_state {
    SAMPLE hold;          // DIST_CRUSH held sample,
    uint16_t hold_count;  // and samples left to hold it.
    SAMPLE hpf_yn1;       // Wet-path DC blocker output (dist_block()).
} dist_state_t;

// Real-time granular time-stretch / pitch-shift state for PCM oscs ("fit",
// see pcm.c).  Two overlapping Hann-windowed grains; the input read position
// advances at a rate decoupled from the per-grain (pitch) read step, so
// duration and pitch are independent.  All fixed point: positions are Q16
// sample-frame indices (32.16 for the input timeline).
#define PCM_STRETCH_GRAINS 2
#define PCM_STRETCH_GRAIN 1024   // grain length in output samples
#define PCM_STRETCH_HOP (PCM_STRETCH_GRAIN / 2)  // 50% overlap: Hann sums to 1
typedef struct {
    uint8_t active;         // fit engaged for the current note
    uint8_t ended;          // input exhausted, no more grains will spawn
    uint16_t hop_counter;   // output samples until the next grain spawn
    uint64_t in_pos_q16;    // input timeline: frame index of the next grain, Q16
    uint32_t hop_advance_q16;  // input frames the timeline advances per hop, Q16
    uint32_t us_per_tick_ref;  // us_per_tick hop_advance was computed against;
                               // 0 when the note is not tempo-locked (fit=0)
    struct {
        uint8_t active;
        uint16_t win_pos;       // 0..PCM_STRETCH_GRAIN-1, position in window
        uint32_t start_frame;   // input frame where this grain began
        uint32_t phase_q16;     // frames advanced since start_frame, Q16
    } grain[PCM_STRETCH_GRAINS];
} pcm_stretch_t;

// Per-osc distortion config and state.  Most oscs never distort, so this is
// allocated by the first DIST_* delta that moves it off its defaults
// (osc_dist_alloc()); synthinfo.dist == NULL means "all defaults, bypassed".
typedef struct osc_dist {
    uint8_t stages;  // DIST_ stage bits; 0 = bypassed.
    uint8_t bits;
    uint16_t rate;
    // Drive and mix are combined per block into msynth, so what an osc stores
    // is the authored coef vectors, not a ready-made dist_config_t.
    float logdrive_coefs[NUM_COMBO_COEFS];
    float mix_coefs[NUM_COMBO_COEFS];
    dist_state_t state;
} osc_dist_t;

// Which member of synthinfo's wave-specific union is live (wave_kind).
#define WAVE_KIND_NONE 0
#define WAVE_KIND_ALGO 1
#define WAVE_KIND_PCM 2
#define WAVE_KIND_KS 3
#define WAVE_KIND_LUT 4

// This is the state of each oscillator, set by the sequencer from deltas
struct synthinfo {
    uint16_t osc; // self-reference
    // Configuration (can be fixed during oscillation)
    uint16_t bus;  // Which bus this osc ends up on
    uint16_t wave;
    uint16_t mode;   // sub-mode within wave
    int16_t preset;  // Negative preset is voice count for build-your-own PARTIALS
    uint8_t s_note_source_channel;  // Was the most recent note on/off received from a MIDI channel?
    float midi_note;
    float velocity;
    float amp_coefs[NUM_COMBO_COEFS];
    float logfreq_coefs[NUM_COMBO_COEFS];
    float filter_logfreq_coefs[NUM_COMBO_COEFS];
    float duty_coefs[NUM_COMBO_COEFS];
    float pan_coefs[NUM_COMBO_COEFS];
    float feedback;
    float trigger_phase;
    // Unison cluster: copy j of group g renders at the osc's pitch
    // + unison_offset + j * unison_spacing octaves + the group's interval
    // (unison_prepare()).  The uint8_t fields follow the floats, so they
    // pack without padding.
    float unison_spacing;
    float unison_offset;
    float unison_blend;
    float unison_interval1;
    float unison_interval2;
    float unison_interval3;
    float unison_frame_spread;
    uint8_t unison_count;
    uint8_t unison_groups;
    uint8_t unison_random;
    uint16_t sample_offset;  // PCM note-on start offset in samples within its block
    // DX7 operator scaling (algo sources only): the packed voice bytes, and the
    // gain and envelope speed-up they work out to for the current note
    // (dx7_scale_note_on(), at the algo osc's note-on).
    int32_t dx7_scale;
    float dx7_gain;
    float dx7_eg_speed;
    float logratio;
    float portamento_alpha;
    float resonance;
    uint8_t filter_type;
    // Distortion, applied pre-filter.  On a normal osc this is the per-osc
    // timbral stage; on a SILENT chained-osc head it shapes the summed voice.
    // NULL until a DIST_* delta moves it off its defaults (osc_dist_alloc()).
    osc_dist_t *dist;
    uint16_t chained_osc;
    uint16_t mod_source[NUM_MOD_SOURCES];
    uint8_t eg_type[MAX_BREAKPOINT_SETS];  // one of the ENVELOPE_ values
    uint8_t max_num_breakpoints[MAX_BREAKPOINT_SETS];  // alloc'd length of breakpoint_times/vals
    uint32_t *breakpoint_times[MAX_BREAKPOINT_SETS];  // (in samples) dynamically sized.
    float *breakpoint_values[MAX_BREAKPOINT_SETS];  // dynamically sized.
    // Config and state only one kind of wave uses share storage; wave_kind
    // says which is live, and osc_set_wave_kind() switches it, releasing
    // the old kind's allocations and resetting the new kind to defaults.
    // An osc of another kind reads these as unset (see the accessors in
    // amy.c), so a WAVE change away keeps them until another kind claims
    // the space -- the same as when they were separate fields.
    uint8_t wave_kind;  // WAVE_KIND_*, not in event
    union {
        struct {  // WAVE_KIND_ALGO
            uint8_t algorithm;
            int16_t algo_source[MAX_ALGO_OPS];  // int16 not uint because -1 specified to indicate no osc
        };
        struct {  // WAVE_KIND_PCM
            float fit_ticks;  // PCM fit target in sequencer ticks (0 = pitch-shift at original length)
            float fit_tempo;  // This osc's own tempo for fit, bpm; 0 = use the bus's, else the global one
            uint16_t fit_search;  // PCM fit grain alignment search half-width in frames (0 = off)
            // Granular time-stretch/pitch-shift state (PCM "fit", see pcm.c),
            // alloc'd at the first fit note-on.  not in event.
            pcm_stretch_t *stretch;
        };
        struct {  // WAVE_KIND_KS
            SAMPLE *ks_ring;  // Karplus-Strong delay line, alloc'd at the first KS note-on. not in event.
            SAMPLE ks_tune_state;  // KS tuning allpass state, cleared at note-on.
        };
        struct {  // WAVE_KIND_LUT
            PHASOR unison_phase[AMY_UNISON_MAX - 1];  // Unison copies 1..n-1; copy 0 is phase. not in event.
        };
    };
    // Per-note state (set on initialization, does not change during note)
    uint8_t terminate_on_silence;  // Usually yes, not for PCM. not in event.
    const LUT *lut;       // Selected lookup table and size.
    // Per-block state (changes with time)
    uint8_t status;  // not in event
    uint8_t role;  // not in event
    PHASOR phase;  // not in event
    uint32_t render_clock;
    uint32_t note_on_clock;
    uint32_t note_off_clock;
    uint32_t mod_value_clock;  // Only calculate mod_value once per frame (for mod_source).
    SAMPLE mod_value;  // last value returned by this oscillator when acting as a MOD_SOURCE, not in event
    SAMPLE last_scale[MAX_BREAKPOINT_SETS];  // remembers current envelope level, to use as start point in release.
    SAMPLE last_two[2];    // FM feedback, noise and PARTIALS state (not one wave kind, so not in the union)
    // For filters.  Need 2x because LPF24 uses two instances of filter.
    SAMPLE filter_delay[2 * FILT_NUM_DELAYS];
    // The block-floating-point shift of the filter delay values.
    int last_filt_norm_bits;
};

// DX7 operator scaling (the dx7_scale param), one int: the seven per-operator
// bytes of a DX7 voice that shape an operator by key and velocity.  bp is the
// keyboard level scaling break point (0..99, 39 = C3), ldepth/rdepth the
// scaling depth left/right of it (0..99), lcurve/rcurve the curves (0 -LIN,
// 1 -EXP, 2 +EXP, 3 +LIN), rate the keyboard rate scaling (0..7) and vel the
// key velocity sensitivity (0..7).  0 is no scaling.
#define DX7_SCALE_NUM_FIELDS 7
static inline int32_t dx7_scale_pack(const int *f) {
    #define _DX7_CLAMP(v, hi) ((v) < 0 ? 0 : ((v) > (hi) ? (hi) : (v)))
    return (int32_t)(_DX7_CLAMP(f[0], 99) | (_DX7_CLAMP(f[1], 99) << 7) | (_DX7_CLAMP(f[2], 99) << 14)
                     | (_DX7_CLAMP(f[3], 3) << 21) | (_DX7_CLAMP(f[4], 3) << 23)
                     | (_DX7_CLAMP(f[5], 7) << 25) | (_DX7_CLAMP(f[6], 7) << 28));
    #undef _DX7_CLAMP
}
static inline void dx7_scale_unpack(int32_t packed, int *f) {
    f[0] = packed & 127; f[1] = (packed >> 7) & 127; f[2] = (packed >> 14) & 127;
    f[3] = (packed >> 21) & 3; f[4] = (packed >> 23) & 3;
    f[5] = (packed >> 25) & 7; f[6] = (packed >> 28) & 7;
}

// Does the osc render a unison cluster: a LUT-kind osc whose config differs
// from a single copy at its own pitch?
static inline bool unison_active(const struct synthinfo *s) {
    return s->wave_kind == WAVE_KIND_LUT && (s->unison_count > 1 || s->unison_offset != 0);
}

// synthinfo, but only the things that mods/env can change. one per osc
struct mod_synthinfo {
    float amp;
    float last_amp;    // amplitude smoother
    float pan;
    float last_pan;   // Pan history for interpolation.
    float duty;
    float last_duty;   // Duty history for interpolation.
    float logfreq;
    float last_logfreq;  // for portamento
    float filter_logfreq;
    float last_filter_logfreq;  // filter freq history for smoothing.
    float resonance;
    float feedback;
    float dist_drive;   // Combined per block; dist_block reads it once.
    float dist_mix;
    uint16_t state;      // Used for PCM looping state.
    uint32_t loopstart;  // Used for PCM looping.
    uint32_t loopend;    // Used for PCM looping.
    uint16_t pcm_delay;  // Samples of silence to leave at the head of the note-on block (sample_offset).
    PHASOR fade_phase;   // PCM retrigger: where the note being replaced is, while it fades out.
    PHASOR fade_end;     // PCM retrigger: the position its fade reaches zero at; 0 = no fade running.
    float fade_amp;      // PCM retrigger: the gain the note being replaced had, held while it fades.
};


typedef struct delay_line {
    SAMPLE *samples;
    int len;
    int log_2_len;
    int fixed_delay;
    int next_in;
} delay_line_t;


//#include "delay.h"
#include "sequencer.h"
#include "amy_midi.h"
#include "transfer.h"

///////////////////////////////////////
// config

#define AMY_AUDIO_IS_NONE 0x00
#define AMY_AUDIO_IS_I2S 0x01
#define AMY_AUDIO_IS_USB_GADGET 0x02
#define AMY_AUDIO_IS_MINIAUDIO 0x04

#define AMY_MIDI_IS_NONE 0x0
#define AMY_MIDI_IS_UART 0x01
#define AMY_MIDI_IS_USB_GADGET 0x02
#define AMY_MIDI_IS_MACOS 0x04
#define AMY_MIDI_IS_WEBMIDI 0x08

// AMYboard pins
#define AMYBOARD_LRC 2
#define AMYBOARD_BCLK 8
#define AMYBOARD_DOUT 6
#define AMYBOARD_DIN 9
#define AMYBOARD_MCLK 3
#define AMYBOARD_MIDI_OUT_TYPE_A 14
#define AMYBOARD_MIDI_OUT_TYPE_B 15
#define AMYBOARD_MIDI_IN 21

typedef struct  {
    struct {
        uint8_t chorus : 1;
        uint8_t reverb : 1;
        uint8_t echo : 1;
        uint8_t audio_in : 1;
        uint8_t default_synths : 1;
        uint8_t partials : 1;
        uint8_t custom : 1;
        uint8_t startup_bleep : 1;
    } features;
    struct {
        uint8_t multicore : 1;  // Use secondary cores if available.
        uint8_t multithread : 1;  // Use multitasking (e.g. RTOS threads) if available.
    } platform;
    // midi and audio are potentially bitmasks indicating data routing.
    uint8_t midi;
    uint8_t audio;

    // variables
    uint16_t max_oscs;
    // How many FX buses to run.  Each costs a few KB of
    // always-allocated mix buffers even when idle, plus whatever its FX
    // allocate once they're switched on (a couple of hundred KB for a bus
    // running echo and reverb), so this is worth turning down on small parts.
    uint16_t max_buses;
    uint8_t ks_oscs;
    uint32_t max_sequencer_tags;
    uint32_t max_voices;
    uint32_t max_synths;
    uint32_t max_memory_patches;

    // alternative audio output function
    size_t (*write_samples_fn)(const uint8_t *buffer, size_t buffer_size);

    // Optional hooks for host/platform integration.
    uint8_t (*amy_external_render_hook)(uint16_t osc, SAMPLE *, uint16_t len);
    // Called (from the render task) at the end of each bus' effects chain, after
    // EQ/chorus/echo/reverb but before buses are mixed to the output.  buf is
    // AMY_NCHANS sequential (non-interleaved) channel blocks of len SAMPLEs each.
    // Fires for each bus from 0 up to the highest bus activated so far (which
    // can grow dynamically as buses are touched).
    void (*amy_external_bus_postprocess_hook)(uint16_t bus, SAMPLE *buf, uint16_t len);
    float (*amy_external_coef_hook)(uint16_t channel);
    // A synth with note_output = NOTE_OUTPUT_CV_GATE is putting `volts` on
    // host control output `channel` (0 .. AMY_MAX_CV_OUT-1). Called from
    // the render thread as the note event is applied, so it lands at block
    // resolution rather than at whatever rate the host polls; keep it to a
    // register write or a mailbox post. A note calls it with the queue lock
    // held, so it must not add events. MIDI note output needs no hook --
    // midi_out() already reaches every port a host has wired.
    void (*amy_external_cv_output_hook)(uint8_t channel, float volts);
    void (*amy_external_block_done_hook)(void);
    void (*amy_external_midi_input_hook)(uint8_t *bytes, uint16_t len, uint8_t is_sysex);
    // Like amy_external_midi_input_hook, plus the port the message came in on
    // (AMY_MIDI_PORT_UART / _USB / _LOCAL in amy_midi.h). Both are called if set.
    void (*amy_external_midi_input_port_hook)(uint8_t *bytes, uint16_t len, uint8_t is_sysex, uint8_t port);
    // Called with every run of bytes AMY sends out over MIDI, before (and
    // regardless of) any device interface configured in `midi`, so hosts can
    // forward AMY's MIDI output to transports AMY doesn't drive itself (e.g.
    // BLE MIDI).  May be called from the render/sequencer task; keep it fast.
    void (*amy_external_midi_output_hook)(uint8_t *bytes, uint16_t len);
    void (*amy_external_sequencer_hook)(uint32_t tick_count);
    uint32_t (*amy_external_fopen_hook)(char *filename, const char *mode);
    uint32_t (*amy_external_fwrite_hook)(uint32_t fptr, uint8_t *bytes, uint32_t len);
    uint32_t (*amy_external_fread_hook)(uint32_t fptr, uint8_t *bytes, uint32_t len);
    void (*amy_external_fseek_hook)(uint32_t fptr, uint32_t pos);
    void (*amy_external_fclose_hook)(uint32_t fptr);
    void (*amy_external_file_transfer_done_hook)(const char *filename);
    void (*amy_external_exec_hook)(const char *code);
    void (*amy_external_reboot_hook)(uint8_t mode);
    // Hooks that let a host own features AMY itself does not have: a
    // sequencer, file transfer, device control.  All optional.
    //
    // Called first for every wire message, from amy_add_message() on the
    // sender's thread.  Return true to consume the message; AMY then does
    // nothing with it.  from_sysex says it arrived as a MIDI sysex.
    bool (*amy_external_message_hook)(char *message, bool from_sysex);
    // Called for every 'z' sub-command, before AMY looks at it.  arg points
    // just past the 'z'.  Return how many characters of arg were used; 0
    // leaves the command to AMY.
    uint16_t (*amy_external_wire_command_hook)(char *arg);
    // Called at the top of amy_execute_deltas(), once per block on the
    // render thread, before the events due this block play.  It may add
    // events and messages; they play in this block.
    void (*amy_external_block_start_hook)(void);
    // Called with the payload of every sysex carrying the SPSS manufacturer
    // id (00 03 45), id and F0/F7 removed.  Return true to consume it;
    // false lets AMY treat it as a wire message, as it does with no hook.
    bool (*amy_external_sysex_hook)(uint8_t *payload, uint16_t len, uint8_t port);
    // Called with each MIDI realtime byte received (F8 clock, FA start,
    // FB continue, FC stop), in addition to what AMY does with it.
    void (*amy_external_midi_realtime_hook)(uint8_t byte, uint8_t port);
    // Called on the render thread after a reset carrying RESET_* flags has
    // played, with those flags, no lock held: within the block it played in
    // or the one after.  This is how a host's sequencer hears
    // RESET_SEQUENCER, including the one the overload failsafe sends.
    void (*amy_external_reset_hook)(uint32_t flags);
    // Called (from the render task -- set a flag and return quickly) when the
    // overload failsafe trips.  AMY has already silenced and reset itself.
    void (*amy_external_overload_hook)(float load);

    // CPU overload failsafe (see amy_overload_check).  When the smoothed render
    // load stays at/above overload_threshold for overload_ms, AMY resets itself
    // and plays a bleep rather than wedging the host.  Set threshold to 0 to disable.
    float overload_threshold;
    uint16_t overload_ms;

    // pins for MCU platforms
    int8_t i2s_lrc;
    int8_t i2s_dout;
    int8_t i2s_din;
    int8_t i2s_bclk;
    int8_t i2s_mclk;
    uint16_t i2s_mclk_mult;
    int8_t midi_out;
    int8_t midi_in;
    int8_t midi_uart;

    // memory caps for MCUs
    uint32_t ram_caps_events;
    uint32_t ram_caps_oscs;  // per-osc synth state; defaults to ram_caps_events
    uint32_t ram_caps_sysex;
    uint32_t ram_caps_synth;
    uint32_t ram_caps_block;
    uint32_t ram_caps_fbl;
    uint32_t ram_caps_delay;
    uint32_t ram_caps_sample;

    // device ids for miniaudio platforms
    int8_t capture_device_id;
    int8_t playback_device_id;

} amy_config_t;

typedef struct eq_state {
    SAMPLE eq[3];
    SAMPLE ** eq_coeffs;
    SAMPLE *** eq_delay;
} eq_state_t;

typedef struct reverb_params {
    SAMPLE f1state, f2state, f3state, f4state;
    delay_line_t *delay_1, *delay_2, *delay_3, *delay_4;
    delay_line_t *ref_1, *ref_2, *ref_3, *ref_4, *ref_5, *ref_6;
    SAMPLE lpfcoef;
    SAMPLE lpfgain;
    SAMPLE liveness;
} reverb_params_t;

typedef struct reverb_state {
    SAMPLE level;
    float liveness;
    float damping;
    float xover_hz;
    reverb_params_t *rev;
} reverb_state_t;

typedef struct chorus_config {
    SAMPLE level;     // How much of the delayed signal to mix in to the output, typ F2S(0.5).
    int32_t max_delay;    // Max delay when modulating.  Must be <= DELAY_LINE_LEN
    float lfo_freq;
    float depth;
    delay_line_t *chorus_delay_lines[AMY_MAX_CHANNELS];
    SAMPLE *delay_mod;
} chorus_config_t;

typedef struct echo_config {
    SAMPLE level;  // Mix of echo into output.  0 = Echo off.
    uint32_t delay_samples;  // Current delay, quantized to samples.
    uint32_t max_delay_samples;  // Maximum delay, i.e. size of allocated delay line.
    SAMPLE feedback;  // Gain applied when feeding back output to input.
    SAMPLE filter_coef;  // Echo is filtered by a two-point normalize IIR.  This is the real pole location.
    delay_line_t *echo_delay_lines[AMY_MAX_CHANNELS];
} echo_config_t;


// Low cut on what a bus's chorus, echo and reverb add (bus_fx_lowcut in
// filters.c): two first-order sections per channel, each {x[n-1], y[n-1]}.
typedef struct fx_lowcut_state {
    float hz;      // 3 dB point of the 12 dB/octave slope.  0 = off.
    uint16_t fade; // Crossfade between the uncut effects (0, and the stage is off) and the cut ones.
    SAMPLE coef;   // 1 - pole of each section (see fx_lowcut_set)
    uint8_t coef_shift;  // Without a 64-bit product, coef is a mantissa: 1 - pole = coef * 2^-(16 + coef_shift).
    SAMPLE state[AMY_MAX_CHANNELS][2][2];
} fx_lowcut_state_t;

// Per-bus parameters
typedef struct bus_state {
    // State of fixed dc-blocking HPF
    eq_state_t eq;
    reverb_state_t reverb;
    chorus_config_t chorus;
    echo_config_t echo;
    // Distortion, first in the bus FX chain; per-channel state per
    // dist_block's contract.
    dist_config_t dist;
    dist_state_t dist_state[AMY_MAX_CHANNELS];
    // Output gain: where the last block left it, and the step per sample that takes this block
    // to volume[bus], so a volume change is not a step in the output.  Unset until the bus's
    // first block after start or reset, which takes its volume as it stands.
    SAMPLE volume_scale;
    SAMPLE volume_step;
    fx_lowcut_state_t fx_lowcut;
    float tempo;  // bpm for PCM fit players on this bus; 0 = use the global tempo
} bus_state_t;

// global synth state
typedef struct global_state {
    amy_config_t config;
    uint8_t running;
    uint8_t i2s_is_in_background;  // Flag not to handle I2S in amy_update.
    float *volume;  // Per-bus mix into the final output; max_buses entries.
    float pitch_bend;  // Legacy global pitch bend, will be subsumed per-synth (instrument).
    
    uint16_t delta_qsize;
    struct delta * delta_queue; // start of the sorted queue of deltas to execute.
    struct delta * delta_last_added; // the latest one added, if still queued: see add_delta_to_queue().
    int16_t latency_ms;
    float tempo;
    uint32_t total_blocks;
    uint32_t total_samples;
    float time;
    uint8_t debug_flag;
    // How many buses do we actually have to process?  Raised as deltas play, so
    // an event added on another thread doesn't change it in the middle of a block.
    uint16_t highest_bus;
    SAMPLE hpf_state;
    
    // Transfer
    uint8_t transfer_flag;
    uint8_t * transfer_storage;
    uint32_t transfer_length_bytes;
    uint32_t transfer_stored_bytes; // using this for midi note before file load
    uint32_t transfer_file_handle; // using this for preset number before file load 
    char transfer_filename[MAX_FILENAME_LEN];

    // Sequencer
    uint32_t sequencer_tick_count;
    uint64_t next_amy_tick_us;
    uint32_t us_per_tick;
    // Set by amy_reset_sysclock() on whatever thread asked for the reset;
    // applied and cleared by the render thread between blocks in
    // amy_fill_buffer().  See amy_reset_sysclock() for why the zeroing itself
    // must not happen on the calling thread.
    volatile uint8_t reset_timebase_pending;
    volatile uint32_t reset_hook_flags;   // RESET_* flags played, not yet told to amy_external_reset_hook

    // Buses
    bus_state_t **bus;  // max_buses entries, allocated at amy_start.

    // Smoothed microseconds per render execution.
    uint32_t render_us;
    uint16_t overload_count;  // Consecutive over-threshold blocks.
    // Precomputed overload thresholds
    uint32_t overload_threshold_us;
    uint16_t overload_blocks;

    // Runtime allocation failures since amy_start (see amy_oom).
    uint32_t oom_count;
} global_state_t;


// custom oscillator
struct custom_oscillator {
    void (*init)(void);
    void (*deinit)(void);
    void (*note_on)(uint16_t osc, float freq);
    void (*note_off)(uint16_t osc);
    void (*mod_trigger)(uint16_t osc);
    SAMPLE (*render)(SAMPLE* buf, uint16_t osc);
    SAMPLE (*compute_mod)(uint16_t osc);
};



// Shared structures
extern struct synthinfo** synth;
extern struct mod_synthinfo** msynth;
extern global_state_t amy_global; 

extern output_sample_type * amy_out_block;
extern output_sample_type * amy_in_block;
extern output_sample_type * amy_external_in_block;

int8_t global_init(amy_config_t c);
void global_deinit();
void amy_grab_lock();
void amy_release_lock();
// Held by the render thread across each block, and by an ingest thread across
// a patch load; recursive for its owner. Take it before the queue lock.
void amy_grab_render_lock();
void amy_release_render_lock();
void amy_deltas_reset();
void add_delta_to_queue(struct delta *d);
void amy_add_event_internal(amy_event *e, uint16_t base_osc);
// True if a voice-relative osc number lands inside a voice of oscs_per_voice
// oscs; otherwise prints what was out of range and returns false. An
// oscs_per_voice of 0 means there is no voice context and nothing is checked.
bool osc_ref_within_voice(int rel_osc, uint16_t oscs_per_voice, const char *what);

// oscs_per_voice bounds any osc reference in the event to the voice being
// configured (0 = no voice context, no bound). See osc_ref_within_voice().
void amy_event_to_deltas_queue(amy_event *e, uint16_t base_osc, uint16_t oscs_per_voice);
int web_audio_buffer(float *samples, int length);
void amy_render(uint16_t start, uint16_t end, uint8_t core);
void print_osc_debug(uint16_t i /* osc */, bool show_eg);
void show_debug(uint8_t type) ;
void oscs_deinit() ;
float freq_for_midi_note(float midi_note);
float logfreq_for_midi_note(float midi_note);
float midi_note_for_logfreq(float logfreq);
float logfreq_of_freq(float freq);
float freq_of_logfreq(float logfreq);
float logdrive_of_drive(float drive);
float drive_of_logdrive(float logdrive);
float portamento_ms_to_alpha(uint16_t portamento_ms);
uint16_t alpha_to_portamento_ms(float alpha);
int8_t check_init(amy_err_t (*fn)(), const char *name);
void * malloc_caps(uint32_t size, uint32_t flags);
void * malloc_caps_block(uint32_t size, uint32_t flags);
void * malloc_caps_osc(uint32_t size, uint32_t flags);
void amy_oom(const char *fmt, ...);
// Bus numbers arrive unchecked from the API and the wire protocol ('y9' is
// just an atoi), and every one of them ends up subscripting amy_global.bus[]
// or fbl[], so they have to be range-checked before they're stored anywhere.
// Returns the bus, or AMY_DEFAULT_BUS (with a complaint) if it's out of range.
uint16_t amy_validate_bus(int bus);
void config_reverb(uint16_t bus, float level, float liveness, float damping, float xover_hz);
void config_chorus(uint16_t bus, float level, uint16_t max_delay, float lfo_freq, float depth);
void config_echo(uint16_t bus, float level, float delay_ms, float max_delay_ms, float feedback, float filter_coef);
void config_fx_lowcut(uint16_t bus, float hz);
void fx_lowcut_set(fx_lowcut_state_t *lc, float hz);
void bus_fx_lowcut(SAMPLE *buf, const SAMPLE *dry, fx_lowcut_state_t *lc);
void osc_note_on(uint16_t osc, float initial_freq);
void unison_note_on(uint16_t osc);
void dx7_scale_note_on(uint16_t osc, uint16_t algo_osc);
void chorus_note_on(float initial_freq);

float map_60dB_to_01f(float lin);
float map_01_to_60dBf(float log);

SAMPLE log2_lut(SAMPLE x);
SAMPLE exp2_lut(SAMPLE x);
SAMPLE sin_lut(SAMPLE x);
SAMPLE cos_lut(SAMPLE x);


float atoff(const char *s);
int amy_snprint_float(char *s, size_t n, float v, int decimals, bool trim);  // parse.c: no doubles, no %f
int8_t oscs_init();
void alloc_osc(int osc, uint8_t *max_num_breakpoints_per_bpset_or_null);
void free_osc(int osc);
bool ensure_osc_allocd(int osc, uint8_t *max_num_breakpoints_per_bpset_or_null);
void osc_set_wave_kind(uint16_t osc, uint8_t kind);
void wave_kind_set_defaults(struct synthinfo *psynth);
uint8_t wave_kind_of_wave(uint16_t wave);
osc_dist_t *osc_dist_alloc(uint16_t osc);
extern const osc_dist_t osc_dist_defaults;
void patches_init(int max_memory_patches);
void patches_deinit();
void parse_algo_source(char* message, int16_t *vals);
void hold_and_modify(uint16_t osc) ;
void amy_execute_deltas();
void amy_settle_deltas();  // due deltas only, any thread: no sequencer tick
int16_t * amy_fill_buffer();
int16_t * amy_simple_fill_buffer();  // excute_deltas + render + fill_buffer
uint32_t ms_to_samples(uint32_t ms) ;



// API
void amy_add_message(char *message);
// Parse and play a stored wire message now (a fired sequencer entry).
void amy_play_message(char *message);
// Like amy_add_message but the data is treated as coming from an external
// sysex source, so file transfer routing (transfer_flag) applies.
void amy_send_wire_from_sysex(char *message);
void amy_add_event(amy_event *e);
size_t yield_event_from_message(char *message, amy_event *e, size_t pos);
void handle_ticks_message(char *message);
int amy_parse_message(char * message, amy_event *e);
void amy_start(amy_config_t);
void amy_stop();

int16_t *amy_update();        // in api.c
void amy_platform_init();     // in i2s.c
void amy_platform_deinit();   // in i2s.c
void amy_update_tasks();      // in i2s.c
int16_t *amy_render_audio();  // in i2s.c
size_t amy_i2s_write(const uint8_t *buffer, size_t nbytes);  // in i2s.c

amy_config_t amy_default_config();
void amy_clear_event(amy_event *e);
amy_event amy_default_event();
uint32_t amy_sysclock();
// One-off scheduled wire messages (a leading 't' or 'q'): parked until due,
// then parsed and played.  See api.c.
#ifndef AMY_MAX_SCHEDULED
#define AMY_MAX_SCHEDULED 4096
#endif
void amy_scheduled_check_and_fire(void);   // once per block, from amy_execute_deltas()
void amy_scheduled_reset(void);            // drop everything pending
void amy_scheduled_rebase(uint32_t old_sysclock);  // timebase reset: keep relative times
uint32_t amy_scheduled_count(void);
// Microseconds per sequencer tick (AMY_SEQUENCER_PPQ per quarter note) at the
// tempo that applies to this osc: its own, else its bus's, else the global one.
uint32_t amy_us_per_tick_for_osc(uint16_t osc);
uint64_t amy_sysclock64();

// Wrap-relative comparison for the 32-bit millisecond clock. amy_sysclock()
// rolls over every 2^32 ms (49.7 days), so a plain `now >= then` strands every
// queued event at the rollover -- and, because the delta queue is time-sorted,
// misorders a note_off ahead of its own note_on, leaving the note stuck on.
// Valid as long as the two times are within 2^31 ms (~24.8 days) of each other,
// which holds for everything AMY schedules.
#define AMY_TIME_GEQ(a, b)  ((int32_t)((uint32_t)(a) - (uint32_t)(b)) >= 0)
// CPU overload detection: platform render loops call this once per block.
void amy_overload_check(uint32_t render_us);
void amy_overload_failsafe();
void amy_set_render_load_threshold(float threshold);
float amy_get_render_load();
// Runtime allocation failures since amy_start.  AMY degrades on OOM (silent
// voice, dropped event) instead of crashing; hosts can poll this to detect it.
uint32_t amy_get_oom_count();
int amy_get_output_buffer(output_sample_type * samples);
int amy_get_input_buffer(output_sample_type * samples);
void amy_set_external_input_buffer(output_sample_type * samples);
// Opaque embedder pointer for external-hook rendezvous (see api.c); AMY
// never touches it. Exported on web so page JS and worklet js hooks can
// share a control block in this module's linear memory.
void amy_set_external_hook_context(void *context);
void *amy_get_external_hook_context(void);


#ifdef __EMSCRIPTEN__
void amy_start_web();
void amy_start_web_no_synths();
#endif

// Play the startup bleep with raw oscs / the default sinewave synth voice.
void amy_bleep(uint32_t start);
void amy_bleep_synth(uint32_t start);

// external functions
void amy_restart();
void amy_reset_oscs();
void amy_print_devices();

// ---- Which audio device ---------------------------------------------
//
// config.playback_device_id / capture_device_id are INDICES into
// miniaudio's enumeration, and amy_print_devices() has been the only way
// to see that list -- fine for a command line, no use to a host with a
// menu or a settings pane to fill in. These name it.
//
// The order is exactly the one those two ids index, so a host can list
// the names, take a pick, and store the index straight into the config.
// Answers 0 on a platform whose audio is not miniaudio (the ESP32, the
// Pico, Arduino), so a host may call them unconditionally.
#define AMY_AUDIO_DEVICE_OUT 0
#define AMY_AUDIO_DEVICE_IN  1

uint32_t amy_audio_device_count(uint8_t dir);
// The device name, into buf. Returns the length written, or 0 for an
// index that is out of range -- in which case buf is left holding an
// empty string, so a caller may skip the check.
uint32_t amy_audio_device_name(uint8_t dir, uint32_t index, char *buf, uint32_t buflen);
void amy_set_custom(struct custom_oscillator* custom);
void amy_reset_sysclock();

extern int parse_int_list_message32(char *message, int32_t *vals, int max_num_vals, int32_t skipped_val);
extern int parse_int_list_message16(char *message, int16_t *vals, int max_num_vals, int16_t skipped_val);
extern void reset_osc_by_pointer(struct synthinfo *psynth, struct mod_synthinfo *pmsynth);
extern void reset_osc(uint16_t i );

// Values for midi_mapping.type
#define MIDI_MAP_TYPE_ANY (-1)
#define MIDI_MAP_TYPE_CC (0)
#define MIDI_MAP_TYPE_NOTE (1)
#define MIDI_MAP_TYPE_CC_OUT (2)  // midi_cc_output (iC): param changes out as CCs

// Value for code (or note) that matches anything
#define MIDI_MAP_CODE_ANY (-1)

// How many channels we consider for tracking active MIDI channels.
#define AMY_NUM_MIDI_CHANNELS 16

// A mapping can name AMY parameters directly instead of carrying a wire
// command: ic<C>,<L>,<N>,<X>,<O>,<P>[,<OSC>][,<P>,<OSC>...] (issue #1175).
// OSC is voice-relative; a lone P means osc 0 of each voice.
#define MIDI_MAP_MAX_TARGETS 4
struct midi_param_target {
    uint16_t param;  // enum params
    uint16_t osc;    // voice-relative
};
// Can this param be set by a direct mapping?  (see param_fields in midi_mappings.c)
extern bool amy_param_is_settable(int param);
// Set the amy_event field for `param` to `value`, in amy.send() units; an
// osc-scope param also sets e->osc.  False if the param isn't settable.
extern bool amy_event_set_param(amy_event *e, int param, uint16_t osc, float value);
// midi_cc_output: send any watched parameter change in this synth event out
// as a MIDI CC.
extern void midi_cc_output_handle_event(amy_event *e);

extern int midi_store_mapping(int channel, int type, int code, int is_log, float min_val, float max_val, float offset_val, const char *message, size_t message_len);
extern int midi_clear_mapping(int channel, int type, int code);
extern bool midi_fetch_mapping_command(int channel, int type, int code, char *s, size_t len);
extern void midi_mapping_debug();
extern void midi_mappings_init();
extern void midi_mappings_deinit();
extern void midi_clear_channel_mappings(int channel, int type);
extern bool midi_mappings_exist_for_channel(int channel);
extern void substitute_midi_special_values(char *dest, const char *src, int channel, int code, float value);
// Entry point for raw MIDI bytes: unpacks byte 0 and hands off below.
extern void midi_msg_handler(uint8_t * bytes, uint16_t len, uint8_t is_sysex_unused, uint32_t time);
// The functions below take the MIDI status byte already decoded -- `status` is the
// status nibble (0x80/0x90/0xB0...) and `channel` the 1-based channel -- with `data`
// pointing at the `len` data bytes that follow.  Callers unpack byte 0 themselves,
// which lets patches.c pass a synth number larger than the 16 a status byte can hold.
// As midi_message_handler, but any events produced by the mapping are converted to deltas
// on `queue` instead of being played, unless queue is NULL or the global delta queue.
extern void midi_message_handler_to_queue(uint8_t status, uint16_t channel, uint8_t * data, uint16_t len, uint32_t time, amy_event *base_event);
// Generator function for midi_message_handler.  Returns series of modified events while state is returned non-NULL.
extern void *yield_midi_message_handler_events(uint8_t status, uint16_t channel, uint8_t * data, uint16_t len, uint32_t time, amy_event *event, void *state);

extern float cv_inputs[AMY_MAX_CV_IN];
#ifdef __EMSCRIPTEN__
// Web CV input voltages, sampled from JS each block (defined in libminiaudio-audio.c).
extern float amy_web_cv_1;
extern float amy_web_cv_2;
#endif
extern void cv_trigger_debug(void);
extern void cv_trigger_new(uint8_t trigger_cv, float thresh_high, float thresh_low, uint8_t pitch_cv, float pitch_scale, float pitch_offset, char *message_template);
extern void cv_trigger_init(void);
extern void cv_trigger_deinit(void);
extern void cv_trigger_clear_mappings(int gate_cv);

// note_output.c -- cv_trigger's mirror: a synth's note events out to
// CV/gate or MIDI instead of to its oscillators.
extern uint8_t note_output_mode_for(uint8_t synth);
extern bool note_output_handle_event(amy_event *e);
// Plays a NOTE_OUTPUT_* delta; called from play_delta.
extern void note_output_play_delta(struct delta *d);
// If synth has a MIDI note output, its channel (1..16) and forward_midi_in.
extern bool note_output_midi_channel(uint8_t synth, uint8_t *channel, bool *forward_midi_in);
extern void note_output_config(uint8_t synth, int mode, float *args, int num_args);
extern void note_output_all_off(uint8_t synth);
extern void note_output_all_gates_off(void);
extern void note_output_reset(void);
extern int note_output_emit_command(uint8_t synth, char *buf, size_t len);
// Read the external CV and run triggers.
extern void update_external_cv_in(void);

// Testing-oriented facility to pull External CV input from a mod osc
extern void cv_from_osc_init(void);
extern void cv_from_osc_deinit(void);
extern void set_cv_from_osc(int cv_channel, int osc);


extern float render_am_lut(float * buf, float step, float skip, float incoming_amp, float ending_amp, const float* lut, int16_t lut_size, float *mod, float bandwidth);
extern void algo_init();
extern void algo_deinit();
extern void pcm_init();
extern void pcm_deinit();
extern void custom_init();
extern void custom_deinit();

void my_srand48(uint32_t seedval);

void audio_in_note_on(uint16_t osc, uint8_t channel);
void external_audio_in_note_on(uint16_t osc, uint8_t channel);
SAMPLE render_audio_in(SAMPLE * buf, uint16_t osc, uint8_t channel);
SAMPLE render_external_audio_in(SAMPLE *buf, uint16_t osc, uint8_t channel);

extern SAMPLE render_ks(SAMPLE * buf, uint16_t osc); 
extern SAMPLE render_sine(SAMPLE * buf, uint16_t osc); 
#ifdef AMY_WAVETABLE
// A wavetable is a run of single cycles of this length (waveeditonline's layout).
#define WAVETABLE_SAMPLES_PER_CYCLE 256
#define WAVETABLE_LOG2_SAMPLES_PER_CYCLE 8
extern SAMPLE render_wavetable(SAMPLE * buf, uint16_t osc); 
#endif
extern SAMPLE render_fm_sine(SAMPLE *buf, uint16_t osc, SAMPLE *mod, SAMPLE feedback_level, uint16_t algo_osc, SAMPLE mod_amp);
extern SAMPLE render_pulse(SAMPLE * buf, uint16_t osc); 
extern SAMPLE render_saw_down(SAMPLE * buf, uint16_t osc);
extern SAMPLE render_saw_up(SAMPLE * buf, uint16_t osc);
extern SAMPLE render_triangle(SAMPLE * buf, uint16_t osc); 
extern SAMPLE render_noise(SAMPLE * buf, uint16_t osc); 
extern SAMPLE render_envelope(SAMPLE *buf, uint16_t osc);
extern SAMPLE render_pcm(SAMPLE * buf, uint16_t osc);
extern SAMPLE render_algo(SAMPLE * buf, uint16_t osc, uint8_t core) ;
extern SAMPLE render_partial(SAMPLE *buf, uint16_t osc) ;
extern void partials_note_on(uint16_t osc);
extern void partials_note_off(uint16_t osc);
extern void interp_partials_note_on(uint16_t osc);
extern void interp_partials_note_off(uint16_t osc);
extern int interp_partials_max_partials_for_patch(int interp_partials_patch_number);
extern void patches_load_patch(amy_event *e); 
extern void patches_event_has_voices(amy_event *e);
extern void patches_reset_patch(int patch_number);
extern void patches_reset();
extern void snprintfloat(char *s, size_t max_len, float val);
extern int sprint_event(amy_event *e, char *s, size_t len, bool wirecode);
extern void fprintf_event_stderr(amy_event *e);
extern void *yield_synth_events(uint8_t synth, struct amy_event *event, bool include_fx, void *state);
extern void *yield_synth_commands(uint8_t synth, char *s, size_t len, bool include_fx, void *state);
extern void *yield_bus_commands(char *s, size_t len, void *state);
extern void set_event_for_bus_fx(amy_event *event, uint16_t bus, global_state_t *state);
extern int size_of_amy_event(void);
extern bool event_addresses_bus(amy_event *e);
extern bool event_addresses_synth(amy_event *e);
extern bool event_addresses_oscs(amy_event *e);

// osc -> (amy) voice ownership map (patches.c); AMY_UNSET for oscs outside any voice.
// uint16_t, like every other voice index: a uint8_t here silently truncated
// voice numbers once max_voices went over 255.
extern uint16_t *osc_to_voice;

extern void patches_append_event(amy_event *e);
extern void all_notes_off();
extern void patches_debug();
extern void patches_store_patch(amy_event *e, char * message);
extern int instruments_max_instruments();
extern void instruments_init(int num_instruments);
extern void instruments_deinit();
extern void instruments_reset();
extern void instrument_add_new(int instrument_number, int num_voices, uint16_t *amy_voices, uint16_t patch_number, uint16_t oscs_per_voice, uint16_t bus, uint32_t flags);
extern void instrument_release(int instrument_number);
extern void instrument_change_number(int old_instrument_number, int new_instrument_number);
// "no voice" sentinel. Must stay outside the range of a real voice index:
// the functions below return either this or an amy voice number, and both
// are uint16_t, so 255 stopped being a safe choice once max_voices could
// exceed it.
#define _INSTRUMENT_NO_VOICE (UINT16_MAX)
extern uint16_t instrument_voice_for_note_event(int instrument_number, int note, bool is_note_off, bool *pstolen);
extern bool instrument_number_exists(int instrument_number, const char *tag);
extern int instrument_get_num_voices(int instrument_number, uint16_t *amy_voices);
extern int instrument_all_notes_off(int instrument_number, uint16_t *amy_voices);
extern int instrument_sustain(int instrument_number, bool sustain, uint16_t *amy_voices);
extern int instrument_get_patch_number(int instrument_number);
extern int instrument_get_oscs_per_voice(int instrument_number);
extern uint32_t instrument_get_flags(int instrument_number);
extern void instrument_set_flags(int instrument_number, uint32_t flags);
extern int instrument_get_bus(int instrument_number);
extern float instrument_get_level(int instrument_number);
extern void instrument_set_level(int instrument_number, float level);
// Per-render lookup: the level of the instrument owning this (amy) voice, 1.0 if none.
extern float instrument_level_for_voice(uint16_t voice);
extern void instrument_set_bus(int instrument_number, uint16_t bus);
extern uint16_t instrument_noteon_delay_ms(int instrument_number);
extern void instrument_set_noteon_delay_ms(int instrument_number, uint16_t noteon_delay_ms);
extern bool instrument_grab_midi_notes(int instrument_number);
extern void instrument_set_grab_midi_notes(int instrument_number, bool grab_midi_notes);
extern int instrument_bank_number(int instrument_number);
extern void instrument_set_bank_number(int instrument_number, int bank_number);

extern SAMPLE render_partials(SAMPLE *buf, uint16_t osc);
extern SAMPLE render_custom(SAMPLE *buf, uint16_t osc) ;

extern SAMPLE compute_mod_pulse(uint16_t osc);
extern SAMPLE compute_mod_noise(uint16_t osc);
extern SAMPLE compute_mod_sine(uint16_t osc);
extern SAMPLE compute_mod_saw_up(uint16_t osc);
extern SAMPLE compute_mod_saw_down(uint16_t osc);
extern SAMPLE compute_mod_triangle(uint16_t osc);
extern SAMPLE compute_mod_pcm(uint16_t osc);
extern SAMPLE compute_mod_custom(uint16_t osc);

extern void sine_note_on(uint16_t osc, float initial_freq); 
extern void wavetable_note_on(uint16_t osc, float initial_freq); 
extern void fm_sine_note_on(uint16_t osc, uint16_t algo_osc); 
extern void saw_down_note_on(uint16_t osc, float initial_freq); 
extern void saw_up_note_on(uint16_t osc, float initial_freq); 
extern void triangle_note_on(uint16_t osc, float initial_freq); 
extern void pulse_note_on(uint16_t osc, float initial_freq); 
extern void noise_note_on(uint16_t osc);
extern void pcm_note_on(uint16_t osc);
extern void pcm_note_off(uint16_t osc);
extern void custom_note_on(uint16_t osc, float freq);
extern void custom_note_off(uint16_t osc);
extern void partial_note_on(uint16_t osc);
extern void partial_note_off(uint16_t osc);
extern void algo_note_on(uint16_t osc, float freq);
extern void algo_note_off(uint16_t osc);
extern void ks_note_on(uint16_t osc, float freq);
extern void sine_mod_trigger(uint16_t osc);
extern void saw_down_mod_trigger(uint16_t osc);
extern void saw_up_mod_trigger(uint16_t osc);
extern void triangle_mod_trigger(uint16_t osc);
extern void pulse_mod_trigger(uint16_t osc);
extern void pcm_mod_trigger(uint16_t osc);
extern void custom_mod_trigger(uint16_t osc);
extern int16_t * pcm_load(uint16_t preset_number, uint32_t length, uint32_t samplerate, uint8_t channels, float midinote, uint32_t loopstart, uint32_t loopend);
#ifdef AMY_WAVETABLE
// Wavetable pitch ladders (docs/synth.md, WAVETABLE; zW on the wire). build
// computes all of a preset's rungs (a 64-frame table takes about 90 ms on a
// 240 MHz ESP32-S3) on about 2 KB of the calling thread's stack and returns 0,
// with a log line, when nothing was built: the preset is not a memory or
// built-in wavetable preset, not a mono table of 16,384 samples, still being
// written by a z load, unloaded or reloaded during the build (checked under
// the render lock before anything is published), or there is no RAM.
// Called again, it rewrites them in place from the current table, so a
// block rendered meanwhile may read a rung half rewritten (publishing and
// taking back the set are the atomic steps). Call build and free off the render
// thread where there is another (on it a call works and the audio waits for
// the build), one at a time per preset, not while that preset is being
// loaded or unloaded (the check above covers the publish, not the unlocked
// reads or an in-place rebuild's writes), and without the
// queue lock: each takes the render lock to publish or take back the set, so a
// block reads all of it or none. Unloading the preset, or loading new data on
// its number (over a built-in wavetable too), frees its rungs the same way.
#define AMY_WAVETABLE_LADDER_RUNGS 4
extern int pcm_wavetable_ladder_build(uint16_t preset_number);
extern void pcm_wavetable_ladder_free(uint16_t preset_number);
extern const LUT *pcm_wavetable_lutset(uint16_t preset_number);
// Log why a WAVETABLE osc is silent, if its preset streams from a file.
extern void pcm_warn_if_streamed_wavetable(uint16_t osc);
#endif
extern const int16_t *pcm_get_sample_ram_for_preset(uint16_t preset_number, uint32_t *length);
// Samples from memory, for hosts: make a silent in-memory preset, then copy
// int16 PCM into it a buffer at a time.  This is what replaces sending a
// sample over the wire.  Safe from any thread.
int32_t amy_pcm_alloc(uint16_t preset, uint32_t frames, uint32_t samplerate, uint8_t channels,
                      float midinote, uint32_t loopstart, uint32_t loopend);
int32_t amy_pcm_write(const uint8_t *data, uint32_t n_bytes, uint16_t preset, uint32_t offset);
extern const int16_t *pcm_get_memory_preset(uint16_t preset_number, uint32_t *frames, uint8_t *channels, uint32_t *samplerate, float *midinote);
extern int pcm_load_file();
// Guard against configuring a PCM loop on a file-backed (streamed) preset,
// which can never loop. Called with the PROPOSED mode and preset as each is
// set; returns false if that command should be dropped (having warned).
// mode_is_the_new_part picks which of the two the message blames.
extern bool pcm_loop_config_allowed(uint16_t osc, uint16_t mode, uint16_t preset_number,
                                    bool mode_is_the_new_part);
extern void pcm_unload_preset(uint16_t preset_number);
extern void pcm_unload_all_presets();

// filters
extern void filters_init(uint16_t bus);
extern void filters_deinit(uint16_t bus);
extern SAMPLE filter_process(SAMPLE * block, uint16_t osc, SAMPLE max_value);
extern SAMPLE dist_block(SAMPLE * block, uint16_t len,
                         const dist_config_t *cfg, dist_state_t *st);
extern SAMPLE dist_process(SAMPLE * block, uint16_t osc);
extern void dist_process_bus(uint16_t bus, SAMPLE *busbuf);
extern void parametric_eq_process(uint16_t bus, SAMPLE *block);
extern void parametric_eq_update(uint16_t bus);
extern void reset_filter(uint16_t osc);
extern void reset_parametric(uint16_t bus);
extern float dsps_sqrtf_f32_ansi(float f);
extern int8_t dsps_biquad_gen_lpf_f32(SAMPLE *coeffs, float f, float qFactor);
extern int8_t dsps_biquad_f32_ansi(const SAMPLE *input, SAMPLE *output, int len, SAMPLE *coef, SAMPLE *w);
extern SAMPLE scan_max(SAMPLE* block, int len);
// Use the esp32 optimized biquad filter if available
#ifdef ESP_PLATFORM

// On Arduino, something doesn't allow ESP_TASK_PRIO_MAX in tasks
// A host may set these before including amy.h: one with a USB audio
// device has a packet pump that must run every millisecond and so has
// to sit ABOVE the render tasks, which is impossible while they own
// the ceiling.
#ifndef AMY_RENDER_TASK_PRIORITY
#ifdef ARDUINO
#define AMY_RENDER_TASK_PRIORITY (ESP_TASK_PRIO_MAX - 5)
#else
// (ESP_TASK_PRIO_MAX - 1) is the highest available priority under FreeRTOS (at least in esp-idf 6.0).
#define AMY_RENDER_TASK_PRIORITY (ESP_TASK_PRIO_MAX - 1)
#endif
#endif
#ifndef AMY_FILL_BUFFER_TASK_PRIORITY
#ifdef ARDUINO
#define AMY_FILL_BUFFER_TASK_PRIORITY (ESP_TASK_PRIO_MAX - 5)
#else
#define AMY_FILL_BUFFER_TASK_PRIORITY (ESP_TASK_PRIO_MAX - 1)
#endif
#endif
#define AMY_RENDER_TASK_COREID (0)
// Single-core chips (ESP32-C3, -C6, -H2, -S2) have no core 1: pinning a task there fails at boot.
#define AMY_FILL_BUFFER_TASK_COREID ((portNUM_PROCESSORS) > 1 ? 1 : 0)
#define AMY_RENDER_TASK_STACK_SIZE (12 * 1024) // 8
#define AMY_FILL_BUFFER_TASK_STACK_SIZE (16 * 1024) // 16
#define AMY_RENDER_TASK_NAME      "amy_r_task"
#define AMY_FILL_BUFFER_TASK_NAME "amy_fb_task"
#include "esp_err.h"
#endif

// envelopes
extern SAMPLE compute_breakpoint_scale(uint16_t osc, uint8_t bp_set, uint16_t sample_offset);
extern SAMPLE compute_mod_scale(uint16_t osc, uint16_t which_source);
extern SAMPLE compute_mod_value(uint16_t mod_osc);
extern void retrigger_mod_source(uint16_t osc);

// deltas
extern void deltas_pool_init();
extern void deltas_pool_free();
extern struct delta *delta_get(struct delta *d);  // clone existing delta values if d not NULL.
extern struct delta *delta_release(struct delta *d);  // returns d->next of the node just released.
extern void delta_release_list(struct delta *d);  // releases a whole list of deltas.
extern int32_t delta_list_len(struct delta *d);
extern int32_t delta_num_free();  // The size of the remaining pool.

extern int peek_stack(const char *tag);

#endif
