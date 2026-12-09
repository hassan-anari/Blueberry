/* PH06-GH-QA01 Gate A: independent targeted host for ASR H02 (F1 time bounds, F2 verified model bytes, F6 forced cuts).
 * QA-owned, written for this review (not derived from engines/asr/harness). MSVC C11 against the frozen headers.
 * The reviewed bb_asr.dll is loaded as shipped; nothing of the module is rebuilt.
 *
 *   qa_h02_host f1   --module DLL --packages ROOT --wav CLIP --out DIR
 *   qa_h02_host f2   --module DLL --packages ROOT --list LIST.tsv --target ASRFILE --alt OTHERFILE --iters N --out DIR
 *   qa_h02_host fc   --module DLL --packages ROOT --wav FC.wav --out DIR
 *
 * Every case appends one JSON line to DIR/cases.jsonl:
 *   {"id","rc","reads","frames","reads_after_end","over_max","active_after","ms","log","out":"<file>|null","..."}
 * Engine results are written to DIR/out/<id>.json; the verdicts are computed by qa_h02_check.py (schema, times). */
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <psapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#include "bbf/bbf_module.h"
#include "bbf/bbf_platform.h"
#include "bbf_interop_v1.h"

_Static_assert(sizeof(bbf_pcm_source_v1) == 40, "pcm");
_Static_assert(sizeof(bbf_asr_v1) == 40, "asr");
_Static_assert(sizeof(bbf_progress) == 24, "progress");
#define SR 16000
#define MAXUS 9007199254740991LL
#define M15 "bb.asr.fa.shenava-rizeh-v1.5"

static double now_ms(void) {
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
}

/* ------------------------------------------------------------------ host api, log capture per call */
static char g_packages[1024], g_dll[1024], g_outdir[1024];
static CRITICAL_SECTION g_cs;
static char g_log[65536];
static size_t g_logn;
static void h_log(int level, const char *mid, const char *msg) {
    (void)mid;
    EnterCriticalSection(&g_cs);
    if (msg && g_logn + strlen(msg) + 8 < sizeof g_log) g_logn += (size_t)sprintf(g_log + g_logn, "[%d] %s\n", level, msg);
    LeaveCriticalSection(&g_cs);
}
static void log_reset(void) { EnterCriticalSection(&g_cs); g_logn = 0; g_log[0] = 0; LeaveCriticalSection(&g_cs); }
static const void *h_require(const char *a, const char *b, bbf_module_inst **p) { (void)a; (void)b; if (p) *p = NULL; return NULL; }
static const char *h_path(int k) { return k == BBF_ROOT_PACKAGES ? g_packages : ""; }
static const char *h_locale(void) { return "fa"; }
static int h_net(void) { return 0; }

typedef struct { HMODULE lib; const bbf_module_desc *d; bbf_module_inst *m; const bbf_asr_v1 *t; bbf_host_api api; } host;
static int host_load(host *h) {
    bbf_module_entry_fn e;
    char err[512];
    memset(h, 0, sizeof *h);
    if (!h->lib && !(h->lib = LoadLibraryA(g_dll))) return BBF_E_MODULE;
    e = (bbf_module_entry_fn)(void *)GetProcAddress(h->lib, BBF_MODULE_ENTRY_SYMBOL);
    if (!e || !(h->d = e(BBF_MODULE_ABI))) return BBF_E_MODULE;
    h->api.abi = BBF_MODULE_ABI; h->api.size = (uint32_t)sizeof h->api; h->api.core_api = 1;
    h->api.log = h_log; h->api.require = h_require; h->api.path = h_path; h->api.locale = h_locale; h->api.network_available = h_net;
    if (h->d->create(&h->api, "", &h->m, err, sizeof err) != BBF_OK) return BBF_E_MODULE;
    h->t = (const bbf_asr_v1 *)h->d->query(h->m, BBF_CAP_ASR_V1);
    return h->t ? BBF_OK : BBF_E_INCOMPATIBLE;
}
static int wait_idle(host *h, int ms) {
    double t0 = now_ms();
    while (h->d->active_work(h->m) != 0) { if (now_ms() - t0 > ms) return -1; Sleep(2); }
    return (int)(now_ms() - t0);
}
static void host_unload(host *h) {
    if (h->m) { wait_idle(h, 10000); h->d->destroy(h->m); h->m = NULL; }
    if (h->lib) { FreeLibrary(h->lib); h->lib = NULL; }
}

/* ------------------------------------------------------------------ WAV */
static float *read_wav(const char *path, int64_t *frames) {
    FILE *f = fopen(path, "rb");
    unsigned char hdr[12], ch[8];
    float *pcm = NULL;
    int fmt = 1, bits = 16;
    *frames = 0;
    if (!f) return NULL;
    if (fread(hdr, 1, 12, f) != 12) { fclose(f); return NULL; }
    while (fread(ch, 1, 8, f) == 8) {
        uint32_t n = ch[4] | ch[5] << 8 | ch[6] << 16 | (uint32_t)ch[7] << 24;
        if (!memcmp(ch, "fmt ", 4)) {
            unsigned char b[64];
            if (n > 64 || fread(b, 1, n, f) != n) break;
            fmt = b[0] | b[1] << 8; bits = b[14] | b[15] << 8;
            if (fmt == 0xFFFE && n >= 26) fmt = b[24] | b[25] << 8;
        } else if (!memcmp(ch, "data", 4)) {
            int64_t i, cnt = n / (bits / 8);
            unsigned char *raw = (unsigned char *)malloc(n);
            if (fread(raw, 1, n, f) != n) { free(raw); break; }
            pcm = (float *)malloc((size_t)cnt * sizeof(float));
            for (i = 0; i < cnt; i++) {
                if (fmt == 3 && bits == 32) { float v; memcpy(&v, raw + i * 4, 4); pcm[i] = v; }
                else pcm[i] = (float)(int16_t)(raw[i * 2] | raw[i * 2 + 1] << 8) / 32768.0f;
            }
            free(raw);
            *frames = cnt;
            break;
        } else fseek(f, n + (n & 1), SEEK_CUR);
    }
    fclose(f);
    return pcm;
}

/* ------------------------------------------------------------------ PCM source */
typedef struct {
    bbf_pcm_source_v1 pcm;
    const float *clip; int64_t clipn;
    int64_t length, pos;
    int random_pulls; uint32_t rng; uint32_t fixed_pull;
    int64_t reads, reads_after_end, over_max, frames;
    int ended;
    int64_t cancel_at; volatile int *cancel_flag; double cancel_ms;
} src;
static uint32_t xr(uint32_t *s) { *s ^= *s << 13; *s ^= *s >> 17; *s ^= *s << 5; return *s; }
static int sread(void *ctx, float *dst, uint32_t max, uint32_t *got) {
    src *s = (src *)ctx;
    uint32_t n, i;
    s->reads++;
    if (s->ended) s->reads_after_end++;
    if (max > BBF_ASR_PCM_MAX_PULL_FRAMES) s->over_max++;
    *got = 0;
    if (!dst || !max) return BBF_E_ARG;
    if (s->cancel_flag && s->cancel_at >= 0 && s->pos >= s->cancel_at && !*s->cancel_flag) { *s->cancel_flag = 1; s->cancel_ms = now_ms(); }
    n = s->fixed_pull ? (s->fixed_pull < max ? s->fixed_pull : max) : s->random_pulls ? 1 + xr(&s->rng) % max : max;
    if ((int64_t)n > s->length - s->pos) n = (uint32_t)(s->length - s->pos);
    for (i = 0; i < n; i++) dst[i] = s->clip[(s->pos + i) % s->clipn];
    s->pos += n; s->frames += n;
    *got = n;
    if (!n) s->ended = 1;
    return BBF_OK;
}
static void src_init(src *s, const float *clip, int64_t clipn, int64_t length, int64_t declared, int64_t start_us) {
    memset(s, 0, sizeof *s);
    s->pcm.abi = BBF_INTEROP_ABI; s->pcm.size = (uint32_t)sizeof s->pcm;
    s->pcm.total_frames = declared; s->pcm.start_us = start_us; s->pcm.read = sread; s->pcm.ctx = s;
    s->clip = clip; s->clipn = clipn; s->length = length; s->rng = 0x2545F491u; s->cancel_at = -1;
}

typedef struct { volatile int cancel; } prog;
static void prep(void *u, double f, const char *st) { (void)u; (void)f; (void)st; }

static unsigned g_ctr = 1;
static char *treq(const char *model, int64_t total, int64_t start_us) {
    char tot[32], *b = (char *)malloc(4096);
    unsigned c = g_ctr++;
    if (total < 0) strcpy(tot, "null"); else sprintf(tot, "%lld", (long long)total);
    snprintf(b, 4096,
             "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"6a000000-%04x-4000-8000-%012x\",\"capability\":\"asr@1\",\"operation\":\"transcribe\","
             "\"deadline_ms\":null,\"input\":{\"schema\":\"blueberry.asr_transcribe_request.v1\",\"transcript_id\":\"6b000000-%04x-4000-8000-%012x\",\"content_id\":null,"
             "\"source\":{\"asset_id\":\"6c000000-%04x-4000-8000-%012x\",\"asset_sha256\":\"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\","
             "\"audio_stream\":0,\"range_us\":null},\"audio\":{\"transport\":\"host_pcm_stream\",\"sample_rate\":16000,\"channels\":1,"
             "\"sample_format\":\"f32\",\"total_frames\":%s,\"start_us\":%lld},\"language\":\"fa\",\"model_package_id\":\"%s\",\"word_timing\":\"required\"}}",
             c & 0xffff, c, c & 0xffff, c, c & 0xffff, c, tot, (long long)start_us, model);
    return b;
}

static FILE *g_cases;
static void jstr(FILE *f, const char *s) {
    fputc('"', f);
    for (; s && *s; s++) {
        if (*s == '"' || *s == '\\') { fputc('\\', f); fputc(*s, f); }
        else if ((unsigned char)*s < 0x20) fprintf(f, "\\u%04x", *s);
        else fputc(*s, f);
    }
    fputc('"', f);
}
/* runs one transcription, records it; returns rc. *out_keep receives the result (caller frees with free_mem) */
static int one(host *h, const char *id, const char *model, src *s, int64_t declared_req, volatile int *cancel, const char *extra_json, char **keep) {
    char *req = treq(model, declared_req, s->pcm.start_us), err[1024] = "", p[1200];
    char *out = NULL;
    bbf_progress bp;
    prog pg;
    double t0, tend;
    int rc, idle;
    memset(&pg, 0, sizeof pg);
    bp.user = &pg; bp.report = prep; bp.cancel = cancel ? cancel : &pg.cancel;
    log_reset();
    t0 = now_ms();
    rc = h->t->transcribe(h->m, req, &s->pcm, &bp, &out, err, sizeof err);
    tend = now_ms();
    t0 = tend - t0;
    if (out) {
        /* copy, then release the producer-owned result first: a held result is counted in active_work */
        FILE *f;
        char *cp = _strdup(out);
        h->t->free_mem(out);
        out = cp;
        snprintf(p, sizeof p, "%s\\out\\%s.json", g_outdir, id); f = fopen(p, "wb"); if (f) { fputs(out, f); fclose(f); }
    }
    idle = wait_idle(h, 15000);
    fprintf(g_cases, "{\"id\":\"%s\",\"model\":\"%s\",\"rc\":%d,\"start_us\":%lld,\"declared\":%lld,\"reads\":%lld,\"frames\":%lld,"
                     "\"reads_after_end\":%lld,\"over_max\":%lld,\"drain_ms\":%d,\"active_after\":%d,\"ms\":%.1f,\"cancel_ms\":%.1f,\"out\":%s,\"err\":",
            id, model, rc, (long long)s->pcm.start_us, (long long)declared_req, (long long)s->reads, (long long)s->frames,
            (long long)s->reads_after_end, (long long)s->over_max, idle, (int)h->d->active_work(h->m), t0,
            s->cancel_ms > 0 ? tend - s->cancel_ms : -1.0, out ? "true" : "false");
    jstr(g_cases, err);
    fputs(",\"log\":", g_cases);
    EnterCriticalSection(&g_cs); jstr(g_cases, g_log); LeaveCriticalSection(&g_cs);
    if (extra_json) fprintf(g_cases, ",%s", extra_json);
    fputs("}\n", g_cases);
    fflush(g_cases);
    printf("%-24s rc=%d reads=%lld frames=%lld %.0f ms %s\n", id, rc, (long long)s->reads, (long long)s->frames, t0, err);
    fflush(stdout);
    if (keep) *keep = out; else free(out);
    free(req);
    return rc;
}
static int64_t dur_us_ceil(int64_t frames) { return (frames * 1000000 + SR - 1) / SR; }

/* ------------------------------------------------------------------ F1 */
static int f1(const char *wav) {
    host h;
    int64_t n, L;
    float *pcm = read_wav(wav, &n);
    src s;
    if (!pcm || host_load(&h) != BBF_OK) { fprintf(stderr, "setup failed\n"); return 2; }
    L = dur_us_ceil(n);
    printf("clip %lld frames, %lld us\n", (long long)n, (long long)L);
#define RUN(id, length, decl_src, decl_req, start, pulls) do { src_init(&s, pcm, n, length, decl_src, start); s.random_pulls = (pulls); one(&h, id, M15, &s, decl_req, NULL, NULL, NULL); } while (0)
    RUN("F1_base", n, n, n, 0, 0);                                         /* baseline */
    RUN("F1_exact_limit", n, n, n, MAXUS - L, 0);                           /* stream ends exactly at 2^53-1 */
    RUN("F1_exact_limit_unknown", n, -1, -1, MAXUS - L, 1);                 /* same, unknown length, random pulls */
    RUN("F1_one_us_past", n, n, n, MAXUS - L + 1, 0);                       /* 1 us past the maximum */
    RUN("F1_q111", n, n, n, MAXUS - 1000000, 0);                            /* Q111 / C01 */
    RUN("F1_q111_unknown", n, -1, -1, MAXUS - 1000000, 1);
    RUN("F1_hint_short", n, 16000, 16000, MAXUS - L + 1, 0);                /* hint says 1 s (fits); delivered crosses */
    RUN("F1_hint_zero", n, 0, 0, MAXUS - L + 1, 0);                         /* hint 0 with a non-empty stream that crosses */
    RUN("F1_hint_long_fits", n, n * 10, n * 10, MAXUS - L - 1000000, 0);    /* hint would overflow, delivered fits -> OK */
    RUN("F1_near_valid", n, n, n, MAXUS - L - 1000000, 1);                  /* 1 s before the limit, valid */
    RUN("F1_q110", n, n, n, MAXUS - 3600000000LL, 0);                       /* QA Q110 value, valid */
    RUN("F1_cross_mid_30min", (int64_t)SR * 1800, -1, -1, MAXUS - 2000000, 0); /* 30 min source crossing at 2 s */
    RUN("F1_cross_mid_1frame", 64000, -1, -1, MAXUS - 2000000, 0);           /* 4 s source crossing at 2 s, max pulls */
    src_init(&s, pcm, n, 64000, -1, MAXUS - 2000000); s.fixed_pull = 1600;  /* 0.1 s pulls: the crossing read is the last */
    one(&h, "F1_cross_mid_100ms", M15, &s, -1, NULL, NULL, NULL);
    RUN("F1_max_empty", 0, 0, 0, MAXUS, 0);                                 /* start = max, 0 frames: valid empty */
    RUN("F1_max_one_frame", 1, 1, 1, MAXUS, 0);                             /* start = max, 1 frame: past */
    RUN("F1_start_2p53", n, n, n, MAXUS + 1, 0);                            /* request validation, 0 reads */
    RUN("F1_after_errors", n, n, n, 0, 0);                                  /* the instance is still fine */
#undef RUN
    host_unload(&h);
    return 0;
}

/* ------------------------------------------------------------------ F2: equal-size valid replacement raced against loads */
static volatile LONG g_swap_stop;
static char g_target[1024], g_a[1024], g_b[1024];
static volatile LONG g_swaps, g_swap_fail;
static DWORD WINAPI swapper(LPVOID u) {
    int k = 0;
    char lnk[1100];
    (void)u;
    while (!g_swap_stop) {
        snprintf(lnk, sizeof lnk, "%s.qa%d", g_target, k & 1);
        DeleteFileA(lnk);
        if (CreateHardLinkA(lnk, (k & 1) ? g_b : g_a, NULL) && MoveFileExA(lnk, g_target, MOVEFILE_REPLACE_EXISTING)) InterlockedIncrement(&g_swaps);
        else InterlockedIncrement(&g_swap_fail);
        k++;
        Sleep(1 + (k % 3));
    }
    return 0;
}
static char *words_text(const char *res) {
    /* concatenated "text" values of the "words" array (JSON scan; text has no escaped quotes in practice) */
    const char *w = res ? strstr(res, "\"words\":[") : NULL;
    char *o = (char *)calloc(1, res ? strlen(res) + 1 : 1);
    size_t on = 0;
    if (!w) return o;
    while ((w = strstr(w, "\"text\":\""))) {
        const char *e;
        w += 8; e = strchr(w, '"');
        if (!e) break;
        memcpy(o + on, w, (size_t)(e - w)); on += (size_t)(e - w); o[on++] = ' ';
        w = e;
    }
    o[on] = 0;
    return o;
}
static int f2(const char *list, const char *target, const char *alt, int iters) {
    host h;
    char line[2048], wavp[1024] = "", *ref15 = NULL, *ref16 = NULL, *o;
    FILE *lf = fopen(list, "rb");
    int64_t n = 0;
    float *pcm = NULL;
    src s;
    int i, ok15 = 0, ok16 = 0, okother = 0, verify = 0, other = 0, rc;
    HANDLE th;
    if (!lf) return 2;
    snprintf(g_target, sizeof g_target, "%s", target);
    snprintf(g_a, sizeof g_a, "%s.qa_signed", target);
    snprintf(g_b, sizeof g_b, "%s", alt);
    if (!CopyFileA(target, g_a, FALSE)) { fprintf(stderr, "copy signed file failed\n"); return 2; }
    /* references: the signed file and the alternative, each loaded stably; pick a clip where their text differs */
    while (fgets(line, sizeof line, lf)) {
        char *t = strchr(line, '\t'), *e;
        char *r15 = NULL, *r16 = NULL;
        if (!t) continue;
        t++; e = t + strcspn(t, "\r\n"); *e = 0;
        free(pcm); pcm = read_wav(t, &n);
        if (!pcm) continue;
        if (host_load(&h) != BBF_OK) return 2;
        src_init(&s, pcm, n, n, n, 0); one(&h, "F2_ref_signed", M15, &s, n, NULL, NULL, &r15);
        free(ref15); ref15 = words_text(r15); free(r15);
        host_unload(&h);
        /* the alternative's own text, loaded through its own (signed) pack */
        if (host_load(&h) != BBF_OK) return 2;
        src_init(&s, pcm, n, n, n, 0); one(&h, "F2_ref_alt_own_pack", "bb.asr.fa.shenava-rizeh-v1.6", &s, n, NULL, NULL, &r16);
        free(ref16); ref16 = words_text(r16); free(r16);
        host_unload(&h);
        /* control: the alternative placed where the signed file is expected (stable, no race) -> refused */
        DeleteFileA(target); CopyFileA(alt, target, FALSE);
        if (host_load(&h) != BBF_OK) return 2;
        src_init(&s, pcm, n, n, n, 0); rc = one(&h, "F2_alt_in_place_of_signed", M15, &s, n, NULL, NULL, NULL);
        host_unload(&h);
        DeleteFileA(target); CopyFileA(g_a, target, FALSE);
        printf("alternative in place of the signed file: rc=%d (expected BBF_E_VERIFY)\n", rc);
        if (strcmp(ref15, ref16) && strlen(ref15) > 4) { snprintf(wavp, sizeof wavp, "%s", t); break; }
    }
    fclose(lf);
    if (!wavp[0]) { fprintf(stderr, "no clip where the two models differ\n"); return 2; }
    printf("F2 clip %s: signed and alternative texts differ\n", wavp);
    th = CreateThread(NULL, 0, swapper, NULL, 0, NULL);
    for (i = 0; i < iters; i++) {
        char id[64], *out = NULL;
        snprintf(id, sizeof id, "F2_race_%03d", i);
        if (host_load(&h) != BBF_OK) break;
        src_init(&s, pcm, n, n, n, 0);
        rc = one(&h, id, M15, &s, n, NULL, NULL, &out);
        o = words_text(out);
        if (rc == BBF_OK && !strcmp(o, ref15)) ok15++;
        else if (rc == BBF_OK && !strcmp(o, ref16)) ok16++;
        else if (rc == BBF_OK) okother++;
        else if (rc == BBF_E_VERIFY) verify++;
        else other++;
        free(out);
        free(o);
        host_unload(&h);
    }
    g_swap_stop = 1;
    WaitForSingleObject(th, INFINITE);
    DeleteFileA(target);                 /* never write through a hard link of the alternative */
    CopyFileA(g_a, target, FALSE);
    DeleteFileA(g_a);
    { char l0[1100], l1[1100]; snprintf(l0, sizeof l0, "%s.qa0", target); snprintf(l1, sizeof l1, "%s.qa1", target); DeleteFileA(l0); DeleteFileA(l1); }
    fprintf(g_cases, "{\"id\":\"F2_summary\",\"iters\":%d,\"ok_signed_text\":%d,\"ok_alternative_text\":%d,\"ok_other\":%d,\"verify\":%d,\"other\":%d,\"swaps\":%ld,\"swap_fail\":%ld}\n",
            iters, ok15, ok16, okother, verify, other, g_swaps, g_swap_fail);
    printf("F2 summary: %d loads: signed text %d, ALTERNATIVE text %d, other ok %d, E_VERIFY %d, other %d; swaps %ld (failed %ld)\n",
           iters, ok15, ok16, okother, verify, other, g_swaps, g_swap_fail);
    return 0;
}

/* ------------------------------------------------------------------ F6: forced cuts on the pause-free fixture */
static int64_t first_forced_cut(void) {
    const char *p = strstr(g_log, "window cuts: ");
    if (!p) return -1;
    p += 13;
    while (*p && *p != '\n') {
        char *e;
        long long f = strtoll(p, &e, 10);
        if (e == p) break;
        if (*e == 'F') return f;
        p = e + 1;
        while (*p == ' ') p++;
    }
    return -1;
}
static int fc(const char *wav) {
    host h;
    int64_t n, L, fcut, last_start;
    float *pcm = read_wav(wav, &n);
    src s;
    volatile int cancel = 0;
    char extra[128];
    if (!pcm || host_load(&h) != BBF_OK) return 2;
    L = dur_us_ceil(n);
    SetEnvironmentVariableA("BB_ASR_WINDOW_S", NULL);
    src_init(&s, pcm, n, n, n, 0); one(&h, "FC_product", M15, &s, n, NULL, NULL, NULL);
    EnterCriticalSection(&g_cs); fcut = first_forced_cut(); LeaveCriticalSection(&g_cs);
    src_init(&s, pcm, n, n, -1, 3600000000LL); s.fixed_pull = 160; one(&h, "FC_product_160_unknown_1h", M15, &s, -1, NULL, NULL, NULL);
    src_init(&s, pcm, n, n, n, MAXUS - L - 1000000); s.random_pulls = 1; one(&h, "FC_product_near_limit", M15, &s, n, NULL, NULL, NULL);
    /* cancellation 5 s of audio after the first forced cut (inside the window that follows it) and in the last window */
    if (fcut > 0) {
        cancel = 0; src_init(&s, pcm, n, n, n, 0); s.cancel_at = fcut + 5 * SR; s.cancel_flag = &cancel;
        snprintf(extra, sizeof extra, "\"cancel_at_frame\":%lld", (long long)s.cancel_at);
        one(&h, "FC_cancel_after_forced", M15, &s, n, &cancel, extra, NULL);
    }
    last_start = n - 30 * SR;
    cancel = 0; src_init(&s, pcm, n, n, n, 0); s.cancel_at = last_start; s.cancel_flag = &cancel;
    snprintf(extra, sizeof extra, "\"cancel_at_frame\":%lld", (long long)s.cancel_at);
    one(&h, "FC_cancel_last_window", M15, &s, n, &cancel, extra, NULL);
    src_init(&s, pcm, n, n, n, 0); one(&h, "FC_product_after_cancel", M15, &s, n, NULL, NULL, NULL);
    SetEnvironmentVariableA("BB_ASR_WINDOW_S", "30");
    src_init(&s, pcm, n, n, n, 0); one(&h, "FC_w30", M15, &s, n, NULL, NULL, NULL);
    SetEnvironmentVariableA("BB_ASR_WINDOW_S", "600");
    src_init(&s, pcm, n, n, n, 0); one(&h, "FC_w600_reference", M15, &s, n, NULL, NULL, NULL);
    SetEnvironmentVariableA("BB_ASR_WINDOW_S", NULL);
    fprintf(g_cases, "{\"id\":\"FC_info\",\"frames\":%lld,\"first_forced_cut\":%lld}\n", (long long)n, (long long)fcut);
    host_unload(&h);
    return 0;
}


/* ------------------------------------------------------------------ LC: drain after cancellation (original QA Q195 scenario, repeated) */
static volatile int *g_lc_flag;
static int g_lc_delay;
static DWORD WINAPI lc_cancel(LPVOID u) { (void)u; Sleep((DWORD)g_lc_delay); *g_lc_flag = 1; return 0; }
static int lc(const char *wav, int iters) {
    int64_t n;
    float *pcm = read_wav(wav, &n);
    int i;
    if (!pcm) return 2;
    for (i = 0; i < iters; i++) {
        host h;
        src s;
        volatile int cancel = 0;
        char *req, *out = NULL, err[512] = "";
        bbf_progress bp;
        prog pg;
        HANDLE th;
        int rc, aw, aw2, drain, refused;
        double t0, tret;
        if (host_load(&h) != BBF_OK) return 2;
        src_init(&s, pcm, n, 5LL * 60 * SR, 5LL * 60 * SR, 0);
        req = treq(M15, 5LL * 60 * SR, 0);
        memset(&pg, 0, sizeof pg);
        bp.user = &pg; bp.report = prep; bp.cancel = &cancel;
        g_lc_flag = &cancel; g_lc_delay = 2500;
        th = CreateThread(NULL, 0, lc_cancel, NULL, 0, NULL);
        log_reset();
        t0 = now_ms();
        rc = h.t->transcribe(h.m, req, &s.pcm, &bp, &out, err, sizeof err);
        tret = now_ms();
        WaitForSingleObject(th, INFINITE); CloseHandle(th);
        aw = (int)h.d->active_work(h.m);
        if (out) h.t->free_mem(out);
        aw2 = (int)h.d->active_work(h.m);
        refused = -1;
        if (aw2 > 0) { h.d->destroy(h.m); refused = h.d->query(h.m, BBF_CAP_ASR_V1) != NULL; }  /* must be refused while busy */
        drain = refused == 0 ? -2 : wait_idle(&h, 60000);
        fprintf(g_cases, "{\"id\":\"LC_%03d\",\"rc\":%d,\"result\":%s,\"active_after_return\":%d,\"active_after_free\":%d,\"destroy_refused\":%d,"
                         "\"drain_ms\":%d,\"return_ms\":%.1f,\"reads\":%lld,\"frames\":%lld,\"log\":",
                i, rc, out ? "true" : "false", aw, aw2, refused, drain, tret - t0, (long long)s.reads, (long long)s.frames);
        EnterCriticalSection(&g_cs); jstr(g_cases, g_log); LeaveCriticalSection(&g_cs);
        fputs("}\n", g_cases); fflush(g_cases);
        printf("LC_%03d rc=%d result=%d active %d->%d destroy_refused=%d drain=%d ms\n", i, rc, out != NULL, aw, aw2, refused, drain);
        fflush(stdout);
        if (drain >= 0) { h.d->destroy(h.m); h.m = NULL; FreeLibrary(h.lib); }
        free(req);
        if (drain < 0) return 3;
    }
    return 0;
}

/* ------------------------------------------------------------------ MC: private bytes across load/transcribe/unload cycles (original QA Q190 scenario, longer) */
static double priv_mb(void) {
    PROCESS_MEMORY_COUNTERS_EX c;
    memset(&c, 0, sizeof c);
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&c, sizeof c);
    return (double)c.PrivateUsage / 1e6;
}
static int mc(const char *wav, int iters) {
    int64_t n;
    float *pcm = read_wav(wav, &n);
    int i;
    double p0 = priv_mb();
    if (!pcm) return 2;
    fprintf(g_cases, "{\"id\":\"MC_start\",\"private_mb\":%.1f}\n", p0);
    for (i = 0; i < iters; i++) {
        host h;
        src s;
        char id[32];
        int loaded;
        if (host_load(&h) != BBF_OK) return 2;
        src_init(&s, pcm, n, n, n, 0);
        snprintf(id, sizeof id, "MC_%03d", i);
        one(&h, id, M15, &s, n, NULL, NULL, NULL);
        host_unload(&h);
        loaded = GetModuleHandleA("bb_asr.dll") != NULL;
        fprintf(g_cases, "{\"id\":\"MC_%03d_mem\",\"private_mb\":%.1f,\"still_mapped\":%d}\n", i, priv_mb(), loaded);
        printf("MC_%03d private %.1f MB mapped %d\n", i, priv_mb(), loaded);
        fflush(stdout);
    }
    return 0;
}

/* ------------------------------------------------------------------ QX: targeted Q195 experiment (finite)
 * The original suite's Q195 (75ecc32) cancels a 5-min looped-speech job at 2.5 s, never frees r.out, then requires
 * active_work 0 within 10 s. If the job COMPLETES before the cancel (fast runner: 5 min decodes in ~2.5 s), the held
 * result is counted in active_work (bbf_interop_v1.h: retained buffers count) and the original sequence cannot drain.
 * QX-A: uncancelled job, original sequence (result held): rc, active_work, destroy refused?, 3 s wait -> then free.
 * QX-B: cancel delay swept across the measured completion time; per case rc, return time, frames, active_work while
 *       the result is held, and drain after releasing it. */
static volatile int *g_qx_flag;
static HANDLE g_qx_stop;
static DWORD g_qx_delay;
static DWORD WINAPI qx_cancel(LPVOID u) { (void)u; if (WaitForSingleObject(g_qx_stop, g_qx_delay) == WAIT_TIMEOUT) *g_qx_flag = 1; return 0; }
static int qx_case(const float *pcm, int64_t n, const char *id, int delay_ms, int hold_wait_ms, double *ret_ms) {
    host h;
    src s;
    volatile int cancel = 0;
    char *req, *out = NULL, err[512] = "";
    bbf_progress bp;
    prog pg;
    HANDLE th = NULL;
    int rc, aw_ret, aw_hold, refused, drain_hold, drain_free;
    double t0, tret;
    if (host_load(&h) != BBF_OK) return -100;
    src_init(&s, pcm, n, 5LL * 60 * SR, 5LL * 60 * SR, 0);
    req = treq(M15, 5LL * 60 * SR, 0);
    memset(&pg, 0, sizeof pg);
    bp.user = &pg; bp.report = prep; bp.cancel = &cancel;
    if (delay_ms >= 0) { g_qx_flag = &cancel; g_qx_delay = (DWORD)delay_ms; ResetEvent(g_qx_stop); th = CreateThread(NULL, 0, qx_cancel, NULL, 0, NULL); }
    t0 = now_ms();
    rc = h.t->transcribe(h.m, req, &s.pcm, &bp, &out, err, sizeof err);
    tret = now_ms();
    if (th) { SetEvent(g_qx_stop); WaitForSingleObject(th, INFINITE); CloseHandle(th); }
    aw_ret = (int)h.d->active_work(h.m);
    /* original Q195 sequence with whatever result is held */
    refused = -1;
    if (aw_ret > 0) { h.d->destroy(h.m); refused = h.d->query(h.m, BBF_CAP_ASR_V1) != NULL; }
    drain_hold = refused == 0 ? -2 : wait_idle(&h, hold_wait_ms);
    aw_hold = refused == 0 ? -2 : (int)h.d->active_work(h.m);
    if (out) h.t->free_mem(out);
    drain_free = refused == 0 ? -2 : wait_idle(&h, 10000);
    fprintf(g_cases, "{\"id\":\"%s\",\"delay_ms\":%d,\"rc\":%d,\"result\":%s,\"return_ms\":%.1f,\"frames\":%lld,\"active_after_return\":%d,"
                     "\"destroy_refused\":%d,\"drain_while_held_ms\":%d,\"active_while_held\":%d,\"drain_after_free_ms\":%d}\n",
            id, delay_ms, rc, out ? "true" : "false", tret - t0, (long long)s.frames, aw_ret, refused, drain_hold, aw_hold, drain_free);
    fflush(g_cases);
    printf("%s delay=%d rc=%d result=%d return=%.0f ms frames=%lld active=%d refused=%d held_drain=%d held_active=%d free_drain=%d\n",
           id, delay_ms, rc, out != NULL, tret - t0, (long long)s.frames, aw_ret, refused, drain_hold, aw_hold, drain_free);
    fflush(stdout);
    if (drain_free >= 0) { h.d->destroy(h.m); h.m = NULL; FreeLibrary(h.lib); }
    free(req);
    if (ret_ms) *ret_ms = tret - t0;
    return rc;
}
static int qx(const char *wav) {
    int64_t n;
    float *pcm = read_wav(wav, &n);
    double tc = 0, t;
    int i, k;
    char id[48];
    if (!pcm) return 2;
    g_qx_stop = CreateEventA(NULL, TRUE, FALSE, NULL);
    for (i = 0; i < 3; i++) {   /* QX-A: uncancelled, result held for 3 s (original sequence), then released */
        snprintf(id, sizeof id, "QXA_%d", i);
        qx_case(pcm, n, id, -1, 3000, &t);
        tc += t / 3;
    }
    fprintf(g_cases, "{\"id\":\"QX_completion\",\"mean_uncancelled_ms\":%.1f}\n", tc);
    printf("QX completion time (uncancelled, 5 min) %.0f ms\n", tc);
    for (k = 0; k <= 10; k++) {  /* QX-B: delays 0.5 T .. 1.5 T, 2 repeats, held-result wait 1 s */
        int d = (int)(tc * (0.5 + 0.1 * k));
        for (i = 0; i < 2; i++) { snprintf(id, sizeof id, "QXB_%02d_%d", k, i); qx_case(pcm, n, id, d, 1000, NULL); }
    }
    { int fixed[] = {2500, 2500, 2500}; for (i = 0; i < 3; i++) { snprintf(id, sizeof id, "QXC_2500_%d", i); qx_case(pcm, n, id, fixed[i], 1000, NULL); } }
    CloseHandle(g_qx_stop);
    return 0;
}

int main(int argc, char **argv) {
    const char *cmd = argc > 1 ? argv[1] : "", *wav = NULL, *list = NULL, *target = NULL, *alt = NULL;
    int i, iters = 40, rc = 2;
    char p[1200];
    InitializeCriticalSection(&g_cs);
    for (i = 2; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--module")) snprintf(g_dll, sizeof g_dll, "%s", argv[i + 1]);
        else if (!strcmp(argv[i], "--packages")) snprintf(g_packages, sizeof g_packages, "%s", argv[i + 1]);
        else if (!strcmp(argv[i], "--out")) snprintf(g_outdir, sizeof g_outdir, "%s", argv[i + 1]);
        else if (!strcmp(argv[i], "--wav")) wav = argv[i + 1];
        else if (!strcmp(argv[i], "--list")) list = argv[i + 1];
        else if (!strcmp(argv[i], "--target")) target = argv[i + 1];
        else if (!strcmp(argv[i], "--alt")) alt = argv[i + 1];
        else if (!strcmp(argv[i], "--iters")) iters = atoi(argv[i + 1]);
    }
    CreateDirectoryA(g_outdir, NULL);
    snprintf(p, sizeof p, "%s\\out", g_outdir); CreateDirectoryA(p, NULL);
    snprintf(p, sizeof p, "%s\\cases.jsonl", g_outdir);
    g_cases = fopen(p, "ab");
    if (!g_cases) return 2;
    if (!strcmp(cmd, "f1") && wav) rc = f1(wav);
    else if (!strcmp(cmd, "f2") && list && target && alt) rc = f2(list, target, alt, iters);
    else if (!strcmp(cmd, "fc") && wav) rc = fc(wav);
    else if (!strcmp(cmd, "lc") && wav) rc = lc(wav, iters);
    else if (!strcmp(cmd, "mc") && wav) rc = mc(wav, iters);
    else if (!strcmp(cmd, "qx") && wav) rc = qx(wav);
    else fprintf(stderr, "usage: qa_h02_host f1|f2|fc ...\n");
    fclose(g_cases);
    return rc;
}
