/* E-QA storage (F03, BB-CORE-006/007/008): workspace lifecycle, brand + workspace isolation, optimistic revisions,
 * transactions, transactional outbox atomicity, persistence across reopen, malformed input.
 * Contract: bbf_storage.h (interface A, implementation C). */
#include "qa.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_platform.h"

static bbf_store_config mkcfg(const char *root, char *b, char *t) {
    bbf_store_config c; memset(&c, 0, sizeof c); c.abi = 1; c.size = (uint32_t)sizeof c;
    c.user_root = root; c.backups_root = b; c.temp_root = t; return c;
}
/* number of elements of a top-level JSON array (strings skipped). QA fix 2026-12-08 (A2 review): v1 counted the key
 * "op_id", which bbf_storage.h does not specify (C emits "op"); element count + op id presence need no key names. */
static int count_ops(const char *json) {
    int n = 0, depth = 0, instr = 0, any = 0; const char *p = json;
    if (!p) return -1;
    for (; *p; p++) {
        if (instr) { if (*p == '\\' && p[1]) p++; else if (*p == '"') instr = 0; continue; }
        if (*p == '"') { instr = 1; if (depth == 1) any = 1; continue; }
        if (*p == '[' || *p == '{') { if (depth == 1 && !any) any = 1; if (depth == 1 && *p == '{') n++; depth++; continue; }
        if (*p == ']' || *p == '}') { depth--; continue; }
    }
    return n;
}

int main(void) {
    bbf_error e; char root[512], bk[600], tmp[600], ws1[37], ws2[37], brA[37], brB[37], cid[37], cidB[37], op[37];
    bbf_store_config cfg; bbf_store *s; bbf_scope scA, scB, forged; int64_t rev = 0, rev2 = 0, rev3 = 0; int st; char *j;
    qa_begin("storage");
    bbf_platform_init(&e);
    if (qa_tmpdir(root, sizeof root, "store") != 0) { qa_fail("STO-00", "temp dir"); return qa_end(); }
    snprintf(bk, sizeof bk, "%s/backups", root); snprintf(tmp, sizeof tmp, "%s/temp", root); qa_mkdir(bk); qa_mkdir(tmp);
    cfg = mkcfg(root, bk, tmp);

    qa_expect("STO-00", bbf_store_open(NULL, "x", &e) == NULL && bbf_tx_begin(NULL, &e) != BBF_OK && bbf_store_schema_version(NULL) <= 0,
              "NULL config/handle safe and never success");
    st = bbf_store_create_workspace(&cfg, "QA workspace \xd9\x8a\xda\xa9", ws1, &e);
    if (!qa_gate("STO-01", st, "bbf_store_create_workspace", "STO-02..STO-22 (scope, revisions, tx, outbox, persistence)")) return qa_end();
    qa_expect("STO-02", bbf_uuid_is_canonical(ws1), "workspace id canonical UUID (%s)", ws1);
    s = bbf_store_open(&cfg, ws1, &e);
    if (!s) { qa_fail("STO-03", "open created workspace -> %s", bbf_status_name(e.code)); return qa_end(); }
    qa_expect("STO-03", bbf_store_schema_version(s) >= 1 && bbf_store_open_report(s) != NULL, "opened; schema_version=%d", bbf_store_schema_version(s));
    qa_expect("STO-04", bbf_brand_create(s, "Brand A", "fa", brA, &e) == BBF_OK && bbf_brand_create(s, "Brand B", "en", brB, &e) == BBF_OK &&
              strcmp(brA, brB) != 0, "two brands created");
    qa_expect("STO-05", bbf_scope_for(s, brA, &scA, &e) == BBF_OK && bbf_scope_for(s, brB, &scB, &e) == BBF_OK &&
              strcmp(scA.workspace_id, ws1) == 0 && strcmp(scA.brand_id, brA) == 0, "scope_for binds workspace + brand");
    {
        bbf_scope x; int r = bbf_scope_for(s, "00000000-0000-4000-8000-000000000000", &x, &e);
        qa_expect("STO-06", r == BBF_E_NOT_FOUND || r == BBF_E_FORBIDDEN, "scope for unknown brand refused (%s)", bbf_status_name(r));
    }
    qa_expect("STO-07", bbf_content_create(s, &scA, "\xd9\x85\xd8\xad\xd8\xaa\xd9\x88\xd8\xa7 A", cid, &rev, &e) == BBF_OK && rev > 0 &&
              bbf_uuid_is_canonical(cid), "content created in brand A, rev=%lld", (long long)rev);
    j = bbf_content_get_json(s, &scA, cid, &e);
    qa_expect("STO-08", j && strstr(j, cid) != NULL, "readable in its own scope (UTF-8 title)"); bbf_free(j);
    j = bbf_content_get_json(s, &scB, cid, &e);
    qa_expect("STO-09", j == NULL && e.code == BBF_E_FORBIDDEN, "same-workspace cross-brand read -> FORBIDDEN (%s)", bbf_status_name(e.code)); bbf_free(j);
    st = bbf_content_update(s, &scB, cid, rev, "{\"title\":\"hijack\"}", &rev2, &e);
    qa_expect("STO-10", st == BBF_E_FORBIDDEN, "cross-brand update -> FORBIDDEN (%s)", bbf_status_name(st));
    st = bbf_content_delete(s, &scB, cid, rev, &e);
    qa_expect("STO-11", st == BBF_E_FORBIDDEN, "cross-brand delete -> FORBIDDEN (%s)", bbf_status_name(st));
    forged = scA; memcpy(forged.workspace_id, "00000000-0000-4000-8000-000000000001", 37);
    j = bbf_content_get_json(s, &forged, cid, &e);
    qa_expect("STO-12", j == NULL && e.code == BBF_E_FORBIDDEN, "forged workspace id in scope -> FORBIDDEN (%s)", bbf_status_name(e.code)); bbf_free(j);

    /* optimistic revisions */
    st = bbf_content_update(s, &scA, cid, rev, "{\"title\":\"v2\"}", &rev2, &e);
    qa_expect("REV-01", st == BBF_OK && rev2 > rev, "update with current base_rev -> new rev %lld", (long long)rev2);
    st = bbf_content_update(s, &scA, cid, rev, "{\"title\":\"stale\"}", &rev3, &e);
    j = bbf_content_get_json(s, &scA, cid, &e);
    qa_expect("REV-02", st == BBF_E_CONFLICT && j && strstr(j, "stale") == NULL, "stale base_rev -> CONFLICT, content unchanged (%s)", bbf_status_name(st)); bbf_free(j);
    st = bbf_content_update(s, &scA, cid, rev2, "{not json", &rev3, &e);
    qa_expect("REV-03", st == BBF_E_FORMAT, "malformed patch -> FORMAT (%s)", bbf_status_name(st));
    st = bbf_content_delete(s, &scA, cid, rev, &e);
    qa_expect("REV-04", st == BBF_E_CONFLICT, "delete with stale rev -> CONFLICT (%s)", bbf_status_name(st));

    /* transactions */
    qa_expect("TX-01", bbf_tx_begin(s, &e) == BBF_OK && bbf_content_create(s, &scA, "rolled back", cidB, &rev3, &e) == BBF_OK &&
              bbf_tx_rollback(s) == BBF_OK, "create inside tx then rollback");
    j = bbf_content_get_json(s, &scA, cidB, &e);
    qa_expect("TX-02", j == NULL && e.code == BBF_E_NOT_FOUND, "rolled-back row absent (%s)", bbf_status_name(e.code)); bbf_free(j);
    qa_expect("TX-03", bbf_tx_begin(s, &e) == BBF_OK && bbf_content_create(s, &scB, "committed B", cidB, &rev3, &e) == BBF_OK &&
              bbf_tx_commit(s, &e) == BBF_OK, "create inside tx then commit");
    j = bbf_content_get_json(s, &scB, cidB, &e); qa_expect("TX-04", j != NULL, "committed row present"); bbf_free(j);
    qa_expect("TX-05", bbf_tx_commit(s, &e) != BBF_OK, "commit without begin refused");

    /* transactional outbox */
    j = bbf_outbox_list_json(s, &scA, &e);
    {
        int before = count_ops(j); bbf_free(j);
        st = bbf_content_update_synced(s, &scA, cid, rev2, "{\"title\":\"v3\"}", "content.update", &rev3, op, &e);
        j = bbf_outbox_list_json(s, &scA, &e);
        qa_expect("OUT-01", st == BBF_OK && rev3 > rev2 && bbf_uuid_is_canonical(op) && j && strstr(j, op) && strstr(j, BBF_OP_PENDING) &&
                  count_ops(j) == before + 1, "update_synced: change + pending outbox op in one step");
        bbf_free(j);
        { char op_lost[37] = "";   /* QA fix 2026-12-08: v1 reused op as the out buffer; a failed call may clear it, and
                                 * strstr(j, "") then matched everything (false OUT-03 FAIL) */
          st = bbf_content_update_synced(s, &scA, cid, rev2, "{\"title\":\"lost\"}", "content.update", &rev, op_lost, &e); }
        j = bbf_outbox_list_json(s, &scA, &e);
        qa_expect("OUT-02", st == BBF_E_CONFLICT && count_ops(j) == before + 1, "conflicting update_synced leaves no outbox op (all or nothing)");
        bbf_free(j);
        j = bbf_outbox_list_json(s, &scB, &e);
        qa_expect("OUT-03", j && op[0] && strstr(j, op) == NULL, "outbox listing is brand-scoped"); bbf_free(j);
        bbf_tx_begin(s, &e);
        bbf_outbox_enqueue(s, &scA, "content", cid, rev3, "content.publish", "{}", op, &e);
        bbf_tx_rollback(s);
        j = bbf_outbox_list_json(s, &scA, &e);
        qa_expect("OUT-04", count_ops(j) == before + 1, "enqueue joins caller tx; rollback discards it"); bbf_free(j);
    }
    bbf_store_close(s);
    /* persistence + second workspace isolation */
    s = bbf_store_open(&cfg, ws1, &e);
    j = s ? bbf_content_get_json(s, &scA, cid, &e) : NULL;
    qa_expect("PER-01", j && strstr(j, "v3") != NULL, "content survives close/reopen"); bbf_free(j);
    j = s ? bbf_outbox_list_json(s, &scA, &e) : NULL;
    qa_expect("PER-02", j && count_ops(j) >= 1, "outbox survives reopen (offline workflow)"); bbf_free(j);
    if (s) {
        int64_t r4 = 0; st = bbf_content_update(s, &scA, cid, rev3, "{\"title\":\"v4\"}", &r4, &e);
        qa_expect("PER-03", st == BBF_OK && r4 > rev3, "revision strictly increasing after reopen");
        bbf_store_close(s);
    }
    qa_expect("WS-01", bbf_store_create_workspace(&cfg, "Second", ws2, &e) == BBF_OK && strcmp(ws1, ws2) != 0, "second workspace");
    s = bbf_store_open(&cfg, ws2, &e);
    j = s ? bbf_content_get_json(s, &scA, cid, &e) : NULL;
    qa_expect("WS-02", s && j == NULL && e.code == BBF_E_FORBIDDEN, "scope of workspace 1 refused by workspace 2 (%s)", bbf_status_name(e.code));
    bbf_free(j); bbf_store_close(s);
    j = bbf_store_list_workspaces_json(&cfg, &e);
    qa_expect("WS-03", j && strstr(j, ws1) && strstr(j, ws2), "list_workspaces contains both"); bbf_free(j);
    s = bbf_store_open(&cfg, "00000000-0000-4000-8000-0000000000ff", &e);
    qa_expect("WS-04", s == NULL && (e.code == BBF_E_NOT_FOUND || e.code == BBF_E_ARG), "opening an unknown workspace fails (%s)", bbf_status_name(e.code));
    bbf_store_close(s);
    s = bbf_store_open(&cfg, "../../etc", &e);
    qa_expect("WS-05", s == NULL, "non-UUID workspace id (path traversal) refused"); bbf_store_close(s);
    return qa_end();
}
