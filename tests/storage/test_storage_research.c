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
 *  RS-O  no outbox: research writes never queue a sync operation */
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
    /* PH04-DISC-INT01 C-2: only established equivalences merge (INTERFACE_DELTA.md §3) */
    static const char *const v[][2] = {
        /* named platform: https, www. / m., share tags, fragment, one trailing slash */
        { "https://www.instagram.com/reel/ABC123/?igsh=xyz", "https://instagram.com/reel/ABC123" },
        { "http://instagram.com/reel/ABC123", "https://instagram.com/reel/ABC123" },
        { "HTTPS://WWW.Instagram.COM/reel/ABC123/#comments", "https://instagram.com/reel/ABC123" },
        { "https://m.youtube.com/watch?v=Q1&si=abc", "https://youtube.com/watch?v=Q1" },
        { "https://youtu.be/Q1?si=abc", "https://youtu.be/Q1" },
        /* any host: RFC 3986 + universal campaign tags only */
        { "  https://m.example-news.ir:443/a/b/?utm_source=x&id=7&fbclid=q  ", "https://m.example-news.ir/a/b/?id=7" },
        { "https://example.com/", "https://example.com/" },
        { "https://example.com", "https://example.com/" },
        { "https://example.com/p%c3%a9", "https://example.com/p%C3%A9" },
        { "https://example.com:8080/x", "https://example.com:8080/x" },
        { "https://example.com/\xd8\xb3\xd9\x81\xd8\xb1", "https://example.com/\xd8\xb3\xd9\x81\xd8\xb1" },   /* IRI path kept verbatim */
        { "https://example.com/x?b=2&a=1", "https://example.com/x?b=2&a=1" },                              /* order kept */
        { "https://site.ir/#/post/1", "https://site.ir/#/post/1" },                                        /* hash route kept */
        { "https://site.ir/page#:~:text=hello", "https://site.ir/page" },                                  /* text directive */
        { "https://site.ir/page#", "https://site.ir/page" },
        { "https://example.com/x?si=keep", "https://example.com/x?si=keep" },                              /* si only where established */
        { "http://example.com:443/x", "http://example.com:443/x" },                                        /* other scheme's port kept */
        { "http://example.com:80/x", "http://example.com/x" },
        { "https://m.me/page", "https://m.me/page" },                                                      /* m. kept off-platform */
        { "https://www.example.com/x", "https://www.example.com/x" },                                      /* www. kept off-platform */
        { "https://[2001:DB8::1]:8443/x", "https://[2001:db8::1]:8443/x" },                                /* IPv6 literal */
    };
    /* pairs that must NOT share a key (C-2 false equivalences) */
    static const char *const apart[][2] = {
        { "https://site.ir/#/post/1", "https://site.ir/#/post/2" },
        { "http://example.com/x", "https://example.com/x" },
        { "http://h.ir:443/", "https://h.ir/" },
        { "https://m.me/", "https://me/" },
        { "https://example.com/a/", "https://example.com/a" },
        { "https://example.com/x?si=1", "https://example.com/x?si=2" },
    };
    static const char *const bad[] = { "", "   ", "ftp://example.com/x", "javascript:alert(1)", "https://user:pw@example.com/x",
                                       "https://exa mple.com", "https://", "https:///x", "example.com/x", "https://example.com:8a/x",
                                       "https://[2001:db8::1", "https://[zz::1]/", "https://[]/", NULL };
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
    j = bbf_research_list_json(s, &s2, "research_session", 1, &e);
    CHECK(j && !strcmp(j, "[]"));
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
    j = bbf_research_history_json(s, &s1, "research_session", sess, &e);
    CHECK(stg_contains(j, "\"rev\":1") && stg_contains(j, "\"rev\":2") && stg_contains(j, "\"op\":\"update\"") && stg_contains(j, "\"/title\"")
          && stg_contains(j, FA_TITLE));
    bbf_free(j);
    j = bbf_research_list_json(s, &s1, "research_source", 0, &e);
    CHECK(j && stg_contains(j, dup) && !stg_contains(j, src));
    bbf_free(j);
    j = bbf_research_list_json(s, &s1, "research_source", 1, &e);
    CHECK(j && stg_contains(j, dup) && stg_contains(j, src));
    bbf_free(j);
    j = bbf_research_list_json(s, &s1, "research_finding", 0, &e);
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
    j = bbf_research_list_json(a, &s2, "research_session", 1, &e);
    CHECK(j == NULL && e.code == BBF_E_FORBIDDEN);
    /* this workspace's record id through the other store */
    j = bbf_research_get_json(b, &s2, "research_session", sess, &e);
    CHECK(j == NULL && e.code == BBF_E_NOT_FOUND);
    CHECK(bbf_research_update(b, &s2, "research_session", sess, 1, r.sha256, "{\"title\":\"y\",\"status\":\"open\"}", &out, &e) == BBF_E_NOT_FOUND);
    CHECK(bbf_research_delete(b, &s2, "research_session", sess, 1, r.sha256, &e) == BBF_E_NOT_FOUND);
    j = bbf_research_list_json(b, &s2, "research_session", 1, &e);
    CHECK(j && !strcmp(j, "[]"));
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
        CHECK(bbf_research_list_json(s, &s1, "research_session", 0, &e) == NULL && e.code == BBF_E_STATE);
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
    volatile int *ready, *go;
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
    (*a->ready)++;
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
        volatile int ready = 0, go = 0;
        race_arm a[2];
        bbf_thread *t[2];
        int k, winner = -1, loser = -1;
        memset(a, 0, sizeof a);
        for (k = 0; k < 2; k++) {
            a[k].v = v; a[k].ws = ws; a[k].brand = b1; a[k].ready = &ready; a[k].go = &go;
            /* the same page in two spellings: both derive one key */
            snprintf(a[k].data, sizeof a[k].data,
                     "{\"url\":\"%s://instagram.com/reel/RACE%02d%s\",\"label\":\"arm %d\",\"basis\":\"user_provided\",\"media_type\":\"reel\",\"availability\":\"not_checked\",\"verification\":\"unverified\"}",
                     k ? "http" : "https", round, k ? "/?igsh=x" : "", k);
        }
        t[0] = bbf_thread_start(race_main, &a[0]);
        t[1] = bbf_thread_start(race_main, &a[1]);
        CHECK(t[0] && t[1]);
        if (!t[0] || !t[1]) { if (t[0]) { go = 1; bbf_thread_join(t[0]); } if (t[1]) { go = 1; bbf_thread_join(t[1]); } break; }
        while (ready < 2) bbf_sleep_ms(1);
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
        char *l = bbf_research_list_json(s, &s1, "research_session", 0, &e);
        CHECK(l && stg_contains(l, "under an archived brand"));
        bbf_free(l);
    }
    printf("RS-AB archived brand: research and content writes behave alike (archived_at is not an authority rule)\n");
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
    return CHECK_DONE("test_storage_research");
}
