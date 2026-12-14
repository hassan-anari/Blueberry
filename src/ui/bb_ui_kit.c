/* Shared product UI kit — see bb_ui_kit.h (owner: BB-UX02). Native CUI only, approved visual language:
 * neutral surfaces, 10–12 px card radius, 6–8 px control radius, beige accent only for selection / one primary. */
#include "bb_ui_kit.h"
#include <stdio.h>
#include <string.h>

static cui_tone tone_of(int t) {
    switch (t) {
    case BB_TONE_SUCCESS: return CUI_TONE_SUCCESS;
    case BB_TONE_WARNING: return CUI_TONE_WARNING;
    case BB_TONE_ERROR: return CUI_TONE_DANGER;
    case BB_TONE_INFO: return CUI_TONE_INFO;
    default: return CUI_TONE_NEUTRAL;
    }
}

/* ------------------------------------------------------------------ statuses and details */
const char *bb_status_sentence_s(bb_shell *sh, int code) {
    static char ring[8][320];
    static int k;
    char *b = ring[k++ & 7];
    bb_status_sentence(sh->st->locale, code, b, sizeof ring[0]);
    return b;
}

bool bb_details_begin(bb_shell *sh, const char *id, bool *open) {
    bool on;
    cui_push_id(sh->ui, id);
    on = cui_accordion_begin(sh->ui, bb_t(sh, "common.details"), open);
    if (!on) cui_pop_id(sh->ui);
    return on;
}
void bb_details_end(bb_shell *sh) {
    cui_accordion_end(sh->ui);
    cui_pop_id(sh->ui);
}
void bb_details_row(bb_shell *sh, const char *label, const char *value) {
    char iso[512];
    bb_fmt_path(value ? value : "", iso, sizeof iso);
    cui_push_id(sh->ui, label);
    cui_row(sh->ui, .width = CUI_FILL, .gap = 10, .align = CUI_ALIGN_CENTER) {
        cui_text(sh->ui, label, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_PX(120));
        cui_text(sh->ui, iso, .font = CUI_FONT_MONO, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY),
                 .width = CUI_FILL, .direction = CUI_DIRECTION_LTR);
        cui_copy_button(sh->ui, "copy", value ? value : "");
    }
    cui_pop_id(sh->ui);
}
void bb_details_status(bb_shell *sh, int code) {
    char raw[80];
    snprintf(raw, sizeof raw, "%s (%d)", bbf_status_name(code), code);
    bb_details_row(sh, bb_t(sh, "kit.error_code"), raw);
}

/* ------------------------------------------------------------------ capability notice */
static const char *notice_icon(int kind) {
    switch (kind) {
    case BB_NOTICE_LIMITATION: return CUI_ICON_INFO;
    case BB_NOTICE_OFFLINE: return CUI_ICON_CLOCK;
    case BB_NOTICE_PROBLEM: return CUI_ICON_CIRCLE_ALERT;
    default: return CUI_ICON_PACKAGE;
    }
}
static int notice_role(int kind) { return kind == BB_NOTICE_PROBLEM ? BB_ROLE_WARNING : BB_ROLE_TEXT_SECONDARY; }

bool bb_capability_notice(bb_shell *sh, const char *id, const bb_notice *n) {
    cui_ctx *ui = sh->ui;
    bool hit = false;
    static bool open_details[4];
    cui_id nid;
    if (!n) return false;
    cui_push_id(ui, id);
    /* BB-UX03 (L-1): the notice is its own accessible element. Its outer box carries the id "notice" (layout unchanged:
     * an id on an existing box adds no node), annotated with that id below. Before this, the annotation used id 0 ("the
     * previous component"), which renamed whatever control was drawn before the notice (DIR-03 header Save, SET-05
     * Export, the notice's own action button). */
    nid = cui_make_id(ui, "notice");
    if (n->compact) {
        cui_row(ui, .id = "notice", .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER) {
            cui_icon(ui, notice_icon(n->kind), 15, bb_c(sh, notice_role(n->kind)));
            cui_text(ui, n->title, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
            if (n->action) hit = cui_button(ui, n->action, .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = n->action_icon);
        }
        if (n->body) cui_text(ui, n->body, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
    } else {
        cui_column(ui, .id = "notice", .width = CUI_FILL, .pad = 14, .gap = 8, .radius = 10, .border = 1,
                   .border_color = bb_c(sh, BB_ROLE_BORDER), .bg = bb_c(sh, BB_ROLE_ELEVATED)) {
            cui_row(ui, .width = CUI_FILL, .gap = 10, .align = CUI_ALIGN_CENTER) {
                cui_icon(ui, notice_icon(n->kind), 18, bb_c(sh, notice_role(n->kind)));
                cui_text(ui, n->title, .font = sh->f_medium, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
            }
            if (n->body) cui_text(ui, n->body, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
            if (n->action) hit = cui_button(ui, n->action, .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = n->action_icon);
            if (n->status != BBF_OK) {
                bool *o = &open_details[(unsigned)(n->kind) & 3];
                if (bb_details_begin(sh, "notice-details", o)) { bb_details_status(sh, n->status); bb_details_end(sh); }
            }
        }
    }
    /* a notice with a control inside (action, Details) is a named group that keeps its controls reachable; a plain
     * notice is one text element: name = title, value = the sentence */
    bb_a11y(sh, nid, (n->action || (!n->compact && n->status != BBF_OK)) ? CUI_A11Y_GROUP : CUI_A11Y_TEXT, n->title,
            n->body ? n->body : "", 0);
    cui_pop_id(ui);
    return hit;
}

bool bb_region_unavailable(bb_shell *sh, const char *id, const char *title, const char *icon, const bb_notice *n,
                           float min_height) {
    bool hit;
    cui_id rid;
    cui_push_id(sh->ui, id);
    /* BB-UX03 (L-1, inspected): the region frame is its own named group (its title), so its notice is reported inside
     * the region it belongs to; nothing here annotates "the previous component" */
    rid = bb_panel_begin_id(sh, "region-frame", title, icon);
    cui_column(sh->ui, .width = CUI_FILL, .min_height = min_height, .justify = CUI_JUSTIFY_CENTER, .gap = 8) {
        bb_notice c = *n;
        c.compact = true;
        hit = bb_capability_notice(sh, "region", &c);
    }
    bb_panel_end(sh);
    bb_a11y(sh, rid, CUI_A11Y_GROUP, title ? title : "", "", 0);
    cui_pop_id(sh->ui);
    return hit;
}

/* ------------------------------------------------------------------ thumbnails */
static const char *thumb_glyph(int kind) {
    switch (kind) {
    case BB_THUMB_AUDIO: return CUI_ICON_AUDIO_LINES;
    case BB_THUMB_IMAGE: return CUI_ICON_IMAGE;
    case BB_THUMB_DOCUMENT: return CUI_ICON_FILE_TEXT;
    case BB_THUMB_CONTENT: return CUI_ICON_LAYOUT_DASHBOARD;
    case BB_THUMB_SCENE: return CUI_ICON_SPARKLES;
    case BB_THUMB_SUBTITLE: return CUI_ICON_FILE_TEXT;
    default: return CUI_ICON_VIDEO;
    }
}
static float aspect_h(int aspect, float w) {
    switch (aspect) {
    case BB_ASPECT_9_16: return w * 16.0f / 9.0f;
    case BB_ASPECT_1_1: return w;
    case BB_ASPECT_4_5: return w * 5.0f / 4.0f;
    default: return w * 9.0f / 16.0f;
    }
}

static int cp_back(const char *t, int k) { while (k > 0 && ((unsigned char)t[k] & 0xC0) == 0x80) k--; return k; }
void bb_fit_text(cui_ctx *ui, cui_font font, float size, const char *text, float maxw, char *out, size_t cap) {
    int n = text ? (int)strlen(text) : 0, tail = n, lo, hi, best = 0;
    const char *dot;
    if (!cap) return;
    out[0] = 0;
    if (!text) return;
    if (n < (int)cap && cui_measure_text(ui, font, size, text, n).width <= maxw) { memcpy(out, text, (size_t)n + 1); return; }
    dot = strrchr(text, '.');
    if (dot && dot != text && n - (int)(dot - text) <= 8) tail = (int)(dot - text);   /* keep ".mp4" visible */
    /* largest head (code point boundary) with head + "…" + text[tail..] within maxw and cap */
    lo = 0; hi = tail;
    while (lo <= hi) {
        int mid = cp_back(text, (lo + hi) / 2), len;
        char buf[1100];
        len = mid + 3 + (n - tail);
        if (len + 1 > (int)sizeof buf || len + 1 > (int)cap) { hi = mid - 1; continue; }
        memcpy(buf, text, (size_t)mid);
        memcpy(buf + mid, "\xE2\x80\xA6", 3);
        memcpy(buf + mid + 3, text + tail, (size_t)(n - tail));
        if (cui_measure_text(ui, font, size, buf, len).width <= maxw) { best = mid; lo = mid + 1; }
        else { if (mid == 0) break; hi = mid - 1; }
    }
    best = cp_back(text, best);
    if (best + 3 + (n - tail) + 1 > (int)cap) tail = n;   /* the extension alone does not fit cap: drop it */
    memcpy(out, text, (size_t)best);
    memcpy(out + best, "\xE2\x80\xA6", 3);
    memcpy(out + best + 3, text + tail, (size_t)(n - tail));
    out[best + 3 + (n - tail)] = 0;
}

bb_thumb_geom bb_thumb_frame_geom(const bb_thumb *t) {
    bb_thumb_geom g;
    float w = t->width > 0 ? t->width : 220.0f, fw = w - 16.0f, fh = aspect_h(t->aspect, fw);
    if (t->frame == BB_THUMB_FRAME_FULL_9_16 && t->aspect == BB_ASPECT_9_16) {
        g.box_w = fw;
        g.box_h = t->frame_height > 0 ? t->frame_height : fh;
        g.img_h = g.box_h;
        g.img_w = g.box_h * 9.0f / 16.0f;
        if (g.img_w > fw) { g.img_w = fw; g.img_h = fw * 16.0f / 9.0f; }   /* never wider than the tile: letterbox */
        return g;
    }
    if (fh > 1.2f * fw && t->aspect == BB_ASPECT_9_16) fh = fw * 1.2f;   /* portrait frames are cropped to keep rows even */
    g.box_w = g.img_w = fw;
    g.box_h = g.img_h = fh;
    return g;
}

/* poster or typed placeholder, and the duration, inside a frame of fw x fh */
static void thumb_frame(bb_shell *sh, const bb_thumb *t, float fw, float fh) {
    cui_ctx *ui = sh->ui;
    char key[40], dur[32];
    cui_box(ui, .dir = CUI_STACK, .width = CUI_PX(fw), .height = CUI_PX(fh), .radius = 8, .clip = true,
            .bg = bb_c(sh, BB_ROLE_ELEVATED)) {
        if (t->poster) cui_image(ui, t->poster, .width = CUI_PX(fw), .height = CUI_PX(fh), .radius = 8);
        else
            cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER, .gap = 4) {
                cui_icon(ui, thumb_glyph(t->kind), 26, bb_c(sh, BB_ROLE_TEXT_MUTED));
                snprintf(key, sizeof key, "kit.thumb.%d", t->kind);
                cui_text(ui, bb_t(sh, key), .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
            }
        if (t->duration_ms >= 0) {
            bb_fmt_duration(sh->st->locale, sh->st->digits, t->duration_ms, BB_DUR_CLOCK, dur, sizeof dur);
            cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_END, .justify = CUI_JUSTIFY_END, .pad = 6) {
                cui_box(ui, .pad_x = 6, .pad_y = 2, .radius = 6, .bg = bb_c(sh, BB_ROLE_BACKGROUND), .opacity = 0.85f)
                    cui_text(ui, dur, .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT), .tabular = true, .direction = CUI_DIRECTION_LTR);
            }
        }
    }
}

bool bb_thumb_tile(bb_shell *sh, const char *id, const bb_thumb *t) {
    cui_ctx *ui = sh->ui;
    float w = t->width > 0 ? t->width : 220.0f, fw = w - 16.0f;
    bb_thumb_geom g = bb_thumb_frame_geom(t);
    char title[600];
    bool clicked;
    cui_push_id(ui, id);
    clicked = cui_card_begin(ui, &(cui_card_opts){ .id = "tile", .width = CUI_PX(w), .pad = 8, .gap = 6, .hoverable = true,
                                                    .selected = t->selected });
    if (g.img_w == g.box_w && g.img_h == g.box_h) thumb_frame(sh, t, g.box_w, g.box_h);   /* default: unchanged layout */
    else   /* BB-UX03 FULL_9_16: the whole 9:16 frame centred in a fixed box (neutral letterbox) */
        cui_column(ui, .width = CUI_PX(g.box_w), .height = CUI_PX(g.box_h), .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER,
                   .radius = 8, .bg = bb_c(sh, BB_ROLE_SURFACE)) {
            thumb_frame(sh, t, g.img_w, g.img_h);
        }
    if (t->title_fit) {   /* PUB-F02: bounded inside the tile; the accessible name below keeps the full title */
        char fit[600];
        bb_fit_text(ui, sh->f_medium, 13, t->title ? t->title : "", fw, fit, sizeof fit);
        bb_fmt_user_name(fit, title, sizeof title);
        cui_text(ui, title, .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_PX(fw), .nowrap = true,
                 .direction = CUI_DIRECTION_AUTO);
    } else {
        bb_fmt_user_name(t->title ? t->title : "", title, sizeof title);
        cui_text(ui, title, .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_PX(fw),
                 .direction = CUI_DIRECTION_AUTO);
    }
    if (t->subtitle && *t->subtitle)
        cui_text(ui, t->subtitle, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_PX(fw), .nowrap = true);
    if (t->badge) cui_badge(ui, t->badge, .tone = tone_of(t->badge_tone), .size = CUI_SIZE_SM, .dot = true);
    cui_card_end(ui);
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, t->title ? t->title : "", t->subtitle ? t->subtitle : "", t->selected ? CUI_A11Y_SELECTED : 0);
    cui_pop_id(ui);
    return clicked;
}

void bb_thumb_grid_begin(bb_shell *sh, const char *id, float min_tile_width) {
    cui_box_begin(sh->ui, &(cui_box){ .id = id, .dir = CUI_GRID, .width = CUI_FILL, .gap = 12,
                                       .min_column_width = min_tile_width > 0 ? min_tile_width : 220.0f });
}
void bb_thumb_grid_end(bb_shell *sh) { cui_box_end(sh->ui); }

/* ------------------------------------------------------------------ template tile */
bool bb_template_tile(bb_shell *sh, const char *id, const bb_template_tile_opts *o) {
    cui_ctx *ui = sh->ui;
    float w = o->width > 0 ? o->width : 160.0f, fw = w - 16.0f, fh = fw * 16.0f / 9.0f;
    bool clicked;
    int i;
    cui_push_id(ui, id);
    clicked = cui_card_begin(ui, &(cui_card_opts){ .id = "tpl", .width = CUI_PX(w), .pad = 8, .gap = 6, .hoverable = true,
                                                    .selected = o->selected || o->in_use });
    cui_box(ui, .dir = CUI_STACK, .width = CUI_PX(fw), .height = CUI_PX(fh), .radius = 8, .clip = true,
            .bg = bb_c(sh, BB_ROLE_ELEVATED)) {
        if (o->preview) cui_image(ui, o->preview, .width = CUI_PX(fw), .height = CUI_PX(fh), .radius = 8);
        else
            cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER, .gap = 4) {
                cui_icon(ui, CUI_ICON_FILE_TEXT, 24, bb_c(sh, BB_ROLE_TEXT_MUTED));
                cui_text(ui, bb_t(sh, "kit.preview_pending"), .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
            }
    }
    cui_row(ui, .width = CUI_FILL, .gap = 6, .align = CUI_ALIGN_CENTER) {
        cui_text(ui, o->name, .font = sh->f_medium, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL, .nowrap = true);
        if (o->in_use) cui_badge(ui, bb_t(sh, "kit.in_use"), .tone = CUI_TONE_ACCENT, .size = CUI_SIZE_SM);
    }
    for (i = 0; i < o->ntraits && i < 3; i++)
        cui_text(ui, o->traits[i], .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_PX(fw), .nowrap = true);
    cui_card_end(ui);
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, o->name, o->in_use ? bb_t(sh, "kit.in_use") : "", o->selected ? CUI_A11Y_SELECTED : 0);
    cui_pop_id(ui);
    return clicked;
}

/* ------------------------------------------------------------------ inspector */
bool bb_inspector_section_begin(bb_shell *sh, const char *title, const char *icon, bool *open) {
    cui_ctx *ui = sh->ui;
    bool body = true;
    cui_column_begin(ui, &(cui_box){ .width = CUI_FILL, .pad = 14, .gap = 10, .radius = 10, .border = 1,
                                      .border_color = bb_c(sh, BB_ROLE_BORDER), .bg = bb_c(sh, BB_ROLE_SURFACE) });
    cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER) {
        if (icon) bb_icon(sh, icon, 16, bb_c(sh, BB_ROLE_TEXT_SECONDARY));
        cui_text(ui, title, .font = sh->f_semibold, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
        if (open) {
            /* shell icon button: names the control for assistive technology (CUI tooltips do not) */
            char bid[80];
            snprintf(bid, sizeof bid, "insp-%s", title);
            if (bb_icon_btn(sh, bid, *open ? CUI_ICON_CHEVRON_UP : CUI_ICON_CHEVRON_DOWN,
                            bb_t(sh, *open ? "kit.section_collapse" : "kit.section_expand"), NULL, false, false))
                *open = !*open;
            body = *open;
        }
    }
    return body;
}
void bb_inspector_section_end(bb_shell *sh) { cui_box_end(sh->ui); }
void bb_inspector_fact(bb_shell *sh, const char *label, const char *value) {
    cui_row(sh->ui, .width = CUI_FILL, .gap = 10) {
        cui_text(sh->ui, label, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_PX(110));
        cui_text(sh->ui, value ? value : "", .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL,
                 .direction = CUI_DIRECTION_AUTO);
    }
}

/* ------------------------------------------------------------------ breadcrumb */
int bb_breadcrumb(bb_shell *sh, const char *id, const char *const *labels, int n) {
    cui_ctx *ui = sh->ui;
    int i, hit = -1;
    char name[400];
    cui_push_id(ui, id);
    cui_row(ui, .gap = 6, .align = CUI_ALIGN_CENTER) {
        for (i = 0; i < n; i++) {
            bb_fmt_user_name(labels[i], name, sizeof name);
            cui_push_id_int(ui, i);
            if (i < n - 1) {
                if (cui_link(ui, name)) hit = i;
                cui_icon(ui, bb_rtl(sh) ? CUI_ICON_CHEVRON_LEFT : CUI_ICON_CHEVRON_RIGHT, 14, bb_c(sh, BB_ROLE_TEXT_MUTED));
            } else cui_text(ui, name, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .nowrap = true);
            cui_pop_id(ui);
        }
    }
    cui_pop_id(ui);
    return hit;
}

/* ------------------------------------------------------------------ timeline primitives (always LTR) */
float bb_timeline_frac(const bb_tl_view *v, long long t) {
    long long span = v->t1_ms - v->t0_ms;
    float f;
    if (span <= 0) return 0.0f;
    f = (float)(t - v->t0_ms) / (float)span;
    return f < 0 ? 0.0f : f > 1 ? 1.0f : f;
}

static long long nice_step(long long span) {
    static const long long steps[] = { 100, 250, 500, 1000, 2000, 5000, 10000, 15000, 30000, 60000, 120000, 300000, 600000 };
    size_t i;
    for (i = 0; i < sizeof steps / sizeof steps[0]; i++) if (span / steps[i] <= 10) return steps[i];
    return 1800000;
}

void bb_timeline_ruler(bb_shell *sh, const bb_tl_view *v) {
    cui_ctx *ui = sh->ui;
    long long span = v->t1_ms - v->t0_ms, step = nice_step(span), t;
    char lab[32];
    float px = v->width_px, last = 0;
    if (span <= 0 || px <= 0) return;
    cui_row(ui, .width = CUI_PX(px), .height = CUI_PX(18), .gap = 0, .direction = CUI_DIRECTION_LTR) {
        for (t = ((v->t0_ms + step - 1) / step) * step; t <= v->t1_ms; t += step) {
            float x = bb_timeline_frac(v, t) * px;
            cui_box(ui, .width = CUI_PX(x - last > 0 ? x - last : 0));
            bb_fmt_duration(sh->st->locale, sh->st->digits, t, step < 1000 ? BB_DUR_PRECISE : BB_DUR_CLOCK, lab, sizeof lab);
            cui_text(ui, lab, .size = 11, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .tabular = true, .nowrap = true,
                     .direction = CUI_DIRECTION_LTR);
            last = x + 44.0f;   /* label slot */
            if (last > px) break;
        }
    }
}

int bb_timeline_track(bb_shell *sh, const char *id, const bb_tl_view *v, const bb_tl_block *b, int n, float height) {
    cui_ctx *ui = sh->ui;
    int i, hit = -1;
    float px = v->width_px, cursor = 0;
    cui_push_id(ui, id);
    cui_row(ui, .width = CUI_PX(px), .height = CUI_PX(height), .gap = 0, .clip = true, .radius = 6,
            .bg = bb_c(sh, BB_ROLE_ELEVATED), .direction = CUI_DIRECTION_LTR) {
        for (i = 0; i < n; i++) {
            float x0 = bb_timeline_frac(v, b[i].start_ms) * px, x1 = bb_timeline_frac(v, b[i].end_ms) * px;
            float w = x1 - x0 < 2.0f ? 2.0f : x1 - x0;
            if (x1 <= 0 || x0 >= px || x0 < cursor) continue;   /* out of view or overlapping: caller splits tracks */
            cui_box(ui, .width = CUI_PX(x0 - cursor));
            cui_push_id_int(ui, i);
            if (cui_card_begin(ui, &(cui_card_opts){ .id = "blk", .width = CUI_PX(w), .height = CUI_PX(height - 4), .pad_x = 6,
                                                      .pad_y = 2, .hoverable = true, .selected = b[i].selected }))
                hit = i;
            if (b[i].label && w > 28) cui_text(ui, b[i].label, .size = 11.5f, .nowrap = true, .color = bb_c(sh, BB_ROLE_TEXT),
                                               .direction = CUI_DIRECTION_AUTO);
            cui_card_end(ui);
            cui_pop_id(ui);
            cursor = x0 + w;
        }
    }
    cui_pop_id(ui);
    return hit;
}

/* ------------------------------------------------------------------ responsive rules */
int bb_layout_breakpoint(float w) { return w >= 1600.0f ? BB_BP_WIDE : w >= 1366.0f ? BB_BP_MEDIUM : BB_BP_COMPACT; }
int bb_layout_editor_rail(float w) { return w < 1600.0f; }
int bb_layout_calendar_month_fits(float cw, float ch) { return cw >= 120.0f && ch >= 96.0f; }
float bb_layout_board_column(float avail, int n, float gap) {
    float w;
    if (n <= 0) return 280.0f;
    w = (avail - gap * (float)(n - 1)) / (float)n;
    return w < 240.0f ? 240.0f : w > 320.0f ? 320.0f : w;
}

/* ------------------------------------------------------------------ page context (S-06) */
void bb_shell_context(bb_shell *sh, const bb_crumb *c, int n) {
    int i;
    if (n > BB_CTX_MAX) n = BB_CTX_MAX;
    sh->ctx.route = bb_router_current(&sh->st->router)->index;
    sh->ctx.n = n < 0 ? 0 : n;
    sh->ctx.fresh = 1;
    for (i = 0; i < sh->ctx.n; i++) {
        snprintf(sh->ctx.label[i], sizeof sh->ctx.label[i], "%s", c[i].label ? c[i].label : "");
        snprintf(sh->ctx.route_id[i], sizeof sh->ctx.route_id[i], "%s", c[i].route ? c[i].route : "");
        snprintf(sh->ctx.param[i], sizeof sh->ctx.param[i], "%s", c[i].param ? c[i].param : "");
    }
}

int bb_route_is_focused_editor(const char *id) {
    static const char *const editors[] = { "DIR-03", "SUB-02" };
    size_t i;
    if (!id) return 0;
    for (i = 0; i < sizeof editors / sizeof editors[0]; i++)
        if (!strcmp(id, editors[i])) return 1;
    return 0;
}

/* ------------------------------------------------------------------ inspector pane (S-07) */
static int pane_mode[4], pane_depth;   /* 0 column, 1 sheet open, 2 strip only (UI thread only) */

bool bb_inspector_pane_begin(bb_shell *sh, const char *id, const char *title, float width) {
    cui_ctx *ui = sh->ui;
    int d = pane_depth < 4 ? pane_depth : 3;
    char pid[64];
    pane_depth++;
    if (bb_layout_breakpoint((float)sh->width) != BB_BP_COMPACT) {
        pane_mode[d] = 0;
        cui_push_id(ui, id);
        cui_scroll_begin(ui, &(cui_scroll_opts){ .id = "insp-pane", .width = CUI_PX(width), .height = CUI_FILL });
        cui_column_begin(ui, &(cui_box){ .width = CUI_FILL, .gap = 12 });
        return true;
    }
    snprintf(pid, sizeof pid, "%s-sheet", id);
    cui_push_id(ui, id);
    cui_column_begin(ui, &(cui_box){ .width = CUI_PX(44), .height = CUI_FILL, .align = CUI_ALIGN_CENTER, .pad_top = 4,
                                     .id = "insp-strip" });
    {
        bool open = cui_popover_is_open(ui, pid);
        char bid[80];
        snprintf(bid, sizeof bid, "%s-toggle", id);
        if (bb_icon_btn(sh, bid, CUI_ICON_SLIDERS_HORIZONTAL, title ? title : bb_t(sh, "kit.inspector"), NULL, false, open))
            cui_popover_toggle(ui, pid);
        /* the sheet opens toward the canvas: start side of the strip */
        if (cui_popover_begin(ui, pid, &(cui_popover_opts){ .placement = bb_rtl(sh) ? CUI_PLACE_RIGHT_START : CUI_PLACE_LEFT_START,
                                                             .width = width, .pad = 12, .gap = 6 })) {
            pane_mode[d] = 1;
            cui_scroll_begin(ui, &(cui_scroll_opts){ .id = "insp-sheet", .width = CUI_FILL,
                                                     .height = CUI_PX((float)sh->height - 120.0f) });
            cui_column_begin(ui, &(cui_box){ .width = CUI_FILL, .gap = 12 });
            return true;
        }
    }
    pane_mode[d] = 2;
    return false;
}

void bb_inspector_pane_end(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    int d;
    if (pane_depth <= 0) return;
    pane_depth--;
    d = pane_depth < 4 ? pane_depth : 3;
    if (pane_mode[d] == 0) { cui_box_end(ui); cui_scroll_end(ui); }
    else if (pane_mode[d] == 1) { cui_box_end(ui); cui_scroll_end(ui); cui_popover_end(ui); cui_box_end(ui); }
    else cui_box_end(ui);
    cui_pop_id(ui);
}

/* ------------------------------------------------------------------ board columns (S-07) */
static int board_scroll[4], board_depth;
bb_board_layout bb_board_measure(float avail, int n, float gap) {
    bb_board_layout l;
    l.column_w = bb_layout_board_column(avail, n, gap);
    l.content_w = n > 0 ? l.column_w * (float)n + gap * (float)(n - 1) : 0.0f;
    l.scroll = l.content_w > avail + 0.5f;
    return l;
}

void bb_board_begin(bb_shell *sh, const char *id, const bb_board_layout *l, float gap) {
    cui_ctx *ui = sh->ui;
    cui_push_id(ui, id);
    board_scroll[board_depth < 4 ? board_depth : 3] = l->scroll;
    board_depth++;
    /* PH03-W04-R01 (proposed to BB-UX02): the edges fade where columns are off screen, so the overflow is visible
     * (PLAN-01 D-7, accepted in W01); the only change to the shared primitive */
    if (l->scroll) cui_scroll_begin(ui, &(cui_scroll_opts){ .id = "board", .width = CUI_FILL, .height = CUI_FIT, .horizontal = true,
                                                            .fade_edges = true });
    cui_row_begin(ui, &(cui_box){ .width = CUI_PX(l->content_w), .gap = gap, .align = CUI_ALIGN_START });
}
void bb_board_column_begin(bb_shell *sh, int index, const bb_board_layout *l) {
    cui_push_id_int(sh->ui, index);
    cui_column_begin(sh->ui, &(cui_box){ .width = CUI_PX(l->column_w), .gap = 10 });   /* content height: no clipping */
}
void bb_board_column_end(bb_shell *sh) { cui_box_end(sh->ui); cui_pop_id(sh->ui); }
void bb_board_end(bb_shell *sh) {
    int sc = 0;
    if (board_depth > 0) { board_depth--; sc = board_scroll[board_depth < 4 ? board_depth : 3]; }
    cui_box_end(sh->ui);
    if (sc) cui_scroll_end(sh->ui);
    cui_pop_id(sh->ui);
}
