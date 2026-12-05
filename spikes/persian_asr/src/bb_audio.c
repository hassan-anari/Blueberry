/* Audio input for the ASR lab: RIFF/WAVE reader (PCM 8/16/24/32-bit, IEEE float 32/64, any channel count)
 * -> mono mix -> 16 kHz (windowed-sinc resampler). Other containers / video go through an isolated FFmpeg
 * worker process (ffmpeg executable of the optional media pack) that writes a 16 kHz mono WAV.
 * Every engine receives exactly the same float PCM from this module (identical preprocessing). */
#include "bb_audio.h"
#include "bb_platform.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static uint32_t u32(const unsigned char *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t u16(const unsigned char *p) { return (uint16_t)(p[0] | p[1] << 8); }

int bb_wav_read(const char *path, float **pcm, size_t *n, int *rate, int *channels_out, char *err, size_t el) {
    size_t len = 0;
    unsigned char *b = (unsigned char *)bb_read_file(path, &len);
    if (!b) { snprintf(err, el, "cannot read %s", path); return -1; }
    if (len < 12 || memcmp(b, "RIFF", 4) || memcmp(b + 8, "WAVE", 4)) { free(b); snprintf(err, el, "%s: not a RIFF/WAVE file", path); return -2; }
    int fmt = 0, ch = 0, bits = 0; uint32_t sr = 0; const unsigned char *data = NULL; size_t dlen = 0;
    for (size_t o = 12; o + 8 <= len;) {
        uint32_t sz = u32(b + o + 4);
        if (!memcmp(b + o, "fmt ", 4) && o + 8 + 16 <= len) {
            fmt = u16(b + o + 8); ch = u16(b + o + 10); sr = u32(b + o + 12); bits = u16(b + o + 22);
            if (fmt == 0xFFFE && sz >= 40) fmt = u16(b + o + 8 + 24); /* WAVE_FORMAT_EXTENSIBLE subformat */
        } else if (!memcmp(b + o, "data", 4)) {
            data = b + o + 8; dlen = sz; if (o + 8 + dlen > len) dlen = len - o - 8;
            break;
        }
        o += 8 + sz + (sz & 1);
    }
    if (!data || ch <= 0 || sr == 0 || !((fmt == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) || (fmt == 3 && (bits == 32 || bits == 64)))) {
        free(b); snprintf(err, el, "%s: unsupported WAV (format %d, %d bits)", path, fmt, bits); return -2;
    }
    size_t bps = (size_t)bits / 8, frames = dlen / (bps * (size_t)ch);
    float *o = (float *)malloc(sizeof(float) * (frames ? frames : 1));
    for (size_t i = 0; i < frames; i++) {
        double acc = 0;
        for (int c = 0; c < ch; c++) {
            const unsigned char *p = data + (i * (size_t)ch + (size_t)c) * bps; double v;
            if (fmt == 3 && bits == 32) { float f; memcpy(&f, p, 4); v = f; }
            else if (fmt == 3) { double d; memcpy(&d, p, 8); v = d; }
            else if (bits == 8) v = (p[0] - 128) / 128.0;
            else if (bits == 16) v = (int16_t)u16(p) / 32768.0;
            else if (bits == 24) { int32_t x = (int32_t)((uint32_t)p[0] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 24) >> 8; v = x / 8388608.0; }
            else v = (int32_t)u32(p) / 2147483648.0;
            acc += v;
        }
        o[i] = (float)(acc / ch);
    }
    free(b);
    *pcm = o; *n = frames; *rate = (int)sr; if (channels_out) *channels_out = ch;
    return 0;
}

float *bb_resample(const float *in, size_t n, int from, int to, size_t *out_n) {
    if (from == to) { float *o = (float *)malloc(sizeof(float) * (n ? n : 1)); if (n) memcpy(o, in, sizeof(float) * n); *out_n = n; return o; }
    double ratio = (double)to / from, cutoff = ratio < 1 ? ratio : 1.0;
    size_t m = (size_t)floor((double)n * ratio);
    float *o = (float *)malloc(sizeof(float) * (m ? m : 1));
    const int half = 16; /* taps per side at the lower rate */
    double scale = half / cutoff;
    for (size_t i = 0; i < m; i++) {
        double t = i / ratio; long c = (long)floor(t); double acc = 0, wsum = 0;
        for (long k = c - (long)ceil(scale) + 1; k <= c + (long)ceil(scale); k++) {
            if (k < 0 || (size_t)k >= n) continue;
            double x = (t - k) * cutoff, s = fabs(x) < 1e-9 ? 1.0 : sin(M_PI * x) / (M_PI * x);
            double wx = (t - k) / scale; if (fabs(wx) >= 1) continue;
            double w = 0.5 * (1 + cos(M_PI * wx)); /* Hann window */
            acc += in[k] * s * w; wsum += s * w;
        }
        o[i] = (float)(wsum != 0 ? acc / wsum : 0);
    }
    *out_n = m;
    return o;
}

int bb_audio_load16k(const char *path, const char *ffmpeg, const char *tmp_dir, float **pcm, size_t *n, char *err, size_t el) {
    float *raw = NULL; size_t rn = 0; int rate = 0, ch = 0;
    int rc = bb_wav_read(path, &raw, &rn, &rate, &ch, err, el);
    if (rc == -2 || rc == -1) {
        if (rc == -1 || !ffmpeg || !bb_file_exists(ffmpeg)) {
            if (rc == -2) snprintf(err + strlen(err), el - strlen(err), "; install the media pack (FFmpeg) to open other audio/video formats");
            return -1;
        }
        char wav[1200]; bb_path_join(wav, sizeof wav, tmp_dir, "bb_extract_16k.wav");
        char log[1200]; bb_path_join(log, sizeof log, tmp_dir, "bb_extract.log");
        /* isolated worker: crashes or hangs in a demuxer cannot take the app down */
        const char *argv[] = {ffmpeg, "-nostdin", "-hide_banner", "-loglevel", "error", "-y", "-i", path, "-vn", "-ac", "1",
                              "-ar", "16000", "-c:a", "pcm_s16le", wav, NULL};
        int ec = bb_run(argv, log);
        if (ec != 0) { snprintf(err, el, "FFmpeg could not extract audio from %s (exit %d, see %s)", path, ec, log); return -1; }
        rc = bb_wav_read(wav, &raw, &rn, &rate, &ch, err, el);
        remove(wav);
        if (rc) return -1;
    }
    if (rate != 16000) {
        size_t m; float *r2 = bb_resample(raw, rn, rate, 16000, &m); free(raw); raw = r2; rn = m;
    }
    *pcm = raw; *n = rn;
    return 0;
}

int bb_wav_write16k(const char *path, const float *pcm, size_t n) {
    FILE *f = bb_fopen(path, "wb"); if (!f) return -1;
    uint32_t data = (uint32_t)(n * 2), riff = 36 + data, sr = 16000, br = 32000, fmtsz = 16;
    uint16_t pcmfmt = 1, ch = 1, ba = 2, bits = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmtsz, 4, 1, f);
    fwrite(&pcmfmt, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&sr, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&ba, 2, 1, f); fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&data, 4, 1, f);
    for (size_t i = 0; i < n; i++) { float v = pcm[i] * 32767.f; if (v > 32767) v = 32767; if (v < -32768) v = -32768; int16_t s = (int16_t)lrintf(v); fwrite(&s, 2, 1, f); }
    return fclose(f);
}
