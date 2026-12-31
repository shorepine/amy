// transfer.c
// File access for AMY (the file hooks and a WAV reader) and the state dump.
// Moving files and samples over the wire used to live here too; that belongs
// to hosts now.

#include <stdlib.h>
#include <ctype.h>
#include "transfer.h"
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdbool.h>

#ifdef __EMSCRIPTEN__
#include "emscripten.h"
#endif

// per platform file reading / writing
// posix (linux, mac)
// micropython / littlefs - tulip & amybard
// (later) arduino / SPIFFS / SD
// if yours isnt' here, you just write your own amy_external_fopen_hook etc


// mac / linux / generic posix 

#if defined(__unix__) || defined(__APPLE__) || defined(_POSIX_VERSION)

// Map from FILE * to a uint32_t handle to pass to AMY

static FILE *g_files[MAX_OPEN_FILES]; // index 1..MAX_OPEN_FILES-1 used
#ifdef __EMSCRIPTEN__
static uint32_t g_em_handle[MAX_OPEN_FILES];
static uint32_t g_em_pos[MAX_OPEN_FILES];
#endif

#ifndef __EMSCRIPTEN__
static uint32_t alloc_handle(FILE *f) {
    for (uint32_t i = 1; i < MAX_OPEN_FILES; i++) {
        if (g_files[i] == NULL) {
            g_files[i] = f;
            return i;
        }
    }
    return HANDLE_INVALID; // table full
}

static FILE *lookup_handle(uint32_t h) {
    if (h == 0 || h >= MAX_OPEN_FILES) return NULL;
    return g_files[h];
}
#endif
static void free_handle(uint32_t h) {
    if (h == 0 || h >= MAX_OPEN_FILES) return;
    g_files[h] = NULL;
#ifdef __EMSCRIPTEN__
    g_em_handle[h] = 0;
    g_em_pos[h] = 0;
#endif
}


// These should map to 
// uint32_t (*amy_external_fopen_hook)(char * filename, char * mode) = NULL;
// uint32_t (*amy_external_fwrite_hook)(uint32_t fptr, uint8_t * bytes, uint32_t len) = NULL;
// uint32_t (*amy_external_fread_hook)(uint32_t fptr, uint8_t * bytes, uint32_t len) = NULL;
// void (*amy_external_fclose_hook)(uint32_t fptr) = NULL;

uint32_t posix_external_fopen_hook(char * filename, const char *mode) {
#ifdef __EMSCRIPTEN__
    uint32_t js_handle = EM_ASM_INT({
        if (typeof amy_shared_open === 'function') {
            return amy_shared_open(UTF8ToString($0), UTF8ToString($1));
        }
        return 0;
    }, filename, mode);
    if (js_handle == 0) {
        return HANDLE_INVALID;
    }
    for (uint32_t i = 1; i < MAX_OPEN_FILES; i++) {
        if (g_em_handle[i] == 0) {
            g_em_handle[i] = js_handle;
            g_em_pos[i] = 0;
            return i;
        }
    }
    EM_ASM({
        if (typeof amy_shared_close === 'function') {
            amy_shared_close($0);
        }
    }, js_handle);
    return HANDLE_INVALID;
#else
    FILE *f = fopen(filename, mode);
    if (!f) {
        return HANDLE_INVALID;
    }
    uint32_t h = alloc_handle(f);
    if (h == HANDLE_INVALID) {
        fclose(f);
        return HANDLE_INVALID;
    }
    return h;
#endif
}

uint32_t posix_external_fread_hook(uint32_t h, uint8_t *buf, uint32_t len) {
#ifdef __EMSCRIPTEN__
    if (h == 0 || h >= MAX_OPEN_FILES) {
        return 0;
    }
    uint32_t js_handle = g_em_handle[h];
    if (js_handle == 0) {
        return 0;
    }
    uint32_t pos = g_em_pos[h];
    uint32_t r = EM_ASM_INT({
        if (typeof amy_shared_read === 'function') {
            return amy_shared_read($0, $1, $2, $3);
        }
        return 0;
    }, js_handle, pos, buf, len);
    g_em_pos[h] += r;
    return r;
#else
    FILE *f = lookup_handle(h);
    if (!f) {
        return 0;
    }
    uint32_t r = fread(buf, 1, len, f);
    return r;
#endif
}
void posix_external_fseek_hook(uint32_t h, uint32_t pos) {
#ifdef __EMSCRIPTEN__
    if (h == 0 || h >= MAX_OPEN_FILES) {
        return;
    }
    g_em_pos[h] = pos;
    return;
#else
    FILE *f = lookup_handle(h);
    if (!f) {
        return;
    }
    fseek(f, pos, SEEK_SET);
#endif
}

uint32_t posix_external_fwrite_hook(uint32_t h, uint8_t *buf, uint32_t n) {
#ifdef __EMSCRIPTEN__
    if (h == 0 || h >= MAX_OPEN_FILES || g_em_handle[h] == 0) {
        return 0;
    }
    uint32_t written = EM_ASM_INT({
        if (typeof amy_shared_write === 'function') {
            return amy_shared_write($0, $1, $2);
        }
        return 0;
    }, g_em_handle[h], buf, n);
    g_em_pos[h] += written;
    return written;
#else
    FILE *f = lookup_handle(h);
    if (!f) {
        return 0;
    }
    uint32_t w = fwrite(buf, 1, n, f);
    return w;
#endif
}

void posix_external_fclose_hook(uint32_t h) {
#ifdef __EMSCRIPTEN__
    if (h == 0 || h >= MAX_OPEN_FILES) {
        return;
    }
    uint32_t js_handle = g_em_handle[h];
    if (js_handle != 0) {
        EM_ASM({
            if (typeof amy_shared_close === 'function') {
                amy_shared_close($0);
            }
        }, js_handle);
        free_handle(h);
    }
#else
    FILE *f = lookup_handle(h);
    if (f) {
        fclose(f);
        free_handle(h);
    }
#endif
}

#endif



// ── State dump helpers ──────────────────────────────────────────────────────

// Walk all active instruments and emit one wire-command line per callback.
static void amy_emit_state_lines(void (*cb)(const char *line, int len, void *ctx), void *ctx) {
    char buf[1024];
    char line[1100];
    void *state;
    for (int inst = 0; inst < instruments_max_instruments(); inst++) {
        if (instrument_number_exists(inst, NULL)) {
            uint16_t voices[MAX_VOICES_PER_INSTRUMENT];
            int num_voices = instrument_get_num_voices(inst, voices);
            if (num_voices < 1) continue;  // should never happen.
            int n = snprintf(line, sizeof(line), "i%dic255Z", inst);
            cb(line, n, ctx);
            state = NULL;
            do {
                // Don't include fx in synth reports, we include them all later.
                state = yield_synth_commands((uint8_t)inst, buf, sizeof(buf), false, state);
                if (buf[0] == '\0') continue;
                n = snprintf(line, sizeof(line), "i%d%s", inst, buf);  // Prepends to FX as well, that's OK.
                cb(line, n, ctx);
            } while (state);
        }
    }
    state = NULL;
    do {
        // Grab the bus commands.
        state = yield_bus_commands(line, sizeof(line), state);
        if (state) cb(line, strlen(line), ctx);
    } while (state);
}

typedef struct { char *buf; int pos; int cap; } _string_ctx;
static void _dump_string_cb(const char *line, int len, void *ctx) {
    _string_ctx *c = (_string_ctx *)ctx;
    if (c->pos + len + 1 > c->cap) return;
    memcpy(c->buf + c->pos, line, len);
    c->pos += len;
    c->buf[c->pos++] = '\n';
}

char *amy_dump_state_to_string(int *out_len) {
    int cap = 16384;
    char *buf = (char *)malloc_caps(cap, amy_global.config.ram_caps_sysex);
    if (!buf) { *out_len = 0; return NULL; }
    _string_ctx ctx = { buf, 0, cap };
    amy_emit_state_lines(_dump_string_cb, &ctx);
    buf[ctx.pos] = '\0';
    *out_len = ctx.pos;
    return buf;
}

// ── End state dump helpers ──────────────────────────────────────────────────

void transfer_init() {
    #ifdef __EMSCRIPTEN__

    #endif

 #if defined(_POSIX_VERSION) 
    amy_global.config.amy_external_fopen_hook = posix_external_fopen_hook;
    amy_global.config.amy_external_fread_hook = posix_external_fread_hook;
    amy_global.config.amy_external_fwrite_hook = posix_external_fwrite_hook;
    amy_global.config.amy_external_fclose_hook = posix_external_fclose_hook;
    amy_global.config.amy_external_fseek_hook = posix_external_fseek_hook;
#endif
}

static uint16_t read_u16_le(const uint8_t *buf) {
    return (uint16_t)buf[0] | ((uint16_t)buf[1] << 8);
}

static uint32_t read_u32_le(const uint8_t *buf) {
    return (uint32_t)buf[0] | ((uint32_t)buf[1] << 8) |
                  ((uint32_t)buf[2] << 16) | ((uint32_t)buf[3] << 24);
}

static int read_exact(uint32_t handle, uint8_t *buf, uint32_t len) {
    if (amy_global.config.amy_external_fread_hook == NULL) {
        return 0;
    }
    uint32_t offset = 0;
    while (offset < len) {
        uint32_t got = amy_global.config.amy_external_fread_hook(handle, buf + offset, len - offset);
        if (got == 0) {
            return 0;
        }
        offset += got;
    }
    return 1;
}

static int skip_bytes(uint32_t handle, uint32_t len) {
    uint8_t scratch[64];
    while (len > 0) {
        uint32_t chunk = len > sizeof(scratch) ? sizeof(scratch) : len;
        if (!read_exact(handle, scratch, chunk)) {
            return 0;
        }
        len -= chunk;
    }
    return 1;
}

int wave_parse_header(uint32_t handle, wave_info_t *info, uint32_t *data_bytes) {
    if (info == NULL || data_bytes == NULL) {
        return 0;
    }
    uint8_t riff_header[12];
    if (!read_exact(handle, riff_header, sizeof(riff_header))) {
        return 0;
    }
    if (memcmp(riff_header, "RIFF", 4) != 0 || memcmp(riff_header + 8, "WAVE", 4) != 0) {
        return 0;
    }
    uint8_t fmt_found = 0;
    wave_info_t tmp_info = {0};
    while (1) {
        uint8_t chunk_header[8];
        if (!read_exact(handle, chunk_header, sizeof(chunk_header))) {
            return 0;
        }
        uint32_t chunk_size = read_u32_le(chunk_header + 4);
        if (memcmp(chunk_header, "fmt ", 4) == 0) {
            if (chunk_size < 16) {
                return 0;
            }
            uint8_t fmt_chunk[16];
            if (!read_exact(handle, fmt_chunk, sizeof(fmt_chunk))) {
                return 0;
            }
            uint16_t audio_format = read_u16_le(fmt_chunk);
            tmp_info.channels = read_u16_le(fmt_chunk + 2);
            tmp_info.sample_rate = read_u32_le(fmt_chunk + 4);
            if (audio_format != 1 || tmp_info.channels == 0 || tmp_info.channels > 2) {
                return 0;
            }
            if (!skip_bytes(handle, chunk_size - sizeof(fmt_chunk))) {
                return 0;
            }
            if (chunk_size & 1) {
                if (!skip_bytes(handle, 1)) {
                    return 0;
                }
            }
            fmt_found = 1;
            continue;
        }
        if (memcmp(chunk_header, "data", 4) == 0) {
            if (!fmt_found) {
                return 0;
            }
            *info = tmp_info;
            *data_bytes = chunk_size;
            return 1;
        }
        if (!skip_bytes(handle, chunk_size)) {
            return 0;
        }
        if (chunk_size & 1) {
            if (!skip_bytes(handle, 1)) {
                return 0;
            }
        }
    }
    return 0;
}
uint32_t wave_read_pcm_frames_s16(uint32_t handle, uint16_t channels, 
        uint32_t *bytes_remaining, int16_t *dest, uint32_t max_frames) {
    if (dest == NULL || bytes_remaining == 0 || channels == 0 || channels > 2) {
        return 0;
    }
    uint32_t bytes_per_frame = channels * 2;
    if (*bytes_remaining < bytes_per_frame) {
        return 0;
    }
    uint32_t max_bytes = max_frames * bytes_per_frame;
    if (max_bytes > *bytes_remaining) {
        max_bytes = *bytes_remaining - (*bytes_remaining % bytes_per_frame);
    }
    uint32_t frames_to_read = max_bytes / bytes_per_frame;
    if (frames_to_read == 0) {
        return 0;
    }
    uint8_t raw_buf[(AMY_BLOCK_SIZE * PCM_FILE_BUFFER_MULT + 1) * 4];
    if (max_bytes > sizeof(raw_buf)) {
        max_bytes = sizeof(raw_buf) - (sizeof(raw_buf) % bytes_per_frame);
        frames_to_read = max_bytes / bytes_per_frame;
    }
    if (amy_global.config.amy_external_fread_hook == NULL) {
        return 0;
    }
    uint32_t got = amy_global.config.amy_external_fread_hook(handle, raw_buf, max_bytes);
    got -= got % bytes_per_frame;
    if (got == 0) {
        return 0;
    }
    frames_to_read = got / bytes_per_frame;
    *bytes_remaining -= got;
    if (channels == 1) {
        for (uint32_t i = 0; i < frames_to_read; i++) {
            dest[i] = (int16_t)read_u16_le(raw_buf + i * 2);
        }
    } else {
        for (uint32_t i = 0; i < frames_to_read; i++) {
            dest[i * 2] = (int16_t)read_u16_le(raw_buf + i * 4);
            dest[i * 2 + 1] = (int16_t)read_u16_le(raw_buf + i * 4 + 2);
        }
    }
    return frames_to_read;
}
