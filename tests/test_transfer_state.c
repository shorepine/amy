// Tests that wire AUDIO/FILE transfers, render-loop SAMPLE capture, and
// disk_sample (zF) handoff maintain independent state in amy_global and do
// not clobber each other when interleaved.
//
// Build/run with `make ctest`.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "amy.h"
#include "transfer.h"

static int failures = 0;

#define CHECK(cond, fmt, ...) do {                                        \
    if (cond) { printf("  ok   " fmt "\n", ##__VA_ARGS__); }              \
    else { printf("  FAIL " fmt "\n", ##__VA_ARGS__); failures++; }       \
} while (0)

static char done_filename[MAX_FILENAME_LEN];
static int done_count = 0;

static void on_file_transfer_done(const char *filename) {
    done_count++;
    if (filename != NULL) {
        strncpy(done_filename, filename, sizeof(done_filename) - 1);
        done_filename[sizeof(done_filename) - 1] = '\0';
    } else {
        done_filename[0] = '\0';
    }
}

static void encode_chunk(const uint8_t *src, size_t len, char *out, size_t out_cap) {
    b64_buffer_t enc;
    enc.ptr = (char *)malloc(out_cap);
    enc.bufc = 1;
    char *res = b64_encode(src, &enc, len);
    size_t n = strlen(res);
    if (n >= out_cap) n = out_cap - 1;
    memcpy(out, res, n);
    out[n] = '\0';
    free(enc.ptr);
}

static void test_sample_capture_and_audio_transfer_isolated(void) {
    printf("start_sample capture survives concurrent wire AUDIO load_sample\n");
    char tone[] = "v0w0f440l1Z";
    amy_add_message(tone);

    char start_cap[] = "zS310,1,512,60,0,0Z";
    amy_add_message(start_cap);
    CHECK(amy_global.sample_capture.active == 1, "sample_capture armed");

    int16_t block0[AMY_BLOCK_SIZE * AMY_NCHANS];
    int16_t *out0 = amy_simple_fill_buffer();
    memcpy(block0, out0, sizeof(block0));
    CHECK(amy_global.sample_capture.stored_bytes == sizeof(block0),
          "captured first block (%u bytes)", (unsigned)amy_global.sample_capture.stored_bytes);

    // Start a wire AUDIO load_sample (12 bytes = 6 int16 samples) mid-capture.
    char start_audio[] = "z311,6,22050,60,0,0Z";
    amy_add_message(start_audio);
    CHECK(amy_global.transfer.flag == AMY_TRANSFER_TYPE_AUDIO, "wire AUDIO transfer armed");
    CHECK(amy_global.sample_capture.active == 1, "sample_capture still active");

    int16_t wire_samples[6] = {101, -202, 303, -404, 505, -606};
    char b64[64];
    encode_chunk((const uint8_t *)wire_samples, sizeof(wire_samples), b64, sizeof(b64));
    amy_send_wire_from_sysex(b64);
    CHECK(amy_global.transfer.flag == AMY_TRANSFER_TYPE_NONE, "wire AUDIO transfer finished");
    CHECK(amy_global.sample_capture.active == 1, "sample_capture survived AUDIO completion");

    int16_t block1[AMY_BLOCK_SIZE * AMY_NCHANS];
    int16_t *out1 = amy_simple_fill_buffer();
    memcpy(block1, out1, sizeof(block1));
    CHECK(amy_global.sample_capture.active == 0, "sample_capture completed after second block");

    uint32_t frames = 0;
    const int16_t *cap = pcm_get_memory_preset(310, &frames, NULL, NULL, NULL);
    CHECK(cap != NULL && frames == 512, "capture preset 310 intact (frames=%u)", (unsigned)frames);
    CHECK(cap != NULL && memcmp(cap, block0, sizeof(block0)) == 0, "capture block 0 matches output");
    CHECK(cap != NULL && memcmp(cap + AMY_BLOCK_SIZE * AMY_NCHANS, block1, sizeof(block1)) == 0,
          "capture block 1 matches output");

    const int16_t *loaded = pcm_get_memory_preset(311, &frames, NULL, NULL, NULL);
    CHECK(loaded != NULL && frames == 6, "wire preset 311 intact (frames=%u)", (unsigned)frames);
    CHECK(loaded != NULL && memcmp(loaded, wire_samples, sizeof(wire_samples)) == 0,
          "wire preset 311 payload exact");

    char note_off[] = "v0l0Z";
    amy_add_message(note_off);
    pcm_unload_preset(310);
    pcm_unload_preset(311);
}

static void test_sample_capture_and_disk_sample_isolated(void) {
    printf("start_sample capture survives concurrent disk_sample (zF)\n");
    char tone[] = "v0w0f330l1Z";
    amy_add_message(tone);

    char start_cap[] = "zS312,1,512,60,0,0Z";
    amy_add_message(start_cap);

    int16_t block0[AMY_BLOCK_SIZE * AMY_NCHANS];
    memcpy(block0, amy_simple_fill_buffer(), sizeof(block0));

    char disk_cmd[] = "zF313,sounds/220_440_stereo.wav,60Z";
    amy_add_message(disk_cmd);
    CHECK(amy_global.sample_capture.active == 1, "sample_capture still active after zF");
    CHECK(amy_global.sample_capture.source == SAMPLE_FROM_OUTPUT, "sample_capture source preserved");
    CHECK(amy_global.sample_capture.stored_bytes == sizeof(block0), "sample_capture offset preserved");

    int16_t block1[AMY_BLOCK_SIZE * AMY_NCHANS];
    memcpy(block1, amy_simple_fill_buffer(), sizeof(block1));
    CHECK(amy_global.sample_capture.active == 0, "sample_capture finished cleanly");

    uint32_t frames = 0;
    const int16_t *cap = pcm_get_memory_preset(312, &frames, NULL, NULL, NULL);
    CHECK(cap != NULL && frames == 512, "capture preset 312 intact");
    CHECK(cap != NULL && memcmp(cap, block0, sizeof(block0)) == 0, "block 0 intact after zF");
    CHECK(cap != NULL && memcmp(cap + AMY_BLOCK_SIZE * AMY_NCHANS, block1, sizeof(block1)) == 0,
          "block 1 intact after zF");

    char note_off[] = "v0l0Z";
    amy_add_message(note_off);
    pcm_unload_preset(312);
    pcm_unload_preset(313);
}

static void test_file_transfer_survives_disk_sample_and_stop_sample(void) {
    printf("wire FILE transfer (zT) survives interleaved disk_sample (zF) and stop_sample (zO)\n");
    const char *tmp_path = "/tmp/amy_test_transfer_state.bin";
    remove(tmp_path);

    done_count = 0;
    done_filename[0] = '\0';
    amy_global.config.amy_external_file_transfer_done_hook = on_file_transfer_done;

    char start_file[128];
    snprintf(start_file, sizeof(start_file), "zT%s,12Z", tmp_path);
    amy_add_message(start_file);
    CHECK(amy_global.transfer.flag == AMY_TRANSFER_TYPE_FILE, "FILE transfer armed");

    const uint8_t part1[6] = {'A', 'M', 'Y', '_', 'T', '1'};
    const uint8_t part2[6] = {'_', 'O', 'K', '!', '9', '9'};
    char b64[64];

    encode_chunk(part1, sizeof(part1), b64, sizeof(b64));
    amy_send_wire_from_sysex(b64);
    CHECK(amy_global.transfer.flag == AMY_TRANSFER_TYPE_FILE, "FILE transfer still active after chunk 1");
    CHECK(amy_global.transfer.stored_bytes == 6, "FILE transfer stored_bytes = 6");

    // Interleave disk_sample and stop_sample while FILE transfer is open.
    char disk_cmd[] = "zF314,sounds/220_440_stereo.wav,64Z";
    amy_add_message(disk_cmd);
    char stop_cap[] = "zO1Z";
    amy_add_message(stop_cap);

    CHECK(amy_global.transfer.flag == AMY_TRANSFER_TYPE_FILE, "FILE transfer flag unaffected by zF/zO");
    CHECK(amy_global.transfer.stored_bytes == 6, "FILE transfer offset unaffected by zF/zO");
    CHECK(strcmp(amy_global.transfer.filename, tmp_path) == 0, "FILE transfer filename unaffected by zF");

    encode_chunk(part2, sizeof(part2), b64, sizeof(b64));
    amy_send_wire_from_sysex(b64);

    CHECK(amy_global.transfer.flag == AMY_TRANSFER_TYPE_NONE, "FILE transfer completed");
    CHECK(done_count == 1, "done hook fired once (got %d)", done_count);
    CHECK(strcmp(done_filename, tmp_path) == 0, "done hook received original filename");

    FILE *f = fopen(tmp_path, "rb");
    uint8_t got[16] = {0};
    size_t nread = f ? fread(got, 1, sizeof(got), f) : 0;
    if (f) fclose(f);
    remove(tmp_path);

    CHECK(nread == 12 && memcmp(got, "AMY_T1_OK!99", 12) == 0,
          "transferred file payload exact (%u bytes)", (unsigned)nread);

    amy_global.config.amy_external_file_transfer_done_hook = NULL;
    pcm_unload_preset(314);
}

#ifdef AMY_WAVETABLE
static void test_wavetable_ladder_guard(void) {
    printf("pcm_wavetable_ladder_build blocks while AUDIO transfer writes target preset\n");
    const uint32_t table_len = 16384;
    int16_t *ram = pcm_load(315, table_len, AMY_SAMPLE_RATE, 1, 60.0f, 0, table_len);
    CHECK(ram != NULL, "allocated mono wavetable preset 315");
    if (ram != NULL) {
        memset(ram, 0, table_len * sizeof(int16_t));
        start_receiving_transfer(6, (uint8_t *)ram);
        CHECK(pcm_wavetable_ladder_build(315) == 0, "ladder build rejected during active AUDIO transfer");
        const uint8_t zeros[6] = {0};
        char b64[32];
        encode_chunk(zeros, sizeof(zeros), b64, sizeof(b64));
        amy_send_wire_from_sysex(b64);
        CHECK(amy_global.transfer.flag == AMY_TRANSFER_TYPE_NONE, "AUDIO transfer cleared");
        CHECK(pcm_wavetable_ladder_build(315) == 1, "ladder build succeeds after transfer clears");
    }
    pcm_unload_preset(315);
}
#endif

void delay_ms(uint32_t ms) { (void)ms; }

int main(void) {
    amy_config_t c = amy_default_config();
    c.features.startup_bleep = 0;
    amy_start(c);
    for (int i = 0; i < 4; ++i) amy_simple_fill_buffer();

    test_sample_capture_and_audio_transfer_isolated();
    test_sample_capture_and_disk_sample_isolated();
    test_file_transfer_survives_disk_sample_and_stop_sample();
#ifdef AMY_WAVETABLE
    test_wavetable_ladder_guard();
#endif

    if (failures) { printf("%d FAILURES\n", failures); return 1; }
    printf("all ok\n");
    return 0;
}
