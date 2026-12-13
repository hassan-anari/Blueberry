/* PRV-R05 targeted acceptance (Issue #136 PRV-009 / PRV-010; owner: R05). Headless native shell on the REAL C storage
 * (SQLite WAL store, bbf_storage_sync) bound through bbf_ui_context as the composition root binds it; interaction through
 * real CUI input (pointer, keyboard, typed text) found by accessible names. Setup writes the page cannot make (a second
 * client's concurrent revision) go through the public storage API and are labelled. Headless evidence, not a Windows GUI
 * or owner test.
 *
 *  R05-N1 read mode: all nine section tabs reachable repeatedly by pointer and by keyboard (no dead tab)
 *  R05-N2 unchanged edit: switching tabs releases the edit (no lingering edit lock), nothing written
 *  R05-N3 changed edit (Pillars, typed): another tab asks Save / Discard / Stay; Stay and Esc keep tab, edit and draft;
 *         Discard drops the draft (head untouched); Save writes one exact-base revision and then switches
 *  R05-N4 Save from the decision with an invalid field: refused before storage, draft and edit kept, tab unchanged
 *  R05-N5 Save from the decision on a stale base (second client): conflict, draft kept, "Discard and reload" recovers
 *  R05-N6 scope change (other brand / workspace) releases the edit; returning shows no edit lock; restart (new store
 *         handle, new view) shows the saved values and no edit state
 *  R05-D1 AUTH-04 onboarding completed in FA with the Jalali calendar and Persian digits typed into the date fields
 *         (goal due ۱۴۰۶/۱۲/۰۲, offer valid until 1403/12/30 leap Esfand); stored canonical 2028-02-21 / 2025-03-20
 *  R05-D2 invalid dates typed (1404/12/30, 1406/13/01, 1406-12-02 with a Gregorian calendar): refused with the calendar's
 *         message, nothing written, typed text kept
 *  R05-D3 exact round trip: stored ISO shown as 1406/12/02 (FA digits) / 2028/02/21 (EN Gregorian); a save of another
 *         section keeps every date byte-for-byte; an old canonical value typed in a Jalali UI is accepted
 *  R05-D4 the picker: opens in the field's calendar on the value's month, a day pick writes the canonical value
 *  R05-D5 onboarding step navigation with a changed draft asks the same decision (Back / Skip / step rail) */
#include "bb_ui_testkit.h"
#include "bb_brand.h"
#include "bb_content.h"
#include "bb_date_input.h"
#include "bb_services.h"
#include "bb_shell_date.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_sync.h"
#include <cJSON.h>
#include <stdlib.h>
#if defined(_WIN32)
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MKDIR(p) mkdir(p, 0755)
#endif
#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif
#ifndef BB_UI_EVIDENCE
#define BB_UI_EVIDENCE "."
#endif

#define FA_1406_12_02 "\xDB\xB1\xDB\xB4\xDB\xB0\xDB\xB6/\xDB\xB1\xDB\xB2/\xDB\xB0\xDB\xB2"

static int snap(bb_shell *sh, const char *name) {
    char path[512];
    snprintf(path, sizeof path, "%s/R05_%s.png", BB_UI_EVIDENCE, name);
    return bb_shell_write_png(sh, path);
}
static void go(bb_shell *sh, bb_ui_state *st, const char *path) {
    bbf_error e;
    bb_router_navigate_path(&st->router, path, &e);
    tk_frames(sh, 6);
}
static int tree_has(bb_shell *sh, const char *needle) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++) {
        if (t->nodes[i].rect.w <= 0) continue;
        if (t->nodes[i].name && strstr(t->nodes[i].name, needle)) return 1;
        if (t->nodes[i].value && strstr(t->nodes[i].value, needle)) return 1;
    }
    return 0;
}
/* the value (text) of the first control whose name starts with `name` */
static int find_edit(bb_shell *sh, const char *name, int nth, cui_rect *r);
static const char *value_of(bb_shell *sh, const char *name) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i = find_edit(sh, name, 0, NULL);
    return i >= 0 && t->nodes[i].value ? t->nodes[i].value : "";
}
static long long head(bbf_store *s, const bbf_scope *sc, char sha[65], char *data, size_t cap) {
    bbf_error e;
    char *j;
    cJSON *o;
    long long rev = -1;
    memset(&e, 0, sizeof e);
    j = bbf_entity_get_json(s, sc, "brand_profile", sc->brand_id, &e);
    o = j ? cJSON_Parse(j) : NULL;
    if (o) {
        cJSON *r = cJSON_GetObjectItem(o, "rev"), *h = cJSON_GetObjectItem(o, "sha256"), *d = cJSON_GetObjectItem(o, "data");
        rev = cJSON_IsNumber(r) ? (long long)r->valuedouble : -1;
        if (sha) bbf_strlcpy(sha, cJSON_IsString(h) ? h->valuestring : "", 65);
        if (data && d) { char *t = cJSON_PrintUnformatted(d); bbf_strlcpy(data, t ? t : "", cap); cJSON_free(t); }
    }
    cJSON_Delete(o);
    bbf_free(j);
    return rev;
}
static void bump(bbf_ui_context *ctx) { ctx->generation++; }
static const char *tab_name(bb_shell *sh, int tab) {
    static char k[48];
    snprintf(k, sizeof k, "brand.tab.%s", tab ? bb_br_section_key(tab - 1) : "overview");
    return bb_t(sh, k);
}
/* the Brand section tab (the second tab row under the header; "Overview" / "Profile" also name a sidebar item and a
 * Brand module tab, so the lowest match in the page header band is the section tab) */
static int click_tab(bb_shell *sh, int tab) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    const char *nm = tab_name(sh, tab);
    int i, best = -1;
    for (i = 0; t && i < t->count; i++) {
        const cui_a11y_node *n = &t->nodes[i];
        if (!n->name || n->rect.w <= 0 || strcmp(n->name, nm) || n->rect.y > 220.0f || n->rect.x < 260.0f) continue;
        if (best < 0 || n->rect.y > t->nodes[best].rect.y) best = i;
    }
    if (best < 0) { fprintf(stderr, "tab not found: %s\n", nm); return 0; }
    tk_click_at(sh, t->nodes[best].rect.x + t->nodes[best].rect.w / 2, t->nodes[best].rect.y + t->nodes[best].rect.h / 2);
    return 1;
}
/* the nth text field (role edit) whose accessible name starts with `name` */
static int find_edit(bb_shell *sh, const char *name, int nth, cui_rect *r) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    size_t n = strlen(name);
    int i;
    for (i = 0; t && i < t->count; i++) {
        const cui_a11y_node *x = &t->nodes[i];
        if (!x->name || x->rect.w <= 0 || (x->role != CUI_A11Y_EDIT && x->role != CUI_A11Y_TEXTAREA) || strncmp(x->name, name, n)) continue;
        if (nth-- == 0) { if (r) *r = x->rect; return i; }
    }
    return -1;
}
/* click into the field, select everything, type `text` (real keyboard and text input) */
static int type_into(bb_shell *sh, const char *name, int nth, const char *text) {
    cui_rect r = { 0, 0, 0, 0 };
    if (find_edit(sh, name, nth, &r) < 0) { fprintf(stderr, "field not found: %s\n", name); return 0; }
    tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
    tk_key(sh, CUI_KEY_A, CUI_MOD_PRIMARY);
    tk_key(sh, CUI_KEY_BACKSPACE, 0);
    if (text[0]) cui_input_text(tk_ui(sh), text);
    tk_frames(sh, 2);
    return 1;
}
/* the last control named `name` (the page's own control after the header's controls of the same name) */
static int click_last(bb_shell *sh, const char *name) {
    int i = 0, last = -1;
    cui_rect r = { 0, 0, 0, 0 }, rl = { 0, 0, 0, 0 };
    while (tk_find_ex(sh, name, i, 0, &r) >= 0) { last = i; rl = r; i++; }
    if (last < 0) { fprintf(stderr, "control not found: %s\n", name); return 0; }
    tk_click_at(sh, rl.x + rl.w / 2, rl.y + rl.h / 2);
    return 1;
}
static void blur(bb_shell *sh) { tk_click_at(sh, 5.0f, (float)990); tk_frames(sh, 2); }
static unsigned cnt(int i) { unsigned c[4]; bb_brand_leave_counts(c); return c[i]; }

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_ui_context ctx;
    bbf_paths p;
    bbf_store_config sc;
    bbf_store *wa = NULL, *wb = NULL, *wa2 = NULL;
    bbf_scope s_a1, s_a2, s_b1;
    char root[600], wsa[37], wsb[37], a1[37], a2[37], b1[37], sha[65], sha2[65];
    static char data[300000], data2[300000];
    long long rev, rev2;
    int i, k;

    setvbuf(stdout, NULL, _IONBF, 0);
    MKDIR(BB_UI_EVIDENCE);
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/ui-brand-r05-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
    CHECK(bbf_mkdirs(root) == BBF_OK);
    CHECK(bbf_paths_init(&p, root, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER);
    sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS);
    sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    BBF_STRUCT_INIT_HEADER(ctx, bbf_ui_context, 1);
    ctx.generation = 1;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.context = &ctx;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    st.reduce_motion = 1;
    st.reduce_motion_follow_os = 0;
    st.calendar_jalali = 0;
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_brand_r05");
    cui_a11y_enable(tk_ui(sh), true);
    bb_services_bind(&ctx);

    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "R05 Studio", wsa, &e), BBF_OK);
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "R05 Other", wsb, &e), BBF_OK);
    wa = bbf_store_open(&sc, wsa, &e);
    wb = bbf_store_open(&sc, wsb, &e);
    CHECK(wa && wb);
    if (!wa || !wb) return CHECK_DONE("test_ui_brand_r05");
    CHECK_EQ_INT(bbf_brand_create(wa, "Kooch", "fa", a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(wa, "Second brand", "en", a2, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(wb, "Onboarding brand", "fa", b1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a1, &s_a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a2, &s_a2, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wb, b1, &s_b1, &e), BBF_OK);
    ctx.workspace = wa;
    ctx.scope = s_a1;
    bump(&ctx);
    {   /* labelled setup: a profile with pillars and a dated goal exists (another client wrote it) */
        char op[37], out[37];
        bbf_rev_ref ref;
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bbf_entity_create(wa, &s_a1, "brand_profile", a1,
                                       "{\"summary\":\"Calm nature trips\",\"pillars\":[{\"id\":\"11111111-2222-4333-8444-555555555555\",\"name\":\"Forest\",\"weight\":60},"
                                       "{\"id\":\"11111111-2222-4333-8444-666666666666\",\"name\":\"Safety\",\"weight\":40}],"
                                       "\"goals\":[{\"id\":\"11111111-2222-4333-8444-777777777777\",\"title\":\"Reach\",\"due\":\"2027-03-20\"}]}",
                                       out, &ref, op, &e), BBF_OK);
    }
    go(sh, &st, "brand/profile");
    rev = head(wa, &s_a1, sha, data, sizeof data);
    CHECK_EQ_INT((int)rev, 1);

    /* ---- R05-N1 */
    for (k = 0; k < 3; k++)
        for (i = 0; i <= BB_BR_SECTIONS; i++) {
            int t = k == 1 ? BB_BR_SECTIONS - i : i;
            CHECK(click_tab(sh, (t)));
            tk_frames(sh, 2);
            CHECK_EQ_INT(bb_brand_tab(), t);
        }
    CHECK(click_tab(sh, (0)));
    tk_frames(sh, 2);
    for (i = 1; i <= BB_BR_SECTIONS; i++) { tk_key(sh, CUI_KEY_RIGHT, 0); tk_frames(sh, 1); }
    CHECK_EQ_INT(bb_brand_tab(), BB_BR_SECTIONS);   /* keyboard reaches the last tab */
    for (i = 1; i <= BB_BR_SECTIONS; i++) { tk_key(sh, CUI_KEY_LEFT, 0); tk_frames(sh, 1); }
    CHECK_EQ_INT(bb_brand_tab(), 0);
    printf("R05-N1 nine tabs x3 by pointer, all by keyboard\n");

    /* ---- R05-N2 */
    CHECK(click_tab(sh, (1 + BB_BR_PILLARS)));
    tk_frames(sh, 2);
    CHECK(tk_click(sh, bb_t(sh, "brand.edit_section")));
    tk_frames(sh, 3);
    CHECK_EQ_INT(bb_brand_editing(), BB_BR_PILLARS);
    CHECK(tree_has(sh, bb_t(sh, "brand.editing_note")));
    CHECK(!bb_brand_dirty());
    CHECK(click_tab(sh, (1 + BB_BR_GOALS)));
    tk_frames(sh, 3);
    CHECK_EQ_INT(bb_brand_tab(), 1 + BB_BR_GOALS);
    CHECK_EQ_INT(bb_brand_editing(), -1);
    CHECK(!bb_brand_leave_open());
    CHECK_EQ_INT((int)head(wa, &s_a1, NULL, NULL, 0), 1);
    printf("R05-N2 unchanged Pillars edit released on tab change, nothing written\n");

    /* ---- R05-N3 */
    CHECK(click_tab(sh, (1 + BB_BR_PILLARS)));
    tk_frames(sh, 2);
    CHECK(tk_click(sh, bb_t(sh, "brand.edit_section")));
    tk_frames(sh, 3);
    CHECK(type_into(sh, bb_t(sh, "brand.f.pillars.name"), 0, "Forest walks"));
    CHECK(bb_brand_dirty());
    CHECK(click_tab(sh, (1 + BB_BR_VOICE)));
    tk_frames(sh, 3);
    CHECK(bb_brand_leave_open());
    CHECK_EQ_INT(bb_brand_tab(), 1 + BB_BR_PILLARS);
    CHECK(tree_has(sh, bb_t(sh, "brand.leave_body")));
    snap(sh, "BRAND-01_leave-decision_en-dark_1600x1000");
    CHECK(tk_click(sh, bb_t(sh, "brand.leave_stay")));
    tk_frames(sh, 3);
    CHECK(!bb_brand_leave_open());
    CHECK_EQ_INT(bb_brand_tab(), 1 + BB_BR_PILLARS);
    CHECK_EQ_INT(bb_brand_editing(), BB_BR_PILLARS);
    CHECK(!strcmp(bb_brand_draft()->pillars[0].name, "Forest walks"));
    CHECK(click_tab(sh, (0)));             /* Overview: same decision; Esc stays */
    tk_frames(sh, 3);
    CHECK(bb_brand_leave_open());
    tk_key(sh, CUI_KEY_ESCAPE, 0);
    tk_frames(sh, 3);
    CHECK(!bb_brand_leave_open() && bb_brand_editing() == BB_BR_PILLARS && bb_brand_tab() == 1 + BB_BR_PILLARS);
    CHECK(!strcmp(bb_brand_draft()->pillars[0].name, "Forest walks"));
    CHECK(click_tab(sh, (1 + BB_BR_VOICE)));
    tk_frames(sh, 3);
    CHECK(tk_click(sh, bb_t(sh, "brand.leave_discard")));
    tk_frames(sh, 3);
    CHECK_EQ_INT(bb_brand_tab(), 1 + BB_BR_VOICE);
    CHECK_EQ_INT(bb_brand_editing(), -1);
    CHECK_EQ_INT((int)head(wa, &s_a1, NULL, NULL, 0), 1);
    CHECK(!strcmp(bb_brand_current()->pillars[0].name, "Forest"));
    CHECK(click_tab(sh, (1 + BB_BR_PILLARS)));
    tk_frames(sh, 2);
    CHECK(tk_click(sh, bb_t(sh, "brand.edit_section")));
    tk_frames(sh, 3);
    CHECK(type_into(sh, bb_t(sh, "brand.f.pillars.name"), 0, "Forest walks"));
    CHECK(click_tab(sh, (1 + BB_BR_GOALS)));
    tk_frames(sh, 3);
    CHECK(tk_click(sh, bb_t(sh, "brand.leave_save")));
    tk_frames(sh, 4);
    rev2 = head(wa, &s_a1, sha2, data2, sizeof data2);
    CHECK_EQ_INT((int)rev2, 2);
    CHECK(strstr(data2, "\"name\":\"Forest walks\"") && strstr(data2, "\"due\":\"2027-03-20\""));
    CHECK_EQ_INT(bb_brand_tab(), 1 + BB_BR_GOALS);
    CHECK_EQ_INT(bb_brand_editing(), -1);
    CHECK(cnt(0) == 4 && cnt(1) == 1 && cnt(2) == 1 && cnt(3) == 2);
    printf("R05-N3 Stay / Esc keep the draft; Discard keeps r1; Save wrote r2 and switched (asked %u saved %u discarded %u stayed %u)\n",
           cnt(0), cnt(1), cnt(2), cnt(3));

    /* ---- R05-N4 */
    CHECK(click_tab(sh, (1 + BB_BR_PILLARS)));
    tk_frames(sh, 2);
    CHECK(tk_click(sh, bb_t(sh, "brand.edit_section")));
    tk_frames(sh, 3);
    CHECK(type_into(sh, bb_t(sh, "brand.f.pillars.weight"), 0, "abc"));
    CHECK(click_tab(sh, (1 + BB_BR_OFFERS)));
    tk_frames(sh, 3);
    CHECK(tk_click(sh, bb_t(sh, "brand.leave_save")));
    tk_frames(sh, 3);
    CHECK_EQ_INT(bb_brand_last_rc(), BBF_E_ARG);
    CHECK(!bb_brand_leave_open());
    CHECK_EQ_INT(bb_brand_tab(), 1 + BB_BR_PILLARS);
    CHECK_EQ_INT(bb_brand_editing(), BB_BR_PILLARS);
    CHECK(!strcmp(bb_brand_draft()->pillars[0].weight, "abc"));
    CHECK(tree_has(sh, bb_t(sh, "brand.v.number")));
    CHECK_EQ_INT((int)head(wa, &s_a1, NULL, NULL, 0), 2);
    snap(sh, "BRAND-01_leave-save-refused_en-dark_1600x1000");
    printf("R05-N4 Save from the decision refused (weight abc): draft, edit and tab kept, nothing written\n");

    /* ---- R05-N5 */
    CHECK(type_into(sh, bb_t(sh, "brand.f.pillars.weight"), 0, "55"));
    {   /* labelled setup: a second client writes r3 on the same profile */
        char op[37], nd[2048];
        bbf_rev_ref ref;
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        wa2 = bbf_store_open(&sc, wsa, &e);
        CHECK(wa2 != NULL);
        snprintf(nd, sizeof nd, "%s", data2);
        { char *q = strstr(nd, "Calm nature trips"); if (q) memcpy(q, "Calm nature tour!", 17); }
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bbf_entity_update(wa2, &s_a1, "brand_profile", a1, rev2, sha2, nd, &ref, op, &e), BBF_OK);
    }
    CHECK(click_tab(sh, (1 + BB_BR_OFFERS)));
    tk_frames(sh, 3);
    CHECK(tk_click(sh, bb_t(sh, "brand.leave_save")));
    tk_frames(sh, 3);
    CHECK_EQ_INT(bb_brand_last_rc(), BBF_E_CONFLICT);
    CHECK_EQ_INT(bb_brand_editing(), BB_BR_PILLARS);
    CHECK_EQ_INT(bb_brand_tab(), 1 + BB_BR_PILLARS);
    CHECK(!strcmp(bb_brand_draft()->pillars[0].weight, "55"));
    CHECK_EQ_INT((int)head(wa, &s_a1, NULL, NULL, 0), 3);
    CHECK(tk_click(sh, bb_t(sh, "cnt.discard_reload")));
    tk_frames(sh, 3);
    CHECK_EQ_INT(bb_brand_editing(), -1);
    CHECK(bb_brand_current()->rev == 3);
    CHECK(click_tab(sh, (1 + BB_BR_OFFERS)));
    tk_frames(sh, 2);
    CHECK_EQ_INT(bb_brand_tab(), 1 + BB_BR_OFFERS);
    printf("R05-N5 stale base: conflict keeps the draft; Discard and reload -> r3, navigation free\n");

    /* ---- R05-N6 */
    CHECK(click_tab(sh, (1 + BB_BR_VOICE)));
    tk_frames(sh, 2);
    CHECK(tk_click(sh, bb_t(sh, "brand.edit_section")));
    tk_frames(sh, 3);
    CHECK(type_into(sh, bb_t(sh, "brand.f.voice.tone"), 0, "unsaved tone"));
    CHECK_EQ_INT(bb_brand_editing(), BB_BR_VOICE);
    ctx.scope = s_a2;                                  /* brand switch */
    bump(&ctx);
    tk_frames(sh, 4);
    CHECK_EQ_INT(bb_brand_editing(), -1);
    CHECK(!bb_brand_leave_open());
    for (i = 0; i <= BB_BR_SECTIONS; i++) { CHECK(click_tab(sh, (i))); tk_frames(sh, 1); CHECK_EQ_INT(bb_brand_tab(), i); }
    ctx.workspace = wb;                                /* workspace switch */
    ctx.scope = s_b1;
    bump(&ctx);
    tk_frames(sh, 4);
    ctx.workspace = wa;
    ctx.scope = s_a1;
    bump(&ctx);
    tk_frames(sh, 4);
    CHECK_EQ_INT(bb_brand_editing(), -1);
    CHECK(!tree_has(sh, "unsaved tone"));
    CHECK_EQ_INT((int)head(wa, &s_a1, NULL, NULL, 0), 3);
    bb_brand_reset_view();                             /* restart: new view state, new store handle */
    bbf_store_close(wa);
    wa = bbf_store_open(&sc, wsa, &e);
    CHECK(wa != NULL);
    ctx.workspace = wa;
    bump(&ctx);
    go(sh, &st, "home");
    go(sh, &st, "brand/profile");
    CHECK_EQ_INT(bb_brand_editing(), -1);
    CHECK(bb_brand_current()->rev == 3 && !strcmp(bb_brand_current()->pillars[0].name, "Forest walks"));
    for (i = 0; i <= BB_BR_SECTIONS; i++) { CHECK(click_tab(sh, (i))); tk_frames(sh, 1); CHECK_EQ_INT(bb_brand_tab(), i); }
    printf("R05-N6 brand / workspace switch release the edit; restart shows r3 values, no edit state\n");

    /* ---- R05-D1 / D2 / D4 / D5: onboarding on workspace B in FA, Jalali, Persian digits */
    ctx.workspace = wb;
    ctx.scope = s_b1;
    bump(&ctx);
    bb_ui_state_set_locale(&st, BBF_LOCALE_FA);
    bb_ui_state_set_calendar(&st, 1);
    st.digits = BB_DIGITS_FOLLOW;
    CHECK_EQ_INT(bb_shell_resize(sh, 1600, 2600, 1.0f), BBF_OK);
    go(sh, &st, "brand/profile");
    CHECK(tk_click(sh, bb_t(sh, "brand.start_onboarding")));
    tk_frames(sh, 4);
    CHECK_EQ_INT(bb_router_current(&st.router)->index, bb_router_find_id("AUTH-04"));
    CHECK(type_into(sh, bb_t(sh, "brand.f.profile.summary"), 0, "\xDA\xA9\xD8\xA7\xD9\x81\xD9\x87"));
    CHECK(tk_click(sh, bb_t(sh, "ob.save_continue")));
    tk_frames(sh, 4);
    CHECK_EQ_INT((int)head(wb, &s_b1, NULL, NULL, 0), 1);
    CHECK(tk_click(sh, bb_t(sh, "ob.continue")));     /* website: unavailable */
    tk_frames(sh, 3);
    CHECK(tk_click(sh, bb_t(sh, "ob.skip")));         /* audience: skipped (unchanged, no decision) */
    tk_frames(sh, 3);
    CHECK(!bb_brand_leave_open());
    CHECK_EQ_INT(bb_brand_step(), 3);                 /* goals */
    CHECK(tk_click(sh, bb_t(sh, "brand.add_goal")));
    tk_frames(sh, 3);
    CHECK(type_into(sh, bb_t(sh, "brand.f.goals.title"), 0, "\xD8\xAC\xD8\xB0\xD8\xA8 \xD9\x85\xD8\xB4\xD8\xAA\xD8\xB1\xDB\x8C"));
    /* D5: Back with a changed draft asks; Stay keeps the step and the typed goal */
    CHECK(click_last(sh, bb_t(sh, "ob.back")));
    tk_frames(sh, 3);
    CHECK(bb_brand_leave_open());
    CHECK_EQ_INT(bb_brand_step(), 3);
    CHECK(tk_click(sh, bb_t(sh, "brand.leave_stay")));
    tk_frames(sh, 3);
    CHECK(bb_brand_draft()->ngoals == 1);
    /* D2: invalid Jalali dates typed: refused in the calendar's words, nothing written, typed text kept */
    {
        static const char *bad[] = { "1404/12/30", "\xDB\xB1\xDB\xB4\xDB\xB0\xDB\xB6/\xDB\xB1\xDB\xB3/\xDB\xB0\xDB\xB1", "1406/07/31", "14/12/02", NULL };
        for (i = 0; bad[i]; i++) {
            CHECK(type_into(sh, bb_t(sh, "brand.f.goals.due"), 0, bad[i]));
            CHECK(bb_brand_draft()->goals[0].due_bad != 0);
            CHECK(tk_click(sh, bb_t(sh, "ob.save_continue")));
            tk_frames(sh, 3);
            CHECK_EQ_INT(bb_brand_last_rc(), BBF_E_ARG);
            CHECK_EQ_INT(bb_brand_step(), 3);
            CHECK(tree_has(sh, bb_t(sh, "date.v.jalali")));
            CHECK(!strcmp(bb_brand_draft()->goals[0].due_text, bad[i]));
            CHECK_EQ_INT((int)head(wb, &s_b1, NULL, NULL, 0), 1);
        }
        snap(sh, "AUTH-04_goal-date-refused_fa-dark_1600x2600");
        printf("R05-D2 %d invalid Jalali dates refused, nothing written, typed text kept\n", i);
    }
    /* D1: the owner's value in Persian digits */
    CHECK(type_into(sh, bb_t(sh, "brand.f.goals.due"), 0, FA_1406_12_02));
    CHECK_EQ_INT(bb_brand_draft()->goals[0].due_bad, 0);
    CHECK(!strcmp(bb_brand_draft()->goals[0].due, "2028-02-21"));
    blur(sh);
    snap(sh, "AUTH-04_goal-date-jalali_fa-dark_1600x2600");
    CHECK(tk_click(sh, bb_t(sh, "ob.save_continue")));
    tk_frames(sh, 4);
    CHECK_EQ_INT(bb_brand_last_rc(), BBF_OK);
    rev = head(wb, &s_b1, sha, data, sizeof data);
    CHECK_EQ_INT((int)rev, 2);
    CHECK(strstr(data, "\"due\":\"2028-02-21\"") != NULL);
    CHECK_EQ_INT(bb_brand_step(), 4);                 /* voice */
    CHECK(tk_click(sh, bb_t(sh, "ob.skip"))); tk_frames(sh, 3);   /* voice */
    CHECK(tk_click(sh, bb_t(sh, "ob.skip"))); tk_frames(sh, 3);   /* visual */
    CHECK(tk_click(sh, bb_t(sh, "brand.add_pillar"))); tk_frames(sh, 3);
    CHECK(type_into(sh, bb_t(sh, "brand.f.pillars.name"), 0, "\xD8\xAC\xD9\x86\xDA\xAF\xD9\x84"));
    CHECK(type_into(sh, bb_t(sh, "brand.f.pillars.weight"), 0, "100"));
    CHECK(tk_click(sh, bb_t(sh, "ob.save_continue"))); tk_frames(sh, 4);
    CHECK_EQ_INT((int)head(wb, &s_b1, NULL, NULL, 0), 3);
    CHECK_EQ_INT(bb_brand_step(), 7);                 /* offers */
    CHECK(tk_click(sh, bb_t(sh, "brand.add_offer"))); tk_frames(sh, 3);
    CHECK(type_into(sh, bb_t(sh, "brand.f.offers.name"), 0, "\xD8\xAA\xD9\x88\xD8\xB1"));
    CHECK(type_into(sh, bb_t(sh, "brand.f.offers.valid_until"), 0, "1404/12/30"));   /* not a leap year */
    CHECK(bb_brand_draft()->products[0].valid_bad == BB_DIN_INVALID);
    CHECK(type_into(sh, bb_t(sh, "brand.f.offers.valid_until"), 0, "1403/12/30"));   /* leap Esfand */
    CHECK(!strcmp(bb_brand_draft()->products[0].valid_until, "2025-03-20") && !bb_brand_draft()->products[0].valid_bad);
    /* D4: the picker on the offer date opens on Esfand 1403; pick the 29th */
    {
        char pick[96];
        snprintf(pick, sizeof pick, "%s", bb_t(sh, "date.pick"));
        CHECK(tk_click(sh, pick));
        tk_frames(sh, 4);
        CHECK(tree_has(sh, bb_t(sh, "cal.jm.11")));
        snap(sh, "AUTH-04_offer-date-picker_fa-dark_1600x2600");
        {
            char day[64];
            snprintf(day, sizeof day, "\xDB\xB2\xDB\xB9 %s", bb_t(sh, "cal.jm.11"));   /* "۲۹ Esfand ..." */
            CHECK(tk_click_ex(sh, day, 1));
        }
        tk_frames(sh, 4);
        CHECK(!strcmp(bb_brand_draft()->products[0].valid_until, "2025-03-19"));
        CHECK(!tree_has(sh, bb_t(sh, "date.today")));   /* the pick closed the picker */
        CHECK(tk_click(sh, pick));
        tk_frames(sh, 4);
        CHECK(tree_has(sh, bb_t(sh, "cal.jm.11")));
        {
            char day[64];
            snprintf(day, sizeof day, "\xDB\xB3\xDB\xB0 %s", bb_t(sh, "cal.jm.11"));   /* 30 Esfand 1403 exists */
            CHECK(tk_click_ex(sh, day, 1));
        }
        tk_frames(sh, 4);
        CHECK(!strcmp(bb_brand_draft()->products[0].valid_until, "2025-03-20"));
        printf("R05-D4 picker opened on Esfand 1403, picked 29 then 30 (leap)\n");
    }
    CHECK(tk_click(sh, bb_t(sh, "ob.save_continue"))); tk_frames(sh, 4);
    CHECK_EQ_INT(bb_brand_last_rc(), BBF_OK);
    rev = head(wb, &s_b1, sha, data, sizeof data);
    CHECK_EQ_INT((int)rev, 4);
    CHECK(strstr(data, "\"valid_until\":\"2025-03-20\"") && strstr(data, "\"due\":\"2028-02-21\""));
    CHECK(tk_click(sh, bb_t(sh, "ob.continue"))); tk_frames(sh, 3);   /* equipment: unavailable */
    CHECK(tk_click(sh, bb_t(sh, "ob.skip"))); tk_frames(sh, 3);       /* constraints */
    CHECK_EQ_INT(bb_brand_step(), 10);                                 /* summary */
    snap(sh, "AUTH-04_summary_fa-dark_1600x2600");
    CHECK(tk_click(sh, bb_t(sh, "ob.finish")));
    tk_frames(sh, 4);
    CHECK_EQ_INT(bb_router_current(&st.router)->index, bb_router_find_id("BRAND-01"));
    printf("R05-D1 onboarding completed in FA/Jalali: due 1406/12/02 -> 2028-02-21, valid until 1403/12/30 -> 2025-03-20 (r%lld)\n", rev);

    /* ---- R05-D3 round trip */
    CHECK(click_tab(sh, (1 + BB_BR_GOALS)));
    tk_frames(sh, 2);
    CHECK(tk_click(sh, bb_t(sh, "brand.edit_section")));
    tk_frames(sh, 3);
    CHECK(!strcmp(value_of(sh, bb_t(sh, "brand.f.goals.due")), FA_1406_12_02));
    CHECK(!bb_brand_dirty());
    snap(sh, "BRAND-01_goal-date-edit_fa-dark_1600x2600");
    CHECK(type_into(sh, bb_t(sh, "brand.f.goals.due"), 0, "2028-02-21"));   /* old canonical text in a Jalali UI */
    CHECK(!bb_brand_dirty() && !bb_brand_draft()->goals[0].due_bad);
    blur(sh);
    CHECK(!strcmp(value_of(sh, bb_t(sh, "brand.f.goals.due")), FA_1406_12_02));   /* shown back in the user's calendar */
    bb_ui_state_set_locale(&st, BBF_LOCALE_EN);
    bb_ui_state_set_calendar(&st, 0);
    tk_frames(sh, 3);
    CHECK(!strcmp(value_of(sh, bb_t(sh, "brand.f.goals.due")), "2028/02/21"));
    snap(sh, "BRAND-01_goal-date-edit_en-dark_1600x2600");
    CHECK(type_into(sh, bb_t(sh, "brand.f.goals.due"), 0, "1406-12-02"));   /* a Jalali year with a Gregorian calendar */
    CHECK_EQ_INT(bb_brand_draft()->goals[0].due_bad, BB_DIN_RANGE);
    CHECK(tk_click(sh, bb_t(sh, "brand.save_revision")));
    tk_frames(sh, 3);
    CHECK_EQ_INT(bb_brand_last_rc(), BBF_E_ARG);
    CHECK(tree_has(sh, bb_t(sh, "date.v.range_gregorian")));
    CHECK_EQ_INT((int)head(wb, &s_b1, NULL, NULL, 0), 4);
    CHECK(tk_click(sh, bb_t(sh, "common.cancel")));
    tk_frames(sh, 3);
    CHECK_EQ_INT(bb_brand_editing(), -1);
    CHECK(click_tab(sh, (1 + BB_BR_VOICE)));
    tk_frames(sh, 2);
    CHECK(tk_click(sh, bb_t(sh, "brand.edit_section")));
    tk_frames(sh, 3);
    CHECK(type_into(sh, bb_t(sh, "brand.f.voice.tone"), 0, "calm"));
    CHECK(tk_click(sh, bb_t(sh, "brand.save_revision")));
    tk_frames(sh, 4);
    rev2 = head(wb, &s_b1, sha2, data2, sizeof data2);
    CHECK_EQ_INT((int)rev2, 5);
    {
        cJSON *x = cJSON_Parse(data), *y = cJSON_Parse(data2);
        char *gx = cJSON_PrintUnformatted(cJSON_GetObjectItem(x, "goals")), *gy = cJSON_PrintUnformatted(cJSON_GetObjectItem(y, "goals"));
        char *px = cJSON_PrintUnformatted(cJSON_GetObjectItem(x, "products")), *py = cJSON_PrintUnformatted(cJSON_GetObjectItem(y, "products"));
        CHECK(gx && gy && !strcmp(gx, gy) && px && py && !strcmp(px, py));
        cJSON_free(gx); cJSON_free(gy); cJSON_free(px); cJSON_free(py);
        cJSON_Delete(x); cJSON_Delete(y);
    }
    printf("R05-D3 round trip exact: FA 1406/12/02, EN 2028/02/21, canonical typed accepted; voice r%lld keeps dates byte-for-byte\n", rev2);

    bb_services_bind(NULL);
    bb_shell_destroy(sh);
    bbf_store_close(wa);
    bbf_store_close(wb);
    if (wa2) bbf_store_close(wa2);
    return CHECK_DONE("test_ui_brand_r05");
}
