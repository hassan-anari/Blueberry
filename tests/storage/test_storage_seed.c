/* Stub configuration (BB_FETCH_DEPS=OFF, no SQLite target): every storage, settings and storage-extension function
 * (bbf_storage.h, bbf_settings.h, bbf_storage_ext.h v1.1.0) links and reports BBF_E_NOT_IMPLEMENTED, never success;
 * owned results are NULL, out-parameters are cleared. Owner: C-STORAGE. */
#include "bbf/bbf_settings.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_pkgreg.h"
#include "bbf_check.h"
#include <string.h>

#define NI(x) ((x) == BBF_E_NOT_IMPLEMENTED)
int main(void) {
    bbf_error e;
    bbf_store_config c;
    bbf_scope sc;
    bbf_outbox_op op;
    int64_t rev = -1;
    int count = 7;
    char id[37], st[16];
    BBF_STRUCT_INIT_HEADER(c, bbf_store_config, 1);
    memset(&sc, 0, sizeof sc);
    BBF_STRUCT_INIT_HEADER(op, bbf_outbox_op, 1);
    CHECK(bbf_store_open(&c, "w", &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
    CHECK(bbf_content_update(NULL, NULL, "id", 1, "{}", &rev, &e) == BBF_E_ARG);
    CHECK(bbf_settings_open("u", &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
    CHECK(sizeof(((bbf_scope *)0)->workspace_id) == 37 && sizeof(((bbf_scope *)0)->brand_id) == 37);
    CHECK(BBF_THEME_SYSTEM == 0);            /* default mode System (fallback Dark is the resolver's job) */
    /* bbf_storage_ext.h: the stub never reports success and never returns data */
    CHECK(bbf_store_set_busy_timeout(NULL, 10) == BBF_E_ARG);
    CHECK(bbf_store_tx_depth(NULL) == BBF_E_ARG);
    CHECK(strcmp(bbf_store_id(NULL), "") == 0 && strcmp(bbf_store_db_path(NULL), "") == 0);
    CHECK(bbf_content_list_json(NULL, &sc, 0, &e) == NULL && NI(e.code));
    CHECK(bbf_content_revisions_json(NULL, &sc, "x", &e) == NULL && NI(e.code));
    id[0] = 'x'; CHECK(NI(bbf_approval_grant(NULL, &sc, "x", 1, "me", id, &e)) && id[0] == 0);
    CHECK(NI(bbf_approval_revoke(NULL, &sc, "x", &e)) && NI(bbf_approval_check(NULL, &sc, "x", &e)));
    id[0] = 'x'; CHECK(NI(bbf_content_ref_add(NULL, &sc, "x", 1, "asset", "y", 1, id, &e)) && id[0] == 0);
    CHECK(NI(bbf_outbox_claim(NULL, &sc, 0, &op, &e)));
    CHECK(NI(bbf_outbox_ack(NULL, &sc, "x", 1, "r", &e)) && NI(bbf_outbox_fail(NULL, &sc, "x", BBF_OUTBOX_RETRY, "r", 0, &e)));
    id[0] = 'x'; CHECK(NI(bbf_outbox_conflict(NULL, &sc, "x", 2, "d", id, &e)) && id[0] == 0);
    CHECK(NI(bbf_outbox_reconcile(NULL, &sc, "x", 1, "r", &e)) && bbf_outbox_get_json(NULL, &sc, "x", &e) == NULL && NI(e.code));
    id[0] = 'x'; CHECK(NI(bbf_asset_register(NULL, &sc, NULL, "video", "a.mp4", id, &e)) && id[0] == 0);
    st[0] = 'x'; CHECK(NI(bbf_asset_check(NULL, &sc, "x", 1, st, &e)) && st[0] == 0);
    CHECK(NI(bbf_asset_relink(NULL, &sc, "x", "b.mp4", 0, &e)) && bbf_asset_get_json(NULL, &sc, "x", &e) == NULL && NI(e.code));
    id[0] = 'x'; CHECK(NI(bbf_pin_add(NULL, &sc, "brand", "x", "p", "1.0.0", id, &e)) && id[0] == 0);
    CHECK(NI(bbf_pin_release(NULL, &sc, "x", &e)) && bbf_pin_list_json(NULL, &sc, &e) == NULL && NI(e.code));
    CHECK(NI(bbf_store_package_referenced(&c, "p", "1.0.0", &count, &e)) && count == 0);   /* never "0 references" + OK */
    CHECK(bbf_ws_setting_get(NULL, "k", "d") == NULL && NI(bbf_ws_setting_set(NULL, "k", "v", &e)));
    CHECK(NI(bbf_store_backup(NULL, "b.db", &e)) && NI(bbf_store_restore(&c, "w", "b.db", &e)));
    CHECK(bbf_store_rollback_plan_json(&c, "w", 1, &e) == NULL && NI(e.code) && NI(bbf_store_downgrade(&c, "w", 1, &e)));
    /* bbf_pkgreg.h (DEC-011): fail closed; fenced < 0 means "treat as fenced" */
    {
        bbf_pkgreg_info info;
        bbf_pkgreg_commit_req q;
        int64_t nr = 9, r2 = 9;
        memset(&q, 0, sizeof q);
        q.abi = 1; q.size = (uint32_t)sizeof q;
        CHECK(bbf_pkgreg_open("p", &info, &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED && info.abi == 1 && info.rev == 0);
        CHECK(bbf_pkgreg_get(NULL, &r2, &e) == NULL && r2 == 0 && e.code == BBF_E_NOT_IMPLEMENTED);
        CHECK(bbf_pkgreg_commit(NULL, &q, &nr, &e) == BBF_E_NOT_IMPLEMENTED && nr == 0);
        CHECK(bbf_pkgreg_journal_json(NULL, &e) == NULL && bbf_pkgreg_fences_json(NULL, &e) == NULL);
        CHECK(bbf_pkgreg_fenced(NULL, "a", "1.0.0") < 0);
        CHECK(bbf_pkgreg_backup(NULL, "x", &e) == BBF_E_NOT_IMPLEMENTED && bbf_pkgreg_restore("p", "x", &e) == BBF_E_NOT_IMPLEMENTED);
        CHECK(bbf_pkgreg_bind_storage("p", &e) == BBF_E_NOT_IMPLEMENTED);
        {   /* v1.3.0 (CR-003 §7 C4): membership and verified pins never succeed without the real storage */
            bbf_pkgreg_installed_change m;
            memset(&m, 0, sizeof m);
            m.abi = 1; m.size = (uint32_t)sizeof m; m.mark_valid = 1;
            nr = 9;
            CHECK(bbf_pkgreg_commit_ex(NULL, &q, &m, &nr, &e) == BBF_E_NOT_IMPLEMENTED && nr == 0);
            CHECK(bbf_pkgreg_installed(NULL, "a", "1.0.0") == BBF_E_NOT_IMPLEMENTED);   /* < 0: "not installed" */
            e.code = 0;
            CHECK(bbf_pkgreg_membership_json(NULL, &e) == NULL && e.code == BBF_E_NOT_IMPLEMENTED);
            id[0] = 'x';
            CHECK(NI(bbf_pin_add_verified(NULL, &sc, "brand", "x", "p", "1.0.0", id, &e)) && id[0] == 0);
        }
        bbf_pkgreg_close(NULL);
    }
    return CHECK_DONE("test_storage_seed");
}
