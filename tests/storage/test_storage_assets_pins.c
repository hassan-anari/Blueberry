/* TB-006 / C2-C3 external assets and package pins. Synthetic test files only (generated here, no owner media).
 * Assets: fingerprint on register, quick (stat) vs deep (hash) checks, explicit stale/missing/mismatch, checksum-verified
 * relink with append-only history, user files never deleted or modified, brand scope. Pins: exact versions, holder scope,
 * release-once, immutability, GC guard across workspaces that fails closed on an unreadable workspace. */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bbf/bbf_crypto.h"
#include <string.h>

static void test_assets(stg_env *v) {
    bbf_error e;
    char ws[37], a[37], b[37], ca[37], cb[37], id[37], id2[37], st[16], media[BB_STG_PATH_MAX], f1[BB_STG_PATH_MAX], f2[BB_STG_PATH_MAX],
         f3[BB_STG_PATH_MAX], sha[65], *j;
    int64_t rev;
    bbf_store *s;
    bbf_scope sa, sb;
    const char *body = "synthetic clip bytes 0123456789 \xd9\x81\xdb\x8c\xd9\x84\xd9\x85";
    const char *other = "synthetic clip bytes 0123456789 XXXXXXXX";      /* same length, different bytes */

    bb_stg_join(media, sizeof media, v->root, "media \xd9\x81\xd8\xa7\xdb\x8c\xd9\x84");
    bb_stg_mkdirs(media);
    bb_stg_join(f1, sizeof f1, media, "clip one.mp4");
    bb_stg_join(f2, sizeof f2, media, "moved clip \xd8\xaf\xd9\x88.mp4");
    bb_stg_join(f3, sizeof f3, media, "edited.mp4");
    CHECK(stg_write_text(f1, body) == BBF_OK && strlen(other) == strlen(body));
    bbf_sha256_hex(body, strlen(body), sha);

    CHECK(bbf_store_create_workspace(&v->cfg, "assets", ws, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return; }
    CHECK(bbf_brand_create(s, "A", "fa", a, &e) == BBF_OK && bbf_brand_create(s, "B", "fa", b, &e) == BBF_OK);
    stg_scope(s, a, &sa);
    stg_scope(s, b, &sb);
    CHECK(bbf_content_create(s, &sa, "a", ca, &rev, &e) == BBF_OK && bbf_content_create(s, &sb, "b", cb, &rev, &e) == BBF_OK);

    CHECK(bbf_asset_register(s, &sa, ca, "video", f1, id, &e) == BBF_OK);
    CHECK(bbf_asset_register(s, &sa, cb, "video", f1, id2, &e) == BBF_E_FORBIDDEN);        /* content of another brand */
    CHECK(bbf_asset_register(s, &sa, NULL, "Video!", f1, id2, &e) == BBF_E_ARG);
    CHECK(bbf_asset_register(s, &sa, NULL, "video", "no such file.mp4", id2, &e) == BBF_E_NOT_FOUND);
    j = bbf_asset_get_json(s, &sa, id, &e);
    CHECK(stg_contains(j, sha) && stg_contains(j, "\"status\":\"ok\"") && stg_contains(j, "\"event\":\"register\""));
    bbf_free(j);
    CHECK(bbf_asset_get_json(s, &sb, id, &e) == NULL && e.code == BBF_E_NOT_FOUND);
    CHECK(bbf_asset_check(s, &sb, id, 0, st, &e) == BBF_E_NOT_FOUND);
    CHECK(bbf_asset_check(s, &sa, id, 0, st, &e) == BBF_OK && !strcmp(st, "ok"));

    /* size change -> stale (quick); same size, different bytes -> mismatch (deep); quick never softens a mismatch */
    CHECK(stg_write_text(f1, "short") == BBF_OK);
    CHECK(bbf_asset_check(s, &sa, id, 0, st, &e) == BBF_OK && !strcmp(st, "stale"));
    CHECK(stg_write_text(f1, other) == BBF_OK);
    CHECK(bbf_asset_check(s, &sa, id, 1, st, &e) == BBF_OK && !strcmp(st, "mismatch"));
    CHECK(bbf_asset_check(s, &sa, id, 0, st, &e) == BBF_OK && !strcmp(st, "mismatch"));
    CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM asset WHERE status='mismatch'"), 1);
    CHECK(stg_write_text(f1, body) == BBF_OK);                                            /* original bytes back */
    CHECK(bbf_asset_check(s, &sa, id, 1, st, &e) == BBF_OK && !strcmp(st, "ok"));
    CHECK(bbf_asset_check(s, &sa, id, 0, st, &e) == BBF_OK && !strcmp(st, "ok"));         /* re-baselined mtime */

    /* the user moves the file: missing; relink verifies the checksum before accepting */
    CHECK(bb_stg_rename(f1, f2) == BBF_OK);
    CHECK(bbf_asset_check(s, &sa, id, 0, st, &e) == BBF_OK && !strcmp(st, "missing"));
    CHECK(stg_write_text(f3, other) == BBF_OK);
    CHECK(bbf_asset_relink(s, &sa, id, f3, 0, &e) == BBF_E_VERIFY);
    {
        char *p = stg_sql_text(s, "SELECT status FROM asset");
        CHECK(p && !strcmp(p, "missing"));                                              /* refused relink changed nothing */
        bbf_free(p);
    }
    CHECK(bbf_asset_relink(s, &sb, id, f2, 0, &e) == BBF_E_NOT_FOUND);
    CHECK(bbf_asset_relink(s, &sa, id, f2, 0, &e) == BBF_OK);
    CHECK(bbf_asset_check(s, &sa, id, 1, st, &e) == BBF_OK && !strcmp(st, "ok"));
    CHECK(bbf_asset_relink(s, &sa, id, f3, 1, &e) == BBF_OK);                              /* explicit acceptance */
    j = bbf_asset_get_json(s, &sa, id, &e);
    CHECK(stg_contains(j, "\"event\":\"relink\"") && stg_contains(j, "\"event\":\"relink_changed\"") && stg_contains(j, "\"rev\":3"));
    bbf_free(j);
    CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM asset_event"), 7);   /* register, stale, mismatch, ok, missing, relink, relink_changed */
    CHECK((stg_sql_exec(s, "DELETE FROM asset") & 0xff) == SQLITE_CONSTRAINT);
    CHECK((stg_sql_exec(s, "UPDATE asset_event SET status='ok'") & 0xff) == SQLITE_CONSTRAINT);
    {
        char sql[200];
        snprintf(sql, sizeof sql, "UPDATE asset SET brand_id='%s'", b);
        CHECK((stg_sql_exec(s, sql) & 0xff) == SQLITE_CONSTRAINT);
    }
    /* storage never deleted or rewrote a user file */
    CHECK(bb_stg_exists(f2) == 1 && bb_stg_exists(f3) == 1 && bb_stg_exists(f1) == 0);
    {
        char got[65];
        CHECK(bb_stg_sha256_file(f2, got, NULL) == BBF_OK && !strcmp(got, sha));
    }
    bbf_store_close(s);
}

static void test_pins(stg_env *v) {
    bbf_error e;
    char ws[37], ws2[37], a[37], b[37], ca[37], p1[37], p2[37], p3[37], x[37], *j;
    int64_t rev;
    int count = -1;
    bbf_store *s, *s2;
    bbf_scope sa, sb, s2a;

    CHECK(bbf_store_create_workspace(&v->cfg, "pins", ws, &e) == BBF_OK);
    CHECK(bbf_store_create_workspace(&v->cfg, "pins 2", ws2, &e) == BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    s2 = bbf_store_open(&v->cfg, ws2, &e);
    if (!s || !s2) { CHECK(0); return; }
    CHECK(bbf_brand_create(s, "A", "fa", a, &e) == BBF_OK && bbf_brand_create(s, "B", "fa", b, &e) == BBF_OK);
    stg_scope(s, a, &sa);
    stg_scope(s, b, &sb);
    CHECK(bbf_brand_create(s2, "A2", "en", x, &e) == BBF_OK);
    stg_scope(s2, x, &s2a);
    CHECK(bbf_content_create(s, &sa, "uses template", ca, &rev, &e) == BBF_OK);

    CHECK(bbf_pin_add(s, &sa, "content", ca, "bb.subtitle.minimal", "1.2.0", p1, &e) == BBF_OK);
    CHECK(bbf_pin_add(s, &sa, "brand", a, "bb.font.vazirmatn", "33.3.0", p2, &e) == BBF_OK);
    CHECK(bbf_pin_add(s2, &s2a, "workspace", ws2, "bb.subtitle.minimal", "1.2.0", p3, &e) == BBF_OK);
    CHECK(bbf_pin_add(s, &sb, "content", ca, "bb.subtitle.minimal", "1.2.0", x, &e) == BBF_E_FORBIDDEN);   /* other brand's item */
    CHECK(bbf_pin_add(s, &sa, "brand", b, "bb.x", "1.0.0", x, &e) == BBF_E_FORBIDDEN);
    CHECK(bbf_pin_add(s, &sa, "content", ca, "bb.subtitle.minimal", "latest", x, &e) == BBF_E_ARG);         /* exact only */
    CHECK(bbf_pin_add(s, &sa, "content", ca, "BB/Bad", "1.0.0", x, &e) == BBF_E_ARG);
    CHECK(bbf_store_package_referenced(&v->cfg, "bb.subtitle.minimal", "1.2.0", &count, &e) == BBF_OK && count == 2);
    CHECK(bbf_store_package_referenced(&v->cfg, "bb.subtitle.minimal", "1.3.0", &count, &e) == BBF_OK && count == 0);
    j = bbf_pin_list_json(s, &sb, &e);
    CHECK(j && !strcmp(j, "[]"));
    bbf_free(j);

    CHECK(bbf_pin_release(s, &sb, p1, &e) == BBF_E_NOT_FOUND);                             /* scoped */
    CHECK(bbf_pin_release(s, &sa, p1, &e) == BBF_OK);
    CHECK(bbf_pin_release(s, &sa, p1, &e) == BBF_E_NOT_FOUND);
    CHECK(bbf_store_package_referenced(&v->cfg, "bb.subtitle.minimal", "1.2.0", &count, &e) == BBF_OK && count == 1);
    CHECK((stg_sql_exec(s, "UPDATE package_pin SET version='9.9.9'") & 0xff) == SQLITE_CONSTRAINT);
    CHECK((stg_sql_exec(s, "UPDATE package_pin SET released_ms=NULL") & 0xff) == SQLITE_CONSTRAINT);
    CHECK((stg_sql_exec(s, "DELETE FROM package_pin") & 0xff) == SQLITE_CONSTRAINT);
    CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM package_pin WHERE version='1.2.0'"), 1);
    bbf_store_close(s);
    bbf_store_close(s2);

    /* fail closed: one unreadable workspace makes the whole GC answer an error, never "0 references" */
    {
        char dir[BB_STG_PATH_MAX], dbp[BB_STG_PATH_MAX];
        bb_stg_ws_dir(&v->cfg, "00000000-0000-4000-8000-0000000000aa", dir, sizeof dir);
        bb_stg_mkdirs(dir);
        bb_stg_join(dbp, sizeof dbp, dir, BB_STG_DB_NAME);
        stg_write_text(dbp, "corrupt corrupt corrupt corrupt corrupt corrupt corrupt corrupt corrupt corrupt corrupt");
        count = 42;
        CHECK(bbf_store_package_referenced(&v->cfg, "bb.subtitle.minimal", "1.2.0", &count, &e) != BBF_OK && count == 0);
    }
}

int main(void) {
    stg_env v;
    stg_env_init(&v, "assets");
    test_assets(&v);
    stg_rmtree(v.root);
    stg_env_init(&v, "pins");
    CHECK(stg_bind_registry(&v, NULL, 0) == BBF_OK);
    test_pins(&v);
    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_assets_pins");
}
