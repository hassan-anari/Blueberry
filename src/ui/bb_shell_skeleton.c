/* Reusable skeletons and the "Thinking…" progress state (owner: B-UI; UI-POLISH-03).
 *
 * Honesty rules (owner review 2026-12-08):
 *  - drawn only for a genuine pending operation (bb_pending in PENDING: a job on bbf_jobs or a service call in flight)
 *    or inside an explicitly labelled design preview (LIB-01 "Design preview", test fixtures);
 *  - unavailable, not implemented, offline, empty and failed services are never shown as loading: they keep their own
 *    truthful states, so nothing implies that an absent backend is working;
 *  - every pending state ends: DONE, FAILED, CANCELLED or TIMED_OUT at its deadline; no indefinite animation.
 * Motion: a soft opacity pulse (1.2 s period) only while something is pending and Reduce Motion is off. It asks for a
 * timed wake at about 15 fps (cui_request_wakeup), never a redraw loop, and stops with the operation; with Reduce
 * Motion the blocks are static. Accessibility: "Thinking…" is a polite live-region status; the blocks are decoration. */
#include "bb_shell_priv.h"
#include "bb_ui_kit.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define BB_SKEL_FPS 15.0f

static float pulse(bb_shell *sh, int animate) {
    if (!animate || sh->st->reduce_motion) return 1.0f;
    sh->skel_animating = 1;   /* schedule() asks for the next timed wake while this is set in a frame */
    return 0.62f + 0.38f * (0.5f + 0.5f * cosf((float)(sh->clock * 2.0 * 3.14159265 / 1.2)));
}

static void bar(bb_shell *sh, cui_size w, float h, float op) {
    cui_box(sh->ui, .width = w, .height = CUI_PX(h), .radius = h > 10 ? 6 : 4, .bg = bb_c(sh, BB_ROLE_ELEVATED), .opacity = op) {}
}

void bb_skeleton_card(bb_shell *sh, int lines, int animate) {
    float op = pulse(sh, animate);
    int i;
    cui_column(sh->ui, .width = CUI_FILL, .gap = 10, .pad = 4) {
        bar(sh, CUI_PCT(45), 14, op);
        for (i = 0; i < lines; i++) bar(sh, i == lines - 1 ? CUI_PCT(60) : CUI_FILL, 9, op);
    }
}

void bb_skeleton_list(bb_shell *sh, int rows, int animate) {
    float op = pulse(sh, animate);
    int i;
    cui_column(sh->ui, .width = CUI_FILL, .gap = 0) {
        for (i = 0; i < rows; i++) {
            cui_row(sh->ui, .width = CUI_FILL, .gap = 12, .pad_y = 10, .align = CUI_ALIGN_CENTER) {
                cui_box(sh->ui, .width = CUI_PX(20), .height = CUI_PX(20), .radius = 6, .bg = bb_c(sh, BB_ROLE_ELEVATED), .opacity = op) {}
                cui_column(sh->ui, .width = CUI_FILL, .gap = 6) {
                    bar(sh, CUI_PCT((float)(55 - 8 * (i % 3))), 10, op);
                    bar(sh, CUI_PCT((float)(30 + 7 * (i % 2))), 8, op);
                }
                bar(sh, CUI_PX(56), 10, op);
            }
            if (i + 1 < rows) cui_box(sh->ui, .width = CUI_FILL, .height = CUI_PX(1), .bg = bb_c(sh, BB_ROLE_BORDER)) {}
        }
    }
}

void bb_skeleton_chart(bb_shell *sh, int bars, int animate) {
    static const float hs[8] = { 0.45f, 0.7f, 0.55f, 0.85f, 0.4f, 0.65f, 0.75f, 0.5f };
    float op = pulse(sh, animate);
    int i;
    cui_column(sh->ui, .width = CUI_FILL, .gap = 8) {
        bar(sh, CUI_PCT(35), 12, op);
        cui_row(sh->ui, .width = CUI_FILL, .height = CUI_PX(110), .gap = 10, .align = CUI_ALIGN_END) {
            for (i = 0; i < bars; i++) bar(sh, CUI_GROW(1), 100.0f * hs[i % 8], op);
        }
        cui_box(sh->ui, .width = CUI_FILL, .height = CUI_PX(1), .bg = bb_c(sh, BB_ROLE_BORDER)) {}
    }
}

/* "Thinking…" with what is being done; a polite live region so a screen reader hears it once */
void bb_thinking(bb_shell *sh, const char *what) {
    char line[256];
    cui_id live;
    snprintf(line, sizeof line, "%.60s%s%.180s", bb_t(sh, "state.thinking"), what && *what ? " " : "", what ? what : "");
    live = cui_box_begin(sh->ui, &(cui_box){ .id = "thinking-live", .width = CUI_FILL });
    cui_row(sh->ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
        bb_icon(sh, "sparkles", 16, bb_c(sh, BB_ROLE_ACCENT));
        cui_text(sh->ui, line, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
    }
    cui_box_end(sh->ui);
    bb_a11y(sh, live, CUI_A11Y_STATUS, line, "", CUI_A11Y_LIVE_POLITE);
}

/* One surface for every pending operation. Returns 1 when the operation is DONE (the caller draws its content);
 * draws the skeleton + "Thinking…" while PENDING, and the outcome otherwise. kind: BB_SKEL_CARD/LIST/CHART. */
int bb_pending_surface(bb_shell *sh, bb_pending *p, int kind, int n, const char *what) {
    double now = bbf_now();
    int st = bb_pending_tick(p, now);
    if (st == BB_PEND_DONE) return 1;
    if (st == BB_PEND_IDLE) return 0;
    if (st == BB_PEND_PENDING) {
        double left = bb_pending_left(p, now);
        bb_thinking(sh, what);
        if (kind == BB_SKEL_LIST) bb_skeleton_list(sh, n, 1);
        else if (kind == BB_SKEL_CHART) bb_skeleton_chart(sh, n, 1);
        else bb_skeleton_card(sh, n, 1);
        if (left > 0) sh->pending_wake = sh->pending_wake > 0 && sh->pending_wake < left ? sh->pending_wake : (float)left;
        return 0;
    }
    if (st == BB_PEND_CANCELLED) bb_status_line(sh, "circle-x", BB_ROLE_TEXT_MUTED, bb_t(sh, "state.cancelled"));
    else if (st == BB_PEND_TIMED_OUT) bb_status_line(sh, "clock", BB_ROLE_WARNING, bb_t(sh, "state.timed_out"));
    else {
        char line[200];
        snprintf(line, sizeof line, "%.120s. %.120s", bb_t(sh, "state.failed"), bb_status_sentence_s(sh, p->result));
        bb_status_line(sh, "circle-alert", BB_ROLE_ERROR, line);
    }
    return 0;
}
