/* Blueberry ASR Lab - Phase 01R-A (minimal functional CUI tool, NOT a production UI).
 *
 * One window: open local audio/video, pick an installed model pack, see engine/model version and size, download or
 * import missing packs, verify/remove them, run one model or compare several sequentially, watch progress, cancel,
 * read the Persian text, word and segment timestamps, processing time, RTF and peak memory, paste a reference
 * transcript to get WER/CER, compare transcripts side by side, export TXT / SRT / JSON.
 * Inference runs on worker threads through bb_asr.h (bb_asr_job_*): the UI thread only polls.
 *
 *   bb_asr_lab                                   interactive
 *   bb_asr_lab --auto MEDIA REF.txt OUT_DIR PKG[,PKG...]
 *       headless (software renderer): opens MEDIA, compares the packages sequentially through the same UI state
 *       machine, exports TXT/SRT/JSON per package, writes lab_*.png screenshots and lab_auto.json (incl. the longest
 *       UI frame while inference ran, as evidence the UI thread is not blocked).
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include <cui/cui.h>
#include <cui/cui_app.h>
#include <cui/cui_render.h>
#include <cui/cui_icons.h>
#include "../src/ui/bb_design.h"
#include "../include/bb_asr.h"
#include "../src/bb_audio.h"
#include "../src/bb_export.h"
#include "../src/bb_pack.h"
#include "../src/bb_platform.h"
#include "../src/bb_text.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAXP 32
#define MAXRUN 16

typedef enum { S_TITLE, S_LANG, S_OPEN, S_MEDIA_NONE, S_MODEL, S_RUN, S_COMPARE, S_CANCEL, S_PACKS, S_DOWNLOAD, S_IMPORT,
               S_VERIFY, S_REMOVE, S_UNLOAD, S_REF, S_TEXT, S_WORDS, S_SEGS, S_EXPORT_TXT, S_EXPORT_SRT, S_EXPORT_JSON,
               S_THREADS, S_BEAM, S_INSTALLED, S_NOT_INSTALLED, S_COMPARE_TITLE, S_NO_REF, S_COUNT } sid;
static const char *const EN[S_COUNT] = {"Blueberry ASR Lab (Phase 01R-A)", "فارسی", "Open audio/video", "No media opened",
    "Model", "Transcribe", "Compare selected", "Cancel", "Model packs", "Download", "Import folder…", "Verify", "Remove",
    "Unload", "Reference transcript (optional, enables WER/CER)", "Recognized text", "Words", "Segments", "Export TXT",
    "Export SRT", "Export JSON", "Threads", "Beam (0 = engine default)", "installed", "not installed", "Side-by-side comparison",
    "no reference: WER/CER not computed"};
static const char *const FA[S_COUNT] = {"آزمایشگاه ASR بلوبری (فاز 01R-A)", "English", "باز کردن صدا/ویدیو", "رسانه‌ای باز نشده",
    "مدل", "رونویسی", "مقایسهٔ انتخاب‌شده‌ها", "لغو", "بسته‌های مدل", "دریافت", "وارد کردن پوشه…", "بررسی", "حذف",
    "تخلیه", "متن مرجع (اختیاری، برای WER/CER)", "متن بازشناسی‌شده", "واژه‌ها", "بخش‌ها", "خروجی TXT", "خروجی SRT",
    "خروجی JSON", "رشته‌ها", "پرتو (۰ = پیش‌فرض موتور)", "نصب‌شده", "نصب‌نشده", "مقایسهٔ کنار هم", "بدون مرجع: WER/CER محاسبه نشد"};

typedef struct run {
    char pkg[128], engine[64], version[256], status[256];
    bb_asr_result res; int have;
    double load_s, infer_s, rtf; uint64_t peak_ws, peak_priv, pack_bytes;
    double wer, cer; int has_ref; bb_errs we;
} run;

typedef struct lab {
    cui_ctx *ui; cui_app *app; bb_design d; bool fa, dark;
    char dir[1024], engines[1100], packs[1100], catalog_path[1100], ffmpeg[1100], tmp[1100];
    bb_asr_runtime *rt; bb_pack_catalog *cat;
    char ids[MAXP][128]; const char *idp[MAXP]; int nids; int sel; bool checked[MAXP]; bool installed[MAXP];
    char labels[MAXP][256]; const char *labp[MAXP];
    /* media */
    char media[1024]; float *pcm; size_t n; char media_status[512];
    volatile int media_busy;
    /* runs */
    run runs[MAXRUN]; int nruns, show;
    char queue[MAXRUN][128]; int nq, qi;
    bb_asr_model *model; bb_asr_job *job; double job_t0;
    double threads, beam;
    char ref[16384];
    /* packs */
    volatile int pack_busy, pack_cancel; volatile uint64_t pack_done, pack_total; char pack_stage[32], pack_msg[512];
    char pack_op[16], pack_id[128], pack_src[1024];
    bb_thread *pack_th, *media_th;
    char status[512];
    double max_frame_ms_busy; int busy_frames;
} lab;
#define T(L, s) ((L)->fa ? FA[s] : EN[s])

static void refresh_packs(lab *L) {
    L->nids = 0;
    for (int i = 0; L->cat && i < bb_pack_catalog_count(L->cat) && L->nids < MAXP; i++) {
        const char *id = bb_pack_catalog_id(L->cat, i);
        snprintf(L->ids[L->nids], 128, "%s", id);
        bb_pack_installed in; char e[256];
        L->installed[L->nids] = bb_pack_get_installed(L->packs, id, &in, e, sizeof e) == 0;
        char eng[64], ver[32], lic[96]; uint64_t dl = 0, inst = 0;
        bb_pack_catalog_describe(L->cat, id, eng, sizeof eng, ver, sizeof ver, &dl, &inst, lic, sizeof lic);
        snprintf(L->labels[L->nids], 256, "%s [%s] %s %.1f MB%s", id, eng, ver, (L->installed[L->nids] ? in.installed_bytes : dl) / 1e6,
                 L->installed[L->nids] ? "" : " (download)");
        if (L->installed[L->nids]) bb_pack_installed_free(&in);
        L->idp[L->nids] = L->ids[L->nids]; L->labp[L->nids] = L->labels[L->nids];
        L->nids++;
    }
    if (L->sel >= L->nids) L->sel = 0;
}

/* ------------------------------------------------------------ background work */
static void pack_progress(void *u, const char *st, uint64_t d, uint64_t t) { lab *L = (lab *)u; snprintf(L->pack_stage, sizeof L->pack_stage, "%s", st); L->pack_done = d; L->pack_total = t; }
static void pack_main(void *u) {
    lab *L = (lab *)u; char err[1024] = {0}; int rc = 0;
    bb_pack_progress pr = {L, pack_progress, &L->pack_cancel};
    double t0 = bb_now();
    if (!strcmp(L->pack_op, "install")) rc = bb_pack_install(L->cat, L->pack_id, L->packs, &pr, err, sizeof err);
    else if (!strcmp(L->pack_op, "import")) rc = bb_pack_import(L->cat, L->pack_id, L->pack_src, L->packs, &pr, err, sizeof err);
    else if (!strcmp(L->pack_op, "verify")) rc = bb_pack_verify(L->packs, L->pack_id, err, sizeof err);
    else if (!strcmp(L->pack_op, "remove")) rc = bb_pack_remove(L->packs, L->pack_id, err, sizeof err);
    snprintf(L->pack_msg, sizeof L->pack_msg, "%s %s: %s %s (%.1f s)", L->pack_op, L->pack_id, rc == 0 ? "OK" : (rc == 1 ? "CANCELLED/CHANGED" : "FAILED"), err, bb_now() - t0);
    L->pack_busy = 2; /* finished, UI thread joins */
}
static void start_pack(lab *L, const char *op, const char *id, const char *src) {
    if (L->pack_busy) return;
    snprintf(L->pack_op, sizeof L->pack_op, "%s", op); snprintf(L->pack_id, sizeof L->pack_id, "%s", id);
    snprintf(L->pack_src, sizeof L->pack_src, "%s", src ? src : "");
    L->pack_cancel = 0; L->pack_done = L->pack_total = 0; L->pack_stage[0] = 0; L->pack_busy = 1;
    L->pack_th = bb_thread_start(pack_main, L);
}

static void media_main(void *u) {
    lab *L = (lab *)u; char err[1024] = {0}; float *p = NULL; size_t n = 0;
    double t0 = bb_now();
    int rc = bb_audio_load16k(L->media, L->ffmpeg, L->tmp, &p, &n, err, sizeof err);
    if (rc) snprintf(L->media_status, sizeof L->media_status, "%s", err);
    else { free(L->pcm); L->pcm = p; L->n = n; snprintf(L->media_status, sizeof L->media_status, "%.2f s of audio (16 kHz mono), decoded in %.2f s", n / 16000.0, bb_now() - t0); }
    L->media_busy = 2;
}
static void open_media(lab *L, const char *path) {
    if (L->media_busy) return;
    snprintf(L->media, sizeof L->media, "%s", path);
    snprintf(L->media_status, sizeof L->media_status, "decoding…");
    L->media_busy = 1; L->media_th = bb_thread_start(media_main, L);
}

static void score(lab *L, run *r) {
    r->has_ref = L->ref[0] != 0;
    if (!r->has_ref || !r->have) return;
    char *h = bb_asr_result_text(&r->res);
    size_t cap = strlen(L->ref) * 4 + strlen(h) * 4 + 64;
    char *a = (char *)malloc(cap), *b = (char *)malloc(cap);
    bb_norm_fa(L->ref, a, cap, BB_NORM_ITN); bb_norm_fa(h, b, cap, BB_NORM_ITN);
    bb_errs c; bb_wer(a, b, &r->we); r->wer = bb_errs_rate(&r->we);
    r->cer = bb_cer(a, b, &c) == 0 ? bb_errs_rate(&c) : -1;
    free(a); free(b); free(h);
}

/* run the next queued package: unload the previous model, load this one, start an async job */
static void next_in_queue(lab *L) {
    if (L->model) { bb_asr_model_unload(L->model); L->model = NULL; }
    if (L->qi >= L->nq || !L->pcm) { L->nq = L->qi = 0; return; }
    if (L->nruns >= MAXRUN) L->nruns = 0;
    run *r = &L->runs[L->nruns]; memset(r, 0, sizeof *r);
    snprintf(r->pkg, sizeof r->pkg, "%s", L->queue[L->qi++]);
    bb_asr_error e;
    L->model = bb_asr_model_load(L->rt, r->pkg, &e);
    if (!L->model) { snprintf(r->status, sizeof r->status, "load failed: %s", e.message); L->show = L->nruns++; next_in_queue(L); return; }
    r->load_s = bb_asr_model_load_seconds(L->model);
    const bb_asr_engine_info *ei = bb_asr_model_engine(L->model);
    snprintf(r->engine, sizeof r->engine, "%s", ei->id); snprintf(r->version, sizeof r->version, "%s", ei->version);
    bb_pack_installed in; char pe[256];
    if (!bb_pack_get_installed(L->packs, r->pkg, &in, pe, sizeof pe)) { r->pack_bytes = in.installed_bytes; bb_pack_installed_free(&in); }
    bb_asr_opts o = {"fa", (int)L->beam, (int)L->threads};
    L->job = bb_asr_job_start(L->model, L->pcm, L->n, &o, &e);
    L->job_t0 = bb_now();
    snprintf(r->status, sizeof r->status, "running");
    L->show = L->nruns++;
}
static void poll_job(lab *L) {
    if (!L->job) return;
    if (!bb_asr_job_poll(L->job, NULL, NULL)) return;
    run *r = &L->runs[L->show];
    bb_asr_error e;
    int rc = bb_asr_job_finish(L->job, &r->res, &e); L->job = NULL;
    r->have = rc == BB_ASR_OK;
    r->infer_s = r->res.infer_s; r->rtf = r->res.audio_s > 0 ? r->res.infer_s / r->res.audio_s : 0;
    bb_proc_memory(&r->peak_ws, &r->peak_priv, NULL, NULL);
    snprintf(r->status, sizeof r->status, "%s", rc == BB_ASR_OK ? "done" : (rc == BB_ASR_CANCELLED ? "cancelled" : e.message));
    score(L, r);
    next_in_queue(L);
}
static void start_runs(lab *L, int compare) {
    if (L->job || !L->pcm) return;
    L->nq = L->qi = 0;
    for (int i = 0; i < L->nids; i++)
        if (L->installed[i] && (compare ? L->checked[i] : i == L->sel)) snprintf(L->queue[L->nq++], 128, "%s", L->ids[i]);
    next_in_queue(L);
}

static void export_run(lab *L, run *r, const char *kind, const char *path) {
    char metrics[512];
    if (r->has_ref) snprintf(metrics, sizeof metrics, "{\"wer_norm_itn\":%.4f,\"cer_norm_itn\":%.4f,\"sub\":%d,\"del\":%d,\"ins\":%d,\"ref_words\":%d,\"load_s\":%.3f,\"peak_working_set\":%llu}",
                             r->wer, r->cer, r->we.sub, r->we.del, r->we.ins, r->we.ref, r->load_s, (unsigned long long)r->peak_ws);
    else snprintf(metrics, sizeof metrics, "{\"wer\":null,\"reason\":\"no reference supplied\",\"load_s\":%.3f,\"peak_working_set\":%llu}", r->load_s, (unsigned long long)r->peak_ws);
    int rc = !strcmp(kind, "txt") ? bb_export_txt(&r->res, path) : !strcmp(kind, "srt") ? bb_export_srt(&r->res, path, 42, 6.0) : bb_export_json(&r->res, path, metrics);
    snprintf(L->status, sizeof L->status, "%s %s", rc ? "FAILED to write" : "Wrote", path);
}

/* ------------------------------------------------------------ UI */
static void frame(lab *L) {
    cui_ctx *ui = L->ui;
    if (L->pack_busy == 2) { bb_thread_join(L->pack_th); L->pack_th = NULL; L->pack_busy = 0; refresh_packs(L); }
    if (L->media_busy == 2) { bb_thread_join(L->media_th); L->media_th = NULL; L->media_busy = 0; }
    poll_job(L);
    if (L->job || L->pack_busy || L->media_busy) cui_request_wakeup(ui, 0.1f);
    run *cur = L->nruns ? &L->runs[L->show] : NULL;
    cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .bg = CUI_COLOR_BACKGROUND, .direction = L->fa ? CUI_DIRECTION_RTL : CUI_DIRECTION_LTR) {
        cui_row(ui, .pad = 10, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
            cui_heading(ui, T(L, S_TITLE), 4);
            cui_spacer(ui);
            if (cui_button(ui, T(L, S_LANG), .size = CUI_SIZE_SM)) { L->fa = !L->fa; bb_design_apply(&L->d, ui, L->fa ? BB_LANG_FA : BB_LANG_EN, L->dark); }
            if (cui_icon_button(ui, L->dark ? bb_icon("theme.light") : bb_icon("theme.dark"))) { L->dark = !L->dark; bb_design_apply(&L->d, ui, L->fa ? BB_LANG_FA : BB_LANG_EN, L->dark); }
        }
        cui_separator(ui);
        cui_row(ui, .pad = 10, .gap = 12, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_START) {
            /* left: media + packs + run */
            cui_column(ui, .gap = 8, .width = CUI_PX(470), .height = CUI_FILL, .scroll_y = true) {
                cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
                    if (cui_button(ui, T(L, S_OPEN), .icon = bb_icon("action.import"), .disabled = L->media_busy != 0) && L->app) {
                        char p[1024];
                        if (cui_app_file_dialog(L->app, &(cui_file_dialog_opts){.kind = CUI_FILE_OPEN, .filter_name = "Audio/Video", .filter = "wav;mp3;m4a;aac;ogg;opus;flac;mp4;mov;mkv;webm"}, p, sizeof p)) open_media(L, p);
                    }
                }
                cui_muted(ui, L->media[0] ? L->media : T(L, S_MEDIA_NONE));
                if (L->media_status[0]) cui_muted(ui, L->media_status);
                cui_heading(ui, T(L, S_PACKS), 5);
                cui_select(ui, "model", L->labp, L->nids, &L->sel, .label = T(L, S_MODEL), .width = CUI_FILL);
                if (L->nids) {
                    char eng[64] = "", ver[32] = "", lic[96] = ""; uint64_t dl = 0, inst = 0;
                    bb_pack_catalog_describe(L->cat, L->ids[L->sel], eng, sizeof eng, ver, sizeof ver, &dl, &inst, lic, sizeof lic);
                    bb_asr_engine_info ei; int have_engine = bb_asr_engine_find(L->rt, eng, &ei) == 0;
                    cui_textf(ui, "engine: %s  %s", eng, have_engine ? ei.version : "(engine plugin not present)");
                    cui_textf(ui, "pack %s: download %.1f MB, installed %.1f MB, %s", ver, dl / 1e6, inst / 1e6, L->installed[L->sel] ? T(L, S_INSTALLED) : T(L, S_NOT_INSTALLED));
                    cui_muted(ui, lic);
                    cui_row(ui, .gap = 6, .wrap = true) {
                        if (cui_button(ui, T(L, S_DOWNLOAD), .size = CUI_SIZE_SM, .disabled = L->pack_busy != 0)) start_pack(L, "install", L->ids[L->sel], NULL);
                        if (cui_button(ui, T(L, S_IMPORT), .size = CUI_SIZE_SM, .disabled = L->pack_busy != 0) && L->app) {
                            char p[1024];
                            if (cui_app_file_dialog(L->app, &(cui_file_dialog_opts){.kind = CUI_FILE_FOLDER, .title = "Folder with the package files"}, p, sizeof p)) start_pack(L, "import", L->ids[L->sel], p);
                        }
                        if (cui_button(ui, T(L, S_VERIFY), .size = CUI_SIZE_SM, .disabled = L->pack_busy != 0 || !L->installed[L->sel])) start_pack(L, "verify", L->ids[L->sel], NULL);
                        if (cui_button(ui, T(L, S_REMOVE), .size = CUI_SIZE_SM, .disabled = L->pack_busy != 0 || !L->installed[L->sel] || L->job != NULL)) start_pack(L, "remove", L->ids[L->sel], NULL);
                    }
                }
                if (L->pack_busy) cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
                    cui_progress(ui, L->pack_total ? (float)L->pack_done / (float)L->pack_total : 0, .label = L->pack_stage, .show_value = true);
                    if (cui_button(ui, T(L, S_CANCEL), .size = CUI_SIZE_SM)) L->pack_cancel = 1;
                }
                if (L->pack_msg[0]) cui_muted(ui, L->pack_msg);
                for (int i = 0; i < L->nids; i++) if (L->installed[i]) { cui_push_id_int(ui, i); cui_checkbox(ui, L->ids[i], &L->checked[i]); cui_pop_id(ui); }
                cui_row(ui, .gap = 8, .wrap = true) {
                    cui_number(ui, "thr", &L->threads, 1, 16, .label = T(L, S_THREADS), .width = CUI_PX(140));
                    cui_number(ui, "beam", &L->beam, 0, 8, .label = T(L, S_BEAM), .width = CUI_PX(180));
                }
                cui_row(ui, .gap = 8, .wrap = true) {
                    bool can = L->pcm && !L->job && !L->media_busy;
                    if (cui_button(ui, T(L, S_RUN), .variant = CUI_BUTTON_PRIMARY, .icon = bb_icon("mic"), .disabled = !can || !L->installed[L->sel])) start_runs(L, 0);
                    if (cui_button(ui, T(L, S_COMPARE), .disabled = !can)) start_runs(L, 1);
                    if (L->job && cui_button(ui, T(L, S_CANCEL))) { bb_asr_job_cancel(L->job); L->nq = L->qi; }
                    if (L->model && !L->job && cui_button(ui, T(L, S_UNLOAD))) { bb_asr_model_unload(L->model); L->model = NULL; }
                }
                if (L->job) {
                    double d = 0, t = 0; bb_asr_job_poll(L->job, &d, &t);
                    char lbl[128]; snprintf(lbl, sizeof lbl, "%.1f / %.1f s audio, %.1f s elapsed", d, t, bb_now() - L->job_t0);
                    cui_progress(ui, t > 0 ? (float)(d / t) : 0, .label = lbl, .show_value = true);
                }
                cui_textarea(ui, "ref", L->ref, sizeof L->ref, .label = T(L, S_REF), .height = 90, .width = CUI_FILL);
                if (cui_button(ui, "WER/CER", .size = CUI_SIZE_SM)) for (int i = 0; i < L->nruns; i++) score(L, &L->runs[i]);
                if (L->status[0]) cui_muted(ui, L->status);
            }
            /* right: results */
            cui_column(ui, .gap = 8, .width = CUI_FILL, .height = CUI_FILL, .scroll_y = true) {
                cui_heading(ui, T(L, S_COMPARE_TITLE), 5);
                static const cui_table_column cols[] = {{"package"}, {"engine"}, {"status"}, {"load s"}, {"infer s"}, {"RTF"}, {"peak WS MB"}, {"pack MB"}, {"WER"}, {"CER"}};
                cui_table(ui, "cmp", cols, 10, .compact = true, .selectable = true) {
                    for (int i = 0; i < L->nruns; i++) {
                        run *r = &L->runs[i];
                        if (cui_table_row(ui, i == L->show)) L->show = i;
                        cui_table_cell_text(ui, r->pkg); cui_table_cell_text(ui, r->engine); cui_table_cell_text(ui, r->status);
                        cui_table_cell_textf(ui, "%.2f", r->load_s); cui_table_cell_textf(ui, "%.2f", r->infer_s); cui_table_cell_textf(ui, "%.3f", r->rtf);
                        cui_table_cell_textf(ui, "%.0f", r->peak_ws / 1e6); cui_table_cell_textf(ui, "%.1f", r->pack_bytes / 1e6);
                        if (r->has_ref && r->have) { cui_table_cell_textf(ui, "%.3f", r->wer); cui_table_cell_textf(ui, "%.3f", r->cer); }
                        else { cui_table_cell_text(ui, "n/a"); cui_table_cell_text(ui, "n/a"); }
                    }
                }
                if (cur && !cur->has_ref) cui_muted(ui, T(L, S_NO_REF));
                /* side by side text of every finished run */
                cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_START) {
                    for (int i = 0; i < L->nruns && i < 4; i++) {
                        run *r = &L->runs[i];
                        cui_column(ui, .gap = 4, .width = CUI_FILL, .pad = 6, .border = 1, .radius = 6) {
                            cui_label(ui, r->pkg);
                            char *t = r->have ? bb_asr_result_text(&r->res) : NULL;
                            cui_text(ui, t ? t : r->status);
                            free(t);
                        }
                    }
                }
                if (cur && cur->have) {
                    cui_row(ui, .gap = 6, .wrap = true) {
                        const char *k[3] = {"txt", "srt", "json"}; const sid s[3] = {S_EXPORT_TXT, S_EXPORT_SRT, S_EXPORT_JSON};
                        for (int e = 0; e < 3; e++) if (cui_button(ui, T(L, s[e]), .size = CUI_SIZE_SM, .icon = bb_icon("action.export")) && L->app) {
                            char p[1024], dn[256]; snprintf(dn, sizeof dn, "%s.%s", cur->pkg, k[e]);
                            if (cui_app_file_dialog(L->app, &(cui_file_dialog_opts){.kind = CUI_FILE_SAVE, .default_name = dn, .filter_name = k[e], .filter = k[e]}, p, sizeof p)) export_run(L, cur, k[e], p);
                        }
                    }
                    cui_heading(ui, T(L, S_SEGS), 5);
                    static const cui_table_column sc[] = {{"#", CUI_PX(40)}, {"start", CUI_PX(70)}, {"end", CUI_PX(70)}, {"text"}};
                    cui_table(ui, "segs", sc, 4, .compact = true, .height = CUI_PX(170)) {
                        for (int i = 0; i < cur->res.n_segs; i++) {
                            bb_asr_segment *g = &cur->res.segs[i];
                            cui_table_row(ui, false);
                            cui_table_cell_textf(ui, "%d", i + 1); cui_table_cell_textf(ui, "%.2f", g->start); cui_table_cell_textf(ui, "%.2f", g->end); cui_table_cell_text(ui, g->text);
                        }
                    }
                    cui_heading(ui, T(L, S_WORDS), 5);
                    cui_muted(ui, bb_word_ts_name(cur->res.word_ts));
                    static const cui_table_column wc[] = {{"word"}, {"start", CUI_PX(70)}, {"end", CUI_PX(70)}, {"conf", CUI_PX(60)}};
                    cui_table(ui, "words", wc, 4, .compact = true, .height = CUI_PX(240)) {
                        int shown = 0;
                        for (int i = 0; i < cur->res.n_segs && shown < 400; i++)
                            for (int k = 0; k < cur->res.segs[i].n_words && shown < 400; k++, shown++) {
                                bb_asr_word *w = &cur->res.segs[i].words[k];
                                cui_table_row(ui, false);
                                cui_table_cell_text(ui, w->text); cui_table_cell_textf(ui, "%.2f", w->start); cui_table_cell_textf(ui, "%.2f", w->end);
                                if (w->has_confidence) cui_table_cell_textf(ui, "%.2f", w->confidence); else cui_table_cell_text(ui, "—");
                            }
                    }
                }
            }
        }
    }
}

static void lab_init(lab *L, cui_ctx *ui, const char *dir) {
    memset(L, 0, sizeof *L);
    L->ui = ui; L->threads = 4; L->beam = 0;
    snprintf(L->dir, sizeof L->dir, "%s", dir);
    bb_path_join(L->engines, sizeof L->engines, dir, "engines");
    bb_path_join(L->packs, sizeof L->packs, dir, "packs");
    bb_path_join(L->catalog_path, sizeof L->catalog_path, dir, "catalog.json");
#ifdef _WIN32
    bb_path_join(L->ffmpeg, sizeof L->ffmpeg, L->packs, "media.ffmpeg-lgpl-win64\\bin\\ffmpeg.exe");
#else
    snprintf(L->ffmpeg, sizeof L->ffmpeg, "/usr/bin/ffmpeg");
#endif
    snprintf(L->tmp, sizeof L->tmp, "%s", L->packs);
    bb_mkdirs(L->packs);
    char fonts[1100]; bb_path_join(fonts, sizeof fonts, dir, "fonts");
    if (!bb_design_init(&L->d, ui, fonts)) fprintf(stderr, "design: %s\n", L->d.error);
    bb_design_apply(&L->d, ui, BB_LANG_EN, false);
    bb_asr_error e; L->rt = bb_asr_runtime_new(L->engines, L->packs, &e);
    char err[512]; L->cat = bb_pack_catalog_load(L->catalog_path, err, sizeof err);
    if (!L->cat) snprintf(L->pack_msg, sizeof L->pack_msg, "%s", err);
    refresh_packs(L);
}

static int auto_mode(const char *dir, int argc, char **argv) {
    const char *media = argv[2], *refp = argv[3], *out = argv[4], *pkgs = argv[5];
    cui_sw_renderer *sw = cui_sw_create();
    cui_ctx *ui = cui_create(&(cui_ctx_desc){.renderer = cui_sw_iface(sw)});
    cui_set_reduced_motion(ui, true);
    float W = 1440, H = 900; cui_set_viewport(ui, W, H, 1);
    lab *L = (lab *)malloc(sizeof *L); lab_init(L, ui, dir);
    if (argc > 6 && !strcmp(argv[6], "--fa")) { L->fa = true; bb_design_apply(&L->d, ui, BB_LANG_FA, false); }
    char *ref = refp[0] && strcmp(refp, "-") ? bb_read_file(refp, NULL) : NULL;
    if (ref) { snprintf(L->ref, sizeof L->ref, "%s", ref); free(ref); }
    open_media(L, media);
    double t0 = bb_now();
    while (L->media_busy && bb_now() - t0 < 600) { cui_begin_frame(ui, 1.0f / 60); frame(L); cui_end_frame(ui); bb_sleep_ms(5); }
    char list[1024]; snprintf(list, sizeof list, "%s", pkgs);
    for (char *p = strtok(list, ","); p; p = strtok(NULL, ",")) for (int i = 0; i < L->nids; i++) if (!strcmp(L->ids[i], p)) L->checked[i] = true;
    start_runs(L, 1);
    int frames = 0;
    while ((L->job || L->qi < L->nq) && bb_now() - t0 < 7200) {
        double f0 = bb_now();
        cui_begin_frame(ui, 1.0f / 60); frame(L); cui_end_frame(ui);
        double ms = (bb_now() - f0) * 1000; frames++;
        if (L->job && ms > L->max_frame_ms_busy) L->max_frame_ms_busy = ms;
        if (L->job) L->busy_frames++;
        bb_sleep_ms(16);
    }
    for (int i = 0; i < 3; i++) { cui_begin_frame(ui, 1.0f / 60); frame(L); cui_end_frame(ui); }
    int pw = (int)W, ph = (int)H; unsigned char *px = (unsigned char *)malloc((size_t)pw * ph * 4);
    cui_sw_render(sw, cui_get_draw_data(ui), px, pw, ph, pw * 4, CUI_SW_RGBA);
    char p[1300]; snprintf(p, sizeof p, "%s/lab_compare_%s.png", out, L->fa ? "fa" : "en");
    int shot = cui_write_png(p, px, pw, ph, pw * 4);
    free(px);
    char js[1300]; snprintf(js, sizeof js, "%s/lab_auto%s.json", out, L->fa ? "_fa" : "");
    FILE *f = bb_fopen(js, "wb");
    fprintf(f, "{\"media\":\"%s\",\"media_status\":\"%s\",\"runs\":[", media, L->media_status);
    for (int i = 0; i < L->nruns; i++) {
        run *r = &L->runs[i];
        char base[1300];
        snprintf(base, sizeof base, "%s/%s.txt", out, r->pkg); if (r->have) export_run(L, r, "txt", base);
        snprintf(base, sizeof base, "%s/%s.srt", out, r->pkg); if (r->have) export_run(L, r, "srt", base);
        snprintf(base, sizeof base, "%s/%s.json", out, r->pkg); if (r->have) export_run(L, r, "json", base);
        fprintf(f, "%s{\"package\":\"%s\",\"engine\":\"%s\",\"status\":\"%s\",\"load_s\":%.3f,\"infer_s\":%.3f,\"rtf\":%.4f,\"peak_ws\":%llu,\"segments\":%d,\"wer\":%s%.4f,\"cer\":%.4f}",
                i ? "," : "", r->pkg, r->engine, r->status, r->load_s, r->infer_s, r->rtf, (unsigned long long)r->peak_ws, r->res.n_segs,
                r->has_ref ? "" : "null,\"wer_value_ignored\":", r->has_ref ? r->wer : 0, r->has_ref ? r->cer : 0);
    }
    fprintf(f, "],\"ui_frames\":%d,\"busy_frames\":%d,\"max_frame_ms_while_inference\":%.2f,\"screenshot\":%s}\n", frames, L->busy_frames, L->max_frame_ms_busy, shot ? "true" : "false");
    fclose(f);
    printf("lab auto: %d runs, max UI frame while inferring %.1f ms, screenshot %s\n", L->nruns, L->max_frame_ms_busy, shot ? p : "FAILED");
    int ok = L->nruns > 0;
    for (int i = 0; i < L->nruns; i++) if (!L->runs[i].have) ok = 0;
    if (L->model) bb_asr_model_unload(L->model);
    bb_asr_runtime_free(L->rt);
    cui_destroy(ui); cui_sw_destroy(sw);
    return ok ? 0 : 1;
}

int main(int argc, char **argv) {
    const char *dir = bb_exe_dir();
    if (argc > 5 && !strcmp(argv[1], "--auto")) return auto_mode(dir, argc, argv);
    cui_app *app = cui_app_create(&(cui_app_desc){.title = "Blueberry ASR Lab — Phase 01R-A", .width = 1400, .height = 880, .min_width = 1000, .min_height = 640});
    if (!app) return 1;
    lab *L = (lab *)malloc(sizeof *L); lab_init(L, cui_app_ui(app), dir); L->app = app;
    while (cui_app_frame(app)) frame(L);
    if (L->job) { bb_asr_job_cancel(L->job); bb_asr_result r; bb_asr_error e; bb_asr_job_finish(L->job, &r, &e); bb_asr_result_free(&r); }
    if (L->model) bb_asr_model_unload(L->model);
    bb_asr_runtime_free(L->rt);
    cui_app_destroy(app);
    return 0;
}
