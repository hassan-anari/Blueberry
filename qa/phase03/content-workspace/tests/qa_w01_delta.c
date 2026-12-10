/* PH03-W-QA02 (QA-owned, independent): DELTA probes for the R01 remediation of PR #73, complementing the ORIGINAL probe
 * qa_w01_content.c (which is run unchanged). REAL C storage through bbf_ui_context, headless shell, no server.
 *   QA-W01D <id> result=<PASS|DEFECT|OBSERVED> <detail>
 *  X01 astral (4-byte) brief field at exactly 2000 code points: saved byte-exact
 *  X02 2001 code points: refused before storage, nothing written, draft kept, localized reason, no raw status
 *  X03 invalid UTF-8 (overlong, surrogate, > U+10FFFF): refused, nothing written
 *  X04 titles: 500 astral code points accepted byte-exact; 501 refused; empty refused; nothing created on refusal
 *  X05 untouched members (2000 astral hook + unknown `references`) preserved when another field is edited
 *  X06 first-brief conflict: refusal message, draft kept, "discard and load" shows the other writer's brief, one live brief
 *  X07 board pagination: 250 items in one column -> truthful count, "Show more (150)", newest first, oldest findable
 *  X08 history 150 revisions: head present, "86 older revisions not shown"
 *  X09 refused -> later revision acknowledged: refusal cleared, no stale "waiting" text
 *  X10 FA locale: stale refusal and save confirmation localized, no BBF_E_ text anywhere; brief labels use bN
 *  X11 EN labels: save confirmation "brief revision bN", never "revision rN" for a brief */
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
#include <stdarg.h>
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
#ifndef QA_EVIDENCE
#define QA_EVIDENCE "."
#endif
#if defined(__MINGW32__)
#define QA_PRINTF gnu_printf
#else
#define QA_PRINTF printf
#endif

static int g_def, g_pass, g_obs;
#if defined(__GNUC__)
static void report(const char *id, int ok, const char *fmt, ...) __attribute__((format(QA_PRINTF, 3, 4)));
#endif
static void report(const char *id, int ok, const char *fmt, ...) {
    va_list ap;
    printf("QA-W01D %s result=%s ", id, ok > 0 ? "PASS" : ok == 0 ? "DEFECT" : "OBSERVED");
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    if (ok > 0) g_pass++; else if (ok == 0) g_def++; else g_obs++;
}
static void snap(bb_shell *sh, const char *name) {
    char path[512];
    snprintf(path, sizeof path, "%s/QAD_%s.png", QA_EVIDENCE, name);
    bb_shell_write_png(sh, path);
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
        if (t->nodes[i].name && strstr(t->nodes[i].name, needle)) return 1;
        if (t->nodes[i].value && strstr(t->nodes[i].value, needle)) return 1;
    }
    return 0;
}
static int node_y(bb_shell *sh, const char *name) {
    cui_rect r = { 0, 0, 0, 0 };
    return tk_find(sh, name, &r) >= 0 ? (int)r.y : -1;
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
        if (data_out && d) *data_out = cJSON_PrintUnformatted(d);
    }
    cJSON_Delete(o);
    bbf_free(j);
    return rev;
}
static char *member(const char *data, const char *k) {
    cJSON *o = data ? cJSON_Parse(data) : NULL, *v = o ? cJSON_GetObjectItem(o, k) : NULL;
    char *r = NULL;
    if (cJSON_IsString(v)) r = bbf_strdup(v->valuestring);
    else if (v) { char *t = cJSON_PrintUnformatted(v); r = bbf_strdup(t); cJSON_free(t); }
    cJSON_Delete(o);
    return r;
}
static int count_items(bbf_store *s, const bbf_scope *sc) {
    bbf_error e;
    char *j = bbf_entity_list_json(s, sc, "content_item", 0, &e);
    cJSON *a = j ? cJSON_Parse(j) : NULL;
    int n = a ? cJSON_GetArraySize(a) : -1;
    cJSON_Delete(a);
    bbf_free(j);
    return n;
}
static int live_briefs(bbf_store *s, const bbf_scope *sc, const char *cid) {
    bbf_error e;
    char *j = bbf_entity_list_json(s, sc, "brief", 0, &e);
    bb_brief b;
    int n = -1;
    memset(&b, 0, sizeof b);
    if (j && bb_brief_find(j, cid, &b) == 0) n = b.live_count;
    bb_brief_free(&b);
    bbf_free(j);
    return n;
}
static char *astral(int n) {   /* n x U+1F600 (4 bytes each) */
    char *b = (char *)malloc((size_t)n * 4 + 1), *p = b;
    int i;
    for (i = 0; i < n; i++) { *p++ = (char)0xF0; *p++ = (char)0x9F; *p++ = (char)0x98; *p++ = (char)0x80; }
    *p = 0;
    return b;
}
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
static char *bjson(const char *cid, const char *topic, const char *hook, int with_refs) {
    cJSON *d = cJSON_CreateObject();
    char *t, *r;
    cJSON_AddStringToObject(d, "content_id", cid);
    if (topic) cJSON_AddStringToObject(d, "topic", topic);
    if (hook) cJSON_AddStringToObject(d, "hook", hook);
    if (with_refs) { cJSON *a = cJSON_AddArrayToObject(d, "references"), *o = cJSON_CreateObject(); cJSON_AddStringToObject(o, "label", "REF-QA"); cJSON_AddItemToArray(a, o); }
    t = cJSON_PrintUnformatted(d);
    cJSON_Delete(d);
    r = bbf_strdup(t);
    cJSON_free(t);
    return r;
}
static int any_raw_status(bb_shell *sh) { return tree_has(sh, "BBF_E_"); }
static void ack_all(bbf_store *s, const bbf_scope *sc, const char *status_forbidden_for) {
    bbf_error e;
    int round, seq = 1000;
    for (round = 0; round < 60; round++) {
        char *req = bbf_sync_push_begin(s, sc, bbf_unix_ms(), 25, &e);
        cJSON *rq = req ? cJSON_Parse(req) : NULL, *ops = rq ? cJSON_GetObjectItem(rq, "ops") : NULL, *op;
        if (!req) break;
        cJSON_ArrayForEach(op, ops) {
            cJSON *oid = cJSON_GetObjectItem(op, "op_id"), *er = cJSON_GetObjectItem(op, "entity_rev"), *es = cJSON_GetObjectItem(op, "sha256"),
                  *eid = cJSON_GetObjectItem(op, "entity_id");
            char res[420], s8[16];
            if (!cJSON_IsString(oid) || !cJSON_IsNumber(er)) continue;
            if (status_forbidden_for && cJSON_IsString(eid) && !strcmp(eid->valuestring, status_forbidden_for))
                snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"rejected\",\"problem\":{\"code\":\"forbidden\",\"status\":403,\"title\":\"Forbidden\"}}", oid->valuestring);
            else
                snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"accepted\",\"acked_rev\":%lld,\"acked_sha256\":%s%s%s,\"server_seq\":%d,\"duplicate\":false}",
                         oid->valuestring, (long long)er->valuedouble, cJSON_IsString(es) ? "\"" : "", cJSON_IsString(es) ? es->valuestring : "null",
                         cJSON_IsString(es) ? "\"" : "", seq++);
            bbf_sync_push_result(s, sc, oid->valuestring, res, bbf_unix_ms(), 0, s8, &e);
        }
        cJSON_Delete(rq);
        bbf_free(req);
    }
}

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_ui_context ctx;
    bbf_paths p;
    bbf_store_config sc;
    bbf_store *wa;
    bbf_scope s1, s2;
    char root[600], wsa[37], a1[37], a2[37], cid[37], bid[37], sha[65];
    char *data, *v;
    long long rev;
    int rc, i;

    setvbuf(stdout, NULL, _IONBF, 0);
    MKDIR(QA_EVIDENCE);
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/qa-w01d-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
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
    if (!sh) return CHECK_DONE("qa_w01_delta");
    cui_a11y_enable(tk_ui(sh), true);
    bb_services_bind(&ctx);
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "QA Delta", wsa, &e), BBF_OK);
    wa = bbf_store_open(&sc, wsa, &e);
    CHECK(wa != NULL);
    if (!wa) return CHECK_DONE("qa_w01_delta");
    CHECK_EQ_INT(bbf_brand_create(wa, "QA D1", "fa", a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(wa, "QA D2", "en", a2, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a1, &s1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a2, &s2, &e), BBF_OK);
    ctx.workspace = wa;
    ctx.scope = s1;
    ctx.generation++;

    /* ---------------- X01 / X02 / X03 brief field boundaries through the page */
    CHECK_EQ_INT(create(wa, &s1, "content_item", "{\"title\":\"QA boundary item\",\"stage\":\"draft\"}", cid), BBF_OK);
    data = bjson(cid, "t", NULL, 0);
    CHECK_EQ_INT(create(wa, &s1, "brief", data, bid), BBF_OK);
    bbf_free(data);
    go(sh, &st, "work/board");
    go_content(sh, &st, cid);
    {
        char *a = astral(2000);
        bb_content_edit_now();
        bb_content_draft_set(BB_BRIEF_HOOK, a);
        rc = bb_content_save_now(sh);
        tk_frames(sh, 3);
        rev = head(wa, &s1, "brief", bid, sha, &data);
        v = member(data, "hook");
        report("X01-astral-2000", rc == BBF_OK && v && !strcmp(v, a) ? 1 : 0, "hook = 2000 x U+1F600 (8000 bytes): save rc=%s brief rev=%lld identical=%d",
               bbf_status_name(rc), rev, v && !strcmp(v, a));
        bbf_free(v);
        cJSON_free(data);
        free(a);
    }
    {
        char *a = astral(2001);
        long long r0 = head(wa, &s1, "brief", bid, NULL, NULL);
        bb_content_edit_now();
        bb_content_draft_set(BB_BRIEF_GOAL, a);
        rc = bb_content_save_now(sh);
        tk_frames(sh, 3);
        report("X02-astral-2001", rc != BBF_OK && head(wa, &s1, "brief", bid, NULL, NULL) == r0 && bb_content_editing() &&
                                       tree_has(sh, bb_t(sh, "cnt.text_too_long")) && !any_raw_status(sh) ? 1 : 0,
               "goal = 2001 x U+1F600: rc=%s, brief rev unchanged=%d, draft kept=%d, 'is too long' shown=%d, raw BBF_E_ text=%d, bad_field=%d",
               bbf_status_name(rc), head(wa, &s1, "brief", bid, NULL, NULL) == r0, bb_content_editing(), tree_has(sh, bb_t(sh, "cnt.text_too_long")),
               any_raw_status(sh), bb_content_bad_field());
        snap(sh, "X02_too-long_en-dark_1600x1000");
        free(a);
    }
    {
        static const char *const bad[] = { "ok \xC0\x80 overlong", "ok \xED\xA0\x80 surrogate", "ok \xF4\x90\x80\x80 beyond", "ok \xE2\x82 cut" };
        int ok = 1;
        long long r0 = head(wa, &s1, "brief", bid, NULL, NULL);
        for (i = 0; i < 4; i++) {
            bb_content_edit_now();
            bb_content_draft_set(BB_BRIEF_CTA, bad[i]);
            rc = bb_content_save_now(sh);
            tk_frames(sh, 2);
            if (rc == BBF_OK || head(wa, &s1, "brief", bid, NULL, NULL) != r0 || !tree_has(sh, bb_t(sh, "cnt.text_invalid")) || any_raw_status(sh)) {
                ok = 0;
                printf("QA-W01D X03 case %d rc=%s invalid_text_shown=%d\n", i, bbf_status_name(rc), tree_has(sh, bb_t(sh, "cnt.text_invalid")));
            }
        }
        report("X03-invalid-utf8", ok, "overlong / surrogate / > U+10FFFF / truncated sequence: all refused, nothing written, localized reason");
    }

    /* ---------------- X05 untouched members (astral hook + unknown references) */
    {
        char c5[37], b5[37], *a = astral(2000), *refs;
        CHECK_EQ_INT(create(wa, &s1, "content_item", "{\"title\":\"QA untouched\",\"stage\":\"draft\"}", c5), BBF_OK);
        data = bjson(c5, "topic", a, 1);
        CHECK_EQ_INT(create(wa, &s1, "brief", data, b5), BBF_OK);
        bbf_free(data);
        go(sh, &st, "work/board");
        go_content(sh, &st, c5);
        bb_content_edit_now();
        bb_content_draft_set(BB_BRIEF_AUDIENCE, "edited audience only");
        rc = bb_content_save_now(sh);
        tk_frames(sh, 3);
        rev = head(wa, &s1, "brief", b5, NULL, &data);
        v = member(data, "hook");
        refs = member(data, "references");
        report("X05-untouched", rc == BBF_OK && rev == 2 && v && !strcmp(v, a) && refs && strstr(refs, "REF-QA") ? 1 : 0,
               "edit audience; 2000-astral hook identical=%d, unknown references kept=%d, rev=%lld", v && !strcmp(v, a), refs && strstr(refs, "REF-QA") != NULL, rev);
        bbf_free(v);
        bbf_free(refs);
        cJSON_free(data);
        free(a);
    }

    /* ---------------- X04 titles */
    {
        char *t500 = astral(500), *t501 = astral(501);
        int n0 = count_items(wa, &s1), ok;
        int r500 = bb_content_quick_add(sh, t500), n1 = count_items(wa, &s1);
        int r501 = bb_content_quick_add(sh, t501), n2 = count_items(wa, &s1);
        int r0 = bb_content_quick_add(sh, ""), n3 = count_items(wa, &s1);
        char *lj = bbf_entity_list_json(wa, &s1, "content_item", 0, &e);
        ok = lj && strstr(lj, t500) != NULL;
        bbf_free(lj);
        report("X04-titles", r500 == BBF_OK && n1 == n0 + 1 && ok && r501 != BBF_OK && n2 == n1 && r0 != BBF_OK && n3 == n2 ? 1 : 0,
               "500 astral -> %s stored identical=%d; 501 -> %s created=%d; empty -> %s created=%d", bbf_status_name(r500), ok, bbf_status_name(r501),
               n2 - n1, bbf_status_name(r0), n3 - n2);
        free(t500);
        free(t501);
    }

    /* ---------------- X06 first-brief conflict */
    {
        char c6[37], ob[37];
        bbf_store *other;
        CHECK_EQ_INT(create(wa, &s1, "content_item", "{\"title\":\"QA first brief\",\"stage\":\"draft\"}", c6), BBF_OK);
        go(sh, &st, "work/board");
        go_content(sh, &st, c6);
        bb_content_edit_now();
        bb_content_draft_set(BB_BRIEF_TOPIC, "Draft topic QA06");
        other = bbf_store_open(&sc, wsa, &e);
        CHECK(other != NULL);
        data = bjson(c6, "Other writer QA06", NULL, 0);
        CHECK_EQ_INT(create(other, &s1, "brief", data, ob), BBF_OK);
        bbf_free(data);
        bbf_store_close(other);
        rc = bb_content_save_now(sh);
        tk_frames(sh, 3);
        {
            int msg = tree_has(sh, bb_t(sh, "cnt.brief_created_elsewhere")), kept = bb_content_editing() && tree_has(sh, "Draft topic QA06");
            int loaded;
            snap(sh, "X06_first-brief-conflict_en-dark_1600x1000");
            CHECK(tk_click(sh, bb_t(sh, "cnt.discard_reload")));
            tk_frames(sh, 4);
            loaded = tree_has(sh, "Other writer QA06") && !bb_content_editing();
            report("X06-first-brief", rc == BBF_E_CONFLICT && msg && kept && loaded && live_briefs(wa, &s1, c6) == 1 && !any_raw_status(sh) ? 1 : 0,
                   "rc=%s message=%d draft kept=%d, discard+load shows other writer=%d, live briefs=%d (UI re-read only; not atomic cross-device - Issue #79)",
                   bbf_status_name(rc), msg, kept, loaded, live_briefs(wa, &s1, c6));
        }
    }

    /* ---------------- X08 history 150 */
    {
        char c8[37], b8[37], txt[32], line[96];
        CHECK_EQ_INT(create(wa, &s1, "content_item", "{\"title\":\"QA history 150\",\"stage\":\"draft\"}", c8), BBF_OK);
        data = bjson(c8, "rev 1", NULL, 0);
        CHECK_EQ_INT(create(wa, &s1, "brief", data, b8), BBF_OK);
        bbf_free(data);
        for (i = 2; i <= 150; i++) {
            snprintf(txt, sizeof txt, "rev %d", i);
            rev = head(wa, &s1, "brief", b8, sha, NULL);
            data = bjson(c8, txt, NULL, 0);
            CHECK_EQ_INT(update(wa, &s1, "brief", b8, rev, sha, data), BBF_OK);
            bbf_free(data);
        }
        go(sh, &st, "work/board");
        go_content(sh, &st, c8);
        tk_frames(sh, 4);
        snprintf(line, sizeof line, "86 %s", bb_t(sh, "cnt.history_older"));
        report("X08-history-150", tree_has(sh, "b150") && tree_has(sh, line) && tree_has(sh, bb_t(sh, "cnt.current_rev")) ? 1 : 0,
               "150 revisions: b150 shown=%d, '%s' shown=%d, Current badge=%d", tree_has(sh, "b150"), line, tree_has(sh, line),
               tree_has(sh, bb_t(sh, "cnt.current_rev")));
    }

    /* ---------------- X11 EN labels + X09 refusal cleared by a later acknowledged revision */
    {
        char c9[37], b9[37], lbl[96];
        CHECK_EQ_INT(bbf_sync_link(wa, "0a0a0a0a-0000-4000-8000-0000000000a1", "0b0b0b0b-0000-4000-8000-0000000000b1",
                                   "0d0d0d0d-0000-4000-8000-0000000000d1", &e), BBF_OK);
        CHECK_EQ_INT(create(wa, &s1, "content_item", "{\"title\":\"QA nine\",\"stage\":\"draft\"}", c9), BBF_OK);
        data = bjson(c9, "before", NULL, 0);
        CHECK_EQ_INT(create(wa, &s1, "brief", data, b9), BBF_OK);
        bbf_free(data);
        ack_all(wa, &s1, NULL);
        go(sh, &st, "work/board");
        go_content(sh, &st, c9);
        bb_content_edit_now();
        bb_content_draft_set(BB_BRIEF_GOAL, "goal two");
        CHECK_EQ_INT(bb_content_save_now(sh), BBF_OK);
        tk_frames(sh, 3);
        snprintf(lbl, sizeof lbl, "%s b2", bb_t(sh, "cnt.saved"));
        report("X11-labels-en", tree_has(sh, lbl) && !tree_has(sh, "revision r2 ") ? 1 : 0, "save confirmation '%s' shown=%d", lbl, tree_has(sh, lbl));
        ack_all(wa, &s1, b9);   /* refuse b2 */
        go(sh, &st, "work/board");
        go_content(sh, &st, c9);
        tk_frames(sh, 3);
        {
            int refused = tree_has(sh, bb_t(sh, "cnt.refused_badge")) || tree_has(sh, bb_t(sh, "cnt.refused_by_server"));
            int stale = tree_has(sh, lbl);
            snap(sh, "X09_refused_en-dark_1600x1000");
            bb_content_edit_now();
            bb_content_draft_set(BB_BRIEF_GOAL, "goal three");
            CHECK_EQ_INT(bb_content_save_now(sh), BBF_OK);
            tk_frames(sh, 2);
            ack_all(wa, &s1, NULL);
            go(sh, &st, "work/board");
            go_content(sh, &st, c9);
            tk_frames(sh, 3);
            report("X09-refusal-cleared", refused && !stale && !tree_has(sh, bb_t(sh, "cnt.refused_badge")) && !tree_has(sh, bb_t(sh, "cnt.pending_badge")) ? 1 : 0,
                   "after refusal: refused shown=%d stale save text=%d; after b3 acknowledged: refused=%d pending=%d", refused, stale,
                   tree_has(sh, bb_t(sh, "cnt.refused_badge")), tree_has(sh, bb_t(sh, "cnt.pending_badge")));
        }
    }

    /* ---------------- X10 FA locale */
    {
        char c10[37], b10[37], lbl[160];
        bbf_store *other;
        bb_ui_state_set_locale(&st, BBF_LOCALE_FA);
        CHECK_EQ_INT(create(wa, &s1, "content_item", "{\"title\":\"QA ten\",\"stage\":\"draft\"}", c10), BBF_OK);
        data = bjson(c10, "t", NULL, 0);
        CHECK_EQ_INT(create(wa, &s1, "brief", data, b10), BBF_OK);
        bbf_free(data);
        go(sh, &st, "work/board");
        go_content(sh, &st, c10);
        bb_content_edit_now();
        bb_content_draft_set(BB_BRIEF_GOAL, "هدف");
        CHECK_EQ_INT(bb_content_save_now(sh), BBF_OK);
        tk_frames(sh, 3);
        snprintf(lbl, sizeof lbl, "%s b2", bb_t(sh, "cnt.saved"));
        {
            int saved_fa = tree_has(sh, lbl);
            bb_content_edit_now();
            bb_content_draft_set(BB_BRIEF_CTA, "فراخوان");
            other = bbf_store_open(&sc, wsa, &e);
            rev = head(other, &s1, "brief", b10, sha, NULL);
            data = bjson(c10, "elsewhere", NULL, 0);
            CHECK_EQ_INT(update(other, &s1, "brief", b10, rev, sha, data), BBF_OK);
            bbf_free(data);
            bbf_store_close(other);
            rc = bb_content_save_now(sh);
            tk_frames(sh, 3);
            snap(sh, "X10_stale_fa-dark_1600x1000");
            report("X10-fa-localized", saved_fa && rc == BBF_E_CONFLICT && tree_has(sh, bb_t(sh, "cnt.stale_refused")) && !any_raw_status(sh) &&
                                           strcmp(bb_t(sh, "cnt.stale_refused"), "cnt.stale_refused") ? 1 : 0,
                   "FA: save confirmation '... b2' shown=%d; stale refusal rc=%s localized text shown=%d; raw BBF_E_ text=%d",
                   saved_fa, bbf_status_name(rc), tree_has(sh, bb_t(sh, "cnt.stale_refused")), any_raw_status(sh));
        }
        bb_ui_state_set_locale(&st, BBF_LOCALE_EN);
        tk_frames(sh, 3);
    }

    /* ---------------- X07 board pagination (fresh brand scope; last) */
    {
        char t[64], nm[128], nm_old[128], line[64], line2[64], last[37];
        int y_new, y_mid, shown_more;
        ctx.scope = s2;
        ctx.generation++;
        for (i = 0; i < 250; i++) {
            snprintf(t, sizeof t, "{\"title\":\"QB %03d\",\"stage\":\"draft\"}", i);
            CHECK_EQ_INT(create(wa, &s2, "content_item", t, last), BBF_OK);
        }
        go(sh, &st, "home");
        go(sh, &st, "work/board");
        tk_frames(sh, 4);
        snprintf(line, sizeof line, "250 %s", bb_t(sh, "cnt.items"));
        snprintf(line2, sizeof line2, "%s (150)", bb_t(sh, "cnt.show_more"));
        snprintf(nm, sizeof nm, "%s QB 249", bb_t(sh, "cnt.open"));
        snprintf(nm_old, sizeof nm_old, "%s QB 000", bb_t(sh, "cnt.open"));
        y_new = node_y(sh, nm);
        snprintf(t, sizeof t, "%s QB 200", bb_t(sh, "cnt.open"));
        y_mid = node_y(sh, t);
        shown_more = tree_has(sh, line2);
        snap(sh, "X07_board-250_en-dark_1600x1000");
        {
            int oldest_hidden = tk_find(sh, nm_old, NULL) < 0, found_oldest;
            bb_content_board_filters(0, 0, 0, "QB 000");
            tk_frames(sh, 4);
            found_oldest = tk_find(sh, nm_old, NULL) >= 0;
            bb_content_board_filters(0, 0, 0, "");
            tk_frames(sh, 3);
            report("X07-board-250", tree_has(sh, line) && shown_more && y_new >= 0 && y_mid > y_new && oldest_hidden && found_oldest &&
                                        bb_content_visible_rows() == 250 ? 1 : 0,
                   "250 items: count '%s'=%d, '%s'=%d, newest first (y QB249=%d < y QB200=%d), oldest not drawn=%d, oldest found by search=%d, model rows=%d",
                   line, tree_has(sh, line), line2, shown_more, y_new, y_mid, oldest_hidden, found_oldest, bb_content_visible_rows());
        }
    }

    printf("QA-W01D SUMMARY pass=%d defect=%d observed=%d real_storage=1 server=none\n", g_pass, g_def, g_obs);
    bb_shell_destroy(sh);
    bb_services_bind(NULL);
    bb_content_reset_view();
    bbf_store_close(wa);
    return CHECK_DONE("qa_w01_delta");
}
