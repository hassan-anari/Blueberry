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
#include "bb_services.h"
#include "bb_media.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#ifdef BB_ENG_SUBTITLE_STUDIO
#include "bb_subtitle.h"
#endif
#include <stdio.h>
#include <string.h>

typedef struct mv {
    char ws[37], brand[37]; uint64_t gen; int recovered, recover_n;
    bb_ma_dep dep[BB_MA_DEP_COUNT]; int deps_bad; double deps_at;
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
} mv;
static mv g;

static const char *const LANGS[2] = { "fa", "en" };
static int status_of(const char *name) {   /* persisted bbf_status_name -> code (records store names, not numbers) */
    int c;
    if (!name || !name[0]) return BBF_OK;
    for (c = BBF_CANCELLED; c >= BBF_STATUS_MIN_VALUE; c--) if (!strcmp(bbf_status_name(c), name)) return c;
    return BBF_E_INTERNAL;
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
static void short_sha(const char *sha, char *out, size_t cap) { snprintf(out, cap, "%.12s\xe2\x80\xa6", sha && sha[0] ? sha : "-"); }
/* a filename keeps its own direction: drawn with CUI_DIRECTION_AUTO (CUI bidi resolves the run from the text itself;
 * no isolate control characters, which the pinned CUI bidi does not implement) */
static void isolate(const char *s, char *out, size_t cap) { bbf_strlcpy(out, s ? s : "", cap); }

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

static void refresh(bb_shell *sh, const bb_ma_rt *rt, int force) {
    double now = bbf_now();
    bbf_error e;
    char *l;
    memset(&e, 0, sizeof e);
    if (force || now - g.deps_at > 5.0) {
        bb_ma_engineering_trust(rt->pm);
        g.deps_bad = bb_ma_deps_check(rt->pm, 0, g.dep);
        l = rt->pm ? bbf_pkg_list_json(rt->pm, &e) : NULL;
        g.nmodels = bb_ma_models_eval(l, g.model, BB_MA_MAX_MODELS);
        bbf_free(l);
        bb_ma_models_plan(rt->pm, g.model, g.nmodels);   /* exact-version plan: download size before any install */
        g.deps_at = now;
    }
    if (rt->store && (force || now - g.list_at > 0.5)) {
        int n = bb_ma_assets_list(rt->store, g.asset, BB_MA_MAX_ASSETS, &e);
        g.nassets = n < 0 ? 0 : n > BB_MA_MAX_ASSETS ? BB_MA_MAX_ASSETS : n;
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
        cui_text(ui, bb_t(sh, bb_ma_refusal_body_key(r)), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
        cui_text(ui, bb_t(sh, bb_ma_refusal_action_key(r)), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT));
        if (detail && detail[0]) cui_text(ui, detail, .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
    }
    bb_a11y(sh, 0, CUI_A11Y_STATUS, bb_t(sh, bb_ma_refusal_title_key(r)), bb_t(sh, bb_ma_refusal_body_key(r)), CUI_A11Y_LIVE_POLITE);
}

static void deps_panel(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    static const char *const NAME_KEY[BB_MA_DEP_COUNT] = { "ma.deps.runtime", "ma.deps.media", "ma.deps.asr" };
    int i;
    bb_panel_begin_id(sh, "ma-deps", bb_t(sh, "ma.deps.title"), "package");
    for (i = 0; i < BB_MA_DEP_COUNT; i++) {
        const bb_ma_dep *d = &g.dep[i];
        char b[200], s[40];
        cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .pad_y = 4) {
            cui_column(ui, .gap = 2, .width = CUI_FILL) {
                cui_text(ui, bb_t(sh, NAME_KEY[i]), .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
                short_sha(d->pin.manifest_sha256, s, sizeof s);
                snprintf(b, sizeof b, "%s %s \xc2\xb7 %s", d->pin.package_id, d->pin.version, s);
                cui_text(ui, b, .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
                if (d->state == BB_MA_DEP_INCOMPATIBLE || d->state == BB_MA_DEP_INACTIVE) {
                    snprintf(b, sizeof b, "%s %s", bb_t(sh, "ma.deps.found"), d->found_version);
                    cui_text(ui, b, .size = 11.5f, .color = bb_c(sh, BB_ROLE_WARNING));
                }
            }
            cui_badge(ui, bb_t(sh, bb_ma_dep_state_key(d->state)), .dot = true,
                      .tone = d->state == BB_MA_DEP_OK ? CUI_TONE_SUCCESS : d->state == BB_MA_DEP_UNKNOWN ? CUI_TONE_NEUTRAL : CUI_TONE_WARNING);
        }
    }
    if (g.deps_bad) refusal_card(sh, BB_MA_R_MISSING_DEPS, NULL);
    bb_panel_end(sh);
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

static void library(bb_shell *sh, float width) {
    cui_ctx *ui = sh->ui;
    int i, per = (int)((width + 12.0f) / (232.0f + 12.0f));
    if (per < 1) per = 1;
    if (!g.nassets) {
        cui_box(ui, .width = CUI_FILL, .pad = 32, .bg = bb_c(sh, BB_ROLE_SURFACE), .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .radius = 12) {
            if (cui_empty_state(ui, bb_t(sh, "ma.empty.title"), .icon = CUI_ICON_UPLOAD, .description = bb_t(sh, "ma.empty.desc"),
                                .action = g.deps_bad ? NULL : bb_t(sh, "ma.import")))
                g.import_open = true;
        }
        return;
    }
    /* rows of a fixed number of 232 px tiles computed from the room the page has (no reliance on wrapping) */
    for (i = 0; i < g.nassets; i += per) cui_row(ui, .gap = 12, .width = CUI_PX(width)) {
        int k;
        for (k = i; k < g.nassets && k < i + per; k++) {
            const bb_ma_asset *a = &g.asset[k];
            char nm[300], facts[200], d[48];
            bool sel = !strcmp(g.sel, a->asset_id), hit;
            cui_push_id(ui, a->asset_id);
            hit = cui_card_begin(ui, &(cui_card_opts){ .width = CUI_PX(232), .pad = 0, .gap = 0, .hoverable = true, .selected = sel });
            cui_box(ui, .width = CUI_FILL, .height = CUI_PX(110), .bg = bb_c(sh, BB_ROLE_ELEVATED), .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER) {
                bb_icon(sh, a->state == BB_MA_ASSET_UNSUPPORTED ? "file" : a->has_video ? "film" : "audio-lines", 28, bb_c(sh, BB_ROLE_TEXT_MUTED));
            }
            cui_column(ui, .gap = 4, .pad = 10, .width = CUI_FILL) {
                isolate(a->name, nm, sizeof nm);
                cui_text(ui, nm, .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true, .direction = CUI_DIRECTION_AUTO);
                fmt_dur(sh, a->duration_us, d, sizeof d);
                if (a->state == BB_MA_ASSET_READY) snprintf(facts, sizeof facts, "%s \xc2\xb7 %s", d, a->codec);
                else bbf_strlcpy(facts, bb_t(sh, asset_state_key(a->state)), sizeof facts);
                cui_text(ui, facts, .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .nowrap = true);
                cui_badge(ui, bb_t(sh, asset_state_key(a->state)), .size = CUI_SIZE_SM,
                          .tone = a->state == BB_MA_ASSET_READY ? CUI_TONE_SUCCESS : a->state == BB_MA_ASSET_PROBING ? CUI_TONE_INFO : CUI_TONE_WARNING);
            }
            cui_card_end(ui);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, a->name, bb_t(sh, asset_state_key(a->state)), sel ? CUI_A11Y_SELECTED : 0);
            cui_pop_id(ui);
            if (hit) bbf_strlcpy(g.sel, a->asset_id, sizeof g.sel);
        }
    }
}

static void fact(bb_shell *sh, const char *k, const char *v) {
    cui_row(sh->ui, .gap = 8, .width = CUI_FILL) {
        cui_text(sh->ui, bb_t(sh, k), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_PX(120));
        cui_text(sh->ui, v, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
    }
}

static void detail(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    const bb_ma_asset *a = g.sel[0] ? asset_by_id(g.sel) : NULL;
    char b[300], d[64];
    if (!a) return;
    bb_panel_begin_id(sh, "ma-detail", bb_t(sh, "ma.detail.title"), a->has_video ? "film" : "audio-lines");
    isolate(a->name, b, sizeof b);
    cui_text(ui, b, .font = sh->f_semibold, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT), .direction = CUI_DIRECTION_AUTO);
    fmt_dur(sh, a->duration_us, d, sizeof d);
    fact(sh, "ma.detail.duration", d);
    isolate(a->container[0] ? a->container : "-", b, sizeof b); fact(sh, "ma.detail.container", b);
    isolate(a->codec[0] ? a->codec : "-", b, sizeof b); fact(sh, "ma.detail.audio", b);
    short_sha(a->sha256, b, sizeof b); fact(sh, "ma.detail.sha", b);
    fact(sh, "ma.detail.original", bb_t(sh, "ma.detail.original_kept"));
    if (a->state == BB_MA_ASSET_UNSUPPORTED) refusal_card(sh, BB_MA_R_UNSUPPORTED_MEDIA, NULL);
    if (cui_button(ui, bb_t(sh, "ma.transcribe"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_AUDIO_LINES,
                   .disabled = a->state != BB_MA_ASSET_READY || g.deps_bad != 0))
        { g.tx_open = true; g.last_rc = 0; g.last_refusal = BB_MA_R_NONE; }
    bb_panel_end(sh);
}

static void import_dialog(bb_shell *sh, const bb_ma_rt *rt) {
    cui_ctx *ui = sh->ui;
    if (!g.import_open) return;
    cui_dialog(ui, bb_t(sh, "ma.import.title"), &g.import_open, .width = 520, .no_close_button = true, .description = bb_t(sh, "ma.import.consent")) {
        cui_input(ui, "ma-import-path", g.import_path, sizeof g.import_path, .label = bb_t(sh, "ma.import.path"),
                  .placeholder = "C:\\Media\\interview.mp4", .hint = bb_t(sh, "ma.import.hint"), .autofocus = true);
        if (g.last_refusal != BB_MA_R_NONE && !strcmp(g.last_what, "import")) refusal_card(sh, g.last_refusal, g.last_msg);
        cui_dialog_footer(ui) {
            if (cui_button(ui, bb_t(sh, "ma.cancel"), .variant = CUI_BUTTON_GHOST)) g.import_open = false;
            if (cui_button(ui, bb_t(sh, "ma.import.go"), .variant = CUI_BUTTON_PRIMARY, .disabled = !g.import_path[0])) {
                char aid[37];
                bb_ma_dep d[BB_MA_DEP_COUNT];
                bbf_error e;
                memset(&e, 0, sizeof e);
                g.last_rc = bb_ma_import(rt, g.import_path, aid, d, &e);
                bbf_strlcpy(g.last_what, "import", sizeof g.last_what);
                bbf_strlcpy(g.last_msg, e.message, sizeof g.last_msg);
                g.last_refusal = bb_ma_refusal_of(g.last_rc, -1);
                if (g.last_rc == BBF_OK) { g.import_open = false; bbf_strlcpy(g.sel, aid, sizeof g.sel); g.import_path[0] = 0; refresh(sh, rt, 1); }
            }
        }
    }
}

static void tx_dialog(bb_shell *sh, const bb_ma_rt *rt) {
    cui_ctx *ui = sh->ui;
    const bb_ma_asset *a = asset_by_id(g.sel);
    const char *langs[2];
    char title[400], nm[300];
    int i;
    if (!g.tx_open || !a) return;
    isolate(a->name, nm, sizeof nm);
    snprintf(title, sizeof title, "%s %s", bb_t(sh, "ma.tx.title"), nm);
    cui_dialog(ui, title, &g.tx_open, .width = 600, .no_close_button = true) {
        langs[0] = bb_t(sh, "ma.lang.fa"); langs[1] = bb_t(sh, "ma.lang.en");
        cui_text(ui, bb_t(sh, "ma.tx.language"), .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
        cui_segmented(ui, "ma-tx-lang", langs, 2, &g.lang, .size = CUI_SIZE_SM);
        cui_text(ui, bb_t(sh, "ma.tx.model"), .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
        for (i = 0; i < g.nmodels; i++) {
            const bb_ma_model *m = &g.model[i];
            int ok_lang = bb_ma_model_supports(m->decl, LANGS[g.lang]);
            char line[300], sz[48];
            bool sel = g.model_sel == i;
            cui_push_id_int(ui, i);
            if (cui_card_begin(ui, &(cui_card_opts){ .width = CUI_FILL, .pad = 10, .gap = 4, .hoverable = true, .selected = sel })) g.model_sel = i;
            cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                cui_radio(ui, bb_rtl(sh) ? m->decl->name_fa : m->decl->name_en, &g.model_sel, i, .disabled = false);
                cui_spacer(ui);
                cui_badge(ui, bb_t(sh, bb_ma_dep_state_key(m->state)), .size = CUI_SIZE_SM, .tone = m->state == BB_MA_DEP_OK ? CUI_TONE_SUCCESS : CUI_TONE_NEUTRAL);
            }
            if (m->state == BB_MA_DEP_OK) { fmt_mb(sh, m->disk_bytes, sz, sizeof sz); snprintf(line, sizeof line, "%s %s \xc2\xb7 %s %s", m->pin.package_id, m->pin.version, bb_t(sh, "ma.tx.on_disk"), sz); }
            else if (m->download_bytes >= 0) { fmt_mb(sh, m->download_bytes, sz, sizeof sz); snprintf(line, sizeof line, "%s %s \xc2\xb7 %s %s", m->pin.package_id, m->pin.version, bb_t(sh, "ma.tx.download"), sz); }
            else snprintf(line, sizeof line, "%s %s \xc2\xb7 %s", m->pin.package_id, m->pin.version, bb_t(sh, "ma.tx.size_unknown"));
            cui_text(ui, line, .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
            if (!ok_lang) cui_text(ui, bb_t(sh, "ma.tx.lang_unsupported"), .size = 11.5f, .color = bb_c(sh, BB_ROLE_WARNING));
            cui_card_end(ui);
            cui_pop_id(ui);
        }
        if (g.last_refusal != BB_MA_R_NONE && !strcmp(g.last_what, "transcribe")) refusal_card(sh, g.last_refusal, g.last_msg);
        cui_text(ui, bb_t(sh, "ma.tx.local_note"), .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
        cui_dialog_footer(ui) {
            const bb_ma_model *m = g.model_sel >= 0 && g.model_sel < g.nmodels ? &g.model[g.model_sel] : NULL;
            if (cui_button(ui, bb_t(sh, "ma.cancel"), .variant = CUI_BUTTON_GHOST)) g.tx_open = false;
            if (cui_button(ui, bb_t(sh, "ma.tx.start"), .variant = CUI_BUTTON_PRIMARY, .disabled = !m || !bb_ma_model_supports(m ? m->decl : NULL, LANGS[g.lang]))) {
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
        if (g.handoff_rc == BBF_OK) bb_router_navigate_id(&sh->st->router, "SUB-01", NULL, 0, &e2);
    }
#else
    (void)sh;
#endif
}

static void job_row(bb_shell *sh, const bb_ma_rt *rt, const bb_ma_job *j) {
    cui_ctx *ui = sh->ui;
    char nm[300], stage[16] = "", line[300], pct[16];
    double pr = -1;
    int live = !bb_ma_job_terminal(j->state);
    int r = j->state == BB_MA_JOB_SUCCEEDED ? BB_MA_R_NONE : bb_ma_refusal_of(status_of(j->result), j->state);
    const char *icon = j->state == BB_MA_JOB_SUCCEEDED ? "circle-check" : j->state == BB_MA_JOB_FAILED ? "circle-alert" :
                       j->state == BB_MA_JOB_CANCELLED ? "circle-x" : j->state == BB_MA_JOB_INTERRUPTED ? "history" : "loader";
    if (live) pr = bb_ma_job_progress(j->job_id, stage, sizeof stage);
    cui_push_id(ui, j->job_id);
    cui_column(ui, .gap = 6, .width = CUI_FILL, .pad_y = 8) {
        cui_row(ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
            bb_icon(sh, icon, 16, bb_c(sh, j->state == BB_MA_JOB_SUCCEEDED ? BB_ROLE_SUCCESS : j->state == BB_MA_JOB_FAILED ? BB_ROLE_ERROR : BB_ROLE_TEXT_SECONDARY));
            cui_column(ui, .gap = 2, .width = CUI_FILL) {
                isolate(j->asset_name, nm, sizeof nm);
                cui_text(ui, nm, .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true, .direction = CUI_DIRECTION_AUTO);
                snprintf(line, sizeof line, "%s \xc2\xb7 %s %s \xc2\xb7 %s", bb_t(sh, state_key(j->state)), j->model.package_id, j->model.version,
                         bb_t(sh, !strcmp(j->language, "fa") ? "ma.lang.fa" : "ma.lang.en"));
                cui_text(ui, line, .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .nowrap = true);
            }
            if (live && j->state != BB_MA_JOB_CANCEL_REQUESTED) {
                if (cui_button(ui, bb_t(sh, "ma.job.cancel"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) bb_ma_cancel(rt, j->job_id);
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
            }
            if (j->state == BB_MA_JOB_SUCCEEDED) {
                if (cui_button(ui, bb_t(sh, "ma.job.provenance"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM))
                    bbf_strlcpy(g.prov_open, strcmp(g.prov_open, j->job_id) ? j->job_id : "", sizeof g.prov_open);
                if (cui_button(ui, bb_t(sh, "ma.handoff"), .variant = CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM, .icon = CUI_ICON_ARROW_UP_RIGHT)) handoff(sh, rt, j);
            }
        }
        if (live) {
            if (pr >= 0) {
                fmt_pct(sh, pr, pct, sizeof pct);
                cui_progress(ui, (float)pr, .height = 4);
                snprintf(line, sizeof line, "%s \xc2\xb7 %s", bb_t(sh, stage[0] ? (!strcmp(stage, "open") ? "ma.stage.open" : !strcmp(stage, "decode") ? "ma.stage.decode" : "ma.stage.transcribe") : "ma.stage.queued"), pct);
            } else {
                cui_progress(ui, 0, .indeterminate = true, .height = 4);   /* length unknown or not started: no number is invented */
                snprintf(line, sizeof line, "%s \xc2\xb7 %s", bb_t(sh, stage[0] ? (!strcmp(stage, "open") ? "ma.stage.open" : !strcmp(stage, "decode") ? "ma.stage.decode" : "ma.stage.transcribe") : "ma.stage.queued"),
                         bb_t(sh, "ma.job.progress_unknown"));
            }
            cui_text(ui, line, .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
        }
        if (j->retry_of[0]) {
            char n2[24], a[16];
            snprintf(a, sizeof a, "%d", j->attempt);
            fmt_num(sh, a, n2, sizeof n2);
            snprintf(line, sizeof line, "%s %s", bb_t(sh, "ma.job.attempt"), n2);
            cui_text(ui, line, .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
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
                cui_text(ui, p, .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
            } else refusal_card(sh, bb_ma_refusal_of(g.handoff_rc, -1), bbf_status_name(g.handoff_rc));
        }
    }
    bb_a11y(sh, 0, CUI_A11Y_STATUS, j->asset_name, bb_t(sh, state_key(j->state)), 0);
    cui_pop_id(ui);
}

static void jobs_panel(bb_shell *sh, const bb_ma_rt *rt) {
    int i;
    bb_panel_begin_id(sh, "ma-jobs", bb_t(sh, "ma.jobs.title"), "list-checks");
    if (g.recover_n > 0) {
        char a[16], n[24], b[200];
        snprintf(a, sizeof a, "%d", g.recover_n);
        fmt_num(sh, a, n, sizeof n);
        snprintf(b, sizeof b, "%s %s", n, bb_t(sh, "ma.jobs.recovered"));
        cui_text(sh->ui, b, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
    }
    if (g.last_refusal != BB_MA_R_NONE && !strcmp(g.last_what, "retry")) refusal_card(sh, g.last_refusal, g.last_msg);
    if (!g.njobs) cui_text(sh->ui, bb_t(sh, "ma.jobs.empty"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
    for (i = 0; i < g.njobs; i++) {
        if (i) cui_box(sh->ui, .width = CUI_FILL, .height = CUI_PX(1), .bg = bb_c(sh, BB_ROLE_BORDER)) {}
        job_row(sh, rt, &g.job[i]);
    }
    cui_text(sh->ui, bb_t(sh, "ma.jobs.footer"), .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
    bb_panel_end(sh);
}

void bb_view_media(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    bb_ma_rt rt;
    const bbf_ui_context *c = bb_services_context();
    int have = rt_get(sh, &rt);
    if (c && (c->generation != g.gen || strcmp(g.ws, c->scope.workspace_id) || strcmp(g.brand, c->scope.brand_id)) && !bb_ma_pending()) {
        g.gen = c->generation;
        bbf_strlcpy(g.ws, c->scope.workspace_id, sizeof g.ws);
        bbf_strlcpy(g.brand, c->scope.brand_id, sizeof g.brand);
        g.recovered = 0; g.nassets = g.njobs = 0; g.sel[0] = 0; g.deps_at = 0;
    }
    if (have && !g.recovered && !bb_ma_pending()) {   /* restart recovery: interrupted records shown as such, never rerun */
        bbf_error e;
        memset(&e, 0, sizeof e);
        g.recover_n = bb_ma_jobs_recover(rt.store, &e);
        memset(&e, 0, sizeof e);
        bb_ma_assets_recover(rt.store, &e);   /* I02: an import running at exit is shown as interrupted, never as an asset */
        g.recovered = 1;
    }
    bb_ma_poll(&rt);
    refresh(sh, &rt, 0);
    if (bb_ma_pending()) sh->pending_wake = sh->pending_wake > 0 && sh->pending_wake < 0.1f ? sh->pending_wake : 0.1f;
    cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .wrap = true) {
        /* the shared header already names the page (UI-POLISH-05); only the design's subtitle line is drawn here */
        cui_text(ui, bb_t(sh, "ma.subtitle"), .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        cui_badge(ui, bb_t(sh, "ma.engineering"), .tone = CUI_TONE_VIOLET);
        if (cui_button(ui, bb_t(sh, "ma.import"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_UPLOAD, .disabled = !have || g.deps_bad != 0))
            { g.import_open = true; g.last_refusal = BB_MA_R_NONE; }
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
        deps_panel(sh);
        return;
    }
    {   /* the page's own room, as the Content Board computes it (sidebar expanded 252 / collapsed 68, dock, 26 px pads) */
        float room = (float)sh->width - (sh->st->sidebar_collapsed ? 68.0f : 252.0f) - (sh->dock_open ? 341.0f : 0.0f) - 52.0f - 1.0f;
        int wide = room >= 1180.0f;
        if (room < 320.0f) room = 320.0f;
        if (wide) {
            float side = 420.0f, lib = room - side - 16.0f;
            cui_row(ui, .gap = 16, .width = CUI_PX(room), .align = CUI_ALIGN_START) {
                cui_column(ui, .gap = 12, .width = CUI_PX(lib), .justify = CUI_JUSTIFY_START) { library(sh, lib); }
                cui_column(ui, .gap = 12, .width = CUI_PX(side), .justify = CUI_JUSTIFY_START) { detail(sh); jobs_panel(sh, &rt); deps_panel(sh); }
            }
        } else {
            float half = (room - 16.0f) / 2.0f;
            library(sh, room);
            cui_row(ui, .gap = 16, .width = CUI_PX(room), .align = CUI_ALIGN_START) {
                cui_column(ui, .gap = 12, .width = CUI_PX(half)) { detail(sh); deps_panel(sh); }
                cui_column(ui, .gap = 12, .width = CUI_PX(half)) { jobs_panel(sh, &rt); }
            }
        }
    }
    import_dialog(sh, &rt);
    tx_dialog(sh, &rt);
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

/* ------------------------------------------------------------------ engineering self-test (BB_MA_SELFTEST=1)
 * Populated REAL product windows: the workspace, assets, jobs and transcripts were made beforehand by the functional
 * suite through the same product code on the same data root; the shell opens the last selected workspace through its
 * own switch path. Shots: 4 configurations (EN/FA x Light/Dark) x 1600x1000 and 1280x720, of the library + detail +
 * jobs (MA-LIB), the transcription setup dialog (MA-TX) and the expanded provenance (MA-PROV); MA-RUN starts one real
 * transcription of the longest asset and shows its live progress (page and OV-03); MA-END cancels it per job. */
#if defined(BB_UI_WIN32)
static const bb_selftest_shot ma_shots[] = {
    { "MEDIA-01", 1, 0, 1600, 1000, 0, 0, 1, "MA-LIB" },  { "MEDIA-01", 0, 0, 1600, 1000, 0, 0, 0, "MA-LIB" },
    { "MEDIA-01", 1, 1, 1600, 1000, 0, 0, 1, "MA-LIB" },  { "MEDIA-01", 0, 1, 1600, 1000, 0, 0, 0, "MA-LIB" },
    { "MEDIA-01", 1, 0, 1280, 720, 0, 0, 0, "MA-LIB" },   { "MEDIA-01", 0, 0, 1280, 720, 0, 0, 0, "MA-LIB" },
    { "MEDIA-01", 1, 1, 1280, 720, 0, 0, 0, "MA-LIB" },   { "MEDIA-01", 0, 1, 1280, 720, 0, 0, 0, "MA-LIB" },
    { "MEDIA-01", 1, 0, 1600, 1000, 0, 0, 1, "MA-TX" },   { "MEDIA-01", 0, 0, 1600, 1000, 0, 0, 0, "MA-TX" },
    { "MEDIA-01", 1, 1, 1600, 1000, 0, 0, 1, "MA-TX" },   { "MEDIA-01", 0, 1, 1600, 1000, 0, 0, 0, "MA-TX" },
    { "MEDIA-01", 1, 0, 1280, 720, 0, 0, 0, "MA-TX" },    { "MEDIA-01", 0, 1, 1280, 720, 0, 0, 0, "MA-TX" },
    { "MEDIA-01", 1, 0, 1600, 1000, 0, 0, 0, "MA-PROV" }, { "MEDIA-01", 0, 0, 1600, 1000, 0, 0, 0, "MA-PROV" },
    { "MEDIA-01", 1, 1, 1600, 1000, 0, 0, 0, "MA-PROV" }, { "MEDIA-01", 0, 1, 1600, 1000, 0, 0, 0, "MA-PROV" },
    { "MEDIA-01", 1, 0, 1280, 720, 0, 0, 0, "MA-PROV" },  { "MEDIA-01", 0, 1, 1280, 720, 0, 0, 0, "MA-PROV" },
    { "MEDIA-01", 1, 0, 1600, 1000, 0, 0, 0, "MA-RUN" },  { "MEDIA-01", 0, 0, 1600, 1000, 0, 0, 0, "MA-RUN" },
    { "MEDIA-01", 1, 1, 1600, 1000, 0, 0, 0, "MA-RUN" },  { "MEDIA-01", 0, 1, 1600, 1000, 0, 0, 0, "MA-RUN" },
    { "MEDIA-01", 1, 0, 1280, 720, 0, 1, 0, "MA-RUN" },   { "MEDIA-01", 0, 1, 1600, 1000, 0, 1, 1, "MA-RUN" },
    { "MEDIA-01", 1, 1, 1600, 1000, 0, 0, 0, "MA-END" },  { "MEDIA-01", 0, 0, 1280, 720, 0, 0, 0, "MA-END" },
};
#endif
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
void bb_media_selftest_prepare(bb_shell *sh, const char *label) {
    bb_ma_rt rt;
    const bb_ma_asset *a;
    int i;
    rt_get(sh, &rt);
    refresh(sh, &rt, 1);
    g.tx_open = false; g.import_open = false; g.prov_open[0] = 0;
    a = asset_named("sp_off");
    bbf_strlcpy(g.sel, a ? a->asset_id : g.nassets ? g.asset[0].asset_id : "", sizeof g.sel);
    if (!strcmp(label, "MA-TX")) { g.tx_open = true; g.lang = 0; g.model_sel = 0; }
    if (!strcmp(label, "MA-PROV")) for (i = 0; i < g.njobs; i++) if (g.job[i].state == BB_MA_JOB_SUCCEEDED) { bbf_strlcpy(g.prov_open, g.job[i].job_id, sizeof g.prov_open); break; }
    if (!strcmp(label, "MA-RUN") && !bb_ma_pending() && (a = asset_named("sp_long")) != NULL) {
        const bb_ma_model_decl *md;
        char jid[37];
        bbf_error e;
        memset(&e, 0, sizeof e);
        bb_ma_model_decls(&md);
        fprintf(stdout, "ma selftest: transcription of %s started: %s %s\n", a->name,
                bbf_status_name(bb_ma_transcribe(&rt, a->asset_id, "fa", &md[0].pin, NULL, jid, &e)), e.message);
        bbf_strlcpy(g.sel, a->asset_id, sizeof g.sel);
    }
    if (!strcmp(label, "MA-END")) for (i = 0; i < g.njobs; i++) if (!bb_ma_job_terminal(g.job[i].state)) bb_ma_cancel(&rt, g.job[i].job_id);
    refresh(sh, &rt, 1);
}
