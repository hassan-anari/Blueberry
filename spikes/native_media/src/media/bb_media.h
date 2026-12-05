/* Blueberry local media engine — feasibility prototype (Phase 01A, gate G08).
 *
 * C99 boundary over FFmpeg/libav (LGPL build, dynamically linked). Design rules
 * taken from docs/phase00/ARCHITECTURE.md §6:
 *   - originals are never opened for writing; every output goes to a temp file in
 *     the destination directory and is atomically renamed after a verify-by-decode;
 *   - all positions are integer microseconds derived from rational time bases
 *     (bb_rational), never floating seconds;
 *   - long operations take a bb_job (cancel flag, progress, error text) and clean
 *     up their temp output on cancel/error;
 *   - preview frames and exports are produced by the SAME filter graph description
 *     (bb_graph_spec) so golden-frame comparisons test one code path.
 * Not an editor: one source, optional in/out trim, one overlay track (ASS).
 */
#ifndef BB_MEDIA_H
#define BB_MEDIA_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct bb_rational { int64_t num, den; } bb_rational;

enum {
    BB_OK = 0,
    BB_ERR_IO = -1,            /* cannot open / read / write */
    BB_ERR_FORMAT = -2,        /* corrupt or unsupported container */
    BB_ERR_CODEC = -3,         /* no decoder / encoder */
    BB_ERR_CANCELLED = -4,
    BB_ERR_DISK_SPACE = -5,    /* preflight: not enough free space */
    BB_ERR_DISK_FULL = -6,     /* write failed mid-way (real or simulated quota) */
    BB_ERR_VERIFY = -7,        /* output failed decode verification */
    BB_ERR_ARG = -8,
    BB_ERR_INTERNAL = -9
};
const char *bb_err_name(int code);

typedef struct bb_job {
    volatile int cancel;       /* set from any thread to request cancellation */
    volatile float progress;   /* 0..1 */
    char error[512];
    int64_t out_bytes_limit;   /* test hook: >0 simulates a full disk after this many bytes */
} bb_job;

typedef struct bb_media_info {
    char container[64];
    int64_t duration_us;
    int64_t bit_rate;
    int64_t file_size;
    /* video */
    bool has_video;
    char vcodec[32], vprofile[48], pix_fmt[32];
    int width, height;          /* coded */
    int rotation;               /* degrees clockwise to apply for display: 0/90/180/270 */
    int display_w, display_h;   /* after rotation and SAR */
    bb_rational r_frame_rate, avg_frame_rate, v_time_base;
    int64_t nb_frames;          /* from container, 0 when unknown */
    bool vfr;                   /* packet-interval analysis found variable frame timing */
    double frame_interval_min_ms, frame_interval_max_ms;
    int bit_depth;
    bool hdr;                   /* PQ / HLG transfer */
    /* audio */
    bool has_audio;
    char acodec[32];
    int sample_rate, channels;
    int64_t audio_start_us, video_start_us;   /* stream start offsets (A/V alignment) */
} bb_media_info;

int bb_media_probe(const char *path, bb_media_info *out, char *err, size_t errcap);
/* JSON (UTF-8) representation for the CLI and the asset catalogue. */
int bb_media_info_json(const bb_media_info *mi, char *buf, size_t cap);

/* ---- capabilities ---- */
typedef struct bb_hwcaps {
    char hw_decoders[256];      /* hw device types that could be created, e.g. "d3d11va,dxva2,cuda" */
    char encoders_ok[256];      /* H.264 encoders that opened AND encoded test frames */
    char encoders_failed[512];  /* name:reason */
    char selected_encoder[32];  /* first ok in preference order */
} bb_hwcaps;
/* Preference: hardware (nvenc, amf, qsv, mf) then CPU (libopenh264). Full probe: opens every
 * candidate (loads every vendor runtime present) - diagnostics only. */
void bb_hwcaps_probe(bb_hwcaps *caps);
/* Encoder selection for export: tries candidates in preference order and stops at the first that
 * encodes test frames; the result is cached for the process (no per-export re-probe).
 * Returns the encoder name ("" when none); `why` (optional) gets the failures that preceded it. */
const char *bb_select_encoder(char *why, size_t whycap);

/* Owner-run hardware diagnostics (Phase 01R-C): DXGI adapters, hw device init per type, real
 * hardware-decoded vs software frame counts with fallback reason and throughput, encoder probe,
 * and a short export with hardware decode on/off. `video` may be NULL (device/encoder part only).
 * Writes UTF-8 JSON into buf. Returns BB_OK. */
int bb_hw_diagnose(const char *video, const char *fonts_dir, const char *tmp_dir, char *buf, size_t cap);
/* Library build identification: FFmpeg version + configure line (for evidence). */
const char *bb_ffmpeg_version(void);
const char *bb_ffmpeg_configuration(void);

/* ---- decode / seek / frame step (preview path, RGBA out) ---- */
typedef enum bb_hw_mode { BB_HW_NONE = 0, BB_HW_AUTO = 1 } bb_hw_mode;
typedef struct bb_decoder bb_decoder;
typedef struct bb_frame {
    uint8_t *rgba;              /* owned by decoder, valid until next call */
    int width, height, stride;
    int64_t pts_us;             /* presentation time, source time base -> us (rounded down) */
    int64_t duration_us;
    int64_t index;              /* decode-order count since last seek */
} bb_frame;
typedef struct bb_decode_opts {
    bb_hw_mode hw;
    int max_width, max_height;  /* fit inside, keep aspect (0 = source size) */
    bool apply_rotation;        /* default display orientation */
    int threads;                /* 0 = auto */
} bb_decode_opts;

bb_decoder *bb_decoder_open(const char *path, const bb_decode_opts *opts, char *err, size_t errcap);
const char *bb_decoder_hw(const bb_decoder *d);   /* "none" or hardware device type opened */
/* why frames are (or may be) software: device creation error, driver refused profile, ... ("" when unknown) */
const char *bb_decoder_hw_reason(const bb_decoder *d);
/* frames that really came from the hardware path vs software (a device can open and still fall back per stream) */
void bb_decoder_frame_paths(const bb_decoder *d, int64_t *hw_frames, int64_t *sw_frames);
/* Seeks so that the next bb_decoder_next returns the frame displayed at t_us
 * (the last frame with pts <= t_us). Accurate seek: keyframe seek + decode forward. */
int bb_decoder_seek(bb_decoder *d, int64_t t_us);
/* 1 = frame, 0 = end of stream, <0 error. */
int bb_decoder_next(bb_decoder *d, bb_frame *f);
void bb_decoder_close(bb_decoder *d);

/* ---- audio ---- */
/* Decodes all audio to mono float at `rate`; writes 16-bit PCM WAV atomically. */
int bb_audio_extract_wav(const char *src, const char *dst_wav, int rate, bb_job *job);
/* Peak envelope: count buckets of max |sample| over the whole duration (0..1). */
int bb_audio_waveform(const char *src, float *peaks, int count, bb_job *job);

/* ---- render (preview frame + export share one graph) ---- */
typedef struct bb_render_desc {
    const char *src;
    const char *dst;            /* .mp4 */
    const char *ass_path;       /* NULL: no overlay */
    const char *fonts_dir;      /* subtitle font directory (libass fontsdir) */
    int out_w, out_h;           /* output canvas; 0 = source display size */
    bool fit_pad;               /* letterbox into canvas (else crop-to-fill) */
    int64_t in_us, out_us;      /* optional bounded trim (out 0 = end) */
    const char *encoder;        /* NULL = caps.selected_encoder */
    int bitrate_kbps;           /* 0 = automatic by resolution */
    bool copy_audio;            /* else re-encode AAC */
    bool skip_verify;
    int hw_decode;              /* bb_hw_mode: BB_HW_AUTO = try D3D11VA/DXVA2 (frames downloaded to
                                 * system memory, same graph), software fallback per stream */
} bb_render_desc;

typedef struct bb_render_result {
    char encoder[32];
    char hw_decode[32];         /* "none" or the device type that delivered frames */
    int64_t hw_frames, sw_frames;   /* decoded frames by path */
    int64_t frames, out_bytes;
    double seconds, fps;
    char manifest_json[2048];
} bb_render_result;

int bb_render_export(const bb_render_desc *d, bb_job *job, bb_render_result *res);
/* Renders the frame displayed at t_us through the export graph into RGBA
 * (caller frees with bb_free). */
int bb_render_preview_frame(const bb_render_desc *d, int64_t t_us, uint8_t **rgba, int *w, int *h);
/* Persistent preview pipeline for playback/scrubbing: the same graph as export
 * (graph_spec), kept open; sequential calls decode forward, jumps seek. */
typedef struct bb_preview bb_preview;
bb_preview *bb_preview_open(const bb_render_desc *d, char *err, size_t errcap);
/* Frame displayed at t_us, RGBA (owned by the pipeline, valid until the next call). */
int bb_preview_frame_at(bb_preview *p, int64_t t_us, const uint8_t **rgba, int *w, int *h);
int64_t bb_preview_duration_us(const bb_preview *p);
/* Frame identity + instrumentation (Phase 01R-C). `serial` changes only when the pipeline produced
 * a NEW output image, so a caller can skip re-uploading an unchanged frame. */
typedef struct bb_preview_stats {
    uint64_t serial;            /* id of the image last returned by bb_preview_frame_at (0 = none) */
    int64_t shown_pts_us;       /* pts of that image (INT64_MIN = none) */
    int64_t next_pts_us;        /* pts of the decoded look-ahead frame (INT64_MIN = unknown / EOF) */
    int64_t decoded_frames;     /* video frames out of the decoder */
    int64_t rendered_frames;    /* frames pushed through the filter graph (subtitle render + scale) */
    int64_t seeks;
    int64_t hw_frames, sw_frames;
    char hw[32];
} bb_preview_stats;
void bb_preview_get_stats(const bb_preview *p, bb_preview_stats *st);
void bb_preview_close(bb_preview *p);

/* Live-object counters for lifecycle tests: every open/alloc of these engine objects increments,
 * every close decrements. All zero when nothing is open. */
typedef struct bb_live_counts { int previews, decoders, sources, graphs, exports; } bb_live_counts;
void bb_live_get(bb_live_counts *c);

/* Decodes the frame displayed at t_us from any file to RGBA at its display size. */
int bb_decode_frame_at(const char *path, int64_t t_us, uint8_t **rgba, int *w, int *h);
void bb_free(void *p);

/* PSNR of two RGBA images of identical size (dB, 99 when identical); optional ROI. */
double bb_psnr_rgba(const uint8_t *a, const uint8_t *b, int w, int h, int x0, int y0, int x1, int y1);

/* ---- helpers ---- */
int64_t bb_disk_free_bytes(const char *dir);
int bb_sha256_file(const char *path, char hex[65]);
/* Atomic replace: dst is either the old file or the complete new one. */
int bb_atomic_rename(const char *tmp, const char *dst);
int bb_write_png_rgba(const char *path, const uint8_t *rgba, int w, int h);

#ifdef __cplusplus
}
#endif
#endif
