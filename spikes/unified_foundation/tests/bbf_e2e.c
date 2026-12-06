/* Real-engine integration suite (Windows CI): installs the real module packages from the controlled HTTP source and
 * drives the actual minimal-FFmpeg media engine (PR #4), tinyasr + Shenava Rizeh v1.5 (PR #7) and the Director 3D
 * engine (PR #6) through the unified host, with resource measurements around every load/use/unload.
 * phase 1: clean start, install, use, switch, persist.   phase 2 (new process): reopen and verify persisted state. */
#include "bbf_test.h"
#include "bbf/bbf_caps.h"
#include "cJSON.h"
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#ifndef _WIN32
extern int setenv(const char *, const char *, int);   /* POSIX; the build is strict C99 */
#endif

typedef struct snap { double ws, pv; int handles, threads, dlls; } snap;
static snap take(void) { bbf_proc_stats s; snap r; bbf_proc_stats_get(&s); r.ws = s.working_set / 1048576.0; r.pv = s.private_bytes / 1048576.0; r.handles = s.handles; r.threads = s.threads; r.dlls = s.loaded_modules; return r; }
static void metric(bbf_tctx *t, const char *name, const char *fmt, ...) {
    /* sized to the value: the diagnostics JSON exceeded the old fixed 1600-byte buffer and was truncated into invalid JSONL */
    va_list ap; int n; char *b;
    va_start(ap, fmt); n = vsnprintf(NULL, 0, fmt, ap); va_end(ap);
    if (n < 0) return;
    b = (char *)malloc((size_t)n + 1); if (!b) return;
    va_start(ap, fmt); vsnprintf(b, (size_t)n + 1, fmt, ap); va_end(ap);
    printf("METRIC %s %s\n", name, b);
    if (t->json) fprintf(t->json, "{\"metric\":\"%s\",\"value\":%s}\n", name, b);
    free(b);
}
static const char *snapj(const snap *s, char *b, size_t cap) {
    snprintf(b, cap, "{\"ws_mb\":%.1f,\"private_mb\":%.1f,\"handles\":%d,\"threads\":%d,\"dlls\":%d}", s->ws, s->pv, s->handles, s->threads, s->dlls); return b;
}
static int dll_loaded_prefix(const char *prefix) {
    char buf[65536], *p; bbf_proc_modules(buf, sizeof buf);
    for (p = strtok(buf, "\n"); p; p = strtok(NULL, "\n")) { const char *b = strrchr(p, '\\'), *b2 = strrchr(p, '/'); if (b2 > b) b = b2; b = b ? b + 1 : p;
#ifdef _WIN32
        if (!_strnicmp(b, prefix, strlen(prefix))) return 1;
#else
        if (!strncmp(b, prefix, strlen(prefix))) return 1;
#endif
    }
    return 0;
}
typedef struct tjob { const bbf_asr_v1 *asr; bbf_module_inst *inst; const char *path; char *json; char err[512]; double secs; } tjob;
static void rep(void *u, double f, const char *st) { (void)u; (void)f; (void)st; }
static int asr_job(bbf_job *j, void *arg) {
    tjob *x = (tjob *)arg; bbf_progress p; double t0 = bbf_now(); int rc;
    p.user = x; p.report = rep; p.cancel = &bbf_job_cancel_token(j)->requested;
    rc = x->asr->transcribe(x->inst, x->path, "fa", 4, 4, &p, &x->json, x->err, sizeof x->err);
    x->secs = bbf_now() - t0;
    return rc;
}
static char *join_words(const char *json) {
    cJSON *j = cJSON_Parse(json), *s; size_t cap = 8192, u = 0; char *o = (char *)malloc(cap); o[0] = 0;
    cJSON_ArrayForEach(s, (j ? cJSON_GetObjectItemCaseSensitive(j, "segments") : (cJSON *)NULL)) {
        const char *tx = cJSON_GetObjectItemCaseSensitive(s, "text")->valuestring; size_t l = strlen(tx);
        if (u + l + 2 >= cap) { cap = (cap + l) * 2; o = (char *)realloc(o, cap); }
        if (u) o[u++] = ' '; memcpy(o + u, tx, l); u += l; o[u] = 0;
    }
    cJSON_Delete(j); return o;
}
/* caption document from ASR JSON: words with integer microsecond times */
static char *caption_doc(const char *asr_json) {
    cJSON *j = cJSON_Parse(asr_json), *s, *w, *doc = cJSON_CreateObject(), *words = cJSON_AddArrayToObject(doc, "words"); char *r;
    cJSON_AddStringToObject(doc, "schema", "blueberry.caption/1");
    cJSON_ArrayForEach(s, (j ? cJSON_GetObjectItemCaseSensitive(j, "segments") : (cJSON *)NULL))
        cJSON_ArrayForEach(w, cJSON_GetObjectItemCaseSensitive(s, "words")) cJSON_AddItemToArray(words, cJSON_Duplicate(w, 1));
    r = cJSON_PrintUnformatted(doc); cJSON_Delete(doc); cJSON_Delete(j); return r;
}
/* Levenshtein on UTF-8 code points (CER, informational only; PR #7 holds the benchmark) */
static int cps(const char *s, uint32_t *o, int cap) {
    int n = 0; while (*s && n < cap) { unsigned char c = (unsigned char)*s; uint32_t cp; int l = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        cp = l == 1 ? c : (uint32_t)(c & (0xFF >> (l + 1))); { int k; for (k = 1; k < l && s[k]; k++) cp = (cp << 6) | (s[k] & 0x3F); } s += l;
        if (cp == 0x200C || cp == ' ' || cp == 0x060C || cp == '.' || cp == 0x061F || cp == '!' || cp == ',') continue; o[n++] = cp; }
    return n;
}
static double cer(const char *hyp, const char *ref) {
    static uint32_t a[4096], b[4096]; static int d[4097]; int n = cps(hyp, a, 4096), m = cps(ref, b, 4096), i, k;
    if (!m) return 1.0;
    for (k = 0; k <= m; k++) d[k] = k;
    for (i = 1; i <= n; i++) { int prev = d[0], tmp; d[0] = i; for (k = 1; k <= m; k++) { tmp = d[k]; d[k] = prev + (a[i - 1] != b[k - 1]); if (d[k - 1] + 1 < d[k]) d[k] = d[k - 1] + 1; if (tmp + 1 < d[k]) d[k] = tmp + 1; prev = tmp; } }
    return (double)d[m] / m;
}

int bbf_run_e2e(bbf_tctx *t, const char *in, int phase) {
    bbf_app a; bbf_error e; char data[1100], url[300], clip[1200], wav[1200], ref[1200], favid[1200], scene[1200]; int rc; bbf_mod_info mi; snap s0, s1, s2;
    char sj[256], sj2[256], sj3[256]; char content_id[37] = "";
    bbf_path_join(data, sizeof data, t->work, "e2e-data");
    bbf_path_join(clip, sizeof clip, in, "clip.mp4"); bbf_path_join(wav, sizeof wav, in, "fa.wav"); bbf_path_join(ref, sizeof ref, in, "fa.ref.txt");
    bbf_path_join(favid, sizeof favid, in, "fa_speech.mp4"); bbf_path_join(scene, sizeof scene, in, "scene.json");
    if (phase == 2) goto phase2;
    t_fresh_dir(data);

    /* ---------------------------------------------------------------- E01 clean start */
    t_begin(t, "E01 clean startup with no optional engines installed");
    rc = bbf_app_init(&a, data, &e);
    t_check(t, rc == 0, "core started in %.1f ms", a.startup_ms);
    if (rc) { t_end(t, "real", NULL); return 1; }
    bbf_app_open_default_workspace(&a, &e);
    s0 = take();
    bbf_registry_info_by_id(a.reg, "media", &mi); t_check(t, mi.state == BBF_MOD_UNAVAILABLE, "media unavailable");
    bbf_registry_info_by_id(a.reg, "asr", &mi); t_check(t, mi.state == BBF_MOD_UNAVAILABLE, "asr unavailable");
    bbf_registry_info_by_id(a.reg, "director3d", &mi); t_check(t, mi.state == BBF_MOD_UNAVAILABLE, "director unavailable");
    t_check(t, !dll_loaded_prefix("avcodec") && !dll_loaded_prefix("bbf_") && !dll_loaded_prefix("director_3d") && !dll_loaded_prefix("bb_engine"), "no FFmpeg / module / engine DLL mapped");
    { const bbf_media_v1 *m = (const bbf_media_v1 *)bbf_registry_require(a.reg, BBF_CAP_MEDIA, NULL, &e); t_check(t, !m && e.code == BBF_E_NOT_FOUND, "opening Media without its package: \"%s\"", e.message); }
    metric(t, "core_idle", "%s", snapj(&s0, sj, sizeof sj));
    metric(t, "core_startup_ms", "%.1f", a.startup_ms);
    t_end(t, "real", "ws %.1f MB, private %.1f MB, %d threads, %d DLLs", s0.ws, s0.pv, s0.threads, s0.dlls);

    /* ---------------------------------------------------------------- E02 install optional modules */
    t_begin(t, "E02 install optional modules and shared runtimes from the catalogue (dependency order, verified)");
    snprintf(url, sizeof url, "%s/catalog.json", t->base_url);
    rc = bbf_pkg_catalog_fetch(a.pm, url, &e); t_check(t, rc == 0, "catalogue %s", rc ? e.message : "ok");
    {   const char *ids[] = { "module.media", "module.asr", "asr.fa.shenava-rizeh-v1.5", "module.director3d", "template.fa.bold-pop", "asset.director.demo-props", NULL }; int i;
        for (i = 0; ids[i]; i++) { char *plan = NULL; double t0 = bbf_now();
            bbf_pkg_plan(a.pm, ids[i], "", &plan, &e);
            rc = bbf_pkg_install(a.pm, ids[i], "", NULL, &e);
            t_check(t, rc == 0, "%s installed in %.0f ms, plan %s %s", ids[i], (bbf_now() - t0) * 1000, plan ? plan : "", rc ? e.message : ""); bbf_free(plan); }
    }
    {   char *l = bbf_pkg_list_json(a.pm); metric(t, "installed_packages", "%s", l); bbf_free(l); }
    bbf_registry_refresh(a.reg);
    t_check(t, !dll_loaded_prefix("avcodec") && !dll_loaded_prefix("bbf_media"), "installing does not load anything");
    t_end(t, "real", NULL);

    /* ---------------------------------------------------------------- E03 media */
    t_begin(t, "E03 open Media: probe, waveform, frame, audio extraction with the shared minimal FFmpeg");
    {   bbf_module_inst *mi_; const bbf_media_v1 *m; double t0 = bbf_now(); char *pj = NULL, err[512]; float peaks[256]; uint8_t *rgba = NULL; int w = 0, h = 0; char out[1300];
        char aid[37]; bbf_progress pr; volatile int cancel = 0;
        s1 = take();
        m = (const bbf_media_v1 *)bbf_registry_require(a.reg, BBF_CAP_MEDIA, &mi_, &e);
        t_check(t, m != NULL, "media module loaded in %.1f ms (%s)", (bbf_now() - t0) * 1000, m ? m->ffmpeg_version(mi_) : e.message);
        if (m) {
            s2 = take();
            metric(t, "media_load", "{\"before\":%s,\"after\":%s}", snapj(&s1, sj, sizeof sj), snapj(&s2, sj2, sizeof sj2));
            t_check(t, dll_loaded_prefix("avcodec") && dll_loaded_prefix("bbf_media"), "minimal FFmpeg mapped from the runtime package");
            rc = m->probe_json(mi_, clip, &pj, err, sizeof err); t_check(t, rc == 0 && pj && strstr(pj, "duration"), "probe: %.200s", pj ? pj : err);
            pr.user = NULL; pr.report = rep; pr.cancel = &cancel;
            rc = m->waveform(mi_, clip, peaks, 256, &pr, err, sizeof err); t_check(t, rc == 0, "waveform 256 buckets (%s)", rc ? err : "ok");
            rc = m->frame_rgba(mi_, clip, 1000000, 640, 640, &rgba, &w, &h, err, sizeof err); t_check(t, rc == 0 && w > 0, "frame at 1 s: %dx%d", w, h);
            if (rgba) { char png[1200]; extern int bbf_test_png(const char *, const uint8_t *, int, int); bbf_path_join(png, sizeof png, t->work, "e2e_frame.png"); bbf_test_png(png, rgba, w, h); m->free_mem(rgba); }
            bbf_path_join(out, sizeof out, t->work, "e2e_audio16k.wav");
            t0 = bbf_now(); rc = m->extract_audio_wav(mi_, clip, out, 16000, &pr, err, sizeof err);
            t_check(t, rc == 0 && bbf_file_size(out) > 44, "audio extracted to 16 kHz WAV in %.0f ms (%lld bytes)", (bbf_now() - t0) * 1000, (long long)bbf_file_size(out));
            if (a.ws) {
                bbf_content_create(a.ws, &a.scope, "ویدیوی آزمایشی یکپارچه", "demo", content_id, &e);
                rc = bbf_asset_import(a.ws, &a.scope, content_id, clip, BBF_MEDIA_EXTERNAL, pj ? pj : "{}", aid, &e); t_check(t, rc == 0, "clip registered as external asset (not copied)");
                { char dp[1300]; int ex; bbf_derived_path(a.ws, &a.scope, aid, "waveform", 1, "bin", dp, sizeof dp, &ex, &e);
                  { char part[1400]; snprintf(part, sizeof part, "%s.part", dp); bbf_write_file(part, peaks, sizeof peaks); } bbf_derived_commit(dp); }
                bbf_setting_set(&a, "e2e_content", content_id);
            }
            m->free_mem(pj);
            s2 = take();
            metric(t, "media_peak_during_ops", "%s", snapj(&s2, sj, sizeof sj));
        }
    }
    t_end(t, "real", NULL);

    /* ---------------------------------------------------------------- E04 ASR */
    /* Lifecycle contract (bbf_registry.h): the transcription jobs here run to normal completion (A) before the module
     * is unloaded. Busy-state is probed with the NON-destructive bbf_registry_unload_check (C). Attempted unload during
     * active work (D) is covered deterministically by synthetic T25, not by racing a real inference job. */
    t_begin(t, "E04 open Transcription: real Persian ASR (tinyasr + Shenava Rizeh v1.5) on a background job, WAV and video input");
    {   bbf_module_inst *ai = NULL; const bbf_asr_v1 *asr; double t0; char edir[1200], mdir[1200], err[512]; int model_ok = 0;
        s1 = take();
        t0 = bbf_now();
        asr = (const bbf_asr_v1 *)bbf_registry_require(a.reg, BBF_CAP_ASR, &ai, &e);
        t_check(t, asr != NULL && ai != NULL, "ASR module loaded in %.1f ms (%s)", (bbf_now() - t0) * 1000, asr ? "ok" : e.message);
        if (!asr || !ai) t_check(t, 0, "dependent E04 steps skipped: no ASR capability");
        else if (!bbf_pkg_active(a.pm, "engine.tinyasr", NULL, 0, edir, sizeof edir) || !bbf_pkg_active(a.pm, "asr.fa.shenava-rizeh-v1.5", NULL, 0, mdir, sizeof mdir))
            t_check(t, 0, "ASR engine/model package missing; dependent E04 steps skipped");
        else {
            t0 = bbf_now(); rc = asr->load_model(ai, edir, mdir, err, sizeof err); model_ok = rc == 0 && asr->model_loaded(ai);
            metric(t, "asr_model_load_ms", "%.1f", (bbf_now() - t0) * 1000);
            t_check(t, model_ok, "model loaded in %.0f ms: %s", (bbf_now() - t0) * 1000, rc ? err : asr->engine_info(ai));
            s2 = take(); metric(t, "asr_model_loaded", "{\"before\":%s,\"after\":%s}", snapj(&s1, sj, sizeof sj), snapj(&s2, sj2, sizeof sj2));
        }
        if (model_ok) {
            tjob j1, j2; bbf_job *job; char *txt = NULL, *reftxt = NULL; int jobs = 0, work = 0, deps = 0, rc1 = BBF_E_STATE, rc2 = BBF_E_STATE, gen0, gen1;
            bbf_registry_info_by_id(a.reg, "asr", &mi); gen0 = mi.loads;
            /* WAV: submit, probe busy state non-destructively, wait for NORMAL completion */
            memset(&j1, 0, sizeof j1); j1.asr = asr; j1.inst = ai; j1.path = wav;
            job = bbf_registry_submit(a.reg, "asr", "transcribe fa.wav", asr_job, &j1);
            t_check(t, job != NULL, "WAV transcription job submitted");
            if (job) {
                rc = bbf_registry_unload_check(a.reg, "asr", &jobs, &work, &deps);
                t_check(t, (rc == BBF_E_BUSY && jobs >= 1) || bbf_job_done(job), "non-destructive busy check while the job is queued/running: %s (jobs %d, work %d)", bbf_status_name(rc), jobs, work);
                t_check(t, !bbf_job_cancelled(job), "busy check did not cancel the job");
                if (!bbf_job_wait(job, 600000)) { t_check(t, 0, "WAV job timed out after 600 s; cancelling"); bbf_job_cancel(job); bbf_job_wait(job, 60000); }
                rc1 = bbf_job_result(job); bbf_job_release(job);
            }
            bbf_registry_info_by_id(a.reg, "asr", &mi); gen1 = mi.loads;
            t_check(t, gen0 == gen1 && mi.state != BBF_MOD_INSTALLED, "ASR module stayed loaded through the job (generation %d, state %s)", gen1, bbf_mod_state_name(mi.state));
            txt = rc1 == 0 && j1.json ? join_words(j1.json) : bbf_strdup("");
            reftxt = bbf_read_file(ref, NULL);
            t_check(t, rc1 == 0 && strlen(txt) > 10, "Persian transcription (%s) in %.2f s: \"%.300s\"", bbf_status_name(rc1), j1.secs, rc1 ? j1.err : txt);
            metric(t, "asr_wav_transcribe_s", "%.3f", j1.secs);
            if (rc1 == 0 && j1.json) {
                cJSON *jj = cJSON_Parse(j1.json), *sg, *w; double au = 0; int nw = 0, order_ok = 1; long long prev = -1, last_end = 0;
                const cJSON *as_ = jj ? cJSON_GetObjectItemCaseSensitive(jj, "audio_s") : NULL; if (cJSON_IsNumber(as_)) au = as_->valuedouble;
                cJSON_ArrayForEach(sg, (jj ? cJSON_GetObjectItemCaseSensitive(jj, "segments") : (cJSON *)NULL))
                    cJSON_ArrayForEach(w, cJSON_GetObjectItemCaseSensitive(sg, "words")) {
                        long long st = (long long)cJSON_GetObjectItemCaseSensitive(w, "start_us")->valuedouble, en = (long long)cJSON_GetObjectItemCaseSensitive(w, "end_us")->valuedouble;
                        if (st < 0 || en < st || st < prev) order_ok = 0;
                        prev = st; last_end = en; nw++;
                    }
                if (au > 0 && last_end > (long long)(au * 1e6) + 500000) order_ok = 0;
                metric(t, "asr_wav_rtf", "%.4f", au > 0 ? j1.secs / au : -1.0);
                t_check(t, nw > 0 && strstr(j1.json, "\"word_ts\":\"native\"") != NULL, "native word timestamps: %d words (%s)", nw, strstr(j1.json, "\"word_ts\":\"native\"") ? "native" : "NOT native");
                t_check(t, order_ok, "word timestamps ordered, non-negative, end >= start, within %.2f s of audio", au);
                cJSON_Delete(jj);
            }
            if (reftxt) { double c = cer(txt, reftxt); metric(t, "asr_cer_informational", "%.4f", c); t_check(t, c < 0.35, "CER vs FLEURS reference %.3f (threshold 0.35; PR #7 holds the benchmark)", c); }
            else t_check(t, 0, "FLEURS reference text missing (%s)", ref);
            /* video input: audio goes through media@1 (shared minimal FFmpeg), no ffmpeg.exe, no 81 MB pack */
            memset(&j2, 0, sizeof j2); j2.asr = asr; j2.inst = ai; j2.path = favid;
            job = bbf_registry_submit(a.reg, "asr", "transcribe fa_speech.mp4", asr_job, &j2);
            t_check(t, job != NULL, "MP4 transcription job submitted");
            if (job) {
                if (!bbf_job_wait(job, 600000)) { t_check(t, 0, "MP4 job timed out after 600 s; cancelling"); bbf_job_cancel(job); bbf_job_wait(job, 60000); }
                rc2 = bbf_job_result(job); bbf_job_release(job);
            }
            {   char *t2 = rc2 == 0 && j2.json ? join_words(j2.json) : bbf_strdup("");
                t_check(t, rc2 == 0 && strlen(t2) > 10, "transcribed MP4 via the shared media module in %.2f s (%s): \"%.200s\"", j2.secs, rc2 ? j2.err : "ok", t2);
                bbf_free(t2); }
            metric(t, "asr_mp4_transcribe_s", "%.3f", j2.secs);
            t_check(t, !bbf_pkg_active(a.pm, "media.ffmpeg-lgpl-win64", NULL, 0, NULL, 0), "the 81 MB generic FFmpeg pack is not installed");
            if (a.ws && content_id[0] && rc1 == 0 && j1.json) {
                char tid[37], *doc = caption_doc(j1.json), tv[64] = ""; int64_t crev = 0;
                bbf_pkg_active(a.pm, "template.fa.bold-pop", tv, sizeof tv, NULL, 0);
                rc = bbf_transcription_add(a.ws, &a.scope, content_id, NULL, "tinyasr", "asr.fa.shenava-rizeh-v1.5", "1.5.0", j1.json, tid, &e);
                rc |= bbf_caption_save(a.ws, &a.scope, content_id, tid, doc, "template.fa.bold-pop", tv, 0, &crev, &e);
                t_check(t, rc == 0 && crev == 1, "transcription revision + caption document saved, template pinned at %s", tv);
                bbf_pkg_pin(a.pm, content_id, "template.fa.bold-pop", tv);
                bbf_free(doc);
            } else t_check(t, 0, "transcription not persisted: no successful WAV transcription or no content item");
            s2 = take(); metric(t, "asr_after_transcribe", "%s", snapj(&s2, sj, sizeof sj));
            bbf_free(txt); bbf_free(reftxt);
            if (j1.json) asr->free_mem(j1.json); if (j2.json) asr->free_mem(j2.json);   /* module memory back to the module, before it unloads */
            t0 = bbf_now(); asr->unload_model(ai);
            t_check(t, !asr->model_loaded(ai) && !dll_loaded_prefix("bb_engine_tinyasr"), "model unloaded, engine DLL unmapped (%.1f ms)", (bbf_now() - t0) * 1000);
        }
        if (asr) {
            int jobs = 0, work = 0, deps = 0;
            rc = bbf_registry_unload_check(a.reg, "asr", &jobs, &work, &deps);
            t_check(t, rc == BBF_OK, "ASR idle before close (jobs %d, work %d, dependents %d)", jobs, work, deps);
            t0 = bbf_now(); rc = bbf_registry_unload(a.reg, "asr", 5000, &e);
            asr = NULL; ai = NULL;   /* invalid after a successful unload: never used again */
            s2 = take();
            t_check(t, rc == 0 && !dll_loaded_prefix("bbf_asr"), "Transcription closed, module unmapped in %.1f ms (%s)", (bbf_now() - t0) * 1000, rc ? e.message : "ok");
            metric(t, "asr_unload_ms", "%.1f", (bbf_now() - t0) * 1000);
            t_check(t, bbf_registry_submit(a.reg, "asr", "after unload", asr_job, NULL) == NULL, "no job can be submitted to the unloaded module");
            metric(t, "asr_after_unload", "{\"before_load\":%s,\"after_unload\":%s}", snapj(&s1, sj, sizeof sj), snapj(&s2, sj3, sizeof sj3));
        }
    }
    t_end(t, "real", NULL);

    /* ---------------------------------------------------------------- E05 template + local export */
    t_begin(t, "E05 subtitle template package -> static ASS preview -> local MP4 export through the media module");
    if (a.ws && content_id[0]) {
        bbf_module_inst *ti, *mi_; const bbf_template_v1 *tp = (const bbf_template_v1 *)bbf_registry_require(a.reg, BBF_CAP_TEMPLATE, &ti, &e);
        const bbf_media_v1 *m = (const bbf_media_v1 *)bbf_registry_require(a.reg, BBF_CAP_MEDIA, &mi_, &e);
        char tpl_ver[64] = "", tpl_id[128] = "", *doc, *tj = NULL, tdir[1200], ass[1300], why[300], out[1300], eid[37], fdir[1200]; int64_t rev;
        doc = bbf_caption_head(a.ws, &a.scope, content_id, &rev, tpl_id, tpl_ver, &e);
        rc = tp && doc ? tp->resolve(ti, tpl_id, tpl_ver, &tj, tdir, sizeof tdir, why, sizeof why) : -1;
        t_check(t, rc == 0, "pinned template %s@%s resolved", tpl_id, tpl_ver);
        if (!m) t_check(t, 0, "media capability unavailable: %s", e.message);
        if (!rc && m && m->size >= sizeof(bbf_media_v1)) {
            bbf_path_join(ass, sizeof ass, t->work, "e2e_captions.ass");
            rc = tp->write_ass(ti, tj, doc, 1080, 1920, ass, why, sizeof why); t_check(t, rc == 0, "ASS written");
            bbf_pkg_active(a.pm, "font.vazirmatn", NULL, 0, fdir, sizeof fdir);
            bbf_export_begin(a.ws, &a.scope, content_id, "caption@1", out, sizeof out, eid, &e);
            { double t0 = bbf_now(); char err[512]; bbf_progress pr; volatile int c = 0; pr.user = NULL; pr.report = rep; pr.cancel = &c;
              rc = m->export_mp4(mi_, clip, out, ass, fdir, 540, 960, &pr, err, sizeof err);
              bbf_export_finish(a.ws, &a.scope, eid, rc == 0, rc ? err : "ok", &e);
              metric(t, "media_export_s", "%.3f", bbf_now() - t0);
              t_check(t, rc == 0 && bbf_file_size(out) > 1000, "export %s in %.1f s (%lld bytes) with subtitles from the shared font package", rc ? err : "ok", bbf_now() - t0, (long long)bbf_file_size(out)); }
        }
        bbf_free(doc); if (tp && tj) tp->free_mem(tj);
    } else t_check(t, 0, "no content item from E03");
    t_end(t, "real", "static fixture style only (not the advanced renderer)");

    /* ---------------------------------------------------------------- E06 Director */
    t_begin(t, "E06 open Director 3D: load an existing scene, render, edit, save into the project, close, unload");
    {   bbf_module_inst *di; const bbf_director_v1 *d; double t0 = bbf_now(); bbf_director_scene *sc; char err[512];
        s1 = take();
        d = (const bbf_director_v1 *)bbf_registry_require(a.reg, BBF_CAP_DIRECTOR, &di, &e);
        t_check(t, d != NULL, "Director module + PR #6 engine loaded in %.1f ms (%s)", (bbf_now() - t0) * 1000, d ? d->build_info(di) : e.message);
        if (d) {
            uint8_t *rgba = NULL; int w = 0, h = 0; uint64_t h0, h1; char *sum;
            sc = d->scene_open(di, scene, err, sizeof err); t_check(t, sc != NULL, "scene opened (%s)", sc ? "ok" : err);
            if (sc) {
                sum = d->scene_summary_json(di, sc); t_check(t, sum && strstr(sum, "shots"), "%.300s", sum); d->free_mem(sum);
                t0 = bbf_now(); rc = d->render_shot_rgba(di, sc, 0, 0, 720, &rgba, &w, &h, err, sizeof err);
                metric(t, "director_render_ms", "%.1f", (bbf_now() - t0) * 1000);
                t_check(t, rc == 0 && w > 0, "9:16 shot render %dx%d in %.0f ms", w, h, (bbf_now() - t0) * 1000);
                if (rgba) { char png[1200]; extern int bbf_test_png(const char *, const uint8_t *, int, int); bbf_path_join(png, sizeof png, t->work, "e2e_director_shot.png"); bbf_test_png(png, rgba, w, h); d->free_mem(rgba); }
                h0 = d->scene_hash(di, sc); d->move_actor(di, sc, 0, 0.3f, 0); h1 = d->scene_hash(di, sc);
                t_check(t, h0 != h1, "actor moved: hash %016llx -> %016llx", (unsigned long long)h0, (unsigned long long)h1);
                if (a.ws && content_id[0]) {
                    char cdir[1300], scenes[1400], path[1500], sid[37], d1[1200];
                    bbf_path_join(d1, sizeof d1, bbf_ws_dir(a.ws), "content"); bbf_path_join(cdir, sizeof cdir, d1, content_id);
                    bbf_path_join(scenes, sizeof scenes, cdir, "scenes"); bbf_mkdirs(scenes); bbf_path_join(path, sizeof path, scenes, "scene.json");
                    rc = d->scene_save(di, sc, path, err, sizeof err);
                    rc |= bbf_scene_link(a.ws, &a.scope, content_id, "scenes/scene.json", h1, d->build_info(di), sid, &e);
                    t_check(t, rc == 0, "scene saved atomically inside the content folder and linked to the content item");
                }
                d->scene_close(di, sc);
            }
            s2 = take(); metric(t, "director_peak", "%s", snapj(&s2, sj, sizeof sj));
        }
        t0 = bbf_now(); rc = bbf_registry_unload(a.reg, "director3d", 5000, &e); s2 = take(); d = NULL; di = NULL;
        t_check(t, rc == 0 && !dll_loaded_prefix("director_3d") && !dll_loaded_prefix("bbf_director"), "Director closed, both DLLs unmapped in %.1f ms", (bbf_now() - t0) * 1000);
        metric(t, "director_after_unload", "{\"before_load\":%s,\"after_unload\":%s}", snapj(&s1, sj, sizeof sj), snapj(&s2, sj2, sizeof sj2));
    }
    t_end(t, "real", NULL);

    /* ---------------------------------------------------------------- E07 switching */
    t_begin(t, "E07 repeated module switching: Media -> Transcription -> Director -> close all, 10 cycles");
    {   int i, ok_cycles = 0; snap first = take(), last; double load_ms[3] = { 0 }, unload_ms[3] = { 0 }, model_ms = 0;
        char edir[1200], mdir[1200], err[512], why[600] = "";
        bbf_registry_unload(a.reg, "media", 5000, &e);
        first = take();
        for (i = 0; i < 10; i++) {
            bbf_module_inst *x = NULL; const bbf_media_v1 *m; const bbf_asr_v1 *as; const bbf_director_v1 *d; double t0; int ok = 1, r1, r2, r3;
            /* every capability/instance pointer is re-acquired after each unload and dropped right after it */
            t0 = bbf_now(); m = (const bbf_media_v1 *)bbf_registry_require(a.reg, BBF_CAP_MEDIA, &x, &e); load_ms[0] += (bbf_now() - t0) * 1000;
            if (m) { char *pj = NULL; if (m->probe_json(x, clip, &pj, err, sizeof err)) { ok = 0; snprintf(why, sizeof why, "cycle %d probe: %s", i + 1, err); } if (pj) m->free_mem(pj); }
            else { ok = 0; snprintf(why, sizeof why, "cycle %d media: %s", i + 1, e.message); }
            t0 = bbf_now(); as = (const bbf_asr_v1 *)bbf_registry_require(a.reg, BBF_CAP_ASR, &x, &e); load_ms[1] += (bbf_now() - t0) * 1000;
            if (as && bbf_pkg_active(a.pm, "engine.tinyasr", NULL, 0, edir, sizeof edir) && bbf_pkg_active(a.pm, "asr.fa.shenava-rizeh-v1.5", NULL, 0, mdir, sizeof mdir)) {
                t0 = bbf_now();
                if (as->load_model(x, edir, mdir, err, sizeof err)) { ok = 0; snprintf(why, sizeof why, "cycle %d model: %s", i + 1, err); }
                as->unload_model(x); model_ms += (bbf_now() - t0) * 1000; }
            else { ok = 0; snprintf(why, sizeof why, "cycle %d asr: %s", i + 1, as ? "packages missing" : e.message); }
            as = NULL; t0 = bbf_now(); r1 = bbf_registry_unload(a.reg, "asr", 5000, &e); unload_ms[1] += (bbf_now() - t0) * 1000;
            t0 = bbf_now(); d = (const bbf_director_v1 *)bbf_registry_require(a.reg, BBF_CAP_DIRECTOR, &x, &e); load_ms[2] += (bbf_now() - t0) * 1000;
            if (d) { bbf_director_scene *sc = d->scene_open(x, scene, err, sizeof err); if (sc) d->scene_close(x, sc); else { ok = 0; snprintf(why, sizeof why, "cycle %d scene: %s", i + 1, err); } }
            else { ok = 0; snprintf(why, sizeof why, "cycle %d director: %s", i + 1, e.message); }
            d = NULL; t0 = bbf_now(); r2 = bbf_registry_unload(a.reg, "director3d", 5000, &e); unload_ms[2] += (bbf_now() - t0) * 1000;
            m = NULL; t0 = bbf_now(); r3 = bbf_registry_unload(a.reg, "media", 5000, &e); unload_ms[0] += (bbf_now() - t0) * 1000;
            if (r1 || r2 || r3) { ok = 0; snprintf(why, sizeof why, "cycle %d unload asr=%s director=%s media=%s", i + 1, bbf_status_name(r1), bbf_status_name(r2), bbf_status_name(r3)); }
            ok_cycles += ok;
            last = take();
            metric(t, "switch_cycle", "{\"cycle\":%d,\"after\":%s}", i + 1, snapj(&last, sj, sizeof sj));
        }
        last = take();
        t_check(t, ok_cycles == 10, "%d/10 cycles completed every load, operation and unload%s%s", ok_cycles, why[0] ? "; last problem: " : "", why);
        metric(t, "switch_asr_model_load_unload_avg_ms", "%.1f", model_ms / 10);
        t_check(t, !dll_loaded_prefix("avcodec") && !dll_loaded_prefix("bbf_") && !dll_loaded_prefix("director_3d") && !dll_loaded_prefix("bb_engine"), "after closing everything no module/FFmpeg/engine DLL remains mapped");
        t_check(t, last.threads <= first.threads + 1 && last.handles <= first.handles + 8, "threads %d -> %d, handles %d -> %d over 10 cycles", first.threads, last.threads, first.handles, last.handles);
        t_check(t, last.dlls <= first.dlls + 2, "loaded DLL count %d -> %d", first.dlls, last.dlls);
        metric(t, "switch_summary", "{\"first\":%s,\"last\":%s,\"avg_load_ms\":{\"media\":%.1f,\"asr\":%.1f,\"director\":%.1f},\"avg_unload_ms\":{\"media\":%.1f,\"asr\":%.1f,\"director\":%.1f}}",
               snapj(&first, sj, sizeof sj), snapj(&last, sj2, sizeof sj2), load_ms[0] / 10, load_ms[1] / 10, load_ms[2] / 10, unload_ms[0] / 10, unload_ms[1] / 10, unload_ms[2] / 10);
    }
    t_end(t, "real", "working-set figures are indicative only; leak freedom is argued from module counters + unmapped DLLs, not from WS");

    /* ---------------------------------------------------------------- E08 idle */
    t_begin(t, "E08 idle: no background CPU with modules installed but closed");
    {   bbf_proc_stats p0, p1; bbf_proc_stats_get(&p0); bbf_sleep_ms(3000); bbf_proc_stats_get(&p1);
        double cpu = (p1.cpu_user_s + p1.cpu_kernel_s) - (p0.cpu_user_s + p0.cpu_kernel_s);
        metric(t, "idle_cpu_3s", "%.4f", cpu);
        t_check(t, cpu < 0.05, "%.3f s CPU in 3 s idle (idle job workers back off to a 50 ms poll - see PERFORMANCE_REPORT)", cpu); }
    t_end(t, "real", NULL);

    /* ---------------------------------------------------------------- E09 missing package */
    t_begin(t, "E09 missing-package handling and loaded-binary protection");
    {   bbf_module_inst *x; const bbf_media_v1 *m = (const bbf_media_v1 *)bbf_registry_require(a.reg, BBF_CAP_MEDIA, &x, &e); char imp[512];
        rc = bbf_pkg_remove(a.pm, "runtime.ffmpeg-min", NULL, 0, imp, sizeof imp, &e);
        t_check(t, rc == BBF_E_DEPENDENCY || rc == BBF_E_BUSY, "removing FFmpeg runtime while Media is loaded / required refused: %s", e.message);
        (void)m; bbf_registry_unload(a.reg, "media", 5000, &e);
        rc = bbf_pkg_remove(a.pm, "module.director3d", NULL, 0, imp, sizeof imp, &e); t_check(t, rc == 0, "Director package removed (impact: %s)", imp);
        bbf_registry_refresh(a.reg);
        { const void *d = bbf_registry_require(a.reg, BBF_CAP_DIRECTOR, &x, &e); t_check(t, !d, "opening Director now reports: %s", e.message); }
        if (a.ws && content_id[0]) { char *cj = bbf_content_get_json(a.ws, &a.scope, content_id, &e); t_check(t, cj && strstr(cj, "scenes/scene.json"), "project still references its scene; nothing in user data was deleted"); bbf_free(cj); }
        rc = bbf_pkg_install(a.pm, "module.director3d", "", NULL, &e); t_check(t, rc == 0, "reinstall restores Director");
    }
    t_end(t, "real", NULL);
    {   char *diag = bbf_registry_diag_json(a.reg); metric(t, "diagnostics", "%s", diag); bbf_free(diag); }
    {   char mk[128]; snprintf(mk, sizeof mk, "complete fail=%d content=%s", t->fail, content_id); bbf_setting_set(&a, "e2e_phase1", mk); }
    bbf_app_shutdown(&a);
    return t->fail;

phase2:
    /* ---------------------------------------------------------------- E10 reopen */
    t_begin(t, "E10 new process: reopen the saved project and installed packages, offline");
#ifdef _WIN32
    _putenv_s("BBF_OFFLINE", "1");
#else
    setenv("BBF_OFFLINE", "1", 1);
#endif
    rc = bbf_app_init(&a, data, &e);
    t_check(t, rc == 0, "core restarted in %.1f ms", a.startup_ms);
    if (!rc) {
        char *cid = bbf_setting_get(&a, "e2e_content", ""); char *cj, *st, tid[128], tv[64]; int64_t rev = 0;
        {   char *mk = bbf_setting_get(&a, "e2e_phase1", "");
            char want[96]; snprintf(want, sizeof want, "complete fail=0 content=%s", cid);
            t_check(t, cid[0] && !strcmp(mk, want), "phase 2 opened the phase 1 project of this run (marker \"%s\")", mk);
            bbf_free(mk); }
        bbf_app_open_default_workspace(&a, &e);
        cj = a.ws ? bbf_content_get_json(a.ws, &a.scope, cid, &e) : NULL;
        t_check(t, cj && strstr(cj, "tinyasr") && strstr(cj, "scenes/scene.json") && strstr(cj, "template.fa.bold-pop"), "content item with transcription, scene link and template pin restored");
        t_check(t, cj && strstr(cj, "\"exports\"") && strstr(cj, "\"complete\"") && strstr(cj, "caption@1"), "completed export reference (caption@1) restored");
        st = a.ws ? bbf_asset_status_json(a.ws, &a.scope, cid) : NULL; t_check(t, st && strstr(st, "\"ok\""), "external media still resolves: %.200s", st ? st : "");
        bbf_free(st);
        { char *doc = a.ws ? bbf_caption_head(a.ws, &a.scope, cid, &rev, tid, tv, &e) : NULL; t_check(t, doc && rev == 1 && tv[0], "caption document rev %lld pinned %s@%s", (long long)rev, tid, tv); bbf_free(doc); }
        {   char d1[1300], d2[1400], d3[1500]; bbf_path_join(d1, sizeof d1, bbf_ws_dir(a.ws), "content"); bbf_path_join(d2, sizeof d2, d1, cid); bbf_path_join(d3, sizeof d3, d2, "scenes");
            bbf_path_join(d2, sizeof d2, d3, "scene.json");
            if (bbf_pkg_active(a.pm, "module.director3d", NULL, 0, NULL, 0)) {
                bbf_module_inst *x; const bbf_director_v1 *d = (const bbf_director_v1 *)bbf_registry_require(a.reg, BBF_CAP_DIRECTOR, &x, &e); char err[256];
                bbf_director_scene *sc = d ? d->scene_open(x, d2, err, sizeof err) : NULL;
                t_check(t, sc != NULL, "edited Director scene reopens from the project (%s)", sc ? "ok" : err);
                if (sc) d->scene_close(x, sc);
                bbf_registry_unload(a.reg, "director3d", 5000, &e);
            } }
        bbf_free(cj); bbf_free(cid);
        bbf_app_shutdown(&a);
    }
    t_end(t, "real", NULL);
    return t->fail;
}
