/* PH06-H-QA01 independent asr@1 acceptance host (QA-owned; not derived from engines/asr/harness).
 *
 * Built with MSVC (cl, C11) against the frozen headers include/bbf/bbf_module.h and
 * contracts/v1/native/bbf_interop_v1.h, so the ABI is exercised by a second compiler (the author's harness and the
 * module's Rust abi.rs are checked against GCC/rustc layouts only).
 *
 *   qa_asr_host suite --module DLL --packages ROOT --clips LIST.tsv --out DIR [--long-min N] [--quick]
 *   qa_asr_host bench --module DLL --packages ROOT --model ID --list LIST.tsv --out FILE.jsonl
 *   qa_asr_host one   --module DLL --packages ROOT --model ID --wav WAV --out FILE.json
 *
 * LIST.tsv: id<TAB>wav path (16 kHz mono PCM16 or float WAV, as the PR #7 fixtures).
 * Every case writes one JSON line to DIR/results.jsonl: {"id","status":PASS|FAIL|INFO,"details",...}; engine results
 * are written to DIR/out/<case>.json for schema validation and cross-case comparison by qa_check.py.
 */
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <stddef.h>
#include <stdarg.h>
#include "bbf/bbf_module.h"
#include "bbf/bbf_platform.h"
#include "bbf_interop_v1.h"   /* contracts/v1/native, frozen */

/* ------------------------------------------------------------------ compile-time ABI expectations (x64) */
_Static_assert(sizeof(void *) == 8, "x64 only");
_Static_assert(sizeof(bbf_pcm_source_v1) == 40, "bbf_pcm_source_v1 x64 size");
_Static_assert(offsetof(bbf_pcm_source_v1, total_frames) == 8, "pcm.total_frames");
_Static_assert(offsetof(bbf_pcm_source_v1, start_us) == 16, "pcm.start_us");
_Static_assert(offsetof(bbf_pcm_source_v1, read) == 24, "pcm.read");
_Static_assert(offsetof(bbf_pcm_source_v1, ctx) == 32, "pcm.ctx");
_Static_assert(sizeof(bbf_asr_v1) == 40, "bbf_asr_v1 x64 size");
_Static_assert(BBF_ASR_V1_MIN_SIZE == 40, "BBF_ASR_V1_MIN_SIZE");
_Static_assert(offsetof(bbf_asr_v1, transcribe) == 32, "asr.transcribe");
_Static_assert(offsetof(bbf_asr_v1, free_mem) == offsetof(bbf_engine_v1, free_mem), "engine prefix");
_Static_assert(sizeof(bbf_progress) == 24, "bbf_progress");
_Static_assert(sizeof(bbf_host_api) == 56, "bbf_host_api");
_Static_assert(sizeof(bbf_mod_resources) == 32, "bbf_mod_resources");
_Static_assert(sizeof(bbf_module_desc) == 96, "bbf_module_desc");

#define MODEL_V15 "bb.asr.fa.shenava-rizeh-v1.5"
#define MODEL_ENFA "bb.asr.fa.tinyasr-en-fa"
#define MODEL_V16 "bb.asr.fa.shenava-rizeh-v1.6"
#define SR 16000

/* ------------------------------------------------------------------ util */
static double now_ms(void) {
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
}
static void sleep_ms(int ms) { Sleep((DWORD)ms); }

typedef struct { SIZE_T priv, ws, peak_ws, peak_priv; DWORD handles, threads; } procmem;
static DWORD thread_count(void) {
    DWORD pid = GetCurrentProcessId(), n = 0;
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 te;
    if (s == INVALID_HANDLE_VALUE) return 0;
    te.dwSize = sizeof te;
    if (Thread32First(s, &te)) do { if (te.th32OwnerProcessID == pid) n++; } while (Thread32Next(s, &te));
    CloseHandle(s);
    return n;
}
static procmem pmem(void) {
    procmem m;
    PROCESS_MEMORY_COUNTERS_EX c;
    memset(&m, 0, sizeof m);
    memset(&c, 0, sizeof c);
    c.cb = sizeof c;
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&c, sizeof c);
    m.priv = c.PrivateUsage; m.ws = c.WorkingSetSize; m.peak_ws = c.PeakWorkingSetSize; m.peak_priv = c.PeakPagefileUsage;
    GetProcessHandleCount(GetCurrentProcess(), &m.handles);
    m.threads = thread_count();
    return m;
}
static double mb(SIZE_T b) { return (double)b / 1e6; }
/* background sampler: peak private bytes / working set since the last reset (per-case peaks; PeakWorkingSetSize is
 * process-lifetime and cannot be reset) */
static volatile SIZE_T g_pk_priv, g_pk_ws;
static volatile LONG g_sampler_stop;
static DWORD WINAPI sampler(LPVOID a) {
    (void)a;
    while (!g_sampler_stop) {
        PROCESS_MEMORY_COUNTERS_EX c;
        memset(&c, 0, sizeof c); c.cb = sizeof c;
        if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&c, sizeof c)) {
            if (c.PrivateUsage > g_pk_priv) g_pk_priv = c.PrivateUsage;
            if (c.WorkingSetSize > g_pk_ws) g_pk_ws = c.WorkingSetSize;
        }
        Sleep(5);
    }
    return 0;
}
static void peak_reset(void) { procmem m = pmem(); g_pk_priv = m.priv; g_pk_ws = m.ws; }

/* JSON string escaping for details */
static void jesc(FILE *f, const char *s) {
    fputc('"', f);
    for (; s && *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { fputc('\\', f); fputc(c, f); }
        else if (c < 0x20) fprintf(f, "\\u%04x", c);
        else fputc(c, f);
    }
    fputc('"', f);
}

static FILE *g_res;
static char g_out[1024];
static int g_pass, g_fail, g_info;
static void rec(const char *id, const char *status, const char *fmt, ...) {
    char d[4096];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(d, sizeof d, fmt, ap);
    va_end(ap);
    if (!strcmp(status, "PASS")) g_pass++; else if (!strcmp(status, "FAIL")) g_fail++; else g_info++;
    printf("%-4s %-6s %s\n", status, id, d);
    fflush(stdout);
    if (g_res) {
        fprintf(g_res, "{\"id\":");
        jesc(g_res, id);
        fprintf(g_res, ",\"status\":\"%s\",\"details\":", status);
        jesc(g_res, d);
        fprintf(g_res, "}\n");
        fflush(g_res);
    }
}
#define CHECK(id, cond, ...) rec(id, (cond) ? "PASS" : "FAIL", __VA_ARGS__)

static void save(const char *name, const char *json) {
    char p[1200];
    FILE *f;
    if (!json) return;
    snprintf(p, sizeof p, "%s\\out\\%s.json", g_out, name);
    if ((f = fopen(p, "wb"))) { fwrite(json, 1, strlen(json), f); fclose(f); }
}

/* ------------------------------------------------------------------ WAV (PCM16 / float32, mono 16 kHz) */
static float *read_wav(const char *path, int64_t *frames) {
    FILE *f = fopen(path, "rb");
    unsigned char h[12];
    float *out = NULL;
    int fmt = 0, bits = 0, ch = 0, rate = 0;
    *frames = 0;
    if (!f) return NULL;
    if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) { fclose(f); return NULL; }
    for (;;) {
        unsigned char c[8];
        uint32_t len;
        if (fread(c, 1, 8, f) != 8) break;
        len = c[4] | c[5] << 8 | c[6] << 16 | (uint32_t)c[7] << 24;
        if (!memcmp(c, "fmt ", 4)) {
            unsigned char b[64];
            uint32_t n = len < 64 ? len : 64;
            if (fread(b, 1, n, f) != n) break;
            if (len > n) fseek(f, (long)(len - n), SEEK_CUR);
            fmt = b[0] | b[1] << 8; ch = b[2] | b[3] << 8; rate = b[4] | b[5] << 8 | b[6] << 16 | b[7] << 24; bits = b[14] | b[15] << 8;
            if (fmt == 0xFFFE && n >= 26) fmt = b[24] | b[25] << 8;
        } else if (!memcmp(c, "data", 4)) {
            int bps = bits / 8;
            int64_t n;
            unsigned char *raw;
            int64_t i;
            if (ch != 1 || rate != SR || !(fmt == 1 && bits == 16) && !(fmt == 3 && bits == 32)) break;
            n = len / (uint32_t)bps;
            raw = (unsigned char *)malloc((size_t)len + 1);
            out = (float *)malloc((size_t)(n > 0 ? n : 1) * sizeof(float));
            if (!raw || !out || fread(raw, 1, len, f) != len) { free(raw); free(out); out = NULL; break; }
            for (i = 0; i < n; i++) {
                if (fmt == 1) out[i] = (float)(int16_t)(raw[2 * i] | raw[2 * i + 1] << 8) / 32768.0f;
                else memcpy(&out[i], raw + 4 * i, 4);
            }
            free(raw);
            *frames = n;
            break;
        } else {
            fseek(f, (long)(len + (len & 1)), SEEK_CUR);
        }
    }
    fclose(f);
    return out;
}

/* ------------------------------------------------------------------ host */
static char g_packages[1024];
static volatile LONG g_log_n, g_log_err;
static char g_diag[8192];  /* last "transcribe ..." diagnostic */
static CRITICAL_SECTION g_log_cs;
static DWORD g_main_thread;
static volatile LONG g_log_wrong_thread;
static void h_log(int level, const char *mid, const char *msg) {
    InterlockedIncrement(&g_log_n);
    if (level >= 3) InterlockedIncrement(&g_log_err);
    (void)mid;
    EnterCriticalSection(&g_log_cs);
    if (msg && !strncmp(msg, "transcribe ", 11)) snprintf(g_diag, sizeof g_diag, "%s", msg);
    LeaveCriticalSection(&g_log_cs);
    if (getenv("QA_VERBOSE")) fprintf(stderr, "  [L%d] %s\n", level, msg ? msg : "");
}
static const void *h_require(const char *a, const char *b, bbf_module_inst **p) { (void)a; (void)b; if (p) *p = NULL; return NULL; }
static const char *h_path(int k) { return k == BBF_ROOT_PACKAGES ? g_packages : ""; }
static const char *h_locale(void) { return "fa"; }
static int h_net(void) { return 0; }

typedef struct {
    HMODULE lib;
    const bbf_module_desc *d;
    bbf_module_inst *m;
    const bbf_asr_v1 *t;
    bbf_host_api api;
} host;

static void api_init(bbf_host_api *a) {
    memset(a, 0, sizeof *a);
    a->abi = BBF_MODULE_ABI; a->size = (uint32_t)sizeof *a; a->core_api = 1;
    a->log = h_log; a->require = h_require; a->path = h_path; a->locale = h_locale; a->network_available = h_net;
}

static char g_dll[1024];
static int host_load(host *h, char *err, size_t cap) {
    bbf_module_entry_fn e;
    int rc;
    memset(h, 0, sizeof *h);
    if (!(h->lib = LoadLibraryA(g_dll))) { snprintf(err, cap, "LoadLibrary %lu", GetLastError()); return BBF_E_MODULE; }
    e = (bbf_module_entry_fn)(void *)GetProcAddress(h->lib, BBF_MODULE_ENTRY_SYMBOL);
    if (!e || !(h->d = e(BBF_MODULE_ABI))) { snprintf(err, cap, "entry"); return BBF_E_MODULE; }
    api_init(&h->api);
    if ((rc = h->d->create(&h->api, "", &h->m, err, cap)) != BBF_OK) return rc;
    h->t = (const bbf_asr_v1 *)h->d->query(h->m, BBF_CAP_ASR_V1);
    return h->t ? BBF_OK : BBF_E_INCOMPATIBLE;
}
static int wait_idle(host *h, int ms) {
    double t0 = now_ms();
    while (h->d->active_work(h->m) != 0) {
        if (now_ms() - t0 > ms) return -1;
        sleep_ms(2);
    }
    return (int)(now_ms() - t0);
}
static int host_unload(host *h) {
    if (h->m) {
        if (wait_idle(h, 10000) < 0) return BBF_E_BUSY;
        h->d->destroy(h->m);
        h->m = NULL;
    }
    if (h->lib) { if (!FreeLibrary(h->lib)) return BBF_E_MODULE; h->lib = NULL; }
    return BBF_OK;
}

/* ------------------------------------------------------------------ PCM sources (independent implementation) */
typedef enum { PAT_FULL, PAT_IRREG, PAT_ONE, PAT_PRIME } pull_pattern;
typedef struct seg { const float *pcm; int64_t n; int64_t gap_before; } seg; /* gap_before frames of silence */
typedef struct {
    bbf_pcm_source_v1 pcm;
    /* content: a list of segments (each preceded by silence), optionally repeated to `length` */
    seg segs[256];
    int nseg;
    int64_t content_len;   /* one pass */
    int64_t length;        /* total frames delivered */
    int loop;
    float noise;           /* add uniform noise of this amplitude (silence tests) */
    pull_pattern pat;
    uint32_t rng;
    int64_t pos;
    /* faults */
    int64_t err_at; int err_rc; int err_with_frames;
    int64_t cancel_rc_at;                 /* read returns BBF_CANCELLED from here */
    int64_t flag_at; volatile int *flag;   /* set *flag when pos reaches flag_at */
    double flag_set_ms;
    int read_sleep_ms;                     /* block in every read (host decoding) */
    int64_t sleep_from;
    /* observations */
    int64_t reads, reads_after_end, reads_after_error, over_max, bad_args, wrong_thread, zero_max;
    uint32_t max_req;
    int ended, errored, live;
    DWORD owner;
    int64_t reads_while_not_live;
} qsrc;

static uint32_t xr(uint32_t *s) { *s ^= *s << 13; *s ^= *s >> 17; *s ^= *s << 5; return *s; }
static float qsample(qsrc *s, int64_t i) {
    int64_t k = s->loop && s->content_len > 0 ? i % s->content_len : i;
    int j;
    float v = 0.0f;
    for (j = 0; j < s->nseg; j++) {
        if (k < s->segs[j].gap_before) break;
        k -= s->segs[j].gap_before;
        if (k < s->segs[j].n) { v = s->segs[j].pcm[k]; break; }
        k -= s->segs[j].n;
    }
    if (s->noise > 0) v += s->noise * ((float)(xr(&s->rng) & 0xffff) / 32768.0f - 1.0f);
    return v;
}
static int qread(void *ctx, float *dst, uint32_t max, uint32_t *got) {
    qsrc *s = (qsrc *)ctx;
    uint32_t n, i;
    s->reads++;
    if (!s->live) s->reads_while_not_live++;
    if (GetCurrentThreadId() != s->owner) s->wrong_thread++;
    if (s->ended) s->reads_after_end++;
    if (s->errored) s->reads_after_error++;
    if (max > BBF_ASR_PCM_MAX_PULL_FRAMES) s->over_max++;
    if (max > s->max_req) s->max_req = max;
    if (!dst || !got) { s->bad_args++; return BBF_E_ARG; }
    if (max == 0) { s->zero_max++; *got = 0; return BBF_E_ARG; }
    *got = 0;
    if (s->read_sleep_ms > 0 && s->pos >= s->sleep_from) sleep_ms(s->read_sleep_ms);
    if (s->flag && s->flag_at >= 0 && s->pos >= s->flag_at && !*s->flag) { *s->flag = 1; s->flag_set_ms = now_ms(); }
    if (s->cancel_rc_at >= 0 && s->pos >= s->cancel_rc_at) { s->errored = 1; return BBF_CANCELLED; }
    if (s->err_at >= 0 && s->pos >= s->err_at) { s->errored = 1; return s->err_rc; }
    switch (s->pat) {
    case PAT_FULL: n = max; break;
    case PAT_ONE: n = 1; break;
    case PAT_PRIME: { static const uint32_t P[] = {1, 7, 160, 479, 3, 16000, 13, 99991, 2, 31, 4001, 479999}; n = P[s->reads % 12]; if (n > max) n = max; break; }
    default: n = 1 + xr(&s->rng) % max; break;
    }
    if ((int64_t)n > s->length - s->pos) n = (uint32_t)(s->length - s->pos);
    if (s->err_at >= 0 && s->err_with_frames && s->pos + n > s->err_at) {
        /* deliver frames AND fail in the same call (contract: any non-OK status stops; frames must be ignored) */
        n = (uint32_t)(s->err_at - s->pos);
        for (i = 0; i < n; i++) dst[i] = qsample(s, s->pos + i);
        s->pos += n; *got = n; s->errored = 1;
        return s->err_rc;
    }
    for (i = 0; i < n; i++) dst[i] = qsample(s, s->pos + i);
    s->pos += n;
    *got = n;
    if (n == 0) s->ended = 1;
    return BBF_OK;
}
static void qsrc_init(qsrc *s, int64_t length, int declare, int64_t start_us) {
    memset(s, 0, sizeof *s);
    s->pcm.abi = BBF_INTEROP_ABI; s->pcm.size = (uint32_t)sizeof s->pcm;
    s->pcm.total_frames = declare ? length : -1;
    s->pcm.start_us = start_us;
    s->pcm.read = qread; s->pcm.ctx = s;
    s->length = length; s->rng = 0x9E3779B9u;
    s->err_at = s->cancel_rc_at = s->flag_at = -1;
}
static void qsrc_add(qsrc *s, const float *pcm, int64_t n, int64_t gap) {
    s->segs[s->nseg].pcm = pcm; s->segs[s->nseg].n = n; s->segs[s->nseg].gap_before = gap;
    s->nseg++;
    s->content_len += n + gap;
}

/* progress recorder */
typedef struct { volatile int cancel; int64_t reports, bad_thread, nonmono, out_of_range; double last; DWORD owner; double first_ms; } qprog;
static void qreport(void *u, double f, const char *stage) {
    qprog *p = (qprog *)u;
    (void)stage;
    p->reports++;
    if (!p->first_ms) p->first_ms = now_ms();
    if (GetCurrentThreadId() != p->owner) p->bad_thread++;
    if (f != -1.0 && (f < 0 || f > 1)) p->out_of_range++;
    if (f >= 0) { if (f + 1e-12 < p->last) p->nonmono++; p->last = f; }
}
static void qprog_init(bbf_progress *bp, qprog *p) {
    memset(p, 0, sizeof *p);
    bp->user = p; bp->report = qreport; bp->cancel = &p->cancel;
    p->owner = GetCurrentThreadId();
}

/* ------------------------------------------------------------------ requests */
static unsigned g_uuid_ctr = 1;
static void uuid(char *o) {
    unsigned c = g_uuid_ctr++;
    sprintf(o, "%08x-%04x-4%03x-8%03x-%012llx", 0x51a00000u + c, c & 0xffff, c & 0xfff, (c * 7) & 0xfff, (unsigned long long)c * 2654435761ull);
}
static char *treq(const char *model, const char *lang, int64_t total, int64_t start_us, const char *word_timing, const char *extra) {
    char rid[40], tid[40], aid[40], tot[32];
    char *b = (char *)malloc(4096);
    uuid(rid); uuid(tid); uuid(aid);
    if (total < 0) strcpy(tot, "null"); else sprintf(tot, "%lld", (long long)total);
    snprintf(b, 4096,
             "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"%s\",\"capability\":\"asr@1\",\"operation\":\"transcribe\","
             "\"deadline_ms\":%s,\"input\":{\"schema\":\"blueberry.asr_transcribe_request.v1\",\"transcript_id\":\"%s\",\"content_id\":null,"
             "\"source\":{\"asset_id\":\"%s\",\"asset_sha256\":\"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\","
             "\"audio_stream\":0,\"range_us\":null},\"audio\":{\"transport\":\"host_pcm_stream\",\"sample_rate\":16000,\"channels\":1,"
             "\"sample_format\":\"f32\",\"total_frames\":%s,\"start_us\":%lld},\"language\":\"%s\",\"model_package_id\":\"%s\","
             "\"word_timing\":\"%s\"}}",
             rid, extra ? extra : "null", tid, aid, tot, (long long)start_us, lang, model, word_timing);
    return b;
}
static char *lreq(const char *lang) {
    char rid[40];
    char *b = (char *)malloc(1024);
    uuid(rid);
    snprintf(b, 1024, "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"%s\",\"capability\":\"asr@1\",\"operation\":\"list_models\","
                      "\"deadline_ms\":null,\"input\":{\"schema\":\"blueberry.asr_list_models_request.v1\",\"language\":%s}}", rid, lang);
    return b;
}

typedef struct { int rc; char *out; char err[512]; double ms; } tres;
static tres run_t(host *h, const char *req, qsrc *s, bbf_progress *p) {
    tres r;
    double t0;
    memset(&r, 0, sizeof r);
    s->owner = GetCurrentThreadId();
    if (p) ((qprog *)p->user)->owner = s->owner;
    s->live = 1;
    t0 = now_ms();
    r.rc = h->t->transcribe(h->m, req, &s->pcm, p, &r.out, r.err, sizeof r.err);
    r.ms = now_ms() - t0;
    s->live = 0;
    return r;
}
static void rfree(host *h, tres *r) { if (r->out) h->t->free_mem(r->out); r->out = NULL; }

static int count_sub(const char *s, const char *pat) { int n = 0; size_t l = strlen(pat); while (s && (s = strstr(s, pat))) { n++; s += l; } return n; }
/* the JSON array value of "key":[...] (bracket matching outside strings); malloc'd, "" when absent */
static char *arr(const char *res, const char *key) {
    char k[64];
    const char *p, *q;
    int depth = 0, instr = 0;
    char *o;
    snprintf(k, sizeof k, "\"%s\":[", key);
    p = res ? strstr(res, k) : NULL;
    if (!p) return _strdup("");
    p += strlen(k) - 1;
    for (q = p; *q; q++) {
        if (instr) { if (*q == '\\' && q[1]) q++; else if (*q == '"') instr = 0; continue; }
        if (*q == '"') instr = 1;
        else if (*q == '[') depth++;
        else if (*q == ']' && --depth == 0) { q++; break; }
    }
    o = (char *)malloc((size_t)(q - p) + 1);
    memcpy(o, p, (size_t)(q - p)); o[q - p] = 0;
    return o;
}
/* segments + words arrays: the content and timing of a transcript without its volatile ids/timestamps */
static char *norm(const char *res) {
    char *a = arr(res, "segments"), *b = arr(res, "words");
    size_t n = strlen(a) + strlen(b) + 2;
    char *o = (char *)malloc(n);
    snprintf(o, n, "%s|%s", a, b);
    free(a); free(b);
    return o;
}
static int same(const char *a, const char *b) { char *x, *y; int r; if (!a || !b) return 0; x = norm(a); y = norm(b); r = !strcmp(x, y) && strlen(x) > 4; free(x); free(y); return r; }
/* copy of norm() with every number after "_us": removed (structure + text only) */
static char *strip_times(const char *n) {
    char *o = (char *)malloc(strlen(n) + 1), *w = o;
    const char *p = n;
    while (*p) {
        if (!strncmp(p, "_us\":", 5)) { memcpy(w, p, 5); w += 5; p += 5; while (*p == '-' || (*p >= '0' && *p <= '9')) p++; continue; }
        *w++ = *p++;
    }
    *w = 0;
    return o;
}
/* b == a shifted by d microseconds (|error| <= tol), identical text/structure */
static int shifted_tol(const char *a, const char *b, long long d, long long tol, int *ntimes, long long *maxerr) {
    char *na, *nb, *sa, *sb;
    const char *pa, *pb;
    int n = 0, ok;
    long long me = 0;
    if (!a || !b) return 0;
    na = norm(a); nb = norm(b); sa = strip_times(na); sb = strip_times(nb);
    ok = !strcmp(sa, sb) && strlen(sa) > 4;
    pa = na; pb = nb;
    while (ok) {
        const char *qa = strstr(pa, "_us\":"), *qb = strstr(pb, "_us\":");
        long long va, vb, e;
        if (!qa || !qb) { ok = !qa && !qb; break; }
        va = _strtoi64(qa + 5, NULL, 10); vb = _strtoi64(qb + 5, NULL, 10);
        e = vb - (va + d); if (e < 0) e = -e;
        if (e > me) me = e;
        if (e > tol) ok = 0;
        n++;
        pa = qa + 5; pb = qb + 5;
    }
    if (ntimes) *ntimes = n;
    if (maxerr) *maxerr = me;
    free(na); free(nb); free(sa); free(sb);
    return ok && n > 0;
}
static int shifted(const char *a, const char *b, long long d, int *ntimes) { return shifted_tol(a, b, d, 0, ntimes, NULL); }

/* ------------------------------------------------------------------ clips */
typedef struct { char id[128]; char wav[1024]; float *pcm; int64_t n; } clip;
static clip g_clips[600];
static int g_nclips;
static int load_list(const char *list, int maxn) {
    FILE *f = fopen(list, "r");
    char line[2048];
    g_nclips = 0;
    if (!f) return 0;
    while (fgets(line, sizeof line, f) && g_nclips < maxn) {
        char *tab = strchr(line, '\t'), *nl;
        if (!tab) continue;
        *tab++ = 0;
        if ((nl = strpbrk(tab, "\r\n"))) *nl = 0;
        snprintf(g_clips[g_nclips].id, sizeof g_clips[0].id, "%s", line);
        snprintf(g_clips[g_nclips].wav, sizeof g_clips[0].wav, "%s", tab);
        g_clips[g_nclips].pcm = read_wav(tab, &g_clips[g_nclips].n);
        if (g_clips[g_nclips].pcm) g_nclips++;
    }
    fclose(f);
    return g_nclips;
}

/* ------------------------------------------------------------------ threads */
typedef struct { host *h; const char *req; qsrc *s; bbf_progress *p; qprog *pr; tres r; HANDLE th; } job;
static DWORD WINAPI job_main(LPVOID a) {
    job *j = (job *)a;
    j->s->owner = GetCurrentThreadId();
    if (j->p) j->pr->owner = j->s->owner;
    j->r = run_t(j->h, j->req, j->s, j->p);
    return 0;
}
static void job_start(job *j) { j->th = CreateThread(NULL, 0, job_main, j, 0, NULL); }
static void job_join(job *j) { WaitForSingleObject(j->th, INFINITE); CloseHandle(j->th); }

/* ------------------------------------------------------------------ suite */
static int g_long_min = 60;
static int g_quick;

static void suite_abi(void) {
    host h;
    char err[256];
    HMODULE lib = LoadLibraryA(g_dll);
    bbf_module_entry_fn e = lib ? (bbf_module_entry_fn)(void *)GetProcAddress(lib, BBF_MODULE_ENTRY_SYMBOL) : NULL;
    const bbf_module_desc *d;
    bbf_host_api a;
    bbf_module_inst *m = NULL, *m2 = NULL;
    int rc;
    CHECK("Q001", lib && e, "LoadLibrary + GetProcAddress(bbf_module_entry) (exports checked separately by dumpbin)");
    if (!e) return;
    CHECK("Q002", e(0) == NULL && e(2) == NULL && e(0xFFFFFFFFu) == NULL, "entry(0|2|~0) -> NULL");
    d = e(BBF_MODULE_ABI);
    CHECK("Q003", d && d->abi == BBF_MODULE_ABI && d->size >= BBF_MODULE_DESC_MIN_SIZE && d->size == sizeof(bbf_module_desc) &&
                      !strcmp(d->id, "bb.asr") && !strcmp(d->version, "1.0.0") && !strcmp(d->provides, "asr@1") &&
                      d->requires_caps && !strcmp(d->requires_caps, "") && d->core_api_min == 1 && d->core_api_max == 1 &&
                      d->create && d->destroy && d->query && d->active_work && d->cancel_all && d->resources,
          "descriptor abi=%u size=%u(MSVC sizeof %zu, min %zu) id=%s version=%s provides=%s core %u..%u", d ? d->abi : 0, d ? d->size : 0,
          sizeof(bbf_module_desc), (size_t)BBF_MODULE_DESC_MIN_SIZE, d ? d->id : "", d ? d->version : "", d ? d->provides : "",
          d ? d->core_api_min : 0, d ? d->core_api_max : 0);
    if (!d) return;
    /* create negatives: each must leave no instance behind */
    api_init(&a); a.abi = 2;
    rc = d->create(&a, "", &m, err, sizeof err);
    CHECK("Q004", rc == BBF_E_INCOMPATIBLE && m == NULL, "create with host abi 2 -> %d (want E_INCOMPATIBLE)", rc);
    api_init(&a); a.size = 16;
    rc = d->create(&a, "", &m, err, sizeof err);
    CHECK("Q005", rc == BBF_E_INCOMPATIBLE && m == NULL, "create with host api size 16 -> %d", rc);
    api_init(&a); a.core_api = 2;
    rc = d->create(&a, "", &m, err, sizeof err);
    CHECK("Q006", rc == BBF_E_INCOMPATIBLE && m == NULL, "create with core_api 2 -> %d", rc);
    rc = d->create(NULL, "", &m, err, sizeof err);
    CHECK("Q007", rc == BBF_E_ARG && m == NULL, "create(NULL host) -> %d", rc);
    api_init(&a);
    rc = d->create(&a, "", NULL, err, sizeof err);
    CHECK("Q008", rc == BBF_E_ARG, "create(out=NULL) -> %d", rc);
    rc = d->create(&a, "", &m, NULL, 0);
    CHECK("Q009", rc == BBF_OK && m, "create after the failed attempts (err=NULL,0) -> %d", rc);
    rc = d->create(&a, "", &m2, err, sizeof err);
    CHECK("Q010", rc == BBF_E_STATE && m2 == NULL, "second create in process -> %d (one instance per process, documented)", rc);
    {
        const bbf_asr_v1 *t = (const bbf_asr_v1 *)d->query(m, "asr@1");
        CHECK("Q011", t && t->abi == BBF_INTEROP_ABI && t->size == BBF_ASR_V1_MIN_SIZE && t->describe && t->run && t->free_mem && t->transcribe,
              "query(asr@1): abi %u size %u (min %zu)", t ? t->abi : 0, t ? t->size : 0, (size_t)BBF_ASR_V1_MIN_SIZE);
        CHECK("Q012", !d->query(m, "asr@2") && !d->query(m, "media@1") && !d->query(m, "asr@1 ") && !d->query(m, "") && !d->query(m, NULL) &&
                          !d->query((bbf_module_inst *)(uintptr_t)0x1000, "asr@1") && !d->query(NULL, "asr@1"),
              "query of other ids / NULL / foreign instance -> NULL");
        if (t) {
            char *o = (char *)1;
            bbf_mod_resources r;
            int aw;
            CHECK("Q013", t->describe(NULL, &o) == BBF_E_ARG && t->describe(m, NULL) == BBF_E_ARG &&
                              t->describe((bbf_module_inst *)(uintptr_t)0x1000, &o) == BBF_E_ARG, "describe argument checks");
            o = NULL;
            rc = t->describe(m, &o);
            aw = d->active_work(m);
            CHECK("Q014", rc == BBF_OK && o && strstr(o, "\"blueberry.engine_manifest.v1\"") && aw == 1,
                  "describe ok; held manifest string counted in active_work=%d", aw);
            save("q014_describe", o);
            d->destroy(m); /* refused: result held */
            CHECK("Q015", d->active_work(m) == 1 && d->query(m, "asr@1") == t, "destroy() with a held result is refused; instance still usable");
            t->free_mem(o);
            t->free_mem(o); /* double free ignored */
            {
                char *foreign = (char *)malloc(64);
                strcpy(foreign, "host-owned");
                t->free_mem(foreign);
                CHECK("Q016", !strcmp(foreign, "host-owned") && d->active_work(m) == 0, "free_mem: double/foreign/NULL ignored (foreign buffer intact), active_work 0");
                free(foreign);
                t->free_mem(NULL);
            }
            memset(&r, 0, sizeof r); r.abi = 1; r.size = 8; r.worker_threads = 77;
            d->resources(m, &r);
            CHECK("Q017", r.worker_threads == 77, "resources() with a too-small struct leaves it untouched");
            memset(&r, 0, sizeof r); r.abi = 1; r.size = sizeof r;
            d->resources(m, &r);
            CHECK("Q018", r.worker_threads == 0 && r.open_handles == 0 && r.bytes_reserved == 0 && r.rendering == 0, "idle resources all zero");
        }
    }
    d->destroy(m);
    CHECK("Q019", d->active_work(m) == 0 && d->query(m, "asr@1") == NULL, "destroyed instance no longer answers");
    FreeLibrary(lib);
    CHECK("Q020", GetModuleHandleA("bb_asr.dll") == NULL, "image unmapped after FreeLibrary");
    (void)h;
}

static void suite_run(host *h) {
    char *o;
    char err[64];
    int rc;
    const char *bad[][2] = {
        {"{", "malformed JSON"},
        {"[]", "array"},
        {"{\"schema\":\"blueberry.engine_request.v1\"}", "missing keys"},
    };
    int i;
    char *r = lreq("null");
    o = NULL;
    rc = h->t->run(h->m, r, NULL, 0, NULL, &o, err, sizeof err);
    CHECK("Q030", rc == BBF_OK && o && count_sub(o, "\"package_id\"") >= 3, "list_models(null) rc=%d, %d packs", rc, o ? count_sub(o, "\"package_id\"") : -1);
    save("q030_list_all", o);
    h->t->free_mem(o); free(r);
    r = lreq("\"en\""); o = NULL;
    rc = h->t->run(h->m, r, NULL, 0, NULL, &o, err, sizeof err);
    CHECK("Q031", rc == BBF_OK && o && strstr(o, MODEL_ENFA) && !strstr(o, MODEL_V15), "list_models(en) -> only the en-fa pack");
    save("q031_list_en", o);
    h->t->free_mem(o); free(r);
    r = lreq("\"xx\""); o = NULL;
    rc = h->t->run(h->m, r, NULL, 0, NULL, &o, err, sizeof err);
    CHECK("Q032", rc == BBF_OK && o && strstr(o, "\"models\":[]"), "list_models(xx) -> empty list");
    save("q032_list_xx", o);
    h->t->free_mem(o);
    {
        const char *paths[1] = {"C:\\x"};
        o = NULL;
        rc = h->t->run(h->m, r, paths, 1, NULL, &o, err, sizeof err);
        CHECK("Q033", rc == BBF_E_ARG && o && strstr(o, "\"output\":null"), "list_models with local paths -> E_ARG + error result");
        save("q033_list_paths", o);
        h->t->free_mem(o);
    }
    free(r);
    for (i = 0; i < 3; i++) {
        o = (char *)1;
        rc = h->t->run(h->m, bad[i][0], NULL, 0, NULL, &o, err, sizeof err);
        CHECK(i == 0 ? "Q034" : i == 1 ? "Q035" : "Q036", (rc == BBF_E_FORMAT || rc == BBF_E_ARG) && o == NULL && err[0],
              "%s -> %d, out %s, err \"%.40s\"", bad[i][1], rc, o ? "set" : "NULL", err);
    }
    o = (char *)1;
    rc = h->t->run(h->m, "{\"a\":\"\xff\xfe\"}", NULL, 0, NULL, &o, err, sizeof err);
    CHECK("Q037", rc == BBF_E_FORMAT && o == NULL, "non-UTF-8 request -> %d", rc);
    /* transcribe through run */
    r = treq(MODEL_V15, "fa", 16000, 0, "required", NULL);
    o = NULL;
    rc = h->t->run(h->m, r, NULL, 0, NULL, &o, err, sizeof err);
    CHECK("Q038", rc == BBF_E_UNSUPPORTED && o, "run(transcribe) -> %d (needs the PCM table call)", rc);
    save("q038_run_transcribe", o);
    h->t->free_mem(o); free(r);
    /* err buffer truncation and canary */
    {
        char eb[8];
        memset(eb, 'Z', sizeof eb);
        o = NULL;
        rc = h->t->run(h->m, "{", NULL, 0, NULL, &o, eb, 4);
        CHECK("Q039", rc == BBF_E_FORMAT && eb[3] == 0 && eb[4] == 'Z' && eb[7] == 'Z', "errcap 4: NUL-terminated within cap, no overrun");
        rc = h->t->run(h->m, "{", NULL, 0, NULL, &o, eb, 1);
        CHECK("Q040", eb[0] == 0 && eb[1] != 0, "errcap 1: empty string only");
        rc = h->t->run(h->m, "{", NULL, 0, NULL, &o, NULL, 100);
        CHECK("Q041", rc == BBF_E_FORMAT, "err NULL with cap 100 tolerated");
    }
    /* run with NULL instance / NULL out */
    o = NULL;
    CHECK("Q042", h->t->run(NULL, "{}", NULL, 0, NULL, &o, err, sizeof err) == BBF_E_ARG && h->t->run(h->m, NULL, NULL, 0, NULL, &o, err, sizeof err) == BBF_E_ARG &&
                      h->t->run(h->m, "{}", NULL, 0, NULL, NULL, err, sizeof err) == BBF_E_ARG,
          "run(NULL inst | NULL request | NULL out) -> E_ARG");
    CHECK("Q043", h->d->active_work(h->m) == 0, "no result leaked by the run() cases (active_work %d)", h->d->active_work(h->m));
}

static const char *TB = "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"5a6b7c8d-9e0f-4a5b-9c6d-7e8f9a0b1c2d\",\"capability\":\"asr@1\","
                        "\"operation\":\"transcribe\",\"deadline_ms\":null,\"input\":%s}";
static void req_neg(host *h, const char *id, const char *input, int want_rc, const char *what) {
    char req[4096];
    qsrc s;
    tres r;
    snprintf(req, sizeof req, TB, input);
    qsrc_init(&s, 16000, 1, 0);
    r = run_t(h, req, &s, NULL);
    CHECK(id, r.rc == want_rc && s.reads == 0 && (want_rc == BBF_E_FORMAT ? r.out == NULL : r.out && strstr(r.out, "\"output\":null")),
          "%s -> %d (want %d), reads %lld, err \"%.60s\"", what, r.rc, want_rc, (long long)s.reads, r.err);
    if (r.out) { char n[64]; snprintf(n, sizeof n, "%s_neg", id); save(n, r.out); }
    rfree(h, &r);
}

static void suite_requests(host *h) {
    const char *INFMT = "{\"schema\":\"blueberry.asr_transcribe_request.v1\",\"transcript_id\":\"6a6b7c8d-9e0f-4a5b-9c6d-7e8f9a0b1c2d\",\"content_id\":null,"
                     "\"source\":{\"asset_id\":\"7a6b7c8d-9e0f-4a5b-9c6d-7e8f9a0b1c2d\",\"asset_sha256\":\"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\",\"audio_stream\":0,\"range_us\":null},"
                     "\"audio\":{\"transport\":\"host_pcm_stream\",\"sample_rate\":%s,\"channels\":1,\"sample_format\":\"f32\",\"total_frames\":%s,\"start_us\":%s},"
                     "\"language\":\"%s\",\"model_package_id\":\"%s\",\"word_timing\":\"%s\"%s}";
    char in[2048];
    qsrc s;
    tres r;
    bbf_pcm_source_v1 bad;
#define NEG(id, sr, tf, st, lang, model, wt, extra, rc, what) \
    snprintf(in, sizeof in, INFMT, sr, tf, st, lang, model, wt, extra); req_neg(h, id, in, rc, what)
    NEG("Q050", "16000", "16000", "0", "fa", "bb.asr.not-installed", "required", "", BBF_E_UNAVAILABLE, "model not installed");
    NEG("Q051", "16000", "16000", "0", "en", MODEL_V15, "required", "", BBF_E_UNSUPPORTED, "language the pack lacks");
    NEG("Q052", "44100", "16000", "0", "fa", MODEL_V15, "required", "", BBF_E_UNSUPPORTED, "sample_rate 44100");
    NEG("Q053", "16000", "15999", "0", "fa", MODEL_V15, "required", "", BBF_E_ARG, "request total_frames != source (A20 obligation)");
    NEG("Q054", "16000", "16000", "1", "fa", MODEL_V15, "required", "", BBF_E_ARG, "request start_us != source");
    NEG("Q055", "16000", "16000", "0", "fa", MODEL_V15, "required", ",\"extra\":1", BBF_E_ARG, "unknown input key");
    NEG("Q056", "16000", "16000", "0", "fa", MODEL_V15, "sometimes", "", BBF_E_ARG, "word_timing enum");
    NEG("Q057", "16000", "-5", "0", "fa", MODEL_V15, "required", "", BBF_E_ARG, "negative total_frames");
    NEG("Q058", "16000", "16000", "-1", "fa", MODEL_V15, "required", "", BBF_E_ARG, "negative start_us");
    NEG("Q059", "16000", "16000", "9007199254740992", "fa", MODEL_V15, "required", "", BBF_E_ARG, "start_us 2^53");
    NEG("Q060", "16000", "16000", "0", "FA", MODEL_V15, "required", "", BBF_E_ARG, "language tag case");
    NEG("Q061", "16000", "16000", "0", "fa", "BB.ASR", "required", "", BBF_E_ARG, "package id charset");
    /* pcm struct checks */
    qsrc_init(&s, 16000, 1, 0);
    bad = s.pcm; bad.abi = 2;
    {
        char *req = treq(MODEL_V15, "fa", 16000, 0, "required", NULL);
        char *o = (char *)1;
        char err[128];
        int rc = h->t->transcribe(h->m, req, &bad, NULL, &o, err, sizeof err);
        int rc2, rc3, rc4;
        bad = s.pcm; bad.size = 24;
        rc2 = h->t->transcribe(h->m, req, &bad, NULL, &o, err, sizeof err);
        bad = s.pcm; bad.read = NULL;
        rc3 = h->t->transcribe(h->m, req, &bad, NULL, &o, err, sizeof err);
        rc4 = h->t->transcribe(h->m, req, NULL, NULL, &o, err, sizeof err);
        CHECK("Q062", rc == BBF_E_INCOMPATIBLE && rc2 == BBF_E_INCOMPATIBLE && rc3 == BBF_E_INCOMPATIBLE && rc4 == BBF_E_ARG && o == NULL && s.reads == 0,
              "pcm abi 2 / size 24 / read NULL / NULL source -> %d %d %d %d, no reads", rc, rc2, rc3, rc4);
        free(req);
    }
    /* deadline */
    {
        char *req = treq(MODEL_V15, "fa", g_clips[0].n * 8, 0, "required", "1");
        qsrc_init(&s, g_clips[0].n * 8, 1, 0);
        qsrc_add(&s, g_clips[0].pcm, g_clips[0].n, 0);
        s.loop = 1;
        r = run_t(h, req, &s, NULL);
        CHECK("Q063", r.rc == BBF_E_TIMEOUT && r.out && strstr(r.out, "\"output\":null"), "deadline_ms 1 -> %d with error result (%.0f ms)", r.rc, r.ms);
        save("q063_deadline", r.out);
        rfree(h, &r);
        free(req);
    }
    CHECK("Q064", wait_idle(h, 5000) >= 0, "idle after negative requests (active_work 0)");
#undef NEG
}

/* one transcription with a pattern; returns result (caller frees) */
static tres tx(host *h, const char *model, const clip *c, pull_pattern pat, int declare, int64_t declared, int64_t start_us, qsrc *s, bbf_progress *bp, qprog *pr) {
    char *req;
    tres r;
    qsrc tmp;
    qprog ptmp;
    bbf_progress btmp;
    if (!s) s = &tmp;
    if (!bp) { bp = &btmp; pr = &ptmp; qprog_init(bp, pr); }
    qsrc_init(s, c->n, declare, start_us);
    if (declare && declared >= 0) s->pcm.total_frames = declared;
    qsrc_add(s, c->pcm, c->n, 0);
    s->pat = pat;
    req = treq(model, "fa", declare ? s->pcm.total_frames : -1, start_us, "required", NULL);
    r = run_t(h, req, s, bp);
    free(req);
    (void)pr;
    return r;
}

static char *g_ref;  /* v1.5 baseline on clip 0 */

static void suite_pcm(host *h) {
    const clip *c = &g_clips[0];
    qsrc s;
    qprog pr;
    bbf_progress bp;
    tres r, r2;
    int nw = 0;
    int64_t i;
    {
        char *rq = treq(MODEL_V15, "fa", c->n, 0, "required", NULL), *lq = lreq("null");
        save("request_sample_transcribe", rq); save("request_sample_list", lq);
        free(rq); free(lq);
    }
    qprog_init(&bp, &pr);
    r = tx(h, MODEL_V15, c, PAT_FULL, 1, -1, 0, &s, &bp, &pr);
    g_ref = r.out ? _strdup(r.out) : NULL;
    CHECK("Q100", r.rc == BBF_OK && r.out && count_sub(r.out, "\"segment_id\"") > 5 && s.over_max == 0 && s.wrong_thread == 0 && s.reads_while_not_live == 0 &&
                      s.max_req <= BBF_ASR_PCM_MAX_PULL_FRAMES && pr.bad_thread == 0 && pr.nonmono == 0 && pr.out_of_range == 0 && s.reads_after_end == 0,
          "baseline v1.5 clip %s (%.2f s): rc %d, %d words, %lld reads (max request %u), progress %lld reports on caller thread, %.0f ms",
          c->id, c->n / 16000.0, r.rc, count_sub(r.out, "\"segment_id\""), (long long)s.reads, s.max_req, (long long)pr.reports, r.ms);
    save("q100_baseline", r.out);
    rfree(h, &r);
    if (!g_ref) return;

    r = tx(h, MODEL_V15, c, PAT_IRREG, 1, -1, 0, &s, NULL, NULL);
    CHECK("Q101", r.rc == BBF_OK && same(r.out, g_ref) && s.reads_after_end == 0, "random partial reads (1..max): identical text+timing, %lld reads", (long long)s.reads);
    save("q101_irregular", r.out); rfree(h, &r);
    r = tx(h, MODEL_V15, c, PAT_PRIME, 1, -1, 0, &s, NULL, NULL);
    CHECK("Q102", r.rc == BBF_OK && same(r.out, g_ref), "cyclic odd sizes {1,7,160,479,3,16000,13,99991,..}: identical, %lld reads", (long long)s.reads);
    save("q102_prime", r.out); rfree(h, &r);
    if (!g_quick) {
        r = tx(h, MODEL_V15, c, PAT_ONE, 1, -1, 0, &s, NULL, NULL);
        CHECK("Q103", r.rc == BBF_OK && same(r.out, g_ref), "1-frame reads: identical, %lld reads, %.0f ms", (long long)s.reads, r.ms);
        save("q103_onefame", r.out); rfree(h, &r);
    }
    r = tx(h, MODEL_V15, c, PAT_FULL, 0, -1, 0, &s, NULL, NULL);
    CHECK("Q104", r.rc == BBF_OK && same(r.out, g_ref), "total_frames unknown (-1/null): identical");
    save("q104_unknown_total", r.out); rfree(h, &r);
    /* incorrect hints (request and source agree, both wrong about the stream) */
    qprog_init(&bp, &pr);
    r = tx(h, MODEL_V15, c, PAT_FULL, 1, 1, 0, &s, &bp, &pr);
    CHECK("Q105", r.rc == BBF_OK && same(r.out, g_ref) && pr.out_of_range == 0 && pr.nonmono == 0, "hint 1 frame (stream far longer): identical, progress in range (last %.3f)", pr.last);
    save("q105_hint_1", r.out); rfree(h, &r);
    qprog_init(&bp, &pr);
    r = tx(h, MODEL_V15, c, PAT_FULL, 1, c->n * 10, 0, &s, &bp, &pr);
    CHECK("Q106", r.rc == BBF_OK && same(r.out, g_ref) && pr.out_of_range == 0 && pr.nonmono == 0 && pr.last == 1.0,
          "hint 10x longer than stream: identical, progress ends at %.3f", pr.last);
    save("q106_hint_x10", r.out); rfree(h, &r);
    qprog_init(&bp, &pr);
    r = tx(h, MODEL_V15, c, PAT_FULL, 1, 0, 0, &s, &bp, &pr);
    CHECK("Q107", r.rc == BBF_OK && same(r.out, g_ref), "hint 0 frames with a non-empty stream: decoded as delivered");
    save("q107_hint_0", r.out); rfree(h, &r);
    /* nonzero start_us */
    {
        long long offs[3] = {1234567LL, 3600000000LL, 9007199254740991LL - 3600000000LL};
        const char *ids[3] = {"Q108", "Q109", "Q110"};
        for (i = 0; i < 3; i++) {
            r = tx(h, MODEL_V15, c, PAT_IRREG, 1, -1, offs[i], &s, NULL, NULL);
            CHECK(ids[i], r.rc == BBF_OK && shifted(g_ref, r.out, offs[i], &nw), "start_us %lld: every time == baseline + offset exactly (%d times compared)", offs[i], nw);
            { char n[32]; sprintf(n, "%s_start_us", ids[i]); save(n, r.out); }
            rfree(h, &r);
        }
    }
    /* start_us such that start + duration exceeds 2^53-1: request is valid, output times would exceed the schema maximum */
    {
        long long st = 9007199254740991LL - 1000000LL; /* 1 s before the maximum, clip ~16 s */
        r = tx(h, MODEL_V15, c, PAT_FULL, 1, -1, st, &s, NULL, NULL);
        {
            char *nn = r.out ? norm(r.out) : NULL;
            const char *p = nn;
            long long mx = 0;
            while (p && (p = strstr(p, "_us\":"))) { long long v = _strtoi64(p + 5, NULL, 10); if (v > mx) mx = v; p += 5; }
            free(nn);
            rec("Q111", (r.rc != BBF_OK || mx <= 9007199254740991LL) ? "PASS" : "FAIL",
                "start_us 2^53-1-1e6 with a %.1f s stream: rc %d, max output time %lld (schema max 9007199254740991)", c->n / 16000.0, r.rc, mx);
        }
        save("q111_start_near_max", r.out); rfree(h, &r);
    }
    /* empty stream */
    {
        clip e = *c;
        e.n = 0;
        r = tx(h, MODEL_V15, &e, PAT_FULL, 1, -1, 0, &s, NULL, NULL);
        CHECK("Q112", r.rc == BBF_OK && r.out && strstr(r.out, "\"segments\":[]") && strstr(r.out, "\"words\":[]") && s.reads == 1 && s.reads_after_end == 0,
              "empty stream (declared 0): rc %d, empty transcript, %lld read(s)", r.rc, (long long)s.reads);
        save("q112_empty", r.out); rfree(h, &r);
        r = tx(h, MODEL_V15, &e, PAT_FULL, 0, -1, 0, &s, NULL, NULL);
        CHECK("Q113", r.rc == BBF_OK && r.out && strstr(r.out, "\"segments\":[]"), "empty stream (unknown length): empty transcript");
        save("q113_empty_unknown", r.out); rfree(h, &r);
    }
    /* silence / near-silence */
    {
        char *req;
        qsrc_init(&s, 90LL * SR, 1, 0);
        req = treq(MODEL_V15, "fa", 90LL * SR, 0, "required", NULL);
        r = run_t(h, req, &s, NULL);
        CHECK("Q114", r.rc == BBF_OK && strstr(r.out, "\"words\":[]") && strstr(r.out, "\"segments\":[]"), "90 s digital silence (crosses a 120 s window? no; 1 window): no words");
        save("q114_silence90", r.out); rfree(h, &r); free(req);
        qsrc_init(&s, 150LL * SR, 1, 0);
        s.noise = 0.002f;
        req = treq(MODEL_V15, "fa", 150LL * SR, 0, "required", NULL);
        r = run_t(h, req, &s, NULL);
        rec("Q115", r.rc == BBF_OK ? "PASS" : "FAIL", "150 s low-level noise (amplitude 0.002, crosses the 120 s window): rc %d, %d words (hallucinated words recorded, not gated)",
            r.rc, r.out ? count_sub(r.out, "\"segment_id\"") : -1);
        save("q115_noise150", r.out); rfree(h, &r); free(req);
    }
    /* word_timing none */
    {
        char *req = treq(MODEL_V15, "fa", c->n, 0, "none", NULL);
        qsrc_init(&s, c->n, 1, 0); qsrc_add(&s, c->pcm, c->n, 0);
        r = run_t(h, req, &s, NULL);
        CHECK("Q116", r.rc == BBF_OK && strstr(r.out, "\"words\":[]") && count_sub(r.out, "\"s0000") > 0 && strstr(r.out, "\"word_timing\":\"none\""),
              "word_timing none: segments only, engine.word_timing none");
        save("q116_wt_none", r.out); rfree(h, &r); free(req);
    }
    /* source errors */
    {
        char *req = treq(MODEL_V15, "fa", c->n, 0, "required", NULL);
        int codes[3] = {BBF_E_IO, BBF_E_FORMAT, BBF_E_INTERNAL};
        const char *ids[3] = {"Q117", "Q118", "Q119"};
        for (i = 0; i < 3; i++) {
            qsrc_init(&s, c->n, 1, 0); qsrc_add(&s, c->pcm, c->n, 0);
            s.err_at = i == 1 ? 0 : 5 * SR; s.err_rc = codes[i]; s.err_with_frames = i == 2; s.pat = PAT_IRREG;
            r = run_t(h, req, &s, NULL);
            CHECK(ids[i], r.rc == codes[i] && r.out && strstr(r.out, "\"output\":null") && s.reads_after_error == 0,
                  "source returns %d at frame %lld%s -> rc %d, error result, %lld reads after the error", codes[i], (long long)s.err_at,
                  s.err_with_frames ? " (together with frames)" : "", r.rc, (long long)s.reads_after_error);
            { char n[32]; sprintf(n, "%s_srcerr", ids[i]); save(n, r.out); }
            rfree(h, &r);
        }
        /* source-reported cancellation */
        qsrc_init(&s, c->n, 1, 0); qsrc_add(&s, c->pcm, c->n, 0);
        s.cancel_rc_at = 3 * SR; s.pat = PAT_IRREG;
        r = run_t(h, req, &s, NULL);
        CHECK("Q120", r.rc == BBF_CANCELLED && r.out == NULL && s.reads_after_error == 0, "read() returns BBF_CANCELLED -> rc %d, no result, no later reads", r.rc);
        rfree(h, &r);
        /* flag already set before the call */
        {
            qprog p2; bbf_progress b2;
            qprog_init(&b2, &p2); p2.cancel = 1;
            qsrc_init(&s, c->n, 1, 0); qsrc_add(&s, c->pcm, c->n, 0);
            r = run_t(h, req, &s, &b2);
            CHECK("Q121", r.rc == BBF_CANCELLED && r.out == NULL && s.reads == 0, "cancel flag set before the call -> rc %d after %.1f ms, %lld reads", r.rc, r.ms, (long long)s.reads);
        }
        free(req);
    }
    /* thread/ownership: read never called after return, never on another thread (accumulated above) */
    r2.rc = 0;
    CHECK("Q122", wait_idle(h, 5000) >= 0, "idle after PCM cases");
}

/* cancellation latency during inference and between pulls */
typedef struct { volatile int *flag; int delay_ms; volatile double set_ms; host *h; int use_cancel_all; } canceller;
static DWORD WINAPI cancel_main(LPVOID a) {
    canceller *c = (canceller *)a;
    sleep_ms(c->delay_ms);
    c->set_ms = now_ms();
    if (c->use_cancel_all) c->h->d->cancel_all(c->h->m); else *c->flag = 1;
    return 0;
}
static void suite_cancel(host *h) {
    const clip *c = &g_clips[0];
    int delays[5] = {30, 150, 400, 900, 1700};
    int k;
    double worst = 0, worst_drain = 0;
    char ids[8];
    for (k = 0; k < 10; k++) {
        qsrc s; qprog pr; bbf_progress bp; tres r; canceller cc; HANDLE th; char *req; int drain;
        int64_t len = 20LL * 60 * SR;
        qprog_init(&bp, &pr);
        qsrc_init(&s, len, 1, 0); qsrc_add(&s, c->pcm, c->n, SR / 2); s.loop = 1; s.pat = PAT_IRREG;
        req = treq(MODEL_V15, "fa", len, 0, "required", NULL);
        memset(&cc, 0, sizeof cc); cc.flag = &pr.cancel; cc.delay_ms = delays[k % 5] + (k / 5) * 2500; cc.h = h; cc.use_cancel_all = k >= 5 && (k % 2);
        th = CreateThread(NULL, 0, cancel_main, &cc, 0, NULL);
        r = run_t(h, req, &s, &bp);
        {
            double t_ret = now_ms(), lat;
            WaitForSingleObject(th, INFINITE); CloseHandle(th);
            lat = cc.set_ms > 0 && cc.set_ms <= t_ret ? t_ret - cc.set_ms : -1;
            drain = wait_idle(h, 10000);
            sprintf(ids, "Q13%d", k);
            if (lat > worst) worst = lat;
            if (drain > worst_drain) worst_drain = drain;
            CHECK(ids, r.rc == BBF_CANCELLED && r.out == NULL && lat >= 0 && lat <= 250 && drain >= 0 && s.reads_while_not_live == 0,
                  "%s after %d ms: rc %d, return latency <= %.1f ms, worker drained %d ms later, %lld reads, no read after return",
                  cc.use_cancel_all ? "cancel_all" : "progress->cancel", cc.delay_ms, r.rc, lat, drain, (long long)s.reads);
        }
        rfree(h, &r);
        free(req);
    }
    rec("Q140", worst <= 250 ? "PASS" : "FAIL", "worst cancel return latency %.1f ms (contract 250 ms); worst worker drain %.0f ms", worst, worst_drain);
    /* cancel while the host source is blocked decoding (between pulls) */
    {
        qsrc s; qprog pr; bbf_progress bp; tres r; char *req;
        int64_t len = 6LL * 60 * SR;
        double after_read;
        qprog_init(&bp, &pr);
        qsrc_init(&s, len, 1, 0); qsrc_add(&s, c->pcm, c->n, 0); s.loop = 1;
        s.read_sleep_ms = 400; s.sleep_from = 0; s.flag = &pr.cancel; s.flag_at = 2 * BBF_ASR_PCM_MAX_PULL_FRAMES;
        req = treq(MODEL_V15, "fa", len, 0, "required", NULL);
        r = run_t(h, req, &s, &bp);
        after_read = now_ms() - s.flag_set_ms;
        CHECK("Q141", r.rc == BBF_CANCELLED && r.out == NULL && s.reads <= 4,
              "cancel raised inside a blocking read (host decode 400 ms per pull): rc %d, %lld reads (no further pull after the flag), return %.0f ms after the flag",
              r.rc, (long long)s.reads, after_read);
        (void)after_read;
        rfree(h, &r); free(req);
        wait_idle(h, 10000);
    }
    /* after cancel_all, a new call works (epoch is per call) */
    {
        tres r = tx(h, MODEL_V15, c, PAT_FULL, 1, -1, 0, NULL, NULL, NULL);
        CHECK("Q142", r.rc == BBF_OK && same(r.out, g_ref), "transcribe after cancel_all/cancel: identical to baseline");
        rfree(h, &r);
    }
}

/* concurrency */
static void suite_concurrency(host *h) {
    const clip *c = &g_clips[0];
    job j[3];
    qsrc s[3]; qprog pr[3]; bbf_progress bp[3]; char *req[3];
    int i, ok = 1;
    double t0;
    for (i = 0; i < 3; i++) {
        qprog_init(&bp[i], &pr[i]);
        qsrc_init(&s[i], c->n, 1, 0); qsrc_add(&s[i], c->pcm, c->n, 0); s[i].pat = i == 1 ? PAT_IRREG : PAT_FULL;
        req[i] = treq(MODEL_V15, "fa", c->n, 0, "required", NULL);
        memset(&j[i], 0, sizeof j[i]); j[i].h = h; j[i].req = req[i]; j[i].s = &s[i]; j[i].p = &bp[i]; j[i].pr = &pr[i];
    }
    t0 = now_ms();
    for (i = 0; i < 3; i++) job_start(&j[i]);
    for (i = 0; i < 3; i++) job_join(&j[i]);
    for (i = 0; i < 3; i++) { ok &= j[i].r.rc == BBF_OK && same(j[i].r.out, g_ref) && s[i].wrong_thread == 0 && pr[i].bad_thread == 0; }
    CHECK("Q150", ok, "3 concurrent transcribe calls on 3 host threads: all OK, identical to baseline, reads/progress on each caller's own thread (%.0f ms total)", now_ms() - t0);
    for (i = 0; i < 3; i++) rfree(h, &j[i].r);
    /* 1 long + 1 waiting call cancelled while queued */
    {
        int64_t len = 3LL * 60 * SR;
        double tc;
        qprog_init(&bp[0], &pr[0]); qprog_init(&bp[1], &pr[1]);
        qsrc_init(&s[0], len, 1, 0); qsrc_add(&s[0], c->pcm, c->n, 0); s[0].loop = 1;
        qsrc_init(&s[1], c->n, 1, 0); qsrc_add(&s[1], c->pcm, c->n, 0);
        free(req[0]); free(req[1]);
        req[0] = treq(MODEL_V15, "fa", len, 0, "required", NULL);
        req[1] = treq(MODEL_V15, "fa", c->n, 0, "required", NULL);
        j[0].req = req[0]; j[1].req = req[1];
        job_start(&j[0]);
        sleep_ms(300);
        job_start(&j[1]);
        sleep_ms(300);
        tc = now_ms();
        pr[1].cancel = 1;
        job_join(&j[1]);
        tc = now_ms() - tc;
        job_join(&j[0]);
        CHECK("Q151", j[1].r.rc == BBF_CANCELLED && j[1].r.out == NULL && s[1].reads == 0 && tc < 250 && j[0].r.rc == BBF_OK,
              "call queued behind a running one, cancelled while waiting: rc %d in %.1f ms with %lld reads; running call rc %d",
              j[1].r.rc, tc, (long long)s[1].reads, j[0].r.rc);
        save("q151_long3min", j[0].r.out);
        rfree(h, &j[0].r); rfree(h, &j[1].r);
    }
    for (i = 0; i < 3; i++) free(req[i]);
    CHECK("Q152", wait_idle(h, 10000) >= 0, "idle after concurrency cases");
}

/* model switching, cancel-then-switch, memory retention */
static void suite_models(host *h) {
    const clip *c = &g_clips[0];
    const char *ms[3] = {MODEL_V15, MODEL_ENFA, MODEL_V16};
    char *refs[3] = {0};
    procmem m0, m1;
    bbf_mod_resources rs;
    int i, k, ok = 1;
    SIZE_T maxpriv = 0, priv_c1 = 0, priv_c5 = 0;
    for (i = 0; i < 3; i++) {
        tres r = tx(h, ms[i], c, PAT_FULL, 1, -1, 0, NULL, NULL, NULL);
        refs[i] = r.out ? _strdup(r.out) : NULL;
        ok &= r.rc == BBF_OK && r.out && strstr(r.out, ms[i]) != NULL;
        { char n[32]; sprintf(n, "q160_model_%d", i); save(n, r.out); }
        rfree(h, &r);
    }
    CHECK("Q160", ok, "each pinned pack transcribes; engine.package_id follows the request");
    m0 = pmem();
    for (k = 0; k < 5; k++) {
        for (i = 0; i < 3; i++) {
            tres r = tx(h, ms[i], c, PAT_FULL, 1, -1, 0, NULL, NULL, NULL);
            ok &= r.rc == BBF_OK && same(r.out, refs[i]);
            rfree(h, &r);
            memset(&rs, 0, sizeof rs); rs.abi = 1; rs.size = sizeof rs;
            h->d->resources(h->m, &rs);
            ok &= rs.open_handles == 1; /* one resident model, no held results */
            m1 = pmem();
            if (m1.priv > maxpriv) maxpriv = m1.priv;
        }
        if (k == 0) priv_c1 = pmem().priv;
        if (k == 4) priv_c5 = pmem().priv;
    }
    CHECK("Q161", ok && (double)priv_c5 - (double)priv_c1 < 20e6,
          "15 switches v1.5->en-fa->v1.6: outputs reproduce, one resident model each time; private %.1f MB (start) / %.1f after cycle 1 / %.1f after cycle 5, max %.1f",
          mb(m0.priv), mb(priv_c1), mb(priv_c5), mb(maxpriv));
    /* cancel during inference then immediately switch models (old worker still draining) */
    ok = 1;
    {
        SIZE_T peak = 0;
        double d0 = 0;
        for (k = 0; k < 6; k++) {
            qsrc s; qprog pr; bbf_progress bp; tres r, r2; canceller cc; HANDLE th; char *req;
            int64_t len = 5LL * 60 * SR;
            qprog_init(&bp, &pr);
            qsrc_init(&s, len, 1, 0); qsrc_add(&s, c->pcm, c->n, SR / 4); s.loop = 1;
            req = treq(ms[k % 3], "fa", len, 0, "required", NULL);
            memset(&cc, 0, sizeof cc); cc.flag = &pr.cancel; cc.delay_ms = 1200;
            th = CreateThread(NULL, 0, cancel_main, &cc, 0, NULL);
            r = run_t(h, req, &s, &bp);
            WaitForSingleObject(th, INFINITE); CloseHandle(th);
            d0 = now_ms();
            r2 = tx(h, ms[(k + 1) % 3], c, PAT_FULL, 1, -1, 0, NULL, NULL, NULL);
            ok &= r.rc == BBF_CANCELLED && r2.rc == BBF_OK && same(r2.out, refs[(k + 1) % 3]);
            if (pmem().priv > peak) peak = pmem().priv;
            rfree(h, &r); rfree(h, &r2); free(req);
            ok &= wait_idle(h, 10000) >= 0;
        }
        m1 = pmem();
        CHECK("Q162", ok && (double)m1.priv - (double)priv_c5 < 20e6,
              "6x cancel mid-inference then immediately transcribe on another pack: OK and identical; private %.1f MB after (vs %.1f), peak private seen %.1f MB",
              mb(m1.priv), mb(priv_c5), mb(peak));
        (void)d0;
    }
    for (i = 0; i < 3; i++) free(refs[i]);
}

/* long stream memory + window boundaries */
static void suite_long(host *h) {
    const clip *c = &g_clips[0];
    qsrc s; qprog pr; bbf_progress bp; tres r; char *req;
    int64_t len = (int64_t)g_long_min * 60 * SR;
    procmem m0, m1;
    double peakws0;
    int i;
    /* (a) long looped stream with 0.5 s pauses: memory bound */
    m0 = pmem();
    peakws0 = mb(m0.peak_ws);
    peak_reset();
    qprog_init(&bp, &pr);
    qsrc_init(&s, len, 0, 0); qsrc_add(&s, c->pcm, c->n, SR / 2); s.loop = 1; s.pat = PAT_IRREG;
    req = treq(MODEL_V15, "fa", -1, 0, "required", NULL);
    r = run_t(h, req, &s, &bp);
    m1 = pmem();
    CHECK("Q170", r.rc == BBF_OK && r.out && pr.nonmono == 0 && pr.bad_thread == 0 && (double)g_pk_priv - (double)m0.priv < 150e6,
          "%d-min stream (unknown length, random pulls): rc %d in %.1f s (RTF %.4f); %d words; private %.1f->%.1f MB, peak during the call: private %.1f MB WS %.1f MB (sampled); %s",
          g_long_min, r.rc, r.ms / 1000, r.ms / 1000 / (len / 16000.0), r.out ? count_sub(r.out, "\"segment_id\"") : 0,
          mb(m0.priv), mb(m1.priv), mb(g_pk_priv), mb(g_pk_ws), g_diag);
    (void)peakws0;
    save("q170_long_loop", r.out);
    rfree(h, &r); free(req);
    /* (b) concatenation of distinct clips WITHOUT pauses (continuous speech across 120 s windows: forced cuts) and
     * (c) with 0.3 s pauses; per-clip transcripts for reference come from qa_check.py's own runs (q180_clip_*) */
    {
        int n = g_nclips < 60 ? g_nclips : 60;
        int64_t tot0 = 0, tot1 = 0;
        for (i = 0; i < n; i++) { tot0 += g_clips[i].n; tot1 += g_clips[i].n + (i ? SR * 3 / 10 : 0); }
        qsrc_init(&s, tot0, 1, 0);
        for (i = 0; i < n; i++) qsrc_add(&s, g_clips[i].pcm, g_clips[i].n, 0);
        req = treq(MODEL_V15, "fa", tot0, 0, "required", NULL);
        r = run_t(h, req, &s, NULL);
        CHECK("Q171", r.rc == BBF_OK, "%d distinct clips concatenated with NO pause (%.1f min): rc %d; %s", n, tot0 / 960000.0, r.rc, g_diag);
        save("q171_concat_nogap", r.out); rfree(h, &r); free(req);
        qsrc_init(&s, tot1, 1, 0);
        for (i = 0; i < n; i++) qsrc_add(&s, g_clips[i].pcm, g_clips[i].n, i ? SR * 3 / 10 : 0);
        req = treq(MODEL_V15, "fa", tot1, 0, "required", NULL);
        r = run_t(h, req, &s, NULL);
        CHECK("Q172", r.rc == BBF_OK, "same clips with 0.3 s pauses (%.1f min): rc %d; %s", tot1 / 960000.0, r.rc, g_diag);
        save("q172_concat_gap300", r.out); rfree(h, &r); free(req);
        for (i = 0; i < n; i++) {
            char nm[64];
            r = tx(h, MODEL_V15, &g_clips[i], PAT_FULL, 1, -1, 0, NULL, NULL, NULL);
            sprintf(nm, "q180_clip_%03d", i);
            save(nm, r.out);
            rfree(h, &r);
        }
        rec("Q173", "INFO", "%d per-clip reference transcripts written (q180_clip_*) for seam analysis in qa_check.py", n);
        /* clip frame lengths for qa_check */
        {
            char p[1200]; FILE *f;
            snprintf(p, sizeof p, "%s\\out\\concat_layout.json", g_out);
            if ((f = fopen(p, "w"))) {
                fprintf(f, "{\"n\":%d,\"frames\":[", n);
                for (i = 0; i < n; i++) fprintf(f, "%s%lld", i ? "," : "", (long long)g_clips[i].n);
                fprintf(f, "],\"ids\":[");
                for (i = 0; i < n; i++) { fprintf(f, "%s", i ? "," : ""); jesc(f, g_clips[i].id); }
                fprintf(f, "],\"gap300_frames\":%d}\n", SR * 3 / 10);
                fclose(f);
            }
        }
    }
    /* (d) speech straddling the 120 s boundary: 112 s silence then the clip (speech 112..128 s) */
    {
        int64_t lead = 112LL * SR, tot = lead + c->n + 5LL * SR;
        int nw = 0;
        long long me = 0;
        qsrc_init(&s, tot, 1, 0); qsrc_add(&s, c->pcm, c->n, lead);
        req = treq(MODEL_V15, "fa", tot, 0, "required", NULL);
        r = run_t(h, req, &s, NULL);
        CHECK("Q174", r.rc == BBF_OK && shifted_tol(g_ref, r.out, 112000000LL, 300000, &nw, &me),
              "speech across the 120 s window edge after 112 s silence: identical words/segments, times = baseline + 112 s within 300 ms (model timing re-estimated with a different window context; %d times, max error %lld us); %s", nw, me, g_diag);
        save("q174_straddle", r.out); rfree(h, &r); free(req);
    }
    /* (e) continuous looped speech with no pause from 0 to 130 s: a forced cut inside speech */
    {
        int64_t tot = 130LL * SR;
        qsrc_init(&s, tot, 1, 0); qsrc_add(&s, c->pcm, c->n, 0); s.loop = 1;
        req = treq(MODEL_V15, "fa", tot, 0, "required", NULL);
        r = run_t(h, req, &s, NULL);
        CHECK("Q175", r.rc == BBF_OK, "130 s of the clip looped with no pause (forced cut): rc %d; %s", r.rc, g_diag);
        save("q175_loop_nogap130", r.out); rfree(h, &r); free(req);
    }
}

/* repeated load/unload cycles */
static void suite_cycles(int cycles) {
    procmem a = {0}, b, first = {0};
    int k, ok = 1;
    double tload = 0;
    for (k = 0; k < cycles; k++) {
        host h;
        char err[256];
        tres r;
        double t0 = now_ms();
        int rc = host_load(&h, err, sizeof err);
        if (rc != BBF_OK) { ok = 0; rec("Q190", "FAIL", "cycle %d load rc %d %s", k, rc, err); return; }
        r = tx(&h, MODEL_V15, &g_clips[0], PAT_FULL, 1, -1, 0, NULL, NULL, NULL);
        ok &= r.rc == BBF_OK && same(r.out, g_ref);
        rfree(&h, &r);
        tload += now_ms() - t0;
        ok &= host_unload(&h) == BBF_OK;
        ok &= GetModuleHandleA("bb_asr.dll") == NULL;
        sleep_ms(50);
        b = pmem();
        if (k == 0) first = b;
        a = b;
    }
    CHECK("Q190", ok && a.threads <= first.threads && a.handles <= first.handles + 4 && (double)a.priv - (double)first.priv < 8e6,
          "%d LoadLibrary/create/transcribe/destroy/FreeLibrary cycles: identical output, image unmapped each time; threads %lu->%lu, handles %lu->%lu, private %.1f->%.1f MB; mean cycle %.0f ms",
          cycles, first.threads, a.threads, first.handles, a.handles, mb(first.priv), mb(a.priv), tload / cycles);
}

/* destroy/unload right after a cancelled call: the host must wait for active_work 0 (drain) */
static void suite_unload_race(void) {
    host h;
    char err[256];
    qsrc s; qprog pr; bbf_progress bp; tres r; canceller cc; HANDLE th; char *req;
    int64_t len = 5LL * 60 * SR;
    int aw, drain;
    if (host_load(&h, err, sizeof err) != BBF_OK) { rec("Q195", "FAIL", "load"); return; }
    qprog_init(&bp, &pr);
    qsrc_init(&s, len, 1, 0); qsrc_add(&s, g_clips[0].pcm, g_clips[0].n, 0); s.loop = 1;
    req = treq(MODEL_V15, "fa", len, 0, "required", NULL);
    memset(&cc, 0, sizeof cc); cc.flag = &pr.cancel; cc.delay_ms = 2500;
    th = CreateThread(NULL, 0, cancel_main, &cc, 0, NULL);
    r = run_t(&h, req, &s, &bp);
    WaitForSingleObject(th, INFINITE); CloseHandle(th);
    aw = h.d->active_work(h.m);
    h.d->destroy(h.m);  /* contract violation if aw>0: module must refuse rather than free under its worker */
    {
        int still = h.d->query(h.m, "asr@1") != NULL;
        drain = wait_idle(&h, 10000);
        CHECK("Q195", r.rc == BBF_CANCELLED && (aw == 0 || still) && drain >= 0,
              "right after a cancelled call: active_work %d (exiting decode worker counted), premature destroy %s, drained in %d ms", aw,
              aw ? (still ? "refused" : "ACCEPTED") : "n/a", drain);
    }
    CHECK("Q196", host_unload(&h) == BBF_OK && GetModuleHandleA("bb_asr.dll") == NULL, "clean unload after drain");
    free(req);
}

/* ------------------------------------------------------------------ window seams against a single-window reference
 * The product window is 120 s. BB_ASR_WINDOW_S (30..600, documented as test-only) lets the same reviewed DLL decode up
 * to 600 s as ONE window (whole-file decoding, the PR #7 path), which is a reference for the effect of the 120 s cuts on
 * identical audio. Set through the process environment, read by the module at every window. */
static float *trimmed(const clip *c, int64_t *n) {
    int64_t a = 0, b = c->n;
    while (a < b && fabsf(c->pcm[a]) < 0.02f) a++;
    while (b > a && fabsf(c->pcm[b - 1]) < 0.02f) b--;
    *n = b - a;
    return c->pcm + a;
}
static void seam_pair(host *h, const char *name, const float *pcm, int64_t n, int *forced120) {
    char nm[96];
    char *req;
    qsrc s;
    tres r;
    int k;
    for (k = 0; k < 2; k++) {
        SetEnvironmentVariableA("BB_ASR_WINDOW_S", k ? "600" : NULL);
        qsrc_init(&s, n, 1, 0); qsrc_add(&s, pcm, n, 0); s.pat = PAT_IRREG;
        req = treq(MODEL_V15, "fa", n, 0, "required", NULL);
        r = run_t(h, req, &s, NULL);
        sprintf(nm, "%s_%s", name, k ? "w600" : "w120");
        save(nm, r.out);
        rec(k ? "Q177" : "Q176", r.rc == BBF_OK ? "PASS" : "FAIL", "%s %s (%.1f s): rc %d; %s", name, k ? "single 600 s window (reference)" : "product 120 s windows",
            n / 16000.0, r.rc, g_diag);
        if (!k && forced120) { const char *f = strstr(g_diag, " windows ("); *forced120 = f ? atoi(f + 10) : -1; }
        rfree(h, &r); free(req);
    }
    SetEnvironmentVariableA("BB_ASR_WINDOW_S", NULL);
}
static void suite_seams(host *h) {
    int64_t cap = 570LL * SR, tot = 0, n;
    float *buf = (float *)malloc((size_t)cap * sizeof(float));
    int i, forced = 0;
    /* (a) distinct clips, edge silence trimmed, butt-joined: up to 570 s */
    for (i = 0; i < g_nclips && tot < cap; i++) {
        const float *p = trimmed(&g_clips[i], &n);
        if (tot + n > cap) n = cap - tot;
        memcpy(buf + tot, p, (size_t)n * sizeof(float));
        tot += n;
    }
    seam_pair(h, "seam_trimmed570", buf, tot, &forced);
    /* (b) two-talker babble for 130 s (no pause anywhere: forces a cut inside speech) */
    {
        int64_t L = 130LL * SR, j, posA = 0, posB = 0;
        int ia = 0, ib = g_nclips / 2;
        for (j = 0; j < L; j++) {
            float a, b;
            if (posA >= g_clips[ia].n) { posA = 0; ia = (ia + 1) % g_nclips; }
            if (posB >= g_clips[ib].n) { posB = 0; ib = (ib + 1) % g_nclips; }
            a = g_clips[ia].pcm[posA++]; b = g_clips[ib].pcm[posB++];
            buf[j] = 0.7f * a + 0.5f * b;
        }
        seam_pair(h, "seam_babble130", buf, L, &forced);
        rec("Q178", forced > 0 ? "PASS" : "INFO", "two-talker babble 130 s: %d forced cut(s) in the 120 s run (cut fell inside speech)", forced);
    }
    free(buf);
}

static int suite(const char *list) {
    host h;
    char err[256];
    int rc;
    if (load_list(list, g_quick ? 20 : 600) < 1) { fprintf(stderr, "no clips\n"); return 2; }
    suite_abi();
    if ((rc = host_load(&h, err, sizeof err)) != BBF_OK) { rec("Q021", "FAIL", "load rc %d %s", rc, err); return 1; }
    suite_run(&h);
    suite_requests(&h);
    suite_pcm(&h);
    if (!g_ref) { host_unload(&h); return 1; }
    suite_cancel(&h);
    suite_concurrency(&h);
    suite_models(&h);
    suite_long(&h);
    suite_seams(&h);
    CHECK("Q199", host_unload(&h) == BBF_OK, "unload after the suite");
    suite_cycles(g_quick ? 3 : 10);
    suite_unload_race();
    printf("qa suite: %d PASS, %d FAIL, %d INFO\n", g_pass, g_fail, g_info);
    return g_fail ? 1 : 0;
}

/* ------------------------------------------------------------------ bench / one */
static int bench(const char *model, const char *list, const char *outp) {
    host h;
    char err[256];
    FILE *f;
    int i;
    double tot_a = 0, tot_i = 0;
    if (load_list(list, 600) < 1) return 2;
    if (host_load(&h, err, sizeof err) != BBF_OK) return 1;
    f = fopen(outp, "wb");
    for (i = 0; i < g_nclips; i++) {
        tres r = tx(&h, model, &g_clips[i], PAT_FULL, 1, -1, 0, NULL, NULL, NULL);
        const char *seg = r.out ? strstr(r.out, "\"segments\"") : NULL;
        fprintf(f, "{\"id\":"); jesc(f, g_clips[i].id);
        fprintf(f, ",\"rc\":%d,\"ms\":%.2f,\"audio_s\":%.3f,\"result\":%s}\n", r.rc, r.ms, g_clips[i].n / 16000.0, r.out ? r.out : "null");
        (void)seg;
        /* first file excluded (cold model load), as the PR #7 / rawtinyasr methodology */
        if (r.rc == BBF_OK && i > 0) { tot_a += g_clips[i].n / 16000.0; tot_i += r.ms / 1000; }
        rfree(&h, &r);
    }
    {
        procmem m = pmem();
        fprintf(f, "{\"summary\":true,\"model\":\"%s\",\"files\":%d,\"audio_s\":%.3f,\"infer_s\":%.3f,\"rtf\":%.5f,\"peak_ws\":%zu,\"peak_private\":%zu}\n",
                model, g_nclips, tot_a, tot_i, tot_i / tot_a, m.peak_ws, m.peak_priv);
        printf("bench %s: %d files RTF %.5f peak WS %.1f MB\n", model, g_nclips, tot_i / tot_a, mb(m.peak_ws));
    }
    fclose(f);
    return host_unload(&h) == BBF_OK ? 0 : 1;
}

/* fresh process: long stream memory (peaks of this process only) */
static int memlong(int minutes, const char *list) {
    host h;
    char err[256];
    qsrc s; tres r; char *req;
    int64_t len = (int64_t)minutes * 60 * SR;
    procmem m0, m1;
    if (load_list(list, 1) < 1 || host_load(&h, err, sizeof err) != BBF_OK) return 2;
    m0 = pmem();
    qsrc_init(&s, len, 0, 0); qsrc_add(&s, g_clips[0].pcm, g_clips[0].n, SR / 2); s.loop = 1; s.pat = PAT_IRREG;
    req = treq(MODEL_V15, "fa", -1, 0, "required", NULL);
    r = run_t(&h, req, &s, NULL);
    m1 = pmem();
    printf("memlong %d min: rc %d %.1f s RTF %.4f; before load private %.1f MB WS %.1f; after private %.1f WS %.1f; process peak WS %.1f MB peak private %.1f MB; sampler peak private %.1f; %s\n",
           minutes, r.rc, r.ms / 1000, r.ms / 1000 / (len / 16000.0), mb(m0.priv), mb(m0.ws), mb(m1.priv), mb(m1.ws), mb(m1.peak_ws), mb(m1.peak_priv), mb(g_pk_priv), g_diag);
    rfree(&h, &r); free(req);
    host_unload(&h);
    return r.rc == BBF_OK ? 0 : 1;
}
/* fresh process: model switching plateau (private bytes after every switch) */
static int switchcycles(int cycles, const char *list) {
    host h;
    char err[256];
    const char *ms[3] = {MODEL_V15, MODEL_ENFA, MODEL_V16};
    int k, i, bad = 0;
    if (load_list(list, 1) < 1 || host_load(&h, err, sizeof err) != BBF_OK) return 2;
    printf("switch private MB:");
    for (k = 0; k < cycles; k++) {
        for (i = 0; i < 3; i++) {
            tres r = tx(&h, ms[i], &g_clips[0], PAT_FULL, 1, -1, 0, NULL, NULL, NULL);
            bad |= r.rc != BBF_OK;
            rfree(&h, &r);
        }
        printf(" %.1f", mb(pmem().priv));
    }
    printf("\nswitch peak private (sampler) %.1f MB, threads %lu, handles %lu\n", mb(g_pk_priv), pmem().threads, pmem().handles);
    host_unload(&h);
    printf("after unload private %.1f MB threads %lu\n", mb(pmem().priv), pmem().threads);
    return bad;
}

/* one transcription (package negative controls): prints "rc=<status>" and writes the result; exit 0 always */
static int tx1(const char *model, const char *wav, const char *outp, const char *lang) {
    host h;
    char err[256];
    clip c;
    tres r;
    int rc;
    memset(&c, 0, sizeof c);
    c.pcm = read_wav(wav, &c.n);
    if (!c.pcm) { printf("rc=wav\n"); return 2; }
    if ((rc = host_load(&h, err, sizeof err)) != BBF_OK) { printf("rc=load:%d %s\n", rc, err); return 2; }
    {
        char *req = treq(model, lang, c.n, 0, "required", NULL);
        qsrc s;
        qsrc_init(&s, c.n, 1, 0); qsrc_add(&s, c.pcm, c.n, 0);
        r = run_t(&h, req, &s, NULL);
        free(req);
        printf("rc=%d reads=%lld ms=%.0f err=%s\n", r.rc, (long long)s.reads, r.ms, r.err);
    }
    if (outp && r.out) { FILE *f = fopen(outp, "wb"); if (f) { fputs(r.out, f); fclose(f); } }
    {
        char *l = lreq("null"), *o = NULL;
        rc = h.t->run(h.m, l, NULL, 0, NULL, &o, err, sizeof err);
        printf("list_models rc=%d %s\n", rc, o ? o : "");
        if (o) h.t->free_mem(o);
        free(l);
    }
    rfree(&h, &r);
    host_unload(&h);
    return 0;
}

int main(int argc, char **argv) {
    const char *cmd = argc > 1 ? argv[1] : "", *list = NULL, *model = MODEL_V15, *outf = NULL, *wav = NULL, *lang = "fa";
    int i;
    InitializeCriticalSection(&g_log_cs);
    CloseHandle(CreateThread(NULL, 0, sampler, NULL, 0, NULL));
    g_main_thread = GetCurrentThreadId();
    for (i = 2; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--module")) snprintf(g_dll, sizeof g_dll, "%s", argv[i + 1]);
        else if (!strcmp(argv[i], "--packages")) snprintf(g_packages, sizeof g_packages, "%s", argv[i + 1]);
        else if (!strcmp(argv[i], "--clips") || !strcmp(argv[i], "--list")) list = argv[i + 1];
        else if (!strcmp(argv[i], "--out")) { snprintf(g_out, sizeof g_out, "%s", argv[i + 1]); outf = argv[i + 1]; }
        else if (!strcmp(argv[i], "--model")) model = argv[i + 1];
        else if (!strcmp(argv[i], "--wav")) wav = argv[i + 1];
        else if (!strcmp(argv[i], "--language")) lang = argv[i + 1];
        else if (!strcmp(argv[i], "--long-min")) g_long_min = atoi(argv[i + 1]);
        else if (!strcmp(argv[i], "--quick")) { g_quick = atoi(argv[i + 1]); }
    }
    if (!strcmp(cmd, "suite") && list && g_out[0]) {
        char p[1200];
        CreateDirectoryA(g_out, NULL);
        snprintf(p, sizeof p, "%s\\out", g_out); CreateDirectoryA(p, NULL);
        snprintf(p, sizeof p, "%s\\results.jsonl", g_out);
        g_res = fopen(p, "wb");
        i = suite(list);
        if (g_res) fclose(g_res);
        return i;
    }
    if (!strcmp(cmd, "bench") && list && outf) return bench(model, list, outf);
    if (!strcmp(cmd, "tx1") && wav) return tx1(model, wav, outf, lang);
    if (!strcmp(cmd, "memlong") && list) return memlong(g_long_min, list);
    if (!strcmp(cmd, "switch") && list) return switchcycles(g_long_min, list);
    fprintf(stderr, "usage: qa_asr_host suite|bench ...\n");
    return 2;
}
