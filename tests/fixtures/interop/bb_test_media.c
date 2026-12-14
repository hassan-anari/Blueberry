/* CR-002 I01 (final) TEST-ONLY media@1 engine (A-CORE). Never staged, never shipped; signed only with test-trust
 * fixture keys. Exercises media@1 interop minor 1 (per-reader cancel, CONTRACT_DELTA §4) without any real decoder:
 *   open(path)   the file holds "frames=<n> pull_ms=<ms> seed=<s>"; the reader "decodes" n frames of deterministic
 *                s16 mono samples (value = f(seed, index)); every read_audio pull takes pull_ms (5 ms steps), modelling a
 *                decoder step that is already inside a long pull (ACCEPTANCE_MATRIX CAN-02: a 30 s pull)
 *   cancel(r)    (BB_MEDIA_CANCEL builds only, table size BBF_MEDIA_V1_1_SIZE) makes the reader's current pull return
 *                BBF_CANCELLED within one 5 ms step and every later call until close(); affects no other reader
 * Build variants (tests/fixtures/interop/CMakeLists.txt): bb_test_media (id bb.test.media, size 72, cancel),
 * bb_test_media64 (id bb.test.media64, size 64, no cancel member), bb_test_media72x (id bb.test.media72x, size 72 -
 * packaged with a manifest that declares 64: refused at table verification, ABI-06). */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bbf/bbf_interop.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
static void nap(void) { Sleep(5); }
#else
#include <time.h>
static void nap(void) { struct timespec ts; ts.tv_sec = 0; ts.tv_nsec = 5000000L; nanosleep(&ts, NULL); }
#endif
#ifndef BB_MEDIA_ID
#define BB_MEDIA_ID "bb.test.media"
#endif

BBF_MODULE_EXPORT const bbf_module_desc *bbf_module_entry(uint32_t host_abi);

struct bbf_module_inst { int readers, pulls; };   /* updated from several reader threads: atomic */
#define ADD(p, v) __atomic_add_fetch((p), (v), __ATOMIC_SEQ_CST)
struct bbf_media_reader {
    bbf_module_inst *m;
    long long frames, pos;
    int pull_ms;
    unsigned seed;
    volatile int cancelled;
};

static void rel(bbf_audio_buffer *b) { if (b && b->producer) { free(b->producer); b->producer = NULL; } }

static int m_probe(bbf_module_inst *m, const char *p, char **out, char *err, size_t errcap) { (void)m; (void)p; (void)err; (void)errcap; *out = NULL; return BBF_E_UNSUPPORTED; }
static int m_open(bbf_module_inst *m, const char *path, int32_t rot, bbf_media_reader **out, char *err, size_t errcap) {
    FILE *f = fopen(path, "rb");
    char txt[256] = "";
    size_t n;
    bbf_media_reader *r;
    const char *p;
    (void)rot;
    *out = NULL;
    if (!f) { snprintf(err, errcap, "cannot open %s", path); return BBF_E_IO; }
    n = fread(txt, 1, sizeof txt - 1, f);
    fclose(f);
    txt[n] = 0;
    if (!(r = (bbf_media_reader *)calloc(1, sizeof *r))) return BBF_E_INTERNAL;
    r->m = m;
    r->frames = (p = strstr(txt, "frames=")) ? atoll(p + 7) : 16000;
    r->pull_ms = (p = strstr(txt, "pull_ms=")) ? atoi(p + 8) : 0;
    r->seed = (p = strstr(txt, "seed=")) ? (unsigned)strtoul(p + 5, NULL, 10) : 1u;
    ADD(&m->readers, 1);
    *out = r;
    return BBF_OK;
}
static int m_seek(bbf_media_reader *r, bbf_time t) { (void)r; (void)t; return BBF_E_UNSUPPORTED; }
static int m_read_audio(bbf_media_reader *r, const bbf_audio_format *want, uint32_t max_frames, bbf_audio_buffer *out) {
    int16_t *s;
    long long i, n;
    int steps;
    if (!r || !out) return BBF_E_ARG;
    if (r->cancelled) return BBF_CANCELLED;
    if (want && (want->channels != 1 || want->sample_format != BBF_SAMPLE_S16)) return BBF_E_UNSUPPORTED;
    if (r->pos >= r->frames) return BBF_E_NOT_FOUND;   /* end of stream */
    ADD(&r->m->pulls, 1);
    for (steps = r->pull_ms / 5; steps > 0; steps--) {   /* the "decoder step" of this pull */
        if (r->cancelled) { ADD(&r->m->pulls, -1); return BBF_CANCELLED; }
        nap();
    }
    if (r->cancelled) { ADD(&r->m->pulls, -1); return BBF_CANCELLED; }
    n = r->frames - r->pos;
    if (n > (long long)max_frames) n = max_frames;
    if (!(s = (int16_t *)malloc((size_t)(n ? n : 1) * sizeof *s))) { ADD(&r->m->pulls, -1); return BBF_E_INTERNAL; }
    for (i = 0; i < n; i++) { unsigned v = (unsigned)(r->pos + i) * 2654435761u ^ r->seed * 40503u; s[i] = (int16_t)(v >> 16); }
    memset(out, 0, sizeof *out);
    out->abi = 1; out->size = (uint32_t)sizeof *out;
    out->format.abi = 1; out->format.size = (uint32_t)sizeof out->format;
    out->format.sample_rate = 16000; out->format.channels = 1; out->format.sample_format = BBF_SAMPLE_S16;
    out->frames = (uint32_t)n;
    out->planes[0] = s;
    out->time.pts = r->pos; out->time.timebase.num = 1; out->time.timebase.den = 16000;
    out->release = rel;
    out->producer = s;
    r->pos += n;
    ADD(&r->m->pulls, -1);
    return BBF_OK;
}
static int m_read_video(bbf_media_reader *r, int32_t pf, bbf_video_frame *out) { (void)r; (void)pf; (void)out; return BBF_E_UNSUPPORTED; }
static void m_close(bbf_media_reader *r) { if (r) { ADD(&r->m->readers, -1); free(r); } }
static void m_free(void *p) { free(p); }
#ifdef BB_MEDIA_CANCEL
static int m_cancel(bbf_media_reader *r) { if (!r) return BBF_E_ARG; r->cancelled = 1; return BBF_OK; }
#endif

#ifdef BB_MEDIA_CANCEL
static const bbf_media_v1 g_media = { BBF_INTEROP_ABI, (uint32_t)BBF_MEDIA_V1_1_SIZE, m_probe, m_open, m_seek, m_read_audio, m_read_video, m_close, m_free, m_cancel };
#else
static const bbf_media_v1 g_media = { BBF_INTEROP_ABI, (uint32_t)BBF_MEDIA_V1_MIN_SIZE, m_probe, m_open, m_seek, m_read_audio, m_read_video, m_close, m_free, NULL };
#endif

static int create(const bbf_host_api *host, const char *dir, bbf_module_inst **out, char *err, size_t errcap) {
    (void)host; (void)dir; (void)err; (void)errcap;
    *out = (bbf_module_inst *)calloc(1, sizeof **out);
    return *out ? BBF_OK : BBF_E_INTERNAL;
}
static void destroy(bbf_module_inst *m) { free(m); }
static const void *query(bbf_module_inst *m, const char *cap) { (void)m; return !strcmp(cap, BBF_CAP_MEDIA_V1) ? &g_media : NULL; }
static int active_work(bbf_module_inst *m) { return m ? __atomic_load_n(&m->pulls, __ATOMIC_SEQ_CST) : 0; }
static void cancel_all(bbf_module_inst *m) { (void)m; }
static void resources(bbf_module_inst *m, bbf_mod_resources *r) { (void)m; (void)r; }
static const bbf_module_desc g_desc = {
    BBF_MODULE_ABI, (uint32_t)sizeof(bbf_module_desc), BB_MEDIA_ID, "1.0.0", 1, 1, "media@1", "", create, destroy, query, active_work, cancel_all, resources
};
const bbf_module_desc *bbf_module_entry(uint32_t host_abi) { return host_abi == BBF_MODULE_ABI ? &g_desc : NULL; }
