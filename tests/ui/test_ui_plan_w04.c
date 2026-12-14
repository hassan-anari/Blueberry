/* PH03-W04-I01 — PLAN-01 Content Board and PLAN-04 Content Detail product controls on the REAL C storage (headless shell,
 * no fixture service). Every action goes through the page's own path (bb_content_board_act / bb_content_restore_rev /
 * bb_content_undo_now call exactly what the menu items and buttons call). Other-writer changes are labelled storage
 * calls. Output: PNG evidence in $BB_UI_EVIDENCE (W04_*.png), EN/FA x Dark/Light.
 *  P01 canonical stage move from the board (exact base) -> one new revision, success note
 *  P02 a non-edge is refused with its reason; nothing written
 *  P03 stale base (another writer changed the item after the board read it) -> refused, nothing written, board re-read
 *  P04 local approval (unlinked) binds the resulting revision; card badge; P05 revoke demotes to review
 *  P06 PLAN-04 stepper, exact compare, restore with confirmation (new revision, stage kept), atomic undo, undo refused
 *      after a newer change (target_changed_since_apply), stale restore base refused
 *  P07 linked workspace: unknown authority -> read-only notice, no quick add, New content disabled; verified role ->
 *      writes allowed, approval / restore / undo unavailable (W-2..W-5) with their reasons
 *  P08 media tile: an image asset of this device is drawn as the card / hero picture */
#include "bb_ui_testkit.h"
#include "bb_content.h"
#include "bb_present.h"
#include "bb_content_policy.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_content_policy.h"
#include "../../src/storage/bb_stg_policy.h"   /* native 1.6.0: N-12 writer is storage-private (composition root only) */
#include "w04_fixture.h"
#include <cJSON.h>
#include <stdio.h>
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
#define ACC "1e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define TEN "2f3a4b5c-6d7e-4f2a-8b3c-4d5e6f7a8b9c"
#define DEV "0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7a"

static int snap(bb_shell *sh, const char *name) {
    char path[512];
    snprintf(path, sizeof path, "%s/W04_%s.png", BB_UI_EVIDENCE, name);
    return bb_shell_write_png(sh, path);
}
static void go(bb_shell *sh, bb_ui_state *st, const char *path) {
    bbf_error e;
    bb_router_navigate_path(&st->router, path, &e);
    tk_frames(sh, 6);
}
static void go_content(bb_shell *sh, bb_ui_state *st, const char *id) {
    char p[96];
    snprintf(p, sizeof p, "work/content/%s", id);
    go(sh, st, "home");
    go(sh, st, p);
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
static unsigned state_of(bb_shell *sh, const char *name) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i = tk_find(sh, name, NULL);
    return i >= 0 ? t->nodes[i].state : 0xFFFFFFFFu;
}
/* PH03-W04-R01 D-1: the restore note is the localized template with LRI-isolated revision labels, and is clean UTF-8:
 * valid sequences, no double-encoded bytes (C3 A2 C2 .. = "\u00e2" + C1 control), no C1 control characters at all */
static void expect_restored(char *out, size_t cap, const char *tpl, long long from, long long to) {
    char a[32], b[32];
    size_t n = 0;
    int k = 0;
    snprintf(a, sizeof a, "\xE2\x81\xA6r%lld\xE2\x81\xA9", from);
    snprintf(b, sizeof b, "\xE2\x81\xA6r%lld\xE2\x81\xA9", to);
    while (*tpl && n + 1 < cap) {
        if (tpl[0] == '%' && tpl[1] == 's' && k < 2) {
            const char *x = k++ ? b : a;
            while (*x && n + 1 < cap) out[n++] = *x++;
            tpl += 2;
        } else out[n++] = *tpl++;
    }
    out[n] = 0;
}
static int utf8_clean(const char *s) {
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        int n = *p < 0x80 ? 0 : (*p & 0xE0) == 0xC0 ? 1 : (*p & 0xF0) == 0xE0 ? 2 : (*p & 0xF8) == 0xF0 ? 3 : -1, i;
        if (n < 0) return 0;
        if (p[0] == 0xC3 && p[1] == 0xA2) return 0;                 /* U+00E2: the first byte of a re-encoded E2 */
        if (p[0] == 0xC2 && p[1] >= 0x80 && p[1] <= 0x9F) return 0; /* C1 controls: the tail of a re-encoded sequence */
        for (i = 1; i <= n; i++) if ((p[i] & 0xC0) != 0x80) return 0;
        p += n + 1;
    }
    return 1;
}
static int visible_rect(bb_shell *sh, const char *name, int h) {
    cui_rect r;
    memset(&r, 0, sizeof r);
    if (tk_find(sh, name, &r) < 0) return 0;
    return r.w > 0 && r.y >= 0 && r.y + r.h <= (float)h;
}
static const char *bb_display_name_untitled_ws(bb_shell *sh) {
    static char u[96];
    bb_display_name(BBF_LOCALE_EN, BB_NAME_WORKSPACE, NULL, u, sizeof u);
    (void)sh;
    return u;
}
static int names_contain(bb_shell *sh, const char *needle) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].rect.w > 0 && t->nodes[i].name && strstr(t->nodes[i].name, needle)) return 1;
    return 0;
}
static int find_named_value(bb_shell *sh, const char *name, const char *value, cui_rect *r) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].rect.w > 0 && t->nodes[i].name && t->nodes[i].value && !strcmp(t->nodes[i].name, name) &&
            !strcmp(t->nodes[i].value, value)) { *r = t->nodes[i].rect; return i; }
    return -1;
}
static void set_look(bb_ui_state *st, int fa, int light) {
    bb_theme_cancel(&st->theme);
    bb_theme_set_mode(&st->theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(st, NULL);
    bb_ui_state_set_locale(st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
}
static long long head(bbf_store *s, const bbf_scope *sc, const char *id, char sha[65], char *stage, char *title) {
    bbf_error e;
    char *j = bbf_entity_get_json(s, sc, "content_item", id, &e);
    cJSON *o = j ? cJSON_Parse(j) : NULL, *d = o ? cJSON_GetObjectItem(o, "data") : NULL;
    long long rev = -1;
    if (o) {
        cJSON *r = cJSON_GetObjectItem(o, "rev"), *h = cJSON_GetObjectItem(o, "sha256"), *st = cJSON_GetObjectItem(d, "stage"),
              *t = cJSON_GetObjectItem(d, "title");
        rev = cJSON_IsNumber(r) ? (long long)r->valuedouble : -1;
        if (sha) bbf_strlcpy(sha, cJSON_IsString(h) ? h->valuestring : "", 65);
        if (stage) bbf_strlcpy(stage, cJSON_IsString(st) ? st->valuestring : "", 32);
        if (title) bbf_strlcpy(title, cJSON_IsString(t) ? t->valuestring : "", 200);
    }
    cJSON_Delete(o);
    bbf_free(j);
    return rev;
}
static long long revisions(bbf_store *s, const bbf_scope *sc, const char *id) {
    bbf_error e;
    char *j = bbf_entity_history_json(s, sc, "content_item", id, &e);
    cJSON *a = j ? cJSON_Parse(j) : NULL;
    long long n = a ? cJSON_GetArraySize(a) : -1;
    cJSON_Delete(a);
    bbf_free(j);
    return n;
}
/* labelled other writer: change the title on the exact head (stage untouched) */
static int other_title(bbf_store *s, const bbf_scope *sc, const char *id, const char *title) {
    char sha[65], stage[32], data[600], op[37];
    bbf_rev_ref ref;
    bbf_error e;
    long long rev = head(s, sc, id, sha, stage, NULL);
    snprintf(data, sizeof data, "{\"title\":\"%s\",\"stage\":\"%s\",\"format\":\"reel\",\"tags\":[\"Nature spots\"]}", title, stage);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    return bbf_entity_update(s, sc, "content_item", id, rev, sha, data, &ref, op, &e);
}
static const char *created(void) { return bb_content_last_created(); }

static int walk(bb_shell *sh, const char *id, const char *const *path) {
    int i;
    for (i = 0; path[i]; i++) {
        tk_frames(sh, 2);
        if (bb_content_board_act(sh, "move", id, path[i]) != BBF_OK) { printf("  walk %s refused: %s\n", path[i], bb_content_note()); return 0; }
    }
    return 1;
}
static void bump(bbf_ui_context *ctx) { ctx->generation++; }

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_ui_context ctx;
    bbf_paths p;
    bbf_store_config sc;
    bbf_store *wa, *wl;
    bbf_scope s1, sl;
    char root[600], wsa[37], wsl[37], a1[37], l1[37], tea[37], forest[37], promo[37], desert[37], sha[65], stage[32], title[200], why[300];
    long long rev, nrev;
    int i, fa, light;
    static const char *const to_review[] = { "planned", "scripting", "pre_production", "filming", "editing", "review", NULL };
    static const char *const to_editing[] = { "planned", "scripting", "pre_production", "filming", "editing", NULL };
    static const char *const to_filming[] = { "planned", "scripting", "pre_production", "filming", NULL };

    setvbuf(stdout, NULL, _IONBF, 0);
    crc_init();
    MKDIR(BB_UI_EVIDENCE);
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/ui-plan-w04-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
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
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_plan_w04");
    cui_a11y_enable(tk_ui(sh), true);
    bb_services_bind(&ctx);

    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Kooch Travel Studio", wsa, &e), BBF_OK);
    wa = bbf_store_open(&sc, wsa, &e);
    CHECK(wa != NULL);
    if (!wa) return CHECK_DONE("test_ui_plan_w04");
    CHECK_EQ_INT(bbf_brand_create(wa, "Kooch Travel", "fa", a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a1, &s1, &e), BBF_OK);
    ctx.workspace = wa;
    ctx.scope = s1;
    {   /* PH03-W04-R01: workspace / brand display names as the composition root provides them */
        static bbf_ui_workspace_ops wsops;
        static w04_ws_ops_user wsu;
        w04_ws_ops_init(&wsops, &wsu, &sc, wa);
        ctx.workspace_ops = &wsops;
    }
    bump(&ctx);
    go(sh, &st, "work/board");

    /* never-linked: local owner, every local control, no sign-in or expiry notice */
    CHECK(!tree_has(sh, bb_t(sh, "cnt.auth.stale")) && !tree_has(sh, bb_t(sh, "cnt.auth.awaiting_membership")));
    CHECK(tree_has(sh, bb_t(sh, "cnt.quick_add")));
    CHECK_EQ_INT(bb_content_quick_add(sh, "Best tea houses on the Chalus road"), BBF_OK);
    bbf_strlcpy(tea, created(), sizeof tea);
    CHECK_EQ_INT(bb_content_quick_add(sh, "Forest Walk: silence of the Hyrcanian"), BBF_OK);
    bbf_strlcpy(forest, created(), sizeof forest);
    CHECK_EQ_INT(bb_content_quick_add(sh, "Travel Promo: the journey"), BBF_OK);
    bbf_strlcpy(promo, created(), sizeof promo);
    CHECK_EQ_INT(bb_content_quick_add(sh, "Desert Road at dusk"), BBF_OK);
    bbf_strlcpy(desert, created(), sizeof desert);
    CHECK(bb_uuid_valid(tea) && bb_uuid_valid(forest) && bb_uuid_valid(promo) && bb_uuid_valid(desert));
    CHECK(other_title(wa, &s1, forest, "Forest Walk: silence of the Hyrcanian") == BBF_OK);   /* labelled: tags + format */
    CHECK(other_title(wa, &s1, promo, "Travel Promo: the journey") == BBF_OK);
    CHECK(other_title(wa, &s1, desert, "Desert Road at dusk") == BBF_OK);
    go(sh, &st, "home");
    go(sh, &st, "work/board");

    /* ---- P01 canonical move (exact base) */
    rev = head(wa, &s1, tea, sha, stage, NULL);
    CHECK(!strcmp(stage, "draft"));
    CHECK_EQ_INT(bb_content_board_act(sh, "move", tea, "planned"), BBF_OK);
    nrev = head(wa, &s1, tea, NULL, stage, NULL);
    CHECK(nrev == rev + 1 && !strcmp(stage, "planned"));
    CHECK(strstr(bb_content_note(), bb_t(sh, "cnt.moved")) != NULL);
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "cnt.stage.planned")));
    printf("W04-P01 done\n");

    /* ---- P02 non-edge refused, nothing written */
    rev = head(wa, &s1, tea, NULL, NULL, NULL);
    CHECK(bb_content_board_act(sh, "move", tea, "published") != BBF_OK);
    CHECK_EQ_INT(head(wa, &s1, tea, NULL, stage, NULL), rev);
    CHECK(!strcmp(stage, "planned"));
    CHECK(strstr(bb_content_note(), bb_t(sh, "cnt.action_refused")) != NULL);
    printf("W04-P02 done\n");

    /* ---- P03 stale base: another writer changes the item after the board read it */
    tk_frames(sh, 2);
    CHECK(other_title(wa, &s1, tea, "Best tea houses on the Chalus road (v2)") == BBF_OK);   /* no frame: the board still shows the old head */
    rev = head(wa, &s1, tea, sha, NULL, NULL);
    {
        long long nrevs = revisions(wa, &s1, tea);
        unsigned refusals = bb_content_move_refusals();
        CHECK(bb_content_board_act(sh, "move", tea, "scripting") != BBF_OK);
        CHECK_EQ_INT(head(wa, &s1, tea, NULL, stage, NULL), rev);          /* nothing written */
        CHECK_EQ_INT(revisions(wa, &s1, tea), nrevs);
        CHECK(!strcmp(stage, "planned"));
        CHECK(bb_content_move_refusals() == refusals + 1);
        CHECK(strstr(bb_content_note(), bb_t(sh, "cnt.why.stale_revision")) != NULL);
        tk_frames(sh, 3);
        CHECK(tree_has(sh, "Best tea houses on the Chalus road (v2)"));    /* re-read: the live head is shown */
        snap(sh, "PLAN-01_stale-refused_en-dark_1600x1000");
        CHECK_EQ_INT(bb_content_board_act(sh, "move", tea, "scripting"), BBF_OK);   /* recovery: acting on the live head */
    }
    printf("W04-P03 done\n");

    /* ---- P04 / P05 local approval and revocation */
    CHECK(walk(sh, promo, to_review));
    CHECK(walk(sh, forest, to_editing));
    CHECK(walk(sh, desert, to_filming));
    rev = head(wa, &s1, promo, sha, stage, NULL);
    CHECK(!strcmp(stage, "review"));
    tk_frames(sh, 2);
    CHECK_EQ_INT(bb_content_board_act(sh, "approve", promo, NULL), BBF_OK);
    CHECK_EQ_INT(head(wa, &s1, promo, sha, stage, NULL), rev + 1);
    CHECK(!strcmp(stage, "approved"));
    {
        bbf_rev_ref r;
        char *j = bbf_content_approval_state_json(wa, &s1, promo, &e);
        CHECK(j && strstr(j, "\"effective\":true"));
        BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
        bbf_free(j);
    }
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "cnt.appr.effective")));
    for (fa = 0; fa < 2; fa++)
        for (light = 0; light < 2; light++) {
            char n[96];
            set_look(&st, fa, light);
            tk_frames(sh, 4);
            snprintf(n, sizeof n, "PLAN-01_populated_%s-%s_1600x1000", fa ? "fa" : "en", light ? "light" : "dark");
            snap(sh, n);
        }
    set_look(&st, 0, 0);
    tk_frames(sh, 3);
    {   /* the stage menu of a card, opened with the pointer (keyboard: Tab to it and Enter) */
        cui_rect r = { 0, 0, 0, 0 };
        if (tk_find(sh, bb_t(sh, "cnt.move_menu"), &r) >= 0) {
            tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
            tk_frames(sh, 3);
            CHECK(tree_has(sh, bb_t(sh, "cnt.move_to")));
            snap(sh, "PLAN-01_stage-menu_en-dark_1600x1000");
            tk_key(sh, CUI_KEY_ESCAPE, 0);
            tk_frames(sh, 3);
        } else CHECK(0);
    }
    CHECK_EQ_INT(bb_content_board_act(sh, "revoke", promo, NULL), BBF_OK);
    CHECK_EQ_INT(head(wa, &s1, promo, NULL, stage, NULL), rev + 2);
    CHECK(!strcmp(stage, "review"));
    {
        char *j = bbf_content_approval_state_json(wa, &s1, promo, &e);
        CHECK(j && strstr(j, "\"effective\":false") && strstr(j, "\"revoked\""));
        bbf_free(j);
    }
    printf("W04-P04/P05 done\n");

    /* ---- P08 media tile (device-local image of this item) */
    CHECK_EQ_INT(add_image(wa, &s1, root, promo, 1), BBF_OK);
    CHECK_EQ_INT(add_image(wa, &s1, root, desert, 2), BBF_OK);
    CHECK_EQ_INT(add_image(wa, &s1, root, forest, 3), BBF_OK);
    go(sh, &st, "home");
    go(sh, &st, "work/board");
    tk_frames(sh, 2);
    CHECK_EQ_INT(bb_content_board_act(sh, "approve", promo, NULL), BBF_OK);   /* approved after its media was attached (an
                                                                                 asset write to approved content demotes it) */
    tk_frames(sh, 4);
    snap(sh, "PLAN-01_media_en-dark_1600x1000");
    printf("W04-P08 done\n");

    /* ---- P06 PLAN-04: stepper, compare, restore + confirmation, undo, refused undo, stale restore */
    CHECK(other_title(wa, &s1, desert, "Desert Road at dusk: the long way") == BBF_OK);   /* labelled: a newer title */
    go_content(sh, &st, desert);
    CHECK(tree_has(sh, bb_t(sh, "cnt.stepper")));
    CHECK(tree_has(sh, bb_t(sh, "cnt.step.filming")));
    CHECK(state_of(sh, bb_t(sh, "cnt.change_stage")) != 0xFFFFFFFFu && !(state_of(sh, bb_t(sh, "cnt.change_stage")) & CUI_A11Y_DISABLED));
#ifndef BB_ENG_DIRECTOR_STUDIO
    CHECK(state_of(sh, bb_t(sh, "cnt.open_director")) & CUI_A11Y_DISABLED);   /* truthful: not in this build */
#else
    CHECK(!(state_of(sh, bb_t(sh, "cnt.open_director")) & CUI_A11Y_DISABLED));   /* BB-PRODUCT-I01: exact-UUID launch */
#endif
    rev = head(wa, &s1, desert, sha, stage, title);
    CHECK(!strcmp(title, "Desert Road at dusk: the long way") && !strcmp(stage, "filming"));
    bb_content_rev_tab(0);
    tk_frames(sh, 3);
    CHECK_EQ_INT(bb_content_compare_rev(sh, 2), BBF_OK);   /* r2: "Desert Road at dusk" with tags */
    CHECK(bb_content_compare_diffs() >= 2);                /* title and stage differ from the head */
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "cnt.comparing")));
    snap(sh, "PLAN-04_compare_en-dark_1600x1000");
    CHECK_EQ_INT(bb_content_restore_rev(sh, 2, 0), BBF_OK);   /* confirmation shown, nothing written yet */
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "cnt.restore_confirm")));
    CHECK_EQ_INT(head(wa, &s1, desert, NULL, NULL, NULL), rev);
    snap(sh, "PLAN-04_restore-confirm_en-dark_1600x1000");
    tk_key(sh, CUI_KEY_ESCAPE, 0);
    tk_frames(sh, 3);
    CHECK_EQ_INT(bb_content_restore_rev(sh, 2, 1), BBF_OK);
    nrev = head(wa, &s1, desert, NULL, stage, title);
    CHECK(nrev == rev + 1 && !strcmp(title, "Desert Road at dusk") && !strcmp(stage, "filming"));   /* new revision; stage kept */
    CHECK(bb_content_undo_available());
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "cnt.prov_restore")));
    {   /* PH03-W04-R01 D-1 (EN): exact localized sentence, clean UTF-8, drawn on the restored page */
        char want[300];
        expect_restored(want, sizeof want, bb_t(sh, "cnt.restored_fmt"), 2, nrev);
        CHECK(!strcmp(bb_content_note(), want));
        CHECK(utf8_clean(bb_content_note()));
        CHECK(strstr(bb_content_note(), "Restored ") == bb_content_note());
        CHECK(tree_has(sh, want));
        /* F-2: the one Undo control is next to the note, on screen at 1600 x 1000 (not after the revision list) */
        CHECK(visible_rect(sh, bb_t(sh, "cnt.undo_restore"), 1000));
        CHECK(tk_find_ex(sh, bb_t(sh, "cnt.undo_restore"), 1, 0, NULL) < 0);
        printf("W04R-D1 en note=\"%s\"\n", bb_content_note());
    }
    snap(sh, "PLAN-04_restored_en-dark_1600x1000");
    CHECK_EQ_INT(bb_content_undo_now(sh), BBF_OK);
    CHECK(head(wa, &s1, desert, NULL, NULL, title) == nrev + 1 && !strcmp(title, "Desert Road at dusk: the long way"));
    /* undo refused after a newer change: nothing overwritten */
    CHECK_EQ_INT(bb_content_restore_rev(sh, 2, 1), BBF_OK);
    CHECK(other_title(wa, &s1, desert, "Desert Road: edited elsewhere") == BBF_OK);
    rev = head(wa, &s1, desert, NULL, NULL, NULL);
    CHECK(bb_content_undo_now(sh) != BBF_OK);
    CHECK(head(wa, &s1, desert, NULL, NULL, title) == rev && !strcmp(title, "Desert Road: edited elsewhere"));
    why[0] = 0;
    bbf_strlcpy(why, bb_content_note(), sizeof why);
    CHECK(strstr(why, bb_t(sh, "cnt.why.target_changed_since_apply")) != NULL);
    /* stale restore base: the page shows an older head than storage */
    tk_frames(sh, 3);
    CHECK(other_title(wa, &s1, desert, "Desert Road: another change") == BBF_OK);
    rev = head(wa, &s1, desert, NULL, NULL, NULL);
    CHECK(bb_content_restore_rev(sh, 2, 1) != BBF_OK);
    CHECK_EQ_INT(head(wa, &s1, desert, NULL, NULL, NULL), rev);
    CHECK(strstr(bb_content_note(), bb_t(sh, "cnt.why.stale_base")) != NULL || strstr(bb_content_note(), bb_t(sh, "cnt.why.stale_revision")) != NULL);
    {   /* PH03-W04-R01 D-1 (FA): the page re-read the head after the refusal; the retry restores and the note is the FA
         * sentence (not the EN one, no mojibake), on the real restored page; then undo (the head returns exactly) */
        char want[300], before[200];
        long long frev;
        set_look(&st, 1, 0);
        tk_frames(sh, 4);
        head(wa, &s1, desert, NULL, NULL, before);
        CHECK_EQ_INT(bb_content_restore_rev(sh, 2, 1), BBF_OK);
        frev = head(wa, &s1, desert, NULL, NULL, title);
        CHECK(frev == rev + 1 && !strcmp(title, "Desert Road at dusk"));
        expect_restored(want, sizeof want, bb_t(sh, "cnt.restored_fmt"), 2, frev);
        CHECK(!strcmp(bb_content_note(), want));
        CHECK(utf8_clean(bb_content_note()));
        CHECK(strcmp(bb_t(sh, "cnt.restored_fmt"), bb_tr(BBF_LOCALE_EN, "cnt.restored_fmt")) != 0);   /* really the FA string */
        CHECK(strstr(bb_content_note(), "Restored") == NULL);
        tk_frames(sh, 3);
        CHECK(tree_has(sh, want));
        CHECK(visible_rect(sh, bb_t(sh, "cnt.undo_restore"), 1000));
        printf("W04R-D1 fa note=\"%s\"\n", bb_content_note());
        snap(sh, "PLAN-04_restored_fa-dark_1600x1000");
        CHECK_EQ_INT(bb_content_undo_now(sh), BBF_OK);
        CHECK(head(wa, &s1, desert, NULL, NULL, title) == frev + 1 && !strcmp(title, before));
        CHECK(utf8_clean(bb_content_note()));
        set_look(&st, 0, 0);
        tk_frames(sh, 3);
    }
    go_content(sh, &st, promo);
    CHECK(tree_has(sh, bb_t(sh, "cnt.approval_effective")));
    for (fa = 0; fa < 2; fa++)
        for (light = 0; light < 2; light++) {
            char n[96];
            set_look(&st, fa, light);
            tk_frames(sh, 4);
            snprintf(n, sizeof n, "PLAN-04_approved_%s-%s_1600x1000", fa ? "fa" : "en", light ? "light" : "dark");
            snap(sh, n);
        }
    set_look(&st, 0, 0);
    printf("W04-P06 done\n");

    /* ---- P09 (PH03-W04-R01) shared presentation adoption: bb_board_* columns, card footer containment, local
     * timestamps, display names, PLAN-04 page title / context */
    go(sh, &st, "home");
    go(sh, &st, "work/board");
    {
        int sc = -1, fa9;
        float cw = 0.0f;
        cui_rect card_r, foot_r;
        memset(&card_r, 0, sizeof card_r);   /* MinGW -O3 -Wmaybe-uninitialized: tk_find writes them only on a hit */
        memset(&foot_r, 0, sizeof foot_r);
        bb_content_board_layout(&sc, &cw);
        CHECK(cw >= 240.0f && cw <= 320.0f);   /* the shared 240..320 px rule; scroll only when the columns cannot fit */
        printf("W04R-B board 1600x1000 scroll=%d colw=%.0f\n", sc, (double)cw);
        /* F-1: the stage menu of a card is inside its card frame (the frame is one a11y-less box: check by geometry) */
        {
            const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
            int ci = tk_find_ex(sh, bb_t(sh, "cnt.open"), 0, 1, &card_r);
            const char *ct = ci >= 0 ? t->nodes[ci].name + strlen(bb_t(sh, "cnt.open")) + 1 : "";
            CHECK(ci >= 0);
            CHECK(find_named_value(sh, bb_t(sh, "cnt.move_menu"), ct, &foot_r) >= 0);
            printf("W04R-F1 title=\"%s\"\n", ct);
            /* the menu sits directly under the open control, within the card's width (the shared frame wraps both) */
            CHECK(foot_r.x >= card_r.x - 1.0f && foot_r.x + foot_r.w <= card_r.x + card_r.w + 1.0f);
            CHECK(foot_r.y >= card_r.y + card_r.h - 1.0f && foot_r.y < card_r.y + card_r.h + 12.0f);
        }
        printf("W04R-F1 card=(%.0f,%.0f %.0fx%.0f) menu=(%.0f,%.0f %.0fx%.0f)\n", (double)card_r.x, (double)card_r.y, (double)card_r.w,
               (double)card_r.h, (double)foot_r.x, (double)foot_r.y, (double)foot_r.w, (double)foot_r.h);
        /* S-03 / S-02: no "UTC" timestamps, no workspace / brand id on the page */
        {
            char wid[9], bid[9];
            bbf_strlcpy(wid, wsa, sizeof wid);
            bbf_strlcpy(bid, a1, sizeof bid);
            CHECK(!names_contain(sh, " UTC"));
            CHECK(!names_contain(sh, wid) && !names_contain(sh, bid));
            CHECK(tree_has(sh, "Kooch Travel Studio"));   /* the open workspace by its display name (BB-UX02 S-02) */
            CHECK(!tree_has(sh, bb_display_name_untitled_ws(sh)));
        }
        for (fa9 = 0; fa9 < 2; fa9++) {
            char n[96];
            set_look(&st, fa9, 0);
            tk_frames(sh, 4);
            CHECK(!names_contain(sh, " UTC"));
            snprintf(n, sizeof n, "PLAN-01_r01_%s-dark_1600x1000", fa9 ? "fa" : "en");
            snap(sh, n);
        }
        set_look(&st, 0, 0);
        /* responsive overflow: 1280 x 720 keeps 240 px columns and scrolls horizontally only because they do not fit */
        CHECK_EQ_INT(bb_shell_resize(sh, 1280, 720, 1.0f), BBF_OK);
        tk_frames(sh, 6);
        bb_content_board_layout(&sc, &cw);
        CHECK(cw >= 240.0f && cw <= 320.0f);
        printf("W04R-B board 1280x720 scroll=%d colw=%.0f\n", sc, (double)cw);
        snap(sh, "PLAN-01_r01_en-dark_1280x720");
        CHECK_EQ_INT(bb_shell_resize(sh, 1600, 1000, 1.0f), BBF_OK);
        tk_frames(sh, 6);
        /* PLAN-04-3: the detail page title is the page's own; the item title is the hero heading, not repeated as a
         * "Content board / <title>" page title */
        go_content(sh, &st, desert);
        {
            char t[400] = "", sub[300] = "";
            CHECK_EQ_INT(bb_content_header(sh, bb_router_find_id("PLAN-04"), t, sizeof t, sub, sizeof sub), 0);
            CHECK(t[0] == 0);
            CHECK(!names_contain(sh, " UTC"));
            snap(sh, "PLAN-04_r01_en-dark_1600x1000");
        }
    }
    printf("W04-P09 done\n");

    /* ---- P07 linked workspace: authority-driven read-only, linked approval / restore / undo unavailable */
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Shared Studio", wsl, &e), BBF_OK);
    wl = bbf_store_open(&sc, wsl, &e);
    CHECK(wl != NULL);
    if (!wl) return CHECK_DONE("test_ui_plan_w04");
    CHECK_EQ_INT(bbf_brand_create(wl, "Shared Brand", "en", l1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wl, l1, &sl, &e), BBF_OK);
    {
        char lid[37], op[37];
        bbf_rev_ref ref;
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_entity_create(wl, &sl, "content_item", NULL, "{\"title\":\"Shared reel\",\"stage\":\"draft\"}", lid, &ref, op, &e), BBF_OK);
        CHECK_EQ_INT(bbf_sync_link(wl, ACC, TEN, DEV, &e), BBF_OK);
        ctx.workspace = wl;
        ctx.scope = sl;
        bump(&ctx);
        go(sh, &st, "home");
        go(sh, &st, "work/board");
        CHECK(tree_has(sh, bb_t(sh, "cnt.auth.awaiting_membership")));
        CHECK(!tree_has(sh, bb_t(sh, "cnt.quick_add")));
        CHECK(state_of(sh, bb_t(sh, "home.new_content")) & CUI_A11Y_DISABLED);
        CHECK(bb_content_board_act(sh, "move", lid, "planned") != BBF_OK);    /* storage refuses: unknown authority */
        snap(sh, "PLAN-01_linked-awaiting_en-dark_1600x1000");
        CHECK_EQ_INT(bb_store_set_authority(wl, "admin", 1, ACC, 0, &e), BBF_OK);   /* the composition root's verified /me (storage-private writer, native 1.6.0 O-1) */
        go(sh, &st, "home");
        go(sh, &st, "work/board");
        CHECK(!tree_has(sh, bb_t(sh, "cnt.auth.awaiting_membership")));
        CHECK(tree_has(sh, bb_t(sh, "cnt.quick_add")));
        CHECK(walk(sh, lid, to_review));
        go_content(sh, &st, lid);
        CHECK(tree_has(sh, bb_t(sh, "cnt.approve_linked_unavailable")));
        CHECK(state_of(sh, bb_t(sh, "cnt.approve")) & CUI_A11Y_DISABLED);
        CHECK(tree_has(sh, bb_t(sh, "cnt.restore_linked_unavailable")));
        snap(sh, "PLAN-04_linked_en-dark_1600x1000");
        bbf_store_close(wl);
    }
    printf("W04-P07 done\n");

    ctx.workspace = NULL;
    bump(&ctx);
    tk_frames(sh, 2);
    bb_shell_destroy(sh);
    bbf_store_close(wa);
    printf("ui_plan_w04=checked real_storage=1 fixture=0 server=none\n");
    (void)i;
    return CHECK_DONE("test_ui_plan_w04");
}
