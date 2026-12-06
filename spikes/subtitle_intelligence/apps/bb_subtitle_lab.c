/* Blueberry Subtitle Lab - Phase 01R-D (functional feasibility tool on C99 + CUI; NOT the final Subtitle Studio UI).
 *
 * Import local video, import a tinyasr transcription JSON (PR #7 blueberry.asr.result/1) or run PR #7's bbasr when its
 * portable folder is configured, run semantic analysis (rules / frequency / optional ShenavaSanj plugin) on a worker,
 * see per-word semantic score next to ASR confidence, edit words (replace / insert / delete / split / join), override
 * highlights, browse / search / install / update / roll back templates from the local catalog, customise template
 * parameters, play the animated preview, move the captions, preview the optional subject-mask effect, save/load the
 * caption document and export TXT / SRT / ASS / MP4 (worker, progress, cancel).
 *
 *   bb_subtitle_lab                                       interactive
 *   bb_subtitle_lab --auto MEDIA ASR.json OUT_DIR [--fa] headless end-to-end (software renderer), writes lab_auto.json + screenshots
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include <cui/cui.h>
#include <cui/cui_app.h>
#include <cui/cui_render.h>
#include <cui/cui_icons.h>
#include "../src/ui/bb_design.h"
#include "bbsi.h"
#include "bb_platform.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { S_TITLE, S_LANG, S_OPEN_VIDEO, S_IMPORT_ASR, S_TRANSCRIBE, S_SAVE, S_LOAD, S_ANALYZE, S_PROVIDER, S_TEMPLATES, S_SEARCH, S_INSTALL,
       S_ACTIVATE, S_IMPORT_PKG, S_FAV, S_PARAMS, S_PLAY, S_PAUSE, S_WORDS, S_REPLACE, S_INSERT, S_DELETE, S_SPLIT, S_JOIN, S_HL_ON, S_HL_OFF,
       S_HL_AUTO, S_EXPORT, S_CANCEL, S_POSITION, S_MASK, S_NO_MEDIA, S_SEMANTIC, S_ASRCONF, S_COUNT };
static const char *const EN[S_COUNT] = {"Blueberry Subtitle Lab (Phase 01R-D)", "فارسی", "Open video", "Import transcription JSON", "Transcribe (tinyasr)",
    "Save project", "Open project", "Analyse", "Semantic provider", "Templates", "Search templates", "Install", "Use this version", "Import package folder",
    "Favourite", "Template parameters", "Play", "Pause", "Words", "Replace", "Insert after", "Delete", "Split at +", "Join with next",
    "Highlight", "No highlight", "Auto", "Export", "Cancel", "Vertical position", "Subject mask preview", "No video opened", "semantic", "ASR conf."};
static const char *const FA[S_COUNT] = {"آزمایشگاه زیرنویس بلوبری (فاز 01R-D)", "English", "باز کردن ویدیو", "وارد کردن رونویسی JSON", "رونویسی (tinyasr)",
    "ذخیره‌ی پروژه", "باز کردن پروژه", "تحلیل", "تحلیلگر معنایی", "قالب‌ها", "جست‌وجوی قالب", "نصب", "استفاده از این نسخه", "وارد کردن پوشه‌ی بسته",
    "محبوب", "تنظیمات قالب", "پخش", "توقف", "واژه‌ها", "جایگزینی", "درج پس از", "حذف", "شکستن با +", "پیوستن به بعدی",
    "تأکید", "بدون تأکید", "خودکار", "خروجی", "لغو", "جای عمودی", "پیش‌نمایش ماسک سوژه", "ویدیویی باز نشده", "معنایی", "اطمینان ASR"};

#ifdef _WIN32
#define BB_EXE_SUFFIX ".exe"
#else
#define BB_EXE_SUFFIX ""
#endif
#define PW 360
#define PH 640
typedef struct lab {
    cui_ctx *ui; cui_app *app; bb_design d; bool fa, dark;
    char dir[1024], fonts[1100], catsrc[1100], catlib[1100], models[1100], asr_dir[1100], out_dir[1100];
    /* document + template */
    bbsi_doc *doc; bbsi_tpl *tpl; bbsi_renderer *r_prev; int dirty_layout;
    char status[600];
    /* media */
    char media[1024]; bbsi_video *vid; bbsi_video_info vi; int64_t t_us; bool playing; double play_anchor_wall; int64_t play_anchor_t;
    uint8_t *frame; bbsi_frame ov; cui_texture tex; int have_tex; int64_t shown_key;
    uint8_t *mask; int mw, mh; bool mask_on;
    /* catalog */
    bbsi_cat *cat; char search[128]; int sel_cat; int idx[256], nidx;
    /* semantic */
    /* Background jobs (Phase 01R-D continuation): every worker runs on an immutable snapshot (doc clone, template path +
     * params JSON, media path, mask copy) and never touches lab-owned objects; the UI thread is the only owner of
     * L->doc / L->tpl / L->r_prev / L->vid. Job state crossing threads is guarded by L->mx (no volatile-only sync). */
    bb_mutex *mx;
    int provider; bbsi_sem_model *model; int sem_busy; double sem_ms; bb_thread *sem_th; char sem_msg[256]; struct sem_job *sem_job;
    int asr_busy; bb_thread *asr_th; struct asr_job *asr_job; char tpl_path[1300];
    /* editing */
    int sel_word; char edit_buf[256];
    /* params ui */
    double pnum[16]; char pstr[16][16];
    float ypos;
    /* export */
    int exp_busy; struct exp_job *exp_job; double exp_done, exp_total; bb_thread *exp_th; char exp_kind[8], exp_path[1100], exp_msg[512];
    bbsi_export_stats exp_st;
    double max_frame_ms_busy; int busy_frames; double max_frame_ms_play;
} lab;
#define T(L, s) ((L)->fa ? FA[s] : EN[s])

static void set_status(lab *L, const char *fmt, const char *a) { snprintf(L->status, sizeof L->status, fmt, a); }

/* ------------------------------------------------------------------ template / layout */
static void apply_template(lab *L) {
    if (!L->doc || !L->tpl) return;
    snprintf(L->doc->tpl_id, sizeof L->doc->tpl_id, "%s", bbsi_tpl_id(L->tpl)); snprintf(L->doc->tpl_version, sizeof L->doc->tpl_version, "%s", bbsi_tpl_version(L->tpl));
    snprintf(L->doc->tpl_sha256, sizeof L->doc->tpl_sha256, "%s", bbsi_tpl_sha256(L->tpl));
    free(L->doc->tpl_params_json); L->doc->tpl_params_json = bbsi_tpl_params_json(L->tpl);
    bbsi_analysis_opts o; bbsi_analysis_defaults(&o); bbsi_tpl_analysis_opts(L->tpl, &o); bbsi_doc_group(L->doc, &o);
    bbsi_err e; if (bbsi_render_prepare(L->r_prev, L->doc, L->tpl, PW, PH, &e)) set_status(L, "%s", e.msg);
    L->shown_key = -1;
}
static void sync_params_ui(lab *L) {
    for (int i = 0; L->tpl && i < bbsi_tpl_param_count(L->tpl) && i < 16; i++) {
        const char *id, *ty; char v[64]; bbsi_tpl_param_info(L->tpl, i, &id, &ty, NULL, NULL, NULL, NULL); bbsi_tpl_get_param(L->tpl, id, v, sizeof v);
        if (!strcmp(ty, "number")) L->pnum[i] = atof(v); else snprintf(L->pstr[i], sizeof L->pstr[i], "%s", v);
    }
}
static int load_template_path(lab *L, const char *path) {
    bbsi_err e = {0}; bbsi_tpl *t = bbsi_tpl_load(path, &e);
    if (!t) { snprintf(L->status, sizeof L->status, "template rejected: %s", e.msg); return -1; }
    if (L->doc && L->doc->tpl_params_json && L->doc->tpl_id[0] && !strcmp(L->doc->tpl_id, bbsi_tpl_id(t))) bbsi_tpl_apply_params_json(t, L->doc->tpl_params_json, &e);
    bbsi_tpl_free(L->tpl); L->tpl = t; snprintf(L->tpl_path, sizeof L->tpl_path, "%s", path); sync_params_ui(L); apply_template(L);
    snprintf(L->status, sizeof L->status, "template %s@%s", bbsi_tpl_id(t), bbsi_tpl_version(t));
    return 0;
}
static int use_installed(lab *L, const char *id, const char *ver) {
    char p[1300]; if (bbsi_cat_installed_path(L->cat, id, ver, p, sizeof p)) { snprintf(L->status, sizeof L->status, "%s@%s is not installed (pinned version missing)", id, ver && ver[0] ? ver : "active"); return -1; }
    return load_template_path(L, p);
}
static void refresh_catalog(lab *L) {
    bbsi_err e; bbsi_cat_refresh(L->cat, &e);
    static const char *cats[] = {"", "viral", "word-pop", "semantic", "karaoke", "education", "cinematic", "editorial", "podcast", "product", "kinetic", "pastel", "pill",
                                 "outline", "stacking", "qa", "layered", "depth", "minimal", "community"};
    L->nidx = bbsi_cat_search(L->cat, L->search, cats[L->sel_cat], 0, L->idx, 256);
}

/* ------------------------------------------------------------------ document */
static void set_doc(lab *L, bbsi_doc *d) {
    bbsi_doc_free(L->doc); L->doc = d; L->sel_word = 0;
    if (L->tpl) apply_template(L);
}
static int import_asr(lab *L, const char *path) {
    char *s = bb_read_file(path, NULL); if (!s) { set_status(L, "cannot read %s", path); return -1; }
    bbsi_err e = {0}; bbsi_doc *d = bbsi_doc_import_asr_json(s, L->media, &e); free(s);
    if (!d) { snprintf(L->status, sizeof L->status, "transcription rejected: %s", e.msg); return -1; }
    if (L->vid) { d->width = L->vi.w; d->height = L->vi.h; d->fps_num = L->vi.fps_num; d->fps_den = L->vi.fps_den; d->vfr = L->vi.vfr; }
    d->out_w = 1080; d->out_h = 1920;
    bbsi_analysis_opts o; bbsi_analysis_defaults(&o); bbsi_doc_analyze(d, &o, &e);
    set_doc(L, d); snprintf(L->status, sizeof L->status, "imported %d words (%s)", d->nw, d->src_word_ts);
    return 0;
}
typedef struct sem_job {
    bb_mutex *mx; int done;                      /* done guarded by mx */
    bbsi_doc *snap; bbsi_analysis_opts o; bbsi_sem_model *model; /* model ownership moves to the job and back */
    char plug[1300], onnx[1300], voc[1300]; char msg[256]; double ms; int rc;
} sem_job;
static void sem_main(void *u) {
    sem_job *j = (sem_job *)u; bbsi_err e = {0};
    if (j->o.kind >= BBSI_SEM_MODEL && !j->model) {
        j->model = bbsi_sem_model_load(j->plug, j->onnx, j->voc, 2, &e);
        if (!j->model) { snprintf(j->msg, sizeof j->msg, "ShenavaSanj not available (%s): install the optional model pack; using rules", e.msg); j->o.kind = BBSI_SEM_RULES; }
    }
    j->o.model = j->model;
    double t0 = bb_now();
    j->rc = bbsi_doc_analyze(j->snap, &j->o, &e);
    j->ms = (bb_now() - t0) * 1000;
    if (j->rc) snprintf(j->msg, sizeof j->msg, "analysis failed: %s", e.msg);
    bb_mutex_lock(j->mx); j->done = 1; bb_mutex_unlock(j->mx);
}
static void start_analysis(lab *L) {
    if (L->sem_busy || !L->doc) return;
    bbsi_err e = {0}; sem_job *j = (sem_job *)calloc(1, sizeof *j); j->mx = L->mx;
    j->snap = bbsi_doc_clone(L->doc, &e); if (!j->snap) { snprintf(L->sem_msg, sizeof L->sem_msg, "snapshot failed: %s", e.msg); free(j); return; }
    bbsi_analysis_defaults(&j->o); if (L->tpl) bbsi_tpl_analysis_opts(L->tpl, &j->o);
    j->o.kind = (bbsi_sem_kind)L->provider; j->model = L->model; L->model = NULL;
    bb_path_join(j->plug, sizeof j->plug, L->dir, "engines/bb_sem_shenavasanj" BB_DLL_EXT);
    bb_path_join(j->onnx, sizeof j->onnx, L->models, "shenavasanj_int8.onnx"); bb_path_join(j->voc, sizeof j->voc, L->models, "vocab.txt");
    L->sem_msg[0] = 0; L->sem_job = j; L->sem_busy = 1;
    L->sem_th = bb_thread_start(sem_main, j);
    if (!L->sem_th) { L->model = j->model; bbsi_doc_free(j->snap); free(j); L->sem_job = NULL; L->sem_busy = 0; snprintf(L->sem_msg, sizeof L->sem_msg, "could not start the analysis worker"); }
}
/* UI thread: collect a finished analysis and merge it into the live document (stale words are left un-scored) */
static void finish_analysis(lab *L) {
    sem_job *j = L->sem_job; if (!j) return;
    bb_mutex_lock(L->mx); int done = j->done; bb_mutex_unlock(L->mx); if (!done) return;
    bb_thread_join(L->sem_th); L->sem_th = NULL; L->sem_job = NULL; L->sem_busy = 0;
    L->model = j->model; L->sem_ms = j->ms;
    if (!j->rc && L->doc) {
        int m = 0, st = 0; bbsi_err e = {0};
        if (bbsi_doc_merge_semantic(L->doc, j->snap, &j->o, &m, &st, &e)) snprintf(L->sem_msg, sizeof L->sem_msg, "%s", e.msg);
        else if (!j->msg[0]) snprintf(L->sem_msg, sizeof L->sem_msg, "%s: %d words in %.0f ms%s", j->snap->sem_provider, m, j->ms, st ? " (some words edited meanwhile: re-analyse)" : "");
        else snprintf(L->sem_msg, sizeof L->sem_msg, "%s", j->msg);
        L->dirty_layout = 1;
    } else snprintf(L->sem_msg, sizeof L->sem_msg, "%s", j->msg[0] ? j->msg : "no document");
    bbsi_doc_free(j->snap); free(j);
}
static void unload_model(lab *L) { if (L->sem_busy || !L->model) return; bbsi_sem_model_free(L->model); L->model = NULL; snprintf(L->sem_msg, sizeof L->sem_msg, "semantic model unloaded"); }

/* tinyasr transcription (PR #7 bbasr subprocess) on a worker: the UI keeps drawing, cancel kills the subprocess */
typedef struct asr_job { bb_mutex *mx; int done, cancel, rc; char bbasr[1300], media[1100], out[1300], msg[256]; double s; } asr_job;
static void asr_main(void *u) {
    asr_job *j = (asr_job *)u; const char *argv[] = {j->bbasr, "transcribe", "asr.fa.shenava-rizeh-v1.5-tzf", j->media, "--json", j->out, NULL};
    double t0 = bb_now(); bb_proc *p = bb_proc_spawn(argv, NULL); int code = -1, fin = 0;
    if (!p) { j->rc = -1; snprintf(j->msg, sizeof j->msg, "cannot start %s", j->bbasr); }
    else {
        for (;;) {
            fin = bb_proc_wait(p, 100, &code); if (fin) break;
            bb_mutex_lock(j->mx); int c = j->cancel; bb_mutex_unlock(j->mx);
            if (c) { bb_proc_kill(p); bb_proc_wait(p, 5000, &code); j->rc = BBSI_ECANCEL; snprintf(j->msg, sizeof j->msg, "transcription cancelled"); break; }
        }
        if (fin) { j->rc = code; if (code) snprintf(j->msg, sizeof j->msg, "tinyasr exited with %d", code); }
        bb_proc_free(p);
    }
    j->s = bb_now() - t0;
    bb_mutex_lock(j->mx); j->done = 1; bb_mutex_unlock(j->mx);
}
static int import_asr(lab *L, const char *path);
static void start_transcribe(lab *L) {
    if (L->asr_busy || !L->asr_dir[0] || !L->media[0]) return;
    asr_job *j = (asr_job *)calloc(1, sizeof *j); j->mx = L->mx;
    bb_path_join(j->bbasr, sizeof j->bbasr, L->asr_dir, "bbasr" BB_EXE_SUFFIX); bb_path_join(j->out, sizeof j->out, L->out_dir, "asr.json");
    snprintf(j->media, sizeof j->media, "%s", L->media);
    L->asr_job = j; L->asr_busy = 1; L->asr_th = bb_thread_start(asr_main, j);
    if (!L->asr_th) { free(j); L->asr_job = NULL; L->asr_busy = 0; set_status(L, "could not start the transcription worker%s", ""); }
}
static void finish_transcribe(lab *L) {
    asr_job *j = L->asr_job; if (!j) return;
    bb_mutex_lock(L->mx); int done = j->done; bb_mutex_unlock(L->mx); if (!done) return;
    bb_thread_join(L->asr_th); L->asr_th = NULL; L->asr_job = NULL; L->asr_busy = 0;
    if (j->rc == 0) import_asr(L, j->out); else set_status(L, "%s", j->msg);
    free(j);
}

/* ------------------------------------------------------------------ media */
static int open_video(lab *L, const char *path) {
#ifdef BBSI_HAVE_VIDEO
    bbsi_err e = {0}; bbsi_video *v = bbsi_video_open(path, PW, PH, &L->vi, &e);
    if (!v) { snprintf(L->status, sizeof L->status, "video: %s", e.msg); return -1; }
    if (L->vid) bbsi_video_close(L->vid);
    L->vid = v; snprintf(L->media, sizeof L->media, "%s", path); L->t_us = 0; L->shown_key = -1;
    snprintf(L->status, sizeof L->status, "%dx%d rot %d, %.1f s, %d/%d fps%s", L->vi.w, L->vi.h, L->vi.rot, L->vi.duration_us / 1e6, L->vi.fps_num, L->vi.fps_den, L->vi.vfr ? " (VFR)" : "");
    return 0;
#else
    (void)path; snprintf(L->status, sizeof L->status, "this build has no video support"); return -1;
#endif
}
static int64_t grid(lab *L, int64_t t) {   /* preview uses the export frame grid (30 fps) so preview == export timing */
    (void)L; int64_t k = t * 30 / 1000000; return k * 1000000 / 30;
}
static void update_preview(lab *L) {
    if (!L->doc || !L->tpl) return;
    int64_t t = grid(L, L->t_us);
    int64_t key = t ^ ((int64_t)L->doc->revision << 40) ^ ((int64_t)L->mask_on << 39);
    if (key == L->shown_key && L->have_tex && !L->dirty_layout) return;
    if (L->dirty_layout) { apply_template(L); L->dirty_layout = 0; }
#ifdef BBSI_HAVE_VIDEO
    if (L->vid) { bbsi_err e; bbsi_video_frame_at(L->vid, t, L->frame, PW * 4, NULL, &e); }
    else
#endif
    for (int i = 0; i < PW * PH; i++) { L->frame[i * 4] = 32; L->frame[i * 4 + 1] = 36; L->frame[i * 4 + 2] = 52; L->frame[i * 4 + 3] = 255; }
    bbsi_render_frame(L->r_prev, t, &L->ov, L->mask_on ? L->mask : NULL, L->mw, L->mh, NULL);
    bbsi_composite_over(L->frame, PW * 4, &L->ov);
    if (!L->have_tex) { L->tex = cui_image_create(L->ui, PW, PH, L->frame); L->have_tex = 1; }
    else cui_image_update(L->ui, L->tex, 0, 0, PW, PH, L->frame, PW * 4);
    L->shown_key = key;
}

/* ------------------------------------------------------------------ export */
typedef struct exp_job {
    bb_mutex *mx; int done, cancel; double prog_done, prog_total;      /* guarded by mx */
    bbsi_doc *snap; char tpl_path[1300]; char *params; char kind[8], path[1100], media[1100], fonts[1100];
    uint8_t *mask; int mw, mh; int rc; char msg[512]; bbsi_export_stats st;
} exp_job;
static void exp_prog(void *u, double d, double t) { exp_job *j = (exp_job *)u; bb_mutex_lock(j->mx); j->prog_done = d; j->prog_total = t; bb_mutex_unlock(j->mx); }
static int exp_cancelled(void *u) { exp_job *j = (exp_job *)u; bb_mutex_lock(j->mx); int c = j->cancel; bb_mutex_unlock(j->mx); return c; }
static void exp_main(void *u) {
    exp_job *j = (exp_job *)u; bbsi_err e = {0}; int rc = 0;
    bbsi_tpl *t = bbsi_tpl_load(j->tpl_path, &e);                     /* worker-private template + params snapshot */
    if (t && j->params) bbsi_tpl_apply_params_json(t, j->params, &e);
    if (!t) rc = e.code ? e.code : BBSI_EIO;
    else if (!strcmp(j->kind, "txt")) rc = bbsi_export_txt(j->snap, j->path);
    else if (!strcmp(j->kind, "srt")) rc = bbsi_export_srt(j->snap, j->path);
    else if (!strcmp(j->kind, "ass")) { char rep[4096]; rc = bbsi_export_ass(j->snap, t, 1080, 1920, j->path, rep, sizeof rep);
        char rp[1200]; snprintf(rp, sizeof rp, "%s.unsupported.txt", j->path); bb_write_file_atomic(rp, rep, strlen(rep)); }
#ifdef BBSI_HAVE_VIDEO
    else if (!strcmp(j->kind, "mp4") && j->media[0]) {
        bbsi_renderer *r = bbsi_render_new(j->fonts, &e);   /* export renderer at full size; same code as the preview */
        if (r && !bbsi_render_prepare(r, j->snap, t, 1080, 1920, &e)) {
            bbsi_export_opts o; memset(&o, 0, sizeof o); o.w = 1080; o.h = 1920; o.fps_num = 30; o.fps_den = 1; o.bitrate_kbps = 6000;
            o.cancel_cb = exp_cancelled; o.progress = exp_prog; o.user = j; o.mask = j->mask; o.mask_w = j->mw; o.mask_h = j->mh;
            rc = bbsi_export_mp4(j->media, r, j->path, &o, &j->st, &e);
        } else rc = BBSI_EIO;
        bbsi_render_free(r);
    }
#endif
    else { rc = BBSI_ECAP; bbsi_seterr(&e, rc, "no video to export"); }
    snprintf(j->msg, sizeof j->msg, "%s %s: %s %s%s%s", j->kind, j->path, rc == 0 ? "OK" : rc == BBSI_ECANCEL ? "CANCELLED" : "FAILED", rc ? e.msg : "",
             !rc && !strcmp(j->kind, "mp4") ? " audio=" : "", !rc && !strcmp(j->kind, "mp4") ? j->st.audio : "");
    j->rc = rc; bbsi_tpl_free(t);
    bb_mutex_lock(j->mx); j->done = 1; bb_mutex_unlock(j->mx);
}
static void start_export(lab *L, const char *kind, const char *path) {
    if (L->exp_busy || !L->doc || !L->tpl || !L->tpl_path[0]) return;
    bbsi_err e = {0}; exp_job *j = (exp_job *)calloc(1, sizeof *j); j->mx = L->mx;
    j->snap = bbsi_doc_clone(L->doc, &e); if (!j->snap) { snprintf(L->exp_msg, sizeof L->exp_msg, "snapshot failed: %s", e.msg); free(j); return; }
    snprintf(j->tpl_path, sizeof j->tpl_path, "%s", L->tpl_path); j->params = bbsi_tpl_params_json(L->tpl);
    snprintf(j->kind, sizeof j->kind, "%s", kind); snprintf(j->path, sizeof j->path, "%s", path);
    snprintf(j->media, sizeof j->media, "%s", L->vid ? L->media : ""); snprintf(j->fonts, sizeof j->fonts, "%s", L->fonts);
    if (L->mask_on && L->mask) { j->mw = L->mw; j->mh = L->mh; j->mask = (uint8_t *)malloc((size_t)L->mw * L->mh); memcpy(j->mask, L->mask, (size_t)L->mw * L->mh); }
    snprintf(L->exp_kind, sizeof L->exp_kind, "%s", kind); snprintf(L->exp_path, sizeof L->exp_path, "%s", path);
    L->exp_done = 0; L->exp_total = 0; L->exp_msg[0] = 0; L->exp_job = j; L->exp_busy = 1;
    L->exp_th = bb_thread_start(exp_main, j);
    if (!L->exp_th) { bbsi_doc_free(j->snap); free(j->params); free(j->mask); free(j); L->exp_job = NULL; L->exp_busy = 0; snprintf(L->exp_msg, sizeof L->exp_msg, "could not start the export worker"); }
}
static void cancel_export(lab *L) { if (L->exp_job) { bb_mutex_lock(L->mx); L->exp_job->cancel = 1; bb_mutex_unlock(L->mx); } }
static void poll_export(lab *L) {
    exp_job *j = L->exp_job; if (!j) return;
    bb_mutex_lock(L->mx); int done = j->done; L->exp_done = j->prog_done; L->exp_total = j->prog_total; bb_mutex_unlock(L->mx);
    if (!done) return;
    bb_thread_join(L->exp_th); L->exp_th = NULL; L->exp_job = NULL; L->exp_busy = 0;
    snprintf(L->exp_msg, sizeof L->exp_msg, "%s", j->msg); L->exp_st = j->st;
    bbsi_doc_free(j->snap); free(j->params); free(j->mask); free(j);
}

/* ------------------------------------------------------------------ UI */
static void words_panel(lab *L) {
    cui_ctx *ui = L->ui; bbsi_doc *d = L->doc;
    cui_heading(ui, T(L, S_WORDS), 5);
    if (!d) return;
    static const cui_table_column cols[] = {{"id", CUI_PX(70)}, {"word"}, {"start", CUI_PX(56)}, {"end", CUI_PX(56)}, {"sem", CUI_PX(48)}, {"conf", CUI_PX(48)}, {"hl", CUI_PX(36)}};
    cui_table(ui, "words", cols, 7, .compact = true, .selectable = true, .height = CUI_PX(330)) {
        for (int i = 0; i < d->nw && i < 2000; i++) {
            bbsi_word *w = &d->w[i];
            if (cui_table_row(ui, i == L->sel_word)) { L->sel_word = i; snprintf(L->edit_buf, sizeof L->edit_buf, "%s", w->text); L->t_us = w->start_us; }
            cui_table_cell_text(ui, w->id); cui_table_cell_text(ui, w->deleted ? "(deleted)" : w->text);
            cui_table_cell_textf(ui, "%.2f", w->start_us / 1e6); cui_table_cell_textf(ui, "%.2f", w->end_us / 1e6);
            if (w->semantic >= 0) cui_table_cell_textf(ui, "%.2f", w->semantic); else cui_table_cell_text(ui, "—");
            if (w->asr_conf >= 0) cui_table_cell_textf(ui, "%.2f", w->asr_conf); else cui_table_cell_text(ui, "—");
            cui_table_cell_text(ui, w->ov_highlight >= 0 ? (w->ov_highlight ? "●*" : "○*") : (w->highlight ? "●" : ""));
        }
    }
    if (L->sel_word >= 0 && L->sel_word < d->nw) {
        bbsi_word *w = &d->w[L->sel_word]; bbsi_err e = {0}; int rc = -1;
        cui_textf(ui, "%s  orig: %s  origin: %s", w->id, w->orig[0] ? w->orig : "—", w->origin);
        cui_input(ui, "edit", L->edit_buf, sizeof L->edit_buf, .width = CUI_FILL);
        cui_row(ui, .gap = 6, .wrap = true) {
            char id[16]; snprintf(id, sizeof id, "%s", w->id);
            if (cui_button(ui, T(L, S_REPLACE), .size = CUI_SIZE_SM)) rc = bbsi_doc_replace(d, id, L->edit_buf, &e);
            if (cui_button(ui, T(L, S_INSERT), .size = CUI_SIZE_SM)) { char nid[16]; rc = bbsi_doc_insert_after(d, id, L->edit_buf, nid, &e); }
            if (cui_button(ui, T(L, S_DELETE), .size = CUI_SIZE_SM)) rc = w->deleted ? bbsi_doc_restore(d, id, &e) : bbsi_doc_delete(d, id, &e);
            if (cui_button(ui, T(L, S_SPLIT), .size = CUI_SIZE_SM)) {
                char b[256]; snprintf(b, sizeof b, "%s", L->edit_buf); char *p = strchr(b, '+');
                if (p) { *p = 0; const char *parts[2] = {b, p + 1}; rc = bbsi_doc_split(d, id, parts, 2, &e); } else { rc = 1; bbsi_seterr(&e, 1, "type the two parts separated by +"); }
            }
            if (cui_button(ui, T(L, S_JOIN), .size = CUI_SIZE_SM)) { int j = L->sel_word + 1; while (j < d->nw && d->w[j].deleted) j++; if (j < d->nw) rc = bbsi_doc_join(d, id, d->w[j].id, &e); }
        }
        cui_row(ui, .gap = 6) {
            char id[16]; snprintf(id, sizeof id, "%s", w->id);
            if (cui_button(ui, T(L, S_HL_ON), .size = CUI_SIZE_SM)) rc = bbsi_doc_set_highlight(d, id, 1, &e);
            if (cui_button(ui, T(L, S_HL_OFF), .size = CUI_SIZE_SM)) rc = bbsi_doc_set_highlight(d, id, 0, &e);
            if (cui_button(ui, T(L, S_HL_AUTO), .size = CUI_SIZE_SM)) rc = bbsi_doc_set_highlight(d, id, -1, &e);
        }
        if (rc == 0) L->dirty_layout = 1; else if (rc > 0) snprintf(L->status, sizeof L->status, "%s", e.msg);
    }
}
static void templates_panel(lab *L) {
    cui_ctx *ui = L->ui;
    cui_heading(ui, T(L, S_TEMPLATES), 5);
    if (cui_search(ui, "tsearch", L->search, sizeof L->search, .placeholder = T(L, S_SEARCH), .width = CUI_FILL) & CUI_CHANGED) refresh_catalog(L);
    if (cui_button(ui, L->fa ? "به‌روزرسانی فهرست" : "Refresh catalog", .size = CUI_SIZE_SM)) { refresh_catalog(L); set_status(L, "catalog refreshed%s", ""); }
    static const char *cats[] = {"(all)", "viral", "word-pop", "semantic", "karaoke", "education", "cinematic", "editorial", "podcast", "product", "kinetic", "pastel", "pill",
                                 "outline", "stacking", "qa", "layered", "depth", "minimal", "community"};
    int prev = L->sel_cat; cui_select(ui, "tcat", cats, 20, &L->sel_cat, .width = CUI_FILL); if (prev != L->sel_cat) refresh_catalog(L);
    cui_column(ui, .gap = 2, .height = CUI_PX(210), .scroll_y = true, .width = CUI_FILL) {
        for (int k = 0; k < L->nidx; k++) {
            const bbsi_cat_entry *x = bbsi_cat_get(L->cat, L->idx[k]); char line[512];
            snprintf(line, sizeof line, "%s%s  %s  v%s  %.0f KB%s%s", x->favorite ? "★ " : "", L->fa ? x->name_fa : x->name_en, x->category, x->version, x->bytes / 1024.0,
                     x->installed ? (x->active ? "  [active]" : "  [installed]") : "", x->compatible ? "" : "  [incompatible]");
            cui_push_id_int(ui, k);
            cui_row(ui, .gap = 4, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
                cui_text(ui, line); cui_spacer(ui);
                bbsi_err e = {0};
                if (!x->installed && cui_button(ui, T(L, S_INSTALL), .size = CUI_SIZE_SM, .disabled = !x->compatible)) {
                    if (bbsi_cat_install(L->cat, x->id, x->version, &e)) snprintf(L->status, sizeof L->status, "%s", e.msg); else { refresh_catalog(L); use_installed(L, x->id, x->version); } }
                else if (x->installed && cui_button(ui, T(L, S_ACTIVATE), .size = CUI_SIZE_SM)) {
                    if (bbsi_cat_activate(L->cat, x->id, x->version, &e)) snprintf(L->status, sizeof L->status, "%s", e.msg); else { refresh_catalog(L); use_installed(L, x->id, x->version); } }
                if (cui_icon_button(ui, x->favorite ? CUI_ICON_STAR : CUI_ICON_STAR, .size = CUI_SIZE_SM)) { bbsi_cat_favorite(L->cat, x->id, !x->favorite, &e); refresh_catalog(L); }
            }
            cui_pop_id(ui);
        }
    }
    if (cui_button(ui, T(L, S_IMPORT_PKG), .size = CUI_SIZE_SM) && L->app) {
        char p[1024]; bbsi_err e = {0};
        if (cui_app_file_dialog(L->app, &(cui_file_dialog_opts){.kind = CUI_FILE_FOLDER, .title = "Template package folder"}, p, sizeof p)) {
            if (bbsi_cat_import_dir(L->cat, p, &e)) snprintf(L->status, sizeof L->status, "%s", e.msg); else { refresh_catalog(L); snprintf(L->status, sizeof L->status, "imported %s", p); } }
    }
    if (L->tpl) {
        cui_heading(ui, T(L, S_PARAMS), 5);
        cui_textf(ui, "%s @ %s", bbsi_tpl_name(L->tpl, L->fa), bbsi_tpl_version(L->tpl));
        for (int i = 0; i < bbsi_tpl_param_count(L->tpl) && i < 16; i++) {
            const char *id, *ty, *le, *lf; double mn, mx; bbsi_tpl_param_info(L->tpl, i, &id, &ty, &le, &lf, &mn, &mx);
            cui_push_id_int(ui, 100 + i); bbsi_err e = {0};
            if (!strcmp(ty, "number")) {
                float f = (float)L->pnum[i];
                if (cui_slider(ui, L->fa ? lf : le, &f, (float)mn, (float)mx, .show_value = true, .format = "%.2f", .width = CUI_FILL)) {
                    char v[32]; snprintf(v, sizeof v, "%.3f", f); L->pnum[i] = f;
                    if (!bbsi_tpl_set_param(L->tpl, id, v, &e)) L->dirty_layout = 1; }
            } else if (!strcmp(ty, "color")) {
                if (cui_input(ui, "c", L->pstr[i], sizeof L->pstr[i], .label = L->fa ? lf : le, .width = CUI_PX(200)) & (CUI_SUBMITTED | CUI_BLURRED)) {
                    if (bbsi_tpl_set_param(L->tpl, id, L->pstr[i], &e)) snprintf(L->status, sizeof L->status, "%s", e.msg); else L->dirty_layout = 1; }
            }
            cui_pop_id(ui);
        }
    }
}
static void frame(lab *L) {
    cui_ctx *ui = L->ui;
    finish_analysis(L); poll_export(L); finish_transcribe(L);
    if (L->playing) {
        L->t_us = L->play_anchor_t + (int64_t)((bb_now() - L->play_anchor_wall) * 1e6);
        int64_t dur = L->vid ? L->vi.duration_us : (L->doc ? L->doc->duration_us : 0);
        if (L->t_us >= dur) { L->t_us = dur; L->playing = false; }
        int64_t next = grid(L, L->t_us) + 1000000 / 30;
        cui_request_wakeup(ui, (float)((next - L->t_us) / 1e6));
    }
    if (L->sem_busy || L->exp_busy || L->asr_busy) cui_request_wakeup(ui, 0.1f);
    update_preview(L);
    cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .bg = CUI_COLOR_BACKGROUND, .direction = L->fa ? CUI_DIRECTION_RTL : CUI_DIRECTION_LTR) {
        cui_row(ui, .pad = 8, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
            cui_heading(ui, T(L, S_TITLE), 4); cui_spacer(ui);
            if (cui_button(ui, T(L, S_LANG), .size = CUI_SIZE_SM)) { L->fa = !L->fa; bb_design_apply(&L->d, ui, L->fa ? BB_LANG_FA : BB_LANG_EN, L->dark); }
            if (cui_icon_button(ui, L->dark ? bb_icon("theme.light") : bb_icon("theme.dark"))) { L->dark = !L->dark; bb_design_apply(&L->d, ui, L->fa ? BB_LANG_FA : BB_LANG_EN, L->dark); }
        }
        cui_separator(ui);
        cui_row(ui, .pad = 8, .gap = 10, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_START) {
            /* left: media, semantic, templates */
            cui_column(ui, .gap = 6, .width = CUI_PX(400), .height = CUI_FILL, .scroll_y = true) {
                cui_row(ui, .gap = 6, .wrap = true) {
                    char p[1024];
                    if (cui_button(ui, T(L, S_OPEN_VIDEO), .icon = bb_icon("action.import"), .size = CUI_SIZE_SM) && L->app &&
                        cui_app_file_dialog(L->app, &(cui_file_dialog_opts){.kind = CUI_FILE_OPEN, .filter_name = "Video", .filter = "mp4;mov;mkv;webm;m4v"}, p, sizeof p)) open_video(L, p);
                    if (cui_button(ui, T(L, S_IMPORT_ASR), .size = CUI_SIZE_SM) && L->app &&
                        cui_app_file_dialog(L->app, &(cui_file_dialog_opts){.kind = CUI_FILE_OPEN, .filter_name = "JSON", .filter = "json"}, p, sizeof p)) import_asr(L, p);
                    bool have_asr = L->asr_dir[0] != 0;
                    if (cui_button(ui, T(L, S_TRANSCRIBE), .size = CUI_SIZE_SM, .disabled = !have_asr || !L->media[0] || L->asr_busy)) start_transcribe(L);
                    if (L->asr_busy) { cui_spinner(ui, 16); if (cui_button(ui, T(L, S_CANCEL), .size = CUI_SIZE_SM)) { bb_mutex_lock(L->mx); L->asr_job->cancel = 1; bb_mutex_unlock(L->mx); } }
                    if (cui_button(ui, T(L, S_SAVE), .size = CUI_SIZE_SM, .disabled = !L->doc) && L->app &&
                        cui_app_file_dialog(L->app, &(cui_file_dialog_opts){.kind = CUI_FILE_SAVE, .default_name = "project.bbcap.json", .filter_name = "Caption", .filter = "json"}, p, sizeof p)) {
                        bbsi_err e; if (bbsi_doc_save(L->doc, p, &e)) snprintf(L->status, sizeof L->status, "%s", e.msg); else set_status(L, "saved %s", p); }
                    if (cui_button(ui, T(L, S_LOAD), .size = CUI_SIZE_SM) && L->app &&
                        cui_app_file_dialog(L->app, &(cui_file_dialog_opts){.kind = CUI_FILE_OPEN, .filter_name = "Caption", .filter = "json"}, p, sizeof p)) {
                        bbsi_err e; bbsi_doc *d = bbsi_doc_load(p, &e); if (!d) snprintf(L->status, sizeof L->status, "%s", e.msg); else { set_doc(L, d); if (d->tpl_id[0]) use_installed(L, d->tpl_id, d->tpl_version); } }
                }
                cui_muted(ui, L->media[0] ? L->media : T(L, S_NO_MEDIA));
                cui_heading(ui, T(L, S_PROVIDER), 5);
                static const char *provs[] = {"Rules (built-in)", "Frequency (built-in)", "ShenavaSanj INT8 (optional pack)", "ShenavaSanj + rules"};
                cui_select(ui, "prov", provs, 4, &L->provider, .width = CUI_FILL);
                cui_row(ui, .gap = 6, .align = CUI_ALIGN_CENTER) {
                    if (cui_button(ui, T(L, S_ANALYZE), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM, .disabled = !L->doc || L->sem_busy)) start_analysis(L);
                    if (L->sem_busy) cui_spinner(ui, 16);
                    if (L->model && !L->sem_busy && cui_button(ui, L->fa ? "تخلیه‌ی مدل" : "Unload model", .size = CUI_SIZE_SM)) unload_model(L);
                }
                if (L->sem_msg[0]) cui_muted(ui, L->sem_msg);
                templates_panel(L);
            }
            /* centre: preview */
            cui_column(ui, .gap = 6, .width = CUI_PX(PW + 20), .height = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                if (L->have_tex) {
                    cui_image(ui, L->tex, .width = CUI_PX(PW), .height = CUI_PX(PH), .radius = 6);
                    cui_rect rc = cui_last_rect(ui);
                    if (cui_mouse_clicked(ui, CUI_MOUSE_LEFT) && L->doc) {
                        cui_vec2 m = cui_mouse_pos(ui);
                        if (m.x >= rc.x && m.y >= rc.y && m.x < rc.x + rc.w && m.y < rc.y + rc.h) {
                            int w = bbsi_render_hit(L->r_prev, grid(L, L->t_us), (m.x - rc.x) * PW / rc.w, (m.y - rc.y) * PH / rc.h);
                            if (w >= 0) { L->sel_word = w; snprintf(L->edit_buf, sizeof L->edit_buf, "%s", L->doc->w[w].text); }
                        }
                    }
                }
                float tsec = (float)(L->t_us / 1e6), dur = (float)((L->vid ? L->vi.duration_us : (L->doc ? L->doc->duration_us : 1000000)) / 1e6);
                if (cui_slider(ui, "t", &tsec, 0, dur > 0 ? dur : 1, .show_value = true, .format = "%.2f s", .width = CUI_PX(PW))) { L->t_us = (int64_t)(tsec * 1e6); L->playing = false; }
                cui_row(ui, .gap = 6) {
                    if (cui_button(ui, L->playing ? T(L, S_PAUSE) : T(L, S_PLAY), .icon = L->playing ? bb_icon("media.pause") : bb_icon("media.play"), .size = CUI_SIZE_SM)) {
                        L->playing = !L->playing; L->play_anchor_t = L->t_us; L->play_anchor_wall = bb_now(); }
                    bool m = L->mask_on; cui_checkbox(ui, T(L, S_MASK), &m, .disabled = L->mask == NULL); if (m != L->mask_on) { L->mask_on = m; L->shown_key = -1; }
                }
                float y = L->doc && L->doc->pos_y >= 0 ? (float)L->doc->pos_y : -0.01f;
                if (L->doc && cui_slider(ui, T(L, S_POSITION), &y, -0.01f, 0.95f, .show_value = true, .format = "%.2f", .width = CUI_PX(PW))) {
                    L->doc->pos_y = y < 0 ? -1 : y; L->doc->revision++; L->dirty_layout = 1; }
                cui_row(ui, .gap = 6, .wrap = true) {
                    const char *k[4] = {"txt", "srt", "ass", "mp4"};
                    for (int i = 0; i < 4; i++) {
                        char lbl[32]; snprintf(lbl, sizeof lbl, "%s %s", T(L, S_EXPORT), k[i]);
                        if (cui_button(ui, lbl, .size = CUI_SIZE_SM, .icon = bb_icon("action.export"), .disabled = L->exp_busy || !L->doc || !L->tpl) && L->app) {
                            char p[1024], dn[64]; snprintf(dn, sizeof dn, "captions.%s", k[i]);
                            if (cui_app_file_dialog(L->app, &(cui_file_dialog_opts){.kind = CUI_FILE_SAVE, .default_name = dn, .filter_name = k[i], .filter = k[i]}, p, sizeof p)) start_export(L, k[i], p);
                        }
                    }
                }
                if (L->exp_busy) cui_row(ui, .gap = 6, .align = CUI_ALIGN_CENTER) {
                    cui_progress(ui, L->exp_total > 0 ? (float)(L->exp_done / L->exp_total) : 0, .show_value = true);
                    if (cui_button(ui, T(L, S_CANCEL), .size = CUI_SIZE_SM)) cancel_export(L);
                }
                if (L->exp_msg[0]) cui_muted(ui, L->exp_msg);
                if (L->status[0]) cui_muted(ui, L->status);
            }
            /* right: words */
            cui_column(ui, .gap = 6, .width = CUI_FILL, .height = CUI_FILL, .scroll_y = true) { words_panel(L); }
        }
    }
}

static void lab_init(lab *L, cui_ctx *ui, const char *dir) {
    memset(L, 0, sizeof *L); L->ui = ui; L->sel_word = 0; L->shown_key = -1; L->mx = bb_mutex_new();
    snprintf(L->dir, sizeof L->dir, "%s", dir);
    bb_path_join(L->fonts, sizeof L->fonts, dir, "fonts"); bb_path_join(L->catsrc, sizeof L->catsrc, dir, "catalog");
    bb_path_join(L->catlib, sizeof L->catlib, dir, "templates"); bb_path_join(L->models, sizeof L->models, dir, "models/shenavasanj");
    bb_path_join(L->out_dir, sizeof L->out_dir, dir, "out"); bb_mkdirs(L->out_dir);
    const char *asr = getenv("BB_ASR_LAB_DIR"); if (asr) snprintf(L->asr_dir, sizeof L->asr_dir, "%s", asr);
    if (!bb_design_init(&L->d, ui, L->fonts)) fprintf(stderr, "design: %s\n", L->d.error);
    bb_design_apply(&L->d, ui, BB_LANG_EN, false);
    bbsi_err e; L->r_prev = bbsi_render_new(L->fonts, &e);
    L->cat = bbsi_cat_open(L->catsrc, L->catlib, &e); refresh_catalog(L);
    L->frame = (uint8_t *)malloc((size_t)PW * PH * 4); L->ov.w = PW; L->ov.h = PH; L->ov.stride = PW * 4; L->ov.rgba = (uint8_t *)malloc((size_t)PW * PH * 4);
    /* default template: first installed active one, else install the first catalog entry */
    char ids[64][96], vers[64][24]; int n = bbsi_cat_list_installed(L->cat, ids, vers, 64);
    if (n) use_installed(L, ids[0], ""); else if (bbsi_cat_count(L->cat)) { const bbsi_cat_entry *x = bbsi_cat_get(L->cat, 0); if (!bbsi_cat_install(L->cat, x->id, x->version, &e)) { refresh_catalog(L); use_installed(L, x->id, x->version); } }
    /* optional mask (subject segmentation output, PGM) next to the exe */
    char mp[1300]; bb_path_join(mp, sizeof mp, dir, "masks/preview_mask.pgm");
    if (bb_file_exists(mp)) { bbsi_err me = {0}; L->mask = bbsi_pgm_read(mp, &L->mw, &L->mh, &me); if (!L->mask) set_status(L, "mask rejected: %s", me.msg); }
}
static void lab_free(lab *L) {
    /* shutdown: cancel and join every worker before any object it could reference is freed */
    if (L->exp_job) { cancel_export(L); bb_thread_join(L->exp_th); bbsi_doc_free(L->exp_job->snap); free(L->exp_job->params); free(L->exp_job->mask); free(L->exp_job); L->exp_job = NULL; }
    if (L->asr_job) { bb_mutex_lock(L->mx); L->asr_job->cancel = 1; bb_mutex_unlock(L->mx); bb_thread_join(L->asr_th); free(L->asr_job); L->asr_job = NULL; }
    if (L->sem_job) { bb_thread_join(L->sem_th); if (L->sem_job->model) bbsi_sem_model_free(L->sem_job->model); bbsi_doc_free(L->sem_job->snap); free(L->sem_job); L->sem_job = NULL; }
#ifdef BBSI_HAVE_VIDEO
    if (L->vid) bbsi_video_close(L->vid);
#endif
    if (L->model) bbsi_sem_model_free(L->model);
    bbsi_render_free(L->r_prev); bbsi_tpl_free(L->tpl); bbsi_doc_free(L->doc); bbsi_cat_free(L->cat);
    free(L->frame); free(L->ov.rgba); free(L->mask); bb_mutex_free(L->mx);
}

/* ------------------------------------------------------------------ headless end-to-end */
static void step(lab *L, cui_sw_renderer *sw, int n, int busy_stat) {
    for (int i = 0; i < n; i++) {
        double f0 = bb_now(); cui_begin_frame(L->ui, 1.0f / 30); frame(L); cui_end_frame(L->ui);
        double ms = (bb_now() - f0) * 1000;
        if (busy_stat && (L->exp_busy || L->sem_busy)) { if (ms > L->max_frame_ms_busy) L->max_frame_ms_busy = ms; L->busy_frames++; }
        if (L->playing && ms > L->max_frame_ms_play) L->max_frame_ms_play = ms;
        (void)sw; bb_sleep_ms(5);
    }
}
static int shot(lab *L, cui_sw_renderer *sw, const char *out, const char *name) {
    int W = 1500, H = 940; unsigned char *px = (unsigned char *)malloc((size_t)W * H * 4);
    cui_sw_render(sw, cui_get_draw_data(L->ui), px, W, H, W * 4, CUI_SW_RGBA);
    char p[1300]; snprintf(p, sizeof p, "%s/%s", out, name); int ok = cui_write_png(p, px, W, H, W * 4); free(px); return ok;
}
/* JSON string escaping for the --auto report (Windows paths contain backslashes) */
static void json_esc(const char *in, char *out, size_t cap) {
    size_t n = 0;
    for (; *in && n + 7 < cap; in++) {
        unsigned char c = (unsigned char)*in;
        if (c == '"' || c == '\\') { out[n++] = '\\'; out[n++] = (char)c; }
        else if (c < 0x20) n += (size_t)snprintf(out + n, cap - n, "\\u%04x", c);
        else out[n++] = (char)c;
    }
    out[n] = 0;
}
static int auto_mode(const char *dir, int argc, char **argv) {
    const char *media = argv[2], *asr = argv[3], *out = argv[4]; bb_mkdirs(out);
    cui_sw_renderer *sw = cui_sw_create(); cui_ctx *ui = cui_create(&(cui_ctx_desc){.renderer = cui_sw_iface(sw)});
    cui_set_reduced_motion(ui, true); cui_set_viewport(ui, 1500, 940, 1);
    lab *L = (lab *)malloc(sizeof *L); lab_init(L, ui, dir);
    int fa = argc > 5 && !strcmp(argv[5], "--fa"); if (fa) { L->fa = true; bb_design_apply(&L->d, ui, BB_LANG_FA, false); }
    FILE *js = NULL; char jp[1300]; snprintf(jp, sizeof jp, "%s/lab_auto%s.json", out, fa ? "_fa" : ""); js = bb_fopen(jp, "wb");
    fprintf(js, "{\"steps\":[");
#define STEP(name, ok, ...) do { char _d[700], _j[1500]; snprintf(_d, sizeof _d, __VA_ARGS__); json_esc(_d, _j, sizeof _j); fprintf(js, "%s{\"step\":\"%s\",\"ok\":%s,\"detail\":\"%s\"}", nst++ ? "," : "", name, (ok) ? "true" : "false", _j); if (!(ok)) bad++; printf("%s %s %s\n", (ok) ? "OK  " : "FAIL", name, _d); } while (0)
    int nst = 0, bad = 0; bbsi_err e = {0};
    int rc = open_video(L, media); STEP("open_video", rc == 0, "%dx%d rot=%d vfr=%d", L->vi.w, L->vi.h, L->vi.rot, L->vi.vfr);
    rc = import_asr(L, asr); STEP("import_transcription", rc == 0 && L->doc, "%d words", L->doc ? L->doc->nw : 0);
    if (!L->doc) goto done;
    step(L, sw, 3, 0);
    STEP("catalog", bbsi_cat_count(L->cat) >= 18, "%d catalog entries, %d shown", bbsi_cat_count(L->cat), L->nidx);
    /* install + use a specific template through the catalog (as the Install button does) */
    /* BB_LAB_TEMPLATE=id[@version] selects the template (Template Factory: one published after this exe was built) */
    char tid[96] = "bb.product-price", tver[24] = ""; { const char *ev = getenv("BB_LAB_TEMPLATE"); if (ev && ev[0]) { snprintf(tid, sizeof tid, "%s", ev); char *at = strchr(tid, '@'); if (at) { *at = 0; snprintf(tver, sizeof tver, "%s", at + 1); } } }
    rc = bbsi_cat_refresh(L->cat, &e); refresh_catalog(L);
    STEP("catalog_refresh", rc == 0, "%d entries after refresh", bbsi_cat_count(L->cat));
    rc = bbsi_cat_install(L->cat, tid, tver, &e); refresh_catalog(L);
    if (!rc && tver[0]) rc = bbsi_cat_activate(L->cat, tid, tver, &e);
    rc |= use_installed(L, tid, tver);
    STEP("install_template", rc == 0 && L->tpl && !strcmp(bbsi_tpl_id(L->tpl), tid), "%s %s", L->status, rc ? e.msg : "");
    /* semantic analysis on the worker while the UI keeps drawing */
    L->provider = getenv("BB_LAB_MODEL") ? 2 : 0; start_analysis(L);
    double t0 = bb_now(); while (L->sem_busy && bb_now() - t0 < 300) step(L, sw, 1, 1);
    STEP("semantic_analysis", L->doc->sem_provider[0] != 0, "%s", L->sem_msg);
    /* model lifecycle: process memory with the model resident and after unload (only meaningful with the optional pack) */
    { uint64_t ws_loaded = 0, ws_unloaded = 0; bb_proc_memory(NULL, NULL, &ws_loaded, NULL); int had = L->model != NULL; unload_model(L); bb_proc_memory(NULL, NULL, &ws_unloaded, NULL);
      STEP("model_unload", !L->model, "model_loaded=%d ws_with_model=%llu ws_after_unload=%llu", had, (unsigned long long)ws_loaded, (unsigned long long)ws_unloaded);
      if (had) { start_analysis(L); t0 = bb_now(); while (L->sem_busy && bb_now() - t0 < 300) step(L, sw, 1, 1); STEP("model_reload_after_unload", L->model != NULL, "%s", L->sem_msg); } }
    /* concurrency: the live document is edited while an analysis job runs on its snapshot -> edited word reported stale */
    { start_analysis(L); char eid[16]; snprintf(eid, sizeof eid, "%s", L->doc->w[1].id);
      int er = bbsi_doc_replace(L->doc, eid, "تغییر", &e); L->dirty_layout = 1;
      t0 = bb_now(); while (L->sem_busy && bb_now() - t0 < 300) step(L, sw, 1, 1);
      int k1 = bbsi_doc_find(L->doc, eid);
      STEP("edit_during_analysis", er == 0 && k1 >= 0 && L->doc->w[k1].semantic < 0 && !strcmp(L->doc->w[k1].text, "تغییر"), "%s", L->sem_msg);
      start_analysis(L); t0 = bb_now(); while (L->sem_busy && bb_now() - t0 < 300) step(L, sw, 1, 1);
      STEP("reanalyse_after_edit", L->doc->w[k1].semantic >= 0, "%s", L->sem_msg); }
    /* edits + manual highlight override */
    int wi = L->doc->nw > 3 ? 3 : 0; char id[16]; snprintf(id, sizeof id, "%s", L->doc->w[wi].id);
    int64_t s0 = L->doc->w[wi].start_us;
    rc = bbsi_doc_replace(L->doc, id, "ویرایش‌شده", &e); rc |= bbsi_doc_set_highlight(L->doc, id, 1, &e); L->dirty_layout = 1;
    STEP("edit_word", rc == 0 && L->doc->w[wi].start_us == s0, "%s now '%s', timing unchanged", id, L->doc->w[wi].text);
    /* parameter customisation */
    { const char *pid = NULL, *pty = NULL; for (int i = 0; i < bbsi_tpl_param_count(L->tpl); i++) { const char *id, *ty; bbsi_tpl_param_info(L->tpl, i, &id, &ty, NULL, NULL, NULL, NULL); if (!strcmp(ty, "color")) { pid = id; pty = ty; break; } }
      rc = pid ? bbsi_tpl_set_param(L->tpl, pid, "#FF9F0A", &e) : -1; (void)pty; sync_params_ui(L); L->dirty_layout = 1;
      char pv[64] = ""; if (pid) bbsi_tpl_get_param(L->tpl, pid, pv, sizeof pv);
      STEP("customise_param", rc == 0 && !strcmp(pv, "#FF9F0A"), "%s=%s %s", pid ? pid : "(no colour parameter)", pv, e.msg); }
    L->doc->pos_y = 0.55; L->doc->revision++; L->dirty_layout = 1;
    L->t_us = L->doc->w[wi].start_us + 30000; step(L, sw, 3, 0);
    STEP("screenshot_edit", shot(L, sw, out, fa ? "lab_fa.png" : "lab_en.png"), "%s", fa ? "lab_fa.png" : "lab_en.png");
    /* playback: measure UI frame cost while playing */
    L->t_us = 0; L->playing = true; L->play_anchor_t = 0; L->play_anchor_wall = bb_now();
    t0 = bb_now(); int pf = 0; while (bb_now() - t0 < 3.0) { step(L, sw, 1, 0); pf++; }
    L->playing = false;
    STEP("playback", pf > 10, "%d UI frames in 3 s of playback, max frame %.1f ms (preview %dx%d)", pf, L->max_frame_ms_play, PW, PH);
    /* save / reload */
    char pp[1300]; snprintf(pp, sizeof pp, "%s/project.bbcap.json", out);
    rc = bbsi_doc_save(L->doc, pp, &e); bbsi_doc *d2 = bbsi_doc_load(pp, &e);
    char *a = bbsi_doc_serialize(L->doc), *b = d2 ? bbsi_doc_serialize(d2) : NULL;
    STEP("save_reload", rc == 0 && b && !strcmp(a, b), "%s", pp); free(a); free(b);
    if (d2) { set_doc(L, d2); rc = use_installed(L, L->doc->tpl_id, L->doc->tpl_version); STEP("reload_pinned_template", rc == 0, "%s@%s", L->doc->tpl_id, L->doc->tpl_version); }
    /* exports (worker) */
    const char *kinds[] = {"srt", "ass", "txt", "mp4"};
    for (int k = 0; k < 4; k++) {
        char p[1300]; snprintf(p, sizeof p, "%s/lab_export.%s", out, kinds[k]);
        start_export(L, kinds[k], p); t0 = bb_now(); while (L->exp_busy && bb_now() - t0 < 900) step(L, sw, 1, 1);
        STEP(kinds[k], bb_file_exists(p) && strstr(L->exp_msg, "OK"), "%s", L->exp_msg);
    }
    /* source switching while busy: open another video and edit the document while an MP4 export runs; the export
     * works on its snapshot (doc clone + media path + template path/params) and must still succeed */
    { char p[1300], alt[1300]; snprintf(p, sizeof p, "%s/lab_export_switch.mp4", out); bb_path_join(alt, sizeof alt, dir, "example/fx_noaudio.mp4");
      char keep[1100]; snprintf(keep, sizeof keep, "%s", L->media);
      start_export(L, "mp4", p); step(L, sw, 2, 1);
      int sw_ok = bb_file_exists(alt) ? open_video(L, alt) == 0 : 0;
      bbsi_doc_delete(L->doc, L->doc->w[0].id, &e); L->dirty_layout = 1; 
      t0 = bb_now(); while (L->exp_busy && bb_now() - t0 < 900) step(L, sw, 1, 1);
      STEP("switch_media_during_export", sw_ok && strstr(L->exp_msg, "OK") != NULL, "%s (switched to %s)", L->exp_msg, alt);
      bbsi_doc_restore(L->doc, L->doc->w[0].id, &e); open_video(L, keep); }
    /* cancellation */
    { char p[1300]; snprintf(p, sizeof p, "%s/lab_cancel.mp4", out); start_export(L, "mp4", p); t0 = bb_now();
      while (L->exp_busy && L->exp_done < 0.5 && bb_now() - t0 < 120) step(L, sw, 1, 1);
      double tc = bb_now(); cancel_export(L); while (L->exp_busy && bb_now() - t0 < 300) step(L, sw, 1, 1);
      char part[1400]; snprintf(part, sizeof part, "%s.partial.mp4", p);
      STEP("export_cancel", strstr(L->exp_msg, "CANCELLED") && !bb_file_exists(p) && !bb_file_exists(part), "%s; cancel latency %.0f ms", L->exp_msg, (bb_now() - tc) * 1000); }
    step(L, sw, 3, 0);
    shot(L, sw, out, fa ? "lab_fa_end.png" : "lab_en_end.png");
done:;
    uint64_t ws, pv; bb_proc_memory(&ws, &pv, NULL, NULL);
    fprintf(js, "],\"failures\":%d,\"max_ui_frame_ms_while_worker\":%.2f,\"busy_frames\":%d,\"max_ui_frame_ms_playing\":%.2f,\"peak_ws\":%llu,\"peak_private\":%llu,"
                "\"export_frames\":%d,\"export_s\":%.2f,\"export_render_ms\":%.0f,\"export_encode_ms\":%.0f,\"encoder\":\"%s\"}\n",
            bad, L->max_frame_ms_busy, L->busy_frames, L->max_frame_ms_play, (unsigned long long)ws, (unsigned long long)pv,
            L->exp_st.frames, L->exp_st.seconds, L->exp_st.render_ms, L->exp_st.encode_ms, L->exp_st.encoder);
    fclose(js);
    lab_free(L); free(L); cui_destroy(ui); cui_sw_destroy(sw);
    return bad;
}

int main(int argc, char **argv) {
    const char *dir = bb_exe_dir();
    if (argc > 4 && !strcmp(argv[1], "--auto")) return auto_mode(dir, argc, argv);
    cui_app *app = cui_app_create(&(cui_app_desc){.title = "Blueberry Subtitle Lab — Phase 01R-D", .width = 1500, .height = 940, .min_width = 1200, .min_height = 720});
    if (!app) return 1;
    lab *L = (lab *)malloc(sizeof *L); lab_init(L, cui_app_ui(app), dir); L->app = app;
    while (cui_app_frame(app)) frame(L);
    lab_free(L); free(L); cui_app_destroy(app);
    return 0;
}
