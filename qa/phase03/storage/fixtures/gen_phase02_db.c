/* E-QA PH03-E04 fixture generator. Built and run ONLY against the accepted Phase 02 baseline
 * main@001b5419ecad1b202c7d56b09a9263e18f31ed44 (public bbf_storage API, schema 4), so the fixture is a database written
 * by the released Phase 02 code, not by the candidate. Usage: gen_phase02_db <empty root dir>
 * Writes <root>/user/... and prints a manifest (ids) on stdout. */
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define OK(x) do { if ((x) != BBF_OK) { fprintf(stderr, "FAIL %s:%d %s: %s\n", __FILE__, __LINE__, #x, e.message); return 1; } } while (0)

int main(int argc, char **argv) {
    bbf_error e;
    bbf_store_config cfg;
    char user[1024], bk[1024], tmp[1024], ws[37], ba[37], bb[37], bc[37];
    char c1[37], c2[37], c3[37], c4[37], a1[37], a2[37], a3[37], ref[37], op[8][37], cf[37];
    bbf_store *s;
    bbf_scope sa, sb;
    bbf_outbox_op o;
    int64_t r = 0, r4 = 0;
    if (argc < 2) return 2;
    memset(&e, 0, sizeof e);
    memset(&o, 0, sizeof o);
    o.abi = 1; o.size = sizeof o;
    bbf_platform_init(NULL);
    snprintf(user, sizeof user, "%s/user", argv[1]);
    snprintf(bk, sizeof bk, "%s/backups", argv[1]);
    snprintf(tmp, sizeof tmp, "%s/temp", argv[1]);
    memset(&cfg, 0, sizeof cfg);
    cfg.abi = 1; cfg.size = sizeof cfg; cfg.user_root = user; cfg.backups_root = bk; cfg.temp_root = tmp;
    OK(bbf_store_create_workspace(&cfg, "Phase 02 fixture \xd9\x85\xd8\xab\xd8\xa7\xd9\x84", ws, &e));
    s = bbf_store_open(&cfg, ws, &e);
    if (!s) { fprintf(stderr, "open: %s\n", e.message); return 1; }
    if (bbf_store_schema_version(s) != 4) { fprintf(stderr, "schema %d\n", bbf_store_schema_version(s)); return 1; }
    OK(bbf_brand_create(s, "Brand A", "fa", ba, &e));
    OK(bbf_brand_create(s, "Brand B", "en", bb, &e));
    OK(bbf_brand_create(s, "Brand C", "en", bc, &e));
    OK(bbf_scope_for(s, ba, &sa, &e));
    OK(bbf_scope_for(s, bb, &sb, &e));
    /* brand A: c1 3 revisions; c2 created then deleted; c3 Persian title; c4 in brand B */
    OK(bbf_content_create(s, &sa, "c1", c1, &r, &e));
    OK(bbf_content_update(s, &sa, c1, r, "{\"title\":\"c1 v2\",\"status\":\"review\"}", &r, &e));
    OK(bbf_content_update(s, &sa, c1, r, "{\"title\":\"c1 v3\",\"status\":\"approved_legacy\"}", &r, &e));
    OK(bbf_approval_grant(s, &sa, c1, r, "owner", a1, &e));                 /* valid approval at rev 3 */
    OK(bbf_content_ref_add(s, &sa, c1, r, "transcript", "t-1", 0, ref, &e));
    OK(bbf_content_create(s, &sa, "c2 doomed", c2, &r, &e));
    OK(bbf_content_delete(s, &sa, c2, r, &e));
    OK(bbf_content_create(s, &sa, "\xd8\xb9\xd9\x86\xd9\x88\xd8\xa7\xd9\x86 c3", c3, &r, &e));
    OK(bbf_content_create(s, &sb, "c4", c4, &r4, &e));
    OK(bbf_approval_grant(s, &sb, c4, r4, "owner", a2, &e));               /* becomes stale */
    OK(bbf_content_update(s, &sb, c4, r4, "{\"title\":\"c4 v2\"}", &r4, &e));
    OK(bbf_approval_grant(s, &sb, c4, r4, "editor", a3, &e));
    OK(bbf_approval_revoke(s, &sb, a3, &e));                                 /* revoked */
    /* Phase 02 (legacy, no revision identity) outbox in several states */
    OK(bbf_content_update_synced(s, &sa, c3, r, "{\"title\":\"c3 synced\"}", "content.update", &r, op[0], &e));   /* pending */
    OK(bbf_outbox_enqueue(s, &sb, "content_item", c4, r4, "content.update", "{\"k\":1}", op[1], &e));
    OK(bbf_outbox_claim(s, &sb, bbf_unix_ms(), &o, &e));
    OK(bbf_outbox_ack(s, &sb, o.op_id, o.entity_rev, "remote-1", &e));     /* succeeded */
    OK(bbf_outbox_enqueue(s, &sb, "thing", "aaaaaaaa-0000-4000-8000-000000000001", 1, "thing.put", "{\"k\":2}", op[2], &e));
    OK(bbf_outbox_claim(s, &sb, bbf_unix_ms(), &o, &e));
    OK(bbf_outbox_fail(s, &sb, o.op_id, BBF_OUTBOX_RETRY, "503", bbf_unix_ms() + 3600000, &e));   /* retry_wait */
    OK(bbf_outbox_enqueue(s, &sb, "thing", "aaaaaaaa-0000-4000-8000-000000000002", 1, "thing.put", "{\"k\":3}", op[3], &e));
    OK(bbf_outbox_claim(s, &sb, bbf_unix_ms(), &o, &e));
    OK(bbf_outbox_fail(s, &sb, o.op_id, BBF_OUTBOX_UNKNOWN, "timeout", 0, &e));                  /* unknown */
    OK(bbf_outbox_enqueue(s, &sb, "thing", "aaaaaaaa-0000-4000-8000-000000000003", 1, "thing.put", "{\"k\":4}", op[4], &e));
    OK(bbf_outbox_claim(s, &sb, bbf_unix_ms(), &o, &e));
    OK(bbf_outbox_conflict(s, &sb, o.op_id, 7, "remote newer", cf, &e));                          /* conflict */
    OK(bbf_outbox_enqueue(s, &sb, "thing", "aaaaaaaa-0000-4000-8000-000000000004", 1, "thing.put", "{\"k\":5}", op[5], &e));
    OK(bbf_outbox_claim(s, &sb, bbf_unix_ms(), &o, &e));
    OK(bbf_outbox_fail(s, &sb, o.op_id, BBF_OUTBOX_FAILED, "400", 0, &e));                     /* failed */
    OK(bbf_outbox_enqueue(s, &sb, "thing", "aaaaaaaa-0000-4000-8000-000000000005", 1, "thing.put", "{\"k\":6}", op[6], &e));
    OK(bbf_outbox_claim(s, &sb, bbf_unix_ms(), &o, &e));
    OK(bbf_outbox_fail(s, &sb, o.op_id, BBF_OUTBOX_BLOCKED, "approval", 0, &e));                  /* blocked */
    OK(bbf_ws_setting_set(s, "qa.fixture", "phase02", &e));
    bbf_store_close(s);
    printf("{\"baseline\":\"001b5419ecad1b202c7d56b09a9263e18f31ed44\",\"workspace\":\"%s\",\"brand_a\":\"%s\",\"brand_b\":\"%s\",\"brand_c\":\"%s\","
           "\"c1\":\"%s\",\"c2\":\"%s\",\"c3\":\"%s\",\"c4\":\"%s\",\"approval_valid\":\"%s\",\"approval_stale\":\"%s\",\"approval_revoked\":\"%s\","
           "\"op_pending\":\"%s\"}\n", ws, ba, bb, bc, c1, c2, c3, c4, a1, a2, a3, op[0]);
    return 0;
}
