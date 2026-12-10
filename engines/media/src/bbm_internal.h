/* Blueberry Media Engine (module "media", capability media@1) — private header.
 *
 * Owner: G-MEDIA (engines/media). Implements bbf_media_v1 from contracts/v1/native/bbf_interop_v1.h (used directly,
 * unmodified) under module ABI 1 / core API 1 (include/bbf/bbf_module.h). The module links only the shared minimal
 * FFmpeg runtime (runtime.ffmpeg-min: avformat, avcodec, avutil, swresample, swscale) and Windows system DLLs; it
 * never links the Blueberry core library and never calls UI or network code.
 */
#ifndef BBM_INTERNAL_H
#define BBM_INTERNAL_H
#include "bbf/bbf_module.h"
#include "bbf/bbf_interop.h"   /* native contract 1.5.0: frozen interop v1 + minor 1 */
#include <stddef.h>
#include <stdint.h>

#define BBM_MODULE_ID "module.media"   /* = signed engine manifest module_id = package id (native 1.5.0 package manager, N-12) */
#define BBM_VERSION "1.1.1"   /* 1.1.x: media@1 minor 1 (reader cancel), native contract 1.5.0; 1.1.1: cancelled open() -> BBF_CANCELLED (1.1.0 = checkpoint identity, kept) */

/* Engine bounds (documented in docs/development/phase06/agents/G-MEDIA/MEDIA_ENGINE.md) */
#define BBM_MAX_AUDIO_FRAMES      480000u   /* per read_audio call (= BBF_ASR_PCM_MAX_PULL_FRAMES) */
#define BBM_MAX_DECODE_ERRORS     64        /* consecutive undecodable packets before BBF_E_FORMAT */
#define BBM_MAX_VIDEO_THREADS     8
#define BBM_GAP_FILL_MAX_US       (10 * 1000000LL)   /* timestamp gaps up to 10 s are filled with silence */
#define BBM_AUDIO_PREROLL_US      200000LL           /* audio seek lands this far before the target */
#define BBM_SEEK_RETRIES          8                  /* accurate video seek: earlier key frames tried for leading pictures */
#define BBM_MAX_VIDEO_STREAMS     8
#define BBM_MAX_AUDIO_STREAMS     16

/* ------------------------------------------------------------------ atomics (GCC/Clang builtins; MinGW-w64 GCC) */
#define BBM_AINC(p) __atomic_add_fetch((p), 1, __ATOMIC_ACQ_REL)
#define BBM_ADEC(p) __atomic_sub_fetch((p), 1, __ATOMIC_ACQ_REL)
#define BBM_AADD(p, v) __atomic_add_fetch((p), (v), __ATOMIC_ACQ_REL)
#define BBM_ALOAD(p) __atomic_load_n((p), __ATOMIC_ACQUIRE)
#define BBM_ASTORE(p, v) __atomic_store_n((p), (v), __ATOMIC_RELEASE)

/* ------------------------------------------------------------------ module state
 * One instance per load (create() refuses a second): the counters below are process-wide for this DLL so that buffers
 * released after the reader (or even after the instance pointer is gone from the host's view) still update them. */
typedef struct bbm_counters {
    int readers;            /* open bbf_media_reader objects */
    int audio_buffers;      /* delivered, not yet released bbf_audio_buffer payloads */
    int video_frames;       /* live bbf_video_frame payloads (refcount > 0) */
    int calls;              /* table calls in flight */
    int64_t buffer_bytes;   /* bytes held by outstanding audio/video payloads */
    int64_t total_readers, total_audio_buffers, total_video_frames;   /* cumulative (diagnostics) */
} bbm_counters;
extern bbm_counters g_bbm;

struct bbf_module_inst {
    const bbf_host_api *host;
    int cancel_epoch;       /* incremented by cancel_all(); readers/probes started earlier return BBF_CANCELLED */
    int hw_mode;            /* BBM_HW_* (BBF_MEDIA_HWDEC: off|auto|require; default auto) */
};
enum { BBM_HW_OFF = 0, BBM_HW_AUTO = 1, BBM_HW_REQUIRE = 2 };
extern bbf_module_inst *g_bbm_inst;   /* NULL when not created */

void bbm_log(int level, const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;
void bbm_err(char *err, size_t cap, const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 3, 4)))
#endif
    ;
/* Defence in depth beside the host's bbf_path_check_local: refuses NULL/empty, URLs/protocol prefixes, UNC, device
 * and \\?\ paths and embedded control characters. Returns BBF_OK or BBF_E_FORBIDDEN / BBF_E_ARG. */
int bbm_path_check(const char *path, char *err, size_t cap);
/* FFmpeg AVERROR -> bbf_status (+ diagnostics) */
int bbm_map_averror(int averr, const char *what, char *err, size_t cap);
int bbm_cancel_epoch(void);

/* the module's single export (bbf_module.h) */
BBF_MODULE_EXPORT const bbf_module_desc *bbf_module_entry(uint32_t host_abi);

/* probe (bbm_probe.c) */
int bbm_probe(bbf_module_inst *m, const char *local_path, char **out_json, char *err, size_t errcap);
/* reader (bbm_reader.c) */
int bbm_open(bbf_module_inst *m, const char *local_path, int32_t apply_rotation, bbf_media_reader **out, char *err, size_t errcap);
int bbm_seek(bbf_media_reader *r, bbf_time t);
int bbm_read_audio(bbf_media_reader *r, const bbf_audio_format *want, uint32_t max_frames, bbf_audio_buffer *out);
int bbm_read_video(bbf_media_reader *r, int32_t want_pixel_format, bbf_video_frame *out);
void bbm_close(bbf_media_reader *r);
/* media@1 minor 1: cancels this reader only (any thread; idempotent; no other reader, no probe affected) */
int bbm_cancel(bbf_media_reader *r);
void bbm_free_mem(void *p);

/* shared FFmpeg helpers (bbm_ff.c). Opaque here so this header stays FFmpeg-free. */
struct AVFormatContext;
struct AVCodecContext;
struct AVCodec;
typedef struct bbm_interrupt { int epoch; volatile int *extra; } bbm_interrupt;
/* opens "file:<path>" with protocol whitelist "file", no external references, interrupt -> cancel epoch */
int bbm_open_input(const char *path, bbm_interrupt *irq, struct AVFormatContext **out, char *err, size_t cap);
/* 1 if the file starts with the signature of a container this build deliberately does not demux (mp3, ogg, flac,
 * avi, mpeg-ts/ps, flv, asf/wmv, ...): such files are BBF_E_UNSUPPORTED, not corrupt. */
int bbm_sniff_unsupported(const char *path, char *name, size_t cap);
const char *bbm_ffmpeg_version(void);
void bbm_ff_quiet(void);

#endif
