/* Content Workspace model (PH03-W01; owner: B-UI, internal). PLAN-01 Content Board and PLAN-04 Content Detail read and
 * write the ONE canonical content model of the open workspace through the admitted native storage contract
 * (bbf_storage_sync.h 1.4.0: bbf_entity_list/get/create/update/history_json) on the live REQ-9 context
 * (bbf_ui_context.workspace + .scope). There is no second content database, no cache that outlives a scope change and
 * no fabricated success: every value shown comes from the storage call that answered, every refusal is the storage
 * status. Main (UI) thread only (the context's store handle belongs to it). */
#ifndef BB_CONTENT_H
#define BB_CONTENT_H
#include "bbf/bbf_core.h"
#include <stddef.h>

#define BB_CNT_MAX 256
#define BB_HIST_MAX 64

/* ContentStage (domain.v1) in workflow order */
enum { BB_STAGE_DRAFT = 0, BB_STAGE_PLANNED, BB_STAGE_SCRIPTING, BB_STAGE_PRE_PRODUCTION, BB_STAGE_FILMING, BB_STAGE_EDITING,
       BB_STAGE_POST_PRODUCTION, BB_STAGE_REVIEW, BB_STAGE_APPROVED, BB_STAGE_SCHEDULED, BB_STAGE_PUBLISHED, BB_STAGE_ARCHIVED,
       BB_STAGE_COUNT, BB_STAGE_UNKNOWN = -1 };
const char *bb_stage_name(int stage);                 /* "draft" ... */
int bb_stage_of(const char *name);                    /* BB_STAGE_* or BB_STAGE_UNKNOWN */
/* PLAN-01 board columns (design grouping of canonical stages; each card still shows its exact stage) */
enum { BB_COL_IDEAS = 0, BB_COL_SCRIPTING, BB_COL_FILMING, BB_COL_EDITING, BB_COL_APPROVAL, BB_COL_SCHEDULED, BB_COL_PUBLISHED,
       BB_COL_ARCHIVED, BB_COL_UNKNOWN, BB_COL_COUNT };
int bb_stage_column(int stage);                       /* BB_COL_* */

int bb_uuid_valid(const char *s);                     /* canonical lowercase 8-4-4-4-12 (common.v1 Uuid) */

/* one content_item envelope as the board / detail read it */
typedef struct bb_cnt_row {
    char id[37], title[504], stage[40], format[16];
    long long rev;
    char sha256[65];
    int pending_ops;                 /* local.pending_ops (outbox ops not yet settled) */
    long long synced_rev;            /* local.synced_rev; 0 = never synced */
    int deleted;
    char updated_at[32];
    char brand_id[37];
} bb_cnt_row;
int bb_cnt_parse(const char *envelope_json, bb_cnt_row *out);                 /* 0 ok, < 0 not an envelope */
int bb_cnt_rows(const char *list_json, bb_cnt_row *out, int cap);             /* rows (>= 0) or < 0 */

/* brief (domain.v1 BriefData): the editable ShortText members; other members are preserved verbatim on write */
enum { BB_BRIEF_TOPIC = 0, BB_BRIEF_GOAL, BB_BRIEF_AUDIENCE, BB_BRIEF_HOOK, BB_BRIEF_CTA, BB_BRIEF_FIELDS };
#define BB_BRIEF_TEXT_MAX 2004       /* ShortText maxLength 2000 (characters); buffer is bytes, checked in code points */
const char *bb_brief_key(int field);  /* "topic" ... */
typedef struct bb_brief {
    int present;                     /* a live brief exists */
    int live_count;                  /* live briefs bound to the content id (> 1 = conflict, editing refused) */
    char id[37];
    long long rev;
    char sha256[65];
    int pending_ops;
    char text[BB_BRIEF_FIELDS][BB_BRIEF_TEXT_MAX];
    char format[16];
    int refs;                        /* references[] count (kept, not edited here) */
    char *data_json;                 /* owned copy of the head's data (preserved members), bbf_free */
} bb_brief;
/* find the brief of content_id in a brief list (bbf_entity_list_json("brief", 0)); 0 ok (present may be 0) */
int bb_brief_find(const char *list_json, const char *content_id, bb_brief *out);
void bb_brief_free(bb_brief *b);
/* new data document: base (may be NULL) with the edited members set (empty = member removed); owned, NULL on error */
char *bb_brief_build(const char *base_data_json, const char *content_id, char text[BB_BRIEF_FIELDS][BB_BRIEF_TEXT_MAX],
                     bbf_error *err);

typedef struct bb_hist_row {
    long long rev;
    char sha256[65], op[16], origin[16], created_at[32], changed[160];
    int on_head, deleted, purged;
} bb_hist_row;
int bb_hist_rows(const char *history_json, bb_hist_row *out, int cap);       /* rows (>= 0) or < 0 */

/* the service bound to the OPEN workspace of the live context (re-read on every call). available = 0: no context or no
 * workspace open; reason_key says which. Every function returns the storage status unchanged. */
typedef struct bb_content_service {
    int available;
    const char *reason_key;          /* i18n key when unavailable */
    void *store;                     /* bbf_store* (borrowed from the context) */
    char workspace_id[37], brand_id[37];
    const char *fixture;             /* tests only: labelled (never set in the product) */
} bb_content_service;
const bb_content_service *bb_content_svc(void);
void bb_content_set_fixture_label(const char *label);   /* tests only: badge text; NULL restores */

/* workspace sync metadata from storage (bbf_sync_state_json): link_state ("local" | "linked" | ...), ops not yet settled
 * (pending + in_flight + retry_wait + unknown), conflicts; 0 ok */
int bb_content_sync_state(const bb_content_service *s, char link_state[24], int *unsettled, int *conflicts, bbf_error *err);
char *bb_content_list_json(const bb_content_service *s, bbf_error *err);
char *bb_content_get_json(const bb_content_service *s, const char *id, bbf_error *err);
char *bb_content_history_json(const bb_content_service *s, const char *kind, const char *id, bbf_error *err);
char *bb_brief_list_json(const bb_content_service *s, bbf_error *err);
int bb_content_create(const bb_content_service *s, const char *title, char out_id[37], bbf_error *err);
/* brief write bound to the exact head the user edited: create when base_rev == 0, else update(base_rev, base_sha256) */
int bb_brief_save(const bb_content_service *s, const char *content_id, const char *brief_id, long long base_rev,
                  const char *base_sha256, const char *data_json, long long *new_rev, char new_sha[65], char out_op_id[37],
                  bbf_error *err);
#endif
