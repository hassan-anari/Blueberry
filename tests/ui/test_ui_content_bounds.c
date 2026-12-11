/* PH03-W01-R01 Content Workspace boundary suite (owner: B-UI). Headless native shell on the REAL C storage through
 * bbf_ui_context, as test_ui_content binds it (no fixture, no adapter, no server). Setup writes made by "another
 * writer" (a second store handle) and the storage-level sync results (push_begin + push_result, NO server) go through
 * the public storage API and are labelled.
 *
 *  B01 strict UTF-8 / code-point validation: ASCII, Persian, ZWNJ, 4-byte characters; invalid sequences refused
 *  B02 brief maximum: 2000 code points of Persian+ZWNJ and of 4-byte characters saved byte-exact; 2001 refused
 *      (field named, draft kept, head unchanged); invalid UTF-8 refused explicitly
 *  B03 untouched members byte-exact (incl. a 2000-code-point 4-byte hook and an unknown member); only /goal changes
 *  B04 a stored member the page cannot hold (> 2000 code points, written elsewhere): shown, editing refused
 *  B05 title: 500 code points (4-byte, Persian+ZWNJ) created and shown in full; 501 and invalid UTF-8 refused
 *  B06 concurrent first-brief creation: refused with the draft kept; no duplicate; without a concurrent writer: created
 *  B07 large board (1000 items): every row in the model, truthful count, newest first, "Show more", filter finds all
 *  B08 long history (150 revisions): head row present, older revisions counted
 *  B09 sync transitions (storage-level, labelled): pending -> acknowledged (no stale "waiting" text) -> retry stays
 *      pending -> refused (reason shown on item/brief/board) -> a later acknowledged revision clears the refusal
 *  B10 no raw status names (BBF_E_*) in any user-facing text after refusals
 *  B11 revision labels: brief revisions are bN, content revisions rN
 *  snapshots: W01B_* (headless, labelled) EN/FA x dark/light */
#include "bb_ui_testkit.h"
#include "bb_content.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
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
int bb_store_set_authority(bbf_store *s, const char *role, int live, const char *account_id, int64_t as_of_ms, bbf_error *err);   /* storage-private (bb_stg_policy.h) */
#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif
#ifndef BB_UI_EVIDENCE
#define BB_UI_EVIDENCE "."
#endif

static int snap(bb_shell *sh, const char *name) {
    char path[512];
    snprintf(path, sizeof path, "%s/W01B_%s.png", BB_UI_EVIDENCE, name);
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
static void reenter(bb_shell *sh, bb_ui_state *st, const char *id) {
    go(sh, st, "work/board");
    go_content(sh, st, id);
}
static int tree_has(bb_shell *sh, const char *needle) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++) {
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
static void bump(bbf_ui_context *ctx) { ctx->generation++; }

/* ---- text builders (heap, free()) */
static char *rep(const char *unit, int n) {   /* unit repeated n times */
    size_t u = strlen(unit);
    char *b = (char *)malloc(u * (size_t)n + 1), *p = b;
    int i;
    for (i = 0; i < n; i++) { memcpy(p, unit, u); p += u; }
    *p = 0;
    return b;
}
static char *persian_zwnj(int n) {   /* n code points: U+0634 with a ZWNJ every 7th */
    char *b = (char *)malloc((size_t)n * 3 + 1), *p = b;
    int i;
    for (i = 0; i < n; i++) {
        if (i % 7 == 6) { *p++ = (char)0xE2; *p++ = (char)0x80; *p++ = (char)0x8C; }
        else { *p++ = (char)0xD8; *p++ = (char)0xB4; }
    }
    *p = 0;
    return b;
}
#define EMOJI "\xF0\x9F\x98\x80"     /* U+1F600, 4 bytes */

/* ---- storage helpers (the "other writer") */
static int create(bbf_store *s, const bbf_scope *sc, const char *kind, const char *data, char id[37]) {
    char op[37];
    bbf_rev_ref ref;
    bbf_error e;
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    return bbf_entity_create(s, sc, kind, NULL, data, id, &ref, op, &e);
}
static int update(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, long long rev, const char *sha, const char *data) {
    char op[37];
    bbf_rev_ref ref;
    bbf_error e;
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    return bbf_entity_update(s, sc, kind, id, rev, sha, data, &ref, op, &e);
}
static long long head(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, char sha[65], char **data_out) {
    bbf_error e;
    char *j = bbf_entity_get_json(s, sc, kind, id, &e);
    cJSON *o = j ? cJSON_Parse(j) : NULL;
    long long rev = -1;
    if (data_out) *data_out = NULL;
    if (o) {
        cJSON *r = cJSON_GetObjectItem(o, "rev"), *h = cJSON_GetObjectItem(o, "sha256"), *d = cJSON_GetObjectItem(o, "data");
        rev = cJSON_IsNumber(r) ? (long long)r->valuedouble : -1;
        if (sha) bbf_strlcpy(sha, cJSON_IsString(h) ? h->valuestring : "", 65);
        if (data_out && d) { char *t = cJSON_PrintUnformatted(d); *data_out = bbf_strdup(t); cJSON_free(t); }
    }
    cJSON_Delete(o);
    bbf_free(j);
    return rev;
}
static char *member(const char *data, const char *k) {   /* owned copy of data[k] (bbf_free) or NULL */
    cJSON *o = data ? cJSON_Parse(data) : NULL, *v = o ? cJSON_GetObjectItem(o, k) : NULL;
    char *r = cJSON_IsString(v) ? bbf_strdup(v->valuestring) : NULL;
    cJSON_Delete(o);
    return r;
}
static int member_is(const char *data, const char *k, const char *want) {
    char *m = member(data, k);
    int ok = m && want && !strcmp(m, want);
    bbf_free(m);
    return ok;
}
static char *brief_doc(const char *cid, const char *topic, const char *goal, const char *hook, const char *extra) {
    cJSON *d = cJSON_CreateObject();
    char *t, *r;
    cJSON_AddStringToObject(d, "content_id", cid);
    if (topic) cJSON_AddStringToObject(d, "topic", topic);
    if (goal) cJSON_AddStringToObject(d, "goal", goal);
    if (hook) cJSON_AddStringToObject(d, "hook", hook);
    if (extra) cJSON_AddStringToObject(d, "x_extension", extra);
    t = cJSON_PrintUnformatted(d);
    cJSON_Delete(d);
    r = bbf_strdup(t);
    cJSON_free(t);
    return r;
}
static char *item_doc(const char *title) {
    cJSON *d = cJSON_CreateObject();
    char *t, *r;
    cJSON_AddStringToObject(d, "title", title);
    cJSON_AddStringToObject(d, "stage", "draft");
    t = cJSON_PrintUnformatted(d);
    cJSON_Delete(d);
    r = bbf_strdup(t);
    cJSON_free(t);
    return r;
}
static int live_briefs(bbf_store *s, const bbf_scope *sc, const char *cid) {
    bbf_error e;
    char *j = bbf_entity_list_json(s, sc, "brief", 0, &e);
    bb_brief b;
    int n = -1;
    if (j && bb_brief_find(j, cid, &b) == 0) n = b.live_count;
    bb_brief_free(&b);
    bbf_free(j);
    return n;
}
/* Content item identities in scope, as one owned cJSON array of id strings (cJSON_Delete), or NULL. */
static cJSON *item_ids(bbf_store *s, const bbf_scope *sc) {
    bbf_error e;
    char *j = bbf_entity_list_json(s, sc, "content_item", 0, &e);
    cJSON *a = j ? cJSON_Parse(j) : NULL, *ids = a ? cJSON_CreateArray() : NULL, *it;
    cJSON_ArrayForEach(it, a) {
        cJSON *iid = cJSON_GetObjectItem(it, "id");
        if (cJSON_IsString(iid)) cJSON_AddItemToArray(ids, cJSON_CreateString(iid->valuestring));
    }
    cJSON_Delete(a);
    bbf_free(j);
    return ids;
}
static int ids_contain(const cJSON *ids, const char *id) {
    const cJSON *it;
    cJSON_ArrayForEach(it, ids) if (cJSON_IsString(it) && !strcmp(it->valuestring, id)) return 1;
    return 0;
}
/* The exact identity a write created: the one content item present now that was not in `before` (from item_ids).
   Returns the number of new items (1 = exact; 0 = nothing was written; >1 = ambiguous, a failure for the caller).
   Identity by set difference, so the result never depends on list order: back-to-back creates may share created_ms
   (Windows bbf_unix_ms is coarse) and the store then orders them by their random UUID (PH04-AB-INT03 O-1). Test
   fixture only; the product's ORDER BY created_ms, id is unchanged. */
static int created_item(bbf_store *s, const bbf_scope *sc, const cJSON *before, char id[37], char **title) {
    bbf_error e;
    char *j = bbf_entity_list_json(s, sc, "content_item", 0, &e);
    cJSON *a = j ? cJSON_Parse(j) : NULL, *it;
    int n = 0;
    if (title) *title = NULL;
    cJSON_ArrayForEach(it, a) {
        cJSON *iid = cJSON_GetObjectItem(it, "id"), *d = cJSON_GetObjectItem(it, "data");
        cJSON *t = d ? cJSON_GetObjectItem(d, "title") : NULL;
        if (!cJSON_IsString(iid) || ids_contain(before, iid->valuestring)) continue;
        if (++n == 1) {
            bbf_strlcpy(id, iid->valuestring, 37);
            if (title) *title = cJSON_IsString(t) ? bbf_strdup(t->valuestring) : NULL;
        }
    }
    cJSON_Delete(a);
    bbf_free(j);
    return a ? n : -1;
}
/* storage-level push results (NO server): status "accepted" (exact ACK), "retry" or "rejected" for every sendable op */
static int push_all(bbf_store *s, const bbf_scope *sc, const char *status, const char *code, int *n_out) {
    bbf_error e;
    int n = 0, round, seq = 1000;
    for (round = 0; round < 60; round++) {
        char *req = bbf_sync_push_begin(s, sc, bbf_unix_ms(), 25, &e);
        cJSON *rq = req ? cJSON_Parse(req) : NULL, *ops = rq ? cJSON_GetObjectItem(rq, "ops") : NULL, *op;
        if (!req) break;
        cJSON_ArrayForEach(op, ops) {
            cJSON *oid = cJSON_GetObjectItem(op, "op_id"), *er = cJSON_GetObjectItem(op, "entity_rev"), *es = cJSON_GetObjectItem(op, "sha256");
            char res[600], st8[16];
            if (!cJSON_IsString(oid) || !cJSON_IsNumber(er)) continue;
            if (!strcmp(status, "accepted"))
                snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"accepted\",\"acked_rev\":%lld,\"acked_sha256\":%s%s%s,\"server_seq\":%d,\"duplicate\":false}",
                         oid->valuestring, (long long)er->valuedouble, cJSON_IsString(es) ? "\"" : "", cJSON_IsString(es) ? es->valuestring : "null",
                         cJSON_IsString(es) ? "\"" : "", seq++);
            else if (!strcmp(status, "retry"))
                snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"retry\",\"problem\":{\"code\":\"unavailable\",\"status\":503,\"title\":\"Busy\"}}", oid->valuestring);
            else
                snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"rejected\",\"problem\":{\"code\":\"%s\",\"status\":403,\"title\":\"Refused\"}}", oid->valuestring, code);
            if (bbf_sync_push_result(s, sc, oid->valuestring, res, bbf_unix_ms(), bbf_unix_ms() + 3600000, st8, &e) == BBF_OK) n++;
        }
        cJSON_Delete(rq);
        bbf_free(req);
        if (!strcmp(status, "retry")) break;   /* retry_wait ops are not sendable again before their time */
    }
    if (n_out) *n_out = n;
    return n;
}
static int tree_has_raw_status(bb_shell *sh) {
    return tree_has(sh, "BBF_E_");
}

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_ui_context ctx;
    bbf_paths p;
    bbf_store_config sc;
    bbf_store *wa, *other;
    bbf_scope s1;
    char root[600], wsa[37], a1[37], cid[37], bid[37], sha[65];
    char *data;
    long long rev;
    int i, rc;

    setvbuf(stdout, NULL, _IONBF, 0);
    MKDIR(BB_UI_EVIDENCE);
    bbf_platform_init(NULL);

    /* ---- B01 validation units */
    {
        char *s2000 = rep(EMOJI, 2000), *s2001 = rep(EMOJI, 2001), *fa2000 = persian_zwnj(2000);
        long n = 0;
        CHECK_EQ_INT((int)bb_utf8_cps("abc"), 3);
        CHECK_EQ_INT((int)bb_utf8_cps("\xD8\xB4\xE2\x80\x8C\xD8\xB4"), 3);           /* sheen ZWNJ sheen */
        CHECK_EQ_INT((int)bb_utf8_cps(EMOJI EMOJI), 2);
        CHECK_EQ_INT((int)bb_utf8_cps("\x80"), -1);                                   /* lone continuation */
        CHECK_EQ_INT((int)bb_utf8_cps("\xC0\x80"), -1);                               /* overlong NUL */
        CHECK_EQ_INT((int)bb_utf8_cps("\xE0\x80\x80"), -1);                           /* overlong 3-byte */
        CHECK_EQ_INT((int)bb_utf8_cps("\xED\xA0\x80"), -1);                           /* UTF-16 surrogate */
        CHECK_EQ_INT((int)bb_utf8_cps("\xF4\x90\x80\x80"), -1);                       /* > U+10FFFF */
        CHECK_EQ_INT((int)bb_utf8_cps("\xF5\x80\x80\x80"), -1);
        CHECK_EQ_INT((int)bb_utf8_cps("\xD8"), -1);                                   /* truncated */
        CHECK_EQ_INT(bb_text_check(s2000, 0, BB_SHORT_MAX_CP, BB_SHORT_BUF, &n), BB_TEXT_OK);
        CHECK_EQ_INT((int)n, 2000);
        CHECK_EQ_INT((int)strlen(s2000), 8000);
        CHECK_EQ_INT(bb_text_check(fa2000, 0, BB_SHORT_MAX_CP, BB_SHORT_BUF, NULL), BB_TEXT_OK);
        CHECK_EQ_INT(bb_text_check(s2001, 0, BB_SHORT_MAX_CP, 0, NULL), BB_TEXT_TOO_LONG);
        CHECK_EQ_INT(bb_text_check("", 1, BB_TITLE_MAX_CP, 0, NULL), BB_TEXT_EMPTY);
        CHECK_EQ_INT(bb_text_check("\xC0\x80", 0, 10, 0, NULL), BB_TEXT_INVALID);
        {   /* a field that filled its buffer is always over the limit (cut input is never accepted) */
            char *full = rep("a", BB_SHORT_BUF - 1);
            CHECK_EQ_INT(bb_text_check(full, 0, BB_SHORT_MAX_CP, BB_SHORT_BUF, NULL), BB_TEXT_TOO_LONG);
            free(full);
        }
        free(s2000); free(s2001); free(fa2000);
        printf("W01B-B01 done\n");
    }

    snprintf(root, sizeof root, "%s/ui-content-bounds-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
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
    if (!sh) return CHECK_DONE("test_ui_content_bounds");
    cui_a11y_enable(tk_ui(sh), true);
    bb_services_bind(&ctx);
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Bounds Studio", wsa, &e), BBF_OK);
    wa = bbf_store_open(&sc, wsa, &e);
    CHECK(wa != NULL);
    if (!wa) return CHECK_DONE("test_ui_content_bounds");
    CHECK_EQ_INT(bbf_brand_create(wa, "Bounds Brand", "fa", a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a1, &s1, &e), BBF_OK);
    ctx.workspace = wa;
    ctx.scope = s1;
    bump(&ctx);
    go(sh, &st, "work/board");

    /* ---- B05 titles: 500 code points of 4-byte characters and of Persian+ZWNJ, through the page's quick add */
    {
        char *t500 = rep(EMOJI, 500), *t501 = rep(EMOJI, 501), *fa500 = persian_zwnj(500), *stored = NULL, nid[37], nm[2200];
        cJSON *ids = item_ids(wa, &s1);
        CHECK(ids != NULL);
        CHECK_EQ_INT(bb_content_quick_add(sh, t500), BBF_OK);
        CHECK_EQ_INT(created_item(wa, &s1, ids, nid, &stored), 1);   /* the exact item this add created */
        CHECK(stored && !strcmp(stored, t500));                      /* 2000 bytes, byte-exact */
        bbf_free(stored);
        cJSON_Delete(ids);
        ids = item_ids(wa, &s1);
        CHECK(ids != NULL);
        CHECK_EQ_INT(bb_content_quick_add(sh, fa500), BBF_OK);
        CHECK_EQ_INT(created_item(wa, &s1, ids, nid, &stored), 1);   /* same millisecond as t500 or not */
        CHECK(stored && !strcmp(stored, fa500));
        bbf_free(stored);
        cJSON_Delete(ids);
        tk_frames(sh, 4);
        snprintf(nm, sizeof nm, "%s %s", bb_t(sh, "cnt.open"), fa500);
        CHECK(tk_find(sh, nm, NULL) >= 0);                           /* the board names the card with the full title */
        go_content(sh, &st, nid);
        CHECK(tree_has(sh, fa500));                                  /* detail hero shows the full title */
        snap(sh, "PLAN-04_title-fa500_en-dark_1600x1000");
        go(sh, &st, "work/board");
        {
            cJSON *before = item_ids(wa, &s1);
            char n2[37];
            CHECK(before != NULL);
            CHECK_EQ_INT(bb_content_quick_add(sh, t501), BBF_E_ARG);     /* refused before storage */
            CHECK_EQ_INT(bb_content_quick_add(sh, "bad \xC0\x80 text"), BBF_E_FORMAT);
            CHECK_EQ_INT(created_item(wa, &s1, before, n2, NULL), 0);    /* nothing was written */
            {
                cJSON *after = item_ids(wa, &s1);                        /* and nothing was removed */
                CHECK(after && cJSON_GetArraySize(after) == cJSON_GetArraySize(before));
                cJSON_Delete(after);
            }
            tk_frames(sh, 3);
            CHECK(tree_has(sh, bb_t(sh, "cnt.text_invalid")));          /* plain-language reason */
            CHECK(!tree_has_raw_status(sh));
            cJSON_Delete(before);
        }
        free(t500); free(t501); free(fa500);
        printf("W01B-B05 done\n");
    }

    /* ---- B02 brief maximum through the page */
    {
        char *fa2000 = persian_zwnj(2000), *em2000 = rep(EMOJI, 2000), *em2001 = rep(EMOJI, 2001), *after = NULL;
        data = item_doc("Brief maximum");
        CHECK_EQ_INT(create(wa, &s1, "content_item", data, cid), BBF_OK);
        bbf_free(data);
        reenter(sh, &st, cid);
        bb_content_edit_now();
        CHECK(bb_content_editing());
        bb_content_draft_set(BB_BRIEF_TOPIC, fa2000);
        bb_content_draft_set(BB_BRIEF_HOOK, em2000);
        CHECK_EQ_INT(bb_content_save_now(sh), BBF_OK);
        CHECK(!bb_content_editing());
        {
            bb_brief b;
            char *j = bbf_entity_list_json(wa, &s1, "brief", 0, &e);
            CHECK(j && bb_brief_find(j, cid, &b) == 0 && b.present && b.live_count == 1);
            bbf_strlcpy(bid, b.id, sizeof bid);
            bb_brief_free(&b);
            bbf_free(j);
        }
        rev = head(wa, &s1, "brief", bid, sha, &after);
        CHECK_EQ_INT((int)rev, 1);
        CHECK(member_is(after, "topic", fa2000));
        CHECK(member_is(after, "hook", em2000));
        bbf_free(after);
        tk_frames(sh, 3);
        CHECK(tree_has(sh, "b1"));                                      /* B11: brief revision label */
        CHECK(strstr(bb_content_save_message(), "b1") != NULL);
        CHECK(strstr(bb_content_save_message(), " r1") == NULL);
        snap(sh, "PLAN-04_brief-max_en-dark_1600x1000");
        /* 2001 code points: refused, field named, draft kept, nothing written */
        bb_content_edit_now();
        bb_content_draft_set(BB_BRIEF_HOOK, em2001);
        rc = bb_content_save_now(sh);
        CHECK(rc != BBF_OK);
        CHECK_EQ_INT(bb_content_bad_field(), BB_BRIEF_HOOK);
        CHECK(bb_content_editing());
        CHECK_EQ_INT((int)head(wa, &s1, "brief", bid, NULL, NULL), 1);
        tk_frames(sh, 3);
        CHECK(tree_has(sh, bb_t(sh, "cnt.text_too_long")));
        CHECK(!tree_has_raw_status(sh));
        snap(sh, "PLAN-04_brief-over-limit_en-dark_1600x1000");
        /* invalid UTF-8 (unrepresentable): refused explicitly */
        bb_content_draft_set(BB_BRIEF_HOOK, "ok \xED\xA0\x80 surrogate");
        rc = bb_content_save_now(sh);
        CHECK_EQ_INT(rc, BBF_E_FORMAT);
        CHECK_EQ_INT(bb_content_bad_field(), BB_BRIEF_HOOK);
        CHECK_EQ_INT((int)head(wa, &s1, "brief", bid, NULL, NULL), 1);
        tk_frames(sh, 3);
        CHECK(tree_has(sh, bb_t(sh, "cnt.text_invalid")));
        /* back to the stored hook: saving it unchanged writes no member */
        bb_content_draft_set(BB_BRIEF_HOOK, em2000);
        bb_content_draft_set(BB_BRIEF_GOAL, "Goal after refusals");
        CHECK_EQ_INT(bb_content_save_now(sh), BBF_OK);
        rev = head(wa, &s1, "brief", bid, sha, &after);
        CHECK_EQ_INT((int)rev, 2);
        CHECK(member_is(after, "hook", em2000) && member_is(after, "topic", fa2000) && member_is(after, "goal", "Goal after refusals"));
        bbf_free(after);
        free(fa2000); free(em2000); free(em2001);
        printf("W01B-B02 done\n");
    }

    /* ---- B03 untouched members byte-exact; only /goal changes */
    {
        char *em2000 = rep(EMOJI, 2000), *fa1999 = persian_zwnj(1999), *after = NULL, *hj;
        data = item_doc("Preserve members");
        CHECK_EQ_INT(create(wa, &s1, "content_item", data, cid), BBF_OK);
        bbf_free(data);
        data = brief_doc(cid, fa1999, "old goal", em2000, "kept \xF0\x9F\x8C\xB1 verbatim");
        CHECK_EQ_INT(create(wa, &s1, "brief", data, bid), BBF_OK);   /* another writer */
        bbf_free(data);
        reenter(sh, &st, cid);
        bb_content_edit_now();
        bb_content_draft_set(BB_BRIEF_GOAL, "\xD9\x87\xD8\xAF\xD9\x81 \xD8\xAC\xD8\xAF\xDB\x8C\xD8\xAF");   /* "new goal" (FA) */
        CHECK_EQ_INT(bb_content_save_now(sh), BBF_OK);
        rev = head(wa, &s1, "brief", bid, sha, &after);
        CHECK_EQ_INT((int)rev, 2);
        CHECK(member_is(after, "hook", em2000));
        CHECK(member_is(after, "topic", fa1999));
        CHECK(member_is(after, "x_extension", "kept \xF0\x9F\x8C\xB1 verbatim"));
        bbf_free(after);
        hj = bbf_entity_history_json(wa, &s1, "brief", bid, &e);
        {
            cJSON *a = hj ? cJSON_Parse(hj) : NULL, *last = a ? cJSON_GetArrayItem(a, cJSON_GetArraySize(a) - 1) : NULL;
            cJSON *ch = last ? cJSON_GetObjectItem(last, "changed_fields") : NULL;
            CHECK(cJSON_IsArray(ch) && cJSON_GetArraySize(ch) == 1 && cJSON_IsString(cJSON_GetArrayItem(ch, 0)) &&
                  !strcmp(cJSON_GetArrayItem(ch, 0)->valuestring, "/goal"));
            cJSON_Delete(a);
        }
        bbf_free(hj);
        free(em2000); free(fa1999);
        printf("W01B-B03 done\n");
    }

    /* ---- B04 a member the page cannot hold (2100 code points, written elsewhere): shown, never rewritten */
    {
        char *big = persian_zwnj(2100);
        data = item_doc("Unfit stored brief");
        CHECK_EQ_INT(create(wa, &s1, "content_item", data, cid), BBF_OK);
        bbf_free(data);
        data = brief_doc(cid, "topic", NULL, big, NULL);
        CHECK_EQ_INT(create(wa, &s1, "brief", data, bid), BBF_OK);
        bbf_free(data);
        reenter(sh, &st, cid);
        CHECK(tree_has(sh, bb_t(sh, "cnt.brief_unfit")));
        CHECK(state_of(sh, bb_t(sh, "cnt.edit_brief")) & CUI_A11Y_DISABLED);
        bb_content_edit_now();
        CHECK(!bb_content_editing());                                    /* the test hook cannot bypass the lock */
        free(big);
        printf("W01B-B04 done\n");
    }

    /* ---- B06 concurrent first-brief creation */
    {
        char other_bid[37], *d2;
        data = item_doc("Concurrent first brief");
        CHECK_EQ_INT(create(wa, &s1, "content_item", data, cid), BBF_OK);
        bbf_free(data);
        reenter(sh, &st, cid);
        bb_content_edit_now();
        bb_content_draft_set(BB_BRIEF_TOPIC, "Draft typed on this page");
        other = bbf_store_open(&sc, wsa, &e);                            /* the concurrent writer: a second handle */
        CHECK(other != NULL);
        d2 = brief_doc(cid, "Created by the other writer", NULL, NULL, NULL);
        CHECK_EQ_INT(create(other, &s1, "brief", d2, other_bid), BBF_OK);
        bbf_free(d2);
        bbf_store_close(other);
        CHECK_EQ_INT(bb_content_save_now(sh), BBF_E_CONFLICT);
        CHECK(bb_content_editing());                                     /* draft kept */
        CHECK_EQ_INT(live_briefs(wa, &s1, cid), 1);                      /* no duplicate */
        tk_frames(sh, 3);
        CHECK(tree_has(sh, bb_t(sh, "cnt.brief_created_elsewhere")));
        CHECK(tree_has(sh, "Draft typed on this page"));
        CHECK(!tree_has_raw_status(sh));
        snap(sh, "PLAN-04_first-brief-refused_en-dark_1600x1000");
        CHECK(tk_click(sh, bb_t(sh, "cnt.discard_reload")));
        tk_frames(sh, 3);
        CHECK(!bb_content_editing());
        CHECK(tree_has(sh, "Created by the other writer"));
        /* control: no concurrent writer -> the page creates exactly one brief */
        data = item_doc("Single writer first brief");
        CHECK_EQ_INT(create(wa, &s1, "content_item", data, cid), BBF_OK);
        bbf_free(data);
        reenter(sh, &st, cid);
        bb_content_edit_now();
        bb_content_draft_set(BB_BRIEF_TOPIC, "Only writer");
        CHECK_EQ_INT(bb_content_save_now(sh), BBF_OK);
        CHECK_EQ_INT(live_briefs(wa, &s1, cid), 1);
        printf("W01B-B06 boundary: UI re-read immediately before create (same thread); not atomic cross-device uniqueness (Issue #79)\n");
        printf("W01B-B06 done\n");
    }

    /* ---- B08 long history: 150 brief revisions */
    {
        char txt[64];
        data = item_doc("Long history");
        CHECK_EQ_INT(create(wa, &s1, "content_item", data, cid), BBF_OK);
        bbf_free(data);
        data = brief_doc(cid, "rev 1", NULL, NULL, NULL);
        CHECK_EQ_INT(create(wa, &s1, "brief", data, bid), BBF_OK);
        bbf_free(data);
        for (i = 2; i <= 150; i++) {
            snprintf(txt, sizeof txt, "rev %d", i);
            rev = head(wa, &s1, "brief", bid, sha, NULL);
            data = brief_doc(cid, txt, NULL, NULL, NULL);
            CHECK_EQ_INT(update(wa, &s1, "brief", bid, rev, sha, data), BBF_OK);
            bbf_free(data);
        }
        reenter(sh, &st, cid);
        CHECK(tree_has(sh, "b150"));
        CHECK(tree_has(sh, bb_t(sh, "cnt.current_rev")));
        {
            char l[96];
            snprintf(l, sizeof l, "%d %s", 150 - BB_HIST_MAX, bb_t(sh, "cnt.history_older"));
            CHECK(tree_has(sh, l));
        }
        /* the oldest is counted, not drawn: no history item NAMED "b1 · ..." (a random UUID in an accessible VALUE may
         * contain "b1 ·", so values are not searched here) */
        CHECK(tk_find_ex(sh, "b1 \xC2\xB7 ", 0, 1, NULL) < 0);
        CHECK(tk_find_ex(sh, "b150 \xC2\xB7 ", 0, 1, NULL) >= 0);
        snap(sh, "PLAN-04_history-150_en-dark_1600x1000");
        printf("W01B-B08 done\n");
    }

    /* ---- B09 sync transitions (storage-level results, NO server) */
    {
        int n = 0;
        char c9[37], b9[37], l[200];
        CHECK_EQ_INT(bbf_sync_link(wa, "0a0a0a0a-0000-4000-8000-0000000000a1", "0b0b0b0b-0000-4000-8000-0000000000b1",
                                   "0d0d0d0d-0000-4000-8000-0000000000d1", &e), BBF_OK);
        CHECK_EQ_INT(bb_store_set_authority(wa, "admin", 1, "0a0a0a0a-0000-4000-8000-0000000000a1", 0, &e), BBF_OK);   /* R01 B-2: link alone = unknown until /me; the composition root's role */
        push_all(wa, &s1, "accepted", NULL, &n);
        printf("W01B-B09 initial storage-level ack: %d ops\n", n);
        data = item_doc("Sync transitions");
        CHECK_EQ_INT(create(wa, &s1, "content_item", data, c9), BBF_OK);
        bbf_free(data);
        data = brief_doc(c9, "synced topic", NULL, NULL, NULL);
        CHECK_EQ_INT(create(wa, &s1, "brief", data, b9), BBF_OK);
        bbf_free(data);
        push_all(wa, &s1, "accepted", NULL, &n);
        CHECK(n >= 2);
        /* 1. the page edits: pending */
        reenter(sh, &st, c9);
        bb_content_edit_now();
        bb_content_draft_set(BB_BRIEF_GOAL, "edit one");
        CHECK_EQ_INT(bb_content_save_now(sh), BBF_OK);
        tk_frames(sh, 3);
        CHECK(tree_has(sh, bb_t(sh, "cnt.pending_badge")));
        snap(sh, "PLAN-04_sync-pending_en-dark_1600x1000");
        /* 2. acknowledged: nothing says "waiting" any more */
        push_all(wa, &s1, "accepted", NULL, &n);
        CHECK(n >= 1);
        reenter(sh, &st, c9);
        CHECK(!tree_has(sh, bb_t(sh, "cnt.pending_badge")));
        CHECK(!tree_has(sh, bb_t(sh, "cnt.sync_pending_n")));
        CHECK(tree_has(sh, bb_t(sh, "cnt.item_synced")));
        /* 3. retry: still pending (not refused) */
        bb_content_edit_now();
        bb_content_draft_set(BB_BRIEF_GOAL, "edit two");
        CHECK_EQ_INT(bb_content_save_now(sh), BBF_OK);
        push_all(wa, &s1, "retry", NULL, &n);
        CHECK(n >= 1);
        reenter(sh, &st, c9);
        CHECK(tree_has(sh, bb_t(sh, "cnt.pending_badge")));
        CHECK(!tree_has(sh, bb_t(sh, "cnt.refused_badge")));
        /* 4. refused: shown with its stored reason on the item, the board and the header */
        {   /* a new revision on another entity is refused outright (the server's 'forbidden', contract fixture 08) */
            char c10[37];
            data = item_doc("Refused item");
            CHECK_EQ_INT(create(wa, &s1, "content_item", data, c10), BBF_OK);
            bbf_free(data);
            push_all(wa, &s1, "rejected", "forbidden", &n);
            CHECK(n >= 1);
            go(sh, &st, "work/board");
            tk_frames(sh, 4);
            CHECK(tree_has(sh, bb_t(sh, "cnt.sync_refused_n")));
            CHECK(tree_has(sh, bb_t(sh, "cnt.refused_badge")));
            snap(sh, "PLAN-01_sync-refused_en-dark_1600x1000");
            go_content(sh, &st, c10);
            snprintf(l, sizeof l, "%s %s", bb_t(sh, "cnt.refused_by_server"), bb_t(sh, "cnt.reason.forbidden"));
            CHECK(tree_has(sh, l));
            CHECK(!tree_has(sh, bb_t(sh, "cnt.item_synced")));
            CHECK(!tree_has_raw_status(sh));
            snap(sh, "PLAN-04_sync-refused_en-dark_1600x1000");
        }
        printf("W01B-B09 done (storage-level results driven by this test; no server)\n");
    }

    /* ---- B07 large board: 1000 items (last: it changes the board for everything after) */
    {
        char tt[64], last[37], nm[200], oldest[64];
        int n0 = bb_content_visible_rows();
        go(sh, &st, "work/board");
        n0 = bb_content_visible_rows();
        for (i = 0; i < 1000; i++) {
            snprintf(tt, sizeof tt, "{\"title\":\"Bulk %04d\",\"stage\":\"draft\"}", i);
            CHECK_EQ_INT(create(wa, &s1, "content_item", tt, last), BBF_OK);
        }
        go(sh, &st, "home");
        go(sh, &st, "work/board");
        tk_frames(sh, 3);
        CHECK_EQ_INT(bb_content_visible_rows(), n0 + 1000);
        snprintf(nm, sizeof nm, "%d %s", n0 + 1000, bb_t(sh, "cnt.items"));
        CHECK(tree_has(sh, nm));                                          /* truthful count */
        snprintf(nm, sizeof nm, "%s Bulk 0999", bb_t(sh, "cnt.open"));
        CHECK(tk_find(sh, nm, NULL) >= 0);                                /* newest first, no filter needed */
        snprintf(oldest, sizeof oldest, "%s Bulk 0000", bb_t(sh, "cnt.open"));
        CHECK(tk_find(sh, oldest, NULL) < 0);                             /* paged, and said so */
        CHECK(tk_find_ex(sh, bb_t(sh, "cnt.show_more"), 0, 1, NULL) >= 0);
        snap(sh, "PLAN-01_large-board_en-dark_1600x1000");
        bb_content_board_filters(0, 0, 0, "Bulk 0000");
        tk_frames(sh, 3);
        CHECK(tk_find(sh, oldest, NULL) >= 0);                            /* search covers every row */
        bb_content_board_filters(0, 0, 0, "");
        tk_frames(sh, 3);
        bb_content_board_pages(BB_COL_IDEAS, 11);                        /* as 10 "Show more" presses would */
        tk_frames(sh, 3);
        CHECK(tree_has(sh, "Bulk 0000"));
        CHECK(tk_find_ex(sh, bb_t(sh, "cnt.show_more"), 0, 1, NULL) < 0);  /* nothing left behind */
        printf("W01B-B07 done (%d rows)\n", bb_content_visible_rows());
    }

    /* ---- snapshots EN/FA x dark/light of a long Persian brief (headless, labelled) */
    {
        char *fa = persian_zwnj(600);
        data = item_doc("\xD9\x85\xD8\xB3\xDB\x8C\xD8\xB1 \xDA\x86\xD8\xA7\xD9\x84\xD9\x88\xD8\xB3\xE2\x80\x8C\xD9\x87\xD8\xA7");
        CHECK_EQ_INT(create(wa, &s1, "content_item", data, cid), BBF_OK);
        bbf_free(data);
        data = brief_doc(cid, fa, "\xD9\x81\xD8\xB1\xD9\x88\xD8\xB4 \xD8\xAA\xD9\x88\xD8\xB1", NULL, NULL);
        CHECK_EQ_INT(create(wa, &s1, "brief", data, bid), BBF_OK);
        bbf_free(data);
        for (i = 0; i < 4; i++) {
            char nm[96];
            int f = i / 2, li = i % 2;
            set_look(&st, f, li);
            reenter(sh, &st, cid);
            tk_frames(sh, 4);
            snprintf(nm, sizeof nm, "PLAN-04_fa-brief_%s-%s_1600x1000", f ? "fa" : "en", li ? "light" : "dark");
            snap(sh, nm);
        }
        free(fa);
        set_look(&st, 0, 0);
    }

    printf("ui_content_bounds=checked real_storage=1 fixture=0 server=none\n");
    bb_shell_destroy(sh);
    bb_services_bind(NULL);
    bb_content_reset_view();
    bbf_store_close(wa);
    return CHECK_DONE("test_ui_content_bounds");
}
