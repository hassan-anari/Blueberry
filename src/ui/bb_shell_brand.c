/* PH03-W05-I01 Brand Profile & Strategy (owner: B-UI): BRAND-01 (brand/profile) and the AUTH-04 manual onboarding
 * (onboarding) on the ONE admitted brand representation of the open brand scope (bb_brand.h -> bbf_storage_sync.h).
 *
 *  - BRAND-01 keeps the approved structure: header (brand name, "Brand strategy used by plans, scripts and captions ·
 *    revision rN", History, Edit), the Brand module tabs (shell), the section tabs Overview / Profile / Audience / Goals /
 *    Voice / Visual kit / Pillars / Offers / Constraints, and the three-column Overview (Ranked goals + Audience personas
 *    | Content pillars + Products & services | Voice & tone + Visual kit + Constraints) that collapses to one column
 *    below 1240 px.
 *  - Editing: one section at a time, bound to the head it started from (rev + sha256). A save rewrites ONLY that section
 *    (every other member kept), validates every field first (refused fields are named, nothing is cut), and is refused
 *    by storage when the base is stale (the draft is kept; "Discard and reload" re-reads) or when the store's authority
 *    does not allow it (the page then turns read-only for the session; no retry).
 *  - Pillars: the admitted {id, name, weight} shape; the stated allocation total is shown live and the "not 100 %"
 *    warning appears in the editor and on the Overview; the "plan" share comes from the live content items of the scope
 *    that reference each pillar (content_item.pillar_id), never invented.
 *  - Unavailable (stated, never simulated): website-assisted profile (AUTH-04 step 2), Agent consistency review and
 *    proposals, team / approvals (BRAND-04), resources (BRAND-02), brand rename (OD-7), persona channel links.
 *  - Model state is keyed by (context generation, workspace, brand): any change re-reads, nothing of another scope is
 *    kept or shown. Engineering identity (ids, digests) is the accessible value only, never drawn (BB-UX01 S-01/S-02). */
#include "bb_shell_priv.h"
#include "bb_brand.h"
#include "bb_content.h"
#include "bb_services.h"
#include "bb_shell_date.h"
#include "bb_date_input.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* PH03-W05-INT02 Shared UX adoption (bb_present.h, BB-UX02): a stored calendar date ("YYYY-MM-DD", the editor's format)
 * shown as a localized date in the user's calendar and digits (D-B1 / D-B2); not a valid date -> the stored text as is.
 * The date is a calendar day, not an instant: formatted at noon UTC with offset 0, so no zone can move it. */
void bb_brand_date_text(bb_shell *sh, const char *ymd, char *out, size_t cap) {
    char iso[32];
    long long t = 0;
    snprintf(iso, sizeof iso, "%.10sT12:00:00Z", ymd ? ymd : "");
    if (!ymd || !bb_br_date_valid(ymd) || bb_parse_iso(iso, &t)) { snprintf(out, cap, "%s", ymd ? ymd : ""); return; }
    bb_fmt_datetime(sh->st->locale, sh->st->digits, sh->st->calendar_jalali ? BB_CAL_JALALI : BB_CAL_GREGORIAN, t, t, 0,
                    BB_DT_DATE_ONLY, out, cap);
}
/* the brand's display name (S-02): the stored name, else the localized "Untitled brand"; never the id */
static void br_name(bb_shell *sh, const char *name, char *out, size_t cap) {
    bb_display_name(sh->st->locale, BB_NAME_BRAND, name, out, cap);
}
/* "<label>: <user text>" with the user text in an FSI..PDI isolate (S-04 / D-B3): a mixed-script value keeps its own
 * order inside an EN or FA line; bytes are kept */
static void br_append(char *out, size_t cap, size_t *o, const char *s) {   /* bounded; a cut never splits a UTF-8 sequence */
    size_t n = s ? strlen(s) : 0;
    if (!cap || *o >= cap) return;
    if (*o + n >= cap) {
        n = cap - 1 - *o;
        while (n && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
    }
    if (n) memcpy(out + *o, s, n);
    *o += n;
    out[*o] = 0;
}
void bb_brand_labelled_text(const char *label, const char *sep, const char *user, char *out, size_t cap) {
    char iso[BB_BR_TEXT_BUF + 16];
    size_t o = 0;
    if (cap) out[0] = 0;
    bb_fmt_user_name(user, iso, sizeof iso);
    br_append(out, cap, &o, label);
    br_append(out, cap, &o, sep);
    br_append(out, cap, &o, iso);
}

#define BR_HIST_MAX 32
enum { TAB_OVERVIEW = 0 };   /* tab t > 0 shows section t - 1 */

/* AUTH-04 steps (prototype order); section -1 = not a profile section */
typedef struct { const char *key; int section; int available; } ob_step;
static const ob_step k_steps[] = {
    { "business", BB_BR_PROFILE, 1 }, { "website", -1, 0 }, { "audience", BB_BR_AUDIENCE, 1 }, { "goals", BB_BR_GOALS, 1 },
    { "voice", BB_BR_VOICE, 1 }, { "visual", BB_BR_VISUAL, 1 }, { "pillars", BB_BR_PILLARS, 1 }, { "offers", BB_BR_OFFERS, 1 },
    { "equipment", -1, 0 }, { "constraints", BB_BR_CONSTRAINTS, 1 }, { "summary", -1, 1 } };
#define OB_STEPS ((int)(sizeof k_steps / sizeof k_steps[0]))

typedef struct bb_br_view {
    uint64_t gen;
    char ws[37], brand[37];
    int loaded, rc, info_rc;
    bb_brand_info info;
    bb_brand_profile cur;            /* the head as storage answered */
    int usage[BB_BR_PILLARS_MAX], usage_assigned, usage_total, usage_rc;
    bb_hist_row hist[BR_HIST_MAX];
    int nhist, hist_total, hist_rc;
    bool show_history;
    int tab;
    /* editing: one section, bound to the head it started from */
    int editing;                     /* section or -1 */
    bb_brand_profile draft;          /* draft.data_json = the base document */
    long long edit_rev;              /* 0: no profile yet (save creates it) */
    char edit_sha[65];
    int save_rc;
    char msg[400];
    bb_br_issue issue;
    int issue_set;
    int read_only;                   /* a write was refused for authority: read-only for this scope */
    unsigned saves, refusals;
    int frame;
    /* onboarding */
    int step;
    int ob_done[OB_STEPS];
    /* PRV-R05 (PRV-009): leaving a section with unsaved changes asks Save / Discard / Stay; nothing is dropped silently */
    bool leave_open;
    int leave_kind;                  /* LEAVE_TAB / LEAVE_STEP */
    int leave_target;                /* the tab or onboarding step the user asked for */
    unsigned leave_asked, leave_saved, leave_discarded, leave_stayed;
} bb_br_view;
enum { LEAVE_NONE = 0, LEAVE_TAB, LEAVE_STEP };

static bb_br_view g_bv;
static int g_bv_init;
static bb_br_view *BV(void) {
    if (!g_bv_init) {
        memset(&g_bv, 0, sizeof g_bv);
        g_bv.editing = -1;
        g_bv_init = 1;
    }
    return &g_bv;
}

static void scope_check(const bb_content_service *s) {
    bb_br_view *v = BV();
    uint64_t g = bb_services_generation();
    if (v->gen == g && !strcmp(v->ws, s->workspace_id) && !strcmp(v->brand, s->brand_id)) return;
    bb_brand_free(&v->cur);
    bb_brand_free(&v->draft);
    memset(&v->cur, 0, sizeof v->cur);
    v->loaded = 0;
    v->editing = -1;                 /* PRV-009: a scope change releases the edit: no edit lock survives in another scope */
    v->leave_open = false;
    v->leave_kind = LEAVE_NONE;
    v->msg[0] = 0;
    v->save_rc = 0;
    v->issue_set = 0;
    v->read_only = 0;
    v->step = 0;
    memset(v->ob_done, 0, sizeof v->ob_done);
    v->gen = g;
    bbf_strlcpy(v->ws, s->workspace_id, sizeof v->ws);
    bbf_strlcpy(v->brand, s->brand_id, sizeof v->brand);
}

static const char *err_key(int code) {
    switch (code) {
    case BBF_E_CONFLICT: return "brand.err.conflict";
    case BBF_E_STATE: return "brand.err.state";
    case BBF_E_FORBIDDEN: return "brand.err.forbidden";
    case BBF_E_ARG: case BBF_E_FORMAT: return "brand.err.invalid";
    case BBF_E_DISK_FULL: return "cnt.err.disk_full";
    case BBF_E_UNAVAILABLE: case BBF_E_NOT_IMPLEMENTED: return "cnt.err.unavailable";
    default: return "cnt.err.storage";
    }
}

static void load(const bb_content_service *s) {
    bb_br_view *v = BV();
    bbf_error e;
    char *j;
    memset(&e, 0, sizeof e);
    v->info_rc = bb_brand_info_load(s, &v->info, &e);
    memset(&e, 0, sizeof e);
    v->rc = bb_brand_load(s, &v->cur, &e);
    if (v->rc) {
        bbf_log(BBF_LOG_WARN, "ui", "brand profile: load: %s %s", bbf_status_name(v->rc), e.message);
    }
    memset(&e, 0, sizeof e);
    v->usage_rc = bb_brand_pillar_usage(s, &v->cur, v->usage, &v->usage_assigned, &v->usage_total, &e);
    v->nhist = v->hist_total = 0;
    v->hist_rc = BBF_OK;
    if (v->cur.present) {
        memset(&e, 0, sizeof e);
        if (!(j = bb_brand_history_json(s, &e))) v->hist_rc = e.code ? e.code : BBF_E_IO;
        else {
            int n = bb_hist_rows_total(j, v->hist, BR_HIST_MAX, &v->hist_total);
            bbf_free(j);
            v->hist_rc = n < 0 ? BBF_E_FORMAT : BBF_OK;
            v->nhist = n < 0 ? 0 : n;
        }
    }
    v->loaded = 1;
}

static void today(char out[16]) {
    struct tm tm;
    char b[48];
    bb_localtime(time(NULL), &tm);
    snprintf(b, sizeof b, "%04d-%02d-%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    bbf_strlcpy(out, b, 16);
}

static float page_w(bb_shell *sh) {
    float w = (float)sh->width - (252.0f - 184.0f * sh->mo_side.value) - 1.0f - 52.0f;
    if (sh->dock_open || sh->mo_dock.value > 0.0f) w -= 341.0f * sh->mo_dock.value;
    return w > 320.0f ? w : 320.0f;
}

/* ------------------------------------------------------------------ editing */
static int can_edit(const bb_br_view *v) { return !v->read_only && v->rc == BBF_OK; }

static void begin_edit(int section) {
    bb_br_view *v = BV();
    if (section < 0 || section >= BB_BR_SECTIONS || !can_edit(v) || v->cur.unfit[section]) return;
    bb_brand_copy(&v->draft, &v->cur);
    v->editing = section;
    v->edit_rev = v->cur.present ? v->cur.rev : 0;
    bbf_strlcpy(v->edit_sha, v->cur.present ? v->cur.sha256 : "", sizeof v->edit_sha);
    v->msg[0] = 0;
    v->save_rc = 0;
    v->issue_set = 0;
}
static void end_edit(void) { BV()->editing = -1; BV()->issue_set = 0; }

static void field_name(bb_shell *sh, int section, const char *field, char *out, size_t cap) {
    char k[96];
    snprintf(k, sizeof k, "brand.f.%s.%.40s", bb_br_section_key(section), field);
    snprintf(out, cap, "%s", strcmp(bb_t(sh, k), k) ? bb_t(sh, k) : field);
}
static void issue_text(bb_shell *sh, const bb_br_issue *is, char *out, size_t cap) {
    char f[160], w[160];
    field_name(sh, is->section, is->field, f, sizeof f);
    switch (is->why) {
    case BB_TEXT_INVALID: snprintf(w, sizeof w, "%s", bb_t(sh, "cnt.text_invalid")); break;
    case BB_TEXT_TOO_LONG: snprintf(w, sizeof w, "%s (%ld)", bb_t(sh, "cnt.text_too_long"), is->cps); break;
    case BB_BR_REQUIRED: case BB_TEXT_EMPTY: snprintf(w, sizeof w, "%s", bb_t(sh, "brand.v.required")); break;
    case BB_BR_BAD_NUMBER: snprintf(w, sizeof w, "%s", bb_t(sh, "brand.v.number")); break;
    case BB_BR_BAD_DATE: {   /* PRV-010: the refusal in the user's calendar (format, impossible day, out of range) */
        const bb_brand_profile *d = &BV()->draft;
        int din = BB_DIN_INVALID;
        if (is->section == BB_BR_GOALS && is->item >= 0 && is->item < d->ngoals && d->goals[is->item].due_bad) din = d->goals[is->item].due_bad;
        if (is->section == BB_BR_OFFERS && is->item >= 0 && is->item < d->nproducts && d->products[is->item].valid_bad)
            din = d->products[is->item].valid_bad;
        snprintf(w, sizeof w, "%s", bb_date_field_refusal(sh, din));
        break;
    }
    case BB_BR_BAD_COLOR: snprintf(w, sizeof w, "%s", bb_t(sh, "brand.v.color")); break;
    case BB_BR_BAD_CHOICE: snprintf(w, sizeof w, "%s", bb_t(sh, "brand.v.choice")); break;
    case BB_BR_TOO_MANY: snprintf(w, sizeof w, "%s", bb_t(sh, "brand.v.too_many")); break;
    case BB_BR_BAD_IDENTITY: snprintf(w, sizeof w, "%s", bb_t(sh, "brand.unfit_identity")); break;
    default: snprintf(w, sizeof w, "%s", bb_t(sh, "brand.err.invalid"));
    }
    if (is->item >= 0) snprintf(out, cap, "%s %d \xC2\xB7 %s: %s", bb_t(sh, "brand.item"), is->item + 1, f, w);
    else snprintf(out, cap, "%s: %s", f, w);
}

static int save_section(bb_shell *sh, const bb_content_service *s) {
    bb_br_view *v = BV();
    bbf_error e;
    char *data, op[37], sha[65];
    long long nrev;
    int rc, sec = v->editing;
    if (sec < 0) return BBF_E_STATE;
    memset(&e, 0, sizeof e);
    data = bb_brand_build(v->edit_rev > 0 ? v->draft.data_json : NULL, &v->draft, 1u << sec, &v->issue, &e);
    if (!data) {
        v->save_rc = e.code ? e.code : BBF_E_ARG;
        v->refusals++;
        if (v->save_rc == BBF_E_ARG) { v->issue_set = 1; issue_text(sh, &v->issue, v->msg, sizeof v->msg); }
        else snprintf(v->msg, sizeof v->msg, "%s", bb_t(sh, err_key(v->save_rc)));
        return v->save_rc;
    }
    v->issue_set = 0;
    memset(&e, 0, sizeof e);
    rc = bb_brand_save(s, v->edit_rev, v->edit_sha, data, &nrev, sha, op, &e);
    bbf_free(data);
    v->save_rc = rc;
    if (rc == BBF_OK) {
        v->saves++;
        snprintf(v->msg, sizeof v->msg, "%s r%lld", bb_t(sh, "brand.saved"), nrev);
        v->editing = -1;
        load(s);
        return BBF_OK;
    }
    v->refusals++;
    bbf_log(BBF_LOG_INFO, "ui", "brand profile: save refused: %s %s", bbf_status_name(rc), e.message);
    if (rc == BBF_E_FORBIDDEN) v->read_only = 1;
    snprintf(v->msg, sizeof v->msg, "%s", bb_t(sh, err_key(rc)));
    return rc;
}

/* ------------------------------------------------------------------ PRV-R05 (PRV-009) leaving a section being edited
 * Read-mode navigation always works. Leaving the section being edited (another tab, another onboarding step):
 *  - unchanged draft: the edit is released and the navigation happens (nothing to lose, no lingering edit lock);
 *  - changed draft: one explicit decision, Save (the normal exact-base save; on success the navigation happens), Discard
 *    (the draft is dropped, the head is untouched) or Stay (Esc, the close button or a click outside also stay).
 * A refused save (validation, revision conflict, authority) keeps the draft and the edit open on its section, with the
 * existing message and recovery (Discard and reload). Nothing is saved or dropped without the user's choice. */
static void ob_enter(int step);
static int edit_dirty(void) {
    bb_br_view *v = BV();
    return v->editing >= 0 && bb_brand_section_dirty(&v->cur, &v->draft, v->editing);
}
static void leave_apply(void) {
    bb_br_view *v = BV();
    int k = v->leave_kind, t = v->leave_target;
    v->leave_kind = LEAVE_NONE;
    v->leave_open = false;
    if (k == LEAVE_TAB) v->tab = t;
    else if (k == LEAVE_STEP) ob_enter(t);
}
/* 1: navigate now; 0: the decision dialog is open (the caller stays where it is) */
static int leave_request(int kind, int target) {
    bb_br_view *v = BV();
    if (v->editing < 0) return 1;
    if (!edit_dirty()) { end_edit(); v->msg[0] = 0; v->save_rc = 0; return 1; }
    v->leave_kind = kind;
    v->leave_target = target;
    v->leave_open = true;
    v->leave_asked++;
    return 0;
}
static int save_section(bb_shell *sh, const bb_content_service *s);
static void leave_dialog(bb_shell *sh, const bb_content_service *s) {
    cui_ctx *ui = sh->ui;
    bb_br_view *v = BV();
    char tk[48], title[200];
    if (!v->leave_open && v->leave_kind == LEAVE_NONE) return;
    if (v->editing < 0) { leave_apply(); return; }   /* the edit ended meanwhile: nothing left to decide */
    snprintf(tk, sizeof tk, "brand.panel.%s", bb_br_section_key(v->editing));
    snprintf(title, sizeof title, "%s \xC2\xB7 %s", bb_t(sh, "brand.leave_title"), bb_t(sh, tk));
    if (v->leave_open && cui_dialog_begin(ui, title, &v->leave_open, &(cui_dialog_opts){ .description = bb_t(sh, "brand.leave_body"), .width = 500 })) {
        cui_dialog_footer_begin(ui);
        if (cui_button(ui, bb_t(sh, "brand.leave_stay"), .variant = CUI_BUTTON_GHOST)) v->leave_open = false;
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "brand.leave_stay"), "", 0u);
        if (cui_button(ui, bb_t(sh, "brand.leave_discard"), .variant = CUI_BUTTON_OUTLINE, .icon = CUI_ICON_TRASH_2)) {
            end_edit();
            v->msg[0] = 0;
            v->save_rc = 0;
            v->leave_discarded++;
            leave_apply();
        }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "brand.leave_discard"), "", 0u);
        if (v->leave_kind != LEAVE_NONE &&
            cui_button(ui, bb_t(sh, "brand.leave_save"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_SAVE)) {
            if (save_section(sh, s) == BBF_OK) { v->leave_saved++; leave_apply(); }
            else { v->leave_open = false; v->leave_kind = LEAVE_NONE; }   /* refused: draft and edit kept, message shown */
        }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "brand.leave_save"), "", 0u);
        cui_dialog_footer_end(ui);
        cui_dialog_end(ui);
    }
    if (!v->leave_open && v->leave_kind != LEAVE_NONE) { v->leave_kind = LEAVE_NONE; v->leave_stayed++; }   /* Stay / Esc / close */
}

/* ------------------------------------------------------------------ small widgets */
static void label_value(bb_shell *sh, const char *k, const char *val) {
    cui_ctx *ui = sh->ui;
    cui_row(ui, .gap = 12, .width = CUI_FILL, .align = CUI_ALIGN_START) {
        cui_text(ui, k, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_PX(150));
        cui_text(ui, val && *val ? val : "\xE2\x80\x94", .size = 13.5f, .color = bb_c(sh, val && *val ? BB_ROLE_TEXT : BB_ROLE_TEXT_MUTED),
                 .width = CUI_FILL, .direction = CUI_DIRECTION_AUTO);   /* user text: first strong character (BB-UX01 S-04) */
    }
}
static const char *fld_err(bb_shell *sh, int section, int item, const char *field) {
    static char buf[4][300];
    static int k;
    bb_br_view *v = BV();
    if (!v->issue_set || v->issue.section != section || v->issue.item != item || strcmp(v->issue.field, field)) return NULL;
    k = (k + 1) & 3;
    issue_text(sh, &v->issue, buf[k], sizeof buf[k]);
    return buf[k];
}
/* one labelled single-line or multi-line field bound to buf */
static void fld(bb_shell *sh, int section, int item, const char *field, char *buf, size_t cap, int multi) {
    cui_ctx *ui = sh->ui;
    char id[64], nm[160];
    field_name(sh, section, field, nm, sizeof nm);
    snprintf(id, sizeof id, "br-%s-%d-%s", bb_br_section_key(section), item, field);
    if (multi) cui_textarea(ui, id, buf, cap, .label = nm, .width = CUI_FILL, .height = 56, .error = fld_err(sh, section, item, field));
    else cui_input(ui, id, buf, cap, .label = nm, .width = CUI_FILL, .error = fld_err(sh, section, item, field));
    bb_a11y(sh, 0, multi ? CUI_A11Y_TEXTAREA : CUI_A11Y_EDIT, nm, buf, 0u);
}
/* PRV-010: a date member through the shared calendar-aware field (canonical ISO stored; text in the user's calendar) */
static void fld_date(bb_shell *sh, int section, int item, const char *field, char *iso, size_t iso_cap, char *text, size_t text_cap, int *bad) {
    char id[64], nm[160];
    field_name(sh, section, field, nm, sizeof nm);
    snprintf(id, sizeof id, "br-%s-%d-%s", bb_br_section_key(section), item, field);
    bb_date_field(sh, id, nm, iso, iso_cap, text, text_cap, bad, fld_err(sh, section, item, field));
}
static int small_btn(bb_shell *sh, const char *label, const char *icon, bool disabled, const char *why) {
    int hit = cui_button(sh->ui, label, .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = icon, .disabled = disabled,
                         .tooltip = disabled ? why : NULL);
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, label, disabled && why ? why : "", disabled ? CUI_A11Y_DISABLED : 0u);
    return hit && !disabled;
}
static void unavailable_btn(bb_shell *sh, const char *label_key, const char *why_key, const char *icon) {
    small_btn(sh, bb_t(sh, label_key), icon, true, bb_t(sh, why_key));
}
static uint32_t hex_rgb(const char *t, size_t n) {
    char b[8];
    if (n != 7) return 0;
    memcpy(b, t + 1, 6); b[6] = 0;
    return (uint32_t)strtoul(b, NULL, 16);
}

/* ------------------------------------------------------------------ section editors */
static void edit_profile(bb_shell *sh, bb_brand_profile *p) {
    fld(sh, BB_BR_PROFILE, -1, "summary", p->summary, sizeof p->summary, 1);
    fld(sh, BB_BR_PROFILE, -1, "tagline", p->tagline, sizeof p->tagline, 0);
    fld(sh, BB_BR_PROFILE, -1, "industry", p->industry, sizeof p->industry, 0);
    fld(sh, BB_BR_PROFILE, -1, "website", p->website, sizeof p->website, 0);
}
static void edit_goals(bb_shell *sh, bb_brand_profile *p) {
    cui_ctx *ui = sh->ui;
    int i, del = -1, up = -1, down = -1;
    for (i = 0; i < p->ngoals; i++) {
        char id[32], l[64];
        snprintf(id, sizeof id, "br-goal-card-%d", i);
        cui_push_id_int(ui, i);
        cui_column(ui, .gap = 6, .width = CUI_FILL, .pad = 10, .radius = 10, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .id = id) {
            cui_row(ui, .gap = 6, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                snprintf(l, sizeof l, "%s %d", bb_t(sh, "brand.goal"), i + 1);
                cui_text(ui, l, .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
                cui_spacer(ui);
                if (small_btn(sh, bb_t(sh, "brand.move_up"), CUI_ICON_ARROW_UP, i == 0, NULL)) up = i;
                if (small_btn(sh, bb_t(sh, "brand.move_down"), CUI_ICON_ARROW_DOWN, i == p->ngoals - 1, NULL)) down = i;
                if (small_btn(sh, bb_t(sh, "brand.remove"), CUI_ICON_TRASH_2, false, NULL)) del = i;
            }
            fld(sh, BB_BR_GOALS, i, "title", p->goals[i].title, sizeof p->goals[i].title, 0);
            cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_START) {   /* PRV-010: labels level when a hint shows */
                fld(sh, BB_BR_GOALS, i, "kpi", p->goals[i].kpi, sizeof p->goals[i].kpi, 0);
                fld(sh, BB_BR_GOALS, i, "target", p->goals[i].target, sizeof p->goals[i].target, 0);
                fld_date(sh, BB_BR_GOALS, i, "due", p->goals[i].due, sizeof p->goals[i].due, p->goals[i].due_text, sizeof p->goals[i].due_text,
                         &p->goals[i].due_bad);
            }
        }
        cui_pop_id(ui);
    }
    if (up >= 0) bb_brand_goal_move(p, up, -1);
    if (down >= 0) bb_brand_goal_move(p, down, +1);
    if (del >= 0) { memmove(&p->goals[del], &p->goals[del + 1], sizeof p->goals[0] * (size_t)(p->ngoals - del - 1)); p->ngoals--; }
    if (small_btn(sh, bb_t(sh, "brand.add_goal"), CUI_ICON_PLUS, p->ngoals >= BB_BR_GOALS_MAX, bb_t(sh, "brand.v.too_many")))
        memset(&p->goals[p->ngoals++], 0, sizeof p->goals[0]);
}
static void edit_audience(bb_shell *sh, bb_brand_profile *p) {
    cui_ctx *ui = sh->ui;
    int i, del = -1;
    for (i = 0; i < p->npersonas; i++) {
        char id[32], l[64];
        snprintf(id, sizeof id, "br-persona-card-%d", i);
        cui_push_id_int(ui, i);
        cui_column(ui, .gap = 6, .width = CUI_FILL, .pad = 10, .radius = 10, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .id = id) {
            cui_row(ui, .gap = 6, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                snprintf(l, sizeof l, "%s %d", bb_t(sh, "brand.persona"), i + 1);
                cui_text(ui, l, .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
                cui_spacer(ui);
                if (small_btn(sh, bb_t(sh, "brand.remove"), CUI_ICON_TRASH_2, false, NULL)) del = i;
            }
            fld(sh, BB_BR_AUDIENCE, i, "name", p->personas[i].name, sizeof p->personas[i].name, 0);
            fld(sh, BB_BR_AUDIENCE, i, "description", p->personas[i].description, sizeof p->personas[i].description, 1);
            fld(sh, BB_BR_AUDIENCE, i, "channel", p->personas[i].channel, sizeof p->personas[i].channel, 0);
            fld(sh, BB_BR_AUDIENCE, i, "objection", p->personas[i].objection, sizeof p->personas[i].objection, 1);
        }
        cui_pop_id(ui);
    }
    if (del >= 0) { memmove(&p->personas[del], &p->personas[del + 1], sizeof p->personas[0] * (size_t)(p->npersonas - del - 1)); p->npersonas--; }
    if (small_btn(sh, bb_t(sh, "brand.add_persona"), CUI_ICON_PLUS, p->npersonas >= BB_BR_PERSONAS_MAX, bb_t(sh, "brand.v.too_many")))
        memset(&p->personas[p->npersonas++], 0, sizeof p->personas[0]);
}
static void edit_voice(bb_shell *sh, bb_brand_profile *p) {
    fld(sh, BB_BR_VOICE, -1, "tone", p->tone, sizeof p->tone, 0);
    fld(sh, BB_BR_VOICE, -1, "traits", p->traits, sizeof p->traits, 0);
    fld(sh, BB_BR_VOICE, -1, "sample", p->sample, sizeof p->sample, 1);
    fld(sh, BB_BR_VOICE, -1, "prohibited", p->prohibited, sizeof p->prohibited, 1);
}
static void edit_visual(bb_shell *sh, bb_brand_profile *p) {
    fld(sh, BB_BR_VISUAL, -1, "colors", p->colors, sizeof p->colors, 0);
    fld(sh, BB_BR_VISUAL, -1, "font", p->font, sizeof p->font, 0);
    fld(sh, BB_BR_VISUAL, -1, "subtitle_preset", p->subtitle_preset, sizeof p->subtitle_preset, 0);
    fld(sh, BB_BR_VISUAL, -1, "logo_note", p->logo_note, sizeof p->logo_note, 0);
}
static void allocation_line(bb_shell *sh, const bb_brand_profile *p) {
    char l[160];
    int t = bb_brand_pillar_total(p);
    if (!p->npillars) return;
    snprintf(l, sizeof l, "%s %d%%", bb_t(sh, "brand.allocation_total"), t);
    if (bb_brand_allocation_warning(p)) {
        char w[240];
        snprintf(w, sizeof w, "%s \xC2\xB7 %s", l, bb_t(sh, "brand.allocation_warning"));
        bb_status_line(sh, "triangle-alert", BB_ROLE_WARNING, w);
    } else {
        char w[240];
        snprintf(w, sizeof w, "%s \xC2\xB7 %s", l, bb_t(sh, "brand.allocation_balanced"));
        bb_status_line(sh, "circle-check", BB_ROLE_SUCCESS, w);
    }
}
static void edit_pillars(bb_shell *sh, bb_brand_profile *p) {
    cui_ctx *ui = sh->ui;
    int i, del = -1;
    allocation_line(sh, p);
    for (i = 0; i < p->npillars; i++) {
        char id[32];
        snprintf(id, sizeof id, "br-pillar-row-%d", i);
        cui_push_id_int(ui, i);
        cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_END, .id = id) {
            cui_column(ui, .width = CUI_FILL) { fld(sh, BB_BR_PILLARS, i, "name", p->pillars[i].name, sizeof p->pillars[i].name, 0); }
            cui_column(ui, .width = CUI_PX(140)) { fld(sh, BB_BR_PILLARS, i, "weight", p->pillars[i].weight, sizeof p->pillars[i].weight, 0); }
            if (small_btn(sh, bb_t(sh, "brand.remove"), CUI_ICON_TRASH_2, false, NULL)) del = i;
        }
        cui_pop_id(ui);
    }
    if (del >= 0) { memmove(&p->pillars[del], &p->pillars[del + 1], sizeof p->pillars[0] * (size_t)(p->npillars - del - 1)); p->npillars--; }
    if (small_btn(sh, bb_t(sh, "brand.add_pillar"), CUI_ICON_PLUS, p->npillars >= BB_BR_PILLARS_MAX, bb_t(sh, "brand.v.too_many")))
        memset(&p->pillars[p->npillars++], 0, sizeof p->pillars[0]);
    bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "brand.pillar_role_unavailable"));
}
static void edit_offers(bb_shell *sh, bb_brand_profile *p) {
    cui_ctx *ui = sh->ui;
    static const char *const kinds[] = { "product", "service", "offer" };
    int i, del = -1;
    for (i = 0; i < p->nproducts; i++) {
        char id[32], l[64];
        const char *items[3];
        int k, sel = 0;
        snprintf(id, sizeof id, "br-offer-card-%d", i);
        cui_push_id_int(ui, i);
        for (k = 0; k < 3; k++) {
            char key[48];
            snprintf(key, sizeof key, "brand.kind.%s", kinds[k]);
            items[k] = bb_t(sh, key);
            if (!strcmp(p->products[i].kind, kinds[k])) sel = k;
        }
        cui_column(ui, .gap = 6, .width = CUI_FILL, .pad = 10, .radius = 10, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .id = id) {
            cui_row(ui, .gap = 6, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                char sid[40];
                snprintf(l, sizeof l, "%s %d", bb_t(sh, "brand.offer"), i + 1);
                cui_text(ui, l, .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
                snprintf(sid, sizeof sid, "br-offer-kind-%d", i);
                cui_segmented(ui, sid, items, 3, &sel, .size = CUI_SIZE_SM);
                bbf_strlcpy(p->products[i].kind, kinds[sel], sizeof p->products[i].kind);
                cui_spacer(ui);
                if (small_btn(sh, bb_t(sh, "brand.remove"), CUI_ICON_TRASH_2, false, NULL)) del = i;
            }
            fld(sh, BB_BR_OFFERS, i, "name", p->products[i].name, sizeof p->products[i].name, 0);
            fld(sh, BB_BR_OFFERS, i, "description", p->products[i].description, sizeof p->products[i].description, 1);
            cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_START) {
                fld(sh, BB_BR_OFFERS, i, "price", p->products[i].price, sizeof p->products[i].price, 0);
                fld_date(sh, BB_BR_OFFERS, i, "valid_until", p->products[i].valid_until, sizeof p->products[i].valid_until,
                         p->products[i].valid_text, sizeof p->products[i].valid_text, &p->products[i].valid_bad);
            }
            fld(sh, BB_BR_OFFERS, i, "cta", p->products[i].cta, sizeof p->products[i].cta, 0);
        }
        cui_pop_id(ui);
    }
    if (del >= 0) { memmove(&p->products[del], &p->products[del + 1], sizeof p->products[0] * (size_t)(p->nproducts - del - 1)); p->nproducts--; }
    if (small_btn(sh, bb_t(sh, "brand.add_offer"), CUI_ICON_PLUS, p->nproducts >= BB_BR_PRODUCTS_MAX, bb_t(sh, "brand.v.too_many"))) {
        memset(&p->products[p->nproducts], 0, sizeof p->products[0]);
        bbf_strlcpy(p->products[p->nproducts++].kind, "product", sizeof p->products[0].kind);
    }
}
static void edit_constraints(bb_shell *sh, bb_brand_profile *p) {
    cui_ctx *ui = sh->ui;
    static const char *const cur[] = { "IRT", "IRR", "USD", "EUR" };
    static const char *const per[] = { "week", "month", "quarter", "year" };
    const char *pi[4];
    int k, sc = 0, sp = 1;
    cui_row(ui, .gap = 8, .width = CUI_FILL) {
        fld(sh, BB_BR_CONSTRAINTS, -1, "filming_hours_max", p->filming_hours_max, sizeof p->filming_hours_max, 0);
        fld(sh, BB_BR_CONSTRAINTS, -1, "travel_days_max", p->travel_days_max, sizeof p->travel_days_max, 0);
    }
    fld(sh, BB_BR_CONSTRAINTS, -1, "blocked_dates", p->blocked_dates, sizeof p->blocked_dates, 1);
    for (k = 0; k < 4; k++) {
        char key[48];
        snprintf(key, sizeof key, "brand.period.%s", per[k]);
        pi[k] = bb_t(sh, key);
        if (!strcmp(p->budget_currency, cur[k])) sc = k;
        if (!strcmp(p->budget_period, per[k])) sp = k;
    }
    cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_END) {
        cui_column(ui, .width = CUI_FILL) { fld(sh, BB_BR_CONSTRAINTS, -1, "budget_amount", p->budget_amount, sizeof p->budget_amount, 0); }
        cui_select(ui, "br-budget-currency", cur, 4, &sc, .label = bb_t(sh, "brand.f.constraints.budget_currency"), .width = CUI_PX(120));
        bb_a11y(sh, 0, CUI_A11Y_COMBOBOX, bb_t(sh, "brand.f.constraints.budget_currency"), cur[sc], 0u);
        cui_select(ui, "br-budget-period", pi, 4, &sp, .label = bb_t(sh, "brand.f.constraints.budget_period"), .width = CUI_PX(140));
        bb_a11y(sh, 0, CUI_A11Y_COMBOBOX, bb_t(sh, "brand.f.constraints.budget_period"), pi[sp], 0u);
    }
    bbf_strlcpy(p->budget_currency, cur[sc], sizeof p->budget_currency);
    bbf_strlcpy(p->budget_period, per[sp], sizeof p->budget_period);
    fld(sh, BB_BR_CONSTRAINTS, -1, "notes", p->notes, sizeof p->notes, 1);
}
static void section_editor(bb_shell *sh, int sec, bb_brand_profile *p) {
    switch (sec) {
    case BB_BR_PROFILE: edit_profile(sh, p); break;
    case BB_BR_AUDIENCE: edit_audience(sh, p); break;
    case BB_BR_GOALS: edit_goals(sh, p); break;
    case BB_BR_VOICE: edit_voice(sh, p); break;
    case BB_BR_VISUAL: edit_visual(sh, p); break;
    case BB_BR_PILLARS: edit_pillars(sh, p); break;
    case BB_BR_OFFERS: edit_offers(sh, p); break;
    case BB_BR_CONSTRAINTS: edit_constraints(sh, p); break;
    default: break;
    }
}

/* ------------------------------------------------------------------ read views (shared by the Overview and the tabs) */
static void view_goals(bb_shell *sh, const bb_brand_profile *p, int max) {
    cui_ctx *ui = sh->ui;
    int i;
    if (!p->ngoals) { cui_text(ui, bb_t(sh, "brand.empty.goals"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL); return; }
    for (i = 0; i < p->ngoals && i < max; i++) {
        const bb_br_goal *g = &p->goals[i];
        char n[16], l[BB_BR_NAME_BUF * 2 + 64], rid[32];
        snprintf(rid, sizeof rid, "br-goal-%d", i);
        cui_row(ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_START, .pad_y = 4, .id = rid) {
            snprintf(n, sizeof n, "%d", i + 1);
            cui_box(ui, .width = CUI_PX(24), .height = CUI_PX(24), .radius = 6, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .align = CUI_ALIGN_CENTER) {
                cui_text(ui, n, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
            }
            cui_column(ui, .gap = 2, .width = CUI_FILL) {
                cui_text(ui, g->title, .font = sh->f_medium, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL, .direction = CUI_DIRECTION_AUTO);
                if (g->kpi[0]) cui_text(ui, g->kpi, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL, .direction = CUI_DIRECTION_AUTO);
                if (g->target[0] || g->due[0]) cui_row(ui, .gap = 6, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                    if (g->target[0]) {
                        bb_brand_labelled_text(bb_t(sh, "brand.target"), " ", g->target, l, sizeof l);
                        cui_text(ui, l, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
                    }
                    if (g->target[0] && g->due[0]) cui_text(ui, "\xC2\xB7", .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
                    if (g->due[0]) {
                        char d[64];
                        bb_brand_date_text(sh, g->due, d, sizeof d);   /* D-B2: localized display date */
                        cui_text(ui, d, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
                    }
                }
            }
        }
        bb_a11y(sh, cui_make_id(ui, rid), CUI_A11Y_LIST_ITEM, g->title, n, 0u);
    }
}
static void view_personas(bb_shell *sh, const bb_brand_profile *p, int max) {
    cui_ctx *ui = sh->ui;
    int i;
    if (!p->npersonas) { cui_text(ui, bb_t(sh, "brand.empty.audience"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL); return; }
    for (i = 0; i < p->npersonas && i < max; i++) {
        const bb_br_persona *q = &p->personas[i];
        char rid[32], obj[BB_BR_TEXT_BUF + 64];
        snprintf(rid, sizeof rid, "br-persona-%d", i);
        cui_row(ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_START, .pad_y = 4, .id = rid) {
            cui_column(ui, .gap = 2, .width = CUI_FILL) {
                cui_text(ui, q->name, .font = sh->f_medium, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL, .direction = CUI_DIRECTION_AUTO);
                if (q->description[0]) cui_text(ui, q->description, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL, .direction = CUI_DIRECTION_AUTO);
                if (q->objection[0]) {
                    bb_brand_labelled_text(bb_t(sh, "brand.f.audience.objection"), ": ", q->objection, obj, sizeof obj);
                    cui_text(ui, obj, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
                }
            }
            if (q->channel[0]) cui_badge(ui, q->channel, .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM);
        }
        bb_a11y(sh, cui_make_id(ui, rid), CUI_A11Y_LIST_ITEM, q->name, q->channel, 0u);
    }
}
static void view_pillars(bb_shell *sh, const bb_brand_profile *p, int usage_ok) {
    cui_ctx *ui = sh->ui;
    bb_br_view *v = BV();
    int i;
    if (!p->npillars) { cui_text(ui, bb_t(sh, "brand.empty.pillars"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL); return; }
    for (i = 0; i < p->npillars; i++) {
        const bb_br_pillar *q = &p->pillars[i];
        char rid[32], l[160];
        int target = bb_brand_pillar_weight(q);
        int plan = usage_ok && v->usage_assigned > 0 ? (v->usage[i] * 100 + v->usage_assigned / 2) / v->usage_assigned : -1;
        snprintf(rid, sizeof rid, "br-pillar-%d", i);
        cui_column(ui, .gap = 4, .width = CUI_FILL, .pad_y = 4, .id = rid) {
            cui_text(ui, q->name, .font = sh->f_medium, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL, .direction = CUI_DIRECTION_AUTO);
            cui_progress(ui, (float)target / 100.0f, .tone = CUI_TONE_NEUTRAL, .width = CUI_FILL, .height = 5);
            if (plan >= 0) snprintf(l, sizeof l, "%s %d%% \xC2\xB7 %s %d%%", bb_t(sh, "brand.plan"), plan, bb_t(sh, "brand.target"), target);
            else snprintf(l, sizeof l, "%s %d%%", bb_t(sh, "brand.target"), target);
            cui_text(ui, l, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
        }
        bb_a11y(sh, cui_make_id(ui, rid), CUI_A11Y_LIST_ITEM, q->name, l, 0u);
    }
}
static void view_products(bb_shell *sh, const bb_brand_profile *p, int max) {
    cui_ctx *ui = sh->ui;
    char td[16];
    int i;
    today(td);
    if (!p->nproducts) { cui_text(ui, bb_t(sh, "brand.empty.offers"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL); return; }
    for (i = 0; i < p->nproducts && i < max; i++) {
        const bb_br_product *q = &p->products[i];
        char rid[32], kk[48], l[BB_BR_NAME_BUF * 2 + 96];
        snprintf(rid, sizeof rid, "br-offer-%d", i);
        snprintf(kk, sizeof kk, "brand.kind.%.12s", q->kind);
        cui_row(ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_START, .pad_y = 4, .id = rid) {
            cui_column(ui, .gap = 2, .width = CUI_FILL) {
                cui_text(ui, q->name, .font = sh->f_medium, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL, .direction = CUI_DIRECTION_AUTO);
                snprintf(l, sizeof l, "%s%s%s%s%s", bb_t(sh, kk), q->price[0] ? " \xC2\xB7 " : "", q->price, q->cta[0] ? " \xC2\xB7 " : "", q->cta);
                cui_text(ui, l, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
            }
            if (bb_brand_price_expired(q, td)) cui_badge(ui, bb_t(sh, "brand.price_expired"), .tone = CUI_TONE_DANGER, .size = CUI_SIZE_SM);
            else if (q->valid_until[0]) {
                char b[128], d[64];
                bb_brand_date_text(sh, q->valid_until, d, sizeof d);   /* D-B1 / D-B2: one localized price-validity badge */
                snprintf(b, sizeof b, "%s %s", bb_t(sh, "brand.valid_until"), d);
                cui_badge(ui, b, .tone = CUI_TONE_WARNING, .size = CUI_SIZE_SM);
            }
        }
        bb_a11y(sh, cui_make_id(ui, rid), CUI_A11Y_LIST_ITEM, q->name, bb_brand_price_expired(q, td) ? bb_t(sh, "brand.price_expired") : q->price, 0u);
    }
}
static void view_voice(bb_shell *sh, const bb_brand_profile *p) {
    cui_ctx *ui = sh->ui;
    if (!p->tone[0] && !p->traits[0] && !p->sample[0] && !p->prohibited[0]) {
        cui_text(ui, bb_t(sh, "brand.empty.voice"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
        return;
    }
    if (p->traits[0]) {
        cui_row(ui, .gap = 6, .wrap = true, .width = CUI_FILL) {
            const char *s = p->traits;
            while (*s) {
                char tok[BB_BR_NAME_BUF];
                size_t n = 0;
                while (*s == ' ' || *s == ',') s++;
                while (s[n] && s[n] != ',' && n < sizeof tok - 1) { tok[n] = s[n]; n++; }
                tok[n] = 0;
                s += n;
                while (n && tok[n - 1] == ' ') tok[--n] = 0;
                if (n) cui_badge(ui, tok, .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM);
            }
        }
    }
    if (p->tone[0]) cui_text(ui, p->tone, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL, .direction = CUI_DIRECTION_AUTO);
    if (p->sample[0]) cui_text(ui, p->sample, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL, .direction = CUI_DIRECTION_AUTO);
    if (p->prohibited[0]) {
        char l[BB_BR_TEXT_BUF + 64];
        bb_brand_labelled_text(bb_t(sh, "brand.f.voice.prohibited"), ": ", p->prohibited, l, sizeof l);
        bb_status_line(sh, "circle-x", BB_ROLE_TEXT_MUTED, l);
    }
}
static void view_visual(bb_shell *sh, const bb_brand_profile *p) {
    cui_ctx *ui = sh->ui;
    if (!p->colors[0] && !p->font[0] && !p->subtitle_preset[0] && !p->logo_note[0]) {
        cui_text(ui, bb_t(sh, "brand.empty.visual"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
        return;
    }
    if (p->colors[0]) {
        cui_row(ui, .gap = 6, .wrap = true, .width = CUI_FILL, .id = "br-swatches") {
            const char *s = p->colors;
            while (*s) {
                size_t n = 0;
                while (*s == ' ' || *s == ',') s++;
                while (s[n] && s[n] != ',' && s[n] != ' ') n++;
                if (n == 7) cui_box(ui, .width = CUI_PX(30), .height = CUI_PX(30), .radius = 7, .bg = bb_rgb(hex_rgb(s, n)), .border = 1,
                                    .border_color = bb_c(sh, BB_ROLE_BORDER)) {}
                s += n;
            }
        }
        bb_a11y(sh, cui_make_id(ui, "br-swatches"), CUI_A11Y_TEXT, bb_t(sh, "brand.f.visual.colors"), p->colors, 0u);
    }
    if (p->font[0]) label_value(sh, bb_t(sh, "brand.f.visual.font"), p->font);
    if (p->subtitle_preset[0]) label_value(sh, bb_t(sh, "brand.f.visual.subtitle_preset"), p->subtitle_preset);
    if (p->logo_note[0]) label_value(sh, bb_t(sh, "brand.f.visual.logo_note"), p->logo_note);
}
static void view_constraints(bb_shell *sh, const bb_brand_profile *p) {
    cui_ctx *ui = sh->ui;
    char l[160];
    int any = 0;
    if (p->filming_hours_max[0]) { snprintf(l, sizeof l, "%s %s", p->filming_hours_max, bb_t(sh, "brand.unit.hours")); label_value(sh, bb_t(sh, "brand.f.constraints.filming_hours_max"), l); any = 1; }
    if (p->travel_days_max[0]) { snprintf(l, sizeof l, "%s %s", p->travel_days_max, bb_t(sh, "brand.unit.days")); label_value(sh, bb_t(sh, "brand.f.constraints.travel_days_max"), l); any = 1; }
    if (p->blocked_dates[0]) { label_value(sh, bb_t(sh, "brand.f.constraints.blocked_dates"), p->blocked_dates); any = 1; }
    if (p->budget_amount[0]) {
        char pk[48];
        snprintf(pk, sizeof pk, "brand.period.%.10s", p->budget_period);
        {
            char g[48];
            size_t n = strlen(p->budget_amount), k, o = 0;
            for (k = 0; k < n && o + 2 < sizeof g; k++) {
                if (k && (n - k) % 3 == 0) g[o++] = ',';
                g[o++] = p->budget_amount[k];
            }
            g[o] = 0;
            snprintf(l, sizeof l, "%s %s / %s", g, p->budget_currency, bb_t(sh, pk));
        }
        label_value(sh, bb_t(sh, "brand.f.constraints.budget_amount"), l);
        any = 1;
    }
    if (p->notes[0]) { label_value(sh, bb_t(sh, "brand.f.constraints.notes"), p->notes); any = 1; }
    if (!any) cui_text(ui, bb_t(sh, "brand.empty.constraints"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
}
static void view_profile(bb_shell *sh, const bb_brand_profile *p) {
    bb_br_view *v = BV();
    char loc[64];
    snprintf(loc, sizeof loc, "%s", !strcmp(v->info.locale, "fa") ? bb_t(sh, "brand.locale.fa") : bb_t(sh, "brand.locale.en"));
    {
        char nm[BB_BR_NAME_BUF + 64];
        br_name(sh, v->info.name, nm, sizeof nm);
        label_value(sh, bb_t(sh, "brand.name"), nm);
    }
    label_value(sh, bb_t(sh, "brand.locale"), loc);
    label_value(sh, bb_t(sh, "brand.f.profile.summary"), p->summary);
    label_value(sh, bb_t(sh, "brand.f.profile.tagline"), p->tagline);
    label_value(sh, bb_t(sh, "brand.f.profile.industry"), p->industry);
    label_value(sh, bb_t(sh, "brand.f.profile.website"), p->website);
}
static void section_view(bb_shell *sh, int sec, const bb_brand_profile *p) {
    switch (sec) {
    case BB_BR_PROFILE: view_profile(sh, p); break;
    case BB_BR_AUDIENCE: view_personas(sh, p, BB_BR_PERSONAS_MAX); break;
    case BB_BR_GOALS: view_goals(sh, p, BB_BR_GOALS_MAX); break;
    case BB_BR_VOICE: view_voice(sh, p); break;
    case BB_BR_VISUAL: view_visual(sh, p); break;
    case BB_BR_PILLARS: allocation_line(sh, p); view_pillars(sh, p, BV()->usage_rc == BBF_OK); break;
    case BB_BR_OFFERS: view_products(sh, p, BB_BR_PRODUCTS_MAX); break;
    case BB_BR_CONSTRAINTS: view_constraints(sh, p); break;
    default: break;
    }
}

/* the save / cancel row and messages of the section being edited */
static void edit_footer(bb_shell *sh, const bb_content_service *s, int onboarding) {
    cui_ctx *ui = sh->ui;
    bb_br_view *v = BV();
    if (v->msg[0]) bb_status_line(sh, v->save_rc == BBF_OK ? "circle-check" : "circle-x", v->save_rc == BBF_OK ? BB_ROLE_SUCCESS : BB_ROLE_ERROR, v->msg);
    if (onboarding) return;
    cui_row(ui, .gap = 8, .wrap = true) {
        if (cui_button(ui, bb_t(sh, "brand.save_revision"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM, .icon = CUI_ICON_SAVE, .shortcut = "Ctrl S"))
            save_section(sh, s);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "brand.save_revision"), "", 0u);
        if (cui_button(ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) { end_edit(); v->msg[0] = 0; }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "common.cancel"), "", 0u);
        if (v->save_rc == BBF_E_CONFLICT || v->save_rc == BBF_E_STATE) {
            if (cui_button(ui, bb_t(sh, "cnt.discard_reload"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_ROTATE_CCW)) {
                end_edit(); v->msg[0] = 0; v->save_rc = 0; load(s);
            }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.discard_reload"), "", 0u);
        }
    }
    if (cui_shortcut(ui, CUI_MOD_PRIMARY, CUI_KEY_S)) save_section(sh, s);
}

static const char *ro_reason(bb_shell *sh) {
    bb_br_view *v = BV();
    return v->read_only ? bb_t(sh, "brand.read_only") : NULL;
}

/* one section panel: title, Edit (or the editor), the read view */
static void section_panel(bb_shell *sh, const bb_content_service *s, int sec, const char *box_id, int max_items_overview) {
    cui_ctx *ui = sh->ui;
    bb_br_view *v = BV();
    char tk[48];
    snprintf(tk, sizeof tk, "brand.panel.%s", bb_br_section_key(sec));
    bb_panel_begin_id(sh, box_id, NULL, NULL);
    cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
        cui_text(ui, bb_t(sh, tk), .font = sh->f_semibold, .size = 16.5f, .color = bb_c(sh, BB_ROLE_TEXT));
        if (sec == BB_BR_PILLARS && bb_brand_allocation_warning(&v->cur) && v->editing != sec)
            cui_badge(ui, bb_t(sh, "brand.not_100"), .tone = CUI_TONE_WARNING, .size = CUI_SIZE_SM);
        cui_spacer(ui);
        if (v->editing != sec) {
            bool dis = !can_edit(v) || v->cur.unfit[sec] || (v->editing >= 0);
            const char *why = v->cur.unfit[sec] ? bb_t(sh, bb_brand_unfit_key(v->cur.unfit_why[sec])) : v->editing >= 0 ? bb_t(sh, "brand.finish_other") : ro_reason(sh);
            char nm[160];
            snprintf(nm, sizeof nm, "%s %s", bb_t(sh, "cnt.edit"), bb_t(sh, tk));
            char lb[96];
            snprintf(lb, sizeof lb, "%s##br-edit-%s", bb_t(sh, "cnt.edit"), bb_br_section_key(sec));
            if (cui_button(ui, lb, .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon = CUI_ICON_PENCIL, .disabled = dis, .tooltip = dis ? why : NULL)
                && !dis) {
                begin_edit(sec);
                if (max_items_overview) v->tab = sec + 1;
            }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, dis && why ? why : "", dis ? CUI_A11Y_DISABLED : 0u);
        }
    }
    if (v->cur.unfit[sec]) bb_status_line(sh, "triangle-alert", BB_ROLE_WARNING, bb_t(sh, bb_brand_unfit_key(v->cur.unfit_why[sec])));
    if (v->editing == sec && !max_items_overview) {
        bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "brand.editing_note"));   /* PRV-009: the active edit is stated */
        section_editor(sh, sec, &v->draft);
        edit_footer(sh, s, 0);
    } else if (max_items_overview) {
        switch (sec) {
        case BB_BR_GOALS: view_goals(sh, &v->cur, max_items_overview); break;
        case BB_BR_AUDIENCE: view_personas(sh, &v->cur, max_items_overview); break;
        case BB_BR_OFFERS: view_products(sh, &v->cur, max_items_overview); break;
        case BB_BR_PILLARS:
            view_pillars(sh, &v->cur, v->usage_rc == BBF_OK);
            if (v->cur.npillars) {
                char l[64];
                cui_separator(ui);
                cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .id = "br-alloc-total") {
                    cui_text(ui, bb_t(sh, "brand.allocation_total"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
                    cui_spacer(ui);
                    snprintf(l, sizeof l, "%d%%", bb_brand_pillar_total(&v->cur));
                    cui_text(ui, l, .font = sh->f_semibold, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
                    cui_badge(ui, bb_t(sh, bb_brand_allocation_warning(&v->cur) ? "brand.not_100" : "brand.allocation_balanced"),
                              .tone = bb_brand_allocation_warning(&v->cur) ? CUI_TONE_WARNING : CUI_TONE_SUCCESS, .size = CUI_SIZE_SM);
                }
                {
                    char av[160];
                    snprintf(av, sizeof av, "%s \xC2\xB7 %s", l, bb_t(sh, bb_brand_allocation_warning(&v->cur) ? "brand.not_100" : "brand.allocation_balanced"));
                    bb_a11y(sh, cui_make_id(ui, "br-alloc-total"), CUI_A11Y_STATUS, bb_t(sh, "brand.allocation_total"), av, 0u);
                }
            }
            break;
        default: section_view(sh, sec, &v->cur);
        }
    } else section_view(sh, sec, &v->cur);
    bb_panel_end(sh);
}

static void history_panel(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    bb_br_view *v = BV();
    int i;
    bb_panel_begin_id(sh, "br-history", bb_t(sh, "brand.history"), "history");
    if (v->hist_rc != BBF_OK) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, "cnt.history_failed"));
    else if (!v->nhist) cui_text(ui, bb_t(sh, "cnt.history_none"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
    for (i = v->nhist - 1; i >= 0; i--) {
        char a[48], b[400], rid[32];
        size_t o = 0;
        const char *c = v->hist[i].changed;
        snprintf(rid, sizeof rid, "br-h-%lld", v->hist[i].rev);
        snprintf(a, sizeof a, "r%lld", v->hist[i].rev);
        b[0] = 0;
        while (c && *c && o + 2 < sizeof b) {   /* "/goals,/pillars" -> localised section names */
            char tok[48], key[80];
            size_t n = 0;
            while (*c == ' ' || *c == ',' || *c == '/') c++;
            while (c[n] && c[n] != ',' && n < sizeof tok - 1) { tok[n] = c[n]; n++; }
            tok[n] = 0;
            c += n;
            if (!n) break;
            snprintf(key, sizeof key, "brand.member.%s", tok);
            o += (size_t)snprintf(b + o, sizeof b - o, "%s%s", o ? ", " : "", strcmp(bb_t(sh, key), key) ? bb_t(sh, key) : tok);
        }
        cui_row(ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_START, .id = rid) {
            cui_text(ui, a, .font = CUI_FONT_MONO, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_PX(44), .direction = CUI_DIRECTION_LTR);
            cui_text(ui, b[0] ? b : bb_t(sh, "brand.created"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
            if (v->hist[i].on_head) cui_badge(ui, bb_t(sh, "cnt.current_rev"), .tone = CUI_TONE_SUCCESS, .size = CUI_SIZE_SM);
        }
        bb_a11y(sh, cui_make_id(ui, rid), CUI_A11Y_LIST_ITEM, a, b, 0u);
    }
    if (v->hist_total > v->nhist) {
        char l[96];
        snprintf(l, sizeof l, "%d %s", v->hist_total - v->nhist, bb_t(sh, "cnt.history_older"));
        cui_text(ui, l, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
    }
    bb_panel_end(sh);
}

static int ensure(bb_shell *sh, const bb_content_service *s) {
    bb_br_view *v = BV();
    scope_check(s);
    if (!v->loaded || v->frame + 1 < sh->frame_count) {
        if (v->editing < 0) load(s);
        else if (!v->loaded) load(s);
    }
    v->frame = sh->frame_count;
    return v->rc == BBF_OK;
}

static void unavailable(bb_shell *sh, const bb_content_service *s) {
    cui_ctx *ui = sh->ui;
    bb_panel_begin_id(sh, "br-unavailable", bb_t(sh, "brand.unavailable_title"), "database");
    bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, s->reason_key ? s->reason_key : "cnt.no_workspace"));
    if (cui_button(ui, bb_t(sh, "cnt.choose_workspace"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
        bbf_error e;
        bb_router_navigate_id(&sh->st->router, "AUTH-03", NULL, 0, &e);
    }
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.choose_workspace"), "", 0u);
    bb_panel_end(sh);
}

/* ------------------------------------------------------------------ BRAND-01 */
void bb_view_brand(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    const bb_content_service *s = bb_content_svc();
    bb_br_view *v = BV();
    const char *tabs[BB_BR_SECTIONS + 1];
    char tk[BB_BR_SECTIONS + 1][48];
    int i, before;
    float pw;
    if (!s->available) { unavailable(sh, s); return; }
    if (!ensure(sh, s)) {
        bb_panel_begin_id(sh, "br-failed", bb_t(sh, "brand.unavailable_title"), "circle-alert");
        bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, err_key(v->rc)));
        if (cui_button(ui, bb_t(sh, "common.retry"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) load(s);
        bb_panel_end(sh);
        return;
    }
    pw = page_w(sh);
    for (i = 0; i <= BB_BR_SECTIONS; i++) {
        snprintf(tk[i], sizeof tk[i], "brand.tab.%s", i ? bb_br_section_key(i - 1) : "overview");
        tabs[i] = bb_t(sh, tk[i]);
    }
    before = v->tab;
    cui_tabs(ui, "br-tabs", tabs, BB_BR_SECTIONS + 1, &v->tab, .variant = CUI_TABS_UNDERLINE);
    if (v->tab != before && v->editing >= 0 && v->editing != v->tab - 1) {   /* PRV-009: ask, never a silent dead tab */
        int target = v->tab;
        v->tab = before;
        if (leave_request(LEAVE_TAB, target)) v->tab = target;
    }
    if (v->read_only) bb_status_line(sh, "lock", BB_ROLE_WARNING, bb_t(sh, "brand.read_only"));
    if (!v->cur.present && v->editing < 0) {
        bb_panel_begin_id(sh, "br-empty", bb_t(sh, "brand.empty_title"), "sparkles");
        cui_text(ui, bb_t(sh, "brand.empty_body"), .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        cui_row(ui, .gap = 8, .wrap = true) {
            if (small_btn(sh, bb_t(sh, "brand.start_onboarding"), CUI_ICON_ARROW_RIGHT, !can_edit(v), ro_reason(sh))) {
                bbf_error e;
                v->step = 0;
                bb_router_navigate_id(&sh->st->router, "AUTH-04", NULL, 0, &e);
            }
        }
        bb_panel_end(sh);
    }
    if (v->show_history) history_panel(sh);
    if (v->tab == TAB_OVERVIEW) {
        /* three columns at the standard size; two from 1240 px; one below 1240 px (SCREEN_SPECIFICATIONS BRAND-01) */
        int ncol = (float)sh->width >= 1440.0f ? 3 : (float)sh->width >= 1240.0f ? 2 : 1;
        float colw = (pw - 16.0f * (float)(ncol - 1)) / (float)ncol;
        cui_box(ui, .dir = ncol == 1 ? CUI_COLUMN : CUI_ROW, .width = CUI_FILL, .gap = 16, .align = CUI_ALIGN_START, .id = "br-overview") {
            cui_column(ui, .width = CUI_FILL, .max_width = colw, .gap = 16) {
                section_panel(sh, s, BB_BR_GOALS, "br-p-goals", 3);
                bb_panel_begin_id(sh, "br-kpi-note", NULL, NULL);
                bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "brand.kpi_note"));
                bb_panel_end(sh);
                section_panel(sh, s, BB_BR_AUDIENCE, "br-p-audience", 2);
                if (ncol == 2) section_panel(sh, s, BB_BR_VOICE, "br-p-voice", 1);
            }
            cui_column(ui, .width = CUI_FILL, .max_width = colw, .gap = 16) {
                section_panel(sh, s, BB_BR_PILLARS, "br-p-pillars", 24);
                section_panel(sh, s, BB_BR_OFFERS, "br-p-offers", 3);
                if (ncol == 2) {
                    section_panel(sh, s, BB_BR_VISUAL, "br-p-visual", 1);
                    section_panel(sh, s, BB_BR_CONSTRAINTS, "br-p-constraints", 1);
                }
            }
            if (ncol != 2) cui_column(ui, .width = CUI_FILL, .max_width = colw, .gap = 16) {
                section_panel(sh, s, BB_BR_VOICE, "br-p-voice", 1);
                section_panel(sh, s, BB_BR_VISUAL, "br-p-visual", 1);
                section_panel(sh, s, BB_BR_CONSTRAINTS, "br-p-constraints", 1);
            }
        }
    } else {
        int sec = v->tab - 1;
        cui_column(ui, .width = CUI_FILL, .max_width = pw > 900.0f ? 900.0f : pw, .gap = 16, .id = "br-section") {
            section_panel(sh, s, sec, "br-p-section", 0);
            if (sec == BB_BR_PROFILE) {
                bb_panel_begin_id(sh, "br-assist", bb_t(sh, "brand.website_assist"), "globe");
                bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "brand.website_assist_why"));
                unavailable_btn(sh, "brand.fetch_website", "brand.website_assist_why", CUI_ICON_GLOBE);
                bb_panel_end(sh);
            }
        }
    }
    if (v->msg[0] && v->editing < 0) bb_status_line(sh, v->save_rc == BBF_OK ? "circle-check" : "circle-x", v->save_rc == BBF_OK ? BB_ROLE_SUCCESS : BB_ROLE_ERROR, v->msg);
    leave_dialog(sh, s);
}

/* header: title = brand name; subtitle = strategy line + revision */
int bb_brand_header(bb_shell *sh, int screen, char *title, size_t tcap, char *sub, size_t scap) {
    const bb_content_service *s = bb_content_svc();
    bb_br_view *v = BV();
    if (screen != bb_router_find_id("BRAND-01") || !s->available) return 0;
    if (!ensure(sh, s)) return 0;
    if (v->info.ok) br_name(sh, v->info.name, title, tcap);   /* S-02: stored name or "Untitled brand", never the id */
    if (v->cur.present) snprintf(sub, scap, "%s \xC2\xB7 %s r%lld%s", bb_t(sh, "brand.sub"), bb_t(sh, "cnt.revision"), v->cur.rev,
                                 v->cur.pending_ops > 0 ? bb_t(sh, "brand.sub_pending") : "");
    else snprintf(sub, scap, "%s \xC2\xB7 %s", bb_t(sh, "brand.sub"), bb_t(sh, "brand.not_saved"));
    return 1;
}
void bb_brand_header_actions(bb_shell *sh, int screen) {
    bb_br_view *v = BV();
    const bb_content_service *s = bb_content_svc();
    if (screen != bb_router_find_id("BRAND-01") || !s->available || v->rc != BBF_OK) return;
    if ((float)sh->width < 1440.0f) {   /* compact header: icon buttons with their names as tooltips */
        bb_icon_btn(sh, "br-hdr-agent", CUI_ICON_SPARKLES, bb_t(sh, "brand.agent_review"), NULL, true, false);
        if (bb_icon_btn(sh, "br-hdr-history", CUI_ICON_HISTORY, bb_t(sh, "brand.history"), NULL, !v->cur.present, v->show_history))
            v->show_history = !v->show_history;
    } else {
        unavailable_btn(sh, "brand.agent_review", "brand.agent_review_why", CUI_ICON_SPARKLES);
        if (cui_button(sh->ui, bb_t(sh, "brand.history"), .variant = CUI_BUTTON_GHOST, .icon = CUI_ICON_HISTORY, .disabled = !v->cur.present,
                       .tooltip = !v->cur.present ? bb_t(sh, "brand.not_saved") : NULL))
            v->show_history = !v->show_history;
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "brand.history"), "", !v->cur.present ? CUI_A11Y_DISABLED : 0u);
    }
    {
        int sec = v->tab > 0 ? v->tab - 1 : -1;
        bool dis = sec < 0 || !can_edit(v) || v->editing >= 0 || v->cur.unfit[sec];
        const char *why = sec < 0 ? bb_t(sh, "brand.pick_section") : v->editing >= 0 ? bb_t(sh, "brand.finish_other") : ro_reason(sh);
        char lb[96];
        snprintf(lb, sizeof lb, "%s##br-hdr-edit", bb_t(sh, "cnt.edit"));
        if (cui_button(sh->ui, lb, .variant = CUI_BUTTON_OUTLINE, .icon = CUI_ICON_PENCIL, .disabled = dis, .tooltip = dis ? why : NULL) && !dis)
            begin_edit(sec);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "brand.edit_section"), dis && why ? why : "", dis ? CUI_A11Y_DISABLED : 0u);
    }
}

/* ------------------------------------------------------------------ AUTH-04 manual onboarding */
static void ob_enter(int step) {
    bb_br_view *v = BV();
    if (step < 0) step = 0;
    if (step >= OB_STEPS) step = OB_STEPS - 1;
    v->step = step;
    end_edit();
    v->msg[0] = 0;
    v->save_rc = 0;
    if (k_steps[step].section >= 0 && k_steps[step].available) begin_edit(k_steps[step].section);
}

/* PRV-009: step navigation through the same decision (a changed draft is never dropped by Back / Skip / the rail) */
static void ob_go(int step) { if (leave_request(LEAVE_STEP, step)) ob_enter(step); }

void bb_view_onboarding(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    const bb_content_service *s = bb_content_svc();
    bb_br_view *v = BV();
    const ob_step *st;
    int i, narrow;
    float pw;
    if (!s->available) { unavailable(sh, s); return; }
    if (!ensure(sh, s)) {
        bb_panel_begin_id(sh, "br-failed", bb_t(sh, "brand.unavailable_title"), "circle-alert");
        bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, err_key(v->rc)));
        bb_panel_end(sh);
        return;
    }
    if (v->step < 0 || v->step >= OB_STEPS) v->step = 0;
    st = &k_steps[v->step];
    if (st->section >= 0 && st->available && v->editing != st->section && can_edit(v) && !v->cur.unfit[st->section]) begin_edit(st->section);
    pw = page_w(sh);
    narrow = (float)sh->width < 1200.0f;
    cui_box(ui, .dir = narrow ? CUI_COLUMN : CUI_ROW, .width = CUI_FILL, .gap = 16, .align = CUI_ALIGN_START, .id = "ob-page") {
        /* step rail (numbered dots below 1200 px) */
        cui_box(ui, .dir = narrow ? CUI_ROW : CUI_COLUMN, .width = narrow ? CUI_FILL : CUI_PX(230), .gap = 4, .wrap = narrow, .id = "ob-steps") {
            for (i = 0; i < OB_STEPS; i++) {
                char key[48], l[160], id[24];
                snprintf(key, sizeof key, "ob.step.%s", k_steps[i].key);
                snprintf(id, sizeof id, "ob-step-%d", i);
                if (narrow) snprintf(l, sizeof l, "%d", i + 1);
                else snprintf(l, sizeof l, "%d  %s%s", i + 1, bb_t(sh, key), k_steps[i].available ? "" : bb_t(sh, "ob.unavailable_suffix"));
                if (cui_button(ui, l, .variant = i == v->step ? CUI_BUTTON_SECONDARY : CUI_BUTTON_GHOST, .size = CUI_SIZE_SM,
                               .icon = v->ob_done[i] ? CUI_ICON_CHECK : NULL, .width = narrow ? CUI_FIT : CUI_FILL) && i != v->step)
                    ob_go(i);
                bb_a11y(sh, 0, CUI_A11Y_TAB, bb_t(sh, key), k_steps[i].available ? "" : bb_t(sh, "ob.unavailable"), i == v->step ? CUI_A11Y_SELECTED : 0u);
            }
        }
        cui_column(ui, .width = CUI_FILL, .max_width = narrow ? pw : pw - 230.0f - 360.0f - 32.0f, .gap = 16, .id = "ob-form") {
            char key[48];
            snprintf(key, sizeof key, "ob.step.%s", st->key);
            bb_panel_begin_id(sh, "ob-step", bb_t(sh, key), NULL);
            if (!strcmp(st->key, "website")) {
                bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "brand.website_assist_why"));
                unavailable_btn(sh, "brand.fetch_website", "brand.website_assist_why", CUI_ICON_GLOBE);
            } else if (!strcmp(st->key, "equipment")) {
                bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "ob.equipment_why"));
            } else if (!strcmp(st->key, "summary")) {
                int k;
                for (k = 0; k < BB_BR_SECTIONS; k++) {
                    char tk[48];
                    snprintf(tk, sizeof tk, "brand.panel.%s", bb_br_section_key(k));
                    cui_text(ui, bb_t(sh, tk), .font = sh->f_medium, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT));
                    section_view(sh, k, &v->cur);
                }
            } else if (v->editing == st->section) {
                section_editor(sh, st->section, &v->draft);
            } else {
                bb_status_line(sh, "lock", BB_ROLE_WARNING, v->cur.unfit[st->section] ? bb_t(sh, bb_brand_unfit_key(v->cur.unfit_why[st->section])) : bb_t(sh, "brand.read_only"));
                section_view(sh, st->section, &v->cur);
            }
            edit_footer(sh, s, 1);
            bb_panel_end(sh);
            cui_row(ui, .gap = 8, .wrap = true, .width = CUI_FILL, .id = "ob-nav") {
                if (small_btn(sh, bb_t(sh, "ob.back"), CUI_ICON_ARROW_LEFT, v->step == 0, NULL)) ob_go(v->step - 1);
                cui_spacer(ui);
                if (!strcmp(st->key, "summary")) {
                    if (cui_button(ui, bb_t(sh, "ob.finish"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_ARROW_RIGHT)) {
                        bbf_error e;
                        end_edit();
                        v->tab = TAB_OVERVIEW;
                        bb_router_navigate_id(&sh->st->router, "BRAND-01", NULL, 0, &e);
                    }
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ob.finish"), "", 0u);
                } else {
                    if (cui_button(ui, bb_t(sh, "ob.skip"), .variant = CUI_BUTTON_GHOST)) ob_go(v->step + 1);
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ob.skip"), "", 0u);
                    if (v->editing == st->section && st->section >= 0) {
                        if (cui_button(ui, bb_t(sh, "ob.save_continue"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_ARROW_RIGHT) &&
                            save_section(sh, s) == BBF_OK) {
                            v->ob_done[v->step] = 1;
                            ob_enter(v->step + 1);
                        }
                        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ob.save_continue"), "", 0u);
                    } else {
                        if (cui_button(ui, bb_t(sh, "ob.continue"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_ARROW_RIGHT)) ob_enter(v->step + 1);
                        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "ob.continue"), "", 0u);
                    }
                }
            }
        }
        /* profile so far */
        cui_column(ui, .width = narrow ? CUI_FILL : CUI_PX(360), .gap = 16, .id = "ob-side") {
            char l[96];
            bb_panel_begin_id(sh, "ob-so-far", bb_t(sh, "ob.so_far"), NULL);
            {
                char nm[BB_BR_NAME_BUF + 64];
                br_name(sh, v->info.name, nm, sizeof nm);
                label_value(sh, bb_t(sh, "brand.name"), nm);
            }
            label_value(sh, bb_t(sh, "brand.locale"), !strcmp(v->info.locale, "fa") ? bb_t(sh, "brand.locale.fa") : bb_t(sh, "brand.locale.en"));
            label_value(sh, bb_t(sh, "brand.f.profile.summary"), v->cur.summary);
            snprintf(l, sizeof l, "%d \xC2\xB7 %d \xC2\xB7 %d", v->cur.ngoals, v->cur.npersonas, v->cur.npillars);
            label_value(sh, bb_t(sh, "ob.counts"), l);
            if (v->cur.present) { snprintf(l, sizeof l, "r%lld", v->cur.rev); label_value(sh, bb_t(sh, "cnt.revision"), l); }
            bb_panel_end(sh);
            bb_panel_begin_id(sh, "ob-approval-note", NULL, NULL);
            bb_status_line(sh, "shield", BB_ROLE_TEXT_MUTED, bb_t(sh, "ob.local_note"));
            bb_panel_end(sh);
            if (small_btn(sh, bb_t(sh, "ob.save_exit"), CUI_ICON_SAVE, false, NULL)) {
                bbf_error e;
                if (v->editing < 0 || save_section(sh, s) == BBF_OK) {
                    end_edit();
                    bb_router_navigate_id(&sh->st->router, "BRAND-01", NULL, 0, &e);
                }
            }
        }
    }
    leave_dialog(sh, s);
}

/* tests */
unsigned bb_brand_saves(void) { return BV()->saves; }
unsigned bb_brand_refusals(void) { return BV()->refusals; }
int bb_brand_editing(void) { return BV()->editing; }
int bb_brand_read_only(void) { return BV()->read_only; }
int bb_brand_last_rc(void) { return BV()->save_rc; }
const char *bb_brand_message(void) { return BV()->msg; }
void bb_brand_set_tab(int tab) { BV()->tab = tab; }
int bb_brand_step(void) { return BV()->step; }
void bb_brand_set_step(int step) { ob_enter(step); }
void bb_brand_edit_now(int section) { begin_edit(section); }
void bb_brand_cancel_edit(void) { end_edit(); BV()->msg[0] = 0; BV()->save_rc = 0; }
bb_brand_profile *bb_brand_draft(void) { return &BV()->draft; }
const bb_brand_profile *bb_brand_current(void) { return &BV()->cur; }
int bb_brand_save_now(bb_shell *sh) { return save_section(sh, bb_content_svc()); }
void bb_brand_reload(void) { const bb_content_service *s = bb_content_svc(); if (s->available) { scope_check(s); load(s); } }
int bb_brand_leave_open(void) { return BV()->leave_open; }
int bb_brand_dirty(void) { return edit_dirty(); }
void bb_brand_leave_counts(unsigned out[4]) { out[0] = BV()->leave_asked; out[1] = BV()->leave_saved; out[2] = BV()->leave_discarded; out[3] = BV()->leave_stayed; }
int bb_brand_tab(void) { return BV()->tab; }
void bb_brand_reset_view(void) {
    bb_brand_free(&BV()->cur);
    bb_brand_free(&BV()->draft);
    g_bv_init = 0;
}
