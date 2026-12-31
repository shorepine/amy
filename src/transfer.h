// transfer.h
// File access for AMY (file hooks, WAV reader) and the state dump.

#ifndef TRANSFER_H
#define TRANSFER_H 1
#include <stdint.h>
#include "amy.h"


#define MAX_OPEN_FILES 64
#define HANDLE_INVALID 0

void transfer_init();

typedef struct {
    uint16_t channels;
    uint32_t sample_rate;
} wave_info_t;

int wave_parse_header(uint32_t handle, wave_info_t *info, uint32_t *data_bytes);
uint32_t wave_read_pcm_frames_s16(uint32_t handle, uint16_t channels,
                                  uint32_t *bytes_remaining, int16_t *dest, uint32_t max_frames);

// The engine's complete replayable state as wire messages, one per line.
// The caller frees the result.
char *amy_dump_state_to_string(int *out_len);

#endif
