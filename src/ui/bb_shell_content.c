/* PH03-W01 Content Workspace (owner: B-UI): PLAN-01 Content Board (work/board) and PLAN-04 Content Detail
 * (work/content/:id) on the canonical content model of the OPEN workspace (bb_content.h -> bbf_storage_sync.h 1.4.0).
 *
 *  - The board lists EVERY scoped content_item envelope by stage (no item cap: rows are allocated from the list; each
 *    column draws BB_CNT_PAGE cards newest first and offers "Show more"; counts, search and filters use every row).
 *    A card opens PLAN-04 on its exact canonical UUID (the card's accessible value); engineering identity (ids,
 *    digests) is not drawn on cards. Quick add / New content create a real content_item (stage "draft").
 *  - The detail page reads the exact head (rev + sha256, kept in the accessible identity value), the item's brief and
 *    both revision histories (the newest BB_HIST_MAX rows; older ones are counted, never silently dropped). Edit brief
 *    binds the edit to the head it started from (base_rev + base_sha256) and rewrites ONLY the members the user
 *    changed; every written member is validated in code points (strict UTF-8, ShortText <= 2000). A stale base, a
 *    brief created elsewhere meanwhile (re-read immediately before the create), a tombstone or an invalid value is
 *    refused with a plain-language reason; the draft is kept and nothing is retried or overwritten.
 *  - Sync state comes from storage on every read: pending ops (local.pending_ops), and the outbox outcomes of revisions
 *    the server never acknowledged (refused with the stored reason, conflict, blocked). A save confirmation never says
 *    "waiting to sync": the live badges do, so nothing stale survives an acknowledgement or a refusal.
 *  - User-facing errors are plain-language and localised; the storage status name and message go to the log only.
 *  - What has no admitted interface (stage transitions with prerequisites, stage settings, pillar / assignee / due
 *    filters, checklist, files, compare / restore, approval, Director / Subtitle / Publish) is shown disabled with its
 *    reason. No fixture data in the product; reads are local synchronous calls (no loading state is drawn).
 *  - Model state is keyed by (context generation, workspace, brand): any change re-reads, nothing of another scope is
 *    kept or shown. */
#include "bb_shell_priv.h"
#include "bb_nav.h"
#include "bb_content.h"
#include "bb_content_policy.h"
#include "bb_services.h"
#include "bb_workspace.h"
#include "bb_ui_kit.h"   /* BB-UX02 shared board / page-context primitives */
#include <cJSON.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

/* PH03-W04-I01: bounded formatting for display text. Truncation of a display string is intended (the buffer is the
 * visible budget), so it goes through one checked wrapper instead of GCC's -Wformat-truncation heuristics. */
#if defined(__GNUC__)
__attribute__((format(printf, 3, 4)))
#endif
static void bb_fmt(char *out, size_t cap, const char *fmt, ...) {
    va_list ap;
    if (!out || !cap) return;
    va_start(ap, fmt);
    (void)vsnprintf(out, cap, fmt, ap);
    va_end(ap);
}

/* PH03-W04-R01 D-1: a localized template ("... %s ... %s ...") filled with up to two arguments. The template comes
 * from the i18n table (UTF-8, never a C literal with non-ASCII bytes) and is never handed to printf. */
static void bb_tpl2(char *out, size_t cap, const char *tpl, const char *a, const char *b) {
    size_t n = 0;
    int k = 0;
    if (!out || !cap) return;
    while (tpl && *tpl && n + 1 < cap) {
        if (tpl[0] == '%' && tpl[1] == 's' && k < 2) {
            const char *x = k++ ? b : a;
            while (x && *x && n + 1 < cap) out[n++] = *x++;
            tpl += 2;
        } else out[n++] = *tpl++;
    }
    if (n + 1 >= cap) while (n > 0 && ((unsigned char)out[n - 1] & 0xC0) == 0x80) n--;   /* never end on a cut sequence */
    if (n + 1 >= cap && n > 0 && ((unsigned char)out[n - 1] & 0xC0) == 0xC0) n--;
    out[n] = 0;
}
/* a revision label ("r8", "b3") inside localized text: Latin digits like the revision list, LTR-isolated (LRI .. PDI)
 * so it keeps its order in an RTL sentence */
static void rev_label(char *out, size_t cap, int brief, long long rev) {
    bb_fmt(out, cap, "\xE2\x81\xA6%s%lld\xE2\x81\xA9", brief ? "b" : "r", rev);
}

typedef struct bb_cnt_view {
    /* scope key of what is loaded */
    uint64_t gen;
    char ws[37], brand[37];
    /* board */
    int b_loaded, b_rc;
    bb_cnt_row *rows;                /* every row of the list (bbf_alloc), oldest first as storage orders them */
    int nrows;
    int pending_items, refused_total, conflict_total, blocked_total;
    char b_err[400];
    char quick[BB_TITLE_BUF], new_title[BB_TITLE_BUF], filter[512];
    int fmt_sel, stage_sel;          /* 0 = all */
    bool show_archived, new_open;
    int col_pages[BB_COL_COUNT];     /* pages of BB_CNT_PAGE cards shown per column (>= 1) */
    char b_msg[400];
    /* PH03-W04-I01 product controls */
    bb_authz authz;                  /* P-02 view of the open workspace, re-read with the board / detail */
    char link_state[24];
    unsigned char *appr;             /* per board row: BB_APPR_* (approval indicator) */
    bb_media_row *media;             /* every live asset bound to a content item (newest last) */
    int nmedia;
    bool attention_only;             /* filter: refused / conflict / pending / approval needs attention */
    char b_note[400];                /* last board action outcome (success: info; refusal: error) */
    int b_note_role;
    char mc_id[37];                  /* move-menu verdict cache: content id + exact head it was computed on */
    long long mc_rev;
    char mc_sha[65];
    bb_stage_verdict mc[BB_STAGE_COUNT];
    unsigned moves, move_refusals, approvals; /* tests */
    /* PLAN-04 (PH03-W04-I01): approval, revisions (exact), comparison, restore, undo */
    bb_approval_view d_appr;
    int rx_tab;                      /* 0 content item, 1 brief */
    bb_rev_row rx[BB_HIST_MAX];
    int nrx, rx_total, rx_rc;
    char cmp_kind[16], cmp_id[37], cmp_sha[65], cmp_head_sha[65], cmp_state[16];
    long long cmp_rev, cmp_head_rev;
    bb_diff_row diff[24];
    int ndiff, diff_total, cmp_rc;
    bool rs_open;                    /* restore confirmation */
    char rs_kind[16], rs_id[37], rs_src_sha[65], rs_base_sha[65];
    long long rs_src_rev, rs_base_rev;
    int rs_ndiff;
    int board_scroll;                /* PH03-W04-R01: the board needed its horizontal scroll this frame (tests) */
    int board_wrap;                  /* PRV-015: the columns did not fit and continue on the next row (tests) */
    float board_colw;                /* ... and the column width the shared layout gave it */
    int undo_valid;                  /* the last restore/undo of this page can be undone (compare-and-apply) */
    char undo_kind[16], undo_id[37], undo_applied_sha[65], undo_prev_sha[65];
    long long undo_applied_rev, undo_prev_rev;
    unsigned restores, undos;        /* tests */
    char pend_act[16], pend_id[37], pend_sha[65], pend_title[200];   /* the board action chosen this frame */
    long long pend_rev;
    int pend_to;
    unsigned creates;                /* successful creates (tests) */
    char last_created[37];           /* id of the last successful create (tests: exact identity, Issue #90) */
    /* detail */
    char d_id[37];                   /* content id the detail model is for */
    int d_loaded, d_rc, d_brief_rc, d_hist_rc, d_bhist_rc;
    bb_cnt_row item;
    bb_brief brief;
    bb_hist_row hist[BB_HIST_MAX], bhist[BB_HIST_MAX];
    int nhist, nbhist, hist_total, bhist_total;
    char d_err[400];
    long long want_rev;              /* revision the opener asked for (0: the head) */
    char want_id[37];
    /* brief editing: bound to the head it started from */
    bool editing;
    char draft[BB_BRIEF_FIELDS][BB_BRIEF_TEXT_MAX];
    char orig[BB_BRIEF_FIELDS][BB_BRIEF_TEXT_MAX];   /* head values the edit started from (untouched = not rewritten) */
    char edit_brief_id[37], edit_sha[65];
    long long edit_rev;              /* 0: the item has no brief yet (save creates it) */
    int save_rc;                     /* last save status */
    long long saved_rev;             /* brief revision the last successful save created (message shown while it is the head) */
    char save_msg[400];
    int bad_field;                   /* field the last validation refused (-1 none) */
    unsigned saves, refusals;        /* tests */
    float colw, pagew;               /* this frame's detail column / page widths (long unbroken text wraps inside them) */
    /* PRV-R06 PRV-012 title edit: bound to the exact head it started from (rev AND sha256) */
    bool t_edit;
    int t_confirm;                   /* approved content: the save waits for "Save and return to Review" */
    char t_draft[BB_TITLE_BUF];
    long long t_rev;
    char t_sha[65];
    int t_rc;
    char t_msg[400];
    unsigned renames;                /* tests */
    /* PRV-R06 PRV-017 delete: confirmation bound to the exact head, with the dependents read when it opened */
    bool del_open;
    bb_content_deps del_deps;
    long long del_rev;
    char del_sha[65], del_title[200];
    unsigned deletes;                /* tests */
    int b_frame, d_frame;            /* frame each page was last drawn in: a gap = the page was (re-)entered -> re-read */
} bb_cnt_view;

enum { BB_APPR_NONE = 0, BB_APPR_EFFECTIVE, BB_APPR_CLAIMED, BB_APPR_STALE, BB_APPR_LINKED };

/* thumbnail textures of image assets (device-local files), keyed by asset id; dropped with the scope */
typedef struct bb_cnt_thumb { char asset_id[37]; cui_texture tex; int w, h, failed; } bb_cnt_thumb;
#define BB_THUMBS 96
static bb_cnt_thumb g_thumb[BB_THUMBS];
static int g_nthumb;
static void thumbs_clear(bb_shell *sh) {
    int i;
    for (i = 0; i < g_nthumb; i++) if (g_thumb[i].tex && sh && sh->ui) cui_image_destroy(sh->ui, g_thumb[i].tex);
    g_nthumb = 0;
}

static bb_cnt_view g_cv;
static bb_shell *g_cv_sh;   /* the shell that owns the thumbnail textures */
static int g_cv_init;
static bb_cnt_view *CV(void) {
    if (!g_cv_init) {
        memset(&g_cv, 0, sizeof g_cv);
        g_cv.bad_field = -1;
        g_cv_init = 1;
    }
    return &g_cv;
}

static void rows_free(bb_cnt_view *v) {
    bbf_free(v->rows);
    v->rows = NULL;
    v->nrows = 0;
    bbf_free(v->appr);
    v->appr = NULL;
    bbf_free(v->media);
    v->media = NULL;
    v->nmedia = 0;
    v->mc_id[0] = 0;
}

/* -------------------------------------------------------------- scope key: any change drops everything loaded */
static void scope_check(const bb_content_service *s) {
    bb_cnt_view *v = CV();
    uint64_t g = bb_services_generation();
    int c;
    if (v->gen == g && !strcmp(v->ws, s->workspace_id) && !strcmp(v->brand, s->brand_id)) return;
    thumbs_clear(g_cv_sh);
    v->b_note[0] = 0;
    memset(&v->authz, 0, sizeof v->authz);
    bb_brief_free(&v->brief);
    rows_free(v);
    v->b_loaded = v->d_loaded = 0;
    v->editing = false;
    v->d_id[0] = v->b_msg[0] = v->save_msg[0] = 0;
    v->saved_rev = 0;
    for (c = 0; c < BB_COL_COUNT; c++) v->col_pages[c] = 1;
    v->gen = g;
    bbf_strlcpy(v->ws, s->workspace_id, sizeof v->ws);
    bbf_strlcpy(v->brand, s->brand_id, sizeof v->brand);
}

/* F-07: a plain-language, localised message for the user; the status name and storage message go to the log */
static const char *err_key(int code) {
    switch (code) {
    case BBF_E_CONFLICT: return "cnt.err.conflict";
    case BBF_E_STATE: return "cnt.err.state";
    case BBF_E_FORMAT: return "cnt.err.format";
    case BBF_E_ARG: return "cnt.err.arg";
    case BBF_E_FORBIDDEN: return "cnt.err.forbidden";
    case BBF_E_NOT_FOUND: return "cnt.err.not_found";
    case BBF_E_DISK_FULL: return "cnt.err.disk_full";
    case BBF_E_IO: case BBF_E_DB: case BBF_E_BUSY: case BBF_E_TIMEOUT: return "cnt.err.storage";
    case BBF_E_UNAVAILABLE: case BBF_E_NOT_IMPLEMENTED: return "cnt.err.unavailable";
    default: return "cnt.err.other";
    }
}
static void status_text(bb_shell *sh, const char *key, const bbf_error *e, char *out, size_t cap) {
    if (e && e->code) {
        bbf_log(BBF_LOG_WARN, "ui", "content workspace: %s: %s %s", key, bbf_status_name(e->code), e->message);
        snprintf(out, cap, "%s %s", bb_t(sh, key), bb_t(sh, err_key(e->code)));
    } else snprintf(out, cap, "%s", bb_t(sh, key));
}


/* Display copy of a text in which a run without spaces that is wider than max_w gets a line break inserted where it
 * reaches that width (CUI wraps at spaces; a 2000-character Persian word or a run of 4-byte symbols would otherwise
 * draw as one line past its panel). Display only: the stored text is never changed and nothing is removed. Returns a
 * pointer to a static buffer valid until the next call (cui_text copies what it draws). */
static const char *disp_wrap(bb_shell *sh, const char *src, cui_font font, float size, float max_w) {
    static char buf[BB_SHORT_BUF + 1024];
    size_t o = 0, i = 0, n = src ? strlen(src) : 0;
    float run = 0.0f;
    if (!src || max_w < 40.0f) return src ? src : "";
    while (i < n && o + 6 < sizeof buf) {
        size_t k = 1;
        unsigned char c = (unsigned char)src[i];
        if (c >= 0xF0) k = 4; else if (c >= 0xE0) k = 3; else if (c >= 0xC0) k = 2;
        if (i + k > n) k = n - i;
        if (c == ' ' || c == '\n' || c == '\t') run = 0.0f;
        else {
            float w = cui_measure_text(sh->ui, font, size, src + i, (int)k).width;
            if (run + w > max_w && run > 0.0f) { buf[o++] = '\n'; run = 0.0f; }
            run += w;
        }
        memcpy(buf + o, src + i, k);
        o += k;
        i += k;
    }
    buf[o] = 0;
    return buf;
}

static const char *stage_label(bb_shell *sh, const char *stage) {
    char key[64];
    static char buf[2][80];
    static int k;
    const char *t;
    if (bb_stage_of(stage) == BB_STAGE_UNKNOWN) return stage && *stage ? stage : "?";
    snprintf(key, sizeof key, "cnt.stage.%.40s", stage);
    t = bb_t(sh, key);
    k ^= 1;
    bbf_strlcpy(buf[k], t, sizeof buf[k]);
    return buf[k];
}

/* a refusal reason stored by storage ("forbidden", "validation_failed", ...): localised when known, else as stored */
static void refusal_text(bb_shell *sh, const char *reason, char *out, size_t cap) {
    char key[128];
    const char *t;
    snprintf(key, sizeof key, "cnt.reason.%.100s", reason && *reason ? reason : "none");
    t = bb_t(sh, key);
    /* joined with bounded copies (no %s of a member of the large static view: GCC sizes it as the whole object) */
    bbf_strlcpy(out, bb_t(sh, "cnt.refused_by_server"), cap);
    if (strlen(out) + 1 < cap) strcat(out, " ");
    {
        size_t l = strlen(out);
        if (l < cap) bbf_strlcpy(out + l, strcmp(t, key) ? t : (reason && *reason ? reason : ""), cap - l);
    }
}

/* "n older revisions not shown" style counts: "<n> <label>" */
static void count_line(char *out, size_t cap, int n, const char *label) { snprintf(out, cap, "%d %s", n, label); }

/* text-limit message for a refused field / title */
static void limit_text(bb_shell *sh, const char *what, int why, long cps, char *out, size_t cap, int max) {
    if (why == BB_TEXT_INVALID) snprintf(out, cap, "%s: %s", what, bb_t(sh, "cnt.text_invalid"));
    else if (why == BB_TEXT_EMPTY) snprintf(out, cap, "%s: %s", what, bb_t(sh, "cnt.text_empty"));
    else if (cps > max) snprintf(out, cap, "%s: %s (%ld / %d)", what, bb_t(sh, "cnt.text_too_long"), cps, max);
    else snprintf(out, cap, "%s: %s (> %d)", what, bb_t(sh, "cnt.text_too_long"), max);
}

/* workspace-level sync line: the root's sync_json when bound (OD-8), else the honest local state; refusals, conflicts
 * and blocked ops of the scope come from the outbox (bb_sync_entities totals) */
static void sync_line(bb_shell *sh, char *out, size_t cap, int *role, int with_refusals) {
    const bb_account_service *a = bb_services_account();
    bb_cnt_view *v = CV();
    bb_sync_info si;
    char *j;
    bbf_error e;
    memset(&e, 0, sizeof e);
    *role = BB_ROLE_TEXT_MUTED;
    if (with_refusals && v->refused_total > 0) {
        snprintf(out, cap, "%s: %d", bb_t(sh, "cnt.sync_refused_n"), v->refused_total);
        *role = BB_ROLE_ERROR;
        return;
    }
    if (v->conflict_total > 0 || v->blocked_total > 0) {
        snprintf(out, cap, "%s: %d", bb_t(sh, "cnt.sync_conflicts"), v->conflict_total + v->blocked_total);
        *role = BB_ROLE_ERROR;
        return;
    }
    snprintf(out, cap, "%s", bb_t(sh, "cnt.sync_unknown"));
    if (!a->sync_json || !(j = a->sync_json(a->user, &e))) {   /* no account service: the store's own sync metadata */
        char ls[24];
        int uns, con;
        memset(&e, 0, sizeof e);
        if (bb_content_sync_state(bb_content_svc(), ls, &uns, &con, &e) != BBF_OK) return;
        if (con > 0) { snprintf(out, cap, "%s: %d", bb_t(sh, "cnt.sync_conflicts"), con); *role = BB_ROLE_ERROR; }
        else if (uns > 0) { snprintf(out, cap, "%s: %d", bb_t(sh, "cnt.sync_pending_n"), uns); *role = BB_ROLE_WARNING; }
        else if (!strcmp(ls, "local") || !ls[0]) snprintf(out, cap, "%s", bb_t(sh, "cnt.sync_local"));
        else if (!strcmp(ls, "linked")) snprintf(out, cap, "%s", bb_t(sh, "cnt.sync_up_to_date"));
        else snprintf(out, cap, "%s", bb_t(sh, "cnt.sync_paused"));
        return;
    }
    if (bb_sync_parse(j, &si) == 0) {
        if (!strcmp(si.mode, "local")) snprintf(out, cap, "%s", bb_t(sh, "cnt.sync_local"));
        else if (si.conflicts > 0) { snprintf(out, cap, "%s: %d", bb_t(sh, "cnt.sync_conflicts"), si.conflicts); *role = BB_ROLE_ERROR; }
        else if (si.pending_ops > 0) { snprintf(out, cap, "%s: %d", bb_t(sh, "cnt.sync_pending_n"), si.pending_ops); *role = BB_ROLE_WARNING; }
        else snprintf(out, cap, "%s", bb_t(sh, "cnt.sync_up_to_date"));
    }
    bbf_free(j);
}

static void unavailable_state(bb_shell *sh, const bb_content_service *s) {
    cui_ctx *ui = sh->ui;
    bb_panel_begin_id(sh, "cnt-unavailable", bb_t(sh, "cnt.unavailable_title"), "database");
    bb_status_line(sh, "circle-alert", BB_ROLE_TEXT_MUTED, bb_t(sh, s->reason_key ? s->reason_key : "cnt.no_workspace"));
    if (cui_button(ui, bb_t(sh, "cnt.choose_workspace"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
        bbf_error e;
        bb_router_navigate_id(&sh->st->router, "AUTH-03", NULL, 0, &e);
    }
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.choose_workspace"), "", 0u);
    bb_panel_end(sh);
}

static void fixture_badge(bb_shell *sh, const bb_content_service *s) {
    if (s->fixture) cui_badge(sh->ui, s->fixture, .tone = CUI_TONE_WARNING, .icon = CUI_ICON_INFO);
}

/* ============================================================== PH03-W04-I01 shared product helpers */
/* authority + link state of the open workspace (fail closed: an unreadable authority is read-only) */
static void authz_load(const bb_content_service *s) {
    bb_cnt_view *v = CV();
    bbf_error e;
    int un = 0, cf = 0;
    memset(&e, 0, sizeof e);
    if (bb_content_authz(s, &v->authz, &e) != BBF_OK)
        bbf_log(BBF_LOG_WARN, "ui", "content: authority view unavailable (%s): read-only", bbf_status_name(e.code));
    memset(&e, 0, sizeof e);
    if (bb_content_sync_state(s, v->link_state, &un, &cf, &e) != BBF_OK) bbf_strlcpy(v->link_state, "", sizeof v->link_state);
}
static int can(unsigned act) { return (CV()->authz.actions & act) == act; }
/* a linked (or linked-paused) workspace: linked approval, restore and undo are unavailable until W-2..W-5 */
static int ws_linked(void) {
    const bb_cnt_view *v = CV();
    return v->authz.linked || !strcmp(v->link_state, "linked") || !strcmp(v->link_state, "paused");
}
/* a policy refusal code -> plain-language text ("cnt.why.<code>", else the generic text and the code) */
static void why_text(bb_shell *sh, const char *code, char *out, size_t cap) {
    char key[96];
    const char *t;
    bb_fmt(key, sizeof key, "cnt.why.%.80s", code && *code ? code : "other");
    t = bb_t(sh, key);
    if (strcmp(t, key)) bbf_strlcpy(out, t, cap);
    else bb_fmt(out, cap, "%s (%s)", bb_t(sh, "cnt.why.other"), code ? code : "");
}
/* the authority notice of a workspace that cannot write (never shown for a never-linked local workspace) */
static void authz_notice(bb_shell *sh) {
    const char *k = bb_authz_reason_key(&CV()->authz);
    if (k) bb_status_line(sh, "lock", BB_ROLE_WARNING, bb_t(sh, k));
}
static const bb_media_row *media_of(const char *content_id) {
    const bb_cnt_view *v = CV();
    const bb_media_row *best = NULL;
    int i;
    for (i = 0; i < v->nmedia; i++) {
        const bb_media_row *m = &v->media[i];
        if (strcmp(m->content_id, content_id)) continue;
        if (!best || (!strcmp(m->kind, "image") && strcmp(best->kind, "image"))) best = m;   /* a picture beats a video tile */
    }
    return best;
}
/* the texture of an image asset whose local file is present (status ok/stale), else 0; loaded once per scope */
static cui_texture thumb_of(bb_shell *sh, const bb_media_row *m, int *w, int *h) {
    int i;
    if (!m || strcmp(m->kind, "image") || !m->path[0] || !strcmp(m->status, "missing") || !strcmp(m->status, "mismatch")) return 0;
    for (i = 0; i < g_nthumb; i++)
        if (!strcmp(g_thumb[i].asset_id, m->asset_id)) { *w = g_thumb[i].w; *h = g_thumb[i].h; return g_thumb[i].failed ? 0 : g_thumb[i].tex; }
    if (g_nthumb >= BB_THUMBS) return 0;
    g_cv_sh = sh;
    {
        bb_cnt_thumb *t = &g_thumb[g_nthumb++];
        memset(t, 0, sizeof *t);
        bbf_strlcpy(t->asset_id, m->asset_id, sizeof t->asset_id);
        t->tex = cui_image_load(sh->ui, m->path, &t->w, &t->h);
        t->failed = !t->tex;
        if (t->failed) bbf_log(BBF_LOG_WARN, "ui", "content: thumbnail could not be read (asset %s)", m->asset_id);
        *w = t->w; *h = t->h;
        return t->tex;
    }
}
static void duration_text(long long us, char *out, size_t cap) {
    long long sec = (us + 500000) / 1000000;
    if (us <= 0) { out[0] = 0; return; }
    bb_fmt(out, cap, "%lld:%02lld", sec / 60, sec % 60);
}

/* ============================================================== PLAN-01 board */
static void board_load(bb_shell *sh, const bb_content_service *s) {
    bb_cnt_view *v = CV();
    bbf_error e;
    char *j;
    int i;
    memset(&e, 0, sizeof e);
    v->b_err[0] = 0;
    rows_free(v);
    v->pending_items = v->refused_total = v->conflict_total = v->blocked_total = 0;
    if (!(j = bb_content_list_json(s, &e))) {
        v->b_rc = e.code ? e.code : BBF_E_IO;
        status_text(sh, "cnt.list_failed", &e, v->b_err, sizeof v->b_err);
    } else {
        int n = bb_cnt_rows_all(j, &v->rows);
        bbf_free(j);
        if (n < 0) { v->b_rc = BBF_E_FORMAT; status_text(sh, "cnt.list_failed", NULL, v->b_err, sizeof v->b_err); }
        else {
            v->nrows = n;
            v->b_rc = BBF_OK;
            memset(&e, 0, sizeof e);
            if (bb_sync_entities(s, v->rows, n, &v->refused_total, &v->conflict_total, &v->blocked_total, &e) != BBF_OK)
                bbf_log(BBF_LOG_WARN, "ui", "content board: outbox read: %s", bbf_status_name(e.code));
            for (i = 0; i < n; i++) if (v->rows[i].pending_ops > 0) v->pending_items++;
            /* PH03-W04-I01: approval indicator per row (review / approved, or any row with approvals) */
            v->appr = n ? (unsigned char *)bbf_alloc((size_t)n) : NULL;
            if (v->appr) memset(v->appr, 0, (size_t)n);
            for (i = 0; v->appr && i < n; i++) {
                int st = bb_stage_of(v->rows[i].stage);
                bb_approval_view av;
                if (st != BB_STAGE_REVIEW && st != BB_STAGE_APPROVED) continue;
                memset(&e, 0, sizeof e);
                if (bb_content_approval(s, v->rows[i].id, &av, &e) != BBF_OK) continue;
                if (av.effective) v->appr[i] = BB_APPR_EFFECTIVE;
                else if (av.claims_without) v->appr[i] = BB_APPR_CLAIMED;
                else if (av.linked_unavailable) v->appr[i] = BB_APPR_LINKED;
                else if (av.n > 0 && st == BB_STAGE_REVIEW) v->appr[i] = BB_APPR_STALE;
            }
            memset(&e, 0, sizeof e);
            if (bb_content_media(s, &v->media, &v->nmedia, &e) != BBF_OK)
                bbf_log(BBF_LOG_WARN, "ui", "content board: media read: %s", bbf_status_name(e.code));
        }
    }
    authz_load(s);
    v->b_loaded = 1;
}

/* every entry re-reads (the header hook and the view share it, so one frame reads once) */
static void board_ensure(bb_shell *sh, const bb_content_service *s) {
    bb_cnt_view *v = CV();
    scope_check(s);
    if (v->b_frame == sh->frame_count && v->b_loaded) return;
    if (!v->b_loaded || v->b_frame + 1 < sh->frame_count) { board_load(sh, s); v->b_msg[0] = 0; v->b_note[0] = 0; }
    v->b_frame = sh->frame_count;
}

static void open_content(bb_shell *sh, const char *id) {
    char path[96];
    bbf_error e;
    if (!bb_uuid_valid(id)) return;
    snprintf(path, sizeof path, "work/content/%.36s", id);
    bb_router_navigate_path(&sh->st->router, path, &e);
}

static const char *const k_formats[] = { "", "undecided", "reel", "image", "carousel" };
#define NFMT 5

static int row_needs_attention(const bb_cnt_view *v, const bb_cnt_row *r) {
    int i = (int)(r - v->rows);
    int a = (v->appr && i >= 0 && i < v->nrows) ? v->appr[i] : BB_APPR_NONE;
    return r->refused || r->conflicts || r->blocked || r->pending_ops > 0 || a == BB_APPR_CLAIMED || a == BB_APPR_STALE;
}
static int row_visible(bb_cnt_view *v, const bb_cnt_row *r) {
    int st = bb_stage_of(r->stage);
    if (v->attention_only && !row_needs_attention(v, r)) return 0;
    if (st == BB_STAGE_ARCHIVED && !v->show_archived) return 0;
    if (v->stage_sel > 0 && st != v->stage_sel - 1) return 0;
    if (v->fmt_sel > 0 && strcmp(r->format, k_formats[v->fmt_sel])) return 0;
    if (v->filter[0]) {   /* case-insensitive for ASCII, exact bytes otherwise (FA text) */
        const char *h = r->title, *n = v->filter;
        size_t ln = strlen(n), i;
        int hit = 0;
        for (; *h && !hit; h++) {
            for (i = 0; i < ln && h[i]; i++) {
                char a = h[i], b = n[i];
                if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
                if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
                if (a != b) break;
            }
            if (i == ln) hit = 1;
        }
        if (!hit) return 0;
    }
    return 1;
}

static int do_create(bb_shell *sh, const bb_content_service *s, char *title, size_t cap, int open_after) {
    bb_cnt_view *v = CV();
    char id[37];
    bbf_error e;
    long cps;
    int rc, why = bb_text_check(title, 1, BB_TITLE_MAX_CP, cap, &cps);
    memset(&e, 0, sizeof e);
    if (why != BB_TEXT_OK) {   /* refused before storage; the typed text stays in the field */
        limit_text(sh, bb_t(sh, "cnt.title"), why, cps, v->b_msg, sizeof v->b_msg, BB_TITLE_MAX_CP);
        return why == BB_TEXT_INVALID ? BBF_E_FORMAT : BBF_E_ARG;
    }
    rc = bb_content_create(s, title, id, &e);
    if (rc == BBF_OK) {
        v->creates++;
        bbf_strlcpy(v->last_created, id, sizeof v->last_created);   /* the exact id storage returned (Issue #90) */
        title[0] = 0;
        v->b_msg[0] = 0;
        board_load(sh, s);
        if (open_after) open_content(sh, id);
    } else status_text(sh, "cnt.create_failed", &e, v->b_msg, sizeof v->b_msg);
    return rc;
}

/* ---------------------------------------------------------------- PLAN-01 stage / approval actions (canonical policy) */
static void detail_load(bb_shell *sh, const bb_content_service *s, const char *id);
/* after a stage / approval / restore / undo outcome both pages show the live state (whichever are loaded) */
static void content_reload(bb_shell *sh, const bb_content_service *s) {
    bb_cnt_view *v = CV();
    char id[37];
    board_load(sh, s);
    if (v->d_loaded && v->d_id[0]) { bbf_strlcpy(id, v->d_id, sizeof id); detail_load(sh, s, id); }
}
static void note(int role, const char *text) {
    bb_cnt_view *v = CV();
    v->b_note_role = role;
    bbf_strlcpy(v->b_note, text, sizeof v->b_note);
}
/* a refused board action: plain-language reason; a stale base re-reads the board so the user acts on the live head */
static void board_refused(bb_shell *sh, const bb_content_service *s, int rc, const bbf_error *e, const char *what) {
    bb_cnt_view *v = CV();
    char code[48], why[300], msg[400];
    bb_refusal_code(e, code, sizeof code);
    if (!code[0] && rc == BBF_E_CONFLICT) bbf_strlcpy(code, "stale_revision", sizeof code);
    if (!code[0] && rc == BBF_E_FORBIDDEN) bbf_strlcpy(code, "forbidden", sizeof code);
    if (rc == BBF_E_BUSY) bbf_strlcpy(code, "busy", sizeof code);   /* PRV-R06-D01: bounded lock wait expired; nothing written */
    bbf_log(BBF_LOG_WARN, "ui", "content board: %s refused: %s %s", what, bbf_status_name(rc), e ? e->message : "");
    why_text(sh, code, why, sizeof why);
    bb_fmt(msg, sizeof msg, "%s %s", bb_t(sh, "cnt.action_refused"), why);
    v->move_refusals++;
    content_reload(sh, s);   /* nothing was written; show the live state (stale-base recovery) */
    note(BB_ROLE_ERROR, msg);
}
static int move_card(bb_shell *sh, const bb_content_service *s, const char *id, long long rev, const char *sha, const char *title,
                     const char *to) {
    bb_cnt_view *v = CV();
    bbf_error e;
    char cid[37], csha[65], ttl[200], msg[400];
    long long nr = 0;
    int rc;
    bbf_strlcpy(cid, id, sizeof cid); bbf_strlcpy(csha, sha, sizeof csha); bbf_strlcpy(ttl, title, sizeof ttl);   /* rows are re-read */
    memset(&e, 0, sizeof e);
    rc = bb_content_stage_move(s, cid, rev, csha, to, &nr, NULL, &e);
    if (rc != BBF_OK) { board_refused(sh, s, rc, &e, "stage move"); return rc; }
    v->moves++;
    content_reload(sh, s);
    bb_fmt(msg, sizeof msg, "%s \xE2\x80\x9C%s\xE2\x80\x9D \xE2\x86\x92 %s", bb_t(sh, "cnt.moved"), ttl, stage_label(sh, to));
    note(BB_ROLE_SUCCESS, msg);
    return BBF_OK;
}
static int approve_card(bb_shell *sh, const bb_content_service *s, const char *id, long long rev, const char *sha, const char *title) {
    bb_cnt_view *v = CV();
    bbf_error e;
    char cid[37], csha[65], ttl[200], msg[400];
    int rc;
    bbf_strlcpy(cid, id, sizeof cid); bbf_strlcpy(csha, sha, sizeof csha); bbf_strlcpy(ttl, title, sizeof ttl);
    memset(&e, 0, sizeof e);
    rc = bb_content_approve_head(s, cid, rev, csha, bb_t(sh, "cnt.approver_local"), NULL, NULL, &e);
    if (rc != BBF_OK) { board_refused(sh, s, rc, &e, "approve"); return rc; }
    v->approvals++;
    content_reload(sh, s);
    bb_fmt(msg, sizeof msg, "%s \xE2\x80\x9C%s\xE2\x80\x9D", bb_t(sh, "cnt.approved_msg"), ttl);
    note(BB_ROLE_SUCCESS, msg);
    return BBF_OK;
}
static int revoke_card(bb_shell *sh, const bb_content_service *s, const char *id, const char *title) {
    bbf_error e;
    bb_approval_view av;
    char cid[37], ttl[200], msg[400];
    int rc;
    bbf_strlcpy(cid, id, sizeof cid); bbf_strlcpy(ttl, title, sizeof ttl);
    memset(&e, 0, sizeof e);
    if ((rc = bb_content_approval(s, cid, &av, &e)) != BBF_OK || av.effective_idx < 0) {
        if (rc == BBF_OK) rc = bbf_err(&e, BBF_E_STATE, "ui", "no_effective_approval: nothing to revoke");
        board_refused(sh, s, rc, &e, "revoke");
        return rc;
    }
    rc = bb_content_revoke(s, av.a[av.effective_idx].id, &e);
    if (rc != BBF_OK) { board_refused(sh, s, rc, &e, "revoke"); return rc; }
    content_reload(sh, s);
    bb_fmt(msg, sizeof msg, "%s \xE2\x80\x9C%s\xE2\x80\x9D", bb_t(sh, "cnt.revoked_msg"), ttl);
    note(BB_ROLE_SUCCESS, msg);
    return BBF_OK;
}
/* the read-only verdict of every target for the card's exact head (computed once per head while its menu is open) */
static void menu_verdicts(const bb_content_service *s, const bb_cnt_row *r) {
    bb_cnt_view *v = CV();
    int t;
    if (!strcmp(v->mc_id, r->id) && v->mc_rev == r->rev && !strcmp(v->mc_sha, r->sha256)) return;
    for (t = 0; t < BB_STAGE_COUNT; t++) {
        bbf_error e;
        memset(&e, 0, sizeof e);
        if (bb_content_stage_check(s, r->id, r->rev, r->sha256, bb_stage_name(t), &v->mc[t], &e) != BBF_OK) {
            memset(&v->mc[t], 0, sizeof v->mc[t]);
            bb_refusal_code(&e, v->mc[t].reason, sizeof v->mc[t].reason);
            if (!v->mc[t].reason[0]) bbf_strlcpy(v->mc[t].reason, "unavailable", sizeof v->mc[t].reason);
        }
    }
    bbf_strlcpy(v->mc_id, r->id, sizeof v->mc_id);
    v->mc_rev = r->rev;
    bbf_strlcpy(v->mc_sha, r->sha256, sizeof v->mc_sha);
}
/* a refused target is listed (disabled, with its reason) only when it is a policy edge the user could reach later; a
 * non-edge is simply not a move */
static int listed_refusal(const char *reason) {
    return reason[0] && strcmp(reason, "not_an_edge") && strcmp(reason, "unknown_stage") && strcmp(reason, "event_not_client") &&
           strcmp(reason, "unavailable");
}
/* the card's stage menu: every allowed canonical target, refused edges with their reason, approve / revoke */
static void stage_menu_items(bb_shell *sh, const bb_content_service *s, const bb_cnt_row *r, int appr, int labeled);
static void stage_menu(bb_shell *sh, const bb_content_service *s, const bb_cnt_row *r, int appr, int labeled) {
    cui_ctx *ui = sh->ui;
    bool open = false;
    /* the menu trigger sits in its own box: the box carries the accessible name (the action) and value (the item) */
    cui_box(ui, .id = "cnt-stage-menu") {
        open = cui_menu_begin(ui, bb_t(sh, labeled ? "cnt.change_stage" : "cnt.move_menu"),
                              &(cui_menu_opts){ .icon_only = !labeled, .icon = labeled ? CUI_ICON_ARROW_RIGHT : CUI_ICON_ELLIPSIS,
                                                .variant = labeled ? CUI_BUTTON_OUTLINE : CUI_BUTTON_GHOST, .width = 300 });
        if (open) stage_menu_items(sh, s, r, appr, labeled);
    }
    bb_a11y(sh, cui_make_id(ui, "cnt-stage-menu"), CUI_A11Y_BUTTON, bb_t(sh, labeled ? "cnt.change_stage" : "cnt.move_menu"), r->title, 0u);
}
static void stage_menu_items(bb_shell *sh, const bb_content_service *s, const bb_cnt_row *r, int appr, int labeled) {
    cui_ctx *ui = sh->ui;
    bb_cnt_view *v = CV();
    int st = bb_stage_of(r->stage), t, any = 0;
    char label[200], why[200];
    const char *act = NULL;
    int act_to = -1;
    menu_verdicts(s, r);
    cui_menu_label(ui, bb_t(sh, "cnt.move_to"));
    for (t = 0; t < BB_STAGE_COUNT; t++) {
        const bb_stage_verdict *vd = &v->mc[t];
        if (t == st || t == BB_STAGE_APPROVED) continue;   /* approval is its own action */
        if (vd->allowed) {
            if (cui_menu_item(ui, stage_label(sh, bb_stage_name(t)), .icon = CUI_ICON_ARROW_RIGHT)) act = "move", act_to = t;
            any = 1;
        } else if (listed_refusal(vd->reason) ||
                   /* PRV-014: approved content shows why it cannot be scheduled / published here (publication service) */
                   (st == BB_STAGE_APPROVED && (t == BB_STAGE_SCHEDULED || t == BB_STAGE_PUBLISHED) && !strcmp(vd->reason, "event_not_client"))) {
            why_text(sh, vd->reason, why, sizeof why);
            bb_fmt(label, sizeof label, "%s \xC2\xB7 %s", stage_label(sh, bb_stage_name(t)), why);
            cui_menu_item(ui, label, .disabled = true);
            any = 1;
        }
    }
    if (!any) cui_menu_item(ui, bb_t(sh, can(BB_ACT_WRITE) ? "cnt.no_moves" : "cnt.no_moves_read_only"), .disabled = true);
    if (st == BB_STAGE_REVIEW) {
        cui_menu_separator(ui);
        if (ws_linked()) cui_menu_item(ui, bb_t(sh, "cnt.approve_linked_unavailable"), .icon = CUI_ICON_LOCK, .disabled = true);
        else if (v->mc[BB_STAGE_APPROVED].allowed) {
            if (cui_menu_item(ui, bb_t(sh, "cnt.approve"), .icon = CUI_ICON_BADGE_CHECK)) act = "approve";
        } else {
            why_text(sh, v->mc[BB_STAGE_APPROVED].reason, why, sizeof why);
            bb_fmt(label, sizeof label, "%s \xC2\xB7 %s", bb_t(sh, "cnt.approve"), why);
            cui_menu_item(ui, label, .icon = CUI_ICON_BADGE_CHECK, .disabled = true);
        }
    }
    if (st == BB_STAGE_APPROVED && appr == BB_APPR_EFFECTIVE) {
        cui_menu_separator(ui);
        if (cui_menu_item(ui, bb_t(sh, "cnt.revoke"), .icon = CUI_ICON_UNDO_2, .danger = true, .disabled = !can(BB_ACT_APPROVE) || ws_linked()))
            act = "revoke";
    }
    if (!labeled) {
        cui_menu_separator(ui);
        if (cui_menu_item(ui, bb_t(sh, "cnt.open_detail"), .icon = CUI_ICON_CHEVRON_RIGHT)) act = "open";
    }
    cui_menu_end(ui);
    if (!act) return;
    /* the action runs after the frame's board is drawn (it re-reads the rows this frame is drawing from) */
    bbf_strlcpy(v->pend_act, act, sizeof v->pend_act);
    bbf_strlcpy(v->pend_id, r->id, sizeof v->pend_id);
    bbf_strlcpy(v->pend_sha, r->sha256, sizeof v->pend_sha);
    bbf_strlcpy(v->pend_title, r->title, sizeof v->pend_title);
    v->pend_rev = r->rev;
    v->pend_to = act_to;
}
/* runs the board action chosen this frame (exact head it was chosen on) */
static void board_pending(bb_shell *sh, const bb_content_service *s) {
    bb_cnt_view *v = CV();
    char act[16];
    if (!v->pend_act[0]) return;
    bbf_strlcpy(act, v->pend_act, sizeof act);
    v->pend_act[0] = 0;
    if (!strcmp(act, "move")) move_card(sh, s, v->pend_id, v->pend_rev, v->pend_sha, v->pend_title, bb_stage_name(v->pend_to));
    else if (!strcmp(act, "approve")) approve_card(sh, s, v->pend_id, v->pend_rev, v->pend_sha, v->pend_title);
    else if (!strcmp(act, "revoke")) revoke_card(sh, s, v->pend_id, v->pend_title);
    else open_content(sh, v->pend_id);
}

static void when_text(const char *iso, char *out, size_t cap);
static float page_width(bb_shell *sh);
static void appr_badge(bb_shell *sh, int appr) {
    cui_ctx *ui = sh->ui;
    switch (appr) {
    case BB_APPR_EFFECTIVE: cui_badge(ui, bb_t(sh, "cnt.appr.effective"), .tone = CUI_TONE_SUCCESS, .size = CUI_SIZE_SM, .icon = CUI_ICON_BADGE_CHECK); break;
    case BB_APPR_CLAIMED: cui_badge(ui, bb_t(sh, "cnt.appr.claimed"), .tone = CUI_TONE_WARNING, .size = CUI_SIZE_SM, .icon = CUI_ICON_TRIANGLE_ALERT); break;
    case BB_APPR_STALE: cui_badge(ui, bb_t(sh, "cnt.appr.stale"), .tone = CUI_TONE_WARNING, .size = CUI_SIZE_SM, .icon = CUI_ICON_TRIANGLE_ALERT); break;
    case BB_APPR_LINKED: cui_badge(ui, bb_t(sh, "cnt.appr.linked_approval_unavailable"), .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM, .icon = CUI_ICON_LOCK); break;
    default: break;
    }
}

static void card(bb_shell *sh, const bb_content_service *s, const bb_cnt_row *r, int i, float w) {
    cui_ctx *ui = sh->ui;
    bb_cnt_view *v = CV();
    char cid[24], name[BB_TITLE_BUF + 96];
    int st = bb_stage_of(r->stage), appr = v->appr ? v->appr[i] : BB_APPR_NONE;
    const bb_media_row *m = media_of(r->id);
    bool clicked, attention = r->refused || r->conflicts || r->blocked;
    float inner = w - 20.0f;
    snprintf(cid, sizeof cid, "cnt-card-%d", i);
    cui_push_id(ui, r->id);
    /* PH03-W04-R01 F-1: ONE bordered card surface holds the open control AND its footer (timestamp + stage menu), so the
     * menu reads as part of its card. The open control stays a separate focusable element from the menu (a control
     * nested inside the focusable card would not be reachable on its own); the surface is the shared frame. */
    cui_column_begin(ui, &(cui_box){ .id = "cnt-card-frame", .width = CUI_FILL, .gap = 0, .clip = true, .bg = CUI_COLOR_SURFACE_MUTED,
                                     .border = 1, .border_color = r->pending_ops > 0 || attention ? CUI_COLOR_ACCENT : CUI_COLOR_BORDER,
                                     .radius = cui_theme_get(ui)->radius_surface });
    clicked = cui_card_begin(ui, &(cui_card_opts){ .id = cid, .width = CUI_FILL, .pad = 10, .gap = 6, .hoverable = true, .muted = true });
    if (m) {   /* media tile: the asset's own picture when its local file is readable; a video/other asset is a labelled tile */
        int tw = 0, th = 0;
        cui_texture tex = thumb_of(sh, m, &tw, &th);
        char dur[24];
        float hh = inner * 9.0f / 16.0f;
        if (hh > 140.0f) hh = 140.0f;
        duration_text(m->duration_us, dur, sizeof dur);
        if (tex) cui_image(ui, tex, .width = CUI_FILL, .height = CUI_PX(hh), .radius = 8);
        else {
            cui_column(ui, .width = CUI_FILL, .height = CUI_PX(hh * 0.62f), .radius = 8, .bg = bb_c(sh, BB_ROLE_ELEVATED),
                       .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER, .gap = 4) {
                cui_icon(ui, !strcmp(m->kind, "video") ? CUI_ICON_VIDEO : CUI_ICON_IMAGE, 18, bb_c(sh, BB_ROLE_TEXT_MUTED));
                cui_text(ui, bb_t(sh, m->path[0] ? "cnt.media_no_preview" : "cnt.media_not_on_device"), .size = 11.5f,
                         .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
            }
        }
        if (dur[0] || r->format[0]) {
            cui_row(ui, .gap = 6, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
                if (r->format[0]) {
                    char key[48];
                    bb_fmt(key, sizeof key, "cnt.format.%.15s", r->format);
                    cui_badge(ui, bb_t(sh, key), .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM, .icon = CUI_ICON_VIDEO);
                }
                cui_spacer(ui);
                if (dur[0]) cui_text(ui, dur, .size = 12, .font = sh->f_medium, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
            }
        }
    }
    cui_text(ui, disp_wrap(sh, r->title, sh->f_medium, 13.5f, inner - 4.0f), .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT),
             .width = CUI_PX(inner));
    cui_row(ui, .gap = 6, .wrap = true, .align = CUI_ALIGN_CENTER) {
        if (r->tag[0]) cui_badge(ui, r->tag, .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM, .dot = true);
        /* the exact canonical stage (a column groups several stages) */
        if (!(st == BB_STAGE_APPROVED && appr == BB_APPR_EFFECTIVE))   /* an effective approval badge already says "Approved" */
            cui_badge(ui, stage_label(sh, r->stage), .tone = st == BB_STAGE_UNKNOWN ? CUI_TONE_WARNING : CUI_TONE_INFO, .size = CUI_SIZE_SM);
        if (!m && r->format[0]) {
            char key[48];
            snprintf(key, sizeof key, "cnt.format.%.15s", r->format);
            cui_badge(ui, bb_t(sh, key), .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM);
        }
        appr_badge(sh, appr);
        if (r->refused) cui_badge(ui, bb_t(sh, "cnt.refused_badge"), .tone = CUI_TONE_DANGER, .size = CUI_SIZE_SM, .icon = CUI_ICON_CIRCLE_X);
        else if (r->conflicts || r->blocked) cui_badge(ui, bb_t(sh, "cnt.conflict_badge"), .tone = CUI_TONE_DANGER, .size = CUI_SIZE_SM);
        else if (r->pending_ops > 0)
            cui_badge(ui, bb_t(sh, "cnt.pending_badge"), .tone = CUI_TONE_WARNING, .size = CUI_SIZE_SM, .icon = CUI_ICON_REFRESH_CW);
    }
    cui_card_end(ui);
    /* the hoverable card is the open control: named "Open <title>", its value the exact content id (D-3: the id is not
     * drawn, it stays the accessible value and the route) */
    snprintf(name, sizeof name, "%s %s", bb_t(sh, "cnt.open"), r->title);
    bb_a11y(sh, cui_make_id(ui, cid), CUI_A11Y_BUTTON, name, r->id, 0u);   /* the card itself (children follow it) */
    /* stage movement: a keyboard-reachable menu of canonical targets, OUTSIDE the card control (a focusable card is one
     * accessible button; a control nested in it would not be reachable on its own) */
    if (st != BB_STAGE_UNKNOWN) {
        cui_row(ui, .id = "cnt-card-foot", .gap = 4, .align = CUI_ALIGN_CENTER, .width = CUI_FILL, .pad_x = 10, .pad_top = 0, .pad_bottom = 6) {
            char when[64];
            when_text(r->updated_at, when, sizeof when);   /* BB-UX02 S-03: local, relative, UI digits */
            cui_text(ui, when, .size = 11, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .nowrap = true);
            cui_spacer(ui);
            stage_menu(sh, s, r, appr, 0);
        }
    }
    cui_box_end(ui);
    cui_pop_id(ui);
    if (clicked && !v->pend_act[0]) open_content(sh, r->id);
}

static const char *const k_col_key[BB_COL_COUNT] = { "cnt.col.ideas", "cnt.col.scripting", "cnt.col.filming", "cnt.col.editing",
                                                     "cnt.col.approval", "cnt.col.scheduled", "cnt.col.published",
                                                     "cnt.col.archived", "cnt.col.unknown" };

/* D-5: page header subtitle (counts + sync) and the page actions, drawn by the shared top bar */
int bb_content_header(bb_shell *sh, int screen, char *title, size_t tcap, char *sub, size_t scap) {
    const bb_content_service *s = bb_content_svc();
    bb_cnt_view *v = CV();
    (void)screen;
    if (!s->available) return 0;
    if (screen == bb_router_find_id("PLAN-01")) {
        char sl[200];
        int role;
        board_ensure(sh, s);
        if (v->b_rc != BBF_OK) return 0;
        sync_line(sh, sl, sizeof sl, &role, 0);   /* refusals are the board's own error line */
        snprintf(sub, scap, "%d %s \xC2\xB7 %s", v->nrows, bb_t(sh, "cnt.items"), sl);
        (void)title; (void)tcap;
        return 1;
    }
    /* PH03-W04-R01 PLAN-04-3: the detail page keeps its own page title ("Content detail"); the item's title is shown
     * once as the hero heading, and the top bar carries a page-context crumb (BB-UX02 S-06, bb_shell_context) instead of
     * repeating the title as "Content board / <title>" */
    return 0;
}

/* the item's title shortened for a one-line crumb (60 code points + ellipsis) */
static void short_title(const char *t, char *shown, size_t cap) {
    size_t n = strlen(t), k;
    if (cap < 8) { if (cap) shown[0] = 0; return; }
    if (bb_utf8_cps(t) > 60) {
        long c = 0;
        for (k = 0; k < n && c < 60; k++) if (((unsigned char)t[k] & 0xC0) != 0x80) c++;
        while (k < n && ((unsigned char)t[k] & 0xC0) == 0x80) k++;
        if (k > cap - 4) k = cap - 4;
        while (k > 0 && ((unsigned char)t[k] & 0xC0) == 0x80) k--;
        memcpy(shown, t, k);
        memcpy(shown + k, "\xE2\x80\xA6", 4);
    } else bbf_strlcpy(shown, t, cap);
}

void bb_content_header_actions(bb_shell *sh, int screen) {
    cui_ctx *ui = sh->ui;
    const bb_content_service *s = bb_content_svc();
    bb_cnt_view *v = CV();
    if (screen != bb_router_find_id("PLAN-01") || !s->available) return;
    cui_button(ui, bb_t(sh, "cnt.stage_settings"), .variant = CUI_BUTTON_GHOST, .icon = CUI_ICON_SLIDERS_HORIZONTAL, .disabled = true,
               .tooltip = bb_t(sh, "cnt.stage_settings_why"));
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.stage_settings"), bb_t(sh, "cnt.stage_settings_why"), CUI_A11Y_DISABLED);
    board_ensure(sh, s);
    if (cui_button(ui, bb_t(sh, "home.new_content"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_PLUS, .disabled = !can(BB_ACT_WRITE),
                   .tooltip = can(BB_ACT_WRITE) ? NULL : bb_t(sh, "cnt.auth.read_only_role")))
        v->new_open = !v->new_open;
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "home.new_content"), "", can(BB_ACT_WRITE) ? 0u : CUI_A11Y_DISABLED);
    cui_gap(ui, 6);
}

static bb_shell *g_when_sh;   /* BB-UX02: shell for local time formatting */
void bb_view_board(bb_shell *sh) {
    g_when_sh = sh;
    cui_ctx *ui = sh->ui;
    const bb_content_service *s = bb_content_svc();
    bb_cnt_view *v = CV();
    int counts[BB_COL_COUNT], col, i, visible = 0;
    if (!s->available) { unavailable_state(sh, s); return; }
    board_ensure(sh, s);
    fixture_badge(sh, s);
    memset(counts, 0, sizeof counts);
    for (i = 0; i < v->nrows; i++) {
        if (!row_visible(v, &v->rows[i])) continue;
        counts[bb_stage_column(bb_stage_of(v->rows[i].stage))]++;
        visible++;
    }
    authz_notice(sh);
    if (v->refused_total > 0) {   /* F-06: refusals are never silent; UX01 PLAN-01-3: the banner leads to the items */
        char l[200];
        snprintf(l, sizeof l, "%s: %d", bb_t(sh, "cnt.sync_refused_n"), v->refused_total);
        cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER, .width = CUI_FILL, .id = "cnt-refused") {
            bb_status_line(sh, "circle-x", BB_ROLE_ERROR, l);
            if (!v->attention_only && cui_button(ui, bb_t(sh, "cnt.show_refused"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM))
                v->attention_only = true;
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.show_refused"), "", 0u);
        }
    }
    if (v->b_note[0]) {
        cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER, .width = CUI_FILL, .id = "cnt-note") {
            bb_status_line(sh, v->b_note_role == BB_ROLE_ERROR ? "circle-x" : "circle-check", v->b_note_role, v->b_note);
            if (cui_icon_button(ui, CUI_ICON_X, .size = CUI_SIZE_SM, .variant = CUI_BUTTON_GHOST, .tooltip = bb_t(sh, "common.close")))
                v->b_note[0] = 0;
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "common.close"), "", 0u);
        }
    }
    /* toolbar: filters (stage, format, title), archived, why stage moves are unavailable */
    cui_row(ui, .width = CUI_FILL, .gap = 8, .wrap = true, .align = CUI_ALIGN_CENTER, .id = "cnt-toolbar") {
        const char *stages[BB_STAGE_COUNT + 1], *fmts[NFMT];
        char fk[NFMT][40];
        cui_input(ui, "cnt-filter", v->filter, sizeof v->filter, .placeholder = bb_t(sh, "cnt.filter_placeholder"),
                  .icon = CUI_ICON_SEARCH, .width = CUI_PX(220), .clearable = true);
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "cnt.filter_placeholder"), v->filter, 0u);
        stages[0] = bb_t(sh, "cnt.all_stages");
        {
            /* stage_label rotates two buffers: copy the labels for the select */
            static char sbuf[BB_STAGE_COUNT][80];
            for (i = 0; i < BB_STAGE_COUNT; i++) { bbf_strlcpy(sbuf[i], stage_label(sh, bb_stage_name(i)), sizeof sbuf[i]); stages[i + 1] = sbuf[i]; }
        }
        cui_select(ui, "cnt-stage", stages, BB_STAGE_COUNT + 1, &v->stage_sel, .width = CUI_PX(170));
        bb_a11y(sh, 0, CUI_A11Y_COMBOBOX, bb_t(sh, "cnt.filter_stage"), stages[v->stage_sel], 0u);
        fmts[0] = bb_t(sh, "cnt.all_formats");
        for (i = 1; i < NFMT; i++) { snprintf(fk[i], sizeof fk[i], "cnt.format.%s", k_formats[i]); fmts[i] = bb_t(sh, fk[i]); }
        cui_select(ui, "cnt-format", fmts, NFMT, &v->fmt_sel, .width = CUI_PX(150));
        bb_a11y(sh, 0, CUI_A11Y_COMBOBOX, bb_t(sh, "cnt.filter_format"), fmts[v->fmt_sel], 0u);
        /* UX01 PLAN-01-4: no pseudo filters; "needs attention" is a real filter over every row */
        if (cui_button(ui, bb_t(sh, "cnt.attention"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_TRIANGLE_ALERT,
                       .selected = v->attention_only))
            v->attention_only = !v->attention_only;
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.attention"), v->attention_only ? "on" : "off", 0u);
        cui_spacer(ui);
        if (cui_button(ui, bb_t(sh, "cnt.archived"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_ARCHIVE,
                       .selected = v->show_archived))
            v->show_archived = !v->show_archived;
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.archived"), v->show_archived ? "on" : "off", 0u);
        /* stage moves follow the canonical policy: each card's menu lists its allowed targets and why others are not */
        cui_icon_button(ui, CUI_ICON_INFO, .size = CUI_SIZE_SM, .variant = CUI_BUTTON_GHOST, .tooltip = bb_t(sh, "cnt.moves_help"));
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.moves_title"), bb_t(sh, "cnt.moves_help"), 0u);
    }
    if (v->new_open) {
        cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER, .id = "cnt-new") {
            int f = cui_input(ui, "cnt-new-title", v->new_title, sizeof v->new_title, .placeholder = bb_t(sh, "cnt.title_placeholder"),
                              .width = CUI_FILL, .autofocus = true);
            bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "cnt.title_placeholder"), v->new_title, 0u);
            if ((cui_button(ui, bb_t(sh, "cnt.create_open"), .variant = CUI_BUTTON_PRIMARY, .disabled = !v->new_title[0]) ||
                 ((f & CUI_SUBMITTED) && v->new_title[0])) &&
                do_create(sh, s, v->new_title, sizeof v->new_title, 1) == BBF_OK)
                v->new_open = false;
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.create_open"), "", v->new_title[0] ? 0u : CUI_A11Y_DISABLED);
        }
    }
    if (v->b_msg[0]) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, v->b_msg);
    if (v->b_rc != BBF_OK) {
        bb_panel_begin_id(sh, "cnt-error", bb_t(sh, "cnt.list_failed"), "circle-x");
        bb_status_line(sh, "circle-x", BB_ROLE_ERROR, v->b_err);
        if (cui_button(ui, bb_t(sh, "common.retry"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) board_load(sh, s);
        bb_panel_end(sh);
        return;
    }
    if (v->nrows == 0)
        cui_empty_state(ui, bb_t(sh, "cnt.empty"), .icon = CUI_ICON_FOLDER_OPEN, .description = bb_t(sh, "cnt.empty_body"));
    else if (!visible)
        cui_empty_state(ui, bb_t(sh, "cnt.no_match"), .icon = CUI_ICON_FILTER, .description = bb_t(sh, "cnt.no_match_body"));
    /* PH03-W04-R01 (BB-UX02 S-07, PLAN-01-2): the shared board primitives. Columns flex between 240 and 320 px and fill
     * the canvas; a horizontal scroll appears only when the visible columns cannot fit; columns size to their content
     * (the page scrolls vertically), so no fixed-height viewport clips the last cards. */
    {
        int ncols = 0, ci = 0;
        float colw;
        bb_board_layout bl;
        for (col = 0; col < BB_COL_COUNT; col++) {
            if (col == BB_COL_ARCHIVED && !v->show_archived) continue;
            if ((col == BB_COL_PUBLISHED || col == BB_COL_UNKNOWN) && !counts[col]) continue;
            ncols++;
        }
        bl = bb_board_measure(page_width(sh), ncols, 12.0f);
        if (bl.scroll) {
            /* PRV-015 (Issue #136): a horizontally scrolling board left the rightmost columns (Scheduled, Archived)
             * outside the window with no pointer or keyboard path to them: the CUI horizontal bar is drawn only after
             * a sideways scroll and cannot be dragged, a plain wheel scrolls the page, and keyboard focus does not
             * scroll sideways. Columns that do not fit now continue on the next row (same 240..320 px rule, in stage
             * order, LTR and RTL), so every column, card and card menu is inside the page and reachable; the page
             * scrolls vertically as before. Cosmetic board geometry stays with the later UI alignment. */
            int per = (int)((page_width(sh) + 12.0f) / (240.0f + 12.0f));
            if (per < 1) per = 1;
            if (per > ncols) per = ncols;
            bl = bb_board_measure(page_width(sh), per, 12.0f);
            bl.content_w = page_width(sh);
            bl.scroll = 0;
            v->board_wrap = 1;
        } else v->board_wrap = 0;
        colw = bl.column_w;
        v->board_scroll = bl.scroll;
        v->board_colw = colw;
        if (v->board_wrap) {
            cui_push_id(ui, "cnt-board");
            cui_row_begin(ui, &(cui_box){ .width = CUI_PX(bl.content_w), .gap = 12.0f, .wrap = true, .align = CUI_ALIGN_START });
        } else bb_board_begin(sh, "cnt-board", &bl, 12.0f);
        {
            for (col = 0; col < BB_COL_COUNT; col++) {
                char id[24];
                int shown = 0, limit;
                if (col == BB_COL_ARCHIVED && !v->show_archived) continue;
                if ((col == BB_COL_PUBLISHED || col == BB_COL_UNKNOWN) && !counts[col]) continue;
                if (v->col_pages[col] < 1) v->col_pages[col] = 1;
                limit = v->col_pages[col] * BB_CNT_PAGE;
                snprintf(id, sizeof id, "cnt-col-%d", col);
                bb_board_column_begin(sh, ci++, &bl);
                cui_column(ui, .id = id, .width = CUI_FILL, .pad = 10, .gap = 8, .radius = 12, .border = 1,
                           .border_color = bb_c(sh, BB_ROLE_BORDER), .bg = bb_c(sh, BB_ROLE_SURFACE)) {
                    cui_row(ui, .gap = 6, .align = CUI_ALIGN_CENTER, .width = CUI_FILL) {
                        char n[16];
                        cui_text(ui, bb_t(sh, k_col_key[col]), .font = sh->f_semibold, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT));
                        snprintf(n, sizeof n, "%d", counts[col]);
                        cui_text(ui, n, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
                        if (col == BB_COL_APPROVAL && ws_linked()) {   /* linked approval is unavailable (W-5) */
                            cui_spacer(ui);
                            cui_icon(ui, CUI_ICON_LOCK, 14, bb_c(sh, BB_ROLE_TEXT_MUTED));
                            cui_tooltip(ui, bb_t(sh, "cnt.approve_linked_unavailable"));
                        }
                    }
                    if (col == BB_COL_IDEAS && can(BB_ACT_WRITE)) {   /* quick add idea: a real draft content_item (newest cards follow it) */
                        long qc = 0;
                        int qw = v->quick[0] ? bb_text_check(v->quick, 1, BB_TITLE_MAX_CP, sizeof v->quick, &qc) : BB_TEXT_OK;
                        char qerr[160];
                        qerr[0] = 0;
                        if (qw != BB_TEXT_OK) limit_text(sh, bb_t(sh, "cnt.title"), qw, qc, qerr, sizeof qerr, BB_TITLE_MAX_CP);
                        {
                            int f = cui_input(ui, "cnt-quick", v->quick, sizeof v->quick, .placeholder = bb_t(sh, "cnt.quick_add"),
                                              .icon = CUI_ICON_PLUS, .width = CUI_FILL, .size = CUI_SIZE_SM, .error = qerr[0] ? qerr : NULL);
                            bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "cnt.quick_add"), v->quick, 0u);
                            if ((f & CUI_SUBMITTED) && v->quick[0]) do_create(sh, s, v->quick, sizeof v->quick, 0);
                        }
                    }
                    for (i = v->nrows - 1; i >= 0; i--) {   /* newest first */
                        const bb_cnt_row *r = &v->rows[i];
                        if (!row_visible(v, r) || bb_stage_column(bb_stage_of(r->stage)) != col) continue;
                        if (shown >= limit) break;
                        card(sh, s, r, i, colw - 20.0f);
                        shown++;
                    }
                    if (!counts[col]) cui_text(ui, bb_t(sh, "cnt.col_empty"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
                    if (counts[col] > shown) {   /* F-04: the rest is one click away, and said */
                        char more[96];
                        cui_push_id(ui, id);
                        snprintf(more, sizeof more, "%s (%d)", bb_t(sh, "cnt.show_more"), counts[col] - shown);
                        if (cui_button(ui, more, .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .width = CUI_FILL)) v->col_pages[col]++;
                        bb_a11y(sh, 0, CUI_A11Y_BUTTON, more, "", 0u);
                        cui_pop_id(ui);
                    }
                }
                bb_board_column_end(sh);
            }
        }
        if (v->board_wrap) { cui_box_end(ui); cui_pop_id(ui); }
        else bb_board_end(sh);
    }
    board_pending(sh, s);
}

/* ============================================================== PLAN-04 detail */
/* the width the content column has (window minus sidebar, agent dock and page padding). Text with very long unbroken
 * runs (a 2000-character Persian word, 4-byte symbols) must wrap inside its panel instead of widening the page, so the
 * detail columns are given this as their maximum. */
static float page_width(bb_shell *sh) {
    float w = (float)sh->width - (252.0f - 184.0f * sh->mo_side.value) - 1.0f - 52.0f;
    if (sh->dock_open || sh->mo_dock.value > 0.0f) w -= 341.0f * sh->mo_dock.value;
    return w > 320.0f ? w : 320.0f;
}
void bb_content_request(bb_shell *sh, const char *id, long long rev) {
    bb_cnt_view *v = CV();
    bbf_strlcpy(v->want_id, id ? id : "", sizeof v->want_id);
    v->want_rev = rev;
    open_content(sh, id);
}

/* ---------------------------------------------------------------- PLAN-04 revisions (N-1..N-6) */
static const char *rx_kind(const bb_cnt_view *v) { return v->rx_tab ? "brief" : "content_item"; }
static const char *rx_id(const bb_cnt_view *v) { return v->rx_tab ? v->brief.id : v->item.id; }
static void rx_head(const bb_cnt_view *v, long long *rev, const char **sha) {
    *rev = v->rx_tab ? v->brief.rev : v->item.rev;
    *sha = v->rx_tab ? v->brief.sha256 : v->item.sha256;
}
static void rx_load(const bb_content_service *s) {
    bb_cnt_view *v = CV();
    bbf_error e;
    char *j;
    int n;
    v->nrx = v->rx_total = 0;
    v->rx_rc = BBF_OK;
    if (v->rx_tab && !v->brief.present) return;
    memset(&e, 0, sizeof e);
    if (!(j = bb_content_history_ex(s, rx_kind(v), rx_id(v), &e))) { v->rx_rc = e.code ? e.code : BBF_E_IO; return; }
    n = bb_rev_rows(j, v->rx, BB_HIST_MAX, &v->rx_total);
    bbf_free(j);
    v->rx_rc = n < 0 ? BBF_E_FORMAT : BBF_OK;
    v->nrx = n < 0 ? 0 : n;
}
/* exact comparison: the chosen revision (rev AND sha256) against the head the page shows (rev AND sha256) */
static void cmp_compute(const bb_content_service *s) {
    bb_cnt_view *v = CV();
    bbf_error e;
    char *a, *b, st[16];
    long long hr;
    const char *hs;
    rx_head(v, &hr, &hs);
    v->ndiff = v->diff_total = 0;
    v->cmp_state[0] = 0;
    memset(&e, 0, sizeof e);
    a = bb_content_revision_data(s, v->cmp_kind, v->cmp_id, v->cmp_rev, v->cmp_sha, v->cmp_state, &e);
    if (!a && strcmp(v->cmp_state, "purged") && strcmp(v->cmp_state, "tombstone")) { v->cmp_rc = e.code ? e.code : BBF_E_IO; return; }
    memset(&e, 0, sizeof e);
    b = bb_content_revision_data(s, v->cmp_kind, v->cmp_id, hr, hs, st, &e);
    v->cmp_head_rev = hr;
    bbf_strlcpy(v->cmp_head_sha, hs, sizeof v->cmp_head_sha);
    v->cmp_rc = (a && b) ? BBF_OK : (a ? (e.code ? e.code : BBF_E_IO) : BBF_OK);
    if (a && b) v->ndiff = bb_content_diff(a, b, v->diff, (int)(sizeof v->diff / sizeof v->diff[0]), &v->diff_total);
    bbf_free(a);
    bbf_free(b);
}
static void detail_note(int role, const char *text) { note(role, text); }
static void detail_refused(bb_shell *sh, const bb_content_service *s, int rc, const bbf_error *e, const char *what) {
    board_refused(sh, s, rc, e, what);   /* same plain-language reason; re-reads both pages (stale-base recovery) */
}
/* Restore, step 1: the displayed head must still be the live head; then the confirmation shows what changes */
static void restore_begin(bb_shell *sh, const bb_content_service *s, const bb_rev_row *r) {
    bb_cnt_view *v = CV();
    bbf_error e;
    long long hr, live = 0;
    const char *hs;
    char lsha[65], *a, *b, st[16];
    int rc;
    rx_head(v, &hr, &hs);
    memset(&e, 0, sizeof e);
    rc = bb_content_head_check(s, rx_kind(v), rx_id(v), hr, hs, &live, lsha, &e);
    if (rc != BBF_OK) { detail_refused(sh, s, rc, &e, "restore (head check)"); return; }
    bbf_strlcpy(v->rs_kind, rx_kind(v), sizeof v->rs_kind);
    bbf_strlcpy(v->rs_id, rx_id(v), sizeof v->rs_id);
    v->rs_src_rev = r->rev;
    bbf_strlcpy(v->rs_src_sha, r->sha256, sizeof v->rs_src_sha);
    v->rs_base_rev = hr;
    bbf_strlcpy(v->rs_base_sha, hs, sizeof v->rs_base_sha);
    a = bb_content_revision_data(s, v->rs_kind, v->rs_id, r->rev, r->sha256, st, &e);
    b = bb_content_revision_data(s, v->rs_kind, v->rs_id, hr, hs, st, &e);
    v->rs_ndiff = 0;
    if (a && b) bb_content_diff(a, b, NULL, 0, &v->rs_ndiff);
    bbf_free(a);
    bbf_free(b);
    v->rs_open = true;
}
/* Restore, step 2 (confirmed): a NEW revision with the source's content on the exact base; undo is offered */
static void restore_confirm(bb_shell *sh, const bb_content_service *s) {
    bb_cnt_view *v = CV();
    bbf_error e;
    long long nr = 0;
    char nsha[65] = "", msg[300];
    int rc;
    v->rs_open = false;
    memset(&e, 0, sizeof e);
    rc = bb_content_restore(s, v->rs_kind, v->rs_id, v->rs_src_rev, v->rs_src_sha, v->rs_base_rev, v->rs_base_sha, &nr, nsha, &e);
    if (rc != BBF_OK) { detail_refused(sh, s, rc, &e, "restore"); return; }
    v->restores++;
    v->undo_valid = 1;
    bbf_strlcpy(v->undo_kind, v->rs_kind, sizeof v->undo_kind);
    bbf_strlcpy(v->undo_id, v->rs_id, sizeof v->undo_id);
    v->undo_applied_rev = nr;
    bbf_strlcpy(v->undo_applied_sha, nsha, sizeof v->undo_applied_sha);
    v->undo_prev_rev = v->rs_base_rev;
    bbf_strlcpy(v->undo_prev_sha, v->rs_base_sha, sizeof v->undo_prev_sha);
    v->cmp_rev = 0;
    content_reload(sh, s);
    v->undo_valid = 1;
    {   /* D-1: one localized sentence ("Restored r2 as new revision r8") from the i18n table, no hand-built arrow */
        char la[32], lb[32];
        rev_label(la, sizeof la, v->rs_kind[0] == 'b', v->rs_src_rev);
        rev_label(lb, sizeof lb, v->rs_kind[0] == 'b', nr);
        bb_tpl2(msg, sizeof msg, bb_t(sh, "cnt.restored_fmt"), la, lb);
    }
    detail_note(BB_ROLE_SUCCESS, msg);
}
/* compare-and-apply undo of the restore this page made: refused when anything changed since (never overwrites) */
static void undo_last(bb_shell *sh, const bb_content_service *s) {
    bb_cnt_view *v = CV();
    bbf_error e;
    long long nr = 0;
    char msg[300];
    int rc;
    if (!v->undo_valid) return;
    v->undo_valid = 0;
    memset(&e, 0, sizeof e);
    rc = bb_content_undo(s, v->undo_kind, v->undo_id, v->undo_applied_rev, v->undo_applied_sha, v->undo_prev_rev, v->undo_prev_sha, &nr, NULL, &e);
    if (rc != BBF_OK) { detail_refused(sh, s, rc, &e, "undo"); return; }
    v->undos++;
    content_reload(sh, s);
    {
        char lb[32];
        rev_label(lb, sizeof lb, v->undo_kind[0] == 'b', nr);
        bb_tpl2(msg, sizeof msg, bb_t(sh, "cnt.undone_fmt"), lb, NULL);
    }
    detail_note(BB_ROLE_SUCCESS, msg);
}

/* PRV-013: the stage of an exact revision ("" when its payload is not readable: purged / tombstone / error) */
static void rev_stage(const bb_content_service *s, const char *id, long long rev, const char *sha, char out[24]) {
    bbf_error e;
    char st[16], *d;
    cJSON *o, *x;
    out[0] = 0;
    memset(&e, 0, sizeof e);
    if (rev < 1 || !sha || !sha[0] || !(d = bb_content_revision_data(s, "content_item", id, rev, sha, st, &e))) return;
    o = cJSON_Parse(d);
    bbf_free(d);
    x = o ? cJSON_GetObjectItemCaseSensitive(o, "stage") : NULL;
    if (cJSON_IsString(x)) bbf_strlcpy(out, x->valuestring, 24);
    cJSON_Delete(o);
}
/* PRV-013 (Issue #136): every stage change in the Activity list names its stages ("Stage: Planned -> Scripting"), read
 * from the exact revisions (rev AND sha256) and their exact parents, so legitimate per-transition revisions are told
 * apart at a glance from anything else. Reads only rows whose changed fields include /stage (and creates). */
static void hist_stages(const bb_content_service *s, const char *id) {
    bb_cnt_view *v = CV();
    static char got[BB_HIST_MAX][24];
    static unsigned char have[BB_HIST_MAX];
    int i, j;
    memset(have, 0, sizeof have);
    for (i = 0; i < v->nhist; i++) {
        bb_hist_row *h = &v->hist[i];
        h->stage_from[0] = h->stage_to[0] = 0;
        if (h->deleted || h->purged) continue;
        if (strcmp(h->op, "create") && !strstr(h->changed, "stage")) continue;
        if (!have[i]) { rev_stage(s, id, h->rev, h->sha256, got[i]); have[i] = 1; }
        bbf_strlcpy(h->stage_to, got[i], sizeof h->stage_to);
        if (!strcmp(h->op, "create") || h->parent_rev < 1) continue;
        for (j = 0; j < v->nhist; j++)
            if (v->hist[j].rev == h->parent_rev && !strcmp(v->hist[j].sha256, h->parent_sha)) break;
        if (j < v->nhist) {
            if (!have[j]) { rev_stage(s, id, v->hist[j].rev, v->hist[j].sha256, got[j]); have[j] = 1; }
            bbf_strlcpy(h->stage_from, got[j], sizeof h->stage_from);
        } else rev_stage(s, id, h->parent_rev, h->parent_sha, h->stage_from);
        if (!strcmp(h->stage_from, h->stage_to)) h->stage_from[0] = h->stage_to[0] = 0;   /* not a stage change */
    }
}

static void detail_load(bb_shell *sh, const bb_content_service *s, const char *id) {
    bb_cnt_view *v = CV();
    bbf_error e;
    char *j;
    memset(&e, 0, sizeof e);
    bb_brief_free(&v->brief);
    memset(&v->item, 0, sizeof v->item);
    memset(&v->brief, 0, sizeof v->brief);
    v->nhist = v->nbhist = v->hist_total = v->bhist_total = 0;
    v->d_err[0] = 0;
    bbf_strlcpy(v->d_id, id, sizeof v->d_id);
    v->d_loaded = 1;
    if (!(j = bb_content_get_json(s, id, &e))) {
        v->d_rc = e.code ? e.code : BBF_E_IO;
        status_text(sh, "cnt.get_failed", &e, v->d_err, sizeof v->d_err);
        return;
    }
    v->d_rc = bb_cnt_parse(j, &v->item) == 0 ? BBF_OK : BBF_E_FORMAT;
    if (v->d_rc != BBF_OK) {   /* PRV-017: a deleted item (tombstone head, no data) is said to be deleted, not "unreadable" */
        cJSON *o = cJSON_Parse(j);
        int gone = o && cJSON_IsString(cJSON_GetObjectItemCaseSensitive(o, "deleted_at"));
        cJSON_Delete(o);
        if (gone) {
            bbf_free(j);
            v->d_rc = BBF_E_STATE;
            bbf_strlcpy(v->d_err, bb_t(sh, "cnt.deleted_item"), sizeof v->d_err);
            return;
        }
    }
    bbf_free(j);
    if (v->d_rc) { status_text(sh, "cnt.get_failed", NULL, v->d_err, sizeof v->d_err); return; }
    memset(&e, 0, sizeof e);
    if (!(j = bb_brief_list_json(s, &e))) v->d_brief_rc = e.code ? e.code : BBF_E_IO;
    else { v->d_brief_rc = bb_brief_find(j, id, &v->brief) == 0 ? BBF_OK : BBF_E_FORMAT; bbf_free(j); }
    memset(&e, 0, sizeof e);
    bb_sync_entities(s, &v->item, 1, NULL, NULL, NULL, &e);
    memset(&e, 0, sizeof e);
    bb_sync_brief(s, &v->brief, &e);
    memset(&e, 0, sizeof e);
    if (!(j = bb_content_history_json(s, "content_item", id, &e))) v->d_hist_rc = e.code ? e.code : BBF_E_IO;
    else {
        int n = bb_hist_rows_total(j, v->hist, BB_HIST_MAX, &v->hist_total);
        bbf_free(j);
        v->d_hist_rc = n < 0 ? BBF_E_FORMAT : BBF_OK;
        v->nhist = n < 0 ? 0 : n;
        hist_stages(s, id);
    }
    v->d_bhist_rc = BBF_OK;
    if (v->brief.present) {
        memset(&e, 0, sizeof e);
        if (!(j = bb_content_history_json(s, "brief", v->brief.id, &e))) v->d_bhist_rc = e.code ? e.code : BBF_E_IO;
        else {
            int n = bb_hist_rows_total(j, v->bhist, BB_HIST_MAX, &v->bhist_total);
            bbf_free(j);
            v->d_bhist_rc = n < 0 ? BBF_E_FORMAT : BBF_OK;
            v->nbhist = n < 0 ? 0 : n;
        }
    }
    /* PH03-W04-I01: authority, approval state, exact revision history of the selected entity, media, comparison */
    authz_load(s);
    memset(&e, 0, sizeof e);
    bb_content_approval(s, id, &v->d_appr, &e);
    if (!v->media) { memset(&e, 0, sizeof e); bb_content_media(s, &v->media, &v->nmedia, &e); }
    rx_load(s);
    if (v->cmp_rev && strcmp(v->cmp_id, v->rx_tab ? v->brief.id : id)) v->cmp_rev = 0;   /* another entity: no comparison */
    if (v->cmp_rev) cmp_compute(s);
    if (v->undo_valid && strcmp(v->undo_id, v->undo_kind[0] == 'b' ? v->brief.id : id)) v->undo_valid = 0;
    /* F-06: a save confirmation lives only while its revision is the head the page shows */
    if (v->save_rc == BBF_OK && v->saved_rev && (!v->brief.present || v->brief.rev != v->saved_rev)) { v->save_msg[0] = 0; v->saved_rev = 0; }
}

static int edit_locked(const bb_cnt_view *v) {
    return v->item.deleted || v->brief.live_count > 1 || v->d_brief_rc != BBF_OK || v->brief.unfit;
}

static void begin_edit(bb_cnt_view *v) {
    int f;
    if (edit_locked(v)) return;
    v->editing = true;
    v->save_msg[0] = 0;
    v->save_rc = 0;
    v->saved_rev = 0;
    v->bad_field = -1;
    for (f = 0; f < BB_BRIEF_FIELDS; f++) {
        bbf_strlcpy(v->draft[f], v->brief.text[f], sizeof v->draft[f]);
        bbf_strlcpy(v->orig[f], v->brief.text[f], sizeof v->orig[f]);
    }
    bbf_strlcpy(v->edit_brief_id, v->brief.present ? v->brief.id : "", sizeof v->edit_brief_id);
    bbf_strlcpy(v->edit_sha, v->brief.present ? v->brief.sha256 : "", sizeof v->edit_sha);
    v->edit_rev = v->brief.present ? v->brief.rev : 0;
}

static void refuse(bb_shell *sh, int rc, const char *key) {
    bb_cnt_view *v = CV();
    v->save_rc = rc;
    v->refusals++;
    snprintf(v->save_msg, sizeof v->save_msg, "%s", bb_t(sh, key));
}

static void save_brief(bb_shell *sh, const bb_content_service *s) {
    bb_cnt_view *v = CV();
    bbf_error e;
    char *data, op[37], sha[65];
    long long nrev;
    int rc, bad = -1, why = BB_TEXT_OK;
    if (!v->editing) return;
    memset(&e, 0, sizeof e);
    v->bad_field = -1;
    data = bb_brief_build(v->edit_rev > 0 ? v->brief.data_json : NULL, v->d_id, v->draft, v->edit_rev > 0 ? v->orig : NULL, &bad, &why, &e);
    if (!data) {
        if (bad >= 0) {   /* F-01: an invalid or over-limit field is refused explicitly, never cut */
            char fk[40];
            long cps = bb_utf8_cps(v->draft[bad]);
            snprintf(fk, sizeof fk, "cnt.brief.%s", bb_brief_key(bad));
            v->bad_field = bad;
            v->save_rc = e.code ? e.code : BBF_E_ARG;
            limit_text(sh, bb_t(sh, fk), why, cps, v->save_msg, sizeof v->save_msg, BB_SHORT_MAX_CP);
            bbf_log(BBF_LOG_INFO, "ui", "content workspace: brief.%s refused before storage: %s", bb_brief_key(bad), bbf_status_name(v->save_rc));
        } else { v->save_rc = e.code; status_text(sh, "cnt.save_failed", &e, v->save_msg, sizeof v->save_msg); }
        return;
    }
    if (v->edit_rev == 0) {
        /* F-03: a first brief is created only when the item STILL has none. Re-read storage immediately before the
         * create (another window, handle or applied sync may have created one since the edit began). Storage has no
         * uniqueness on brief.content_id, so this narrows the window to this call on this thread; it is not atomic
         * cross-device uniqueness (tracked as Issue #79). */
        bb_brief fresh;
        char *j;
        int found = 0;
        memset(&e, 0, sizeof e);
        memset(&fresh, 0, sizeof fresh);
        if (!(j = bb_brief_list_json(s, &e))) {
            bbf_free(data);
            v->save_rc = e.code ? e.code : BBF_E_IO;
            status_text(sh, "cnt.save_failed", &e, v->save_msg, sizeof v->save_msg);
            return;
        }
        if (bb_brief_find(j, v->d_id, &fresh) == 0) found = fresh.live_count;
        bb_brief_free(&fresh);
        bbf_free(j);
        if (found > 0 || v->brief.present) {
            bbf_free(data);
            bbf_log(BBF_LOG_INFO, "ui", "content workspace: first-brief create refused: a live brief exists (BBF_E_CONFLICT)");
            refuse(sh, BBF_E_CONFLICT, "cnt.brief_created_elsewhere");
            return;
        }
    }
    memset(&e, 0, sizeof e);
    rc = bb_brief_save(s, v->d_id, v->edit_brief_id, v->edit_rev, v->edit_sha, data, &nrev, sha, op, &e);
    bbf_free(data);
    v->save_rc = rc;
    if (rc == BBF_OK) {
        v->saves++;
        v->editing = false;
        v->b_loaded = 0;
        v->saved_rev = nrev;
        snprintf(v->save_msg, sizeof v->save_msg, "%s b%lld", bb_t(sh, "cnt.saved"), nrev);   /* F-08: brief revisions are bN */
        detail_load(sh, s, v->d_id);
    } else if (rc == BBF_E_CONFLICT || rc == BBF_E_STATE) {
        bbf_log(BBF_LOG_INFO, "ui", "content workspace: brief save refused: %s %s", bbf_status_name(rc), e.message);
        refuse(sh, rc, rc == BBF_E_CONFLICT ? "cnt.stale_refused" : "cnt.deleted_refused");
    } else status_text(sh, "cnt.save_failed", &e, v->save_msg, sizeof v->save_msg);
}

static void kv(bb_shell *sh, const char *k, const char *val) {
    cui_ctx *ui = sh->ui;
    float w = CV()->colw - 34.0f - 116.0f;   /* panel padding + key column: a definite width, so any text wraps */
    cui_row(ui, .gap = 12, .width = CUI_FILL, .align = CUI_ALIGN_START) {
        cui_text(ui, k, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_PX(104));
        cui_text(ui, val && *val ? disp_wrap(sh, val, 0, 13.5f, w - 4.0f) : "\xE2\x80\x94", .size = 13.5f, .color = bb_c(sh, val && *val ? BB_ROLE_TEXT : BB_ROLE_TEXT_MUTED),
                 .width = w > 80.0f ? CUI_PX(w) : CUI_FILL);
    }
}

static void disabled_action(bb_shell *sh, const char *label_key, const char *why_key, const char *icon) {
    cui_button(sh->ui, bb_t(sh, label_key), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = icon, .disabled = true,
               .tooltip = bb_t(sh, why_key));
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, label_key), bb_t(sh, why_key), CUI_A11Y_DISABLED);
}

/* BB-UX02 S-03: stored UTC instants are shown in the user's local time, relative when recent
 * ("5 min ago", "Today 14:05"), with UI digits and the user's calendar; never as a UTC string. */
static void when_text(const char *iso, char *out, size_t cap) {
    if (g_when_sh) bb_fmt_when(g_when_sh->st->locale, g_when_sh->st->digits, iso, out, cap);
    else bbf_strlcpy(out, iso ? iso : "", cap);
}

/* "/title, /stage" -> localised field names */
static void changed_text(bb_shell *sh, const char *ch, char *out, size_t cap) {
    char tok[64], key[96];
    size_t o = 0;
    out[0] = 0;
    while (ch && *ch && o + 1 < cap) {
        size_t n = 0;
        while (*ch == ' ' || *ch == ',') ch++;
        while (ch[n] && ch[n] != ',' && n < sizeof tok - 1) { tok[n] = ch[n]; n++; }
        tok[n] = 0;
        ch += n;
        if (!n) break;
        snprintf(key, sizeof key, "cnt.field.%s", tok);
        o += (size_t)snprintf(out + o, cap - o, "%s%s", o ? ", " : "", strcmp(bb_t(sh, key), key) ? bb_t(sh, key) : tok);
        if (o >= cap) { out[cap - 1] = 0; break; }
    }
}

static void hist_list(bb_shell *sh, const bb_hist_row *h, int n, int total, int rc, const char *prefix) {
    cui_ctx *ui = sh->ui;
    int i;
    if (rc != BBF_OK) { bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, "cnt.history_failed")); return; }
    if (!n) { cui_text(ui, bb_t(sh, "cnt.history_none"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED)); return; }
    for (i = n - 1; i >= 0; i--) {   /* newest first; the head is always among the rows kept */
        char a[64], b[320], rid[32];
        snprintf(rid, sizeof rid, "cnt-h-%s%lld", prefix, h[i].rev);
        cui_row(ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_START, .pad_y = 2, .id = rid) {
            snprintf(a, sizeof a, "%s%lld", prefix, h[i].rev);
            cui_text(ui, a, .font = CUI_FONT_MONO, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_PX(44),
                     .direction = CUI_DIRECTION_LTR);
            cui_column(ui, .gap = 2, .width = CUI_FILL) {
                char ok[48], gk[48], w[64];
                snprintf(ok, sizeof ok, "cnt.op.%.15s", h[i].op);
                snprintf(gk, sizeof gk, "cnt.origin.%.15s", h[i].origin);
                snprintf(b, sizeof b, "%.60s \xC2\xB7 %.60s", h[i].op[0] && strcmp(bb_t(sh, ok), ok) ? bb_t(sh, ok) : h[i].op,
                         h[i].origin[0] && strcmp(bb_t(sh, gk), gk) ? bb_t(sh, gk) : h[i].origin);
                cui_text(ui, b, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
                if (h[i].stage_to[0]) {   /* PRV-013: the stage change in words */
                    char sa[80], sb[80];
                    bbf_strlcpy(sb, stage_label(sh, h[i].stage_to), sizeof sb);
                    if (h[i].stage_from[0]) {
                        bbf_strlcpy(sa, stage_label(sh, h[i].stage_from), sizeof sa);
                        bb_tpl2(b, sizeof b, bb_t(sh, "cnt.hist.stage_move"), sa, sb);
                    } else bb_tpl2(b, sizeof b, bb_t(sh, "cnt.hist.stage_set"), sb, NULL);
                    cui_text(ui, b, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
                } else if (h[i].changed[0]) {
                    changed_text(sh, h[i].changed, b, sizeof b);
                    cui_text(ui, b, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
                }
                when_text(h[i].created_at, w, sizeof w);
                cui_text(ui, w, .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));   /* localized (BB-UX02 S-03), page direction */
            }
            if (h[i].on_head) cui_badge(ui, bb_t(sh, "cnt.current_rev"), .tone = CUI_TONE_SUCCESS, .size = CUI_SIZE_SM);
            if (h[i].deleted) cui_badge(ui, bb_t(sh, "cnt.deleted"), .tone = CUI_TONE_DANGER, .size = CUI_SIZE_SM);
        }
        {   /* one accessible item per revision: what happened, when, current; its exact identity as the value */
            char ok[48], gk[48], w[64], nm[700], ch[240];
            snprintf(ok, sizeof ok, "cnt.op.%.15s", h[i].op);
            snprintf(gk, sizeof gk, "cnt.origin.%.15s", h[i].origin);
            when_text(h[i].created_at, w, sizeof w);
            changed_text(sh, h[i].changed, ch, sizeof ch);
            if (h[i].stage_to[0]) {
                char sa[80], sb[80];
                bbf_strlcpy(sb, stage_label(sh, h[i].stage_to), sizeof sb);
                bbf_strlcpy(sa, h[i].stage_from[0] ? stage_label(sh, h[i].stage_from) : "", sizeof sa);
                if (sa[0]) bb_tpl2(ch, sizeof ch, bb_t(sh, "cnt.hist.stage_move"), sa, sb);
                else bb_tpl2(ch, sizeof ch, bb_t(sh, "cnt.hist.stage_set"), sb, NULL);
            }
            snprintf(nm, sizeof nm, "%s \xC2\xB7 %.60s \xC2\xB7 %.60s%s%s \xC2\xB7 %s%s%.60s", a,
                     h[i].op[0] && strcmp(bb_t(sh, ok), ok) ? bb_t(sh, ok) : h[i].op,
                     h[i].origin[0] && strcmp(bb_t(sh, gk), gk) ? bb_t(sh, gk) : h[i].origin, ch[0] ? " \xC2\xB7 " : "", ch, w,
                     h[i].on_head ? " \xC2\xB7 " : "", h[i].on_head ? bb_t(sh, "cnt.current_rev") : "");
            snprintf(b, sizeof b, "%s%lld \xC2\xB7 %.12s", prefix, h[i].rev, h[i].sha256);
            bb_a11y(sh, cui_make_id(ui, rid), CUI_A11Y_TEXT, nm, b, 0u);
        }
    }
    if (total > n) {   /* F-05: older revisions are counted, never silently dropped */
        char l[96];
        count_line(l, sizeof l, total - n, bb_t(sh, "cnt.history_older"));
        cui_text(ui, l, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
    }
}

/* the sync state of one entity, from storage (never from the last save's result) */
static void entity_sync_badge(bb_shell *sh, int pending, int refused, int conflicts, int blocked) {
    cui_ctx *ui = sh->ui;
    if (refused) cui_badge(ui, bb_t(sh, "cnt.refused_badge"), .tone = CUI_TONE_DANGER, .size = CUI_SIZE_SM, .icon = CUI_ICON_CIRCLE_X);
    else if (conflicts || blocked) cui_badge(ui, bb_t(sh, "cnt.conflict_badge"), .tone = CUI_TONE_DANGER, .size = CUI_SIZE_SM);
    else if (pending > 0) cui_badge(ui, bb_t(sh, "cnt.pending_badge"), .tone = CUI_TONE_WARNING, .size = CUI_SIZE_SM);
}

/* ---------------------------------------------------------------- PLAN-04 panels (PH03-W04-I01) */
/* production stage stepper (UX01 PLAN-04-1): the canonical stages grouped as the approved design's workflow steps */
static void stage_stepper(bb_shell *sh, int stage) {
    cui_ctx *ui = sh->ui;
    static const char *const keys[] = { "cnt.step.brief", "cnt.step.script", "cnt.step.filming", "cnt.step.editing", "cnt.step.approval",
                                        "cnt.step.publish", "cnt.step.insights" };
    static char buf[7][64];
    const char *steps[7];
    int i, cur;
    for (i = 0; i < 7; i++) { bbf_strlcpy(buf[i], bb_t(sh, keys[i]), sizeof buf[i]); steps[i] = buf[i]; }
    switch (stage) {
    case BB_STAGE_DRAFT: case BB_STAGE_PLANNED: cur = 0; break;
    case BB_STAGE_SCRIPTING: cur = 1; break;
    case BB_STAGE_PRE_PRODUCTION: case BB_STAGE_FILMING: cur = 2; break;
    case BB_STAGE_EDITING: case BB_STAGE_POST_PRODUCTION: cur = 3; break;
    case BB_STAGE_REVIEW: case BB_STAGE_APPROVED: cur = 4; break;
    case BB_STAGE_SCHEDULED: case BB_STAGE_PUBLISHED: cur = 5; break;
    default: cur = -1; break;   /* archived / unknown: no step is current */
    }
    cui_box(ui, .id = "cnt-stepper", .width = CUI_FILL) { cui_stepper(ui, steps, 7, cur); }
    {
        char val[160];
        bb_fmt(val, sizeof val, "%s (%s)", cur >= 0 ? steps[cur] : "-", stage_label(sh, bb_stage_name(stage)));
        bb_a11y(sh, cui_make_id(ui, "cnt-stepper"), CUI_A11Y_TEXT, bb_t(sh, "cnt.stepper"), val, 0u);
    }
}

/* approval state of the item, bound to exact revisions; approve / revoke where the policy and authority allow */
static void approval_panel(bb_shell *sh, const bb_content_service *s) {
    cui_ctx *ui = sh->ui;
    bb_cnt_view *v = CV();
    const bb_approval_view *a = &v->d_appr;
    int st = bb_stage_of(v->item.stage), i;
    char line[300];
    bb_panel_begin_id(sh, "cnt-approval", bb_t(sh, "cnt.approval"), "badge-check");
    if (a->rc != BBF_OK) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, "cnt.approval_failed"));
    else {
        if (a->effective) {
            bb_fmt(line, sizeof line, "%s r%lld", bb_t(sh, "cnt.approval_effective"), a->head_rev);
            bb_status_line(sh, "circle-check", BB_ROLE_SUCCESS, line);
        } else if (a->claims_without) bb_status_line(sh, "triangle-alert", BB_ROLE_WARNING, bb_t(sh, "cnt.approval_claimed"));
        else if (ws_linked()) bb_status_line(sh, "lock", BB_ROLE_TEXT_MUTED, bb_t(sh, "cnt.approve_linked_unavailable"));
        else if (st == BB_STAGE_REVIEW) bb_status_line(sh, "info", BB_ROLE_INFO, bb_t(sh, "cnt.approval_ready"));
        else bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "cnt.approval_not_review"));
        for (i = a->n - 1; i >= 0; i--) {   /* newest first; each approval names the revision it is bound to */
            const bb_approval_row *r = &a->a[i];
            char rid[48], when[64], b[160];
            bb_fmt(rid, sizeof rid, "cnt-appr-%d", i);
            when_text(r->granted_at, when, sizeof when);
            cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .id = rid) {
                cui_column(ui, .gap = 2, .width = CUI_FILL) {
                    cui_text(ui, r->approver, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
                    if (r->bound_rev) bb_fmt(b, sizeof b, "%s r%lld \xC2\xB7 %s", bb_t(sh, "cnt.bound_to"), r->bound_rev, when);
                    else bb_fmt(b, sizeof b, "%s", when);
                    cui_text(ui, b, .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
                }
                cui_badge(ui, bb_t(sh, bb_approval_state_key(r->state)),
                          .tone = !strcmp(r->state, "effective") ? CUI_TONE_SUCCESS : !strcmp(r->state, "revoked") ? CUI_TONE_NEUTRAL : CUI_TONE_WARNING,
                          .size = CUI_SIZE_SM);
            }
            bb_fmt(line, sizeof line, "%s \xC2\xB7 %s \xC2\xB7 r%lld", r->approver, bb_t(sh, bb_approval_state_key(r->state)), r->bound_rev);
            bb_a11y(sh, cui_make_id(ui, rid), CUI_A11Y_TEXT, line, r->id, 0u);
        }
        if (a->total > a->n) {
            count_line(line, sizeof line, a->total - a->n, bb_t(sh, "cnt.approvals_older"));
            cui_text(ui, line, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
        }
    }
    cui_row(ui, .gap = 8, .wrap = true) {
        if (st == BB_STAGE_REVIEW) {
            const char *why = ws_linked() ? "cnt.approve_linked_unavailable" : !can(BB_ACT_APPROVE) ? "cnt.auth.read_only_role" : NULL;
            if (cui_button(ui, bb_t(sh, "cnt.approve"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM, .icon = CUI_ICON_BADGE_CHECK,
                           .disabled = why != NULL, .tooltip = why ? bb_t(sh, why) : bb_t(sh, "cnt.approve_tip"))) {
                bbf_strlcpy(v->pend_act, "approve", sizeof v->pend_act);
                bbf_strlcpy(v->pend_id, v->item.id, sizeof v->pend_id);
                bbf_strlcpy(v->pend_sha, v->item.sha256, sizeof v->pend_sha);
                bbf_strlcpy(v->pend_title, v->item.title, sizeof v->pend_title);
                v->pend_rev = v->item.rev;
            }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.approve"), why ? bb_t(sh, why) : "", why ? CUI_A11Y_DISABLED : 0u);
        }
        if (st == BB_STAGE_APPROVED && a->effective) {
            int off = !can(BB_ACT_APPROVE) || ws_linked();
            if (cui_button(ui, bb_t(sh, "cnt.revoke"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_UNDO_2, .disabled = off,
                           .tooltip = bb_t(sh, "cnt.revoke_tip"))) {
                bbf_strlcpy(v->pend_act, "revoke", sizeof v->pend_act);
                bbf_strlcpy(v->pend_id, v->item.id, sizeof v->pend_id);
                bbf_strlcpy(v->pend_title, v->item.title, sizeof v->pend_title);
            }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.revoke"), bb_t(sh, "cnt.revoke_tip"), off ? CUI_A11Y_DISABLED : 0u);
        }
    }
    bb_panel_end(sh);
}

/* exact revision history of the item or its brief: provenance, purged payloads, compare with the head, restore */
static void revisions_panel(bb_shell *sh, const bb_content_service *s) {
    cui_ctx *ui = sh->ui;
    bb_cnt_view *v = CV();
    static const char *tabs[2];
    static char tb[2][64];
    int i, tab = v->rx_tab;
    long long hr;
    const char *hs;
    const char *restore_why = ws_linked() ? "cnt.restore_linked_unavailable" : !can(BB_ACT_WRITE) ? "cnt.auth.read_only_role" : NULL;
    bb_panel_begin_id(sh, "cnt-revisions", bb_t(sh, "cnt.revisions"), "history");
    bbf_strlcpy(tb[0], bb_t(sh, "cnt.rev_tab_item"), sizeof tb[0]);
    bbf_strlcpy(tb[1], bb_t(sh, "cnt.brief"), sizeof tb[1]);
    tabs[0] = tb[0]; tabs[1] = tb[1];
    cui_segmented(ui, "cnt-rev-tab", tabs, v->brief.present ? 2 : 1, &tab, .size = CUI_SIZE_SM);
    bb_a11y(sh, 0, CUI_A11Y_TAB, bb_t(sh, "cnt.revisions"), tabs[tab], 0u);
    if (tab != v->rx_tab) { v->rx_tab = tab; v->cmp_rev = 0; rx_load(s); }
    rx_head(v, &hr, &hs);
    if (v->rx_rc != BBF_OK) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, "cnt.history_failed"));
    else if (!v->nrx) cui_text(ui, bb_t(sh, "cnt.history_none"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
    /* PH03-W04-R01 F-2: the comparison sits at the top of the panel, right under the tabs, so it is on screen when a
     * Compare is pressed however long the history is (it used to follow the whole list) */
    if (v->cmp_rev) {   /* the comparison: chosen revision vs the head, field by field (both exact: rev AND sha256) */
        char h[200];
        bb_fmt(h, sizeof h, "%s %s%lld \xE2\x86\x94 %s%lld", bb_t(sh, "cnt.comparing"), v->rx_tab ? "b" : "r", v->cmp_rev,
                 v->rx_tab ? "b" : "r", v->cmp_head_rev);
        cui_box(ui, .id = "cnt-compare", .width = CUI_FILL, .dir = CUI_COLUMN, .gap = 6, .pad = 10, .radius = 8, .bg = bb_c(sh, BB_ROLE_ELEVATED)) {
            cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                cui_text(ui, h, .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
                cui_spacer(ui);
                if (cui_icon_button(ui, CUI_ICON_X, .size = CUI_SIZE_SM, .variant = CUI_BUTTON_GHOST, .tooltip = bb_t(sh, "common.close"))) v->cmp_rev = 0;
            }
            if (v->cmp_rc != BBF_OK) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, "cnt.compare_failed"));
            else if (!v->diff_total) cui_text(ui, bb_t(sh, "cnt.compare_same"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
            for (i = 0; i < v->ndiff; i++) {
                const bb_diff_row *d = &v->diff[i];
                char fk[80], ln[1200];
                const char *fl;
                bb_fmt(fk, sizeof fk, "cnt.field.%.60s", d->key);
                fl = strcmp(bb_t(sh, fk), fk) ? bb_t(sh, fk) : d->key;
                cui_text(ui, fl, .font = sh->f_medium, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
                bb_fmt(ln, sizeof ln, "\xE2\x88\x92 %s", d->only_b ? bb_t(sh, "cnt.compare_absent") : d->a);
                cui_text(ui, disp_wrap(sh, ln, CUI_FONT_BODY, 12.5f, v->colw - 60.0f), .size = 12.5f, .color = bb_c(sh, BB_ROLE_ERROR),
                         .width = CUI_PX(v->colw - 56.0f));
                bb_fmt(ln, sizeof ln, "+ %s", d->only_a ? bb_t(sh, "cnt.compare_absent") : d->b);
                cui_text(ui, disp_wrap(sh, ln, CUI_FONT_BODY, 12.5f, v->colw - 60.0f), .size = 12.5f, .color = bb_c(sh, BB_ROLE_SUCCESS),
                         .width = CUI_PX(v->colw - 56.0f));
            }
            if (v->diff_total > v->ndiff) {
                char l[96];
                count_line(l, sizeof l, v->diff_total - v->ndiff, bb_t(sh, "cnt.compare_more"));
                cui_text(ui, l, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
            }
        }
        bb_fmt(h, sizeof h, "%s%lld %.12s \xE2\x86\x94 %s%lld %.12s", v->rx_tab ? "b" : "r", v->cmp_rev, v->cmp_sha, v->rx_tab ? "b" : "r",
                 v->cmp_head_rev, v->cmp_head_sha);
        bb_a11y(sh, cui_make_id(ui, "cnt-compare"), CUI_A11Y_TEXT, bb_t(sh, "cnt.comparing"), h, 0u);
    }
    for (i = v->nrx - 1; i >= 0; i--) {
        const bb_rev_row *r = &v->rx[i];
        char rid[48], a[32], b[300], w[64];
        int restorable = !r->on_head && !r->purged && !r->deleted;
        bb_fmt(rid, sizeof rid, "cnt-rx-%d-%lld", v->rx_tab, r->rev);
        bb_fmt(a, sizeof a, "%s%lld", v->rx_tab ? "b" : "r", r->rev);
        cui_push_id(ui, rid);
        cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .pad_y = 2, .id = rid) {
            cui_text(ui, a, .font = CUI_FONT_MONO, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_PX(40), .direction = CUI_DIRECTION_LTR);
            cui_column(ui, .gap = 2, .width = CUI_FILL) {
                char ok[48];
                bb_fmt(ok, sizeof ok, "cnt.op.%.15s", r->op);
                if (r->kind_of[0] && r->restored_from[0])
                    bb_fmt(b, sizeof b, "%s %s", bb_t(sh, !strcmp(r->kind_of, "undo") ? "cnt.prov_undo" : "cnt.prov_restore"), r->restored_from);
                else bb_fmt(b, sizeof b, "%s", r->op[0] && strcmp(bb_t(sh, ok), ok) ? bb_t(sh, ok) : r->op);
                cui_text(ui, b, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
                when_text(r->created_at, w, sizeof w);
                cui_text(ui, w, .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));   /* localized (BB-UX02 S-03), page direction */
            }
            if (r->on_head) cui_badge(ui, bb_t(sh, "cnt.current_rev"), .tone = CUI_TONE_SUCCESS, .size = CUI_SIZE_SM);
            if (r->purged) cui_badge(ui, bb_t(sh, "cnt.purged"), .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM);
            if (r->deleted) cui_badge(ui, bb_t(sh, "cnt.deleted"), .tone = CUI_TONE_DANGER, .size = CUI_SIZE_SM);
            if (!r->on_head && !r->purged && !r->deleted) {
                if (cui_button(ui, bb_t(sh, "cnt.compare"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM,
                               .selected = v->cmp_rev == r->rev && !strcmp(v->cmp_sha, r->sha256))) {
                    bbf_strlcpy(v->cmp_kind, rx_kind(v), sizeof v->cmp_kind);
                    bbf_strlcpy(v->cmp_id, rx_id(v), sizeof v->cmp_id);
                    v->cmp_rev = r->rev;
                    bbf_strlcpy(v->cmp_sha, r->sha256, sizeof v->cmp_sha);
                    cmp_compute(s);
                }
                bb_fmt(b, sizeof b, "%s %s", bb_t(sh, "cnt.compare"), a);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, b, r->sha256, 0u);
            }
            if (restorable) {
                if (cui_button(ui, bb_t(sh, "cnt.restore"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_ROTATE_CCW,
                               .disabled = restore_why != NULL, .tooltip = restore_why ? bb_t(sh, restore_why) : NULL))
                    restore_begin(sh, s, r);
                bb_fmt(b, sizeof b, "%s %s", bb_t(sh, "cnt.restore"), a);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, b, restore_why ? bb_t(sh, restore_why) : "", restore_why ? CUI_A11Y_DISABLED : 0u);
            }
        }
        {
            char nm[300], val[120];
            char ok2[48];
            bb_fmt(ok2, sizeof ok2, "cnt.op.%.15s", r->op);
            if (r->kind_of[0] && r->restored_from[0])
                bb_fmt(nm, sizeof nm, "%s \xC2\xB7 %s %s%s%s", a, bb_t(sh, !strcmp(r->kind_of, "undo") ? "cnt.prov_undo" : "cnt.prov_restore"),
                         r->restored_from, r->on_head ? " \xC2\xB7 " : "", r->on_head ? bb_t(sh, "cnt.current_rev") : "");
            else bb_fmt(nm, sizeof nm, "%s \xC2\xB7 %s%s%s", a, r->op[0] && strcmp(bb_t(sh, ok2), ok2) ? bb_t(sh, ok2) : r->op,
                          r->on_head ? " \xC2\xB7 " : "", r->on_head ? bb_t(sh, "cnt.current_rev") : "");
            bb_fmt(val, sizeof val, "%s%lld \xC2\xB7 %.12s", v->rx_tab ? "b" : "r", r->rev, r->sha256);
            bb_a11y(sh, cui_make_id(ui, rid), CUI_A11Y_TEXT, nm, val, 0u);
        }
        cui_pop_id(ui);
    }
    if (v->rx_total > v->nrx) {
        char l[96];
        count_line(l, sizeof l, v->rx_total - v->nrx, bb_t(sh, "cnt.history_older"));
        cui_text(ui, l, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
    }
    if (restore_why) bb_status_line(sh, "lock", BB_ROLE_TEXT_MUTED, bb_t(sh, restore_why));
    (void)hs; (void)hr;
    bb_panel_end(sh);
}

/* the restore confirmation: what is restored, onto which head, and that it creates a new revision */
static void restore_dialog(bb_shell *sh, const bb_content_service *s) {
    cui_ctx *ui = sh->ui;
    bb_cnt_view *v = CV();
    char d[400];
    if (!v->rs_open) return;
    bb_fmt(d, sizeof d, "%s %s%lld \xE2\x86\x92 %s%lld. %d %s %s", bb_t(sh, "cnt.restore_body1"), v->rs_kind[0] == 'b' ? "b" : "r", v->rs_src_rev,
             bb_t(sh, "cnt.restore_body2"), v->rs_base_rev + 1, v->rs_ndiff, bb_t(sh, "cnt.restore_fields"), bb_t(sh, "cnt.restore_body3"));
    if (cui_dialog_begin(ui, bb_t(sh, "cnt.restore_title"), &v->rs_open, &(cui_dialog_opts){ .description = d, .width = 480 })) {
        cui_dialog_footer_begin(ui);
        if (cui_button(ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_GHOST)) v->rs_open = false;
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "common.cancel"), "", 0u);
        if (cui_button(ui, bb_t(sh, "cnt.restore_confirm"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_ROTATE_CCW)) restore_confirm(sh, s);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.restore_confirm"), d, 0u);
        cui_dialog_footer_end(ui);
        cui_dialog_end(ui);
    }
}

/* production modules (BB-PRODUCT-I01, closes W04 O-6): each entry opens its module on THIS exact content item, carried
 * as the route's content context (?cnt=<uuid>, NAVIGATION_ROUTING.md §1); the module resolves that exact id and never
 * another item. A module that is not part of this build says so; a deleted item opens no module.
 * PH07-PUB-I01 (BB-PRODUCT-INT05): Publish opens the Post Composer (SOC-03) on this exact content id and the revision
 * shown here (bb_publish_request); disabled for a deleted item. */
static void module_entry(bb_shell *sh, const bb_cnt_row *it, const char *label_key, const char *icon, const char *route_id) {
    const char *p[2];
    char id[37];
    bbf_error e;
    if (!bb_nav_module_available(sh, route_id)) { disabled_action(sh, label_key, "cnt.module_not_in_build", icon); return; }
    if (it->deleted) { disabled_action(sh, label_key, "cnt.module_item_deleted", icon); return; }
    bbf_strlcpy(id, it->id, sizeof id);
    if (cui_button(sh->ui, bb_t(sh, label_key), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = icon)) {
        memset(&e, 0, sizeof e);
        p[0] = id; p[1] = NULL;
        /* DIR-03 director/:id/scene/:scene: :id is the content item (Director project key); the scene stays open */
        bb_router_navigate_ctx(&sh->st->router, route_id, !strcmp(route_id, "DIR-03") ? p : NULL, !strcmp(route_id, "DIR-03") ? 2 : 0, id, &e);
    }
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, label_key), id, 0u);
}
static void module_entries(bb_shell *sh, const bb_cnt_row *it) {
#ifdef BB_ENG_DIRECTOR_STUDIO
    module_entry(sh, it, "cnt.open_director", CUI_ICON_PLAY, "DIR-03");   /* engineering configuration: DIR-03 is Director's page */
#else
    module_entry(sh, it, "cnt.open_director", CUI_ICON_PLAY, "DIR-01");
#endif
    module_entry(sh, it, "cnt.open_subtitles", CUI_ICON_TYPE, "SUB-01");   /* the item's bound projects (SUB-02 per project) */
    module_entry(sh, it, "cnt.open_media", CUI_ICON_IMAGE, "MEDIA-01");    /* the library filtered to this item */
    if (cui_button(sh->ui, bb_t(sh, "cnt.open_publish"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_SEND,
                   .disabled = it->deleted))
        bb_publish_request(sh, it->id, it->rev);
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.open_publish"), "", it->deleted ? CUI_A11Y_DISABLED : 0u);
}

static void brief_panel(bb_shell *sh, const bb_content_service *s) {
    cui_ctx *ui = sh->ui;
    bb_cnt_view *v = CV();
    int f;
    char fk[40];
    bool locked = edit_locked(v) != 0;
    bb_panel_begin_id(sh, "cnt-brief", NULL, NULL);
    cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
        cui_text(ui, bb_t(sh, "cnt.brief"), .font = sh->f_semibold, .size = 16.5f, .color = bb_c(sh, BB_ROLE_TEXT));
        if (v->brief.present) {
            char r[48];
            snprintf(r, sizeof r, "b%lld", v->brief.rev);
            cui_box(ui, .id = "cnt-brief-rev") {
                cui_text(ui, r, .font = CUI_FONT_MONO, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .direction = CUI_DIRECTION_LTR);
            }
            snprintf(r, sizeof r, "b%lld \xC2\xB7 %.12s", v->brief.rev, v->brief.sha256);
            bb_a11y(sh, cui_make_id(ui, "cnt-brief-rev"), CUI_A11Y_TEXT, bb_t(sh, "cnt.brief_identity"), r, 0u);
            entity_sync_badge(sh, v->brief.pending_ops, v->brief.refused, v->brief.conflicts, v->brief.blocked);
        }
        cui_spacer(ui);
        if (!v->editing) {
            const char *why = v->brief.unfit ? bb_t(sh, "cnt.brief_unfit") : bb_t(sh, "cnt.brief_locked");
            if (cui_button(ui, bb_t(sh, v->brief.present ? "cnt.edit" : "cnt.add_brief"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM,
                           .icon = CUI_ICON_PENCIL, .disabled = locked, .tooltip = locked ? why : NULL))
                begin_edit(v);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, v->brief.present ? "cnt.edit_brief" : "cnt.add_brief"), locked ? why : "",
                    locked ? CUI_A11Y_DISABLED : 0u);
        }
    }
    if (v->brief.refused) {
        char l[240];
        refusal_text(sh, v->brief.refused_reason, l, sizeof l);
        bb_status_line(sh, "circle-x", BB_ROLE_ERROR, l);
    } else if (v->brief.conflicts || v->brief.blocked) bb_status_line(sh, "triangle-alert", BB_ROLE_ERROR, bb_t(sh, "cnt.sync_conflict_entity"));
    if (v->d_brief_rc != BBF_OK) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, "cnt.brief_failed"));
    else if (v->brief.live_count > 1) bb_status_line(sh, "triangle-alert", BB_ROLE_WARNING, bb_t(sh, "cnt.brief_multiple"));
    else if (v->brief.unfit) bb_status_line(sh, "triangle-alert", BB_ROLE_WARNING, bb_t(sh, "cnt.brief_unfit"));
    if (v->editing) {
        char base[160];
        if (v->edit_rev > 0) snprintf(base, sizeof base, "%.100s b%lld", bb_t(sh, "cnt.editing_from"), v->edit_rev);
        else snprintf(base, sizeof base, "%s", bb_t(sh, "cnt.editing_new"));
        bb_status_line(sh, "pencil", BB_ROLE_INFO, base);
        for (f = 0; f < BB_BRIEF_FIELDS; f++) {
            char id[24], err[200];
            long cps = 0;
            int w = bb_text_check(v->draft[f], 0, BB_SHORT_MAX_CP, sizeof v->draft[f], &cps);
            snprintf(fk, sizeof fk, "cnt.brief.%s", bb_brief_key(f));
            snprintf(id, sizeof id, "cnt-brief-%s", bb_brief_key(f));
            err[0] = 0;
            if (w != BB_TEXT_OK) limit_text(sh, bb_t(sh, fk), w, cps, err, sizeof err, BB_SHORT_MAX_CP);
            cui_textarea(ui, id, v->draft[f], sizeof v->draft[f], .label = bb_t(sh, fk), .width = CUI_FILL, .height = f == 0 ? 64 : 40,
                         .error = err[0] ? err : NULL);
            bb_a11y(sh, 0, CUI_A11Y_TEXTAREA, bb_t(sh, fk), v->draft[f], 0u);
        }
        cui_row(ui, .gap = 8) {
            if (cui_button(ui, bb_t(sh, "cnt.save_revision"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM, .icon = CUI_ICON_SAVE,
                           .shortcut = "Ctrl S"))
                save_brief(sh, s);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.save_revision"), "", 0u);
            if (cui_button(ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) { v->editing = false; v->save_msg[0] = 0; }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "common.cancel"), "", 0u);
        }
        if (cui_shortcut(ui, CUI_MOD_PRIMARY, CUI_KEY_S)) save_brief(sh, s);
    } else if (!v->brief.present) {
        cui_text(ui, bb_t(sh, "cnt.brief_none"), .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
    } else {
        for (f = 0; f < BB_BRIEF_FIELDS; f++) {
            snprintf(fk, sizeof fk, "cnt.brief.%s", bb_brief_key(f));
            kv(sh, bb_t(sh, fk), v->brief.text[f]);
        }
        if (v->brief.refs > 0) {
            char r[64];
            snprintf(r, sizeof r, "%d", v->brief.refs);
            kv(sh, bb_t(sh, "cnt.brief.references"), r);
        }
    }
    if (v->save_msg[0])
        bb_status_line(sh, v->save_rc == BBF_OK ? "circle-check" : "circle-x", v->save_rc == BBF_OK ? BB_ROLE_SUCCESS : BB_ROLE_ERROR, v->save_msg);
    if (v->editing && (v->save_rc == BBF_E_CONFLICT || v->save_rc == BBF_E_STATE)) {   /* after a refusal: discard, then re-edit */
        if (cui_button(ui, bb_t(sh, "cnt.discard_reload"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_ROTATE_CCW)) {
            v->editing = false;
            v->save_rc = 0;
            v->save_msg[0] = 0;
            detail_load(sh, s, v->d_id);
        }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.discard_reload"), "", 0u);
    }
    bb_panel_end(sh);
}

/* ============================================================== PRV-R06 content operations (Issue #136) */
static int stage_is(const bb_cnt_row *it, int st) { return bb_stage_of(it->stage) == st; }
static int publication_state(const bb_cnt_row *it) { return stage_is(it, BB_STAGE_SCHEDULED) || stage_is(it, BB_STAGE_PUBLISHED); }

/* PRV-012: begin a title edit on the head the page shows */
static void title_begin(bb_cnt_view *v) {
    if (v->item.deleted || !v->item.title_ok) return;
    v->t_edit = true;
    v->t_confirm = 0;
    v->t_rc = 0;
    v->t_msg[0] = 0;
    bbf_strlcpy(v->t_draft, v->item.title, sizeof v->t_draft);
    v->t_rev = v->item.rev;
    bbf_strlcpy(v->t_sha, v->item.sha256, sizeof v->t_sha);
}
static void title_cancel(bb_cnt_view *v) { v->t_edit = false; v->t_confirm = 0; v->t_msg[0] = 0; v->t_rc = 0; }
/* save: validation first (nothing written), approved content asks first, then ONE revision on the exact base */
static int title_save(bb_shell *sh, const bb_content_service *s, int confirmed) {
    bb_cnt_view *v = CV();
    bbf_error e;
    char id[37], why[300], ttl[200];
    long long nr = 0;
    int rc, unchanged = 0, w;
    long cps = 0;
    if (!v->t_edit) return BBF_E_STATE;
    w = bb_text_check(v->t_draft, 1, BB_TITLE_MAX_CP, sizeof v->t_draft, &cps);
    if (w != BB_TEXT_OK) {
        limit_text(sh, bb_t(sh, "cnt.title"), w, cps, v->t_msg, sizeof v->t_msg, BB_TITLE_MAX_CP);
        return v->t_rc = (w == BB_TEXT_INVALID ? BBF_E_FORMAT : BBF_E_ARG);
    }
    if (strcmp(v->t_draft, v->item.title) && stage_is(&v->item, BB_STAGE_APPROVED) && !confirmed) {
        v->t_confirm = 1;   /* OD-CD-04: an edit of approved content returns it to review; the user decides */
        return v->t_rc = BBF_E_STATE;
    }
    bbf_strlcpy(id, v->item.id, sizeof id);
    memset(&e, 0, sizeof e);
    rc = bb_content_rename(s, id, v->t_rev, v->t_sha, v->t_draft, &nr, NULL, &unchanged, &e);
    v->t_rc = rc;
    if (rc != BBF_OK) {
        char code[48];
        bb_refusal_code(&e, code, sizeof code);
        if (!code[0] && rc == BBF_E_CONFLICT) bbf_strlcpy(code, "stale_revision", sizeof code);
        why_text(sh, code, why, sizeof why);
        bb_fmt(v->t_msg, sizeof v->t_msg, "%s %s", bb_t(sh, "cnt.rename_refused"), why);
        bbf_log(BBF_LOG_WARN, "ui", "content: rename refused: %s %s", bbf_status_name(rc), e.message);
        v->refusals++;
        v->t_confirm = 0;
        content_reload(sh, s);
        if (rc == BBF_E_CONFLICT && !v->item.deleted) {
            /* the text the user typed is kept; the edit is now bound to the head they can see (a new Save is a new,
             * informed decision over the title shown above) */
            v->t_rev = v->item.rev;
            bbf_strlcpy(v->t_sha, v->item.sha256, sizeof v->t_sha);
        } else if (v->item.deleted) v->t_edit = false;
        return rc;
    }
    bbf_strlcpy(ttl, v->t_draft, sizeof ttl);
    v->t_edit = false;
    v->t_confirm = 0;
    v->t_msg[0] = 0;
    if (!unchanged) {
        v->renames++;
        content_reload(sh, s);
        bb_fmt(why, sizeof why, "%s \xE2\x80\x9C%s\xE2\x80\x9D", bb_t(sh, "cnt.renamed"), ttl);
        note(BB_ROLE_SUCCESS, why);
    }
    return BBF_OK;
}
static void title_editor(bb_shell *sh, const bb_content_service *s) {
    cui_ctx *ui = sh->ui;
    bb_cnt_view *v = CV();
    if (!v->t_edit) return;
    cui_column(ui, .gap = 8, .width = CUI_FILL, .id = "cnt-title-edit") {
        cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
            int f = cui_input(ui, "cnt-title-input", v->t_draft, sizeof v->t_draft, .placeholder = bb_t(sh, "cnt.title"), .width = CUI_FILL,
                              .autofocus = true, .error = v->t_msg[0] ? v->t_msg : NULL);
            bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "cnt.title"), v->t_draft, 0u);
            if (f & CUI_CHANGED) { v->t_msg[0] = 0; v->t_confirm = 0; }
            if (!v->t_confirm) {
                if (cui_button(ui, bb_t(sh, "cnt.title_save"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM) || (f & CUI_SUBMITTED))
                    title_save(sh, s, 0);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.title_save"), "", 0u);
            }
            if (cui_button(ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) title_cancel(v);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "common.cancel"), "", 0u);
        }
        if (v->t_confirm) {
            cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .wrap = true) {
                bb_status_line(sh, "triangle-alert", BB_ROLE_WARNING, bb_t(sh, "cnt.rename_approved_confirm"));
                if (cui_button(ui, bb_t(sh, "cnt.rename_approved_go"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM)) title_save(sh, s, 1);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.rename_approved_go"), "", 0u);
            }
        }
    }
}

/* PRV-017: open the delete confirmation on the exact head, with the records that point at the item */
static void delete_begin(bb_shell *sh, const bb_content_service *s) {
    bb_cnt_view *v = CV();
    bbf_error e;
    memset(&e, 0, sizeof e);
    bb_content_dependents(s, v->item.id, &v->del_deps, &e);
    v->del_rev = v->item.rev;
    bbf_strlcpy(v->del_sha, v->item.sha256, sizeof v->del_sha);
    bbf_strlcpy(v->del_title, v->item.title, sizeof v->del_title);
    v->del_open = true;
    (void)sh;
}
static int delete_confirm(bb_shell *sh, const bb_content_service *s) {
    bb_cnt_view *v = CV();
    bbf_error e;
    char id[37], msg[400];
    int rc;
    if (!v->del_open) return BBF_E_STATE;
    if (bb_content_deps_blocking(&v->del_deps)) return BBF_E_STATE;   /* the dialog offers no delete then */
    v->del_open = false;
    bbf_strlcpy(id, v->item.id, sizeof id);
    memset(&e, 0, sizeof e);
    rc = bb_content_delete(s, id, v->del_rev, v->del_sha, &e);
    if (rc != BBF_OK) {
        if (rc == BBF_E_STATE && !strncmp(e.message, "has_dependents", 14)) {   /* created meanwhile: show them */
            delete_begin(sh, s);
            return rc;
        }
        detail_refused(sh, s, rc, &e, "delete");
        return rc;
    }
    v->deletes++;
    v->t_edit = false;
    board_load(sh, s);
    bb_fmt(msg, sizeof msg, "%s \xE2\x80\x9C%s\xE2\x80\x9D", bb_t(sh, "cnt.deleted_msg"), v->del_title);
    note(BB_ROLE_SUCCESS, msg);
    {
        bbf_error ne;
        bb_router_navigate_id(&sh->st->router, "PLAN-01", NULL, 0, &ne);
    }
    return BBF_OK;
}
static void dep_line(bb_shell *sh, int n, const char *key) {
    char l[200];
    if (n <= 0) return;
    bb_fmt(l, sizeof l, "%d \xC2\xB7 %s", n, bb_t(sh, key));
    cui_text(sh->ui, l, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
    bb_a11y(sh, 0, CUI_A11Y_TEXT, l, "", 0u);
}
static void para(bb_shell *sh, const char *key, int role) {
    cui_text(sh->ui, bb_t(sh, key), .size = 13, .color = bb_c(sh, role), .width = CUI_FILL);
    bb_a11y(sh, 0, CUI_A11Y_TEXT, bb_t(sh, key), "", 0u);
}
static void delete_dialog(bb_shell *sh, const bb_content_service *s) {
    cui_ctx *ui = sh->ui;
    bb_cnt_view *v = CV();
    const bb_content_deps *d = &v->del_deps;
    int blocked;
    if (!v->del_open) return;
    blocked = bb_content_deps_blocking(d);
    if (cui_dialog_begin(ui, bb_t(sh, blocked ? "cnt.delete_blocked_title" : "cnt.delete_title"), &v->del_open,
                         &(cui_dialog_opts){ .width = 500 })) {
        cui_column(ui, .gap = 8, .width = CUI_FILL) {
            cui_text(ui, v->del_title, .font = sh->f_semibold, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
            if (blocked) {
                para(sh, d->rc != BBF_OK ? "cnt.delete_unread" : "cnt.delete_blocked", BB_ROLE_TEXT_SECONDARY);
                dep_line(sh, d->documents, "cnt.dep.documents");
                dep_line(sh, d->assets, "cnt.dep.assets");
                dep_line(sh, d->calendar, "cnt.dep.calendar");
                dep_line(sh, d->plans, "cnt.dep.plans");
                para(sh, "cnt.delete_archive_hint", BB_ROLE_TEXT_MUTED);
            } else {
                para(sh, "cnt.delete_permanent", BB_ROLE_TEXT_SECONDARY);
                if (d->briefs > 0) para(sh, "cnt.delete_kept_brief", BB_ROLE_TEXT_SECONDARY);
                para(sh, "cnt.delete_files", BB_ROLE_TEXT_MUTED);
                para(sh, "cnt.delete_archive_hint", BB_ROLE_TEXT_MUTED);
            }
        }
        cui_dialog_footer_begin(ui);
        if (cui_button(ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_GHOST)) v->del_open = false;
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "common.cancel"), "", 0u);
        if (!stage_is(&v->item, BB_STAGE_ARCHIVED) && v->mc[BB_STAGE_ARCHIVED].allowed) {
            if (cui_button(ui, bb_t(sh, "cnt.archive_instead"), .variant = CUI_BUTTON_OUTLINE, .icon = CUI_ICON_ARCHIVE)) {
                v->del_open = false;
                bbf_strlcpy(v->pend_act, "move", sizeof v->pend_act);
                bbf_strlcpy(v->pend_id, v->item.id, sizeof v->pend_id);
                bbf_strlcpy(v->pend_sha, v->item.sha256, sizeof v->pend_sha);
                bbf_strlcpy(v->pend_title, v->item.title, sizeof v->pend_title);
                v->pend_rev = v->item.rev;
                v->pend_to = BB_STAGE_ARCHIVED;
            }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.archive_instead"), "", 0u);
        }
        if (!blocked) {
            if (cui_button(ui, bb_t(sh, "cnt.delete_confirm"), .variant = CUI_BUTTON_DANGER, .icon = CUI_ICON_TRASH_2)) delete_confirm(sh, s);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.delete_confirm"), v->del_title, 0u);
        }
        cui_dialog_footer_end(ui);
        cui_dialog_end(ui);
    }
}

/* Rename / Archive (or Restore from archive) / Delete: separate actions with separate outcomes */
static void lifecycle_actions(bb_shell *sh, const bb_content_service *s) {
    cui_ctx *ui = sh->ui;
    bb_cnt_view *v = CV();
    const bb_cnt_row *it = &v->item;
    int pub = publication_state(it);
    const char *why;
    if (it->deleted) return;
    menu_verdicts(s, it);
    /* rename */
    why = !can(BB_ACT_WRITE) ? "cnt.auth.read_only_role" : pub ? "cnt.why.publication_active" : !it->title_ok ? "cnt.title_unfit" : NULL;
    if (cui_button(ui, bb_t(sh, "cnt.rename"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_PENCIL,
                   .disabled = why != NULL || v->t_edit, .tooltip = why ? bb_t(sh, why) : NULL))
        title_begin(v);
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.rename"), why ? bb_t(sh, why) : "", why ? CUI_A11Y_DISABLED : 0u);
    /* archive / restore from archive (the canonical stage moves; reversible) */
    if (stage_is(it, BB_STAGE_ARCHIVED)) {
        int ok = v->mc[BB_STAGE_DRAFT].allowed;
        if (cui_button(ui, bb_t(sh, "cnt.unarchive"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_ROTATE_CCW,
                       .disabled = !ok)) {
            bbf_strlcpy(v->pend_act, "move", sizeof v->pend_act);
            bbf_strlcpy(v->pend_id, it->id, sizeof v->pend_id);
            bbf_strlcpy(v->pend_sha, it->sha256, sizeof v->pend_sha);
            bbf_strlcpy(v->pend_title, it->title, sizeof v->pend_title);
            v->pend_rev = it->rev;
            v->pend_to = BB_STAGE_DRAFT;
        }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.unarchive"), "", ok ? 0u : CUI_A11Y_DISABLED);
    } else {
        int ok = v->mc[BB_STAGE_ARCHIVED].allowed;
        if (cui_button(ui, bb_t(sh, "cnt.archive"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_ARCHIVE,
                       .disabled = !ok, .tooltip = bb_t(sh, "cnt.archive_tip"))) {
            bbf_strlcpy(v->pend_act, "move", sizeof v->pend_act);
            bbf_strlcpy(v->pend_id, it->id, sizeof v->pend_id);
            bbf_strlcpy(v->pend_sha, it->sha256, sizeof v->pend_sha);
            bbf_strlcpy(v->pend_title, it->title, sizeof v->pend_title);
            v->pend_rev = it->rev;
            v->pend_to = BB_STAGE_ARCHIVED;
        }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.archive"), bb_t(sh, "cnt.archive_tip"), ok ? 0u : CUI_A11Y_DISABLED);
    }
    /* delete (permanent; dependents block; storage checks the delete authority and protects publication states) */
    why = !BB_CONTENT_DELETE_ADMITTED ? "cnt.why.delete_not_admitted"   /* PRV-R06-D02: fails closed, Archive stays */
        : !can(BB_ACT_DELETE) ? "cnt.auth.read_only_role" : pub ? "cnt.why.publication_active" : NULL;
    if (cui_button(ui, bb_t(sh, "cnt.delete"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon = CUI_ICON_TRASH_2,
                   .disabled = why != NULL, .tooltip = why ? bb_t(sh, why) : bb_t(sh, "cnt.delete_tip")))
        delete_begin(sh, s);
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.delete"), why ? bb_t(sh, why) : bb_t(sh, "cnt.delete_tip"), why ? CUI_A11Y_DISABLED : 0u);
}

/* PRV-014: the next step after review / approval, in the workflow this version actually has (the local Composer and
 * its manual export), and what it does not have (scheduling / publishing to an account). Nothing here writes. */
static void next_step_panel(bb_shell *sh, const bb_content_service *s) {
    cui_ctx *ui = sh->ui;
    bb_cnt_view *v = CV();
    const bb_cnt_row *it = &v->item;
    int rv = stage_is(it, BB_STAGE_REVIEW), ap = stage_is(it, BB_STAGE_APPROVED);
    (void)s;
    if (it->deleted || (!rv && !ap)) return;
    bb_panel_begin_id(sh, "cnt-next", bb_t(sh, ap ? "cnt.next.approved_title" : "cnt.next.review_title"), "arrow-right");
    para(sh, ap ? "cnt.next.approved_body" : "cnt.next.review_body", BB_ROLE_TEXT_SECONDARY);
    if (ap) para(sh, "cnt.next.not_in_version", BB_ROLE_TEXT_MUTED);
    cui_row(ui, .gap = 8, .wrap = true) {
        if (cui_button(ui, bb_t(sh, "cnt.next.open_composer"), .variant = ap ? CUI_BUTTON_PRIMARY : CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM,
                       .icon = CUI_ICON_SEND))
            bb_publish_request(sh, it->id, it->rev);   /* SOC-03 on the exact content id and the revision shown here */
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.next.open_composer"), it->id, 0u);
        if (bb_nav_module_available(sh, "PLAN-02")) {
            if (cui_button(ui, bb_t(sh, "cnt.next.open_calendar"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_CALENDAR)) {
                bbf_error e;
                char id[37];
                bbf_strlcpy(id, it->id, sizeof id);
                bb_router_navigate_ctx(&sh->st->router, "PLAN-02", NULL, 0, id, &e);   /* carries the exact content id */
            }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.next.open_calendar"), it->id, 0u);
        }
    }
    bb_panel_end(sh);
}

void bb_view_content(bb_shell *sh) {
    g_when_sh = sh;
    cui_ctx *ui = sh->ui;
    const bb_content_service *s = bb_content_svc();
    const bb_location *loc = bb_router_current(&sh->st->router);
    bb_cnt_view *v = CV();
    const char *id = loc->nparams > 0 ? loc->val[0] : "";
    char line[400];
    int narrow;
    float pw, colw;
    if (!s->available) { unavailable_state(sh, s); return; }
    scope_check(s);
    fixture_badge(sh, s);
    if (loc->missing_context || !bb_uuid_valid(id)) {
        bb_panel_begin_id(sh, "cnt-bad-id", bb_t(sh, "cnt.bad_id_title"), "circle-alert");
        bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, bb_t(sh, "cnt.bad_id"));
        if (cui_button(ui, bb_t(sh, "cnt.to_board"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
            bbf_error e;
            bb_router_navigate_id(&sh->st->router, "PLAN-01", NULL, 0, &e);
        }
        bb_panel_end(sh);
        return;
    }
    if (!v->d_loaded || strcmp(v->d_id, id) || v->d_frame + 1 < sh->frame_count) {
        /* every entry re-reads storage. Another item: any edit ends. The same item re-entered: an edit in progress keeps
         * its draft and its base (a save is still bound to the head it started from), unless the item can no longer be
         * edited at all (deleted, several live briefs, unfit text), which ends the edit with that reason. */
        int same = v->d_loaded && !strcmp(v->d_id, id);
        if (!same) { v->editing = false; v->b_note[0] = 0; v->undo_valid = 0; v->rs_open = false; v->cmp_rev = 0; v->t_edit = false; v->del_open = false; }
        if (!v->editing) { v->save_msg[0] = 0; v->save_rc = 0; v->saved_rev = 0; }
        detail_load(sh, s, id);
        if (v->editing && edit_locked(v)) {
            v->editing = false;
            v->save_rc = BBF_E_STATE;
            snprintf(v->save_msg, sizeof v->save_msg, "%s", bb_t(sh, "cnt.edit_ended"));
        }
    }
    v->d_frame = sh->frame_count;
    if (v->d_rc != BBF_OK) {
        const char *key = v->d_rc == BBF_E_NOT_FOUND ? "cnt.not_found" : v->d_rc == BBF_E_FORBIDDEN ? "cnt.wrong_scope" : NULL;
        bb_panel_begin_id(sh, "cnt-missing", bb_t(sh, "cnt.unavailable_item"), "circle-alert");
        bb_status_line(sh, "circle-x", BB_ROLE_ERROR, key ? bb_t(sh, key) : v->d_err);
        cui_row(ui, .gap = 8) {
            if (cui_button(ui, bb_t(sh, "common.retry"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) detail_load(sh, s, id);
            if (cui_button(ui, bb_t(sh, "cnt.to_board"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
                bbf_error e;
                bb_router_navigate_id(&sh->st->router, "PLAN-01", NULL, 0, &e);
            }
        }
        bb_panel_end(sh);
        return;
    }
    pw = page_width(sh);
    narrow = (float)sh->width < 1300.0f;   /* sh->width is logical (headless and Win32); sh->scale is the pixel ratio, 0 in the window */
    colw = narrow ? pw : (pw - 360.0f - 32.0f) / 2.0f;
    v->colw = colw;
    v->pagew = pw;
    cui_column(ui, .width = CUI_FILL, .max_width = pw, .gap = 16, .id = "cnt-page") {
    /* header card: title, revision, stage, sync state, module actions (D-3: the UUID and digest are the accessible
     * identity value, not drawn) */
    bb_panel_begin_id(sh, "cnt-head", NULL, NULL);
    {
        const bb_media_row *m = media_of(v->item.id);
        int tw = 0, th = 0;
        cui_texture tex = m ? thumb_of(sh, m, &tw, &th) : 0;
        float tx = tex ? 196.0f : 0.0f;
        cui_row(ui, .gap = 14, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .id = "cnt-hero") {
            if (tex) cui_image(ui, tex, .width = CUI_PX(180), .height = CUI_PX(101), .radius = 8);
            cui_row(ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .wrap = true, .id = "cnt-title") {
                cui_text(ui, disp_wrap(sh, v->item.title, sh->f_semibold, 20.0f, pw - 40.0f - tx), .font = sh->f_semibold, .size = 20,
                         .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_PX(pw - 34.0f - tx));
            }
        }
    }
    bb_a11y(sh, cui_make_id(ui, "cnt-title"), CUI_A11Y_HEADING, v->item.title, "", 0u);   /* the full title (F-02) */
    title_editor(sh, s);   /* PRV-012 */
    {   /* PLAN-04-3 / BB-UX02 S-06: "Content board > <title>" as the top bar's context (the board crumb navigates back) */
        char shown[200];
        bb_crumb cr[2];
        short_title(v->item.title, shown, sizeof shown);
        cr[0].label = bb_t(sh, "screen.PLAN-01"); cr[0].route = "PLAN-01"; cr[0].param = NULL;
        cr[1].label = shown; cr[1].route = NULL; cr[1].param = NULL;
        bb_shell_context(sh, cr, 2);
    }
    cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .wrap = true) {
        char w[64];
        if (!(bb_stage_of(v->item.stage) == BB_STAGE_APPROVED && v->d_appr.effective))
            cui_badge(ui, stage_label(sh, v->item.stage), .tone = CUI_TONE_INFO, .size = CUI_SIZE_SM, .dot = true);
        appr_badge(sh, v->d_appr.effective ? BB_APPR_EFFECTIVE : v->d_appr.claims_without ? BB_APPR_CLAIMED :
                       v->d_appr.linked_unavailable ? BB_APPR_LINKED : BB_APPR_NONE);
        if (v->item.tag[0]) cui_badge(ui, v->item.tag, .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM);
        if (v->item.format[0]) {
            char key[48];
            snprintf(key, sizeof key, "cnt.format.%.15s", v->item.format);
            cui_badge(ui, bb_t(sh, key), .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM);
        }
        if (v->item.deleted) cui_badge(ui, bb_t(sh, "cnt.deleted"), .tone = CUI_TONE_DANGER, .size = CUI_SIZE_SM);
        when_text(v->item.updated_at, w, sizeof w);
        snprintf(line, sizeof line, "%s r%lld \xC2\xB7 %s %s", bb_t(sh, "cnt.revision"), v->item.rev, bb_t(sh, "cnt.updated"), w);
        cui_box(ui, .id = "cnt-identity") {
            cui_text(ui, line, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
        }
    }
    snprintf(line, sizeof line, "%.36s \xC2\xB7 r%lld \xC2\xB7 %.12s", v->item.id, v->item.rev, v->item.sha256);
    bb_a11y(sh, cui_make_id(ui, "cnt-identity"), CUI_A11Y_TEXT, bb_t(sh, "cnt.identity"), line, 0u);
    if (v->want_rev > 0 && !strcmp(v->want_id, v->item.id) && v->want_rev != v->item.rev) {
        snprintf(line, sizeof line, "%s r%lld \xC2\xB7 %s r%lld", bb_t(sh, "cnt.rev_requested"), v->want_rev, bb_t(sh, "cnt.rev_current"), v->item.rev);
        bb_status_line(sh, "triangle-alert", BB_ROLE_WARNING, line);
    }
    if (v->item.refused) {
        refusal_text(sh, v->item.refused_reason, line, sizeof line);
        bb_status_line(sh, "circle-x", BB_ROLE_ERROR, line);
    } else if (v->item.conflicts || v->item.blocked) bb_status_line(sh, "triangle-alert", BB_ROLE_ERROR, bb_t(sh, "cnt.sync_conflict_entity"));
    else if (v->item.pending_ops > 0) {
        snprintf(line, sizeof line, "%s (%d)", bb_t(sh, "cnt.item_pending"), v->item.pending_ops);
        bb_status_line(sh, "refresh-cw", BB_ROLE_WARNING, line);
    } else if (v->item.synced_rev > 0) {
        snprintf(line, sizeof line, "%s r%lld", bb_t(sh, "cnt.item_synced"), v->item.synced_rev);
        bb_status_line(sh, "cloud", BB_ROLE_SUCCESS, line);
    } else bb_status_line(sh, "hard-drive", BB_ROLE_TEXT_MUTED, bb_t(sh, "cnt.item_local"));
    stage_stepper(sh, bb_stage_of(v->item.stage));
    authz_notice(sh);
    /* PH03-W04-R01 F-2: the restore's Undo sits on the same line as its success note (near the stepper), not after the
     * revision list; one Undo control on the page */
    if (v->b_note[0] || v->undo_valid) {
        cui_row(ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .id = "cnt-note") {
            cui_column(ui, .width = CUI_FILL) {
                if (v->b_note[0]) bb_status_line(sh, v->b_note_role == BB_ROLE_ERROR ? "circle-x" : "circle-check", v->b_note_role, v->b_note);
            }
            if (v->undo_valid) {
                if (cui_button(ui, bb_t(sh, "cnt.undo_restore"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_UNDO_2))
                    undo_last(sh, bb_content_svc());
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.undo_restore"), "", 0u);
            }
        }
    }
    cui_row(ui, .gap = 8, .wrap = true, .id = "cnt-actions", .align = CUI_ALIGN_CENTER) {
        if (!v->item.deleted && bb_stage_of(v->item.stage) != BB_STAGE_UNKNOWN) {
            stage_menu(sh, s, &v->item, v->d_appr.effective ? BB_APPR_EFFECTIVE : BB_APPR_NONE, 1);
        }
        module_entries(sh, &v->item);
        disabled_action(sh, "cnt.video_editor", "cnt.v2", CUI_ICON_VIDEO);
        lifecycle_actions(sh, s);   /* PRV-012 / PRV-015 / PRV-017 */
    }
    bb_panel_end(sh);
    next_step_panel(sh, s);   /* PRV-014 */
    /* body: brief + revisions | checklist + files | activity; stacks below 1300 px (activity becomes a section) */
    cui_box(ui, .dir = narrow ? CUI_COLUMN : CUI_ROW, .width = CUI_FILL, .gap = 16, .align = CUI_ALIGN_START, .id = "cnt-body") {
        cui_column(ui, .width = CUI_FILL, .max_width = colw, .gap = 16) {
            brief_panel(sh, s);
            revisions_panel(sh, s);
        }
        cui_column(ui, .width = CUI_FILL, .max_width = colw, .gap = 16) {
            approval_panel(sh, s);
            bb_panel_begin_id(sh, "cnt-checklist", bb_t(sh, "cnt.checklist"), "list-checks");
            bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "cnt.checklist_why"));
            bb_panel_end(sh);
            bb_panel_begin_id(sh, "cnt-files", bb_t(sh, "cnt.files"), "file");
            bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "cnt.files_why"));
            cui_row(ui, .gap = 8, .wrap = true) {
                disabled_action(sh, "cnt.register_external", "cnt.files_why", CUI_ICON_UPLOAD);
                disabled_action(sh, "cnt.export_bundle", "cnt.export_why", CUI_ICON_DOWNLOAD);
            }
            bb_panel_end(sh);
        }
        cui_column(ui, .width = narrow ? CUI_FILL : CUI_PX(360), .gap = 16) {
            bb_panel_begin_id(sh, "cnt-activity", bb_t(sh, "cnt.activity"), "activity");
            hist_list(sh, v->hist, v->nhist, v->hist_total, v->d_hist_rc, "r");
            bb_panel_end(sh);
        }
    }
    }
    restore_dialog(sh, s);
    delete_dialog(sh, s);
    board_pending(sh, s);
}

/* tests */
unsigned bb_content_creates(void) { return CV()->creates; }
unsigned bb_content_saves(void) { return CV()->saves; }
unsigned bb_content_refusals(void) { return CV()->refusals; }
int bb_content_editing(void) { return CV()->editing; }
void bb_content_reset_view(void) {
    bb_brief_free(&CV()->brief);
    rows_free(CV());
    g_cv_init = 0;
}
void bb_content_draft_set(int field, const char *text) {
    if (field >= 0 && field < BB_BRIEF_FIELDS) bbf_strlcpy(CV()->draft[field], text ? text : "", sizeof CV()->draft[field]);
}
int bb_content_save_now(bb_shell *sh) { const bb_content_service *s = bb_content_svc(); save_brief(sh, s); return CV()->save_rc; }
void bb_content_edit_now(void) { begin_edit(CV()); }
int bb_content_quick_add(bb_shell *sh, const char *title) {
    static char t[BB_TITLE_BUF];
    bbf_strlcpy(t, title ? title : "", sizeof t);
    return do_create(sh, bb_content_svc(), t, sizeof t, 0);
}
int bb_content_visible_rows(void) { return CV()->nrows; }
void bb_content_board_filters(int stage_sel, int fmt_sel, int archived, const char *text) {
    bb_cnt_view *v = CV();
    v->stage_sel = stage_sel;
    v->fmt_sel = fmt_sel;
    v->show_archived = archived != 0;
    bbf_strlcpy(v->filter, text ? text : "", sizeof v->filter);
}
int bb_content_bad_field(void) { return CV()->bad_field; }
void bb_content_board_pages(int col, int pages) { if (col >= 0 && col < BB_COL_COUNT) CV()->col_pages[col] = pages; }
const char *bb_content_save_message(void) { return CV()->save_msg; }
const char *bb_content_board_message(void) { return CV()->b_msg; }

/* PH03-W04-I01 tests */
int bb_content_board_act(bb_shell *sh, const char *act, const char *id, const char *to_stage) {
    bb_cnt_view *v = CV();
    const bb_content_service *s = bb_content_svc();
    int i;
    for (i = 0; i < v->nrows; i++) {
        const bb_cnt_row *r = &v->rows[i];
        if (strcmp(r->id, id)) continue;
        if (!strcmp(act, "move")) return move_card(sh, s, r->id, r->rev, r->sha256, r->title, to_stage);
        if (!strcmp(act, "approve")) return approve_card(sh, s, r->id, r->rev, r->sha256, r->title);
        if (!strcmp(act, "revoke")) return revoke_card(sh, s, r->id, r->title);
    }
    return BBF_E_NOT_FOUND;
}
const char *bb_content_note(void) { return CV()->b_note; }
void bb_content_board_layout(int *scroll, float *colw) { if (scroll) *scroll = CV()->board_scroll; if (colw) *colw = CV()->board_colw; }
const char *bb_content_last_created(void) { return CV()->last_created; }
unsigned bb_content_moves(void) { return CV()->moves; }
unsigned bb_content_move_refusals(void) { return CV()->move_refusals; }
void bb_content_rev_tab(int tab) { CV()->rx_tab = tab; CV()->cmp_rev = 0; CV()->d_frame = -10; }
int bb_content_compare_rev(bb_shell *sh, long long rev) {
    bb_cnt_view *v = CV();
    int i;
    (void)sh;
    for (i = 0; i < v->nrx; i++) if (v->rx[i].rev == rev) {
        bbf_strlcpy(v->cmp_kind, rx_kind(v), sizeof v->cmp_kind);
        bbf_strlcpy(v->cmp_id, rx_id(v), sizeof v->cmp_id);
        v->cmp_rev = rev;
        bbf_strlcpy(v->cmp_sha, v->rx[i].sha256, sizeof v->cmp_sha);
        cmp_compute(bb_content_svc());
        return v->cmp_rc;
    }
    return BBF_E_NOT_FOUND;
}
int bb_content_compare_diffs(void) { return CV()->cmp_rev ? CV()->diff_total : -1; }
int bb_content_restore_rev(bb_shell *sh, long long rev, int confirm) {
    bb_cnt_view *v = CV();
    int i;
    for (i = 0; i < v->nrx; i++) if (v->rx[i].rev == rev) {
        bb_rev_row r = v->rx[i];
        unsigned before = v->restores;
        restore_begin(sh, bb_content_svc(), &r);
        if (!v->rs_open) return BBF_E_CONFLICT;
        if (confirm) restore_confirm(sh, bb_content_svc());
        return v->restores > before || !confirm ? BBF_OK : BBF_E_STATE;
    }
    return BBF_E_NOT_FOUND;
}
int bb_content_undo_now(bb_shell *sh) { unsigned b = CV()->undos; undo_last(sh, bb_content_svc()); return CV()->undos > b ? BBF_OK : BBF_E_STATE; }
int bb_content_undo_available(void) { return CV()->undo_valid; }
void bb_content_board_attention(int on) { CV()->attention_only = on != 0; }

/* PRV-R06 tests (the page's own controls; nothing bypasses the paths the buttons take) */
int bb_content_title_editing(void) { return CV()->t_edit; }
void bb_content_title_set(const char *t) { bbf_strlcpy(CV()->t_draft, t ? t : "", sizeof CV()->t_draft); CV()->t_confirm = 0; CV()->t_msg[0] = 0; }
int bb_content_title_save(bb_shell *sh) { return title_save(sh, bb_content_svc(), 0); }
int bb_content_title_confirm(bb_shell *sh) { return CV()->t_confirm ? title_save(sh, bb_content_svc(), 1) : BBF_E_STATE; }
void bb_content_title_cancel(void) { title_cancel(CV()); }
int bb_content_delete_confirm(bb_shell *sh) { return delete_confirm(sh, bb_content_svc()); }
int bb_content_board_wrapped(void) { return CV()->board_wrap; }
unsigned bb_content_renames(void) { return CV()->renames; }
unsigned bb_content_deletes(void) { return CV()->deletes; }
