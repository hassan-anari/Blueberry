/* PH06-G-QA01 — independent acceptance tests for the native Media Engine (media@1, PR #39).
 *
 * Independent of engines/media/harness: own host (qa_plat.c), own fixtures (qa/phase06/media/tools/qa_fixtures.py) with
 * expected values derived from the generator parameters (sample-index ramps, luma-coded frame indices, explicit
 * timestamps), not from the engine. Talks to the module only through bbf_module_desc + bbf_media_v1.
 *
 *   qa_media suite  <module> <runtime_dir> <qa_fixtures> <bundle_fixtures> <out_dir>
 *   qa_media fuzz1  <module> <runtime_dir> <file>                 one damaged file, prints one JSON line
 *   qa_media reload <module> <runtime_dir> <full|pinned|bare> <cycles> <fixture>   retention isolation
 *   qa_media perf   <module> <runtime_dir> <file>                 decode throughput (env BBF_MEDIA_HWDEC as given)
 *
 * Result classes: PASS, FAIL, OBS (measured observation, no pass/fail rule), NOT_RUN (fixture missing; reason given).
 */
#include "qa_plat.h"
#include "bbf/bbf_module.h"
#include "bbf_interop_v1.h"
#include <math.h>
#define QA_PI 3.14159265358979323846
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define QA_SEP "\\"
#else
#define QA_SEP "/"
#endif

/* ------------------------------------------------------------------ generator constants (= tools/qa_fixtures.py) */
#define RAMP_RATE 48000
#define RAMP_FRAMES 480000               /* 10 s */
#define LUMA_FPS 25
#define LUMA_FRAMES 100
#define LUMA_GOP 25
#define HTS_NUM 1001                     /* hts_luma.mp4: 30000/1001 fps, track timescale 3,000,000 */
#define HTS_DEN 30000
#define HTS_TIMESCALE 3000000
#define HTS_FRAMES 60
static int vfr_ms(int n) { return n < 20 ? 40 * n : n < 30 ? 800 + 120 * (n - 20) : 2000 + 40 * (n - 30); }
#define VFR_FRAMES 50

/* ------------------------------------------------------------------ host */
typedef struct host {
    qa_lib *lib;
    const bbf_module_desc *d;
    bbf_module_inst *m;
    const bbf_media_v1 *t;
    bbf_host_api api;
} host;

#define LOG_RING 256
static qa_mutex *g_logmx;
static char g_log[LOG_RING][512];
static int g_logn;
static FILE *g_logf;
static void host_log(int level, const char *mod, const char *msg) {
    if (!g_logmx) return;
    qa_mutex_lock(g_logmx);
    snprintf(g_log[g_logn % LOG_RING], 512, "[%s L%d] %s", mod ? mod : "?", level, msg ? msg : "");
    if (g_logf) { fprintf(g_logf, "%s\n", g_log[g_logn % LOG_RING]); fflush(g_logf); }
    g_logn++;
    qa_mutex_unlock(g_logmx);
}
static int log_count(void) { int n; qa_mutex_lock(g_logmx); n = g_logn; qa_mutex_unlock(g_logmx); return n; }
/* 1 if any log line since index `from` contains needle; copies the newest such line */
static int log_find(int from, const char *needle, char *out, size_t cap) {
    int i, found = 0;
    qa_mutex_lock(g_logmx);
    if (from < g_logn - LOG_RING) from = g_logn - LOG_RING;
    for (i = from; i < g_logn; i++)
        if (strstr(g_log[i % LOG_RING], needle)) { found = 1; if (out) snprintf(out, cap, "%s", g_log[i % LOG_RING]); }
    qa_mutex_unlock(g_logmx);
    return found;
}
static const void *h_require(const char *a, const char *b, bbf_module_inst **p) { (void)a; (void)b; if (p) *p = NULL; return NULL; }
static const char *h_path(int k) { (void)k; return ""; }
static const char *h_locale(void) { return "en"; }
static int h_net(void) { return 0; }

static void host_api_init(bbf_host_api *a, uint32_t abi, uint32_t core) {
    memset(a, 0, sizeof *a);
    a->abi = abi; a->size = sizeof *a; a->core_api = core;
    a->log = host_log; a->require = h_require; a->path = h_path; a->locale = h_locale; a->network_available = h_net;
}

static char g_mod[1024], g_rt[1024];
static int host_load(host *h, char *err, size_t cap) {
    bbf_module_entry_fn e;
    int rc;
    memset(h, 0, sizeof *h);
    h->lib = qa_lib_load(g_mod, g_rt, err, cap);
    if (!h->lib) return BBF_E_MODULE;
    e = (bbf_module_entry_fn)qa_lib_sym(h->lib, BBF_MODULE_ENTRY_SYMBOL);
    if (!e) { snprintf(err, cap, "no entry symbol"); qa_lib_unload(h->lib); h->lib = NULL; return BBF_E_MODULE; }
    h->d = e(BBF_MODULE_ABI);
    if (!h->d || h->d->abi != BBF_MODULE_ABI || h->d->size < BBF_MODULE_DESC_MIN_SIZE) { snprintf(err, cap, "descriptor"); return BBF_E_INCOMPATIBLE; }
    host_api_init(&h->api, BBF_MODULE_ABI, 1);
    rc = h->d->create(&h->api, "", &h->m, err, cap);
    if (rc) return rc;
    h->t = (const bbf_media_v1 *)h->d->query(h->m, BBF_CAP_MEDIA_V1);
    if (!h->t || h->t->abi != BBF_INTEROP_ABI || h->t->size < BBF_MEDIA_V1_MIN_SIZE) { snprintf(err, cap, "media@1 table"); return BBF_E_INCOMPATIBLE; }
    return BBF_OK;
}
/* product rule: destroy + unload only at active_work()==0 */
static int host_unload(host *h) {
    if (!h->lib) return BBF_OK;
    if (h->m && h->d->active_work(h->m) != 0) return BBF_E_BUSY;
    if (h->m) h->d->destroy(h->m);
    qa_lib_unload(h->lib);
    memset(h, 0, sizeof *h);
    return BBF_OK;
}

/* ------------------------------------------------------------------ results */
typedef struct test_ctx {
    host *h;
    const char *qa, *bfx, *out;
    int fail, obs;
    char detail[6000];
    size_t dlen;
} test_ctx;
static void note(test_ctx *t, const char *fmt, ...) {
    va_list ap;
    if (t->dlen >= sizeof t->detail - 2) return;
    if (t->dlen) t->detail[t->dlen++] = ';', t->detail[t->dlen++] = ' ';
    va_start(ap, fmt);
    vsnprintf(t->detail + t->dlen, sizeof t->detail - t->dlen, fmt, ap);
    va_end(ap);
    t->dlen = strlen(t->detail);
}
#define CHECK(t, cond, ...) do { if (!(cond)) { (t)->fail++; note((t), "FAIL " __VA_ARGS__); } } while (0)

static FILE *g_res;
static int g_first = 1, g_npass, g_nfail, g_nobs, g_nnr;
static void jesc(FILE *f, const char *s) {
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') fprintf(f, "\\%c", c);
        else if (c < 0x20) fprintf(f, "\\u%04x", c);
        else fputc(c, f);
    }
}
typedef int (*test_fn)(test_ctx *);   /* returns 1 ran, 0 not run (reason in detail) */
static const char *g_only;
static void run(test_ctx *base, const char *id, const char *title, test_fn fn) {
    test_ctx t = *base;
    if (g_only && !strstr(g_only, id)) return;
    double t0 = qa_now_ms();
    int ran;
    const char *res;
    t.fail = 0; t.obs = 0; t.detail[0] = 0; t.dlen = 0;
    ran = fn(&t);
    res = !ran ? "NOT_RUN" : t.fail ? "FAIL" : t.obs ? "OBS" : "PASS";
    if (!ran) g_nnr++; else if (t.fail) g_nfail++; else if (t.obs) g_nobs++; else g_npass++;
    printf("%-4s %-8s %s (%.0f ms) %s\n", id, res, title, qa_now_ms() - t0, t.detail);
    fflush(stdout);
    fprintf(g_res, "%s{\"id\":\"%s\",\"title\":\"", g_first ? "" : ",\n", id);
    jesc(g_res, title);
    fprintf(g_res, "\",\"result\":\"%s\",\"ms\":%.1f,\"detail\":\"", res, qa_now_ms() - t0);
    jesc(g_res, t.detail);
    fprintf(g_res, "\"}");
    fflush(g_res);
    g_first = 0;
}

/* ------------------------------------------------------------------ helpers */
static void fx(const test_ctx *t, const char *name, char *out, size_t cap) { snprintf(out, cap, "%s" QA_SEP "%s", t->qa, name); }
static void bfx(const test_ctx *t, const char *name, char *out, size_t cap) { snprintf(out, cap, "%s" QA_SEP "%s", t->bfx, name); }
static int need(test_ctx *t, const char *path) {
    if (qa_file_exists(path)) return 1;
    note(t, "fixture missing: %s", strrchr(path, QA_SEP[0]) ? strrchr(path, QA_SEP[0]) + 1 : path);
    return 0;
}
static bbf_audio_format AF(int rate, int ch, int sf) {
    bbf_audio_format f;
    f.abi = BBF_INTEROP_ABI; f.size = sizeof f; f.sample_rate = rate; f.channels = ch; f.sample_format = sf;
    return f;
}
static bbf_time TM(int64_t pts, int num, int den) { bbf_time x; x.pts = pts; x.timebase.num = num; x.timebase.den = den; return x; }
static int aw(test_ctx *t) { return t->h->d->active_work(t->h->m); }
static void res_now(test_ctx *t, bbf_mod_resources *r) { memset(r, 0, sizeof *r); r->abi = 1; r->size = sizeof *r; t->h->d->resources(t->h->m, r); }
static int jbool(const char *j, const char *key, int *v) {
    const char *p = strstr(j, key);
    if (!p) return 0;
    p += strlen(key);
    while (*p == '"' || *p == ':' || *p == ' ') p++;
    if (!strncmp(p, "true", 4)) { *v = 1; return 1; }
    if (!strncmp(p, "false", 5)) { *v = 0; return 1; }
    return 0;
}
static int jint(const char *j, const char *key, long long *v) {
    const char *p = strstr(j, key);
    if (!p) return 0;
    p += strlen(key);
    while (*p == '"' || *p == ':' || *p == ' ') p++;
    if (!strncmp(p, "null", 4)) return 0;
    *v = atoll(p);
    return 1;
}
static int jstrv(const char *j, const char *key, char *out, size_t cap) {
    const char *p = strstr(j, key), *e;
    if (!p) return 0;
    p += strlen(key);
    while (*p == '"' || *p == ':' || *p == ' ') p++;
    e = strchr(p, '"');
    if (!e) return 0;
    snprintf(out, cap, "%.*s", (int)(e - p), p);
    return 1;
}
static void save_text(test_ctx *t, const char *name, const char *s) {
    char p[1200];
    FILE *f;
    snprintf(p, sizeof p, "%s" QA_SEP "%s", t->out, name);
    f = qa_fopen(p, "wb");
    if (f) { fputs(s, f); fclose(f); }
}

/* mean Y over the centre 16x16 block of an nv12/i420/p010 frame -> 8-bit scale */
static double centre_luma(const bbf_video_frame *f) {
    int x, y, x0 = f->width / 2 - 8, y0 = f->height / 2 - 8;
    double s = 0;
    for (y = 0; y < 16; y++)
        for (x = 0; x < 16; x++) {
            const uint8_t *row = f->planes[0] + (size_t)(y0 + y) * f->strides[0];
            s += f->pixel_format == BBF_PIX_P010 ? ((const uint16_t *)row)[x0 + x] / 256.0 : row[x0 + x];
        }
    return s / 256.0;
}
static int luma_index(const bbf_video_frame *f) { return (int)floor((centre_luma(f) - 16.0) / 2.0 + 0.5); }
static double frame_sec(const bbf_video_frame *f) { return (double)f->time.pts * f->time.timebase.num / f->time.timebase.den; }

/* ==================================================================== Q01 ABI / negotiation */
static int q_abi(test_ctx *t) {
    char err[256] = "";
    qa_lib *l = qa_lib_load(g_mod, g_rt, err, sizeof err);
    bbf_module_entry_fn e;
    const bbf_module_desc *d;
    bbf_host_api a;
    bbf_module_inst *m = NULL, *m2 = NULL;
    const bbf_media_v1 *tb;
    int rc;
    if (!l) { CHECK(t, 0, "load: %s", err); return 1; }
    e = (bbf_module_entry_fn)qa_lib_sym(l, BBF_MODULE_ENTRY_SYMBOL);
    CHECK(t, e != NULL, "entry symbol");
    if (!e) { qa_lib_unload(l); return 1; }
    CHECK(t, e(0) == NULL && e(2) == NULL, "entry refuses host ABI 0/2");
    d = e(BBF_MODULE_ABI);
    CHECK(t, d && d->abi == 1, "desc abi");
    if (!d) { qa_lib_unload(l); return 1; }
    CHECK(t, d->size >= BBF_MODULE_DESC_MIN_SIZE, "desc size %u < %u", d->size, (unsigned)BBF_MODULE_DESC_MIN_SIZE);
    CHECK(t, d->id && !strcmp(d->id, "bb.media"), "id %s", d->id ? d->id : "(null)");
    {   /* QA02: expected module version comes from the package manifest of the build under test (QA_EXPECT_VERSION) */
        const char *ev = getenv("QA_EXPECT_VERSION");
        CHECK(t, ev && d->version && !strcmp(d->version, ev), "version %s (expected %s)", d->version ? d->version : "(null)", ev ? ev : "(QA_EXPECT_VERSION unset)");
    }
    CHECK(t, d->core_api_min == 1 && d->core_api_max == 1, "core api range %u..%u", d->core_api_min, d->core_api_max);
    CHECK(t, d->provides && !strcmp(d->provides, "media@1"), "provides '%s'", d->provides ? d->provides : "(null)");
    CHECK(t, d->requires_caps && !d->requires_caps[0], "requires_caps not empty");
    CHECK(t, d->create && d->destroy && d->query && d->active_work && d->cancel_all && d->resources, "descriptor functions");
    note(t, "desc size %u (min %u), media table min %u", d->size, (unsigned)BBF_MODULE_DESC_MIN_SIZE, (unsigned)BBF_MEDIA_V1_MIN_SIZE);
    host_api_init(&a, 2, 1);
    rc = d->create(&a, "", &m, err, sizeof err);
    CHECK(t, rc == BBF_E_INCOMPATIBLE && m == NULL, "host abi 2 -> %d", rc);
    host_api_init(&a, 1, 2);
    rc = d->create(&a, "", &m, err, sizeof err);
    CHECK(t, rc == BBF_E_INCOMPATIBLE && m == NULL, "core api 2 -> %d", rc);
    CHECK(t, d->create(&a, "", NULL, err, sizeof err) == BBF_E_ARG, "create out NULL");
    host_api_init(&a, 1, 1);
    rc = d->create(&a, "", &m, err, sizeof err);
    CHECK(t, rc == BBF_OK && m, "create %d %s", rc, err);
    if (!m) { qa_lib_unload(l); return 1; }
    rc = d->create(&a, "", &m2, err, sizeof err);
    CHECK(t, rc == BBF_E_STATE && !m2, "second create -> %d", rc);
    tb = (const bbf_media_v1 *)d->query(m, "media@1");
    CHECK(t, tb && tb->abi == BBF_INTEROP_ABI && tb->size >= BBF_MEDIA_V1_MIN_SIZE, "media@1 header");
    if (tb) {
        CHECK(t, tb->probe && tb->open && tb->seek && tb->read_audio && tb->read_video && tb->close && tb->free_mem, "7 entries");
        CHECK(t, tb->size == 64, "table size %u (expected 64 on x64)", tb->size);
        note(t, "media@1 size %u", tb->size);
    }
    CHECK(t, d->query(m, "media@2") == NULL && d->query(m, "asr@1") == NULL && d->query(m, "media") == NULL &&
             d->query(m, "") == NULL && d->query(m, NULL) == NULL, "unknown capabilities -> NULL");
    CHECK(t, d->active_work(m) == 0, "active_work at rest");
    {
        bbf_mod_resources r;
        memset(&r, 0x5a, sizeof r); r.abi = 1; r.size = sizeof r;
        d->resources(m, &r);
        CHECK(t, r.worker_threads == 0 && r.open_handles == 0 && r.bytes_reserved == 0 && r.rendering == 0, "resources at rest");
    }
    d->cancel_all(m);   /* harmless at rest */
    tb->free_mem(NULL);
    d->destroy(m);
    rc = d->create(&a, "", &m, err, sizeof err);   /* create after destroy in the same load */
    CHECK(t, rc == BBF_OK, "re-create after destroy %d", rc);
    if (rc == BBF_OK) d->destroy(m);
    qa_lib_unload(l);
    return 1;
}

/* ==================================================================== Q02 probe metadata (independent expectations) */
typedef struct pexp { const char *file; int nv, na; int vfr; int rot; int w, h; int rate, ch; const char *layout; long long dur_ms; } pexp;
static int q_probe(test_ctx *t) {
    static const pexp E[] = {
        { "luma_cfr25.mp4", 1, 0, 0, 0, 160, 120, 0, 0, NULL, 4000 },
        { "vfr_luma.mp4", 1, 0, 1, 0, 160, 120, 0, 0, NULL, 2800 },
        { "vfr_luma.mkv", 1, 0, 1, 0, 160, 120, 0, 0, NULL, 2800 },
        { "rot90.mp4", 1, 0, 0, 90, 320, 180, 0, 0, NULL, 1000 },
        { "rot180.mp4", 1, 0, 0, 180, 320, 180, 0, 0, NULL, 1000 },
        { "rot270.mp4", 1, 0, 0, 270, 320, 180, 0, 0, NULL, 1000 },
        { "ramp48k_s16.wav", 0, 1, 0, 0, 0, 0, 48000, 2, "stereo", 10000 },
        { "sine440_44k_f32.wav", 0, 1, 0, 0, 0, 0, 44100, 2, "stereo", 10000 },
        { "av_offset.mp4", 1, 1, 0, 0, 160, 120, 48000, 1, "mono", -1 },
        { "odd321x181_vp9.webm", 1, 0, 0, 0, 321, 181, 0, 0, NULL, 1000 },
    };
    size_t i;
    int ran = 0;
    for (i = 0; i < sizeof E / sizeof *E; i++) {
        char p[1200], err[512] = "", s[64];
        char *j = NULL;
        long long v;
        int b, rc;
        fx(t, E[i].file, p, sizeof p);
        if (!qa_file_exists(p)) { note(t, "skip %s (missing)", E[i].file); continue; }
        ran = 1;
        rc = t->h->t->probe(t->h->m, p, &j, err, sizeof err);
        CHECK(t, rc == 0 && j, "%s probe %d %s", E[i].file, rc, err);
        if (!j) continue;
        { char nm[200]; snprintf(nm, sizeof nm, "probe_%s.json", E[i].file); save_text(t, nm, j); }
        CHECK(t, strstr(j, "\"schema\":\"blueberry.media_info.v1\"") != NULL, "%s schema", E[i].file);
        CHECK(t, (strstr(j, "\"video\":[]") == NULL) == (E[i].nv > 0), "%s video presence", E[i].file);
        CHECK(t, (strstr(j, "\"audio\":[]") == NULL) == (E[i].na > 0), "%s audio presence", E[i].file);
        if (E[i].dur_ms >= 0 && jint(j, "\"duration_us\"", &v))
            CHECK(t, llabs(v / 1000 - E[i].dur_ms) <= 60, "%s duration %lld ms expected %lld", E[i].file, v / 1000, E[i].dur_ms);
        if (E[i].nv) {
            if (jint(j, "\"width\"", &v)) CHECK(t, v == E[i].w, "%s width %lld", E[i].file, v);
            if (jint(j, "\"height\"", &v)) CHECK(t, v == E[i].h, "%s height %lld", E[i].file, v);
            if (jint(j, "\"rotation\"", &v)) CHECK(t, v == E[i].rot, "%s rotation %lld expected %d", E[i].file, v, E[i].rot);
            if (E[i].rot == 90 || E[i].rot == 270) {
                if (jint(j, "\"display_width\"", &v)) CHECK(t, v == E[i].h, "%s display_width %lld", E[i].file, v);
            }
            CHECK(t, jbool(j, "\"vfr\"", &b) && b == E[i].vfr, "%s vfr flag", E[i].file);
            CHECK(t, (strstr(j, "\"frame_rate\":null") != NULL) == (E[i].vfr != 0), "%s frame_rate null iff vfr", E[i].file);
        }
        if (E[i].na) {
            if (jint(j, "\"sample_rate\"", &v)) CHECK(t, v == E[i].rate, "%s rate %lld", E[i].file, v);
            if (jint(j, "\"channels\"", &v)) CHECK(t, v == E[i].ch, "%s channels %lld", E[i].file, v);
            if (jstrv(j, "\"layout\"", s, sizeof s)) CHECK(t, !strcmp(s, E[i].layout), "%s layout %s", E[i].file, s);
        }
        if (!strcmp(E[i].file, "av_offset.mp4")) {   /* audio starts 0.5 s after video: audio start must say so */
            const char *a = strstr(j, "\"audio\":[");
            long long pts = 0, den = 0;
            if (a && jint(a, "\"pts\"", &pts) && jint(strstr(a, "\"start\""), "\"den\"", &den) && den > 0)
                CHECK(t, llabs(pts * 1000 / den - 500) <= 30, "av_offset audio start %lld ms", pts * 1000 / den);
        }
        t->h->t->free_mem(j);
    }
    if (!ran) note(t, "no QA fixtures");
    return ran;
}

/* ==================================================================== Q03 no path disclosure */
static int q_paths(test_ctx *t) {
    char src[1200], dir[1200], dst[1200], err[512];
    static const char *marker = "QA_MARK_7731";
    static const char *files[] = { "luma_cfr25.mp4", "ramp48k_s16.wav", "trunc_mid.mp4", "garbage.bin", "rot90.mp4" };
    size_t i;
    int l0 = log_count();
    snprintf(dir, sizeof dir, "%s" QA_SEP "%s" QA_SEP "\xd8\xb3\xd9\x86\xd8\xaf \xd9\x85\xd8\xad\xd8\xb1\xd9\x85\xd8\xa7\xd9\x86\xd9\x87", t->out, marker);
    if (qa_mkdirs(dir)) { note(t, "mkdir failed"); return 0; }
    for (i = 0; i < sizeof files / sizeof *files; i++) {
        char *j = NULL;
        bbf_media_reader *r = NULL;
        int rc;
        fx(t, files[i], src, sizeof src);
        if (!qa_file_exists(src)) continue;
        snprintf(dst, sizeof dst, "%s" QA_SEP "%s_%s", dir, marker, files[i]);
        if (qa_copy_file(src, dst)) { CHECK(t, 0, "copy %s", files[i]); continue; }
        err[0] = 0;
        rc = t->h->t->probe(t->h->m, dst, &j, err, sizeof err);
        CHECK(t, !strstr(err, marker) && !strstr(err, t->out), "probe err discloses path: %s", err);
        if (j) { CHECK(t, !strstr(j, marker) && !strstr(j, "\xd8\xb3\xd9\x86\xd8\xaf"), "probe JSON discloses path"); t->h->t->free_mem(j); }
        err[0] = 0;
        rc = t->h->t->open(t->h->m, dst, 1, &r, err, sizeof err);
        CHECK(t, !strstr(err, marker), "open err discloses path: %s", err);
        if (rc == 0 && r) {
            bbf_audio_format w = AF(16000, 1, BBF_SAMPLE_F32);
            bbf_audio_buffer b;
            bbf_video_frame f;
            if (t->h->t->read_audio(r, &w, 1000, &b) == 0) b.release(&b);
            if (t->h->t->read_video(r, BBF_PIX_BGRA8_PREMUL, &f) == 0) f.release(&f);
            t->h->t->close(r);
        }
        /* missing file in the marker directory */
        snprintf(dst, sizeof dst, "%s" QA_SEP "%s_missing.mp4", dir, marker);
        err[0] = 0;
        rc = t->h->t->open(t->h->m, dst, 0, &r, err, sizeof err);
        CHECK(t, rc == BBF_E_NOT_FOUND && !strstr(err, marker), "missing: %d %s", rc, err);
    }
    CHECK(t, !log_find(l0, marker, NULL, 0), "module log line discloses path");
    CHECK(t, !log_find(l0, t->out, NULL, 0), "module log line discloses directory");
    note(t, "%d module log lines scanned", log_count() - l0);
    return 1;
}

/* ==================================================================== Q04 status matrix */
static int q_status(test_ctx *t) {
    typedef struct { const char *path; int expect; int alt; } pc;
    char p[1200], err[512];
    char missing[1200], dirp[1200], garb[1200], empty[1200], mp3[1200], mpeg4[1200], ogg[1200], txt[1200];
    bbf_media_reader *r = NULL;
    char *j = NULL;
    int rc;
    size_t i;
    fx(t, "does_not_exist.mp4", missing, sizeof missing);
    snprintf(dirp, sizeof dirp, "%s", t->qa);
    fx(t, "garbage.bin", garb, sizeof garb);
    fx(t, "empty.mp4", empty, sizeof empty);
    bfx(t, "unsupported.mp3", mp3, sizeof mp3);
    bfx(t, "unsupported_mpeg4.mp4", mpeg4, sizeof mpeg4);
    bfx(t, "unsupported.ogg", ogg, sizeof ogg);
    fx(t, "text.txt", txt, sizeof txt);
    {
        pc cases[] = {
            { missing, BBF_E_NOT_FOUND, BBF_E_NOT_FOUND },
            { dirp, BBF_E_IO, BBF_E_FORMAT },            /* a directory: I/O or format, never OK */
            { garb, BBF_E_FORMAT, BBF_E_FORMAT },
            { empty, BBF_E_FORMAT, BBF_E_FORMAT },
            { txt, BBF_E_FORMAT, BBF_E_FORMAT },
            { mp3, BBF_E_UNSUPPORTED, BBF_E_UNSUPPORTED },
            { ogg, BBF_E_UNSUPPORTED, BBF_E_UNSUPPORTED },
            { mpeg4, BBF_E_UNSUPPORTED, BBF_E_UNSUPPORTED },
            { "http://127.0.0.1/a.mp4", BBF_E_FORBIDDEN, BBF_E_FORBIDDEN },
            { "concat:a.mp4|b.mp4", BBF_E_FORBIDDEN, BBF_E_FORBIDDEN },
            { "file:a.mp4", BBF_E_FORBIDDEN, BBF_E_FORBIDDEN },
            { "pipe:0", BBF_E_FORBIDDEN, BBF_E_FORBIDDEN },
            { "\\\\server\\share\\a.mp4", BBF_E_FORBIDDEN, BBF_E_FORBIDDEN },
            { "//server/share/a.mp4", BBF_E_FORBIDDEN, BBF_E_FORBIDDEN },
            { "\\\\?\\C:\\a.mp4", BBF_E_FORBIDDEN, BBF_E_FORBIDDEN },
            { "\\\\.\\PhysicalDrive0", BBF_E_FORBIDDEN, BBF_E_FORBIDDEN },
            { "", BBF_E_ARG, BBF_E_ARG },
            { "a\nb.mp4", BBF_E_ARG, BBF_E_ARG },
        };
        for (i = 0; i < sizeof cases / sizeof *cases; i++) {
            if (cases[i].path == mp3 || cases[i].path == ogg || cases[i].path == mpeg4)
                if (!qa_file_exists(cases[i].path)) { note(t, "skip bundle fixture"); continue; }
            err[0] = 0; j = NULL;
            rc = t->h->t->probe(t->h->m, cases[i].path, &j, err, sizeof err);
            CHECK(t, rc == cases[i].expect || rc == cases[i].alt, "probe case %u -> %d (%s)", (unsigned)i, rc, err);
            if (j) { t->h->t->free_mem(j); j = NULL; }
            r = (bbf_media_reader *)0x1;
            err[0] = 0;
            rc = t->h->t->open(t->h->m, cases[i].path, 0, &r, err, sizeof err);
            CHECK(t, (rc == cases[i].expect || rc == cases[i].alt) && r == NULL, "open case %u -> %d r=%p", (unsigned)i, rc, (void *)r);
            if (rc == 0 && r) t->h->t->close(r);
        }
    }
    CHECK(t, t->h->t->probe(t->h->m, NULL, &j, err, sizeof err) == BBF_E_ARG, "probe NULL path");
    fx(t, "luma_cfr25.mp4", p, sizeof p);
    CHECK(t, t->h->t->probe(t->h->m, p, NULL, err, sizeof err) == BBF_E_ARG, "probe NULL out");
    CHECK(t, t->h->t->open(t->h->m, p, 0, NULL, err, sizeof err) == BBF_E_ARG, "open NULL out");
    rc = t->h->t->probe(t->h->m, p, &j, NULL, 0);   /* err NULL / cap 0 must be safe */
    CHECK(t, rc == 0, "probe err NULL %d", rc);
    if (j) t->h->t->free_mem(j);
    rc = t->h->t->probe(t->h->m, garb, &j, NULL, 0);
    CHECK(t, rc == BBF_E_FORMAT, "probe garbage err NULL %d", rc);
    /* NULL handles never crash */
    CHECK(t, t->h->t->seek(NULL, TM(0, 1, 1)) == BBF_E_ARG, "seek NULL");
    {
        bbf_audio_buffer b; bbf_video_frame f; bbf_audio_format w = AF(16000, 1, BBF_SAMPLE_F32);
        CHECK(t, t->h->t->read_audio(NULL, &w, 100, &b) == BBF_E_ARG, "read_audio NULL");
        CHECK(t, t->h->t->read_video(NULL, BBF_PIX_NV12, &f) == BBF_E_ARG, "read_video NULL");
        t->h->t->close(NULL);
    }
    /* argument validation on a live reader */
    fx(t, "av_offset.mp4", p, sizeof p);
    if (qa_file_exists(p) && t->h->t->open(t->h->m, p, 0, &r, err, sizeof err) == 0) {
        bbf_audio_buffer b; bbf_video_frame f;
        bbf_audio_format w = AF(16000, 1, BBF_SAMPLE_F32);
        CHECK(t, t->h->t->read_audio(r, &w, 0, &b) == BBF_E_ARG, "max_frames 0");
        CHECK(t, t->h->t->read_audio(r, NULL, 10, &b) == BBF_E_ARG, "want NULL");
        CHECK(t, t->h->t->read_audio(r, &w, 10, NULL) == BBF_E_ARG, "out NULL");
        w.abi = 2; CHECK(t, t->h->t->read_audio(r, &w, 10, &b) == BBF_E_ARG, "want abi 2"); w.abi = 1;
        w.size = 8; CHECK(t, t->h->t->read_audio(r, &w, 10, &b) == BBF_E_ARG, "want size 8"); w.size = sizeof w;
        w.sample_rate = 7999; CHECK(t, t->h->t->read_audio(r, &w, 10, &b) == BBF_E_UNSUPPORTED, "rate 7999");
        w.sample_rate = 384001; CHECK(t, t->h->t->read_audio(r, &w, 10, &b) == BBF_E_UNSUPPORTED, "rate 384001"); w.sample_rate = 16000;
        w.channels = 0; CHECK(t, t->h->t->read_audio(r, &w, 10, &b) == BBF_E_UNSUPPORTED, "channels 0");
        w.channels = 17; CHECK(t, t->h->t->read_audio(r, &w, 10, &b) == BBF_E_UNSUPPORTED, "channels 17"); w.channels = 1;
        w.sample_format = 0; CHECK(t, t->h->t->read_audio(r, &w, 10, &b) == BBF_E_UNSUPPORTED, "sample_format 0");
        w.sample_format = 7; CHECK(t, t->h->t->read_audio(r, &w, 10, &b) == BBF_E_UNSUPPORTED, "sample_format 7"); w.sample_format = 3;
        CHECK(t, t->h->t->read_video(r, 0, &f) == BBF_E_UNSUPPORTED, "pixel format 0");
        CHECK(t, t->h->t->read_video(r, 7, &f) == BBF_E_UNSUPPORTED, "pixel format 7");
        CHECK(t, t->h->t->read_video(r, BBF_PIX_NV12, NULL) == BBF_E_ARG, "frame out NULL");
        CHECK(t, t->h->t->seek(r, TM(0, 1, 0)) == BBF_E_ARG, "seek den 0");
        CHECK(t, t->h->t->seek(r, TM(0, 1, -5)) == BBF_E_ARG, "seek den <0");
        rc = t->h->t->read_audio(r, &w, 600000, &b);   /* above the 30 s cap: clamped */
        CHECK(t, rc == 0 && b.frames <= BBF_ASR_PCM_MAX_PULL_FRAMES, "600000 request -> %d frames %u", rc, rc ? 0u : b.frames);
        if (rc == 0) b.release(&b);
        t->h->t->close(r);
    } else note(t, "av_offset.mp4 unavailable");
    CHECK(t, aw(t) == 0, "active_work after status matrix %d", aw(t));
    return 1;
}

/* ==================================================================== Q05 exact sample continuity (index ramp) */
static int64_t ramp_value(const int16_t *s) { return (int64_t)(uint16_t)s[0] | ((int64_t)s[1] << 15); }
static int q_ramp(test_ctx *t) {
    char p[1200], err[256];
    bbf_media_reader *r = NULL;
    static const uint32_t chunk[] = { 997, 4801, 1, 48000, 480000, 13 };
    int64_t next = 0, bad = 0, timebad = 0, calls = 0;
    int rc = 0, k = 0;
    fx(t, "ramp48k_s16.wav", p, sizeof p);
    if (!need(t, p)) return 0;
    CHECK(t, t->h->t->open(t->h->m, p, 0, &r, err, sizeof err) == 0, "open %s", err);
    if (!r) return 1;
    for (;;) {
        bbf_audio_format w = AF(RAMP_RATE, 2, BBF_SAMPLE_S16);
        bbf_audio_buffer b;
        uint32_t i, want = chunk[k++ % 6];
        rc = t->h->t->read_audio(r, &w, want, &b);
        if (rc) break;
        calls++;
        CHECK(t, b.frames >= 1 && b.frames <= want, "frames %u for request %u", b.frames, want);
        CHECK(t, b.format.sample_rate == RAMP_RATE && b.format.channels == 2 && b.format.sample_format == BBF_SAMPLE_S16 &&
                 b.format.abi == 1 && b.abi == 1 && b.planes[0] && !b.planes[1], "buffer header");
        if (b.time.pts != next || b.time.timebase.num != 1 || b.time.timebase.den != RAMP_RATE) timebad++;
        for (i = 0; i < b.frames; i++) {
            int64_t v = ramp_value((const int16_t *)b.planes[0] + 2 * i);
            if (v != next + i) { if (bad < 3) note(t, "sample %lld = %lld", (long long)(next + i), (long long)v); bad++; }
        }
        next += b.frames;
        b.release(&b);
        if (t->fail > 20) break;
    }
    CHECK(t, rc == BBF_E_NOT_FOUND, "end status %d", rc);
    CHECK(t, next == RAMP_FRAMES, "total %lld frames, expected %d", (long long)next, RAMP_FRAMES);
    CHECK(t, bad == 0, "%lld samples with a wrong value (lost/duplicated/altered)", (long long)bad);
    CHECK(t, timebad == 0, "%lld buffers with a wrong time", (long long)timebad);
    {
        bbf_audio_format w = AF(RAMP_RATE, 2, BBF_SAMPLE_S16);
        bbf_audio_buffer b;
        CHECK(t, t->h->t->read_audio(r, &w, 100, &b) == BBF_E_NOT_FOUND, "EOS repeats");
        CHECK(t, t->h->t->read_video(r, BBF_PIX_NV12, (bbf_video_frame *)&b) == BBF_E_UNAVAILABLE, "audio-only read_video -> UNAVAILABLE");
        CHECK(t, t->h->t->seek(r, TM(0, 1, 1)) == 0, "seek 0 after EOS");
        rc = t->h->t->read_audio(r, &w, 100, &b);
        CHECK(t, rc == 0 && b.time.pts == 0 && ramp_value((const int16_t *)b.planes[0]) == 0, "restart after EOS");
        if (rc == 0) b.release(&b);
    }
    t->h->t->close(r);
    note(t, "%lld frames in %lld reads, exact", (long long)next, (long long)calls);
    return 1;
}

/* ==================================================================== Q06 seek exactness (sample units) */
static int q_seek_samples(test_ctx *t) {
    char p[1200], err[256];
    bbf_media_reader *r = NULL;
    static const int64_t ns[] = { 0, 1, 2, 3, 47, 48000, 48001, 123457, 239999, 240001, 479999 };
    int64_t off_by = 0, worst = 0;
    size_t i;
    fx(t, "ramp48k_s16.wav", p, sizeof p);
    if (!need(t, p)) return 0;
    if (t->h->t->open(t->h->m, p, 0, &r, err, sizeof err)) { CHECK(t, 0, "open"); return 1; }
    /* (a) rational in sample units of the source rate */
    for (i = 0; i < sizeof ns / sizeof *ns; i++) {
        bbf_audio_format w = AF(RAMP_RATE, 2, BBF_SAMPLE_S16);
        bbf_audio_buffer b;
        int rc;
        CHECK(t, t->h->t->seek(r, TM(ns[i], 1, RAMP_RATE)) == 0, "seek %lld", (long long)ns[i]);
        rc = t->h->t->read_audio(r, &w, 64, &b);
        if (rc) { CHECK(t, 0, "read after seek %lld: %d", (long long)ns[i], rc); continue; }
        {
            int64_t v = ramp_value((const int16_t *)b.planes[0]);
            if (v != ns[i] || b.time.pts != ns[i]) {
                off_by++;
                if (llabs(v - ns[i]) > worst) worst = llabs(v - ns[i]);
                note(t, "seek {%lld,1/48000}: first sample %lld time %lld", (long long)ns[i], (long long)v, (long long)b.time.pts);
            }
            CHECK(t, v == b.time.pts, "time field %lld != delivered sample %lld", (long long)b.time.pts, (long long)v);
        }
        b.release(&b);
    }
    /* (b) microsecond/millisecond rationals (the documented floor(t*rate) rule) */
    {
        static const int64_t ms[] = { 0, 1, 999, 1000, 4321, 9999 };
        for (i = 0; i < sizeof ms / sizeof *ms; i++) {
            bbf_audio_format w = AF(RAMP_RATE, 2, BBF_SAMPLE_S16);
            bbf_audio_buffer b;
            int64_t expect = ms[i] * RAMP_RATE / 1000;
            if (t->h->t->seek(r, TM(ms[i], 1, 1000)) || t->h->t->read_audio(r, &w, 16, &b)) { CHECK(t, 0, "ms seek %lld", (long long)ms[i]); continue; }
            CHECK(t, ramp_value((const int16_t *)b.planes[0]) == expect && b.time.pts == expect, "ms seek %lld: got %lld expected %lld",
                  (long long)ms[i], (long long)ramp_value((const int16_t *)b.planes[0]), (long long)expect);
            b.release(&b);
        }
    }
    /* (c) beyond end and negative */
    {
        bbf_audio_format w = AF(RAMP_RATE, 2, BBF_SAMPLE_S16);
        bbf_audio_buffer b;
        CHECK(t, t->h->t->seek(r, TM(RAMP_FRAMES, 1, RAMP_RATE)) == 0 && t->h->t->read_audio(r, &w, 16, &b) == BBF_E_NOT_FOUND, "seek to end -> EOS");
        CHECK(t, t->h->t->seek(r, TM(-5, 1, 1)) == 0 && t->h->t->read_audio(r, &w, 16, &b) == 0 && b.time.pts == 0, "negative -> start");
        if (b.release) b.release(&b);
    }
    t->h->t->close(r);
    if (off_by) { t->obs = 1; note(t, "OBS %lld/%u sample-unit seeks land off by up to %lld sample(s) (us rounding before trim)", (long long)off_by, (unsigned)(sizeof ns / sizeof *ns), (long long)worst); }
    return 1;
}

/* ==================================================================== Q07 format change keeps exact continuity */
static int q_reformat(test_ctx *t) {
    char p[1200], err[256];
    bbf_media_reader *r = NULL;
    bbf_audio_buffer b;
    bbf_audio_format s16 = AF(RAMP_RATE, 2, BBF_SAMPLE_S16), s32 = AF(RAMP_RATE, 2, BBF_SAMPLE_S32), s16p = AF(RAMP_RATE, 2, BBF_SAMPLE_S16P);
    int64_t next;
    fx(t, "ramp48k_s16.wav", p, sizeof p);
    if (!need(t, p)) return 0;
    if (t->h->t->open(t->h->m, p, 0, &r, err, sizeof err)) { CHECK(t, 0, "open"); return 1; }
    CHECK(t, t->h->t->read_audio(r, &s16, 12345, &b) == 0, "read s16");
    next = b.time.pts + b.frames;
    b.release(&b);
    if (t->h->t->read_audio(r, &s32, 1000, &b) == 0) {
        const int32_t *s = (const int32_t *)b.planes[0];
        int64_t v = (int64_t)(uint16_t)(s[0] >> 16) | ((int64_t)(s[1] >> 16) << 15);
        CHECK(t, b.time.pts == next && v == next, "s32 after s16: time %lld value %lld expected %lld", (long long)b.time.pts, (long long)v, (long long)next);
        next = b.time.pts + b.frames;
        b.release(&b);
    } else CHECK(t, 0, "read s32");
    if (t->h->t->read_audio(r, &s16p, 777, &b) == 0) {
        const int16_t *l = (const int16_t *)b.planes[0], *rr = (const int16_t *)b.planes[1];
        int64_t v0 = (int64_t)(uint16_t)l[0] | ((int64_t)rr[0] << 15), vl = (int64_t)(uint16_t)l[b.frames - 1] | ((int64_t)rr[b.frames - 1] << 15);
        CHECK(t, b.planes[1] != NULL && b.time.pts == next && v0 == next && vl == next + b.frames - 1, "s16p planar after s32: time %lld first %lld last %lld",
              (long long)b.time.pts, (long long)v0, (long long)vl);
        b.release(&b);
    } else CHECK(t, 0, "read s16p");
    t->h->t->close(r);
    return 1;
}

/* ==================================================================== Q08 resampling / downmix quality for ASR */
typedef struct sig { double amp, phase_lag, resid; int64_t n, first_pts; float peak; } sig;
static int pull_all_16k(test_ctx *t, const char *file, float **out, int64_t *n, int64_t *first_pts) {
    char err[256];
    bbf_media_reader *r = NULL;
    int64_t cap = 0, len = 0;
    float *buf = NULL;
    int rc;
    *out = NULL; *n = 0; *first_pts = 0;
    if (t->h->t->open(t->h->m, file, 0, &r, err, sizeof err)) return -1;
    for (;;) {
        bbf_audio_format w = AF(16000, 1, BBF_SAMPLE_F32);
        bbf_audio_buffer b;
        rc = t->h->t->read_audio(r, &w, BBF_ASR_PCM_MAX_PULL_FRAMES, &b);
        if (rc) break;
        if (len == 0) *first_pts = b.time.pts;
        if (len + b.frames > cap) { cap = (len + b.frames) * 2; buf = (float *)realloc(buf, (size_t)cap * sizeof(float)); }
        memcpy(buf + len, b.planes[0], b.frames * sizeof(float));
        len += b.frames;
        b.release(&b);
    }
    t->h->t->close(r);
    *out = buf; *n = len;
    return rc == BBF_E_NOT_FOUND ? 0 : rc;
}
/* least-squares fit of a*sin(2*pi*f*t) + b*cos(2*pi*f*t) over [i0, i1) */
static void fit_sine(const float *x, int64_t i0, int64_t i1, double f, double rate, double *amp, double *phase, double *resid) {
    double ss = 0, sc = 0, cc = 0, xs = 0, xc = 0, a, b, det, e = 0, en = 0;
    int64_t i;
    for (i = i0; i < i1; i++) {
        double w = 2 * QA_PI * f * (double)i / rate, s = sin(w), c = cos(w);
        ss += s * s; cc += c * c; sc += s * c; xs += x[i] * s; xc += x[i] * c;
    }
    det = ss * cc - sc * sc;
    a = (xs * cc - xc * sc) / det;
    b = (xc * ss - xs * sc) / det;
    for (i = i0; i < i1; i++) {
        double w = 2 * QA_PI * f * (double)i / rate, d = x[i] - (a * sin(w) + b * cos(w));
        e += d * d; en += (double)x[i] * x[i];
    }
    *amp = sqrt(a * a + b * b);
    *phase = atan2(b, a);              /* x ~ amp*sin(w + phase) */
    *resid = en > 0 ? sqrt(e / en) : 0;
}
static int q_resample(test_ctx *t) {
    char p[1200];
    float *x = NULL;
    int64_t n, fp, i;
    double amp, ph, res;
    int ran = 0;
    /* 44.1 kHz stereo f32 sine 440 Hz, amplitude 0.5, both channels in phase, phase 0 at t=0 */
    fx(t, "sine440_44k_f32.wav", p, sizeof p);
    if (qa_file_exists(p) && pull_all_16k(t, p, &x, &n, &fp) == 0) {
        double lag;
        ran = 1;
        CHECK(t, llabs(n - 160000) <= 2, "44.1k 10 s -> %lld frames at 16 kHz (expected 160000)", (long long)n);
        CHECK(t, fp == 0, "first pts %lld", (long long)fp);
        fit_sine(x, 1600, n - 1600, 440.0, 16000.0, &amp, &ph, &res);
        lag = -ph / (2 * QA_PI * 440.0) * 16000.0;   /* output delay in samples */
        CHECK(t, fabs(amp - 0.5) < 0.005, "amplitude %.4f (0.5)", amp);
        CHECK(t, fabs(lag) <= 1.0, "phase lag %.3f samples", lag);
        CHECK(t, res < 0.01, "residual %.4f", res);
        note(t, "440 Hz 44.1k->16k mono: amp %.4f lag %.3f smp residual %.5f", amp, lag, res);
        free(x); x = NULL;
    }
    /* antiphase stereo -> mono average must cancel */
    fx(t, "antiphase_48k_f32.wav", p, sizeof p);
    if (qa_file_exists(p) && pull_all_16k(t, p, &x, &n, &fp) == 0) {
        float pk = 0;
        ran = 1;
        for (i = 0; i < n; i++) if (fabsf(x[i]) > pk) pk = fabsf(x[i]);
        CHECK(t, pk < 1e-3f, "antiphase mono peak %f (downmix is not an average)", pk);
        note(t, "antiphase peak %.2e", pk);
        free(x); x = NULL;
    }
    /* near full scale in phase: averaging must not clip or attenuate */
    fx(t, "fullscale_48k_f32.wav", p, sizeof p);
    if (qa_file_exists(p) && pull_all_16k(t, p, &x, &n, &fp) == 0) {
        float pk = 0;
        ran = 1;
        for (i = 0; i < n; i++) if (fabsf(x[i]) > pk) pk = fabsf(x[i]);
        fit_sine(x, 1600, n - 1600, 1000.0, 16000.0, &amp, &ph, &res);
        CHECK(t, pk <= 1.0f && fabs(amp - 0.99) < 0.01, "full scale: peak %f amp %.4f", pk, amp);
        note(t, "full scale peak %.4f amp %.4f", pk, amp);
        free(x); x = NULL;
    }
    /* band edge: 7 kHz passes, 9.5 kHz (above the 8 kHz Nyquist) must be strongly attenuated */
    fx(t, "tones_48k_mono_f32.wav", p, sizeof p);
    if (qa_file_exists(p) && pull_all_16k(t, p, &x, &n, &fp) == 0) {
        double a7, a95, alias;
        ran = 1;
        fit_sine(x, 1600, n - 1600, 7000.0, 16000.0, &a7, &ph, &res);
        fit_sine(x, 1600, n - 1600, 16000.0 - 9500.0, 16000.0, &alias, &ph, &res);   /* 9.5 kHz folds to 6.5 kHz */
        a95 = alias;
        CHECK(t, a7 > 0.25 * 0.9, "7 kHz passband amplitude %.4f (0.25)", a7);
        note(t, "7 kHz amp %.4f; 9.5 kHz alias at 6.5 kHz %.5f (%.1f dB below 0.25)", a7, a95, 20 * log10(0.25 / (a95 > 1e-9 ? a95 : 1e-9)));
        CHECK(t, a95 < 0.25 * 0.1, "alias rejection < 20 dB (%.5f)", a95);
        free(x); x = NULL;
    }
    /* 5.1 AAC (bundle) -> mono: bounded, finite */
    bfx(t, "audio_51_aac.m4a", p, sizeof p);
    if (qa_file_exists(p) && pull_all_16k(t, p, &x, &n, &fp) == 0) {
        float pk = 0;
        int finite = 1;
        ran = 1;
        for (i = 0; i < n; i++) { if (!isfinite(x[i])) finite = 0; if (fabsf(x[i]) > pk) pk = fabsf(x[i]); }
        CHECK(t, finite && pk <= 1.0f && llabs(n - 48000) <= 400, "5.1 -> mono: frames %lld peak %f finite %d", (long long)n, pk, finite);
        free(x); x = NULL;
    }
    return ran;
}

/* ==================================================================== Q09 independent asr@1 pull source */
typedef struct pcm_ctx {
    const bbf_media_v1 *t; bbf_media_reader *r; volatile int *cancel;
    bbf_audio_buffer cur; uint32_t off; int have, eof; int64_t next_pts, discont, first_pts;
} pcm_ctx;
static int pcm_read(void *ctx, float *dst, uint32_t max_frames, uint32_t *got) {
    pcm_ctx *c = (pcm_ctx *)ctx;
    *got = 0;
    if (!dst || !max_frames || max_frames > BBF_ASR_PCM_MAX_PULL_FRAMES) return BBF_E_ARG;
    while (*got < max_frames) {
        uint32_t k;
        if (c->cancel && *c->cancel) { if (c->have) { c->cur.release(&c->cur); c->have = 0; } return BBF_CANCELLED; }
        if (!c->have) {
            bbf_audio_format w = AF(BBF_ASR_PCM_SAMPLE_RATE, BBF_ASR_PCM_CHANNELS, BBF_SAMPLE_F32);
            int rc;
            if (c->eof) break;
            rc = c->t->read_audio(c->r, &w, max_frames - *got, &c->cur);
            if (rc == BBF_E_NOT_FOUND) { c->eof = 1; break; }
            if (rc) return rc;
            if (c->first_pts == INT64_MIN) c->first_pts = c->cur.time.pts;
            else if (c->cur.time.pts != c->next_pts) c->discont++;
            c->next_pts = c->cur.time.pts + c->cur.frames;
            c->have = 1; c->off = 0;
        }
        k = c->cur.frames - c->off;
        if (k > max_frames - *got) k = max_frames - *got;
        memcpy(dst + *got, (const float *)c->cur.planes[0] + c->off, k * sizeof(float));
        *got += k; c->off += k;
        if (c->off == c->cur.frames) { c->cur.release(&c->cur); c->have = 0; }
    }
    return BBF_OK;
}
static int q_pcm_source(test_ctx *t) {
    char p[1200], err[256];
    bbf_media_reader *r = NULL;
    pcm_ctx c;
    bbf_pcm_source_v1 src;
    float *dst;
    int64_t total = 0, pulls = 0, maxlive = 0;
    double t0;
    int rc = 0;
    int64_t pb0, pbmax;
    bfx(t, "long_audio_aac.m4a", p, sizeof p);
    if (!need(t, p)) return 0;
    if (t->h->t->open(t->h->m, p, 0, &r, err, sizeof err)) { CHECK(t, 0, "open"); return 1; }
    memset(&c, 0, sizeof c);
    c.t = t->h->t; c.r = r; c.first_pts = INT64_MIN;
    memset(&src, 0, sizeof src);
    src.abi = BBF_INTEROP_ABI; src.size = sizeof src; src.total_frames = -1; src.start_us = 0; src.read = pcm_read; src.ctx = &c;
    dst = (float *)malloc(BBF_ASR_PCM_MAX_PULL_FRAMES * sizeof(float));
    qa_heap_trim();
    pb0 = qa_private_bytes(); pbmax = pb0;
    t0 = qa_now_ms();
    for (;;) {
        uint32_t got = 0;
        bbf_mod_resources rs;
        rc = src.read(src.ctx, dst, BBF_ASR_PCM_MAX_PULL_FRAMES, &got);
        if (rc || got == 0) break;
        total += got; pulls++;
        res_now(t, &rs);
        if ((int64_t)rs.bytes_reserved > maxlive) maxlive = (int64_t)rs.bytes_reserved;
        if (qa_private_bytes() > pbmax) pbmax = qa_private_bytes();
    }
    CHECK(t, rc == 0, "pull status %d", rc);
    CHECK(t, llabs(total - 600LL * 16000) <= 2048, "600 s -> %lld frames", (long long)total);
    CHECK(t, c.discont == 0, "%lld discontinuities in a continuous AAC stream", (long long)c.discont);
    CHECK(t, c.first_pts == 0, "first pts %lld", (long long)c.first_pts);
    CHECK(t, maxlive <= (int64_t)BBF_ASR_PCM_MAX_PULL_FRAMES * 4 * 2, "engine buffer bytes held between pulls %lld (> 2 pulls)", (long long)maxlive);
    CHECK(t, pbmax - pb0 < 64LL * 1024 * 1024, "private bytes growth %lld MiB", (long long)((pbmax - pb0) >> 20));
    note(t, "%lld frames, %lld pulls, %.0f ms, max engine bytes held %lld, private +%.1f MiB", (long long)total, (long long)pulls,
         qa_now_ms() - t0, (long long)maxlive, (pbmax - pb0) / 1048576.0);
    if (c.have) c.cur.release(&c.cur);
    t->h->t->close(r);
    free(dst);
    CHECK(t, aw(t) == 0, "active_work %d", aw(t));
    return 1;
}

/* ==================================================================== Q10 timestamp gaps / start offset */
static int gap_case(test_ctx *t, const char *name, double total_s, double gap_at, double gap_len, int expect_fill) {
    char p[1200];
    float *x = NULL;
    int64_t n, fp, i, lo, hi;
    char err[256];
    bbf_media_reader *r = NULL;
    int64_t next = INT64_MIN, disc = 0, jump = 0;
    fx(t, name, p, sizeof p);
    if (!qa_file_exists(p)) { note(t, "skip %s", name); return 0; }
    if (pull_all_16k(t, p, &x, &n, &fp)) { CHECK(t, 0, "%s pull", name); return 1; }
    /* time-field discontinuities */
    if (t->h->t->open(t->h->m, p, 0, &r, err, sizeof err) == 0) {
        for (;;) {
            bbf_audio_format w = AF(16000, 1, BBF_SAMPLE_F32);
            bbf_audio_buffer b;
            if (t->h->t->read_audio(r, &w, 4000, &b)) break;
            if (next != INT64_MIN && b.time.pts != next) { disc++; jump += b.time.pts - next; }
            next = b.time.pts + b.frames;
            b.release(&b);
        }
        t->h->t->close(r);
    }
    if (expect_fill) {
        CHECK(t, llabs(n - (int64_t)(total_s * 16000)) <= 400, "%s: %lld frames, expected %lld (gap filled)", name, (long long)n, (long long)(total_s * 16000));
        CHECK(t, disc == 0, "%s: %lld time discontinuities", name, (long long)disc);
        if (gap_len >= 0.1) {
            float pk = 0;
            lo = (int64_t)((gap_at + 0.03) * 16000); hi = (int64_t)((gap_at + gap_len - 0.03) * 16000);
            for (i = lo; i < hi && i < n; i++) if (fabsf(x[i]) > pk) pk = fabsf(x[i]);
            CHECK(t, pk < 1e-3f, "%s: gap not silent (%f)", name, pk);
        }
        note(t, "%s: %lld frames, %lld discontinuities", name, (long long)n, (long long)disc);
    } else {
        /* not filled by design (> 10 s): then the time field must jump so that time == media time */
        double end_s = next == INT64_MIN ? 0 : (double)next / 16000.0;
        CHECK(t, fabs(end_s - total_s) <= 0.1, "%s: time field ends at %.2f s but the media ends at %.2f s (gap of %.1f s neither filled nor "
              "reflected in bbf_audio_buffer.time: %lld discontinuities)", name, end_s, total_s, gap_len, (long long)disc);
        note(t, "%s: %lld frames delivered, time-field end %.2f s, media end %.1f s, %lld discontinuities", name, (long long)n, end_s, total_s, (long long)disc);
        if (t->h->t->open(t->h->m, p, 0, &r, err, sizeof err) == 0) {   /* after a seek past the gap the time is re-based */
            bbf_audio_format w = AF(16000, 1, BBF_SAMPLE_F32);
            bbf_audio_buffer b;
            if (t->h->t->seek(r, TM(17, 1, 1)) == 0 && t->h->t->read_audio(r, &w, 160, &b) == 0) {
                /* QA02 correction: QA01 printed "(sequential reading reports 17 - gap s)" here, a value COMPUTED from the gap
                 * length, not measured. Sequential-vs-seek agreement is measured by the QA02 delta check DA1 (index ramp). */
                note(t, "%s: after seek(17 s) time = %.3f s", name, b.time.pts / 16000.0);
                (void)gap_len;
                b.release(&b);
            }
            t->h->t->close(r);
        }
    }
    free(x);
    return 1;
}
static int q_gaps(test_ctx *t) {
    int ran = 0;
    ran |= gap_case(t, "gap_15ms.mkv", 3.0, 1.0, 0.015, 1);
    ran |= gap_case(t, "gap_300ms.mkv", 3.0, 1.0, 0.3, 1);
    ran |= gap_case(t, "gap_12s.mkv", 20.0, 4.0, 12.0, 0);
    {   /* audio starting 0.5 s after the video */
        char p[1200], err[256];
        bbf_media_reader *r = NULL;
        fx(t, "av_offset.mp4", p, sizeof p);
        if (qa_file_exists(p) && t->h->t->open(t->h->m, p, 0, &r, err, sizeof err) == 0) {
            bbf_audio_format w = AF(16000, 1, BBF_SAMPLE_F32);
            bbf_audio_buffer b;
            ran = 1;
            if (t->h->t->read_audio(r, &w, 1600, &b) == 0) {
                CHECK(t, llabs(b.time.pts - 8000) <= 400, "audio offset: first pts %lld (expected ~8000 = 0.5 s)", (long long)b.time.pts);
                note(t, "audio offset first pts %lld (start_us must come from it; reference adapter hard-codes 0)", (long long)b.time.pts);
                b.release(&b);
            } else CHECK(t, 0, "read");
            t->h->t->close(r);
        }
    }
    return ran;
}

/* ==================================================================== Q11 CFR frame identity and timing */
static int decode_all_idx(test_ctx *t, const char *file, int fmt, int *idx, double *sec, int64_t *dur, int cap, int *n, int *status) {
    char err[256];
    bbf_media_reader *r = NULL;
    int rc;
    *n = 0;
    if ((rc = t->h->t->open(t->h->m, file, 0, &r, err, sizeof err))) { *status = rc; return rc; }
    for (;;) {
        bbf_video_frame f;
        rc = t->h->t->read_video(r, fmt, &f);
        if (rc) break;
        if (*n < cap) { idx[*n] = luma_index(&f); sec[*n] = frame_sec(&f); if (dur) dur[*n] = f.duration.pts; }
        (*n)++;
        f.release(&f);
    }
    *status = rc;
    t->h->t->close(r);
    return 0;
}
static int q_cfr(test_ctx *t) {
    static const char *files[] = { "luma_cfr25.mp4", "luma_cfr25.mkv", "luma_hevc.mp4", "luma_hevc_ra.mp4", "luma_bframes_x264.mp4", "luma_hevc_opengop_x265.mp4" };
    size_t k;
    int ran = 0;
    for (k = 0; k < 6; k++) {
        char p[1200];
        int idx[256], n, st, i, bad = 0, tbad = 0;
        double sec[256];
        int64_t dur[256];
        fx(t, files[k], p, sizeof p);
        if (!qa_file_exists(p)) { note(t, "skip %s", files[k]); continue; }
        ran = 1;
        decode_all_idx(t, p, k >= 2 ? BBF_PIX_I420 : BBF_PIX_NV12, idx, sec, dur, 256, &n, &st);
        CHECK(t, st == BBF_E_NOT_FOUND, "%s end status %d", files[k], st);
        CHECK(t, n == LUMA_FRAMES, "%s %d frames (expected %d)", files[k], n, LUMA_FRAMES);
        for (i = 0; i < n && i < 256; i++) {
            if (idx[i] != i) { if (bad < 3) note(t, "%s frame %d carries index %d", files[k], i, idx[i]); bad++; }
            if (fabs(sec[i] - (double)i / LUMA_FPS) > 0.0005) { if (tbad < 3) note(t, "%s frame %d at %.6f s", files[k], i, sec[i]); tbad++; }
        }
        CHECK(t, bad == 0, "%s: %d frames out of order/duplicated/missing", files[k], bad);
        CHECK(t, tbad == 0, "%s: %d frames with a wrong time", files[k], tbad);
        note(t, "%s: %d frames in order, exact times, duration[1]=%lld", files[k], n, (long long)(n > 1 ? dur[1] : -1));
    }
    return ran;
}

/* ==================================================================== Q12 video seek boundaries */
static int seek_idx(test_ctx *t, bbf_media_reader *r, bbf_time tt, int fmt, int *idx, double *sec) {
    bbf_video_frame f;
    int rc = t->h->t->seek(r, tt);
    if (rc) return rc;
    rc = t->h->t->read_video(r, fmt, &f);
    if (rc) return rc;
    *idx = luma_index(&f); *sec = frame_sec(&f);
    f.release(&f);
    return 0;
}
static int q_vseek(test_ctx *t) {
    static const char *files[] = { "luma_cfr25.mp4", "luma_hevc.mp4", "luma_cfr25.mkv", "luma_hevc_ra.mp4", "luma_bframes_x264.mp4", "luma_hevc_opengop_x265.mp4" };
    size_t k;
    int ran = 0;
    for (k = 0; k < 6; k++) {
        char p[1200], err[256];
        bbf_media_reader *r = NULL;
        int n, idx, rc, rounding = 0;
        double sec;
        fx(t, files[k], p, sizeof p);
        if (!qa_file_exists(p)) continue;
        ran = 1;
        if (t->h->t->open(t->h->m, p, 0, &r, err, sizeof err)) { CHECK(t, 0, "open %s", files[k]); continue; }
        /* exact frame times, mid-frame times, just before a frame, GOP boundaries, backwards */
        {
            static const int targets[] = { 0, 1, 24, 25, 26, 49, 50, 77, 99, 3, 60, 24 };
            size_t i;
            for (i = 0; i < sizeof targets / sizeof *targets; i++) {
                n = targets[i];
                rc = seek_idx(t, r, TM(n, 1, LUMA_FPS), BBF_PIX_NV12, &idx, &sec);
                CHECK(t, rc == 0 && idx == n, "%s seek {%d,1/25} -> idx %d rc %d", files[k], n, idx, rc);
                rc = seek_idx(t, r, TM(2 * n + 1, 1, 2 * LUMA_FPS), BBF_PIX_NV12, &idx, &sec);   /* mid frame */
                CHECK(t, rc == 0 && idx == n, "%s seek mid %d.5 -> idx %d", files[k], n, idx);
                if (n > 0) {
                    rc = seek_idx(t, r, TM((int64_t)n * 40000 - 1, 1, 1000000), BBF_PIX_NV12, &idx, &sec);   /* 1 us before */
                    if (rc == 0 && idx == n) rounding++;   /* target rounded onto the next tick: sub-tick imprecision */
                    else CHECK(t, rc == 0 && idx == n - 1, "%s seek 1us before %d -> idx %d", files[k], n, idx);
                }
            }
        }
        /* sequential continuation after a seek */
        if (seek_idx(t, r, TM(37, 1, LUMA_FPS), BBF_PIX_I420, &idx, &sec) == 0) {
            bbf_video_frame f;
            int i, ok = 1;
            for (i = 38; i < 45; i++) {
                if (t->h->t->read_video(r, BBF_PIX_I420, &f)) { ok = 0; break; }
                if (luma_index(&f) != i) ok = 0;
                f.release(&f);
            }
            CHECK(t, ok, "%s sequential continuation after seek", files[k]);
        }
        /* boundaries */
        {
            bbf_video_frame f;
            rc = seek_idx(t, r, TM(-3, 1, 1), BBF_PIX_NV12, &idx, &sec);
            CHECK(t, rc == 0 && idx == 0, "%s negative -> frame 0 (%d)", files[k], idx);
            rc = seek_idx(t, r, TM(LUMA_FRAMES - 1, 1, LUMA_FPS), BBF_PIX_NV12, &idx, &sec);
            CHECK(t, rc == 0 && idx == LUMA_FRAMES - 1, "%s last frame (%d)", files[k], idx);
            CHECK(t, t->h->t->read_video(r, BBF_PIX_NV12, &f) == BBF_E_NOT_FOUND, "%s EOS after last", files[k]);
            CHECK(t, t->h->t->seek(r, TM(LUMA_FRAMES, 1, LUMA_FPS)) == 0 && t->h->t->read_video(r, BBF_PIX_NV12, &f) == BBF_E_NOT_FOUND, "%s seek to duration -> EOS", files[k]);
            CHECK(t, t->h->t->seek(r, TM(3600, 1, 1)) == 0 && t->h->t->read_video(r, BBF_PIX_NV12, &f) == BBF_E_NOT_FOUND, "%s far beyond -> EOS", files[k]);
            rc = seek_idx(t, r, TM(10, 1, LUMA_FPS), BBF_PIX_NV12, &idx, &sec);
            CHECK(t, rc == 0 && idx == 10, "%s seek back after EOS (%d)", files[k], idx);
        }
        if (rounding) { t->obs = 1; note(t, "OBS %s: %d/11 targets 1 us before a frame selected that frame (target rounded to the nearest time-base tick)", files[k], rounding); }
        t->h->t->close(r);
    }
    /* every frame of the reordering / open-GOP fixtures */
    {
        static const char *rf[] = { "luma_hevc_ra.mp4", "luma_bframes_x264.mp4", "luma_hevc_opengop_x265.mp4", "luma_hevc.mp4" };
        size_t q;
        for (q = 0; q < 4; q++) {
            char p[1200], err[256];
            bbf_media_reader *r = NULL;
            int nfr, idx, wrong = 0;
            double sec;
            char list[200] = "";
            fx(t, rf[q], p, sizeof p);
            if (!qa_file_exists(p) || t->h->t->open(t->h->m, p, 0, &r, err, sizeof err)) continue;
            for (nfr = 0; nfr < LUMA_FRAMES; nfr++)
                if (seek_idx(t, r, TM(nfr, 1, LUMA_FPS), BBF_PIX_I420, &idx, &sec) || idx != nfr) {
                    size_t l = strlen(list);
                    wrong++;
                    if (l < 150) snprintf(list + l, sizeof list - l, "%s%d->%d", l ? "," : "", nfr, idx);
                }
            CHECK(t, wrong == 0, "%s: %d/100 exact-frame seeks return another frame (%s)", rf[q], wrong, list);
            if (!wrong) note(t, "%s: 100/100 exact-frame seeks correct", rf[q]);
            t->h->t->close(r);
        }
    }
    /* time base finer than 1 us: 29.97 fps in a 3 MHz track */
    {
        char p[1200], err[256];
        bbf_media_reader *r = NULL;
        fx(t, "hts_luma.mp4", p, sizeof p);
        if (qa_file_exists(p) && t->h->t->open(t->h->m, p, 0, &r, err, sizeof err) == 0) {
            int i, wrong = 0, idx;
            double sec;
            ran = 1;
            for (i = 1; i < HTS_FRAMES; i += 7) {
                int64_t pts = (int64_t)i * HTS_NUM * (HTS_TIMESCALE / HTS_DEN);   /* exact frame pts in the track time base */
                if (seek_idx(t, r, TM(pts, 1, HTS_TIMESCALE), BBF_PIX_NV12, &idx, &sec) || idx != i) {
                    wrong++;
                    if (wrong <= 3) note(t, "hts seek to exact pts of frame %d -> frame %d", i, idx);
                }
            }
            if (wrong) { t->obs = 1; note(t, "OBS %d/%d exact-pts seeks in a 3 MHz time base select the previous frame (us rounding)", wrong, (HTS_FRAMES + 6) / 7); }
            else note(t, "3 MHz time base: exact-pts seeks correct");
            t->h->t->close(r);
        }
    }
    return ran;
}

/* ==================================================================== Q13 VFR timing */
static int q_vfr(test_ctx *t) {
    static const char *files[] = { "vfr_luma.mp4", "vfr_luma.mkv" };
    size_t k;
    int ran = 0;
    for (k = 0; k < 2; k++) {
        char p[1200], err[256];
        int idx[128], n, st, i, bad = 0;
        double sec[128];
        int64_t dur[128];
        bbf_media_reader *r = NULL;
        fx(t, files[k], p, sizeof p);
        if (!qa_file_exists(p)) continue;
        ran = 1;
        decode_all_idx(t, p, BBF_PIX_NV12, idx, sec, dur, 128, &n, &st);
        CHECK(t, n == VFR_FRAMES && st == BBF_E_NOT_FOUND, "%s %d frames status %d", files[k], n, st);
        for (i = 0; i < n && i < 128; i++)
            if (idx[i] != i || fabs(sec[i] * 1000 - vfr_ms(i)) > 0.6) { if (bad < 3) note(t, "%s frame %d idx %d at %.3f ms (expected %d)", files[k], i, idx[i], sec[i] * 1000, vfr_ms(i)); bad++; }
        CHECK(t, bad == 0, "%s %d frames with wrong identity/time", files[k], bad);
        if (t->h->t->open(t->h->m, p, 0, &r, err, sizeof err) == 0) {
            /* seek into the long 120 ms intervals and the boundaries between regimes */
            static const int ms[] = { 0, 790, 800, 801, 919, 920, 1999, 2000, 2010, 1500, 39, 40 };
            size_t j;
            for (j = 0; j < sizeof ms / sizeof *ms; j++) {
                int expect = 0, got = -1;
                double s;
                for (i = 0; i < VFR_FRAMES; i++) if (vfr_ms(i) <= ms[j]) expect = i;
                if (seek_idx(t, r, TM(ms[j], 1, 1000), BBF_PIX_NV12, &got, &s) || got != expect)
                    CHECK(t, 0, "%s seek %d ms -> frame %d expected %d", files[k], ms[j], got, expect);
            }
            t->h->t->close(r);
        }
        note(t, "%s: %d frames, identities and times exact", files[k], n);
    }
    return ran;
}

/* ==================================================================== Q14 pixel formats and colour conversion */
static void yuv_to_rgb(int Y, int U, int V, int bt709, int full, double rgb[3]) {
    double kr = bt709 ? 0.2126 : 0.299, kb = bt709 ? 0.0722 : 0.114, kg = 1 - kr - kb;
    double y = full ? Y / 255.0 : (Y - 16) / 219.0, u = full ? (U - 128) / 255.0 : (U - 128) / 224.0, v = full ? (V - 128) / 255.0 : (V - 128) / 224.0;
    double r = y + 2 * (1 - kr) * v, b = y + 2 * (1 - kb) * u, g = (y - kr * r - kb * b) / kg;
    rgb[0] = r * 255; rgb[1] = g * 255; rgb[2] = b * 255;
    { int i; for (i = 0; i < 3; i++) rgb[i] = rgb[i] < 0 ? 0 : rgb[i] > 255 ? 255 : rgb[i]; }
}
static int q_pixfmt(test_ctx *t) {
    static const struct { const char *file; int h; } F[] = { { "colour_bars_360.mp4", 360 }, { "colour_bars_720.mp4", 720 } };
    size_t k;
    int ran = 0;
    for (k = 0; k < 2; k++) {
        char p[1200], err[256], mat[32] = "unknown", rng[32] = "unknown";
        char *j = NULL;
        bbf_media_reader *r = NULL;
        bbf_video_frame fi, fb, fr, fn, fp;
        int bt709, full, ok;
        fx(t, F[k].file, p, sizeof p);
        if (!qa_file_exists(p)) continue;
        ran = 1;
        if (t->h->t->probe(t->h->m, p, &j, err, sizeof err) == 0) { jstrv(j, "\"matrix\"", mat, sizeof mat); jstrv(j, "\"range\"", rng, sizeof rng); t->h->t->free_mem(j); }
        bt709 = !strcmp(mat, "bt709") || (strcmp(mat, "bt601") && F[k].h >= 720);
        full = !strcmp(rng, "full");
        if (t->h->t->open(t->h->m, p, 0, &r, err, sizeof err)) { CHECK(t, 0, "open"); continue; }
        ok = t->h->t->read_video(r, BBF_PIX_I420, &fi) == 0;
        t->h->t->seek(r, TM(0, 1, 1)); ok &= t->h->t->read_video(r, BBF_PIX_BGRA8_PREMUL, &fb) == 0;
        t->h->t->seek(r, TM(0, 1, 1)); ok &= t->h->t->read_video(r, BBF_PIX_RGBA8, &fr) == 0;
        t->h->t->seek(r, TM(0, 1, 1)); ok &= t->h->t->read_video(r, BBF_PIX_NV12, &fn) == 0;
        t->h->t->seek(r, TM(0, 1, 1)); ok &= t->h->t->read_video(r, BBF_PIX_P010, &fp) == 0;
        CHECK(t, ok, "%s: all formats decode", F[k].file);
        if (ok) {
            int bar, worst = 0, aworst = 255, nvbad = 0, pbad = 0;
            CHECK(t, fi.width == fb.width && fb.width == fn.width && fn.width == fp.width && fi.height == fp.height, "dimensions agree");
            CHECK(t, fb.strides[0] >= fb.width * 4 && fn.strides[0] >= fn.width && fn.strides[1] >= fn.width && fp.strides[0] >= fp.width * 2, "strides >= rows");
            CHECK(t, fi.planes[1] && fi.planes[2] && fn.planes[1] && !fn.planes[2] && fp.planes[1] && !fb.planes[1], "plane pointers");
            for (bar = 0; bar < 8; bar++) {   /* centre of each of 8 vertical bars */
                int x = fi.width * (2 * bar + 1) / 16, y = fi.height / 2, c;
                int Y = fi.planes[0][(size_t)y * fi.strides[0] + x];
                int U = fi.planes[1][(size_t)(y / 2) * fi.strides[1] + x / 2], V = fi.planes[2][(size_t)(y / 2) * fi.strides[2] + x / 2];
                const uint8_t *bg = fb.planes[0] + (size_t)y * fb.strides[0] + (size_t)x * 4;
                const uint8_t *rg = fr.planes[0] + (size_t)y * fr.strides[0] + (size_t)x * 4;
                const uint8_t *nuv = fn.planes[1] + (size_t)(y / 2) * fn.strides[1] + (size_t)(x / 2) * 2;
                uint16_t pY = ((const uint16_t *)(fp.planes[0] + (size_t)y * fp.strides[0]))[x];
                double e[3];
                yuv_to_rgb(Y, U, V, bt709, full, e);
                for (c = 0; c < 3; c++) {
                    int d1 = abs((int)bg[2 - c] - (int)floor(e[c] + 0.5)), d2 = abs((int)rg[c] - (int)floor(e[c] + 0.5));
                    if (d1 > worst) worst = d1;
                    if (d2 > worst) worst = d2;
                }
                if (bg[3] < aworst) aworst = bg[3];
                if (rg[3] < aworst) aworst = rg[3];
                if (fn.planes[0][(size_t)y * fn.strides[0] + x] != Y || abs(nuv[0] - U) > 1 || abs(nuv[1] - V) > 1) nvbad++;
                if (abs((int)(pY >> 8) - Y) > 1) pbad++;
                if (bar == 0) note(t, "P010 word for Y=%d: 0x%04x", Y, pY);
            }
            CHECK(t, worst <= 4, "%s: RGB deviation %d (matrix %s range %s, expected %s)", F[k].file, worst, mat, rng, bt709 ? "BT.709" : "BT.601");
            CHECK(t, aworst == 255, "alpha %d", aworst);
            CHECK(t, nvbad == 0, "NV12 differs from I420 at %d bars", nvbad);
            CHECK(t, pbad == 0, "P010 10-bit value differs from 8-bit source at %d bars", pbad);
            note(t, "%s %dx%d matrix=%s range=%s -> %s, max RGB dev %d", F[k].file, fi.width, fi.height, mat, rng, bt709 ? "709" : "601", worst);
        }
        if (fi.release) fi.release(&fi);
        if (fb.release) fb.release(&fb);
        if (fr.release) fr.release(&fr);
        if (fn.release) fn.release(&fn);
        if (fp.release) fp.release(&fp);
        t->h->t->close(r);
    }
    {   /* odd dimensions (VP9 321x181) in every format, with and without rotation */
        char p[1200], err[256];
        bbf_media_reader *r = NULL;
        fx(t, "odd321x181_vp9.webm", p, sizeof p);
        if (qa_file_exists(p) && t->h->t->open(t->h->m, p, 0, &r, err, sizeof err) == 0) {
            int f;
            ran = 1;
            for (f = 1; f <= 6; f++) {
                bbf_video_frame v;
                t->h->t->seek(r, TM(0, 1, 1));
                if (t->h->t->read_video(r, f, &v)) { CHECK(t, 0, "odd: format %d", f); continue; }
                CHECK(t, v.width == 321 && v.height == 181 && v.pixel_format == f, "odd: format %d -> %dx%d", f, v.width, v.height);
                v.release(&v);
            }
            t->h->t->close(r);
        }
    }
    return ran;
}

/* ==================================================================== Q15 rotation */
/* fixture: grey 320x180 frame with a red block in the top-left corner (stored orientation) */
static int red_at(const bbf_video_frame *f, int cx, int cy) {   /* BGRA sample at a corner region centre */
    const uint8_t *px = f->planes[0] + (size_t)cy * f->strides[0] + (size_t)cx * 4;
    return px[2] > 150 && px[1] < 90 && px[0] < 90;
}
static int q_rotation(test_ctx *t) {
    static const int rots[] = { 90, 180, 270 };
    size_t k;
    int ran = 0;
    for (k = 0; k < 3; k++) {
        char p[1200], name[64], err[256];
        bbf_media_reader *r = NULL;
        bbf_video_frame f;
        snprintf(name, sizeof name, "rot%d.mp4", rots[k]);
        fx(t, name, p, sizeof p);
        if (!qa_file_exists(p)) continue;
        ran = 1;
        /* applied */
        if (t->h->t->open(t->h->m, p, 1, &r, err, sizeof err) == 0) {
            if (t->h->t->read_video(r, BBF_PIX_BGRA8_PREMUL, &f) == 0) {
                int W = f.width, H = f.height, tl, tr, bl, br;
                int ex = rots[k] == 180 ? 320 : 180, ey = rots[k] == 180 ? 180 : 320;
                tl = red_at(&f, 10, 10); tr = red_at(&f, W - 10, 10); bl = red_at(&f, 10, H - 10); br = red_at(&f, W - 10, H - 10);
                CHECK(t, W == ex && H == ey, "%s applied dims %dx%d", name, W, H);
                CHECK(t, f.rotation == rots[k], "%s rotation field %d", name, f.rotation);
                /* clockwise: TL -> TR (90), BR (180), BL (270) */
                CHECK(t, (rots[k] == 90 && tr && !tl && !bl && !br) || (rots[k] == 180 && br && !tl && !tr && !bl) ||
                         (rots[k] == 270 && bl && !tl && !tr && !br), "%s marker corner tl%d tr%d bl%d br%d", name, tl, tr, bl, br);
                f.release(&f);
            } else CHECK(t, 0, "%s read", name);
            {   /* NV12 / I420 / P010 rotated dims */
                int fmt;
                for (fmt = BBF_PIX_NV12; fmt <= BBF_PIX_P010; fmt++) {
                    t->h->t->seek(r, TM(0, 1, 1));
                    if (t->h->t->read_video(r, fmt, &f) == 0) {
                        CHECK(t, f.width == (rots[k] == 180 ? 320 : 180) && f.height == (rots[k] == 180 ? 180 : 320), "%s fmt %d dims %dx%d", name, fmt, f.width, f.height);
                        f.release(&f);
                    } else CHECK(t, 0, "%s fmt %d read", name, fmt);
                }
            }
            t->h->t->close(r);
        }
        /* not applied: stored orientation, rotation still reported */
        if (t->h->t->open(t->h->m, p, 0, &r, err, sizeof err) == 0) {
            if (t->h->t->read_video(r, BBF_PIX_BGRA8_PREMUL, &f) == 0) {
                CHECK(t, f.width == 320 && f.height == 180 && f.rotation == rots[k] && red_at(&f, 10, 10), "%s raw: %dx%d rot %d", name, f.width, f.height, f.rotation);
                f.release(&f);
            }
            t->h->t->close(r);
        }
    }
    {   /* odd dimensions rotated 90 */
        char p[1200], err[256];
        bbf_media_reader *r = NULL;
        fx(t, "odd_rot90_vp9.mp4", p, sizeof p);
        if (qa_file_exists(p) && t->h->t->open(t->h->m, p, 1, &r, err, sizeof err) == 0) {
            int fmt;
            for (fmt = 1; fmt <= 6; fmt++) {
                bbf_video_frame f;
                t->h->t->seek(r, TM(0, 1, 1));
                if (t->h->t->read_video(r, fmt, &f) == 0) {
                    CHECK(t, f.width == 181 && f.height == 321, "odd rot90 fmt %d dims %dx%d", fmt, f.width, f.height);
                    f.release(&f);
                } else CHECK(t, 0, "odd rot90 fmt %d", fmt);
            }
            t->h->t->close(r);
        }
    }
    return ran;
}

/* ==================================================================== Q16 audio-only / video-only */
static int q_onlys(test_ctx *t) {
    char p[1200], err[256];
    bbf_media_reader *r = NULL;
    bbf_audio_buffer b;
    bbf_video_frame f;
    bbf_audio_format w = AF(16000, 1, BBF_SAMPLE_F32);
    int ran = 0;
    fx(t, "luma_cfr25.mp4", p, sizeof p);
    if (qa_file_exists(p) && t->h->t->open(t->h->m, p, 0, &r, err, sizeof err) == 0) {
        ran = 1;
        CHECK(t, t->h->t->read_audio(r, &w, 100, &b) == BBF_E_UNAVAILABLE, "video-only read_audio -> UNAVAILABLE");
        CHECK(t, t->h->t->read_video(r, BBF_PIX_NV12, &f) == 0, "video-only read_video");
        if (f.release) f.release(&f);
        t->h->t->close(r);
    }
    fx(t, "ramp48k_s16.wav", p, sizeof p);
    if (qa_file_exists(p) && t->h->t->open(t->h->m, p, 0, &r, err, sizeof err) == 0) {
        ran = 1;
        CHECK(t, t->h->t->read_video(r, BBF_PIX_NV12, &f) == BBF_E_UNAVAILABLE, "audio-only read_video -> UNAVAILABLE");
        CHECK(t, t->h->t->read_audio(r, &w, 100, &b) == 0, "audio-only read_audio");
        if (b.release) b.release(&b);
        t->h->t->close(r);
    }
    return ran;
}

/* ==================================================================== Q17 damaged inputs (curated) */
static int drain_reader(test_ctx *t, bbf_media_reader *r, int *vst, int *ast, int *nv, int64_t *na) {
    int i;
    *nv = 0; *na = 0; *vst = *ast = 0;
    for (i = 0; i < 100000; i++) {
        bbf_video_frame f;
        int rc = t->h->t->read_video(r, BBF_PIX_NV12, &f);
        if (rc) { *vst = rc; break; }
        (*nv)++;
        f.release(&f);
    }
    for (i = 0; i < 100000; i++) {
        bbf_audio_format w = AF(16000, 1, BBF_SAMPLE_F32);
        bbf_audio_buffer b;
        int rc = t->h->t->read_audio(r, &w, 16000, &b);
        if (rc) { *ast = rc; break; }
        *na += b.frames;
        b.release(&b);
    }
    return 0;
}
static int q_damaged(test_ctx *t) {
    static const char *files[] = { "trunc_5.mp4", "trunc_mid.mp4", "trunc_95.mp4", "nofs_trunc_95.mp4", "zeroed_mid.mp4", "moov_garbled.mp4",
                                   "trunc_mid.mkv", "trunc_mid.webm", "trunc_mid.wav", "header_only.wav", "garbage.bin" };
    size_t k;
    int ran = 0;
    for (k = 0; k < sizeof files / sizeof *files; k++) {
        char p[1200], err[512] = "";
        bbf_media_reader *r = NULL;
        char *j = NULL;
        int prc, orc, vst = 0, ast = 0, nv = 0;
        int64_t na = 0;
        double t0;
        fx(t, files[k], p, sizeof p);
        if (!qa_file_exists(p)) continue;
        ran = 1;
        t0 = qa_now_ms();
        prc = t->h->t->probe(t->h->m, p, &j, err, sizeof err);
        if (j) t->h->t->free_mem(j);
        CHECK(t, prc == 0 || prc == BBF_E_FORMAT || prc == BBF_E_UNSUPPORTED || prc == BBF_E_IO, "%s probe status %d", files[k], prc);
        orc = t->h->t->open(t->h->m, p, 0, &r, err, sizeof err);
        CHECK(t, orc == 0 || orc == BBF_E_FORMAT || orc == BBF_E_UNSUPPORTED || orc == BBF_E_IO, "%s open status %d", files[k], orc);
        if (orc == 0) {
            drain_reader(t, r, &vst, &ast, &nv, &na);
            CHECK(t, (vst == BBF_E_NOT_FOUND || vst == BBF_E_FORMAT || vst == BBF_E_IO || vst == BBF_E_UNAVAILABLE) &&
                     (ast == BBF_E_NOT_FOUND || ast == BBF_E_FORMAT || ast == BBF_E_IO || ast == BBF_E_UNAVAILABLE), "%s end statuses v%d a%d", files[k], vst, ast);
            t->h->t->close(r);
        }
        CHECK(t, qa_now_ms() - t0 < 10000, "%s took %.0f ms", files[k], qa_now_ms() - t0);
        note(t, "%s: probe %d open %d video %d frames(end %d) audio %lld(end %d)", files[k], prc, orc, nv, vst, (long long)na, ast);
    }
    CHECK(t, aw(t) == 0, "active_work %d", aw(t));
    return ran;
}

/* ==================================================================== Q18 ownership / lifetime / accounting */
static void rel_thread_audio(void *p) { bbf_audio_buffer *b = (bbf_audio_buffer *)p; b->release(b); }
static void rel_thread_video(void *p) { bbf_video_frame *f = (bbf_video_frame *)p; f->release(f); }
static uint64_t fnv(const uint8_t *p, size_t n, uint64_t h) { size_t i; for (i = 0; i < n; i++) { h ^= p[i]; h *= 1099511628211ULL; } return h; }
static uint64_t hash_frame(const bbf_video_frame *f) {
    int y;
    uint64_t h = 1469598103934665603ULL;
    for (y = 0; y < f->height; y++) h = fnv(f->planes[0] + (size_t)y * f->strides[0], (size_t)f->width * 4, h);
    return h;
}
static int q_ownership(test_ctx *t) {
    char p[1200], err[256];
    bbf_media_reader *r = NULL;
    bbf_audio_buffer a1, a2, acopy;
    bbf_video_frame v1, v2, vcopy;
    bbf_mod_resources rs;
    uint64_t hv, ha;
    int base = aw(t), w0;
    fx(t, "av_offset.mp4", p, sizeof p);
    if (!need(t, p)) return 0;
    CHECK(t, base == 0, "active_work at start %d", base);
    if (t->h->t->open(t->h->m, p, 0, &r, err, sizeof err)) { CHECK(t, 0, "open"); return 1; }
    CHECK(t, aw(t) == 1, "open reader counts 1 (%d)", aw(t));
    {
        bbf_audio_format w = AF(48000, 2, BBF_SAMPLE_F32P);
        CHECK(t, t->h->t->read_audio(r, &w, 4800, &a1) == 0, "audio 1");
        CHECK(t, t->h->t->read_audio(r, &w, 4800, &a2) == 0, "audio 2");
    }
    CHECK(t, t->h->t->read_video(r, BBF_PIX_BGRA8_PREMUL, &v1) == 0, "video 1");
    CHECK(t, t->h->t->read_video(r, BBF_PIX_I420, &v2) == 0, "video 2 (zero-copy candidate)");
    w0 = aw(t);
    CHECK(t, w0 == 5, "reader + 2 audio + 2 video = %d", w0);
    res_now(t, &rs);
    {
        int64_t expect = (int64_t)a1.frames * 2 * 4 + (int64_t)a2.frames * 2 * 4 + (int64_t)v1.height * v1.strides[0];
        CHECK(t, rs.open_handles == 5 && rs.worker_threads == 0 && rs.rendering == 0, "resources handles %d", rs.open_handles);
        CHECK(t, (int64_t)rs.bytes_reserved >= expect, "bytes_reserved %llu < payload %lld", (unsigned long long)rs.bytes_reserved, (long long)expect);
        note(t, "bytes_reserved %llu for >= %lld payload bytes", (unsigned long long)rs.bytes_reserved, (long long)expect);
    }
    hv = hash_frame(&v1);
    ha = fnv((const uint8_t *)a1.planes[1], a1.frames * 4, 1469598103934665603ULL);
    t->h->t->close(r);
    CHECK(t, aw(t) == 4, "after close: buffers keep active_work %d", aw(t));
    CHECK(t, hash_frame(&v1) == hv && fnv((const uint8_t *)a1.planes[1], a1.frames * 4, 1469598103934665603ULL) == ha, "contents unchanged after close");
    CHECK(t, host_unload(t->h) == BBF_E_BUSY, "host refuses unload with outstanding buffers");
    /* retain/release semantics on a struct copy, released from other threads */
    v1.retain(&v1); v1.retain(&v1);
    vcopy = v1;
    vcopy.release(&vcopy);            /* -> 2 refs */
    v1.release(&v1);                  /* -> 1 ref */
    CHECK(t, aw(t) == 4 && hash_frame(&v1) == hv, "frame alive while refs remain (%d)", aw(t));
    { qa_thread *th = qa_thread_start(rel_thread_video, &v1); qa_thread_join(th); }   /* last ref, other thread */
    CHECK(t, aw(t) == 3, "frame freed on last release (%d)", aw(t));
    acopy = a1;
    { qa_thread *th = qa_thread_start(rel_thread_audio, &acopy); qa_thread_join(th); }
    CHECK(t, aw(t) == 2, "audio released from a copy on another thread (%d)", aw(t));
    a2.release(&a2);
    a2.release(&a2);                  /* second release of the SAME struct: documented no-op */
    CHECK(t, aw(t) == 1, "double release of the same audio struct is a no-op (%d)", aw(t));
    v2.release(&v2);
    CHECK(t, aw(t) == 0, "all released (%d)", aw(t));
    res_now(t, &rs);
    CHECK(t, rs.open_handles == 0 && rs.bytes_reserved == 0, "resources back to zero (%d, %llu)", rs.open_handles, (unsigned long long)rs.bytes_reserved);
    /* destroy() while work is outstanding must not free the instance */
    if (t->h->t->open(t->h->m, p, 0, &r, err, sizeof err) == 0) {
        bbf_module_inst *m2 = NULL;
        bbf_host_api a;
        t->h->d->destroy(t->h->m);    /* host contract violation on purpose */
        host_api_init(&a, 1, 1);
        CHECK(t, t->h->d->create(&a, "", &m2, err, sizeof err) == BBF_E_STATE, "destroy with active work kept the instance");
        CHECK(t, t->h->t->read_video(r, BBF_PIX_NV12, &vcopy) == 0, "reader still usable after refused destroy");
        if (vcopy.release) vcopy.release(&vcopy);
        t->h->t->close(r);
        CHECK(t, aw(t) == 0, "active_work back to 0");
    }
    /* many retained 1080p frames: accounting matches and returns to 0 */
    bfx(t, "cfr_1080p_h264.mp4", p, sizeof p);
    if (qa_file_exists(p) && t->h->t->open(t->h->m, p, 0, &r, err, sizeof err) == 0) {
        static bbf_video_frame keep[60];
        int i, n = 0;
        int64_t sum = 0, pb0, pb1, pb2;
        qa_heap_trim();
        pb0 = qa_private_bytes();
        for (i = 0; i < 60; i++) { if (t->h->t->read_video(r, BBF_PIX_BGRA8_PREMUL, &keep[i])) break; sum += (int64_t)keep[i].height * keep[i].strides[0]; n++; }
        t->h->t->close(r);
        res_now(t, &rs);
        pb1 = qa_private_bytes();
        CHECK(t, n == 60 && aw(t) == 60 && (int64_t)rs.bytes_reserved >= sum, "60 retained frames: aw %d bytes %llu sum %lld", aw(t), (unsigned long long)rs.bytes_reserved, (long long)sum);
        for (i = 0; i < n; i++) keep[i].release(&keep[i]);
        qa_heap_trim();
        pb2 = qa_private_bytes();
        res_now(t, &rs);
        CHECK(t, aw(t) == 0 && rs.bytes_reserved == 0, "released: aw %d bytes %llu", aw(t), (unsigned long long)rs.bytes_reserved);
        note(t, "60x1080p BGRA retained after close: +%.0f MiB, after release %+.1f MiB", (pb1 - pb0) / 1048576.0, (pb2 - pb0) / 1048576.0);
    }
    return 1;
}

/* ==================================================================== Q19 cancellation */
typedef struct cw { test_ctx *t; const char *file; int video; volatile int started; volatile int done; int status; double t_end; int64_t units; bbf_media_reader *r; } cw;
static void cancel_worker(void *p) {
    cw *c = (cw *)p;
    char err[256];
    int rc;
    rc = c->t->h->t->open(c->t->h->m, c->file, 0, &c->r, err, sizeof err);
    if (rc) { c->status = rc; c->done = 1; c->t_end = qa_now_ms(); return; }
    c->started = 1;
    for (;;) {
        if (c->video) {
            bbf_video_frame f;
            rc = c->t->h->t->read_video(c->r, BBF_PIX_BGRA8_PREMUL, &f);
            if (rc) break;
            f.release(&f);
        } else {
            bbf_audio_format w = AF(16000, 1, BBF_SAMPLE_F32);
            bbf_audio_buffer b;
            rc = c->t->h->t->read_audio(c->r, &w, 1600, &b);
            if (rc) break;
            b.release(&b);
        }
        c->units++;
        if (c->video == 0 && c->units % 500 == 499) { c->t->h->t->seek(c->r, TM(0, 1, 1)); }   /* loop forever until cancelled */
        if (c->video == 1 && c->units % 100 == 99) { c->t->h->t->seek(c->r, TM(0, 1, 1)); }
    }
    c->t_end = qa_now_ms();
    c->status = rc;
    c->done = 1;
}
typedef struct pw { test_ctx *t; const char *file; volatile int done; int status; double t_end; } pw;
static void probe_worker(void *p) {
    pw *c = (pw *)p;
    char err[256];
    char *j = NULL;
    c->status = c->t->h->t->probe(c->t->h->m, c->file, &j, err, sizeof err);
    if (j) c->t->h->t->free_mem(j);
    c->t_end = qa_now_ms();
    c->done = 1;
}
static int q_cancel(test_ctx *t) {
    char pa[1200], pv[1200], pb[1200], err[256];
    cw ca, cv;
    qa_thread *ta, *tv;
    double tc;
    int i;
    bfx(t, "long_audio_aac.m4a", pa, sizeof pa);
    if (!need(t, pa)) return 0;
    memset(&ca, 0, sizeof ca); memset(&cv, 0, sizeof cv);
    (void)pv; (void)tv;
    ca.t = t; ca.file = pa;
    ta = qa_thread_start(cancel_worker, &ca);
    for (i = 0; i < 400 && !ca.started; i++) qa_sleep_ms(5);
    qa_sleep_ms(300);
    CHECK(t, aw(t) >= 1, "active_work counts the reader during work (%d)", aw(t));
    tc = qa_now_ms();
    t->h->d->cancel_all(t->h->m);
    qa_thread_join(ta);
    CHECK(t, ca.status == BBF_CANCELLED, "audio worker status %d", ca.status);
    CHECK(t, ca.t_end - tc <= 250, "latency audio %.1f ms (<= 250)", ca.t_end - tc);
    note(t, "audio cancel latency %.1f ms after %lld reads (video cancellation: separate processes cancel_read/cancel_seek)", ca.t_end - tc, (long long)ca.units);
    /* a cancelled reader stays cancelled; a new reader works */
    if (ca.r) {
        bbf_audio_format w = AF(16000, 1, BBF_SAMPLE_F32);
        bbf_audio_buffer b;
        bbf_media_reader *r2 = NULL;
        CHECK(t, t->h->t->read_audio(ca.r, &w, 100, &b) == BBF_CANCELLED, "old reader stays cancelled");
        CHECK(t, t->h->t->seek(ca.r, TM(0, 1, 1)) == BBF_CANCELLED, "old reader seek cancelled");
        t->h->t->close(ca.r);
        CHECK(t, t->h->t->open(t->h->m, pa, 0, &r2, err, sizeof err) == 0 && t->h->t->read_audio(r2, &w, 100, &b) == 0, "new reader after cancel works");
        if (b.release) b.release(&b);
        if (r2) t->h->t->close(r2);
    }
    if (cv.r) t->h->t->close(cv.r);
    CHECK(t, aw(t) == 0, "active_work after cancellation %d", aw(t));
    /* probe cancel during the full-file fingerprint of a large file */
    fx(t, "big_600s.wav", pb, sizeof pb);
    if (qa_file_exists(pb)) {
        pw c;
        qa_thread *th;
        double t1;
        memset(&c, 0, sizeof c);
        c.t = t; c.file = pb;
        t1 = qa_now_ms();
        th = qa_thread_start(probe_worker, &c);
        qa_sleep_ms(30);
        CHECK(t, aw(t) >= 1 || c.done, "active_work counts a probe in flight (%d)", aw(t));
        tc = qa_now_ms();
        t->h->d->cancel_all(t->h->m);
        qa_thread_join(th);
        if (c.t_end - t1 < 30) note(t, "probe finished before cancel (%.0f ms)", c.t_end - t1);
        else {
            CHECK(t, c.status == BBF_CANCELLED, "probe status %d", c.status);
            CHECK(t, c.t_end - tc <= 250, "probe cancel latency %.1f ms", c.t_end - tc);
            note(t, "probe cancel latency %.1f ms", c.t_end - tc);
        }
        {
            char *j = NULL;
            double t2 = qa_now_ms();
            int rc = t->h->t->probe(t->h->m, pb, &j, err, sizeof err);
            CHECK(t, rc == 0, "probe after cancel %d", rc);
            note(t, "full probe of %s %.0f ms (fingerprint of ~115 MB)", "big_600s.wav", qa_now_ms() - t2);
            if (j) t->h->t->free_mem(j);
        }
    }
    return 1;
}

/* ==================================================================== Q20 concurrency */
typedef struct cc { test_ctx *t; int id, iters, failures; qa_mutex *mx; } cc;
static void conc_worker(void *p) {
    cc *c = (cc *)p;
    static const char *files[] = { "luma_cfr25.mp4", "av_offset.mp4", "ramp48k_s16.wav", "vfr_luma.mkv", "odd321x181_vp9.webm", "luma_hevc.mp4" };
    int i;
    for (i = 0; i < c->iters; i++) {
        char path[1200], err[256];
        bbf_media_reader *r = NULL;
        const char *f = files[(c->id + i) % 6];
        int k;
        fx(c->t, f, path, sizeof path);
        if (!qa_file_exists(path)) continue;
        if (i % 3 == 0) {
            char *j = NULL;
            if (c->t->h->t->probe(c->t->h->m, path, &j, err, sizeof err)) c->failures++;
            if (j) c->t->h->t->free_mem(j);
        }
        if (c->t->h->t->open(c->t->h->m, path, i & 1, &r, err, sizeof err)) { c->failures++; continue; }
        for (k = 0; k < 8; k++) {
            bbf_video_frame v;
            bbf_audio_format w = AF(k & 1 ? 16000 : 44100, 1 + (k & 1), BBF_SAMPLE_F32);
            bbf_audio_buffer b;
            int rv = c->t->h->t->read_video(r, 1 + (k % 6), &v), ra = c->t->h->t->read_audio(r, &w, 2048, &b);
            if (rv == 0) v.release(&v); else if (rv != BBF_E_UNAVAILABLE && rv != BBF_E_NOT_FOUND) c->failures++;
            if (ra == 0) b.release(&b); else if (ra != BBF_E_UNAVAILABLE && ra != BBF_E_NOT_FOUND) c->failures++;
        }
        if (i % 4 == 1) c->t->h->t->seek(r, TM(1, 1, 2));
        c->t->h->t->close(r);
    }
}
static int q_concurrency(test_ctx *t) {
    cc w[8];
    qa_thread *th[8];
    int i, fails = 0;
    double t0 = qa_now_ms();
    for (i = 0; i < 8; i++) { memset(&w[i], 0, sizeof w[i]); w[i].t = t; w[i].id = i; w[i].iters = 24; th[i] = qa_thread_start(conc_worker, &w[i]); }
    for (i = 0; i < 8; i++) { qa_thread_join(th[i]); fails += w[i].failures; }
    CHECK(t, fails == 0, "%d failures across 8 threads", fails);
    CHECK(t, aw(t) == 0, "active_work after concurrency %d", aw(t));
    note(t, "8 threads x 24 iterations (probe/open/read/seek/close, mixed formats) in %.0f ms", qa_now_ms() - t0);
    return 1;
}

/* ==================================================================== Q21 repeated reopen in one load */
static int q_reopen(test_ctx *t) {
    char p[1200], err[256];
    int i, fails = 0;
    int64_t pb[300];
    double slope_num = 0, slope_den = 0, mx = 0, my = 0;
    fx(t, "av_offset.mp4", p, sizeof p);
    if (!need(t, p)) return 0;
    for (i = 0; i < 300; i++) {
        bbf_media_reader *r = NULL;
        bbf_video_frame v;
        bbf_audio_format w = AF(16000, 1, BBF_SAMPLE_F32);
        bbf_audio_buffer b;
        if (t->h->t->open(t->h->m, p, 0, &r, err, sizeof err)) { fails++; continue; }
        if (t->h->t->read_video(r, BBF_PIX_BGRA8_PREMUL, &v) == 0) v.release(&v); else fails++;
        if (t->h->t->read_audio(r, &w, 4000, &b) == 0) b.release(&b); else fails++;
        t->h->t->close(r);
        qa_heap_trim();
        pb[i] = qa_private_bytes();
    }
    for (i = 50; i < 300; i++) { mx += i; my += (double)pb[i]; }
    mx /= 250; my /= 250;
    for (i = 50; i < 300; i++) { slope_num += (i - mx) * ((double)pb[i] - my); slope_den += (i - mx) * (i - mx); }
    CHECK(t, fails == 0, "%d failures", fails);
    CHECK(t, aw(t) == 0, "active_work %d", aw(t));
    CHECK(t, slope_num / slope_den < 2048, "private bytes slope %.0f B/cycle over cycles 50..299", slope_num / slope_den);
    note(t, "300 open/read/close cycles: private %.2f -> %.2f MiB, slope %.0f B/cycle (50..299)", pb[0] / 1048576.0, pb[299] / 1048576.0, slope_num / slope_den);
    return 1;
}

/* ==================================================================== Q22 hardware decode modes (VM: fallback only) */
static int q_hwdec(test_ctx *t) {
    note(t, "covered by the separate perf runs (process env BBF_MEDIA_HWDEC differs per process); see perf_*.json");
    return 0;
}

/* ==================================================================== suite driver */
static int cmd_suite(const char *qa, const char *bf, const char *out) {
    host h;
    test_ctx t;
    char err[512], p[1200];
    int rc;
    snprintf(p, sizeof p, "%s" QA_SEP "results.json", out);
    g_res = qa_fopen(p, "wb");
    snprintf(p, sizeof p, "%s" QA_SEP "module_log.txt", out);
    g_logf = qa_fopen(p, "wb");
    if (!g_res) { fprintf(stderr, "cannot write %s\n", p); return 2; }
    fprintf(g_res, "{\"tests\":[\n");
    memset(&t, 0, sizeof t);
    t.h = &h; t.qa = qa; t.bfx = bf; t.out = out;
    run(&t, "Q01", "module ABI, negotiation, media@1 table, instance rules", q_abi);   /* own load, before the suite host */
    rc = host_load(&h, err, sizeof err);
    if (rc) { fprintf(stderr, "host load failed %d %s\n", rc, err); return 2; }
    run(&t, "Q02", "probe metadata vs generator parameters", q_probe);
    run(&t, "Q03", "no external path disclosure (JSON, err, log)", q_paths);
    run(&t, "Q04", "status mapping, argument validation, NULL handles", q_status);
    run(&t, "Q05", "exact audio sample continuity (index ramp)", q_ramp);
    run(&t, "Q06", "audio seek exactness (sample/ms rationals, bounds)", q_seek_samples);
    run(&t, "Q07", "output format change keeps exact continuity", q_reformat);
    run(&t, "Q08", "resampling and downmix quality (16 kHz mono f32)", q_resample);
    run(&t, "Q09", "independent asr@1 pull source over 600 s", q_pcm_source);
    run(&t, "Q10", "timestamp gaps and audio start offset", q_gaps);
    run(&t, "Q11", "CFR frame identity and exact timing (H.264, MKV, HEVC)", q_cfr);
    run(&t, "Q12", "video seek boundaries (frame-exact, mid-frame, EOS, fine time base)", q_vseek);
    run(&t, "Q13", "VFR timing and seeks (explicit timestamps)", q_vfr);
    run(&t, "Q14", "pixel formats, colour matrix/range, odd sizes", q_pixfmt);
    run(&t, "Q15", "rotation 90/180/270 applied and reported", q_rotation);
    run(&t, "Q16", "audio-only and video-only sources", q_onlys);
    run(&t, "Q17", "truncated/corrupt inputs end cleanly and bounded", q_damaged);
    run(&t, "Q18", "producer-owned buffers, retain/release, accounting, unload refusal", q_ownership);
    run(&t, "Q19", "cancellation latency (audio read, probe) and recovery", q_cancel);
    run(&t, "Q20", "concurrent readers on 8 threads", q_concurrency);
    run(&t, "Q21", "repeated reopen in one load (bounded memory)", q_reopen);
    run(&t, "Q22", "hardware decode modes", q_hwdec);
    rc = host_unload(&h);
    fprintf(g_res, "\n],\"summary\":{\"pass\":%d,\"fail\":%d,\"obs\":%d,\"not_run\":%d,\"final_unload\":%d}}\n", g_npass, g_nfail, g_nobs, g_nnr, rc);
    fclose(g_res);
    printf("SUMMARY pass=%d fail=%d obs=%d not_run=%d unload=%d\n", g_npass, g_nfail, g_nobs, g_nnr, rc);
    return g_nfail ? 1 : 0;
}

/* ==================================================================== fuzz1: one damaged file, bounded */
static int cmd_fuzz1(const char *file) {
    host h;
    char err[512] = "";
    char *j = NULL;
    bbf_media_reader *r = NULL;
    int prc, orc, vst = 0, ast = 0, nv = 0, i, rc;
    int64_t na = 0;
    double t0 = qa_now_ms();
    if ((rc = host_load(&h, err, sizeof err))) { printf("{\"error\":\"load %d\"}\n", rc); return 2; }
    prc = h.t->probe(h.m, file, &j, err, sizeof err);
    if (j) h.t->free_mem(j);
    orc = h.t->open(h.m, file, 1, &r, err, sizeof err);
    if (orc == 0) {
        for (i = 0; i < 20000; i++) { bbf_video_frame f; int s = h.t->read_video(r, 1 + i % 6, &f); if (s) { vst = s; break; } nv++; f.release(&f); }
        for (i = 0; i < 20000; i++) {
            bbf_audio_format w = AF(i & 1 ? 16000 : 48000, 1 + (i & 1), BBF_SAMPLE_F32);
            bbf_audio_buffer b;
            int s = h.t->read_audio(r, &w, 8000, &b);
            if (s) { ast = s; break; }
            na += b.frames;
            b.release(&b);
        }
        h.t->seek(r, TM(1, 1, 3));
        { bbf_video_frame f; if (h.t->read_video(r, BBF_PIX_NV12, &f) == 0) f.release(&f); }
        h.t->close(r);
    }
    rc = host_unload(&h);
    printf("{\"probe\":%d,\"open\":%d,\"frames\":%d,\"vend\":%d,\"samples\":%lld,\"aend\":%d,\"unload\":%d,\"ms\":%.0f}\n", prc, orc, nv, vst, (long long)na, ast, rc, qa_now_ms() - t0);
    return 0;
}

/* ==================================================================== cancel_read / cancel_seek (separate process)
 * A worker decodes video (sequential BGRA reads, or repeated accurate seeks into a long GOP with I420 output); the main
 * thread calls cancel_all() after `delay` ms and waits up to 3 s. Prints one JSON line; a hang is reported by the
 * process itself ("hang") and the driver's timeout, a crash by the exit code. */
typedef struct vcw { host *h; const char *file; int seekmode, fmt; volatile int started, done; int status; double t_end; long iters; } vcw;
static void vcancel_worker(void *p) {
    vcw *c = (vcw *)p;
    char err[256];
    bbf_media_reader *r = NULL;
    int rc = c->h->t->open(c->h->m, c->file, 0, &r, err, sizeof err);
    if (rc) { c->status = rc; c->t_end = qa_now_ms(); c->done = 1; return; }
    c->started = 1;
    for (;;) {
        bbf_video_frame f;
        if (c->seekmode) { rc = c->h->t->seek(r, TM(59, 1, 30)); if (rc) break; }   /* last frame of GOP 0 in a GOP-60 file */
        rc = c->h->t->read_video(r, c->fmt, &f);
        if (rc == BBF_E_NOT_FOUND && !c->seekmode) { rc = c->h->t->seek(r, TM(0, 1, 1)); if (rc) break; continue; }
        if (rc) break;
        f.release(&f);
        c->iters++;
    }
    c->status = rc;
    c->t_end = qa_now_ms();
    c->h->t->close(r);
    c->done = 1;
}
static int cmd_vcancel(const char *file, int seekmode, int fmt, int delay) {
    host h;
    vcw c;
    qa_thread *th;
    char err[512];
    double tc;
    int i, rc;
    if ((rc = host_load(&h, err, sizeof err))) { printf("{\"error\":\"load %d\"}\n", rc); return 2; }
    memset(&c, 0, sizeof c);
    c.h = &h; c.file = file; c.seekmode = seekmode; c.fmt = fmt;
    th = qa_thread_start(vcancel_worker, &c);
    for (i = 0; i < 400 && !c.started && !c.done; i++) qa_sleep_ms(5);
    qa_sleep_ms(delay);
    tc = qa_now_ms();
    h.d->cancel_all(h.m);
    for (i = 0; i < 300 && !c.done; i++) qa_sleep_ms(10);
    if (!c.done) {
        printf("{\"mode\":\"%s\",\"fmt\":%d,\"delay\":%d,\"result\":\"hang\",\"iters\":%ld,\"active_work\":%d}\n", seekmode ? "seek" : "read", fmt, delay, c.iters, h.d->active_work(h.m));
        fflush(stdout);
        _Exit(3);   /* the worker never returns: the reader cannot be closed or the module unloaded */
    }
    qa_thread_join(th);
    {   /* QA02 fix of a QA-host defect (QA01 cbf9703): both values were printf arguments, and C leaves argument evaluation
         * order unspecified. MSVC evaluated host_unload() (which zeroes the host) before active_work() -> NULL call in the
         * QA host. Explicit order: active_work, then unload. ok additionally requires active_work 0 and unload OK. */
        int aw_after = h.d->active_work(h.m);
        int unl = host_unload(&h);
        int ok = c.status == BBF_CANCELLED && c.t_end - tc <= 250 && aw_after == 0 && unl == BBF_OK;
        printf("{\"mode\":\"%s\",\"fmt\":%d,\"delay\":%d,\"result\":\"%s\",\"status\":%d,\"latency_ms\":%.1f,\"iters\":%ld,\"active_work_after\":%d,\"unload\":%d}\n",
               seekmode ? "seek" : "read", fmt, delay, ok ? "ok" : "bad", c.status, c.t_end - tc, c.iters, aw_after, unl);
    }
    return 0;
}

/* ==================================================================== reload: retention isolation */
static int cmd_reload(const char *mode, int n, const char *file) {
    void *pin[8], *bare[8];
    int i, pinned = !strcmp(mode, "pinned"), is_bare = !strcmp(mode, "bare");
    int64_t *pb = (int64_t *)calloc((size_t)n, sizeof(int64_t));
    char err[512];
    double mx = 0, my = 0, sn = 0, sd = 0;
    int i0 = n / 5;
    if (pinned && qa_runtime_load_all(g_rt, 1, pin, err, sizeof err)) { printf("{\"error\":\"pin %s\"}\n", err); return 2; }
    for (i = 0; i < n; i++) {
        if (is_bare) {
            if (qa_runtime_load_all(g_rt, 0, bare, err, sizeof err)) { printf("{\"error\":\"%s\"}\n", err); return 2; }
            qa_runtime_free_all(bare);
        } else {
            host h;
            bbf_media_reader *r = NULL;
            char *j = NULL;
            int k;
            if (host_load(&h, err, sizeof err)) { printf("{\"error\":\"load %s\"}\n", err); return 2; }
            if (h.t->probe(h.m, file, &j, err, sizeof err) == 0) h.t->free_mem(j);
            if (h.t->open(h.m, file, 0, &r, err, sizeof err) == 0) {
                for (k = 0; k < 30; k++) { bbf_video_frame f; if (h.t->read_video(r, BBF_PIX_BGRA8_PREMUL, &f)) break; f.release(&f); }
                for (k = 0; k < 10; k++) { bbf_audio_format w = AF(16000, 1, BBF_SAMPLE_F32); bbf_audio_buffer b; if (h.t->read_audio(r, &w, 16000, &b)) break; b.release(&b); }
                h.t->close(r);
            }
            if (host_unload(&h)) { printf("{\"error\":\"busy\"}\n"); return 2; }
        }
        qa_heap_trim();
        pb[i] = qa_private_bytes();
    }
    for (i = i0; i < n; i++) { mx += i; my += (double)pb[i]; }
    mx /= (n - i0); my /= (n - i0);
    for (i = i0; i < n; i++) { sn += (i - mx) * ((double)pb[i] - my); sd += (i - mx) * (i - mx); }
    printf("{\"mode\":\"%s\",\"cycles\":%d,\"first_kib\":%lld,\"last_kib\":%lld,\"slope_kib_per_cycle\":%.2f,\"series_kib\":[", mode, n,
           (long long)(pb[0] / 1024), (long long)(pb[n - 1] / 1024), sn / sd / 1024.0);
    for (i = 0; i < n; i++) printf("%s%lld", i ? "," : "", (long long)(pb[i] / 1024));
    printf("]}\n");
    free(pb);
    return 0;
}

/* ==================================================================== perf: decode throughput in this process's hw mode */
static int cmd_perf(const char *file) {
    host h;
    char err[512], last[512] = "";
    bbf_media_reader *r = NULL;
    int n = 0, rc, l0;
    double t0, t1;
    if ((rc = host_load(&h, err, sizeof err))) { printf("{\"error\":\"load %d %s\"}\n", rc, err); return 2; }
    l0 = log_count();
    t0 = qa_now_ms();
    rc = h.t->open(h.m, file, 0, &r, err, sizeof err);
    if (rc == 0) {
        for (;;) { bbf_video_frame f; rc = h.t->read_video(r, BBF_PIX_NV12, &f); if (rc) break; n++; f.release(&f); }
        h.t->close(r);
    }
    t1 = qa_now_ms();
    log_find(l0, "reader closed", last, sizeof last);
    host_unload(&h);
    printf("{\"status\":%d,\"frames\":%d,\"ms\":%.1f,\"fps\":%.1f,\"log\":\"", rc, n, t1 - t0, n ? n * 1000.0 / (t1 - t0) : 0.0);
    jesc(stdout, last);
    printf("\"}\n");
    return 0;
}

/* ==================================================================== QA02 delta checks (PH06-G-QA02)
 * Additional independent checks for the PH06-G02 remediation; the QA01 suite (Q01-Q22) is unchanged apart from the
 * documented host fixes. Each check prints one JSON line {"id","result","detail"}; result PASS / FAIL / OBS / NOT_RUN.
 * Oracles: gapramp_*.mkv / overlap_ramp.mkv carry the ORIGINAL sample index n (L = n & 0x7FFF, R = n >> 15) of a
 * continuous 48 kHz ramp whose sample n is at media time n / 48000 s, so every delivered sample proves its media time. */
static char g_dd[4000];
static size_t g_dl;
static void dnote(const char *fmt, ...) {
    va_list ap;
    if (g_dl >= sizeof g_dd - 2) return;
    if (g_dl) g_dd[g_dl++] = ';', g_dd[g_dl++] = ' ';
    va_start(ap, fmt);
    g_dl += (size_t)vsnprintf(g_dd + g_dl, sizeof g_dd - g_dl, fmt, ap);
    va_end(ap);
    if (g_dl >= sizeof g_dd) g_dl = sizeof g_dd - 1;
}
static int g_dpass, g_dfail;
static void demit(const char *id, const char *result) {
    printf("{\"id\":\"%s\",\"result\":\"%s\",\"detail\":\"", id, result);
    jesc(stdout, g_dd);
    printf("\"}\n");
    fflush(stdout);
    if (!strcmp(result, "FAIL")) g_dfail++; else g_dpass++;
    g_dl = 0; g_dd[0] = 0;
}
typedef struct ramp_scan {
    int64_t delivered, silence, mismatch, first_mismatch_t, disc, buffers, max_frames;
    int64_t first_time, end_time, after_jump_time, drift_last;
    int64_t time_at[4]; int64_t idx_at[4];   /* probes: time of the sample whose index is idx_at[k] */
    int status;
} ramp_scan;
/* sequential native-format scan (48 kHz stereo s16: no resampling) */
static void ramp_scan_file(host *h, const char *p, uint32_t pull, ramp_scan *s) {
    char err[256];
    bbf_media_reader *r = NULL;
    bbf_audio_format w = AF(48000, 2, BBF_SAMPLE_S16);
    int64_t next = INT64_MIN;
    int k;
    memset(s, 0, sizeof *s);
    s->first_mismatch_t = -1; s->after_jump_time = -1; s->first_time = INT64_MIN;
    for (k = 0; k < 4; k++) s->time_at[k] = INT64_MIN;
    s->idx_at[0] = 144000; s->idx_at[1] = 192000; s->idx_at[2] = 240000; s->idx_at[3] = 768000;
    if ((s->status = h->t->open(h->m, p, 0, &r, err, sizeof err)) != 0) return;
    for (;;) {
        bbf_audio_buffer b;
        const int16_t *x;
        uint32_t i;
        int rc = h->t->read_audio(r, &w, pull, &b);
        if (rc) { s->status = rc == BBF_E_NOT_FOUND ? 0 : rc; break; }
        x = (const int16_t *)b.planes[0];
        if (s->first_time == INT64_MIN) s->first_time = b.time.pts;
        if (next != INT64_MIN && b.time.pts != next) { s->disc++; if (s->after_jump_time < 0) s->after_jump_time = b.time.pts; }
        for (i = 0; i < b.frames; i++) {
            int64_t t = b.time.pts + i, n = (int64_t)(uint16_t)x[2 * i] | ((int64_t)(uint16_t)x[2 * i + 1] << 15);
            if (x[2 * i] == 0 && x[2 * i + 1] == 0 && t != 0) { s->silence++; continue; }
            if (n != t) { if (!s->mismatch) s->first_mismatch_t = t; s->mismatch++; s->drift_last = t - n; }
            for (k = 0; k < 4; k++) if (n == s->idx_at[k]) s->time_at[k] = t;
        }
        s->delivered += b.frames;
        s->buffers++;
        if ((int64_t)b.frames > s->max_frames) s->max_frames = b.frames;
        next = b.time.pts + b.frames;
        s->end_time = next;
        b.release(&b);
    }
    h->t->close(r);
}
/* first buffer after seek {k, 1/48000}: its time and the original index of its first non-silent sample */
static int ramp_seek(host *h, const char *p, int64_t k, int64_t *time0, int64_t *idx0) {
    char err[256];
    bbf_media_reader *r = NULL;
    bbf_audio_format w = AF(48000, 2, BBF_SAMPLE_S16);
    bbf_audio_buffer b;
    int rc = h->t->open(h->m, p, 0, &r, err, sizeof err);
    *time0 = *idx0 = -1;
    if (rc) return rc;
    if ((rc = h->t->seek(r, TM(k, 1, 48000))) == 0 && (rc = h->t->read_audio(r, &w, 4800, &b)) == 0) {
        const int16_t *x = (const int16_t *)b.planes[0];
        *time0 = b.time.pts;
        *idx0 = (int64_t)(uint16_t)x[0] | ((int64_t)(uint16_t)x[1] << 15);
        b.release(&b);
    }
    h->t->close(r);
    return rc;
}
static void d_gap12(host *h, const char *qfx) {
    char p[1200];
    ramp_scan s;
    static const int64_t ks[] = { 0, 100, 191999, 192000, 400000, 767999, 768000, 768001, 959999 };
    size_t i;
    int bad = 0;
    snprintf(p, sizeof p, "%s/gapramp_12s.mkv", qfx);
    if (!qa_file_exists(p)) { dnote("fixture missing"); demit("DA1", "NOT_RUN"); return; }
    ramp_scan_file(h, p, 4800, &s);
    dnote("sequential 48k/2/s16: %lld samples in %lld buffers, %lld silence, %lld index!=time (first at %lld), %lld discontinuities, "
          "time after jump %lld (media 768000), end %lld (media 960000), status %d", (long long)s.delivered, (long long)s.buffers,
          (long long)s.silence, (long long)s.mismatch, (long long)s.first_mismatch_t, (long long)s.disc, (long long)s.after_jump_time,
          (long long)s.end_time, s.status);
    bad |= s.mismatch != 0 || s.disc != 1 || s.after_jump_time != 768000 || s.end_time != 960000 || s.silence != 0 || s.status != 0;
    ramp_scan_file(h, p, 480000, &s);   /* one pull larger than the whole first segment: a buffer must never span the jump */
    dnote("max pull 480000: %lld buffers, max %lld frames, %lld index!=time, %lld discontinuities", (long long)s.buffers,
          (long long)s.max_frames, (long long)s.mismatch, (long long)s.disc);
    bad |= s.mismatch != 0 || s.disc != 1;
    for (i = 0; i < sizeof ks / sizeof *ks; i++) {
        int64_t t0, n0, want = ks[i] >= 192000 && ks[i] < 768000 ? 768000 : ks[i];
        int rc = ramp_seek(h, p, ks[i], &t0, &n0);
        dnote("seek %lld -> time %lld index %lld%s", (long long)ks[i], (long long)t0, (long long)n0, rc ? " (rc!=0)" : "");
        if (rc || t0 != n0) bad = 1;               /* time must equal media time */
        if (!rc && t0 != want) { dnote("  (expected first sample %lld)", (long long)want); bad = 1; }
    }
    demit("DA1", bad ? "FAIL" : "PASS");
}
static void d_gap5_jitter(host *h, const char *qfx) {
    static const struct { const char *f; int64_t silence; } fx[] = { { "gapramp_5s.mkv", 240000 }, { "gapramp_jitter.mkv", -1 } };
    size_t i;
    for (i = 0; i < 2; i++) {
        char p[1200];
        ramp_scan s;
        int64_t want;
        snprintf(p, sizeof p, "%s/%s", qfx, fx[i].f);
        if (!qa_file_exists(p)) { dnote("%s missing", fx[i].f); demit(i ? "DA3" : "DA2", "NOT_RUN"); continue; }
        ramp_scan_file(h, p, 4800, &s);
        want = fx[i].silence >= 0 ? fx[i].silence : 39 * 144;   /* jitter: 3 ms (144 samples) removed after each 250 ms, 39x in 10 s */
        dnote("%s: %lld samples, %lld silence (removed %lld), %lld index!=time (first at %lld), %lld discontinuities, end %lld, status %d", fx[i].f,
              (long long)s.delivered, (long long)s.silence, (long long)want, (long long)s.mismatch, (long long)s.first_mismatch_t,
              (long long)s.disc, (long long)s.end_time, s.status);
        demit(i ? "DA3" : "DA2", s.mismatch == 0 && s.disc == 0 && s.silence == want && s.status == 0 ? "PASS" : "FAIL");
    }
}
static void d_overlap(host *h, const char *qfx) {
    char p[1200];
    ramp_scan s;
    int64_t t0, n0;
    snprintf(p, sizeof p, "%s/overlap_ramp.mkv", qfx);
    if (!qa_file_exists(p)) { dnote("fixture missing"); demit("DA4", "NOT_RUN"); return; }
    ramp_scan_file(h, p, 4800, &s);
    dnote("sequential: %lld samples, %lld index!=time (first at %lld, last drift %lld samples), %lld discontinuities (time moving "
          "backwards would be one), end %lld; time of index 144000 / 192000 / 240000: %lld / %lld / %lld", (long long)s.delivered,
          (long long)s.mismatch, (long long)s.first_mismatch_t, (long long)s.drift_last, (long long)s.disc, (long long)s.end_time,
          (long long)s.time_at[0], (long long)s.time_at[1], (long long)s.time_at[2]);
    ramp_seek(h, p, 192000, &t0, &n0);
    dnote("seek(4 s): time %lld index %lld (sequential reading labels index 192000 as %lld)", (long long)t0, (long long)n0, (long long)s.time_at[1]);
    /* media time after the overlap is unambiguous (packets after 3.0 s carry correct timestamps) */
    demit("DA4", s.time_at[1] == 192000 && t0 == 192000 && n0 == 192000 ? "PASS" : "FAIL");
}
static void d_asr_gap(host *h, const char *qfx) {
    char p[1200], err[256];
    bbf_media_reader *r = NULL;
    bbf_audio_format w = AF(16000, 1, BBF_SAMPLE_F32);
    int64_t next = INT64_MIN, jump = -1, n = 0, disc = 0, end = 0;
    int rc;
    snprintf(p, sizeof p, "%s/gapramp_12s.mkv", qfx);
    if (!qa_file_exists(p) || h->t->open(h->m, p, 0, &r, err, sizeof err)) { dnote("fixture/open"); demit("DA5", "NOT_RUN"); return; }
    for (;;) {
        bbf_audio_buffer b;
        if ((rc = h->t->read_audio(r, &w, 480000, &b))) break;
        if (next != INT64_MIN && b.time.pts != next) { disc++; if (jump < 0) jump = b.time.pts; }
        n += b.frames; next = end = b.time.pts + b.frames;
        b.release(&b);
    }
    h->t->close(r);
    dnote("16 kHz mono f32: %lld frames, %lld discontinuities, time after jump %lld (media 256000), end %lld (media 320000), final rc %d",
          (long long)n, (long long)disc, (long long)jump, (long long)end, rc);
    demit("DA5", disc == 1 && jump == 256000 && llabs(end - 320000) <= 16 && rc == BBF_E_NOT_FOUND ? "PASS" : "FAIL");
}
static void d_rational(host *h, const char *qfx) {
    static const struct { int64_t pts; int num, den; } ts[] = { { 1, 1, 3 }, { 2, 1, 3 }, { 1001, 1, 30000 }, { 7, 1, 44100 }, { 123457, 1, 48000 },
                                                                 { 1, 1, 48000 }, { 9999999, 1, 10000000 }, { 479999, 1, 48000 } };
    char p[1200];
    size_t i;
    int bad = 0;
    snprintf(p, sizeof p, "%s/ramp48k_s16.wav", qfx);
    if (!qa_file_exists(p)) { dnote("fixture missing"); demit("DA6", "NOT_RUN"); return; }
    for (i = 0; i < sizeof ts / sizeof *ts; i++) {
        int64_t t0 = -1, n0 = -1, want = (ts[i].pts * 48000 * ts[i].num) / ts[i].den;   /* floor(t * 48000) */
        char err[256];
        bbf_media_reader *r = NULL;
        bbf_audio_format w = AF(48000, 2, BBF_SAMPLE_S16);
        bbf_audio_buffer b;
        if (h->t->open(h->m, p, 0, &r, err, sizeof err) == 0) {
            if (h->t->seek(r, TM(ts[i].pts, ts[i].num, ts[i].den)) == 0 && h->t->read_audio(r, &w, 16, &b) == 0) {
                const int16_t *x = (const int16_t *)b.planes[0];
                t0 = b.time.pts; n0 = (int64_t)(uint16_t)x[0] | ((int64_t)(uint16_t)x[1] << 15);
                b.release(&b);
            }
            h->t->close(r);
        }
        if (t0 != want || n0 != want) { bad = 1; dnote("seek {%lld,%d/%d}: time %lld index %lld, expected %lld", (long long)ts[i].pts, ts[i].num, ts[i].den,
                                                       (long long)t0, (long long)n0, (long long)want); }
    }
    if (!bad) dnote("8/8 rational audio targets select sample floor(t*48000) exactly (1/3 s, 1001/30000 s, 7/44100 s, sub-us 1e-7 units)");
    demit("DA6", bad ? "FAIL" : "PASS");
}
/* shuffled exact-frame seeks: every frame, random order, then backwards; timing per seek */
static void d_seek_shuffle(host *h, const char *qfx, const char *bfx) {
    static const char *files[] = { "luma_hevc_ra.mp4", "luma_hevc_ra_simd.mp4", "luma_hevc_ra_nosimd.mp4", "luma_hevc_opengop_x265.mp4",
                                   "luma_hevc.mp4", "luma_bframes_x264.mp4", "luma_cfr25.mp4", "luma_cfr25.mkv" };
    size_t k;
    int any = 0, bad = 0;
    (void)bfx;
    for (k = 0; k < sizeof files / sizeof *files; k++) {
        char p[1200], err[256], list[160] = "";
        bbf_media_reader *r = NULL;
        int order[2 * LUMA_FRAMES], i, wrong = 0, n = 0;
        uint32_t lcg = 7731u + (uint32_t)k;
        double t0, tmax = 0, tsum = 0;
        snprintf(p, sizeof p, "%s/%s", qfx, files[k]);
        if (!qa_file_exists(p)) { dnote("%s: not generated", files[k]); continue; }
        if (h->t->open(h->m, p, 0, &r, err, sizeof err)) { dnote("%s: open failed", files[k]); bad = 1; continue; }
        any = 1;
        for (i = 0; i < LUMA_FRAMES; i++) order[i] = i;
        for (i = LUMA_FRAMES - 1; i > 0; i--) { int j; lcg = lcg * 1664525u + 1013904223u; j = (int)(lcg % (uint32_t)(i + 1)); { int x = order[i]; order[i] = order[j]; order[j] = x; } }
        for (i = 0; i < LUMA_FRAMES; i++) order[LUMA_FRAMES + i] = LUMA_FRAMES - 1 - i;
        for (i = 0; i < 2 * LUMA_FRAMES; i++) {
            bbf_video_frame f;
            int idx = -1, rc;
            double dt;
            t0 = qa_now_ms();
            rc = h->t->seek(r, TM(order[i], 1, LUMA_FPS));
            if (!rc) rc = h->t->read_video(r, BBF_PIX_I420, &f);
            dt = qa_now_ms() - t0;
            tsum += dt; if (dt > tmax) tmax = dt;
            n++;
            if (!rc) { idx = luma_index(&f); f.release(&f); }
            if (rc || idx != order[i]) {
                size_t l = strlen(list);
                wrong++;
                if (l < 120) snprintf(list + l, sizeof list - l, "%s%d->%d", l ? "," : "", order[i], idx);
            }
        }
        h->t->close(r);
        dnote("%s: %d/%d wrong%s%s, seek+read mean %.1f ms max %.1f ms", files[k], wrong, n, wrong ? " " : "", list, tsum / n, tmax);
        if (wrong) bad = 1;
    }
    demit("DA7", !any ? "NOT_RUN" : bad ? "FAIL" : "PASS");
}
static int cmd_delta(const char *qfx, const char *bfx) {
    host h;
    char err[512];
    int rc;
    if ((rc = host_load(&h, err, sizeof err))) { printf("{\"id\":\"load\",\"result\":\"FAIL\",\"detail\":\"%d\"}\n", rc); return 2; }
    d_gap12(&h, qfx);
    d_gap5_jitter(&h, qfx);
    d_overlap(&h, qfx);
    d_asr_gap(&h, qfx);
    d_rational(&h, qfx);
    d_seek_shuffle(&h, qfx, bfx);
    {
        int aw = h.d->active_work(h.m);
        int u = host_unload(&h);
        g_dl = 0; dnote("active_work %d, unload %d", aw, u);
        demit("DA0", aw == 0 && u == 0 ? "PASS" : "FAIL");
    }
    return g_dfail ? 1 : 0;
}

/* ==================================================================== memprobe: decode memory over repeated passes
 * memprobe <file> <passes>: each pass opens, decodes every frame (NV12), closes. Prints the working set and private bytes
 * after each pass (after heap compaction) plus the peak working set, so a growing series (leak) is distinguishable from
 * a higher but flat plateau (more frames in flight with threaded decoding). Run once per BBF_MEDIA_HWDEC mode. */
static int cmd_memprobe(const char *file, int passes) {
    host h;
    char err[512];
    int rc, i, frames = 0;
    int64_t base_ws, base_pb, *ws, *pb, during_max = 0;
    if (passes < 2) passes = 2;
    ws = (int64_t *)calloc((size_t)passes, sizeof *ws);
    pb = (int64_t *)calloc((size_t)passes, sizeof *pb);
    if (!ws || !pb) return 2;
    if ((rc = host_load(&h, err, sizeof err))) { printf("{\"error\":\"load %d\"}\n", rc); return 2; }
    qa_heap_trim();
    base_ws = qa_ws(); base_pb = qa_private_bytes();
    for (i = 0; i < passes; i++) {
        bbf_media_reader *r = NULL;
        int n = 0;
        if (h.t->open(h.m, file, 0, &r, err, sizeof err) == 0) {
            for (;;) {
                bbf_video_frame f;
                if (h.t->read_video(r, BBF_PIX_NV12, &f)) break;
                f.release(&f);
                if ((++n & 31) == 0) { int64_t w = qa_ws(); if (w > during_max) during_max = w; }
            }
            h.t->close(r);
        }
        frames = n;
        qa_heap_trim();
        ws[i] = qa_ws(); pb[i] = qa_private_bytes();
    }
    {
        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        int a = passes / 3, m = passes - a;
        for (i = a; i < passes; i++) { sx += i; sy += (double)pb[i]; sxx += (double)i * i; sxy += (double)i * pb[i]; }
        printf("{\"file_frames\":%d,\"passes\":%d,\"base_ws_kib\":%lld,\"base_private_kib\":%lld,\"during_max_ws_kib\":%lld,\"peak_ws_kib\":%lld,"
               "\"private_slope_kib_per_pass\":%.2f,\"ws_kib\":[", frames, passes, (long long)(base_ws / 1024), (long long)(base_pb / 1024),
               (long long)(during_max / 1024), (long long)(qa_peak_ws() / 1024), (m * sxy - sx * sy) / (m * sxx - sx * sx) / 1024.0);
        for (i = 0; i < passes; i++) printf("%s%lld", i ? "," : "", (long long)(ws[i] / 1024));
        printf("],\"private_kib\":[");
        for (i = 0; i < passes; i++) printf("%s%lld", i ? "," : "", (long long)(pb[i] / 1024));
        printf("],\"unload\":%d}\n", host_unload(&h));
    }
    free(ws); free(pb);
    return 0;
}

/* ==================================================================== QA03 N1 targeted checks (PH06-G-QA03)
 * Index-ramp oracle as in QA02 (sample n of the clean ramp is at media time n / 48000 s). Every overlap fixture is
 * built from the SAME continuous ramp, so the correct output is the clean ramp: every index exactly once, in order,
 * at time == index, with silence only where a gap fixture removed samples. Checks print {"id","result","detail"}. */
typedef struct id_scan {
    int64_t delivered, silence, mismatch, first_mismatch, dup_or_back, missing, disc, buffers, end_time, first_time, last_idx;
    int status;
} id_scan;
/* sequential native 48 kHz stereo s16 read with a given pull size; checks identity (index == time) and that the index
 * sequence is exactly the clean ramp (no index skipped unless `gap_lo..gap_hi` removed it, none repeated) */
static void id_scan_file(host *h, const char *p, uint32_t pull, int64_t gap_lo, int64_t gap_hi, id_scan *s) {
    char err[256];
    bbf_media_reader *r = NULL;
    bbf_audio_format w = AF(48000, 2, BBF_SAMPLE_S16);
    int64_t next = INT64_MIN, prev = -1;
    memset(s, 0, sizeof *s);
    s->first_mismatch = -1; s->first_time = INT64_MIN; s->last_idx = -1;
    if ((s->status = h->t->open(h->m, p, 0, &r, err, sizeof err)) != 0) return;
    for (;;) {
        bbf_audio_buffer b;
        const int16_t *x;
        uint32_t i;
        int rc = h->t->read_audio(r, &w, pull, &b);
        if (rc) { s->status = rc == BBF_E_NOT_FOUND ? 0 : rc; break; }
        x = (const int16_t *)b.planes[0];
        if (s->first_time == INT64_MIN) s->first_time = b.time.pts;
        if (next != INT64_MIN && b.time.pts != next) s->disc++;
        for (i = 0; i < b.frames; i++) {
            int64_t t = b.time.pts + i, n = (int64_t)(uint16_t)x[2 * i] | ((int64_t)(uint16_t)x[2 * i + 1] << 15);
            if (x[2 * i] == 0 && x[2 * i + 1] == 0 && t != 0) { s->silence++; continue; }
            if (n != t) { if (!s->mismatch) s->first_mismatch = t; s->mismatch++; }
            if (n <= prev) s->dup_or_back++;
            else if (n != prev + 1) {
                int64_t lo = prev + 1;
                if (!(lo >= gap_lo && n == gap_hi)) s->missing += n - lo;   /* the fixture's own gap is not "missing" */
            }
            prev = n;
        }
        s->delivered += b.frames;
        s->buffers++;
        next = b.time.pts + b.frames;
        s->end_time = next;
        b.release(&b);
    }
    s->last_idx = prev;
    h->t->close(r);
}
static int id_ok(const id_scan *s, int64_t want_end, int64_t want_disc) {
    return s->status == 0 && s->mismatch == 0 && s->dup_or_back == 0 && s->missing == 0 && s->silence == 0 && s->first_time == 0 &&
           s->end_time == want_end && s->last_idx == want_end - 1 && s->disc == want_disc;
}
static void id_note(const char *f, uint32_t pull, const id_scan *s) {
    dnote("%s pull %u: %lld samples/%lld buffers, index!=time %lld (first %lld), repeated %lld, missing %lld, silence %lld, disc %lld, "
          "end time %lld, last index %lld, status %d", f, pull, (long long)s->delivered, (long long)s->buffers, (long long)s->mismatch,
          (long long)s->first_mismatch, (long long)s->dup_or_back, (long long)s->missing, (long long)s->silence, (long long)s->disc,
          (long long)s->end_time, (long long)s->last_idx, s->status);
}
/* DB1: identity for every overlap fixture and every pull size */
static void n1_identity(host *h, const char *qfx) {
    static const struct { const char *f; int64_t end, glo, ghi, disc; } fx[] = {
        { "overlap_ramp.mkv", 480000, -1, -1, 0 },      /* QA02 DA4 fixture: 0.2 s repeated, clamped to 2.99 s */
        { "ovpart_ramp.mkv", 480000, -1, -1, 0 },       /* 5 ms partial overlap, true timestamps */
        { "ovmulti_ramp.mkv", 480000, -1, -1, 0 },      /* 0.2 s clamped + 5 ms partial + 0.5 s clamped */
        { "ovodd_ramp.nut", 480000, -1, -1, 0 },        /* 1024-sample frames, 100-sample partial overlap, 1/48000 tb */
        { "ovgap_ramp.mkv", 960000, 240000, 816000, 1 } /* 0.1 s overlap at 3 s then a 12 s gap 5-17 s */
    };
    static const uint32_t pulls[] = { 1, 7, 333, 4800, 480000 };
    size_t i, k;
    int bad = 0, any = 0;
    for (i = 0; i < sizeof fx / sizeof *fx; i++) {
        char p[1200];
        snprintf(p, sizeof p, "%s/%s", qfx, fx[i].f);
        if (!qa_file_exists(p)) { dnote("%s missing", fx[i].f); bad = 1; continue; }   /* missing fixture is a FAIL, never NOT_RUN */
        any = 1;
        for (k = 0; k < sizeof pulls / sizeof *pulls; k++) {
            id_scan s;
            int ok;
            if (pulls[k] == 1 && i > 0) continue;   /* pull 1 only on the first fixture (480000 calls) */
            id_scan_file(h, p, pulls[k], fx[i].glo, fx[i].ghi, &s);
            ok = id_ok(&s, fx[i].end, fx[i].disc);
            if (fx[i].glo >= 0) ok = ok && s.delivered == fx[i].end - (fx[i].ghi - fx[i].glo);
            if (!ok || k == 3) id_note(fx[i].f, pulls[k], &s);
            if (!ok) bad = 1;
        }
    }
    demit("DB1", !any ? "FAIL" : bad ? "FAIL" : "PASS");
}
/* DB2: exact and rational seeks around every overlap boundary */
static void n1_seeks(host *h, const char *qfx) {
    static const struct { int64_t pts; int num, den; } ts[] = {
        { 2790, 1, 1000 }, { 2800, 1, 1000 }, { 2950, 1, 1000 }, { 2995, 1, 1000 }, { 143999, 1, 48000 }, { 144000, 1, 48000 },
        { 144001, 1, 48000 }, { 3005, 1, 1000 }, { 5990, 1, 1000 }, { 5995, 1, 1000 }, { 287761, 1, 48000 }, { 6, 1, 1 },
        { 7490, 1, 1000 }, { 15, 1, 2 }, { 22501, 1, 3000 }, { 8, 1, 1 }, { 29, 1, 3 }, { 9999, 1, 1000 }, { 479999, 1, 48000 } };
    static const char *files[] = { "ovmulti_ramp.mkv", "overlap_ramp.mkv", "ovpart_ramp.mkv", "ovodd_ramp.nut" };
    size_t i, k;
    int bad = 0, n = 0, any = 0;
    for (k = 0; k < sizeof files / sizeof *files; k++) {
        char p[1200];
        snprintf(p, sizeof p, "%s/%s", qfx, files[k]);
        if (!qa_file_exists(p)) { dnote("%s missing", files[k]); bad = 1; continue; }
        any = 1;
        for (i = 0; i < sizeof ts / sizeof *ts; i++) {
            int64_t want = ts[i].pts * 48000 * ts[i].num / ts[i].den, t0 = -1, n0 = -1;
            char err[256];
            bbf_media_reader *r = NULL;
            bbf_audio_format w = AF(48000, 2, BBF_SAMPLE_S16);
            bbf_audio_buffer b;
            int rc = h->t->open(h->m, p, 0, &r, err, sizeof err);
            int contig = 1;
            if (!rc && (rc = h->t->seek(r, TM(ts[i].pts, ts[i].num, ts[i].den))) == 0) {
                /* first buffer: identity of its first sample, then 2 more pulls must continue the ramp */
                int j;
                int64_t expect_idx = -1;
                for (j = 0; j < 3 && rc == 0; j++) {
                    if ((rc = h->t->read_audio(r, &w, 2400, &b)) != 0) { if (rc == BBF_E_NOT_FOUND && j > 0) rc = 0; break; }
                    {
                        const int16_t *x = (const int16_t *)b.planes[0];
                        uint32_t q;
                        if (j == 0) { t0 = b.time.pts; n0 = (int64_t)(uint16_t)x[0] | ((int64_t)(uint16_t)x[1] << 15); expect_idx = n0; }
                        for (q = 0; q < b.frames; q++) {
                            int64_t m = (int64_t)(uint16_t)x[2 * q] | ((int64_t)(uint16_t)x[2 * q + 1] << 15);
                            if (m != expect_idx || m != b.time.pts + q) contig = 0;
                            expect_idx++;
                        }
                    }
                    b.release(&b);
                }
            }
            if (r) h->t->close(r);
            n++;
            if (rc == BBF_E_NOT_FOUND && strstr(files[k], ".nut") && want >= 479132) {
                /* O2 (pre-existing, not N1): the NUT demuxer reports the duration up to the LAST PACKET'S START (9.9819 s);
                 * the reader treats a seek at or past the reported duration as end of stream */
                dnote("OBS-O2 %s seek {%lld,%d/%d}: end of stream (container duration ends at the last packet's start)", files[k],
                      (long long)ts[i].pts, ts[i].num, ts[i].den);
                n--;
                continue;
            }
            if (rc || t0 != want || n0 != want || !contig) {
                bad = 1;
                dnote("%s seek {%lld,%d/%d}: time %lld index %lld (want %lld)%s rc %d", files[k], (long long)ts[i].pts, ts[i].num, ts[i].den,
                      (long long)t0, (long long)n0, (long long)want, contig ? "" : " NOT CONTIGUOUS", rc);
            }
        }
    }
    if (!bad) dnote("%d exact seeks (19 targets x 4 overlap fixtures less O2 cases; ms, sample, 1/3, 1/2, 1/3000 units): first sample == floor(t*48000) == time, next 7200 samples contiguous", n);
    demit("DB2", !any ? "FAIL" : bad ? "FAIL" : "PASS");
}
/* DB3: 16 kHz mono f32 (resampled) output of sine fixtures with overlaps vs the clean sine, sample by sample */
static int read16(host *h, const char *p, float **out, int64_t *n, int64_t *t0, int64_t *disc) {
    char err[256];
    bbf_media_reader *r = NULL;
    bbf_audio_format w = AF(16000, 1, BBF_SAMPLE_F32);
    int64_t cap = 0, next = INT64_MIN;
    int rc = h->t->open(h->m, p, 0, &r, err, sizeof err);
    *out = NULL; *n = 0; *t0 = -1; *disc = 0;
    if (rc) return rc;
    for (;;) {
        bbf_audio_buffer b;
        if ((rc = h->t->read_audio(r, &w, 4000, &b)) != 0) break;
        if (*t0 < 0) *t0 = b.time.pts;
        if (next != INT64_MIN && b.time.pts != next) (*disc)++;
        if (*n + b.frames > cap) { cap = (*n + b.frames) * 2; *out = (float *)realloc(*out, (size_t)cap * sizeof(float)); }
        memcpy(*out + *n, b.planes[0], b.frames * sizeof(float));
        *n += b.frames;
        next = b.time.pts + b.frames;
        b.release(&b);
    }
    h->t->close(r);
    return rc == BBF_E_NOT_FOUND ? 0 : rc;
}
static void n1_resample(host *h, const char *qfx) {
    static const struct { const char *ov, *ref; double splices[3]; } fx[] = {
        /* restart points of the resampler = where the engine resumes after the repeated span (media time already
         * delivered when the overlapping frame arrives): 3.0 s; 3.0 s (partial overlap from 2.995 s); 3.0, 6.0, 8.0 s */
        { "ovsine44_clamped.mkv", "sine44_clean.mkv", { 3.0, -1, -1 } },
        { "ovsine44_partial.mkv", "sine44_clean.mkv", { 3.0, -1, -1 } },
        { "ovsine48_multi.mkv", "sine48_clean.mkv", { 3.0, 6.0, 8.0 } } };
    size_t i;
    int bad = 0, any = 0;
    for (i = 0; i < sizeof fx / sizeof *fx; i++) {
        char p[1200], q[1200];
        float *a = NULL, *b = NULL;
        int64_t na, nb, ta, tb, da, db, j, far_n = 0, near_n = 0;
        double far_max = 0, near_max = 0;
        int64_t far_at = -1;
        snprintf(p, sizeof p, "%s/%s", qfx, fx[i].ov);
        snprintf(q, sizeof q, "%s/%s", qfx, fx[i].ref);
        if (!qa_file_exists(p) || !qa_file_exists(q)) { dnote("%s/%s missing", fx[i].ov, fx[i].ref); bad = 1; continue; }
        any = 1;
        if (read16(h, p, &a, &na, &ta, &da) || read16(h, q, &b, &nb, &tb, &db)) { dnote("%s read failed", fx[i].ov); bad = 1; free(a); free(b); continue; }
        for (j = 0; j < na && j < nb; j++) {
            double d = fabs((double)a[j] - b[j]);
            int near = 0, s;
            for (s = 0; s < 3; s++) if (fx[i].splices[s] >= 0 && llabs(j - (int64_t)(fx[i].splices[s] * 16000)) <= 64) near = 1;   /* 4 ms */
            if (near) { near_n++; if (d > near_max) near_max = d; } else { far_n++; if (d > far_max) { far_max = d; far_at = j; } }
        }
        dnote("%s vs %s at 16 kHz: frames %lld/%lld, start %lld/%lld, disc %lld/%lld, max |diff| %.2e outside +-4 ms of the splices "
              "(%lld samples, worst at %lld), %.2e within (resampler restart transient)", fx[i].ov, fx[i].ref, (long long)na, (long long)nb,
              (long long)ta, (long long)tb, (long long)da, (long long)db, far_max, (long long)far_n, (long long)far_at, near_max, (long long)near_n);
        if (na != nb || ta != tb || da != 0 || far_max > 1e-3 || near_max > 0.05) bad = 1;
        free(a); free(b);
    }
    demit("DB3", !any ? "FAIL" : bad ? "FAIL" : "PASS");
}
/* DB4: audio cancellation while reading an overlap fixture in 1-frame pulls (overlap path hot) */
typedef struct acw { host *h; const char *file; volatile int started, done; int status; double t_end; long iters; } acw;
static void acancel_worker(void *p) {
    acw *c = (acw *)p;
    char err[256];
    bbf_media_reader *r = NULL;
    bbf_audio_format w = AF(16000, 1, BBF_SAMPLE_F32);
    int rc = c->h->t->open(c->h->m, c->file, 0, &r, err, sizeof err);
    if (rc) { c->status = rc; c->t_end = qa_now_ms(); c->done = 1; return; }
    c->started = 1;
    for (;;) {
        bbf_audio_buffer b;
        rc = c->h->t->read_audio(r, &w, 1, &b);
        if (rc == BBF_E_NOT_FOUND) { rc = c->h->t->seek(r, TM(0, 1, 1)); if (rc) break; continue; }
        if (rc) break;
        b.release(&b);
        c->iters++;
    }
    c->status = rc; c->t_end = qa_now_ms();
    c->h->t->close(r);
    c->done = 1;
}
static void n1_cancel(host *h, const char *qfx) {
    static const int delays[] = { 0, 3, 17, 60, 150 };
    char p[1200];
    size_t i;
    int bad = 0;
    snprintf(p, sizeof p, "%s/ovmulti_ramp.mkv", qfx);
    if (!qa_file_exists(p)) { dnote("ovmulti_ramp.mkv missing"); demit("DB4", "FAIL"); return; }
    for (i = 0; i < sizeof delays / sizeof *delays; i++) {
        acw c;
        qa_thread *th;
        double tc;
        int k, aw;
        memset(&c, 0, sizeof c);
        c.h = h; c.file = p;
        th = qa_thread_start(acancel_worker, &c);
        for (k = 0; k < 400 && !c.started && !c.done; k++) qa_sleep_ms(5);
        qa_sleep_ms(delays[i]);
        tc = qa_now_ms();
        h->d->cancel_all(h->m);
        for (k = 0; k < 300 && !c.done; k++) qa_sleep_ms(10);
        if (!c.done) { dnote("delay %d: HANG (active_work %d)", delays[i], h->d->active_work(h->m)); demit("DB4", "FAIL"); fflush(stdout); _Exit(3); }
        qa_thread_join(th);
        aw = h->d->active_work(h->m);
        dnote("delay %d: status %d after %ld pulls, latency %.1f ms, active_work %d", delays[i], c.status, c.iters, c.t_end - tc, aw);
        if (c.status != BBF_CANCELLED || c.t_end - tc > 250 || aw != 0) bad = 1;
    }
    {   /* a reader opened after the cancellations works and is still exact */
        id_scan s;
        id_scan_file(h, p, 4800, -1, -1, &s);
        if (!id_ok(&s, 480000, 0)) { bad = 1; id_note("after cancel: ovmulti_ramp.mkv", 4800, &s); }
        else dnote("reader opened afterwards: identity exact over 480000 samples");
    }
    demit("DB4", bad ? "FAIL" : "PASS");
}
static int cmd_n1(const char *qfx) {
    host h;
    char err[512];
    int rc, aw, u;
    if ((rc = host_load(&h, err, sizeof err))) { printf("{\"id\":\"load\",\"result\":\"FAIL\",\"detail\":\"%d\"}\n", rc); return 2; }
    n1_identity(&h, qfx);
    n1_seeks(&h, qfx);
    n1_resample(&h, qfx);
    n1_cancel(&h, qfx);
    aw = h.d->active_work(h.m);
    u = host_unload(&h);
    g_dl = 0; dnote("active_work %d, unload %d", aw, u);
    demit("DB0", aw == 0 && u == 0 ? "PASS" : "FAIL");
    return g_dfail ? 1 : 0;
}

int main(int argc, char **argv) {
    g_logmx = qa_mutex_new();
    g_only = getenv("QA_ONLY");
    qa_set_default_dll_dirs();
    if (argc < 4) {
        fprintf(stderr, "usage: qa_media suite|fuzz1|reload|perf <module> <runtime_dir> ...\n");
        return 2;
    }
    if (qa_abs_path(argv[2], g_mod, sizeof g_mod)) snprintf(g_mod, sizeof g_mod, "%s", argv[2]);
    if (qa_abs_path(argv[3], g_rt, sizeof g_rt)) snprintf(g_rt, sizeof g_rt, "%s", argv[3]);
    if (!strcmp(argv[1], "suite") && argc >= 7) return cmd_suite(argv[4], argv[5], argv[6]);
    if (!strcmp(argv[1], "fuzz1") && argc >= 5) return cmd_fuzz1(argv[4]);
    if (!strcmp(argv[1], "reload") && argc >= 7) return cmd_reload(argv[4], atoi(argv[5]), argv[6]);
    if (!strcmp(argv[1], "perf") && argc >= 5) return cmd_perf(argv[4]);
    if (!strcmp(argv[1], "cancel_read") && argc >= 7) return cmd_vcancel(argv[4], 0, atoi(argv[5]), atoi(argv[6]));
    if (!strcmp(argv[1], "n1") && argc >= 5) return cmd_n1(argv[4]);
    if (!strcmp(argv[1], "delta") && argc >= 6) return cmd_delta(argv[4], argv[5]);
    if (!strcmp(argv[1], "memprobe") && argc >= 6) return cmd_memprobe(argv[4], atoi(argv[5]));
    if (!strcmp(argv[1], "cancel_seek") && argc >= 7) return cmd_vcancel(argv[4], 1, atoi(argv[5]), atoi(argv[6]));
    fprintf(stderr, "bad arguments\n");
    return 2;
}
