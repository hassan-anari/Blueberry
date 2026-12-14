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

/* F-04: the board model has NO item cap (rows are allocated from the list size). BB_CNT_MAX is kept only for source
 * compatibility of earlier probes and is 0 ("no cap"). Each board column draws BB_CNT_PAGE cards (newest first) and
 * offers "Show more"; counts, search and filters always use every row. */
#define BB_CNT_MAX 0
#define BB_CNT_PAGE 100
/* F-05: the page keeps the NEWEST BB_HIST_MAX revisions of a history (the head is always among them) and states how
 * many older revisions are not shown */
#define BB_HIST_MAX 64

/* domain limits in code points (common.v1 Title 1..500, ShortText <= 2000; JSON Schema maxLength = code points) */
#define BB_TITLE_MAX_CP 500
#define BB_SHORT_MAX_CP 2000
/* byte buffers hold the full limit of 4-byte UTF-8 plus slack: text that fills a buffer is always over the limit, so an
 * input field can never silently cut a valid value (bb_text_check reports it as too long) */
#define BB_TITLE_BUF (BB_TITLE_MAX_CP * 4 + 8)
#define BB_SHORT_BUF (BB_SHORT_MAX_CP * 4 + 8)

/* text validation against a domain limit: BB_TEXT_OK, or why it is refused (never truncated) */
enum { BB_TEXT_OK = 0, BB_TEXT_EMPTY, BB_TEXT_TOO_LONG, BB_TEXT_INVALID };
/* strict UTF-8 (no overlong forms, no surrogates, <= U+10FFFF); returns code points, or -1 when invalid */
long bb_utf8_cps(const char *s);
/* min_cp 0/1, max_cp the limit, cap the buffer the text came from (0: not from a buffer). *cps_out (may be NULL)
 * receives the code points of valid text. */
int bb_text_check(const char *s, size_t min_cp, size_t max_cp, size_t cap, long *cps_out);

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
    char id[37], title[BB_TITLE_BUF], stage[40], format[16];
    long long rev;
    char sha256[65];
    int pending_ops;                 /* local.pending_ops (outbox ops not yet settled) */
    long long synced_rev;            /* local.synced_rev; 0 = never synced */
    int deleted;
    char updated_at[32];
    char brand_id[37];
    char tag[160];                   /* first tag (display copy), "" when none (PH03-W04-I01 card metadata) */
    int ntags;
    int title_ok;                    /* the stored title is valid UTF-8 within the limit (else shown, never edited) */
    /* sync outcome of this entity from the outbox (bbf_outbox_list_json), filled by bb_sync_entities */
    int refused;                     /* ops refused by the server (state failed, not superseded) for an unsynced revision */
    int conflicts;                   /* ops in conflict (resolution UI is not available in this version) */
    int blocked;                     /* ops blocked */
    char refused_reason[96];         /* stored reason of the newest refusal ("forbidden", ...) */
} bb_cnt_row;
int bb_cnt_parse(const char *envelope_json, bb_cnt_row *out);                 /* 0 ok, < 0 not an envelope */
int bb_cnt_rows(const char *list_json, bb_cnt_row *out, int cap);             /* rows (>= 0) or < 0; first cap rows */
/* every row of the list, allocated (bbf_free); returns the row count (>= 0) or < 0 (out set to NULL) */
int bb_cnt_rows_all(const char *list_json, bb_cnt_row **out);

/* brief (domain.v1 BriefData): the editable ShortText members; other members are preserved verbatim on write */
enum { BB_BRIEF_TOPIC = 0, BB_BRIEF_GOAL, BB_BRIEF_AUDIENCE, BB_BRIEF_HOOK, BB_BRIEF_CTA, BB_BRIEF_FIELDS };
#define BB_BRIEF_TEXT_MAX BB_SHORT_BUF   /* ShortText maxLength 2000 code points; byte buffer for 4-byte UTF-8 + slack */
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
    int unfit;                       /* a stored member is not a string, not valid UTF-8 or over 2000 code points: shown
                                        as stored, editing refused (the page never rewrites a value it cannot hold) */
    /* sync outcome (see bb_cnt_row) */
    int refused, conflicts, blocked;
    long long synced_rev;
    char refused_reason[96];
    char *data_json;                 /* owned copy of the head's data (preserved members), bbf_free */
} bb_brief;
/* find the brief of content_id in a brief list (bbf_entity_list_json("brief", 0)); 0 ok (present may be 0) */
int bb_brief_find(const char *list_json, const char *content_id, bb_brief *out);
void bb_brief_free(bb_brief *b);
/* new data document: base (may be NULL = new brief) with ONLY the members whose draft differs from orig (the head
 * values the edit started from; NULL = every non-empty draft member) set (empty = member removed); every other member
 * is kept byte for byte from base. Each written member is validated (strict UTF-8, <= 2000 code points); a refusal
 * sets *bad_field (may be NULL) and *why (BB_TEXT_*). owned, NULL on error (err BBF_E_ARG / BBF_E_FORMAT) */
char *bb_brief_build(const char *base_data_json, const char *content_id, char text[BB_BRIEF_FIELDS][BB_BRIEF_TEXT_MAX],
                     char orig[BB_BRIEF_FIELDS][BB_BRIEF_TEXT_MAX], int *bad_field, int *why, bbf_error *err);

typedef struct bb_hist_row {
    long long rev;
    char sha256[65], op[16], origin[16], created_at[32], changed[160];
    int on_head, deleted, purged;
    /* PRV-R06 (PRV-013): the parent this revision was written on (0 / "" for a create) and, filled by the detail page
     * from the exact revisions, the stage before and after a stage change ("" when not read or unchanged) */
    long long parent_rev;
    char parent_sha[65], stage_from[24], stage_to[24];
} bb_hist_row;
/* the NEWEST cap entries of the history, oldest of them first (the head is the last); rows (>= 0) or < 0.
 * *total (may be NULL) receives the number of entries in the history. */
int bb_hist_rows(const char *history_json, bb_hist_row *out, int cap);
int bb_hist_rows_total(const char *history_json, bb_hist_row *out, int cap, int *total);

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
/* per-entity sync outcomes from the outbox: refused / conflict / blocked ops of revisions the server never acknowledged
 * (rev > the entity's synced_rev). Fills bb_cnt_row.refused..refused_reason for rows[0..n); totals (may be NULL) count
 * every such entity of the scope (content items and briefs). 0 ok. */
int bb_sync_entities(const bb_content_service *s, bb_cnt_row *rows, int n, int *refused_total, int *conflict_total,
                     int *blocked_total, bbf_error *err);
int bb_sync_brief(const bb_content_service *s, bb_brief *b, bbf_error *err);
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
