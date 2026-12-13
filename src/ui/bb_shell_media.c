/* MEDIA-01 Media Library, MEDIA-02 asset detail, OV-06 import consent, OV-10 transcription setup and the media part of
 * the Job Center (PH06-MA-I01; engineering configuration BB_ENG_MEDIA_WORKFLOW only). Frozen designs:
 * layouts/MEDIA-01-Media-Library.png, MEDIA-02-Asset-Detail-Preview.png, shared/OV-06, shared/OV-10, shared/OV-03.
 *
 * Everything shown is read from the real services through bb_media.h: dependency rows from the package manager, library
 * rows from the persisted asset records, job rows from the persisted job records plus the live host job (stage and the
 * PCM the engine really consumed). Nothing here invents a value: no thumbnail service exists, so tiles show the media
 * kind icon; an unknown length or download size is said to be unknown; progress without a known length is
 * indeterminate. Refusals are the MA-07 states (bb_ma_refusal_*): a distinct title, body, action and icon each. */
#include "bb_shell_priv.h"
#include "bb_nav.h"
#include "bb_services.h"
#include "bb_media.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_platform.h"
#ifdef BB_ENG_SUBTITLE_STUDIO
#include "bb_subtitle.h"
#endif
#if defined(BB_UI_WIN32)
#include <cui/cui_app.h>   /* native file dialog (Browse) in the windowed product only */
#endif
#include <cui/cui_a11y.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define MA_TEX 24
#define MA_QUEUE 16
typedef struct mv {
    char ws[37], brand[37]; uint64_t gen; int recovered, recover_n;
    bb_ma_dep dep[BB_MA_DEP_COUNT]; int deps_bad, deps_import_bad; double deps_at;   /* PRV-R04: import needs runtime + media only */
    uint64_t deps_rev;   /* PRV-INT01: registry revision the dependency rows were read at (R02 bb_pkg_registry_revision) */
    bb_ma_model model[BB_MA_MAX_MODELS]; int nmodels;
    bb_ma_asset asset[BB_MA_MAX_ASSETS]; int nassets;
    bb_ma_job job[BB_MA_MAX_JOBS]; int njobs;
    double list_at;
    char sel[37];
    bool import_open, tx_open;
    char import_path[1024];
    int last_rc, last_refusal; char last_msg[300]; char last_what[48];
    int lang;                       /* 0 fa, 1 en */
    int model_sel;
    char prov_open[37];
    char handoff_path[1100]; int handoff_rc; char handoff_job[37];
    /* PH06-MA-I02 */
    char selset[BB_MA_MAX_ASSETS][37]; int nsel;
    int tab; bool attention;
    char fstate[BB_MA_MAX_ASSETS][16]; double fcheck_at;
    struct { char id[37]; cui_texture t; uint64_t seq; int w, h; } tex[MA_TEX]; int tex_next;
    int poster_busy;
    bool deps_open, remove_open, relink_open, rights;
    char relink_id[37], relink_path[1024]; int relink_started;
    struct { char path[1024]; int on; } q[MA_QUEUE]; int nq;
    int aspect, fit;
    int64_t playhead, ph_req; char ph_asset[37];
    double copied_at;
    /* PH06-MA-I05 Q2-B1: MEDIA-02 keyboard focus reveal (ids of this frame's page row and timeline box) */
    cui_id detail_id, timeline_id, reveal_last;
    int reveal_pending, reveal_tries;
} mv;
static mv g;

static const char *const LANGS[2] = { "fa", "en" };
static int status_of(const char *name) {   /* persisted bbf_status_name -> code (records store names, not numbers) */
    int c;
    if (!name || !name[0]) return BBF_OK;
    for (c = BBF_CANCELLED; c >= BBF_STATUS_MIN_VALUE; c--) if (!strcmp(bbf_status_name(c), name)) return c;
    return BBF_E_INTERNAL;
}

/* I02-CONT A: secondary text of the Media surfaces. The theme's secondary role is 4.92:1 on the elevated surface (dialogs,
 * provenance, OV-06 list) in Light, which passes nominally but measured 4.23-4.49 on the captured pixels: 11.5-12.5 px
 * glyph stems never reach full ink. The Media page therefore resolves its secondary text to MA_SEC_RATIO against every
 * surface it draws on (background, surface, elevated), so the RENDERED text stays >= 4.5:1. The shared theme roles and
 * the 4.5:1 / 3:1 thresholds are unchanged. */
#define MA_SEC_RATIO 5.6
static cui_color ma_sec(bb_shell *sh) {
    const uint32_t *c = bb_theme_colors(&sh->st->theme, 1);
    uint32_t f = c[BB_ROLE_TEXT_SECONDARY];
    f = bb_color_fix_contrast(f, c[BB_ROLE_ELEVATED], MA_SEC_RATIO);
    f = bb_color_fix_contrast(f, c[BB_ROLE_SURFACE], MA_SEC_RATIO);
    f = bb_color_fix_contrast(f, c[BB_ROLE_BACKGROUND], MA_SEC_RATIO);
    return bb_rgb(f);
}
/* I02-CONT A: a button whose enabled state changes is described with its real state, so assistive technology (and the
 * contrast measurement's inactive-control exemption, WCAG 1.4.3) knows when it is inactive. cui_button's id is
 * cui_make_id(label) in the current id scope, so the annotation does not depend on what was drawn last. */
static void btn_a11y(bb_shell *sh, const char *label, int disabled) {
    bb_a11y(sh, cui_make_id(sh->ui, label), CUI_A11Y_BUTTON, label, "", disabled ? CUI_A11Y_DISABLED : CUI_A11Y_FOCUSABLE);
}
static void fmt_num(bb_shell *sh, const char *ascii, char *out, size_t cap) { bb_digits(sh->st->locale, sh->st->digits, ascii, out, cap); }
static void fmt_dur(bb_shell *sh, int64_t us, char *out, size_t cap) {
    char a[48];
    if (us < 0) { bbf_strlcpy(out, bb_t(sh, "ma.unknown"), cap); return; }
    {
        long long s = (long long)(us / 1000000), h = s / 3600, m = (s / 60) % 60, ss = s % 60;
        if (h) snprintf(a, sizeof a, "%lld:%02lld:%02lld", h, m, ss); else snprintf(a, sizeof a, "%lld:%02lld", m, ss);
    }
    fmt_num(sh, a, out, cap);
}
static void fmt_mb(bb_shell *sh, double bytes, char *out, size_t cap) {
    char a[48];
    if (bytes < 0) { bbf_strlcpy(out, bb_t(sh, "ma.unknown"), cap); return; }
    snprintf(a, sizeof a, "%.1f MB", bytes / (1024.0 * 1024.0));
    fmt_num(sh, a, out, cap);
}
static void fmt_pct(bb_shell *sh, double f, char *out, size_t cap) { char a[16]; snprintf(a, sizeof a, "%d%%", (int)(f * 100.0 + 0.5)); fmt_num(sh, a, out, cap); }
/* PH06-MA-I04 B: count phrases have a singular form ("1 transcript made from this file", not "1 transcripts"; FA verbs
 * agree) - <key>_one when n == 1 */
static const char *count_t(bb_shell *sh, int n, const char *key) {
    static char k[96];
    if (n != 1) return bb_t(sh, key);
    snprintf(k, sizeof k, "%s_one", key);
    return bb_t(sh, k);
}
static void short_sha(const char *sha, char *out, size_t cap) { snprintf(out, cap, "%.12s\xe2\x80\xa6", sha && sha[0] ? sha : "-"); }
/* a filename keeps its own direction: drawn with CUI_DIRECTION_AUTO (CUI bidi resolves the run from the text itself;
 * no isolate control characters, which the pinned CUI bidi does not implement) */
static void isolate(const char *s, char *out, size_t cap) { bbf_strlcpy(out, s ? s : "", cap); }

static const char *base_of(const char *p) { const char *b = p, *x; for (x = p; *x; x++) if (*x == '/' || *x == '\\') b = x + 1; return b; }
static int rt_get(bb_shell *sh, bb_ma_rt *rt) {
    const bbf_ui_context *c = bb_services_context();
    static bbf_scope sc;
    memset(rt, 0, sizeof *rt);
    rt->host = (struct bbf_host *)sh->st->svc.host;
    rt->jobs = (struct bbf_jobs *)sh->st->svc.jobs;
    if (!c) return 0;
    rt->pm = c->pkgmgr;
    rt->store = c->workspace;
    if (c->workspace && c->scope.brand_id[0]) { sc = c->scope; rt->sc = &sc; }
    return rt->store && rt->sc;
}

/* BB-PRODUCT-I01: the route's content item (MEDIA-01/02 "?cnt=<uuid>", NAVIGATION_ROUTING.md §4 "ws (+ cnt filter)"):
 * the library shows exactly that item's assets and an import attaches to it. "" = the whole library (unchanged). */
static char g_cnt[37];
static void cnt_filter(bb_ma_asset *a, int *n) {
    int i, k = 0;
    if (!g_cnt[0]) return;
    for (i = 0; i < *n; i++) if (!strcmp(a[i].content_id, g_cnt)) { if (k != i) a[k] = a[i]; k++; }
    *n = k;
}
static void refresh(bb_shell *sh, const bb_ma_rt *rt, int force) {
    double now = bbf_now();
    bbf_error e;
    char *l;
    memset(&e, 0, sizeof e);
    if (bb_pkg_registry_revision() != g.deps_rev) force = 1;   /* PRV-INT01: a package mutation ended this session */
    if (force || now - g.deps_at > 5.0) {
        g.deps_rev = bb_pkg_registry_revision();
        bb_ma_engineering_trust(rt->pm);
        g.deps_bad = bb_ma_deps_check(rt->pm, 0, g.dep);
        g.deps_import_bad = bb_ma_deps_bad_for(g.dep, BB_MA_NEED_IMPORT);
        l = rt->pm ? bbf_pkg_list_json(rt->pm, &e) : NULL;
        g.nmodels = bb_ma_models_eval(l, g.model, BB_MA_MAX_MODELS);
        bbf_free(l);
        bb_ma_models_plan(rt->pm, g.model, g.nmodels);   /* exact-version plan: download size before any install */
        g.deps_at = now;
    }
    if (rt->store && (force || now - g.list_at > 0.5)) {
        int n = bb_ma_assets_list(rt->store, g.asset, BB_MA_MAX_ASSETS, &e);
        g.nassets = n < 0 ? 0 : n > BB_MA_MAX_ASSETS ? BB_MA_MAX_ASSETS : n;
        cnt_filter(g.asset, &g.nassets);
        n = bb_ma_jobs_list(rt->store, g.job, BB_MA_MAX_JOBS, &e);
        g.njobs = n < 0 ? 0 : n > BB_MA_MAX_JOBS ? BB_MA_MAX_JOBS : n;
        g.list_at = now;
    }
}

static const bb_ma_asset *asset_by_id(const char *id) { int i; for (i = 0; i < g.nassets; i++) if (!strcmp(g.asset[i].asset_id, id)) return &g.asset[i]; return NULL; }

/* MA-07: one refusal card (distinct title, body, action, icon per state) */
static void refusal_card(bb_shell *sh, int r, const char *detail) {
    cui_ctx *ui = sh->ui;
    if (r == BB_MA_R_NONE) return;
    cui_box(ui, .width = CUI_FILL, .pad = 12, .gap = 6, .radius = 10, .border = 1, .border_color = bb_c(sh, r == BB_MA_R_CANCELLED || r == BB_MA_R_INTERRUPTED ? BB_ROLE_BORDER : BB_ROLE_WARNING),
            .bg = bb_c(sh, BB_ROLE_SURFACE)) {
        cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
            bb_icon(sh, bb_ma_refusal_icon(r), 16, bb_c(sh, r == BB_MA_R_CANCELLED || r == BB_MA_R_INTERRUPTED ? BB_ROLE_TEXT_SECONDARY : BB_ROLE_WARNING));
            cui_text(ui, bb_t(sh, bb_ma_refusal_title_key(r)), .font = sh->f_semibold, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
        }
        cui_text(ui, bb_t(sh, bb_ma_refusal_body_key(r)), .size = 12.5f, .color = ma_sec(sh));
        cui_text(ui, bb_t(sh, bb_ma_refusal_action_key(r)), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT));
        if (detail && detail[0]) {   /* I04 B: the engineering detail (status code, engine message) is a secondary Details line */
            char dl[400];
            snprintf(dl, sizeof dl, "%s \xc2\xb7 %s", bb_t(sh, "ma.deps.details"), detail);
            cui_text(ui, dl, .size = 11.5f, .color = ma_sec(sh));
        }
    }
    bb_a11y(sh, 0, CUI_A11Y_STATUS, bb_t(sh, bb_ma_refusal_title_key(r)), bb_t(sh, bb_ma_refusal_body_key(r)), CUI_A11Y_LIVE_POLITE);
}

static void fact(bb_shell *sh, const char *k, const char *v) {
    cui_row(sh->ui, .gap = 8, .width = CUI_FILL) {
        cui_text(sh->ui, bb_t(sh, k), .size = 12.5f, .color = ma_sec(sh), .width = CUI_PX(120));   /* I02: muted measured < 4.5 on elevated */
        cui_text(sh->ui, v, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
    }
}

static const char *state_key(int s) {
    static char k[48];
    snprintf(k, sizeof k, "ma.state.%s", bb_ma_job_state_name(s));
    return k;
}

static void provenance(bb_shell *sh, const bb_ma_job *j) {
    char b[300], s[40];
    const bb_ma_pin *p[4];
    static const char *const K[4] = { "ma.prov.runtime", "ma.prov.media", "ma.prov.asr", "ma.prov.model" };
    int i;
    p[0] = &j->runtime; p[1] = &j->media; p[2] = &j->asr; p[3] = &j->model;
    cui_box(sh->ui, .width = CUI_FILL, .pad = 10, .gap = 4, .radius = 8, .bg = bb_c(sh, BB_ROLE_ELEVATED)) {
        cui_text(sh->ui, bb_t(sh, "ma.prov.title"), .font = sh->f_medium, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT));
        short_sha(j->asset_sha256, s, sizeof s); fact(sh, "ma.prov.asset", s);
        isolate(j->job_id, b, sizeof b); fact(sh, "ma.prov.job", b);
        for (i = 0; i < 4; i++) {
            short_sha(p[i]->manifest_sha256, s, sizeof s);
            snprintf(b, sizeof b, "%s %s \xc2\xb7 %s", p[i]->package_id, p[i]->version, s);
            fact(sh, K[i], b);
        }
        isolate(j->transcript_doc_id, b, sizeof b); fact(sh, "ma.prov.document", b);
        fact(sh, "ma.prov.timing", bb_t(sh, "ma.prov.timing_abs"));
    }
}

static void handoff(bb_shell *sh, const bb_ma_rt *rt, const bb_ma_job *j) {
    const char *db = rt->store ? bbf_store_db_path(rt->store) : NULL;
    char dir[1024], *slash;
    bbf_error e;
    memset(&e, 0, sizeof e);
    bbf_strlcpy(dir, db ? db : ".", sizeof dir);
    slash = strrchr(dir, '/');
    if (!slash) slash = strrchr(dir, '\\');
    if (slash) *slash = 0;
    snprintf(g.handoff_path, sizeof g.handoff_path, "%s/%s.transcript.json", dir, j->transcript_doc_id);
    g.handoff_rc = bb_ma_transcript_export_job(rt->store, rt->sc, j, g.handoff_path, &e);   /* whole transcript, parts verified */
    bbf_strlcpy(g.handoff_job, j->job_id, sizeof g.handoff_job);
#ifdef BB_ENG_SUBTITLE_STUDIO
    if (g.handoff_rc == BBF_OK) {   /* PR #93: the Studio imports blueberry.transcript.v1 into a NEW project (its own copy) */
        bbf_error e2;
        g.handoff_rc = bb_ss_import_file(g.handoff_path);
        /* I01: Subtitle Studio opens on the processed asset's exact content item (its projects), not on a guess */
        if (g.handoff_rc == BBF_OK) {
            char cid[37];
            bbf_strlcpy(cid, j->content_id, sizeof cid);
            bb_router_navigate_ctx(&sh->st->router, "SUB-01", NULL, 0, bb_router_uuid_ok(cid) ? cid : NULL, &e2);
        }
    }
#else
    (void)sh;
#endif
}

/* PH06-MA-I04 B: the model's display name for the primary line (the package id and version are engineering
 * identifiers: they stay in Provenance) */
static const char *model_display(bb_shell *sh, const bb_ma_pin *m) {
    const bb_ma_model_decl *md;
    int i, n = bb_ma_model_decls(&md);
    for (i = 0; i < n; i++)
        if (!strcmp(md[i].pin.package_id, m->package_id) && !strcmp(md[i].pin.version, m->version))
            return sh->st->locale == BBF_LOCALE_FA && md[i].name_fa ? md[i].name_fa : md[i].name_en ? md[i].name_en : m->package_id;
    return m->package_id;
}
/* PH06-MA-I04 B: unique accessible names for repeated row actions ("Provenance: sp_off.mkv (2)") */
static void row_action_a11y(bb_shell *sh, const char *label, const char *asset, int ordinal, int disabled) {
    char nm[480], o[16], on[32];
    snprintf(o, sizeof o, "%d", ordinal); fmt_num(sh, o, on, sizeof on);
    snprintf(nm, sizeof nm, "%.80s: %.300s (%s)", label, asset, on);
    bb_a11y(sh, cui_make_id(sh->ui, label), CUI_A11Y_BUTTON, nm, "", disabled ? CUI_A11Y_DISABLED : CUI_A11Y_FOCUSABLE);
}
static void job_row(bb_shell *sh, const bb_ma_rt *rt, const bb_ma_job *j, int ordinal) {
    cui_ctx *ui = sh->ui;
    char nm[300], stage[16] = "", line[300], pct[16];
    double pr = -1;
    int live = !bb_ma_job_terminal(j->state);
    int r = j->state == BB_MA_JOB_SUCCEEDED ? BB_MA_R_NONE : bb_ma_refusal_of(status_of(j->result), j->state);
    const char *icon = j->state == BB_MA_JOB_SUCCEEDED ? "circle-check" : j->state == BB_MA_JOB_FAILED ? "circle-alert" :
                       j->state == BB_MA_JOB_CANCELLED ? "circle-x" : j->state == BB_MA_JOB_INTERRUPTED ? "history" : "loader";
    int has_actions = (live && j->state != BB_MA_JOB_CANCEL_REQUESTED) || j->state == BB_MA_JOB_INTERRUPTED || j->state == BB_MA_JOB_FAILED ||
                      j->state == BB_MA_JOB_CANCELLED || j->state == BB_MA_JOB_SUCCEEDED;
    if (live) pr = bb_ma_job_progress(j->job_id, stage, sizeof stage);
    cui_push_id(ui, j->job_id);
    cui_column(ui, .gap = 6, .width = CUI_FILL, .pad_y = 8) {
        /* I04 filename visibility: the name and the status have the row's whole width; the actions are on their own line
         * (run 48684191228 showed "sp…" / "Co…" beside three buttons in the 380 px inspector) */
        cui_row(ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_START) {
            bb_icon(sh, icon, 16, bb_c(sh, j->state == BB_MA_JOB_SUCCEEDED ? BB_ROLE_SUCCESS : j->state == BB_MA_JOB_FAILED ? BB_ROLE_ERROR : BB_ROLE_TEXT_SECONDARY));
            cui_column(ui, .gap = 2, .width = CUI_FILL) {
                isolate(j->asset_name, nm, sizeof nm);
                cui_text(ui, nm, .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true, .direction = CUI_DIRECTION_AUTO);
                snprintf(line, sizeof line, "%s \xc2\xb7 %s \xc2\xb7 %s", bb_t(sh, state_key(j->state)), model_display(sh, &j->model),
                         bb_t(sh, !strcmp(j->language, "fa") ? "ma.lang.fa" : "ma.lang.en"));
                cui_text(ui, line, .size = 11.5f, .color = ma_sec(sh), .width = CUI_FILL);
            }
        }
        if (live) {
            char pn[400];
            snprintf(pn, sizeof pn, "%s: %s", bb_t(sh, "ma.job.transcribe"), j->asset_name);
            if (pr >= 0) {
                fmt_pct(sh, pr, pct, sizeof pct);
                cui_box(ui, .width = CUI_FILL, .id = "ma-job-progress") { cui_progress(ui, (float)pr, .height = 4); }
                snprintf(line, sizeof line, "%s \xc2\xb7 %s", bb_t(sh, stage[0] ? (!strcmp(stage, "open") ? "ma.stage.open" : !strcmp(stage, "decode") ? "ma.stage.decode" : "ma.stage.transcribe") : "ma.stage.queued"), pct);
            } else {
                bbf_strlcpy(pct, bb_t(sh, "ma.job.progress_unknown"), sizeof pct);
                cui_box(ui, .width = CUI_FILL, .id = "ma-job-progress") { cui_progress(ui, 0, .indeterminate = true, .height = 4); }   /* length unknown or not started: no number is invented */
                snprintf(line, sizeof line, "%s \xc2\xb7 %s", bb_t(sh, stage[0] ? (!strcmp(stage, "open") ? "ma.stage.open" : !strcmp(stage, "decode") ? "ma.stage.decode" : "ma.stage.transcribe") : "ma.stage.queued"),
                         bb_t(sh, "ma.job.progress_unknown"));
            }
            bb_a11y(sh, cui_make_id(ui, "ma-job-progress"), CUI_A11Y_PROGRESS, pn, pr >= 0 ? pct : bb_t(sh, "ma.job.progress_unknown"), 0u);
            cui_text(ui, line, .size = 11.5f, .color = ma_sec(sh));
        }
        if (j->retry_of[0]) {
            char n2[24], a[16];
            snprintf(a, sizeof a, "%d", j->attempt);
            fmt_num(sh, a, n2, sizeof n2);
            snprintf(line, sizeof line, "%s %s", bb_t(sh, "ma.job.attempt"), n2);
            cui_text(ui, line, .size = 11.5f, .color = ma_sec(sh));
        }
        if (has_actions) cui_row(ui, .gap = 6, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .wrap = true) {
            if (live && j->state != BB_MA_JOB_CANCEL_REQUESTED) {
                if (cui_button(ui, bb_t(sh, "ma.job.cancel"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) bb_ma_cancel(rt, j->job_id);
                row_action_a11y(sh, bb_t(sh, "ma.job.cancel"), j->asset_name, ordinal, 0);
            }
            if (j->state == BB_MA_JOB_INTERRUPTED || j->state == BB_MA_JOB_FAILED || j->state == BB_MA_JOB_CANCELLED) {
                if (cui_button(ui, bb_t(sh, "ma.job.retry"), .variant = CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM)) {
                    char jid[37];
                    bbf_error e;
                    memset(&e, 0, sizeof e);
                    g.last_rc = bb_ma_transcribe(rt, j->asset_id, j->language, &j->model, j->job_id, jid, &e);
                    bbf_strlcpy(g.last_what, "retry", sizeof g.last_what);
                    bbf_strlcpy(g.last_msg, e.message, sizeof g.last_msg);
                    g.last_refusal = bb_ma_refusal_of(g.last_rc, -1);
                    refresh(sh, rt, 1);
                }
                row_action_a11y(sh, bb_t(sh, "ma.job.retry"), j->asset_name, ordinal, 0);
            }
            if (j->state == BB_MA_JOB_SUCCEEDED) {
                if (cui_button(ui, bb_t(sh, "ma.handoff"), .variant = CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM, .icon = CUI_ICON_ARROW_UP_RIGHT)) handoff(sh, rt, j);
                row_action_a11y(sh, bb_t(sh, "ma.handoff"), j->asset_name, ordinal, 0);
                if (cui_button(ui, bb_t(sh, "ma.job.provenance"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM))
                    bbf_strlcpy(g.prov_open, strcmp(g.prov_open, j->job_id) ? j->job_id : "", sizeof g.prov_open);
                row_action_a11y(sh, bb_t(sh, "ma.job.provenance"), j->asset_name, ordinal, 0);
            }
        }
        if (r != BB_MA_R_NONE && !live) refusal_card(sh, r, j->result[0] ? j->result : NULL);
        if (!strcmp(g.prov_open, j->job_id)) provenance(sh, j);
        if (!strcmp(g.handoff_job, j->job_id)) {
            if (g.handoff_rc == BBF_OK) {
                char p[1200];
                isolate(g.handoff_path, p, sizeof p);
#ifdef BB_ENG_SUBTITLE_STUDIO
                cui_text(ui, bb_t(sh, "ma.handoff.done_studio"), .size = 12, .color = bb_c(sh, BB_ROLE_SUCCESS));
#else
                cui_text(ui, bb_t(sh, "ma.handoff.done"), .size = 12, .color = bb_c(sh, BB_ROLE_SUCCESS));
#endif
                cui_text(ui, p, .size = 11.5f, .color = ma_sec(sh));
            } else refusal_card(sh, bb_ma_refusal_of(g.handoff_rc, -1), bbf_status_name(g.handoff_rc));
        }
    }
    bb_a11y(sh, 0, CUI_A11Y_STATUS, j->asset_name, bb_t(sh, state_key(j->state)), 0);
    cui_pop_id(ui);
}

void bb_media_selftest_frame(bb_shell *sh);
/* ------------------------------------------------------------------ PH06-MA-I02 helpers */
static void fmt_bytes(bb_shell *sh, double b, char *out, size_t cap) {
    char a[48];
    if (b < 0) { bbf_strlcpy(out, bb_t(sh, "ma.unknown"), cap); return; }
    if (b >= 1024.0 * 1024.0 * 1024.0) snprintf(a, sizeof a, "%.1f GB", b / (1024.0 * 1024.0 * 1024.0));
    else if (b >= 1024.0 * 1024.0) snprintf(a, sizeof a, "%.1f MB", b / (1024.0 * 1024.0));
    else if (b >= 1024.0) snprintf(a, sizeof a, "%.0f KB", b / 1024.0);
    else snprintf(a, sizeof a, "%.0f B", b);
    fmt_num(sh, a, out, cap);
}
static void fmt_tc(bb_shell *sh, int64_t us, char *out, size_t cap) {   /* 00:00:12.480 (always left to right digits) */
    char a[48];
    long long ms, h, m, s;
    if (us < 0) us = 0;
    ms = (long long)(us / 1000); h = ms / 3600000; m = (ms / 60000) % 60; s = (ms / 1000) % 60;
    snprintf(a, sizeof a, "%02lld:%02lld:%02lld.%03lld", h, m, s, ms % 1000);
    fmt_num(sh, a, out, cap);
}
static int sel_has(const char *id) { int i; for (i = 0; i < g.nsel; i++) if (!strcmp(g.selset[i], id)) return 1; return 0; }
static void sel_toggle(const char *id) {
    int i;
    for (i = 0; i < g.nsel; i++) if (!strcmp(g.selset[i], id)) { memmove(g.selset[i], g.selset[i + 1], (size_t)(g.nsel - i - 1) * sizeof g.selset[0]); g.nsel--; return; }
    if (g.nsel < BB_MA_MAX_ASSETS) bbf_strlcpy(g.selset[g.nsel++], id, sizeof g.selset[0]);
}
static int needs_attention(int i) {
    const bb_ma_asset *a = &g.asset[i];
    return a->state == BB_MA_ASSET_UNSUPPORTED || a->state == BB_MA_ASSET_PROBE_FAILED || a->state == BB_MA_ASSET_IMPORT_INTERRUPTED ||
           a->state == BB_MA_ASSET_IMPORT_FAILED || !strcmp(g.fstate[i], "missing") || !strcmp(g.fstate[i], "stale");
}
static int jobs_for(const char *asset_id, int *succeeded) {
    int i, n = 0;
    if (succeeded) *succeeded = 0;
    for (i = 0; i < g.njobs; i++) if (!strcmp(g.job[i].asset_id, asset_id)) { n++; if (succeeded && g.job[i].state == BB_MA_JOB_SUCCEEDED && g.job[i].transcript_doc_id[0]) (*succeeded)++; }
    return n;
}
static void file_check(bb_shell *sh, const bb_ma_rt *rt) {   /* stat only (never a hash on the UI thread), every 10 s */
    double now = bbf_now();
    int i;
    (void)sh;
    if (now - g.fcheck_at < 10.0 || !rt->store || !rt->sc) return;
    g.fcheck_at = now;
    for (i = 0; i < g.nassets; i++) {
        bbf_error e;
        memset(&e, 0, sizeof e);
        g.fstate[i][0] = 0;
        if (bb_ma_asset_is_import(g.asset[i].state)) continue;
        if (bbf_asset_check(rt->store, rt->sc, g.asset[i].asset_id, 0, g.fstate[i], &e) != BBF_OK) g.fstate[i][0] = 0;
    }
}
/* frame textures (posters and the MEDIA-02 frame), made on the UI thread from the preview cache */
static cui_texture tex_for(bb_shell *sh, const bb_ma_preview *pv, int *w, int *h) {
    int i, k = -1;
    if (!pv || !pv->rgba || pv->fw <= 0) return 0;
    for (i = 0; i < MA_TEX; i++) if (!strcmp(g.tex[i].id, pv->asset_id)) k = i;
    if (k < 0) {
        k = g.tex_next++ % MA_TEX;
        if (g.tex[k].t) cui_image_destroy(sh->ui, g.tex[k].t);
        memset(&g.tex[k], 0, sizeof g.tex[k]);
        bbf_strlcpy(g.tex[k].id, pv->asset_id, sizeof g.tex[k].id);
    }
    if (!g.tex[k].t || g.tex[k].seq != pv->frame_seq) {
        if (g.tex[k].t) cui_image_destroy(sh->ui, g.tex[k].t);
        g.tex[k].t = cui_image_create(sh->ui, pv->fw, pv->fh, pv->rgba);
        g.tex[k].seq = pv->frame_seq; g.tex[k].w = pv->fw; g.tex[k].h = pv->fh;
    }
    if (w) *w = g.tex[k].w;
    if (h) *h = g.tex[k].h;
    return g.tex[k].t;
}
static void want_poster(const bb_ma_rt *rt, const bb_ma_asset *a) {   /* lazily, one poster job at a time */
    const bb_ma_preview *pv;
    bbf_error e;
    if (!a->has_video || a->state == BB_MA_ASSET_PROBING || bb_ma_asset_is_import(a->state) || g.poster_busy) return;
    pv = bb_ma_preview_get(a->asset_id);
    if (pv && pv->frame_state) return;
    memset(&e, 0, sizeof e);
    if (bb_ma_preview_frame(rt, a->asset_id, a->duration_us > 0 ? (a->start_us > 0 ? a->start_us : 0) + a->duration_us / 10 : 0, &e) == BBF_OK) g.poster_busy = 1;
}
static void open_detail(bb_shell *sh, const char *asset_id) {
    const char *p[1];
    bbf_error e;
    p[0] = asset_id;
    (void)e;
    bb_nav_go(sh, "MEDIA-02", p, 1);   /* I01: keeps the route's content item */
}
static const bb_ma_asset *current_detail(bb_shell *sh) {
    const bb_location *loc = bb_router_current(&sh->st->router);
    int i;
    for (i = 0; i < loc->nparams; i++) if (!strcmp(loc->key[i], "asset")) return asset_by_id(loc->val[i]);
    return NULL;
}
static void section_title(bb_shell *sh, const char *key) {
    cui_text(sh->ui, bb_t(sh, key), .font = sh->f_semibold, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT));
}
static void deps_row(bb_shell *sh) {   /* compact "Speech tools" status: the exact pinned engines, opens Packages */
    cui_ctx *ui = sh->ui;
    char b[160];
    cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
        bb_icon(sh, g.deps_bad ? "triangle-alert" : "circle-check", 15, bb_c(sh, g.deps_import_bad ? BB_ROLE_WARNING : g.deps_bad ? BB_ROLE_TEXT_SECONDARY : BB_ROLE_SUCCESS));
        /* PRV-R04: import/preview readiness and the optional transcription are stated separately */
        snprintf(b, sizeof b, "%s", bb_t(sh, g.deps_import_bad ? "ma.deps.not_ready" : g.deps_bad ? "ma.deps.import_ready_asr_missing" : "ma.deps.ready"));
        cui_text(ui, b, .size = 12.5f, .color = ma_sec(sh), .width = CUI_FILL);
        if (cui_button(ui, bb_t(sh, "ma.deps.details"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) g.deps_open = !g.deps_open;
    }
}
static void deps_panel(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    static const char *const NAME_KEY[BB_MA_DEP_COUNT] = { "ma.deps.runtime", "ma.deps.media", "ma.deps.asr" };
    int i;
    for (i = 0; i < BB_MA_DEP_COUNT; i++) {
        const bb_ma_dep *d = &g.dep[i];
        char b[200], s[40];
        cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .pad_y = 3) {
            cui_column(ui, .gap = 2, .width = CUI_FILL) {
                cui_text(ui, bb_t(sh, NAME_KEY[i]), .font = sh->f_medium, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT));
                short_sha(d->pin.manifest_sha256, s, sizeof s);
                snprintf(b, sizeof b, "%s %s \xc2\xb7 %s", d->pin.package_id, d->pin.version, s);
                cui_text(ui, b, .size = 11.5f, .color = ma_sec(sh));
                if (d->state == BB_MA_DEP_INCOMPATIBLE || d->state == BB_MA_DEP_INACTIVE) {
                    snprintf(b, sizeof b, "%s %s", bb_t(sh, "ma.deps.found"), d->found_version);
                    cui_text(ui, b, .size = 11.5f, .color = bb_c(sh, BB_ROLE_WARNING));
                }
            }
            cui_badge(ui, bb_t(sh, bb_ma_dep_state_key(d->state)), .dot = true, .size = CUI_SIZE_SM,
                      .tone = d->state == BB_MA_DEP_OK ? CUI_TONE_SUCCESS : d->state == BB_MA_DEP_UNKNOWN ? CUI_TONE_NEUTRAL : CUI_TONE_WARNING);
        }
    }
    if (g.deps_import_bad) refusal_card(sh, BB_MA_R_MISSING_DEPS, NULL);
    else if (g.deps_bad) cui_text(ui, bb_t(sh, "ma.deps.asr_optional"), .size = 12, .color = ma_sec(sh), .width = CUI_FILL);
}

static const char *asset_state_key(int s) {
    switch (s) {
    case BB_MA_ASSET_PROBING: return "ma.asset.probing";
    case BB_MA_ASSET_READY: return "ma.asset.ready";
    case BB_MA_ASSET_UNSUPPORTED: return "ma.asset.unsupported";
    case BB_MA_ASSET_IMPORTING: return "ma.asset.importing";
    case BB_MA_ASSET_IMPORT_INTERRUPTED: return "ma.asset.import_interrupted";
    case BB_MA_ASSET_IMPORT_CANCELLED: return "ma.asset.import_cancelled";
    case BB_MA_ASSET_IMPORT_FAILED: return "ma.asset.import_failed";
    default: return "ma.asset.probe_failed";
    }
}

/* ------------------------------------------------------------------ MEDIA-01 tile */
static void tile(bb_shell *sh, const bb_ma_rt *rt, int idx, float w) {
    cui_ctx *ui = sh->ui;
    const bb_ma_asset *a = &g.asset[idx];
    const char *fs = g.fstate[idx];
    int imp = bb_ma_asset_is_import(a->state), nsucc = 0, checked = sel_has(a->asset_id);
    char nm[300], facts[240], d[48], b[160];
    bool hit, chk = checked != 0;
    const bb_ma_preview *pv = bb_ma_preview_get(a->asset_id);
    cui_texture tx = 0;
    int tw = 0, th = 0;
    jobs_for(a->asset_id, &nsucc);
    if (!imp) want_poster(rt, a);
    if (pv && pv->frame_state == 2) tx = tex_for(sh, pv, &tw, &th);
    cui_push_id(ui, a->asset_id);
    hit = cui_card_begin(ui, &(cui_card_opts){ .id = "tile", .width = CUI_PX(w), .pad = 0.5f, .gap = 0, .hoverable = !imp, .selected = chk });
    cui_box(ui, .dir = CUI_STACK, .width = CUI_FILL, .height = CUI_PX(w * 0.5f), .bg = bb_c(sh, BB_ROLE_ELEVATED), .clip = true, .radius_tl = 10, .radius_tr = 10) {
        if (tx) {   /* the real first-tenth frame, cropped to fill (never stretched) */
            float bw = w, bh = w * 0.5f, s1 = bw / (float)tw, s2 = bh / (float)th, s = s1 > s2 ? s1 : s2;
            cui_box(ui, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER, .clip = true) {
                cui_image(ui, tx, .width = CUI_PX(tw * s), .height = CUI_PX(th * s));
            }
        } else {
            cui_box(ui, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER, .gap = 6) {
                if (a->state == BB_MA_ASSET_IMPORTING) {
                    char st[48], p2[24] = "";
                    double f = bb_ma_import_progress(a->asset_id, st, sizeof st);
                    bb_icon(sh, "fingerprint", 24, ma_sec(sh));
                    if (f >= 0) { fmt_pct(sh, f, p2, sizeof p2); snprintf(b, sizeof b, "%s %s", bb_t(sh, st[0] ? st : "ma.stage.fingerprint"), p2); }
                    else snprintf(b, sizeof b, "%s\xe2\x80\xa6", bb_t(sh, st[0] ? st : "ma.stage.register"));
                    cui_text(ui, b, .size = 11.5f, .color = ma_sec(sh));
                    cui_box(ui, .width = CUI_PX(w * 0.6f), .id = "tile-progress") { if (f >= 0) cui_progress(ui, (float)f, .height = 3); else cui_progress(ui, 0, .indeterminate = true, .height = 3); }
                    {   /* I04 B: a named progress element (which file, how far) */
                        char pn[400];
                        snprintf(pn, sizeof pn, "%s: %s", bb_t(sh, "ma.job.import"), a->name);
                        bb_a11y(sh, cui_make_id(ui, "tile-progress"), CUI_A11Y_PROGRESS, pn, f >= 0 ? p2 : bb_t(sh, "ma.job.progress_unknown"), 0u);
                    }
                } else if (!strcmp(fs, "missing") || imp) {
                    cui_badge(ui, bb_t(sh, imp ? asset_state_key(a->state) : "ma.asset.missing"), .tone = CUI_TONE_WARNING, .icon = CUI_ICON_LINK, .size = CUI_SIZE_SM);
                } else if (a->state == BB_MA_ASSET_UNSUPPORTED || a->state == BB_MA_ASSET_PROBE_FAILED) {
                    bb_icon(sh, "circle-alert", 26, ma_sec(sh));
                } else if (pv && pv->npeaks && pv->wave_state == 2) {   /* the asset's own waveform when it was extracted */
                    float mx = 0.0f, norm[BB_MA_PEAKS];
                    int q;
                    for (q = 0; q < pv->npeaks; q++) if (pv->peaks[q] > mx) mx = pv->peaks[q];
                    for (q = 0; q < pv->npeaks; q++) norm[q] = mx > 0 ? pv->peaks[q] / mx : 0.0f;
                    cui_waveform(ui, "tile-wave", norm, pv->npeaks, NULL, .width = CUI_PX(w - 24), .height = w * 0.5f - 34, .bar = 2, .gap = 1, .color = bb_c(sh, BB_ROLE_SUCCESS));
                } else bb_icon(sh, a->has_video ? "film" : "audio-lines", 28, ma_sec(sh));
            }
        }
        if (!imp) cui_box(ui, .width = CUI_FILL, .height = CUI_FILL, .pad = 8, .align = CUI_ALIGN_END, .justify = CUI_JUSTIFY_START) {
            /* selection checkbox, end corner in both directions like the design's tick */
            snprintf(b, sizeof b, "%s: %s", bb_t(sh, "ma.select"), a->name);
            cui_box(ui, .pad = 2, .radius = 6, .bg = bb_c(sh, BB_ROLE_SURFACE)) {
                if (cui_checkbox(ui, "", &chk, .disabled = false)) { sel_toggle(a->asset_id); hit = false; }
                bb_a11y(sh, 0, CUI_A11Y_CHECKBOX, b, "", chk ? CUI_A11Y_CHECKED : 0u);   /* 0 = the checkbox just drawn */
            }
        }
        if (a->duration_us > 0 && !imp) cui_box(ui, .width = CUI_FILL, .height = CUI_FILL, .pad = 8, .align = CUI_ALIGN_END, .justify = CUI_JUSTIFY_END, .direction = CUI_DIRECTION_LTR) {
            fmt_dur(sh, a->duration_us, d, sizeof d);
            cui_box(ui, .pad_x = 6, .pad_y = 2, .radius = 5, .bg = CUI_RGBA(0x000000AAu)) { cui_text(ui, d, .size = 11.5f, .font = sh->f_medium, .color = CUI_RGB(0xFFFFFFu)); }
        }
    }
    cui_column(ui, .gap = 4, .pad = 10, .width = CUI_FILL) {
        isolate(a->name, nm, sizeof nm);
        cui_text(ui, nm, .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true, .direction = CUI_DIRECTION_AUTO);
        if (imp) {
            if (a->state == BB_MA_ASSET_IMPORT_FAILED && a->probe_rc == BBF_E_CONFLICT) bbf_strlcpy(facts, bb_t(sh, "ma.asset.duplicate"), sizeof facts);
            else bbf_strlcpy(facts, bb_t(sh, asset_state_key(a->state)), sizeof facts);
        } else if (!strcmp(fs, "missing")) {
            isolate(a->path, d, sizeof d);
            snprintf(facts, sizeof facts, "%s", bb_t(sh, "ma.asset.last_seen"));
        } else if (a->state == BB_MA_ASSET_READY || a->state == BB_MA_ASSET_UNSUPPORTED) {
            char res[40] = "", fps[24] = "";
            if (a->has_video && a->disp_w > 0) { snprintf(res, sizeof res, "%d\xc3\x97%d", a->disp_w, a->disp_h); }
            if (a->has_video && a->fps_den > 0 && !a->vfr) snprintf(fps, sizeof fps, "%.0fp", (double)a->fps_num / a->fps_den);
            fmt_dur(sh, a->duration_us, d, sizeof d);
            if (res[0]) { char x[120]; snprintf(x, sizeof x, "%s%s%s \xc2\xb7 %s", res, fps[0] ? " \xc2\xb7 " : "", fps, d); fmt_num(sh, x, facts, sizeof facts); }
            else if (a->a_rate > 0) { char x[120]; snprintf(x, sizeof x, "%.0f kHz \xc2\xb7 %d ch \xc2\xb7 %s", a->a_rate / 1000.0, a->a_ch, d); fmt_num(sh, x, facts, sizeof facts); }
            else snprintf(facts, sizeof facts, "%s \xc2\xb7 %s", d, a->codec);
        } else bbf_strlcpy(facts, bb_t(sh, asset_state_key(a->state)), sizeof facts);
        cui_text(ui, facts, .size = 11.5f, .color = ma_sec(sh), .nowrap = true);
        cui_row(ui, .gap = 6, .align = CUI_ALIGN_CENTER, .wrap = true) {
            /* I04 B: every tile action has a unique accessible name ("Dismiss: sp_long.mkv"; three identical "Dismiss"
             * stops in run 48684191228's MEDIA-01 traversal) */
            if (a->state == BB_MA_ASSET_IMPORTING) {
                if (cui_button(ui, bb_t(sh, "ma.job.cancel"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) bb_ma_import_cancel(a->asset_id);
                snprintf(b, sizeof b, "%.40s: %.110s", bb_t(sh, "ma.job.cancel"), a->name);
                bb_a11y(sh, cui_make_id(ui, bb_t(sh, "ma.job.cancel")), CUI_A11Y_BUTTON, b, "", CUI_A11Y_FOCUSABLE);
            } else if (imp) {
                if (cui_button(ui, bb_t(sh, "ma.asset.dismiss"), .variant = CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM)) { bbf_error e; memset(&e, 0, sizeof e); bb_ma_asset_dismiss(rt->store, a->asset_id, &e); refresh(sh, rt, 1); }
                snprintf(b, sizeof b, "%.40s: %.110s", bb_t(sh, "ma.asset.dismiss"), a->name);
                bb_a11y(sh, cui_make_id(ui, bb_t(sh, "ma.asset.dismiss")), CUI_A11Y_BUTTON, b, "", CUI_A11Y_FOCUSABLE);
            } else if (!strcmp(fs, "missing") || !strcmp(fs, "stale")) {
                if (cui_button(ui, bb_t(sh, "ma.relink"), .variant = CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM, .icon = CUI_ICON_LINK)) { bbf_strlcpy(g.relink_id, a->asset_id, sizeof g.relink_id); g.relink_open = true; g.relink_path[0] = 0; }
                snprintf(b, sizeof b, "%.40s: %.110s", bb_t(sh, "ma.relink"), a->name);
                bb_a11y(sh, cui_make_id(ui, bb_t(sh, "ma.relink")), CUI_A11Y_BUTTON, b, "", CUI_A11Y_FOCUSABLE);
            } else {
                cui_badge(ui, bb_t(sh, asset_state_key(a->state)), .size = CUI_SIZE_SM,
                          .tone = a->state == BB_MA_ASSET_READY ? CUI_TONE_SUCCESS : a->state == BB_MA_ASSET_PROBING ? CUI_TONE_INFO : CUI_TONE_DANGER);
                if (nsucc) cui_badge(ui, bb_t(sh, "ma.asset.has_transcript"), .size = CUI_SIZE_SM, .tone = CUI_TONE_NEUTRAL, .icon = CUI_ICON_FILE_TEXT);
            }
        }
    }
    cui_card_end(ui);
    /* FINAL (runs 48679362747 / 48681545520): the tile is annotated by its own id. CUI exposes the children of a focusable
     * node only when it is a container, so the tile is a GROUP named by the asset: its selection checkbox and Relink /
     * Dismiss buttons are its own accessibility nodes (before: focus stops with no node). The earlier annotation used
     * id 0 (= the last widget drawn), which renamed the tile's last control (its checkbox, or Dismiss) to the asset name. */
    bb_a11y(sh, cui_make_id(ui, "tile"), CUI_A11Y_GROUP, a->name, bb_t(sh, imp ? asset_state_key(a->state) : "ma.open_detail"), 0u);
    cui_pop_id(ui);
    if (hit && !imp) open_detail(sh, a->asset_id);
}

/* ------------------------------------------------------------------ MEDIA-01 library */
static int type_of(const bb_ma_asset *a) { return a->has_video ? 1 : 2; }
static void library(bb_shell *sh, const bb_ma_rt *rt, float width) {
    cui_ctx *ui = sh->ui;
    int i, n = 0, cnt[3] = { 0, 0, 0 }, att = 0, shown[BB_MA_MAX_ASSETS], per;
    char t0[160], t1[160], t2[160], t3[160], t4[160], num[16], nn[48];
    const char *tabs[5];
    float tw;
    for (i = 0; i < g.nassets; i++) {
        if (!bb_ma_asset_is_import(g.asset[i].state)) { cnt[0]++; cnt[type_of(&g.asset[i])]++; }
        if (needs_attention(i)) att++;
    }
    snprintf(num, sizeof num, "%d", cnt[0]); fmt_num(sh, num, nn, sizeof nn); snprintf(t0, sizeof t0, "%s  %s", bb_t(sh, "ma.tab.all"), nn);
    snprintf(num, sizeof num, "%d", cnt[1]); fmt_num(sh, num, nn, sizeof nn); snprintf(t1, sizeof t1, "%s  %s", bb_t(sh, "ma.tab.video"), nn);
    snprintf(num, sizeof num, "%d", cnt[2]); fmt_num(sh, num, nn, sizeof nn); snprintf(t2, sizeof t2, "%s  %s", bb_t(sh, "ma.tab.audio"), nn);
    snprintf(t3, sizeof t3, "%s", bb_t(sh, "ma.tab.images"));
    snprintf(t4, sizeof t4, "%s", bb_t(sh, "ma.tab.masters"));
    tabs[0] = t0; tabs[1] = t1; tabs[2] = t2; tabs[3] = t3; tabs[4] = t4;
    cui_row(ui, .gap = 10, .width = CUI_PX(width), .align = CUI_ALIGN_CENTER, .wrap = true) {
        cui_box(ui, .min_width = 520) { cui_tabs(ui, "ma-tabs", tabs, 5, &g.tab, .variant = CUI_TABS_UNDERLINE); }
        cui_spacer(ui);
        {   /* content / location filters: no data behind them in this build -> disabled with the reason */
            static const char *const any[1] = { NULL };
            const char *c1[1], *c2[1];
            c1[0] = bb_t(sh, "ma.filter.content_any"); c2[0] = bb_t(sh, "ma.filter.location");
            (void)any;
            cui_button(ui, c1[0], .variant = CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM, .icon_right = CUI_ICON_CHEVRON_DOWN, .disabled = true, .tooltip = bb_t(sh, "ma.filter.content_why"));
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, c1[0], bb_t(sh, "ma.filter.content_why"), CUI_A11Y_DISABLED);
            cui_button(ui, c2[0], .variant = CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM, .icon_right = CUI_ICON_CHEVRON_DOWN, .disabled = true, .tooltip = bb_t(sh, "ma.filter.location_why"));
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, c2[0], bb_t(sh, "ma.filter.location_why"), CUI_A11Y_DISABLED);
        }
        {
            char lab[300];
            snprintf(num, sizeof num, "%d", att); fmt_num(sh, num, nn, sizeof nn);
            snprintf(lab, sizeof lab, "%s \xc2\xb7 %s", bb_t(sh, "ma.filter.attention"), nn);
            if (cui_button(ui, lab, .variant = g.attention ? CUI_BUTTON_PRIMARY : CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM, .icon = CUI_ICON_TRIANGLE_ALERT, .selected = g.attention))
                g.attention = !g.attention;
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, lab, "", g.attention ? CUI_A11Y_SELECTED : 0u);
        }
    }
    if (g.nsel > 0) {   /* bulk bar */
        int used = 0, k;
        for (k = 0; k < g.nsel; k++) { int s2 = 0; jobs_for(g.selset[k], &s2); used += s2; }
        cui_box(ui, .dir = CUI_ROW, .width = CUI_PX(width), .pad_x = 12, .pad_y = 6, .gap = 6, .radius = 10, .border = 1, .border_color = bb_c(sh, BB_ROLE_ACCENT),
                .bg = bb_c(sh, BB_ROLE_SURFACE), .align = CUI_ALIGN_CENTER, .wrap = true) {
            char lab[400];   /* Persian strings are long in bytes: never cut a code point */
            bool all = true;
            snprintf(num, sizeof num, "%d", g.nsel); fmt_num(sh, num, nn, sizeof nn);
            snprintf(lab, sizeof lab, "%s %s", nn, bb_t(sh, "ma.bulk.selected"));
            if (cui_checkbox(ui, lab, &all, .disabled = false)) g.nsel = 0;   /* unticking clears the selection */
            cui_button(ui, bb_t(sh, "ma.bulk.attach"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon = CUI_ICON_LINK, .disabled = true, .tooltip = bb_t(sh, "ma.bulk.attach_why"));
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ma.bulk.attach"), bb_t(sh, "ma.bulk.attach_why"), CUI_A11Y_DISABLED);
            cui_button(ui, bb_t(sh, "ma.bulk.tag"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon = CUI_ICON_TAG, .disabled = true, .tooltip = bb_t(sh, "ma.bulk.tag_why"));
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ma.bulk.tag"), bb_t(sh, "ma.bulk.tag_why"), CUI_A11Y_DISABLED);
            cui_button(ui, bb_t(sh, "ma.bulk.proxies"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon = CUI_ICON_LAYERS, .disabled = true, .tooltip = bb_t(sh, "ma.bulk.proxies_why"));
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ma.bulk.proxies"), bb_t(sh, "ma.bulk.proxies_why"), CUI_A11Y_DISABLED);
            if (cui_button(ui, bb_t(sh, "ma.bulk.remove"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon = CUI_ICON_TRASH_2)) g.remove_open = true;
            snprintf(num, sizeof num, "%d", used); fmt_num(sh, num, nn, sizeof nn);
            snprintf(lab, sizeof lab, "%s %s", nn, count_t(sh, used, "ma.bulk.used_in"));
            cui_text(ui, lab, .size = 11.5f, .color = ma_sec(sh));
        }
    }
    for (i = 0; i < g.nassets; i++) {
        const bb_ma_asset *a = &g.asset[i];
        if (g.tab == 1 && (bb_ma_asset_is_import(a->state) || !a->has_video)) continue;
        if (g.tab == 2 && (bb_ma_asset_is_import(a->state) || a->has_video)) continue;
        if (g.tab >= 3) continue;
        if (g.attention && !needs_attention(i)) continue;
        shown[n++] = i;
    }
    if (g.tab >= 3 || (!n && g.nassets)) {
        cui_box(ui, .width = CUI_PX(width), .pad = 28, .bg = bb_c(sh, BB_ROLE_SURFACE), .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .radius = 12) {
            cui_empty_state(ui, bb_t(sh, g.tab == 3 ? "ma.empty.images" : g.tab == 4 ? "ma.empty.masters" : "ma.empty.filter"),
                            .icon = g.tab == 3 ? CUI_ICON_IMAGE : g.tab == 4 ? CUI_ICON_BADGE_CHECK : CUI_ICON_FILTER,
                            .description = bb_t(sh, g.tab == 3 ? "ma.empty.images_desc" : g.tab == 4 ? "ma.empty.masters_desc" : "ma.empty.filter_desc"));
        }
        return;
    }
    if (!g.nassets) {
        cui_box(ui, .width = CUI_PX(width), .pad = 32, .bg = bb_c(sh, BB_ROLE_SURFACE), .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .radius = 12) {
            if (cui_empty_state(ui, bb_t(sh, "ma.empty.title"), .icon = CUI_ICON_UPLOAD, .description = bb_t(sh, "ma.empty.desc"),
                                .action = g.deps_import_bad ? NULL : bb_t(sh, "ma.import")))
                g.import_open = true;
        }
        return;
    }
    per = (int)((width + 12.0f) / (200.0f + 12.0f));
    if (per > 5) per = 5;
    if (per < 1) per = 1;
    tw = (width - 12.0f * (float)(per - 1)) / (float)per;
    for (i = 0; i < n; i += per) cui_row(ui, .gap = 12, .width = CUI_PX(width), .align = CUI_ALIGN_START) {
        int k;
        for (k = i; k < n && k < i + per; k++) tile(sh, rt, shown[k], tw);
    }
}
static void storage_panel(bb_shell *sh, const bb_ma_rt *rt) {
    cui_ctx *ui = sh->ui;
    uint64_t freeb = 0;
    double orig = 0;
    int i, docs = 0;
    char v[64];
    const char *db = rt->store ? bbf_store_db_path(rt->store) : NULL;
    for (i = 0; i < g.nassets; i++) if (!bb_ma_asset_is_import(g.asset[i].state) && g.asset[i].size > 0) orig += (double)g.asset[i].size;
    for (i = 0; i < g.njobs; i++) if (g.job[i].state == BB_MA_JOB_SUCCEEDED) docs += g.job[i].nparts > 0 ? g.job[i].nparts : g.job[i].transcript_doc_id[0] ? 1 : 0;
    bb_panel_begin_id(sh, "ma-storage", bb_t(sh, "ma.storage.title"), "hard-drive");
    cui_row(ui, .gap = 8, .width = CUI_FILL) {
        cui_text(ui, bb_t(sh, "ma.storage.free"), .size = 12.5f, .color = ma_sec(sh), .width = CUI_FILL);
        char dir[1100];
        bbf_strlcpy(dir, db ? db : "", sizeof dir);
        { char *a1 = strrchr(dir, '/'), *a2 = strrchr(dir, '\\'), *cut = a1 > a2 ? a1 : a2; if (cut) *cut = 0; }
        if (db && bbf_disk_free_bytes(dir, &freeb) == BBF_OK) fmt_bytes(sh, (double)freeb, v, sizeof v); else bbf_strlcpy(v, bb_t(sh, "ma.unknown"), sizeof v);
        cui_text(ui, v, .size = 12.5f, .font = sh->f_medium, .color = bb_c(sh, BB_ROLE_TEXT));
    }
    cui_separator(ui);
    cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
        cui_column(ui, .gap = 1, .width = CUI_FILL) {
            cui_text(ui, bb_t(sh, "ma.storage.originals"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT));
            cui_text(ui, bb_t(sh, "ma.storage.not_stored"), .size = 11, .color = ma_sec(sh));
        }
        fmt_bytes(sh, orig, v, sizeof v);
        cui_text(ui, v, .size = 12.5f, .color = ma_sec(sh));
    }
    cui_separator(ui);
    cui_row(ui, .gap = 8, .width = CUI_FILL) {
        char a[16];
        cui_text(ui, bb_t(sh, "ma.storage.transcripts"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
        snprintf(a, sizeof a, "%d", docs); fmt_num(sh, a, v, sizeof v);
        cui_text(ui, v, .size = 12.5f, .color = ma_sec(sh));
    }
    cui_separator(ui);
    cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
        cui_column(ui, .gap = 1, .width = CUI_FILL) {
            cui_text(ui, bb_t(sh, "ma.storage.previews"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT));
            cui_text(ui, bb_t(sh, "ma.storage.memory_only"), .size = 11, .color = ma_sec(sh));
        }
        fmt_bytes(sh, 0, v, sizeof v);
        cui_text(ui, v, .size = 12.5f, .color = ma_sec(sh));
    }
    cui_button(ui, bb_t(sh, "ma.storage.clear"), .variant = CUI_BUTTON_SECONDARY, .icon = CUI_ICON_TRASH_2, .full_width = true, .disabled = true, .tooltip = bb_t(sh, "ma.storage.clear_why"));
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ma.storage.clear"), bb_t(sh, "ma.storage.clear_why"), CUI_A11Y_DISABLED);
    cui_text(ui, bb_t(sh, "ma.storage.never_sources"), .size = 11.5f, .color = ma_sec(sh));
    cui_separator(ui);
    deps_row(sh);
    if (g.deps_open || g.deps_bad) deps_panel(sh);
    bb_panel_end(sh);
}
static void attention_card(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    int i, miss = 0, intr = 0;
    char b[200], a[16], n[24];
    for (i = 0; i < g.nassets; i++) {
        if (!strcmp(g.fstate[i], "missing") || !strcmp(g.fstate[i], "stale")) miss++;
        if (g.asset[i].state == BB_MA_ASSET_IMPORT_INTERRUPTED) intr++;
    }
    if (!miss && !intr && !g.recover_n) return;
    cui_box(ui, .width = CUI_FILL, .pad = 14, .gap = 6, .radius = 12, .border = 1, .border_color = bb_c(sh, BB_ROLE_WARNING), .bg = bb_c(sh, BB_ROLE_SURFACE)) {
        if (miss) {
            cui_row(ui, .gap = 8, .width = CUI_FILL) {
                bb_icon(sh, "link", 15, bb_c(sh, BB_ROLE_WARNING));
                snprintf(a, sizeof a, "%d", miss); fmt_num(sh, a, n, sizeof n);
                snprintf(b, sizeof b, "%s %s", n, count_t(sh, miss, "ma.attn.missing"));
                cui_text(ui, b, .size = 12.5f, .font = sh->f_medium, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
            }
            cui_text(ui, bb_t(sh, "ma.attn.missing_desc"), .size = 12, .color = ma_sec(sh));
        }
        if (intr) {
            cui_row(ui, .gap = 8, .width = CUI_FILL) {
                bb_icon(sh, "history", 15, bb_c(sh, BB_ROLE_WARNING));
                snprintf(a, sizeof a, "%d", intr); fmt_num(sh, a, n, sizeof n);
                snprintf(b, sizeof b, "%s %s", n, count_t(sh, intr, "ma.attn.imports"));
                cui_text(ui, b, .size = 12.5f, .font = sh->f_medium, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
            }
        }
        if (g.recover_n > 0) {
            snprintf(a, sizeof a, "%d", g.recover_n); fmt_num(sh, a, n, sizeof n);
            snprintf(b, sizeof b, "%s %s", n, count_t(sh, g.recover_n, "ma.jobs.recovered"));
            cui_text(ui, b, .size = 12, .color = ma_sec(sh));
        }
    }
}

/* ------------------------------------------------------------------ OV-06 import / relink */
static int known_media(const char *p) {
    static const char *const EXT[] = { ".mp4", ".mov", ".mkv", ".webm", ".m4v", ".avi", ".mts", ".wav", ".mp3", ".m4a", ".aac", ".opus", ".ogg", ".flac", ".wma", NULL };
    const char *dot = strrchr(p, '.');
    char e[8] = "";
    int i;
    if (!dot || strlen(dot) >= sizeof e) return 0;
    for (i = 0; dot[i]; i++) e[i] = (char)(dot[i] >= 'A' && dot[i] <= 'Z' ? dot[i] + 32 : dot[i]);
    e[i] = 0;
    for (i = 0; EXT[i]; i++) if (!strcmp(e, EXT[i])) return 1;
    return 0;
}
static void queue_add(const bb_ma_rt *rt, const char *path) {
    int i;
    bbf_error e;
    if (!path || !path[0] || g.nq >= MA_QUEUE) return;
    for (i = 0; i < g.nq; i++) if (!strcmp(g.q[i].path, path)) return;
    bbf_strlcpy(g.q[g.nq].path, path, sizeof g.q[g.nq].path);
    g.q[g.nq].on = known_media(path);
    memset(&e, 0, sizeof e);
    bb_ma_precheck(rt, path, &e);
    g.nq++;
}
static void import_dialog(bb_shell *sh, const bb_ma_rt *rt) {
    cui_ctx *ui = sh->ui;
    int i, nsel = 0;
    char lab[96], a[16], n[24];
    if (!g.import_open) { g.nq = 0; return; }
    for (i = 0; i < cui_dropped_file_count(ui); i++) queue_add(rt, cui_dropped_file(ui, i));
    cui_dialog(ui, bb_t(sh, "ma.import.title"), &g.import_open, .width = 720) {
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ma.close"), "", 0u);   /* the dialog's own close button (UIA name) */
        cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_END) {
            cui_input(ui, "ma-import-path", g.import_path, sizeof g.import_path, .label = bb_t(sh, "ma.import.path"),
                      .placeholder = "C:\\Media\\interview.mp4", .autofocus = true, .width = CUI_FILL);
            bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "ma.import.path"), g.import_path, 0u);
            btn_a11y(sh, bb_t(sh, "ma.import.add"), !g.import_path[0]);
            if (cui_button(ui, bb_t(sh, "ma.import.add"), .variant = CUI_BUTTON_SECONDARY, .disabled = !g.import_path[0])) { queue_add(rt, g.import_path); g.import_path[0] = 0; }
#if defined(BB_UI_WIN32)
            if (cui_button(ui, bb_t(sh, "ma.import.browse"), .variant = CUI_BUTTON_SECONDARY, .icon = CUI_ICON_FOLDER_OPEN)) {
                char out[1024] = "";
                cui_file_dialog_opts fo;
                memset(&fo, 0, sizeof fo);
                fo.kind = CUI_FILE_OPEN; fo.title = bb_t(sh, "ma.import.title"); fo.filter_name = bb_t(sh, "ma.import.filter");
                fo.filter = "mp4;mov;mkv;webm;m4v;avi;mts;wav;mp3;m4a;aac;opus;ogg;flac;wma";
                if (cui_app_file_dialog(NULL, &fo, out, sizeof out)) queue_add(rt, out);
            }
#endif
        }
        cui_text(ui, bb_t(sh, "ma.import.hint"), .size = 11.5f, .color = ma_sec(sh));
        cui_box(ui, .width = CUI_FILL, .min_height = 160, .pad = 6, .gap = 0, .radius = 10, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER)) {
            if (!g.nq) cui_box(ui, .width = CUI_FILL, .height = CUI_PX(140), .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER, .gap = 6) {
                bb_icon(sh, "upload", 22, ma_sec(sh));
                cui_text(ui, bb_t(sh, "ma.import.drop"), .size = 12.5f, .color = ma_sec(sh));
            }
            for (i = 0; i < g.nq; i++) {
                bb_ma_asset f;
                int st = bb_ma_precheck_get(g.q[i].path, &f);
                char nm[300], facts[200], d[48];
                bool on;
                memset(&f, 0, sizeof f);
                st = bb_ma_precheck_get(g.q[i].path, &f);
                if (st == 3 || st == 4) g.q[i].on = 0;
                on = g.q[i].on != 0;
                cui_push_id_int(ui, i);
                if (i) cui_separator(ui);
                cui_row(ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .pad = 8) {
                    if (cui_checkbox(ui, "", &on, .disabled = st == 3 || st == 4 || st == 1)) g.q[i].on = on;
                    bb_a11y(sh, 0, CUI_A11Y_CHECKBOX, base_of(g.q[i].path), "", (on ? CUI_A11Y_CHECKED : 0u) |
                            (st == 3 || st == 4 || st == 1 ? CUI_A11Y_DISABLED : CUI_A11Y_FOCUSABLE));   /* an unsupported file cannot be ticked */
                    bb_icon(sh, st == 2 && f.has_video ? "film" : "audio-lines", 18, ma_sec(sh));
                    cui_column(ui, .gap = 2, .width = CUI_FILL) {
                        isolate(base_of(g.q[i].path), nm, sizeof nm);
                        cui_text(ui, nm, .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true, .direction = CUI_DIRECTION_AUTO);
                        if (st == 2 || st == 3) {
                            fmt_dur(sh, f.duration_us, d, sizeof d);
                            if (f.has_video && f.disp_w) { char x[120]; snprintf(x, sizeof x, "%d\xc3\x97%d \xc2\xb7 %s \xc2\xb7 %s", f.disp_w, f.disp_h, d, f.vcodec); fmt_num(sh, x, facts, sizeof facts); }
                            else snprintf(facts, sizeof facts, "%s \xc2\xb7 %s", d, f.codec[0] ? f.codec : f.container);
                        } else bbf_strlcpy(facts, bb_t(sh, st == 1 ? "ma.import.checking" : "ma.import.unreadable"), sizeof facts);
                        cui_text(ui, facts, .size = 11.5f, .color = ma_sec(sh), .nowrap = true);
                    }
                    if (st == 1) cui_spinner(ui, 14, .style = (cui_spinner_style)0);
                    else cui_badge(ui, bb_t(sh, st == 2 ? "ma.import.ok" : st == 3 ? "ma.asset.unsupported" : "ma.import.unsupported"), .size = CUI_SIZE_SM,
                                   .tone = st == 2 ? CUI_TONE_SUCCESS : CUI_TONE_DANGER);
                    if (cui_button(ui, "", .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon = CUI_ICON_X, .tooltip = bb_t(sh, "ma.import.remove_row"))) {
                        memmove(&g.q[i], &g.q[i + 1], (size_t)(g.nq - i - 1) * sizeof g.q[0]); g.nq--;
                    }
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ma.import.remove_row"), base_of(g.q[i < g.nq ? i : 0].path), 0u);
                }
                cui_pop_id(ui);
                if (on) nsel++;
            }
        }
        cui_checkbox(ui, bb_t(sh, "ma.import.rights"), &g.rights, .disabled = false);
        {
            bool loc = false;
            cui_checkbox(ui, bb_t(sh, "ma.import.location"), &loc, .disabled = true);
            bb_a11y(sh, 0, CUI_A11Y_CHECKBOX, bb_t(sh, "ma.import.location"), bb_t(sh, "ma.import.location_why"), CUI_A11Y_DISABLED);
            /* the reason is information, not part of the inactive control: readable secondary text (>= 4.5:1) */
            cui_text(ui, bb_t(sh, "ma.import.location_why"), .size = 11.5f, .color = ma_sec(sh));
        }
        cui_text(ui, bb_t(sh, "ma.import.consent"), .size = 11.5f, .color = ma_sec(sh));
        if (g.last_refusal != BB_MA_R_NONE && !strcmp(g.last_what, "import")) refusal_card(sh, g.last_refusal, g.last_msg);
        cui_dialog_footer(ui) {
            cui_button(ui, bb_t(sh, "ma.import.attach_new"), .variant = CUI_BUTTON_SECONDARY, .icon = CUI_ICON_LINK, .disabled = true, .tooltip = bb_t(sh, "ma.bulk.attach_why"));
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ma.import.attach_new"), bb_t(sh, "ma.bulk.attach_why"), CUI_A11Y_DISABLED);
            cui_spacer(ui);
            if (cui_button(ui, bb_t(sh, "ma.cancel"), .variant = CUI_BUTTON_GHOST)) g.import_open = false;
            snprintf(a, sizeof a, "%d", nsel); fmt_num(sh, a, n, sizeof n);
            snprintf(lab, sizeof lab, "%s %s %s", bb_t(sh, "ma.import.go_n"), n, bb_t(sh, nsel == 1 ? "ma.import.file" : "ma.import.files"));
            btn_a11y(sh, lab, !nsel || !g.rights);
            if (cui_button(ui, lab, .variant = CUI_BUTTON_PRIMARY, .disabled = !nsel || !g.rights)) {
                for (i = 0; i < g.nq; i++) if (g.q[i].on) {
                    char aid[37];
                    bb_ma_dep d2[BB_MA_DEP_COUNT];
                    bbf_error e;
                    memset(&e, 0, sizeof e);
                    g.last_rc = bb_ma_import_into(rt, g.q[i].path, g_cnt, aid, d2, &e);   /* I01: "" = a new item (unchanged) */
                    bbf_strlcpy(g.last_what, "import", sizeof g.last_what);
                    bbf_strlcpy(g.last_msg, e.message, sizeof g.last_msg);
                    g.last_refusal = bb_ma_refusal_of(g.last_rc, -1);
                    if (g.last_rc != BBF_OK) break;
                }
                if (g.last_rc == BBF_OK) { g.import_open = false; g.nq = 0; refresh(sh, rt, 1); }
            }
        }
    }
}
static void relink_dialog(bb_shell *sh, const bb_ma_rt *rt) {
    cui_ctx *ui = sh->ui;
    const bb_ma_asset *a = asset_by_id(g.relink_id);
    char t[400], nm[300], msg[300];
    int rr = bb_ma_relink_result(msg, sizeof msg);
    if (!g.relink_open || !a) return;
    isolate(a->name, nm, sizeof nm);
    snprintf(t, sizeof t, "%s %s", bb_t(sh, "ma.relink.title"), nm);
    cui_dialog(ui, t, &g.relink_open, .width = 600, .description = bb_t(sh, "ma.relink.desc")) {
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ma.close"), "", 0u);   /* the dialog's own close button (UIA name) */
        cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_END) {
            cui_input(ui, "ma-relink-path", g.relink_path, sizeof g.relink_path, .label = bb_t(sh, "ma.relink.new_path"), .autofocus = true, .width = CUI_FILL);
            bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "ma.relink.new_path"), g.relink_path, 0u);
#if defined(BB_UI_WIN32)
            if (cui_button(ui, bb_t(sh, "ma.import.browse"), .variant = CUI_BUTTON_SECONDARY, .icon = CUI_ICON_FOLDER_OPEN)) {
                cui_file_dialog_opts fo;
                memset(&fo, 0, sizeof fo);
                fo.kind = CUI_FILE_OPEN; fo.title = t;
                cui_app_file_dialog(NULL, &fo, g.relink_path, sizeof g.relink_path);
            }
#endif
        }
        if (g.relink_started && rr == 1000) cui_progress(ui, 0, .indeterminate = true, .height = 3, .label = bb_t(sh, "ma.relink.checking"));
        else if (g.relink_started && rr == BBF_OK) cui_text(ui, bb_t(sh, "ma.relink.done"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_SUCCESS));
        else if (g.relink_started) refusal_card(sh, bb_ma_refusal_of(rr, -1), msg);
        cui_dialog_footer(ui) {
            if (cui_button(ui, bb_t(sh, g.relink_started && rr == BBF_OK ? "ma.done" : "ma.cancel"), .variant = CUI_BUTTON_GHOST)) { g.relink_open = false; g.relink_started = 0; }
            btn_a11y(sh, bb_t(sh, "ma.relink.go"), !g.relink_path[0] || (g.relink_started && rr == 1000));
            if (cui_button(ui, bb_t(sh, "ma.relink.go"), .variant = CUI_BUTTON_PRIMARY, .disabled = !g.relink_path[0] || (g.relink_started && rr == 1000))) {
                bbf_error e;
                memset(&e, 0, sizeof e);
                if (bb_ma_relink(rt, a->asset_id, g.relink_path, &e) == BBF_OK) g.relink_started = 1;
                else { g.relink_started = 1; }
                g.fcheck_at = 0;
            }
        }
    }
}
static void remove_dialog(bb_shell *sh, const bb_ma_rt *rt) {
    cui_ctx *ui = sh->ui;
    int k, used = 0;
    char b[300], a[16], n[24];
    if (!g.remove_open) return;
    for (k = 0; k < g.nsel; k++) { int s2 = 0; jobs_for(g.selset[k], &s2); used += s2; }
    cui_dialog(ui, bb_t(sh, "ma.remove.title"), &g.remove_open, .width = 520) {
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ma.close"), "", 0u);   /* the dialog's own close button (UIA name) */
        snprintf(a, sizeof a, "%d", g.nsel); fmt_num(sh, a, n, sizeof n);
        snprintf(b, sizeof b, "%s %s", n, count_t(sh, g.nsel, "ma.remove.count"));
        cui_text(ui, b, .size = 13, .font = sh->f_medium, .color = bb_c(sh, BB_ROLE_TEXT));
        snprintf(a, sizeof a, "%d", used); fmt_num(sh, a, n, sizeof n);
        snprintf(b, sizeof b, "%s %s", n, count_t(sh, used, "ma.remove.impact"));
        cui_text(ui, b, .size = 12.5f, .color = ma_sec(sh));
        cui_text(ui, bb_t(sh, "ma.remove.keeps"), .size = 12.5f, .color = ma_sec(sh));
        cui_dialog_footer(ui) {
            if (cui_button(ui, bb_t(sh, "ma.cancel"), .variant = CUI_BUTTON_GHOST)) g.remove_open = false;
            if (cui_button(ui, bb_t(sh, "ma.remove.go"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_TRASH_2)) {
                for (k = 0; k < g.nsel; k++) { bbf_error e; memset(&e, 0, sizeof e); bb_ma_asset_remove_record(rt->store, g.selset[k], &e); }
                g.nsel = 0; g.remove_open = false; refresh(sh, rt, 1);
            }
        }
    }
}
/* ------------------------------------------------------------------ OV-10 transcription setup */
static double measured_rtf(const char *package_id) {   /* seconds of work per second of audio, from this PC's own jobs */
    int i, n = 0;
    double sum = 0;
    for (i = 0; i < g.njobs; i++) {
        const bb_ma_job *j = &g.job[i];
        const bb_ma_asset *a = asset_by_id(j->asset_id);
        if (j->state != BB_MA_JOB_SUCCEEDED || strcmp(j->model.package_id, package_id) || !a || a->duration_us <= 0 || j->finished_ms <= j->started_ms) continue;
        sum += (double)(j->finished_ms - j->started_ms) / 1000.0 / ((double)a->duration_us / 1e6);
        n++;
    }
    return n ? sum / n : -1;
}
static void tx_dialog(bb_shell *sh, const bb_ma_rt *rt) {
    cui_ctx *ui = sh->ui;
    const bb_ma_asset *a = asset_by_id(g.sel);
    const char *langs[2];
    char title[400], nm[300], b[300];
    int i, rec = -1;
    if (!g.tx_open || !a) return;
    isolate(a->name, nm, sizeof nm);
    snprintf(title, sizeof title, "%s \xe2\x80\x9c%s\xe2\x80\x9d", bb_t(sh, "ma.tx.title"), nm);
    for (i = 0; i < g.nmodels && rec < 0; i++) if (g.model[i].state == BB_MA_DEP_OK && bb_ma_model_supports(g.model[i].decl, LANGS[g.lang])) rec = i;
    cui_dialog(ui, title, &g.tx_open, .width = 760) {
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ma.close"), "", 0u);   /* the dialog's own close button (UIA name) */
        langs[0] = bb_t(sh, "ma.lang.fa"); langs[1] = bb_t(sh, "ma.lang.en");
        cui_row(ui, .gap = 14, .width = CUI_FILL, .align = CUI_ALIGN_START) {
            cui_column(ui, .gap = 4, .width = CUI_FILL) {
                cui_select(ui, "ma-tx-lang", langs, 2, &g.lang, .label = bb_t(sh, "ma.tx.language"), .width = CUI_FILL);
                cui_text(ui, bb_t(sh, "ma.tx.language_note"), .size = 11.5f, .color = ma_sec(sh));
            }
            cui_column(ui, .gap = 4, .width = CUI_FILL) {
                cui_text(ui, bb_t(sh, "ma.tx.script"), .size = 12.5f, .font = sh->f_medium, .color = bb_c(sh, BB_ROLE_TEXT));
                cui_text(ui, bb_t(sh, "ma.tx.script_none"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
                cui_text(ui, bb_t(sh, "ma.tx.script_why"), .size = 11.5f, .color = ma_sec(sh));
            }
        }
        cui_text(ui, bb_t(sh, "ma.tx.model"), .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
        for (i = 0; i < g.nmodels; i++) {
            const bb_ma_model *m = &g.model[i];
            int ok_lang = bb_ma_model_supports(m->decl, LANGS[g.lang]);
            char line[300], sz[48];
            bool sel = g.model_sel == i;
            cui_push_id_int(ui, i);
            if (cui_card_begin(ui, &(cui_card_opts){ .width = CUI_FILL, .pad = 10, .gap = 2, .hoverable = true, .selected = sel })) g.model_sel = i;
            cui_row(ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                cui_radio(ui, bb_rtl(sh) ? m->decl->name_fa : m->decl->name_en, &g.model_sel, i, .disabled = false);
                cui_spacer(ui);
                if (i == rec) cui_badge(ui, bb_t(sh, "ma.tx.recommended"), .size = CUI_SIZE_SM, .tone = CUI_TONE_ACCENT);
                if (m->state == BB_MA_DEP_OK) cui_badge(ui, bb_t(sh, bb_ma_dep_state_key(m->state)), .size = CUI_SIZE_SM, .tone = CUI_TONE_SUCCESS);
#ifdef BB_HAVE_PREP
                /* PRV-INT01 (Issue #136 D): an issued ASR model is prepared on this device (R09); the picker opens the one
                 * preparation workflow (Packages, Models prepared on this device) and never starts a preparation itself */
                else if (cui_button(ui, bb_t(sh, "ma.tx.prepare"), .variant = CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM, .tooltip = bb_t(sh, "ma.tx.prepare_why"))) {
                    bbf_error e;
                    g.tx_open = false;
                    bb_models_request_focus();
                    bb_router_navigate_id(&sh->st->router, "SET-02", NULL, 0, &e);
                }
#else
                else if (cui_button(ui, bb_t(sh, "ma.tx.install"), .variant = CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM, .tooltip = bb_t(sh, "ma.tx.install_why"))) {
                    bbf_error e;
                    g.tx_open = false;
                    bb_router_navigate_id(&sh->st->router, "SET-02", NULL, 0, &e);   /* OV-05 path: the exact version, user-confirmed */
                }
#endif
            }
            if (m->state == BB_MA_DEP_OK) { fmt_mb(sh, m->disk_bytes, sz, sizeof sz); snprintf(line, sizeof line, "%s %s \xc2\xb7 %s \xc2\xb7 %s %s", m->pin.package_id, m->pin.version, bb_t(sh, "ma.tx.local"), bb_t(sh, "ma.tx.on_disk"), sz); }
            else if (m->download_bytes >= 0) { fmt_mb(sh, m->download_bytes, sz, sizeof sz); snprintf(line, sizeof line, "%s %s \xc2\xb7 %s %s", m->pin.package_id, m->pin.version, bb_t(sh, "ma.tx.download"), sz); }
            else snprintf(line, sizeof line, "%s %s \xc2\xb7 %s", m->pin.package_id, m->pin.version, bb_t(sh, "ma.tx.size_unknown"));
            cui_text(ui, line, .size = 11.5f, .color = ma_sec(sh));
            if (!ok_lang) cui_text(ui, bb_t(sh, "ma.tx.lang_unsupported"), .size = 11.5f, .color = bb_c(sh, BB_ROLE_WARNING));
            cui_card_end(ui);
            cui_pop_id(ui);
        }
        cui_box(ui, .dir = CUI_ROW, .width = CUI_FILL, .pad = 10, .gap = 10, .radius = 10, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .align = CUI_ALIGN_CENTER) {
            int z = 0;
            cui_radio(ui, "", &z, 1, .disabled = true);
            cui_column(ui, .gap = 2, .width = CUI_FILL) {
                cui_text(ui, bb_t(sh, "ma.tx.cloud"), .size = 13, .color = ma_sec(sh));
                cui_text(ui, bb_t(sh, "ma.tx.cloud_why"), .size = 11.5f, .color = ma_sec(sh));
            }
            cui_text(ui, bb_t(sh, "ma.tx.unavailable"), .size = 12, .font = sh->f_medium, .color = ma_sec(sh));
            bb_a11y(sh, 0, CUI_A11Y_RADIO, bb_t(sh, "ma.tx.cloud"), bb_t(sh, "ma.tx.cloud_why"), CUI_A11Y_DISABLED);
        }
        cui_text(ui, bb_t(sh, "ma.tx.glossary"), .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
        cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
            cui_button(ui, bb_t(sh, "ma.tx.glossary_add"), .variant = CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM, .icon = CUI_ICON_PLUS, .disabled = true, .tooltip = bb_t(sh, "ma.tx.glossary_why"));
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ma.tx.glossary_add"), bb_t(sh, "ma.tx.glossary_why"), CUI_A11Y_DISABLED);
            cui_text(ui, bb_t(sh, "ma.tx.glossary_why"), .size = 11.5f, .color = ma_sec(sh), .width = CUI_FILL);
        }
        if (g.last_refusal != BB_MA_R_NONE && !strcmp(g.last_what, "transcribe")) refusal_card(sh, g.last_refusal, g.last_msg);
        cui_dialog_footer(ui) {
            const bb_ma_model *m = g.model_sel >= 0 && g.model_sel < g.nmodels ? &g.model[g.model_sel] : NULL;
            double rtf = m ? measured_rtf(m->pin.package_id) : -1;
            if (rtf > 0 && a->duration_us > 0) {
                char e2[48], x2[32];
                int64_t eta = (int64_t)(rtf * (double)a->duration_us);
                if (eta < 60000000) { snprintf(x2, sizeof x2, "%d s", (int)(eta / 1000000) + 1); fmt_num(sh, x2, e2, sizeof e2); }
                else fmt_dur(sh, eta, e2, sizeof e2);
                snprintf(b, sizeof b, "%s \xc2\xb7 ~%s \xc2\xb7 %s", bb_t(sh, "ma.tx.runs_local"), e2, bb_t(sh, "ma.tx.nothing_leaves"));
            } else snprintf(b, sizeof b, "%s \xc2\xb7 %s \xc2\xb7 %s", bb_t(sh, "ma.tx.runs_local"), bb_t(sh, "ma.tx.time_unknown"), bb_t(sh, "ma.tx.nothing_leaves"));
            cui_text(ui, b, .size = 12, .color = ma_sec(sh));
            cui_spacer(ui);
            if (cui_button(ui, bb_t(sh, "ma.cancel"), .variant = CUI_BUTTON_SECONDARY)) g.tx_open = false;
            btn_a11y(sh, bb_t(sh, "ma.tx.start"), !m || m->state != BB_MA_DEP_OK || !bb_ma_model_supports(m ? m->decl : NULL, LANGS[g.lang]));
            if (cui_button(ui, bb_t(sh, "ma.tx.start"), .variant = CUI_BUTTON_PRIMARY, .disabled = !m || m->state != BB_MA_DEP_OK || !bb_ma_model_supports(m ? m->decl : NULL, LANGS[g.lang]))) {
                char jid[37];
                bbf_error e;
                memset(&e, 0, sizeof e);
                g.last_rc = bb_ma_transcribe(rt, a->asset_id, LANGS[g.lang], &m->pin, NULL, jid, &e);
                bbf_strlcpy(g.last_what, "transcribe", sizeof g.last_what);
                bbf_strlcpy(g.last_msg, e.message, sizeof g.last_msg);
                g.last_refusal = bb_ma_refusal_of(g.last_rc, -1);
                if (g.last_rc == BBF_OK) { g.tx_open = false; refresh(sh, rt, 1); }
            }
        }
    }
}
/* ------------------------------------------------------------------ MEDIA-02 asset detail / preview */
typedef struct ruler_p { int64_t dur_us, start_us; cui_color c; cui_font f; int digits; int locale; } ruler_p;
static void paint_ruler(cui_ctx *ui, cui_rect r, void *user) {   /* time axis: always left to right */
    ruler_p *p = (ruler_p *)user;
    int i, n = 8;
    for (i = 0; i <= n; i++) {
        char a[24];
        long long s = (long long)((p->start_us + p->dur_us * i / n) / 1000000);
        float x = r.x + r.w * (float)i / (float)n;
        if (s >= 3600) snprintf(a, sizeof a, "%lld:%02lld:%02lld", s / 3600, (s / 60) % 60, s % 60); else snprintf(a, sizeof a, "%lld:%02lld", s / 60, s % 60);
        cui_draw_line(ui, (cui_vec2){ x, r.y + r.h - 4 }, (cui_vec2){ x, r.y + r.h }, 1, p->c);
        cui_draw_text(ui, p->f, 11, (cui_vec2){ i == n ? x - 30 : x + 2, r.y }, p->c, a, (int)strlen(a));
    }
}
/* PH06-MA-I04 B3: the waveform timeline with a visible playhead. Before, the position was shown only by the colour of
 * the bars left of it (cui_waveform), which is colour alone and was not visible at all in the captures. Now a 2 px
 * playhead line in the text colour with a 1 px surface halo crosses the whole waveform and carries a handle at the top;
 * played bars and the rest keep >= 3:1 against the surface (WCAG 1.4.11), and the focus ring is drawn when the
 * timeline has keyboard focus (Left / Right move the position, as before). Audio playback stays disabled. */
typedef struct wave_p { const float *peaks; int n; float prog; cui_color played, rest, line, halo, ring; int focus; } wave_p;
#define MA_WAVE_HANDLE 10.0f
static void paint_wave(cui_ctx *ui, cui_rect r, void *user) {
    wave_p *p = (wave_p *)user;
    float bar = 2.0f, gap = 1.0f, top = r.y + MA_WAVE_HANDLE + 2.0f, h = r.h - MA_WAVE_HANDLE - 2.0f, x0, used, px;
    int nb = (int)((r.w + gap) / (bar + gap)), k;
    if (p->focus) cui_draw_rect_border(ui, (cui_rect){ r.x - 2, r.y - 2, r.w + 4, r.h + 4 }, CUI_CORNERS(6), CUI_RGBA(0u), p->ring, 2.0f);
    if (nb > 0 && p->n > 0) {
        used = nb * (bar + gap) - gap; x0 = r.x + (r.w - used) * 0.5f;
        for (k = 0; k < nb; k++) {
            int a = k * p->n / nb, b = (k + 1) * p->n / nb, i;
            float v = 0, bh, x = x0 + k * (bar + gap);
            if (b <= a) b = a + 1;
            for (i = a; i < b && i < p->n; i++) if (p->peaks[i] > v) v = p->peaks[i];
            bh = h * (v < 0 ? 0 : v > 1 ? 1 : v); if (bh < bar) bh = bar;
            cui_draw_rect(ui, (cui_rect){ x, top + (h - bh) * 0.5f, bar, bh }, CUI_CORNERS(1), x + bar * 0.5f <= r.x + r.w * p->prog ? p->played : p->rest);
        }
    }
    px = r.x + r.w * (p->prog < 0 ? 0 : p->prog > 1 ? 1 : p->prog);
    cui_draw_rect(ui, (cui_rect){ px - 2.0f, top, 4.0f, h }, CUI_CORNERS(0), p->halo);
    cui_draw_rect(ui, (cui_rect){ px - 1.0f, top, 2.0f, h }, CUI_CORNERS(0), p->line);
    cui_draw_rect(ui, (cui_rect){ px - MA_WAVE_HANDLE * 0.5f, r.y, MA_WAVE_HANDLE, MA_WAVE_HANDLE }, CUI_CORNERS(3), p->line);
}
static void probe_section(bb_shell *sh, const bb_ma_asset *a) {
    char b[160], d[48];
    section_title(sh, "ma.probe.title");
    isolate(a->container[0] ? a->container : "-", b, sizeof b); fact(sh, "ma.detail.container", b);
    if (a->has_video) {
        char x[120];
        snprintf(x, sizeof x, "%s \xc2\xb7 %d\xc3\x97%d", a->vcodec[0] ? a->vcodec : "-", a->width, a->height); fmt_num(sh, x, b, sizeof b); fact(sh, "ma.probe.video", b);
        if (a->vfr) bbf_strlcpy(b, bb_t(sh, "ma.probe.vfr"), sizeof b);
        else if (a->fps_den > 0) { snprintf(x, sizeof x, "%d/%d \xc2\xb7 CFR", a->fps_num, a->fps_den); fmt_num(sh, x, b, sizeof b); }
        else bbf_strlcpy(b, bb_t(sh, "ma.unknown"), sizeof b);
        fact(sh, "ma.probe.fps", b);
        if (a->tb_den > 0) { snprintf(x, sizeof x, "%d/%d", a->tb_num, a->tb_den); fmt_num(sh, x, b, sizeof b); fact(sh, "ma.probe.timebase", b); }
        snprintf(x, sizeof x, "%d\xc2\xb0", a->rotation); fmt_num(sh, x, b, sizeof b); fact(sh, "ma.probe.rotation", b);
    }
    if (a->audio_stream >= 0) {
        char x[120];
        snprintf(x, sizeof x, "%s \xc2\xb7 %.0f kHz \xc2\xb7 %d ch", a->codec, a->a_rate / 1000.0, a->a_ch); fmt_num(sh, x, b, sizeof b);
        fact(sh, "ma.detail.audio", b);
    } else fact(sh, "ma.detail.audio", bb_t(sh, "ma.asset.unsupported"));
    fmt_tc(sh, a->duration_us, d, sizeof d); fact(sh, "ma.detail.duration", a->duration_us >= 0 ? d : bb_t(sh, "ma.unknown"));
    fmt_bytes(sh, (double)a->size, b, sizeof b); fact(sh, "ma.probe.size", b);
}
static void identity_section(bb_shell *sh, const bb_ma_asset *a) {
    cui_ctx *ui = sh->ui;
    char b[1100], d[64];
    section_title(sh, "ma.identity.title");
    cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
        cui_text(ui, bb_t(sh, "ma.identity.fingerprint"), .size = 12.5f, .color = ma_sec(sh), .width = CUI_PX(120));
        snprintf(d, sizeof d, "sha256 %.6s\xe2\x80\xa6%s", a->sha256, strlen(a->sha256) == 64 ? a->sha256 + 60 : "");
        cui_text(ui, d, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL, .direction = CUI_DIRECTION_LTR);
        if (cui_button(ui, bb_t(sh, "ma.identity.copy_short"), .variant = CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM, .icon = CUI_ICON_COPY, .tooltip = bb_t(sh, "ma.identity.copy"))) { cui_set_clipboard_text(ui, a->sha256); g.copied_at = bbf_now(); }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ma.identity.copy"), a->sha256, 0u);
    }
    if (bbf_now() - g.copied_at < 2.0) cui_text(ui, bb_t(sh, "ma.identity.copied"), .size = 11.5f, .color = bb_c(sh, BB_ROLE_SUCCESS));
    isolate(a->path, b, sizeof b);
    cui_row(ui, .gap = 8, .width = CUI_FILL) {   /* a path has no spaces to wrap at: one line, ellipsis, full value for UIA */
        cui_text(ui, bb_t(sh, "ma.identity.path"), .size = 12.5f, .color = ma_sec(sh), .width = CUI_PX(120));
        cui_text(ui, b, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL, .nowrap = true, .direction = CUI_DIRECTION_AUTO);
    }
    if (a->imported_ms > 0) {
        time_t t = (time_t)(a->imported_ms / 1000);
        struct tm tmv;
        char x[48];
        { struct tm *lt = localtime(&t); if (lt) tmv = *lt; else memset(&tmv, 0, sizeof tmv); }   /* UI thread only */
        strftime(x, sizeof x, "%Y-%m-%d %H:%M", &tmv);
        fmt_num(sh, x, d, sizeof d);
        fact(sh, "ma.identity.imported", d);
    }
    fact(sh, "ma.detail.original", bb_t(sh, "ma.detail.original_kept"));
    snprintf(d, sizeof d, "%.8s\xe2\x80\xa6", a->content_id[0] ? a->content_id : "-");
    fact(sh, "ma.used.content", d);   /* I04 B: moved here from "Used in" (secondary, with the other identifiers) */
}
static void used_in_section(bb_shell *sh, const bb_ma_asset *a) {
    cui_ctx *ui = sh->ui;
    int i, n = 0;
    char b[200], c[64];
    section_title(sh, "ma.used.title");
    (void)c;   /* I04 B: the content item's id is an engineering identifier; it is listed under Identity */
    cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
        bb_icon(sh, "file", 15, ma_sec(sh));
        cui_text(ui, bb_t(sh, "ma.used.own_content"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
    }
    for (i = 0; i < g.njobs; i++) if (!strcmp(g.job[i].asset_id, a->asset_id) && g.job[i].state == BB_MA_JOB_SUCCEEDED) n++;
    {
        char x[16], y[24];
        snprintf(x, sizeof x, "%d", n); fmt_num(sh, x, y, sizeof y);
        snprintf(b, sizeof b, "%s %s", y, count_t(sh, n, "ma.used.transcripts"));
        cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
            bb_icon(sh, "file-text", 15, ma_sec(sh));
            cui_text(ui, b, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
        }
    }
    cui_text(ui, bb_t(sh, "ma.used.authority"), .size = 11.5f, .color = ma_sec(sh));
}
static void detail_page(bb_shell *sh, const bb_ma_rt *rt, float room) {
    cui_ctx *ui = sh->ui;
    const bb_ma_asset *a = current_detail(sh);
    const bb_ma_preview *pv;
    float side = room >= 1100.0f ? 380.0f : room, left = room >= 1100.0f ? room - side - 16.0f : room;
    int64_t start, dur;
    char b[200], t1[48], t2[48];
    int i;
    if (!a) {
        cui_box(ui, .width = CUI_PX(room), .pad = 32, .bg = bb_c(sh, BB_ROLE_SURFACE), .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .radius = 12) {
            cui_empty_state(ui, bb_t(sh, "ma.detail.none"), .icon = CUI_ICON_SEARCH, .description = bb_t(sh, "ma.detail.none_desc"));
        }
        return;
    }
    bbf_strlcpy(g.sel, a->asset_id, sizeof g.sel);
    pv = bb_ma_preview_get(a->asset_id);
    start = a->start_us > 0 ? a->start_us : 0;
    dur = a->duration_us > 0 ? a->duration_us : 0;
    if (g.ph_asset[0] == 0 || strcmp(g.ph_asset, a->asset_id)) { bbf_strlcpy(g.ph_asset, a->asset_id, sizeof g.ph_asset); g.playhead = start; g.ph_req = -2; }
    /* previews on demand: the frame at the playhead (video) and the waveform (audio) - jobs with progress and cancel */
    if (a->has_video && g.ph_req != g.playhead && (!pv || pv->frame_state != 1)) {
        bbf_error e; memset(&e, 0, sizeof e);
        if (bb_ma_preview_frame(rt, a->asset_id, g.playhead, &e) == BBF_OK) g.ph_req = g.playhead;
    }
    if (a->audio_stream >= 0 && (!pv || !pv->wave_state)) { bbf_error e; memset(&e, 0, sizeof e); bb_ma_preview_waveform(rt, a->asset_id, &e); }
    pv = bb_ma_preview_get(a->asset_id);
    g.detail_id = cui_make_id(ui, "ma-detail");   /* I05: the page's own row and timeline, for the focus reveal */
    g.timeline_id = cui_make_id(ui, "ma-timeline");
    cui_row(ui, .gap = 16, .width = CUI_PX(room), .align = CUI_ALIGN_START, .wrap = room < 1100.0f, .id = "ma-detail") {
        cui_column(ui, .gap = 12, .width = CUI_PX(left)) {
            /* preview panel */
            cui_box(ui, .width = CUI_FILL, .pad = 14, .gap = 10, .radius = 12, .bg = bb_c(sh, BB_ROLE_SURFACE), .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER)) {
                static const char *ASP[3] = { "16:9", "9:16", "1:1" };
                const char *fit[2];
                fit[0] = bb_t(sh, "ma.preview.fit"); fit[1] = bb_t(sh, "ma.preview.crop");
                cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .wrap = true) {
                    char x[64];
                    if (a->has_video && a->disp_w) { snprintf(x, sizeof x, "%s %d\xc3\x97%d", bb_t(sh, "ma.preview.original"), a->disp_w, a->disp_h); fmt_num(sh, x, b, sizeof b); }
                    else bbf_strlcpy(b, bb_t(sh, a->has_video ? "ma.preview.original_plain" : "ma.preview.audio_only"), sizeof b);
                    cui_badge(ui, b, .size = CUI_SIZE_SM, .tone = CUI_TONE_NEUTRAL);
                    cui_badge(ui, bb_t(sh, "ma.preview.no_proxy"), .size = CUI_SIZE_SM, .tone = CUI_TONE_NEUTRAL);
                    cui_spacer(ui);
                    if (a->has_video) {
                        cui_segmented(ui, "ma-aspect", ASP, 3, &g.aspect, .size = CUI_SIZE_SM);
                        cui_segmented(ui, "ma-fit", fit, 2, &g.fit, .size = CUI_SIZE_SM);
                    }
                }
                {
                    float sw = left - 28.0f, shh = sw * 9.0f / 16.0f;
                    if (shh > 460.0f) shh = 460.0f;
                    cui_box(ui, .width = CUI_FILL, .height = CUI_PX(shh), .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER, .bg = bb_c(sh, BB_ROLE_BACKGROUND), .radius = 8, .clip = true, .direction = CUI_DIRECTION_LTR) {
                        int tw = 0, th = 0;
                        cui_texture tx = pv && pv->frame_state >= 2 && pv->rgba ? tex_for(sh, pv, &tw, &th) : 0;
                        if (a->has_video && tx) {
                            float ar = g.aspect == 0 ? 16.0f / 9.0f : g.aspect == 1 ? 9.0f / 16.0f : 1.0f;
                            float fh = shh - 8, fw = fh * ar, s, iw, ih;
                            if (fw > sw - 8) { fw = sw - 8; fh = fw / ar; }
                            s = g.fit == 0 ? ((float)fw / tw < (float)fh / th ? (float)fw / tw : (float)fh / th) : ((float)fw / tw > (float)fh / th ? (float)fw / tw : (float)fh / th);
                            iw = tw * s; ih = th * s;
                            cui_box(ui, .width = CUI_PX(fw), .height = CUI_PX(fh), .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER, .clip = true, .border = 1,
                                    .border_color = bb_c(sh, BB_ROLE_BORDER), .bg = CUI_RGB(0x000000u)) {
                                cui_image(ui, tx, .width = CUI_PX(iw), .height = CUI_PX(ih));
                            }
                        } else if (a->has_video) {
                            if (pv && pv->frame_state == 1) cui_spinner(ui, 22, .style = (cui_spinner_style)0);
                            else { bb_icon(sh, "film", 30, ma_sec(sh)); cui_text(ui, bb_t(sh, "ma.preview.frame_failed"), .size = 12, .color = ma_sec(sh)); }
                        } else {
                            bb_icon(sh, "audio-lines", 34, ma_sec(sh));
                            cui_text(ui, bb_t(sh, "ma.preview.audio_only_desc"), .size = 12.5f, .color = ma_sec(sh));
                        }
                    }
                }
            }
            /* transport + timeline (time axis left to right in both locales) */
            cui_box(ui, .width = CUI_FILL, .pad = 14, .gap = 8, .radius = 12, .bg = bb_c(sh, BB_ROLE_SURFACE), .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .direction = CUI_DIRECTION_LTR,
                    .id = "ma-timeline") {
                int64_t step = a->has_video && a->fps_num > 0 && !a->vfr ? 1000000LL * a->fps_den / a->fps_num : 1000000LL;
                cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                    /* I02-CONT A: each transport button in its own id scope (three "" labels shared one id: one
                     * focus stop, one hover state and three accessible nodes all named "Next frame") */
                    cui_push_id(ui, "ma-tr-back");
                    if (cui_button(ui, "", .variant = CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM, .icon = CUI_ICON_SKIP_BACK, .tooltip = bb_t(sh, "ma.transport.back"))) { g.playhead -= step; if (g.playhead < start) g.playhead = start; }
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ma.transport.back"), "", CUI_A11Y_FOCUSABLE);
                    cui_pop_id(ui);
                    cui_push_id(ui, "ma-tr-play");
                    cui_button(ui, "", .variant = CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM, .icon = CUI_ICON_PLAY, .disabled = true, .tooltip = bb_t(sh, "ma.transport.play_why"));
                    bb_a11y(sh, cui_make_id(ui, ""), CUI_A11Y_BUTTON, bb_t(sh, "ma.transport.play"), bb_t(sh, "ma.transport.play_why"), CUI_A11Y_DISABLED);
                    cui_pop_id(ui);
                    cui_push_id(ui, "ma-tr-fwd");
                    if (cui_button(ui, "", .variant = CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM, .icon = CUI_ICON_SKIP_FORWARD, .tooltip = bb_t(sh, "ma.transport.fwd"))) { g.playhead += step; if (dur && g.playhead > start + dur - step) g.playhead = start + dur - step; }
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ma.transport.fwd"), "", CUI_A11Y_FOCUSABLE);
                    cui_pop_id(ui);
                    fmt_tc(sh, g.playhead, t1, sizeof t1); fmt_tc(sh, start + dur, t2, sizeof t2);
                    snprintf(b, sizeof b, "%s / %s", t1, t2);
                    cui_text(ui, b, .size = 13, .font = sh->f_medium, .tabular = true, .color = bb_c(sh, BB_ROLE_TEXT));
                    if (a->has_video && a->fps_num > 0 && !a->vfr) {
                        char x[64];
                        long long fr = (long long)((g.playhead - start) * a->fps_num / (1000000LL * a->fps_den));
                        snprintf(x, sizeof x, "%s %lld \xc2\xb7 %d/%d", bb_t(sh, "ma.transport.frame"), fr, a->fps_num, a->fps_den);
                        fmt_num(sh, x, b, sizeof b);
                        cui_text(ui, b, .size = 11.5f, .color = ma_sec(sh));
                    }
                    cui_spacer(ui);
                    bb_icon(sh, "volume-x", 16, ma_sec(sh));
                    cui_text(ui, bb_t(sh, "ma.transport.no_audio_out"), .size = 11.5f, .color = ma_sec(sh));
                }
                if (dur > 0) {
                    ruler_p rp;
                    rp.dur_us = dur; rp.start_us = start; rp.c = cui_color_of(ui, ma_sec(sh)); rp.f = sh->f_regular; rp.digits = 0; rp.locale = 0;
                    {
                        cui_canvas_result rr = cui_canvas(ui, "ma-ruler", CUI_FILL, CUI_PX(18), paint_ruler, &rp, sizeof rp);
                        if (rr.rect.w > 0) bb_media_selftest_geom("ruler", rr.rect, "");   /* I04: its time labels are measured as text */
                    }
                }
                if (pv && pv->wave_state == 2 && pv->npeaks) {
                    static float norm[BB_MA_PEAKS];   /* read by the paint callback at the end of this frame */
                    float prog = dur > 0 ? (float)((double)(g.playhead - start) / (double)dur) : 0.0f, mx = 0.0f;
                    const uint32_t *tc = bb_theme_colors(&sh->st->theme, 1);
                    cui_id wid = cui_make_id(ui, "ma-wave");
                    cui_canvas_opts co;
                    cui_canvas_result cr;
                    wave_p wp;
                    int q, focused = cui_focused_id(ui) == wid;
                    for (q = 0; q < pv->npeaks; q++) if (pv->peaks[q] > mx) mx = pv->peaks[q];
                    for (q = 0; q < pv->npeaks; q++) norm[q] = mx > 0 ? pv->peaks[q] / mx : 0.0f;   /* drawn relative to the file's own peak */
                    if (prog < 0) prog = 0;
                    if (prog > 1) prog = 1;
                    if (focused && dur > 0) {   /* Left / Right: 5 % of the length (the former cui_waveform step), always left to right */
                        if (cui_key_pressed(ui, CUI_KEY_RIGHT)) prog = prog + 0.05f > 1 ? 1 : prog + 0.05f;
                        if (cui_key_pressed(ui, CUI_KEY_LEFT)) prog = prog - 0.05f < 0 ? 0 : prog - 0.05f;
                        g.playhead = start + (int64_t)((double)prog * (double)dur);
                    }
                    memset(&wp, 0, sizeof wp);
                    wp.peaks = norm; wp.n = pv->npeaks; wp.prog = prog; wp.focus = cui_focus_visible(ui, wid);
                    wp.played = bb_rgb(bb_color_fix_contrast(tc[BB_ROLE_SUCCESS], tc[BB_ROLE_SURFACE], 3.4));
                    wp.rest = bb_rgb(bb_color_fix_contrast(tc[BB_ROLE_TEXT_MUTED], tc[BB_ROLE_SURFACE], 3.4));
                    wp.line = bb_rgb(tc[BB_ROLE_TEXT]);
                    wp.halo = bb_rgb(tc[BB_ROLE_SURFACE]);
                    wp.ring = bb_rgb(tc[BB_ROLE_ACCENT]);
                    memset(&co, 0, sizeof co);
                    co.focusable = true;
                    cr = cui_canvas_ex(ui, "ma-wave", CUI_FILL, CUI_PX(84 + MA_WAVE_HANDLE + 2), paint_wave, &wp, sizeof wp, &co);
                    if (cr.pressed && cr.rect.w > 0 && dur > 0) {   /* click or drag on the waveform moves the position */
                        float v = cr.mouse.x / cr.rect.w;
                        v = v < 0 ? 0 : v > 1 ? 1 : v;
                        g.playhead = start + (int64_t)((double)v * (double)dur);
                    }
                    fmt_tc(sh, g.playhead, t1, sizeof t1);
                    bb_a11y(sh, wid, CUI_A11Y_SLIDER, bb_t(sh, "ma.wave.position"), t1, CUI_A11Y_FOCUSABLE);
                    if (cr.rect.w > 0) {   /* self-test geometry for the non-text contrast measurement (WCAG 1.4.11) */
                        float px = cr.rect.x + cr.rect.w * prog;
                        bb_media_selftest_geom("wave", (cui_rect){ cr.rect.x, cr.rect.y + MA_WAVE_HANDLE + 2, cr.rect.w, cr.rect.h - MA_WAVE_HANDLE - 2 }, "");
                        bb_media_selftest_geom("playhead_line", (cui_rect){ px - 1.0f, cr.rect.y + MA_WAVE_HANDLE + 2, 2.0f, cr.rect.h - MA_WAVE_HANDLE - 2 }, t1);
                        bb_media_selftest_geom("playhead_handle", (cui_rect){ px - MA_WAVE_HANDLE * 0.5f, cr.rect.y, MA_WAVE_HANDLE, MA_WAVE_HANDLE }, t1);
                    }
                    snprintf(t1, sizeof t1, "%.1f dBFS", pv->peak_dbfs);
                    fmt_num(sh, t1, t2, sizeof t2);
                    snprintf(b, sizeof b, "%s \xc2\xb7 %s %s", bb_t(sh, "ma.wave.caption"), bb_t(sh, "ma.wave.peak"), t2);
                    cui_text(ui, b, .size = 11.5f, .color = ma_sec(sh));
                } else if (pv && pv->wave_state == 1) {
                    char p2[24];
                    fmt_pct(sh, pv->wave_frac > 0 ? pv->wave_frac : 0, p2, sizeof p2);
                    cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                        snprintf(b, sizeof b, "%s %s", bb_t(sh, "ma.wave.extracting"), p2);
                        cui_column(ui, .width = CUI_FILL, .gap = 4) {
                            cui_text(ui, b, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT));
                            cui_box(ui, .width = CUI_FILL, .id = "ma-wave-progress") { cui_progress(ui, (float)(pv->wave_frac > 0 ? pv->wave_frac : 0), .height = 4); }
                            bb_a11y(sh, cui_make_id(ui, "ma-wave-progress"), CUI_A11Y_PROGRESS, bb_t(sh, "ma.wave.extracting"), p2, 0u);
                        }
                        if (cui_button(ui, bb_t(sh, "ma.job.cancel"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) bb_ma_preview_cancel(a->asset_id);
                    }
                } else if (a->audio_stream >= 0) {
                    cui_text(ui, bb_t(sh, pv && pv->wave_state == 4 ? "ma.wave.cancelled" : "ma.wave.failed"), .size = 11.5f, .color = ma_sec(sh));
                    if (cui_button(ui, bb_t(sh, "ma.wave.retry"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) { bbf_error e; memset(&e, 0, sizeof e); bb_ma_preview_waveform(rt, a->asset_id, &e); }
                }
            }
        }
        cui_column(ui, .gap = 12, .width = CUI_PX(side)) {
            cui_box(ui, .width = CUI_FILL, .pad = 16, .gap = 7, .radius = 12, .bg = bb_c(sh, BB_ROLE_SURFACE), .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER)) {
                probe_section(sh, a);
                cui_separator(ui);
                identity_section(sh, a);
                cui_separator(ui);
                used_in_section(sh, a);
                cui_separator(ui);
                section_title(sh, "ma.proxy.title");
                cui_text(ui, bb_t(sh, "ma.proxy.none"), .size = 12.5f, .color = ma_sec(sh));
                if (a->state == BB_MA_ASSET_UNSUPPORTED) refusal_card(sh, BB_MA_R_UNSUPPORTED_MEDIA, NULL);
            }
            bb_panel_begin_id(sh, "ma-jobs", bb_t(sh, "ma.jobs.title"), "list-checks");
            if (g.last_refusal != BB_MA_R_NONE && !strcmp(g.last_what, "retry")) refusal_card(sh, g.last_refusal, g.last_msg);
            {
                int n = 0;
                for (i = 0; i < g.njobs; i++) if (!strcmp(g.job[i].asset_id, a->asset_id)) {
                    if (n++) cui_separator(ui);
                    job_row(sh, rt, &g.job[i], n);
                }
                if (!n) cui_text(ui, bb_t(sh, "ma.jobs.empty"), .size = 12.5f, .color = ma_sec(sh));
            }
            cui_text(ui, bb_t(sh, "ma.jobs.footer"), .size = 11.5f, .color = ma_sec(sh));
            bb_panel_end(sh);
        }
    }
}

/* ------------------------------------------------------------------ shared header (title/breadcrumb + actions)
 * PH06-MA-I04 B4: at 1280x720 the header ran out of room and CUI shrank every fitting element, so the actions read
 * "Import me…", "Reli…", "Transc…" (run 48684191228). Now the action buttons keep their natural width (they never
 * shrink), and below 1440 px of window width the header itself is laid out compactly: the MEDIA-02 title is the file
 * name (the Back control and the selected sidebar entry already say "Media library"), the engineering badge uses its
 * short wording and "Open in Subtitle Studio" its short label; every compact control keeps its full accessible name. */
#define MA_HEADER_COMPACT_BELOW 1440.0f
static int header_compact(bb_shell *sh) { return cui_viewport_size(sh->ui).x < MA_HEADER_COMPACT_BELOW; }
static float btn_natural_w(bb_shell *sh, const char *label, int has_icon) {   /* cui_button's own metrics (size MD) */
    const cui_theme *th = cui_theme_get(sh->ui);
    float fs = th->text_body * (th->font_scale > 0 ? th->font_scale : 1.0f);
    cui_text_metrics m = cui_measure_text(sh->ui, CUI_FONT_MEDIUM, fs, label, (int)strlen(label));
    return (float)(int)(m.width + 2.0f * 14.0f + (has_icon ? 16.0f + 6.0f : 0.0f) + 6.999f);   /* +6: rounding and shaping slack */
}
static bool header_btn(bb_shell *sh, const char *label, const char *full_name, int variant, const char *icon, int disabled) {
    cui_ctx *ui = sh->ui;
    bool hit = cui_button(ui, label, .variant = (cui_button_variant)variant, .icon = icon, .disabled = disabled != 0,
                          .width = CUI_PX(btn_natural_w(sh, label, icon != NULL)));
    bb_a11y(sh, cui_make_id(ui, label), CUI_A11Y_BUTTON, full_name, "", disabled ? CUI_A11Y_DISABLED : CUI_A11Y_FOCUSABLE);
    bb_media_selftest_geom("header_action", cui_last_rect(ui), full_name);
    return hit && !disabled;
}
int bb_media_header(bb_shell *sh, int screen, char *title, size_t tcap, char *sub, size_t scap) {
    if (screen == bb_router_find_id("MEDIA-01")) { bbf_strlcpy(sub, bb_t(sh, "ma.subtitle"), scap); (void)title; (void)tcap; return 1; }
    if (screen == bb_router_find_id("MEDIA-02")) {
        const bb_ma_asset *a = current_detail(sh);
        char nm[300];
        isolate(a ? a->name : "", nm, sizeof nm);
        if (header_compact(sh)) bbf_strlcpy(title, nm, tcap);
        else snprintf(title, tcap, "%s / %s", bb_t(sh, "screen.MEDIA-01"), nm);
        return 1;
    }
    return 0;
}
void bb_media_header_actions(bb_shell *sh, int screen) {
    cui_ctx *ui = sh->ui;
    bb_ma_rt rt;
    int have = rt_get(sh, &rt), compact = header_compact(sh);
    cui_badge(ui, bb_t(sh, compact ? "ma.engineering_short" : "ma.engineering"), .tone = CUI_TONE_VIOLET, .size = CUI_SIZE_SM);
    if (screen == bb_router_find_id("MEDIA-01")) {
        if (header_btn(sh, bb_t(sh, "ma.import"), bb_t(sh, "ma.import"), CUI_BUTTON_PRIMARY, CUI_ICON_UPLOAD, !have || g.deps_import_bad != 0 || (bb_router_current(&sh->st->router)->cnt[0] && bb_nav_resolve(bb_router_current(&sh->st->router)->cnt, 0, NULL) != BB_NAV_LIVE)))   /* I01: no import for an unusable item */
            { g.import_open = true; g.last_refusal = BB_MA_R_NONE; g.rights = false; }
    } else if (screen == bb_router_find_id("MEDIA-02")) {
        const bb_ma_asset *a = current_detail(sh);
        int succ = 0, i, last = -1;
        if (!a) return;
        jobs_for(a->asset_id, &succ);
        for (i = 0; i < g.njobs && last < 0; i++) if (!strcmp(g.job[i].asset_id, a->asset_id) && g.job[i].state == BB_MA_JOB_SUCCEEDED && g.job[i].transcript_doc_id[0]) last = i;
        if (header_btn(sh, bb_t(sh, "ma.relink"), bb_t(sh, "ma.relink"), CUI_BUTTON_GHOST, CUI_ICON_LINK, 0)) { bbf_strlcpy(g.relink_id, a->asset_id, sizeof g.relink_id); g.relink_open = true; g.relink_path[0] = 0; g.relink_started = 0; }
        if (header_btn(sh, bb_t(sh, "ma.transcribe"), bb_t(sh, "ma.transcribe"), last >= 0 ? CUI_BUTTON_SECONDARY : CUI_BUTTON_PRIMARY, CUI_ICON_AUDIO_LINES,
                       a->state != BB_MA_ASSET_READY || g.deps_bad != 0))
            { g.tx_open = true; g.last_rc = 0; g.last_refusal = BB_MA_R_NONE; }
        if (last >= 0 && header_btn(sh, bb_t(sh, compact ? "ma.handoff_short" : "ma.handoff"), bb_t(sh, "ma.handoff"), CUI_BUTTON_PRIMARY, CUI_ICON_ARROW_UP_RIGHT, 0)) handoff(sh, &rt, &g.job[last]);
    }
    cui_gap(ui, 6);
}

/* ------------------------------------------------------------------ page */
void bb_view_media(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    bb_ma_rt rt;
    const bbf_ui_context *c = bb_services_context();
    const bb_location *loc = bb_router_current(&sh->st->router);
    int have = rt_get(sh, &rt), detail = loc->index == bb_router_find_id("MEDIA-02"), i, nav = BB_NAV_NONE;
    if (strcmp(g_cnt, loc->cnt)) { bbf_strlcpy(g_cnt, loc->cnt, sizeof g_cnt); g.list_at = 0; g.sel[0] = 0; g.nsel = 0; }   /* I01 */
    if (c && (c->generation != g.gen || strcmp(g.ws, c->scope.workspace_id) || strcmp(g.brand, c->scope.brand_id)) && !bb_ma_pending()) {
        g.gen = c->generation;
        bbf_strlcpy(g.ws, c->scope.workspace_id, sizeof g.ws);
        bbf_strlcpy(g.brand, c->scope.brand_id, sizeof g.brand);
        g.recovered = 0; g.nassets = g.njobs = 0; g.sel[0] = 0; g.deps_at = 0; g.nsel = 0; g.fcheck_at = 0;
    }
    if (have && !g.recovered && !bb_ma_pending()) {   /* restart recovery: interrupted records shown as such, never rerun */
        bbf_error e;
        memset(&e, 0, sizeof e);
        g.recover_n = bb_ma_jobs_recover(rt.store, &e);
        memset(&e, 0, sizeof e);
        bb_ma_assets_recover(rt.store, &e);   /* I02: an import running at exit is shown as interrupted, never as an asset */
        memset(&e, 0, sizeof e);
        if (rt.sc) bb_ma_pins_reconcile(rt.store, rt.sc, &e);   /* INT01: a pin lost to a failure or a death after commit */
        /* I03: a transcript's parts and the record naming them commit in one transaction, so a restart has nothing to
         * reconcile or clean up (the CONT-B pending/cleanup path is retired; earlier engineering records are read as is) */
        g.recovered = 1;
    }
    bb_ma_poll(&rt);
    refresh(sh, &rt, 0);
    file_check(sh, &rt);
    g.poster_busy = 0;
    for (i = 0; i < g.nassets; i++) { const bb_ma_preview *pv = bb_ma_preview_get(g.asset[i].asset_id); if (pv && pv->frame_state == 1) g.poster_busy = 1; }
    if (bb_ma_pending()) sh->pending_wake = sh->pending_wake > 0 && sh->pending_wake < 0.1f ? sh->pending_wake : 0.1f;
    if (g_cnt[0]) {   /* I01: the content item this page is for, before any availability state (stated with it);
                       * a deleted / other-scope / unknown item gets no page, no import */
        nav = bb_nav_context_bar(sh, g_cnt);
        if (nav != BB_NAV_LIVE) return;
    }
    if (!rt.host || !rt.jobs) {
        cui_box(ui, .width = CUI_FILL, .pad = 32, .bg = bb_c(sh, BB_ROLE_SURFACE), .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .radius = 12) {
            cui_empty_state(ui, bb_t(sh, "ma.nohost.title"), .icon = CUI_ICON_CPU, .description = bb_t(sh, "ma.nohost.desc"));
        }
        return;
    }
    if (!have) {
        cui_box(ui, .width = CUI_FILL, .pad = 32, .bg = bb_c(sh, BB_ROLE_SURFACE), .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .radius = 12) {
            cui_empty_state(ui, bb_t(sh, "ma.nows.title"), .icon = CUI_ICON_FOLDER_OPEN, .description = bb_t(sh, "ma.nows.desc"));
        }
        return;
    }
    if (g_cnt[0]) {   /* I01: this item's media only; the whole library is one step away */
        if (!detail && !g.nassets) cui_text(ui, bb_t(sh, "ma.ctx.empty"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        if (!detail) {
            if (cui_button(ui, bb_t(sh, "ma.ctx.all"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) {
                bbf_error e;
                bb_router_navigate_id(&sh->st->router, "MEDIA-01", NULL, 0, &e);
            }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ma.ctx.all"), "", 0u);
        }
        cui_gap(ui, 6);
    }
    {   /* the page's own room, as the Content Board computes it (sidebar expanded 252 / collapsed 68, dock, 26 px pads) */
        float room = (float)sh->width - (sh->st->sidebar_collapsed ? 68.0f : 252.0f) - (sh->dock_open ? 341.0f : 0.0f) - 52.0f - 1.0f;
        if (room < 320.0f) room = 320.0f;
        if (detail) detail_page(sh, &rt, room);
        else if (room >= 1100.0f) {
            float side = 300.0f, lib = room - side - 16.0f;
            cui_row(ui, .gap = 16, .width = CUI_PX(room), .align = CUI_ALIGN_START) {
                cui_column(ui, .gap = 12, .width = CUI_PX(lib)) { library(sh, &rt, lib); }
                cui_column(ui, .gap = 12, .width = CUI_PX(side)) { storage_panel(sh, &rt); attention_card(sh); }
            }
        } else {   /* below 1100 px the storage column moves under the grid (design: filter rail collapses) */
            library(sh, &rt, room);
            cui_row(ui, .gap = 16, .width = CUI_PX(room), .align = CUI_ALIGN_START) {
                cui_column(ui, .gap = 12, .width = CUI_PX((room - 16.0f) / 2.0f)) { storage_panel(sh, &rt); }
                cui_column(ui, .gap = 12, .width = CUI_PX((room - 16.0f) / 2.0f)) { attention_card(sh); }
            }
        }
    }
    import_dialog(sh, &rt);
    relink_dialog(sh, &rt);
    remove_dialog(sh, &rt);
    tx_dialog(sh, &rt);
    bb_media_selftest_frame(sh);
}

/* ------------------------------------------------------------------ PRV-R04: Subtitle Studio entry */
static void deps_only(bb_shell *sh, int force) {   /* the dependency half of refresh(): registry read, no engine */
    bb_ma_rt rt;
    double now = bbf_now();
    bbf_error e;
    char *l;
    if (bb_pkg_registry_revision() != g.deps_rev) force = 1;   /* PRV-INT01: R04 caps follow actual registry changes */
    if (!force && g.deps_at > 0 && now - g.deps_at <= 5.0) return;
    g.deps_rev = bb_pkg_registry_revision();
    rt_get(sh, &rt);
    memset(&e, 0, sizeof e);
    g.deps_bad = bb_ma_deps_check(rt.pm, 0, g.dep);   /* registry read only (trust is set up by the Media runtime's own poll) */
    g.deps_import_bad = bb_ma_deps_bad_for(g.dep, BB_MA_NEED_IMPORT);
    l = rt.pm ? bbf_pkg_list_json(rt.pm, &e) : NULL;
    g.nmodels = bb_ma_models_eval(l, g.model, BB_MA_MAX_MODELS);
    bbf_free(l);
    g.deps_at = now;
}
void bb_media_caps_get(bb_shell *sh, int force, bb_media_caps *out) {
    int i;
    memset(out, 0, sizeof *out);
    deps_only(sh, force);
    out->known = g.dep[BB_MA_DEP_MEDIA].state != BB_MA_DEP_UNKNOWN && g.deps_at > 0;
    out->import_ok = out->known && g.deps_import_bad == 0;
    out->asr_ok = out->known && g.dep[BB_MA_DEP_ASR].state == BB_MA_DEP_OK;
    out->nmodels = g.nmodels;
    for (i = 0; i < g.nmodels; i++) if (g.model[i].state == BB_MA_DEP_OK) out->models_ok++;
    for (i = 0; i < BB_MA_DEP_COUNT && i < 3; i++) out->dep_state[i] = g.dep[i].state;
}
int bb_media_open_import(bb_shell *sh, const char *cnt) {
    bbf_error e;
    int rc;
    memset(&e, 0, sizeof e);
    rc = bb_router_navigate_ctx(&sh->st->router, "MEDIA-01", NULL, 0, cnt && cnt[0] && bb_router_uuid_ok(cnt) ? cnt : NULL, &e);
    if (rc != BBF_OK) return rc;
    g.import_open = true; g.nq = 0; g.last_refusal = BB_MA_R_NONE; g.rights = false; g.import_path[0] = 0;
    return BBF_OK;
}

/* tests and the self-test driver: select an asset / open the transcription dialog without a pointer */
void bb_media_view_select(const char *asset_id, int open_tx) {
    bbf_strlcpy(g.sel, asset_id ? asset_id : "", sizeof g.sel);
    g.tx_open = open_tx != 0;
}
void bb_media_view_provenance(const char *job_id) { bbf_strlcpy(g.prov_open, job_id ? job_id : "", sizeof g.prov_open); }
int bb_media_view_quiesce(bb_shell *sh, int timeout_ms) {
    bb_ma_rt rt;
    rt_get(sh, &rt);
    return bb_ma_quiesce(&rt, timeout_ms);
}

/* ------------------------------------------------------------------ PH06-MA-I05 Q2-B1: focus scroll-into-view (MEDIA-02)
 * At 1280x720 the 16:9 preview fills the fold: the timeline (transport, slider), Probe, Identity and the jobs panel lie
 * below it, and CUI does not scroll the page to the focused control (only the Job Center list called cui_scroll_reveal).
 * QA02 Q2-B1 / WCAG 2.4.11: when a control on the MEDIA-02 page receives KEYBOARD focus (its focus ring shows), the
 * page's "content" scroll moves the least that shows the control's rectangle plus MA_REVEAL_MARGIN (its 2 px ring and a
 * little air) inside the content viewport; a control taller than the viewport gets its top at the top. Nothing moves when
 * the control is already wholly in view, on pointer focus, on other pages, with a dialog or the OV-03 drawer open (they
 * hold the focus), or for controls outside the page (sidebar, header). The offset is read from the page's own first row
 * ("ma-detail", which sits at the column's top padding), so the scroll target is exact; CUI's smooth scroll animates it.
 * Called by the shell in the id scope of the "content" scroll, after it is closed. */
#define MA_REVEAL_MARGIN 8.0f
static float content_offset(bb_shell *sh, cui_rect c) {   /* the content scroll's laid-out offset; < 0 when unknown */
    cui_rect d = g.detail_id ? cui_get_rect(sh->ui, g.detail_id) : (cui_rect){ 0, 0, 0, 0 };
    float pad = 4.0f + 8.0f * (1.0f - sh->mo_nav.value);   /* bb_shell.c content(): the column's top padding */
    return d.w > 0 && d.h > 0 && c.h > 0 ? c.y + pad - d.y : -1.0f;
}
static int content_show(bb_shell *sh, cui_rect c, cui_rect r) {   /* scroll "content" the least that shows r (+ margin); 1 if it moved */
    float off = content_offset(sh, c), ty, top = r.y - MA_REVEAL_MARGIN, bot = r.y + r.h + MA_REVEAL_MARGIN;
    if (off < 0 || r.w <= 0 || r.h <= 0) return 0;
    ty = off;
    if (bot - top > c.h || top < c.y) ty = off - (c.y - top);
    else if (bot > c.y + c.h) ty = off + (bot - (c.y + c.h));
    if (ty < 0) ty = 0;
    if (ty > off - 0.5f && ty < off + 0.5f) return 0;
    cui_scroll_to(sh->ui, "content", ty);
    cui_request_redraw(sh->ui);
    return 1;
}
static cui_id g_content_id, g_sidebar_id;
static int g_on_detail;   /* the frame just built showed MEDIA-02 */
static int g_det_scroll, g_scroll_reset;   /* self-test: 1 timeline in view (MA-DETS), 2 end of page (MA-DETE); reset to top */
void bb_media_content_after(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    const bb_location *loc = bb_router_current(&sh->st->router);
    cui_id cid = cui_make_id(ui, "content"), f;
    cui_rect c = cui_get_rect(ui, cid);
    int detail = loc->index == bb_router_find_id("MEDIA-02") && sh->st->router.state[loc->index] == BBF_ROUTE_AVAILABLE;
    g_content_id = cid;
    g_on_detail = detail;
    if (getenv("BB_MA_SELFTEST")) {   /* self-test evidence: the viewports nodes are clipped to, the page offset, the shot's scroll */
        float off;
        char v[32];
        g_sidebar_id = cui_make_id(ui, "sidebar-nav");
        if (c.h > 0) bb_media_selftest_geom("content_view", c, "");
        { cui_rect sv = cui_get_rect(ui, g_sidebar_id); if (sv.h > 0) bb_media_selftest_geom("sidebar_view", sv, ""); }
        if (detail && (off = content_offset(sh, c)) >= 0) { snprintf(v, sizeof v, "%.1f", off); bb_media_selftest_geom("content_offset", c, v); }
        if (g_scroll_reset) { cui_scroll_to(ui, "content", 0); g_scroll_reset = 0; }
        if (detail && g_det_scroll == 1 && g.timeline_id) content_show(sh, c, cui_get_rect(ui, g.timeline_id));
        if (detail && g_det_scroll == 2) cui_scroll_to(ui, "content", 100000.0f);
    }
    if (!detail) { g.reveal_last = 0; g.reveal_pending = 0; return; }
    f = cui_focused_id(ui);
    if (f != g.reveal_last) { g.reveal_last = f; g.reveal_tries = 0; g.reveal_pending = f && cui_focus_visible(ui, f); }
    if (!g.reveal_pending) return;
    if (g.tx_open || g.import_open || g.relink_open || g.remove_open || bb_overlay_open(sh) != BB_OV_NONE) { g.reveal_pending = 0; return; }
    {
        cui_rect r = cui_get_rect(ui, f), d = g.detail_id ? cui_get_rect(ui, g.detail_id) : (cui_rect){ 0, 0, 0, 0 };
        float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
        if (r.w <= 0 || r.h <= 0 || d.w <= 0 || c.h <= 0) {   /* not laid out yet (the frame it appears in): try the next frames */
            if (++g.reveal_tries > 4) g.reveal_pending = 0; else cui_request_redraw(ui);
            return;
        }
        g.reveal_pending = 0;
        if (cx >= d.x && cx <= d.x + d.w && cy >= d.y && cy <= d.y + d.h) content_show(sh, c, r);   /* a control of the page */
    }
}

/* self-test layer of an accessibility node: "cv" = a control/text of the MEDIA-02 page inside the "content" scroll. CUI's
 * accessibility parents are the annotated elements, not layout boxes, so the scroll box is never an ancestor in the tree
 * (run 48776818120: no node was marked); a node belongs to the page when its centre lies in the page's own row
 * ("ma-detail", laid out in content coordinates whatever the scroll offset, so nodes scrolled out of view are included).
 * Not while a dialog is open (its nodes overlay the page). */
static int a11y_in_page(bb_shell *sh, cui_rect r) {
    cui_rect d;
    float cx = r.x + r.w * 0.5f, cy = r.y + r.h * 0.5f;
    if (!g_on_detail || !g.detail_id || g.tx_open || g.import_open || g.relink_open || g.remove_open || g.prov_open[0]) return 0;
    d = cui_get_rect(sh->ui, g.detail_id);
    return d.w > 0 && cx >= d.x && cx <= d.x + d.w && cy >= d.y && cy <= d.y + d.h;
}

/* ------------------------------------------------------------------ engineering self-test (BB_MA_SELFTEST=1)
 * Populated REAL product windows: the workspace, assets, jobs and transcripts were made beforehand by the functional
 * suite through the same product code on the same data root; the shell opens the last selected workspace through its
 * own switch path. I02 shots (EN/FA x Light/Dark): MA-LIB (MEDIA-01), MA-DET (MEDIA-02 video, real frame + waveform),
 * MA-DETA (MEDIA-02 audio), MA-IMP (OV-06 with real pre-checked files), MA-TX (OV-10), MA-PROV (provenance), MA-RUN
 * (a live transcription, page and OV-03), MA-BUSY / MA-NF / MA-VER (MA-07 states triggered for real), MA-KEY1..3
 * (scripted keyboard traversal, focus ring visible) and MA-END (per-job cancel). Every MA- shot also writes the
 * accessibility tree of the captured frame (ma_a11y_<shot>.tsv: role, state, rect, name) for the pixel contrast
 * measurement (tests/media_workflow/ma_contrast.py). */
#if defined(BB_UI_WIN32)
#define MA4(r, w, h, uia, lab) { r, 1, 0, w, h, 0, 0, uia, lab }, { r, 0, 0, w, h, 0, 0, 0, lab }, { r, 1, 1, w, h, 0, 0, uia, lab }, { r, 0, 1, w, h, 0, 0, 0, lab }
static const bb_selftest_shot ma_shots[] = {
    MA4("MEDIA-01", 1600, 1000, 1, "MA-LIB"), MA4("MEDIA-01", 1280, 720, 0, "MA-LIB"),
    MA4("MEDIA-01", 1600, 1000, 1, "MA-DET"), { "MEDIA-01", 1, 0, 1280, 720, 0, 0, 0, "MA-DET" }, { "MEDIA-01", 0, 1, 1280, 720, 0, 0, 0, "MA-DET" },
    /* I05 Q2-B1: MEDIA-02 at 1280x720 scrolled so the whole timeline is in the content viewport (B3 measured), and scrolled
     * to the end of the page (Probe, Identity, jobs), in every locale and theme */
    MA4("MEDIA-01", 1280, 720, 0, "MA-DETS"), MA4("MEDIA-01", 1280, 720, 0, "MA-DETE"),
    { "MEDIA-01", 0, 0, 1600, 1000, 0, 0, 0, "MA-DETA" }, { "MEDIA-01", 1, 1, 1600, 1000, 0, 0, 0, "MA-DETA" },
    MA4("MEDIA-01", 1600, 1000, 1, "MA-IMP"),
    MA4("MEDIA-01", 1600, 1000, 1, "MA-TX"), { "MEDIA-01", 1, 0, 1280, 720, 0, 0, 0, "MA-TX" },
    { "MEDIA-01", 1, 0, 1600, 1000, 0, 0, 0, "MA-PROV" }, { "MEDIA-01", 0, 1, 1600, 1000, 0, 0, 0, "MA-PROV" },
    MA4("MEDIA-01", 1600, 1000, 0, "MA-NF"), MA4("MEDIA-01", 1600, 1000, 0, "MA-VER"),
    { "MEDIA-01", 1, 0, 1600, 1000, 0, 0, 0, "MA-RUN" }, { "MEDIA-01", 0, 0, 1600, 1000, 0, 0, 0, "MA-RUN" },
    { "MEDIA-01", 1, 1, 1600, 1000, 0, 0, 0, "MA-RUN" }, { "MEDIA-01", 0, 1, 1600, 1000, 0, 0, 0, "MA-RUN" },
    { "MEDIA-01", 1, 0, 1280, 720, 0, 1, 0, "MA-RUN" }, { "MEDIA-01", 0, 1, 1600, 1000, 0, 1, 1, "MA-RUN" },
    /* I04 B1/B2: the populated Job Center (the live transcription + the finished reads: five jobs) in every locale and
     * theme at 1600 and 1280 width, and at 1280x720 scrolled to the end of its list */
    { "MEDIA-01", 0, 0, 1280, 720, 0, 1, 0, "MA-RUN" }, { "MEDIA-01", 1, 1, 1280, 720, 0, 1, 0, "MA-RUN" }, { "MEDIA-01", 0, 1, 1280, 720, 0, 1, 0, "MA-RUN" },
    { "MEDIA-01", 1, 0, 1600, 1000, 0, 1, 0, "MA-RUN" }, { "MEDIA-01", 0, 0, 1600, 1000, 0, 1, 0, "MA-RUN" }, { "MEDIA-01", 1, 1, 1600, 1000, 0, 1, 0, "MA-RUN" },
    { "MEDIA-01", 1, 0, 1280, 720, 0, 1, 0, "MA-JCEND" }, { "MEDIA-01", 0, 0, 1280, 720, 0, 1, 0, "MA-JCEND" },
    { "MEDIA-01", 1, 1, 1280, 720, 0, 1, 0, "MA-JCEND" }, { "MEDIA-01", 0, 1, 1280, 720, 0, 1, 0, "MA-JCEND" },
    MA4("MEDIA-01", 1600, 1000, 0, "MA-BUSY"),
    /* I04 K1-K7 on the open drawer: keyboard traversal with every running job's Cancel in a list that scrolls (1280x720) */
    { "MEDIA-01", 0, 0, 1280, 720, 0, 1, 0, "MA-KEYJ1" }, { "MEDIA-01", 1, 1, 1280, 720, 0, 1, 0, "MA-KEYJ1" },
    { "MEDIA-01", 0, 0, 1600, 1000, 0, 0, 0, "MA-KEY1" }, { "MEDIA-01", 0, 0, 1600, 1000, 0, 0, 0, "MA-KEY2" }, { "MEDIA-01", 0, 0, 1600, 1000, 0, 0, 0, "MA-KEY3" },
    { "MEDIA-01", 1, 1, 1600, 1000, 0, 0, 0, "MA-KEY1" }, { "MEDIA-01", 1, 1, 1600, 1000, 0, 0, 0, "MA-KEY2" }, { "MEDIA-01", 1, 1, 1600, 1000, 0, 0, 0, "MA-KEY3" },
    { "MEDIA-01", 0, 0, 1600, 1000, 0, 0, 0, "MA-KEYD1" }, { "MEDIA-01", 0, 0, 1600, 1000, 0, 0, 0, "MA-KEYD2" }, { "MEDIA-01", 0, 0, 1600, 1000, 0, 0, 0, "MA-KEYD3" },
    { "MEDIA-01", 1, 1, 1600, 1000, 0, 0, 0, "MA-KEYD1" }, { "MEDIA-01", 1, 1, 1600, 1000, 0, 0, 0, "MA-KEYD2" }, { "MEDIA-01", 1, 1, 1600, 1000, 0, 0, 0, "MA-KEYD3" },
    /* I05 Q2-B1: MEDIA-02 keyboard traversal at 1280x720 (the page scrolls to each focused control), every locale and theme */
    MA4("MEDIA-01", 1280, 720, 0, "MA-KEYS1"),
    { "MEDIA-01", 1, 1, 1600, 1000, 0, 0, 0, "MA-END" }, { "MEDIA-01", 0, 0, 1280, 720, 0, 0, 0, "MA-END" },
};
#endif
static char g_shot_tag[96];
/* PH06-MA-I04: self-test geometry of the non-text indicators (timeline playhead, waveform) and of the OV-03 drawer, collected
 * while the frame is built and written beside the capture of that frame (ma_geom_<png stem>.tsv: kind, x, y, w, h, value) */
#define MA_GEOM_MAX 64
static struct { char kind[24]; cui_rect r; char value[64]; } g_geom[MA_GEOM_MAX];
static int g_ngeom, g_jc_end;
static cui_id g_jc_panel, g_jc_rows, g_kb_panel, g_kb_rows;
void bb_media_selftest_geom(const char *kind, cui_rect r, const char *value) {
    if (!getenv("BB_MA_SELFTEST") || g_ngeom >= MA_GEOM_MAX || !kind) return;
    bbf_strlcpy(g_geom[g_ngeom].kind, kind, sizeof g_geom[g_ngeom].kind);
    g_geom[g_ngeom].r = r;
    bbf_strlcpy(g_geom[g_ngeom].value, value ? value : "", sizeof g_geom[g_ngeom].value);
    g_ngeom++;
}
void bb_media_selftest_drawer_ids(cui_id panel, cui_id rows) { g_jc_panel = panel; g_jc_rows = rows; }
int bb_media_selftest_jc_end(void) { return g_jc_end; }
static int a11y_under(const cui_a11y_tree *t, int i, cui_id id) {   /* node i is (inside) the element with this id */
    int guard = 0;
    if (!id) return 0;
    for (; i >= 0 && i < t->count && guard < 256; i = t->nodes[i].parent, guard++) if (t->nodes[i].id == id) return 1;
    return 0;
}
/* I02-CONT A: the accessibility tree is written at the moment the shell captures the PNG, from the same finished frame,
 * under the PNG's own name (ma_a11y_<png stem>.tsv). Until I02-CP4 it was rewritten on every frame under a name built
 * from the shell state while the tree was still the PREVIOUS frame's: on the first frame of a shot with a new locale
 * and the old window size, an EN-named file received the FA tree of the shot before (wrong foreground/background
 * pairing in the contrast measurement, e.g. MA-DET_en-light_1600x1000 measured against Persian nodes). */
void bb_media_selftest_captured(bb_shell *sh, const char *dir, const char *png_name, int frame_w, int frame_h) {
    const cui_a11y_tree *t = cui_a11y_tree_get(sh->ui);
    char p[700], stem[160];
    FILE *f;
    int i, from = -1;
    size_t n;
    if (!getenv("BB_MA_SELFTEST") || !t || !dir || !png_name) return;
    bbf_strlcpy(stem, png_name, sizeof stem);
    n = strlen(stem);
    if (n > 4 && !strcmp(stem + n - 4, ".png")) stem[n - 4] = 0;
    snprintf(p, sizeof p, "%s/ma_a11y_%s.tsv", dir, stem);
    if (!(f = fopen(p, "wb"))) return;
    /* with a dialog open, only its content is what the user reads: its nodes start at its named close button */
    if (g.tx_open || g.import_open || g.relink_open || g.remove_open)
        for (i = 0; i < t->count; i++) if (t->nodes[i].name && !strcmp(t->nodes[i].name, bb_t(sh, "ma.close"))) from = i;
    fprintf(f, "# scale\t%.3f\trtl\t%d\tmodal_from\t%d\tlocale\t%s\ttheme\t%s\tframe_px\t%dx%d\tpng\t%s\n# role\tstate\tx\ty\tw\th\tname\n",
            t->scale, t->rtl, from, sh->st->locale == BBF_LOCALE_FA ? "fa" : "en", sh->st->theme.mode == BBF_THEME_LIGHT ? "light" : "dark",
            frame_w, frame_h, png_name);
    /* I04: an 8th column names the layer of each node: "jc" inside the open OV-03 drawer, "jcl" inside its scrolling job
     * list, "" for the page (the contrast harness measures the drawer's own nodes and skips page nodes the drawer covers).
     * I05: page nodes inside the "content" scroll are "cv" and inside the sidebar's module list "sv" (each is measured on
     * its part inside that viewport; the drawer is subtracted by coverage) */
    for (i = 0; i < t->count; i++) {
        const cui_a11y_node *nd = &t->nodes[i];
        const char *layer = bb_overlay_open(sh) != BB_OV_NONE && a11y_under(t, i, g_jc_rows) ? "jcl" : bb_overlay_open(sh) != BB_OV_NONE && a11y_under(t, i, g_jc_panel) ? "jc"
                          : a11y_in_page(sh, nd->rect) ? "cv" : "";   /* I05: MEDIA-02 page content (inside the "content" scroll) */
        fprintf(f, "%d\t%u\t%.1f\t%.1f\t%.1f\t%.1f\t%s\t%s\n", (int)nd->role, nd->state, nd->rect.x, nd->rect.y, nd->rect.w, nd->rect.h, nd->name ? nd->name : "", layer);
    }
    fclose(f);
    snprintf(p, sizeof p, "%s/ma_geom_%s.tsv", dir, stem);
    if ((f = fopen(p, "wb")) != NULL) {
        fprintf(f, "# kind\tx\ty\tw\th\tvalue\n");
        for (i = 0; i < g_ngeom; i++)
            fprintf(f, "%s\t%.1f\t%.1f\t%.1f\t%.1f\t%s\n", g_geom[i].kind, g_geom[i].r.x, g_geom[i].r.y, g_geom[i].r.w, g_geom[i].r.h, g_geom[i].value);
        fclose(f);
    }
}

/* I02-CONT: scripted keyboard traversal. cui_app_frame() ends the previous frame (cui_end_frame clears the per-frame
 * keys) and immediately begins the next one, so a key injected after the shell built a frame is cleared before it is
 * ever applied (CP4 and CONT-A runs 48659067517 / 48667587183: 0-1 focus stops). The key is now delivered right after
 * cui_begin_frame and before the shell builds the frame, through CUI's own event dispatch (cui_dispatch_input: the
 * same key state, key action and Tab focus move a dispatched WM_KEYDOWN gets), so the frame is built with the new
 * focus and its accessibility tree (completed by the next cui_end_frame) is read at the next call. Forward with Tab
 * until the focus wraps to the first stop, then backward with Shift+Tab until it wraps again; every stop is written
 * with its index in the accessibility tree (reading order), its name, its rectangle and whether the focus ring is
 * drawn. The shot is held (not captured) while the traversal runs, bounded to 400 frames. */
enum { KB_OFF = 0, KB_FWD, KB_BWD, KB_DONE };
static FILE *g_kbd;
static int g_kb_phase, g_kb_fwd, g_kb_bwd, g_kb_unnamed, g_kb_hidden, g_kb_frames;
static cui_id g_kb_last, g_kb_first, g_kb_pend;
static cui_rect g_kb_pend_r, g_prev_rows, g_prev_cview, g_prev_sview;
static int g_kb_pend_n, g_prev_rows_ok, g_kb_pend_same, g_prev_cview_ok, g_prev_sview_ok;
static float g_prev_coff;
#define KB_MAX_FRAMES 6000   /* I04: a stop is recorded once its rectangle is stable (scroll into view finished) */
#define KB_STOP_FRAMES 120
#define KB_STABLE_FRAMES 3   /* I05: the rectangle unchanged for 3 frames (a page scroll into view starts a frame later) */
static char g_kb_tag[96], g_kb_win[24];
static void kbd_close(void) {
    if (!g_kbd) return;
    fprintf(g_kbd, "# summary\tforward\t%d\tbackward\t%d\tunnamed\t%d\tring_hidden\t%d\tcomplete\t%d\twindow\t%s\n", g_kb_fwd, g_kb_bwd, g_kb_unnamed,
            g_kb_hidden, g_kb_phase == KB_DONE, g_kb_win);
    fprintf(stdout, "ma selftest keyboard %s: forward %d, backward %d, unnamed %d, ring hidden %d, %s\n", g_kb_tag, g_kb_fwd, g_kb_bwd,
            g_kb_unnamed, g_kb_hidden, g_kb_phase == KB_DONE ? "complete" : "INCOMPLETE");
    fclose(g_kbd);
    g_kbd = NULL;
    g_kb_phase = KB_OFF;
}

static void kbd_start(bb_shell *sh, const char *page) {
    const char *dir = getenv("BB_UI_SELFTEST_DIR");
    char p[700];
    kbd_close();
    snprintf(g_kb_tag, sizeof g_kb_tag, "%s_%s-%s", page, sh->st->locale == BBF_LOCALE_FA ? "fa" : "en", sh->st->theme.mode == BBF_THEME_LIGHT ? "light" : "dark");
    snprintf(p, sizeof p, "%s/ma_keyboard_%s.tsv", dir ? dir : ".", g_kb_tag);
    if (!(g_kbd = fopen(p, "wb"))) return;
    fprintf(g_kbd, "# dir\tstep\ttree_index\trole\tstate\tx\ty\tw\th\tfocus_visible\tname\tlayer\tlist_view\tpage_offset\n");
    g_kb_phase = KB_FWD;
    g_kb_fwd = g_kb_bwd = g_kb_unnamed = g_kb_hidden = g_kb_frames = 0;
    g_kb_last = g_kb_first = g_kb_pend = 0; g_kb_pend_n = 0; g_kb_pend_same = 0;
    cui_focus_id(sh->ui, 0);
}
int bb_media_selftest_holding(void) { return g_kbd && (g_kb_phase == KB_FWD || g_kb_phase == KB_BWD); }
static void kbd_dispatch(bb_shell *sh, int mods) {
    cui_input_event ev;
    memset(&ev, 0, sizeof ev);
    ev.kind = CUI_INPUT_KEY; ev.key = CUI_KEY_TAB; ev.mods = mods;
    ev.down = true;
    cui_dispatch_input(sh->ui, &ev, NULL, NULL);
    ev.down = false;
    cui_dispatch_input(sh->ui, &ev, NULL, NULL);
}
void bb_media_selftest_before_build(bb_shell *sh) {   /* this frame has begun; the previous one is complete */
    const cui_a11y_tree *t;
    int i, idx = -1;
    if (getenv("BB_MA_SELFTEST")) {   /* I04: geometry of THIS frame only; the drawer list viewport of the frame just completed */
        g_prev_rows_ok = 0;
        for (i = 0; i < g_ngeom; i++) if (!strcmp(g_geom[i].kind, "jc_rows") && g_geom[i].r.h > 0) { g_prev_rows = g_geom[i].r; g_prev_rows_ok = 1; }
        g_prev_cview_ok = g_prev_sview_ok = 0; g_prev_coff = -1.0f;   /* I05: the page / sidebar viewports and page offset of that frame */
        for (i = 0; i < g_ngeom; i++) {
            if (!strcmp(g_geom[i].kind, "content_view")) { g_prev_cview = g_geom[i].r; g_prev_cview_ok = 1; }
            if (!strcmp(g_geom[i].kind, "sidebar_view")) { g_prev_sview = g_geom[i].r; g_prev_sview_ok = 1; }
            if (!strcmp(g_geom[i].kind, "content_offset")) g_prev_coff = (float)atof(g_geom[i].value);
        }
        snprintf(g_kb_win, sizeof g_kb_win, "%dx%d", sh->width, sh->height);   /* the window of the frame read below */
        g_kb_panel = g_jc_panel; g_kb_rows = g_jc_rows;   /* ids of the frame whose tree is read below */
        g_ngeom = 0; g_jc_panel = g_jc_rows = 0;
    }
    if (!getenv("BB_MA_SELFTEST") || g_kb_phase == KB_OFF || g_kb_phase == KB_DONE || !g_kbd) return;
    cui_input_focus(sh->ui, true);   /* the CI desktop never gives the hidden window OS focus */
    if (++g_kb_frames > KB_MAX_FRAMES) { kbd_close(); return; }   /* bounded: a page that never wraps is reported incomplete */
    /* FINAL (run 48679362747): frame 1 builds the page in the shot's new state with no key, so the first Tab moves in
     * THIS page's focus order (it used to follow the previous shot's order and land on a control that no longer
     * exists: an unnamed first stop outside the tree, never seen again, so the wrap to it was never detected) */
    if (g_kb_frames == 1) { cui_request_redraw(sh->ui); return; }
    t = cui_a11y_tree_get(sh->ui);
    if (g_kb_frames > 2 && t && t->focus && t->focus != g_kb_last) {   /* frames 1-2: the tree predates the first Tab */
        const cui_a11y_node *n = NULL;
        int vis = cui_focus_visible(sh->ui, t->focus) ? 1 : 0, rec = 0, step = 0;
        const char *layer;
        char view[96] = "";
        for (i = 0; i < t->count; i++) if (t->nodes[i].id == t->focus) { n = &t->nodes[i]; idx = i; break; }
        /* I04: hold the stop until its rectangle is stable (a focused drawer row is scrolled into view over a few frames),
         * then record it with its layer and the drawer list's visible viewport (K7) */
        if (t->focus != g_kb_pend) { g_kb_pend = t->focus; g_kb_pend_r = n ? n->rect : g_kb_pend_r; g_kb_pend_n = 0; g_kb_pend_same = 0; cui_request_redraw(sh->ui); return; }
        if (n && ++g_kb_pend_n < KB_STOP_FRAMES) {
            if (n->rect.x != g_kb_pend_r.x || n->rect.y != g_kb_pend_r.y || n->rect.w != g_kb_pend_r.w || n->rect.h != g_kb_pend_r.h) {
                g_kb_pend_r = n->rect; g_kb_pend_same = 0; cui_request_redraw(sh->ui); return;
            }
            if (++g_kb_pend_same < KB_STABLE_FRAMES) { cui_request_redraw(sh->ui); return; }
        }
        layer = n && bb_overlay_open(sh) != BB_OV_NONE ? (a11y_under(t, idx, g_kb_rows) ? "jcl" : a11y_under(t, idx, g_kb_panel) ? "jc" : "") : "";
        if (n && !layer[0] && a11y_in_page(sh, n->rect)) layer = "cv";   /* I05 */
        /* BB-UX03-INT02: a stop inside the shell sidebar's module list ("sidebar-nav" scroll) is "sv". Since UX03 the shell
         * scrolls that list to reveal the keyboard focus (bb_shell.c), so its rectangle follows the list's scroll offset,
         * which legitimately differs between Tab (revealed at the bottom) and Shift+Tab (revealed at the top), as for "cv" */
        if (n && !layer[0] && g_prev_sview_ok) {
            float cx = n->rect.x + n->rect.w * 0.5f, cy = n->rect.y + n->rect.h * 0.5f;
            if (cx >= g_prev_sview.x && cx <= g_prev_sview.x + g_prev_sview.w && cy >= g_prev_sview.y && cy <= g_prev_sview.y + g_prev_sview.h) layer = "sv";
        }
        if (g_prev_rows_ok && bb_overlay_open(sh) != BB_OV_NONE && (!strcmp(layer, "jc") || !strcmp(layer, "jcl")))
            snprintf(view, sizeof view, "%.1f,%.1f,%.1f,%.1f", g_prev_rows.x, g_prev_rows.y, g_prev_rows.w, g_prev_rows.h);
        else if (!strcmp(layer, "cv") && g_prev_cview_ok)   /* I05 K9: the content viewport the user saw */
            snprintf(view, sizeof view, "%.1f,%.1f,%.1f,%.1f", g_prev_cview.x, g_prev_cview.y, g_prev_cview.w, g_prev_cview.h);
        else if (!strcmp(layer, "sv") && g_prev_sview_ok)
            snprintf(view, sizeof view, "%.1f,%.1f,%.1f,%.1f", g_prev_sview.x, g_prev_sview.y, g_prev_sview.w, g_prev_sview.h);
        if (g_kb_phase == KB_FWD) {
            if (g_kb_first && t->focus == g_kb_first) g_kb_phase = KB_BWD;   /* wrapped: the forward cycle is complete */
            else { if (!g_kb_first) g_kb_first = t->focus; step = ++g_kb_fwd; rec = 1; }
        } else if (g_kb_phase == KB_BWD) { step = ++g_kb_bwd; rec = 1; }
        if (rec) {
            if (!n || !n->name || !n->name[0]) g_kb_unnamed++;
            if (!vis) g_kb_hidden++;
            fprintf(g_kbd, "%s\t%d\t%d\t%d\t%u\t%.0f\t%.0f\t%.0f\t%.0f\t%d\t%s\t%s\t%s\t%.1f\n", g_kb_phase == KB_FWD ? "F" : "B", step, idx, n ? (int)n->role : -1,
                    n ? n->state : 0u, n ? n->rect.x : 0.0f, n ? n->rect.y : 0.0f, n ? n->rect.w : 0.0f, n ? n->rect.h : 0.0f, vis, n && n->name ? n->name : "",
                    layer, view, !strcmp(layer, "cv") && g_prev_coff >= 0 ? g_prev_coff : 0.0f);
            fflush(g_kbd);
        }
        g_kb_last = t->focus;
        if (g_kb_phase == KB_BWD && rec && t->focus == g_kb_first) { g_kb_phase = KB_DONE; kbd_close(); g_kb_phase = KB_DONE; return; }
    }
    kbd_dispatch(sh, g_kb_phase == KB_BWD ? CUI_MOD_SHIFT : 0);
    cui_request_redraw(sh->ui);
}
void bb_media_selftest_frame(bb_shell *sh) {   /* called by the media page every frame of a self-test shot */
    if (!getenv("BB_MA_SELFTEST")) return;
    cui_a11y_enable(sh->ui, true);
}
void bb_media_selftest_begin(bb_shell *sh) {
    const bbf_ui_context *c = bb_services_context();
    char ws[37] = "", br[37] = "";
#if defined(BB_UI_WIN32)
    bb_shell_selftest_shots(ma_shots, (int)(sizeof ma_shots / sizeof ma_shots[0]));
#endif
    if (c && !c->workspace && BBF_STRUCT_HAS(c, bbf_ui_context, workspace_ops) && c->workspace_ops && c->workspace_ops->last_selection &&
        c->workspace_ops->last_selection(c->workspace_ops->user, ws, br) == BBF_OK && ws[0]) {
        int rc = bb_ws_request_switch(sh, ws, br[0] ? br : NULL);
        fprintf(stdout, "ma selftest: opened workspace %s brand %s: %s\n", ws, br, bbf_status_name(rc));
    } else fprintf(stdout, "ma selftest: no last workspace selection (workspace %s)\n", c && c->workspace ? "already open" : "none");
}
static const bb_ma_asset *asset_named(const char *needle) {
    int i;
    for (i = 0; i < g.nassets; i++) if (strstr(g.asset[i].name, needle) && g.asset[i].state == BB_MA_ASSET_READY) return &g.asset[i];
    return NULL;
}
static void settle_previews(bb_ma_rt *rt, double seconds) {   /* the self-test waits for the real preview jobs */
    double until = bbf_now() + seconds;
    int i, busy = 1;
    while (busy && bbf_now() < until) {
        busy = 0;
        bb_ma_poll(rt);
        for (i = 0; i < g.nassets; i++) { const bb_ma_preview *pv = bb_ma_preview_get(g.asset[i].asset_id); if (pv && (pv->frame_state == 1 || pv->wave_state == 1)) busy = 1; }
        if (busy) bbf_sleep_ms(20);
    }
}
void bb_media_selftest_prepare(bb_shell *sh, const char *label) {
    bb_ma_rt rt;
    const bb_ma_asset *a;
    const bb_ma_model_decl *md;
    int i;
    bbf_error e;
    memset(&e, 0, sizeof e);
    rt_get(sh, &rt);
    refresh(sh, &rt, 1);
    bb_ma_model_decls(&md);
    snprintf(g_shot_tag, sizeof g_shot_tag, "%s_%s-%s", label, sh->st->locale == BBF_LOCALE_FA ? "fa" : "en", sh->st->theme.mode == BBF_THEME_LIGHT ? "light" : "dark");
    g.tx_open = g.import_open = g.relink_open = g.remove_open = false;
    g.prov_open[0] = 0; g.nsel = 0; g.attention = false; g.tab = 0;
    g.last_refusal = BB_MA_R_NONE; g.last_what[0] = 0;
    g_jc_end = !strcmp(label, "MA-JCEND");
    g_det_scroll = !strcmp(label, "MA-DETS") ? 1 : !strcmp(label, "MA-DETE") ? 2 : 0;   /* I05: scrolled MEDIA-02 captures */
    g_scroll_reset = 1;   /* every shot starts with the page at its top (the scrolled shots then scroll it) */
    if (strncmp(label, "MA-KEY", 6)) kbd_close();
    a = asset_named("sp_off");
    bbf_strlcpy(g.sel, a ? a->asset_id : g.nassets ? g.asset[0].asset_id : "", sizeof g.sel);
    if (!strcmp(label, "MA-LIB")) {   /* posters of every video asset, made by the real frame job */
        for (i = 0; i < g.nassets; i++) if (g.asset[i].has_video && g.asset[i].state != BB_MA_ASSET_PROBING) { want_poster(&rt, &g.asset[i]); settle_previews(&rt, 20); g.poster_busy = 0; }
        for (i = 0; i < g.nassets; i++) if (!bb_ma_asset_is_import(g.asset[i].state)) { sel_toggle(g.asset[i].asset_id); break; }   /* the bulk bar with one real selection */
    }
    if (!strcmp(label, "MA-DET") || !strcmp(label, "MA-DETS") || !strcmp(label, "MA-DETE") || !strcmp(label, "MA-DETA") || !strcmp(label, "MA-PROV")) {
        const bb_ma_asset *d = !strncmp(label, "MA-DET", 6) && strcmp(label, "MA-DETA") ? asset_named("interview_cam") : asset_named("sp_off");
        if (!d) d = a;
        if (d) {
            open_detail(sh, d->asset_id);
            if (!strcmp(g.ph_asset, d->asset_id)) g.playhead = (d->start_us > 0 ? d->start_us : 0) + d->duration_us / 8;
            else { bbf_strlcpy(g.ph_asset, d->asset_id, sizeof g.ph_asset); g.playhead = (d->start_us > 0 ? d->start_us : 0) + d->duration_us / 8; g.ph_req = -2; }
            if (d->has_video) { bb_ma_preview_frame(&rt, d->asset_id, g.playhead, &e); g.ph_req = g.playhead; }
            if (d->audio_stream >= 0) { const bb_ma_preview *pv = bb_ma_preview_get(d->asset_id); if (!pv || pv->wave_state != 2) bb_ma_preview_waveform(&rt, d->asset_id, &e); }
            settle_previews(&rt, 60);
        }
        if (!strcmp(label, "MA-PROV")) for (i = 0; i < g.njobs; i++) if (d && !strcmp(g.job[i].asset_id, d->asset_id) && g.job[i].state == BB_MA_JOB_SUCCEEDED) { bbf_strlcpy(g.prov_open, g.job[i].job_id, sizeof g.prov_open); break; }
    }
    if (!strcmp(label, "MA-IMP")) {   /* OV-06 with real files, pre-checked by media@1 (nothing imported) */
        const char *fx = getenv("BB_MA_FX");
        g.import_open = true; g.nq = 0; g.rights = true;
        if (fx && fx[0]) {
            static const char *const F[] = { "interview_cam.mp4", "sp_ref.wav", "video_only.mp4", "sp_long.mkv" };
            char p[1200];
            for (i = 0; i < 4; i++) { snprintf(p, sizeof p, "%s/%s", fx, F[i]); queue_add(&rt, p); }
            { double until = bbf_now() + 20; while (bbf_now() < until) { int busy = 0, k; bb_ma_poll(&rt); for (k = 0; k < g.nq; k++) if (bb_ma_precheck_get(g.q[k].path, NULL) == 1) busy = 1; if (!busy) break; bbf_sleep_ms(20); } }
        }
    }
    if (!strcmp(label, "MA-TX")) { g.tx_open = true; g.lang = 0; g.model_sel = 0; }
    if (!strcmp(label, "MA-NF") || !strcmp(label, "MA-VER")) {   /* MA-07 for real: an exact pin that is not installed / another manifest digest */
        bb_ma_pin p = md[1].pin;   /* shenava v1.6: never installed by the suite */
        char jid[37];
        if (!strcmp(label, "MA-VER")) { p = md[0].pin; p.manifest_sha256[0] = p.manifest_sha256[0] == '0' ? '1' : '0'; }
        g.tx_open = true; g.lang = 0; g.model_sel = !strcmp(label, "MA-VER") ? 0 : 1;
        g.last_rc = bb_ma_transcribe(&rt, g.sel, "fa", &p, NULL, jid, &e);
        bbf_strlcpy(g.last_what, "transcribe", sizeof g.last_what);
        bbf_strlcpy(g.last_msg, e.message, sizeof g.last_msg);
        g.last_refusal = bb_ma_refusal_of(g.last_rc, -1);
        fprintf(stdout, "ma selftest: %s -> %s (%s)\n", label, bbf_status_name(g.last_rc), e.message);
    }
    if (!strcmp(label, "MA-RUN") && !bb_ma_pending() && (a = asset_named("sp_long")) != NULL) {
        char jid[37];
        /* BB-CORE-RA02 OV-03 gate: the live transcription holds at 25 % (running, cancellable) so MA-RUN/MA-JCEND and
         * the MA-KEYJ1 traversals see the same list on every runner - one running, the MA-BUSY transcriptions queued
         * behind its module.asr slot, the finished reads done - instead of racing the runner's ASR speed (run
         * 49042266463: the jobs finished during and before the traversal). Released at MA-END. */
        bb_ma__selftest_hold(250);
        fprintf(stdout, "ma selftest: transcription of %s started: %s %s\n", a->name,
                bbf_status_name(bb_ma_transcribe(&rt, a->asset_id, "fa", &md[0].pin, NULL, jid, &e)), e.message);
        bbf_strlcpy(g.sel, a->asset_id, sizeof g.sel);
        open_detail(sh, a->asset_id);
    }
    if (!strcmp(label, "MA-BUSY")) {   /* MA-07 BUSY for real: every media job slot is in use, the next request is refused */
        char jid[37];
        int rc = BBF_OK, n = 0;
        rc = BBF_OK;
        while (rc != BBF_E_BUSY && n < 16) {   /* one more request per round on the short file until the runner refuses */
            memset(&e, 0, sizeof e);
            rc = bb_ma_transcribe(&rt, g.sel, "fa", &md[0].pin, NULL, jid, &e);
            if (rc == BBF_OK) n++;
            else if (rc != BBF_E_BUSY) break;
        }
        g.tx_open = true; g.lang = 0; g.model_sel = 0;
        g.last_rc = rc;
        bbf_strlcpy(g.last_what, "transcribe", sizeof g.last_what);
        bbf_strlcpy(g.last_msg, e.message, sizeof g.last_msg);
        g.last_refusal = bb_ma_refusal_of(rc, -1);
        fprintf(stdout, "ma selftest: MA-BUSY after %d running jobs -> %s (%s)\n", n, bbf_status_name(rc), e.message);
    }
    if (!strncmp(label, "MA-KEY", 6)) {   /* scripted keyboard traversal: MA-KEY1..3 on MEDIA-01, MA-KEYD1..3 on MEDIA-02,
                                            * I04: MA-KEYJ1 on MEDIA-01 with the OV-03 drawer open */
        int det = label[6] == 'D' || label[6] == 'S';   /* I05: MA-KEYS1 = MEDIA-02 at 1280x720 */
        if (det) { const bb_ma_asset *d = asset_named("interview_cam"); if (!d) d = a; if (d) open_detail(sh, d->asset_id); }
        if (!strcmp(label, "MA-KEY1") || !strcmp(label, "MA-KEYD1") || !strcmp(label, "MA-KEYJ1") || !strcmp(label, "MA-KEYS1"))
            kbd_start(sh, label[6] == 'S' ? "MEDIA-02-1280" : det ? "MEDIA-02" : label[6] == 'J' ? "OV-03" : "MEDIA-01");
    }
    if (!strcmp(label, "MA-END")) {
        kbd_close();
        bb_ma__selftest_hold(0);
        for (i = 0; i < g.njobs; i++) if (!bb_ma_job_terminal(g.job[i].state)) bb_ma_cancel(&rt, g.job[i].job_id);
    }
    refresh(sh, &rt, 1);
}
