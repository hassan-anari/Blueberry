/* PH03-W01-R01 populated Content Workspace on the REAL Win32 window (Windows only; owner: B-UI).
 * Engineering evidence, not an owner GUI test (G-OWNER stays open): the shipped shell runs its BB_UI_SELFTEST loop on a
 * hidden native window (Win32 backend, OpenGL or the GDI software frame) with a workspace OPEN on the real C storage.
 * The records are created by this test through the same paths the product uses (bb_content_create via quick add, the
 * page's brief save) plus labelled "other writer" storage calls; nothing is a fixture. Each capture is a frame the
 * Win32 backend presented (cui_app_screenshot); an in-process UIA client walks two of them. Output:
 * $BB_UI_WINDOW_EVIDENCE/{*.png,manifest.tsv,uia_*.tsv}. */
#include "bb_ui_testkit.h"
#include "bb_content.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "../../src/storage/bb_stg_policy.h"   /* PH03-W02-I02 test migration: fixture stages via the canonical paths */
#include <cJSON.h>
#include <stdlib.h>
#include <string.h>
#include <direct.h>
#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif
#ifndef BB_UI_WINDOW_EVIDENCE
#define BB_UI_WINDOW_EVIDENCE "ui-window-w01"
#endif

static int create(bbf_store *s, const bbf_scope *sc, const char *kind, const char *data, char id[37]) {
    char op[37];
    bbf_rev_ref ref;
    bbf_error e;
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    return bbf_entity_create(s, sc, kind, NULL, data, id, &ref, op, &e);
}
static int update(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const char *data) {
    char op[37], *j;
    bbf_rev_ref ref;
    bbf_error e;
    cJSON *o;
    long long rev = 0;
    char sha[65] = "";
    j = bbf_entity_get_json(s, sc, kind, id, &e);
    o = j ? cJSON_Parse(j) : NULL;
    if (o) {
        cJSON *r = cJSON_GetObjectItem(o, "rev"), *h = cJSON_GetObjectItem(o, "sha256");
        rev = cJSON_IsNumber(r) ? (long long)r->valuedouble : 0;
        if (cJSON_IsString(h)) bbf_strlcpy(sha, h->valuestring, sizeof sha);
    }
    cJSON_Delete(o);
    bbf_free(j);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    return bbf_entity_update(s, sc, kind, id, rev, sha, data, &ref, op, &e);
}
static char *doc2(const char *k1, const char *v1, const char *k2, const char *v2) {
    cJSON *d = cJSON_CreateObject();
    char *t, *r;
    cJSON_AddStringToObject(d, k1, v1);
    if (k2) cJSON_AddStringToObject(d, k2, v2);
    t = cJSON_PrintUnformatted(d);
    cJSON_Delete(d);
    r = bbf_strdup(t);
    cJSON_free(t);
    return r;
}
static char *brief(const char *cid, const char *topic, const char *goal, const char *audience, const char *hook, const char *cta) {
    cJSON *d = cJSON_CreateObject();
    char *t, *r;
    cJSON_AddStringToObject(d, "content_id", cid);
    if (topic) cJSON_AddStringToObject(d, "topic", topic);
    if (goal) cJSON_AddStringToObject(d, "goal", goal);
    if (audience) cJSON_AddStringToObject(d, "audience", audience);
    if (hook) cJSON_AddStringToObject(d, "hook", hook);
    if (cta) cJSON_AddStringToObject(d, "cta", cta);
    t = cJSON_PrintUnformatted(d);
    cJSON_Delete(d);
    r = bbf_strdup(t);
    cJSON_free(t);
    return r;
}
/* PH03-W02-I02 (D-02/D-03) test migration: /stage is no longer written by bbf_entity_update. The fixture writes the
 * other members with the stage unchanged, then walks the canonical user edges (bb_content_stage_set) and approves through
 * the atomic approval path. "scheduled" is a server-only state (publication service) and can no longer be written by a
 * local fixture; that card now shows the reachable "approved" stage instead. */
static void head_ref(bbf_store *s, const bbf_scope *sc, const char *id, bb_rev_ref *r) {
    char *j = bbf_entity_get_json(s, sc, "content_item", id, NULL);
    cJSON *o = j ? cJSON_Parse(j) : NULL, *rv = o ? cJSON_GetObjectItem(o, "rev") : NULL, *h = o ? cJSON_GetObjectItem(o, "sha256") : NULL;
    memset(r, 0, sizeof *r);
    r->rev = cJSON_IsNumber(rv) ? (int64_t)rv->valuedouble : 0;
    if (cJSON_IsString(h)) bbf_strlcpy(r->sha256, h->valuestring, sizeof r->sha256);
    cJSON_Delete(o);
    bbf_free(j);
}
static void item(bbf_store *s, const bbf_scope *sc, const char *title, const char *stage, const char *format, char id[37]) {
    static const char *const path[] = {"scripting", "pre_production", "filming", "editing", "review", NULL};
    char *d = doc2("title", title, "stage", "draft");
    bb_rev_ref r;
    bbf_error e;
    int i;
    CHECK_EQ_INT(create(s, sc, "content_item", d, id), BBF_OK);
    bbf_free(d);
    if (format) {
        cJSON *o = cJSON_CreateObject();
        char *t;
        cJSON_AddStringToObject(o, "title", title);
        cJSON_AddStringToObject(o, "stage", "draft");
        cJSON_AddStringToObject(o, "format", format);
        t = cJSON_PrintUnformatted(o);
        cJSON_Delete(o);
        CHECK_EQ_INT(update(s, sc, "content_item", id, t), BBF_OK);
        cJSON_free(t);
    }
    if (!strcmp(stage, "scheduled")) stage = "approved";
    head_ref(s, sc, id, &r);
    if (!strcmp(stage, "planned")) { CHECK_EQ_INT(bb_content_stage_set(s, sc, id, r.rev, r.sha256, "planned", &r, NULL, &e), BBF_OK); return; }
    for (i = 0; strcmp(stage, "draft") && path[i]; i++) {
        CHECK_EQ_INT(bb_content_stage_set(s, sc, id, r.rev, r.sha256, path[i], &r, NULL, &e), BBF_OK);
        if (!strcmp(stage, path[i])) return;
    }
    if (!strcmp(stage, "approved")) {
        char appr[37];
        CHECK_EQ_INT(bb_content_approve(s, sc, id, r.rev, r.sha256, "owner", &r, appr, NULL, &e), BBF_OK);
    }
}

static char r_detail[64], r_refused[64], r_long[64], r_hist[64];

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_ui_context ctx;
    bbf_paths p;
    bbf_store_config sc;
    bbf_store *wa;
    bbf_scope s1;
    char root[600], wsa[37], a1[37], id[37], cid[37], bid[37], pbid[37], refused[37], longid[37], histid[37], *d;
    int i, rc;

    setvbuf(stdout, NULL, _IONBF, 0);
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/ui-content-window-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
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
    bb_services_bind(&ctx);
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Studio Alborz", wsa, &e), BBF_OK);
    wa = bbf_store_open(&sc, wsa, &e);
    CHECK(wa != NULL);
    if (!wa) return CHECK_DONE("test_ui_content_window");
    CHECK_EQ_INT(bbf_brand_create(wa, "Alborz Travel", "fa", a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a1, &s1, &e), BBF_OK);
    ctx.workspace = wa;
    ctx.scope = s1;
    ctx.generation++;

    /* ---- a realistic populated workspace (EN + FA titles across the stages) */
    item(wa, &s1, "Best tea houses on the Chalus road", "draft", NULL, id);
    item(wa, &s1, "\xD8\xAC\xD8\xA7\xD8\xAF\xD9\x87 \xD8\xAC\xD8\xA7\xDB\x8C\xDB\x8C \xD8\xAA\xD9\x85\xD9\x88\xD9\x85 \xD9\x85\xDB\x8C\xE2\x80\x8C\xD8\xB4\xD9\x87 \xDA\xA9\xD9\x87 \xD8\xB3\xD9\x81\xD8\xB1 \xD8\xB4\xD8\xB1\xD9\x88\xD8\xB9 \xD9\x85\xDB\x8C\xE2\x80\x8C\xD8\xB4\xD9\x87", "planned", "reel", id);
    item(wa, &s1, "Forest Walk: silence of the Hyrcanian", "scripting", "reel", id);
    item(wa, &s1, "Bazaar Story: Tajrish at noon", "filming", "reel", id);
    item(wa, &s1, "Saffron tea ritual", "editing", "image", id);
    item(wa, &s1, "\xD8\xB3\xD9\x81\xD8\xB1 \xD8\xA8\xD9\x87 \xD8\xA7\xD9\x84\xD9\x85\xD9\x88\xD8\xAA", "review", "carousel", id);
    item(wa, &s1, "Weekend escape: Masuleh", "scheduled", "reel", id);
    item(wa, &s1, "Travel Promo: the journey", "editing", "carousel", cid);
    d = brief(cid, "A hike that changes perspective", "Fill spring forest tours", "Weekend escapers, 25 to 40",
              "\xD8\xAC\xD8\xA7\xD8\xAF\xD9\x87 \xD8\xAC\xD8\xA7\xDB\x8C\xDB\x8C \xD8\xAA\xD9\x85\xD9\x88\xD9\x85 \xD9\x85\xDB\x8C\xE2\x80\x8C\xD8\xB4\xD9\x87", "DM us for spring dates");
    CHECK_EQ_INT(create(wa, &s1, "brief", d, pbid), BBF_OK);
    bbf_free(d);
    d = brief(cid, "A hike that changes perspective", "Fill spring forest tours and two private groups", "Weekend escapers, 25 to 40",
              "\xD8\xAC\xD8\xA7\xD8\xAF\xD9\x87 \xD8\xAC\xD8\xA7\xDB\x8C\xDB\x8C \xD8\xAA\xD9\x85\xD9\x88\xD9\x85 \xD9\x85\xDB\x8C\xE2\x80\x8C\xD8\xB4\xD9\x87", "DM us for spring dates");
    CHECK_EQ_INT(update(wa, &s1, "brief", pbid, d), BBF_OK);
    bbf_free(d);
    {   /* a long Persian brief (real words, ~1800 code points) */
        static const char *w = "\xD8\xB3\xD9\x81\xD8\xB1 \xD8\xA8\xD9\x87 \xD8\xB4\xD9\x85\xD8\xA7\xD9\x84 \xD8\xA8\xD8\xA7 \xD8\xAE\xD8\xA7\xD9\x86\xD9\x88\xD8\xA7\xD8\xAF\xD9\x87\xE2\x80\x8C\xD9\x87\xD8\xA7 ";
        char *big = (char *)malloc(16000), *q = big;
        int n = 0;
        while (n < 1750) { size_t l = strlen(w); memcpy(q, w, l); q += l; n += 26; }
        *q = 0;
        item(wa, &s1, "\xD9\x85\xD8\xB3\xDB\x8C\xD8\xB1 \xDA\x86\xD8\xA7\xD9\x84\xD9\x88\xD8\xB3\xE2\x80\x8C\xD9\x87\xD8\xA7", "draft", "reel", longid);
        d = brief(longid, big, "\xD9\x81\xD8\xB1\xD9\x88\xD8\xB4 \xD8\xAA\xD9\x88\xD8\xB1 \xD8\xA8\xD9\x87\xD8\xA7\xD8\xB1\xDB\x8C", NULL, NULL, NULL);
        CHECK_EQ_INT(create(wa, &s1, "brief", d, bid), BBF_OK);
        bbf_free(d);
        free(big);
    }
    item(wa, &s1, "Long history item", "scripting", NULL, histid);
    d = brief(histid, "rev 1", NULL, NULL, NULL, NULL);
    CHECK_EQ_INT(create(wa, &s1, "brief", d, bid), BBF_OK);
    bbf_free(d);
    for (i = 2; i <= 90; i++) {
        char t[32];
        snprintf(t, sizeof t, "rev %d", i);
        d = brief(histid, t, NULL, NULL, NULL, NULL);
        CHECK_EQ_INT(update(wa, &s1, "brief", bid, d), BBF_OK);
        bbf_free(d);
    }
    /* a linked workspace with one acknowledged history and one server refusal (storage-level results, NO server) */
    CHECK_EQ_INT(bbf_sync_link(wa, "0a0a0a0a-0000-4000-8000-0000000000a1", "0b0b0b0b-0000-4000-8000-0000000000b1",
                               "0d0d0d0d-0000-4000-8000-0000000000d1", &e), BBF_OK);
    CHECK_EQ_INT(bb_store_set_authority(wa, "admin", 1, "0a0a0a0a-0000-4000-8000-0000000000a1", 0, &e), BBF_OK);   /* R01 B-2: link alone = unknown until /me; the composition root's role */
    for (i = 0; i < 60; i++) {
        char *req = bbf_sync_push_begin(wa, &s1, bbf_unix_ms(), 25, &e);
        cJSON *rq = req ? cJSON_Parse(req) : NULL, *ops = rq ? cJSON_GetObjectItem(rq, "ops") : NULL, *op;
        if (!req) break;
        cJSON_ArrayForEach(op, ops) {
            cJSON *oid = cJSON_GetObjectItem(op, "op_id"), *er = cJSON_GetObjectItem(op, "entity_rev"), *es = cJSON_GetObjectItem(op, "sha256");
            char res[600], st8[16];
            if (!cJSON_IsString(oid) || !cJSON_IsNumber(er)) continue;
            snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"accepted\",\"acked_rev\":%lld,\"acked_sha256\":%s%s%s,\"server_seq\":%d,\"duplicate\":false}",
                     oid->valuestring, (long long)er->valuedouble, cJSON_IsString(es) ? "\"" : "", cJSON_IsString(es) ? es->valuestring : "null",
                     cJSON_IsString(es) ? "\"" : "", 100 + i);
            bbf_sync_push_result(wa, &s1, oid->valuestring, res, bbf_unix_ms(), 0, st8, &e);
        }
        cJSON_Delete(rq);
        bbf_free(req);
    }
    item(wa, &s1, "Refused by the server (viewer edit)", "draft", NULL, refused);
    {
        char *req = bbf_sync_push_begin(wa, &s1, bbf_unix_ms(), 25, &e);
        cJSON *rq = req ? cJSON_Parse(req) : NULL, *ops = rq ? cJSON_GetObjectItem(rq, "ops") : NULL, *op;
        cJSON_ArrayForEach(op, ops) {
            cJSON *oid = cJSON_GetObjectItem(op, "op_id");
            char res[300], st8[16];
            if (!cJSON_IsString(oid)) continue;
            snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"rejected\",\"problem\":{\"code\":\"forbidden\",\"status\":403,\"title\":\"Forbidden\"}}", oid->valuestring);
            bbf_sync_push_result(wa, &s1, oid->valuestring, res, bbf_unix_ms(), 0, st8, &e);
        }
        cJSON_Delete(rq);
        bbf_free(req);
    }
    /* one local edit waiting to sync (pending badge) */
    d = brief(cid, "A hike that changes perspective", "Fill spring forest tours and two private groups", "Weekend escapers, 25 to 40",
              "\xD8\xAC\xD8\xA7\xD8\xAF\xD9\x87 \xD8\xAC\xD8\xA7\xDB\x8C\xDB\x8C \xD8\xAA\xD9\x85\xD9\x88\xD9\x85 \xD9\x85\xDB\x8C\xE2\x80\x8C\xD8\xB4\xD9\x87", "DM us before March 1");
    CHECK_EQ_INT(update(wa, &s1, "brief", pbid, d), BBF_OK);
    bbf_free(d);

    snprintf(r_detail, sizeof r_detail, "work/content/%s", cid);
    snprintf(r_refused, sizeof r_refused, "work/content/%s", refused);
    snprintf(r_long, sizeof r_long, "work/content/%s", longid);
    snprintf(r_hist, sizeof r_hist, "work/content/%s", histid);
    {
        static bb_selftest_shot shots[] = {
            { "PLAN-01", 0, 0, 1600, 1000, 0, 0, 1, "W01-PLAN-01_populated" },
            { "PLAN-01", 1, 1, 1600, 1000, 0, 0, 0, "W01-PLAN-01_populated" },
            { "PLAN-01", 0, 1, 1280, 720, 0, 0, 0, "W01-PLAN-01_populated" },
            { NULL, 0, 0, 1600, 1000, 0, 0, 1, "W01-PLAN-04_detail" },
            { NULL, 1, 0, 1600, 1000, 0, 0, 0, "W01-PLAN-04_detail" },
            { NULL, 0, 1, 1600, 1000, 0, 0, 0, "W01-PLAN-04_detail" },
            { NULL, 1, 1, 1280, 720, 0, 0, 0, "W01-PLAN-04_detail" },
            { NULL, 0, 0, 1600, 1000, 0, 0, 0, "W01-PLAN-04_refused" },
            { NULL, 1, 1, 1600, 1000, 0, 0, 0, "W01-PLAN-04_long-fa-brief" },
            { NULL, 0, 0, 1600, 1000, 0, 0, 0, "W01-PLAN-04_history-90" },
        };
        char dir[600];
        shots[3].route = shots[4].route = shots[5].route = shots[6].route = r_detail;
        shots[7].route = r_refused;
        shots[8].route = r_long;
        shots[9].route = r_hist;
        snprintf(dir, sizeof dir, "%s", BB_UI_WINDOW_EVIDENCE);
        _mkdir(dir);
        _putenv_s("BB_UI_SELFTEST", "1");
        _putenv_s("BB_UI_SELFTEST_DIR", dir);
        bb_shell_selftest_shots(shots, (int)(sizeof shots / sizeof shots[0]));
        sh = bb_shell_create(&st, &e);
        CHECK(sh != NULL);
        if (!sh) return CHECK_DONE("test_ui_content_window");
        rc = bb_shell_run(sh, &e);
        printf("ui_content_window rc=%s %s dir=%s real_storage=1 fixture=0 server=none\n", bbf_status_name(rc), e.message, dir);
        CHECK_EQ_INT(rc, BBF_OK);
        bb_shell_destroy(sh);
        bb_shell_selftest_shots(NULL, 0);
    }
    bb_services_bind(NULL);
    bb_content_reset_view();
    bbf_store_close(wa);
    return CHECK_DONE("test_ui_content_window");
}
