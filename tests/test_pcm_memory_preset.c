// Tests pcm_get_memory_preset(), the read-back an embedder uses to save a
// load_sample / start_sample preset to disk.
//
// It must hand back the preset's real shape -- frame count, channel count,
// sample rate, tuning -- since a mono load_sample preset and a stereo
// start_sample recording are both just int16 RAM, and a caller that guesses
// the channel count reads past the end of a mono buffer.  And it must NOT
// fall back to a ROM preset the way pcm_get_sample_ram_for_preset() does: an
// unknown preset number is "nothing to save", not "ROM preset 0".
//
// Build/run with `make ctest`.

#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "amy.h"

static int failures = 0;

#define CHECK(cond, fmt, ...) do {                                        \
    if (cond) { printf("  ok   " fmt "\n", ##__VA_ARGS__); }              \
    else { printf("  FAIL " fmt "\n", ##__VA_ARGS__); failures++; }       \
} while (0)

static void test_mono_load(void) {
    printf("mono pcm_load preset reads back its shape and data\n");
    int16_t *ram = pcm_load(301, 1000, 22050, 1, 60.04f, 0, 1000);
    for (int i = 0; i < 1000; ++i) ram[i] = (int16_t)(i * 7);
    uint32_t frames = 0, sr = 0; uint8_t ch = 0; float note = 0;
    const int16_t *got = pcm_get_memory_preset(301, &frames, &ch, &sr, &note);
    CHECK(got == ram, "returns the preset's sample RAM");
    CHECK(frames == 1000, "frames = 1000 (got %u)", (unsigned)frames);
    CHECK(ch == 1, "channels = 1 (got %u)", ch);
    CHECK(sr == 22050, "samplerate = 22050 (got %u)", (unsigned)sr);
    CHECK(note > 60.03f && note < 60.05f, "midinote = 60.04 (got %f)", note);
    CHECK(got && got[999] == (int16_t)(999 * 7), "data intact");
}

static void test_stereo_record(void) {
    printf("start_sample preset is stereo at AMY's rate\n");
    char start[] = "zS302,1,4800,60,0,0Z";
    amy_add_message(start);
    for (int i = 0; i < 8; ++i) amy_simple_fill_buffer();
    uint32_t frames = 0, sr = 0; uint8_t ch = 0;
    const int16_t *got = pcm_get_memory_preset(302, &frames, &ch, &sr, NULL);
    CHECK(got != NULL, "recording preset found");
    CHECK(frames == 4800, "frames = max_frames 4800 (got %u)", (unsigned)frames);
    CHECK(ch == 2, "channels = 2 (got %u)", ch);
    CHECK(sr == AMY_SAMPLE_RATE, "samplerate = AMY_SAMPLE_RATE (got %u)", (unsigned)sr);
    char stop[] = "zO1Z";
    amy_add_message(stop);
    amy_simple_fill_buffer();
}

static void test_no_rom_fallback(void) {
    printf("non-memory presets return NULL\n");
    uint32_t frames = 12345;
    CHECK(pcm_get_memory_preset(0, &frames, NULL, NULL, NULL) == NULL, "ROM preset 0 -> NULL");
    CHECK(frames == 12345, "out-params untouched on miss");
    CHECK(pcm_get_memory_preset(4000, NULL, NULL, NULL, NULL) == NULL, "unknown preset -> NULL");
    pcm_unload_preset(301);
    CHECK(pcm_get_memory_preset(301, NULL, NULL, NULL, NULL) == NULL, "unloaded preset -> NULL");
}

// AMY calls these; the test binary has to provide them.
void delay_ms(uint32_t ms) { (void)ms; }

// amy_pcm_alloc / amy_pcm_write: how a host loads a sample from memory.
static void test_alloc_and_write(void) {
    printf("amy_pcm_alloc makes a silent preset and amy_pcm_write fills it\n");
    enum { FRAMES = 1000 };
    int16_t src[FRAMES];
    for (int i = 0; i < FRAMES; ++i) src[i] = (int16_t)(i * 7 - 3000);
    CHECK(amy_pcm_alloc(1500, FRAMES, 22050, 1, 48, 0, 0) == FRAMES, "alloc returns the frame count");
    uint32_t frames = 0, rate = 0;
    uint8_t chans = 0;
    float note = 0;
    const int16_t *ram = pcm_get_memory_preset(1500, &frames, &chans, &rate, &note);
    CHECK(ram != NULL && frames == FRAMES && chans == 1 && rate == 22050 && note == 48,
          "the preset is there with what was asked for");
    int silent = 1;
    for (int i = 0; ram != NULL && i < FRAMES; ++i) if (ram[i] != 0) silent = 0;
    CHECK(silent, "and starts silent");
    // In two pieces, the second at an offset.
    CHECK(amy_pcm_write((const uint8_t *)src, 600 * 2, 1500, 0) == 600, "first piece: 600 frames");
    CHECK(amy_pcm_write((const uint8_t *)(src + 600), 400 * 2, 1500, 600) == 400, "second piece: 400 frames");
    CHECK(ram != NULL && memcmp(ram, src, sizeof(src)) == 0, "the preset holds exactly what was written");
    CHECK(amy_pcm_write((const uint8_t *)src, 100 * 2, 1500, 950) == 50, "a write past the end is cut to fit (50)");
    CHECK(amy_pcm_write((const uint8_t *)src, 100 * 2, 1500, 2000) == 0, "a write wholly past the end writes nothing");
    CHECK(amy_pcm_write((const uint8_t *)src, 100 * 2, 1501, 0) == -1, "a write to a preset that is not there fails");
    CHECK(amy_pcm_alloc(1500, 0, 22050, 1, 48, 0, 0) == 0 && pcm_get_memory_preset(1500, NULL, NULL, NULL, NULL) == NULL,
          "0 frames unloads it");
    // Stereo: n_bytes counts whole frames of the preset's own channel count.
    CHECK(amy_pcm_alloc(1502, 100, 44100, 2, 60, 0, 0) == 100, "a stereo preset");
    CHECK(amy_pcm_write((const uint8_t *)src, 100 * 2 * 2, 1502, 0) == 100, "400 bytes fill its 100 frames");
    amy_pcm_alloc(1502, 0, 44100, 2, 60, 0, 0);
}

int main(void) {
    amy_config_t c = amy_default_config();
    c.features.startup_bleep = 0;
    amy_start(c);
    for (int i = 0; i < 4; ++i) amy_simple_fill_buffer();

    test_mono_load();
    test_stereo_record();
    test_no_rom_fallback();
    test_alloc_and_write();

    if (failures) { printf("%d FAILURES\n", failures); return 1; }
    printf("all ok\n");
    return 0;
}
