/* Stub configuration (BB_FETCH_DEPS=OFF, no SQLite target): every storage, settings and storage-extension function
 * (bbf_storage.h, bbf_settings.h, bbf_storage_ext.h v1.1.0) links and reports BBF_E_NOT_IMPLEMENTED, never success;
 * owned results are NULL, out-parameters are cleared. Owner: C-STORAGE. */
#include "bbf/bbf_settings.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_pkgreg.h"
#include "bbf/bbf_storage_sync.h"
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
    {   /* 1.4.0 OD-1/OD-4 bbf_storage_sync.h: every function NOT_IMPLEMENTED, owned NULL, outs cleared */
        bbf_rev_ref rr;
        bbf_pull_stats ps;
        char op2[37], ws2[37], br2[37];
        int fb = 9, n = 9;
        BBF_STRUCT_INIT_HEADER(rr, bbf_rev_ref, 1);
        BBF_STRUCT_INIT_HEADER(ps, bbf_pull_stats, 1);
        rr.rev = 5; rr.sha256[0] = 'a'; ps.applied = 3;
        id[0] = op2[0] = 'x';
        CHECK(NI(bbf_entity_create(NULL, &sc, "brand", NULL, "{}", id, &rr, op2, &e)) && id[0] == 0 && op2[0] == 0 && rr.rev == 0 && rr.sha256[0] == 0);
        rr.rev = 5; op2[0] = 'x';
        CHECK(NI(bbf_entity_update(NULL, &sc, "brand", "x", 1, NULL, "{}", &rr, op2, &e)) && op2[0] == 0 && rr.rev == 0);
        op2[0] = 'x'; CHECK(NI(bbf_entity_delete(NULL, &sc, "brand", "x", 1, NULL, op2, &e)) && op2[0] == 0);
        CHECK(bbf_entity_get_json(NULL, &sc, "brand", "x", &e) == NULL && NI(e.code));
        CHECK(bbf_entity_list_json(NULL, &sc, "brand", 0, &e) == NULL && NI(e.code));
        CHECK(bbf_entity_history_json(NULL, &sc, "brand", "x", &e) == NULL && NI(e.code));
        CHECK(NI(bbf_autosave_save(NULL, &sc, "brand", "x", 1, NULL, "{}", &e)) && NI(bbf_autosave_discard(NULL, &sc, "brand", "x", &e)));
        op2[0] = 'x'; CHECK(NI(bbf_autosave_commit(NULL, &sc, "brand", "x", &rr, op2, &e)) && op2[0] == 0);
        CHECK(bbf_autosave_list_json(NULL, &sc, &e) == NULL && NI(e.code));
        op2[0] = 'x'; CHECK(NI(bbf_workspace_rename(NULL, &sc, 1, "n", &rr, op2, &e)) && op2[0] == 0);
        CHECK(NI(bbf_workspace_set_archived(NULL, 1, &e)));
        op2[0] = 'x'; CHECK(NI(bbf_brand_set_archived(NULL, &sc, 1, &rr, op2, &e)) && op2[0] == 0);
        CHECK(bbf_brand_list_json(NULL, &e) == NULL && NI(e.code));
        CHECK(NI(bbf_selection_set(&c, "a", "b", &e)));
        ws2[0] = br2[0] = 'x';
        CHECK(NI(bbf_selection_restore(&c, ws2, br2, &fb, &e)) && ws2[0] == 0 && br2[0] == 0 && fb == 0);
        CHECK(bbf_sync_state_json(NULL, &e) == NULL && NI(e.code));
        CHECK(NI(bbf_sync_link(NULL, "a", "t", "d", &e)) && NI(bbf_sync_pause(NULL, "r", &e)) && NI(bbf_sync_resume(NULL, "a", &e)));
        CHECK(NI(bbf_sync_account_check(NULL, "a", &e)) && NI(bbf_sync_logout(NULL, &e)));
        CHECK(bbf_sync_push_begin(NULL, &sc, 0, 1, &e) == NULL && NI(e.code));
        st[0] = 'x'; CHECK(NI(bbf_sync_push_result(NULL, &sc, "x", "{}", 0, 0, st, &e)) && st[0] == 0);
        CHECK(NI(bbf_outbox_ack_exact(NULL, &sc, "x", 1, NULL, 0, &e)));
        CHECK(bbf_sync_reconcile_request(NULL, &sc, &e) == NULL && NI(e.code));
        st[0] = 'x'; CHECK(NI(bbf_sync_reconcile_result(NULL, &sc, "x", "{}", st, &e)) && st[0] == 0);
        CHECK(bbf_conflict_list_json(NULL, &sc, 0, &e) == NULL && NI(e.code));
        op2[0] = 'x'; CHECK(NI(bbf_conflict_resolve(NULL, &sc, "x", "take_remote", NULL, &rr, op2, &e)) && op2[0] == 0);
        CHECK(NI(bbf_sync_cache_entity(NULL, "{}", &e)) && NI(bbf_outbox_unblock(NULL, &sc, "x", &e)));
        CHECK(NI(bbf_sync_apply_changes(NULL, "{}", &ps, &e)) && ps.applied == 0);
        ps.cached = 2; CHECK(NI(bbf_sync_apply_snapshot_page(NULL, "{}", &ps, &e)) && ps.cached == 0);
        CHECK(NI(bbf_sync_snapshot_begin(NULL, &e)) && NI(bbf_sync_snapshot_finish(NULL, 1, NULL, &e)));
        CHECK(NI(bbf_sync_quarantine_retry(NULL, &n, &e)) && n == 0);
        CHECK(bbf_sync_quarantine_list_json(NULL, &e) == NULL && NI(e.code));
        n = 9; CHECK(NI(bbf_purge_tombstoned_payloads(NULL, 0, &n, &e)) && n == 0);
        id[0] = 'x'; CHECK(NI(bbf_approval_grant_ref(NULL, &sc, "x", &rr, "me", id, &e)) && id[0] == 0);
        rr.rev = 4; CHECK(NI(bbf_approval_check_ref(NULL, &sc, "x", &rr, &e)) && rr.rev == 0);
        CHECK(sizeof(bbf_rev_ref) == BBF_REV_REF_V1_SIZE && sizeof(((bbf_rev_ref *)0)->sha256) == 65);
    }
    return CHECK_DONE("test_storage_seed");
}
