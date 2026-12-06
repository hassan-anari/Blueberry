/* Foundation Lab screens: workspace, modules, packages, media, transcription, director, templates, project &
 * recovery, offline & sync, diagnostics. Plain functional UI; this is not the final Blueberry layout. */
#include "lab.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

const char *lab_tr(lab *L, const char *en, const char *fa) { return L->fa ? fa : en; }
void lab_set_status(lab *L, const char *fmt, ...) { va_list ap; va_start(ap, fmt); vsnprintf(L->status, sizeof L->status, fmt, ap); va_end(ap); bbf_log(BBF_LOG_INFO, "lab", "%s", L->status); }
static const char *js(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) ? v->valuestring : ""; }
static void h2(lab *L, const char *en, const char *fa) { cui_heading(L->ui, lab_tr(L, en, fa), 3); }
static void muted(lab *L, const char *s) { cui_text(L->ui, s, .color = CUI_COLOR_TEXT_SECONDARY, .size = 13); }

/* ---------------------------------------------------------------- workspace */
static void scr_workspace(lab *L) {
    cui_ctx *ui = L->ui; bbf_app *a = &L->app; char *bl; cJSON *j, *b; int total = 0; char *lj;
    h2(L, "Workspace and brand", "فضای کار و برند");
    muted(L, lab_tr(L, "All structured data lives in one SQLite workspace; every row carries its brand.", "همهٔ داده‌های ساخت‌یافته در یک پایگاه SQLite نگه‌داری می‌شود و هر ردیف برند خود را دارد."));
    if (!a->ws) { cui_text(ui, "no workspace"); return; }
    bl = bbf_brand_list_json(a->ws); j = cJSON_Parse(bl);
    cui_row(ui, .gap = 8, .wrap = true) {
        cJSON_ArrayForEach(b, j) {
            int sel = !strcmp(js(b, "id"), a->scope.brand_id);
            if (cui_button(ui, js(b, "name"), .selected = sel, .icon = CUI_ICON_BUILDING_2)) {
                bbf_error e; bbf_scope_for(a->ws, js(b, "id"), &a->scope, &e); bbf_setting_set(a, "brand", js(b, "id")); L->content_id[0] = 0; lab_kanban_load(L); lab_calendar_load(L);
                lab_set_status(L, "%s: %s", lab_tr(L, "Brand", "برند"), js(b, "name"));
            }
        }
    }
    cJSON_Delete(j); bbf_free(bl);
    cui_separator(ui);
    if (cui_button(ui, lab_tr(L, "New content item", "محتوای جدید"), .icon = CUI_ICON_PLUS, .variant = CUI_BUTTON_PRIMARY)) {
        bbf_error e; char id[37]; bbf_content_create(a->ws, &a->scope, L->fa ? "محتوای تازه" : "New content", "", id, &e); bbf_strlcpy(L->content_id, id, sizeof L->content_id); lab_kanban_load(L);
    }
    lj = bbf_content_list_json(a->ws, &a->scope, "", 0, 12, &total);
    { char t[64]; snprintf(t, sizeof t, "%s: %d", lab_tr(L, "Content items", "موارد محتوا"), total); muted(L, t); }
    j = cJSON_Parse(lj);
    cJSON_ArrayForEach(b, j) {
        int sel = !strcmp(js(b, "id"), L->content_id);
        if (cui_list_item(ui, js(b, "title"), .subtitle = js(b, "column"), .selected = sel, .icon = CUI_ICON_FILE_TEXT)) {
            bbf_error e; char *s; bbf_strlcpy(L->content_id, js(b, "id"), sizeof L->content_id);
            s = bbf_script_head(a->ws, &a->scope, L->content_id, &L->script_rev, &e); bbf_strlcpy(L->script, s ? s : "", sizeof L->script); bbf_free(s);
            s = bbf_draft_get(a->ws, &a->scope, "script", L->content_id, NULL);
            if (s) { bbf_strlcpy(L->script, s, sizeof L->script); L->dirty = 1; lab_set_status(L, "%s", lab_tr(L, "Recovered an autosaved draft", "پیش‌نویس ذخیره‌شدهٔ خودکار بازیابی شد")); bbf_free(s); }
        }
    }
    cJSON_Delete(j); bbf_free(lj);
}

/* ---------------------------------------------------------------- modules */
static void scr_modules(lab *L) {
    cui_ctx *ui = L->ui; int i, n; static const cui_table_column cols[] = { { "Module" }, { "State" }, { "Version" }, { "Provides" }, { "Loads" }, { "Load ms" }, { "" } };
    h2(L, "Modules", "ماژول‌ها");
    muted(L, lab_tr(L, "Native modules load lazily from verified packages and unload when closed. Built-in logical modules have no DLL.",
                       "ماژول‌های بومی از بسته‌های تأییدشده و فقط هنگام نیاز بارگذاری و پس از بستن تخلیه می‌شوند."));
    bbf_registry_refresh(L->app.reg);
    n = bbf_registry_count(L->app.reg);
    cui_table(ui, "mods", cols, 7, .compact = true) {
        for (i = 0; i < n; i++) {
            bbf_mod_info mi; char loads[32], ms[32]; bbf_error e;
            bbf_registry_info(L->app.reg, i, &mi);
            cui_table_row(ui, false);
            cui_table_cell_text(ui, mi.id); cui_table_cell_text(ui, bbf_tr(mi.state == BBF_MOD_UNAVAILABLE ? "state.unavailable" : mi.state == BBF_MOD_INSTALLED ? "state.installed" : mi.state == BBF_MOD_READY ? "state.ready" : mi.state == BBF_MOD_BUSY ? "state.busy" : mi.state == BBF_MOD_FAILED ? "state.failed" : "state.loading"));
            cui_table_cell_text(ui, mi.version[0] ? mi.version : "-"); cui_table_cell_text(ui, mi.provides);
            snprintf(loads, sizeof loads, "%d/%d", mi.loads, mi.unloads); cui_table_cell_text(ui, loads);
            snprintf(ms, sizeof ms, "%.1f", mi.last_load_ms); cui_table_cell_text(ui, ms);
            cui_table_cell(ui); {
                cui_push_id(ui, mi.id);
                if (mi.state == BBF_MOD_INSTALLED && cui_button(ui, bbf_tr("act.open"), .size = CUI_SIZE_SM)) {
                    if (bbf_registry_load(L->app.reg, mi.id, &e)) lab_set_status(L, "%s", e.message); else lab_set_status(L, "%s %s", mi.id, bbf_tr("state.ready"));
                }
                /* lifecycle contract (bbf_registry.h): Close = unload only when idle (C, never cancels);
                 * a busy module offers an explicit Cancel & close (D: cancels its jobs, bounded wait) */
                if (mi.state == BBF_MOD_READY && cui_button(ui, bbf_tr("act.close"), .size = CUI_SIZE_SM)) {
                    if (bbf_registry_unload_if_idle(L->app.reg, mi.id, &e)) lab_set_status(L, "%s", e.message); else lab_set_status(L, "%s closed", mi.id);
                }
                if (mi.state == BBF_MOD_BUSY && cui_button(ui, lab_tr(L, "Cancel & close", "لغو و بستن"), .size = CUI_SIZE_SM)) {
                    if (bbf_registry_unload(L->app.reg, mi.id, 1500, &e)) lab_set_status(L, "%s", e.message); else lab_set_status(L, "%s closed (work cancelled)", mi.id);
                }
                cui_pop_id(ui);
            }
        }
    }
}

/* ---------------------------------------------------------------- packages */
typedef struct pkgjob { lab *L; char id[128]; int op; } pkgjob;   /* op 0 install, 1 catalogue refresh */
static void pkg_prog(void *u, double f, const char *st) { lab *L = (lab *)u; L->pkg_frac = f; if (st) bbf_strlcpy(L->pkg_stage, st, sizeof L->pkg_stage); }
static int pkg_job_fn(bbf_job *j, void *arg) {
    pkgjob *p = (pkgjob *)arg; bbf_error e; bbf_progress pr; int rc;
    pr.user = p->L; pr.report = pkg_prog; pr.cancel = &p->L->pkg_cancel;
    bbf_err_clear(&e);
    rc = p->op == 1 ? bbf_pkg_catalog_fetch(p->L->app.pm, p->L->catalog_url, &e) : bbf_pkg_install(p->L->app.pm, p->id, "", &pr, &e);
    p->L->pkg_job_rc = rc; bbf_strlcpy(p->L->pkg_job_msg, rc ? e.message : "ok", sizeof p->L->pkg_job_msg);
    (void)j; free(p);
    return rc;
}
static void start_pkg_job(lab *L, const char *id, int op) {
    pkgjob *p = (pkgjob *)calloc(1, sizeof *p); p->L = L; p->op = op; bbf_strlcpy(p->id, id, sizeof p->id);
    L->pkg_cancel = 0; L->pkg_frac = 0; bbf_strlcpy(L->pkg_job_id, id, sizeof L->pkg_job_id);
    L->pkg_job = bbf_job_submit(L->app.jobs, "core", op ? "catalogue" : id, pkg_job_fn, p);
}
static void scr_packages(lab *L) {
    cui_ctx *ui = L->ui; bbf_pkgmgr *pm = L->app.pm; char *lj; cJSON *j, *e; int i, n, busy = L->pkg_job && !bbf_job_done(L->pkg_job);
    static const cui_table_column ic[] = { { "Package" }, { "Version" }, { "Class" }, { "Size" }, { "State" }, { "" } };
    h2(L, "Packages", "بسته‌ها");
    if (L->pkg_job && bbf_job_done(L->pkg_job)) {
        lab_set_status(L, "%s: %s", L->pkg_job_id, L->pkg_job_msg); bbf_job_release(L->pkg_job); L->pkg_job = NULL; bbf_registry_refresh(L->app.reg); busy = 0;
    }
    cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
        cui_input(ui, "caturl", L->catalog_url, sizeof L->catalog_url, .width = CUI_PX(380), .placeholder = "http://127.0.0.1:18080/catalog.json");
        if (cui_button(ui, lab_tr(L, "Refresh catalogue", "به‌روزرسانی فهرست"), .icon = CUI_ICON_REFRESH_CW, .disabled = busy)) start_pkg_job(L, "catalogue", 1);
        if (busy) {
            char t[160]; snprintf(t, sizeof t, "%s %s %.0f%%", L->pkg_job_id, L->pkg_stage, L->pkg_frac * 100); cui_text(ui, t);
            cui_progress(ui, (float)L->pkg_frac, .width = CUI_PX(160));
            if (cui_button(ui, bbf_tr("act.cancel"), .variant = CUI_BUTTON_DANGER)) L->pkg_cancel = 1;
        }
    }
    if (busy) { muted(L, lab_tr(L, "An installation is running in the background; the rest of the app stays usable.", "نصب در پس‌زمینه در حال انجام است؛ بقیهٔ برنامه قابل استفاده است.")); return; }
    cui_text(ui, lab_tr(L, "Installed", "نصب‌شده"), .font = CUI_FONT_MEDIUM);
    lj = bbf_pkg_list_json(pm); j = cJSON_Parse(lj);
    cui_table(ui, "inst", ic, 6, .compact = true, .height = CUI_PX(260)) {
        cJSON_ArrayForEach(e, j) {
            char sz[32], st[64]; char imp[512]; bbf_error er;
            cui_table_row(ui, false);
            cui_table_cell_text(ui, js(e, "id")); cui_table_cell_text(ui, js(e, "version")); cui_table_cell_text(ui, js(e, "class"));
            snprintf(sz, sizeof sz, "%.1f MB", cJSON_GetObjectItemCaseSensitive(e, "bytes")->valuedouble / 1048576.0); cui_table_cell_text(ui, sz);
            snprintf(st, sizeof st, "%s%s%s", cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(e, "active")) ? "active" : "kept", cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(e, "loaded")) ? " | loaded" : "",
                     cJSON_GetObjectItemCaseSensitive(e, "pins")->valuedouble > 0 ? " | pinned" : "");
            cui_table_cell_text(ui, st);
            cui_table_cell(ui); {
                char key[200]; snprintf(key, sizeof key, "%s@%s", js(e, "id"), js(e, "version")); cui_push_id(ui, key);
                if (cui_button(ui, bbf_tr("act.remove"), .size = CUI_SIZE_SM, .variant = CUI_BUTTON_GHOST)) {
                    if (bbf_pkg_remove(pm, js(e, "id"), js(e, "version"), 0, imp, sizeof imp, &er)) lab_set_status(L, "%s", er.message); else lab_set_status(L, "%s", imp);
                    bbf_registry_refresh(L->app.reg);
                }
                if (cui_button(ui, bbf_tr("act.rollback"), .size = CUI_SIZE_SM, .variant = CUI_BUTTON_GHOST)) { if (bbf_pkg_rollback(pm, js(e, "id"), &er)) lab_set_status(L, "%s", er.message); }
                cui_pop_id(ui);
            }
        }
    }
    cJSON_Delete(j); bbf_free(lj);
    cui_text(ui, lab_tr(L, "Catalogue (signed; cached for offline browsing)", "فهرست (امضاشده؛ برای مرور آفلاین ذخیره می‌شود)"), .font = CUI_FONT_MEDIUM);
    n = bbf_pkg_catalog_count(pm);
    cui_scroll(ui, .height = CUI_PX(260)) {
        for (i = 0; i < n; i++) {
            char id[128], ver[64], kind[64], title[256], sub[200]; uint64_t bytes;
            bbf_pkg_catalog_entry(pm, i, id, ver, kind, title, sizeof title, &bytes);
            if (!strncmp(id, "test.", 5)) continue;
            snprintf(sub, sizeof sub, "%s  %s  %s  %.1f MB", id, ver, kind, bytes / 1048576.0);
            cui_push_id_int(ui, i);
            cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
                cui_column(ui, .width = CUI_FILL) { cui_text(ui, title); muted(L, sub); }
                if (bbf_pkg_active(pm, id, NULL, 0, NULL, 0)) cui_badge(ui, bbf_tr("state.installed"), .tone = CUI_TONE_SUCCESS);
                else if (cui_button(ui, bbf_tr("act.install"), .icon = CUI_ICON_DOWNLOAD, .size = CUI_SIZE_SM)) start_pkg_job(L, id, 0);
            }
            cui_pop_id(ui);
        }
    }
}

/* ---------------------------------------------------------------- media */
static const bbf_media_v1 *need_media(lab *L, bbf_module_inst **mi) {
    bbf_error e; const bbf_media_v1 *m = (const bbf_media_v1 *)bbf_registry_require(L->app.reg, BBF_CAP_MEDIA, mi, &e);
    if (!m) lab_set_status(L, "%s (%s)", bbf_tr("msg.missing_pkg"), e.message);
    return m;
}
static void scr_media(lab *L) {
    cui_ctx *ui = L->ui; bbf_module_inst *mi = NULL; const bbf_media_v1 *m; bbf_mod_info info;
    h2(L, "Media", "رسانه");
    bbf_registry_info_by_id(L->app.reg, "media", &info);
    if (info.state == BBF_MOD_UNAVAILABLE) {
        cui_empty_state(ui, bbf_tr("msg.missing_pkg"), .icon = CUI_ICON_PACKAGE, .description = "module.media + runtime.ffmpeg-min");
        if (cui_button(ui, bbf_tr("act.install"), .variant = CUI_BUTTON_PRIMARY)) { L->screen = SCR_PACKAGES; }
        return;
    }
    cui_row(ui, .gap = 8) {
        cui_input(ui, "mpath", L->media_path, sizeof L->media_path, .width = CUI_FILL, .placeholder = "C:\\clips\\take1.mp4");
        if (cui_button(ui, bbf_tr("act.open"), .icon = CUI_ICON_FOLDER_OPEN) && (m = need_media(L, &mi))) {
            char *pj = NULL, err[512]; uint8_t *rgba = NULL; int w, h; bbf_progress pr; volatile int c = 0;
            if (!m->probe_json(mi, L->media_path, &pj, err, sizeof err)) { bbf_strlcpy(L->media_info, pj, sizeof L->media_info); m->free_mem(pj); } else bbf_strlcpy(L->media_info, err, sizeof L->media_info);
            if (!m->frame_rgba(mi, L->media_path, 1000000, 640, 360, &rgba, &w, &h, err, sizeof err)) {
                if (L->frame_tex) cui_image_destroy(ui, L->frame_tex);
                L->frame_tex = cui_image_create(ui, w, h, rgba); L->frame_w = w; L->frame_h = h; m->free_mem(rgba);
            }
            pr.user = NULL; pr.report = NULL; pr.cancel = &c;
            m->waveform(mi, L->media_path, L->peaks, 400, &pr, err, sizeof err);
            if (L->app.ws && L->content_id[0]) { char aid[37]; bbf_error e; bbf_asset_import(L->app.ws, &L->app.scope, L->content_id, L->media_path, BBF_MEDIA_EXTERNAL, L->media_info, aid, &e); }
        }
    }
    if (L->frame_tex) cui_image(ui, L->frame_tex, .width = CUI_PX(L->frame_w / 1.5f), .height = CUI_PX(L->frame_h / 1.5f), .radius = 6);
    muted(L, L->media_info);
}

/* ---------------------------------------------------------------- ASR */
typedef struct asrj { lab *L; const bbf_asr_v1 *asr; bbf_module_inst *inst; char path[1024]; } asrj;
static void asr_prog(void *u, double f, const char *st) { (void)st; ((lab *)u)->asr_frac = f; }
static int asr_fn(bbf_job *j, void *arg) {
    asrj *x = (asrj *)arg; bbf_progress p; char *json = NULL; double t0 = bbf_now(); int rc;
    p.user = x->L; p.report = asr_prog; p.cancel = &bbf_job_cancel_token(j)->requested;
    rc = x->asr->transcribe(x->inst, x->path, "fa", 4, 4, &p, &json, x->L->asr_msg, sizeof x->L->asr_msg);
    x->L->asr_secs = bbf_now() - t0;
    /* copy into host memory and give the module's buffer back to the module (cross-DLL ownership rule) */
    if (!rc && json) x->L->asr_json = bbf_strdup(json);
    if (json) x->asr->free_mem(json);
    free(x);
    return rc;
}
static void scr_asr(lab *L) {
    cui_ctx *ui = L->ui; bbf_mod_info info; bbf_error e;
    h2(L, "Transcription (Persian)", "رونویسی فارسی");
    bbf_registry_info_by_id(L->app.reg, "asr", &info);
    if (info.state == BBF_MOD_UNAVAILABLE || !bbf_pkg_active(L->app.pm, "asr.fa.shenava-rizeh-v1.5", NULL, 0, NULL, 0)) {
        cui_empty_state(ui, bbf_tr("msg.missing_pkg"), .icon = CUI_ICON_MIC, .description = "module.asr + engine.tinyasr + asr.fa.shenava-rizeh-v1.5");
        return;
    }
    if (L->asr_job && bbf_job_done(L->asr_job)) {
        int rc = bbf_job_result(L->asr_job); bbf_job_release(L->asr_job); L->asr_job = NULL;
        if (!rc && L->asr_json) {
            cJSON *j = cJSON_Parse(L->asr_json), *s; size_t u = 0; L->asr_text[0] = 0;
            cJSON_ArrayForEach(s, (j ? cJSON_GetObjectItemCaseSensitive(j, "segments") : (cJSON *)NULL)) u += (size_t)snprintf(L->asr_text + u, sizeof L->asr_text - u, "%s\n", js(s, "text"));
            cJSON_Delete(j);
            if (L->app.ws && L->content_id[0]) { char tid[37]; bbf_transcription_add(L->app.ws, &L->app.scope, L->content_id, NULL, "tinyasr", "asr.fa.shenava-rizeh-v1.5", "1.5.0", L->asr_json, tid, &e); }
            lab_set_status(L, "%s %.1f s", lab_tr(L, "Transcribed in", "رونویسی در"), L->asr_secs);
        } else lab_set_status(L, "%s", L->asr_msg);
    }
    cui_row(ui, .gap = 8) {
        cui_input(ui, "wav", L->wav_path, sizeof L->wav_path, .width = CUI_FILL, .placeholder = "speech.wav / video.mp4");
        if (!L->asr_job && cui_button(ui, bbf_tr("act.transcribe"), .icon = CUI_ICON_MIC, .variant = CUI_BUTTON_PRIMARY)) {
            bbf_module_inst *inst; const bbf_asr_v1 *asr = (const bbf_asr_v1 *)bbf_registry_require(L->app.reg, BBF_CAP_ASR, &inst, &e);
            char ed[1200], md[1200], err[512];
            if (asr && !asr->model_loaded(inst) && bbf_pkg_active(L->app.pm, "engine.tinyasr", NULL, 0, ed, sizeof ed) && bbf_pkg_active(L->app.pm, "asr.fa.shenava-rizeh-v1.5", NULL, 0, md, sizeof md))
                if (asr->load_model(inst, ed, md, err, sizeof err)) lab_set_status(L, "%s", err);
            if (asr && asr->model_loaded(inst)) {
                asrj *x = (asrj *)calloc(1, sizeof *x); x->L = L; x->asr = asr; x->inst = inst; bbf_strlcpy(x->path, L->wav_path, sizeof x->path);
                bbf_free(L->asr_json); L->asr_json = NULL; L->asr_frac = 0;
                L->asr_job = bbf_registry_submit(L->app.reg, "asr", "transcribe", asr_fn, x);
                if (!L->asr_job) { free(x); lab_set_status(L, "%s", lab_tr(L, "Transcription module is not available", "ماژول رونویسی در دسترس نیست")); }
            } else if (!asr) lab_set_status(L, "%s", e.message);
        }
        if (L->asr_job) { cui_progress(ui, (float)L->asr_frac, .width = CUI_PX(140)); if (cui_button(ui, bbf_tr("act.cancel"))) bbf_job_cancel(L->asr_job); }
        if (!L->asr_job && cui_button(ui, lab_tr(L, "Close & release", "بستن و آزادسازی"), .icon = CUI_ICON_X)) {
            if (bbf_registry_unload_if_idle(L->app.reg, "asr", &e)) lab_set_status(L, "%s", e.message); else lab_set_status(L, "%s", lab_tr(L, "ASR module released", "ماژول رونویسی آزاد شد"));
        }
    }
    cui_box(ui, .direction = CUI_DIRECTION_RTL, .width = CUI_FILL) { cui_text(ui, L->asr_text[0] ? L->asr_text : "—", .size = 16); }
}

/* ---------------------------------------------------------------- Director */
static void scr_director(lab *L) {
    cui_ctx *ui = L->ui; bbf_mod_info info; bbf_error e; bbf_module_inst *di = NULL; const bbf_director_v1 *d = NULL; char err[512];
    h2(L, "Director 3D", "کارگردان سه‌بعدی");
    bbf_registry_info_by_id(L->app.reg, "director3d", &info);
    if (info.state == BBF_MOD_UNAVAILABLE) { cui_empty_state(ui, bbf_tr("msg.missing_pkg"), .icon = CUI_ICON_VIDEO, .description = "module.director3d"); return; }
    cui_row(ui, .gap = 8) {
        cui_input(ui, "scene", L->scene_path, sizeof L->scene_path, .width = CUI_FILL, .placeholder = "scenes/02_cafe_product_demo.json");
        if (!L->scene && cui_button(ui, bbf_tr("act.open"), .icon = CUI_ICON_FOLDER_OPEN)) {
            d = (const bbf_director_v1 *)bbf_registry_require(L->app.reg, BBF_CAP_DIRECTOR, &di, &e);
            if (!d) lab_set_status(L, "%s", e.message);
            else if (!(L->scene = d->scene_open(di, L->scene_path, err, sizeof err))) lab_set_status(L, "%s", err);
            else { char *s = d->scene_summary_json(di, L->scene); bbf_strlcpy(L->scene_info, s, sizeof L->scene_info); d->free_mem(s); L->shot_idx = 0; }
        }
        if (L->scene) {
            d = (const bbf_director_v1 *)bbf_registry_require(L->app.reg, BBF_CAP_DIRECTOR, &di, &e);
            if (cui_button(ui, lab_tr(L, "Next shot", "نمای بعد"), .icon = CUI_ICON_SKIP_FORWARD)) { L->shot_idx++; if (L->shot_tex) { cui_image_destroy(ui, L->shot_tex); L->shot_tex = 0; } }
            if (cui_button(ui, lab_tr(L, "Move actor 0.3 m", "جابجایی بازیگر"), .icon = CUI_ICON_MOVE)) { d->move_actor(di, L->scene, 0, 0.3f, 0); if (L->shot_tex) { cui_image_destroy(ui, L->shot_tex); L->shot_tex = 0; } }
            if (cui_button(ui, bbf_tr("act.close"), .icon = CUI_ICON_X)) {
                d->scene_close(di, L->scene); L->scene = NULL; if (L->shot_tex) { cui_image_destroy(ui, L->shot_tex); L->shot_tex = 0; }
                if (bbf_registry_unload(L->app.reg, "director3d", 2000, &e)) lab_set_status(L, "%s", e.message); else lab_set_status(L, "%s", lab_tr(L, "Director closed; engine unloaded", "کارگردان بسته شد؛ موتور تخلیه شد"));
            }
        }
    }
    if (L->scene && d && !L->shot_tex) {   /* render-on-dirty: only when the shot or the scene changed */
        uint8_t *rgba = NULL; int w, h; cJSON *sj = cJSON_Parse(L->scene_info); int ns = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(sj, "shots")); cJSON_Delete(sj);
        if (ns > 0) L->shot_idx %= ns;
        if (!d->render_shot_rgba(di, L->scene, L->shot_idx, 0, 540, &rgba, &w, &h, err, sizeof err)) { L->shot_tex = cui_image_create(ui, w, h, rgba); L->shot_w = w; L->shot_h = h; d->free_mem(rgba); }
    }
    if (L->shot_tex) cui_image(ui, L->shot_tex, .width = CUI_PX(L->shot_w / 1.6f), .height = CUI_PX(L->shot_h / 1.6f), .radius = 6);
    muted(L, L->scene_info);
}

/* ---------------------------------------------------------------- templates */
static void scr_templates(lab *L) {
    cui_ctx *ui = L->ui; bbf_error e; bbf_module_inst *ti; const bbf_template_v1 *tp = (const bbf_template_v1 *)bbf_registry_require(L->app.reg, BBF_CAP_TEMPLATE, &ti, &e);
    char *lj; cJSON *j, *t;
    h2(L, "Subtitle template packages", "بسته‌های قالب زیرنویس");
    muted(L, lab_tr(L, "Data-only packages. Static fixture preview only; the advanced renderer is developed separately.", "بسته‌های فقط‌داده. فقط پیش‌نمایش ساده؛ رندرگر پیشرفته جداگانه ساخته می‌شود."));
    if (!tp) return;
    lj = tp->list_json(ti); j = cJSON_Parse(lj);
    if (!cJSON_GetArraySize(j)) cui_empty_state(ui, lab_tr(L, "No templates installed", "قالبی نصب نیست"), .icon = CUI_ICON_TYPE);
    cJSON_ArrayForEach(t, j) {
        char sub[200], *tj = NULL, why[300], dir[1200];
        snprintf(sub, sizeof sub, "%s@%s  %s  %s", js(t, "id"), js(t, "version"), js(t, "renderer"), cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(t, "active")) ? "active" : "kept (pinned)");
        cui_card(ui, .pad = 12) {
            cui_text(ui, L->fa ? js(t, "title_fa") : js(t, "title_en"), .font = CUI_FONT_MEDIUM); muted(L, sub);
            if (!tp->resolve(ti, js(t, "id"), js(t, "version"), &tj, dir, sizeof dir, why, sizeof why)) {
                int ok = tp->renderer_available(ti, tj, why, sizeof why);
                cui_badge(ui, why, .tone = ok ? CUI_TONE_SUCCESS : CUI_TONE_WARNING);
                tp->free_mem(tj);
            }
        }
    }
    cJSON_Delete(j); tp->free_mem(lj);
}

/* ---------------------------------------------------------------- project & recovery */
static void scr_project(lab *L) {
    cui_ctx *ui = L->ui; bbf_app *a = &L->app; bbf_error e; int f;
    h2(L, "Project, autosave and recovery", "پروژه، ذخیرهٔ خودکار و بازیابی");
    if (!a->ws) return;
    if (!L->content_id[0]) { muted(L, lab_tr(L, "Select a content item in Workspace.", "یک محتوا را در فضای کار انتخاب کنید.")); return; }
    { char t[200]; snprintf(t, sizeof t, "%s %lld%s", lab_tr(L, "Script revision", "نسخهٔ متن"), (long long)L->script_rev, L->dirty ? lab_tr(L, " (unsaved, autosaving)", " (ذخیره‌نشده، ذخیرهٔ خودکار)") : ""); muted(L, t); }
    cui_box(ui, .direction = CUI_DIRECTION_AUTO, .width = CUI_FILL) {
        f = cui_textarea(ui, "script", L->script, sizeof L->script, .height = 200);
        if (f & CUI_CHANGED) { L->dirty = 1; L->last_edit = bbf_now(); }
    }
    if (L->dirty && bbf_now() - L->last_autosave > 2.0) { bbf_draft_put(a->ws, &a->scope, "script", L->content_id, L->script, &e); L->last_autosave = bbf_now(); }
    cui_row(ui, .gap = 8, .wrap = true) {
        if (cui_button(ui, bbf_tr("act.save"), .icon = CUI_ICON_SAVE, .variant = CUI_BUTTON_PRIMARY, .shortcut = "Ctrl S") || (cui_key_pressed(ui, CUI_KEY_S) && (cui_key_mods(ui) & CUI_MOD_CTRL))) {
            if (bbf_script_save(a->ws, &a->scope, L->content_id, L->script, &L->script_rev, &e)) lab_set_status(L, "%s", e.message); else { L->dirty = 0; lab_set_status(L, "%s %lld", lab_tr(L, "Saved revision", "نسخه ذخیره شد"), (long long)L->script_rev); }
        }
        if (cui_button(ui, bbf_tr("act.backup"), .icon = CUI_ICON_ARCHIVE)) { if (bbf_ws_backup(a->ws, L->backup_path, sizeof L->backup_path, &e)) lab_set_status(L, "%s", e.message); else lab_set_status(L, "%s", L->backup_path); }
        if (L->backup_path[0] && cui_button(ui, bbf_tr("act.restore"), .icon = CUI_ICON_HISTORY)) {
            char id[37]; bbf_strlcpy(id, bbf_ws_id(a->ws), sizeof id); bbf_ws_close(a->ws); a->ws = NULL;
            if (bbf_ws_restore(bbf_root(&a->paths, BBF_ROOT_USER), id, L->backup_path, &e)) lab_set_status(L, "%s", e.message);
            bbf_app_open_default_workspace(a, &e); L->content_id[0] = 0;
        }
    }
    cui_separator(ui);
    {   char *st = bbf_asset_status_json(a->ws, &a->scope, L->content_id); cJSON *j = cJSON_Parse(st), *x;
        cui_text(ui, lab_tr(L, "Media of this content item", "رسانه‌های این محتوا"), .font = CUI_FONT_MEDIUM);
        cJSON_ArrayForEach(x, j) {
            int missing = strcmp(js(x, "status"), "ok") != 0;
            cui_push_id(ui, js(x, "id"));
            cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
                cui_badge(ui, js(x, "status"), .tone = missing ? CUI_TONE_DANGER : CUI_TONE_SUCCESS);
                cui_text(ui, js(x, "path"), .nowrap = true, .width = CUI_FILL);
                if (missing) {
                    cui_input(ui, "rl", L->relink_path, sizeof L->relink_path, .width = CUI_PX(260), .placeholder = bbf_tr("msg.missing_media"));
                    if (cui_button(ui, bbf_tr("act.relink"), .size = CUI_SIZE_SM)) { if (bbf_asset_relink(a->ws, &a->scope, js(x, "id"), L->relink_path, &e)) lab_set_status(L, "%s", e.message); }
                }
            }
            cui_pop_id(ui);
        }
        cJSON_Delete(j); bbf_free(st);
    }
    muted(L, bbf_ws_open_report(a->ws));
}

/* ---------------------------------------------------------------- offline & sync */
static void scr_sync(lab *L) {
    cui_ctx *ui = L->ui; bbf_app *a = &L->app; char *ob; cJSON *j, *o; const char *off = getenv("BBF_OFFLINE");
    h2(L, "Offline and synchronisation boundary", "مرز آفلاین و همگام‌سازی");
    cui_alert(ui, (off && *off == '1') ? bbf_tr("msg.offline") : lab_tr(L, "Online fixture mode (local deterministic server)", "حالت آزمایشی برخط (سرور محلی)"), .tone = (off && *off == '1') ? CUI_TONE_WARNING : CUI_TONE_INFO);
    muted(L, lab_tr(L, "Cloud operations wait in the outbox with idempotency keys; an unknown outcome is reconciled, never retried blindly.",
                       "عملیات ابری با کلید یکتا در صف خروجی می‌مانند؛ نتیجهٔ نامعلوم بررسی می‌شود و کورکورانه تکرار نمی‌شود."));
    if (!a->ws) return;
    ob = bbf_outbox_list_json(a->ws, &a->scope); j = cJSON_Parse(ob);
    cJSON_ArrayForEach(o, j) {
        char t[256]; snprintf(t, sizeof t, "%s  %s  rev %g  %s", js(o, "kind"), js(o, "state"), cJSON_GetObjectItemCaseSensitive(o, "rev")->valuedouble, js(o, "last_error"));
        cui_text(ui, t, .size = 13);
    }
    if (!cJSON_GetArraySize(j)) muted(L, lab_tr(L, "Outbox empty.", "صف خروجی خالی است."));
    cJSON_Delete(j); bbf_free(ob);
    if (L->content_id[0] && cui_button(ui, lab_tr(L, "Queue metadata sync for this item", "افزودن همگام‌سازی این محتوا به صف"), .icon = CUI_ICON_CLOUD)) {
        bbf_error e; char op[37]; char *cj = bbf_content_get_json(a->ws, &a->scope, L->content_id, &e); cJSON *c = cJSON_Parse(cj);
        bbf_outbox_enqueue(a->ws, &a->scope, "content_item", L->content_id, (int64_t)cJSON_GetObjectItemCaseSensitive(c, "rev")->valuedouble, "metadata.update", NULL, "{}", op, &e);
        cJSON_Delete(c); bbf_free(cj);
    }
}

/* ---------------------------------------------------------------- diagnostics */
static void scr_diag(lab *L) {
    cui_ctx *ui = L->ui; char *d = bbf_registry_diag_json(L->app.reg); cJSON *j = cJSON_Parse(d), *x; char t[400], logs[8192], jobs[2048];
    h2(L, "Diagnostics and resources", "عیب‌یابی و منابع");
    snprintf(t, sizeof t, "WS %.1f MB  private %.1f MB  peak %.1f MB  threads %g  handles %g  DLLs %g  job workers %g  frame %.2f ms (max %.2f)",
             cJSON_GetObjectItemCaseSensitive(j, "working_set")->valuedouble / 1048576.0, cJSON_GetObjectItemCaseSensitive(j, "private_bytes")->valuedouble / 1048576.0,
             cJSON_GetObjectItemCaseSensitive(j, "peak_working_set")->valuedouble / 1048576.0, cJSON_GetObjectItemCaseSensitive(j, "threads")->valuedouble,
             cJSON_GetObjectItemCaseSensitive(j, "handles")->valuedouble, cJSON_GetObjectItemCaseSensitive(j, "loaded_modules")->valuedouble,
             cJSON_GetObjectItemCaseSensitive(j, "job_workers")->valuedouble, L->frame_ms, L->frame_ms_max);
    cui_text(ui, t, .direction = CUI_DIRECTION_LTR);
    cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(j, "modules")) {
        if (!strcmp(js(x, "state"), "unavailable")) continue;
        snprintf(t, sizeof t, "%-12s %-10s threads %g handles %g bytes %.1f MB  dll %s %s", js(x, "id"), js(x, "state"), cJSON_GetObjectItemCaseSensitive(x, "module_threads")->valuedouble,
                 cJSON_GetObjectItemCaseSensitive(x, "module_handles")->valuedouble, cJSON_GetObjectItemCaseSensitive(x, "module_bytes")->valuedouble / 1048576.0, js(x, "dll"),
                 cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(x, "dll_mapped")) ? "(mapped)" : "");
        cui_text(ui, t, .font = CUI_FONT_MONO, .size = 12, .direction = CUI_DIRECTION_LTR);
    }
    bbf_jobs_snapshot(L->app.jobs, jobs, sizeof jobs);
    cui_text(ui, bbf_tr("lbl.jobs"), .font = CUI_FONT_MEDIUM);
    cui_text(ui, jobs[0] ? jobs : "-", .font = CUI_FONT_MONO, .size = 12, .direction = CUI_DIRECTION_LTR);
    bbf_log_tail(logs, sizeof logs, 14);
    cui_text(ui, logs, .font = CUI_FONT_MONO, .size = 11, .direction = CUI_DIRECTION_LTR);
    cJSON_Delete(j); bbf_free(d);
}

void lab_screen(lab *L) {
    switch (L->screen) {
    case SCR_WORKSPACE: scr_workspace(L); break;
    case SCR_MODULES: scr_modules(L); break;
    case SCR_PACKAGES: scr_packages(L); break;
    case SCR_MEDIA: scr_media(L); break;
    case SCR_ASR: scr_asr(L); break;
    case SCR_DIRECTOR: scr_director(L); break;
    case SCR_TEMPLATES: scr_templates(L); break;
    case SCR_PROJECT: scr_project(L); break;
    case SCR_SYNC: scr_sync(L); break;
    case SCR_GALLERY: lab_gallery(L); break;
    default: scr_diag(L); break;
    }
}
