// DAn Ellis and Brian Whitman
// brian@variogr.am / dan.ellis@gmail.com

#include "amy.h"
#include "delay.h"
#include <stdarg.h>

// A microsecond wall clock, used for the per-block render load measure and (under
// AMY_DEBUG) the profiler.
#ifdef ESP_PLATFORM
#include "esp_timer.h"
int64_t amy_get_us() { return esp_timer_get_time(); }
#elif defined PICO_ON_DEVICE
#include "pico/time.h"
int64_t amy_get_us() { return to_us_since_boot(get_absolute_time()); }
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
int64_t amy_get_us() {
    LARGE_INTEGER freq, count;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&count);
    return (int64_t)(count.QuadPart * 1000000LL / freq.QuadPart);
}
#else
#include <sys/time.h>
int64_t amy_get_us() { struct timeval tv; gettimeofday(&tv,NULL); return tv.tv_sec*(uint64_t)1000000+tv.tv_usec; }
#endif

#ifdef AMY_DEBUG

const char* profile_tag_name(enum itags tag) {
    switch (tag) {
        case RENDER_OSC_WAVE: return "RENDER_OSC_WAVE";
        case COMPUTE_BREAKPOINT_SCALE: return "COMPUTE_BREAKPOINT_SCALE";
        case HOLD_AND_MODIFY: return "HOLD_AND_MODIFY";
        case FILTER_PROCESS: return "FILTER_PROCESS";
        case FILTER_PROCESS_STAGE0: return "FILTER_PROCESS_STAGE0";
        case FILTER_PROCESS_STAGE1: return "FILTER_PROCESS_STAGE1";
        case DIST_PROCESS: return "DIST_PROCESS";
        case ADD_DELTA_TO_QUEUE: return "ADD_DELTA_TO_QUEUE";
        case AMY_ADD_DELTA: return "AMY_ADD_DELTA";
        case PLAY_DELTA: return "PLAY_DELTA";
        case MIX_WITH_PAN: return "MIX_WITH_PAN";
        case AMY_RENDER: return "AMY_RENDER";
        case AMY_EXECUTE_DELTAS: return "AMY_EXECUTE_DELTAS";
        case AMY_FILL_BUFFER: return "AMY_FILL_BUFFER";
        case RENDER_LUT_FM: return "RENDER_LUT_FM";
        case RENDER_LUT_FB: return "RENDER_LUT_FB";
        case RENDER_LUT: return "RENDER_LUT";
        case RENDER_LUT_CUB: return "RENDER_LUT_CUB";
        case RENDER_LUT_FM_FB: return "RENDER_LUT_FM_FB";
        case RENDER_LPF_LUT: return "RENDER_LPF_LUT";
        case DSPS_BIQUAD_F32_ANSI_SPLIT_FB: return "DSPS_BIQUAD_F32_ANSI_SPLIT_FB";
        case DSPS_BIQUAD_F32_ANSI_SPLIT_FB_TWICE: return "DSPS_BIQUAD_F32_ANSI_SPLIT_FB_TWICE";
        case DSPS_BIQUAD_F32_ANSI_COMMUTED: return "DSPS_BIQUAD_F32_ANSI_COMMUTED";
        case PARAMETRIC_EQ_PROCESS: return "PARAMETRIC_EQ_PROCESS";
        case HPF_BUF: return "HPF_BUF";
        case SCAN_MAX: return "SCAN_MAX";
        case DSPS_BIQUAD_F32_ANSI: return "DSPS_BIQUAD_F32_ANSI";
        case BLOCK_NORM: return "BLOCK_NORM";
        case CALIBRATE: return "CALIBRATE";
        case AMY_ESP_FILL_BUFFER: return "AMY_ESP_FILL_BUFFER";
        case NO_TAG: return "NO_TAG";
   }
   return "ERROR";
}
struct profile profiles[NO_TAG];
uint64_t profile_start_us = 0;

void amy_profiles_init() {
    for(uint8_t i=0;i<NO_TAG;i++) { AMY_PROFILE_INIT(i) } 
} 
void amy_profiles_print() { for(uint8_t i=0;i<NO_TAG;i++) { AMY_PROFILE_PRINT(i) } amy_profiles_init(); }
#else
void amy_profiles_init()  {}
void amy_profiles_print() {}
#endif


// Use the tiny built-in PCM set by default across platforms.
#if defined(AMY_NO_BUILTIN_PCM)
// No built-in samples, for targets short of flash (saves ~100 KB, ~265 KB
// with AMY_WAVETABLE). With pcm_samples 0, AMY skips
// pcm_init and doesn't render PCM oscillators at all.
#define PCM_AMY_SAMPLE_RATE 22050
const int16_t pcm[1] PROGMEM = {0};
const uint16_t pcm_samples = 0;
const uint16_t pcm_wavetable_base = 0;
const uint16_t pcm_wavetable_samples = 0;
const uint32_t pcm_wavetable_len = 0;
const pcm_map_t pcm_map[1] PROGMEM = {{0, 0, 0, 0, 0}};
#elif defined(GAMMA9001)
// The Gamma9001 builds (Tulip, AMYboard, web) bake the full TR-808 bank as
// their ROM set; the other Gamma9001 banks stream from gamma9001_pcm (pcm.c).
#include "pcm_gamma808.h"
#else
#include "pcm_tiny.h"
#endif

#include "clipping_lookup_table.h"


// Three locks, always taken in this order when more than one is needed:
//
//   sender lock  makes the sending threads take turns at the delta ring (see
//                add_delta_to_queue). Nothing that holds the render lock takes
//                it, so a render never waits for a sender to finish with it.
//   render lock  held by the render thread for a whole block (flush, render,
//                mix), and by an ingest thread for the flush it runs before a
//                patch load. So a load's frees and resets can't run while a
//                render is reading oscs. Only the flush, not the load: a load
//                takes tens of ms on an ESP32-S3, far longer than a block.
//                Recursive for its owner: a render-thread hook or sequenced
//                message can load a patch mid-block, and the render thread's
//                own amy_execute_deltas() takes it inside the block's hold.
//                Whoever holds it owns the sorted delta queue and its pool.
//   queue lock   guards the sequencer's table and a timebase reset, held
//                briefly.
//
// An ordinary event takes only the sender lock, so a note-on never waits for a
// render, or for deltas being played, unless the ring is full.
//
// Each platform supplies a plain lock; the recursion is built on top, below,
// from a per-thread depth count.

// AMY_THREADS is set below where the platform has threads, so locks that lock.
#if defined(_MSC_VER)
#define AMY_TLS __declspec(thread)
#else
#define AMY_TLS _Thread_local
#endif

#ifdef __EMSCRIPTEN__
#define AMY_THREADS
#include <emscripten/threading.h>
#include <emscripten/wasm_worker.h>
typedef emscripten_lock_t amy_lock_t;
static void lock_init(amy_lock_t *l) { emscripten_lock_init(l); }
static void lock_take(amy_lock_t *l) { emscripten_lock_busyspin_wait_acquire(l, 100); }
static void lock_give(amy_lock_t *l) { emscripten_lock_release(l); }
#define AMY_THREAD_LOCAL AMY_TLS

#elif defined _WIN32
#define AMY_THREADS
typedef CRITICAL_SECTION amy_lock_t;
static void lock_init(amy_lock_t *l) { InitializeCriticalSection(l); }
static void lock_take(amy_lock_t *l) { EnterCriticalSection(l); }
static void lock_give(amy_lock_t *l) { LeaveCriticalSection(l); }
#define AMY_THREAD_LOCAL AMY_TLS

#elif defined _POSIX_THREADS
#define AMY_THREADS
typedef pthread_mutex_t amy_lock_t;
static void lock_init(amy_lock_t *l) { pthread_mutex_init(l, NULL); }
static void lock_take(amy_lock_t *l) { pthread_mutex_lock(l); }
static void lock_give(amy_lock_t *l) { pthread_mutex_unlock(l); }
#define AMY_THREAD_LOCAL AMY_TLS

#elif defined ESP_PLATFORM
#define AMY_THREADS
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
// A FreeRTOS mutex, so a low-priority task holding it is boosted while the
// render task waits on it.
typedef SemaphoreHandle_t amy_lock_t;
static void lock_init(amy_lock_t *l) { *l = xSemaphoreCreateMutex(); }
static void lock_take(amy_lock_t *l) { xSemaphoreTake(*l, portMAX_DELAY); }
static void lock_give(amy_lock_t *l) { xSemaphoreGive(*l); }
#define AMY_THREAD_LOCAL AMY_TLS

#else
// Single-threaded (or not yet locked) platforms.
typedef int amy_lock_t;
static void lock_init(amy_lock_t *l) { (void)l; }
static void lock_take(amy_lock_t *l) { (void)l; }
static void lock_give(amy_lock_t *l) { (void)l; }
// No threads to tell apart, and no promise of thread-local storage.
#define AMY_THREAD_LOCAL
#endif

amy_lock_t amy_queue_lock;   // extern in amy.h on Windows and POSIX
static amy_lock_t amy_render_lock;
static amy_lock_t amy_sender_lock;
// How deep this thread is in the render lock. Thread-local, so each thread
// sees only its own nesting and nothing is shared: > 0 means this thread
// holds the lock.
static AMY_THREAD_LOCAL int render_lock_depth = 0;

void amy_grab_lock() {
    lock_take(&amy_queue_lock);
}
void amy_release_lock() {
    lock_give(&amy_queue_lock);
}

void amy_grab_render_lock() {
    if (render_lock_depth++ > 0)  return;   // already ours
    lock_take(&amy_render_lock);
}
void amy_release_render_lock() {
    if (--render_lock_depth == 0)
        lock_give(&amy_render_lock);
}

void amy_init_lock() {
    lock_init(&amy_queue_lock);
    lock_init(&amy_render_lock);
    lock_init(&amy_sender_lock);
}



// Global state 
global_state_t amy_global;
// set of deltas for the fifo to be played
struct delta * deltas;
// state per osc as multi-channel synthesizer that the scheduler renders into
struct synthinfo ** synth;
// envelope-modified per-osc state
struct mod_synthinfo ** msynth;

// Two mixing blocks, one per core of rendering
// Inner arrays are max_buses long, allocated in oscs_init.
SAMPLE **fbl[AMY_MAX_CORES];
SAMPLE **per_osc_fb[AMY_MAX_CORES];
SAMPLE core_max[AMY_MAX_CORES];

// Public pointer to recently-emitted waveform block.
output_sample_type * amy_out_block = NULL;
// Audio input blocks. Filled by the audio implementation before rendering.
// For live audio input from a codec, AUDIO_IN0 / 1
output_sample_type * amy_in_block;
// For generated audio streams, AUDIO_EXT0 / 1
output_sample_type * amy_external_in_block;
// output_block -- what gets sent to the dac -- -32768...32767 (int16 le)
output_sample_type * output_block_0;
output_sample_type * output_block_1;
output_sample_type * output_block;




// Alignment of each osc's state block and of its parts (alloc_osc).  The
// block lives in PSRAM on ESP32-S3 boards, where render time depends on how
// synthinfo, mod_synthinfo and the breakpoints sit on cache lines.  Unaligned,
// where mod_synthinfo and the breakpoints landed followed sizeof(struct
// synthinfo): a 12-byte change moved the AMYboard speedtest by +29us.
// Aligned to 32 bytes it is ~33us faster.
#define AMY_OSC_ALIGN 32u
#define AMY_OSC_ROUND(x) (((x) + AMY_OSC_ALIGN - 1) & ~(AMY_OSC_ALIGN - 1))

#ifndef MALLOC_CAPS_DEFINED
  #define MALLOC_CAPS_DEFINED
  void * malloc_caps(uint32_t size, uint32_t flags) {
    void *result;
  #ifdef ESP_PLATFORM
    result = heap_caps_malloc(size, flags);
  #else
    // ignore flags
    result = malloc(size);
  #endif
    //if (size > 400000) abort();
    //fprintf(stderr, "malloc(%ld) @0x%lx\n", size, result);
    return result;
  }

  // 16-byte-aligned allocator for the sample-block buffers the ESP32-S3 PIE
  // clear/copy path walks (the FM-operator scratch used by zero()/copy() in
  // algorithms.c). Alignment lets those take the 128-bit vector path instead of
  // the bzero/bcopy fallback; it is a speed matter, never a correctness one.
  // Kept separate from malloc_caps() because most AMY allocations are small
  // structs and aligned allocation over-allocates per block. free(p) is
  // unchanged: under IDF free() == heap_caps_free(), the correct deallocator
  // for heap_caps_aligned_alloc (heap_caps_aligned_free is deprecated).
  void * malloc_caps_block(uint32_t size, uint32_t flags) {
  #if defined(ESP_PLATFORM) && defined(CONFIG_IDF_TARGET_ESP32S3)
    return heap_caps_aligned_alloc(16, (size + 15u) & ~15u, flags);
  #else
    return malloc_caps(size, flags);
  #endif
  }

  // Allocator for each osc's state block (see alloc_osc), aligned to
  // AMY_OSC_ALIGN.  Like malloc_caps_block it is a speed matter only, and
  // free(p) is still the deallocator.
  void * malloc_caps_osc(uint32_t size, uint32_t flags) {
  #ifdef ESP_PLATFORM
    return heap_caps_aligned_alloc(AMY_OSC_ALIGN, AMY_OSC_ROUND(size), flags);
  #else
    return malloc_caps(size, flags);
  #endif
  }
#endif

// All runtime allocation failures report through here: count, log, and under
// AMY_DEBUG abort() at the cause instead of degrading silently. Only the
// first failure is logged: this can run on the render thread, where stdio
// blocks, and failed allocations retry (and re-fail) on every note-on.
// Poll amy_get_oom_count() for ongoing failures.
void amy_oom(const char *fmt, ...) {
    if (++amy_global.oom_count == 1) {
        va_list ap;
        va_start(ap, fmt);
        vfprintf(stderr, fmt, ap);
        va_end(ap);
    }
#ifdef AMY_DEBUG
    abort();
#endif
}

uint32_t amy_get_oom_count() {
    return amy_global.oom_count;
}

uint16_t amy_validate_bus(int bus) {
    if (bus < 0 || bus >= amy_global.config.max_buses) {
        fprintf(stderr, "bus %d out of range 0..%d, using bus %d\n",
                bus, amy_global.config.max_buses - 1, AMY_DEFAULT_BUS);
        return AMY_DEFAULT_BUS;
    }
    return (uint16_t)bus;
}


void dealloc_echo_delay_lines(uint16_t bus) {
    for (int c = AMY_NCHANS - 1; c >= 0; --c) {
        if (amy_global.bus[bus]->echo.echo_delay_lines[c])
            free_delay_line(amy_global.bus[bus]->echo.echo_delay_lines[c]);
        amy_global.bus[bus]->echo.echo_delay_lines[c] = NULL;
    }
}

bool alloc_echo_delay_lines(uint16_t bus, uint32_t max_delay_samples) {
    bool success = true;
    for (int c = 0; c < AMY_NCHANS; ++c) {
        delay_line_t *delay_line = new_delay_line(max_delay_samples, 0, amy_global.config.ram_caps_delay);
        if (delay_line) {
            amy_global.bus[bus]->echo.echo_delay_lines[c] = delay_line;
        } else {
            success = false;
            break;
        }
    }
    if (!success) {
        fprintf(stderr, "unable to alloc echo of %d samples\n", (int)max_delay_samples);
        dealloc_echo_delay_lines(bus);
        return false;
    }
    return true;
}

uint32_t enclosing_power_of_2(uint32_t n) {
    uint32_t result = 1;
    while (result < n)  result <<= 1;
    return result;
}

void config_echo(uint16_t bus, float level, float delay_ms, float max_delay_ms, float feedback, float filter_coef) {
    if (AMY_IS_UNSET(level)) level = S2F(amy_global.bus[bus]->echo.level);
    if (AMY_IS_UNSET(delay_ms)) delay_ms = (amy_global.bus[bus]->echo.delay_samples + 0.5f) / (AMY_SAMPLE_RATE / 1000.f);
    if (AMY_IS_UNSET(max_delay_ms)) max_delay_ms = (amy_global.bus[bus]->echo.max_delay_samples + 0.5f) / (AMY_SAMPLE_RATE / 1000.f);
    if (AMY_IS_UNSET(feedback)) feedback = S2F(amy_global.bus[bus]->echo.feedback);
    if (AMY_IS_UNSET(filter_coef)) filter_coef = S2F(amy_global.bus[bus]->echo.filter_coef);

    uint32_t delay_samples = (uint32_t)(delay_ms / 1000.f * AMY_SAMPLE_RATE);
    uint32_t max_delay_samples = enclosing_power_of_2((uint32_t)(max_delay_ms / 1000.f * AMY_SAMPLE_RATE));
    // Remember this value for max_delay_samples even if we don't allocate on this call, so a later UNSET call will pick it up.
    amy_global.bus[bus]->echo.max_delay_samples = max_delay_samples;
    //fprintf(stderr, "config_echo: bus %d delay=%.3f ms / %d samps max_delay=%.3f ms / %d samps echo.max_delay_samples=%d\n", bus, delay_ms, delay_samples, max_delay_ms, max_delay_samples, amy_global.bus[bus]->echo.max_delay_samples);

    if (level > 0) {
        if (amy_global.bus[bus]->echo.echo_delay_lines[0] == NULL) {
            // Delay line len must be power of 2.
            if (!alloc_echo_delay_lines(bus, max_delay_samples)) return;
            //fprintf(stderr, "config_echo: max_delay_samples=%d\n", max_delay_samples);
        }
        // Apply delay.  We have to stay 1 sample less than delay line length for FIR EQ delay.
        if (delay_samples > amy_global.bus[bus]->echo.max_delay_samples - 1) delay_samples = amy_global.bus[bus]->echo.max_delay_samples - 1;
        for (int c = 0; c < AMY_NCHANS; ++c) {
            amy_global.bus[bus]->echo.echo_delay_lines[c]->fixed_delay = delay_samples;
        }
    }
    amy_global.bus[bus]->echo.level = F2S(level);
    amy_global.bus[bus]->echo.delay_samples = delay_samples;
    // Filter is IIR [1, filter_coef] normalized for filter_coef > 0 (LPF), or FIR [1, filter_coef] normalized for filter_coef < 0 (HPF).
    if (filter_coef > 0.99f)  filter_coef = 0.99f;  // Avoid unstable filters.
    amy_global.bus[bus]->echo.filter_coef = F2S(filter_coef);
    // FIR filter potentially has gain > 1 for high frequencies, so discount the loop feedback to stop things exploding.
    if (filter_coef < 0)  feedback /= 1.f - filter_coef;
    amy_global.bus[bus]->echo.feedback = F2S(feedback);
    //fprintf(stderr, "config_echo: delay_samples=%d level=%.3f feedback=%.3f filter_coef=%.3f fc0=%.3f\n", delay_samples, level, feedback, filter_coef, S2F(echo.filter_coef));
}

void dealloc_chorus_delay_lines(uint16_t bus) {
    for(int c = AMY_NCHANS - 1; c >= 0; --c) {
        if (amy_global.bus[bus]->chorus.chorus_delay_lines[c]) free_delay_line(amy_global.bus[bus]->chorus.chorus_delay_lines[c]);
        amy_global.bus[bus]->chorus.chorus_delay_lines[c] = NULL;
    }
    free(amy_global.bus[bus]->chorus.delay_mod);
    amy_global.bus[bus]->chorus.delay_mod = NULL;
}

void alloc_chorus_delay_lines(uint16_t bus) {
    amy_global.bus[bus]->chorus.delay_mod = (SAMPLE *)malloc_caps(sizeof(SAMPLE) * AMY_BLOCK_SIZE, amy_global.config.ram_caps_delay);
    bool success = (amy_global.bus[bus]->chorus.delay_mod != NULL);
    for(int c = 0; success && c < AMY_NCHANS; ++c) {
        delay_line_t *delay_line = new_delay_line(DELAY_LINE_LEN, DELAY_LINE_LEN / 2, amy_global.config.ram_caps_delay);
        if (delay_line) {
            amy_global.bus[bus]->chorus.chorus_delay_lines[c] = delay_line;
        } else {
            success = false;
            break;
        }
    }
    if (!success) {
        amy_oom("unable to alloc chorus of %d samples\n", (int)DELAY_LINE_LEN);
        dealloc_chorus_delay_lines(bus);
    }
}

void config_chorus(uint16_t bus, float level, uint16_t max_delay, float lfo_freq, float depth) {
    if (AMY_IS_UNSET(level)) level = S2F(amy_global.bus[bus]->chorus.level);
    // A negative level (possible from the wire) would store as nonzero
    // without allocating the delay lines, and the render path treats
    // nonzero level as "chorus is on".
    if (level < 0) level = 0;
    if (AMY_IS_UNSET(max_delay)) max_delay = amy_global.bus[bus]->chorus.max_delay;
    // The sweep spans 0..max_delay samples, so it must fit in the delay line.
    if (max_delay > DELAY_LINE_LEN) max_delay = DELAY_LINE_LEN;
    if (AMY_IS_UNSET(lfo_freq)) lfo_freq = amy_global.bus[bus]->chorus.lfo_freq;
    if (AMY_IS_UNSET(depth)) depth = amy_global.bus[bus]->chorus.depth;
    //fprintf(stderr, "config_chorus: osc %d level %.3f max_del %d lfo_freq %.3f depth %.3f\n",
    //        CHORUS_MOD_SOURCE + bus, level, max_delay, lfo_freq, depth);
    if (level > 0) {
        // only allocate delay lines if chorus is more than inaudible.
        if (amy_global.bus[bus]->chorus.chorus_delay_lines[0] == NULL) {
            alloc_chorus_delay_lines(bus);
        }
        // On OOM leave the chorus off, as config_reverb does.
        if (amy_global.bus[bus]->chorus.chorus_delay_lines[0] == NULL) {
            amy_global.bus[bus]->chorus.level = 0;
            return;
        }
        // Center the sweep on max_delay / 2.
        for (int chan=0; chan<AMY_NCHANS; ++chan) {
            //chorus_delay_lines[chan]->max_delay = max_delay;
            amy_global.bus[bus]->chorus.chorus_delay_lines[chan]->fixed_delay = (int)max_delay / 2;
        }
        // Configure the LFO osc; on OOM leave the chorus off.
        if (!ensure_osc_allocd(CHORUS_MOD_SOURCE + bus, NULL)) {
            amy_global.bus[bus]->chorus.level = 0;
            return;
        }
        // if we're turning on for the first time, start the oscillator.
        if (synth[CHORUS_MOD_SOURCE + bus]->role == SYNTH_IS_NORMAL) {  //chorus.level == 0) {
            // Setup chorus oscillator.
            synth[CHORUS_MOD_SOURCE + bus]->logfreq_coefs[COEF_NOTE] = 0;  // Turn off default.
            synth[CHORUS_MOD_SOURCE + bus]->logfreq_coefs[COEF_BEND] = 0;  // Turn off default.
            synth[CHORUS_MOD_SOURCE + bus]->amp_coefs[COEF_VEL] = 0;  // Turn off default.
            synth[CHORUS_MOD_SOURCE + bus]->amp_coefs[COEF_EG0] = 0;  // Turn off default.
            synth[CHORUS_MOD_SOURCE + bus]->wave = TRIANGLE;
            osc_note_on(CHORUS_MOD_SOURCE + bus, lfo_freq);
            // Stop us from doing this again.
            synth[CHORUS_MOD_SOURCE + bus]->role = SYNTH_IS_MOD_SOURCE;
        }
        // apply depth, lfo_freq
        synth[CHORUS_MOD_SOURCE + bus]->amp_coefs[COEF_CONST] = depth;
        synth[CHORUS_MOD_SOURCE + bus]->logfreq_coefs[COEF_CONST] = logfreq_of_freq(lfo_freq);
    }
    amy_global.bus[bus]->chorus.max_delay = max_delay;
    amy_global.bus[bus]->chorus.level = F2S(level);
    amy_global.bus[bus]->chorus.lfo_freq = lfo_freq;
    amy_global.bus[bus]->chorus.depth = depth;
}

bool alloc_reverb_delay_lines(uint16_t bus) {
    if (amy_global.bus[bus]->reverb.rev == NULL)
        amy_global.bus[bus]->reverb.rev = new_reverb();
    return init_stereo_reverb(amy_global.bus[bus]->reverb.rev);
}

void dealloc_reverb_delay_lines(uint16_t bus) {
    if (amy_global.bus[bus]->reverb.rev != NULL) {
        deinit_stereo_reverb(amy_global.bus[bus]->reverb.rev);
        delete_reverb(amy_global.bus[bus]->reverb.rev);
    }
}

void config_reverb(uint16_t bus, float level, float liveness, float damping, float xover_hz) {
    if (AMY_IS_UNSET(level)) level = S2F(amy_global.bus[bus]->reverb.level);
    if (AMY_IS_UNSET(liveness)) liveness = amy_global.bus[bus]->reverb.liveness;
    if (AMY_IS_UNSET(damping)) damping = amy_global.bus[bus]->reverb.damping;
    if (AMY_IS_UNSET(xover_hz)) xover_hz = amy_global.bus[bus]->reverb.xover_hz;
    if (level > 0) {
        //printf("config_reverb: level %f liveness %f xover %f damping %f\n",
        //      level, liveness, xover_hz, damping);
        // Gate allocation on the reverb state itself, not on level == 0: a
        // negative wire level is stored below without allocating, which used
        // to let a later positive level skip the alloc and configure NULL.
        if (amy_global.bus[bus]->reverb.rev == NULL) {
            if (!alloc_reverb_delay_lines(bus) || amy_global.bus[bus]->reverb.rev == NULL) {
                amy_global.bus[bus]->reverb.level = 0;
                return;
            }
        }
        config_stereo_reverb(amy_global.bus[bus]->reverb.rev, liveness, xover_hz, damping);
    }
    amy_global.bus[bus]->reverb.level = F2S(level);
    amy_global.bus[bus]->reverb.liveness = liveness;
    amy_global.bus[bus]->reverb.damping = damping;
    amy_global.bus[bus]->reverb.xover_hz = xover_hz;
}


int8_t check_init(amy_err_t (*fn)(), const char *name) {
    //fprintf(stderr,"starting %s: ", name);
    const amy_err_t ret = (*fn)();
    if(ret != AMY_OK) {
        fprintf(stderr,"[error:%i]\n", ret);
        return -1;
    }
    //fprintf(stderr,"[ok]\n");
    return 0;
}

#ifdef DEBUG_STACK

static uint8_t *stack_baseline = NULL;

uint8_t *get_sp() {
    uint8_t d[64];
    return (uint8_t *)&d;
    //return NULL;
}

int peek_stack(const char *tag) {
    if (stack_baseline == NULL) {
        stack_baseline = get_sp();
    }
    int stack_depth = (int)(stack_baseline - get_sp());
    fprintf(stderr, "stack: '%s': %d\n", tag, stack_depth);
    return stack_depth;
}

#else  // !DEBUG_STACK

int peek_stack(const char *tag)  { return 0; }

#endif


void config_eq(uint16_t bus, SAMPLE eq_l, SAMPLE eq_m, SAMPLE eq_h) {
    amy_global.bus[bus]->eq.eq[0] = eq_l;
    amy_global.bus[bus]->eq.eq[1] = eq_m;
    amy_global.bus[bus]->eq.eq[2] = eq_h;
}


// fx_lowcut: what the bus's chorus, echo and reverb add is high-passed at
// `hz`, 0 = off (bus_fx_lowcut in filters.c).
static SAMPLE *fx_dry_block = NULL;   // The bus before those FX, while they run; one for all buses.

void config_fx_lowcut(uint16_t bus, float hz) {
    fx_lowcut_state_t *lc = &amy_global.bus[bus]->fx_lowcut;
    if (!(hz > 0)) hz = 0;
    if (hz > AMY_SAMPLE_RATE / 8.0f) hz = AMY_SAMPLE_RATE / 8.0f;  // Keeps 1 - pole < 0.5 (fx_lowcut_set).
    if (hz > 0 && fx_dry_block == NULL) {
        // Read and written on every sample while the cut runs: keep it in fast internal RAM where
        // there is a choice (ram_caps_fbl is PSRAM on AMYboard).
#ifdef MALLOC_CAP_INTERNAL
        fx_dry_block = malloc_caps(AMY_BLOCK_SIZE * AMY_MAX_CHANNELS * sizeof(SAMPLE), MALLOC_CAP_INTERNAL);
#endif
        if (fx_dry_block == NULL)
            fx_dry_block = malloc_caps(AMY_BLOCK_SIZE * AMY_MAX_CHANNELS * sizeof(SAMPLE), amy_global.config.ram_caps_fbl);
        if (fx_dry_block == NULL) hz = 0;   // On OOM leave it off, as config_reverb does.
    }
    fx_lowcut_set(lc, hz);
}


void bus_reset(uint16_t bus) {
    config_eq(bus, F2S(1.0f), F2S(1.0f), F2S(1.0f));
    filters_init(bus);
    reset_parametric(bus);
    // Distortion defaults match the per-osc stage; state clears with them.
    amy_global.bus[bus]->dist.stages = 0;
    amy_global.bus[bus]->dist.drive = 1.0f;
    amy_global.bus[bus]->dist.bits = 16;
    amy_global.bus[bus]->dist.rate = 1;
    amy_global.bus[bus]->dist.mix = 1.0f;
    AMY_UNSET(amy_global.bus[bus]->volume_scale);
    amy_global.bus[bus]->volume_step = 0;
    for (int c = 0; c < AMY_MAX_CHANNELS; ++c) {
        amy_global.bus[bus]->dist_state[c].hold = 0;
        amy_global.bus[bus]->dist_state[c].hold_count = 0;
        amy_global.bus[bus]->dist_state[c].hpf_yn1 = 0;
    }

    config_fx_lowcut(bus, 0);
    amy_global.bus[bus]->fx_lowcut.fade = 0;
    if (AMY_HAS_CHORUS) config_chorus(bus, CHORUS_DEFAULT_LEVEL, CHORUS_DEFAULT_MAX_DELAY, CHORUS_DEFAULT_LFO_FREQ, CHORUS_DEFAULT_MOD_DEPTH);
    if (AMY_HAS_REVERB) config_reverb(bus, REVERB_DEFAULT_LEVEL, REVERB_DEFAULT_LIVENESS, REVERB_DEFAULT_DAMPING, REVERB_DEFAULT_XOVER_HZ);
    if (AMY_HAS_ECHO)   config_echo(bus, S2F(ECHO_DEFAULT_LEVEL), ECHO_DEFAULT_DELAY_MS, ECHO_DEFAULT_MAX_DELAY_MS, S2F(ECHO_DEFAULT_FEEDBACK), S2F(ECHO_DEFAULT_FILTER_COEF));
}


// Bus volume is supposed to max out at 10, so scale by 0.1.
#define BUS_VOLUME_SCALE(volume) MUL4_SS(F2S(0.1f), F2S(volume))

void buses_reset() {
    for (int i = 0; i < amy_global.config.max_buses; ++i) {
        bus_reset(i);
    }
}

int8_t global_init(amy_config_t c) {
    peek_stack("init");
    amy_global.config = c;
    // Everything below -- and every bus-indexed table in the rest of AMY --
    // reads max_buses back out of the config, so settle it first.  A caller that
    // built its config by hand rather than from amy_default_config() arrives
    // here with a zero, which would otherwise mean no buses at all.
    if (amy_global.config.max_buses == 0)
        amy_global.config.max_buses = AMY_DEFAULT_NUM_BUSES;
    // Precompute implications of overload thresholds.
    //amy_global.overload_threshold_us = (uint32_t)(c.overload_threshold * ((float)AMY_BLOCK_US));
    amy_set_render_load_threshold(c.overload_threshold);
    amy_global.overload_blocks = (uint16_t)(c.overload_ms * 1000.f / ((float)AMY_BLOCK_US));

    amy_global.i2s_is_in_background = 0;
    amy_global.delta_queue = NULL;
    amy_global.delta_last_added = NULL;
    amy_global.delta_qsize = 0;
    // The per-bus tables are sized from max_buses; nothing about a bus is a
    // fixed-width array any more.
    amy_global.volume = (float *)malloc_caps(sizeof(float) * amy_global.config.max_buses,
                                             amy_global.config.ram_caps_synth);
    amy_global.bus = (bus_state_t **)malloc_caps(sizeof(bus_state_t *) * amy_global.config.max_buses,
                                                 amy_global.config.ram_caps_synth);
    if (amy_global.volume == NULL || amy_global.bus == NULL) {
        fprintf(stderr, "unable to alloc %d buses\n", amy_global.config.max_buses);
        return -1;
    }
    for (int bus = 0; bus < amy_global.config.max_buses; ++bus)
        amy_global.volume[bus] = 1.0f;
    amy_global.pitch_bend = 0;
    amy_global.latency_ms = 0;
    amy_global.tempo = 108.0;
    amy_global.pitch_bend = 0;
    amy_global.sampling_source = 0;
    amy_global.sampling_storage = NULL;
    amy_global.sampling_length_bytes = 0;
    amy_global.sampling_stored_bytes = 0;
    amy_global.debug_flag = 0;
    amy_global.highest_bus = 0;
    amy_global.hpf_state = 0;
    amy_global.render_us = 0;
    amy_global.overload_count = 0;
    amy_global.oom_count = 0;
    amy_global.sequencer_tick_count = 0;
    amy_global.next_amy_tick_us = 0;
    amy_global.us_per_tick = 0;
    amy_global.reset_timebase_pending = 0;
    amy_global.reset_hook_flags = 0;

    struct bus_state *bus_configs = malloc_caps(sizeof(struct bus_state) * amy_global.config.max_buses,
                                                amy_global.config.ram_caps_synth);
    if (bus_configs == NULL) {
        fprintf(stderr, "unable to alloc %d bus states\n", amy_global.config.max_buses);
        return -1;
    }
    bzero(bus_configs, sizeof(struct bus_state) * amy_global.config.max_buses);
    for (int i = 0; i < amy_global.config.max_buses; ++i) {
        amy_global.bus[i] = bus_configs;
        ++bus_configs;
    }
    buses_reset();
    midi_mappings_init();  // Make sure arrays are clear.
    
    amy_init_lock();

    return 0;
}

void global_deinit(void) {
    for (int bus = 0; bus < amy_global.config.max_buses; ++bus)  filters_deinit(bus);
    free(fx_dry_block);
    fx_dry_block = NULL;
    free(amy_global.bus[0]);  // One allocation for every bus_state; bus[i] points into it.
    free(amy_global.bus);
    free(amy_global.volume);
    amy_global.bus = NULL;
    amy_global.volume = NULL;
}

// Drive rides a log2 rail, like freq and filter freq.  The wire and the CONST
// coef carry linear drive; the modulation coefs carry octaves of it, so a
// velocity or LFO coef of 1 doubles the drive.  The clamp is the rail's range:
// 2^-4 .. 2^4, i.e. the old 0..16 with the degenerate zero replaced by a floor
// (mix, not drive, is how you turn the stage down).
#define MIN_DIST_LOGDRIVE (-4.0f)
#define MAX_DIST_LOGDRIVE 4.0f

float logdrive_of_drive(float drive) {
    if (drive <= 0) return MIN_DIST_LOGDRIVE;
    float logdrive = log2f(drive);
    if (logdrive < MIN_DIST_LOGDRIVE) logdrive = MIN_DIST_LOGDRIVE;
    if (logdrive > MAX_DIST_LOGDRIVE) logdrive = MAX_DIST_LOGDRIVE;
    return logdrive;
}

float drive_of_logdrive(float logdrive) {
    if (logdrive < MIN_DIST_LOGDRIVE) logdrive = MIN_DIST_LOGDRIVE;
    if (logdrive > MAX_DIST_LOGDRIVE) logdrive = MAX_DIST_LOGDRIVE;
    return exp2f(logdrive);
}

// Convert to and from the log-frequency scale.
// A log-frequency scale is good for summing control inputs.

// Control inputs combine in log space, so a 0 Hz const (ZERO_HZ_LOG_VAL) reaches
// freq_of_logfreq as ZERO_HZ_LOG_VAL plus a few octaves of note, bend, EG or LFO:
// any logfreq this low (440 Hz * 2^-28, ~1.6 uHz) is 0 Hz.  Lower would also
// over-shift exp2_lut.
#define MIN_FREQ_LOGFREQ -28.0f

float logfreq_of_freq(float freq) {
    // logfreq is defined as log_2(freq / ZERO_LOGFREQ_IN_HZ)
    // 0 Hz means 0 Hz -- an osc that holds its phase, whatever the other
    // coefficients add.  Negative frequencies (possible from wire messages)
    // get the same treatment; log2 of them is undefined.
    if (freq<=0) return ZERO_HZ_LOG_VAL;
    //return log2f(freq / ZERO_LOGFREQ_IN_HZ);
    return 2.0f + S2F(log2_lut(F2S(freq / (4 * ZERO_LOGFREQ_IN_HZ))));
}

// exp2_lut's SAMPLE result tops out below 256, 8 octaves above logfreq 2, so
// freq_of_logfreq clamps here (440 Hz * 2^9, ~225 kHz).  Higher -- wire junk, a
// huge pitch bend -- overflowed: garbage in fixed point, and with float SAMPLEs
// an inf frequency, then a NaN phase, whose (int) LUT index is INT_MIN on x86.
#define MAX_FREQ_LOGFREQ 9.0f

float freq_of_logfreq(float logfreq) {
    if (logfreq <= MIN_FREQ_LOGFREQ) return 0;
    if (!(logfreq < MAX_FREQ_LOGFREQ)) logfreq = MAX_FREQ_LOGFREQ;  // catches NaN too
    //return ZERO_LOGFREQ_IN_HZ * exp2f(logfreq);
    // Use fixed-point, but max val is 256 (which is 112 kHz after multiplying by 440), so scale down by 4.
    return (4 * ZERO_LOGFREQ_IN_HZ) * S2F(exp2_lut(F2S(logfreq - 2.0f)));
}

float freq_for_midi_note(float midi_note) {
    //return 440.0f*powf(2.f, (midi_note - 69.0f) / 12.0f);
    //return 440.0f * exp2f((midi_note - 69.0f) / 12.0f);
    return 440.0f * S2F(exp2_lut(F2S((midi_note - 69.0f) * 0.083333333333f)));
}

float logfreq_for_midi_note(float midi_note) {
    // TODO: Precompensate for EPS_FOR_LOG
    //return (midi_note - ZERO_MIDI_NOTE) / 12.0f;
    return (midi_note - ZERO_MIDI_NOTE) * 0.083333333333f;
}

float midi_note_for_logfreq(float logfreq) {
    return 12.0f * logfreq + ZERO_MIDI_NOTE;
}



// Deltas on their way from the threads that send them to the render thread.
// Senders take turns to write at the head (amy_sender_lock); whoever holds the
// render lock reads from the tail. Neither end waits for the other: the indices
// are all they share, each written by one side only. They run freely and wrap;
// the size is a power of 2.
#define DELTA_RING_SIZE 1024
struct ring_delta {
    uint32_t data;
    uint32_t time;
    uint16_t param;
    uint16_t osc;
};
// NULL where there are no threads, and if there was no memory for it: then
// deltas go straight to the queue.
static struct ring_delta *delta_ring = NULL;
static volatile uint32_t delta_ring_head = 0;  // next to write
static volatile uint32_t delta_ring_tail = 0;  // next to read

// Loads and stores that carry the entries they cover: what was written before
// the store can be read after the load that sees it.
#if defined(_MSC_VER)
static uint32_t load_acquire(volatile uint32_t *p) { return (uint32_t)InterlockedCompareExchange((volatile LONG *)p, 0, 0); }
static void store_release(volatile uint32_t *p, uint32_t v) { InterlockedExchange((volatile LONG *)p, (LONG)v); }
#else
static uint32_t load_acquire(volatile uint32_t *p) { return __atomic_load_n(p, __ATOMIC_ACQUIRE); }
static void store_release(volatile uint32_t *p, uint32_t v) { __atomic_store_n(p, v, __ATOMIC_RELEASE); }
#endif

// Put a delta in the sorted queue. The caller holds the render lock.
static void insert_delta(struct delta *d) {
    // Update the (decorative) queue size.
    amy_global.delta_qsize++;

    struct delta *new_d = delta_get(d);

    // Pool couldn't grow: undo the qsize bump and drop the delta.
    if (new_d == NULL) {
        if (amy_global.delta_qsize > 0)
            amy_global.delta_qsize--;
        return;
    }

    // insert it into the sorted list for fast playback.
    // Wrap-relative: at the 49.7-day rollover a note_off scheduled a few ms out
    // has a tiny d->time while its own note_on is still near 2^32, so a plain
    // `>=` sorted the release ahead of the attack and the note droned forever.
    // A delta goes after any others with its time. An event's deltas all share
    // one, so start from the last one added when we can: walking from the head
    // made a patch load cost the square of its size.
    struct delta **pptr = &amy_global.delta_queue;
    struct delta *last = amy_global.delta_last_added;
    if (last != NULL && AMY_TIME_GEQ(d->time, last->time))
        pptr = &last->next;
    while(*pptr && AMY_TIME_GEQ(d->time, (*pptr)->time))
        pptr = &(*pptr)->next;
    new_d->next = *pptr;
    *pptr = new_d;
    amy_global.delta_last_added = new_d;
}

// Move the deltas sent so far from the ring to the sorted queue. Not ones sent
// while it works, so a busy sender can't keep it here.
void amy_collect_deltas() {
    amy_grab_render_lock();
    if (delta_ring != NULL) {
        uint32_t head = load_acquire(&delta_ring_head);
        uint32_t tail = delta_ring_tail;
        while (tail != head) {
            const struct ring_delta *r = &delta_ring[tail % DELTA_RING_SIZE];
            struct delta d = { .data.i = r->data, .param = (enum params)r->param,
                               .time = r->time, .osc = r->osc, .next = NULL };
            insert_delta(&d);
            ++tail;
        }
        store_release(&delta_ring_tail, tail);
    }
    amy_release_render_lock();
}

// Send a delta, from any thread. It plays in the first block that starts at or
// after its time; ones with the same time play in the order they were sent.
void add_delta_to_queue(struct delta *d) {
    AMY_PROFILE_START(ADD_DELTA_TO_QUEUE)
    if (delta_ring == NULL || render_lock_depth > 0) {
        // The queue is ours, or there is no other way. Anything this thread
        // sent through the ring comes first.
        amy_grab_render_lock();
        amy_collect_deltas();
        insert_delta(d);
        amy_release_render_lock();
    } else {
        lock_take(&amy_sender_lock);
        uint32_t head = delta_ring_head;
        // If it is full, empty it ourselves: there may be nothing rendering.
        if (head - load_acquire(&delta_ring_tail) >= DELTA_RING_SIZE)
            amy_collect_deltas();
        struct ring_delta *r = &delta_ring[head % DELTA_RING_SIZE];
        r->data = d->data.i;
        r->time = d->time;
        r->param = (uint16_t)d->param;
        r->osc = d->osc;
        store_release(&delta_ring_head, head + 1);
        lock_give(&amy_sender_lock);
    }
    AMY_PROFILE_STOP(ADD_DELTA_TO_QUEUE)
}

// The smallest amplitude this maps rather than treating as silence. log2_lut
// requires a strictly positive argument -- it normalizes by shifting, so zero
// shifts to zero forever -- and `lin == 0` did not cover everything that
// reaches it as zero or worse: a negative amplitude, a NaN, or (in fixed-point
// builds, 23 fractional bits) any amplitude that underflows the conversion.
// This is 60 dB below the quietest amplitude the mapping describes, so
// nothing audible changes. Written as !(lin > MIN) so NaN takes the guard too.
#define MAP_60DB_MIN_LIN 1e-6f

float map_60dB_to_01f(float lin) {
    // Map .001 to 0, 1 to 1 logarithmically.
    if (!(lin > MAP_60DB_MIN_LIN)) return -10.0f;
    // Use AMY's fast log2 LUT instead of libm log2f (called per-osc per-block).
    float result = 1.0f + 0.10034333188799373f * S2F(log2_lut(F2S(lin)));  // 0.100343 = 1 / (3 * log2(10))
    return result;
}

float map_01_to_60dBf(float log) {
    // Inverse of map_60dB_to_01f - Map (0, 1) to (.001, 1) exponentially
    if (log <= -10.0f) return 0;
    //float result = S2F(exp2_lut(F2S((log - 1.0f) / 0.10034333188799373f)));
    float result = S2F(exp2_lut(F2S((log - 1.0f) * 9.9657842846621f)));
    return result;
}

#define EVENT_TO_DELTA_F(FIELD, FLAG) if(AMY_IS_SET(e->FIELD)) { d.param=FLAG; d.data.f = e->FIELD; add_delta_to_queue(&d); }
#define EVENT_TO_DELTA_I(FIELD, FLAG) if(AMY_IS_SET(e->FIELD)) { d.param=FLAG; d.data.i = e->FIELD; add_delta_to_queue(&d); }
// An osc reference written while configuring a synth's voices is
// voice-relative: base_osc is added to reach the real osc. oscs_per_voice is
// how many oscs that voice has, so a reference at or past it names an osc
// belonging to some other voice (or to another synth entirely) -- the caller
// meant something inside this voice and there is nothing sensible to point at,
// so say so and drop that one parameter rather than reaching into a stranger.
// oscs_per_voice == 0 means there is no voice context (base_osc is 0 and the
// osc numbers are absolute), and nothing is checked.
bool osc_ref_within_voice(int rel_osc, uint16_t oscs_per_voice, const char *what) {
    if (oscs_per_voice == 0)  return true;
    if (rel_osc >= 0 && rel_osc < (int)oscs_per_voice)  return true;
    fprintf(stderr, "%s osc %d is outside this voice's %" PRIu16 " osc%s, ignored\n",
            what, rel_osc, oscs_per_voice, oscs_per_voice == 1 ? "" : "s");
    return false;
}

// For a field naming another osc within the voice (chained_osc, mod_source,
// and reset_osc when it carries an osc number): range-check it, then offset it
// by base_osc to reach the real osc. Nothing is allocated here: play_delta
// ensures the referenced osc when it executes the delta.
#define EVENT_TO_DELTA_OSC_REF(FIELD, FLAG, WHAT)    if(AMY_IS_SET(e->FIELD)) { if (osc_ref_within_voice((int)e->FIELD, oscs_per_voice, WHAT)) { d.param=FLAG; d.data.i = e->FIELD + base_osc; add_delta_to_queue(&d); } }
#define EVENT_TO_DELTA_LOG(FIELD, FLAG)             if(AMY_IS_SET(e->FIELD)) { d.param=FLAG; d.data.f = log2f(e->FIELD); add_delta_to_queue(&d);}
#define EVENT_TO_DELTA_COEFS(FIELD, FLAG)  \
    for (int i = 0; i < NUM_COMBO_COEFS; ++i) \
        EVENT_TO_DELTA_F(FIELD[i], FLAG + i)
// Const freq coef is in Hz, rest are linear.
#define EVENT_TO_DELTA_COEFS_COEF0_SPECIAL(FIELD, FLAG, COEF0_FN)        \
    for (int i = 0; i < NUM_COMBO_COEFS; ++i) {      \
        if (AMY_IS_SET(e->FIELD[i]))  {              \
            d.param = FLAG + i;  \
            if (i == COEF_CONST)  \
                d.data.f = COEF0_FN(e->FIELD[i]);  \
            else \
                d.data.f = e->FIELD[i]; \
            add_delta_to_queue(&d); \
        }    \
    }
#define EVENT_TO_DELTA_FREQ_COEFS(FIELD, FLAG) \
    EVENT_TO_DELTA_COEFS_COEF0_SPECIAL(FIELD, FLAG, logfreq_of_freq)

static void send_reset(struct delta *d);  // definition next to amy_reset_oscs()
static void flush_due_deltas();  // definition next to amy_execute_deltas()

// Take the distortion fields out of an event once they have been turned into
// deltas, so no later pass over the same event can spend them a second time
// at the other scope.
static void clear_dist_fields(amy_event *e) {
    AMY_UNSET(e->dist_clip);
    AMY_UNSET(e->dist_fold);
    AMY_UNSET(e->dist_crush);
    AMY_UNSET(e->dist_bits);
    AMY_UNSET(e->dist_rate);
    for (int i = 0; i < NUM_COMBO_COEFS; ++i) {
        AMY_UNSET(e->dist_drive_coefs[i]);
        AMY_UNSET(e->dist_mix_coefs[i]);
    }
}

// Add a API facing event, convert into delta directly
void amy_event_to_deltas_queue(amy_event *e, uint16_t base_osc, uint16_t oscs_per_voice) {
    // fprintf(stderr, "time %.3f amy_event_to_deltas: base_osc %d\n", amy_global.time, base_osc);
    // fprintf_event_stderr(e);
    AMY_PROFILE_START(AMY_ADD_DELTA)
    struct delta d;
    peek_stack("event_to_deltas");
    // A patch number with no synth to load it adds this event to the stored
    // patch.  Nothing plays, so this comes before anything acts on the event.
    if (AMY_IS_SET(e->patch_number) && AMY_IS_UNSET(e->synth)) {
        patches_append_event(e);
        goto end;
    }
    // Synth defaults if not set, these are required for the delta struct
    d.time = e->time;
    if(AMY_IS_UNSET(e->time)) { d.time = 0; } 

    // Echo watched parameter changes out as MIDI CCs (midi_cc_output).  Here,
    // before anything below spends the event: bus-scope distortion fields are
    // cleared once issued, and bus-only events never reach
    // patches_event_has_voices at all.
    if (AMY_IS_SET(e->synth))  midi_cc_output_handle_event(e);

    // If this is a bus-directed event, use d->osc to store the bus number instead.
    if (event_addresses_bus(e)) {
        // Store the target bus in d.osc.  Either bus is specified, or synth is specified and has a bus, or default.
        uint16_t bus = amy_validate_bus(AMY_IS_SET(e->bus) ? e->bus :
            ((AMY_IS_SET(e->synth) && instrument_get_bus(e->synth) >= 0) ? instrument_get_bus(e->synth) : AMY_DEFAULT_BUS));
        // Issue deltas for the bus-directed commands.
        d.osc = bus;
        EVENT_TO_DELTA_F(volume, VOLUME)
        EVENT_TO_DELTA_F(eq_l, EQ_L)
        EVENT_TO_DELTA_F(eq_m, EQ_M)
        EVENT_TO_DELTA_F(eq_h, EQ_H)
        EVENT_TO_DELTA_F(echo_max_delay_ms, ECHO_MAX_DELAY_MS)  // set MAX_DELAY first
        EVENT_TO_DELTA_F(echo_level, ECHO_LEVEL)
        EVENT_TO_DELTA_F(echo_delay_ms, ECHO_DELAY_MS)
        EVENT_TO_DELTA_F(echo_feedback, ECHO_FEEDBACK)
        EVENT_TO_DELTA_F(echo_filter_coef, ECHO_FILTER_COEF)
        EVENT_TO_DELTA_F(fx_lowcut_hz, FX_LOWCUT_HZ)
        EVENT_TO_DELTA_F(chorus_max_delay, CHORUS_MAX_DELAY)   // set MAX_DELAY first
        EVENT_TO_DELTA_F(chorus_level, CHORUS_LEVEL)
        EVENT_TO_DELTA_F(chorus_lfo_freq, CHORUS_LFO_FREQ)
        EVENT_TO_DELTA_F(chorus_depth, CHORUS_DEPTH)
        EVENT_TO_DELTA_F(reverb_level, REVERB_LEVEL)
        EVENT_TO_DELTA_F(reverb_liveness, REVERB_LIVENESS)
        EVENT_TO_DELTA_F(reverb_damping, REVERB_DAMPING)
        EVENT_TO_DELTA_F(reverb_xover_hz, REVERB_XOVER_HZ)
        // The distortion fields serve both scopes; naming no osc is what
        // puts them at bus scope.  Only the CONST coef of drive and mix
        // reaches a bus - the modulation coefs need per-note sources a bus
        // sum doesn't have.
        if (AMY_IS_UNSET(e->osc)) {
            EVENT_TO_DELTA_I(dist_clip, BUS_DIST_CLIP_EN)
            EVENT_TO_DELTA_I(dist_fold, BUS_DIST_FOLD_EN)
            EVENT_TO_DELTA_I(dist_crush, BUS_DIST_CRUSH_EN)
            EVENT_TO_DELTA_F(dist_drive_coefs[COEF_CONST], BUS_DIST_DRIVE)
            EVENT_TO_DELTA_I(dist_bits, BUS_DIST_BITS)
            EVENT_TO_DELTA_I(dist_rate, BUS_DIST_RATE)
            EVENT_TO_DELTA_F(dist_mix_coefs[COEF_CONST], BUS_DIST_MIX)
            // Spent at bus scope.  The per-voice fan-out in
            // patches_event_has_voices names an osc for each voice osc, and
            // would otherwise offer the same fields again at osc scope.
            clear_dist_fields(e);
        }
    }
    // Hereafter, d.osc refers to an osc
    d.osc = e->osc;
    if(AMY_IS_UNSET(e->osc)) { d.osc = 0; }
    // The osc this event addresses has to be one of the voice's own.
    if (!osc_ref_within_voice((int)d.osc, oscs_per_voice, "addressed"))  goto end;
    // First, adapt the osc in this event with base_osc offsets for voices
    d.osc += base_osc;
    // Ingest never allocates the osc's synthinfo: this runs on whichever
    // thread sent the event, unlocked, while FREE_OSC frees oscs on the
    // render thread under the lock. play_delta allocates on execution.

    // Voices / patches gets set up here 
    // you must set both synth & load_patch together to load a patch 
    if (AMY_IS_SET(e->synth)) {
        if (AMY_IS_SET(e->patch_number) || AMY_IS_SET(e->num_voices) || AMY_IS_SET(e->oscs_per_voice)) {
            // Settle pending deltas without running the sequencer tick
            // service - this can execute on any sending thread (see
            // flush_due_deltas). Changing a synth's voice count copies its live
            // oscs, so the changes already sent to them have to land first.
            // The flush runs under the render lock: it can free oscs (a
            // released voice, a reset) that a render in progress is reading.
            // The load itself does not: it takes tens of ms on an ESP32-S3
            // (a 6-voice DX7 load ~50-70 ms), and a render held off that long
            // runs the DMA ring dry. The flush is µs.
            amy_settle_deltas();
            patches_load_patch(e);
        }
        // Execute any other commands in this event.
        patches_event_has_voices(e);
        goto end;
    }

    // Everything else only added to queue if set

    // Only propagate bus if osc was explicit, not for default-zero-osc.
    if (AMY_IS_SET(e->bus) && AMY_IS_SET(e->osc)) {
        uint16_t bus = amy_validate_bus(e->bus);
        d.param = BUS; d.data.i = bus; add_delta_to_queue(&d);
    }
    EVENT_TO_DELTA_I(wave, WAVE)
    // PRESET before MODE, and it matters: pcm_loop_config_allowed() refuses
    // whichever of the pair arrives second and makes the configuration
    // impossible. A single message asking for a file-backed preset AND a
    // PCM_LOOP* mode is the common way to hit that, and refusing the *mode*
    // leaves something useful (the sample, playing once) where refusing the
    // preset would leave a loop mode pointing at nothing.
    EVENT_TO_DELTA_I(preset, PRESET)
    EVENT_TO_DELTA_I(mode, MODE)
    EVENT_TO_DELTA_F(midi_note, MIDI_NOTE)
    EVENT_TO_DELTA_COEFS(amp_coefs, AMP)
    EVENT_TO_DELTA_FREQ_COEFS(freq_coefs, FREQ)
    EVENT_TO_DELTA_FREQ_COEFS(filter_freq_coefs, FILTER_FREQ)
    EVENT_TO_DELTA_COEFS(duty_coefs, DUTY)
    EVENT_TO_DELTA_COEFS(pan_coefs, PAN)
    EVENT_TO_DELTA_F(feedback, FEEDBACK)
    EVENT_TO_DELTA_F(trigger_phase, PHASE)
    EVENT_TO_DELTA_I(unison_count, UNISON_COUNT)
    EVENT_TO_DELTA_F(unison_spacing, UNISON_SPACING)
    EVENT_TO_DELTA_F(unison_offset, UNISON_OFFSET)
    EVENT_TO_DELTA_F(unison_blend, UNISON_BLEND)
    EVENT_TO_DELTA_I(unison_groups, UNISON_GROUPS)
    EVENT_TO_DELTA_F(unison_interval1, UNISON_INTERVAL1)
    EVENT_TO_DELTA_F(unison_interval2, UNISON_INTERVAL2)
    EVENT_TO_DELTA_F(unison_interval3, UNISON_INTERVAL3)
    EVENT_TO_DELTA_F(unison_frame_spread, UNISON_FRAME_SPREAD)
    EVENT_TO_DELTA_I(unison_random, UNISON_RANDOM)
    EVENT_TO_DELTA_I(dx7_scale, DX7_SCALE)
    EVENT_TO_DELTA_I(sample_offset, SAMPLE_OFFSET)
    EVENT_TO_DELTA_F(fit_ticks, FIT)
    EVENT_TO_DELTA_F(fit_ms, FIT_MS)
    EVENT_TO_DELTA_I(fit_search, FIT_SEARCH)
    EVENT_TO_DELTA_F(pitch_bend, PITCH_BEND)
    EVENT_TO_DELTA_I(latency_ms, LATENCY)
    EVENT_TO_DELTA_F(tempo, TEMPO)
    EVENT_TO_DELTA_LOG(ratio, RATIO)
    EVENT_TO_DELTA_F(resonance, RESONANCE)
    EVENT_TO_DELTA_I(portamento_ms, PORTAMENTO)
    EVENT_TO_DELTA_OSC_REF(chained_osc, CHAINED_OSC, "chained_osc")
    // reset_osc's payload is an osc number sometimes and a mask of RESET_*
    // bits the rest of the time -- play_delta tells them apart by the same
    // test. Only the osc-number form is voice-relative, so only it gets
    // base_osc added and the voice's range enforced; a mask goes through
    // untouched (adding base_osc to one, as we used to, was meaningless).
    if (AMY_IS_SET(e->reset_osc) && e->reset_osc < (uint32_t)AMY_OSCS + amy_global.config.max_buses) {
        EVENT_TO_DELTA_OSC_REF(reset_osc, RESET_OSC, "reset")
    } else if (AMY_IS_SET(e->reset_osc)) {
        d.param = RESET_OSC; d.data.i = e->reset_osc;
        send_reset(&d);
    }
    // One delta per mod source slot, and only for the slots this event actually
    // names, so `mod_source=3` still means "slot 0 = osc 3, leave slot 1 alone".
    for (int i = 0; i < NUM_MOD_SOURCES; ++i) {
        EVENT_TO_DELTA_OSC_REF(mod_source[i], MOD_SOURCE_START + i, "mod_source")
    }
    EVENT_TO_DELTA_I(note_source_channel, NOTE_SOURCE_CHANNEL)
    EVENT_TO_DELTA_I(filter_type, FILTER_TYPE)
    // Only an event that named an osc distorts one: with no osc named, d.osc
    // above defaulted to 0, and these fields have already gone to a bus.
    if (AMY_IS_SET(e->osc)) {
        EVENT_TO_DELTA_I(dist_clip, DIST_CLIP_EN)
        EVENT_TO_DELTA_I(dist_fold, DIST_FOLD_EN)
        EVENT_TO_DELTA_I(dist_crush, DIST_CRUSH_EN)
        EVENT_TO_DELTA_I(dist_bits, DIST_BITS)
        EVENT_TO_DELTA_I(dist_rate, DIST_RATE)
        EVENT_TO_DELTA_COEFS_COEF0_SPECIAL(dist_drive_coefs, DIST_LOGDRIVE, logdrive_of_drive)
        EVENT_TO_DELTA_COEFS(dist_mix_coefs, DIST_MIX)
    }
    EVENT_TO_DELTA_I(algorithm, ALGORITHM)
    EVENT_TO_DELTA_I(eg_type[0], EG0_TYPE)
    EVENT_TO_DELTA_I(eg_type[1], EG1_TYPE)

    bool algo_ops_set = false;
    for (int i = 0; i < MAX_ALGO_OPS; ++i) {
        if(AMY_IS_SET(e->algo_source[i])) {
            algo_ops_set = true;
            break;
        }
    }
    if (algo_ops_set) {
        for(uint8_t i = 0; i < MAX_ALGO_OPS; i++) {
            d.param = ALGO_SOURCE_START + i;
            if (AMY_IS_SET(e->algo_source[i])) {
                if (!osc_ref_within_voice((int)e->algo_source[i], oscs_per_voice, "algo_source"))
                    continue;   // leave this operator's source as it was
                d.data.i = e->algo_source[i] + base_osc;
            } else{
                d.data.i = e->algo_source[i];
            }
            add_delta_to_queue(&d);
        }
    }

    uint32_t *bp_times_ms[MAX_BREAKPOINT_SETS] = {e->eg0_times, e->eg1_times};
    float *bp_values[MAX_BREAKPOINT_SETS] = {e->eg0_values, e->eg1_values};
    for (uint8_t i = 0; i < MAX_BREAKPOINT_SETS; i++) {
        // amy_parse_message sets bp_is_set for anything including an empty bp string.
        // Direct API calls can set typed breakpoint arrays without touching bp_is_set.
        bool bp_arrays_set = AMY_IS_SET(bp_times_ms[i][0]) || AMY_IS_SET(bp_values[i][0]);
        if(AMY_IS_SET(e->bp_is_set[i]) || bp_arrays_set) {
            int num_bps = 0;
            for (int j = 0; j < MAX_BREAKPOINTS; ++j) {
                if (AMY_IS_SET(bp_times_ms[i][j]) || AMY_IS_SET(bp_values[i][j])) {
                    num_bps = j + 1;
                }
            }
            for(uint8_t j = 0; j < num_bps; j++) {
                if(AMY_IS_SET(bp_times_ms[i][j])) {
                    d.param = BP_START + (j * 2) + (i * MAX_BREAKPOINTS * 2);
                    d.data.i = ms_to_samples((uint32_t)bp_times_ms[i][j]);
                    add_delta_to_queue(&d);
                }
                if(AMY_IS_SET(bp_values[i][j])) {
                    d.param = BP_START + (j * 2 + 1) + (i * MAX_BREAKPOINTS * 2);
                    d.data.f = bp_values[i][j];
                    add_delta_to_queue(&d);
                }
            }
            // Send an unset value as the last + 1 breakpoint time to indicate the end of the BP set.
            //if (num_bps < MAX_BREAKPOINTS) {
            //    d.param = BP_START + (num_bps * 2) + (i * MAX_BREAKPOINTS * 2);
            //    d.data.i = AMY_UNSET_VALUE(d.data.i);
            //    add_delta_to_queue(&d);
            //}
            // If we do this, then you can't set one value in the middle of a BP set without
            // setting all the rest, because at this point we can't distinguish trailing
            // commas from a truncated list.
            // If we *don't* do this, you can't truncate an existing BP list, because the
            // trailing part you don't overwrite never gets removed.  However, it seems like
            // we don't have any use-cases where someone wants to curtail a BP list - but
            // we *do* have use-cases for wanting to change the sustain level without
            // re-specifying the release, so *don't* do this wins for now.
        }
    }

    // add this last -- this is a trigger, that if sent alongside osc setup parameters, you want to run after those

    EVENT_TO_DELTA_F(velocity, VELOCITY)


end:
    AMY_PROFILE_STOP(AMY_ADD_DELTA);

}


void reset_modosc(struct mod_synthinfo *pmsynth) {
        if (pmsynth != NULL) {
        pmsynth->last_duty = 0.5f;
        pmsynth->amp = 0;  // This matters for wave=PARTIAL, where msynth amp is effectively 1-frame delayed.
        pmsynth->last_amp = 0;
        pmsynth->logfreq = 0;
        pmsynth->filter_logfreq = 0;
        AMY_UNSET(pmsynth->last_filter_logfreq);
        pmsynth->duty = 0.5f;
        pmsynth->pan = 0.5f;
        pmsynth->feedback = F2S(0); //.996; todo ks feedback is v different from fm feedback
        pmsynth->resonance = 0.7f;
        pmsynth->dist_drive = 1.0f;
        pmsynth->dist_mix = 1.0f;
        pmsynth->state = 0;
        pmsynth->pcm_delay = 0;
        pmsynth->fade_end = 0;
        pmsynth->fade_amp = 0;
    }
}

// Defaults for the live member of the wave-specific union.  Owns nothing:
// callers release the old kind's allocations first.
void wave_kind_set_defaults(struct synthinfo *psynth) {
    switch (psynth->wave_kind) {
    case WAVE_KIND_ALGO:
        psynth->algorithm = 0;
        for (uint8_t j = 0; j < MAX_ALGO_OPS; j++) AMY_UNSET(psynth->algo_source[j]);
        break;
    case WAVE_KIND_PCM:
        AMY_UNSET(psynth->fit_ticks);
        AMY_UNSET(psynth->fit_ms);
        AMY_UNSET(psynth->fit_search);
        psynth->stretch = NULL;
        break;
    case WAVE_KIND_KS:
        psynth->ks_ring = NULL;
        psynth->ks_tune_state = 0;
        break;
    case WAVE_KIND_LUT:
        for (int j = 0; j < AMY_UNISON_MAX - 1; ++j) psynth->unison_phase[j] = F2P(0);
        break;
    default:
        break;
    }
}

uint8_t wave_kind_of_wave(uint16_t wave) {
    if (wave == ALGO) return WAVE_KIND_ALGO;
    if (AMY_WAVE_IS_PCM(wave)) return WAVE_KIND_PCM;
    if (wave == KS) return WAVE_KIND_KS;
    return WAVE_KIND_NONE;
}

// Free what the osc owns outside its own block, leaving the pointers NULL.
static void osc_release_allocs(struct synthinfo *psynth) {
    free(psynth->dist);
    psynth->dist = NULL;
    if (psynth->wave_kind == WAVE_KIND_KS) {
        free(psynth->ks_ring);
        psynth->ks_ring = NULL;
    } else if (psynth->wave_kind == WAVE_KIND_PCM) {
        free(psynth->stretch);
        psynth->stretch = NULL;
    }
}

// Make kind the live member of the osc's wave-specific union.  A no-op if it
// already is; otherwise the old kind's config is dropped (and its ring or
// stretcher freed), and the new kind starts at its defaults.
void osc_set_wave_kind(uint16_t osc, uint8_t kind) {
    struct synthinfo *psynth = synth[osc];
    if (psynth->wave_kind == kind) return;
    if (psynth->wave_kind == WAVE_KIND_KS) free(psynth->ks_ring);
    else if (psynth->wave_kind == WAVE_KIND_PCM) free(psynth->stretch);
    psynth->wave_kind = kind;
    wave_kind_set_defaults(psynth);
}

// The waves the unison cluster renders on (WAVE_KIND_LUT).
static bool wave_is_lut(uint16_t wave) {
    return wave == SINE || wave == SAW_UP || wave == SAW_DOWN || wave == PULSE
        || wave == TRIANGLE || wave == WAVETABLE;
}

// A LUT wave with a cluster configured claims WAVE_KIND_LUT for the copies'
// phases, at whichever delta makes both true.
static void unison_claim_kind(uint16_t osc) {
    struct synthinfo *psynth = synth[osc];
    if (wave_is_lut(psynth->wave) && (psynth->unison_count > 1 || psynth->unison_offset != 0))
        osc_set_wave_kind(osc, WAVE_KIND_LUT);
}

const osc_dist_t osc_dist_defaults = {
    .stages = 0,
    .bits = 16,
    .rate = 1,
    .logdrive_coefs = {0},  // [COEF_CONST] = log2(1.0): unity drive.
    .mix_coefs = {[COEF_CONST] = 1.0f},
};

// The osc's distortion block, allocated (at its defaults) on first use.
// NULL on OOM: the caller drops the delta, leaving the osc undistorted.
osc_dist_t *osc_dist_alloc(uint16_t osc) {
    if (synth[osc]->dist == NULL) {
        osc_dist_t *dist = (osc_dist_t *)malloc_caps(sizeof(osc_dist_t), amy_global.config.ram_caps_oscs);
        if (dist == NULL) {
            amy_oom("osc_dist_alloc: out of memory for osc %d\n", osc);
            return NULL;
        }
        *dist = osc_dist_defaults;
        synth[osc]->dist = dist;
    }
    return synth[osc]->dist;
}

void reset_osc_params(struct synthinfo *psynth) {
    // osc params are the things set through the amy_event API
    // Event-derived config
    psynth->bus = AMY_DEFAULT_BUS;
    psynth->wave = SINE;
    psynth->mode = MODE_NONE;
    AMY_UNSET(psynth->preset);
    AMY_UNSET(psynth->s_note_source_channel);
    AMY_UNSET(psynth->midi_note);
    psynth->velocity = 0;
    for (int j = 0; j < NUM_COMBO_COEFS; ++j)  psynth->amp_coefs[j] = 0;
    psynth->amp_coefs[COEF_CONST] = 1.0f;  // Default overall gain
    psynth->amp_coefs[COEF_VEL] = 1.0f;    // Default sensitive to vel
    psynth->amp_coefs[COEF_EG0] = 1.0f;    // Default gate by eg0
    for (int j = 0; j < NUM_COMBO_COEFS; ++j)  psynth->logfreq_coefs[j] = 0;
    psynth->logfreq_coefs[COEF_NOTE] = 1.0;
    psynth->logfreq_coefs[COEF_BEND] = 1.0;
    for (int j = 0; j < NUM_COMBO_COEFS; ++j)  psynth->filter_logfreq_coefs[j] = 0;
    for (int j = 0; j < NUM_COMBO_COEFS; ++j)  psynth->duty_coefs[j] = 0;
    psynth->duty_coefs[COEF_CONST] = 0.5f;
    for (int j = 0; j < NUM_COMBO_COEFS; ++j)  psynth->pan_coefs[j] = 0;
    psynth->pan_coefs[COEF_CONST] = 0.5f;
    psynth->feedback = F2S(0); //.996; todo ks feedback is v different from fm feedback
    AMY_UNSET(psynth->trigger_phase);
    psynth->unison_count = 1;
    psynth->unison_spacing = 0;
    psynth->unison_offset = 0;
    psynth->unison_blend = 1.0f;
    psynth->unison_groups = 1;
    psynth->unison_interval1 = 0;
    psynth->unison_interval2 = 0;
    psynth->unison_interval3 = 0;
    psynth->unison_frame_spread = 0;
    psynth->unison_random = 0;
    psynth->dx7_scale = 0;
    psynth->dx7_gain = 1.0f;
    psynth->dx7_eg_speed = 1.0f;
    AMY_UNSET(psynth->sample_offset);
    AMY_UNSET(psynth->logratio);
    psynth->portamento_alpha = 0;
    psynth->resonance = 0.7f;
    psynth->filter_type = FILTER_NONE;
    // Owned allocations (dist, ks_ring, stretch) are released by
    // osc_release_allocs() before a reset; here psynth may be uninitialized
    // (set_event_for_osc's empty_synth), so just drop the references.
    psynth->dist = NULL;
    psynth->wave_kind = WAVE_KIND_NONE;
    wave_kind_set_defaults(psynth);
    AMY_UNSET(psynth->chained_osc);
    for(uint8_t j=0;j<NUM_MOD_SOURCES;j++) AMY_UNSET(psynth->mod_source[j]);
    for(uint8_t j=0;j<MAX_BREAKPOINT_SETS;j++) {
        // max_num_breakpoints describes the alloc for this synthinfo, and is *not* reset.
        for(uint8_t k=0;k<psynth->max_num_breakpoints[j];k++) {
            AMY_UNSET(psynth->breakpoint_times[j][k]);
            AMY_UNSET(psynth->breakpoint_values[j][k]);
        }
        psynth->eg_type[j] = ENVELOPE_NORMAL;  // ENVELOPE_LINEAR;  // no_amp_001: was ENVELOPE_NORMAL
    }
    // Default EG0 setup to be key gate
    psynth->breakpoint_times[0][0] = 0;
    psynth->breakpoint_values[0][0] = 1.0f;
    psynth->breakpoint_times[0][1] = 0;
    psynth->breakpoint_values[0][1] = 0;
    // Not part of event-driven config, but still stable through the evolution of a note.
    psynth->terminate_on_silence = 1;  // This is what we do, *except* for PCM.
    psynth->lut = NULL;
}

void reset_osc_state(struct synthinfo *psynth) {
    // osc state are the internal values that keep track of the osc evolution in time.
    psynth->role = SYNTH_IS_NORMAL;
    psynth->status = SYNTH_OFF;
    psynth->phase = F2P(0);
    if (psynth->wave_kind == WAVE_KIND_LUT)
        for (int j = 0; j < AMY_UNISON_MAX - 1; ++j) psynth->unison_phase[j] = F2P(0);
    AMY_UNSET(psynth->render_clock);
    AMY_UNSET(psynth->note_on_clock);
    psynth->note_off_clock = 0;  // Used to check that last event seen by note was off.
    AMY_UNSET(psynth->mod_value_clock);
    psynth->mod_value = F2S(0);
    for(uint8_t j=0;j<MAX_BREAKPOINT_SETS;j++) { psynth->last_scale[j] = 0; }
    psynth->last_two[0] = 0;
    psynth->last_two[1] = 0;
    // Runs in the render loop too, so it parks the stretcher rather than
    // freeing it.
    if (psynth->wave_kind == WAVE_KIND_PCM && psynth->stretch != NULL)
        memset(psynth->stretch, 0, sizeof(*psynth->stretch));
    for(int j = 0; j < 2 * FILT_NUM_DELAYS; ++j) psynth->filter_delay[j] = 0;
    psynth->last_filt_norm_bits = 0;
    if (psynth->dist != NULL) memset(&psynth->dist->state, 0, sizeof(psynth->dist->state));
}

void reset_osc_by_pointer(struct synthinfo *psynth, struct mod_synthinfo *pmsynth) {
    // set synth state to defaults given a pointer
    // Current state
    reset_osc_params(psynth);
    reset_osc_state(psynth);
    reset_modosc(pmsynth);
}

void reset_osc(uint16_t i ) {
    // set all the synth state to defaults
    if (synth[i] == NULL) return;
    osc_release_allocs(synth[i]);
    reset_osc_by_pointer(synth[i], msynth[i]);
    synth[i]->osc = i; // self-reference to make updating oscs easier
}

// The osc a copied reference points to: the matching one in the copy's voice.
static int cloned_ref(int ref, uint16_t from, uint16_t to, uint16_t num_oscs) {
    if (ref < from || ref >= from + num_oscs) return ref;
    return ref - from + to;
}

// Make num_oscs oscs from `to` copies of those from `from`: what a patch load
// does for every voice but the first. The result is what sending the first
// voice's config to the copy would give, so config is copied and any note in
// progress is not. The whole synthinfo is copied and then the rest put right,
// so a config field added to it needs nothing here unless it is a pointer or an
// osc number.
static void clone_oscs(uint16_t from, uint16_t to, uint16_t num_oscs) {
    if (from == to || from + num_oscs > AMY_OSCS || to + num_oscs > AMY_OSCS) return;
    // Every osc first, so that no reference below is to one not there yet.
    for (uint16_t i = 0; i < num_oscs; ++i) {
        reset_osc(to + i);
        if (synth[from + i] != NULL)
            ensure_osc_allocd(to + i, synth[from + i]->max_num_breakpoints);
    }
    for (uint16_t i = 0; i < num_oscs; ++i) {
        const struct synthinfo *src = synth[from + i];
        struct synthinfo *dst = synth[to + i];
        // An osc nothing has touched reads as the defaults.
        if (src == NULL || dst == NULL) continue;
        struct synthinfo own = *dst;
        *dst = *src;
        dst->osc = to + i;
        // Storage: the copy has its own.
        for (int s = 0; s < MAX_BREAKPOINT_SETS; ++s) {
            dst->max_num_breakpoints[s] = own.max_num_breakpoints[s];
            dst->breakpoint_times[s] = own.breakpoint_times[s];
            dst->breakpoint_values[s] = own.breakpoint_values[s];
            // Less than src has only if memory ran out.
            int n = MIN(own.max_num_breakpoints[s], src->max_num_breakpoints[s]);
            memcpy(dst->breakpoint_times[s], src->breakpoint_times[s], n * sizeof(uint32_t));
            memcpy(dst->breakpoint_values[s], src->breakpoint_values[s], n * sizeof(float));
        }
        dst->dist = NULL;
        if (src->dist != NULL && osc_dist_alloc(to + i) != NULL) *dst->dist = *src->dist;
        bool had_ring = false, had_stretch = false;
        if (dst->wave_kind == WAVE_KIND_KS) {
            had_ring = (dst->ks_ring != NULL);
            dst->ks_ring = NULL;
        } else if (dst->wave_kind == WAVE_KIND_PCM) {
            had_stretch = (dst->stretch != NULL);
            dst->stretch = NULL;
        }
        // References.
        if (AMY_IS_SET(dst->chained_osc))
            dst->chained_osc = cloned_ref(dst->chained_osc, from, to, num_oscs);
        for (int m = 0; m < NUM_MOD_SOURCES; ++m)
            if (AMY_IS_SET(dst->mod_source[m]))
                dst->mod_source[m] = cloned_ref(dst->mod_source[m], from, to, num_oscs);
        if (dst->wave_kind == WAVE_KIND_ALGO) {
            for (int a = 0; a < MAX_ALGO_OPS; ++a) {
                if (AMY_IS_UNSET(dst->algo_source[a])) continue;
                dst->algo_source[a] = cloned_ref(dst->algo_source[a], from, to, num_oscs);
                // Out of memory: render_algo must never see a NULL osc.
                if (synth[dst->algo_source[a]] == NULL) AMY_UNSET(dst->algo_source[a]);
            }
        }
        // The note.
        AMY_UNSET(dst->midi_note);
        AMY_UNSET(dst->s_note_source_channel);
        dst->velocity = 0;
        dst->dx7_gain = 1.0f;
        dst->dx7_eg_speed = 1.0f;
        if (src->role == SYNTH_IS_MOD_SOURCE) {
            // A modulator runs from when it is named as one, with no note, so
            // its state comes too, except for the storage left behind above.
            *msynth[to + i] = *msynth[from + i];
            if (had_ring || had_stretch)
                osc_note_on(to + i, freq_of_logfreq(dst->logfreq_coefs[COEF_CONST]));
        } else {
            uint8_t role = src->role;
            reset_osc_state(dst);
            dst->role = role;
            dst->terminate_on_silence = 1;
            dst->lut = NULL;
            // As the PHASE and UNISON_COUNT deltas do.
            if (AMY_IS_SET(dst->trigger_phase) && !AMY_WAVE_IS_PCM(dst->wave))
                dst->phase = F2P(dst->trigger_phase);
            if (unison_active(dst)) unison_note_on(to + i);
        }
    }
}

// A full reset has two halves. This one clears the tables that the threads
// sending events read and write: patches, voices, synths, MIDI mappings, CV
// triggers and note outputs. It runs when the reset is sent, so whatever is set
// up after that is kept, however late the other half plays. The render thread
// reads some of these tables, hence the render lock.
static void reset_tables(void) {
    amy_grab_render_lock();
    patches_reset();
    instruments_reset();
    midi_mappings_deinit();
    midi_mappings_init();
    midi_active_channels_reset();
    cv_trigger_deinit();
    cv_trigger_init();
    note_output_reset();
    amy_release_render_lock();
}

// The other half, run when the reset's delta plays: what the render thread owns.
static void reset_render_state(void) {
    // Put the noise generator into a known state.
    srand48(517730);
    // We reset oscs by freeing them.
    // Include per-bus chorus oscs (osc=AMY_OSCS..AMY_OSCS+amy_global.config.max_buses)
    for(uint16_t i=0;i<AMY_OSCS + amy_global.config.max_buses;i++) free_osc(i);
    //for(uint16_t i=0;i<AMY_OSCS + amy_global.config.max_buses;i++) reset_osc(i);
    // also reset filters and volume
    for (int bus = 0; bus < amy_global.config.max_buses; ++bus)
        amy_global.volume[bus] = 1.0f;
    my_srand48(517730);
    buses_reset();
    // Reset memorypcm
    pcm_unload_all_presets();
    cv_from_osc_deinit();
    cv_from_osc_init();
}

void amy_reset_oscs() {
    reset_render_state();
    reset_tables();
}

// Send a reset made of RESET_* bits: clear the tables now, and queue d (already
// holding the mask) for the rest. Both under the render lock, so a reset that is
// due now reaches the render thread whole.
static void send_reset(struct delta *d) {
    uint32_t mask = d->data.i;
    amy_grab_render_lock();
    if ((mask & RESET_PATCH) && (mask & RESET_ALL_NOTES)) {
        // RESET_PATCH takes away the voices that all_notes_off() goes by.
        amy_settle_deltas();
        all_notes_off();
    }
    add_delta_to_queue(d);
    // RESET_SYNTHS is a deprecated alias.
    if (mask & (RESET_ALL_OSCS | RESET_SYNTHS)) reset_tables();
    // One with a patch number never gets here: see amy_add_event().
    else if (mask & RESET_PATCH) patches_reset();
    amy_release_render_lock();
}


// Drop every delta that has not played yet.
void amy_deltas_reset() {
    amy_grab_render_lock();
    store_release(&delta_ring_tail, load_acquire(&delta_ring_head));
    amy_global.delta_last_added = NULL;
    delta_release_list(amy_global.delta_queue);
    amy_global.delta_queue = NULL;
    amy_global.delta_qsize = 0;
    amy_release_render_lock();
}

void alloc_osc(int osc, uint8_t *max_num_breakpoints) {
    peek_stack("alloc_osc");
    uint8_t default_num_breakpoints[MAX_BREAKPOINT_SETS] = {DEFAULT_NUM_BREAKPOINTS, DEFAULT_NUM_BREAKPOINTS};
    if (max_num_breakpoints == NULL) {
        max_num_breakpoints = default_num_breakpoints;
    }
    int total_num_breakpoints = 0;
    for (int i=0; i < MAX_BREAKPOINT_SETS; ++i)  total_num_breakpoints += max_num_breakpoints[i];
    // synthinfo, mod_synthinfo and the breakpoints share one block, each part
    // starting on an AMY_OSC_ALIGN boundary.
    size_t msynth_offset = AMY_OSC_ROUND(sizeof(struct synthinfo));
    size_t breakpoint_offset = msynth_offset + AMY_OSC_ROUND(sizeof(struct mod_synthinfo));
    uint8_t *ptr = malloc_caps_osc(breakpoint_offset + total_num_breakpoints * (sizeof(float) + sizeof(uint32_t)),
                                   amy_global.config.ram_caps_oscs);
    // On OOM leave the osc NULL; the voice goes silent instead of crashing.
    if (ptr == NULL) {
        amy_oom("alloc_osc: out of memory allocating osc %d\n", osc);
        synth[osc] = NULL;
        msynth[osc] = NULL;
        return;
    }
    synth[osc] = (struct synthinfo *)ptr;
    msynth[osc] = (struct mod_synthinfo *)(ptr + msynth_offset);
    // Point to the breakpoint sets.
    uint8_t *breakpoint_area = ptr + breakpoint_offset;
    for (int i=0; i < MAX_BREAKPOINT_SETS; ++i) {
        synth[osc]->max_num_breakpoints[i] = max_num_breakpoints[i];
        synth[osc]->breakpoint_times[i] = (uint32_t *)breakpoint_area;
        breakpoint_area +=  max_num_breakpoints[i] * sizeof(uint32_t);  // must be a multiple of 4 bytes
        synth[osc]->breakpoint_values[i] = (float *)breakpoint_area;
        breakpoint_area += sizeof(float) * max_num_breakpoints[i];
    }
    // Fresh memory: nothing owned yet, so reset_osc() has nothing to free.
    synth[osc]->dist = NULL;
    synth[osc]->wave_kind = WAVE_KIND_NONE;
    reset_osc(osc);
    //fprintf(stderr, "alloc_osc %d (0x%lx) num_breakpoints %d,%d\n", osc, (long)synth[osc], synth[osc]->max_num_breakpoints[0], synth[osc]->max_num_breakpoints[1]);
}

void free_osc(int osc) {
    if (synth[osc] != NULL) {
        //fprintf(stderr, "free_osc %d (0x%lx)\n", osc, (long)synth[osc]);
        osc_release_allocs(synth[osc]);
        free(synth[osc]);
    }
    synth[osc] = NULL;
    msynth[osc] = NULL;
}

// Ensure synth[osc] exists with at least the requested breakpoint capacity.
// Returns false on OOM: the osc is still NULL, or (for a grow) keeps its old,
// smaller vectors.
bool ensure_osc_allocd(int osc, uint8_t *max_num_breakpoints) {
    // The osc number can come from wire data (directly, or shifted by
    // base_osc/algo_source arithmetic), so bounds-check before indexing
    // synth[], which has AMY_OSCS + max_buses (chorus mod oscs) entries.
    // Callers treat false the same as OOM: they drop the delta.
    if (osc < 0 || osc >= (int)(AMY_OSCS + amy_global.config.max_buses)) {
        fprintf(stderr, "osc %d out of range 0..%d, dropped\n",
                osc, (int)(AMY_OSCS + amy_global.config.max_buses) - 1);
        return false;
    }
    if (synth[osc] == NULL) {
        alloc_osc(osc, max_num_breakpoints);
        return synth[osc] != NULL;
    }
    if (max_num_breakpoints) {
        bool realloc_needed = false;
        uint8_t new_max_num_breakpoints[MAX_BREAKPOINT_SETS];
        for (int i = 0; i < MAX_BREAKPOINT_SETS; ++i) {
            // Never shrink a set; the copy below has to fit its old contents.
            new_max_num_breakpoints[i] = synth[osc]->max_num_breakpoints[i];
            if (synth[osc]->max_num_breakpoints[i] < max_num_breakpoints[i]) {
                realloc_needed = true;
                // Increase num_breakpoints in blocks of DEFAULT_NUM_BREAKPOINTS.
                new_max_num_breakpoints[i] = MIN(MAX_BREAKPOINTS,
                                                 DEFAULT_NUM_BREAKPOINTS * ((max_num_breakpoints[i] + DEFAULT_NUM_BREAKPOINTS - 1) / DEFAULT_NUM_BREAKPOINTS));
            }
        }
        if (realloc_needed) {
            //fprintf(stderr, "realloc for osc %d (breakpoints %d, %d -> %d, %d (wave=%d)\n", osc, synth[osc]->max_num_breakpoints[0], synth[osc]->max_num_breakpoints[1], max_num_breakpoints[0], max_num_breakpoints[1], synth[osc]->wave);
            // Allocate the replacement before freeing the old block, so OOM
            // leaves the osc's state intact.
            struct synthinfo *old_synth = synth[osc];
            struct mod_synthinfo *old_msynth = msynth[osc];
            synth[osc] = NULL;
            alloc_osc(osc, new_max_num_breakpoints);
            if (synth[osc] == NULL) {
                synth[osc] = old_synth;
                msynth[osc] = old_msynth;
                return false;
            }
            // Copy the old state over, keeping the new (larger) vectors.
            struct synthinfo *new_synth = synth[osc];
            struct synthinfo fresh = *new_synth;  // new vectors and counts
            *new_synth = *old_synth;
            for (int i = 0; i < MAX_BREAKPOINT_SETS; ++i) {
                new_synth->breakpoint_times[i] = fresh.breakpoint_times[i];
                new_synth->breakpoint_values[i] = fresh.breakpoint_values[i];
                new_synth->max_num_breakpoints[i] = fresh.max_num_breakpoints[i];
                int num_old_breakpoints = old_synth->max_num_breakpoints[i];
                for (int j = 0; j < num_old_breakpoints; ++j) {
                    new_synth->breakpoint_times[i][j] = old_synth->breakpoint_times[i][j];
                    new_synth->breakpoint_values[i][j] = old_synth->breakpoint_values[i][j];
                }
                // And clear the ones beyond
                for (int j = num_old_breakpoints; j < new_synth->max_num_breakpoints[i]; ++j) {
                    AMY_UNSET(new_synth->breakpoint_times[i][j]);
                    AMY_UNSET(new_synth->breakpoint_values[i][j]);
                }
            }
            free(old_synth);
        }
        for (int i = 0; i < MAX_BREAKPOINT_SETS; ++i)
            if (synth[osc]->max_num_breakpoints[i] < max_num_breakpoints[i]) return false;
    }
    return true;
}


// the synth object keeps held state, whereas deltas are only deltas/changes
int8_t oscs_init() {
    // Reset the sample clock before anything (like sequencer_init) anchors
    // timing against amy_sysclock() -- on a restart it still holds the
    // previous session's time.
    amy_global.total_blocks = 0;
    amy_global.total_samples = 0;
    amy_global.time = 0;
    algo_init();
    patches_init(amy_global.config.max_memory_patches);
    instruments_init(amy_global.config.max_synths);
    sequencer_init(amy_global.config.max_sequencer_tags);
    if(pcm_samples)  pcm_init();
    if(AMY_HAS_CUSTOM)  custom_init();
    // synth and msynth are now pointers to arrays of pointers to dynamically-allocated synth structures.
    synth = (struct synthinfo **) malloc_caps(sizeof(struct synthinfo *) * (AMY_OSCS + amy_global.config.max_buses), amy_global.config.ram_caps_synth);
    bzero(synth, sizeof(struct synthinfo *) * (AMY_OSCS + amy_global.config.max_buses));
    msynth = (struct mod_synthinfo **) malloc_caps(sizeof(struct mod_synthinfo *) * (AMY_OSCS + amy_global.config.max_buses), amy_global.config.ram_caps_synth);
    output_block_0 = (output_sample_type *) malloc_caps(sizeof(output_sample_type) * AMY_BLOCK_SIZE * AMY_NCHANS, amy_global.config.ram_caps_block);
    output_block_1 = (output_sample_type *) malloc_caps(sizeof(output_sample_type) * AMY_BLOCK_SIZE * AMY_NCHANS, amy_global.config.ram_caps_block);
    output_block = output_block_0;
    amy_in_block = (output_sample_type*)malloc_caps(sizeof(output_sample_type)*AMY_BLOCK_SIZE*AMY_NCHANS, amy_global.config.ram_caps_block);
    amy_external_in_block = (output_sample_type*)malloc_caps(sizeof(output_sample_type)*AMY_BLOCK_SIZE*AMY_NCHANS, amy_global.config.ram_caps_block);
    // set all oscillators to their default values
    amy_reset_oscs();
    // reset the deltas queue
    deltas_pool_init();
    amy_deltas_reset();

    midi_mappings_init();
    cv_trigger_init();
    cv_from_osc_init();

    // clear out both as local mode won't use fbl[1] 
    for(uint16_t core=0;core<AMY_CORES;++core) {
        fbl[core] = (SAMPLE**)malloc_caps(sizeof(SAMPLE*) * amy_global.config.max_buses, amy_global.config.ram_caps_fbl);
        per_osc_fb[core] = (SAMPLE**)malloc_caps(sizeof(SAMPLE*) * amy_global.config.max_buses, amy_global.config.ram_caps_fbl);
        if (fbl[core] == NULL || per_osc_fb[core] == NULL) {
            fprintf(stderr, "unable to alloc mix buffers for %d buses\n", amy_global.config.max_buses);
            return -1;
        }
        for (int bus = 0; bus < amy_global.config.max_buses; ++bus) {
            per_osc_fb[core][bus] = (SAMPLE*)malloc_caps(sizeof(SAMPLE) * AMY_BLOCK_SIZE, amy_global.config.ram_caps_fbl);
            fbl[core][bus] = (SAMPLE*)malloc_caps(sizeof(SAMPLE) * AMY_BLOCK_SIZE * AMY_NCHANS, amy_global.config.ram_caps_fbl);
            bzero(fbl[core][bus], sizeof(SAMPLE) * AMY_BLOCK_SIZE * AMY_NCHANS);
        }
    }

    // Set the optional inputs to 0
    for(uint16_t i=0;i<AMY_BLOCK_SIZE*AMY_NCHANS;i++) {
        amy_in_block[i] = 0;
        amy_external_in_block[i] = 0;
    }

    //printf("AMY online with %d oscillators, %d block size, %d cores, %d channels, %d pcm samples\n",
    //    AMY_OSCS, AMY_BLOCK_SIZE, AMY_CORES, AMY_NCHANS, pcm_samples);
    return 0;
}

#ifdef AMY_DEBUG
void fprint_combo_coefs(char *name, const float *coefs) {
    fprintf(stderr, "  %s:", name);
    for (int i=0; i < NUM_COMBO_COEFS; ++i) {
        fprintf(stderr, " %.3f", (double)coefs[i]);
    }
    fprintf(stderr, "\n");
}

void print_osc_debug(uint16_t i /* osc */, bool show_eg) {
    if (synth[i] == NULL)  {fprintf(stderr, "osc %" PRIu16 " not defined\n", i); return; }
    bool is_algo = (synth[i]->wave_kind == WAVE_KIND_ALGO);
    uint16_t algo_src[MAX_ALGO_OPS];
    for (int j = 0; j < MAX_ALGO_OPS; ++j) {
        if (is_algo) algo_src[j] = synth[i]->algo_source[j];
        else AMY_UNSET(algo_src[j]);
    }
    fprintf(stderr,"osc %" PRIu16 ": status %" PRIu8 " role %" PRIu8 " wave %" PRIu16 " mode %" PRIu16 " mod_source %" PRIu16 ",%" PRIu16 " velocity %f logratio %f feedback %f filtype %" PRIu8 " resonance %f portamento_alpha %f chained %" PRIu16 " algo %" PRIu8 " algo_source %" PRIu16 ",%" PRIu16 ",%" PRIu16 ",%" PRIu16 ",%" PRIu16 ",%" PRIu16 "  \n",
            i, synth[i]->status, synth[i]->role, synth[i]->wave, synth[i]->mode, synth[i]->mod_source[0], synth[i]->mod_source[1],
            (double)synth[i]->velocity, (double)synth[i]->logratio, (double)synth[i]->feedback, synth[i]->filter_type, (double)synth[i]->resonance, (double)synth[i]->portamento_alpha, synth[i]->chained_osc,
            is_algo ? synth[i]->algorithm : 0,
            algo_src[0], algo_src[1], algo_src[2], algo_src[3], algo_src[4], algo_src[5] );
    fprint_combo_coefs("amp_coefs", synth[i]->amp_coefs);
    fprint_combo_coefs("lfr_coefs", synth[i]->logfreq_coefs);
    fprint_combo_coefs("flf_coefs", synth[i]->filter_logfreq_coefs);
    fprint_combo_coefs("dut_coefs", synth[i]->duty_coefs);
    fprint_combo_coefs("pan_coefs", synth[i]->pan_coefs);
    const osc_dist_t *dist = synth[i]->dist ? synth[i]->dist : &osc_dist_defaults;
    fprint_combo_coefs("dsd_coefs", dist->logdrive_coefs);
    fprint_combo_coefs("dsm_coefs", dist->mix_coefs);
    if(show_eg) {
        for(uint8_t j=0;j<MAX_BREAKPOINT_SETS;j++) {
            fprintf(stderr,"  eg%" PRIu8 " (type %" PRIu8 "): ", j, synth[i]->eg_type[j]);
            for(uint8_t k=0;k<synth[i]->max_num_breakpoints[j];k++) {
                fprintf(stderr,"%" PRIi32 ": %f ", synth[i]->breakpoint_times[j][k], (double)synth[i]->breakpoint_values[j][k]);
            }
            fprintf(stderr,"\n");
        }
        fprintf(stderr,"mod osc %" PRIu16 ": amp: %f, logfreq %f duty %f filter_logfreq %f resonance %f fb/bw %f pan %f state %" PRIu16 "\n", i, (double)msynth[i]->amp, (double)msynth[i]->logfreq, (double)msynth[i]->duty, (double)msynth[i]->filter_logfreq, (double)msynth[i]->resonance, (double)msynth[i]->feedback, (double)msynth[i]->pan, msynth[i]->state);
    }
}

// types: 0 - show profile if set
//        1 - show profile, queue
//        2 - show profile, queue, osc data
void show_debug(uint8_t type) {
    amy_global.debug_flag = type;
    amy_profiles_print();
    #ifdef ALLES
    esp_show_debug();
    #endif
    if(type>0) {
        amy_grab_render_lock();
        amy_collect_deltas();
        struct delta * ptr = amy_global.delta_queue;
        uint16_t q = amy_global.delta_qsize;
        if(q > 25) q = 25;
        for(uint16_t i=0;i<q;i++) {
            fprintf(stderr,"%" PRIu16 " time %" PRIu32 " osc %" PRIu16 " param %d - %f %" PRIu32 "\n", i, ptr->time, ptr->osc, ptr->param, (double)ptr->data.f, ptr->data.i);
            ptr = ptr->next;
        }
        fprintf(stderr, "deltas_queue len %" PRIi32 ", free len %" PRIi32 "\n", delta_list_len(amy_global.delta_queue), delta_num_free());
        amy_release_render_lock();
        sequencer_debug();
    }
    if(type>1) {
        // print out all the osc data
        //printf("global: filter %f resonance %f volume %f bend %f status %d\n", amy_global.filter_freq, amy_global.resonance, amy_global.volume, amy_global.pitch_bend, amy_global.status);
        // One volume per configured bus -- this used to print four whatever
        // max_buses is, which reads past the end of a build with fewer.
        fprintf(stderr, "global: volume");
        for (int bus = 0; bus < amy_global.config.max_buses; ++bus)
            fprintf(stderr, " %.3f", (double)amy_global.volume[bus]);
        fprintf(stderr, " bend %f bus 0 eq: %f %f %f \n", (double)amy_global.pitch_bend, (double)S2F(amy_global.bus[0]->eq.eq[0]), (double)S2F(amy_global.bus[0]->eq.eq[1]), (double)S2F(amy_global.bus[0]->eq.eq[2]));
        for(uint16_t i=0;i<10 /* AMY_OSCS */;i++) {
            print_osc_debug(i, (type > 3) /* show_eg */);
        }
        if (type > 4) {
            patches_debug();
        }
        if (type > 5) {
            midi_mapping_debug();
            midi_active_channels_debug();
            cv_trigger_debug();
        }
        if (type > 6) {
            for (int synth = 0; synth < 32 /* MAX_INSTRUMENTS */; ++synth) {
                if (instrument_number_exists(synth, NULL)) {
                    fprintf(stderr, "synth %d:\n", synth);
                    void * state = NULL;
                    amy_event event = amy_default_event();
                    char s[MAX_MESSAGE_LEN];
                    bool include_fx = true;
                    do {
                        state = yield_synth_events(synth, &event, include_fx, state);
                        sprint_event(&event, s, MAX_MESSAGE_LEN, false);
                        fprintf(stderr, "%s\n", s);
                    } while(state != NULL);
                }
            }
        }
        fprintf(stderr, "\n");
    }
}
#else
// Without AMY_DEBUG the debug dumps are stubs. They print floats, and a float
// passed to printf is a double: on single-precision-FPU targets that links
// software-double code, and needs a C library whose printf has %f.
void print_osc_debug(uint16_t i, bool show_eg) { (void)i; (void)show_eg; }
void show_debug(uint8_t type) {
    (void)type;
    fprintf(stderr, "show_debug: AMY was built without AMY_DEBUG\n");
}
#endif // AMY_DEBUG

void oscs_deinit() {
    cv_from_osc_deinit();
    note_output_reset();
    cv_trigger_deinit();
    midi_mappings_deinit();
    for (int bus = 0; bus < amy_global.config.max_buses; ++bus) {
        dealloc_chorus_delay_lines(bus);
        dealloc_echo_delay_lines(bus);
        dealloc_reverb_delay_lines(bus);
    }
    for(int core = 0; core < AMY_CORES; ++core) {
        for (int bus = 0; bus < amy_global.config.max_buses; ++bus) {
            free(fbl[core][bus]);
            free(per_osc_fb[core][bus]);
        }
        free(fbl[core]);
        free(per_osc_fb[core]);
        fbl[core] = NULL;
        per_osc_fb[core] = NULL;
    }
    deltas_pool_free();
    // Include chorus osc (osc=AMY_OSCS)
    for (int i = 0; i < AMY_OSCS + amy_global.config.max_buses; ++i) free_osc(i);
    free(amy_external_in_block);
    free(amy_in_block);
    free(output_block_1);
    free(output_block_0);
    free(msynth);
    free(synth);
    if(AMY_HAS_CUSTOM)  custom_deinit();
    if(pcm_samples)  pcm_deinit();
    sequencer_deinit();
    instruments_deinit();
    patches_deinit();
    algo_deinit();
}

void osc_note_on(uint16_t osc, float initial_freq) {
    //fprintf(stderr,"Note on: osc %d wav %d note %.3f vel %.3f\n",
    //        osc, synth[osc]->wave,
    //        synth[osc]->midi_note, synth[osc]->velocity);
    // take care of fm & ks first -- no special treatment for bp/mod
    switch (synth[osc]->wave) {
    case KS: if(amy_global.config.ks_oscs) ks_note_on(osc, initial_freq); break;
    case SINE: sine_note_on(osc, initial_freq); break;
    case SAW_DOWN: saw_down_note_on(osc, initial_freq); break;
    case SAW_UP: saw_up_note_on(osc, initial_freq); break;
    case TRIANGLE: triangle_note_on(osc, initial_freq); break;
    case PULSE: pulse_note_on(osc, initial_freq); break;
    case PCM:
    case PCM_LEFT:
    case PCM_RIGHT:
        pcm_note_on(osc);
        break;
    case ALGO: algo_note_on(osc, initial_freq); break;
    case NOISE: noise_note_on(osc); break;
    case AUDIO_IN0: audio_in_note_on(osc, 0); break;
    case AUDIO_IN1: audio_in_note_on(osc, 1); break;
    case AUDIO_EXT0: external_audio_in_note_on(osc, 0); break;
    case AUDIO_EXT1: external_audio_in_note_on(osc, 1); break;
    case BYO_PARTIALS: if(AMY_HAS_PARTIALS) partials_note_on(osc); break;
    case INTERP_PARTIALS: if(AMY_HAS_PARTIALS) interp_partials_note_on(osc); break;
    #ifdef AMY_WAVETABLE
    case WAVETABLE: wavetable_note_on(osc, initial_freq); break;
    #endif
    case SILENT: /* nothing */ break;
    case CUSTOM: if(AMY_HAS_CUSTOM) custom_note_on(osc, initial_freq); break;
    default: break;
    }
}

int chained_osc_would_cause_loop(uint16_t osc, uint16_t chained_osc) {
    // Check to see if chaining this osc would cause a loop.
    uint16_t next_osc = chained_osc;
    do {
        // Walk without allocating: an osc with no storage is at its defaults,
        // so its chained_osc is unset and the chain ends here -- no loop. The
        // link site allocates what it is about to write to.
        if (synth[next_osc] == NULL) return false;
        if (next_osc == osc) {
            fprintf(stderr, "chaining osc %d to osc %d would cause loop.\n",
                    chained_osc, osc);
            return true;
        }
        next_osc = synth[next_osc]->chained_osc;
    } while(AMY_IS_SET(next_osc));
    return false;
}

// Does `from` reach `target` by following mod_source edges?  With one mod
// source per osc this was a walk down a chain; with NUM_MOD_SOURCES of them it
// is a walk over a DAG, so it branches.  `budget` counts nodes visited: a
// cycle-free graph of N oscs has at most NUM_MOD_SOURCES * N edges, so running
// out means either a cycle or a graph too tangled to be worth chasing, and both
// answer "yes" -- refusing a legal-but-absurd assignment is the safe direction.
static bool mod_osc_reaches(uint16_t from, uint16_t target, int *budget) {
    if (!AMY_IS_SET(from)) return false;
    if ((*budget)-- <= 0) return true;
    // Walk without allocating (see chained_osc_would_cause_loop): an osc with
    // no storage has no mod_sources, so it reaches nothing.
    if (synth[from] == NULL) return false;
    if (from == target) return true;
    for (int i = 0; i < NUM_MOD_SOURCES; ++i)
        if (mod_osc_reaches(synth[from]->mod_source[i], target, budget)) return true;
    return false;
}

int mod_osc_would_cause_loop(uint16_t osc, uint16_t mod_osc) {
    // Check to see if setting one of osc's mod_sources to mod_osc would close a
    // cycle.  Modulators may themselves be modulated (chained modulators):
    // hold_and_modify() evaluates an osc's mod_sources recursively, so a cycle
    // (e.g. a->b->a) would recurse without bound. Mirrors
    // chained_osc_would_cause_loop() above.
    int budget = NUM_MOD_SOURCES * AMY_OSCS;
    if (mod_osc_reaches(mod_osc, osc, &budget)) {
        fprintf(stderr, "osc %d as mod_source for osc %d would cause loop.\n",
                mod_osc, osc);
        return true;
    }
    return false;
}

float portamento_ms_to_alpha(uint16_t portamento_ms) {
    return 1.0f  - 1.0f / (1 + portamento_ms * AMY_SAMPLE_RATE / 1000 / AMY_BLOCK_SIZE);
}

uint16_t alpha_to_portamento_ms(float alpha) {
    return (int)roundf(1000.0f * AMY_BLOCK_SIZE / AMY_SAMPLE_RATE / (1.0f - alpha)) - 1;
}

#define DELTA_TO_SYNTH_I(FLAG, FIELD)  if (d->param == FLAG) synth[d->osc]->FIELD = d->data.i;
#define DELTA_TO_SYNTH_F(FLAG, FIELD)  if (d->param == FLAG) synth[d->osc]->FIELD = d->data.f;
#define DELTA_TO_SYNTH_F_CLAMPED(FLAG, FIELD, MINVAL, MAXVAL) \
    if (d->param == FLAG) { synth[d->osc]->FIELD = MAX(MINVAL, MIN(MAXVAL, d->data.f)); }
#define DELTA_TO_SYNTH_I_CLAMPED(FLAG, FIELD, MINVAL, MAXVAL) \
    if (d->param == FLAG) { synth[d->osc]->FIELD = MAX(MINVAL, MIN(MAXVAL, (int32_t)d->data.i)); }
#define DELTA_TO_COEFS(FLAG, FIELD) \
    if (PARAM_IS_COMBO_COEF(d->param, FLAG)) \
        synth[d->osc]->FIELD[d->param - FLAG] = d->data.f;

// Apply a DIST_* delta.  An osc keeps no distortion block until a delta
// moves one of these off its default; one that only restates a default is
// already true and allocates nothing.
static void play_dist_delta(struct delta *d) {
    osc_dist_t *dist = synth[d->osc]->dist;
    if (dist == NULL) {
        const osc_dist_t *def = &osc_dist_defaults;
        bool is_default;
        if (d->param <= DIST_CRUSH_EN) is_default = (d->data.i == 0);
        else if (d->param == DIST_BITS) is_default = ((int32_t)d->data.i == def->bits);
        else if (d->param == DIST_RATE) is_default = ((int32_t)d->data.i == def->rate);
        else if (d->param < DIST_MIX) is_default = (d->data.f == def->logdrive_coefs[d->param - DIST_LOGDRIVE]);
        else is_default = (d->data.f == def->mix_coefs[d->param - DIST_MIX]);
        if (is_default) return;
        dist = osc_dist_alloc(d->osc);
        if (dist == NULL) return;
    }
    switch (d->param) {
    case DIST_CLIP_EN:
        if (d->data.i) dist->stages |= DIST_CLIP;
        else           dist->stages &= ~DIST_CLIP;
        break;
    case DIST_FOLD_EN:
        if (d->data.i) dist->stages |= DIST_FOLD;
        else           dist->stages &= ~DIST_FOLD;
        break;
    case DIST_CRUSH_EN:
        if (d->data.i) dist->stages |= DIST_CRUSH;
        else           dist->stages &= ~DIST_CRUSH;
        // The crusher is the only stage with state; restart its rate reducer
        // and DC blocker on toggle so a re-enable can't replay stale state.
        memset(&dist->state, 0, sizeof(dist->state));
        break;
    // Drive and mix are clamped in hold_and_modify instead, where their coefs
    // are combined; bits and rate have no coef rail, so they clamp here and
    // dist_block still gets a fully checked config.
    case DIST_BITS:  // > S_FRAC_BITS: quantization off
        dist->bits = MAX(1, MIN(24, (int32_t)d->data.i));
        break;
    case DIST_RATE:
        dist->rate = MAX(1, MIN(1024, (int32_t)d->data.i));
        break;
    default:
        if (d->param < DIST_MIX) dist->logdrive_coefs[d->param - DIST_LOGDRIVE] = d->data.f;
        else dist->mix_coefs[d->param - DIST_MIX] = d->data.f;
        break;
    }
}

// play an delta, now -- tell the audio loop to start making noise
void play_delta(struct delta *d) {
    AMY_PROFILE_START(PLAY_DELTA)
    //fprintf(stderr,"play_delta: time %d osc %d param %d val 0x%x, qsize %d\n", amy_global.total_blocks, d->osc, d->param, d->data.i, amy_global.delta_qsize);
    //uint8_t trig=0;
    // todo: delta-only side effect, remove

    if (d->param == NOTE_OUTPUT_NOTE || d->param == NOTE_OUTPUT_VELOCITY) {
        // A synth's note output; d->osc names the synth, not an osc.
        note_output_play_delta(d);
        AMY_PROFILE_STOP(PLAY_DELTA)
        return;
    }

    if (d->param == FREE_OSC) {
        // Voice release: ownership has ended and the state is discarded either
        // way, so return the storage too. Reading an unallocated osc yields
        // defaults, and the next touch re-allocates lazily. Handled before the
        // ensure below so we don't allocate an osc on the way to freeing it.
        if(d->data.i < (uint32_t)AMY_OSCS + amy_global.config.max_buses) {
            free_osc(d->data.i);
        }
        AMY_PROFILE_STOP(PLAY_DELTA)
        return;
    }

    if (d->param == CLONE_OSC) {
        // d->osc is the copy's first osc; the source and the count share data.
        clone_oscs(d->data.i & 0xFFFF, d->osc, d->data.i >> 16);
        AMY_PROFILE_STOP(PLAY_DELTA)
        return;
    }

    if (d->param != RESET_OSC) {
        // On OOM drop the delta; every branch below dereferences synth[d->osc].
        if (!ensure_osc_allocd(d->osc, NULL)) {
            AMY_PROFILE_STOP(PLAY_DELTA)
            return;
        }
    }

    if(d->param == MIDI_NOTE) {
        // Midi note and Velocity are propagated to chained_osc.
        // We ignore note values directed at MOD_SOURCE to avoid default voice note-on messing up mod_osc.
        // We ignore note values directed at ALGO_SOURCE, PARTIAL, or CHAINED oscs because they get note values from their parents.
        // Note, we're about to walk down the chain, but the *head* of the chain is not marked CHAINED.
        uint16_t osc = d->osc;
        if (!(synth[osc]->role == SYNTH_IS_MOD_SOURCE
              || synth[osc]->role == SYNTH_IS_ALGO_SOURCE
              || synth[osc]->role == SYNTH_IS_CHAINED
              || synth[osc]->wave == PARTIAL)) {
            while(AMY_IS_SET(osc) && synth[osc] != NULL) {  // a freed link ends the chain
                synth[osc]->midi_note = d->data.f;
                osc = synth[osc]->chained_osc;
            }
        }
    }
    if(d->param == WAVE) {
        // A switch to another wave drops the old wave's table; the saw, pulse
        // and triangle pick theirs when it is NULL.
        if (synth[d->osc]->wave != d->data.i) synth[d->osc]->lut = NULL;
        synth[d->osc]->wave = d->data.i;
        // A wave with kind-specific config claims the union; any other wave
        // leaves it alone (nothing reads it).
        uint8_t kind = wave_kind_of_wave(synth[d->osc]->wave);
        if (kind != WAVE_KIND_NONE) osc_set_wave_kind(d->osc, kind);
        unison_claim_kind(d->osc);
        // todo: delta-only side effect, remove
        // we do this because we need to set up LUTs for FM oscs. it's a TODO to make this cleaner
        if(synth[d->osc]->wave == SINE) {
            sine_note_on(d->osc, freq_of_logfreq(synth[d->osc]->logfreq_coefs[COEF_CONST]));
        }
    }
    // MODE and PRESET are assigned together, because neither is valid on its
    // own: a PCM_LOOP* mode on a file-backed preset is a configuration AMY
    // cannot honor. Whichever of the pair this delta carries is checked
    // against the value already on the osc, and refused with a warning rather
    // than accepted and quietly doing something else at note-on. (Only one
    // param matches per delta, so this reads as two cases but runs as one.)
    if (d->param == MODE || d->param == PRESET) {
        bool setting_mode = (d->param == MODE);
        uint16_t mode = setting_mode ? (uint16_t)d->data.i : synth[d->osc]->mode;
        uint16_t preset = setting_mode ? synth[d->osc]->preset : (uint16_t)d->data.i;
        if (pcm_loop_config_allowed(d->osc, mode, preset, setting_mode)) {
            if (setting_mode) synth[d->osc]->mode = mode;
            else synth[d->osc]->preset = preset;
        }
    }
    // Not DELTA_TO_SYNTH_I: the render loop indexes fbl[core][synth[osc]->bus]
    // directly, and a delta can arrive from a patch stored when max_buses was
    // higher than it is now, so this is the last place to catch a stale bus.
    if (d->param == BUS) {
        uint16_t bus = amy_validate_bus(d->data.i);
        synth[d->osc]->bus = bus;
        if (bus > amy_global.highest_bus) amy_global.highest_bus = bus;
    }
    DELTA_TO_SYNTH_F(FEEDBACK, feedback)
    DELTA_TO_SYNTH_F(RATIO, logratio)
    DELTA_TO_SYNTH_F(RESONANCE, resonance)
    if (d->param == FILTER_TYPE) {
        // The kernels store different things in filter_delay (raw vs b0-scaled input
        // history, the phaser's allpass chain), so another type's state rings the
        // new filter.  Restart from rest on a type change.
        if (synth[d->osc]->filter_type != d->data.i) reset_filter(d->osc);
        synth[d->osc]->filter_type = d->data.i;
    }
    if (d->param >= DIST_CLIP_EN && d->param < DIST_MIX + NUM_COMBO_COEFS) play_dist_delta(d);
    DELTA_TO_SYNTH_I(NOTE_SOURCE_CHANNEL, s_note_source_channel)
    DELTA_TO_SYNTH_I(EG0_TYPE, eg_type[0])
    DELTA_TO_SYNTH_I(EG1_TYPE, eg_type[1])
    if (d->param == PORTAMENTO) synth[d->osc]->portamento_alpha = portamento_ms_to_alpha(d->data.i);
    if (d->param == PHASE) {
        // Phase sets the *initial* phase of the osc.
        synth[d->osc]->trigger_phase = d->data.f;
        // .. but also warps the current phase to that value.
        // Skip for PCM because it doesn't really make much sense and causes brrr on web drum editor (#916).
        if (!AMY_WAVE_IS_PCM(synth[d->osc]->wave))
            synth[d->osc]->phase = F2P(synth[d->osc]->trigger_phase);
    }
    DELTA_TO_SYNTH_I_CLAMPED(UNISON_COUNT, unison_count, 1, AMY_UNISON_MAX)
    DELTA_TO_SYNTH_F_CLAMPED(UNISON_SPACING, unison_spacing, -AMY_UNISON_MAX_OCTAVES, AMY_UNISON_MAX_OCTAVES)
    DELTA_TO_SYNTH_F_CLAMPED(UNISON_OFFSET, unison_offset, -AMY_UNISON_MAX_OCTAVES, AMY_UNISON_MAX_OCTAVES)
    DELTA_TO_SYNTH_F_CLAMPED(UNISON_BLEND, unison_blend, 0.0f, 1.0f)
    DELTA_TO_SYNTH_I_CLAMPED(UNISON_GROUPS, unison_groups, 1, AMY_UNISON_GROUPS_MAX)
    DELTA_TO_SYNTH_F_CLAMPED(UNISON_INTERVAL1, unison_interval1, -AMY_UNISON_MAX_OCTAVES, AMY_UNISON_MAX_OCTAVES)
    DELTA_TO_SYNTH_F_CLAMPED(UNISON_INTERVAL2, unison_interval2, -AMY_UNISON_MAX_OCTAVES, AMY_UNISON_MAX_OCTAVES)
    DELTA_TO_SYNTH_F_CLAMPED(UNISON_INTERVAL3, unison_interval3, -AMY_UNISON_MAX_OCTAVES, AMY_UNISON_MAX_OCTAVES)
    DELTA_TO_SYNTH_F_CLAMPED(UNISON_FRAME_SPREAD, unison_frame_spread, 0.0f, 1.0f)
    DELTA_TO_SYNTH_I_CLAMPED(UNISON_RANDOM, unison_random, 0, 1)
    DELTA_TO_SYNTH_I(DX7_SCALE, dx7_scale)
    if (d->param >= UNISON_COUNT && d->param <= UNISON_RANDOM) unison_claim_kind(d->osc);
    // A mid-note change of count, groups or an interval respreads the copies
    // from copy 0, as at note-on, not from where they were left.
    if ((d->param == UNISON_COUNT || (d->param >= UNISON_GROUPS && d->param <= UNISON_INTERVAL3))
        && unison_active(synth[d->osc]))
        unison_note_on(d->osc);
    DELTA_TO_SYNTH_I(SAMPLE_OFFSET, sample_offset)
    if (d->param == FIT || d->param == FIT_SEARCH) {
        // Unsetting a PCM field on an osc of another kind is already true;
        // don't let it evict that kind's config.
        bool is_default = (d->param == FIT) ? (d->data.f < 0) : AMY_IS_UNSET((uint16_t)d->data.i);
        if (!is_default) osc_set_wave_kind(d->osc, WAVE_KIND_PCM);
        if (synth[d->osc]->wave_kind == WAVE_KIND_PCM) {
            if (d->param == FIT) {
                // Negative fit turns the feature back off; 0 means "pitch-shift at
                // original length"; > 0 is a target duration in sequencer ticks.
                if (d->data.f < 0) AMY_UNSET(synth[d->osc]->fit_ticks);
                else synth[d->osc]->fit_ticks = d->data.f;
            } else {
                synth[d->osc]->fit_search = d->data.i;
            }
        }
    }
    if (d->param == FIT_MS) {
        // A target duration in ms, for a host that keeps its own tempo: > 0
        // sets it and it is used instead of fit's ticks; <= 0 gives it up.
        if (d->data.f > 0) osc_set_wave_kind(d->osc, WAVE_KIND_PCM);
        if (synth[d->osc]->wave_kind == WAVE_KIND_PCM) {
            if (d->data.f > 0) synth[d->osc]->fit_ms = d->data.f;
            else AMY_UNSET(synth[d->osc]->fit_ms);
        }
    }
    DELTA_TO_COEFS(AMP, amp_coefs)
    DELTA_TO_COEFS(FREQ, logfreq_coefs)
    DELTA_TO_COEFS(FILTER_FREQ, filter_logfreq_coefs)
    DELTA_TO_COEFS(DUTY, duty_coefs)
    DELTA_TO_COEFS(PAN, pan_coefs)

    // todo, i really should clean this up
    if (PARAM_IS_BP_COEF(d->param)) {
        uint8_t pos = d->param - BP_START;
        uint8_t bp_set = 0;
        while(pos >= (MAX_BREAKPOINTS * 2)) { ++bp_set; pos -= (MAX_BREAKPOINTS * 2); }
        int bp_index = pos / 2;
        if (bp_index + 1 > synth[d->osc]->max_num_breakpoints[bp_set]) {
            uint8_t max_num_breakpoints[MAX_BREAKPOINT_SETS];
            for (int i = 0; i < MAX_BREAKPOINT_SETS; ++i)
                max_num_breakpoints[i] = synth[d->osc]->max_num_breakpoints[i];
            max_num_breakpoints[bp_set] = bp_index + 1;
            // realloc rounds up in blocks of DEFAULT_NUM_BREAKPOINTS (8).
            // On OOM the osc keeps its old, smaller vectors: drop the delta.
            if (!ensure_osc_allocd(d->osc, max_num_breakpoints)) {
                AMY_PROFILE_STOP(PLAY_DELTA)
                return;
            }
        }
        if(pos % 2 == 0) {
            synth[d->osc]->breakpoint_times[bp_set][pos / 2] = d->data.i;
        } else {
            synth[d->osc]->breakpoint_values[bp_set][(pos-1) / 2] = d->data.f;
        }
    }

    if (PARAM_IS_COMBO_COEF(d->param, AMP) ||
        PARAM_IS_BP_COEF(d->param)) {
        // Changes to Amp/filter/EGs can potentially make a silence-suspended note come back.
        // Revive the note if it hasn't seen a note_off since the last note_on.
        if (synth[d->osc]->status == SYNTH_INAUDIBLE && AMY_IS_UNSET(synth[d->osc]->note_off_clock))
            synth[d->osc]->status = SYNTH_AUDIBLE;
        // In theory, changing the amp coefs away from their defaults could turn on an osc.  But we won't
        // But it won't get started without a note-on.  Unfortunately, we can't call hold_and_modify first.
        // (if the osc has a modulator, we call the modulator in hold_and_modify, but the LUT hasn't been
        // set up yet, so we get an access error.)
        //else if (synth[d->osc]->status == SYNTH_OFF) {
        //    hold_and_modify(d->osc);
        //    if (msynth[d->osc]->amp > 0) {
        //        osc_note_on(d->osc, freq_of_logfreq(msynth[d->osc]->logfreq));
        //    }
        //}
    }
    if(d->param == CHAINED_OSC) {
        int chained_osc = d->data.i;
        if (chained_osc >=0 && chained_osc < AMY_OSCS &&
            !chained_osc_would_cause_loop(d->osc, chained_osc) &&
            ensure_osc_allocd(chained_osc, NULL)) {
            synth[d->osc]->chained_osc = chained_osc;
            synth[chained_osc]->role = SYNTH_IS_CHAINED;
        } else {
            // If we were pointing to a chained osc, it would have been flagged as SYNTH_IS_CHAINED, but now it is not in fact chained.  So it should be ..?
            if (AMY_IS_SET(synth[d->osc]->chained_osc))
                synth[synth[d->osc]->chained_osc]->role = SYNTH_IS_NORMAL;
            AMY_UNSET(synth[d->osc]->chained_osc);
        }
    }
    if(d->param == RESET_OSC) {
        // Remember that RESET_AMY and RESET_EVENTS are handled at parse time -- they can't be
        // carried in a delta -- so we don't deal with them here.
        if(d->data.i & RESET_TIMEBASE) {
            // Raise the flag only; the render thread re-zeroes the counters at
            // the next block boundary.  That is what lets the timebase reset be
            // an ordinary delta at all: play_delta is reachable from parse
            // threads too (patch/transfer loads), and a flag is safe to raise
            // from any of them, where the zeroing would not be.
            amy_reset_sysclock();
        }
        // The synths, patches and mappings went when the reset was sent: see
        // send_reset().
        if(d->data.i & (RESET_ALL_OSCS | RESET_SYNTHS)) {
            reset_render_state();
        }
        if(d->data.i & RESET_SEQUENCER) {
            sequencer_reset();
        }
        // A host hears about flag resets once this block's events are done
        // and the lock is released: see amy_execute_deltas().
        if(d->data.i >= (uint32_t)AMY_OSCS + amy_global.config.max_buses)
            amy_global.reset_hook_flags |= d->data.i;
        if(d->data.i & RESET_ALL_NOTES) {
            all_notes_off();
        }
        if(d->data.i < (uint32_t)AMY_OSCS + amy_global.config.max_buses) {
            reset_osc(d->data.i);
        }
    }
    if(d->param >= MOD_SOURCE_START && d->param < MOD_SOURCE_END) {
        uint16_t which_source = d->param - MOD_SOURCE_START;
        int mod_osc = d->data.i;
        // Modulators may themselves have mod_sources (chained modulators, e.g.
        // a slow LFO varying a vibrato LFO's rate or depth). That works because
        // hold_and_modify() evaluates mod_sources recursively, so - as with
        // CHAINED_OSC above - a cycle must be rejected before it is stored or
        // the recursion never terminates.
        if (mod_osc >= 0 && mod_osc < AMY_OSCS &&
            !mod_osc_would_cause_loop(d->osc, mod_osc) &&
            ensure_osc_allocd(mod_osc, NULL)) {
            synth[d->osc]->mod_source[which_source] = mod_osc;
            // NOTE: These are delta-only side effects.  A purist would strive to remove them.
            // When an oscillator is named as a modulator, we change its state.
            synth[mod_osc]->role = SYNTH_IS_MOD_SOURCE;
            // Remove default amplitude dependence on velocity when an oscillator is made a modulator.
            synth[mod_osc]->amp_coefs[COEF_VEL] = 0;
            // No longer record this osc in note_off state.
            AMY_UNSET(synth[mod_osc]->note_off_clock);
            // Start the mod osc.
            synth[mod_osc]->note_on_clock = amy_global.total_samples;  // Need a note_on_clock to have envelope work correctly.. not that we care about envelope
            osc_note_on(mod_osc, freq_of_logfreq(synth[mod_osc]->logfreq_coefs[COEF_CONST]));
        } else {
            AMY_UNSET(synth[d->osc]->mod_source[which_source]);
        }
    }
    if(d->param == ALGORITHM) {
        osc_set_wave_kind(d->osc, WAVE_KIND_ALGO);
        synth[d->osc]->algorithm = d->data.i;
        // This is a DX7-style control osc; ensure eg_types are set
        // but only when ALGO is specified, so user can override later if desired->
        synth[d->osc]->eg_type[0] = ENVELOPE_DX7;
        synth[d->osc]->eg_type[1] = ENVELOPE_TRUE_EXPONENTIAL;
    }
    if(d->param >= ALGO_SOURCE_START && d->param < ALGO_SOURCE_END
       && (AMY_IS_SET((int16_t)d->data.i) || synth[d->osc]->wave_kind == WAVE_KIND_ALGO)) {
        // (An unset source on an osc of another kind is already true; don't
        // let it evict that kind's config.)
        osc_set_wave_kind(d->osc, WAVE_KIND_ALGO);
        uint16_t which_source = d->param - ALGO_SOURCE_START;
        synth[d->osc]->algo_source[which_source] = d->data.i;
        if(AMY_IS_SET(synth[d->osc]->algo_source[which_source])) {
            int osc = synth[d->osc]->algo_source[which_source];
            // On OOM unset the source so render_algo never sees a NULL osc.
            if (!ensure_osc_allocd(osc, NULL)) {
                AMY_UNSET(synth[d->osc]->algo_source[which_source]);
            } else {
                synth[osc]->role = SYNTH_IS_ALGO_SOURCE;
                // Configure the amp envelope appropriately, just once when named as an algo_source.
                synth[osc]->eg_type[0] = ENVELOPE_DX7;
            }
        }
    }
    // for global changes, just make the change, no need to update the per-osc synth
    uint16_t bus = d->osc;  // We assume d.osc was hijacked in amy_event_to_deltas_queue
    // ...but only for the bus-directed params below; for every other delta
    // d->osc is an osc number, so clamp quietly rather than complaining about
    // osc 12 not being a bus.
    if (bus >= amy_global.config.max_buses) bus = AMY_DEFAULT_BUS;
    if (PARAM_IS_BUS_DIRECTED(d->param) && bus > amy_global.highest_bus) amy_global.highest_bus = bus;
    if(d->param == VOLUME) amy_global.volume[bus] = d->data.f;
    if(d->param == PITCH_BEND) amy_global.pitch_bend = d->data.f;
    if(d->param == LATENCY) amy_global.latency_ms = d->data.i;
    if(d->param == TEMPO) {
        // Reject zero/negative/NaN tempo: sequencer_recompute divides by it.
        if (d->data.f > 0) { amy_global.tempo = d->data.f; sequencer_recompute(); }
        else {
            char t[24];
            amy_snprint_float(t, sizeof(t), d->data.f, 6, false);
            fprintf(stderr, "bad tempo %s ignored\n", t);
        }
    }
    if(d->param == EQ_L) amy_global.bus[bus]->eq.eq[0] = F2S(powf(10, d->data.f / 20.0f));
    if(d->param == EQ_M) amy_global.bus[bus]->eq.eq[1] = F2S(powf(10, d->data.f / 20.0f));
    if(d->param == EQ_H) amy_global.bus[bus]->eq.eq[2] = F2S(powf(10, d->data.f / 20.0f));
    if(d->param == EQ_L || d->param == EQ_M || d->param == EQ_H) parametric_eq_update(bus);
    if(d->param == ECHO_LEVEL) config_echo(bus, d->data.f, AMY_UNSET_FLOAT, AMY_UNSET_FLOAT, AMY_UNSET_FLOAT, AMY_UNSET_FLOAT);
    if(d->param == ECHO_DELAY_MS) config_echo(bus, AMY_UNSET_FLOAT, d->data.f, AMY_UNSET_FLOAT, AMY_UNSET_FLOAT, AMY_UNSET_FLOAT);
    if(d->param == ECHO_MAX_DELAY_MS) config_echo(bus, AMY_UNSET_FLOAT, AMY_UNSET_FLOAT, d->data.f, AMY_UNSET_FLOAT, AMY_UNSET_FLOAT);
    if(d->param == ECHO_FEEDBACK) config_echo(bus, AMY_UNSET_FLOAT, AMY_UNSET_FLOAT, AMY_UNSET_FLOAT, d->data.f, AMY_UNSET_FLOAT);
    if(d->param == ECHO_FILTER_COEF) config_echo(bus, AMY_UNSET_FLOAT, AMY_UNSET_FLOAT, AMY_UNSET_FLOAT, AMY_UNSET_FLOAT, d->data.f);
    if(d->param == CHORUS_LEVEL) config_chorus(bus, d->data.f, UINT16_MAX, AMY_UNSET_FLOAT, AMY_UNSET_FLOAT);
    if(d->param == CHORUS_MAX_DELAY) config_chorus(bus, AMY_UNSET_FLOAT, AMY_IS_UNSET(d->data.f)?UINT16_MAX : (uint16_t)roundf(d->data.f), AMY_UNSET_FLOAT, AMY_UNSET_FLOAT);
    if(d->param == CHORUS_LFO_FREQ) config_chorus(bus, AMY_UNSET_FLOAT, UINT16_MAX, d->data.f, AMY_UNSET_FLOAT);
    if(d->param == CHORUS_DEPTH) config_chorus(bus, AMY_UNSET_FLOAT, UINT16_MAX, AMY_UNSET_FLOAT, d->data.f);
    if(d->param == REVERB_LEVEL) config_reverb(bus, d->data.f, AMY_UNSET_FLOAT, AMY_UNSET_FLOAT, AMY_UNSET_FLOAT);
    if(d->param == REVERB_LIVENESS) config_reverb(bus, AMY_UNSET_FLOAT, d->data.f, AMY_UNSET_FLOAT, AMY_UNSET_FLOAT);
    if(d->param == REVERB_DAMPING) config_reverb(bus, AMY_UNSET_FLOAT, AMY_UNSET_FLOAT, d->data.f, AMY_UNSET_FLOAT);
    if(d->param == REVERB_XOVER_HZ) config_reverb(bus, AMY_UNSET_FLOAT, AMY_UNSET_FLOAT, AMY_UNSET_FLOAT, d->data.f);
    if(d->param == FX_LOWCUT_HZ) config_fx_lowcut(bus, d->data.f);
    // Per-bus distortion: same range rules as the per-osc stage (clamped here
    // so dist_process_bus doesn't range-check per block).
    if(d->param == BUS_DIST_CLIP_EN) {
        if (d->data.i) amy_global.bus[bus]->dist.stages |= DIST_CLIP;
        else           amy_global.bus[bus]->dist.stages &= ~DIST_CLIP;
    }
    if(d->param == BUS_DIST_FOLD_EN) {
        if (d->data.i) amy_global.bus[bus]->dist.stages |= DIST_FOLD;
        else           amy_global.bus[bus]->dist.stages &= ~DIST_FOLD;
    }
    if(d->param == BUS_DIST_CRUSH_EN) {
        if (d->data.i) amy_global.bus[bus]->dist.stages |= DIST_CRUSH;
        else           amy_global.bus[bus]->dist.stages &= ~DIST_CRUSH;
        // Restart the rate reducer and DC blocker on toggle, exactly as the
        // per-osc crush enable does.
        for (int c = 0; c < AMY_MAX_CHANNELS; ++c) {
            amy_global.bus[bus]->dist_state[c].hold = 0;
            amy_global.bus[bus]->dist_state[c].hold_count = 0;
            amy_global.bus[bus]->dist_state[c].hpf_yn1 = 0;
        }
    }
    if(d->param == BUS_DIST_DRIVE) { float v = d->data.f; if (v < 0.0f) v = 0.0f; if (v > DIST_MAX_DRIVE) v = DIST_MAX_DRIVE; amy_global.bus[bus]->dist.drive = v; }
    if(d->param == BUS_DIST_BITS)  { int32_t v = (int32_t)d->data.i; if (v < 1) v = 1; if (v > 24) v = 24; amy_global.bus[bus]->dist.bits = v; }
    if(d->param == BUS_DIST_RATE)  { int32_t v = (int32_t)d->data.i; if (v < 1) v = 1; if (v > 1024) v = 1024; amy_global.bus[bus]->dist.rate = v; }
    if(d->param == BUS_DIST_MIX)   { float v = d->data.f; if (v < 0.0f) v = 0.0f; if (v > 1.0f) v = 1.0f; amy_global.bus[bus]->dist.mix = v; }

    // triggers / envelopes
    // the only way a sound is made is if velocity (note on) is >0.
    // Ignore velocity deltas if we've already received one this frame.  This may be due to a loop in chained_oscs.
    if(d->param == VELOCITY) {
        //fprintf(stderr, "play_delta velocity %.1f osc %d note %.1f time %d\n", d->data.f, d->osc, synth[d->osc]->midi_note, d->time);
        if (d->data.f > 0) { // new note on (even if something is already playing on this osc)
            // Calculation common to all chained oscs.
            float note_logfreq = 0;
            if (AMY_IS_SET(synth[d->osc]->midi_note)) {
                // synth[osc]->logfreq_coefs[COEF_CONST] = 0;
                note_logfreq = logfreq_for_midi_note(synth[d->osc]->midi_note);
            }
            // Loop through chained oscs
            uint16_t osc = d->osc;
            //fprintf(stderr, "t %.3f: delta note_on: osc %d vel %.3f\n\r", amy_global.time, osc, d->data.f);
            while(AMY_IS_SET(osc) && synth[osc] != NULL) {  // a freed link ends the chain
                //fprintf(stderr, "osc: %d wave %d role %d\n\r", osc, synth[osc]->wave, synth[osc]->role);
                // Ignore velocity events for mod source / algo / partial notes.
                if (!(synth[osc]->role == SYNTH_IS_MOD_SOURCE
                      || synth[osc]->role == SYNTH_IS_ALGO_SOURCE
                      || synth[osc]->wave == PARTIAL)
                    && (AMY_IS_SET(synth[osc]->chained_osc)
                        || synth[osc]->amp_coefs[COEF_VEL] == 0
                        || synth[osc]->amp_coefs[COEF_VEL] > AMP_THRESH)) {
                    synth[osc]->velocity = d->data.f;  // was map_60dB_to_01f
                    // an osc came in with a note on.
                    // start the bp clock
                    synth[osc]->note_on_clock = amy_global.total_samples; //esp_timer_get_time() / 1000;

                    // if there was a filter active for this voice, reset it
                    //if(synth[osc]->filter_type != FILTER_NONE) reset_filter(osc);
                    // We no longer reset the phase here; instead, we reset phase when an oscillator falls silent.
                    // But if a trigger_phase is set, use that.
                    if (AMY_IS_SET(synth[osc]->trigger_phase) && !AMY_WAVE_IS_PCM(synth[osc]->wave)) {
                        // PCM handles trigger_phase its own way in pcm_note_on.
                        synth[osc]->phase = F2P(synth[osc]->trigger_phase);
                    }
                    // The other unison copies spread out from copy 0's phase.
                    if (unison_active(synth[osc])) unison_note_on(osc);
                    // restart the waveforms
                    // Guess at the initial frequency depending only on const & note.  Envelopes not "developed" yet.
                    float initial_logfreq = synth[osc]->logfreq_coefs[COEF_CONST] + synth[osc]->logfreq_coefs[COEF_NOTE] * note_logfreq;
                    // If we're coming out of note-off, set the freq history for portamento.
                    //if (AMY_IS_SET(synth[osc]->note_off_clock))
                    //    msynth[osc]->last_logfreq = initial_logfreq;
                    // Now we've tested that, we can reset note-off clocks.
                    AMY_UNSET(synth[osc]->note_off_clock);  // Most recent note event is not note-off.

                    float initial_freq = freq_of_logfreq(initial_logfreq);
                    osc_note_on(osc, initial_freq);
                    // trigger the mod sources, for however many we have
                    for (int m = 0; m < NUM_MOD_SOURCES; ++m) {
                        uint16_t mod_osc = synth[osc]->mod_source[m];
                        // A modulator named by this osc may have been freed.
                        if(AMY_IS_SET(mod_osc) && synth[mod_osc] != NULL) {
                            if (AMY_IS_SET(synth[mod_osc]->trigger_phase))
                                synth[mod_osc]->phase = F2P(synth[mod_osc]->trigger_phase);
                            synth[mod_osc]->note_on_clock = amy_global.total_samples;  // Need a note_on_clock to have envelope work correctly.
                            switch(synth[mod_osc]->wave) {
                            case SINE: sine_mod_trigger(mod_osc); break;
                            case SAW_DOWN: saw_up_mod_trigger(mod_osc); break;
                            case SAW_UP: saw_down_mod_trigger(mod_osc); break;
                            case TRIANGLE: triangle_mod_trigger(mod_osc); break;
                            case PULSE: pulse_mod_trigger(mod_osc); break;
                            case PCM:
                            case PCM_LEFT:
                            case PCM_RIGHT:
                                pcm_mod_trigger(mod_osc);
                                break;
                            case CUSTOM: custom_mod_trigger(mod_osc); break;
                            }
                        }
                    }
                    // Set the AUDIBLE flag *after* osc_note_on.  pcm_note_on wants to know if osc was already active, looks at status.
                    //fprintf(stderr, "osc: %d status -> AUDIBLE\n\r", osc);
                    synth[osc]->status = SYNTH_AUDIBLE;
                }
                osc = synth[osc]->chained_osc;
            }
        } else if(synth[d->osc]->velocity > 0 && d->data.f == 0) { // new note off
            uint16_t osc = d->osc;
            while(AMY_IS_SET(osc) && synth[osc] != NULL) {  // a freed link ends the chain
                if (!(synth[osc]->role == SYNTH_IS_MOD_SOURCE
                      || synth[osc]->role == SYNTH_IS_ALGO_SOURCE
                      || synth[osc]->wave == PARTIAL)) {
                    //synth[osc]->velocity = 0;
                    switch(synth[osc]->wave) {
                    case ALGO: algo_note_off(osc); break;
                    case CUSTOM: custom_note_off(osc); break;
                    case BYO_PARTIALS:
                    case INTERP_PARTIALS:
                        AMY_UNSET(synth[osc]->note_on_clock);
                        synth[osc]->note_off_clock = amy_global.total_samples;
                        if(synth[osc]->wave==INTERP_PARTIALS) interp_partials_note_off(osc);
                        else partials_note_off(osc);
                        break;
                    case PCM:
                    case PCM_LEFT:
                    case PCM_RIGHT:
                        pcm_note_off(osc);
                        if (synth[osc]->mode == PCM_LOOP_FOREVER) {
                            // Special case: with LOOP_FOREVER, we assume envelope is set.
                            AMY_UNSET(synth[osc]->note_on_clock);
                            if (AMY_IS_UNSET(synth[osc]->note_off_clock)) {
                                // Only set the note_off_clock (start of release) if we don't already have one.
                                synth[osc]->note_off_clock = amy_global.total_samples;
                            }
                        }
                        break;
                    default:
                        // ** no_amp_001
                        // osc note off, start release
                        // For now, note_off_clock signals note off BUT ONLY IF IT'S NOT ALGO, PARTIAL, PCM, or CUSTOM.
                        // I'm not crazy about this, but if we apply it in those cases, the default bp0 amp envelope immediately zeros-out
                        // those waves on note-off.
                        AMY_UNSET(synth[osc]->note_on_clock);
                        if (AMY_IS_UNSET(synth[osc]->note_off_clock)) {
                            // Only set the note_off_clock (start of release) if we don't already have one.
                            synth[osc]->note_off_clock = amy_global.total_samples;
                        }
                    }
                }
                osc = synth[osc]->chained_osc;
            }
        }
    }
    AMY_PROFILE_STOP(PLAY_DELTA)
}

float combine_controls(float *controls, float *coefs) {
    float result = 0;
    for (int i = 0; i < NUM_COMBO_COEFS; ++i)
        result += coefs[i] * controls[i];
    return result;
}

float amp_combine_controls(float *controls, float *coefs) {
    // Linear combination of amp coefs is then mapped so that 0 -> 0.001 and 1 -> 1 exponentially.
    float result = 0;
    for (int i = 0; i < NUM_COMBO_COEFS; ++i)  {
        float coef = coefs[i];
        // A zero coef contributes nothing (0 * val == 0), so skip map_60db_to_01f
        if (coef == 0)  continue;
        float val = controls[i];
        if (i == COEF_CONST)  {val = coef; coef = 1.0f;}   // coef[CONST] is always 1.0f, so swap them.  We're going to map the val.
        if (i != COEF_MOD0 && i != COEF_MOD1) {
            val = map_60dB_to_01f(MAX(0, val)) - 1.0f;    // const, vel, eg0, eg1 get log-compressed.
            // make 0 mean "no amp" and 1 mean "regular (full) amp".
        }
        result += coef * val;
    }
    result = 3.0f * (result);
    //if (log_amp < -2.0f) {
    //    // Double the slope below 0.01.
    //    log_amp = -2.0f + 2.0f * (log_amp + 2.0f);
    //}
    // Avoid powf with fxpt exp2
    result = S2F(exp2_lut(F2S(result * 3.321928094887362f)));
    if (result <= AMP_THRESH_PLUS)  result = 0;
    return result;
}

// apply an mod & bp, if any, to the osc
#ifdef __EMSCRIPTEN__
#include "emscripten/webaudio.h"
#endif
void hold_and_modify(uint16_t osc) {
    // Calculate the dynamic parameters for this frame and store them in the msynth[osc] structure.
    AMY_PROFILE_START(HOLD_AND_MODIFY)
    float ctrl_inputs[NUM_COMBO_COEFS];
    ctrl_inputs[COEF_CONST] = 1.0f;
    ctrl_inputs[COEF_NOTE] = (AMY_IS_SET(synth[osc]->midi_note)) ? logfreq_for_midi_note(synth[osc]->midi_note) : 0;
    ctrl_inputs[COEF_VEL] = synth[osc]->velocity;
    ctrl_inputs[COEF_EG0] = S2F(compute_breakpoint_scale(osc, 0, 0));
    ctrl_inputs[COEF_EG1] = S2F(compute_breakpoint_scale(osc, 1, 0));
    ctrl_inputs[COEF_MOD0] = S2F(compute_mod_scale(osc, 0));
    ctrl_inputs[COEF_MOD1] = S2F(compute_mod_scale(osc, 1));
    ctrl_inputs[COEF_BEND] = amy_global.pitch_bend;
    ctrl_inputs[COEF_EXT0] = cv_inputs[0];
    ctrl_inputs[COEF_EXT1] = cv_inputs[1];

    // copy all the modifier variables
    float logfreq = combine_controls(ctrl_inputs, synth[osc]->logfreq_coefs);
    if (synth[osc]->portamento_alpha == 0) {
        msynth[osc]->logfreq = logfreq;
    } else {
        msynth[osc]->logfreq = logfreq + synth[osc]->portamento_alpha * (msynth[osc]->last_logfreq - logfreq);
    }
    msynth[osc]->last_logfreq = msynth[osc]->logfreq;
    float filter_logfreq = combine_controls(ctrl_inputs, synth[osc]->filter_logfreq_coefs);
    if (filter_logfreq < MIN_FILTER_LOGFREQ)  filter_logfreq = MIN_FILTER_LOGFREQ;
    if (AMY_IS_SET(msynth[osc]->last_filter_logfreq)) {
        #define MAX_DELTA_FILTER_LOGFREQ_DOWN 3.0f
        float last_logfreq = msynth[osc]->last_filter_logfreq;
        if (filter_logfreq < (last_logfreq - (MAX_DELTA_FILTER_LOGFREQ_DOWN / synth[osc]->resonance))) {
            // Filter cutoff downward slew-rate limit.
            // See https://github.com/shorepine/amy/issues/126
            filter_logfreq = last_logfreq - (MAX_DELTA_FILTER_LOGFREQ_DOWN / synth[osc]->resonance);
        }
    }
    msynth[osc]->last_filter_logfreq = filter_logfreq;
    msynth[osc]->filter_logfreq = filter_logfreq;
    msynth[osc]->duty = combine_controls(ctrl_inputs, synth[osc]->duty_coefs);

    if (synth[osc]->dist != NULL && synth[osc]->dist->stages) {
        // Both clamps live here, so dist_block still receives a checked config
        // once per block and its per-sample loops stay range-check free.
        msynth[osc]->dist_drive = drive_of_logdrive(
            combine_controls(ctrl_inputs, synth[osc]->dist->logdrive_coefs));
        float dist_mix = combine_controls(ctrl_inputs, synth[osc]->dist->mix_coefs);
        if (dist_mix < 0) dist_mix = 0;
        if (dist_mix > 1.0f) dist_mix = 1.0f;
        msynth[osc]->dist_mix = dist_mix;
    }

    msynth[osc]->last_pan = msynth[osc]->pan;
    msynth[osc]->pan = combine_controls(ctrl_inputs, synth[osc]->pan_coefs);
    // Don't smear the pan on first frame of new note
    if (synth[osc]->note_on_clock == amy_global.total_samples) {
        //fprintf(stderr, "time %.3f osc %d note on\n", amy_global.time, osc);
        // First frame for this osc since note-on, don't smooth-over the pan.
        // (showed up when panning drum sounds).
        msynth[osc]->last_pan = msynth[osc]->pan;
    }

    // amp is a special case - coeffs apply in log domain.
    float new_amp = amp_combine_controls(ctrl_inputs, synth[osc]->amp_coefs);
    // Also, we advance one frame by writing both last_amp and amp (=next amp)
    // *Except* for partials, where we allow one frame of ramp-on.
    if (synth[osc]->wave == PARTIAL) {
        msynth[osc]->last_amp = msynth[osc]->amp;
        msynth[osc]->amp = new_amp;
    } else {
        // Prevent hard-off on transition to release by updating last_amp only for nonzero new_last_amp.
        //if (new_amp > msynth[osc]->last_amp) {   // was > 0
        if (msynth[osc]->last_amp == 0) {
            msynth[osc]->last_amp = new_amp;
        }
        // Advance the envelopes to the beginning of the next frame.
        ctrl_inputs[COEF_EG0] = S2F(compute_breakpoint_scale(osc, 0, AMY_BLOCK_SIZE));
        ctrl_inputs[COEF_EG1] = S2F(compute_breakpoint_scale(osc, 1, AMY_BLOCK_SIZE));
        msynth[osc]->amp = amp_combine_controls(ctrl_inputs, synth[osc]->amp_coefs);
    }
    msynth[osc]->feedback = synth[osc]->feedback;
    msynth[osc]->resonance = synth[osc]->resonance;

    AMY_PROFILE_STOP(HOLD_AND_MODIFY)

}

static inline float lgain_of_pan(float pan) {
    if(pan > 1.f)  pan = 1.f;
    if(pan < 0)  pan = 0;
    return dsps_sqrtf_f32_ansi(1.f - pan);
}

static inline float rgain_of_pan(float pan) {
    if(pan > 1.f)  pan = 1.f;
    if(pan < 0)  pan = 0;
    return dsps_sqrtf_f32_ansi(pan);
}


void mix_with_pan(SAMPLE *stereo_dest, SAMPLE *mono_src, float pan_start, float pan_end, float level) {
    AMY_PROFILE_START(MIX_WITH_PAN)
    /* copy a block_size of mono samples into an interleaved stereo buffer, applying pan
       and the synth's level (iV). In stereo the level folds into the pan gain endpoints,
       so it costs a few float multiplies per block — the existing per-sample gain ramp
       applies it for free. */
    if(AMY_NCHANS==1) {
        // actually dest is mono, pan is ignored.
        if (level != 1.0f) {
            SAMPLE scale = F2S(level);
            for(uint16_t i=0;i<AMY_BLOCK_SIZE;i++) { stereo_dest[i] += MUL8_SS(scale, mono_src[i]); }
        } else {
            for(uint16_t i=0;i<AMY_BLOCK_SIZE;i++) { stereo_dest[i] += mono_src[i]; }
        }
    } else {
        // stereo
        float lgain_start = lgain_of_pan(pan_start) * level;
        float rgain_start = rgain_of_pan(pan_start) * level;
        SAMPLE gain_l = F2S(lgain_start);
        SAMPLE gain_r = F2S(rgain_start);
        SAMPLE d_gain_l = SHIFTR(F2S(lgain_of_pan(pan_end) * level - lgain_start), BLOCK_SIZE_BITS);
        SAMPLE d_gain_r = SHIFTR(F2S(rgain_of_pan(pan_end) * level - rgain_start), BLOCK_SIZE_BITS);
        for(uint16_t i=0;i<AMY_BLOCK_SIZE;i++) {
            stereo_dest[i] += MUL8_SS(gain_l, mono_src[i]);
            stereo_dest[AMY_BLOCK_SIZE + i] += MUL8_SS(gain_r, mono_src[i]);
            gain_l += d_gain_l;
            gain_r += d_gain_r;
        }
    }
    AMY_PROFILE_STOP(MIX_WITH_PAN)
}

// Test if the specified osc is in its release phase (i.e., note-off has been received).
#define OSC_IN_RELEASE(osc)  (AMY_IS_SET(synth[osc]->note_off_clock))

SAMPLE render_osc_wave(uint16_t osc, uint8_t core, SAMPLE* buf) {
    AMY_PROFILE_START(RENDER_OSC_WAVE)
    // Returns abs max of what it wrote.
        //if (osc < amy_global.config.max_oscs) // exclude chorus LFOs.
        //fprintf(stderr, "+render_osc_wave: t=%ld core=%d buf=0x%lx (%f, %f, %f, %f...) osc=%d osc_t=%ld\n\r",
        //    amy_global.total_samples, core, buf, S2F(buf[0]), S2F(buf[1]), S2F(buf[2]), S2F(buf[3]),
        //    osc, synth[osc]->render_clock);
    SAMPLE max_val = 0;
    // Only render if osc has not already been rendered this time step e.g. by chained_osc.
    if (synth[osc]->render_clock != amy_global.total_samples) {
        synth[osc]->render_clock = amy_global.total_samples;
        if(AMY_IS_SET(synth[osc]->chained_osc)) {
            // Chained oscillators are rendered into the same buffer, starting with the last one in the chain; tail-recurse.
            uint16_t chained_osc = synth[osc]->chained_osc;
            if (synth[chained_osc] != NULL && synth[chained_osc]->status == SYNTH_AUDIBLE) {  // We have to recheck this since we're bypassing the skip in amy_render.
                SAMPLE new_max_val = render_osc_wave(chained_osc, core, buf);
                if (new_max_val > max_val)  max_val = new_max_val;
            }
        }
        if (synth[osc]->amp_coefs[COEF_CONST] != 0) {
                    // fill buf with next block_size of samples for specified osc.
            hold_and_modify(osc); // apply bp / mod
            // A PCM osc renders even at zero amplitude: its read position is time,
            // so it must keep moving (and reach the end of the sample) while silent.
            if(!(msynth[osc]->amp == 0 && msynth[osc]->last_amp == 0) || AMY_WAVE_IS_PCM(synth[osc]->wave)) {
                if(synth[osc]->wave == NOISE) max_val = render_noise(buf, osc);
                if(synth[osc]->wave == SAW_DOWN) max_val = render_saw_down(buf, osc);
                if(synth[osc]->wave == SAW_UP) max_val = render_saw_up(buf, osc);
                if(synth[osc]->wave == PULSE) max_val = render_pulse(buf, osc);
                if(synth[osc]->wave == TRIANGLE) max_val = render_triangle(buf, osc);
                if(synth[osc]->wave == SINE) max_val = render_sine(buf, osc);
                #ifdef AMY_WAVETABLE
                if(synth[osc]->wave == WAVETABLE) max_val = render_wavetable(buf, osc);
                #endif
                if(synth[osc]->wave == AUDIO_IN0) max_val = render_audio_in(buf, osc, 0);
                if(synth[osc]->wave == AUDIO_IN1) max_val = render_audio_in(buf, osc, 1);
                if(synth[osc]->wave == AUDIO_EXT0) max_val = render_external_audio_in(buf, osc, 0);
                if(synth[osc]->wave == AUDIO_EXT1) max_val = render_external_audio_in(buf, osc, 1);
                if(synth[osc]->wave == KS) {
                    if(amy_global.config.ks_oscs) {
                        max_val = render_ks(buf, osc);
                    }
                }
                if(pcm_samples)
                    if (AMY_WAVE_IS_PCM(synth[osc]->wave)) max_val = render_pcm(buf, osc);
                if(synth[osc]->wave == ALGO) max_val = render_algo(buf, osc, core);
                if(AMY_HAS_PARTIALS) {
                    if(synth[osc]->wave == BYO_PARTIALS || synth[osc]->wave == INTERP_PARTIALS)
                        max_val = render_partials(buf, osc);
                }
            }
        }
        if(AMY_HAS_CUSTOM) {
            if(synth[osc]->wave == CUSTOM) max_val = render_custom(buf, osc);
        }
        // A SILENT osc supplies no waveform, and applies its envelope to summed waveform of the chain below it.
        if(synth[osc]->wave == SILENT) max_val = render_envelope(buf, osc);
        // Distortion and Filter *always* apply to the entire chain below.
        // apply distortion to osc if set, pre-filter; returns its own max
        // (folding can amplify a quiet release tail).
        if (synth[osc]->dist != NULL && synth[osc]->dist->stages) {
            max_val = dist_process(buf, osc);
        }
        // apply filter to osc if set
        if (synth[osc]->filter_type != FILTER_NONE) {
            max_val = filter_process(buf, osc, max_val);
            // Maybe clear filter state here if we've finshed this osc.
            if (synth[osc]->status != SYNTH_AUDIBLE) {
                reset_filter(osc);  // (f)
            }
        }
        // note: Code transplanted here from hold_and_modify() to distinguish actual zero output
        // from zero-amplitude (but maybe inheriting values from chained_oscs).
        // Stop oscillators if amp is zero for several frames in a row.
        // Note: We can't wait for the note off because we need to turn off PARTIAL oscs when envelopes end, even if no note off.
        if (OSC_IN_RELEASE(osc) && max_val < F2S(AMP_THRESH) && synth[osc]->terminate_on_silence) {
            //printf("h&m: time %.3f osc %d OFF\n", amy_global.time, osc);
            // Oscillator has fallen silent, stop executing it.
            uint16_t osc_to_stop = osc;  // Type must match synthinfo.chained_osc
            while (AMY_IS_SET(osc_to_stop) && synth[osc_to_stop] != NULL) {  // a freed link ends the chain
                synth[osc_to_stop]->status = SYNTH_INAUDIBLE;  // It *could* come back...
                // 2026-03-22: It's necessary to reset these two fields in msynth to get OwBass to restart without click...
                msynth[osc_to_stop]->filter_logfreq = 0;  // (a)
                msynth[osc_to_stop]->resonance = 0.7f;  // (b)
                //reset_filter(osc_to_stop);                // (c)
                //AMY_UNSET(msynth[osc_to_stop]->last_filter_logfreq);  // (d)
                // .. but force it to start at zero phase next time.
                synth[osc_to_stop]->phase = 0;
                osc_to_stop = synth[osc_to_stop]->chained_osc;
            }
        }
        //fprintf(stderr, "render_osc_wave: t=%.3f osc=%d max_val %.6f\n", amy_global.time, osc, S2F(max_val));
    }
    AMY_PROFILE_STOP(RENDER_OSC_WAVE)
    //fprintf(stderr, "-render_osc_wave: t=%ld core=%d buf=0x%lx (%f, %f, %f, %f...) osc=%d osc_t=%ld\n",
    //    amy_global.total_samples, core, buf, S2F(buf[0]), S2F(buf[1]), S2F(buf[2]), S2F(buf[3]),
    //    osc, synth[osc]->render_clock);
    return max_val;
}

AMY_IRAM_ATTR void amy_render(uint16_t start, uint16_t end, uint8_t core) {
    AMY_PROFILE_START(AMY_RENDER)

    for(int bus = 0; bus <= amy_global.highest_bus; ++bus)
        bzero(fbl[core][bus], sizeof(SAMPLE) * AMY_BLOCK_SIZE * AMY_NCHANS); 
    SAMPLE max_max = 0;
    for(uint16_t osc=start; osc<end; osc++) {
        if(synth[osc] != NULL && synth[osc]->status == SYNTH_AUDIBLE) { // skip oscs that are silent or mod sources from playback
            uint16_t bus = synth[osc]->bus;
            bzero(per_osc_fb[core][bus], AMY_BLOCK_SIZE * sizeof(SAMPLE));
            SAMPLE max_val = render_osc_wave(osc, core, per_osc_fb[core][bus]);
            if (synth[osc]->status != SYNTH_AUDIBLE) {
                reset_modosc(msynth[osc]);  // (g)  This makes a difference, but not clicks
                reset_osc_state(synth[osc]);
            }
            uint8_t handled = 0;
            if(amy_global.config.amy_external_render_hook != NULL) {
                handled = amy_global.config.amy_external_render_hook(osc, per_osc_fb[core][bus], AMY_BLOCK_SIZE);
            } else {
                #ifdef __EMSCRIPTEN__
                // Web version of the render hook: a JS function (in the same
                // audio worklet as this module) may replace this osc's buffer,
                // e.g. with a runtime-compiled user oscillator. Returns 1 if
                // handled (osc skips the normal mix), like the native hook.
                // JS can't reach msynth, so pass the osc's current pitch (as a
                // phase increment in cycles/sample, tracking bend/portamento)
                // and envelope level (0..1); Module is this AudioWorklet
                // scope's instance. The pitch math only runs if the hook is
                // installed (the typeof probe is cheap, every osc pays it).
                if (EM_ASM_INT({ return typeof amy_render_js_hook === 'function' ? 1 : 0; })) {
                    handled = EM_ASM_INT({
                        // (see the bus postprocess hook about wasmMemory)
                        if (!Module.wasmMemory) Module.wasmMemory = wasmMemory;
                        return amy_render_js_hook($0, $1, $2, $3, $4, Module);
                    }, osc, per_osc_fb[core][bus], AMY_BLOCK_SIZE,
                       (double)(freq_of_logfreq(msynth[osc]->logfreq) / (float)AMY_SAMPLE_RATE),
                       (double)msynth[osc]->amp);
                }
                #endif
            }
            // only mix the audio in if the external hook did not handle it
            if(!handled) {
                // Per-instrument level (iV): scale this osc's rendered audio
                // by its synth's level (1.0 for oscs outside any instrument's
                // voices). Applied to the audio output only — mod/control
                // oscs already multiply into their carriers, so scaling every
                // osc's amp would square the level for layered patches. The
                // level folds into mix_with_pan's per-block gain endpoints,
                // so it adds no per-sample work in stereo.
                float instrument_level = 1.0f;
                if (osc_to_voice != NULL && AMY_IS_SET(osc_to_voice[osc]))
                    instrument_level = instrument_level_for_voice(osc_to_voice[osc]);
                mix_with_pan(fbl[core][bus], per_osc_fb[core][bus], msynth[osc]->last_pan, msynth[osc]->pan, instrument_level);
            }
            if (max_val > max_max) max_max = max_val;
        } // end if audible
    }
    core_max[core] = max_max;

    if(AMY_HAS_CHORUS && core == 0) {
        for(int bus = 0; bus <= amy_global.highest_bus; ++bus) {
            if (!ensure_osc_allocd(CHORUS_MOD_SOURCE + bus, NULL)) continue;
            hold_and_modify(CHORUS_MOD_SOURCE + bus);
            if(amy_global.bus[bus]->chorus.level!=0 && amy_global.bus[bus]->chorus.delay_mod != NULL)  {
                bzero(amy_global.bus[bus]->chorus.delay_mod, AMY_BLOCK_SIZE * sizeof(SAMPLE));
                render_osc_wave(CHORUS_MOD_SOURCE + bus, 0 /* core */, amy_global.bus[bus]->chorus.delay_mod);
            }
        }
    }

#ifdef AMY_DEBUG  // debug_flag is set by show_debug
    if (amy_global.debug_flag) {
        amy_global.debug_flag = 0;  // Only do this once each time debug_flag is set.
        SAMPLE smax = scan_max(fbl[core][0 /* bus */], AMY_BLOCK_SIZE);
        fprintf(stderr, "time %" PRIu32 " core %d bus 0 max_max=%.3f post-eq max=%.3f\n", amy_global.total_samples, core, (double)S2F(max_max), (double)S2F(smax));
    }
#endif

    AMY_PROFILE_STOP(AMY_RENDER)

}


// Play any deltas that are due, without advancing the sequencer. Split out
// of amy_execute_deltas() so the event-ingest path can settle deltas before
// a patch load: events may arrive on any thread, and the sequencer tick
// service is rendering-context-only (unguarded RMW on next_amy_tick_us, and
// the external hook expects audio-thread context). The caller holds the render
// lock.
static void flush_due_deltas() {
    // check to see which sounds to play
    uint32_t sysclock = amy_sysclock();
    amy_collect_deltas();

    // find any deltas that need to be played from the (in-order) queue
    struct delta *d;
    while((d = amy_global.delta_queue) != NULL && AMY_TIME_GEQ(sysclock, d->time)) {
        // Off the queue before it plays: a hook it calls can send more.
        amy_global.delta_queue = d->next;
        if (d == amy_global.delta_last_added) amy_global.delta_last_added = NULL;
        amy_global.delta_qsize--;
        play_delta(d);
        delta_release(d);
    }
}

// Play the deltas that are due, from any thread, without advancing the
// sequencer: what ingest calls before an operation that a queued reset must
// not land after (a sample load, which the reset would unload), or that reads
// the oscs (a patch load copying a voice). Under the render lock, because the
// flush can free oscs a render in progress is reading.
void amy_settle_deltas() {
    amy_grab_render_lock();
    flush_due_deltas();
    amy_release_render_lock();
}

// this takes scheduled deltas and plays them at the right time
void amy_execute_deltas() {
    AMY_PROFILE_START(AMY_EXECUTE_DELTAS)
    // Advance the sequencer on AMY (sample) time and play any due sequence
    // events, so sequencing works in any rendering context, real-time or not.
    // A host's own sequencer runs here, ahead of everything this block plays.
    if (amy_global.config.amy_external_block_start_hook != NULL)
        amy_global.config.amy_external_block_start_hook(
            (uint64_t)amy_global.total_blocks * AMY_BLOCK_SIZE);
    sequencer_check_and_fill();
    // Make sure any CV-triggered events are added to delta queue
    update_external_cv_in();
    // Render loops already hold the render lock across the whole block (it's
    // recursive for them); amy_settle_deltas() takes it anyway, for render
    // loops that call this before taking it for the render itself.
    amy_settle_deltas();
    if (amy_global.reset_hook_flags != 0) {
        uint32_t flags = amy_global.reset_hook_flags;
        amy_global.reset_hook_flags = 0;
        if (amy_global.config.amy_external_reset_hook != NULL)
            amy_global.config.amy_external_reset_hook(flags);
    }
    AMY_PROFILE_STOP(AMY_EXECUTE_DELTAS)

}



// called by the audio render loop to alert JS (and then python) that a block has been rendered
void amy_block_processed(void) {

#ifdef __EMSCRIPTEN__
    EM_ASM({
        if(typeof amy_block_processed_js_hook === 'function') {
            amy_block_processed_js_hook();
        }
    });
#else
    if(amy_global.config.amy_external_block_done_hook != NULL) {
        amy_global.config.amy_external_block_done_hook();
    }
#endif
}

int16_t * amy_fill_buffer() {
    AMY_PROFILE_START(AMY_FILL_BUFFER)
    // A requested timebase reset lands here, between blocks on the render
    // thread, so it cannot race this thread's own sequencer pacing
    // (sequencer_check_and_fill's read-modify-write of next_amy_tick_us) or
    // the block counting below.  The lock orders it against a concurrent
    // amy_reset_sysclock().
    if (amy_global.reset_timebase_pending) {
        amy_grab_render_lock();  // for the queued deltas
        amy_collect_deltas();
        amy_grab_lock();
        // Rebase queued deltas onto the new timeline so their relative timing
        // survives the reset: a delta due 200 ms from now is still due 200 ms
        // from now, and one already due plays on this block.  (RESET_EVENTS is
        // the way to drop them instead.)  Doing this here rather than when the
        // reset was requested also covers deltas queued in between, which were
        // scheduled against the clock as it still read then.
        uint32_t old_sysclock = (uint32_t)amy_sysclock64();
        struct delta *d = amy_global.delta_queue;
        while (d != NULL) {
            if (AMY_TIME_GEQ(old_sysclock, d->time)) d->time = 0;
            else d->time = d->time - old_sysclock;  // unsigned wrap keeps "in the future by k ms"
            d = d->next;
        }
        amy_global.total_blocks = 0;
        amy_global.total_samples = 0;
        amy_global.time = 0;
        amy_global.sequencer_tick_count = 0;
        sequencer_recompute();
        amy_global.reset_timebase_pending = 0;
        amy_release_lock();
        amy_release_render_lock();
    }
    #ifdef __EMSCRIPTEN__
    // post a message to the main thread of the audioworklet (amy main, in this case) that a block has been finished
    //emscripten_audio_worklet_post_function_v(0, amy_block_processed);
    #else
    amy_block_processed();
    #endif

    // Double-buffer the output block.
    if (output_block == output_block_0)  output_block = output_block_1;
    else output_block = output_block_0;

    // mix results from both cores.
    //SAMPLE max_val = core_max[0];
    #ifdef AMY_DUALCORE
    for (int bus = 0; bus <= amy_global.highest_bus; ++bus)
        for (int16_t i=0; i < AMY_BLOCK_SIZE * AMY_NCHANS; ++i)  fbl[0][bus][i] += fbl[1][bus][i];
    //    if (core_max[1] > max_val)  max_val = core_max[1];
    #endif
    // Apply global processing only if there is some signal.
    //if (max_val > 0) {      // NO - see #629
        // apply the eq filters if there is some signal and EQ is non-default.
    for (int bus=0; bus <= amy_global.highest_bus; ++bus) {
        // Per-bus distortion, first so echo/reverb take clean tails.
        if (amy_global.bus[bus]->dist.stages) {
            dist_process_bus(bus, fbl[0][bus]);
        }
        // Per-bus EQ
        if (amy_global.bus[bus]->eq.eq[0] != F2S(1.0f) || amy_global.bus[bus]->eq.eq[1] != F2S(1.0f) || amy_global.bus[bus]->eq.eq[2] != F2S(1.0f)) {
            parametric_eq_process(bus, fbl[0][bus]);
        }
        // fx_lowcut: keep the bus as it stands before chorus, echo and reverb.
        bool fx_lowcut = amy_global.bus[bus]->fx_lowcut.hz > 0 || amy_global.bus[bus]->fx_lowcut.fade;
        if (fx_lowcut)
            memcpy(fx_dry_block, fbl[0][bus], AMY_BLOCK_SIZE * AMY_NCHANS * sizeof(SAMPLE));
        if(AMY_HAS_CHORUS) {
            // apply per-bus chorus.
            if(amy_global.bus[bus]->chorus.level > 0 && amy_global.bus[bus]->chorus.chorus_delay_lines[0] != NULL) {
                // apply time-varying delays to both chans.
                // delay_mod_val, the modulated delay amount, is set up before calling render_*.
                SAMPLE scale = F2S(1.0f);
                for (int16_t c=0; c < AMY_NCHANS; ++c) {
                    apply_variable_delay(fbl[0][bus] + c * AMY_BLOCK_SIZE, amy_global.bus[bus]->chorus.chorus_delay_lines[c],
                                         amy_global.bus[bus]->chorus.delay_mod, scale, amy_global.bus[bus]->chorus.level, 0);
                    // flip delay direction for alternating channels.
                    scale = -scale;
                }
            }
        }
        //}
        if (AMY_HAS_ECHO) {
            // Apply per-bus echo.
            if (amy_global.bus[bus]->echo.level > 0 && amy_global.bus[bus]->echo.echo_delay_lines[0] != NULL ) {
                for (int16_t c=0; c < AMY_NCHANS; ++c) {
                    apply_fixed_delay(fbl[0][bus] + c * AMY_BLOCK_SIZE, amy_global.bus[bus]->echo.echo_delay_lines[c], amy_global.bus[bus]->echo.delay_samples, amy_global.bus[bus]->echo.level, amy_global.bus[bus]->echo.feedback, amy_global.bus[bus]->echo.filter_coef);
                }
            }
        }
        if(AMY_HAS_REVERB) {
            // apply per-bus reverb.
            if(amy_global.bus[bus]->reverb.level > 0 && amy_global.bus[bus]->reverb.rev != NULL && amy_global.bus[bus]->reverb.rev->delay_1 != NULL) {
                if(AMY_NCHANS == 1) {
                    stereo_reverb(amy_global.bus[bus]->reverb.rev, fbl[0][bus], NULL, fbl[0][bus], NULL, AMY_BLOCK_SIZE, amy_global.bus[bus]->reverb.level);
                } else {
                    stereo_reverb(amy_global.bus[bus]->reverb.rev, fbl[0][bus], fbl[0][bus] + AMY_BLOCK_SIZE, fbl[0][bus], fbl[0][bus] + AMY_BLOCK_SIZE, AMY_BLOCK_SIZE, amy_global.bus[bus]->reverb.level);
                }
            }
        }
        if (fx_lowcut) {
            // ... and high-pass what they added to it.
            bus_fx_lowcut(fbl[0][bus], fx_dry_block, &amy_global.bus[bus]->fx_lowcut);
        }
        if(amy_global.config.amy_external_bus_postprocess_hook != NULL) {
            amy_global.config.amy_external_bus_postprocess_hook(bus, fbl[0][bus], AMY_BLOCK_SIZE);
        }
        #ifdef __EMSCRIPTEN__
        // Web version of the bus postprocess hook (see the hooks table in
        // docs/api.md): a JS function may process the bus buffer in place
        // (buf is nchans sequential channel blocks of len samples). Runs on
        // the AudioWorklet thread; Module is this scope's instance (its
        // wasmMemory/exports let hook JS reach this module's memory).
        EM_ASM({
            if (typeof amy_bus_postprocess_js_hook === 'function') {
                // In worker/worklet scopes the glue never attaches the
                // wasmMemory runtime export to Module; hook JS needs it.
                if (!Module.wasmMemory) Module.wasmMemory = wasmMemory;
                amy_bus_postprocess_js_hook($0, $1, $2, $3, Module);
            }
        }, bus, fbl[0][bus], AMY_BLOCK_SIZE, AMY_NCHANS);
        #endif
    }  // end of per-bus FX
    // Each bus's gain moves from where the last block left it to its volume across this block:
    // one step at the block edge is a click under a sounding note.
    // A bus's volume_scale is its running gain: it starts the block at target - AMY_BLOCK_SIZE * step
    // (where the last block left it, up to the step's rounding) and takes one step per sample, so
    // it ends the block exactly on target.
    bus_state_t *buses = amy_global.bus[0];  // One allocation for every bus_state (see global_init).
    bool ramping = false;  // Any bus's gain moving this block?  Usually not: then skip the steps.
    for (int bus = 0; bus <= amy_global.highest_bus; ++bus) {
        bus_state_t *b = &buses[bus];
        SAMPLE target = BUS_VOLUME_SCALE(amy_global.volume[bus]);
        // A bus that has not rendered since start or reset takes its volume as it stands.
        b->volume_step = AMY_IS_UNSET(b->volume_scale) ? 0 : (target - b->volume_scale) / AMY_BLOCK_SIZE;
        b->volume_scale = target - AMY_BLOCK_SIZE * b->volume_step;
        if (b->volume_step != 0) ramping = true;
    }
    for(int16_t i=0; i < AMY_BLOCK_SIZE; ++i) {
        if (ramping)
            for (int bus = 0; bus <= amy_global.highest_bus; ++bus)
                buses[bus].volume_scale += buses[bus].volume_step;
        for (int16_t c=0; c < AMY_NCHANS; ++c) {

            SAMPLE fsample = 0;
            for (int bus = 0; bus <= amy_global.highest_bus; ++bus) {
                // Convert the mixed sample into the int16 range, applying overall gain.
                fsample += MUL8_SS(buses[bus].volume_scale, fbl[0][bus][i + c * AMY_BLOCK_SIZE]);
            }

            // One-pole high-pass filter to remove large low-frequency excursions from
            // some FM patches. b = [1 -1]; a = [1 -0.995]
            //SAMPLE new_state = fsample + SMULR6(F2S(0.995f), amy_global.hpf_state);  // High-output-range, rounded MUL is critical here.
#ifdef AMY_HPF_OUTPUT
            SAMPLE new_state = fsample + amy_global.hpf_state
                - SHIFTR(amy_global.hpf_state + SHIFTR(F2S(1.0), 16), 8);  // i.e. 0.9961*hpf_state
            fsample = new_state - amy_global.hpf_state;
            amy_global.hpf_state = new_state;
#endif

            // soft clipping.
            int positive = 1;
            if (fsample < 0) {
                positive = 0;
                // avoid fabs()
                fsample = -fsample;
            }

#ifndef AMY_USE_FIXEDPOINT
            // With float SAMPLEs S2L is an (int) cast: keep it in range (and NaN
            // out) -- anything this big hard-clips anyway.
            if (!(fsample < 2.0f)) fsample = 2.0f;
#endif
            int32_t uintval = S2L(fsample);
            if (uintval >= FIRST_NONLIN) {
                if (uintval >= FIRST_HARDCLIP) {
                    uintval = SAMPLE_MAX;
                } else {
                    uintval = clipping_lookup_table[uintval - FIRST_NONLIN];
                }
            }
            int16_t sample;

            // TODO -- the esp stuff here could sit outside of AMY
            // Teensy 4.x: drop a bit to stop hard wrapping through AudioOutputPT8211 (#425); the cause there is not known.
#if defined(__IMXRT1062__)
            uintval >>= 1;
#endif
            if (positive) {
              sample = uintval;
            } else {
              sample = -uintval;
            }
#ifdef ESP_PLATFORM
            // PCM510x DACs (AMYboard, Tulip) go into analog mute after ~1024 all-zero
            // samples, which makes the noise floor audibly gate on and off.  Never emit
            // exact zero: 1 LSB is inaudible and keeps the DAC awake.
            if (sample == 0) sample = 1;
#endif
            if(AMY_NCHANS == 1) {
#ifdef ESP_PLATFORM
                    // esp32's i2s driver has this bug
                    output_block[i ^ 0x01] = sample;
#else
                    output_block[i] = sample;
#endif
            } else {
                output_block[(AMY_NCHANS * i) + c] = sample;
            }
        }
    }

    // Handle sampling after block is rendered
    if(amy_global.sampling_source != 0) {
        uint32_t byte_offset = amy_global.sampling_stored_bytes;
        uint32_t bytes_to_copy = AMY_BLOCK_SIZE * AMY_NCHANS * sizeof(int16_t);
        // Crop the bytes to copy if this block would exceed the requested length.
        if(byte_offset + bytes_to_copy >= amy_global.sampling_length_bytes) {
            bytes_to_copy = amy_global.sampling_length_bytes - byte_offset;
        }
        if(amy_global.sampling_source==SAMPLE_FROM_OUTPUT) {
            memcpy(amy_global.sampling_storage + byte_offset, output_block, bytes_to_copy);
        } else if(amy_global.sampling_source==SAMPLE_FROM_AUDIO_IN) {
            memcpy(amy_global.sampling_storage + byte_offset, amy_in_block, bytes_to_copy);
        }
        amy_global.sampling_stored_bytes += AMY_BLOCK_SIZE * AMY_NCHANS * sizeof(int16_t);
        if(amy_global.sampling_stored_bytes >= amy_global.sampling_length_bytes) {
            amy_global.sampling_source = 0;
        }
    }
    amy_global.total_blocks++;
    amy_global.total_samples = amy_global.total_blocks * AMY_BLOCK_SIZE;
    amy_global.time = amy_global.total_samples * (1.0f / AMY_SAMPLE_RATE);

    AMY_PROFILE_STOP(AMY_FILL_BUFFER)

    amy_out_block = output_block;
    return output_block;
}

// Request a timebase reset: the millisecond clock and the sequencer tick
// count restart from zero, and queued events keep their relative timing.
// The render thread applies it at the next block boundary (amy_fill_buffer()),
// within a few ms.  Zeroing the counters here -- this runs on whichever
// thread called amy_add_message() -- raced the render thread:
// sequencer_check_and_fill() had already computed now_us against the old
// clock, this call re-anchored next_amy_tick_us near zero underneath it, and
// its catch-up loop then replayed thousands of ticks in one block, smearing
// every periodic sequence into a continuous roll for seconds.
void amy_reset_sysclock() {
    amy_grab_lock();
    amy_global.reset_timebase_pending = 1;
    amy_release_lock();
}


/// Delta pool management

struct delta *free_deltas_pool = NULL;

#define MAX_DELTA_BLOCKS 16
struct delta *delta_blocks[MAX_DELTA_BLOCKS];
int next_delta_block = 0;

#define DELTA_BLOCK_SIZE 2048

struct delta *deltas_pool_alloc(int max_delta_pool_size, struct delta *tail) {
    struct delta *new_pool = (struct delta *)malloc_caps(max_delta_pool_size * sizeof(struct delta),
                                                         amy_global.config.ram_caps_synth);
    if (new_pool == NULL) return NULL;
    struct delta *d = new_pool;
    // Link all the deltas together
    for (int i = 1; i < max_delta_pool_size; ++i) {
        d->next = d + 1;
        d->osc = 0;
        d->data.i = 0;
        d->param = NO_PARAM;
        d->time = UINT32_MAX - 1;
        d = d->next;
    }
    d->next = tail;  // join up the end of the chain with passed-in chain (or NULL).
    return new_pool;
}

void deltas_add_pool_block(void) {
    //fprintf(stderr, "deltas_add_pool_block %d\n", next_delta_block);
    if (next_delta_block >= MAX_DELTA_BLOCKS) {
        fprintf(stderr, "**PANIC: Ran out of deltas (%d blocks of %d deltas)\n", MAX_DELTA_BLOCKS, DELTA_BLOCK_SIZE);
        abort();
    }
    struct delta *block = deltas_pool_alloc(DELTA_BLOCK_SIZE, free_deltas_pool);
    if (block == NULL) {
        amy_oom("deltas_add_pool_block: out of memory - events will be dropped\n");
        return;
    }
    free_deltas_pool = delta_blocks[next_delta_block++] = block;
}

void deltas_pool_init() {
    deltas_pool_free();
    deltas_add_pool_block();
#ifdef AMY_THREADS
    delta_ring_head = delta_ring_tail = 0;
    delta_ring = (struct ring_delta *)malloc_caps(DELTA_RING_SIZE * sizeof(struct ring_delta),
                                                  amy_global.config.ram_caps_synth);
    if (delta_ring == NULL) amy_oom("deltas_pool_init: no memory for the delta ring\n");
#endif
}

void deltas_pool_free() {
    for (int i = 0; i < next_delta_block; ++i) {
        free(delta_blocks[i]);
    }
    next_delta_block = 0;
    free_deltas_pool = NULL;
    free(delta_ring);
    delta_ring = NULL;
}

struct delta *delta_get(struct delta *from) {
    // fetch the next free delta, copy in values if a reference is provided.
    struct delta *d = free_deltas_pool;
    if (d == NULL)  {
        deltas_add_pool_block();
        d = free_deltas_pool;
        // Pool couldn't grow; callers handle NULL.
        if (d == NULL) return NULL;
    }
    free_deltas_pool = d->next;
    if (from != NULL) {
        d->data.i = from->data.i;
        d->param = from->param;
        d->time = from->time;
        d->osc = from->osc;
        // don't copy from->next
    }
    d->next = NULL;
    return d;
}

struct delta *delta_release(struct delta *d) {
    // return a delta to the pool.  Returns the next value, for ease closing up
    struct delta *next_delta = d->next;
    d->next = free_deltas_pool;
    d->osc = 0;
    d->data.i = 0;
    d->param = NO_PARAM;
    d->time = UINT32_MAX - 1;

    free_deltas_pool = d;

    return next_delta;
}

void delta_release_list(struct delta *d) {
    // return a delta and all its sequestrae to the pool.
    while(d)  d = delta_release(d);
}

int32_t delta_list_len(struct delta *d) {
    int32_t len = 0;
    while(d) {
        ++len;
        d = d->next;
    }
    return len;
}

int32_t delta_num_free() {
    return delta_list_len(free_deltas_pool);
}
