/* Canonical workspace/project store (SQLite) - Phase 01R-E prototype. See PROJECT_DATA_MODEL.md.
 *
 * One workspace = one folder: <user>/workspaces/<workspace_id>/ with workspace.db (all structured entities of all
 * brands of the workspace), media/ (managed media, content addressed), content/<content_id>/ (scenes, exports).
 * Every entity row carries workspace_id + brand_id; every call takes a bbf_scope and the store refuses any read or
 * write outside it (BBF_E_FORBIDDEN), with SQLite triggers as a second line of defence.
 *
 * Threading: a bbf_ws handle belongs to one thread (UI). Background jobs open their own handle (SQLite WAL allows
 * concurrent readers + one writer). */
#ifndef BBF_PROJECT_H
#define BBF_PROJECT_H
#include "bbf_core.h"
#ifdef __cplusplus
extern "C" {
#endif

#define BBF_SCHEMA_LATEST 2

typedef struct bbf_ws bbf_ws;
typedef struct bbf_scope { char workspace_id[37]; char brand_id[37]; } bbf_scope;

/* create a new workspace folder (schema_version: 0 = latest; tests create 1 to exercise migration) */
int bbf_ws_create(const char *user_root, const char *name, int schema_version, char out_id[37], bbf_error *err);
/* open; runs crash recovery (interrupted imports/exports/derived files) and migration (with a backup first) */
bbf_ws *bbf_ws_open(const char *user_root, const char *workspace_id, const char *backups_root, const char *cache_root, bbf_error *err);
void bbf_ws_close(bbf_ws *ws);
int bbf_ws_schema_version(bbf_ws *ws);
const char *bbf_ws_dir(bbf_ws *ws);
const char *bbf_ws_id(bbf_ws *ws);
const char *bbf_ws_open_report(bbf_ws *ws);    /* what recovery / migration did at open */
/* list workspaces under user_root as JSON [{id,name,schema}] */
char *bbf_ws_list_json(const char *user_root);

/* brands and creator profiles */
int bbf_brand_create(bbf_ws *ws, const char *name, const char *locale, char out_id[37], bbf_error *err);
char *bbf_brand_list_json(bbf_ws *ws);
int bbf_scope_for(bbf_ws *ws, const char *brand_id, bbf_scope *sc, bbf_error *err);
int bbf_creator_create(bbf_ws *ws, const bbf_scope *sc, const char *display_name, char out_id[37], bbf_error *err);

/* ---------------------------------------------------------------- content item: the shared identity */
int bbf_content_create(bbf_ws *ws, const bbf_scope *sc, const char *title, const char *pillar, char out_id[37], bbf_error *err);
/* JSON of one content item with every representation linked to it (calendar, board, script head, shot plan,
 * scenes, assets, takes, captions, exports, intents, analytics, proposals). Refuses other brands. */
char *bbf_content_get_json(bbf_ws *ws, const bbf_scope *sc, const char *content_id, bbf_error *err);
char *bbf_content_list_json(bbf_ws *ws, const bbf_scope *sc, const char *filter, int offset, int limit, int *total);
/* optimistic concurrency: base_rev must equal the stored rev; returns the new rev in *new_rev */
int bbf_content_update(bbf_ws *ws, const bbf_scope *sc, const char *content_id, int64_t base_rev, const char *title,
                       const char *status, int64_t *new_rev, bbf_error *err);
/* board placement (Kanban): column + rank on the content item itself; no copy of the item */
int bbf_content_move(bbf_ws *ws, const bbf_scope *sc, const char *content_id, int64_t base_rev, const char *column, double rank, int64_t *new_rev, bbf_error *err);
/* soft delete with tombstone (sync never resurrects older revisions) */
int bbf_content_delete(bbf_ws *ws, const bbf_scope *sc, const char *content_id, int64_t base_rev, bbf_error *err);
/* same, joining the caller's transaction when one is open (SAVEPOINT) */
int bbf_content_delete_in_tx(bbf_ws *ws, const bbf_scope *sc, const char *content_id, int64_t base_rev, bbf_error *err);

/* calendar: canonical UTC instant + IANA zone; presentation calendar is a UI concern */
int bbf_calendar_set(bbf_ws *ws, const bbf_scope *sc, const char *content_id, int64_t start_utc_ms, int64_t end_utc_ms,
                     const char *tz, char out_id[37], bbf_error *err);
int bbf_calendar_move(bbf_ws *ws, const bbf_scope *sc, const char *entry_id, int64_t base_rev, int64_t start_utc_ms, int64_t end_utc_ms, bbf_error *err);

/* revisions (script, shot plan, caption document, transcription): immutable rows; head pointer on the parent */
int bbf_script_save(bbf_ws *ws, const bbf_scope *sc, const char *content_id, const char *body, int64_t *rev, bbf_error *err);
char *bbf_script_head(bbf_ws *ws, const bbf_scope *sc, const char *content_id, int64_t *rev, bbf_error *err);
int bbf_shotplan_save(bbf_ws *ws, const bbf_scope *sc, const char *content_id, const char *json, int64_t *rev, bbf_error *err);
int bbf_scene_link(bbf_ws *ws, const bbf_scope *sc, const char *content_id, const char *rel_path, uint64_t scene_hash,
                   const char *engine_build, char out_id[37], bbf_error *err);

/* autosave drafts: separate table, never overwrites the saved revision; restored on next open if newer */
int bbf_draft_put(bbf_ws *ws, const bbf_scope *sc, const char *entity, const char *entity_id, const char *body, bbf_error *err);
char *bbf_draft_get(bbf_ws *ws, const bbf_scope *sc, const char *entity, const char *entity_id, int64_t *saved_ms);
int bbf_draft_clear(bbf_ws *ws, const bbf_scope *sc, const char *entity, const char *entity_id);

/* ---------------------------------------------------------------- media assets */
typedef enum bbf_media_mode { BBF_MEDIA_EXTERNAL = 0, BBF_MEDIA_MANAGED = 1 } bbf_media_mode;
/* EXTERNAL keeps the user's absolute path (never copied, never deleted by Blueberry) plus a fingerprint
 * (size + SHA-256 of first and last 1 MiB). MANAGED copies into media/<sha256[0:2]>/<sha256>.<ext> via .part + rename. */
int bbf_asset_import(bbf_ws *ws, const bbf_scope *sc, const char *content_id, const char *path, bbf_media_mode mode,
                     const char *probe_json, char out_id[37], bbf_error *err);
/* returns 1 if the asset's file is present and matches its fingerprint, 0 missing/changed */
int bbf_asset_check(bbf_ws *ws, const bbf_scope *sc, const char *asset_id, char *resolved, size_t cap, bbf_error *err);
/* JSON list of assets of a content item with "status":"ok|missing|changed" */
char *bbf_asset_status_json(bbf_ws *ws, const bbf_scope *sc, const char *content_id);
/* relink: accepts the new path only if its fingerprint matches */
int bbf_asset_relink(bbf_ws *ws, const bbf_scope *sc, const char *asset_id, const char *new_path, bbf_error *err);
int bbf_take_add(bbf_ws *ws, const bbf_scope *sc, const char *content_id, const char *asset_id, const char *shot_ref, char out_id[37], bbf_error *err);

/* derived media cache: <cache>/derived/<source_fp>/<kind>-v<gen>.<ext>; regenerated when missing */
int bbf_derived_path(bbf_ws *ws, const bbf_scope *sc, const char *asset_id, const char *kind, int gen_version, const char *ext,
                     char *out, size_t cap, int *exists, bbf_error *err);
/* atomically publish a derived file written at <path>.part */
int bbf_derived_commit(const char *path);

/* ---------------------------------------------------------------- captions / transcription */
int bbf_transcription_add(bbf_ws *ws, const bbf_scope *sc, const char *content_id, const char *asset_id, const char *engine,
                          const char *package_id, const char *package_version, const char *result_json, char out_id[37], bbf_error *err);
/* caption document (one per content item), revisions immutable; template pinned by (package id, exact version) */
int bbf_caption_save(bbf_ws *ws, const bbf_scope *sc, const char *content_id, const char *transcription_id, const char *doc_json,
                     const char *template_id, const char *template_version, int64_t base_rev, int64_t *new_rev, bbf_error *err);
char *bbf_caption_head(bbf_ws *ws, const bbf_scope *sc, const char *content_id, int64_t *rev, char *template_id, char *template_version, bbf_error *err);
/* JSON [{kind,id,version,used_by}] of every package version pinned by content in this workspace */
char *bbf_pins_json(bbf_ws *ws);

/* ---------------------------------------------------------------- exports, intents, analytics, AI, approvals */
int bbf_export_begin(bbf_ws *ws, const bbf_scope *sc, const char *content_id, const char *caption_rev_ref, char *out_path, size_t cap, char out_id[37], bbf_error *err);
int bbf_export_finish(bbf_ws *ws, const bbf_scope *sc, const char *export_id, int ok, const char *detail, bbf_error *err);
int bbf_proposal_add(bbf_ws *ws, const bbf_scope *sc, const char *content_id, const char *kind, const char *provider,
                     const char *json, char out_id[37], bbf_error *err);
/* approval binds exact content: export sha256 + caption rev + schedule; returns binding hash */
int bbf_approval_grant(bbf_ws *ws, const bbf_scope *sc, const char *content_id, const char *export_id, const char *schedule_json,
                       const char *approver, char out_id[37], bbf_error *err);
/* 0 valid, BBF_E_CONFLICT stale (bound content changed) */
int bbf_approval_check(bbf_ws *ws, const bbf_scope *sc, const char *approval_id, bbf_error *err);
int bbf_intent_create(bbf_ws *ws, const bbf_scope *sc, const char *content_id, const char *platform, const char *approval_id,
                      char out_id[37], bbf_error *err);
int bbf_analytics_add(bbf_ws *ws, const bbf_scope *sc, const char *content_id, const char *source, const char *metrics_json, bbf_error *err);

/* ---------------------------------------------------------------- backup / restore / integrity */
int bbf_ws_backup(bbf_ws *ws, char *out_path, size_t cap, bbf_error *err);             /* online sqlite3_backup */
/* validates integrity_check + schema of the backup, then atomically replaces workspace.db (workspace must be closed) */
int bbf_ws_restore(const char *user_root, const char *workspace_id, const char *backup_path, bbf_error *err);
int bbf_ws_integrity(bbf_ws *ws, char *out, size_t cap);
/* raw SQL access for tests and the diagnostics panel only (never used by module code) */
void *bbf_ws_sqlite(bbf_ws *ws);
/* scope-bypassing mutation attempt used by the isolation test (expects the trigger to reject it) */
int bbf_ws_raw_exec(bbf_ws *ws, const char *sql, char *err, size_t el);
/* synthetic dataset (thousands of content items) for UI/perf tests */
int bbf_ws_seed_synthetic(bbf_ws *ws, const bbf_scope *sc, int n, bbf_error *err);

#ifdef __cplusplus
}
#endif
#endif
