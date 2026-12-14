/* ph_e2e.c — Media→PCM(→ASR) over the PRODUCT host path (PH06-GH02). Engineering test trust only.
 *
 * Unlike the PH06-GH01 engineering host (gh_e2e.c + gh_plat.c: AddDllDirectory + LoadLibraryExW by path), everything
 * here goes through the promoted Foundation 1.5.0 components, unmodified:
 *   package manager (src/packages, test-trust build)  import + signature + inventory + runtime closure rules
 *   trust gate (src/app/bbf_pkg_gate.c)               verified native entry, descriptor/table checks, leases, binding
 *   host (src/core/bbf_host*.c)                       load-time runtime lease + host-only mapping BEFORE the module,
 *                                                      mapping audit, generation-scoped tables, accounts 1-5,
 *                                                      quarantine, gated media@1 per-reader cancel, engine-call validation
 * The program never calls LoadLibrary/AddDllDirectory/SetDllDirectory itself.
 *
 *   ph_e2e install  --root R --pins PINS --dist DIST [--dist DIST2 ...] [--accepted ACCEPTED_ART] --out J
 *   ph_e2e negative --root R --pins PINS --out J               tamper / missing-runtime / removal-in-use controls
 *   ph_e2e pcm      --root R --pins PINS --file F --out J [options]
 *   ph_e2e transcribe --root R --pins PINS --file F --model ID --out J [options]   (asr@1 via bbf_host_engine_call)
 * PH06-GH-R03 targeted regression modes (finite; no engine change):
 *   ph_e2e opencancel  --root R --pins PINS --file F --oc-cancel 0|1 --out J   (N-1, Windows) media@1.open() held inside
 *                      the engine's FFmpeg file open by an exclusive oplock on F; with --oc-cancel 1 the process-wide stop
 *                      (bbf_host_unload timeout 0: job cancel + cancel_all) lands while open() is provably blocked; then the
 *                      oplock is released. Expected: BBF_CANCELLED (1.1.1, F-GH02-1), control BBF_OK.
 *   ph_e2e leaseremove --root R --pins PINS --file WAV --model ID --model-version V --model-sha H --out J
 *                      (N-2) removal of a model package while the loaded asr@1 instance holds its lease: BBF_E_BUSY and the
 *                      version stays; after unload the removal succeeds and the same exact pin is NOT_FOUND (no substitute)
 *   ph_e2e conflict    --root R --pins PINS --dist D --pkg ID --pkg-version V --out J   import of a same-version package
 *                      with different signed bytes into a store that holds the issued one: BBF_E_CONFLICT
 * Options: [--range S:E] [--duration-us N] [--pull N] [--engine-pull N] [--max-gap-us N] [--ramp16 1 --ramp-offset N]
 *          [--compare-wav WAV --compare-at N] [--dump-pcm P] [--cancel-after-frames N] [--reader-cancel-after-ms N]
 *          [--flag-cancel-after-ms N] [--media-cancel-all-after-frames N] [--fail-after-calls N] [--file-b F2]
 *          [--compare-wav-b WAV] [--cycles N] [--unload-after-ms N] [--asset-sha HEX] [--timing preferred|none]
 * Writes one JSON report; exit 0 when the run itself completed (the report holds every status). */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "pkg_fixture.h"
#include "bb_media_pcm.h"
#include "bb_mt_reader.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_interop.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include "cJSON.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <winioctl.h>
#include <psapi.h>
#else
#include <dlfcn.h>
#endif

#define UUID_R "7d1f2a10-0000-4000-8000-00000000a001"
#define UUID_T "7d1f2a10-0000-4000-8000-00000000a002"
#define UUID_C "7d1f2a10-0000-4000-8000-00000000a003"
#define UUID_A "7d1f2a10-0000-4000-8000-00000000a004"
#define MOD_MEDIA "module.media"   /* module id = package id (1.5.0) */
#define PKG_MEDIA "module.media"
#define MOD_ASR "module.asr"
#define PKG_ASR "module.asr"
#define RT_ID "runtime.ffmpeg-min"

typedef struct opts {
    const char *mode, *root, *pins, *file, *file_b, *out, *compare_wav, *compare_wav_b, *dump_pcm, *model, *asset_sha,
        *timing, *accepted, *accepted_asr, *model_version, *model_sha, *language, *pkg, *pkg_version;
    int oc_cancel;
    int64_t start_us;
    const char *dist[8];
    int ndist;
    int64_t range_start, range_end, duration_us, max_gap_us, compare_at, cancel_after_frames, reader_cancel_ms,
        flag_cancel_ms, media_cancel_after_frames, unload_after_ms, ramp_offset, reader_cancel_frames, flag_cancel_frames, unload_after_frames;
    uint32_t pull, engine_pull;
    int ramp16, fail_after_calls, cycles;
} opts;

/* ------------------------------------------------------------------ JSON writer */
typedef struct jb { char *p; size_t n, cap; } jb;
static void jput(jb *b, const char *s, size_t n) {
    if (b->n + n + 1 > b->cap) { b->cap = (b->n + n + 1) * 2 + 4096; b->p = (char *)realloc(b->p, b->cap); }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}
static void jf(jb *b, const char *fmt, ...) {
    char tmp[4096];
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (n > 0) jput(b, tmp, (size_t)(n < (int)sizeof tmp ? n : (int)sizeof tmp - 1));
}
#define JL(b, lit) jput((b), (lit), sizeof(lit) - 1)
static void jstr(jb *b, const char *s) {
    JL(b, "\"");
    for (; s && *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') { char e[2] = { '\\', (char)c }; jput(b, e, 2); }
        else if (c < 0x20) jf(b, "\\u%04x", c);
        else jput(b, (const char *)&c, 1);
    }
    JL(b, "\"");
}
static void jraw(jb *b, const char *s) { if (s) jput(b, s, strlen(s)); else JL(b, "null"); }

/* ------------------------------------------------------------------ process facts */
typedef struct pmem { int64_t ws, peak_ws, priv, handles; } pmem;
static void mem_now(pmem *m) {
    memset(m, 0, sizeof *m);
#ifdef _WIN32
    {
        PROCESS_MEMORY_COUNTERS_EX pc;
        DWORD hc = 0;
        memset(&pc, 0, sizeof pc);
        pc.cb = sizeof pc;
        if (GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pc, sizeof pc)) {
            m->ws = (int64_t)pc.WorkingSetSize; m->peak_ws = (int64_t)pc.PeakWorkingSetSize; m->priv = (int64_t)pc.PrivateUsage;
        }
        if (GetProcessHandleCount(GetCurrentProcess(), &hc)) m->handles = hc;
    }
#endif
}
static void mem_json(jb *b, const char *name, const pmem *m) {
    jf(b, "\"%s\":{\"working_set\":%lld,\"peak_working_set\":%lld,\"private\":%lld,\"handles\":%lld}", name, (long long)m->ws,
       (long long)m->peak_ws, (long long)m->priv, (long long)m->handles);
}
/* full path of a mapped image by base name ("" when not mapped) */
static int mapped_path(const char *base, char *out, size_t cap) {
    out[0] = 0;
#ifdef _WIN32
    {
        wchar_t w[300], p[1100];
        HMODULE h;
        MultiByteToWideChar(CP_UTF8, 0, base, -1, w, 300);
        h = GetModuleHandleW(w);
        if (!h) return 0;
        if (GetModuleFileNameW(h, p, 1100)) WideCharToMultiByte(CP_UTF8, 0, p, -1, out, (int)cap, NULL, NULL);
        return 1;
    }
#else
    (void)base; (void)cap;
    return 0;
#endif
}
static int path_under(const char *path, const char *dir) {   /* case-insensitive, / and \ equivalent, \\?\ ignored */
    size_t i;
    if (!dir[0]) return 0;
    if (!strncmp(path, "\\\\?\\", 4)) path += 4;
    if (!strncmp(dir, "\\\\?\\", 4)) dir += 4;
    for (i = 0; dir[i]; i++) {
        char a = path[i], c = dir[i];
        if (!a) return 0;
        if (a == '\\') a = '/';
        if (c == '\\') c = '/';
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (a != c) return 0;
    }
    return 1;
}

/* ------------------------------------------------------------------ WAV (16 kHz mono s16/f32) */
typedef struct wavr { FILE *f; int fmt; int64_t frames, pos; } wavr;
static int wav_open(wavr *w, const char *path) {
    unsigned char h[12], ck[8];
    memset(w, 0, sizeof *w);
    w->f = fopen(path, "rb");
    if (!w->f || fread(h, 1, 12, w->f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) return -1;
    while (fread(ck, 1, 8, w->f) == 8) {
        uint32_t sz = ck[4] | ck[5] << 8 | ck[6] << 16 | (uint32_t)ck[7] << 24;
        if (!memcmp(ck, "fmt ", 4)) {
            unsigned char fm[40];
            int tag, ch, bits;
            uint32_t rate;
            if (sz < 16 || sz > 40 || fread(fm, 1, sz, w->f) != sz) return -1;
            tag = fm[0] | fm[1] << 8; ch = fm[2] | fm[3] << 8; bits = fm[14] | fm[15] << 8;
            rate = fm[4] | fm[5] << 8 | fm[6] << 16 | (uint32_t)fm[7] << 24;
            if (tag == 0xFFFE && sz >= 26) tag = fm[24] | fm[25] << 8;
            if (rate != 16000 || ch != 1) return -2;
            w->fmt = (tag == 1 && bits == 16) ? 1 : (tag == 3 && bits == 32) ? 3 : 0;
            if (!w->fmt) return -2;
            if (sz & 1) fseek(w->f, 1, SEEK_CUR);
        } else if (!memcmp(ck, "data", 4)) {
            w->frames = sz / (w->fmt == 1 ? 2 : 4);
            return w->fmt ? 0 : -1;
        } else fseek(w->f, (long)(sz + (sz & 1)), SEEK_CUR);
    }
    return -1;
}
static uint32_t wav_read(wavr *w, float *dst, uint32_t n) {
    uint32_t k, got = 0;
    if (w->pos + n > w->frames) n = (uint32_t)(w->frames - w->pos);
    if (w->fmt == 1) {
        int16_t tmp[4096];
        while (got < n) {
            uint32_t c = n - got > 4096 ? 4096 : n - got, r = (uint32_t)fread(tmp, 2, c, w->f);
            for (k = 0; k < r; k++) dst[got + k] = (float)tmp[k] / 32768.0f;
            got += r;
            if (r < c) break;
        }
    } else got = (uint32_t)fread(dst, 4, n, w->f);
    w->pos += got;
    return got;
}
static void wav_close(wavr *w) { if (w->f) fclose(w->f); w->f = NULL; }

/* ------------------------------------------------------------------ fault-injecting media@1 wrapper (E20 parity) */
static const bbf_media_v1 *g_real_media;
static bbf_media_v1 g_fault_media;
static volatile int g_fault_after, g_fault_calls;
static int fault_read_audio(bbf_media_reader *r, const bbf_audio_format *w, uint32_t mx, bbf_audio_buffer *out) {
    if (++g_fault_calls > g_fault_after) return BBF_E_IO;
    return g_real_media->read_audio(r, w, mx, out);
}

/* ------------------------------------------------------------------ tap over the PCM source (same checks as gh_e2e) */
typedef struct tap {
    const bbf_pcm_source_v1 *inner;
    bbf_pcm_source_v1 outer;
    int64_t frames, reads, max_got;
    int ramp16;
    int64_t ramp_first, ramp_offset, ramp_bad, ramp_silence, ramp_first_bad;
    wavr cmp;
    int cmp_on;
    int64_t cmp_at, cmp_bad, cmp_first_bad, cmp_nonzero_outside;
    FILE *dump;
    volatile int *cancel;
    int64_t cancel_after_frames;
    volatile int64_t *shared_frames;
    int last_rc;
    float *ref;
} tap;
static float ramp_val(int64_t idx) { return (float)((idx % 30011) + 1) / 32768.0f; }
static int tap_read(void *ctx, float *dst, uint32_t mx, uint32_t *got) {
    tap *t = (tap *)ctx;
    uint32_t k;
    int rc;
    t->reads++;
    rc = t->inner->read(t->inner->ctx, dst, mx, got);
    t->last_rc = rc;
    if (rc != BBF_OK) return rc;
    if (*got > t->max_got) t->max_got = *got;
    if (t->ramp16)
        for (k = 0; k < *got; k++) {
            float v = dst[k];
            if (v == 0.0f) { t->ramp_silence++; continue; }
            if (v != ramp_val(t->ramp_first + t->frames + k - t->ramp_offset)) {
                if (!t->ramp_bad) t->ramp_first_bad = t->frames + k;
                t->ramp_bad++;
            }
        }
    if (t->cmp_on)
        for (k = 0; k < *got;) {
            int64_t p = t->frames + k;
            uint32_t want, r, j;
            if (p < t->cmp_at || t->cmp.pos >= t->cmp.frames) {
                if (dst[k] != 0.0f) t->cmp_nonzero_outside++;
                k++;
                continue;
            }
            want = *got - k;
            if ((int64_t)want > t->cmp.frames - t->cmp.pos) want = (uint32_t)(t->cmp.frames - t->cmp.pos);
            r = wav_read(&t->cmp, t->ref, want);
            if (!r) { k++; continue; }
            for (j = 0; j < r; j++)
                if (dst[k + j] != t->ref[j]) {
                    if (!t->cmp_bad) t->cmp_first_bad = p + j;
                    t->cmp_bad++;
                }
            k += r;
        }
    if (t->dump && *got) fwrite(dst, sizeof(float), *got, t->dump);
    t->frames += *got;
    if (t->shared_frames) *t->shared_frames = t->frames;
    if (t->cancel && t->cancel_after_frames >= 0 && t->frames >= t->cancel_after_frames) *t->cancel = 1;
    return BBF_OK;
}

/* ------------------------------------------------------------------ host composition (real pm + gate + host) */
typedef struct hostc {
    bbf_pkgmgr *pm;
    bbf_trust_gate gate;
    bbf_jobs *js;
    bbf_host *h;
} hostc;
static int is_loaded_cb(void *u, const char *id) { return bbf_host_is_loaded((bbf_host *)u, id); }
static int add_keys(bbf_pkgmgr *pm, const char *pins, char *err, size_t cap) {
    char *d = NULL;
    size_t n = 0;
    cJSON *j, *k;
    bbf_error e;
    int rc = BBF_OK;
    if (bbf_read_file(pins, &d, &n) != BBF_OK || !(j = cJSON_ParseWithLength(d, n))) { snprintf(err, cap, "pins unreadable"); bbf_free(d); return BBF_E_IO; }
    cJSON_ArrayForEach(k, cJSON_GetObjectItemCaseSensitive(j, "test_keys")) {
        const char *id = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(k, "key_id"));
        const char *pub = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(k, "public_key_hex"));
        const char *al = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(k, "allow"));
        memset(&e, 0, sizeof e);
        if (id && pub && al && (rc = bbf_pkg_trust_add(pm, id, pub, al, &e)) != BBF_OK) { snprintf(err, cap, "trust_add %s: %s", id, e.message); break; }
    }
    cJSON_Delete(j);
    bbf_free(d);
    return rc;
}
static int host_open(hostc *c, const char *root, const char *pins, char *err, size_t cap) {
    bbf_error e;
    bbf_jobs_config jc;
    bbf_host_config hc;
    int rc;
    memset(c, 0, sizeof *c);
    memset(&e, 0, sizeof e);
    if (!(c->pm = fx_open(root, &e))) { snprintf(err, cap, "pm open: %s", e.message); return e.code ? e.code : BBF_E_IO; }
    if ((rc = add_keys(c->pm, pins, err, cap)) != BBF_OK) return rc;
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
    jc.workers = 3;
    if (!(c->js = bbf_jobs_new(&jc, &e))) { snprintf(err, cap, "jobs: %s", e.message); return BBF_E_INTERNAL; }
    if ((rc = bbf_pkg_trust_gate(c->pm, &c->gate, &e)) != BBF_OK) { snprintf(err, cap, "trust gate: %s", e.message); return rc; }
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1);
    hc.jobs = c->js;
    hc.trust = &c->gate;
    hc.locale = "en";
    if (!(c->h = bbf_host_new(&hc, &e))) { snprintf(err, cap, "host: %s", e.message); return e.code ? e.code : BBF_E_INTERNAL; }
    bbf_pkg_set_loaded_query(c->pm, is_loaded_cb, c->h);
    if ((rc = bbf_host_declare(c->h, MOD_MEDIA, PKG_MEDIA, NULL)) != BBF_OK) { snprintf(err, cap, "declare media"); return rc; }
    if ((rc = bbf_host_declare(c->h, MOD_ASR, PKG_ASR, NULL)) != BBF_OK) { snprintf(err, cap, "declare asr"); return rc; }
    bbf_host_refresh(c->h);
    return BBF_OK;
}
static void host_close(hostc *c) {
    if (c->h) bbf_host_free(c->h);
    if (c->js) bbf_jobs_free(c->js);
    if (c->pm) bbf_pkg_close(c->pm);
    memset(c, 0, sizeof *c);
}
static void mod_info_json(jb *b, hostc *c, const char *id) {
    bbf_mod_info mi;
    memset(&mi, 0, sizeof mi);
    mi.abi = 1; mi.size = sizeof mi;
    if (bbf_host_info_by_id(c->h, id, &mi) != BBF_OK) { JL(b, "null"); return; }
    jf(b, "{\"state\":\"%s\",\"version\":", bbf_mod_state_name(mi.state));
    jstr(b, mi.version);
    jf(b, ",\"loads\":%d,\"unloads\":%d,\"jobs_active\":%d,\"quarantined\":%d,\"message\":", mi.loads, mi.unloads, mi.jobs_active,
       bbf_host_is_quarantined(c->h, id));
    jstr(b, mi.message);
    JL(b, "}");
}
/* where the load-time runtime and the module are mapped from (must be the verified store payloads) */
static void mapping_json(jb *b, hostc *c) {
    static const char *const RT[] = { "avutil-60.dll", "swresample-6.dll", "swscale-9.dll", "avcodec-62.dll", "avformat-62.dll", "avfilter-11.dll" };
    char rdir[1024] = "", mdir[1024] = "", ver[64] = "", p[1100];
    size_t i;
    int all_rt = 1, any_rt = 0, from_store = 1;
    bbf_pkg_active(c->pm, RT_ID, ver, sizeof ver, rdir, sizeof rdir);
    jf(b, "{\"runtime_version\":");
    jstr(b, ver);
    bbf_pkg_active(c->pm, PKG_MEDIA, ver, sizeof ver, mdir, sizeof mdir);
    JL(b, ",\"runtime_libraries\":{");
    for (i = 0; i < sizeof RT / sizeof RT[0]; i++) {
        int m = mapped_path(RT[i], p, sizeof p);
        any_rt |= m;
        all_rt &= m;
        if (m && !path_under(p, rdir)) from_store = 0;
        jf(b, "%s\"%s\":", i ? "," : "", RT[i]);
        jstr(b, p);
    }
    jf(b, "},\"runtime_all_mapped\":%d,\"runtime_any_mapped\":%d,\"runtime_from_store\":%d", all_rt, any_rt, any_rt ? from_store : 0);
    {
        int m = mapped_path("bb_media.dll", p, sizeof p);
        jf(b, ",\"media_module_mapped\":%d,\"media_module_from_store\":%d,\"media_module_path\":", m, m && path_under(p, mdir));
        jstr(b, p);
    }
    jf(b, ",\"runtime_leases\":%d,\"module_media_leases\":%d}", bbf_pkg_lease_count(c->pm, RT_ID), bbf_pkg_lease_count(c->pm, PKG_MEDIA));
}

/* ------------------------------------------------------------------ install */
static int do_install(const opts *o, jb *b) {
    bbf_error e;
    bbf_pkgmgr *pm;
    char err[512] = "";
    int i, rc;
    bbf_rmtree(o->root);
    bbf_mkdirs(o->root);
    memset(&e, 0, sizeof e);
    pm = fx_open(o->root, &e);
    jf(b, ",\"pm_open\":%d", pm ? 0 : e.code);
    if (!pm) return 1;
    rc = add_keys(pm, o->pins, err, sizeof err);
    jf(b, ",\"trust_keys\":%d,\"imports\":[", rc == BBF_OK ? bbf_pkg_trust_count(pm) : -1);
    {
        static const char *const ORDER[][2] = { { RT_ID, "8.1.4-bb.4" }, { PKG_MEDIA, "1.1.1" }, { PKG_ASR, "1.1.0" },
                                                { "bb.asr.fa.shenava-rizeh-v1.5", "1.5.0" }, { "bb.asr.fa.tinyasr-en-fa", "2026.12.5" },
                                                { "bb.asr.fa.shenava-rizeh-v1.6", "1.6.0" } };
        int first = 1;
        size_t k;
        for (k = 0; k < sizeof ORDER / sizeof ORDER[0]; k++)
            for (i = 0; i < o->ndist; i++) {
                char dir[1200], probe[1300];
                snprintf(dir, sizeof dir, "%s/packages/%s", o->dist[i], ORDER[k][0]);
                snprintf(probe, sizeof probe, "%s/%s-%s.manifest.json", dir, ORDER[k][0], ORDER[k][1] ? ORDER[k][1] : "");
                { FILE *pf = fopen(probe, "rb"); if (!pf) continue; fclose(pf); }
                memset(&e, 0, sizeof e);
                rc = bbf_pkg_import(pm, dir, ORDER[k][0], ORDER[k][1], NULL, &e);
                jf(b, "%s{\"id\":\"%s\",\"version\":\"%s\",\"rc\":\"%s\",\"message\":", first ? "" : ",", ORDER[k][0],
                   ORDER[k][1], bbf_status_name(rc));
                jstr(b, e.message);
                JL(b, "}");
                first = 0;
            }
    }
    JL(b, "]");
    if (o->accepted) {   /* the accepted pre-1.5 identities are refused by the 1.5.0 package manager (why they are re-issued) */
        char dir[1200];
        snprintf(dir, sizeof dir, "%s/packages/%s", o->accepted, RT_ID);
        memset(&e, 0, sizeof e);
        rc = bbf_pkg_import(pm, dir, RT_ID, "8.1.4-bb.3", NULL, &e);
        jf(b, ",\"accepted_runtime_8_1_4_bb_3\":{\"rc\":\"%s\",\"message\":", bbf_status_name(rc));
        jstr(b, e.message);
        snprintf(dir, sizeof dir, "%s/packages/%s", o->accepted, PKG_MEDIA);
        memset(&e, 0, sizeof e);
        rc = bbf_pkg_import(pm, dir, PKG_MEDIA, "1.0.2", NULL, &e);
        jf(b, "},\"accepted_module_media_1_0_2\":{\"rc\":\"%s\",\"message\":", bbf_status_name(rc));
        jstr(b, e.message);
        JL(b, "}");
    }
    if (o->accepted_asr) {   /* accepted module.asr 1.0.1 (pre-1.5 engine manifest name / module id): refused by the 1.5.0 pm */
        char dir[1200];
        snprintf(dir, sizeof dir, "%s/packages/%s", o->accepted_asr, PKG_ASR);
        memset(&e, 0, sizeof e);
        rc = bbf_pkg_import(pm, dir, PKG_ASR, "1.0.1", NULL, &e);
        jf(b, ",\"accepted_module_asr_1_0_1\":{\"rc\":\"%s\",\"message\":", bbf_status_name(rc));
        jstr(b, e.message);
        JL(b, "}");
    }
    {
        char *bind = bbf_pkg_native_binding_json(pm, PKG_ASR, &e);
        JL(b, ",\"asr_binding\":");
        jraw(b, bind);
        bbf_free(bind);
    }
    {
        char ver[64] = "";
        int a = bbf_pkg_active(pm, PKG_MEDIA, ver, sizeof ver, NULL, 0);
        jf(b, ",\"active\":{\"module.media\":\"%s\"", a == 1 ? ver : "");
        a = bbf_pkg_active(pm, RT_ID, ver, sizeof ver, NULL, 0);
        jf(b, ",\"runtime.ffmpeg-min\":\"%s\"", a == 1 ? ver : "");
        a = bbf_pkg_active(pm, PKG_ASR, ver, sizeof ver, NULL, 0);
        jf(b, ",\"module.asr\":\"%s\"}", a == 1 ? ver : "");
    }
    {
        char *bind = bbf_pkg_native_binding_json(pm, PKG_MEDIA, &e);
        JL(b, ",\"media_binding\":");
        jraw(b, bind);
        bbf_free(bind);
    }
    bbf_pkg_close(pm);
    return 0;
}

/* ------------------------------------------------------------------ one PCM / transcription job (host job) */
typedef struct job {
    const opts *o;
    hostc *c;
    const char *file, *compare_wav;
    const bbf_media_v1 *media;
    bbf_module_inst *minst;
    const bbf_asr_v1 *asr;
    int transcribe;
    bbf_job *hj;
    bb_mt_reader rd;
    volatile int *flag;
    int64_t cancel_after_frames;
    volatile int64_t frames_now;
    volatile int started, done, go;
    int rc_open_reader, rc_adapter, rc_engine, after_cancel_rc, generation;
    char reader_err[256], adapter_err[256], err[1024];
    bb_mpcm_stats st;
    tap tp;
    double t_start, t_end, ms_open, ms_engine;
    int64_t start_us, total_frames;
    char *result;
} job;

static void build_request(char *buf, size_t cap, const opts *o, int64_t total, int64_t start_us) {
    char tot[32], range[96], pin[400] = "";
    if (o->model_version && o->model_sha)   /* exact identity (native 1.5.0 PackagePin; feature pinned_model) */
        snprintf(pin, sizeof pin, ",\"model_pin\":{\"package_id\":\"%s\",\"version\":\"%s\",\"manifest_sha256\":\"%s\"}",
                 o->model ? o->model : "", o->model_version, o->model_sha);
    if (total < 0) snprintf(tot, sizeof tot, "null"); else snprintf(tot, sizeof tot, "%lld", (long long)total);
    if (o->range_start >= 0 && o->range_end >= 0)
        snprintf(range, sizeof range, "{\"start_us\":%lld,\"end_us\":%lld}", (long long)o->range_start, (long long)o->range_end);
    else snprintf(range, sizeof range, "null");
    snprintf(buf, cap,
             "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"" UUID_R "\",\"capability\":\"asr@1\","
             "\"operation\":\"transcribe\",\"input\":{\"schema\":\"blueberry.asr_transcribe_request.v1\","
             "\"transcript_id\":\"" UUID_T "\",\"content_id\":\"" UUID_C "\",\"source\":{\"asset_id\":\"" UUID_A "\","
             "\"asset_sha256\":\"%s\",\"audio_stream\":1,\"range_us\":%s},\"audio\":{\"transport\":\"host_pcm_stream\","
             "\"sample_rate\":16000,\"channels\":1,\"sample_format\":\"f32\",\"total_frames\":%s,\"start_us\":%lld},"
             "\"language\":\"%s\",\"model_package_id\":\"%s\",\"word_timing\":\"%s\"%s},\"deadline_ms\":null}",
             o->asset_sha ? o->asset_sha : "0000000000000000000000000000000000000000000000000000000000000000", range, tot,
             (long long)start_us, o->language ? o->language : "fa", o->model ? o->model : "", o->timing ? o->timing : "preferred", pin);
}

static int job_fn(bbf_job *hj, void *arg) {
    job *j = (job *)arg;
    const opts *o = j->o;
    bb_mpcm *a = NULL;
    bb_mpcm_config cfg;
    double t0;
    j->started = 1;
    while (!j->go) bbf_sleep_ms(1);   /* the main thread binds the reader to this job's flag first */
    t0 = bbf_now();
    j->t_start = t0;
    j->rc_adapter = j->rc_engine = -1000;
    j->rc_open_reader = bb_mt_reader_open(&j->rd, j->file, j->reader_err, sizeof j->reader_err);
    j->ms_open = (bbf_now() - t0) * 1000.0;
    if (j->rc_open_reader != BBF_OK) goto out;
    bb_mpcm_config_init(&cfg);
    cfg.range_start_us = o->range_start;
    cfg.range_end_us = o->range_end;
    cfg.duration_us = o->duration_us;
    cfg.media_pull_frames = o->pull;
    if (o->max_gap_us != -2) cfg.max_gap_us = o->max_gap_us;
    cfg.cancel = j->flag;
    j->rc_adapter = bb_mpcm_open(j->media, j->rd.r, &cfg, &a, j->adapter_err, sizeof j->adapter_err);
    if (j->rc_adapter != BBF_OK) goto out;
    j->start_us = bb_mpcm_source(a)->start_us;
    j->total_frames = bb_mpcm_source(a)->total_frames;
    {
        bb_mpcm_stats s0;
        tap *t = &j->tp;
        bb_mpcm_get_stats(a, &s0);
        memset(t, 0, sizeof *t);
        t->inner = bb_mpcm_source(a);
        t->outer = *t->inner;
        t->outer.read = tap_read;
        t->outer.ctx = t;
        t->ramp16 = o->ramp16;
        t->ramp_first = s0.first_sample;
        t->ramp_offset = o->ramp_offset;
        t->ramp_first_bad = t->cmp_first_bad = -1;
        t->ref = (float *)malloc(sizeof(float) * 480000);
        if (j->compare_wav) { t->cmp_on = wav_open(&t->cmp, j->compare_wav) == 0; t->cmp_at = o->compare_at; }
        if (o->dump_pcm && !o->file_b) t->dump = fopen(o->dump_pcm, "wb");
        t->cancel = j->flag;
        t->cancel_after_frames = j->cancel_after_frames;
        t->shared_frames = &j->frames_now;
    }
    t0 = bbf_now();
    if (j->transcribe) {   /* asr@1 through the host: request/result validation, signed operation, quarantine */
        bbf_engine_call call;
        bbf_progress p;
        bbf_error e;
        char req[4096];
        build_request(req, sizeof req, o, j->total_frames, j->start_us);
        memset(&p, 0, sizeof p);
        p.cancel = j->flag;
        BBF_STRUCT_INIT_HEADER(call, bbf_engine_call, 1);
        call.cap_id = BBF_CAP_ASR_V1;
        call.request_json = req;
        call.pcm = &j->tp.outer;
        call.progress = &p;
        memset(&e, 0, sizeof e);
        j->rc_engine = bbf_host_engine_call(j->c->h, &call, &j->result, &e);
        snprintf(j->err, sizeof j->err, "%s", e.message);
    } else {               /* PCM sink with the asr@1 pull discipline: flag between pulls, end on OK + got 0 */
        float *buf = (float *)malloc(sizeof(float) * (o->engine_pull ? o->engine_pull : 16000));
        uint32_t got;
        int rc = BBF_OK;
        for (;;) {
            if (*j->flag) { rc = BBF_CANCELLED; break; }
            rc = j->tp.outer.read(j->tp.outer.ctx, buf, o->engine_pull ? o->engine_pull : 16000, &got);
            if (rc != BBF_OK || got == 0) break;
        }
        free(buf);
        j->rc_engine = rc;
    }
    j->ms_engine = (bbf_now() - t0) * 1000.0;
    if (j->tp.dump) fclose(j->tp.dump);
    wav_close(&j->tp.cmp);
    free(j->tp.ref);
    {   /* sticky: after a per-reader cancel the reader keeps answering BBF_CANCELLED until close */
        bbf_audio_buffer ab;
        bbf_audio_format want;
        memset(&want, 0, sizeof want);
        want.abi = BBF_INTEROP_ABI; want.size = (uint32_t)sizeof want;
        want.sample_rate = 16000; want.channels = 1; want.sample_format = BBF_SAMPLE_F32;
        j->after_cancel_rc = 1000;
        if (j->rd.per_reader_rc == BBF_OK && j->rd.r) {
            memset(&ab, 0, sizeof ab);
            j->after_cancel_rc = j->media->read_audio(j->rd.r, &want, 1600, &ab);
            if (j->after_cancel_rc == BBF_OK && ab.release) ab.release(&ab);
        }
    }
out:
    if (a) { bb_mpcm_get_stats(a, &j->st); bb_mpcm_close(a); }
    bb_mt_reader_close(&j->rd);
    j->t_end = bbf_now();
    j->done = 1;
    (void)hj;
    return j->rc_engine == -1000 ? (j->rc_adapter != -1000 && j->rc_adapter != BBF_OK ? j->rc_adapter : j->rc_open_reader) : j->rc_engine;
}

static void report_job(jb *b, const char *name, const job *j, const opts *o) {
    const bb_mpcm_stats *s = &j->st;
    jf(b, ",\"%s\":{\"file\":", name);
    jstr(b, j->file);
    jf(b, ",\"rc_open_reader\":%d,\"reader_err\":", j->rc_open_reader);
    jstr(b, j->reader_err);
    jf(b, ",\"rc_adapter\":%d,\"adapter_err\":", j->rc_adapter);
    jstr(b, j->adapter_err);
    jf(b, ",\"rc_engine\":%d,\"rc_transcribe\":%d,\"err\":", j->rc_engine, j->transcribe ? j->rc_engine : -1000);
    jstr(b, j->err);
    jf(b, ",\"job_result\":%d,\"start_us\":%lld,\"total_frames_hint\":%lld", j->hj ? bbf_job_result(j->hj) : -1000,
       (long long)j->start_us, (long long)j->total_frames);
    jf(b, ",\"cancel\":{\"requested\":%d,\"per_reader_rc\":%d,\"after_cancel_rc\":%d,\"ms_cancel_to_end\":%.3f}",
       j->rd.cancel_requested, j->rd.per_reader_rc == 1000 ? -1000 : j->rd.per_reader_rc, j->after_cancel_rc,
       j->rd.cancel_requested ? (j->t_end - j->rd.t_cancel) * 1000.0 : -1.0);
    jf(b, ",\"ms\":{\"open_reader\":%.3f,\"engine\":%.3f,\"total\":%.3f,\"media_decode\":%.3f}", j->ms_open, j->ms_engine,
       (j->t_end - j->t_start) * 1000.0, (double)s->media_ns / 1e6);
    jf(b, ",\"adapter\":{\"first_sample\":%lld,\"delivered\":%lld,\"media_frames\":%lld,\"silence_frames\":%lld,\"dropped_frames\":%lld,"
          "\"range_trimmed\":%lld,\"gaps\":%lld,\"overlaps\":%lld,\"nonintegral\":%lld,\"max_gap_frames\":%lld,\"media_calls\":%lld,"
          "\"reads\":%lld,\"max_held_frames\":%u,\"max_media_request\":%u,\"eos\":%d,\"status\":%d,\"buffers_live\":%lld,"
          "\"buffers_released\":%lld}",
       (long long)s->first_sample, (long long)s->delivered, (long long)s->media_frames, (long long)s->silence_frames,
       (long long)s->dropped_frames, (long long)s->range_trimmed, (long long)s->gaps, (long long)s->overlaps, (long long)s->nonintegral,
       (long long)s->max_gap_frames, (long long)s->media_calls, (long long)s->reads, s->max_held_frames, s->max_media_request, s->eos,
       s->status, (long long)s->buffers_live, (long long)s->buffers_released);
    jf(b, ",\"engine_reads\":{\"reads\":%lld,\"frames\":%lld,\"max_got\":%lld,\"last_rc\":%d}", (long long)j->tp.reads,
       (long long)j->tp.frames, (long long)j->tp.max_got, j->tp.last_rc);
    if (o->ramp16) jf(b, ",\"ramp16\":{\"mismatches\":%lld,\"first_mismatch\":%lld,\"silence\":%lld}", (long long)j->tp.ramp_bad,
                      (long long)j->tp.ramp_first_bad, (long long)j->tp.ramp_silence);
    if (j->compare_wav) jf(b, ",\"compare\":{\"opened\":%d,\"ref_frames\":%lld,\"ref_used\":%lld,\"mismatches\":%lld,\"first_mismatch\":%lld,"
                              "\"nonzero_outside\":%lld}", j->tp.cmp_on, (long long)j->tp.cmp.frames, (long long)j->tp.cmp.pos,
                           (long long)j->tp.cmp_bad, (long long)j->tp.cmp_first_bad, (long long)j->tp.cmp_nonzero_outside);
    JL(b, ",\"result\":");
    jraw(b, j->result);
    JL(b, "}");
}

static void job_setup(job *j, const opts *o, hostc *c, const char *file, const char *cmp, const bbf_media_v1 *media,
                      bbf_module_inst *mi, int transcribe) {
    memset(j, 0, sizeof *j);
    j->o = o; j->c = c; j->file = file; j->compare_wav = cmp; j->media = media; j->minst = mi; j->transcribe = transcribe;
    j->cancel_after_frames = -1;
}
static int job_submit(job *j, const char *title) {
    bbf_error e;
    memset(&e, 0, sizeof e);
    /* the job is owned by bb.media: the host keeps the module (and its generation-scoped tables) loaded while it runs,
     * and bbf_host_unload cancels it (account 1). The reader binding uses the host job's own cancel flag. */
    j->hj = bbf_host_submit(j->c->h, MOD_MEDIA, title, job_fn, j, &e);
    if (!j->hj) return e.code ? e.code : BBF_E_STATE;
    return BBF_OK;
}

/* ------------------------------------------------------------------ pcm / transcribe */
static int do_run(const opts *o, jb *b, int transcribe) {
    hostc c;
    char err[1024] = "";
    int rc, cyc;
    pmem m0, m1;
    double t0 = bbf_now();
    mem_now(&m0);
    JL(b, ",\"before_load\":");
    {
        char p[1100];
        jf(b, "{\"avutil_mapped\":%d,\"media_mapped\":%d}", mapped_path("avutil-60.dll", p, sizeof p), mapped_path("bb_media.dll", p, sizeof p));
    }
    rc = host_open(&c, o->root, o->pins, err, sizeof err);
    jf(b, ",\"rc_host_open\":%d,\"ms_host_open\":%.3f", rc, (bbf_now() - t0) * 1000.0);
    if (rc != BBF_OK) { JL(b, ",\"err\":"); jstr(b, err); host_close(&c); return 0; }
    JL(b, ",\"cycles\":[");
    for (cyc = 0; cyc < o->cycles; cyc++) {
        bbf_module_inst *mi = NULL, *ai = NULL;
        const bbf_media_v1 *media;
        const bbf_asr_v1 *asr = NULL;
        bbf_error e;
        job ja, jb2;
        int have_b = 0, cancelled_all = 0, unloaded_mid = -1000, jw, mw, dep;
        double tl = bbf_now(), ts;
        pmem mc0, mc1;
        mem_now(&mc0);
        memset(&e, 0, sizeof e);
        media = (const bbf_media_v1 *)bbf_host_require(c.h, BBF_CAP_MEDIA_V1, &mi, &e);
        jf(b, "%s{\"cycle\":%d,\"rc_require_media\":\"%s\",\"ms_require_media\":%.3f,\"require_err\":", cyc ? "," : "", cyc,
           media ? "BBF_OK" : bbf_status_name(e.code), (bbf_now() - tl) * 1000.0);
        jstr(b, e.message);
        JL(b, ",\"media\":");
        mod_info_json(b, &c, MOD_MEDIA);
        JL(b, ",\"mapping_loaded\":");
        mapping_json(b, &c);
        if (!media) { JL(b, "}"); break; }
        jf(b, ",\"media_table\":{\"size\":%u,\"minor1\":%d}", media->size,
           media->size >= (uint32_t)BBF_MEDIA_V1_1_SIZE && media->cancel != NULL);
        if (transcribe) {
            memset(&e, 0, sizeof e);
            tl = bbf_now();
            asr = (const bbf_asr_v1 *)bbf_host_require(c.h, BBF_CAP_ASR_V1, &ai, &e);
            jf(b, ",\"rc_require_asr\":\"%s\",\"ms_require_asr\":%.3f,\"require_asr_err\":", asr ? "BBF_OK" : bbf_status_name(e.code),
               (bbf_now() - tl) * 1000.0);
            jstr(b, e.message);
            JL(b, ",\"asr\":");
            mod_info_json(b, &c, MOD_ASR);
            if (!asr) { JL(b, "}"); break; }
        }
        g_real_media = media;
        if (o->fail_after_calls >= 0) {
            g_fault_media = *media;
            g_fault_media.read_audio = fault_read_audio;
            g_fault_after = o->fail_after_calls;
            g_fault_calls = 0;
        }
        job_setup(&ja, o, &c, o->file, o->compare_wav, o->fail_after_calls >= 0 ? &g_fault_media : media, mi, transcribe);
        ja.asr = asr;
        ja.cancel_after_frames = o->cancel_after_frames;
        if (o->file_b) {
            job_setup(&jb2, o, &c, o->file_b, o->compare_wav_b, media, mi, transcribe);
            jb2.asr = asr;
            have_b = 1;
        }
        /* submit; the reader binding is initialised with the host job's flag before the job can run (worker waits on
         * `started` only for timing) */
        {
            int s1, s2 = BBF_OK;
            ja.hj = NULL;
            s1 = job_submit(&ja, "transcribe A");
            if (s1 == BBF_OK) {
                ja.flag = bbf_job_cancel_flag(ja.hj);
                bb_mt_reader_init(&ja.rd, c.h, media, mi, ja.hj, ja.flag);
                ja.go = 1;
            }
            if (have_b && (s2 = job_submit(&jb2, "transcribe B")) == BBF_OK) {
                jb2.flag = bbf_job_cancel_flag(jb2.hj);
                bb_mt_reader_init(&jb2.rd, c.h, media, mi, jb2.hj, jb2.flag);
                jb2.go = 1;
            }
            jf(b, ",\"rc_submit\":[%d,%d]", s1, s2);
            if (s1 != BBF_OK) { JL(b, "}"); break; }
        }
        ts = bbf_now();
        while (!((ja.done || bbf_job_done(ja.hj)) && (!have_b || jb2.done || bbf_job_done(jb2.hj)))) {
            double el = (bbf_now() - ts) * 1000.0;
            if (o->reader_cancel_ms >= 0 && !ja.rd.cancel_requested && el >= (double)o->reader_cancel_ms) bb_mt_reader_cancel(&ja.rd);
            if (o->flag_cancel_ms >= 0 && ja.flag && !*ja.flag && el >= (double)o->flag_cancel_ms) { ja.rd.t_cancel = bbf_now(); ja.rd.cancel_requested = 1; *ja.flag = 1; }
            if (o->reader_cancel_frames >= 0 && !ja.rd.cancel_requested && ja.frames_now >= o->reader_cancel_frames) bb_mt_reader_cancel(&ja.rd);
            if (o->flag_cancel_frames >= 0 && ja.flag && !*ja.flag && ja.frames_now >= o->flag_cancel_frames) { ja.rd.t_cancel = bbf_now(); ja.rd.cancel_requested = 1; *ja.flag = 1; }
            if (o->media_cancel_after_frames >= 0 && !cancelled_all && ja.frames_now >= o->media_cancel_after_frames &&
                (!have_b || jb2.frames_now > 0)) {   /* both readers are decoding */
                /* process-wide stop (shutdown path only): cancels every reader of the process */
                memset(&e, 0, sizeof e);
                bbf_host_unload(c.h, MOD_MEDIA, 0, &e);   /* timeout 0: requests cancel + cancel_all, never blocks; stays loaded */
                cancelled_all = 1;
            }
            if (unloaded_mid == -1000 && ((o->unload_after_ms >= 0 && el >= (double)o->unload_after_ms) ||
                                          (o->unload_after_frames >= 0 && ja.frames_now >= o->unload_after_frames))) {
                memset(&e, 0, sizeof e);
                unloaded_mid = bbf_host_unload(c.h, MOD_MEDIA, 10000, &e);   /* cancels the module's jobs, drains, unmaps */
            }
            bbf_sleep_ms(1);
        }
        bbf_job_wait(ja.hj, 60000);
        if (have_b) bbf_job_wait(jb2.hj, 60000);
        jf(b, ",\"media_cancel_all_called\":%d,\"rc_unload_during_job\":%d", cancelled_all, unloaded_mid);
        report_job(b, "job", &ja, o);
        if (have_b) report_job(b, "job_b", &jb2, o);
        if (ja.result) bbf_free(ja.result);
        if (have_b && jb2.result) bbf_free(jb2.result);
        bb_mt_reader_free(&ja.rd);
        if (have_b) bb_mt_reader_free(&jb2.rd);
        if (ja.hj) bbf_job_release(ja.hj);
        if (have_b && jb2.hj) bbf_job_release(jb2.hj);
        mem_now(&mc1);
        {   /* lifecycle: accounts drain, unload through the host state machine, module unmapped, runtime process-pinned */
            double tw = bbf_now();
            jw = mw = dep = -1;
            while (bbf_host_is_loaded(c.h, MOD_MEDIA) && (bbf_now() - tw) < 5.0) {
                bbf_host_unload_check(c.h, MOD_MEDIA, &jw, &mw, &dep);
                if (!jw && !mw) break;
                bbf_sleep_ms(2);
            }
            jf(b, ",\"unload_check\":{\"jobs_active\":%d,\"module_work\":%d,\"dependents\":%d}", jw, mw, dep);
        }
        if (transcribe && bbf_host_is_loaded(c.h, MOD_ASR)) {
            /* the resident model's package lease (instance-owned, account 3) is held while ASR is loaded and released
             * by destroy() at unload */
            int lb = o->model ? bbf_pkg_lease_count(c.pm, o->model) : -1, ur;
            double tw = bbf_now();
            int aj = -1, aw = -1, ad = -1;
            while ((bbf_now() - tw) < 10.0) {
                bbf_host_unload_check(c.h, MOD_ASR, &aj, &aw, &ad);
                if (!aj && !aw) break;
                bbf_sleep_ms(5);
            }
            memset(&e, 0, sizeof e);
            ur = bbf_host_unload_if_idle(c.h, MOD_ASR, &e);
            bbf_host_refresh(c.h);
            jf(b, ",\"asr_unload_check\":{\"jobs_active\":%d,\"module_work\":%d},\"rc_unload_asr\":\"%s\",\"model_leases_loaded\":%d,"
                  "\"model_leases_after_unload\":%d,\"asr_after_unload\":", aj, aw, bbf_status_name(ur), lb,
               o->model ? bbf_pkg_lease_count(c.pm, o->model) : -1);
            mod_info_json(b, &c, MOD_ASR);
            {
                char mp[1100];
                jf(b, ",\"asr_module_mapped\":%d", mapped_path("bb_asr.dll", mp, sizeof mp));
            }
        }
        memset(&e, 0, sizeof e);
        if (bbf_host_is_loaded(c.h, MOD_MEDIA)) jf(b, ",\"rc_unload_media\":\"%s\"", bbf_status_name(bbf_host_unload_if_idle(c.h, MOD_MEDIA, &e)));
        else JL(b, ",\"rc_unload_media\":\"already_unloaded\"");
        JL(b, ",\"unload_err\":");
        jstr(b, e.message);
        bbf_host_refresh(c.h);
        JL(b, ",\"media_after_unload\":");
        mod_info_json(b, &c, MOD_MEDIA);
        JL(b, ",\"mapping_after_unload\":");
        mapping_json(b, &c);
        JL(b, ",");
        mem_json(b, "mem_cycle_start", &mc0);
        JL(b, ",");
        mem_json(b, "mem_after_jobs", &mc1);
        JL(b, "}");
    }
    JL(b, "]");
    {
        char *diag = bbf_host_diag_json(c.h);
        JL(b, ",\"host_diag\":");
        jraw(b, diag);
        bbf_free(diag);
    }
    host_close(&c);
    {
        char p[1100];
        jf(b, ",\"after_host_free\":{\"avutil_mapped\":%d,\"media_mapped\":%d}", mapped_path("avutil-60.dll", p, sizeof p),
           mapped_path("bb_media.dll", p, sizeof p));
    }
    mem_now(&m1);
    JL(b, ",");
    mem_json(b, "mem_start", &m0);
    JL(b, ",");
    mem_json(b, "mem_end", &m1);
    return 0;
}

/* ------------------------------------------------------------------ asr@1 alone through the host (no Media) */
typedef struct wsrc { wavr w; bbf_pcm_source_v1 src; } wsrc;
static int wsrc_read(void *ctx, float *dst, uint32_t mx, uint32_t *got) {
    wsrc *x = (wsrc *)ctx;
    *got = wav_read(&x->w, dst, mx);
    return BBF_OK;
}
typedef struct acall { hostc *c; const opts *o; int list, rc; char *result; char err[480]; double ms; } acall;
static void acall_run(void *arg) {
    acall *a = (acall *)arg;
    bbf_engine_call call;
    bbf_error e;
    char req[4096];
    wsrc ws;
    double t0 = bbf_now();
    BBF_STRUCT_INIT_HEADER(call, bbf_engine_call, 1);
    call.cap_id = BBF_CAP_ASR_V1;
    memset(&e, 0, sizeof e);
    memset(&ws, 0, sizeof ws);
    if (a->list) {
        snprintf(req, sizeof req, "{\"schema\":\"blueberry.engine_request.v1\",\"request_id\":\"" UUID_R "\",\"capability\":\"asr@1\","
                 "\"operation\":\"list_models\",\"input\":{\"schema\":\"blueberry.asr_list_models_request.v1\",\"language\":null},"
                 "\"deadline_ms\":null}");
    } else {
        if (!a->o->file || wav_open(&ws.w, a->o->file) != 0) { a->rc = -1001; snprintf(a->err, sizeof a->err, "reference WAV unreadable"); return; }
        ws.src.abi = BBF_INTEROP_ABI;
        ws.src.size = (uint32_t)sizeof ws.src;
        ws.src.total_frames = ws.w.frames;
        ws.src.start_us = a->o->start_us;
        ws.src.read = wsrc_read;
        ws.src.ctx = &ws;
        build_request(req, sizeof req, a->o, ws.w.frames, a->o->start_us);
        call.pcm = &ws.src;
    }
    call.request_json = req;
    a->rc = bbf_host_engine_call(a->c->h, &call, &a->result, &e);
    snprintf(a->err, sizeof a->err, "%s", e.message);
    wav_close(&ws.w);
    a->ms = (bbf_now() - t0) * 1000.0;
}
static int do_asr_alone(const opts *o, jb *b, int list) {
    hostc c;
    char err[1024] = "";
    bbf_error e;
    bbf_module_inst *ai = NULL;
    const void *t;
    acall a;
    bbf_thread *th;
    int rc = host_open(&c, o->root, o->pins, err, sizeof err);
    jf(b, ",\"rc_host_open\":%d", rc);
    if (rc != BBF_OK) { JL(b, ",\"err\":"); jstr(b, err); host_close(&c); return 0; }
    memset(&e, 0, sizeof e);
    t = bbf_host_require(c.h, BBF_CAP_ASR_V1, &ai, &e);
    jf(b, ",\"rc_require_asr\":\"%s\",\"require_err\":", t ? "BBF_OK" : bbf_status_name(e.code));
    jstr(b, e.message);
    JL(b, ",\"asr\":");
    mod_info_json(b, &c, MOD_ASR);
    if (t) {
        memset(&a, 0, sizeof a);
        a.c = &c; a.o = o; a.list = list;
        th = bbf_thread_start(acall_run, &a);   /* engine calls are long calls: never on the main thread */
        bbf_thread_join(th);
        jf(b, ",\"rc\":%d,\"rc_transcribe\":%d,\"ms\":%.3f,\"err\":", a.rc, list ? -1000 : a.rc, a.ms);
        jstr(b, a.err);
        JL(b, ",\"result\":");
        jraw(b, a.result);
        if (a.result) bbf_free(a.result);
        jf(b, ",\"model_leases_loaded\":%d", o->model ? bbf_pkg_lease_count(c.pm, o->model) : -1);
        memset(&e, 0, sizeof e);
        jf(b, ",\"rc_unload_asr\":\"%s\"", bbf_status_name(bbf_host_unload(c.h, MOD_ASR, 10000, &e)));
        jf(b, ",\"model_leases_after_unload\":%d", o->model ? bbf_pkg_lease_count(c.pm, o->model) : -1);
    }
    host_close(&c);
    return 0;
}

/* ------------------------------------------------------------------ negative controls on the installed store */
static int do_negative(const opts *o, jb *b) {
    hostc c;
    char err[1024] = "", rdir[1024] = "", ver[64] = "";
    bbf_error e;
    bbf_module_inst *mi = NULL;
    const void *t;
    int rc;
    /* N1: removal of the runtime while the loaded module holds its load-time lease -> refused */
    rc = host_open(&c, o->root, o->pins, err, sizeof err);
    jf(b, ",\"rc_host_open\":%d", rc);
    if (rc != BBF_OK) { JL(b, ",\"err\":"); jstr(b, err); host_close(&c); return 0; }
    memset(&e, 0, sizeof e);
    t = bbf_host_require(c.h, BBF_CAP_MEDIA_V1, &mi, &e);
    jf(b, ",\"n0_require\":\"%s\"", t ? "BBF_OK" : bbf_status_name(e.code));
    {
        char impact[512] = "";
        memset(&e, 0, sizeof e);
        rc = bbf_pkg_remove(c.pm, RT_ID, NULL, 0, impact, sizeof impact, &e);
        jf(b, ",\"n1_remove_runtime_in_use\":{\"rc\":\"%s\",\"message\":", bbf_status_name(rc));
        jstr(b, e.message);
        JL(b, "}");
    }
    memset(&e, 0, sizeof e);
    bbf_host_unload(c.h, MOD_MEDIA, 5000, &e);
    JL(b, ",\"n1_mapping_after_unload\":");
    mapping_json(b, &c);
    bbf_pkg_active(c.pm, RT_ID, ver, sizeof ver, rdir, sizeof rdir);
    JL(b, ",\"runtime_dir\":");
    jstr(b, rdir);
    host_close(&c);
    return 0;
}
/* N2 (after the driver tampered a runtime library in the verified store): the load-time lease must refuse it
 * (BBF_E_VERIFY) and nothing of the module may be mapped */
static int do_tampered(const opts *o, jb *b) {
    hostc c;
    char err[1024] = "";
    bbf_error e;
    bbf_module_inst *mi = NULL;
    const void *t;
    int rc;
    JL(b, ",\"n2_tamper\":{\"flip\":0");
    rc = host_open(&c, o->root, o->pins, err, sizeof err);
    if (rc == BBF_OK) {   /* the explicit load reports the lease verdict itself */
        int lr;
        memset(&e, 0, sizeof e);
        lr = bbf_host_load(c.h, MOD_MEDIA, &e);
        jf(b, ",\"load\":\"%s\",\"load_message\":", bbf_status_name(lr));
        jstr(b, e.message);
    }
    memset(&e, 0, sizeof e);
    t = rc == BBF_OK ? bbf_host_require(c.h, BBF_CAP_MEDIA_V1, &mi, &e) : NULL;
    jf(b, ",\"require\":\"%s\",\"message\":", t ? "BBF_OK" : bbf_status_name(e.code));
    jstr(b, e.message);
    JL(b, ",\"media\":");
    if (rc == BBF_OK) mod_info_json(b, &c, MOD_MEDIA); else JL(b, "null");
    {
        char mp[1100];
        jf(b, ",\"media_module_mapped\":%d", mapped_path("bb_media.dll", mp, sizeof mp));
    }
    JL(b, "}");
    host_close(&c);
    return 0;
}

/* ------------------------------------------------------------------ PH06-GH-R03 N-1: cancel during media@1.open() */
typedef struct ocjob { hostc *c; bb_mt_reader rd; const char *file; volatile int go, done; int rc; char err[512]; double ms; } ocjob;
static int oc_fn(bbf_job *hj, void *arg) {
    ocjob *j = (ocjob *)arg;
    double t0;
    (void)hj;
    while (!j->go) bbf_sleep_ms(1);
    t0 = bbf_now();
    j->rc = bb_mt_reader_open(&j->rd, j->file, j->err, sizeof j->err);
    j->ms = (bbf_now() - t0) * 1000.0;
    bb_mt_reader_close(&j->rd);
    j->done = 1;
    return j->rc;
}
static int do_opencancel(const opts *o, jb *b) {
#ifdef _WIN32
    hostc c;
    char err[1024] = "";
    bbf_error e;
    bbf_module_inst *mi = NULL;
    const bbf_media_v1 *media;
    ocjob j;
    bbf_job *hj;
    wchar_t w[2048];
    HANDLE fh;
    OVERLAPPED ov;
    int granted = 0, broke = 0, done_at_release = -1, unload_rc = -1000, rc;
    double t_break = 0, t_cancel = 0, t_release = 0;
    memset(&j, 0, sizeof j);
    rc = host_open(&c, o->root, o->pins, err, sizeof err);
    jf(b, ",\"rc_host_open\":%d,\"oc_cancel\":%d", rc, o->oc_cancel);
    if (rc != BBF_OK) { JL(b, ",\"err\":"); jstr(b, err); host_close(&c); return 0; }
    memset(&e, 0, sizeof e);
    media = (const bbf_media_v1 *)bbf_host_require(c.h, BBF_CAP_MEDIA_V1, &mi, &e);
    jf(b, ",\"rc_require_media\":\"%s\"", media ? "BBF_OK" : bbf_status_name(e.code));
    if (!media) { host_close(&c); return 0; }
    /* exclusive (level 1) oplock on the source: the engine's own open of the file (FFmpeg file protocol, inside
     * avformat_open_input) breaks it and is held by the OS until this handle is closed */
    MultiByteToWideChar(CP_UTF8, 0, o->file, -1, w, 2048);
    fh = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    memset(&ov, 0, sizeof ov);
    ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (fh != INVALID_HANDLE_VALUE && !DeviceIoControl(fh, FSCTL_REQUEST_OPLOCK_LEVEL_1, NULL, 0, NULL, 0, NULL, &ov) &&
        GetLastError() == ERROR_IO_PENDING)
        granted = 1;
    jf(b, ",\"oplock_granted\":%d", granted);
    j.c = &c;
    j.file = o->file;
    memset(&e, 0, sizeof e);
    hj = bbf_host_submit(c.h, MOD_MEDIA, "open under oplock", oc_fn, &j, &e);
    if (!hj) { jf(b, ",\"rc_submit\":%d}", e.code); if (fh != INVALID_HANDLE_VALUE) CloseHandle(fh); host_close(&c); return 0; }
    bb_mt_reader_init(&j.rd, c.h, media, mi, hj, bbf_job_cancel_flag(hj));
    j.go = 1;
    if (granted && WaitForSingleObject(ov.hEvent, 15000) == WAIT_OBJECT_0) { broke = 1; t_break = bbf_now(); }
    if (broke) {
        bbf_sleep_ms(50);   /* the opener now waits inside the engine's open() for the oplock acknowledgement */
        if (o->oc_cancel == 1) {
            memset(&e, 0, sizeof e);
            unload_rc = bbf_host_unload(c.h, MOD_MEDIA, 0, &e);   /* process-wide stop: job cancel + cancel_all, never blocks */
            t_cancel = bbf_now();
            bbf_sleep_ms(50);
        }
    }
    done_at_release = j.done;
    t_release = bbf_now();
    if (fh != INVALID_HANDLE_VALUE) CloseHandle(fh);   /* acknowledges the break: the engine's open continues */
    bbf_job_wait(hj, 60000);
    jf(b, ",\"oplock_break_seen\":%d,\"open_done_before_release\":%d,\"cancel_all_requested\":%d,\"rc_unload_request\":%d",
       broke, done_at_release, t_cancel > 0, unload_rc);
    jf(b, ",\"ms_break_to_cancel\":%.3f,\"ms_cancel_to_release\":%.3f,\"rc_open\":%d,\"rc_open_name\":\"%s\",\"ms_open\":%.3f,\"err\":",
       t_cancel > 0 ? (t_cancel - t_break) * 1000.0 : -1.0, t_cancel > 0 ? (t_release - t_cancel) * 1000.0 : -1.0, j.rc,
       bbf_status_name(j.rc), j.ms);
    jstr(b, j.err);
    jf(b, ",\"job_result\":%d", bbf_job_result(hj));
    bb_mt_reader_free(&j.rd);
    bbf_job_release(hj);
    {
        int jw = -1, mw = -1, dep = -1;
        double tw = bbf_now();
        while (bbf_host_is_loaded(c.h, MOD_MEDIA) && (bbf_now() - tw) < 5.0) {
            bbf_host_unload_check(c.h, MOD_MEDIA, &jw, &mw, &dep);
            if (!jw && !mw) break;
            bbf_sleep_ms(2);
        }
        jf(b, ",\"unload_check\":{\"jobs_active\":%d,\"module_work\":%d}", jw, mw);
    }
    memset(&e, 0, sizeof e);
    jf(b, ",\"rc_unload\":\"%s\"", bbf_host_is_loaded(c.h, MOD_MEDIA) ? bbf_status_name(bbf_host_unload(c.h, MOD_MEDIA, 10000, &e)) : "already_unloaded");
    CloseHandle(ov.hEvent);
    host_close(&c);
    return 0;
#else
    (void)o;
    JL(b, ",\"unsupported\":\"opencancel uses a Windows oplock\"");
    (void)oc_fn;
    return 0;
#endif
}

/* ------------------------------------------------------------------ PH06-GH-R03 N-2: model removal while leased */
static int do_lease_remove(const opts *o, jb *b) {
    hostc c;
    char err[1024] = "", impact[512] = "", ver[64] = "";
    bbf_error e;
    bbf_module_inst *ai = NULL;
    acall a;
    bbf_thread *th;
    int rc, rm1, rm2, act;
    rc = host_open(&c, o->root, o->pins, err, sizeof err);
    jf(b, ",\"rc_host_open\":%d", rc);
    if (rc != BBF_OK || !o->model || !o->model_version) { JL(b, ",\"err\":"); jstr(b, err); host_close(&c); return 0; }
    memset(&e, 0, sizeof e);
    if (!bbf_host_require(c.h, BBF_CAP_ASR_V1, &ai, &e)) { jf(b, ",\"rc_require_asr\":\"%s\"}", bbf_status_name(e.code)); host_close(&c); return 0; }
    memset(&a, 0, sizeof a);
    a.c = &c; a.o = o;
    th = bbf_thread_start(acall_run, &a);
    bbf_thread_join(th);
    jf(b, ",\"rc_transcribe\":%d,\"model_leases_loaded\":%d", a.rc, bbf_pkg_lease_count(c.pm, o->model));
    if (a.result) bbf_free(a.result);
    memset(&e, 0, sizeof e);
    rm1 = bbf_pkg_remove(c.pm, o->model, o->model_version, 0, impact, sizeof impact, &e);
    act = bbf_pkg_active(c.pm, o->model, ver, sizeof ver, NULL, 0);
    jf(b, ",\"remove_while_leased\":{\"rc\":\"%s\",\"message\":", bbf_status_name(rm1));
    jstr(b, e.message);
    jf(b, ",\"active_after\":\"%s\",\"leases\":%d}", act == 1 ? ver : "", bbf_pkg_lease_count(c.pm, o->model));
    memset(&e, 0, sizeof e);
    {   /* sequenced: the lease count must be read AFTER the unload returned (argument evaluation order is unspecified) */
        int ur = bbf_host_unload(c.h, MOD_ASR, 10000, &e);
        int lc = bbf_pkg_lease_count(c.pm, o->model);
        jf(b, ",\"rc_unload_asr\":\"%s\",\"model_leases_after_unload\":%d", bbf_status_name(ur), lc);
    }
    memset(&e, 0, sizeof e);
    impact[0] = 0;
    rm2 = bbf_pkg_remove(c.pm, o->model, o->model_version, 0, impact, sizeof impact, &e);
    jf(b, ",\"remove_after_unload\":{\"rc\":\"%s\",\"message\":", bbf_status_name(rm2));
    jstr(b, e.message);
    JL(b, "}");
    host_close(&c);
    /* a fresh host: the same exact pin is now refused, never substituted by another installed pack */
    rc = host_open(&c, o->root, o->pins, err, sizeof err);
    if (rc == BBF_OK) {
        memset(&e, 0, sizeof e);
        if (bbf_host_require(c.h, BBF_CAP_ASR_V1, &ai, &e)) {
            memset(&a, 0, sizeof a);
            a.c = &c; a.o = o;
            th = bbf_thread_start(acall_run, &a);
            bbf_thread_join(th);
            jf(b, ",\"pinned_after_removal\":{\"rc\":%d,\"has_output\":%d,\"err\":", a.rc,
               a.result && strstr(a.result, "\"words\"") != NULL);
            jstr(b, a.err);
            JL(b, "}");
            if (a.result) bbf_free(a.result);
            memset(&e, 0, sizeof e);
            bbf_host_unload(c.h, MOD_ASR, 10000, &e);
        }
    }
    host_close(&c);
    return 0;
}

/* ------------------------------------------------------------------ PH06-GH-R03: same-version conflicting bytes */
static int do_conflict(const opts *o, jb *b) {
    bbf_error e;
    bbf_pkgmgr *pm;
    char err[512] = "", dir[1200], ver[64] = "";
    int rc;
    memset(&e, 0, sizeof e);
    if (!o->pkg || !o->pkg_version || o->ndist < 1 || !(pm = fx_open(o->root, &e))) { JL(b, ",\"err\":\"args/pm\""); return 0; }
    add_keys(pm, o->pins, err, sizeof err);
    snprintf(dir, sizeof dir, "%s/packages/%s", o->dist[0], o->pkg);
    rc = bbf_pkg_import(pm, dir, o->pkg, o->pkg_version, NULL, &e);
    jf(b, ",\"import\":{\"id\":\"%s\",\"version\":\"%s\",\"rc\":\"%s\",\"message\":", o->pkg, o->pkg_version, bbf_status_name(rc));
    jstr(b, e.message);
    jf(b, "},\"active_after\":\"%s\"", bbf_pkg_active(pm, o->pkg, ver, sizeof ver, NULL, 0) == 1 ? ver : "");
    bbf_pkg_close(pm);
    return 0;
}

static int64_t argi(const char *s) { return strtoll(s, NULL, 10); }

int main(int argc, char **argv) {
    opts o;
    jb b = { 0 };
    int i;
    bbf_error e;
    memset(&o, 0, sizeof o);
    o.range_start = o.range_end = o.duration_us = -1;
    o.max_gap_us = -2;
    o.cancel_after_frames = o.reader_cancel_ms = o.flag_cancel_ms = o.media_cancel_after_frames = o.unload_after_ms = -1;
    o.reader_cancel_frames = o.flag_cancel_frames = o.unload_after_frames = -1;
    o.fail_after_calls = -1;
    o.oc_cancel = -1;
    o.cycles = 1;
    o.engine_pull = 16000;
    if (argc < 2) { fprintf(stderr, "usage: see source header\n"); return 2; }
    o.mode = argv[1];
    for (i = 2; i + 1 < argc; i += 2) {
        const char *k = argv[i], *v = argv[i + 1];
        if (!strcmp(k, "--root")) o.root = v;
        else if (!strcmp(k, "--pins")) o.pins = v;
        else if (!strcmp(k, "--dist") && o.ndist < 8) o.dist[o.ndist++] = v;
        else if (!strcmp(k, "--accepted")) o.accepted = v;
        else if (!strcmp(k, "--file")) o.file = v;
        else if (!strcmp(k, "--file-b")) o.file_b = v;
        else if (!strcmp(k, "--out")) o.out = v;
        else if (!strcmp(k, "--model")) o.model = v;
        else if (!strcmp(k, "--model-version")) o.model_version = v;
        else if (!strcmp(k, "--model-sha")) o.model_sha = v;
        else if (!strcmp(k, "--language")) o.language = v;
        else if (!strcmp(k, "--start-us")) o.start_us = argi(v);
        else if (!strcmp(k, "--accepted-asr")) o.accepted_asr = v;
        else if (!strcmp(k, "--asset-sha")) o.asset_sha = v;
        else if (!strcmp(k, "--timing")) o.timing = v;
        else if (!strcmp(k, "--range")) { o.range_start = argi(v); o.range_end = argi(strchr(v, ':') ? strchr(v, ':') + 1 : "-1"); }
        else if (!strcmp(k, "--duration-us")) o.duration_us = argi(v);
        else if (!strcmp(k, "--pull")) o.pull = (uint32_t)argi(v);
        else if (!strcmp(k, "--engine-pull")) o.engine_pull = (uint32_t)argi(v);
        else if (!strcmp(k, "--max-gap-us")) o.max_gap_us = argi(v);
        else if (!strcmp(k, "--ramp16")) o.ramp16 = (int)argi(v);
        else if (!strcmp(k, "--ramp-offset")) o.ramp_offset = argi(v);
        else if (!strcmp(k, "--compare-wav")) o.compare_wav = v;
        else if (!strcmp(k, "--compare-wav-b")) o.compare_wav_b = v;
        else if (!strcmp(k, "--compare-at")) o.compare_at = argi(v);
        else if (!strcmp(k, "--dump-pcm")) o.dump_pcm = v;
        else if (!strcmp(k, "--cancel-after-frames")) o.cancel_after_frames = argi(v);
        else if (!strcmp(k, "--reader-cancel-after-ms")) o.reader_cancel_ms = argi(v);
        else if (!strcmp(k, "--flag-cancel-after-ms")) o.flag_cancel_ms = argi(v);
        else if (!strcmp(k, "--reader-cancel-after-frames")) o.reader_cancel_frames = argi(v);
        else if (!strcmp(k, "--flag-cancel-after-frames")) o.flag_cancel_frames = argi(v);
        else if (!strcmp(k, "--media-cancel-all-after-frames")) o.media_cancel_after_frames = argi(v);
        else if (!strcmp(k, "--fail-after-calls")) o.fail_after_calls = (int)argi(v);
        else if (!strcmp(k, "--cycles")) o.cycles = (int)argi(v);
        else if (!strcmp(k, "--unload-after-ms")) o.unload_after_ms = argi(v);
        else if (!strcmp(k, "--unload-after-frames")) o.unload_after_frames = argi(v);
        else if (!strcmp(k, "--oc-cancel")) o.oc_cancel = (int)argi(v);
        else if (!strcmp(k, "--pkg")) o.pkg = v;
        else if (!strcmp(k, "--pkg-version")) o.pkg_version = v;
        else { fprintf(stderr, "unknown option %s\n", k); return 2; }
    }
    if (!o.out || !o.root || !o.pins) { fprintf(stderr, "missing --out/--root/--pins\n"); return 2; }
    memset(&e, 0, sizeof e);
    bbf_platform_init(&e);
    jf(&b, "{\"schema\":\"ph06.gh02.product_host.v1\",\"mode\":");
    jstr(&b, o.mode);
    jf(&b, ",\"contract\":\"%s\"", BBF_CONTRACT_VERSION);
    if (!strcmp(o.mode, "install")) do_install(&o, &b);
    else if (!strcmp(o.mode, "negative")) do_negative(&o, &b);
    else if (!strcmp(o.mode, "tampered")) do_tampered(&o, &b);
    else if (!strcmp(o.mode, "reference")) do_asr_alone(&o, &b, 0);
    else if (!strcmp(o.mode, "list")) do_asr_alone(&o, &b, 1);
    else if (!strcmp(o.mode, "opencancel")) { if (!o.file) { fprintf(stderr, "missing --file\n"); return 2; } do_opencancel(&o, &b); }
    else if (!strcmp(o.mode, "leaseremove")) { if (!o.file) { fprintf(stderr, "missing --file\n"); return 2; } do_lease_remove(&o, &b); }
    else if (!strcmp(o.mode, "conflict")) do_conflict(&o, &b);
    else if (!strcmp(o.mode, "pcm") || !strcmp(o.mode, "transcribe")) {
        if (!o.file) { fprintf(stderr, "missing --file\n"); return 2; }
        do_run(&o, &b, !strcmp(o.mode, "transcribe"));
    } else { fprintf(stderr, "unknown mode\n"); return 2; }
    JL(&b, "}");
    {
        FILE *f = fopen(o.out, "wb");
        if (!f) { fprintf(stderr, "cannot write %s\n", o.out); return 3; }
        fwrite(b.p, 1, b.n, f);
        fclose(f);
    }
    free(b.p);
    return 0;
}
