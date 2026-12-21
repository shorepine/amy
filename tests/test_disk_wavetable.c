// WAVETABLE on a disk_sample (zF) preset. The oscillator indexes its table
// freely, but a streamed preset's RAM is only render_pcm's refill buffer, so it
// used to play whatever that held. A file shaped like a wavetable must load
// into RAM and render exactly as the same samples through load_sample do; any
// other file still streams, and WAVETABLE on it is silent.
//
// Build/run with `make ctest`.

#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "amy.h"

// examples.c (linked in via $(OBJECTS)) wants a platform delay_ms.
void delay_ms(uint32_t ms) { (void)ms; }

static int failures = 0;

#define CHECK(cond, fmt, ...) do {                                        \
    if (cond) { printf("  ok   " fmt "\n", ##__VA_ARGS__); }              \
    else { printf("  FAIL " fmt "\n", ##__VA_ARGS__); failures++; }       \
} while (0)

#define MAX_FRAMES (65 * 256)
#define BLOCKS 64

// One WAV file in memory, behind the file hooks.
static uint8_t file_bytes[44 + MAX_FRAMES * 4];
static uint32_t file_len, file_pos;
static int open_files;

static uint32_t t_fopen(char *name, const char *mode) { (void)name; (void)mode; file_pos = 0; ++open_files; return 1; }
static void t_fclose(uint32_t h) { (void)h; --open_files; }
static void t_fseek(uint32_t h, uint32_t pos) { (void)h; file_pos = pos; }
static uint32_t t_fread(uint32_t h, uint8_t *dest, uint32_t len) {
    (void)h;
    if (len > file_len - file_pos) len = file_len - file_pos;
    memcpy(dest, file_bytes + file_pos, len);
    file_pos += len;
    return len;
}

static void put(uint32_t at, uint32_t v, int n) { for (int i = 0; i < n; ++i) file_bytes[at + i] = (uint8_t)(v >> (8 * i)); }

static int16_t sample_at(uint32_t i) {  // a different harmonic mix in each cycle
    float p = 2.0f * (float)M_PI * (float)(i % 256) / 256.0f;
    return (int16_t)(16000.0f * sinf(p) + 1000.0f * (float)((i / 256) % 8) * sinf(3.0f * p));
}

static void make_wav(uint32_t frames, int channels) {
    uint32_t bytes = frames * channels * 2;
    memcpy(file_bytes, "RIFF", 4); put(4, 36 + bytes, 4); memcpy(file_bytes + 8, "WAVEfmt ", 8);
    put(16, 16, 4); put(20, 1, 2); put(22, channels, 2); put(24, AMY_SAMPLE_RATE, 4);
    put(28, AMY_SAMPLE_RATE * channels * 2, 4); put(32, channels * 2, 2); put(34, 16, 2);
    memcpy(file_bytes + 36, "data", 4); put(40, bytes, 4);
    for (uint32_t i = 0; i < frames; ++i)
        for (int c = 0; c < channels; ++c) put(44 + (i * channels + c) * 2, (uint16_t)sample_at(i), 2);
    file_len = 44 + bytes;
}

static void start(void) {
    amy_config_t c = amy_default_config();
    c.audio = AMY_AUDIO_IS_NONE;
    c.features.default_synths = 0;
    c.features.startup_bleep = 0;
    amy_start(c);
    // After amy_start, which installs the POSIX hooks on a host build.
    amy_global.config.amy_external_fopen_hook = t_fopen;
    amy_global.config.amy_external_fclose_hook = t_fclose;
    amy_global.config.amy_external_fseek_hook = t_fseek;
    amy_global.config.amy_external_fread_hook = t_fread;
}

static int16_t out_disk[BLOCKS * AMY_BLOCK_SIZE * AMY_NCHANS], out_mem[BLOCKS * AMY_BLOCK_SIZE * AMY_NCHANS];

static int play(int16_t *out) {  // returns the peak
    int peak = 0;
    amy_add_message("v0w19p1024d0.3l1n36Z");
    for (int b = 0; b < BLOCKS; ++b) {
        int16_t *buf = amy_simple_fill_buffer();
        memcpy(out + b * AMY_BLOCK_SIZE * AMY_NCHANS, buf, AMY_BLOCK_SIZE * AMY_NCHANS * sizeof(int16_t));
    }
    for (int i = 0; i < BLOCKS * AMY_BLOCK_SIZE * AMY_NCHANS; ++i) {
        int a = out[i] < 0 ? -out[i] : out[i];
        if (a > peak) peak = a;
    }
    return peak;
}

static void test_matches_memory(uint32_t frames) {
    printf("%u-frame mono file plays as the same table in memory does\n", (unsigned)frames);
    make_wav(frames, 1);
    start();
    amy_add_message("zF1024,table.wav,60Z");
    CHECK(open_files == 0, "the file is closed once loaded");
    uint32_t got = 0;
    CHECK(pcm_get_memory_preset(1024, &got, NULL, NULL, NULL) != NULL && got == frames, "the preset is in memory, whole");
    int peak = play(out_disk);
    amy_stop();

    start();
    int16_t *ram = pcm_load(1024, frames, AMY_SAMPLE_RATE, 1, 60, 0, 0);
    for (uint32_t i = 0; i < frames; ++i) ram[i] = sample_at(i);
    play(out_mem);
    amy_stop();
    CHECK(peak > 500, "it sounds (peak %d)", peak);
    CHECK(memcmp(out_disk, out_mem, sizeof(out_mem)) == 0, "and is bit-identical to load_sample");
}

static void test_streams(uint32_t frames, int channels, const char *why) {
    printf("%s still streams, and WAVETABLE on it is silent\n", why);
    make_wav(frames, channels);
    start();
    amy_add_message("zF1024,other.wav,60Z");
    CHECK(open_files == 1, "the file stays open to stream from");
    CHECK(pcm_get_memory_preset(1024, NULL, NULL, NULL, NULL) == NULL, "the preset is not in memory");
    int peak = play(out_disk);
    CHECK(peak == 0, "silent (peak %d)", peak);
    amy_stop();
    CHECK(open_files == 0, "the file is closed on unload");
}

static void test_truncated(void) {
    printf("a file shorter than its header says is refused\n");
    make_wav(2048, 1);
    file_len -= 100;
    start();
    amy_add_message("zF1024,short.wav,60Z");
    CHECK(open_files == 0, "the file is closed");
    CHECK(pcm_get_memory_preset(1024, NULL, NULL, NULL, NULL) == NULL, "no half-loaded preset is left");
    amy_stop();
}

static void test_streamed_pcm_reload(void) {
    printf("streamed mono and stereo PCM files play and reload\n");
    start();
    for (int ch = 1; ch <= 2; ++ch) {
        make_wav(8 * 256 + 1, ch);
        amy_add_message("zF1024,stream.wav,60Z");
        CHECK(open_files == 1, "%dch stream stays open", ch);
        amy_add_message("v0w7p1024l1n60Z");
        int peak = 0;
        for (int b = 0; b < 8; ++b) {
            int16_t *buf = amy_simple_fill_buffer();
            for (int i = 0; i < AMY_BLOCK_SIZE * AMY_NCHANS; ++i) {
                int a = buf[i] < 0 ? -buf[i] : buf[i];
                if (a > peak) peak = a;
            }
        }
        CHECK(peak > 500, "%dch stream plays audio (peak %d)", ch, peak);
    }
    pcm_unload_preset(1024);
    CHECK(open_files == 0, "unloaded stream closes its file");
    amy_stop();
}

int main(void) {
    test_matches_memory(2 * 256);
    test_matches_memory(8 * 256);
    test_matches_memory(64 * 256);
    test_streams(8 * 256 + 1, 1, "a file that isn't whole cycles");
    test_streams(65 * 256, 1, "a file over 64 cycles");
    test_streams(8 * 256, 2, "a stereo file");
    test_truncated();
    test_streamed_pcm_reload();
    if (failures) { printf("%d FAILED\n", failures); return 1; }
    printf("all ok\n");
    return 0;
}
