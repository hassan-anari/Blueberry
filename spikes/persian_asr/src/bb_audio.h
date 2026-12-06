#ifndef BB_AUDIO_H
#define BB_AUDIO_H
#include <stddef.h>
#include <stdint.h>
/* returns 0, -1 (I/O), -2 (not a supported WAV) */
int bb_wav_read(const char *path, float **pcm, size_t *n, int *rate, int *channels, char *err, size_t el);
float *bb_resample(const float *in, size_t n, int from, int to, size_t *out_n);
/* WAV directly, anything else through the FFmpeg worker (ffmpeg may be NULL: WAV only). tmp_dir: scratch folder. */
int bb_audio_load16k(const char *path, const char *ffmpeg, const char *tmp_dir, float **pcm, size_t *n, char *err, size_t el);
int bb_wav_write16k(const char *path, const float *pcm, size_t n);
#endif
