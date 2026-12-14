/* PH04-DISC-I01: local research records (workspace schema step 10, PROPOSED include/bbf/bbf_storage_research.h).
 * Every check reads durable state; restart cases close and reopen the store or run a crashing child process.
 *  RS-P  persistence: sessions / sources / findings survive close + reopen, history is append-only, digests are JCS
 *  RS-W  workspace isolation: another workspace's scope or record is refused (FORBIDDEN / NOT_FOUND), nothing written
 *  RS-B  brand isolation: another brand's record is FORBIDDEN for read, update, delete, citation and session link
 *  RS-I  source identity: canonical key vectors; one live source per (workspace, brand, key); duplicate answers the
 *        existing id; other brand / after tombstone allowed; url and basis fixed after create
 *  RS-C  exact base: stale rev, wrong digest, stale delete -> CONFLICT and nothing written; tombstone is final (STATE)
 *  RS-M  missing / invalid data: required members, unknown members, provider basis, metric without basis, deleted or
 *        absent references, session with findings not deleted, cited record deleted later stays visible as an id
 *  RS-A  authority: linked workspace without a confirmed role and a viewer role refuse every research write
 *  RS-R  restart recovery: crash between revision and head leaves nothing; schema 9 workspace upgrades to 10 with its
 *        data and a pre-migration backup; step 10 reversible only while empty
 *  RS-D  (PH04-DISC-I01 resume) migration 9 -> 10 crash recovery and rollback on the public storage API: a process
 *        killed inside the step-10 transaction (storage.migrate.v10.mid / .before_commit) leaves schema 9 intact and the
 *        next open re-runs the step once; an EMPTY step 10 is downgraded to 9 (rollback plan reversible, data of steps
 *        1..9 kept, research API refused at 9) and re-applied on the next open; with research data the plan is NOT
 *        reversible, bbf_store_downgrade refuses (UNSUPPORTED, nothing changed) and rollback is the verified
 *        pre-migration backup (bbf_store_restore), which returns the v9 data exactly and drops only research records
 *  RS-O  no outbox: research writes never queue a sync operation
 *  RS-L  (PH04-DISC-I02) bounded list pages: empty pages, page-size bounds, exact boundaries, deterministic order under
 *        equal / stepped-back timestamps, byte-bounded pages, cursor validation and scope binding, tombstones,
 *        snapshot traversal under concurrent mutations (second handle, writer thread)
 *  RS-H  (PH04-DISC-I02) bounded history pages: revision boundaries, tombstone, cursor binding, appended revisions */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bbf/bbf_storage_research.h"
#include "bb_storage_sync.h"
#include "bb_stg_policy.h"
#include "bb_stg_json.h"
#include "bbf/bbf_platform.h"   /* bbf_thread_start: two-handle race (C-1) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ACC "1e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define TEN "2f3a4b5c-6d7e-4f2a-8b3c-4d5e6f7a8b9c"
#define DEV "0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7a"
#define EMPTY_PAGE "{\"items\":[],\"next_cursor\":null}"
#define FA_TITLE "\xd8\xb3\xd9\x81\xd8\xb1 \xd8\xac\xd9\x86\xda\xaf\xd9\x84"   /* سفر جنگل */

static const char *g_self;

static bbf_rev_ref ref0(void) { bbf_rev_ref r; BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1); return r; }
static long long cnt(bbf_store *s, const char *sql) { return stg_sql_int(s, sql); }

static bbf_store *fresh(stg_env *v, const char *name, char ws[37], char b1[37], bbf_scope *s1) {
    bbf_error e;
    bbf_store *s;
    if (bbf_store_create_workspace(&v->cfg, name, ws, &e)) { printf("  create: %s\n", e.message); return NULL; }
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "Kooch", "fa", b1, &e)) { bbf_store_close(s); return NULL; }
    stg_scope(s, b1, s1);
    return s;
}

static const char *SRC_A = "{\"url\":\"https://www.instagram.com/reel/ABC123/?igsh=xyz\",\"label\":\"Three minutes of silence\","
                           "\"basis\":\"user_provided\",\"media_type\":\"reel\",\"availability\":\"not_checked\",\"verification\":\"unverified\","
                           "\"author_label\":\"@jangal.gard\",\"metrics\":{\"views\":182400,\"likes\":null},\"metrics_basis\":\"user_entered\","
                           "\"observed_on\":\"2026-12-06\",\"tags\":[\"hook\",\"#silence\"]}";

static int mk(bbf_store *s, const bbf_scope *sc, const char *kind, const char *data, char id[37], bbf_rev_ref *r) {
    bbf_error e;
    bbf_rev_ref x = ref0();
    int rc = bbf_research_create(s, sc, kind, data, id, r ? r : &x, &e);
    if (rc) printf("  create %s: %s %s\n", kind, bbf_status_name(rc), e.message);
    return rc;
}

/* ------------------------------------------------------------------ RS-I key vectors (pure) */
static void test_keys(void) {
#include "research_key_vectors.h"
    char k[BBF_RESEARCH_KEY_MAX];
    bbf_error e;
    size_t i;
    for (i = 0; i < sizeof v / sizeof v[0]; i++) {
        int rc = bbf_research_source_key(v[i][0], k, &e);
        CHECK(rc == BBF_OK && !strcmp(k, v[i][1]));
        if (rc || strcmp(k, v[i][1])) printf("  key '%s' -> '%s' (want '%s')\n", v[i][0], k, v[i][1]);
    }
    for (i = 0; bad[i]; i++) {
        CHECK(bbf_research_source_key(bad[i], k, &e) == BBF_E_ARG && k[0] == 0);
    }
    for (i = 0; i < sizeof apart / sizeof apart[0]; i++) {
        char k2[BBF_RESEARCH_KEY_MAX];
        CHECK(bbf_research_source_key(apart[i][0], k, &e) == BBF_OK && bbf_research_source_key(apart[i][1], k2, &e) == BBF_OK && strcmp(k, k2) != 0);
    }
    CHECK(bbf_research_source_key(NULL, k, &e) == BBF_E_ARG);
    {   /* longer than 2048 bytes */
        char *lng = (char *)malloc(2200);
        memcpy(lng, "https://example.com/", 20);
        memset(lng + 20, 'a', 2100);
        lng[2120] = 0;
        CHECK(bbf_research_source_key(lng, k, &e) == BBF_E_ARG);
        free(lng);
    }
}

/* ------------------------------------------------------------------ RS-P / RS-I / RS-C / RS-M / RS-O on one workspace */
static void test_core(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], b2[37], sess[37], src[37], src2[37], fnd[37], dup[37], cid[37], *j;
    bbf_scope s1, s2;
    bbf_rev_ref rs = ref0(), rsrc = ref0(), rf = ref0(), out = ref0();
    bbf_store *s = fresh(v, "research core", ws, b1, &s1);
    char data[1024];
    long long revs;
    if (!s) { CHECK(0); return; }
    CHECK(bbf_store_schema_version(s) == BBF_STORAGE_SCHEMA_RESEARCH);
    CHECK(bbf_brand_create(s, "Other", "en", b2, &e) == BBF_OK);
    stg_scope(s, b2, &s2);
    {   /* a content item of brand 1 (planning target) */
        bb_rev_ref cr;
        CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"Travel promo\",\"stage\":\"draft\"}", cid, &cr, NULL, &e) == BBF_OK);
    }

    /* RS-P create */
    snprintf(data, sizeof data, "{\"title\":\"%s\",\"status\":\"open\",\"topic\":\"Hyrcanian forest\",\"content_id\":\"%s\"}", FA_TITLE, cid);
    CHECK(mk(s, &s1, "research_session", data, sess, &rs) == BBF_OK && rs.rev == 1);
    CHECK(mk(s, &s1, "research_source", SRC_A, src, &rsrc) == BBF_OK);
    {   /* sha256 = SHA-256(JCS(data)): equal to the entity store's digest of the same document */
        char want[65];
        CHECK(bb_jcs_sha256(SRC_A, want) == 0 && !strcmp(want, rsrc.sha256));
    }
    snprintf(data, sizeof data, "{\"session_id\":\"%s\",\"topic\":\"Opening\",\"intent\":\"hook\",\"text\":\"Opens with 3 s of silence.\","
                                "\"status\":\"draft\",\"source_ids\":[\"%s\"]}", sess, src);
    CHECK(mk(s, &s1, "research_finding", data, fnd, &rf) == BBF_OK);
    /* RS-O: nothing queued */
    CHECK(cnt(s, "SELECT count(*) FROM pending_operation") == 0);
    CHECK(cnt(s, "SELECT count(*) FROM entity_head WHERE kind NOT IN ('workspace','brand','content_item')") == 0);

    /* RS-I duplicate: same page, other spelling -> CONFLICT + existing id; nothing written */
    revs = cnt(s, "SELECT count(*) FROM research_revision");
    dup[0] = 'x'; dup[1] = 0;
    CHECK(bbf_research_create(s, &s1, "research_source", "{\"url\":\"http://instagram.com/reel/ABC123#x\",\"label\":\"again\",\"basis\":\"user_provided\","
                              "\"media_type\":\"reel\",\"availability\":\"not_checked\",\"verification\":\"unverified\"}", dup, &out, &e) == BBF_E_CONFLICT);
    CHECK(!strcmp(dup, src) && stg_contains(e.message, "duplicate_source") && out.rev == 0);
    CHECK(cnt(s, "SELECT count(*) FROM research_revision") == revs);
    /* same URL in another brand is another source */
    CHECK(mk(s, &s2, "research_source", SRC_A, src2, NULL) == BBF_OK && strcmp(src2, src));
    /* url and basis are fixed */
    {
        char upd[1024];
        snprintf(upd, sizeof upd, "%s", SRC_A);
        {   char *p = strstr(upd, "ABC123"); memcpy(p, "ZZZ999", 6); }
        CHECK(bbf_research_update(s, &s1, "research_source", src, rsrc.rev, rsrc.sha256, upd, &out, &e) == BBF_E_ARG && stg_contains(e.message, "url"));
    }

    /* RS-C exact base */
    revs = cnt(s, "SELECT count(*) FROM research_revision");
    snprintf(data, sizeof data, "{\"title\":\"Renamed\",\"status\":\"open\",\"content_id\":\"%s\"}", cid);
    CHECK(bbf_research_update(s, &s1, "research_session", sess, 2, rs.sha256, data, &out, &e) == BBF_E_CONFLICT && stg_contains(e.message, "stale_base"));
    CHECK(bbf_research_update(s, &s1, "research_session", sess, 1, rf.sha256, data, &out, &e) == BBF_E_CONFLICT);   /* right rev, wrong digest */
    CHECK(bbf_research_update(s, &s1, "research_session", sess, 1, NULL, data, &out, &e) == BBF_E_ARG);              /* digest required */
    CHECK(cnt(s, "SELECT count(*) FROM research_revision") == revs);
    {
        bbf_rev_ref old = rs;
        CHECK(bbf_research_update(s, &s1, "research_session", sess, 1, rs.sha256, data, &out, &e) == BBF_OK && out.rev == 2);
        rs = out;
        CHECK(bbf_research_update(s, &s1, "research_session", sess, 1, old.sha256, data, &out, &e) == BBF_E_CONFLICT);   /* the old base again */
        CHECK(out.rev == 0);   /* out-parameter cleared on refusal */
    }
    {   /* an identical document is not a new revision */
        bbf_rev_ref same = ref0();
        CHECK(bbf_research_update(s, &s1, "research_session", sess, rs.rev, rs.sha256, data, &same, &e) == BBF_OK && same.rev == rs.rev);
        CHECK(cnt(s, "SELECT count(*) FROM research_revision WHERE kind='research_session'") == 2);
    }
    {   /* bbf_rev_ref guard */
        bbf_rev_ref bad = ref0();
        bad.abi = 2;
        CHECK(bbf_research_update(s, &s1, "research_session", sess, rs.rev, rs.sha256, data, &bad, &e) == BBF_E_ARG);
    }

    /* RS-M missing / invalid data */
    {
        static const char *const bad_session[] = {
            "{\"status\":\"open\"}", "{\"title\":\"  \",\"status\":\"open\"}", "{\"title\":\"x\"}", "{\"title\":\"x\",\"status\":\"closed\"}",
            "{\"title\":\"x\",\"status\":\"open\",\"owner\":\"me\"}", "{\"title\":\"x\",\"status\":\"open\",\"content_id\":\"nope\"}",
            "{\"title\":\"x\",\"status\":\"open\",\"source_ids\":[\"a\"]}", "[]", NULL };
        static const char *const bad_source[] = {
            "{\"label\":\"x\",\"basis\":\"user_provided\",\"media_type\":\"reel\",\"availability\":\"not_checked\",\"verification\":\"unverified\"}",
            "{\"url\":\"https://e.com/1\",\"basis\":\"user_provided\",\"media_type\":\"reel\",\"availability\":\"not_checked\",\"verification\":\"unverified\"}",
            "{\"url\":\"https://e.com/2\",\"label\":\"x\",\"basis\":\"meta_business_discovery\",\"media_type\":\"reel\",\"availability\":\"not_checked\",\"verification\":\"unverified\"}",
            "{\"url\":\"https://e.com/3\",\"label\":\"x\",\"media_type\":\"reel\",\"availability\":\"not_checked\",\"verification\":\"unverified\"}",
            "{\"url\":\"https://e.com/4\",\"label\":\"x\",\"basis\":\"user_provided\",\"media_type\":\"reel\",\"availability\":\"reachable\",\"verification\":\"unverified\"}",
            "{\"url\":\"https://e.com/5\",\"label\":\"x\",\"basis\":\"user_provided\",\"media_type\":\"reel\",\"availability\":\"not_checked\",\"verification\":\"unverified\",\"metrics\":{\"views\":10}}",
            "{\"url\":\"https://e.com/6\",\"label\":\"x\",\"basis\":\"user_provided\",\"media_type\":\"reel\",\"availability\":\"not_checked\",\"verification\":\"unverified\",\"metrics\":{\"views\":-1},\"metrics_basis\":\"user_entered\"}",
            "{\"url\":\"https://e.com/7\",\"label\":\"x\",\"basis\":\"user_provided\",\"media_type\":\"reel\",\"availability\":\"not_checked\",\"verification\":\"unverified\",\"metrics\":{\"views\":1.5},\"metrics_basis\":\"user_entered\"}",
            "{\"url\":\"https://e.com/8\",\"label\":\"x\",\"basis\":\"user_provided\",\"media_type\":\"reel\",\"availability\":\"not_checked\",\"verification\":\"unverified\",\"metrics\":{\"reach\":1},\"metrics_basis\":\"user_entered\"}",
            "{\"url\":\"https://e.com/9\",\"label\":\"x\",\"basis\":\"user_provided\",\"media_type\":\"reel\",\"availability\":\"not_checked\",\"verification\":\"unverified\",\"metrics\":{\"views\":1},\"metrics_basis\":\"provider\"}",
            "{\"url\":\"https://e.com/a\",\"label\":\"x\",\"basis\":\"user_provided\",\"media_type\":\"reel\",\"availability\":\"not_checked\",\"verification\":\"unverified\",\"observed_on\":\"2026-02-30\"}",
            "{\"url\":\"https://e.com/b\",\"label\":\"x\",\"basis\":\"user_provided\",\"media_type\":\"reel\",\"availability\":\"not_checked\",\"verification\":\"unverified\",\"tags\":[\"a b\"]}",
            "{\"url\":\"https://e.com/c\",\"label\":\"x\",\"basis\":\"user_provided\",\"media_type\":\"reel\",\"availability\":\"not_checked\",\"verification\":\"unverified\",\"outlier\":3.1}",
            "{\"url\":\"ftp://e.com/d\",\"label\":\"x\",\"basis\":\"user_provided\",\"media_type\":\"reel\",\"availability\":\"not_checked\",\"verification\":\"unverified\"}",
            NULL };
        int i;
        char id[37];
        revs = cnt(s, "SELECT count(*) FROM research_revision");
        for (i = 0; bad_session[i]; i++) {
            int rc = bbf_research_create(s, &s1, "research_session", bad_session[i], id, &out, &e);
            CHECK(rc == BBF_E_ARG || rc == BBF_E_FORMAT);
            if (rc != BBF_E_ARG && rc != BBF_E_FORMAT) printf("  session vector %d: %s\n", i, bbf_status_name(rc));
        }
        for (i = 0; bad_source[i]; i++) {
            int rc = bbf_research_create(s, &s1, "research_source", bad_source[i], id, &out, &e);
            CHECK(rc == BBF_E_ARG);
            if (rc != BBF_E_ARG) printf("  source vector %d: %s\n", i, bbf_status_name(rc));
        }
        CHECK(bbf_research_create(s, &s1, "research_source", "{\"url\":\"https://e.com/2\",\"label\":\"x\",\"basis\":\"meta_business_discovery\","
                                  "\"media_type\":\"reel\",\"availability\":\"not_checked\",\"verification\":\"unverified\"}", id, &out, &e) == BBF_E_ARG
              && stg_contains(e.message, "G01"));
        CHECK(bbf_research_create(s, &s1, "research_source", NULL, id, &out, &e) == BBF_E_ARG && stg_contains(e.message, "missing"));
        CHECK(bbf_research_create(s, &s1, "trend", "{}", id, &out, &e) == BBF_E_ARG);
        /* finding: missing session / session of nowhere / missing source */
        CHECK(bbf_research_create(s, &s1, "research_finding", "{\"topic\":\"t\",\"intent\":\"hook\",\"text\":\"x\",\"status\":\"draft\"}", id, &out, &e) == BBF_E_ARG);
        CHECK(bbf_research_create(s, &s1, "research_finding", "{\"session_id\":\"0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7b\",\"topic\":\"t\",\"intent\":\"hook\",\"text\":\"x\",\"status\":\"draft\"}",
                                  id, &out, &e) == BBF_E_NOT_FOUND && stg_contains(e.message, "missing"));
        snprintf(data, sizeof data, "{\"session_id\":\"%s\",\"topic\":\"t\",\"intent\":\"trend\",\"text\":\"x\",\"status\":\"draft\"}", sess);
        CHECK(bbf_research_create(s, &s1, "research_finding", data, id, &out, &e) == BBF_E_ARG);
        snprintf(data, sizeof data, "{\"session_id\":\"%s\",\"topic\":\"t\",\"intent\":\"fact\",\"text\":\"x\",\"status\":\"ready\",\"source_ids\":[\"%s\"]}", sess, ACC);
        CHECK(bbf_research_create(s, &s1, "research_finding", data, id, &out, &e) == BBF_E_NOT_FOUND);
        snprintf(data, sizeof data, "{\"title\":\"x\",\"status\":\"open\",\"content_id\":\"%s\"}", ACC);
        CHECK(bbf_research_create(s, &s1, "research_session", data, id, &out, &e) == BBF_E_NOT_FOUND);
        CHECK(cnt(s, "SELECT count(*) FROM research_revision") == revs);
    }

    /* RS-B brand isolation (same workspace) */
    revs = cnt(s, "SELECT count(*) FROM research_revision");
    j = bbf_research_get_json(s, &s2, "research_session", sess, &e);
    CHECK(j == NULL && e.code == BBF_E_FORBIDDEN);
    CHECK(bbf_research_update(s, &s2, "research_session", sess, rs.rev, rs.sha256, data, &out, &e) == BBF_E_FORBIDDEN);
    CHECK(bbf_research_delete(s, &s2, "research_source", src, rsrc.rev, rsrc.sha256, &e) == BBF_E_FORBIDDEN);
    j = bbf_research_list_json(s, &s2, "research_session", 1, NULL, BBF_RESEARCH_PAGE_MAX, &e);
    CHECK(j && !strcmp(j, EMPTY_PAGE));
    bbf_free(j);
    {   /* brand 2 may not cite brand 1's source nor attach brand 1's content */
        char s2sess[37], id[37];
        CHECK(mk(s, &s2, "research_session", "{\"title\":\"b2\",\"status\":\"open\"}", s2sess, NULL) == BBF_OK);
        snprintf(data, sizeof data, "{\"session_id\":\"%s\",\"topic\":\"t\",\"intent\":\"fact\",\"text\":\"x\",\"status\":\"ready\",\"source_ids\":[\"%s\"]}", s2sess, src);
        CHECK(bbf_research_create(s, &s2, "research_finding", data, id, &out, &e) == BBF_E_FORBIDDEN);
        snprintf(data, sizeof data, "{\"session_id\":\"%s\",\"topic\":\"t\",\"intent\":\"fact\",\"text\":\"x\",\"status\":\"ready\"}", sess);
        CHECK(bbf_research_create(s, &s2, "research_finding", data, id, &out, &e) == BBF_E_FORBIDDEN);   /* other brand's session */
        snprintf(data, sizeof data, "{\"title\":\"b2\",\"status\":\"open\",\"content_id\":\"%s\"}", cid);
        CHECK(bbf_research_create(s, &s2, "research_session", data, id, &out, &e) == BBF_E_FORBIDDEN);
        revs++;   /* the one session created above */
    }
    CHECK(cnt(s, "SELECT count(*) FROM research_revision") == revs);

    /* RS-M later deletion of a cited source: allowed; the finding keeps the id (shown as missing by readers) */
    CHECK(bbf_research_delete(s, &s1, "research_source", src, rsrc.rev, "0000000000000000000000000000000000000000000000000000000000000000", &e) == BBF_E_CONFLICT);
    CHECK(bbf_research_delete(s, &s1, "research_source", src, rsrc.rev, rsrc.sha256, &e) == BBF_OK);
    CHECK(bbf_research_update(s, &s1, "research_source", src, rsrc.rev + 1, BB_JCS_NULL_SHA256, SRC_A, &out, &e) == BBF_E_STATE);
    j = bbf_research_get_json(s, &s1, "research_source", src, &e);
    CHECK(stg_contains(j, "\"deleted_at\":\"") && stg_contains(j, "\"data\":null") && stg_contains(j, "\"identity_key\":\"https://instagram.com/reel/ABC123\""));
    bbf_free(j);
    j = bbf_research_get_json(s, &s1, "research_finding", fnd, &e);
    CHECK(stg_contains(j, src));
    bbf_free(j);
    {   /* the finding can be edited without re-validating its existing (now deleted) citation; adding it again is refused */
        snprintf(data, sizeof data, "{\"session_id\":\"%s\",\"topic\":\"Opening\",\"intent\":\"hook\",\"text\":\"Opens with silence.\","
                                    "\"status\":\"ready\",\"source_ids\":[\"%s\"]}", sess, src);
        CHECK(bbf_research_update(s, &s1, "research_finding", fnd, rf.rev, rf.sha256, data, &out, &e) == BBF_OK && out.rev == 2);
        rf = out;
        snprintf(data, sizeof data, "{\"session_id\":\"%s\",\"topic\":\"Opening\",\"intent\":\"hook\",\"text\":\"Opens with silence.\",\"status\":\"ready\"}", sess);
        CHECK(bbf_research_update(s, &s1, "research_finding", fnd, rf.rev, rf.sha256, data, &out, &e) == BBF_OK);
        rf = out;
        snprintf(data, sizeof data, "{\"session_id\":\"%s\",\"topic\":\"Opening\",\"intent\":\"hook\",\"text\":\"Opens with silence.\","
                                    "\"status\":\"ready\",\"source_ids\":[\"%s\"]}", sess, src);
        CHECK(bbf_research_update(s, &s1, "research_finding", fnd, rf.rev, rf.sha256, data, &out, &e) == BBF_E_NOT_FOUND);
        /* a finding's session is fixed */
        snprintf(data, sizeof data, "{\"session_id\":\"%s\",\"topic\":\"Opening\",\"intent\":\"hook\",\"text\":\"x\",\"status\":\"ready\"}", fnd);
        CHECK(bbf_research_update(s, &s1, "research_finding", fnd, rf.rev, rf.sha256, data, &out, &e) == BBF_E_ARG);
    }
    /* the key is free again after the tombstone: the same link becomes a NEW source (ids never reused) */
    CHECK(mk(s, &s1, "research_source", SRC_A, dup, NULL) == BBF_OK && strcmp(dup, src));
    /* a session with live findings is archived, not deleted */
    CHECK(bbf_research_delete(s, &s1, "research_session", sess, rs.rev, rs.sha256, &e) == BBF_E_STATE);
    bbf_store_close(s);

    /* RS-P reopen: everything durable, history append-only */
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s != NULL);
    if (!s) return;
    stg_scope(s, b1, &s1);
    j = bbf_research_get_json(s, &s1, "research_session", sess, &e);
    CHECK(stg_contains(j, "\"title\":\"Renamed\"") && stg_contains(j, "\"rev\":2") && stg_contains(j, b1) && stg_contains(j, ws)
          && stg_contains(j, cid) && stg_contains(j, rs.sha256));
    bbf_free(j);
    j = bbf_research_history_json(s, &s1, "research_session", sess, NULL, BBF_RESEARCH_PAGE_MAX, &e);
    CHECK(stg_contains(j, "\"rev\":1") && stg_contains(j, "\"rev\":2") && stg_contains(j, "\"op\":\"update\"") && stg_contains(j, "\"/title\"")
          && stg_contains(j, FA_TITLE));
    bbf_free(j);
    j = bbf_research_list_json(s, &s1, "research_source", 0, NULL, BBF_RESEARCH_PAGE_MAX, &e);
    CHECK(j && stg_contains(j, dup) && !stg_contains(j, src));
    bbf_free(j);
    j = bbf_research_list_json(s, &s1, "research_source", 1, NULL, BBF_RESEARCH_PAGE_MAX, &e);
    CHECK(j && stg_contains(j, dup) && stg_contains(j, src));
    bbf_free(j);
    j = bbf_research_list_json(s, &s1, "research_finding", 0, NULL, BBF_RESEARCH_PAGE_MAX, &e);
    CHECK(j && stg_contains(j, fnd) && stg_contains(j, "\"status\":\"ready\""));
    bbf_free(j);
    /* immutable evidence (triggers) */
    CHECK(stg_sql_exec(s, "DELETE FROM research_revision") != 0);
    CHECK(stg_sql_exec(s, "UPDATE research_revision SET data=NULL") != 0);
    CHECK(stg_sql_exec(s, "DELETE FROM research_head") != 0);
    {
        char sql[256];
        snprintf(sql, sizeof sql, "UPDATE research_head SET brand_id='%s' WHERE id='%s'", b2, sess);
        CHECK(stg_sql_exec(s, sql) != 0);
        snprintf(sql, sizeof sql, "UPDATE research_head SET data='{}' WHERE id='%s'", src);   /* tombstone final */
        CHECK(stg_sql_exec(s, sql) != 0);
    }
    CHECK(cnt(s, "SELECT count(*) FROM pending_operation") == 0);
    bbf_store_close(s);
}

/* ------------------------------------------------------------------ RS-W workspace isolation */
static void test_workspaces(stg_env *v) {
    bbf_error e;
    char w1[37], w2[37], b1[37], b2[37], sess[37], id[37], *j;
    bbf_scope s1, s2;
    bbf_rev_ref r = ref0(), out = ref0();
    bbf_store *a = fresh(v, "research ws one", w1, b1, &s1), *b = fresh(v, "research ws two", w2, b2, &s2);
    if (!a || !b) { CHECK(0); bbf_store_close(a); bbf_store_close(b); return; }
    CHECK(mk(a, &s1, "research_session", "{\"title\":\"one\",\"status\":\"open\"}", sess, &r) == BBF_OK);
    /* the other workspace's scope on this store */
    CHECK(bbf_research_create(a, &s2, "research_session", "{\"title\":\"x\",\"status\":\"open\"}", id, &out, &e) == BBF_E_FORBIDDEN);
    j = bbf_research_list_json(a, &s2, "research_session", 1, NULL, BBF_RESEARCH_PAGE_MAX, &e);
    CHECK(j == NULL && e.code == BBF_E_FORBIDDEN);
    /* this workspace's record id through the other store */
    j = bbf_research_get_json(b, &s2, "research_session", sess, &e);
    CHECK(j == NULL && e.code == BBF_E_NOT_FOUND);
    CHECK(bbf_research_update(b, &s2, "research_session", sess, 1, r.sha256, "{\"title\":\"y\",\"status\":\"open\"}", &out, &e) == BBF_E_NOT_FOUND);
    CHECK(bbf_research_delete(b, &s2, "research_session", sess, 1, r.sha256, &e) == BBF_E_NOT_FOUND);
    j = bbf_research_list_json(b, &s2, "research_session", 1, NULL, BBF_RESEARCH_PAGE_MAX, &e);
    CHECK(j && !strcmp(j, EMPTY_PAGE));
    bbf_free(j);
    CHECK(stg_sql_int(b, "SELECT count(*) FROM research_revision") == 0);
    {   /* a session of workspace two cannot name workspace one's content */
        char cid[37];
        bb_rev_ref cr;
        char data[200];
        CHECK(bb_entity_create(a, &s1, "content_item", NULL, "{\"title\":\"c\",\"stage\":\"draft\"}", cid, &cr, NULL, &e) == BBF_OK);
        snprintf(data, sizeof data, "{\"title\":\"x\",\"status\":\"open\",\"content_id\":\"%s\"}", cid);
        CHECK(bbf_research_create(b, &s2, "research_session", data, id, &out, &e) == BBF_E_NOT_FOUND);
    }
    bbf_store_close(a);
    bbf_store_close(b);
}

/* ------------------------------------------------------------------ RS-A authority */
static void test_authority(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], id[37];
    bbf_scope s1;
    bbf_rev_ref out = ref0();
    bbf_store *s = fresh(v, "research authority", ws, b1, &s1);
    if (!s) { CHECK(0); return; }
    CHECK(mk(s, &s1, "research_session", "{\"title\":\"local owner\",\"status\":\"open\"}", id, NULL) == BBF_OK);   /* unlinked: local owner */
    CHECK(bbf_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(bbf_research_create(s, &s1, "research_session", "{\"title\":\"x\",\"status\":\"open\"}", id, &out, &e) == BBF_E_FORBIDDEN
          && stg_contains(e.message, "permission_unknown"));
    CHECK(bb_store_set_authority(s, "viewer", 1, ACC, 0, &e) == BBF_OK);
    CHECK(bbf_research_create(s, &s1, "research_session", "{\"title\":\"x\",\"status\":\"open\"}", id, &out, &e) == BBF_E_FORBIDDEN);
    CHECK(bb_store_set_authority(s, "editor", 1, ACC, 0, &e) == BBF_OK);
    CHECK(mk(s, &s1, "research_session", "{\"title\":\"editor\",\"status\":\"open\"}", id, NULL) == BBF_OK);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM pending_operation WHERE entity LIKE 'research%'") == 0);   /* never synced */
    bbf_store_close(s);
}

/* ------------------------------------------------------------------ RS-R crash between revision and head */
static int child(const char *root) {
    stg_env w;
    bbf_error e;
    char *txt = NULL, p[BB_STG_PATH_MAX], ws[37], brand[37], id[37];
    size_t n;
    bbf_store *s;
    bbf_scope sc;
    bbf_rev_ref r;
    if (!root) return 9;
    stg_env_reuse(&w, root);
    bb_stg_join(p, sizeof p, w.root, "fx.txt");
    if (bb_stg_read_file(p, &txt, &n, 200) || sscanf(txt, "%36s %36s", ws, brand) != 2) return 2;
    bbf_free(txt);
    s = bbf_store_open(&w.cfg, ws, &e);
    if (!s || bbf_scope_for(s, brand, &sc, &e)) return 3;
    BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
    bbf_research_create(s, &sc, "research_source", SRC_A, id, &r, &e);   /* crash point storage.research.after_revision */
    bbf_store_close(s);   /* the clean second attempt returns here: close the handle (LeakSanitizer, CI run 48784057739) */
    return 0;
}
static void test_restart(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], p[BB_STG_PATH_MAX], fx[100], id[37];
    bbf_scope s1;
    bbf_store *s = fresh(v, "research crash", ws, b1, &s1);
    if (!s) { CHECK(0); return; }
    bbf_store_close(s);
    snprintf(fx, sizeof fx, "%s %s", ws, b1);
    bb_stg_join(p, sizeof p, v->root, "fx.txt");
    CHECK(stg_write_text(p, fx) == 0);
    CHECK_EQ_INT(stg_child(g_self, "child", v->root, "storage.research.after_revision"), 77);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s != NULL);
    if (!s) return;
    stg_scope(s, b1, &s1);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM research_revision") == 0 && stg_sql_int(s, "SELECT count(*) FROM research_head") == 0);
    CHECK(mk(s, &s1, "research_source", SRC_A, id, NULL) == BBF_OK);   /* the interrupted write can simply be made again */
    CHECK_EQ_INT(stg_child(g_self, "child", v->root, NULL), 0);         /* a clean second attempt: duplicate refused, no crash */
    CHECK(stg_sql_int(s, "SELECT count(*) FROM research_head WHERE kind='research_source'") == 1);
    bbf_store_close(s);
}

/* ------------------------------------------------------------------ RS-R migration 9 -> 10 */
static int g_pre;
static void pre_cb(const char *name, int is_dir, void *u) {
    (void)u;
    if (!is_dir && strstr(name, "pre-migration-v9-to-v10")) g_pre++;
}
static void test_migration(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], cid[37], why[200];
    bbf_scope s1;
    bbf_store *s;
    bb_rev_ref cr;
    bb_stg_test_set_target_schema(9);
    s = fresh(v, "research upgrade", ws, b1, &s1);
    if (!s) { bb_stg_test_set_target_schema(0); CHECK(0); return; }
    CHECK(bbf_store_schema_version(s) == 9);
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"before 10\",\"stage\":\"draft\"}", cid, &cr, NULL, &e) == BBF_OK);
    {   /* research API on schema 9: refused, nothing created */
        char id[37];
        bbf_rev_ref out = ref0();
        CHECK(bbf_research_create(s, &s1, "research_session", "{\"title\":\"x\",\"status\":\"open\"}", id, &out, &e) == BBF_E_STATE);
    }
    bbf_store_close(s);
    bb_stg_test_set_target_schema(0);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s != NULL);
    if (!s) return;
    stg_scope(s, b1, &s1);
    CHECK(bbf_store_schema_version(s) == 10);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM content_item WHERE title='before 10'") == 1);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM schema_migration WHERE version=10 AND name='0010_research'") == 1);
    {   /* the engine wrote a verified pre-migration backup before step 10 */
        char dir[BB_STG_PATH_MAX];
        bb_stg_join(dir, sizeof dir, v->backups, ws);
        g_pre = 0;
        bb_stg_list_dir(dir, pre_cb, NULL);
        CHECK(g_pre >= 1);
    }
    CHECK(bb_stg_step_reversible((sqlite3 *)bb_stg_test_sqlite(s), 10, why, sizeof why) == 1);
    {
        char id[37];
        CHECK(mk(s, &s1, "research_session", "{\"title\":\"after\",\"status\":\"open\"}", id, NULL) == BBF_OK);
    }
    CHECK(bb_stg_step_reversible((sqlite3 *)bb_stg_test_sqlite(s), 10, why, sizeof why) == 0 && stg_contains(why, "research_revision"));
    bbf_store_close(s);
}

/* ------------------------------------------------------------------ RS-D crash inside step 10, rollback */
static int mig_child(const char *root) {   /* opens the v9 workspace named in mig.txt at the latest schema (BBF_CRASH_AT) */
    stg_env w;
    bbf_error e;
    char *txt = NULL, p[BB_STG_PATH_MAX], ws[37];
    size_t n;
    bbf_store *s;
    if (!root) return 9;
    stg_env_reuse(&w, root);
    bb_stg_join(p, sizeof p, w.root, "mig.txt");
    if (bb_stg_read_file(p, &txt, &n, 200) || sscanf(txt, "%36s", ws) != 1) return 2;
    bbf_free(txt);
    s = bbf_store_open(&w.cfg, ws, &e);   /* dies at the crash point inside the step-10 transaction */
    if (!s) return 3;
    bbf_store_close(s);
    return 0;
}
static bbf_store *open_at(stg_env *v, const char *ws, int target) {
    bbf_error e;
    bbf_store *s;
    bb_stg_test_set_target_schema(target);
    s = bbf_store_open(&v->cfg, ws, &e);
    bb_stg_test_set_target_schema(0);
    if (!s) printf("  open (target %d): %s\n", target, e.message);
    return s;
}
static void test_migration_crash(stg_env *v) {
    static const char *const points[] = { "storage.migrate.v10.mid", "storage.migrate.v10.before_commit" };
    int i;
    for (i = 0; i < 2; i++) {
        bbf_error e;
        char ws[37], b1[37], cid[37], p[BB_STG_PATH_MAX];
        bbf_scope s1;
        bbf_store *s;
        bb_rev_ref cr;
        bb_stg_test_set_target_schema(9);
        s = fresh(v, "research migration crash", ws, b1, &s1);
        bb_stg_test_set_target_schema(0);
        if (!s) { CHECK(0); return; }
        CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"kept across the crash\",\"stage\":\"draft\"}", cid, &cr, NULL, &e) == BBF_OK);
        bbf_store_close(s);
        bb_stg_join(p, sizeof p, v->root, "mig.txt");
        CHECK(stg_write_text(p, ws) == 0);
        CHECK_EQ_INT(stg_child(g_self, "migchild", v->root, points[i]), 77);
        s = open_at(v, ws, 9);   /* the killed transaction left schema 9 exactly as it was */
        CHECK(s != NULL);
        if (!s) return;
        CHECK(bbf_store_schema_version(s) == 9);
        CHECK(stg_sql_int(s, "SELECT count(*) FROM sqlite_schema WHERE name IN ('research_revision','research_head')") == 0);
        CHECK(stg_sql_int(s, "SELECT count(*) FROM schema_migration WHERE version=10") == 0);
        CHECK(stg_sql_int(s, "SELECT count(*) FROM content_item WHERE title='kept across the crash'") == 1);
        bbf_store_close(s);
        s = bbf_store_open(&v->cfg, ws, &e);   /* the next open runs step 10 again, once */
        CHECK(s != NULL);
        if (!s) return;
        stg_scope(s, b1, &s1);
        CHECK(bbf_store_schema_version(s) == 10);
        CHECK(stg_sql_int(s, "SELECT count(*) FROM schema_migration WHERE version=10 AND name='0010_research'") == 1);
        CHECK(stg_sql_int(s, "SELECT count(*) FROM content_item WHERE title='kept across the crash'") == 1);
        CHECK(stg_sql_int(s, "PRAGMA integrity_check") != -1);
        {
            char id[37];
            CHECK(mk(s, &s1, "research_session", "{\"title\":\"after the crash\",\"status\":\"open\"}", id, NULL) == BBF_OK);
        }
        bbf_store_close(s);
        printf("RS-D crash at %s: schema 9 intact, step 10 re-applied once\n", points[i]);
    }
}
static void test_migration_rollback(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], cid[37], bk[BB_STG_PATH_MAX];
    bbf_scope s1;
    bbf_store *s;
    bb_rev_ref cr;
    char *plan;
    /* (1) empty step 10: reversible, downgraded to 9, re-applied on the next open */
    s = fresh(v, "research rollback empty", ws, b1, &s1);
    if (!s) { CHECK(0); return; }
    CHECK(bbf_store_schema_version(s) == 10);
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"v9 data\",\"stage\":\"draft\"}", cid, &cr, NULL, &e) == BBF_OK);
    bbf_store_close(s);
    plan = bbf_store_rollback_plan_json(&v->cfg, ws, 9, &e);
    CHECK(plan != NULL);
    if (plan) {
        printf("RS-D rollback plan (empty): %s\n", plan);
        CHECK(stg_contains(plan, "\"current\":10") && stg_contains(plan, "\"target\":9"));
        CHECK(stg_contains(plan, "\"version\":10,\"reversible\":true") || stg_contains(plan, "\"version\": 10, \"reversible\": true"));
        bbf_free(plan);
    }
    CHECK_EQ_INT(bbf_store_downgrade(&v->cfg, ws, 9, &e), BBF_OK);
    s = open_at(v, ws, 9);
    CHECK(s != NULL);
    if (!s) return;
    stg_scope(s, b1, &s1);
    CHECK(bbf_store_schema_version(s) == 9);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM sqlite_schema WHERE name IN ('research_revision','research_head')") == 0);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM content_item WHERE title='v9 data'") == 1);
    {
        char id[37];
        bbf_rev_ref out = ref0();
        CHECK(bbf_research_create(s, &s1, "research_session", "{\"title\":\"x\",\"status\":\"open\"}", id, &out, &e) == BBF_E_STATE);
        CHECK(bbf_research_list_json(s, &s1, "research_session", 0, NULL, BBF_RESEARCH_PAGE_MAX, &e) == NULL && e.code == BBF_E_STATE);
    }
    bbf_store_close(s);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s != NULL);
    if (!s) return;
    CHECK(bbf_store_schema_version(s) == 10);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM schema_migration WHERE version=10") == 1);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM content_item WHERE title='v9 data'") == 1);
    bbf_store_close(s);
    printf("RS-D empty step 10: downgraded to 9 and re-applied\n");

    /* (2) step 10 with research data: not reversible, downgrade refused, the pre-migration backup is the rollback */
    bb_stg_test_set_target_schema(9);
    s = fresh(v, "research rollback data", ws, b1, &s1);
    bb_stg_test_set_target_schema(0);
    if (!s) { CHECK(0); return; }
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"v9 only\",\"stage\":\"draft\"}", cid, &cr, NULL, &e) == BBF_OK);
    bbf_store_close(s);
    s = bbf_store_open(&v->cfg, ws, &e);   /* 9 -> 10 with the engine's pre-migration backup */
    CHECK(s != NULL);
    if (!s) return;
    stg_scope(s, b1, &s1);
    CHECK(bbf_store_schema_version(s) == 10);
    {
        char id[37];
        CHECK(mk(s, &s1, "research_session", "{\"title\":\"research to lose on rollback\",\"status\":\"open\"}", id, NULL) == BBF_OK);
    }
    bbf_store_close(s);
    bk[0] = 0;
    plan = bbf_store_rollback_plan_json(&v->cfg, ws, 9, &e);
    CHECK(plan != NULL);
    if (plan) {
        const char *b = strstr(plan, "\"backup\":\"");
        printf("RS-D rollback plan (data): %s\n", plan);
        CHECK(stg_contains(plan, "research_revision"));
        CHECK(stg_contains(plan, "\"reversible\":false"));
        if (b) {
            size_t k = 0;   /* JSON string: Windows paths arrive with escaped backslashes */
            b += 10;
            while (*b && *b != '"' && k + 1 < sizeof bk) {
                if (*b == '\\' && b[1]) b++;
                bk[k++] = *b++;
            }
            bk[k] = 0;
        }
        CHECK(stg_contains(bk, "pre-migration-v9-to-v10"));
        bbf_free(plan);
    }
    CHECK_EQ_INT(bbf_store_downgrade(&v->cfg, ws, 9, &e), BBF_E_UNSUPPORTED);
    s = bbf_store_open(&v->cfg, ws, &e);   /* refused downgrade changed nothing */
    CHECK(s != NULL);
    if (!s) return;
    CHECK(bbf_store_schema_version(s) == 10);
    CHECK(stg_sql_int(s, "SELECT count(*) FROM research_head WHERE kind='research_session'") == 1);
    bbf_store_close(s);
    if (bk[0]) {
        CHECK_EQ_INT(bbf_store_restore(&v->cfg, ws, bk, &e), BBF_OK);
        s = open_at(v, ws, 9);
        CHECK(s != NULL);
        if (!s) return;
        CHECK(bbf_store_schema_version(s) == 9);
        CHECK(stg_sql_int(s, "SELECT count(*) FROM content_item WHERE title='v9 only'") == 1);
        CHECK(stg_sql_int(s, "SELECT count(*) FROM sqlite_schema WHERE name='research_head'") == 0);
        bbf_store_close(s);
        s = bbf_store_open(&v->cfg, ws, &e);   /* the restored v9 workspace upgrades again, without the research rows */
        CHECK(s != NULL);
        if (!s) return;
        CHECK(bbf_store_schema_version(s) == 10);
        CHECK(stg_sql_int(s, "SELECT count(*) FROM research_head") == 0);
        CHECK(stg_sql_int(s, "SELECT count(*) FROM content_item WHERE title='v9 only'") == 1);
        bbf_store_close(s);
        printf("RS-D step 10 with data: downgrade refused, pre-migration backup restored to 9, re-upgraded\n");
    }
}

/* ------------------------------------------------------------------ C-1 concurrent duplicate-source creation
 * Two threads, each with its OWN store handle (own SQLite connection, own workspace lock share), create the same
 * source at the same moment. BEGIN IMMEDIATE serialises them across connections: exactly one OK, the other CONFLICT
 * carrying the winner's id in out_id; one live source per key; repeated over fresh URLs to vary the interleaving. */
typedef struct race_arm {
    stg_env *v;
    const char *ws, *brand;
    char data[300];
    volatile int *go;
    volatile int armed;   /* BB-PRODUCT-INT05 (cr002 ASan hang): per-arm flag; the shared counter both arms incremented could lose an update and leave the main thread waiting forever */
    int open_rc, rc;
    char id[37];
} race_arm;
static void race_main(void *u) {
    race_arm *a = (race_arm *)u;
    bbf_error e;
    bbf_scope sc;
    bbf_rev_ref r = ref0();
    bbf_store *s = bbf_store_open(&a->v->cfg, a->ws, &e);
    a->id[0] = 0;
    a->open_rc = (!s || bbf_scope_for(s, a->brand, &sc, &e)) ? 1 : 0;
    a->armed = 1;
    while (!*a->go) { }
    a->rc = a->open_rc ? -100 : bbf_research_create(s, &sc, "research_source", a->data, a->id, &r, &e);
    if (s) bbf_store_close(s);
}
static void test_race(stg_env *v) {
    char ws[37], b1[37];
    bbf_scope s1;
    int round, ok_rounds = 0;
    bbf_store *s = fresh(v, "research race", ws, b1, &s1);
    if (!s) { CHECK(0); return; }
    for (round = 0; round < 12; round++) {
        volatile int go = 0;
        race_arm a[2];
        bbf_thread *t[2];
        int k, winner = -1, loser = -1;
        memset(a, 0, sizeof a);
        for (k = 0; k < 2; k++) {
            a[k].v = v; a[k].ws = ws; a[k].brand = b1; a[k].go = &go;
            /* the same page in two spellings: both derive one key */
            snprintf(a[k].data, sizeof a[k].data,
                     "{\"url\":\"%s://instagram.com/reel/RACE%02d%s\",\"label\":\"arm %d\",\"basis\":\"user_provided\",\"media_type\":\"reel\",\"availability\":\"not_checked\",\"verification\":\"unverified\"}",
                     k ? "http" : "https", round, k ? "/?igsh=x" : "", k);
        }
        t[0] = bbf_thread_start(race_main, &a[0]);
        t[1] = bbf_thread_start(race_main, &a[1]);
        CHECK(t[0] && t[1]);
        if (!t[0] || !t[1]) { if (t[0]) { go = 1; bbf_thread_join(t[0]); } if (t[1]) { go = 1; bbf_thread_join(t[1]); } break; }
        while (!a[0].armed || !a[1].armed) bbf_sleep_ms(1);
        go = 1;
        bbf_thread_join(t[0]);
        bbf_thread_join(t[1]);
        CHECK(a[0].open_rc == 0 && a[1].open_rc == 0);
        for (k = 0; k < 2; k++) {
            if (a[k].rc == BBF_OK) winner = k;
            else if (a[k].rc == BBF_E_CONFLICT) loser = k;
        }
        CHECK(winner >= 0 && loser >= 0 && winner != loser);
        if (winner >= 0 && loser >= 0 && winner != loser) {
            CHECK(a[winner].id[0] && !strcmp(a[loser].id, a[winner].id));   /* the loser is told which source it duplicates */
            {
                char q[200];
                snprintf(q, sizeof q, "SELECT count(*) FROM research_head WHERE kind='research_source' AND deleted_ms IS NULL AND identity_key='https://instagram.com/reel/RACE%02d'", round);
                CHECK(stg_sql_int(s, q) == 1);
            }
            ok_rounds++;
        } else printf("  race round %d: rc %d / %d\n", round, a[0].rc, a[1].rc);
    }
    CHECK(stg_sql_int(s, "SELECT count(*) FROM research_revision WHERE kind='research_source'") == ok_rounds);   /* no extra revision */
    printf("RS-X race: %d/12 rounds exactly one OK and one CONFLICT with the winner's id; one live source per key\n", ok_rounds);
    bbf_store_close(s);
}

/* ------------------------------------------------------------------ B-2 restore consequence, both directions
 * Restoring the pre-migration backup returns the WHOLE workspace database to the instant of that backup: every write
 * after the 9 -> 10 upgrade is reverted, research or not (a brief written by the Discovery handoff, a content edit, a
 * new content item, research records). The replaced database is kept as a verified pre-restore snapshot; restoring
 * that snapshot brings the post-upgrade state back exactly. */
typedef struct bk_find { const char *prefix; char name[300]; int n; } bk_find;
static void bk_cb(const char *name, int is_dir, void *u) {
    bk_find *f = (bk_find *)u;
    if (!is_dir && !strncmp(name, f->prefix, strlen(f->prefix))) {
        f->n++;
        if (strcmp(name, f->name) > 0) bbf_strlcpy(f->name, name, sizeof f->name);   /* newest by timestamp name */
    }
}
static int newest_backup(stg_env *v, const char *ws, const char *prefix, char *out, size_t cap) {
    char d[BB_STG_PATH_MAX];
    bk_find f;
    memset(&f, 0, sizeof f);
    f.prefix = prefix;
    bb_stg_join(d, sizeof d, v->backups, ws);
    bb_stg_list_dir(d, bk_cb, &f);
    if (!f.name[0] || bb_stg_join(out, cap, d, f.name)) { out[0] = 0; return 0; }
    return f.n;
}
static void test_restore_consequence(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], c1[37], c2[37], br[37], sess[37], src[37], pre[BB_STG_PATH_MAX], snap[BB_STG_PATH_MAX], brief[600];
    char *sha_brief = NULL, *sha_c1 = NULL;
    bbf_scope s1;
    bbf_store *s;
    bb_rev_ref r1, r2, rb, rc2;
    bb_stg_test_set_target_schema(9);
    s = fresh(v, "research restore consequence", ws, b1, &s1);
    bb_stg_test_set_target_schema(0);
    if (!s) { CHECK(0); return; }
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"before upgrade\",\"stage\":\"draft\"}", c1, &r1, NULL, &e) == BBF_OK);
    bbf_store_close(s);
    s = bbf_store_open(&v->cfg, ws, &e);   /* 9 -> 10: the engine writes and verifies pre-migration-v9-to-v10-*.db */
    CHECK(s && bbf_store_schema_version(s) == 10);
    if (!s) return;
    stg_scope(s, b1, &s1);
    /* post-upgrade writes, research and non-research */
    CHECK(mk(s, &s1, "research_source", "{\"url\":\"https://instagram.com/reel/RESTORE1\",\"label\":\"kept or not\",\"basis\":\"user_provided\",\"media_type\":\"reel\",\"availability\":\"not_checked\",\"verification\":\"unverified\"}", src, NULL) == BBF_OK);
    CHECK(mk(s, &s1, "research_session", "{\"title\":\"after upgrade\",\"status\":\"open\"}", sess, NULL) == BBF_OK);
    snprintf(brief, sizeof brief, "{\"content_id\":\"%s\",\"topic\":\"forest silence\",\"hook\":\"Opens with no speech for 3 s.\","
             "\"references\":[{\"label\":\"kept or not\",\"url\":\"https://instagram.com/reel/RESTORE1\"}]}", c1);
    CHECK(bb_entity_create(s, &s1, "brief", NULL, brief, br, &rb, NULL, &e) == BBF_OK);   /* the shape the Discovery handoff writes */
    CHECK(bb_entity_update(s, &s1, "content_item", c1, 1, r1.sha256, "{\"title\":\"edited after upgrade\",\"stage\":\"draft\"}", &r2, NULL, &e) == BBF_OK);
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"created after upgrade\",\"stage\":\"draft\"}", c2, &rc2, NULL, &e) == BBF_OK);
    sha_brief = stg_sql_text(s, "SELECT sha256 FROM entity_head WHERE kind='brief' AND deleted_ms IS NULL");
    sha_c1 = stg_sql_text(s, "SELECT group_concat(rev||':'||sha256) FROM (SELECT * FROM entity_head WHERE kind='content_item' ORDER BY id)");
    bbf_store_close(s);
    CHECK(newest_backup(v, ws, "pre-migration-v9-to-v10", pre, sizeof pre) >= 1);
    /* direction 1: pre-migration backup -> the whole workspace at the backup instant */
    CHECK_EQ_INT(bbf_store_restore(&v->cfg, ws, pre, &e), BBF_OK);
    s = open_at(v, ws, 9);
    CHECK(s != NULL);
    if (s) {
        CHECK(bbf_store_schema_version(s) == 9);
        CHECK(stg_sql_int(s, "SELECT count(*) FROM entity_head WHERE kind='brief'") == 0);                          /* handoff brief reverted */
        CHECK(stg_sql_int(s, "SELECT count(*) FROM content_item WHERE title='before upgrade'") == 1);               /* edit reverted */
        CHECK(stg_sql_int(s, "SELECT count(*) FROM content_item WHERE title='edited after upgrade'") == 0);
        CHECK(stg_sql_int(s, "SELECT count(*) FROM content_item WHERE title='created after upgrade'") == 0);       /* creation reverted */
        CHECK(stg_sql_int(s, "SELECT count(*) FROM sqlite_schema WHERE name IN ('research_head','research_revision')") == 0);
        bbf_store_close(s);
    }
    CHECK(newest_backup(v, ws, "pre-restore-", snap, sizeof snap) == 1);   /* the replaced (post-upgrade) database */
    /* direction 2: the pre-restore snapshot -> the post-upgrade state exactly, schema 10 */
    CHECK_EQ_INT(bbf_store_restore(&v->cfg, ws, snap, &e), BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s && bbf_store_schema_version(s) == 10);
    if (s) {
        char *b2 = stg_sql_text(s, "SELECT sha256 FROM entity_head WHERE kind='brief' AND deleted_ms IS NULL");
        char *c2s = stg_sql_text(s, "SELECT group_concat(rev||':'||sha256) FROM (SELECT * FROM entity_head WHERE kind='content_item' ORDER BY id)");
        CHECK(sha_brief && b2 && !strcmp(sha_brief, b2));
        CHECK(sha_c1 && c2s && !strcmp(sha_c1, c2s));
        CHECK(stg_sql_int(s, "SELECT count(*) FROM content_item WHERE title='edited after upgrade'") == 1);
        CHECK(stg_sql_int(s, "SELECT count(*) FROM content_item WHERE title='created after upgrade'") == 1);
        CHECK(stg_sql_int(s, "SELECT count(*) FROM research_head WHERE deleted_ms IS NULL") == 2);
        CHECK(stg_sql_int(s, "SELECT count(*) FROM schema_migration WHERE version=10") == 1);
        bbf_free(b2);
        bbf_free(c2s);
        bbf_store_close(s);
    }
    CHECK(newest_backup(v, ws, "pre-restore-", snap, sizeof snap) == 2);   /* the second restore kept the v9 state too */
    printf("RS-X restore consequence: pre-migration restore reverted brief + content edit + new item + research; pre-restore snapshot restored them exactly\n");
    bbf_free(sha_brief);
    bbf_free(sha_c1);
}

/* ------------------------------------------------------------------ C-7 archived brand (BrandData.archived_at)
 * Existing rule, unchanged: archived_at is a brand attribute, not an authority boundary. Storage authority
 * (bb_stg_authz) and scope (bb_stg_check_scope) decide every write; nothing in storage reads archived_at, and no
 * product rule in contract 1.5.0 makes an archived brand read-only. Discovery therefore behaves exactly like Content
 * and Brand Profile on the same scope: reads and writes stay available while the brand data carries archived_at, and the
 * brand's records stay bound to it. This asserts that parity so a future archive rule changes both together. */
static void test_archived_brand(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], id[37], cid[37];
    bbf_scope s1;
    bb_rev_ref cr;
    bbf_rev_ref br = ref0();
    char *env, *sha;
    long long rev;
    bbf_store *s = fresh(v, "research archived brand", ws, b1, &s1);
    if (!s) { CHECK(0); return; }
    env = bbf_entity_get_json(s, &s1, "brand", b1, &e);
    CHECK(env != NULL);
    {
        char q[200];
        snprintf(q, sizeof q, "SELECT rev FROM entity_head WHERE kind='brand' AND id='%s'", b1);
        rev = stg_sql_int(s, q);
        snprintf(q, sizeof q, "SELECT sha256 FROM entity_head WHERE kind='brand' AND id='%s'", b1);
        sha = stg_sql_text(s, q);
    }
    bbf_free(env);
    CHECK(rev >= 1 && sha != NULL);
    if (sha) {
        int rc = bbf_entity_update(s, &s1, "brand", b1, rev, sha,
                                   "{\"name\":\"Archived brand\",\"locale\":\"fa\",\"archived_at\":\"2026-12-11T12:00:00Z\"}", &br, NULL, &e);
        CHECK_EQ_INT(rc, BBF_OK);
        if (rc) printf("  archive brand: %s\n", e.message);
    }
    bbf_free(sha);
    CHECK(mk(s, &s1, "research_session", "{\"title\":\"under an archived brand\",\"status\":\"open\"}", id, NULL) == BBF_OK);
    CHECK(bb_entity_create(s, &s1, "content_item", NULL, "{\"title\":\"under an archived brand\",\"stage\":\"draft\"}", cid, &cr, NULL, &e) == BBF_OK);
    {
        char *l = bbf_research_list_json(s, &s1, "research_session", 0, NULL, BBF_RESEARCH_PAGE_MAX, &e);
        CHECK(l && stg_contains(l, "under an archived brand"));
        bbf_free(l);
    }
    printf("RS-AB archived brand: research and content writes behave alike (archived_at is not an authority rule)\n");
    bbf_store_close(s);
}

/* ------------------------------------------------------------------ RS-L / RS-H bounded retrieval (PH04-DISC-I02, L-B)
 *  RS-L  list pages: empty pages, page-size bounds, exact page boundaries (1, n-1, n, n+1, 100), deterministic last-change
 *        order (equal and stepped-back timestamps), byte-bounded pages (never truncated), cursor validation, scope
 *        isolation of cursors, tombstones with and without include_deleted, snapshot traversal under concurrent
 *        mutations on another handle and from a concurrently writing thread
 *  RS-H  history pages: revision boundaries, tombstone revision, cursor binding to its record, appended revisions */
#if defined(BB_STG_TEST_HOOKS)
extern size_t bb_stg_research_page_bytes;
#endif
#define PG_IDS 400
typedef struct pg_walk {
    int n, pages, short_pages, last_null, bad;
    size_t max_len;
    char id[PG_IDS][37];
    int64_t rev[PG_IDS];
    int deleted[PG_IDS];
} pg_walk;
/* one page: appends its items; answers the next cursor in next ("" at the end) or -1 with e filled */
static int pg_one(bbf_store *s, const bbf_scope *sc, const char *kind, int incl, const char *hist_id, const char *cursor, int max,
                  pg_walk *w, char next[BBF_RESEARCH_CURSOR_MAX], bbf_error *e) {
    char *j = hist_id ? bbf_research_history_json(s, sc, kind, hist_id, cursor, max, e)
                      : bbf_research_list_json(s, sc, kind, incl, cursor, max, e);
    bb_json *o;
    const bb_json *items, *nc;
    size_t i;
    next[0] = 0;
    if (!j) return -1;
    if (strlen(j) > w->max_len) w->max_len = strlen(j);
    if (strlen(j) > BBF_RESEARCH_PAGE_BYTES_MAX) w->bad++;
    o = bb_json_parse(j, strlen(j), NULL, 0);
    bbf_free(j);
    items = o ? bb_json_get(o, "items") : NULL;
    nc = o ? bb_json_get(o, "next_cursor") : NULL;
    if (!items || items->t != BB_JARR || !nc || (nc->t != BB_JNULL && nc->t != BB_JSTR) || o->n != 2) { w->bad++; bb_json_free(o); return -1; }
    if ((int)items->n > max) w->bad++;
    if (nc->t == BB_JSTR && (int)items->n < max) w->short_pages++;
    if (nc->t == BB_JSTR && items->n == 0) w->bad++;   /* a page with a cursor always carries an item */
    for (i = 0; i < items->n && w->n < PG_IDS; i++) {
        const bb_json *it = items->v[i];
        const char *id = hist_id ? hist_id : bb_json_get_str(it, "id");
        int64_t r = 0;
        bb_json_get_int(it, "rev", &r);
        bbf_strlcpy(w->id[w->n], id ? id : "", 37);
        w->rev[w->n] = r;
        w->deleted[w->n] = hist_id ? (bb_json_get(it, "deleted") && bb_json_get(it, "deleted")->t == BB_JTRUE) : bb_json_is(it, "deleted_at", BB_JSTR);
        w->n++;
    }
    w->pages++;
    w->last_null = nc->t == BB_JNULL;
    if (nc->t == BB_JSTR) bbf_strlcpy(next, nc->s, BBF_RESEARCH_CURSOR_MAX);
    bb_json_free(o);
    return 0;
}
static int pg_walk_all(bbf_store *s, const bbf_scope *sc, const char *kind, int incl, const char *hist_id, int max, pg_walk *w) {
    char cur[BBF_RESEARCH_CURSOR_MAX] = "", nx[BBF_RESEARCH_CURSOR_MAX];
    bbf_error e;
    memset(w, 0, sizeof *w);
    for (;;) {
        if (pg_one(s, sc, kind, incl, hist_id, cur[0] ? cur : NULL, max, w, nx, &e)) { printf("  page: %s %s\n", bbf_status_name(e.code), e.message); return -1; }
        if (!nx[0]) return w->n;
        if (w->pages > 1000) return -1;
        bbf_strlcpy(cur, nx, sizeof cur);
    }
}
static int pg_unique(const pg_walk *w) {
    int i, k;
    for (i = 0; i < w->n; i++) for (k = 0; k < i; k++) if (!strcmp(w->id[i], w->id[k])) return 0;
    return 1;
}
static int pg_has(const pg_walk *w, const char *id) {
    int i;
    for (i = 0; i < w->n; i++) if (!strcmp(w->id[i], id)) return i;
    return -1;
}
/* the expected order: heads by the scope position of their current revision, descending */
static int pg_order_ok(bbf_store *s, const bbf_scope *sc, const char *kind, int incl, const pg_walk *w) {
    char q[600], *want, *p;
    int i, ok;
    size_t cap = (size_t)w->n * 37 + 2;
    snprintf(q, sizeof q, "SELECT group_concat(id, ',') FROM (SELECT h.id FROM research_head h JOIN research_revision r ON r.kind=h.kind AND r.id=h.id"
                          " AND r.rev=h.rev WHERE h.workspace_id='%s' AND h.brand_id='%s' AND h.kind='%s' AND (%d=1 OR h.deleted_ms IS NULL)"
                          " ORDER BY r.scope_seq DESC)", sc->workspace_id, sc->brand_id, kind, incl);
    want = stg_sql_text(s, q);
    p = (char *)bbf_alloc(cap);
    if (!p) { bbf_free(want); return 0; }
    p[0] = 0;
    for (i = 0; i < w->n; i++) { if (i) strcat(p, ","); strcat(p, w->id[i]); }
    ok = want ? !strcmp(want, p) : w->n == 0;
    bbf_free(want);
    bbf_free(p);
    return ok;
}
static void sess_data(char *d, size_t cap, const char *title, int pad) {
    char notes[2100];
    int k;
    for (k = 0; k < pad && k < 2000; k++) notes[k] = (char)('a' + k % 26);
    notes[k] = 0;
    if (pad) snprintf(d, cap, "{\"title\":\"%s\",\"status\":\"open\",\"notes\":\"%s\"}", title, notes);
    else snprintf(d, cap, "{\"title\":\"%s\",\"status\":\"open\"}", title);
}

typedef struct pg_writer { stg_env *v; const char *ws, *brand; char ids[10][37]; volatile int *ready, *go; int rounds, ok; } pg_writer;
static void pg_writer_main(void *u) {   /* another handle updates records while the main handle pages through a snapshot */
    pg_writer *a = (pg_writer *)u;
    bbf_error e;
    bbf_scope sc;
    bbf_store *s = bbf_store_open(&a->v->cfg, a->ws, &e);
    int r, k;
    if (!s || bbf_scope_for(s, a->brand, &sc, &e)) { (*a->ready)++; if (s) bbf_store_close(s); return; }
    (*a->ready)++;
    while (!*a->go) { }
    for (r = 0; r < a->rounds; r++) {
        for (k = 0; k < 10; k++) {
            char *j = bbf_research_get_json(s, &sc, "research_session", a->ids[k], &e), d[200];
            bb_json *o = j ? bb_json_parse(j, strlen(j), NULL, 0) : NULL;
            int64_t rev = 0;
            const char *sha = o ? bb_json_get_str(o, "sha256") : NULL;
            bbf_rev_ref out = ref0();
            if (o) bb_json_get_int(o, "rev", &rev);
            snprintf(d, sizeof d, "{\"title\":\"writer %d %d\",\"status\":\"open\"}", r, k);
            if (sha && bbf_research_update(s, &sc, "research_session", a->ids[k], rev, sha, d, &out, &e) == BBF_OK) a->ok++;
            bb_json_free(o);
            bbf_free(j);
        }
    }
    bbf_store_close(s);
}

static void test_paging(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], b2[37], ids[40][37], d[2400], *j, nx[BBF_RESEARCH_CURSOR_MAX], nx2[BBF_RESEARCH_CURSOR_MAX];
    bbf_scope s1, s2;
    bbf_rev_ref r[40], out = ref0();
    pg_walk w, w2;
    int i, k, n = 23;
    static const int sizes[] = { 1, 2, 5, 22, 23, 24, 100 };
    bbf_store *s = fresh(v, "research paging", ws, b1, &s1), *t = NULL;
    if (!s) { CHECK(0); return; }
    CHECK(bbf_brand_create(s, "Other", "en", b2, &e) == BBF_OK);
    stg_scope(s, b2, &s2);

    /* empty pages: every kind, both include_deleted values, smallest and largest page */
    {
        static const char *const kinds[] = { "research_session", "research_source", "research_finding" };
        for (k = 0; k < 3; k++) for (i = 0; i < 2; i++) {
            j = bbf_research_list_json(s, &s1, kinds[k], i, NULL, i ? 1 : BBF_RESEARCH_PAGE_MAX, &e);
            CHECK(j && !strcmp(j, EMPTY_PAGE));
            bbf_free(j);
        }
    }
    /* page-size bounds: refused, never clamped */
    {
        static const int bad[] = { 0, -1, BBF_RESEARCH_PAGE_MAX + 1, 1000000 };
        for (i = 0; i < 4; i++) {
            CHECK(bbf_research_list_json(s, &s1, "research_session", 0, NULL, bad[i], &e) == NULL && e.code == BBF_E_ARG);
            CHECK(bbf_research_history_json(s, &s1, "research_session", ACC, NULL, bad[i], &e) == NULL);
        }
    }
    for (i = 0; i < n; i++) {
        char title[40];
        r[i] = ref0();
        snprintf(title, sizeof title, "S%02d", i);
        sess_data(d, sizeof d, title, 0);
        CHECK(mk(s, &s1, "research_session", d, ids[i], &r[i]) == BBF_OK);
    }
    /* brand two holds its own records: never in brand one's pages and vice versa */
    {
        char o2[37];
        CHECK(mk(s, &s2, "research_session", "{\"title\":\"b2 only\",\"status\":\"open\"}", o2, NULL) == BBF_OK);
        CHECK(pg_walk_all(s, &s2, "research_session", 1, NULL, 1, &w) == 1 && !strcmp(w.id[0], o2));
        CHECK(pg_walk_all(s, &s1, "research_session", 1, NULL, 100, &w) == n && pg_has(&w, o2) < 0);
    }
    /* exact page boundaries: n items in ceil(n/max) pages, full pages before the last, no empty trailing page */
    for (k = 0; k < (int)(sizeof sizes / sizeof sizes[0]); k++) {
        int m = sizes[k], want_pages = (n + m - 1) / m;
        CHECK(pg_walk_all(s, &s1, "research_session", 0, NULL, m, &w) == n);
        CHECK(w.pages == want_pages && w.last_null && w.short_pages == 0 && !w.bad && pg_unique(&w));
        CHECK(pg_order_ok(s, &s1, "research_session", 0, &w));
        if (w.pages != want_pages) printf("  max %d: %d pages (want %d)\n", m, w.pages, want_pages);
    }
    CHECK(!strcmp(w.id[0], ids[n - 1]) && !strcmp(w.id[n - 1], ids[0]));   /* last change first */
    printf("RS-L page boundaries: %d records at max 1/2/5/22/23/24/100: ceil(n/max) full pages, no empty page, total order\n", n);

    /* cursor validation */
    {
        char tamper[BBF_RESEARCH_CURSOR_MAX], longc[200];
        CHECK(pg_one(s, &s1, "research_session", 0, NULL, NULL, 5, &w, nx, &e) == 0 && nx[0]);
        CHECK(strlen(nx) < BBF_RESEARCH_CURSOR_MAX && !strncmp(nx, "rl1.", 4));
        static const char *const bad[] = { "x", "rl1.", "rl1..", "rl1.0.0.00000000000000000000000000000000", "rl1.5.6.00000000000000000000000000000000",
                                           "rh1.1.00000000000000000000000000000000", "RL1.23.19.00000000000000000000000000000000",
                                           "rl1.023.19.00000000000000000000000000000000", "rl1.+23.19.00000000000000000000000000000000",
                                           "rl1.99999999999999999999.1.00000000000000000000000000000000", "rl1.23.19.zz", NULL };
        for (i = 0; bad[i]; i++) {
            j = bbf_research_list_json(s, &s1, "research_session", 0, bad[i], 5, &e);
            CHECK(j == NULL && e.code == BBF_E_ARG && stg_contains(e.message, "invalid_cursor"));
            bbf_free(j);
        }
        bbf_strlcpy(tamper, nx, sizeof tamper);   /* one digit of the tag changed */
        tamper[strlen(tamper) - 1] = tamper[strlen(tamper) - 1] == '0' ? '1' : '0';
        CHECK(bbf_research_list_json(s, &s1, "research_session", 0, tamper, 5, &e) == NULL && e.code == BBF_E_ARG);
        bbf_strlcpy(tamper, nx, sizeof tamper);   /* trailing byte */
        strcat(tamper, "0");
        CHECK(bbf_research_list_json(s, &s1, "research_session", 0, tamper, 5, &e) == NULL && e.code == BBF_E_ARG);
        {   /* the cursor's positions moved by one: tag no longer matches */
            int64_t sn = 0, af = 0;
            char tag[40];
            CHECK(sscanf(nx, "rl1.%lld.%lld.%39s", (long long *)&sn, (long long *)&af, tag) == 3);
            snprintf(tamper, sizeof tamper, "rl1.%lld.%lld.%s", (long long)sn, (long long)(af - 1), tag);
            CHECK(bbf_research_list_json(s, &s1, "research_session", 0, tamper, 5, &e) == NULL && e.code == BBF_E_ARG);
        }
        memset(longc, 'a', sizeof longc - 1);
        longc[sizeof longc - 1] = 0;
        CHECK(bbf_research_list_json(s, &s1, "research_session", 0, longc, 5, &e) == NULL && e.code == BBF_E_ARG);
        /* "" is the first page; the same cursor answers the same page; another page size continues the same snapshot */
        j = bbf_research_list_json(s, &s1, "research_session", 0, "", 5, &e);
        {
            char *k1 = bbf_research_list_json(s, &s1, "research_session", 0, NULL, 5, &e);
            CHECK(j && k1 && !strcmp(j, k1));
            bbf_free(k1);
        }
        bbf_free(j);
        CHECK(pg_one(s, &s1, "research_session", 0, NULL, NULL, 5, &w, nx, &e) == 0);
        memset(&w2, 0, sizeof w2);
        CHECK(pg_one(s, &s1, "research_session", 0, NULL, nx, 5, &w2, nx2, &e) == 0);
        memset(&w, 0, sizeof w);
        CHECK(pg_one(s, &s1, "research_session", 0, NULL, nx, 5, &w, nx2, &e) == 0 && w.n == w2.n && !strcmp(w.id[0], w2.id[0]));
        memset(&w, 0, sizeof w);
        CHECK(pg_one(s, &s1, "research_session", 0, NULL, nx, 100, &w, nx2, &e) == 0 && w.n == n - 5 && !nx2[0]);
        /* scope isolation: the cursor binds its scope, kind, include_deleted and listing type */
        CHECK(bbf_research_list_json(s, &s2, "research_session", 0, nx, 5, &e) == NULL && e.code == BBF_E_ARG);
        CHECK(bbf_research_list_json(s, &s1, "research_source", 0, nx, 5, &e) == NULL && e.code == BBF_E_ARG);
        CHECK(bbf_research_list_json(s, &s1, "research_session", 1, nx, 5, &e) == NULL && e.code == BBF_E_ARG);
        CHECK(bbf_research_history_json(s, &s1, "research_session", ids[0], nx, 5, &e) == NULL && e.code == BBF_E_ARG);
        {   /* another workspace: its scope is refused on this store; its own store refuses the cursor */
            char w2id[37], wb[37];
            bbf_scope so;
            bbf_store *o = fresh(v, "research paging other ws", w2id, wb, &so);
            CHECK(o != NULL);
            if (o) {
                CHECK(bbf_research_list_json(s, &so, "research_session", 0, nx, 5, &e) == NULL && e.code == BBF_E_FORBIDDEN);
                CHECK(mk(o, &so, "research_session", "{\"title\":\"o\",\"status\":\"open\"}", w2id, NULL) == BBF_OK);
                CHECK(bbf_research_list_json(o, &so, "research_session", 0, nx, 5, &e) == NULL && e.code == BBF_E_ARG);
                bbf_store_close(o);
            }
        }
    }
    printf("RS-L cursor validation: malformed, altered, over-long, other scope / kind / include_deleted / listing / workspace -> invalid_cursor\n");

    /* tombstones: deleted records leave include_deleted=0 pages and stay in include_deleted=1 pages as tombstones */
    for (i = 3; i < 6; i++) CHECK(bbf_research_delete(s, &s1, "research_session", ids[i], r[i].rev, r[i].sha256, &e) == BBF_OK);
    CHECK(pg_walk_all(s, &s1, "research_session", 0, NULL, 4, &w) == n - 3 && pg_unique(&w) && pg_order_ok(s, &s1, "research_session", 0, &w));
    for (i = 3; i < 6; i++) CHECK(pg_has(&w, ids[i]) < 0);
    CHECK(pg_walk_all(s, &s1, "research_session", 1, NULL, 4, &w) == n && pg_unique(&w) && pg_order_ok(s, &s1, "research_session", 1, &w));
    CHECK(!strcmp(w.id[0], ids[5]) && !strcmp(w.id[1], ids[4]) && !strcmp(w.id[2], ids[3]) && w.deleted[0] && w.deleted[2] && !w.deleted[3]);
    CHECK(w.rev[0] == 2);   /* deterministic tombstone revision: base_rev + 1 */
    printf("RS-L tombstones: %d live of %d, tombstones first in include_deleted pages (rev 2, deleted_at)\n", n - 3, n);

    /* equal and stepped-back timestamps: the order is the storage sequence, never the clock */
    {
        char q[900], rid[6][37];
        int64_t base = 0;
        for (i = 0; i < 6; i++) {
            snprintf(rid[i], 37, "7a1e0000-0000-4000-8000-%012d", i);
            base = stg_sql_int(s, "SELECT COALESCE(MAX(scope_seq),0) FROM research_revision WHERE kind='research_finding'");
            /* raw rows (valid shape) with created_ms 1000 for five records and 500 for the last: equal, then earlier */
            snprintf(q, sizeof q, "INSERT INTO research_revision(kind,id,rev,sha256,parent_sha256,workspace_id,brand_id,op,data,deleted,changed_fields,created_ms,scope_seq)"
                                  " VALUES('research_finding','%s',1,'%064d',NULL,'%s','%s','create','{\"x\":%d}',0,NULL,%d,%lld)",
                     rid[i], i, ws, b2, i, i == 5 ? 500 : 1000, (long long)(base + 1));
            CHECK(stg_sql_exec(s, q) == 0);
            snprintf(q, sizeof q, "INSERT INTO research_head(kind,id,workspace_id,brand_id,rev,sha256,data,deleted_ms,created_ms,updated_ms,identity_key)"
                                  " VALUES('research_finding','%s','%s','%s',1,'%064d','{\"x\":%d}',NULL,%d,%d,NULL)",
                     rid[i], ws, b2, i, i, i == 5 ? 500 : 1000, i == 5 ? 500 : 1000);
            CHECK(stg_sql_exec(s, q) == 0);
        }
        /* the sequence refuses a reused or skipped position */
        snprintf(q, sizeof q, "INSERT INTO research_revision(kind,id,rev,sha256,parent_sha256,workspace_id,brand_id,op,data,deleted,changed_fields,created_ms,scope_seq)"
                              " VALUES('research_finding','7a1e0000-0000-4000-8000-000000000099',1,'%064d',NULL,'%s','%s','create','{}',0,NULL,1,1)", 9, ws, b2);
        CHECK(stg_sql_exec(s, q) != 0);
        snprintf(q, sizeof q, "INSERT INTO research_revision(kind,id,rev,sha256,parent_sha256,workspace_id,brand_id,op,data,deleted,changed_fields,created_ms,scope_seq)"
                              " VALUES('research_finding','7a1e0000-0000-4000-8000-000000000099',1,'%064d',NULL,'%s','%s','create','{}',0,NULL,1,%lld)", 9, ws, b2,
                 (long long)(base + 3));
        CHECK(stg_sql_exec(s, q) != 0);
        for (k = 1; k <= 7; k++) {
            CHECK(pg_walk_all(s, &s2, "research_finding", 0, NULL, k, &w) == 6 && pg_unique(&w));
            for (i = 0; i < 6; i++) CHECK(!strcmp(w.id[i], rid[5 - i]));   /* newest position first, the 500 ms record included */
        }
        CHECK(pg_order_ok(s, &s2, "research_finding", 0, &w));
    }
    printf("RS-L equal / stepped-back timestamps: 6 records, 5 with one instant and the newest with an earlier clock, same order at every page size\n");

#if defined(BB_STG_TEST_HOOKS)
    /* byte-bounded pages: a page ends at an item boundary below the bound, nothing is cut, the walk is complete */
    {
        char big[37];
        size_t keep = bb_stg_research_page_bytes;
        for (i = 0; i < 8; i++) { sess_data(d, sizeof d, "padded", 1500); CHECK(mk(s, &s1, "research_session", d, big, NULL) == BBF_OK); }
        bb_stg_research_page_bytes = 4096;
        CHECK(pg_walk_all(s, &s1, "research_session", 1, NULL, 100, &w) == n + 8 && pg_unique(&w) && w.max_len <= 4096 && w.short_pages > 0);
        CHECK(pg_order_ok(s, &s1, "research_session", 1, &w));
        printf("RS-L byte bound 4096: %d items in %d pages, longest page %u bytes, %d pages ended early at an item boundary\n", w.n, w.pages,
               (unsigned)w.max_len, w.short_pages);
        bb_stg_research_page_bytes = 600;   /* one item alone is larger than a page: refused, never truncated */
        j = bbf_research_list_json(s, &s1, "research_session", 1, NULL, 100, &e);
        CHECK(j == NULL && e.code == BBF_E_INTERNAL);
        bbf_free(j);
        bb_stg_research_page_bytes = keep;
        n += 8;
    }
#endif

    /* concurrent mutations on another handle between pages: the traversal is the snapshot of its first page */
    t = bbf_store_open(&v->cfg, ws, &e);
    CHECK(t != NULL);
    if (t) {
        bbf_scope ts;
        char nid[37], cur[BBF_RESEARCH_CURSOR_MAX];
        int live0, seen_before, pos;
        stg_scope(t, b1, &ts);
        live0 = pg_walk_all(s, &s1, "research_session", 0, NULL, 100, &w2);   /* the expected snapshot */
        memset(&w, 0, sizeof w);
        CHECK(pg_one(s, &s1, "research_session", 0, NULL, NULL, 5, &w, cur, &e) == 0 && cur[0]);
        seen_before = w.n;
        /* already returned: w.id[0]; not yet returned: ids[0], ids[1] (the oldest), ids[2] deleted */
        {
            char *g = bbf_research_get_json(t, &ts, "research_session", w.id[0], &e);
            bb_json *o = g ? bb_json_parse(g, strlen(g), NULL, 0) : NULL;
            int64_t rv = 0;
            if (o) bb_json_get_int(o, "rev", &rv);
            CHECK(o && bbf_research_update(t, &ts, "research_session", w.id[0], rv, bb_json_get_str(o, "sha256"), "{\"title\":\"moved\",\"status\":\"open\"}", &out, &e) == BBF_OK);
            bb_json_free(o);
            bbf_free(g);
        }
        CHECK(bbf_research_update(t, &ts, "research_session", ids[0], r[0].rev, r[0].sha256, "{\"title\":\"edited later\",\"status\":\"archived\"}", &out, &e) == BBF_OK);
        CHECK(bbf_research_delete(t, &ts, "research_session", ids[2], r[2].rev, r[2].sha256, &e) == BBF_OK);
        for (i = 0; i < 3; i++) CHECK(mk(t, &ts, "research_session", "{\"title\":\"created during the walk\",\"status\":\"open\"}", nid, NULL) == BBF_OK);
        while (cur[0]) {
            char nn[BBF_RESEARCH_CURSOR_MAX];
            if (pg_one(s, &s1, "research_session", 0, NULL, cur, 5, &w, nn, &e)) { CHECK(0); break; }
            bbf_strlcpy(cur, nn, sizeof cur);
        }
        CHECK(w.n == live0 && pg_unique(&w) && seen_before == 5);
        for (i = 0; i < w2.n; i++) CHECK(pg_has(&w, w2.id[i]) == i && w.rev[i] == w2.rev[i]);   /* same records, same order, snapshot revisions */
        CHECK(pg_has(&w, nid) < 0);
        pos = pg_has(&w, ids[0]);
        CHECK(pos >= 0 && w.rev[pos] == 1);                       /* the snapshot revision, not the later edit */
        CHECK(pg_has(&w, ids[2]) >= 0 && !w.deleted[pg_has(&w, ids[2])]);   /* live at the snapshot */
        /* the snapshot revision is no longer an exact base */
        CHECK(bbf_research_update(s, &s1, "research_session", ids[0], r[0].rev, r[0].sha256, "{\"title\":\"x\",\"status\":\"open\"}", &out, &e) == BBF_E_CONFLICT);
        /* a new traversal sees the writes */
        CHECK(pg_walk_all(s, &s1, "research_session", 0, NULL, 5, &w) == live0 - 1 + 3 && pg_unique(&w) && pg_order_ok(s, &s1, "research_session", 0, &w));
        CHECK(pg_has(&w, ids[2]) < 0 && pg_has(&w, nid) >= 0);
        printf("RS-L concurrent mutations between pages: snapshot of %d kept exactly once (update before / after the cursor, delete, 3 creates)\n", live0);

        /* a writer thread updating 10 records 4 times while the main handle walks one item per page */
        {
            pg_writer a;
            bbf_thread *th;
            volatile int ready = 0, go = 0;
            memset(&a, 0, sizeof a);
            a.v = v; a.ws = ws; a.brand = b1; a.ready = &ready; a.go = &go; a.rounds = 4;
            for (i = 0; i < 10; i++) bbf_strlcpy(a.ids[i], w.id[w.n - 1 - i], 37);   /* the oldest: the walk reaches them last */
            live0 = pg_walk_all(s, &s1, "research_session", 0, NULL, 100, &w2);
            th = bbf_thread_start(pg_writer_main, &a);
            CHECK(th != NULL);
            if (th) {
                char cur2[BBF_RESEARCH_CURSOR_MAX], nn[BBF_RESEARCH_CURSOR_MAX];
                while (ready < 1) bbf_sleep_ms(1);
                memset(&w, 0, sizeof w);
                CHECK(pg_one(s, &s1, "research_session", 0, NULL, NULL, 1, &w, cur2, &e) == 0);
                go = 1;
                while (cur2[0]) {
                    if (pg_one(s, &s1, "research_session", 0, NULL, cur2, 1, &w, nn, &e)) { CHECK(0); break; }
                    bbf_strlcpy(cur2, nn, sizeof cur2);
                }
                bbf_thread_join(th);
                CHECK(w.n == live0 && pg_unique(&w));
                for (i = 0; i < w2.n; i++) CHECK(pg_has(&w, w2.id[i]) == i && w.rev[i] == w2.rev[i]);
                CHECK(a.ok == 40);
                printf("RS-L concurrent writer thread: %d writes during a %d-page walk; snapshot of %d returned exactly once\n", a.ok, w.pages, live0);
            }
        }
        bbf_store_close(t);
    }
    CHECK(cnt(s, "SELECT count(*) FROM pending_operation") == 0);
    bbf_store_close(s);
}

static void test_history_paging(stg_env *v) {
    bbf_error e;
    char ws[37], b1[37], b2[37], id[37], other[37], d[300], cur[BBF_RESEARCH_CURSOR_MAX], nx[BBF_RESEARCH_CURSOR_MAX], *j;
    bbf_scope s1, s2;
    bbf_rev_ref r = ref0(), o = ref0();
    pg_walk w;
    int i;
    bbf_store *s = fresh(v, "research history paging", ws, b1, &s1);
    if (!s) { CHECK(0); return; }
    CHECK(bbf_brand_create(s, "Other", "en", b2, &e) == BBF_OK);
    stg_scope(s, b2, &s2);
    CHECK(mk(s, &s1, "research_session", "{\"title\":\"h0\",\"status\":\"open\"}", id, &r) == BBF_OK);
    CHECK(mk(s, &s1, "research_session", "{\"title\":\"other\",\"status\":\"open\"}", other, NULL) == BBF_OK);
    /* a single revision: one page, no cursor */
    CHECK(pg_walk_all(s, &s1, "research_session", 0, id, 1, &w) == 1 && w.pages == 1 && w.last_null);
    for (i = 1; i <= 10; i++) {
        snprintf(d, sizeof d, "{\"title\":\"h%d\",\"status\":\"open\"}", i);
        CHECK(bbf_research_update(s, &s1, "research_session", id, r.rev, r.sha256, d, &o, &e) == BBF_OK);
        r = o;
    }
    CHECK(bbf_research_delete(s, &s1, "research_session", id, r.rev, r.sha256, &e) == BBF_OK);   /* rev 12 */
    {
        static const int sizes[] = { 1, 5, 11, 12, 13, 100 };
        size_t k;
        for (k = 0; k < sizeof sizes / sizeof sizes[0]; k++) {
            int m = sizes[k];
            CHECK(pg_walk_all(s, &s1, "research_session", 0, id, m, &w) == 12 && w.pages == (12 + m - 1) / m && w.short_pages == 0 && !w.bad);
            for (i = 0; i < 12; i++) CHECK(w.rev[i] == i + 1);
            CHECK(w.deleted[11] && !w.deleted[10]);
        }
    }
    /* cursor binding: another record, another brand, a list call, tampering */
    memset(&w, 0, sizeof w);
    CHECK(pg_one(s, &s1, "research_session", 0, id, NULL, 5, &w, cur, &e) == 0 && !strncmp(cur, "rh1.5.", 6));
    CHECK(bbf_research_history_json(s, &s1, "research_session", other, cur, 5, &e) == NULL && e.code == BBF_E_ARG);
    CHECK(bbf_research_history_json(s, &s2, "research_session", id, cur, 5, &e) == NULL && e.code == BBF_E_FORBIDDEN);   /* record of another brand */
    CHECK(bbf_research_list_json(s, &s1, "research_session", 0, cur, 5, &e) == NULL && e.code == BBF_E_ARG);
    CHECK(bbf_research_history_json(s, &s1, "research_session", id, "rh1.99.00000000000000000000000000000000", 5, &e) == NULL && e.code == BBF_E_ARG);
    CHECK(bbf_research_history_json(s, &s1, "research_session", id, "rh1.0.00000000000000000000000000000000", 5, &e) == NULL && e.code == BBF_E_ARG);
    {
        char tamper[BBF_RESEARCH_CURSOR_MAX];
        bbf_strlcpy(tamper, cur, sizeof tamper);
        tamper[4] = '6';
        CHECK(bbf_research_history_json(s, &s1, "research_session", id, tamper, 5, &e) == NULL && e.code == BBF_E_ARG);
    }
    j = bbf_research_history_json(s, &s1, "research_session", ACC, NULL, 5, &e);
    CHECK(j == NULL && e.code == BBF_E_NOT_FOUND);
    /* appended revisions during a history walk appear on a later page */
    memset(&w, 0, sizeof w);
    CHECK(pg_one(s, &s1, "research_session", 0, other, NULL, 1, &w, cur, &e) == 0 && cur[0] == 0);   /* rev 1 only */
    {
        bbf_rev_ref ro;
        char *g = bbf_research_get_json(s, &s1, "research_session", other, &e);
        bb_json *x = g ? bb_json_parse(g, strlen(g), NULL, 0) : NULL;
        ro = ref0();
        CHECK(x && bbf_research_update(s, &s1, "research_session", other, 1, bb_json_get_str(x, "sha256"), "{\"title\":\"o2\",\"status\":\"open\"}", &ro, &e) == BBF_OK);
        bb_json_free(x);
        bbf_free(g);
        memset(&w, 0, sizeof w);
        CHECK(pg_one(s, &s1, "research_session", 0, other, NULL, 1, &w, cur, &e) == 0 && cur[0]);
        CHECK(bbf_research_update(s, &s1, "research_session", other, ro.rev, ro.sha256, "{\"title\":\"o3\",\"status\":\"open\"}", &o, &e) == BBF_OK);
        while (cur[0]) { if (pg_one(s, &s1, "research_session", 0, other, cur, 1, &w, nx, &e)) { CHECK(0); break; } bbf_strlcpy(cur, nx, sizeof cur); }
        CHECK(w.n == 3 && w.rev[0] == 1 && w.rev[1] == 2 && w.rev[2] == 3);
    }
    printf("RS-H history pages: 12 revisions (tombstone last) at max 1/5/11/12/13/100, cursor bound to its record, appended revisions reached\n");
    bbf_store_close(s);
}

int main(int argc, char **argv) {
    stg_env v;
    g_self = stg_arg(argc, argv, 0) ? stg_arg(argc, argv, 0) : argv[0];
    if (argc == 3 && stg_arg(argc, argv, 1) && !strcmp(stg_arg(argc, argv, 1), "migchild")) return mig_child(stg_arg(argc, argv, 2));
    if (argc == 3) return child(stg_arg(argc, argv, 2));
    test_keys();
    stg_env_init(&v, "research");
    test_core(&v);
    test_workspaces(&v);
    test_authority(&v);
    test_restart(&v);
    test_migration(&v);
    test_migration_crash(&v);
    test_migration_rollback(&v);
    test_race(&v);
    test_restore_consequence(&v);
    test_archived_brand(&v);
    test_paging(&v);
    test_history_paging(&v);
    return CHECK_DONE("test_storage_research");
}
