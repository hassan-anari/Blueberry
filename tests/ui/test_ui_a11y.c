/* B-UI: accessibility tree (BB-CUI-003) on the headless native shell. Owner: B-UI.
 * Checks what the Windows UIA provider exposes, from the same tree: every AVAILABLE route has named, typed controls;
 * sidebar items carry selection; icon-only buttons have names; FA marks text RTL; the OV-03 summary is a live region
 * that reports changes; invoke/select/toggle requests act like the keyboard. Dumps each tree to evidence for review.
 * This is not a Narrator result: the provider's COM layer and Narrator itself are tested on Windows (TESTING.md). */
#include "bb_shell_priv.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <string.h>

static void frames(bb_shell *sh, int n) {
    int i;
    for (i = 0; i < n; i++) bb_shell_frame(sh, 1.0 / 60);
}

static const cui_a11y_tree *tree(bb_shell *sh) { return cui_a11y_tree_get((cui_ctx *)bb_shell_cui(sh)); }

static int find_name(const cui_a11y_tree *t, int role, const char *name) {
    int i;
    for (i = 0; i < t->count; i++)
        if ((role < 0 || (int)t->nodes[i].role == role) && !strcmp(t->nodes[i].name, name)) return i;
    return -1;
}

/* identity and structure a UIA client relies on: every non-zero id once, child lists finite and consistent */
static int structure_ok(const cui_a11y_tree *t) {
    int i, j, ok = 1;
    for (i = 0; i < t->count; i++) {
        int n = 0, k, prev = -1;
        if (t->nodes[i].id)
            for (j = i + 1; j < t->count; j++)
                if (t->nodes[j].id == t->nodes[i].id) { fprintf(stderr, "duplicate id: #%d [%s] and #%d [%s]\n", i, t->nodes[i].name, j, t->nodes[j].name); ok = 0; }
        for (k = t->nodes[i].first_child; k >= 0 && n <= t->count; k = t->nodes[k].next_sibling, n++) {
            if (t->nodes[k].parent != i || t->nodes[k].prev_sibling != prev) { fprintf(stderr, "child list of #%d broken at #%d\n", i, k); ok = 0; break; }
            prev = k;
        }
        if (n > t->count) { fprintf(stderr, "child cycle under #%d\n", i); ok = 0; }
    }
    return ok;
}

static void dump(const cui_a11y_tree *t, const char *name) {
    char path[512];
    FILE *f;
    int i;
    snprintf(path, sizeof path, "%s/a11y_%s.txt", BB_UI_EVIDENCE, name);
    f = fopen(path, "wb");
    if (!f) return;
    for (i = 0; i < t->count; i++) {
        int d = 0, p = t->nodes[i].parent;
        while (p >= 0) { d++; p = t->nodes[p].parent; }
        fprintf(f, "%*s%d role=%d state=0x%x [%.0f,%.0f %.0fx%.0f] \"%s\"%s%s\n", d * 2, "", i, (int)t->nodes[i].role, t->nodes[i].state,
                (double)t->nodes[i].rect.x, (double)t->nodes[i].rect.y, (double)t->nodes[i].rect.w, (double)t->nodes[i].rect.h,
                t->nodes[i].name, t->nodes[i].value[0] ? " value=" : "", t->nodes[i].value);
    }
    fclose(f);
}

static volatile int g_hold = 1;
static int held(bbf_job *j, void *arg) { (void)arg; bbf_job_progress(j, 0.2, "x"); while (g_hold && !bbf_job_cancelled(j)) bbf_sleep_ms(2); return BBF_OK; }

int main(void) {
    static const char *const routes[] = { "HOME-01", "SET-01", "LIB-01" };
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_jobs_config jc;
    bbf_jobs *js;
    bbf_ui_services svc;
    int r, loc, i;

    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1);
    jc.workers = 1;
    js = bbf_jobs_new(&jc, &e);
    memset(&svc, 0, sizeof svc);
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.jobs = js;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_a11y");
    frames(sh, 2);
    CHECK(tree(sh) == NULL);                                  /* nothing is built until a client listens */
    cui_a11y_enable((cui_ctx *)bb_shell_cui(sh), true);
    frames(sh, 3);
    CHECK(tree(sh) != NULL);

    for (loc = 0; loc < 2; loc++)
        for (r = 0; r < 3; r++) {
            const cui_a11y_tree *t;
            int named = 0, focusables = 0, rtl_text = 0, sel = -1;
            char nm[64];
            bb_ui_state_set_locale(&st, loc ? BBF_LOCALE_FA : BBF_LOCALE_EN);
            bb_router_navigate_id(&st.router, routes[r], NULL, 0, &e);
            frames(sh, 10);
            t = tree(sh);
            CHECK(t && t->count > 20);
            if (!t) continue;
            CHECK(structure_ok(t));
            for (i = 0; i < t->count; i++) {
                const cui_a11y_node *n = &t->nodes[i];
                if (n->state & CUI_A11Y_FOCUSABLE) {
                    focusables++;
                    if (n->name[0]) named++;
                    else fprintf(stderr, "unnamed focusable %s %s #%d role %d\n", routes[r], loc ? "fa" : "en", i, (int)n->role);
                }
                if (n->role == CUI_A11Y_TEXT && (n->state & CUI_A11Y_RTL)) rtl_text++;
                if (n->role == CUI_A11Y_LIST_ITEM && (n->state & CUI_A11Y_SELECTED)) sel = i;
            }
            CHECK(focusables > 10);
            CHECK_EQ_INT(named, focusables);                   /* every focusable control has a name */
            if (r < 2) CHECK(sel >= 0);                        /* the active sidebar item is selected (LIB-01 has none) */
            CHECK(find_name(t, CUI_A11Y_BUTTON, bb_t(sh, "shell.jobs")) >= 0);       /* icon-only button named */
            CHECK(find_name(t, CUI_A11Y_BUTTON, bb_t(sh, "shell.notifications")) >= 0);
            CHECK(find_name(t, CUI_A11Y_LIST_ITEM, bb_t(sh, "nav.settings")) >= 0);
            if (loc) CHECK(rtl_text > 5); else CHECK_EQ_INT(rtl_text, 0);
            CHECK(t->rtl == loc);
            snprintf(nm, sizeof nm, "%s_%s", routes[r], loc ? "fa" : "en");
            dump(t, nm);
        }
    bb_ui_state_set_locale(&st, BBF_LOCALE_EN);

    /* SET-01 controls with roles and state */
    bb_router_navigate_id(&st.router, "SET-01", NULL, 0, &e);
    frames(sh, 10);
    {
        const cui_a11y_tree *t = tree(sh);
        int sw = find_name(t, CUI_A11Y_SWITCH, bb_t(sh, "set.reduce_motion"));
        int cb = find_name(t, CUI_A11Y_COMBOBOX, bb_t(sh, "set.digits"));
        CHECK(sw >= 0 && cb >= 0);
        CHECK(cb >= 0 && !strcmp(t->nodes[cb].value, bb_t(sh, "set.digits_follow")));
        /* toggle through the accessibility action: the same path as Space on the focused switch */
        if (sw >= 0) {
            int before = st.reduce_motion;
            cui_a11y_request((cui_ctx *)bb_shell_cui(sh), t->nodes[sw].id, CUI_A11Y_ACT_TOGGLE);
            frames(sh, 8);
            CHECK(st.reduce_motion != before);
            t = tree(sh);
            sw = find_name(t, CUI_A11Y_SWITCH, bb_t(sh, "set.reduce_motion"));
            CHECK(sw >= 0 && ((t->nodes[sw].state & CUI_A11Y_CHECKED) != 0) == (st.reduce_motion != 0));
        }
    }

    /* select a sidebar item through the accessibility action: navigates like Enter */
    {
        const cui_a11y_tree *t = tree(sh);
        int ov = find_name(t, CUI_A11Y_LIST_ITEM, bb_t(sh, "nav.home"));
        CHECK(ov >= 0);
        if (ov >= 0) {
            cui_a11y_request((cui_ctx *)bb_shell_cui(sh), t->nodes[ov].id, CUI_A11Y_ACT_SELECT);
            frames(sh, 8);
            CHECK(!strcmp(bb_router_id(bb_router_current(&st.router)->index), "HOME-01"));
        }
    }

    /* OV-03 live region: the summary changes when a job starts */
    {
        cui_id ids[8];
        bbf_job *j;
        int n, k, hit = 0;
        bb_overlay_set(sh, BB_OV_JOBS, 0);
        frames(sh, 10);
        CHECK(find_name(tree(sh), CUI_A11Y_STATUS, bb_t(sh, "home.jobs_none")) >= 0);
        j = bbf_job_submit(js, "core", "Render", held, NULL, &e);
        for (k = 0; k < 500 && bbf_job_get_state(j) != BBF_JOB_RUNNING; k++) bbf_sleep_ms(2);
        for (k = 0; k < 3 && !hit; k++) {
            frames(sh, 1);
            n = cui_a11y_live_changes((cui_ctx *)bb_shell_cui(sh), ids, 8);
            for (i = 0; i < n; i++) hit |= ids[i] == sh->jobs_live_id;
        }
        CHECK(hit);
        frames(sh, 3);
        n = cui_a11y_live_changes((cui_ctx *)bb_shell_cui(sh), ids, 8);
        CHECK_EQ_INT(n, 0);                                  /* unchanged text: no repeat announcement */
        dump(tree(sh), "OV-03_en");
        g_hold = 0;
        bbf_job_wait(j, 5000);
        bbf_job_release(j);
    }

    bb_shell_destroy(sh);
    bbf_jobs_free(js);
    return CHECK_DONE("test_ui_a11y");
}
