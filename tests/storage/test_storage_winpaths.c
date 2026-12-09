/* Windows file-system conditions for storage (runs on every host; the Windows run is the evidence):
 *  - long Unicode paths: a user root whose UTF-16 length exceeds MAX_PATH (Persian components + spaces): create, open,
 *    content, backup, restore, settings, asset register/check/relink, package registry;
 *  - sharing violation: an asset file opened with no sharing (Windows) -> deep check BBF_E_BUSY, record unchanged;
 *  - disk full during restore staging (platform injection, BBF_FAULT_INJECTION builds) -> BBF_E_DISK_FULL, live DB intact;
 *  - backup integrity: a damaged backup and another workspace's backup are refused (BBF_E_VERIFY), live DB intact.
 * Prints long_path=<n bytes>, sharing_violation=checked|NOT RUN, restore_disk_full=checked|NOT RUN. */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_settings.h"
#include "bbf/bbf_pkgreg.h"
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#endif

static int title_is(bbf_store *s, const bbf_scope *sc, const char *cid, const char *t) {
    bbf_error e;
    char *j = bbf_content_get_json(s, sc, cid, &e);
    int ok = j && stg_contains(j, t);
    bbf_free(j);
    return ok;
}

int main(void) {
    stg_env v;
    bbf_error e;
    bbf_store *s;
    bbf_scope sc;
    char longroot[BB_STG_PATH_MAX], user[BB_STG_PATH_MAX], bk[BB_STG_PATH_MAX], tmpd[BB_STG_PATH_MAX], p[BB_STG_PATH_MAX];
    char ws[37], ws2[37], br[37], cid[37], aid[37], st[16], bkdir[BB_STG_PATH_MAX], b1[BB_STG_PATH_MAX], b2[BB_STG_PATH_MAX];
    bbf_store_config cfg;
    int64_t rev = 0, rev2 = 0;
    int i;
    bbf_platform_init(&e);
    stg_env_init(&v, "winpaths");
    /* build a root of more than 260 UTF-16 units: 6 x "پوشه طولانی نمونه 0N" (17 UTF-16 units + spaces each) under v.root */
    bbf_strlcpy(longroot, v.root, sizeof longroot);
#if defined(_WIN32)
    for (i = 0; i < 12; i++) {            /* > 260 UTF-16 units: the Windows long-path case */
#else
    for (i = 0; i < 4; i++) {             /* the unix SQLite VFS limits a database path to 512 bytes */
#endif
        char seg[96];
        snprintf(seg, sizeof seg, "\xd9\xbe\xd9\x88\xd8\xb4\xd9\x87 \xd8\xb7\xd9\x88\xd9\x84\xd8\xa7\xd9\x86\xdb\x8c \xd9\x86\xd9\x85\xd9\x88\xd9\x86\xd9\x87 %02d", i);
        CHECK(bb_stg_join(longroot, sizeof longroot, longroot, seg) == BBF_OK);
    }
    bb_stg_join(user, sizeof user, longroot, "user data");
    bb_stg_join(bk, sizeof bk, longroot, "backups");
    bb_stg_join(tmpd, sizeof tmpd, longroot, "temp");
    CHECK(bb_stg_mkdirs(user) == BBF_OK && bb_stg_mkdirs(bk) == BBF_OK && bb_stg_mkdirs(tmpd) == BBF_OK);
    printf("long_path=%u bytes (root of the long tree)\n", (unsigned)strlen(longroot));
    BBF_STRUCT_INIT_HEADER(cfg, bbf_store_config, 1);
    cfg.user_root = user; cfg.backups_root = bk; cfg.temp_root = tmpd;

    { int rc = bbf_store_create_workspace(&cfg, "\xd8\xb7\xd9\x88\xd9\x84\xd8\xa7\xd9\x86\xdb\x8c", ws, &e); CHECK(rc == BBF_OK); if (rc) printf("create: %s %s\n", bbf_status_name(rc), e.message); }
    s = bbf_store_open(&cfg, ws, &e);
    CHECK(s != NULL);
    if (!s) { printf("open failed: %s\n", e.message); return CHECK_DONE("test_storage_winpaths"); }
#if defined(_WIN32)
    {
        wchar_t wb[2048];
        int units = MultiByteToWideChar(CP_UTF8, 0, bbf_store_db_path(s), -1, wb, 2048) - 1;
        printf("long_path_db_utf16_units=%d\n", units);
        CHECK(units > 260);
    }
#endif
    CHECK(bbf_brand_create(s, "B", "fa", br, &e) == BBF_OK);
    stg_scope(s, br, &sc);
    CHECK(bbf_content_create(s, &sc, "first", cid, &rev, &e) == BBF_OK);
    bb_stg_join(bkdir, sizeof bkdir, bk, "manual");
    CHECK(bb_stg_mkdirs(bkdir) == BBF_OK);
    bb_stg_join(b1, sizeof b1, bkdir, "\xd9\xbe\xd8\xb4\xd8\xaa\xdb\x8c\xd8\xa8\xd8\xa7\xd9\x86 one.db");
    CHECK(bbf_store_backup(s, b1, &e) == BBF_OK);
    CHECK(bbf_content_update(s, &sc, cid, rev, "{\"title\":\"second\"}", &rev2, &e) == BBF_OK);

    /* asset with a long Unicode path: register, quick + deep check, relink to a long path */
    bb_stg_join(p, sizeof p, longroot, "\xd9\x81\xdb\x8c\xd9\x84\xd9\x85 one.bin");
    CHECK(stg_write_text(p, "media-bytes-1") == BBF_OK);
    {
        int rc = bbf_asset_register(s, &sc, cid, "video", p, aid, &e);
        CHECK(rc == BBF_OK);
        if (rc) printf("long asset register: %s %s\n", bbf_status_name(rc), e.message);
    }
    CHECK(bbf_asset_check(s, &sc, aid, 0, st, &e) == BBF_OK && !strcmp(st, BBF_ASSET_OK));
    CHECK(bbf_asset_check(s, &sc, aid, 1, st, &e) == BBF_OK && !strcmp(st, BBF_ASSET_OK));
    {
        char p2[BB_STG_PATH_MAX];
        bb_stg_join(p2, sizeof p2, longroot, "\xd9\x81\xdb\x8c\xd9\x84\xd9\x85 moved.bin");
        CHECK(stg_write_text(p2, "media-bytes-1") == BBF_OK);
        CHECK(bbf_asset_relink(s, &sc, aid, p2, 0, &e) == BBF_OK);
    }

    /* sharing violation: another handle holds the file with no sharing */
#if defined(_WIN32)
    {
        char p3[BB_STG_PATH_MAX], a3[37];
        wchar_t w[2048] = L"\\\\?\\";
        HANDLE h;
        bb_stg_join(p3, sizeof p3, v.root, "locked.bin");
        CHECK(stg_write_text(p3, "locked-bytes") == BBF_OK && bbf_asset_register(s, &sc, NULL, "image", p3, a3, &e) == BBF_OK);
        MultiByteToWideChar(CP_UTF8, 0, p3, -1, w + 4, 2040);
        h = CreateFileW(w, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        CHECK(h != INVALID_HANDLE_VALUE);
        {
            long long ev = stg_sql_int(s, "SELECT count(*) FROM asset_event");
            int rc = bbf_asset_check(s, &sc, a3, 1, st, &e);
            CHECK(rc == BBF_E_BUSY);
            if (rc != BBF_E_BUSY) printf("sharing violation deep check -> %s (%s)\n", bbf_status_name(rc), e.message);
            CHECK(stg_sql_int(s, "SELECT count(*) FROM asset_event") == ev);
            rc = bbf_asset_relink(s, &sc, aid, p3, 1, &e);
            CHECK(rc == BBF_E_BUSY);
        }
        CloseHandle(h);
        CHECK(bbf_asset_check(s, &sc, a3, 1, st, &e) == BBF_OK && !strcmp(st, BBF_ASSET_OK));
        printf("sharing_violation=checked\n");
    }
#else
    printf("NOT RUN sharing_violation (Windows share modes; POSIX has no mandatory sharing)\n");
#endif

    /* settings and package registry under the long root */
    {
        bbf_settings *set = bbf_settings_open(user, &e);
        char *val;
        CHECK(set != NULL && bbf_settings_set(set, "ui.digits", "persian", &e) == BBF_OK);
        bbf_settings_close(set);
        set = bbf_settings_open(user, &e);
        val = set ? bbf_settings_get(set, "ui.digits", "follow") : NULL;
        CHECK(val && !strcmp(val, "persian"));
        bbf_free(val);
        bbf_settings_close(set);
    }
    {
        char pk[BB_STG_PATH_MAX];
        int64_t nr = 0;
        bbf_pkgreg *r;
        bbf_pkgreg_commit_req q;
        char pb[BB_STG_PATH_MAX];
        memset(&q, 0, sizeof q);
        q.abi = 1; q.size = (uint32_t)sizeof q; q.doc = "{\"packages\":{}}";
        bb_stg_join(pk, sizeof pk, longroot, "packages");
        r = bbf_pkgreg_open(pk, NULL, &e);
        CHECK(r != NULL && bbf_pkgreg_commit(r, &q, &nr, &e) == BBF_OK && nr == 1);
        bb_stg_join(pb, sizeof pb, longroot, "packages-backup.db");
        CHECK(r && bbf_pkgreg_backup(r, pb, &e) == BBF_OK);
        bbf_pkgreg_close(r);
        CHECK(bbf_pkgreg_restore(pk, pb, &e) == BBF_OK);      /* long Persian path: backup, verify, stage, activate */
        r = bbf_pkgreg_open(pk, NULL, &e);
        CHECK(r != NULL);
        bbf_pkgreg_close(r);
        printf("pkgreg_long_path=checked\n");
    }
    bbf_store_close(s);

    /* backup integrity: damaged backup and another workspace's backup are refused; live database unchanged */
    {
        char *raw = NULL;
        size_t n = 0;
        bbf_store *o;
        bbf_scope osc;
        char obr[37], ocid[37];
        int64_t orev;
        CHECK(bb_stg_read_file(b1, &raw, &n, 0) == BBF_OK && n > 8192);
        if (raw && n > 8192) {
            memset(raw + 4096, 0x5a, 2048);                       /* damage page 2 */
            bb_stg_join(b2, sizeof b2, bkdir, "damaged.db");
            CHECK(bb_stg_write_file_atomic(b2, raw, n) == BBF_OK);
            CHECK(bbf_store_restore(&cfg, ws, b2, &e) == BBF_E_VERIFY);
        }
        bbf_free(raw);
        CHECK(bbf_store_create_workspace(&cfg, "other", ws2, &e) == BBF_OK);
        o = bbf_store_open(&cfg, ws2, &e);
        CHECK(o && bbf_brand_create(o, "O", "en", obr, &e) == BBF_OK);
        stg_scope(o, obr, &osc);
        CHECK(o && bbf_content_create(o, &osc, "other", ocid, &orev, &e) == BBF_OK);
        bb_stg_join(b2, sizeof b2, bkdir, "other.db");
        CHECK(o && bbf_store_backup(o, b2, &e) == BBF_OK);
        bbf_store_close(o);
        CHECK(bbf_store_restore(&cfg, ws, b2, &e) == BBF_E_VERIFY);
        s = bbf_store_open(&cfg, ws, &e);
        CHECK(s && title_is(s, &sc, cid, "second"));
        bbf_store_close(s);
    }

    /* disk full while staging a restore (short root: platform writes, where the shared injection applies): refused,
     * live database intact, nothing staged left */
#if defined(BBF_FAULT_INJECTION)
    {
        char ws3[37], br3[37], c3[37], dir[BB_STG_PATH_MAX], b3[BB_STG_PATH_MAX], staged[BB_STG_PATH_MAX + 16];
        bbf_scope sc3;
        int64_t r3 = 0, r4 = 0;
        int rc;
        bbf_store *s3;
        CHECK(bbf_store_create_workspace(&v.cfg, "short", ws3, &e) == BBF_OK);
        s3 = bbf_store_open(&v.cfg, ws3, &e);
        CHECK(s3 && bbf_brand_create(s3, "B", "fa", br3, &e) == BBF_OK);
        stg_scope(s3, br3, &sc3);
        CHECK(s3 && bbf_content_create(s3, &sc3, "short-first", c3, &r3, &e) == BBF_OK);
        bb_stg_join(b3, sizeof b3, v.backups, "short.db");
        CHECK(s3 && bbf_store_backup(s3, b3, &e) == BBF_OK);
        CHECK(s3 && bbf_content_update(s3, &sc3, c3, r3, "{\"title\":\"short-second\"}", &r4, &e) == BBF_OK);
        bbf_store_close(s3);
        bb_stg_ws_dir(&v.cfg, ws3, dir, sizeof dir);
        CHECK(bbf_fault_set(BBF_FAULT_DISK_FULL, dir, 0) == BBF_OK);
        rc = bbf_store_restore(&v.cfg, ws3, b3, &e);
        bbf_fault_clear_all();
        CHECK(rc == BBF_E_DISK_FULL);
        bb_stg_join(staged, sizeof staged, dir, "workspace.db.restoring");
        CHECK(bb_stg_exists(staged) == 0);
        s3 = bbf_store_open(&v.cfg, ws3, &e);
        CHECK(s3 && title_is(s3, &sc3, c3, "short-second"));
        bbf_store_close(s3);
        CHECK(bbf_store_restore(&v.cfg, ws3, b3, &e) == BBF_OK);
        s3 = bbf_store_open(&v.cfg, ws3, &e);
        CHECK(s3 && title_is(s3, &sc3, c3, "short-first"));
        bbf_store_close(s3);
        printf("restore_disk_full=checked\n");
    }
#else
    printf("NOT RUN restore_disk_full (fault injection compiled out in this configuration)\n");
#endif

    /* restore from the long-path backup succeeds */
    CHECK(bbf_store_restore(&cfg, ws, b1, &e) == BBF_OK);
    s = bbf_store_open(&cfg, ws, &e);
    CHECK(s && title_is(s, &sc, cid, "first"));
    bbf_store_close(s);

    stg_rmtree(v.root);
    CHECK(bb_stg_exists(v.root) == 0);
    return CHECK_DONE("test_storage_winpaths");
}
