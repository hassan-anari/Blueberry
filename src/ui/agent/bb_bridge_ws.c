/* Agent Capability Bridge: the local-action ledger store over the EXISTING workspace store (owner: PH04-AB-M1).
 * Rows: workspace_setting (k TEXT PRIMARY KEY, v TEXT <= 64 KiB, STRICT) in the workspace's own SQLite WAL database,
 * so the ledger is scoped to exactly one workspace, durable at commit, unique per action id (primary key), and shares
 * the store's transaction (BEGIN IMMEDIATE, nested savepoints) with revision commits: B3 and B4 commit together.
 * No new database, no migration (review: M1_IMPLEMENTATION.md §R1). */
#include "bb_bridge.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include <stdlib.h>
#include <string.h>

static char *ws_get(void *u, const char *key) {
    char *v = bbf_ws_setting_get((bbf_store *)u, key, NULL);
    if (v && !v[0]) { free(v); return NULL; }
    return v;
}
static int ws_set(void *u, const char *key, const char *value) { return bbf_ws_setting_set((bbf_store *)u, key, value, NULL); }
static int ws_begin(void *u) { return bbf_tx_begin((bbf_store *)u, NULL); }
static int ws_commit(void *u) { return bbf_tx_commit((bbf_store *)u, NULL); }
static int ws_rollback(void *u) { return bbf_tx_rollback((bbf_store *)u); }

void bb_br_store_workspace(bb_br_store *out, struct bbf_store *ws) {
    memset(out, 0, sizeof *out);
    out->user = ws;
    out->get = ws_get;
    out->set = ws_set;
    out->begin = ws_begin;
    out->commit = ws_commit;
    out->rollback = ws_rollback;
}
