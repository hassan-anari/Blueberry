/* C-STORAGE Phase 03 persistent sync state (contracts/v1 SPEC §4): link/account separation, push batch construction and
 * exact-ACK result mapping, revision-aware reconcile mapping, typed conflicts and their resolution (merge policy),
 * remote change application with quarantine and durable cursor, snapshot recovery, logout purge and tombstone payload
 * purge. No network activity: the transport (A) sends the bodies built here and hands back result items / pages.
 * New for Phase 03. */
#include "bb_stg_sync_internal.h"
#include "bb_stg_policy.h"
#include "bb_stg_emit.h"    /* BB-SYNC-I01 canonical emission boundary */
#include <stdlib.h>
#include <string.h>

/* policy/merge.v1.json independent_fields (CI: tests/storage/test_storage_sync.c compares this table with the file) */
typedef struct merge_row { const char *kind; const char *const *fields; } merge_row;
static const char *const MF_WS[] = { "/name", NULL };
static const char *const MF_BRAND[] = { "/name", "/locale", NULL };
static const char *const MF_PROFILE[] = { "/summary", "/audience", "/goals", "/voice", "/visual_kit", "/pillars", "/products", "/equipment", "/constraints", NULL };
static const char *const MF_CONTENT[] = { "/title", "/format", "/pillar_id", "/series_id", "/board", "/tags", NULL };
static const char *const MF_PLAN[] = { "/title", "/cadence", NULL };
static const char *const MF_BRIEF[] = { "/topic", "/goal", "/audience", "/references", "/hook", "/format", "/cta", "/target_length_s", NULL };
static const char *const MF_CAL[] = { "/title", "/depends_on", NULL };
static const char *const MF_DOC[] = { "/title", NULL };
static const char *const MF_ASSET[] = { "/display_name", NULL };
static const char *const MF_NONE[] = { NULL };
static const merge_row MERGE[] = { { "workspace", MF_WS }, { "brand", MF_BRAND }, { "brand_profile", MF_PROFILE },
                                   { "content_item", MF_CONTENT }, { "plan", MF_PLAN }, { "brief", MF_BRIEF },
                                   { "calendar_entry", MF_CAL }, { "document", MF_DOC }, { "asset", MF_ASSET },
                                   { "approval", MF_NONE }, { NULL, NULL } };
const char *const *bb_stg_merge_fields(const char *kind) {
    int i;
    for (i = 0; MERGE[i].kind; i++) if (!strcmp(MERGE[i].kind, kind)) return MERGE[i].fields;
    return MF_NONE;
}
static int field_independent(const char *kind, const char *ptr) {
    const char *const *f = bb_stg_merge_fields(kind);
    int i;
    for (i = 0; f[i]; i++) if (!strcmp(f[i], ptr)) return 1;
    return 0;
}

static int is_hex64(const char *s) {
    int i;
    if (!s || strlen(s) != 64) return 0;
    for (i = 0; i < 64; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0;
    return 1;
}
static int is_uuid(const char *s) { return s && bb_stg_valid_id(s) && strcmp(s, "00000000-0000-0000-0000-000000000000"); }

static int need_sync(bbf_store *s, bbf_error *err) {
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if (s->schema < BB_STG_SCHEMA_SYNC) return bbf_err(err, BBF_E_STATE, "storage", "sync storage requires schema 5");
    return BBF_OK;
}
static int need_sync_sc(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    int rc = need_sync(s, err);
    return rc ? rc : bb_stg_check_scope_ws(s, sc, err);
}

typedef struct sync_meta { char link[16], account[37], tenant[37], device[37]; } sync_meta;
static int load_meta(bbf_store *s, sync_meta *m) {
    sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT link_state, account_id, tenant_id, device_id FROM sync_state WHERE workspace_id=?", "s", s->id);
    int ok = 0;
    memset(m, 0, sizeof *m);
    if (st && sqlite3_step(st) == SQLITE_ROW) {
        ok = 1;
        bbf_strlcpy(m->link, bb_stg_col(st, 0), sizeof m->link);
        bbf_strlcpy(m->account, bb_stg_col(st, 1), sizeof m->account);
        bbf_strlcpy(m->tenant, bb_stg_col(st, 2), sizeof m->tenant);
        bbf_strlcpy(m->device, bb_stg_col(st, 3), sizeof m->device);
    }
    sqlite3_finalize(st);
    return ok;
}

/* ---------------------------------------------------------------- acknowledged state of an entity */
int bb_stg_mark_synced(bbf_store *s, const char *kind, const char *id, int64_t rev, const char *sha256, bbf_error *err) {
    int rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE entity_head SET synced_rev=?, synced_sha256=? WHERE kind=? AND id=?"
                                                 " AND (synced_rev IS NULL OR synced_rev < ? OR (synced_rev = ? AND rev = ? AND sha256 = ?))",
                                          "IsssIIIs", rev, sha256, kind, id, rev, rev, rev, sha256));
    return rc ? bb_stg_map(s->db, rc, err, "synced state") : BBF_OK;
}

/* a revision from elsewhere becomes the head (fast-forward, take_remote): the local projection follows */
int bb_stg_entity_adopt(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t rev, int64_t parent_rev,
                        const char *sha256, const char *data_json, int deleted, const char *origin, const char *origin_device,
                        int synced, bbf_error *err) {
    bb_stg_head h;
    bb_stg_rev_in r;
    bb_json *d = NULL;
    int rc = BBF_OK, insert;
    int64_t now = bbf_unix_ms();
    (void)parent_rev;
    bb_stg_head_load(s, kind, id, &h);
    insert = !h.found;
    if (!deleted) {
        d = bb_json_parse(data_json, strlen(data_json), NULL, 0);
        if (!d) { bb_stg_head_free(&h); return bbf_err(err, BBF_E_FORMAT, "storage", "remote data is not JSON"); }
    }
    memset(&r, 0, sizeof r);
    r.kind = kind; r.id = id; r.rev = rev; r.sha256 = sha256; r.origin = origin;
    r.op = deleted ? "delete" : (insert && rev == 1) ? "create" : "update";
    r.workspace_id = sc->workspace_id;
    r.brand_id = !strcmp(kind, "workspace") ? NULL : sc->brand_id;
    r.data = deleted ? NULL : data_json;
    r.deleted = deleted;
    r.origin_device = origin_device;
    r.created_ms = now;
    if (!deleted && h.found && h.data) {
        bb_json *bd = bb_json_parse(h.data, strlen(h.data), NULL, 0);
        char *cf = bd ? bb_stg_changed_fields(bd, d) : NULL;
        r.changed_fields = cf;
        rc = bb_stg_revision_insert(s, &r, err);
        bbf_free(cf);
        bb_json_free(bd);
        r.changed_fields = NULL;
    } else rc = bb_stg_revision_insert(s, &r, err);
    /* Phase 02 projection: workspace/brand/content rows follow the adopted head */
    if (!rc) {
        if (!strcmp(kind, "brand")) {
            if (insert && !deleted)
                rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO brand(id,workspace_id,name,locale,created_ms,updated_ms) VALUES(?,?,?,?,?,?)",
                                                  "ssssII", id, sc->workspace_id, bb_json_get_str(d, "name"), bb_json_get_str(d, "locale"), now, now));
            else if (!deleted) {
                const char *a = bb_json_get_str(d, "archived_at");
                int64_t ams = 0;
                if (a) bb_stg_utc_to_ms(a, &ams);
                rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE brand SET name=?, locale=?, archived_ms=CASE WHEN ?=0 THEN NULL ELSE ? END, rev=rev+1,"
                                                         " updated_ms=? WHERE id=? AND workspace_id=?", "ssIIIss", bb_json_get_str(d, "name"),
                                                  bb_json_get_str(d, "locale"), ams, ams, now, id, sc->workspace_id));
            } else if (!insert)
                rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE brand SET archived_ms=COALESCE(archived_ms,?), rev=rev+1, updated_ms=? WHERE id=? AND workspace_id=?",
                                                  "IIss", now, now, id, sc->workspace_id));
            if (rc) rc = bb_stg_map(s->db, rc, err, "brand projection");
        } else if (!strcmp(kind, "workspace")) {
            if (!deleted) rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE workspace SET name=?, rev=rev+1 WHERE id=?", "ss", bb_json_get_str(d, "name"), id));
            if (rc) rc = bb_stg_map(s->db, rc, err, "workspace projection");
        } else if (!strcmp(kind, "content_item")) {
            const char *ls = d ? bb_json_get_str(d, "legacy_status") : NULL, *stage = d ? bb_json_get_str(d, "stage") : NULL, *status;
            if (stage && !bb_stg_stage_valid(stage)) stage = NULL;
            status = ls ? ls : stage;
            if (insert && !deleted)
                rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO content_item(id,workspace_id,brand_id,title,status,stage,legacy_status,rev,created_ms,updated_ms)"
                                                         " VALUES(?,?,?,?,COALESCE(?,'draft'),COALESCE(?,'draft'),?,1,?,?)", "sssssssII", id,
                                                  sc->workspace_id, sc->brand_id, bb_json_get_str(d, "title"), status, stage, ls, now, now));
            else if (!insert && !deleted)
                rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE content_item SET title=?, status=COALESCE(?,status), stage=COALESCE(?,stage), legacy_status=?,"
                                                         " rev=rev+1, updated_ms=?, deleted_ms=NULL WHERE id=? AND workspace_id=? AND brand_id=?", "ssssIsss",
                                                  bb_json_get_str(d, "title"), status, stage, ls, now, id, sc->workspace_id, sc->brand_id));
            else if (!insert)
                rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE content_item SET rev=rev+1, updated_ms=?, deleted_ms=COALESCE(deleted_ms,?) WHERE id=?"
                                                         " AND workspace_id=? AND brand_id=?", "IIsss", now, now, id, sc->workspace_id, sc->brand_id));
            if (rc) rc = bb_stg_map(s->db, rc, err, "content projection");
            if (!rc && !(insert && deleted)) {
                rc = bb_stg_step_done(bb_stg_prep(s->db,
                    "INSERT INTO content_revision(content_id,rev,parent_rev,workspace_id,brand_id,op,snapshot,created_ms)"
                    " SELECT id, rev, CASE WHEN rev=1 THEN NULL ELSE rev-1 END, workspace_id, brand_id, ?, json_object('id',id,'title',title,"
                    "'status',status,'rev',rev,'created_ms',created_ms,'updated_ms',updated_ms,'deleted_ms',deleted_ms), updated_ms FROM content_item WHERE id=?",
                    "ss", deleted ? "delete" : insert ? "create" : "update", id));
                if (rc) rc = bb_stg_map(s->db, rc, err, "content revision");
            }
        }
    }
    if (!rc && insert && deleted && strcmp(kind, "content_item") && strcmp(kind, "brand")) { /* tombstone of an unknown entity: kept as evidence */ }
    if (!rc && insert && deleted && !strcmp(kind, "content_item")) {
        /* a tombstone for an item never seen here: no content row (nothing to show); the entity head keeps the evidence */
    }
    if (!rc) rc = bb_stg_head_put(s, &r, now, insert, err);
    if (!rc && synced) rc = bb_stg_mark_synced(s, kind, id, rev, sha256, err);
    bb_json_free(d);
    bb_stg_head_free(&h);
    return rc;
}

/* ---------------------------------------------------------------- state, link, account */
char *bb_sync_state_json(bbf_store *s, bbf_error *err) {
    if (need_sync(s, err)) return NULL;
    return bb_stg_query_json(s->db, "SELECT json_object('workspace_id',workspace_id,'link_state',link_state,'account_id',account_id,'tenant_id',tenant_id,"
                                    "'device_id',device_id,'cursor',cursor,'snapshot_state',snapshot_state,'snapshot_watermark',snapshot_watermark,"
                                    "'paused_reason',paused_reason,'outbox',json((SELECT COALESCE(json_group_object(state,n),'{}') FROM (SELECT state, count(*) n FROM pending_operation"
                                    " GROUP BY state))),'quarantined',(SELECT count(*) FROM sync_quarantine WHERE state='quarantined'),"
                                    "'remote_cached',(SELECT count(*) FROM remote_revision)) FROM sync_state WHERE workspace_id=?", "s", s->id);
}

/* the chain of revisions from rev 1 to the head, by parent digest; NULL list when incomplete */
typedef struct chain_rev { int64_t rev; char sha[65], parent_sha[65]; char op[8]; char *changed; } chain_rev;
static int load_chain(bbf_store *s, const char *kind, const char *id, int64_t head_rev, const char *head_sha, chain_rev **out, int *n) {
    chain_rev *c = (chain_rev *)bbf_alloc((size_t)(head_rev > 0 ? head_rev : 1) * sizeof *c);
    int64_t rev = head_rev;
    char sha[65];
    *out = NULL; *n = 0;
    if (!c || head_rev > 100000) { bbf_free(c); return BBF_E_INTERNAL; }
    memset(c, 0, (size_t)head_rev * sizeof *c);
    bbf_strlcpy(sha, head_sha, sizeof sha);
    while (rev >= 1) {
        sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT parent_sha256, op, changed_fields FROM entity_revision WHERE kind=? AND id=? AND rev=? AND sha256=?",
                                       "ssIs", kind, id, rev, sha);
        int found = 0;
        if (st && sqlite3_step(st) == SQLITE_ROW) {
            chain_rev *e = &c[rev - 1];
            found = 1;
            e->rev = rev;
            bbf_strlcpy(e->sha, sha, sizeof e->sha);
            bbf_strlcpy(e->parent_sha, bb_stg_col(st, 0), sizeof e->parent_sha);
            bbf_strlcpy(e->op, bb_stg_col(st, 1), sizeof e->op);
            e->changed = sqlite3_column_type(st, 2) == SQLITE_NULL ? NULL : bbf_strdup(bb_stg_col(st, 2));
            bbf_strlcpy(sha, bb_stg_col(st, 0), sizeof sha);
        }
        sqlite3_finalize(st);
        if (!found || (rev > 1 && !sha[0])) {
            int i;
            for (i = 0; i < head_rev; i++) bbf_free(c[i].changed);
            bbf_free(c);
            return BBF_E_NOT_FOUND;
        }
        rev--;
    }
    *out = c; *n = (int)head_rev;
    return BBF_OK;
}

int bb_sync_link(bbf_store *s, const char *account_id, const char *tenant_id, const char *device_id, bbf_error *err) {
    sync_meta m;
    sqlite3_stmt *st;
    char first_brand[37] = "";
    int rc;
    if ((rc = need_sync(s, err))) return rc;
    if (!is_uuid(account_id) || !is_uuid(tenant_id) || !is_uuid(device_id)) return bbf_err(err, BBF_E_ARG, "storage", "invalid account/tenant/device id");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    load_meta(s, &m);
    if (strcmp(m.link, "local")) {
        rc = (m.account[0] && strcmp(m.account, account_id)) ? bbf_err(err, BBF_E_FORBIDDEN, "storage", "workspace is linked to another account (link as copy)")
                                                             : bbf_err(err, BBF_E_STATE, "storage", "workspace is already linked");
        return bb_stg_wend(s, rc, err);
    }
    st = bb_stg_prep(s->db, "SELECT id FROM brand WHERE workspace_id=? ORDER BY created_ms, id LIMIT 1", "s", s->id);
    if (st && sqlite3_step(st) == SQLITE_ROW) bbf_strlcpy(first_brand, bb_stg_col(st, 0), sizeof first_brand);
    sqlite3_finalize(st);
    st = NULL;   /* a refusal below must not finalize it twice */
    if (!first_brand[0] && s->schema < BB_STG_SCHEMA_SCOPE)   /* schema 6: workspace ops have their own (workspace) scope */
        return bb_stg_wend(s, bbf_err(err, BBF_E_STATE, "storage", "linking needs a brand (outbox rows are brand-scoped)"), err);
    /* BB-SYNC-I01: the canonical emission boundary decides before anything is updated or queued: version-gated members
     * need compatible capability evidence for THIS account/tenant (A-D1/A-D2; replaces the I03 setting gate), and no
     * never-acknowledged entity may reference a local-only one. Local-only entities are then excluded from the queue. */
    if ((rc = bb_stg_emit_link_check(s, account_id, tenant_id, err))) return bb_stg_wend(s, rc, err);
    rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE sync_state SET link_state='linked', account_id=?, tenant_id=?, device_id=?, linked_ms=?, paused_reason=NULL,"
                                             " updated_ms=? WHERE workspace_id=?", "sssIIs", account_id, tenant_id, device_id, bbf_unix_ms(), bbf_unix_ms(), s->id));
    if (rc) rc = bb_stg_map(s->db, rc, err, "link");
    if (!rc) rc = bb_stg_authority_on_link(s, err);   /* PH03-W02-I02 P-01 (bb_stg_policy.c) */
    /* PH07-PUB-INT03: references to local-only publication drafts / exports and unresolved legacy exports are refused by
     * bb_stg_emit_link_check above (registered classes publication_draft / publication_asset / publication_asset_unresolved,
     * bb_stg_emit_classes.c; tokens publication_local_dependency / publication_asset_unresolved). The Publishing product
     * guard stays as a second check (same leading token, never reached when the boundary refused). */
    if (!rc) rc = bb_stg_pub_unresolved_check(s, err);
    /* queue every never-acknowledged live entity: workspace, brands, profiles, then the rest by creation; local-only
     * entities (temp.bb_emit_lo, filled by the boundary) are never queued */
    if (!rc) st = bb_stg_prep(s->db, "SELECT kind, id, brand_id, rev, sha256 FROM entity_head WHERE workspace_id=? AND synced_rev IS NULL AND deleted_ms IS NULL"
                                     " AND NOT EXISTS (SELECT 1 FROM temp.bb_emit_lo l WHERE l.kind=entity_head.kind AND l.id=entity_head.id)"   /* BB-SYNC-I01 */
                                     " ORDER BY CASE kind WHEN 'workspace' THEN 0 WHEN 'brand' THEN 1 WHEN 'brand_profile' THEN 2 ELSE 3 END, created_ms, id", "s", s->id);
    while (!rc && st && sqlite3_step(st) == SQLITE_ROW) {
        char kind[32], id[37], brand[37], sha[65];
        int64_t rev = sqlite3_column_int64(st, 3);
        chain_rev *c = NULL;
        int n = 0, i;
        bbf_scope sc;
        bbf_strlcpy(kind, bb_stg_col(st, 0), sizeof kind);
        bbf_strlcpy(id, bb_stg_col(st, 1), sizeof id);
        bbf_strlcpy(brand, bb_stg_col(st, 2), sizeof brand);
        bbf_strlcpy(sha, bb_stg_col(st, 4), sizeof sha);
        memset(&sc, 0, sizeof sc);
        bbf_strlcpy(sc.workspace_id, s->id, sizeof sc.workspace_id);
        bbf_strlcpy(sc.brand_id, brand[0] ? brand : (s->schema >= BB_STG_SCHEMA_SCOPE ? "" : first_brand), sizeof sc.brand_id);
        if (load_chain(s, kind, id, rev, sha, &c, &n)) { rc = bbf_err(err, BBF_E_STATE, "storage", "%s %s has incomplete revision history: cannot link", kind, id); break; }
        for (i = 0; i < n && !rc; i++) {
            bb_stg_rev_in r;
            int queued = 0;
            sqlite3_stmt *q = bb_stg_prep(s->db, "SELECT count(*) FROM pending_operation WHERE entity=? AND entity_id=? AND entity_rev=? AND op_kind IS NOT NULL"
                                                 " AND sha256 IS ? AND state <> 'failed'", "ssIs", kind, id, c[i].rev, !strcmp(c[i].op, "delete") ? NULL : c[i].sha);
            if (q && sqlite3_step(q) == SQLITE_ROW) queued = sqlite3_column_int(q, 0);
            sqlite3_finalize(q);
            if (queued) continue;   /* already queued with its identity (e.g. a Phase 02 synced update) */
            memset(&r, 0, sizeof r);
            r.kind = kind; r.id = id; r.rev = c[i].rev; r.sha256 = c[i].sha;
            r.op = c[i].rev == 1 ? "create" : "update";
            r.changed_fields = c[i].rev == 1 ? NULL : c[i].changed;
            rc = bb_stg_enqueue_rev(s, &sc, &r, c[i].rev - 1, c[i].rev > 1 ? c[i].parent_sha : NULL, NULL, err);
        }
        for (i = 0; i < n; i++) bbf_free(c[i].changed);
        bbf_free(c);
    }
    sqlite3_finalize(st);
    if (!rc) bbf_crash_point("storage.sync.link.before_commit");
    return bb_stg_wend(s, rc, err);
}

int bb_sync_pause(bbf_store *s, const char *reason, bbf_error *err) {
    int rc;
    if ((rc = need_sync(s, err))) return rc;
    if (reason && strlen(reason) > 64) return bbf_err(err, BBF_E_ARG, "storage", "reason too long");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE sync_state SET link_state='paused', paused_reason=COALESCE(?,'paused'), updated_ms=?"
                                             " WHERE workspace_id=? AND link_state IN ('linked','paused')", "sIs", reason, bbf_unix_ms(), s->id));
    if (rc) rc = bb_stg_map(s->db, rc, err, "pause");
    else if (sqlite3_changes(s->db) != 1) rc = bbf_err(err, BBF_E_STATE, "storage", "workspace is not linked");
    return bb_stg_wend(s, rc, err);
}

int bb_sync_account_check(bbf_store *s, const char *account_id, bbf_error *err) {
    sync_meta m;
    int rc;
    if ((rc = need_sync(s, err))) return rc;
    load_meta(s, &m);
    if (!strcmp(m.link, "local")) return BBF_OK;
    if (!account_id || strcmp(m.account, account_id)) return bbf_err(err, BBF_E_FORBIDDEN, "storage", "workspace is linked to another account: it never syncs for this one");
    return BBF_OK;
}

int bb_sync_resume(bbf_store *s, const char *account_id, bbf_error *err) {
    int rc;
    if ((rc = bb_sync_account_check(s, account_id, err))) return rc;
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE sync_state SET link_state='linked', paused_reason=NULL, updated_ms=? WHERE workspace_id=?"
                                             " AND link_state='paused'", "Is", bbf_unix_ms(), s->id));
    if (rc) rc = bb_stg_map(s->db, rc, err, "resume");
    else if (sqlite3_changes(s->db) != 1) rc = bbf_err(err, BBF_E_STATE, "storage", "workspace is not paused");
    return bb_stg_wend(s, rc, err);
}

int bb_sync_logout(bbf_store *s, bbf_error *err) {
    int rc, purged_q = 0;
    if ((rc = need_sync(s, err))) return rc;
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = bb_stg_exec(s->db, "DELETE FROM remote_revision");
    if (!rc) { rc = bb_stg_exec(s->db, "DELETE FROM sync_quarantine WHERE state='quarantined'"); if (!rc) purged_q = sqlite3_changes(s->db); }
    if (!rc) rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE sync_state SET link_state=CASE WHEN link_state='local' THEN 'local' ELSE 'paused' END,"
                                                      " paused_reason=CASE WHEN link_state='local' THEN NULL ELSE 'logged_out' END,"
                                                      " cursor=CASE WHEN ?>0 THEN NULL ELSE cursor END, updated_ms=? WHERE workspace_id=?",
                                               "iIs", purged_q, bbf_unix_ms(), s->id));
    if (rc) rc = bb_stg_map(s->db, rc, err, "logout");
    rc = bb_stg_wend(s, rc, err);
    /* BB-SYNC-I01 A-D2: the signed-out identity's capability evidence never survives into another session */
    if (!rc) rc = bb_sync_capability_invalidate(s, "signed_out", err);
    return rc;
}

/* ---------------------------------------------------------------- push */
static const char *CLAIM_SYNC_SQL =
    "SELECT o.op_id FROM pending_operation o"
    " WHERE o.workspace_id=?1 AND (o.brand_id=?2 OR o.brand_id IS NULL) AND o.op_kind IS NOT NULL AND (o.state='pending' OR (o.state='retry_wait' AND o.next_attempt_ms<=?3))"
    " AND NOT EXISTS (SELECT 1 FROM pending_operation p WHERE p.entity=o.entity AND p.entity_id=o.entity_id AND p.seq<o.seq"
    "   AND (p.state IN ('pending','retry_wait','in_flight','unknown')"
    "        OR (p.state='blocked' AND p.resolution IS NOT 'obsolete')"
    "        OR (p.state='conflict' AND (NOT EXISTS (SELECT 1 FROM conflict c WHERE c.op_id=p.op_id)"
    "                                    OR EXISTS (SELECT 1 FROM conflict c WHERE c.op_id=p.op_id AND c.resolved_ms IS NULL)))))"
    /* BB-SYNC-I01: an op the canonical emission boundary holds (local_only / version_gated / dependency) is never sent;
     * it stays pending, durable and counted (bb_stg_emit_prepare fills temp.bb_emit_held in this transaction) */
    BB_STG_EMIT_NOT_HELD("o")
    " ORDER BY o.seq LIMIT 1";

char *bb_sync_push_begin(bbf_store *s, const bbf_scope *sc, int64_t now_ms, int max_ops, bbf_error *err) {
    sync_meta m;
    bb_stg_buf b;
    int rc, n = 0;
    if (need_sync_sc(s, sc, err)) return NULL;
    if (max_ops < 1 || max_ops > 500) { bbf_err(err, BBF_E_ARG, "storage", "max_ops must be 1..500 (sync.push_max_ops ceiling)"); return NULL; }
    load_meta(s, &m);
    if (strcmp(m.link, "linked")) { bbf_err(err, BBF_E_STATE, "storage", "workspace is %s: nothing is pushed", m.link[0] ? m.link : "local"); return NULL; }
    if (bb_stg_wbegin(s, err)) return NULL;
    /* BB-SYNC-I01 A-D1: the held set of THIS round, on the capability evidence of THIS session; failure = nothing sent */
    if ((rc = bb_stg_emit_prepare(s, err))) { bb_stg_wend(s, rc, err); return NULL; }
    memset(&b, 0, sizeof b);
    bb_stg_buf_add(&b, "{\"device_id\":"); bb_stg_buf_json_str(&b, m.device);
    bb_stg_buf_add(&b, ",\"workspace_id\":"); bb_stg_buf_json_str(&b, sc->workspace_id);
    bb_stg_buf_add(&b, ",\"brand_id\":"); if (sc->brand_id[0]) bb_stg_buf_json_str(&b, sc->brand_id); else bb_stg_buf_add(&b, "null");
    bb_stg_buf_add(&b, ",\"ops\":[");
    rc = BBF_OK;
    while (n < max_ops && !rc) {
        char op_id[37] = "";
        char *opj;
        sqlite3_stmt *st = bb_stg_prep(s->db, CLAIM_SYNC_SQL, "ssI", sc->workspace_id, BB_STG_SCOPE_BRAND(sc), now_ms);
        if (st && sqlite3_step(st) == SQLITE_ROW) bbf_strlcpy(op_id, bb_stg_col(st, 0), sizeof op_id);
        sqlite3_finalize(st);
        if (!op_id[0]) break;
        opj = bb_stg_query_json(s->db,
            "SELECT json_object('op_id',o.op_id,'seq',o.seq,'idempotency_key',o.idempotency_key,'entity',o.entity,'entity_id',o.entity_id,"
            "'entity_rev',o.entity_rev,'op',o.op_kind,'base_rev',o.base_rev,'base_sha256',o.base_sha256,"
            "'data',CASE WHEN o.op_kind='delete' THEN NULL ELSE json(r.data) END,'sha256',o.sha256,'client_created_at',bb_utc(o.created_ms))"
            " || '' FROM pending_operation o LEFT JOIN entity_revision r ON r.kind=o.entity AND r.id=o.entity_id AND r.rev=o.entity_rev"
            " AND r.sha256=CASE WHEN o.op_kind='delete' THEN '" BB_JCS_NULL_SHA256 "' ELSE o.sha256 END WHERE o.op_id=?", "s", op_id);
        if (opj) {   /* changed_fields only when known (omitted = whole document changed) */
            char *cf = bb_stg_query_json(s->db, "SELECT changed_fields FROM pending_operation WHERE op_id=? AND op_kind='update' AND changed_fields IS NOT NULL", "s", op_id);
            if (cf) {
                char *x = bb_stg_query_json(s->db, "SELECT json_set(?,'$.changed_fields',json(?))", "ss", opj, cf);
                if (x) { bbf_free(opj); opj = x; }
                bbf_free(cf);
            }
        }
        if (!opj || !strstr(opj, "\"data\":") || (strstr(opj, "\"op\":\"delete\"") == NULL && strstr(opj, "\"data\":null"))) {
            bbf_free(opj);
            rc = bbf_err(err, BBF_E_STATE, "storage", "operation %s has no stored revision payload", op_id);
            break;
        }
        rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE pending_operation SET state='in_flight', attempts=attempts+1, updated_ms=? WHERE op_id=?"
                                                 " AND state IN ('pending','retry_wait')", "Is", bbf_unix_ms(), op_id));
        if (rc) rc = bb_stg_map(s->db, rc, err, "claim");
        if (!rc) { if (n++) bb_stg_buf_add(&b, ","); bb_stg_buf_add(&b, opj); }
        bbf_free(opj);
    }
    bb_stg_buf_add(&b, "]}");
    if (!rc && n == 0) rc = bbf_err(err, BBF_E_NOT_FOUND, "storage", "nothing to send");
    if (!rc) bbf_crash_point("storage.sync.push.claimed");
    rc = bb_stg_wend(s, rc, err);   /* in_flight is durable BEFORE the body is returned */
    if (rc) { bbf_free(b.p); return NULL; }
    return bb_stg_buf_take(&b);
}

typedef struct op_row { int found; char state[16], entity[32], entity_id[37], key[192], op_kind[8], sha[65], brand[37]; int has_kind, has_sha; int64_t rev, attempts, seq; } op_row;
static int load_op(bbf_store *s, const bbf_scope *sc, const char *op_id, op_row *o, bbf_error *err) {
    sqlite3_stmt *st;
    memset(o, 0, sizeof *o);
    if (!bb_stg_valid_id(op_id)) return bbf_err(err, BBF_E_ARG, "storage", "invalid op id");
    st = bb_stg_prep(s->db, "SELECT state, entity, entity_id, idempotency_key, op_kind, sha256, entity_rev, attempts, seq, brand_id FROM pending_operation"
                            " WHERE op_id=? AND workspace_id=? AND (brand_id=? OR brand_id IS NULL)", "sss", op_id, sc->workspace_id, BB_STG_SCOPE_BRAND(sc));
    if (st && sqlite3_step(st) == SQLITE_ROW) {
        o->found = 1;
        bbf_strlcpy(o->state, bb_stg_col(st, 0), sizeof o->state);
        bbf_strlcpy(o->entity, bb_stg_col(st, 1), sizeof o->entity);
        bbf_strlcpy(o->entity_id, bb_stg_col(st, 2), sizeof o->entity_id);
        bbf_strlcpy(o->key, bb_stg_col(st, 3), sizeof o->key);
        o->has_kind = sqlite3_column_type(st, 4) != SQLITE_NULL;
        bbf_strlcpy(o->op_kind, bb_stg_col(st, 4), sizeof o->op_kind);
        o->has_sha = sqlite3_column_type(st, 5) != SQLITE_NULL;
        bbf_strlcpy(o->sha, bb_stg_col(st, 5), sizeof o->sha);
        o->rev = sqlite3_column_int64(st, 6);
        o->attempts = sqlite3_column_int64(st, 7);
        o->seq = sqlite3_column_int64(st, 8);
        bbf_strlcpy(o->brand, bb_stg_col(st, 9), sizeof o->brand);
    }
    sqlite3_finalize(st);
    return o->found ? BBF_OK : bbf_err(err, BBF_E_NOT_FOUND, "storage", "operation not found in this scope");
}

static int move_op(bbf_store *s, const char *op_id, const char *from, const char *to, const char *why, int64_t next_ms, bbf_error *err) {
    int rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE pending_operation SET state=?, last_error=?, next_attempt_ms=?, updated_ms=? WHERE op_id=? AND state=?",
                                          "ssIIss", to, why, next_ms, bbf_unix_ms(), op_id, from));
    if (rc) return bb_stg_map(s->db, rc, err, "outbox state");
    return sqlite3_changes(s->db) == 1 ? BBF_OK : bbf_err(err, BBF_E_STATE, "storage", "operation is no longer %s", from);
}

/* validated server Entity (reader profile) for caching / applying; 0 when unprocessable (reason set) */
typedef struct remote_ent {
    const char *kind, *id, *ws, *brand, *sha, *device;
    int64_t rev, parent_rev;
    int deleted, has_parent;
    char *data;   /* owned verbatim text of data; NULL for tombstone */
} remote_ent;
static int read_entity(const char *text, const bb_json *e, remote_ent *r, const char **reason) {
    const bb_json *data, *del, *br, *pr, *dev;
    char sha[65];
    memset(r, 0, sizeof *r);
    *reason = "invalid";
    if (!e || e->t != BB_JOBJ) return 0;
    r->kind = bb_json_get_str(e, "kind");
    r->id = bb_json_get_str(e, "id");
    r->ws = bb_json_get_str(e, "workspace_id");
    r->sha = bb_json_get_str(e, "sha256");
    br = bb_json_get(e, "brand_id");
    pr = bb_json_get(e, "parent_rev");
    data = bb_json_get(e, "data");
    del = bb_json_get(e, "deleted_at");
    dev = bb_json_get(e, "origin_device_id");
    if (!r->kind) return 0;
    if (!bb_stg_kind_valid(r->kind)) { *reason = "unknown_kind"; return 0; }   /* closed enum: quarantine (compat.v1) */
    if (!is_uuid(r->id) || !is_uuid(r->ws) || !is_hex64(r->sha) || !bb_json_get_int(e, "rev", &r->rev) || r->rev < 1 || !br || !pr || !data || !del
        || !bb_json_is(e, "created_at", BB_JSTR) || !bb_json_is(e, "updated_at", BB_JSTR)) return 0;
    if (br->t == BB_JNULL) r->brand = NULL; else if (br->t == BB_JSTR && is_uuid(br->s)) r->brand = br->s; else return 0;
    if ((!strcmp(r->kind, "workspace")) != (r->brand == NULL)) return 0;
    if (pr->t == BB_JNULL) { if (r->rev != 1) return 0; }
    else if (!bb_json_get_int(e, "parent_rev", &r->parent_rev) || r->parent_rev != r->rev - 1) return 0;
    r->has_parent = pr->t != BB_JNULL;
    if (del->t != BB_JNULL && del->t != BB_JSTR) return 0;
    r->deleted = del->t == BB_JSTR;
    if (r->deleted != (data->t == BB_JNULL)) return 0;
    if (!r->deleted && data->t != BB_JOBJ) return 0;
    if (dev && dev->t == BB_JSTR && is_uuid(dev->s)) r->device = dev->s;
    if (r->deleted) bbf_strlcpy(sha, BB_JCS_NULL_SHA256, sizeof sha);
    else {
        char *c = bb_json_canonical(data);
        if (!c) return 0;
        bbf_sha256_hex(c, strlen(c), sha);
        bbf_free(c);
    }
    if (strcmp(sha, r->sha)) { *reason = "digest_mismatch"; return 0; }
    if (!r->deleted) {
        if (bb_stg_validate_data(r->kind, r->id, NULL, data, "*", NULL)) { *reason = "invalid_data"; return 0; }
        if (!strcmp(r->kind, "brand_profile") && strcmp(r->id, r->brand ? r->brand : "")) { *reason = "invalid_data"; return 0; }
        if (!strcmp(r->kind, "brand") && strcmp(r->id, r->brand ? r->brand : "")) { *reason = "invalid"; return 0; }
        r->data = (char *)bbf_alloc(data->len + 1);
        if (!r->data) return 0;
        memcpy(r->data, text + data->off, data->len);
        r->data[data->len] = 0;
    } else if (!strcmp(r->kind, "brand") && strcmp(r->id, r->brand ? r->brand : "")) return 0;
    *reason = NULL;
    return 1;
}

static int cache_remote(bbf_store *s, const remote_ent *r, const char *source, bbf_error *err) {
    int rc = bb_stg_step_done(bb_stg_prep(s->db,
        "INSERT INTO remote_revision(kind,id,rev,sha256,parent_rev,workspace_id,brand_id,deleted,data,origin_device_id,source,received_ms)"
        " VALUES(?,?,?,?,CASE WHEN ?>1 THEN ?-1 ELSE NULL END,?,?,?,json(?),?,?,?) ON CONFLICT(kind,id,rev,sha256) DO NOTHING",
        "ssIsIIssisssI", r->kind, r->id, r->rev, r->sha, r->rev, r->rev, r->ws, r->brand, r->deleted, r->data, r->device, source, bbf_unix_ms()));
    return rc ? bb_stg_map(s->db, rc, err, "remote cache") : BBF_OK;
}

static int64_t backoff(int64_t now, int64_t attempts) {
    int64_t d = 1000;
    while (attempts-- > 1 && d < 300000) d *= 2;
    return now + (d > 300000 ? 300000 : d);
}

static int record_conflict(bbf_store *s, const char *op_id, const char *reason, int64_t rrev, const char *rsha, int rdel_known, int rdel,
                           const char *merge, char out_id[37], bbf_error *err) {
    char cid[37];
    int rc;
    if (bb_stg_uuid(cid)) return bbf_err(err, BBF_E_INTERNAL, "storage", "no OS randomness for ids");
    rc = bb_stg_step_done(bb_stg_prep(s->db,
        "INSERT INTO conflict(id,op_id,workspace_id,brand_id,entity,entity_id,local_rev,remote_rev,detail,created_ms,reason,remote_sha256,remote_deleted,merge)"
        " SELECT ?, op_id, workspace_id, brand_id, entity, entity_id, entity_rev, NULLIF(?,0), ?, ?, ?, ?, CASE WHEN ?=1 THEN ? ELSE NULL END, json(?)"
        " FROM pending_operation WHERE op_id=?", "sIsIssiiss", cid, rrev, reason, bbf_unix_ms(), reason, rsha, rdel_known, rdel, merge, op_id));
    if (rc) return bb_stg_map(s->db, rc, err, "record conflict");
    if (out_id) bbf_strlcpy(out_id, cid, 37);
    return BBF_OK;
}

int bb_sync_push_result(bbf_store *s, const bbf_scope *sc, const char *op_id, const char *result_json, int64_t now_ms, int64_t retry_at_ms,
                        char out_state[16], bbf_error *err) {
    op_row o;
    bb_json *j = NULL;
    const char *status = NULL, *rid;
    const char *to = "unknown", *why = "unprocessable push result: outcome unknown, reconcile";
    int rc;
    if (out_state) out_state[0] = 0;
    if ((rc = need_sync_sc(s, sc, err))) return rc;
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = load_op(s, sc, op_id, &o, err);
    if (!rc && strcmp(o.state, "in_flight")) rc = bbf_err(err, BBF_E_STATE, "storage", "operation is %s, not in_flight", o.state);
    if (!rc && !o.has_kind) rc = bbf_err(err, BBF_E_STATE, "storage", "legacy operation without revision identity");
    if (rc) return bb_stg_wend(s, rc, err);
    if (result_json) j = bb_json_parse(result_json, strlen(result_json), NULL, 0);
    rid = bb_json_get_str(j, "op_id");
    if (j && rid && !strcmp(rid, op_id)) status = bb_json_get_str(j, "status");
    if (status && !strcmp(status, "accepted")) {
        int64_t arev = 0, seq = 0;
        const bb_json *ash = bb_json_get(j, "acked_sha256");
        int is_del = !strcmp(o.op_kind, "delete");
        int ok = bb_json_get_int(j, "acked_rev", &arev) && bb_json_get_int(j, "server_seq", &seq) && seq >= 1 && ash && bb_json_is(j, "duplicate", BB_JTRUE);
        if (ok) ok = arev == o.rev && (is_del ? ash->t == BB_JNULL : (ash->t == BB_JSTR && o.has_sha && !strcmp(ash->s, o.sha)));
        if (ok) {
            rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE pending_operation SET state='succeeded', acked_rev=entity_rev, acked_sha256=sha256, server_seq=?,"
                                                     " last_error=NULL, updated_ms=? WHERE op_id=? AND state='in_flight'", "IIs", seq, bbf_unix_ms(), op_id));
            if (rc) rc = bb_stg_map(s->db, rc, err, "exact ack");
            if (!rc) rc = bb_stg_mark_synced(s, o.entity, o.entity_id, o.rev, is_del ? BB_JCS_NULL_SHA256 : o.sha, err);
            to = NULL;
            if (!rc && out_state) bbf_strlcpy(out_state, "succeeded", 16);
        } else why = "acknowledgement does not match the operation's revision and digest: outcome unknown, reconcile";
    } else if (status && !strcmp(status, "conflict")) {
        const char *reason = bb_json_get_str(j, "reason");
        const bb_json *head = bb_json_get(j, "server_head"), *merge = bb_json_get(j, "merge");
        remote_ent re;
        const char *rr;
        int head_ok = head && head->t == BB_JNULL;
        memset(&re, 0, sizeof re);
        /* the server head must be this op's entity in this workspace and pass the reader profile + digest check */
        if (head && head->t == BB_JOBJ) head_ok = read_entity(result_json, head, &re, &rr) && !strcmp(re.kind, o.entity) && !strcmp(re.id, o.entity_id)
                                                  && !strcmp(re.ws, s->id);
        if (reason && head_ok && merge && (merge->t == BB_JNULL || merge->t == BB_JOBJ)) {
            char *mtxt = NULL;
            /* extensible enum (compat.v1): an unknown reason is a generic conflict for the user, never an overwrite */
            if (strcmp(reason, "stale_base") && strcmp(reason, "deleted") && strcmp(reason, "already_exists")) reason = "unknown";
            if (merge->t == BB_JOBJ) {
                mtxt = (char *)bbf_alloc(merge->len + 1);
                if (mtxt) { memcpy(mtxt, result_json + merge->off, merge->len); mtxt[merge->len] = 0; }
            }
            if (re.kind) rc = cache_remote(s, &re, "conflict", err);
            if (!rc) rc = move_op(s, op_id, "in_flight", "conflict", reason, 0, err);
            if (!rc) rc = record_conflict(s, op_id, reason, re.kind ? re.rev : 0, re.kind ? re.sha : NULL, re.kind ? 1 : 0, re.deleted, mtxt, NULL, err);
            bbf_free(mtxt);
            to = NULL;
            if (!rc && out_state) bbf_strlcpy(out_state, "conflict", 16);
        }
        bbf_free(re.data);
    } else if (status && !strcmp(status, "rejected")) {
        const bb_json *p = bb_json_get(j, "problem");
        const char *code = bb_json_get_str(p, "code");
        if (p && p->t == BB_JOBJ && code) {
            char why2[128];
            snprintf(why2, sizeof why2, "rejected: %.100s", code);
            rc = move_op(s, op_id, "in_flight", "failed", why2, 0, err);
            to = NULL;
            if (!rc && out_state) bbf_strlcpy(out_state, "failed", 16);
        }
    } else if (status && !strcmp(status, "blocked")) {
        const char *reason = bb_json_get_str(j, "reason");
        const bb_json *by = bb_json_get(j, "blocked_by");
        if (reason && by && (by->t == BB_JNULL || (by->t == BB_JSTR && is_uuid(by->s)))) {
            char why2[128];
            snprintf(why2, sizeof why2, "blocked: %.64s", reason);   /* unknown reason (extensible): keep blocked */
            rc = move_op(s, op_id, "in_flight", "blocked", why2, 0, err);
            if (!rc && s->schema >= BB_STG_SCHEMA_SCOPE)   /* a blocked result is never applied (SPEC §4.2): no effect, proven */
                rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE pending_operation SET effect='no_effect' WHERE op_id=?", "s", op_id)) ? BBF_E_DB : BBF_OK;
            to = NULL;
            if (!rc && out_state) bbf_strlcpy(out_state, "blocked", 16);
        }
    } else if (status && !strcmp(status, "retry")) {
        const bb_json *p = bb_json_get(j, "problem");
        if (p && p->t == BB_JOBJ) {
            rc = move_op(s, op_id, "in_flight", "retry_wait", "retry: no effect", retry_at_ms > 0 ? retry_at_ms : backoff(now_ms, o.attempts), err);
            to = NULL;
            if (!rc && out_state) bbf_strlcpy(out_state, "retry_wait", 16);
        }
    }
    if (!rc && to) {
        rc = move_op(s, op_id, "in_flight", "unknown", why, 0, err);
        if (!rc && out_state) bbf_strlcpy(out_state, "unknown", 16);
    }
    bb_json_free(j);
    rc = bb_stg_wend(s, rc, err);
    if (rc && out_state) out_state[0] = 0;   /* F-INT-01: the state names a committed transition only */
    return rc;
}

/* ---------------------------------------------------------------- reconcile */
char *bb_sync_reconcile_request(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    sync_meta m;
    if (need_sync_sc(s, sc, err)) return NULL;
    load_meta(s, &m);
    if (!m.device[0]) { bbf_err(err, BBF_E_STATE, "storage", "workspace is not linked"); return NULL; }
    return bb_stg_query_json(s->db,
        "SELECT json_object('workspace_id',?1,'device_id',?3,'ops',json((SELECT COALESCE(json_group_array(json_object('idempotency_key',idempotency_key,"
        "'op_id',op_id,'entity',entity,'entity_id',entity_id,'entity_rev',entity_rev,'op',op_kind,'sha256',sha256)),'[]') FROM (SELECT * FROM pending_operation"
        " WHERE workspace_id=?1 AND (brand_id=?2 OR brand_id IS NULL) AND state='unknown' AND op_kind IS NOT NULL ORDER BY seq))),"
        "'legacy_op_ids',json((SELECT COALESCE(json_group_array(op_id),'[]') FROM (SELECT op_id FROM pending_operation WHERE workspace_id=?1 AND brand_id=?2"
        " AND state='unknown' AND op_kind IS NULL ORDER BY seq))))", "sss", sc->workspace_id, BB_STG_SCOPE_BRAND(sc), m.device);
}

int bb_sync_reconcile_result(bbf_store *s, const bbf_scope *sc, const char *op_id, const char *result_json, char out_state[16], bbf_error *err) {
    op_row o;
    bb_json *j = NULL;
    const char *state, *evidence, *key, *rid;
    const bb_json *head;
    int64_t hrev = 0;
    const char *hsha = NULL;
    int hdel = 0, head_ok = 0, rc, is_del;
    if (out_state) out_state[0] = 0;
    if ((rc = need_sync_sc(s, sc, err))) return rc;
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = load_op(s, sc, op_id, &o, err);
    if (!rc && strcmp(o.state, "unknown")) rc = bbf_err(err, BBF_E_STATE, "storage", "only unknown operations are reconciled (is %s)", o.state);
    if (!rc && !o.has_kind) rc = bbf_err(err, BBF_E_STATE, "storage", "legacy operation without revision identity: cannot be reconciled by revision");
    if (rc) return bb_stg_wend(s, rc, err);
    is_del = !strcmp(o.op_kind, "delete");
    if (result_json) j = bb_json_parse(result_json, strlen(result_json), NULL, 0);
    key = bb_json_get_str(j, "idempotency_key");
    rid = bb_json_get_str(j, "op_id");
    state = bb_json_get_str(j, "state");
    evidence = bb_json_get_str(j, "evidence");
    head = bb_json_get(j, "server_head");
    if (!j || !key || !rid || strcmp(key, o.key) || strcmp(rid, op_id) || !state || !evidence || !head) {
        bb_json_free(j);
        /* malformed: no decision; the op stays unknown and is asked about again */
        rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE pending_operation SET reconcile_state='malformed', reconcile_ms=? WHERE op_id=?", "Is", bbf_unix_ms(), op_id));
        if (!rc && out_state) bbf_strlcpy(out_state, "unknown", 16);
        rc = bb_stg_wend(s, rc ? bb_stg_map(s->db, rc, err, "reconcile") : BBF_OK, err);
        if (rc && out_state) out_state[0] = 0;   /* F-INT-01 */
        return rc;
    }
    if (head->t == BB_JOBJ) {
        const bb_json *dl = bb_json_get(head, "deleted");
        hsha = bb_json_get_str(head, "sha256");
        head_ok = bb_json_get_int(head, "rev", &hrev) && hrev >= 1 && is_hex64(hsha) && dl && (dl->t == BB_JTRUE || dl->t == BB_JFALSE);
        hdel = dl && dl->t == BB_JTRUE;
    }
    /* extensible enums: an unknown evidence value is "none"; an unknown state is "indeterminate" (never resend) */
    if (strcmp(evidence, "idempotency_record") && strcmp(evidence, "revision_history")) evidence = "none";
    if (strcmp(state, "applied") && strcmp(state, "superseded") && strcmp(state, "not_applied") && strcmp(state, "in_progress")) state = "indeterminate";
    if (!strcmp(state, "applied")) {
        int64_t arev = 0, seq = 0;
        const bb_json *ash = bb_json_get(j, "acked_sha256");
        int ok = strcmp(evidence, "none") && bb_json_get_int(j, "acked_rev", &arev) && bb_json_get_int(j, "server_seq", &seq) && seq >= 1 && ash
                 && arev == o.rev && (is_del ? ash->t == BB_JNULL : (ash->t == BB_JSTR && o.has_sha && !strcmp(ash->s, o.sha)));
        if (ok) {
            rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE pending_operation SET state='succeeded', acked_rev=entity_rev, acked_sha256=sha256, server_seq=?,"
                                                     " reconcile_state='applied', reconcile_ms=?, last_error='reconciled: applied', updated_ms=? WHERE op_id=? AND state='unknown'",
                                              "IIIs", seq, bbf_unix_ms(), bbf_unix_ms(), op_id));
            if (rc) rc = bb_stg_map(s->db, rc, err, "reconcile applied");
            if (!rc) rc = bb_stg_mark_synced(s, o.entity, o.entity_id, o.rev, is_del ? BB_JCS_NULL_SHA256 : o.sha, err);
            if (!rc && out_state) bbf_strlcpy(out_state, "succeeded", 16);
            bb_json_free(j);
            return bb_stg_wend(s, rc, err);
        }
        state = "indeterminate";   /* an "applied" that is not the exact revision is contradictory: never ack, never resend */
    }
    if (!strcmp(state, "not_applied")) {
        if (!strcmp(evidence, "revision_history") && (head->t == BB_JNULL || (head_ok && hrev < o.rev))) {
            rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE pending_operation SET state='pending', reconcile_state='not_applied', reconcile_ms=?,"
                                                     " last_error='reconciled: proven not applied (same key)', updated_ms=? WHERE op_id=? AND state='unknown'",
                                              "IIs", bbf_unix_ms(), bbf_unix_ms(), op_id));
            if (!rc && s->schema >= BB_STG_SCHEMA_SCOPE)
                rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE pending_operation SET effect='no_effect' WHERE op_id=?", "s", op_id));
            if (rc) rc = bb_stg_map(s->db, rc, err, "reconcile not_applied");
            if (!rc && out_state) bbf_strlcpy(out_state, "pending", 16);
            bb_json_free(j);
            return bb_stg_wend(s, rc, err);
        }
        state = "indeterminate";   /* missing or contradictory evidence is never "not applied" */
    }
    if (!strcmp(state, "in_progress")) {
        rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE pending_operation SET reconcile_state='in_progress', reconcile_ms=? WHERE op_id=? AND state='unknown'",
                                          "Is", bbf_unix_ms(), op_id));
        if (rc) rc = bb_stg_map(s->db, rc, err, "reconcile in_progress");
        if (!rc && out_state) bbf_strlcpy(out_state, "unknown", 16);
        bb_json_free(j);
        return bb_stg_wend(s, rc, err);
    }
    /* superseded / indeterminate -> conflict, never resent */
    {
        const bb_json *se = bb_json_get(j, "same_effect");
        int same = !strcmp(state, "superseded") && se && se->t == BB_JTRUE && head_ok;
        char cid[37] = "";
        rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE pending_operation SET state='conflict', reconcile_state=?, reconcile_ms=?, last_error=?, updated_ms=?"
                                                 " WHERE op_id=? AND state='unknown'", "sIsIs", state, bbf_unix_ms(), state, bbf_unix_ms(), op_id));
        if (rc) rc = bb_stg_map(s->db, rc, err, "reconcile conflict");
        if (!rc) rc = record_conflict(s, op_id, state, head_ok ? hrev : 0, head_ok ? hsha : NULL, head_ok, hdel, NULL, cid, err);
        if (!rc && same) {
            /* the competing revision at entity_rev has this op's digest (or both are tombstones): adopt it, resolve, never resend */
            rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE conflict SET resolved_ms=?, resolution='same_effect' WHERE id=?", "Is", bbf_unix_ms(), cid));
            if (!rc) rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE pending_operation SET state='failed', resolution='same_effect',"
                                                              " last_error='resolved: same effect by another operation', updated_ms=? WHERE op_id=? AND state='conflict'",
                                                       "Is", bbf_unix_ms(), op_id));
            if (rc) rc = bb_stg_map(s->db, rc, err, "same effect");
            if (!rc) rc = bb_stg_mark_synced(s, o.entity, o.entity_id, o.rev, is_del ? BB_JCS_NULL_SHA256 : o.sha, err);
            if (!rc && out_state) bbf_strlcpy(out_state, "failed", 16);
        } else if (!rc && out_state) bbf_strlcpy(out_state, "conflict", 16);
    }
    bb_json_free(j);
    rc = bb_stg_wend(s, rc, err);
    if (rc && out_state) out_state[0] = 0;   /* F-INT-01: the state names a committed transition only */
    return rc;
}

/* ---------------------------------------------------------------- conflicts */
char *bb_conflict_list_json(bbf_store *s, const bbf_scope *sc, int include_resolved, bbf_error *err) {
    if (need_sync_sc(s, sc, err)) return NULL;
    return bb_stg_query_json(s->db, "SELECT COALESCE(json_group_array(json_object('id',c.id,'op',c.op_id,'entity',c.entity,'entity_id',c.entity_id,"
                                    "'local_rev',c.local_rev,'local_sha256',o.sha256,'remote_rev',c.remote_rev,'remote_sha256',c.remote_sha256,"
                                    "'remote_deleted',CASE WHEN c.remote_deleted IS NULL THEN NULL WHEN c.remote_deleted=1 THEN json('true') ELSE json('false') END,"
                                    "'reason',c.reason,'merge',json(c.merge),'resolution',c.resolution,'resolved_ms',c.resolved_ms,'created_ms',c.created_ms)),'[]')"
                                    " FROM (SELECT * FROM conflict WHERE workspace_id=? AND (brand_id=? OR brand_id IS NULL) AND (?=1 OR resolved_ms IS NULL) ORDER BY created_ms, id) c"
                                    " JOIN pending_operation o ON o.op_id=c.op_id", "ssi", sc->workspace_id, BB_STG_SCOPE_BRAND(sc), include_resolved ? 1 : 0);
}

/* fields changed between two documents (top-level pointers) as an owned array of strings */
static int changed_set(const bb_json *a, const bb_json *b, char ***out, int *n) {
    char *t = bb_stg_changed_fields(a, b);
    bb_json *j = t ? bb_json_parse(t, strlen(t), NULL, 0) : NULL;
    size_t i;
    *out = NULL; *n = 0;
    bbf_free(t);
    if (!j) return BBF_E_INTERNAL;
    *out = (char **)bbf_alloc((j->n ? j->n : 1) * sizeof(char *));
    if (!*out) { bb_json_free(j); return BBF_E_INTERNAL; }
    for (i = 0; i < j->n; i++) (*out)[i] = bbf_strdup(j->v[i]->s);
    *n = (int)j->n;
    bb_json_free(j);
    return BBF_OK;
}
static void free_set(char **v, int n) { int i; for (i = 0; i < n; i++) bbf_free(v[i]); bbf_free(v); }
static int in_set(char **v, int n, const char *x) { int i; for (i = 0; i < n; i++) if (!strcmp(v[i], x)) return 1; return 0; }

/* policy/merge.v1.json: local and remote changed-field sets (vs the same base) disjoint, all independent, no tombstones;
 * merged must equal remote with the local changes applied */
int bb_stg_merge_check(const char *kind, const char *base, const char *local, const char *remote, const char *merged, bbf_error *err) {
    bb_json *b = NULL, *l = NULL, *r = NULL, *m = NULL;
    char **lc = NULL, **rcs = NULL;
    int nl = 0, nr = 0, i, rc = BBF_OK;
    if (!base || !local || !remote || !merged) return bbf_err(err, BBF_E_STATE, "storage", "merge needs the base, local, remote and merged documents (never for tombstones)");
    b = bb_json_parse(base, strlen(base), NULL, 0); l = bb_json_parse(local, strlen(local), NULL, 0);
    r = bb_json_parse(remote, strlen(remote), NULL, 0); m = bb_json_parse(merged, strlen(merged), NULL, 0);
    if (!b || !l || !r || !m || m->t != BB_JOBJ) { rc = bbf_err(err, BBF_E_FORMAT, "storage", "merge documents must be JSON objects"); goto out; }
    if (changed_set(b, l, &lc, &nl) || changed_set(b, r, &rcs, &nr)) { rc = bbf_err(err, BBF_E_INTERNAL, "storage", "out of memory"); goto out; }
    for (i = 0; i < nl && !rc; i++) {
        if (in_set(rcs, nr, lc[i])) rc = bbf_err(err, BBF_E_CONFLICT, "storage", "merge refused: %s changed on both sides", lc[i]);
        else if (!field_independent(kind, lc[i])) rc = bbf_err(err, BBF_E_CONFLICT, "storage", "merge refused: %s is not an independent field", lc[i]);
    }
    for (i = 0; i < nr && !rc; i++) if (!field_independent(kind, rcs[i])) rc = bbf_err(err, BBF_E_CONFLICT, "storage", "merge refused: %s is not an independent field", rcs[i]);
    if (!rc) {   /* merged = remote + local changes, member by member */
        size_t k;
        for (k = 0; k < m->n && !rc; k++) {
            char ptr[300];
            const bb_json *want;
            snprintf(ptr, sizeof ptr, "/%s", m->keys[k]);
            want = in_set(lc, nl, ptr) ? bb_json_get(l, m->keys[k]) : bb_json_get(r, m->keys[k]);
            if (!want || !bb_json_equal(want, m->v[k])) rc = bbf_err(err, BBF_E_CONFLICT, "storage", "merge refused: merged %s is not the policy result", ptr);
        }
        for (k = 0; k < r->n && !rc; k++) {
            char ptr[300];
            snprintf(ptr, sizeof ptr, "/%s", r->keys[k]);
            if (!bb_json_get(m, r->keys[k]) && !(in_set(lc, nl, ptr) && !bb_json_get(l, r->keys[k]))) rc = bbf_err(err, BBF_E_CONFLICT, "storage", "merge refused: %s missing", ptr);
        }
        for (k = 0; k < l->n && !rc; k++) {
            char ptr[300];
            snprintf(ptr, sizeof ptr, "/%s", l->keys[k]);
            if (in_set(lc, nl, ptr) && !bb_json_get(m, l->keys[k])) rc = bbf_err(err, BBF_E_CONFLICT, "storage", "merge refused: local %s missing", ptr);
        }
    }
out:
    free_set(lc, nl); free_set(rcs, nr);
    bb_json_free(b); bb_json_free(l); bb_json_free(r); bb_json_free(m);
    return rc;
}

static char *rev_data(bbf_store *s, const char *table, const char *kind, const char *id, int64_t rev, const char *sha) {
    char sql[200];
    snprintf(sql, sizeof sql, "SELECT data FROM %s WHERE kind=? AND id=? AND rev=? AND sha256=? AND data IS NOT NULL", table);   /* constant tables */
    return bb_stg_query_json(s->db, sql, "ssIs", kind, id, rev, sha);
}

int bb_conflict_resolve(bbf_store *s, const bbf_scope *sc, const char *conflict_id, const char *resolution, const char *data_json, bb_rev_ref *out,
                        char out_op_id[37], bbf_error *err) {
    sqlite3_stmt *st;
    char op_id[37] = "", entity[32] = "", eid[37] = "", rsha[65] = "", base_sha[65] = "", op_sha[65] = "", op_kind[8] = "", ostate[16] = "";
    int64_t rrev = 0, base_rev = 0, op_rev = 0, resolved = 0;
    int rdel = 0, found = 0, rc, has_remote = 0;
    char *remote = NULL, *merge = NULL;
    bb_stg_head h;
    if (out_op_id) out_op_id[0] = 0;
    if ((rc = need_sync_sc(s, sc, err))) return rc;
    if ((rc = bb_stg_authz(s, "write", err))) return rc;   /* PH03-W02-I02 P-01 */
    if (!bb_stg_valid_id(conflict_id) || !resolution) return bbf_err(err, BBF_E_ARG, "storage", "invalid conflict resolution");
    if (strcmp(resolution, "take_remote") && strcmp(resolution, "keep_local") && strcmp(resolution, "merged"))
        return bbf_err(err, BBF_E_ARG, "storage", "resolution must be take_remote, keep_local or merged");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    memset(&h, 0, sizeof h);
    st = bb_stg_prep(s->db, "SELECT c.op_id, c.entity, c.entity_id, c.remote_rev, c.remote_sha256, COALESCE(c.remote_deleted,0), COALESCE(c.resolved_ms,0), c.merge,"
                            " o.base_rev, o.base_sha256, o.sha256, o.op_kind, o.entity_rev, o.state FROM conflict c JOIN pending_operation o ON o.op_id=c.op_id"
                            " WHERE c.id=? AND c.workspace_id=? AND (c.brand_id=? OR c.brand_id IS NULL)", "sss", conflict_id, sc->workspace_id, BB_STG_SCOPE_BRAND(sc));
    if (st && sqlite3_step(st) == SQLITE_ROW) {
        found = 1;
        bbf_strlcpy(op_id, bb_stg_col(st, 0), sizeof op_id);
        bbf_strlcpy(entity, bb_stg_col(st, 1), sizeof entity);
        bbf_strlcpy(eid, bb_stg_col(st, 2), sizeof eid);
        has_remote = sqlite3_column_type(st, 3) != SQLITE_NULL && sqlite3_column_type(st, 4) != SQLITE_NULL;
        rrev = sqlite3_column_int64(st, 3);
        bbf_strlcpy(rsha, bb_stg_col(st, 4), sizeof rsha);
        rdel = sqlite3_column_int(st, 5);
        resolved = sqlite3_column_int64(st, 6);
        merge = sqlite3_column_type(st, 7) == SQLITE_NULL ? NULL : bbf_strdup(bb_stg_col(st, 7));
        base_rev = sqlite3_column_int64(st, 8);
        bbf_strlcpy(base_sha, bb_stg_col(st, 9), sizeof base_sha);
        bbf_strlcpy(op_sha, bb_stg_col(st, 10), sizeof op_sha);
        bbf_strlcpy(op_kind, bb_stg_col(st, 11), sizeof op_kind);
        op_rev = sqlite3_column_int64(st, 12);
        bbf_strlcpy(ostate, bb_stg_col(st, 13), sizeof ostate);
    }
    sqlite3_finalize(st);
    if (!found) rc = bbf_err(err, BBF_E_NOT_FOUND, "storage", "conflict not found in this scope");
    else if (resolved) rc = bbf_err(err, BBF_E_STATE, "storage", "conflict already resolved");
    else if (strcmp(ostate, "conflict")) rc = bbf_err(err, BBF_E_STATE, "storage", "operation is %s, not conflict", ostate);
    else if (!has_remote) rc = bbf_err(err, BBF_E_STATE, "storage", "the server head is unknown: fetch the entity and cache it first");
    if (!rc && !rdel) {
        remote = rev_data(s, "remote_revision", entity, eid, rrev, rsha);
        if (!remote) remote = rev_data(s, "entity_revision", entity, eid, rrev, rsha);
        if (!remote) rc = bbf_err(err, BBF_E_STATE, "storage", "the server head document is not cached: fetch the entity and cache it first");
    }
    if (!rc) { bb_stg_head_load(s, entity, eid, &h); rc = bb_stg_head_scope(&h, entity, sc, err); }
    if (!rc && s->schema >= BB_STG_SCHEMA_SCOPE) {
        /* F-1: later local ops of the entity are made obsolete by the resolution only when they are PROVEN never sent or
         * without effect; one that may have reached the server must be reconciled first (never guessed obsolete) */
        sqlite3_stmt *u = bb_stg_prep(s->db, "SELECT op_id, state, effect FROM pending_operation WHERE entity=? AND entity_id=? AND op_kind IS NOT NULL"
                                             " AND seq>(SELECT seq FROM pending_operation WHERE op_id=?) AND state NOT IN ('succeeded','failed')"
                                             " AND resolution IS NOT 'obsolete' AND NOT (state IN ('pending','blocked') AND effect IN ('unsent','no_effect'))"
                                             " ORDER BY seq LIMIT 1", "sss", entity, eid, op_id);
        if (u && sqlite3_step(u) == SQLITE_ROW)
            rc = bbf_err(err, BBF_E_STATE, "storage", "later operation %s is %s with %s effect: reconcile it before resolving", bb_stg_col(u, 0),
                         bb_stg_col(u, 1), bb_stg_col(u, 2));
        sqlite3_finalize(u);
    }
    if (!rc && !strcmp(resolution, "keep_local") && rdel)
        rc = bbf_err(err, BBF_E_STATE, "storage", "deleted on the server: a tombstone is never resurrected (create a new item instead)");
    if (!rc && !strcmp(resolution, "merged")) {
        char *bdoc = base_rev > 0 ? rev_data(s, "entity_revision", entity, eid, base_rev, base_sha) : NULL;
        char *ldoc = rev_data(s, "entity_revision", entity, eid, op_rev, op_sha);
        if (rdel || !strcmp(op_kind, "delete")) rc = bbf_err(err, BBF_E_STATE, "storage", "never merged: a side is a tombstone");
        else if (!data_json) rc = bbf_err(err, BBF_E_ARG, "storage", "merged needs the MergeProposal.merged_data document");
        else rc = bb_stg_merge_check(entity, bdoc, ldoc, remote, data_json, err);
        if (!rc && merge) {   /* the server's proposal digest, when present, must be this document's */
            bb_json *mj = bb_json_parse(merge, strlen(merge), NULL, 0);
            const char *msha = bb_json_get_str(mj, "merged_sha256");
            char dsha[65];
            if (msha && (bb_jcs_sha256(data_json, dsha) || strcmp(dsha, msha))) rc = bbf_err(err, BBF_E_VERIFY, "storage", "merged data does not match merged_sha256");
            bb_json_free(mj);
        }
        bbf_free(bdoc); bbf_free(ldoc);
    }
    if (!rc) {
        /* local work being replaced: the head data (keep_local default) before adopting the server head */
        char *mine = (!strcmp(resolution, "keep_local") && !data_json && h.data) ? bbf_strdup(h.data) : NULL;
        int mine_deleted = !strcmp(resolution, "keep_local") && !data_json && h.deleted;
        rc = bb_stg_entity_adopt(s, sc, entity, eid, rrev, rrev - 1, rsha, remote, rdel, "remote", NULL, 1, err);
        if (!rc && strcmp(resolution, "take_remote")) {
            const char *doc = !strcmp(resolution, "merged") ? data_json : (data_json ? data_json : mine);
            bbf_strlcpy(s->rebase_of, op_id, sizeof s->rebase_of);   /* F-2: the new op is a replacement: op-id key, audit link */
            s->stage_via = "resolve";   /* PH03-W02-I02: a resolution chooses between two valid revisions (bb_stg_policy.c) */
            if (!strcmp(entity, "content_item")) {   /* R01 B-1: the local sides' stages (the conflicting op's revision, the local head) */
                char *ldoc = op_rev > 0 && strcmp(op_kind, "delete") ? rev_data(s, "entity_revision", entity, eid, op_rev, op_sha) : NULL;
                char *a = ldoc ? bb_stg_query_json(s->db, "SELECT json_extract(?1,'$.stage')", "s", ldoc) : NULL;
                char *b = h.data ? bb_stg_query_json(s->db, "SELECT json_extract(?1,'$.stage')", "s", h.data) : NULL;
                if (a) bbf_strlcpy(s->resolve_sides[0], a, sizeof s->resolve_sides[0]);
                if (b) bbf_strlcpy(s->resolve_sides[1], b, sizeof s->resolve_sides[1]);
                bbf_free(a); bbf_free(b); bbf_free(ldoc);
            }
            if (mine_deleted) rc = bb_stg_entity_write(s, sc, entity, eid, "delete", NULL, rrev, rsha, "local", 1, 1, out, out_op_id, err);
            else rc = bb_stg_entity_write(s, sc, entity, eid, "update", doc, rrev, rsha, !strcmp(resolution, "merged") ? "merge" : "local", 1, 1, out, out_op_id, err);
            s->stage_via = NULL;
            s->resolve_sides[0][0] = s->resolve_sides[1][0] = 0;
        } else if (!rc && out) { out->rev = rrev; bbf_strlcpy(out->sha256, rsha, sizeof out->sha256); }
        s->rebase_of[0] = 0;
        bbf_free(mine);
    }
    if (!rc && s->schema >= BB_STG_SCHEMA_SCOPE) {
        /* later local ops carried revisions the resolution replaced: obsoleted_by_resolution, proven unsent/no-effect only
         * (also enforced by trigger); identity and evidence kept. Schema >= 7 (O-OD2 amendment, state-machines.v1 outbox_op
         * since_phase 3): pending|blocked -> failed. Schema 6 keeps the interim form: -> blocked with resolution='obsolete'. */
        rc = bb_stg_step_done(bb_stg_prep(s->db, s->schema >= BB_STG_SCHEMA_OBSOLETE_FAILED
                                                 ? "UPDATE pending_operation SET state='failed', resolution='obsolete', last_error=?, updated_ms=?"
                                                 " WHERE entity=? AND entity_id=? AND seq>(SELECT seq FROM pending_operation WHERE op_id=?)"
                                                 " AND state IN ('pending','blocked') AND effect IN ('unsent','no_effect') AND resolution IS NOT 'obsolete'"
                                                 " AND op_id IS NOT ? AND op_kind IS NOT NULL"
                                                 : "UPDATE pending_operation SET state='blocked', resolution='obsolete', last_error=?, updated_ms=?"
                                                 " WHERE entity=? AND entity_id=? AND seq>(SELECT seq FROM pending_operation WHERE op_id=?)"
                                                 " AND state IN ('pending','blocked') AND effect IN ('unsent','no_effect') AND resolution IS NOT 'obsolete'"
                                                 " AND op_id IS NOT ? AND op_kind IS NOT NULL", "sIssss", BB_STG_OBSOLETE_REASON,
                                          bbf_unix_ms(), entity, eid, op_id, out_op_id && out_op_id[0] ? out_op_id : NULL));
        if (rc) rc = bb_stg_map(s->db, rc, err, "obsolete ops");
    } else if (!rc) {   /* schema 5 (unchanged m0005 behaviour) */
        rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE pending_operation SET state='blocked', resolution='obsolete', last_error=?, updated_ms=?"
                                                 " WHERE entity=? AND entity_id=? AND seq>(SELECT seq FROM pending_operation WHERE op_id=?) AND state='pending'"
                                                 " AND op_id IS NOT ? AND op_kind IS NOT NULL", "sIssss", "obsolete: replaced by conflict resolution",
                                          bbf_unix_ms(), entity, eid, op_id, out_op_id && out_op_id[0] ? out_op_id : NULL));
        if (rc) rc = bb_stg_map(s->db, rc, err, "obsolete ops");
    }
    if (!rc) rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE conflict SET resolved_ms=?, resolution=?, resolved_by_op=? WHERE id=?", "Isss",
                                               bbf_unix_ms(), !strcmp(resolution, "merged") ? "merged" : resolution, out_op_id && out_op_id[0] ? out_op_id : NULL, conflict_id));
    if (!rc) rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE pending_operation SET state='failed', resolution=?, last_error='resolved_by_new_revision', updated_ms=?"
                                                      " WHERE op_id=? AND state='conflict'", "sIs", resolution, bbf_unix_ms(), op_id));
    if (rc > 0) rc = bb_stg_map(s->db, rc, err, "resolve");
    if (!rc) bbf_crash_point("storage.sync.resolve.before_commit");
    bbf_free(remote); bbf_free(merge); bb_stg_head_free(&h);
    rc = bb_stg_wend(s, rc, err);
    if (rc && out_op_id) out_op_id[0] = 0;
    return rc;
}

int bb_outbox_ack_exact(bbf_store *s, const bbf_scope *sc, const char *op_id, int64_t acked_rev, const char *acked_sha256, int64_t server_seq,
                        bbf_error *err) {
    op_row o;
    int rc, is_del;
    if ((rc = need_sync_sc(s, sc, err))) return rc;
    if (acked_rev < 1 || server_seq < 0) return bbf_err(err, BBF_E_ARG, "storage", "invalid acknowledgement");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = load_op(s, sc, op_id, &o, err);
    if (!rc && !o.has_kind) rc = bbf_err(err, BBF_E_STATE, "storage", "legacy operation: acknowledged through bbf_outbox_ack");
    is_del = !rc && !strcmp(o.op_kind, "delete");
    if (!rc && !is_del && !acked_sha256) rc = bbf_err(err, BBF_E_ARG, "storage", "acked_sha256 is required for a revision with data");
    if (!rc && is_del && acked_sha256 && strcmp(acked_sha256, BB_JCS_NULL_SHA256))
        rc = bbf_err(err, BBF_E_CONFLICT, "storage", "a tombstone is acknowledged with a null digest");
    if (!rc && acked_sha256 && (strlen(acked_sha256) != 64 || strspn(acked_sha256, "0123456789abcdef") != 64))
        rc = bbf_err(err, BBF_E_ARG, "storage", "acked_sha256 must be 64 lowercase hex digits");
    if (!rc && (acked_rev != o.rev || (!is_del && strcmp(acked_sha256, o.sha))))
        rc = bbf_err(err, BBF_E_CONFLICT, "storage", "acknowledgement does not match the operation (rev %lld): not acknowledged", (long long)o.rev);
    if (!rc && !strcmp(o.state, "succeeded")) return bb_stg_wend(s, BBF_OK, err);   /* the same exact ACK again: idempotent */
    if (!rc && strcmp(o.state, "in_flight") && strcmp(o.state, "unknown"))
        rc = bbf_err(err, BBF_E_STATE, "storage", "cannot acknowledge an operation in state %s", o.state);
    if (!rc) {
        rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE pending_operation SET state='succeeded', acked_rev=entity_rev, acked_sha256=sha256,"
                                                 " server_seq=NULLIF(?,0), last_error=NULL, updated_ms=? WHERE op_id=? AND state IN ('in_flight','unknown')",
                                          "IIs", server_seq, bbf_unix_ms(), op_id));
        if (rc) rc = bb_stg_map(s->db, rc, err, "exact ack");
        else if (sqlite3_changes(s->db) != 1) rc = bbf_err(err, BBF_E_STATE, "storage", "operation changed state");
    }
    if (!rc) rc = bb_stg_mark_synced(s, o.entity, o.entity_id, o.rev, is_del ? BB_JCS_NULL_SHA256 : o.sha, err);
    return bb_stg_wend(s, rc, err);
}

int bb_outbox_unblock(bbf_store *s, const bbf_scope *sc, const char *op_id, bbf_error *err) {
    op_row o;
    int rc = bb_stg_check_scope_ws(s, sc, err);
    if (rc) return rc;
    if (!s || s->schema < 2) return bbf_err(err, BBF_E_STATE, "storage", "outbox requires schema 2");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    if (s->schema >= BB_STG_SCHEMA_SYNC) {
        rc = load_op(s, sc, op_id, &o, err);
        if (!rc && strcmp(o.state, "blocked")) rc = bbf_err(err, BBF_E_STATE, "storage", "operation is %s, not blocked", o.state);
        if (!rc) {
            sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT resolution IS 'obsolete' FROM pending_operation WHERE op_id=?", "s", op_id);
            if (st && sqlite3_step(st) == SQLITE_ROW && sqlite3_column_int(st, 0)) rc = bbf_err(err, BBF_E_STATE, "storage", "obsolete operation (its revision was replaced)");
            sqlite3_finalize(st);
        }
        if (!rc) rc = move_op(s, op_id, "blocked", "pending", "unblocked", 0, err);
    } else {
        rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE pending_operation SET state='pending', last_error='unblocked', updated_ms=? WHERE op_id=?"
                                                 " AND workspace_id=? AND brand_id=? AND state='blocked'", "Isss", bbf_unix_ms(), op_id, sc->workspace_id, sc->brand_id));
        if (rc) rc = bb_stg_map(s->db, rc, err, "unblock");
        else if (sqlite3_changes(s->db) != 1) rc = bbf_err(err, BBF_E_STATE, "storage", "operation is not blocked in this scope");
    }
    return bb_stg_wend(s, rc, err);
}

/* ---------------------------------------------------------------- pull */
static int quarantine(bbf_store *s, const char *source, const char *text, const bb_json *item, const char *reason, const char *detail,
                      const char *cursor, bbf_error *err) {
    char id[37];
    const char *kind = bb_json_get_str(item, "kind"), *eid = bb_json_get_str(item, "id");
    int64_t rev = 0;
    int has_rev = bb_json_get_int(item, "rev", &rev);
    char *payload;
    int rc;
    if (item->len > 1048576) return bbf_err(err, BBF_E_ARG, "storage", "change item too large to quarantine");
    if (bb_stg_uuid(id)) return bbf_err(err, BBF_E_INTERNAL, "storage", "no OS randomness for ids");
    payload = (char *)bbf_alloc(item->len + 1);
    if (!payload) return bbf_err(err, BBF_E_INTERNAL, "storage", "out of memory");
    memcpy(payload, text + item->off, item->len);
    payload[item->len] = 0;
    rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT INTO sync_quarantine(id,workspace_id,source,kind,entity_id,rev,reason,detail,payload,cursor,received_ms)"
                                             " VALUES(?,?,?,substr(?,1,64),substr(?,1,64),CASE WHEN ?=1 THEN ? ELSE NULL END,?,substr(?,1,512),?,?,?)",
                                      "sssssiIssssI", id, s->id, source, kind, eid, has_rev, rev, reason, detail, payload, cursor, bbf_unix_ms()));
    bbf_free(payload);
    return rc ? bb_stg_map(s->db, rc, err, "quarantine") : BBF_OK;
}

/* 0 applied, 1 unchanged, 2 cached, 3 quarantine (reason set) ; <0 error */
static int apply_item(bbf_store *s, const char *text, const bb_json *item, const char **reason, const char **detail, bbf_error *err) {
    remote_ent r;
    bb_stg_head h;
    bbf_scope sc;
    int rc, unacked = 0, out;
    *detail = NULL;
    if (!read_entity(text, item, &r, reason)) return 3;
    if (strcmp(r.ws, s->id) || (!strcmp(r.kind, "workspace") && strcmp(r.id, s->id))) { bbf_free(r.data); *reason = "scope"; return 3; }
    memset(&sc, 0, sizeof sc);
    bbf_strlcpy(sc.workspace_id, s->id, sizeof sc.workspace_id);
    if (r.brand) bbf_strlcpy(sc.brand_id, r.brand, sizeof sc.brand_id);
    /* dependency: a brand-scoped entity needs its brand locally (server order delivers it first; else quarantine) */
    if (r.brand && strcmp(r.kind, "brand")) {
        sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT count(*) FROM brand WHERE id=? AND workspace_id=?", "ss", r.brand, s->id);
        int n = 0;
        if (st && sqlite3_step(st) == SQLITE_ROW) n = sqlite3_column_int(st, 0);
        sqlite3_finalize(st);
        if (!n) { bbf_free(r.data); *reason = "dependency_missing"; *detail = "brand not present locally"; return 3; }
    }
    bb_stg_head_load(s, r.kind, r.id, &h);
    if (h.found && (strcmp(h.workspace_id, s->id) || strcmp(h.brand_id, r.brand ? r.brand : ""))) {
        bb_stg_head_free(&h); bbf_free(r.data); *reason = "scope_mismatch"; *detail = "an entity's scope never changes"; return 3;
    }
    if (!h.found) {
        if (r.deleted && !strcmp(r.kind, "brand")) { bbf_free(r.data); *reason = "dependency_missing"; *detail = "tombstone of an unknown brand"; return 3; }
        rc = bb_stg_entity_adopt(s, &sc, r.kind, r.id, r.rev, r.parent_rev, r.sha, r.data, r.deleted, "remote", r.device, 1, err);
        bbf_free(r.data);
        return rc ? rc : 0;
    }
    if (h.rev == r.rev && !strcmp(h.sha256, r.sha)) {   /* duplicate replay / own change echoed back */
        rc = bb_stg_mark_synced(s, r.kind, r.id, r.rev, r.sha, err);
        bb_stg_head_free(&h); bbf_free(r.data);
        return rc ? rc : 1;
    }
    {
        sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT count(*) FROM pending_operation WHERE entity=? AND entity_id=? AND state NOT IN ('succeeded','failed')"
                                              " AND resolution IS NOT 'obsolete'", "ss", r.kind, r.id);
        if (st && sqlite3_step(st) == SQLITE_ROW) unacked = sqlite3_column_int(st, 0) > 0;
        sqlite3_finalize(st);
        if (h.synced_rev != h.rev || strcmp(h.synced_sha256, h.sha256)) unacked = 1;   /* local revisions not yet acknowledged */
    }
    if (unacked) {   /* divergent: never overwrite local work; the head is kept for the conflict */
        rc = cache_remote(s, &r, "pull", err);
        bb_stg_head_free(&h); bbf_free(r.data);
        return rc ? rc : 2;
    }
    if (r.rev < h.rev) { bb_stg_head_free(&h); bbf_free(r.data); return 1; }   /* older than what we already have */
    if (r.rev == h.rev) { bb_stg_head_free(&h); bbf_free(r.data); *reason = "divergent_acked"; *detail = "same revision, different digest"; return 3; }
    if (h.deleted && !r.deleted) { bb_stg_head_free(&h); bbf_free(r.data); *reason = "resurrection"; *detail = "a tombstone is never resurrected"; return 3; }
    rc = bb_stg_entity_adopt(s, &sc, r.kind, r.id, r.rev, r.parent_rev, r.sha, r.data, r.deleted, "remote", r.device, 1, err);
    out = rc ? rc : 0;
    bb_stg_head_free(&h); bbf_free(r.data);
    return out;
}

static int apply_items(bbf_store *s, const char *text, const bb_json *arr, const char *source, const char *cursor, bb_pull_stats *st, bbf_error *err) {
    size_t i;
    int rc = BBF_OK;
    for (i = 0; i < arr->n && !rc; i++) {
        const char *reason = NULL, *detail = NULL;
        int r;
        rc = bb_stg_exec(s->db, "SAVEPOINT bb_item");
        if (rc) return bb_stg_map(s->db, rc, err, "item savepoint");
        r = apply_item(s, text, arr->v[i], &reason, &detail, err);
        if (r < 0) {   /* a storage failure for one item: quarantine it rather than lose the page (never guess) */
            bb_stg_exec(s->db, "ROLLBACK TO bb_item");
            reason = "apply_failed"; detail = err ? err->message : NULL; r = 3;
            if (err) memset(err, 0, sizeof *err);
        }
        if (r == 3) rc = quarantine(s, source, text, arr->v[i], reason, detail, cursor, err);
        bb_stg_exec(s->db, "RELEASE bb_item");
        if (st) { if (r == 0) st->applied++; else if (r == 1) st->unchanged++; else if (r == 2) st->cached++; else st->quarantined++; }
        if (!rc) bbf_crash_point("storage.sync.pull.item");
    }
    return rc;
}

int bb_sync_apply_changes(bbf_store *s, const char *page_json, bb_pull_stats *out, bbf_error *err) {
    bb_json *j;
    const bb_json *arr, *more;
    const char *cursor;
    int rc;
    char ls[16];
    if (out) memset(out, 0, sizeof *out);
    if ((rc = need_sync(s, err))) return rc;
    bb_stg_link_state(s, ls);
    if (!strcmp(ls, "local")) return bbf_err(err, BBF_E_STATE, "storage", "workspace is not linked");
    if (!page_json) return bbf_err(err, BBF_E_ARG, "storage", "page is required");
    j = bb_json_parse(page_json, strlen(page_json), NULL, 0);
    arr = bb_json_get(j, "changes");
    cursor = bb_json_get_str(j, "next_cursor");
    more = bb_json_get(j, "has_more");
    if (!j || !arr || arr->t != BB_JARR || !cursor || !more || (more->t != BB_JTRUE && more->t != BB_JFALSE) || !bb_json_is(j, "server_time", BB_JSTR)) {
        bb_json_free(j);   /* the page itself is unreadable: nothing applied, cursor unchanged (the transport fetches again) */
        return bbf_err(err, BBF_E_FORMAT, "storage", "ChangesResponse page is not processable");
    }
    rc = bb_stg_wbegin(s, err);
    if (!rc) {
        rc = apply_items(s, page_json, arr, "change", cursor, out, err);
        if (!rc) {   /* cursor durability: advanced in the SAME transaction as the page's effects */
            int x = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE sync_state SET cursor=?, cursor_ms=?, updated_ms=? WHERE workspace_id=?", "sIIs",
                                                 cursor, bbf_unix_ms(), bbf_unix_ms(), s->id));
            if (x) rc = bb_stg_map(s->db, x, err, "cursor (must match the Cursor pattern)");
        }
        if (!rc) bbf_crash_point("storage.sync.pull.before_commit");
        rc = bb_stg_wend(s, rc, err);
    }
    bb_json_free(j);
    if (rc && out) memset(out, 0, sizeof *out);
    return rc;
}

int bb_sync_snapshot_begin(bbf_store *s, bbf_error *err) {
    int rc;
    if ((rc = need_sync(s, err))) return rc;
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE sync_state SET snapshot_state='in_progress', cursor=NULL, updated_ms=? WHERE workspace_id=?", "Is",
                                      bbf_unix_ms(), s->id));
    if (rc) rc = bb_stg_map(s->db, rc, err, "snapshot");
    return bb_stg_wend(s, rc, err);
}

int bb_sync_apply_snapshot_page(bbf_store *s, const char *page_json, bb_pull_stats *out, bbf_error *err) {
    bb_json *j;
    const bb_json *arr, *page;
    int rc;
    if (out) memset(out, 0, sizeof *out);
    if ((rc = need_sync(s, err))) return rc;
    {
        sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT snapshot_state FROM sync_state WHERE workspace_id=?", "s", s->id);
        int ok = 0;
        if (st && sqlite3_step(st) == SQLITE_ROW) ok = !strcmp(bb_stg_col(st, 0), "in_progress");
        sqlite3_finalize(st);
        if (!ok) return bbf_err(err, BBF_E_STATE, "storage", "no snapshot in progress");
    }
    j = page_json ? bb_json_parse(page_json, strlen(page_json), NULL, 0) : NULL;
    arr = bb_json_get(j, "items");
    page = bb_json_get(j, "page");
    if (!j || !arr || arr->t != BB_JARR || !page || page->t != BB_JOBJ) { bb_json_free(j); return bbf_err(err, BBF_E_FORMAT, "storage", "EntityPage is not processable"); }
    rc = bb_stg_wbegin(s, err);
    if (!rc) { rc = apply_items(s, page_json, arr, "snapshot", NULL, out, err); rc = bb_stg_wend(s, rc, err); }
    bb_json_free(j);
    return rc;
}

int bb_sync_snapshot_finish(bbf_store *s, int64_t watermark, const char *cursor, bbf_error *err) {
    int rc;
    if ((rc = need_sync(s, err))) return rc;
    if (watermark < 0) return bbf_err(err, BBF_E_ARG, "storage", "invalid watermark");
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE sync_state SET snapshot_state='none', snapshot_watermark=?, cursor=?, cursor_ms=?, updated_ms=?"
                                             " WHERE workspace_id=? AND snapshot_state='in_progress'", "IsIIs", watermark, cursor, bbf_unix_ms(), bbf_unix_ms(), s->id));
    if (rc) rc = bb_stg_map(s->db, rc, err, "snapshot finish");
    else if (sqlite3_changes(s->db) != 1) rc = bbf_err(err, BBF_E_STATE, "storage", "no snapshot in progress");
    return bb_stg_wend(s, rc, err);
}

int bb_sync_quarantine_retry(bbf_store *s, int *applied, bbf_error *err) {
    sqlite3_stmt *st;
    int rc, n = 0;
    if (applied) *applied = 0;
    if ((rc = need_sync(s, err))) return rc;
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    st = bb_stg_prep(s->db, "SELECT id, payload FROM sync_quarantine WHERE state='quarantined' ORDER BY received_ms, id", "");
    while (!rc && st && sqlite3_step(st) == SQLITE_ROW) {
        char qid[37];
        const char *payload = bb_stg_col(st, 1);
        bb_json *item = bb_json_parse(payload, strlen(payload), NULL, 0);
        const char *reason = NULL, *detail = NULL;
        int r = 3;
        bbf_strlcpy(qid, bb_stg_col(st, 0), sizeof qid);
        if (item) {
            rc = bb_stg_exec(s->db, "SAVEPOINT bb_q");
            if (!rc) {
                r = apply_item(s, payload, item, &reason, &detail, err);
                if (r < 0) { bb_stg_exec(s->db, "ROLLBACK TO bb_q"); r = 3; if (err) memset(err, 0, sizeof *err); }
                bb_stg_exec(s->db, "RELEASE bb_q");
            }
        }
        if (!rc) rc = bb_stg_step_done(r == 3 ? bb_stg_prep(s->db, "UPDATE sync_quarantine SET attempts=attempts+1 WHERE id=?", "s", qid)
                                              : bb_stg_prep(s->db, "UPDATE sync_quarantine SET state='applied', attempts=attempts+1, resolved_ms=? WHERE id=?",
                                                            "Is", bbf_unix_ms(), qid));
        if (r != 3 && !rc) n++;
        bb_json_free(item);
    }
    /* F-INT-01: map before finalizing the cursor (finalize resets sqlite3_errmsg to "not an error"); the count is
     * published only once the transaction committed, and stays 0 on rollback or COMMIT failure */
    if (rc > 0) rc = bb_stg_map(s->db, rc, err, "quarantine retry");
    sqlite3_finalize(st);
    rc = bb_stg_wend(s, rc, err);
    if (applied) *applied = rc ? 0 : n;
    return rc;
}

char *bb_sync_quarantine_list_json(bbf_store *s, bbf_error *err) {
    if (need_sync(s, err)) return NULL;
    return bb_stg_query_json(s->db, "SELECT COALESCE(json_group_array(json_object('id',id,'source',source,'kind',kind,'entity_id',entity_id,'rev',rev,"
                                    "'reason',reason,'detail',detail,'state',state,'attempts',attempts,'received_ms',received_ms)),'[]')"
                                    " FROM (SELECT * FROM sync_quarantine ORDER BY received_ms, id)", "");
}

/* ---------------------------------------------------------------- purge foundations */
int bb_purge_tombstoned_payloads(bbf_store *s, int64_t cutoff_ms, int *purged, bbf_error *err) {
    int rc, n = 0;
    char ls[16];
    if (purged) *purged = 0;
    if ((rc = need_sync(s, err))) return rc;
    bb_stg_link_state(s, ls);
    rc = bb_stg_wbegin(s, err);
    if (rc) return rc;
    rc = bb_stg_step_done(bb_stg_prep(s->db,
        "UPDATE entity_revision SET data=NULL, payload_purged=1 WHERE payload_purged=0 AND data IS NOT NULL AND EXISTS (SELECT 1 FROM entity_head h"
        " WHERE h.kind=entity_revision.kind AND h.id=entity_revision.id AND h.deleted_ms IS NOT NULL AND h.deleted_ms < ?"
        " AND (?=1 OR (h.synced_rev = h.rev AND h.synced_sha256 = h.sha256)))", "Ii", cutoff_ms, strcmp(ls, "local") ? 0 : 1));
    if (!rc) n = sqlite3_changes(s->db);
    if (!rc) rc = bb_stg_step_done(bb_stg_prep(s->db, "DELETE FROM autosave_draft WHERE EXISTS (SELECT 1 FROM entity_head h WHERE h.kind=autosave_draft.kind"
                                                      " AND h.id=autosave_draft.id AND h.deleted_ms IS NOT NULL)", ""));
    if (!rc) rc = bb_stg_step_done(bb_stg_prep(s->db, "DELETE FROM remote_revision WHERE EXISTS (SELECT 1 FROM entity_head h WHERE h.kind=remote_revision.kind"
                                                      " AND h.id=remote_revision.id AND h.deleted_ms IS NOT NULL AND h.deleted_ms < ?)", "I", cutoff_ms));
    if (!rc) bbf_crash_point("storage.purge.mid");
    if (!rc && s->schema >= BB_STG_SCHEMA_SCOPE) {
        /* O-2: Phase 02 snapshots of tombstoned content under the same retention rule (deleted before the cutoff; when the
         * workspace is linked, only after the server acknowledged the tombstone). Evidence first (purge mark on the
         * digest row), then the snapshot becomes the purge marker; revision identity, digest, binding and deletion evidence
         * stay. References derived from the purged payload are invalidated (append-only), never rewritten. Backups taken
         * earlier keep their copies until their own retention removes them (bb_stg_backup.c); this purges the live file. */
        int64_t now = bbf_unix_ms();
        const int local = strcmp(ls, "local") ? 0 : 1;
#define ELIGIBLE_CONTENT(col) \
        "EXISTS (SELECT 1 FROM content_item c WHERE c.id=" col " AND c.deleted_ms IS NOT NULL AND c.deleted_ms < ?1 AND (?2=1 OR EXISTS (SELECT 1 FROM entity_head h" \
        " WHERE h.kind='content_item' AND h.id=c.id AND h.deleted_ms IS NOT NULL AND h.synced_rev=h.rev AND h.synced_sha256=h.sha256)))"
        rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT OR IGNORE INTO derived_invalidation(subject,subject_id,workspace_id,reason,entity_kind,entity_id,invalidated_ms)"
                                                 " SELECT 'approval', a.id, a.workspace_id, 'payload_purged', 'content_item', a.content_id, ?3 FROM approval a WHERE "
                                                 ELIGIBLE_CONTENT("a.content_id"), "IiI", cutoff_ms, local, now));
        if (!rc) rc = bb_stg_step_done(bb_stg_prep(s->db, "INSERT OR IGNORE INTO derived_invalidation(subject,subject_id,workspace_id,reason,entity_kind,entity_id,invalidated_ms)"
                                                          " SELECT 'content_ref', r.id, r.workspace_id, 'payload_purged', 'content_item', r.content_id, ?3 FROM content_ref r WHERE "
                                                          ELIGIBLE_CONTENT("r.content_id"), "IiI", cutoff_ms, local, now));
        if (!rc) rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE content_revision_meta SET payload_purged=1, purged_ms=?3 WHERE payload_purged=0 AND "
                                                          ELIGIBLE_CONTENT("content_revision_meta.content_id"), "IiI", cutoff_ms, local, now));
        if (!rc) bbf_crash_point("storage.purge.legacy_marked");
        if (!rc) rc = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE content_revision SET snapshot='{\"purged\":true}' WHERE snapshot IS NOT '{\"purged\":true}'"
                                                          " AND EXISTS (SELECT 1 FROM content_revision_meta m WHERE m.content_id=content_revision.content_id"
                                                          " AND m.rev=content_revision.rev AND m.payload_purged=1)", ""));
        if (!rc) n += sqlite3_changes(s->db);
#undef ELIGIBLE_CONTENT
    }
    if (!rc) bbf_crash_point("storage.purge.before_commit");
    if (rc) rc = bb_stg_map(s->db, rc, err, "purge");
    rc = bb_stg_wend(s, rc, err);
    if (purged) *purged = rc ? 0 : n;   /* F-INT-01: committed count only; 0 on rollback or COMMIT failure */
    return rc;
}

/* a fetched server Entity (GET /entities/{kind}/{id}) for a conflict whose head document is not cached yet; unresolved
 * conflicts of that entity without a known server head take this one */
int bb_sync_cache_entity(bbf_store *s, const char *entity_json, bbf_error *err) {
    bb_json *j;
    remote_ent r;
    const char *reason = NULL;
    int rc;
    if ((rc = need_sync(s, err))) return rc;
    j = entity_json ? bb_json_parse(entity_json, strlen(entity_json), NULL, 0) : NULL;
    if (!j || !read_entity(entity_json, j, &r, &reason)) { bb_json_free(j); return bbf_err(err, BBF_E_FORMAT, "storage", "entity not processable (%s)", reason ? reason : "invalid"); }
    if (strcmp(r.ws, s->id)) { bbf_free(r.data); bb_json_free(j); return bbf_err(err, BBF_E_FORBIDDEN, "storage", "entity of another workspace"); }
    rc = bb_stg_wbegin(s, err);
    if (!rc) {
        rc = cache_remote(s, &r, "reconcile", err);
        if (!rc) {
            int x = bb_stg_step_done(bb_stg_prep(s->db, "UPDATE conflict SET remote_rev=?, remote_sha256=?, remote_deleted=? WHERE entity=? AND entity_id=?"
                                                        " AND resolved_ms IS NULL AND (remote_rev IS NULL OR remote_sha256 IS NULL)", "Isiss",
                                                 r.rev, r.sha, r.deleted, r.kind, r.id));
            if (x) rc = bb_stg_map(s->db, x, err, "conflict head");
        }
        rc = bb_stg_wend(s, rc, err);
    }
    bbf_free(r.data);
    bb_json_free(j);
    return rc;
}
