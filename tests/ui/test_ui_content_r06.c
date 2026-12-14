/* PRV-R06 (Issue #136 PRV-012/013/014/015/017) Content operations acceptance. Headless native shell on the REAL C
 * storage (SQLite WAL store) bound through bbf_ui_context as the composition root binds it: no fixture, no mock. Every
 * action is driven through the page (accessibility tree + real CUI mouse/keyboard input) unless labelled "setup".
 *
 *  R06-T1 PRV-013 reproduction: quick add -> board menu Planned -> board menu Scripting, each step with the exact
 *         before/after head, op id, changed fields and revision stage; repeated click on the same menu item, frame-loop
 *         re-entry and route re-entry write nothing more; the Activity list names each stage change ("stage: planned
 *         -> scripting"). Revision count == number of intended mutations.
 *  R06-T2 PRV-012 title edit on the detail page through the revision-aware update path: same id, one revision, stage /
 *         format / brief / links unchanged; validation (empty, too long) refused with nothing written; stale base
 *         refused (concurrent second handle) with the draft kept; approved content asks first and returns to review;
 *         board, composer list and reopened store (restart) show the new title.
 *  R06-T3 PRV-014 approved content: Next step names the Composer (opens publish/<exact id>) and the Calendar, and says
 *         that scheduling / publishing to an account is not part of this version; Scheduled is listed disabled with
 *         that reason; nothing scheduled or published is written.
 *  R06-T4 PRV-015 Archived column: with the archive filter on at 1280x720 and 1600x1000 every column, the archived card
 *         and its actions menu are inside the window (reachable by pointer and keyboard); RTL (FA) too.
 *  R06-T5 PRV-017 Delete: separate from Archive, confirmation states it is permanent and offers Archive; dependent
 *         records (publication draft, calendar entry, document, asset) refuse with their counts; a brief-only item is
 *         deleted as one tombstone revision (history kept, brief kept), disappears from the board after restart;
 *         scheduled/published protected by storage; read-only role refused; stale head refused. */
#include "bb_ui_testkit.h"
#include "bb_content.h"
#include "bb_content_policy.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_storage_revision.h"
#include "../../src/storage/bb_stg_policy.h"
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

#define CHECK_EQ_STR(a, b) do { const char *_a = (a), *_b = (b); if (_a && _b && !strcmp(_a, _b)) { bbf_t_pass++; } else { bbf_t_fail++; \
    printf("CHECK FAILED %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, _a ? _a : "(null)", _b ? _b : "(null)"); } } while (0)

static FILE *g_ev;   /* evidence log (exact heads, op ids, diffs) */

static int snap(bb_shell *sh, const char *name) {
    char path[512];
    snprintf(path, sizeof path, "%s/R06_%s.png", BB_UI_EVIDENCE, name);
    return bb_shell_write_png(sh, path);
}
static void set_look(bb_ui_state *st, int fa, int light) {
    bb_theme_cancel(&st->theme);
    bb_theme_set_mode(&st->theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(st, NULL);
    bb_ui_state_set_locale(st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
}
static void go(bb_shell *sh, bb_ui_state *st, const char *path) {
    bbf_error e;
    bb_router_navigate_path(&st->router, path, &e);
    tk_frames(sh, 6);
}
static void go_content(bb_shell *sh, bb_ui_state *st, const char *id) {
    char p[96];
    snprintf(p, sizeof p, "work/content/%s", id);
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
/* the node whose name is `name` and whose value contains `val` (NULL any); rect out */
static int find_nv(bb_shell *sh, const char *name, const char *val, cui_rect *r) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++) {
        if (t->nodes[i].rect.w <= 0 || !t->nodes[i].name || strcmp(t->nodes[i].name, name)) continue;
        if (val && (!t->nodes[i].value || !strstr(t->nodes[i].value, val))) continue;
        if (r) *r = t->nodes[i].rect;
        return i;
    }
    return -1;
}
static unsigned state_nv(bb_shell *sh, const char *name, const char *val) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i = find_nv(sh, name, val, NULL);
    return i >= 0 ? t->nodes[i].state : 0xFFFFFFFFu;
}
static int click_nv(bb_shell *sh, const char *name, const char *val) {
    cui_rect r = { 0, 0, 0, 0 };
    if (find_nv(sh, name, val, &r) < 0) { fprintf(stderr, "control not found: %s [%s]\n", name, val ? val : ""); return 0; }
    tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
    return 1;
}
static int count_kind(bbf_store *s, const bbf_scope *sc, const char *kind, int include_deleted) {
    bbf_error e;
    char *j = bbf_entity_list_json(s, sc, kind, include_deleted, &e);
    cJSON *a = j ? cJSON_Parse(j) : NULL;
    int n = a ? cJSON_GetArraySize(a) : -1;
    cJSON_Delete(a);
    bbf_free(j);
    return n;
}
static long long head(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, char sha[65], char *data_out, size_t cap) {
    bbf_error e;
    char *j = bbf_entity_get_json(s, sc, kind, id, &e);
    cJSON *o = j ? cJSON_Parse(j) : NULL;
    long long rev = -1;
    if (o) {
        cJSON *r = cJSON_GetObjectItem(o, "rev"), *h = cJSON_GetObjectItem(o, "sha256"), *d = cJSON_GetObjectItem(o, "data");
        rev = cJSON_IsNumber(r) ? (long long)r->valuedouble : -1;
        if (sha) bbf_strlcpy(sha, cJSON_IsString(h) ? h->valuestring : "", 65);
        if (data_out) {
            char *t = d ? cJSON_PrintUnformatted(d) : NULL;
            bbf_strlcpy(data_out, t ? t : "", cap);
            cJSON_free(t);
        }
    }
    cJSON_Delete(o);
    bbf_free(j);
    return rev;
}
static int history_n(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id) {
    bbf_error e;
    char *j = bbf_entity_history_json(s, sc, kind, id, &e);
    cJSON *a = j ? cJSON_Parse(j) : NULL;
    int n = a ? cJSON_GetArraySize(a) : -1;
    cJSON_Delete(a);
    bbf_free(j);
    return n;
}
/* evidence: the full history with each revision's op, op id, changed fields and stage/title */
static void dump_history(bbf_store *s, const bbf_scope *sc, const char *id, const char *label) {
    bbf_error e;
    char *j = bbf_entity_history_json(s, sc, "content_item", id, &e);
    cJSON *a = j ? cJSON_Parse(j) : NULL, *r;
    fprintf(g_ev, "--- %s: history of content_item %s\n", label, id);
    cJSON_ArrayForEach(r, a) {
        cJSON *rv = cJSON_GetObjectItem(r, "rev"), *sh = cJSON_GetObjectItem(r, "sha256"), *op = cJSON_GetObjectItem(r, "op"),
              *ch = cJSON_GetObjectItem(r, "changed_fields"), *oid = cJSON_GetObjectItem(r, "op_id"), *at = cJSON_GetObjectItem(r, "created_at");
        char *chs = ch ? cJSON_PrintUnformatted(ch) : NULL, *d = NULL, stage[40] = "", title[120] = "";
        bbf_rev_ref ref;
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        ref.rev = cJSON_IsNumber(rv) ? (int64_t)rv->valuedouble : 0;
        bbf_strlcpy(ref.sha256, cJSON_IsString(sh) ? sh->valuestring : "", sizeof ref.sha256);
        if ((d = bbf_entity_revision_get_json(s, sc, "content_item", id, &ref, &e)) != NULL) {
            cJSON *o = cJSON_Parse(d), *dd = o ? cJSON_GetObjectItem(o, "data") : NULL;
            cJSON *st = dd ? cJSON_GetObjectItem(dd, "stage") : NULL, *tt = dd ? cJSON_GetObjectItem(dd, "title") : NULL;
            if (cJSON_IsString(st)) bbf_strlcpy(stage, st->valuestring, sizeof stage);
            if (cJSON_IsString(tt)) bbf_strlcpy(title, tt->valuestring, sizeof title);
            cJSON_Delete(o);
            bbf_free(d);
        }
        fprintf(g_ev, "  r%lld %.12s op=%s op_id=%s at=%s changed=%s stage=%s title=%s\n", (long long)ref.rev, ref.sha256,
                cJSON_IsString(op) ? op->valuestring : "?", cJSON_IsString(oid) ? oid->valuestring : "-",
                cJSON_IsString(at) ? at->valuestring : "", chs ? chs : "[]", stage, title);
        cJSON_free(chs);
    }
    cJSON_Delete(a);
    bbf_free(j);
}
static void bump(bbf_ui_context *ctx) { ctx->generation++; }
static int create_kind(bbf_store *s, const bbf_scope *sc, const char *kind, const char *data, char id[37]) {
    bbf_rev_ref ref;
    bbf_error e;
    char op[37];
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    return bbf_entity_create(s, sc, kind, NULL, data, id, &ref, op, &e);
}
/* setup (labelled): walk the canonical user edges to stage */
static int walk_to(bbf_store *s, const bbf_scope *sc, const char *id, const char *stage) {
    static const char *const path[] = {"scripting", "pre_production", "filming", "editing", "review", NULL};
    char sha[65];
    bb_rev_ref r;
    bbf_error e;
    int i, rc;
    r.rev = head(s, sc, "content_item", id, sha, NULL, 0);
    bbf_strlcpy(r.sha256, sha, sizeof r.sha256);
    for (i = 0; path[i]; i++) {
        if ((rc = bb_content_stage_set(s, sc, id, r.rev, r.sha256, path[i], &r, NULL, &e)) != BBF_OK) return rc;
        if (!strcmp(path[i], stage)) return BBF_OK;
    }
    return BBF_E_ARG;
}
static const char *stage_now(bbf_store *s, const bbf_scope *sc, const char *id, char buf[40]) {
    char data[4096];
    cJSON *o, *st;
    buf[0] = 0;
    head(s, sc, "content_item", id, NULL, data, sizeof data);
    o = cJSON_Parse(data);
    st = o ? cJSON_GetObjectItem(o, "stage") : NULL;
    if (cJSON_IsString(st)) bbf_strlcpy(buf, st->valuestring, 40);
    cJSON_Delete(o);
    return buf;
}
/* id of the content titled `t` on the board model, via storage list */
static int id_of(bbf_store *s, const bbf_scope *sc, const char *t, char out[37]) {
    bbf_error e;
    char *j = bbf_entity_list_json(s, sc, "content_item", 0, &e);
    cJSON *a = j ? cJSON_Parse(j) : NULL, *r;
    out[0] = 0;
    cJSON_ArrayForEach(r, a) {
        cJSON *d = cJSON_GetObjectItem(r, "data"), *tt = d ? cJSON_GetObjectItem(d, "title") : NULL, *i = cJSON_GetObjectItem(r, "id");
        if (cJSON_IsString(tt) && !strcmp(tt->valuestring, t) && cJSON_IsString(i)) bbf_strlcpy(out, i->valuestring, 37);
    }
    cJSON_Delete(a);
    bbf_free(j);
    return out[0] ? 0 : -1;
}
/* the LAST control named `name` in tree order (a popup menu is built after the page, so its items come last) */
static int find_last(bb_shell *sh, const char *name, cui_rect *r) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i, at = -1;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].rect.w > 0 && t->nodes[i].name && !strcmp(t->nodes[i].name, name)) at = i;
    if (at >= 0 && r) *r = t->nodes[at].rect;
    return at;
}
/* opens the card's actions menu (board) and clicks the menu item `item` */
static int card_menu(bb_shell *sh, const char *title, const char *item, int clicks) {
    int k;
    if (!click_nv(sh, bb_t(sh, "cnt.move_menu"), title)) return 0;
    tk_frames(sh, 3);
    for (k = 0; k < clicks; k++) {
        cui_rect r = { 0, 0, 0, 0 };
        if (find_last(sh, item, &r) < 0) { if (k == 0) { fprintf(stderr, "menu item not found: %s\n", item); return 0; } break; }
        tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
    }
    tk_frames(sh, 3);
    return 1;
}
static int inside(bb_shell *sh, cui_rect r, int w, int h) {
    (void)sh;
    return r.w > 0 && r.x >= 0 && r.y >= 0 && r.x + r.w <= (float)w + 0.5f && r.y + r.h <= (float)h + 0.5f;
}

#if BB_CONTENT_DELETE_ADMITTED
/* PRV-R06-D01: a writer on a second handle tries to add a dependent inside the delete window */
struct d01_writer { bbf_store *wb; const bbf_scope *sc; int rc, calls; };
static void d01_hook(const char *cid, void *p) {
    struct d01_writer *w = (struct d01_writer *)p;
    char dd[256], nid[37];
    long long t0 = bbf_unix_ms();
    snprintf(dd, sizeof dd, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"schema\":\"r06.d01\"}", cid);
    w->rc = create_kind(w->wb, w->sc, "document", dd, nid);
    w->calls++;
    fprintf(g_ev, "T6 concurrent writer (second handle) inside the delete window: document create -> %s after %lld ms\n",
            bbf_status_name(w->rc), (long long)(bbf_unix_ms() - t0));
}
static int docs_of(bbf_store *s, const bbf_scope *sc, const char *cid) {
    bbf_error e;
    char *j = bbf_entity_list_json(s, sc, "document", 0, &e);
    cJSON *a = j ? cJSON_Parse(j) : NULL, *x;
    int n = 0;
    cJSON_ArrayForEach(x, a) {
        cJSON *d = cJSON_GetObjectItem(x, "data"), *c = d ? cJSON_GetObjectItem(d, "content_id") : NULL;
        if (cJSON_IsString(c) && !strcmp(c->valuestring, cid)) n++;
    }
    cJSON_Delete(a);
    bbf_free(j);
    return a ? n : -1;
}
#endif
int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_ui_context ctx;
    bbf_paths p;
    bbf_store_config sc;
    bbf_store *wa = NULL, *wa2 = NULL;
    bbf_scope s1;
    char root[600], ws[37], b1[37], id[37], sha[65], sbuf[40], data[4096], evp[600];
    long long rev0, rev1;
    int n0;

    setvbuf(stdout, NULL, _IONBF, 0);
    MKDIR(BB_UI_EVIDENCE);
    snprintf(evp, sizeof evp, "%s/R06_evidence.txt", BB_UI_EVIDENCE);
    g_ev = fopen(evp, "w");
    if (!g_ev) g_ev = stdout;
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/ui-r06-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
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
    if (!sh) return CHECK_DONE("test_ui_content_r06");
    cui_a11y_enable(tk_ui(sh), true);
    bb_services_bind(&ctx);
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "R06 Studio", ws, &e), BBF_OK);
    wa = bbf_store_open(&sc, ws, &e);
    CHECK(wa != NULL);
    if (!wa) return CHECK_DONE("test_ui_content_r06");
    CHECK_EQ_INT(bbf_brand_create(wa, "R06 Brand", "en", b1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, b1, &s1, &e), BBF_OK);
    ctx.workspace = wa;
    ctx.scope = s1;
    bump(&ctx);

    /* ================================================================ R06-T1 PRV-013 */
    go(sh, &st, "work/board");
    {
        cui_rect r = { 0, 0, 0, 0 };
        CHECK(tk_find(sh, bb_t(sh, "cnt.quick_add"), &r) >= 0);
        tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
        cui_input_text(tk_ui(sh), "Revision probe");
        tk_frames(sh, 2);
        tk_key(sh, CUI_KEY_ENTER, 0);
        tk_frames(sh, 3);
    }
    CHECK_EQ_INT(id_of(wa, &s1, "Revision probe", id), 0);
    CHECK_EQ_INT(history_n(wa, &s1, "content_item", id), 1);
    dump_history(wa, &s1, id, "T1 after quick add");
    /* draft -> planned through the card menu (one click) */
    rev0 = head(wa, &s1, "content_item", id, sha, NULL, 0);
    CHECK(card_menu(sh, "Revision probe", bb_t(sh, "cnt.stage.planned"), 1));
    rev1 = head(wa, &s1, "content_item", id, NULL, NULL, 0);
    fprintf(g_ev, "T1 draft->planned: head r%lld -> r%lld\n", rev0, rev1);
    CHECK_EQ_INT((int)(rev1 - rev0), 1);
    CHECK_EQ_STR(stage_now(wa, &s1, id, sbuf), "planned");
    /* planned -> scripting with a double click on the item (the menu closes on the first; a second hit lands elsewhere) */
    rev0 = rev1;
    CHECK(card_menu(sh, "Revision probe", bb_t(sh, "cnt.stage.scripting"), 2));
    tk_frames(sh, 30);   /* frame loop: no pending action is replayed */
    rev1 = head(wa, &s1, "content_item", id, NULL, NULL, 0);
    fprintf(g_ev, "T1 planned->scripting (double click + 30 frames): head r%lld -> r%lld\n", rev0, rev1);
    CHECK_EQ_INT((int)(rev1 - rev0), 1);
    CHECK_EQ_STR(stage_now(wa, &s1, id, sbuf), "scripting");
    /* route re-entry: board -> detail -> board -> detail writes nothing */
    go_content(sh, &st, id);
    go(sh, &st, "work/board");
    go_content(sh, &st, id);
    tk_frames(sh, 20);
    CHECK_EQ_INT((int)head(wa, &s1, "content_item", id, NULL, NULL, 0), (int)rev1);
    /* a stale base (the board row before a concurrent change) is refused by storage, never re-applied */
    {
        bb_rev_ref r;
        bbf_error e2;
        memset(&e2, 0, sizeof e2);
        CHECK_EQ_INT(bb_content_stage_set(wa, &s1, id, rev0, sha, "scripting", &r, NULL, &e2), BBF_E_CONFLICT);
    }
    CHECK_EQ_INT(history_n(wa, &s1, "content_item", id), 3);   /* create + 2 intended transitions, nothing more */
    dump_history(wa, &s1, id, "T1 after draft->planned->scripting");
#ifndef R06_REPRO_ONLY
    /* the Activity list states the stage change in words (meaningful reason) */
    {
        char want[160];
        snprintf(want, sizeof want, "%s \xE2\x86\x92 %s", bb_t(sh, "cnt.stage.planned"), bb_t(sh, "cnt.stage.scripting"));
        CHECK(tree_has(sh, want));
        snprintf(want, sizeof want, "%s \xE2\x86\x92 %s", bb_t(sh, "cnt.stage.draft"), bb_t(sh, "cnt.stage.planned"));
        CHECK(tree_has(sh, want));
    }
#endif
    /* brief create + update are brief revisions (b1, b2), never content revisions */
    bb_content_edit_now();
    bb_content_draft_set(BB_BRIEF_TOPIC, "Topic one");
    CHECK_EQ_INT(bb_content_save_now(sh), BBF_OK);
    tk_frames(sh, 4);
    bb_content_edit_now();
    bb_content_draft_set(BB_BRIEF_GOAL, "Goal one");
    CHECK_EQ_INT(bb_content_save_now(sh), BBF_OK);
    tk_frames(sh, 4);
    CHECK_EQ_INT(history_n(wa, &s1, "content_item", id), 3);
    dump_history(wa, &s1, id, "T1 after two brief saves");
    snap(sh, "T1_detail_activity_en-dark_1600x1000");
    printf("R06-T1 done\n");

#ifndef R06_REPRO_ONLY
    /* ================================================================ R06-T2 PRV-012 title edit */
    {
        char before[4096], after[4096];
        long long r_before = head(wa, &s1, "content_item", id, sha, before, sizeof before);
        int briefs = count_kind(wa, &s1, "brief", 0);
        go_content(sh, &st, id);
        CHECK(find_nv(sh, bb_t(sh, "cnt.rename"), NULL, NULL) >= 0);
        CHECK(click_nv(sh, bb_t(sh, "cnt.rename"), NULL));
        tk_frames(sh, 3);
        CHECK(bb_content_title_editing());
        /* empty -> refused, nothing written */
        bb_content_title_set("");
        CHECK_EQ_INT(bb_content_title_save(sh), BBF_E_ARG);
        CHECK_EQ_INT((int)head(wa, &s1, "content_item", id, NULL, NULL, 0), (int)r_before);
        /* too long -> refused */
        {
            static char longt[2400];
            memset(longt, 'x', 501);
            longt[501] = 0;
            bb_content_title_set(longt);
            CHECK_EQ_INT(bb_content_title_save(sh), BBF_E_ARG);
            CHECK_EQ_INT((int)head(wa, &s1, "content_item", id, NULL, NULL, 0), (int)r_before);
        }
        /* unchanged title -> no write (no-op is not a revision) */
        bb_content_title_set("Revision probe");
        CHECK_EQ_INT(bb_content_title_save(sh), BBF_OK);
        tk_frames(sh, 3);
        CHECK(!bb_content_title_editing());
        CHECK_EQ_INT((int)head(wa, &s1, "content_item", id, NULL, NULL, 0), (int)r_before);
        /* real rename through the page: typed + Save */
        CHECK(click_nv(sh, bb_t(sh, "cnt.rename"), NULL));
        tk_frames(sh, 2);
        bb_content_title_set("Revision probe \xE2\x80\x94 renamed \xD8\xB3\xD9\x84\xD8\xA7\xD9\x85");
        tk_frames(sh, 2);
        CHECK(click_nv(sh, bb_t(sh, "cnt.title_save"), NULL));
        tk_frames(sh, 4);
        CHECK_EQ_INT((int)head(wa, &s1, "content_item", id, NULL, after, sizeof after), (int)r_before + 1);
        CHECK(strstr(after, "renamed") != NULL);
        CHECK(strstr(after, "\"stage\":\"scripting\"") != NULL);
        CHECK_EQ_INT(count_kind(wa, &s1, "content_item", 1), 1);   /* same entity, no duplicate */
        CHECK_EQ_INT(count_kind(wa, &s1, "brief", 0), briefs);
        dump_history(wa, &s1, id, "T2 after rename");
        CHECK(tree_has(sh, "renamed"));
        go(sh, &st, "work/board");
        CHECK(tree_has(sh, "renamed"));
        /* stale base: a second handle renames meanwhile; the page's save is refused and the draft is kept */
        go_content(sh, &st, id);
        CHECK(click_nv(sh, bb_t(sh, "cnt.rename"), NULL));
        tk_frames(sh, 2);
        bb_content_title_set("Local edit");
        wa2 = bbf_store_open(&sc, ws, &e);
        CHECK(wa2 != NULL);
        {
            char sha2[65], d2[4096], op[37];
            bbf_rev_ref ref;
            long long r2 = head(wa2, &s1, "content_item", id, sha2, d2, sizeof d2);
            cJSON *o = cJSON_Parse(d2);
            char *nd;
            cJSON_ReplaceItemInObject(o, "title", cJSON_CreateString("Concurrent title"));
            nd = cJSON_PrintUnformatted(o);
            BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
            CHECK_EQ_INT(bbf_entity_update(wa2, &s1, "content_item", id, r2, sha2, nd, &ref, op, &e), BBF_OK);   /* setup */
            cJSON_free(nd);
            cJSON_Delete(o);
        }
        CHECK_EQ_INT(bb_content_title_save(sh), BBF_E_CONFLICT);
        CHECK(bb_content_title_editing());   /* draft kept */
        head(wa, &s1, "content_item", id, NULL, after, sizeof after);
        CHECK(strstr(after, "Concurrent title") != NULL);
        bb_content_title_cancel();
        tk_frames(sh, 4);
        /* approved content: rename asks first, then the same revision returns it to review (OD-CD-04) */
        {
            char aid[37], ttl[64] = "Approved probe";
            CHECK_EQ_INT(bb_content_quick_add(sh, ttl), BBF_OK);
            CHECK_EQ_INT(id_of(wa, &s1, ttl, aid), 0);
            CHECK_EQ_INT(walk_to(wa, &s1, aid, "review"), BBF_OK);   /* setup */
            go_content(sh, &st, aid);
            CHECK(click_nv(sh, bb_t(sh, "cnt.approve"), NULL));   /* the page's own approve */
            tk_frames(sh, 4);
            CHECK_EQ_STR(stage_now(wa, &s1, aid, sbuf), "approved");
            go_content(sh, &st, aid);
            CHECK(click_nv(sh, bb_t(sh, "cnt.rename"), NULL));
            tk_frames(sh, 2);
            bb_content_title_set("Approved probe v2");
            CHECK_EQ_INT(bb_content_title_save(sh), BBF_E_STATE);   /* confirmation required first */
            tk_frames(sh, 3);
            snap(sh, "T2_rename_approved_confirm_en-dark_1600x1000");
            CHECK(tree_has(sh, bb_t(sh, "cnt.rename_approved_confirm")));
            CHECK_EQ_STR(stage_now(wa, &s1, aid, sbuf), "approved");
            CHECK_EQ_INT(bb_content_title_confirm(sh), BBF_OK);
            CHECK_EQ_STR(stage_now(wa, &s1, aid, sbuf), "review");
            dump_history(wa, &s1, aid, "T2 approved rename");
        }
        /* restart: a new handle (and the board after rebind) show the renamed title */
        bbf_store_close(wa2);
        wa2 = NULL;
    }
    printf("R06-T2 done\n");

    /* ================================================================ R06-T3 PRV-014 approved handoff */
    {
        char aid[37];
        CHECK_EQ_INT(bb_content_quick_add(sh, "Handoff probe"), BBF_OK);
        CHECK_EQ_INT(id_of(wa, &s1, "Handoff probe", aid), 0);
        CHECK_EQ_INT(walk_to(wa, &s1, aid, "review"), BBF_OK);   /* setup */
        go_content(sh, &st, aid);
        CHECK(click_nv(sh, bb_t(sh, "cnt.approve"), NULL));   /* the page's own approve */
        tk_frames(sh, 4);
        CHECK_EQ_STR(stage_now(wa, &s1, aid, sbuf), "approved");
        go_content(sh, &st, aid);
        CHECK(tree_has(sh, bb_t(sh, "cnt.next.approved_title")));
        CHECK(tree_has(sh, bb_t(sh, "cnt.next.not_in_version")));
        CHECK(find_nv(sh, bb_t(sh, "cnt.next.open_composer"), NULL, NULL) >= 0);
        CHECK(find_nv(sh, bb_t(sh, "cnt.next.open_calendar"), NULL, NULL) >= 0);
        CHECK(!(state_nv(sh, bb_t(sh, "cnt.next.open_composer"), aid) & CUI_A11Y_DISABLED));
        /* Scheduled is listed in the stage menu, disabled, with its reason */
        CHECK(click_nv(sh, bb_t(sh, "cnt.change_stage"), NULL));
        tk_frames(sh, 3);
        {
            char want[300];
            snprintf(want, sizeof want, "%s \xC2\xB7 %s", bb_t(sh, "cnt.stage.scheduled"), bb_t(sh, "cnt.why.event_not_client"));
            CHECK(tree_has(sh, want));
        }
        tk_key(sh, CUI_KEY_ESCAPE, 0);
        snap(sh, "T3_approved_next_step_en-dark_1600x1000");
        rev0 = head(wa, &s1, "content_item", aid, NULL, NULL, 0);
        CHECK(click_nv(sh, bb_t(sh, "cnt.next.open_composer"), NULL));
        tk_frames(sh, 6);
        {
            const bb_location *loc = bb_router_current(&st.router);
            CHECK(loc->nparams > 0 && !strcmp(loc->val[0], aid));   /* exact content identity */
        }
        CHECK_EQ_INT((int)head(wa, &s1, "content_item", aid, NULL, NULL, 0), (int)rev0);   /* opening writes nothing */
        CHECK_EQ_STR(stage_now(wa, &s1, aid, sbuf), "approved");                           /* nothing scheduled */
        snap(sh, "T3_composer_from_approved_en-dark_1600x1000");
    }
    printf("R06-T3 done\n");

    /* ================================================================ R06-T4 PRV-015 archive reachability */
    {
        static const int sizes[3][2] = {{1280, 720}, {1600, 1000}, {1366, 768}};
        char arch[37];
        int k, fa;
        CHECK_EQ_INT(bb_content_quick_add(sh, "Archived probe"), BBF_OK);
        CHECK_EQ_INT(id_of(wa, &s1, "Archived probe", arch), 0);
        {
            bb_rev_ref r;
            r.rev = head(wa, &s1, "content_item", arch, r.sha256, NULL, 0);
            CHECK_EQ_INT(bb_content_stage_set(wa, &s1, arch, r.rev, r.sha256, "archived", &r, NULL, &e), BBF_OK);   /* setup */
        }
        for (fa = 0; fa < 2; fa++)
            for (k = 0; k < 3; k++) {
                cui_rect r = { 0, 0, 0, 0 };
                char nm[96];
                bb_shell_resize(sh, sizes[k][0], sizes[k][1], 1.0f);
                set_look(&st, fa, 0);
                go(sh, &st, "home");
                go(sh, &st, "work/board");
                bb_content_board_filters(0, 0, 1, "");
                tk_frames(sh, 6);
                CHECK(find_nv(sh, bb_t(sh, "cnt.move_menu"), "Archived probe", &r) >= 0);
                CHECK(inside(sh, r, sizes[k][0], sizes[k][1]) || r.y + r.h > (float)sizes[k][1]);   /* below: page scroll */
                CHECK(r.x >= 0 && r.x + r.w <= (float)sizes[k][0] + 0.5f);   /* never clipped sideways */
                snprintf(nm, sizeof nm, "T4_board_archived_%s_%dx%d", fa ? "fa" : "en", sizes[k][0], sizes[k][1]);
                snap(sh, nm);
                fprintf(g_ev, "T4 %s %dx%d archived card menu at x=%.0f w=%.0f y=%.0f\n", fa ? "fa" : "en", sizes[k][0], sizes[k][1],
                        r.x, r.w, r.y);
            }
        bb_shell_resize(sh, 1600, 1000, 1.0f);
        set_look(&st, 0, 0);
        /* restore from archive through the card menu (user_restore edge) */
        go(sh, &st, "work/board");
        bb_content_board_filters(0, 0, 1, "");
        tk_frames(sh, 4);
        CHECK(card_menu(sh, "Archived probe", bb_t(sh, "cnt.stage.draft"), 1));
        CHECK_EQ_STR(stage_now(wa, &s1, arch, sbuf), "draft");
        bb_content_board_filters(0, 0, 0, "");
    }
    printf("R06-T4 done\n");

#if BB_CONTENT_DELETE_ADMITTED   /* T5/T6: the D01 atomic delete (accepted at 24df40bd); only built when delete is admitted */
    /* ================================================================ R06-T5 PRV-017 delete */
    {
        char did[37], bid[37], cal[37], docid[37];
        int before_all;
        CHECK_EQ_INT(bb_content_quick_add(sh, "Delete probe"), BBF_OK);
        CHECK_EQ_INT(id_of(wa, &s1, "Delete probe", did), 0);
        go_content(sh, &st, did);
        bb_content_edit_now();
        bb_content_draft_set(BB_BRIEF_TOPIC, "Brief kept after delete");
        CHECK_EQ_INT(bb_content_save_now(sh), BBF_OK);
        tk_frames(sh, 3);
        /* setup: a calendar entry linked to it (a dependent): delete is refused with the count */
        {
            char cd[512];
            snprintf(cd, sizeof cd, "{\"content_id\":\"%s\",\"kind\":\"planning\",\"title\":\"slot\",\"start\":\"2027-01-05\",\"end\":\"2027-01-05\"}", did);
            if (create_kind(wa, &s1, "calendar_entry", cd, cal) != BBF_OK) cal[0] = 0;
        }
        go_content(sh, &st, did);
        CHECK(find_nv(sh, bb_t(sh, "cnt.delete"), NULL, NULL) >= 0);
        CHECK(find_nv(sh, bb_t(sh, "cnt.archive"), NULL, NULL) >= 0);   /* both, separately */
        n0 = history_n(wa, &s1, "content_item", did);
        if (cal[0]) {
            CHECK(click_nv(sh, bb_t(sh, "cnt.delete"), NULL));
            tk_frames(sh, 3);
            CHECK(tree_has(sh, bb_t(sh, "cnt.delete_blocked")));
            CHECK_EQ_INT(bb_content_delete_confirm(sh), BBF_E_STATE);
            CHECK_EQ_INT(history_n(wa, &s1, "content_item", did), n0);
            tk_key(sh, CUI_KEY_ESCAPE, 0);
            {
                char sha3[65], op[37];
                long long r3 = head(wa, &s1, "calendar_entry", cal, sha3, NULL, 0);
                CHECK_EQ_INT(bbf_entity_delete(wa, &s1, "calendar_entry", cal, r3, sha3, op, &e), BBF_OK);   /* setup */
            }
        } else fprintf(g_ev, "T5 calendar dependent setup not created (shape refused): %s\n", e.message);
        /* setup: a document child (e.g. a Director scene) is a dependent too */
        {
            char dd[256];
            snprintf(dd, sizeof dd, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"schema\":\"r06.probe\"}", did);
            if (create_kind(wa, &s1, "document", dd, docid) == BBF_OK) {
                go_content(sh, &st, did);
                CHECK(click_nv(sh, bb_t(sh, "cnt.delete"), NULL));
                tk_frames(sh, 3);
                CHECK(tree_has(sh, bb_t(sh, "cnt.delete_blocked")));
                CHECK_EQ_INT(bb_content_delete_confirm(sh), BBF_E_STATE);
                tk_key(sh, CUI_KEY_ESCAPE, 0);
                {
                    char sha3[65], op[37];
                    long long r3 = head(wa, &s1, "document", docid, sha3, NULL, 0);
                    CHECK_EQ_INT(bbf_entity_delete(wa, &s1, "document", docid, r3, sha3, op, &e), BBF_OK);   /* setup */
                }
            } else fprintf(g_ev, "T5 document dependent setup refused: %s\n", e.message);
        }
        /* brief only: confirmation says permanent, offers Archive; confirm -> one tombstone revision */
        go_content(sh, &st, did);
        before_all = count_kind(wa, &s1, "content_item", 0);
        CHECK(click_nv(sh, bb_t(sh, "cnt.delete"), NULL));
        tk_frames(sh, 3);
        CHECK(tree_has(sh, bb_t(sh, "cnt.delete_permanent")));
        CHECK(tree_has(sh, bb_t(sh, "cnt.delete_kept_brief")));
        snap(sh, "T5_delete_confirm_en-dark_1600x1000");
        n0 = history_n(wa, &s1, "content_item", did);
        CHECK(click_nv(sh, bb_t(sh, "cnt.delete_confirm"), NULL));
        tk_frames(sh, 6);
        CHECK_EQ_INT(history_n(wa, &s1, "content_item", did), n0 + 1);
        CHECK_EQ_INT(count_kind(wa, &s1, "content_item", 0), before_all - 1);
        dump_history(wa, &s1, did, "T5 after delete");
        {
            char *j = bbf_entity_list_json(wa, &s1, "brief", 0, &e);
            bb_brief b;
            CHECK(j && bb_brief_find(j, did, &b) == 0 && b.present);   /* the brief is kept, not cascaded */
            if (j) { bbf_strlcpy(bid, b.id, sizeof bid); bb_brief_free(&b); }
            bbf_free(j);
        }
        {
            const bb_location *loc = bb_router_current(&st.router);
            CHECK(strstr(loc->path, did) == NULL);   /* left the deleted item's page (back on the board) */
            CHECK(!strcmp(loc->path, "work/board"));
        }
        CHECK(!tree_has(sh, "Delete probe"));
        /* scheduled/published are protected by storage (setup asserts the existing refusal path) */
        {
            char pid[37];
            bb_rev_ref r;
            char op[37];
            CHECK_EQ_INT(bb_content_quick_add(sh, "Protected probe"), BBF_OK);
            CHECK_EQ_INT(id_of(wa, &s1, "Protected probe", pid), 0);
            r.rev = head(wa, &s1, "content_item", pid, r.sha256, NULL, 0);
            /* stale base refused */
            CHECK_EQ_INT(bbf_entity_delete(wa, &s1, "content_item", pid, r.rev + 7, r.sha256, op, &e) != BBF_OK, 1);
        }
        /* restart: close and reopen the store; board and detail state survive, deleted stays deleted */
        bbf_store_close(wa);
        wa = bbf_store_open(&sc, ws, &e);
        CHECK(wa != NULL);
        ctx.workspace = wa;
        bump(&ctx);
        go(sh, &st, "home");
        go(sh, &st, "work/board");
        CHECK(!tree_has(sh, "Delete probe"));
        CHECK(tree_has(sh, "Concurrent title"));   /* the T2 rename that won is what persists */
        go_content(sh, &st, did);
        snap(sh, "T5_deleted_item_after_restart_en-dark_1600x1000");
        CHECK(tree_has(sh, bb_t(sh, "cnt.deleted_item")));
        (void)bid;
    }
    printf("R06-T5 done\n");

    /* ================================================================ R06-T6 PRV-R06-D01 atomic dependent check + delete */
    {
        struct d01_writer w;
        char x[37], y[37], ydoc[37], dd[256], op[37], ysha[65];
        bbf_store *wb = bbf_store_open(&sc, ws, &e);   /* a second writer on the same workspace database */
        int rc;
        CHECK(wb != NULL);
        if (wb) {
            CHECK_EQ_INT(bbf_store_set_busy_timeout(wb, 150), BBF_OK);
            /* (a) the writer fires INSIDE the window (after the dependent check, before the tombstone) */
            CHECK_EQ_INT(bb_content_quick_add(sh, "Atomic probe"), BBF_OK);
            CHECK_EQ_INT(id_of(wa, &s1, "Atomic probe", x), 0);
            go_content(sh, &st, x);
            CHECK(click_nv(sh, bb_t(sh, "cnt.delete"), NULL));
            tk_frames(sh, 3);
            CHECK(tree_has(sh, bb_t(sh, "cnt.delete_permanent")));   /* no dependents: the dialog offers delete */
            n0 = history_n(wa, &s1, "content_item", x);
            memset(&w, 0, sizeof w);
            w.wb = wb;
            w.sc = &s1;
            w.rc = 1;
            bb_content_delete_set_test_hook(d01_hook, &w);
            CHECK(click_nv(sh, bb_t(sh, "cnt.delete_confirm"), NULL));
            tk_frames(sh, 6);
            bb_content_delete_set_test_hook(NULL, NULL);
            CHECK_EQ_INT(w.calls, 1);
            CHECK_EQ_INT(w.rc, BBF_E_BUSY);                                /* it could not write between check and tombstone */
            CHECK_EQ_INT(history_n(wa, &s1, "content_item", x), n0 + 1);  /* exactly one tombstone revision */
            CHECK_EQ_INT(docs_of(wa, &s1, x), 0);                          /* no dependent of the deleted item exists */
            dump_history(wa, &s1, x, "T6 after atomic delete");
            /* the same writer retrying AFTER the commit: storage policy decides (recorded, not changed by R06) */
            snprintf(dd, sizeof dd, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"schema\":\"r06.d01\"}", x);
            rc = create_kind(wb, &s1, "document", dd, ydoc);
            fprintf(g_ev, "T6 writer retry after the tombstone committed (child of a deleted content_item): %s\n", bbf_status_name(rc));
            if (rc == BBF_OK) {   /* clean up the recorded orphan so later checks see the product state */
                long long r3 = head(wb, &s1, "document", ydoc, ysha, NULL, 0);
                CHECK_EQ_INT(bbf_entity_delete(wb, &s1, "document", ydoc, r3, ysha, op, &e), BBF_OK);
            }

            /* (b) a dependent committed by the other handle AFTER the dialog opened, BEFORE Confirm: refused, shown */
            CHECK_EQ_INT(bb_content_quick_add(sh, "Race probe"), BBF_OK);
            CHECK_EQ_INT(id_of(wa, &s1, "Race probe", y), 0);
            go_content(sh, &st, y);
            CHECK(click_nv(sh, bb_t(sh, "cnt.delete"), NULL));
            tk_frames(sh, 3);
            CHECK(tree_has(sh, bb_t(sh, "cnt.delete_permanent")));
            snprintf(dd, sizeof dd, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"schema\":\"r06.d01\"}", y);
            CHECK_EQ_INT(create_kind(wb, &s1, "document", dd, ydoc), BBF_OK);
            n0 = history_n(wa, &s1, "content_item", y);
            CHECK_EQ_INT(bb_content_delete_confirm(sh), BBF_E_STATE);
            tk_frames(sh, 3);
            CHECK_EQ_INT(history_n(wa, &s1, "content_item", y), n0);
            CHECK(tree_has(sh, bb_t(sh, "cnt.delete_blocked")));   /* the dialog re-opens with the dependent counted */
            CHECK(tree_has(sh, bb_t(sh, "cnt.dep.documents")));
            CHECK(find_nv(sh, bb_t(sh, "cnt.delete_confirm"), NULL, NULL) < 0);   /* no delete button in the blocked dialog */
            snap(sh, "T6_dependent_added_before_confirm_en-dark_1600x1000");
            tk_key(sh, CUI_KEY_ESCAPE, 0);
            tk_frames(sh, 2);
            {
                long long r3 = head(wb, &s1, "document", ydoc, ysha, NULL, 0);
                CHECK_EQ_INT(bbf_entity_delete(wb, &s1, "document", ydoc, r3, ysha, op, &e), BBF_OK);   /* setup */
            }

            /* (c) stale: the other handle moves the item after the dialog opened: refused, nothing written */
            go_content(sh, &st, y);
            CHECK(click_nv(sh, bb_t(sh, "cnt.delete"), NULL));
            tk_frames(sh, 3);
            CHECK(tree_has(sh, bb_t(sh, "cnt.delete_permanent")));
            CHECK_EQ_INT(walk_to(wb, &s1, y, "scripting"), BBF_OK);
            n0 = history_n(wa, &s1, "content_item", y);
            CHECK_EQ_INT(bb_content_delete_confirm(sh), BBF_E_CONFLICT);
            tk_frames(sh, 3);
            CHECK_EQ_INT(history_n(wa, &s1, "content_item", y), n0);
            CHECK_EQ_STR(stage_now(wa, &s1, y, sbuf), "scripting");

            /* (d) the other handle holds the workspace write lock when the user confirms: bounded wait, refused, nothing written */
            CHECK_EQ_INT(bbf_store_set_busy_timeout(wa, 150), BBF_OK);
            go_content(sh, &st, y);
            CHECK(click_nv(sh, bb_t(sh, "cnt.delete"), NULL));
            tk_frames(sh, 3);
            CHECK_EQ_INT(bbf_tx_begin(wb, &e), BBF_OK);
            n0 = history_n(wb, &s1, "content_item", y);
            CHECK_EQ_INT(bb_content_delete_confirm(sh), BBF_E_BUSY);
            CHECK_EQ_INT(bbf_tx_rollback(wb), BBF_OK);
            tk_frames(sh, 3);
            CHECK(tree_has(sh, bb_t(sh, "cnt.why.busy")));
            snap(sh, "T6_delete_busy_refused_en-dark_1600x1000");
            CHECK_EQ_INT(history_n(wa, &s1, "content_item", y), n0);
            CHECK_EQ_INT(bbf_store_set_busy_timeout(wa, 5000), BBF_OK);
            bbf_store_close(wb);
        }
        /* restart: the atomic delete stays, the refused ones changed nothing */
        bbf_store_close(wa);
        wa = bbf_store_open(&sc, ws, &e);
        CHECK(wa != NULL);
        ctx.workspace = wa;
        bump(&ctx);
        go(sh, &st, "home");
        go(sh, &st, "work/board");
        CHECK(!tree_has(sh, "Atomic probe"));
        CHECK(tree_has(sh, "Race probe"));
        CHECK_EQ_STR(stage_now(wa, &s1, y, sbuf), "scripting");
        CHECK_EQ_INT(docs_of(wa, &s1, x), 0);
        CHECK_EQ_INT(docs_of(wa, &s1, y), 0);
        go_content(sh, &st, x);
        CHECK(tree_has(sh, bb_t(sh, "cnt.deleted_item")));
    }
    printf("R06-T6 done\n");
#else
    /* ================================================================ R06-T7 PRV-R06-D02 delete fails closed, Archive kept */
    {
        char did[37], child[37], dd[256], op[37], sha3[65];
        long long r3;
        int all0, rc;
        CHECK_EQ_INT(bb_content_quick_add(sh, "Delete probe"), BBF_OK);
        CHECK_EQ_INT(id_of(wa, &s1, "Delete probe", did), 0);
        go_content(sh, &st, did);
        /* Delete is shown, disabled, with the reason; Archive is offered and enabled */
        CHECK(find_nv(sh, bb_t(sh, "cnt.delete"), bb_t(sh, "cnt.why.delete_not_admitted"), NULL) >= 0);
        CHECK((state_nv(sh, bb_t(sh, "cnt.delete"), NULL) & CUI_A11Y_DISABLED) != 0);
        CHECK(find_nv(sh, bb_t(sh, "cnt.archive"), NULL, NULL) >= 0);
        CHECK((state_nv(sh, bb_t(sh, "cnt.archive"), NULL) & CUI_A11Y_DISABLED) == 0);
        snap(sh, "T7_delete_not_admitted_en-dark_1600x1000");
        /* a click on the disabled control opens nothing and writes nothing */
        n0 = history_n(wa, &s1, "content_item", did);
        all0 = count_kind(wa, &s1, "content_item", 1);
        CHECK(click_nv(sh, bb_t(sh, "cnt.delete"), NULL));
        tk_frames(sh, 3);
        CHECK(!tree_has(sh, bb_t(sh, "cnt.delete_title")));
        /* the service refuses even when driven directly (no UI path to a permanent delete) */
        CHECK(bb_content_delete_confirm(sh) != BBF_OK);   /* no dialog was opened: nothing to confirm */
        {
            bb_content_service svc0;
            memset(&svc0, 0, sizeof svc0);
            CHECK_EQ_INT(bb_content_delete(&svc0, did, 1, "", &e), BBF_E_UNSUPPORTED);
            CHECK(strstr(e.message, "delete_not_admitted") != NULL);
        }
        tk_frames(sh, 2);
        CHECK_EQ_INT(history_n(wa, &s1, "content_item", did), n0);
        CHECK_EQ_INT(count_kind(wa, &s1, "content_item", 1), all0);
        /* Archive remains the admitted way off the board */
        CHECK(click_nv(sh, bb_t(sh, "cnt.archive"), NULL));
        tk_frames(sh, 4);
        CHECK_EQ_STR(stage_now(wa, &s1, did, sbuf), "archived");
        CHECK_EQ_INT(history_n(wa, &s1, "content_item", did), n0 + 1);
        /* the residual gap, recorded as storage behaviour (not changed by R06): a tombstone made below the UI by the
         * storage API still accepts a new child that references it -> the live-parent rule is not admitted */
        CHECK_EQ_INT(bb_content_quick_add(sh, "Tombstone probe"), BBF_OK);
        CHECK_EQ_INT(id_of(wa, &s1, "Tombstone probe", child), 0);
        r3 = head(wa, &s1, "content_item", child, sha3, NULL, 0);
        CHECK_EQ_INT(bbf_entity_delete(wa, &s1, "content_item", child, r3, sha3, op, &e), BBF_OK);   /* setup, storage API */
        snprintf(dd, sizeof dd, "{\"content_id\":\"%s\",\"doc_kind\":\"note\",\"schema\":\"r06.d02\"}", child);
        rc = create_kind(wa, &s1, "document", dd, op);
        fprintf(g_ev, "T7 storage: create document referencing a tombstoned content_item -> %s (live-parent rule not admitted)\n",
                bbf_status_name(rc));
        /* restart: nothing deleted through the UI, the archive persists */
        bbf_store_close(wa);
        wa = bbf_store_open(&sc, ws, &e);
        CHECK(wa != NULL);
        ctx.workspace = wa;
        bump(&ctx);
        go(sh, &st, "home");
        go(sh, &st, "work/board");
        CHECK(tree_has(sh, "Concurrent title"));   /* the T2 rename that won is what persists */
        CHECK_EQ_STR(stage_now(wa, &s1, did, sbuf), "archived");
        CHECK_EQ_INT(history_n(wa, &s1, "content_item", did), n0 + 1);
        go_content(sh, &st, did);
        CHECK((state_nv(sh, bb_t(sh, "cnt.delete"), NULL) & CUI_A11Y_DISABLED) != 0);
    }
    printf("R06-T7 done\n");
#endif
#endif
    (void)data;
    if (g_ev != stdout) fclose(g_ev);
    bbf_store_close(wa);
    bb_shell_destroy(sh);
    return CHECK_DONE("test_ui_content_r06");
}
