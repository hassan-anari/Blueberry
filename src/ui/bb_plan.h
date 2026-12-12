/* PH03-W06-I01 PLAN-03 Plan Builder model (owner: B-UI, internal). Portable logic of the manual plan builder plus the
 * services it calls on the OPEN workspace. There is no second content database: the plan is the canonical "plan" entity
 * of the open brand (domain.v1 PlanData, items = references to content_item ids, never copies); planned items are
 * content_item entities created only by the engineering-candidate batch form of the accepted per-item staged path
 * (include/bbf/bbf_content_batch.h N-14: draft + planned transition per item, ONE transaction for the whole application).
 *
 *  - Horizon (OD-PL-03): week (7 days), 30 days, or a custom range (validated: end >= start, at most BB_PLAN_SPAN_MAX
 *    days, years 2000..2100). Dates are Gregorian all-day dates (common.v1 Date); Jalali is presentation only.
 *  - Typed blocked dates (OD-PL-03): {start_date, end_date, kind, note} with kind in a closed list (holiday, day_off,
 *    crew_unavailable, equipment_unavailable, travel, other), persisted in the plan record (PlanData member
 *    "blocked_dates", schema proposal S-W06-1 in BATCH_ADMISSION_PROPOSAL.md). A blocked day never receives a slot.
 *  - Time zone (OD-PL-01): the system zone from Windows ICU (Windows key -> IANA id), validated; no guessed UTC, and a
 *    zone whose DST rules the system disabled is refused (ambiguous). Unavailable -> the plan is not written.
 *  - Preview diff against the board and the stored plan: new / unchanged / conflict rows, each with its reason.
 *  - Plan approval (OD-PL-02): exact local approval of the stored plan revision (N-15), unlinked only; linked approval is
 *    unavailable until W-5 (OD-PL-04).
 * Main (UI) thread only. */
#ifndef BB_PLAN_H
#define BB_PLAN_H
#include "bb_content.h"
#include "bb_content_policy.h"

#define BB_PLAN_SPAN_MAX 92          /* longest custom horizon (days) */
#define BB_PLAN_BLOCKED_MAX 64
#define BB_PLAN_BLOCK_SPAN_MAX 366   /* longest blocked range (days) */
#define BB_PLAN_NOTE_MAX_CP 200
#define BB_PLAN_NOTE_BUF (BB_PLAN_NOTE_MAX_CP * 4 + 8)
#define BB_PLAN_ITEMS_MAX 500        /* domain.v1 PlanData.items maxItems */
#define BB_PLAN_APPLY_MAX 200        /* BBF_CONTENT_BATCH_MAX */
#define BB_PLAN_ZONE_BUF 72
#define BB_PLAN_BOARD_MAX 10000      /* BBF_BOARD_MAX: content + plan records a preview / application may cover (I02) */
#define BB_BLK_KIND_MAX_CP 64        /* S-W06-1 blocked_dates[].kind: reader token, 1..64 code points */
/* PH03-W06-I03 (QA02 AC-2): the four PLAN-03 PlanData members (horizon_kind, publishing_days, item_format, blocked_dates)
 * are domain.v1 members with x-since 1.2.0. contracts/v1/policy/compat.v1.json "emission": a client emits them only when
 * the server advertises blueberry.domain >= 1.2.0 (GET /capabilities "schemas"). BB-SYNC-I01: the decision is the
 * canonical storage emission boundary's (bb_sync_capability_check, src/storage/bb_stg_emit.h) on capability evidence the
 * composition root records from real capabilities reads (sign-in, every sync round, link, stream reconnect), bound to
 * the server origin, account and tenant and to this session. The former setting key is reserved and never read. */
#define BB_PLAN_MEMBERS_SINCE "1.2.0"
#define BB_BLK_KIND_BUF (BB_BLK_KIND_MAX_CP * 4 + 8)

enum { BB_HZ_WEEK = 0, BB_HZ_30 = 1, BB_HZ_CUSTOM = 2, BB_HZ_COUNT };
enum { BB_BLK_HOLIDAY = 0, BB_BLK_DAY_OFF, BB_BLK_CREW, BB_BLK_EQUIPMENT, BB_BLK_TRAVEL, BB_BLK_OTHER, BB_BLK_COUNT };
const char *bb_blk_kind_name(int kind);        /* "holiday" ... ("other" for an out-of-range value) */
int bb_blk_kind_of(const char *name);          /* BB_BLK_* or -1 (an unknown stored kind is kept, shown as stored) */
/* S-W06-1: blocked_dates[].kind is an extensible enum of domain.v1 1.2.0 (six values, fallback "other";
 * compat.v1.json extensible_enums). 1 when a stored kind matches the reader token_pattern ^[a-z][a-z0-9_.]{0,63}$ (I03:
 * '.' allowed, AC-3); known or not, such a stored value is kept verbatim and written back unchanged. New input offers
 * only the six known kinds (bb_plan_blocked_validate). */
int bb_blk_kind_stored_ok(const char *raw);
/* "x.y.z" (decimal, no sign) -> 0 and the three parts; anything else -> -1 */
int bb_semver_parse(const char *v, int out[3]);
/* PH03-W06-I03 AC-2 emission gate of the PLAN-03 members. BBF_OK when the open workspace is local (never linked: the plan
 * is kept on this device, nothing is queued), or linked and its server advertised blueberry.domain >= 1.2.0. Otherwise
 * BBF_E_INCOMPATIBLE "plan_schema_unsupported: ..." (server older, or its version not known yet: fail closed). Save and
 * Apply call it BEFORE any write: a refused plan is not written, nothing enters the outbox, the settings stay on the page.
 * advertised (may be NULL, >= 16 bytes) receives the recorded version ("" when none). */
int bb_plan_emit_check(const bb_content_service *s, char *advertised, size_t cap, bbf_error *err);

/* settings validation */
enum { BB_PV_OK = 0, BB_PV_RANGE, BB_PV_TOO_LONG, BB_PV_YEAR, BB_PV_NO_DAYS, BB_PV_ZONE, BB_PV_NOTE, BB_PV_KIND, BB_PV_FULL };

typedef struct bb_blocked {
    int start, end;                  /* days since 1970-01-01 (Gregorian) */
    int kind;                        /* BB_BLK_*, -1 = unknown stored kind (raw kept verbatim, never offered for new input) */
    char kind_raw[BB_BLK_KIND_BUF];
    char note[BB_PLAN_NOTE_BUF];
} bb_blocked;

typedef struct bb_plan_settings {
    int horizon;                     /* BB_HZ_* */
    int start, end;                  /* inclusive day range (end derived for week / 30 days) */
    unsigned days_mask;              /* publishing weekdays, bit 0 = Monday ... bit 6 = Sunday */
    int nblocked;
    bb_blocked blocked[BB_PLAN_BLOCKED_MAX];
    char format[16];                 /* ContentFormat token of new items ("reel" ...) */
} bb_plan_settings;

int bb_plan_horizon_end(int horizon, int start, int custom_end);
int bb_plan_validate(const bb_plan_settings *s);                 /* BB_PV_* */
int bb_plan_blocked_validate(int start, int end, int kind, const char *note);   /* BB_PV_* */
int bb_plan_blocked_at(const bb_plan_settings *s, int day);      /* index of the first blocked range holding day, else -1 */
int bb_plan_mask_count(unsigned mask);

/* the stored plan record of the open brand (newest live "plan" entity) */
typedef struct bb_plan_entry { char content_id[37]; int slot; /* -1: no slot_date */ } bb_plan_entry;
typedef struct bb_plan_head {
    int present;
    char id[37];
    long long rev;
    char sha256[65];
    char zone[BB_PLAN_ZONE_BUF];     /* horizon.time_zone as stored */
    bb_plan_settings set;            /* parsed (unknown kinds kept raw) */
    int has_settings;                /* horizon parsed */
    int blocked_unreadable;          /* I02: a stored blocked range whose kind is not a schema-valid string: the settings
                                      * are shown, but saving / applying refuses "blocked_kind_unreadable" (never rewritten) */
    bb_plan_entry *items;             /* bbf_alloc'ed; nitems */
    int nitems;
    int pending_ops;
    char *data_json;                 /* owned copy of the head's data (preserved members), bbf_free */
} bb_plan_head;
int bb_plan_parse_list(const char *list_json, bb_plan_head *out);   /* newest live plan; 0 ok (present may be 0) */
void bb_plan_head_free(bb_plan_head *h);
/* new PlanData document: base data (may be NULL) with title, status (kept, "draft" when absent), horizon
 * {start_date, end_date, time_zone}, cadence {posts_per_week}, publishing_days, blocked_dates set from s; every other
 * member (items, derived_from, unknown members) kept verbatim. owned, NULL on error */
char *bb_plan_build_doc(const char *base_data_json, const bb_plan_settings *s, const char *zone, const char *title, bbf_error *err);
/* 1 when the head's stored settings equal s (no unsaved change) */
int bb_plan_settings_equal(const bb_plan_settings *a, const bb_plan_settings *b);

/* preview rows */
enum { BB_ROW_NEW = 0, BB_ROW_UNCHANGED = 1, BB_ROW_CONFLICT = 2 };
enum { BB_RC_NONE = 0, BB_RC_ON_BOARD,        /* unchanged: the plan's item is live on the board */
       BB_RC_BLOCKED,                         /* conflict: a stored plan item sits on a blocked date (kept, never moved) */
       BB_RC_MISSING,                         /* conflict: a stored plan item's content is deleted / not in this scope */
       BB_RC_TITLE_DUP,                       /* conflict: a new row's title equals an item already on the board */
       BB_RC_TITLE_INVALID };                 /* conflict: a new row's title is empty / too long / invalid UTF-8 */
typedef struct bb_plan_row {
    int kind, reason;                /* BB_ROW_*, BB_RC_* */
    int slot;                        /* day; -1 none */
    int blk;                         /* blocked range index for BB_RC_BLOCKED */
    int selectable, selected;
    char content_id[37];             /* unchanged / blocked / missing: the stored item; title dup: the board item */
    long long rev;                   /* the head the preview read (0: absent) */
    char sha256[65];
    char stage[40];
    const char *title;               /* borrowed: board row title or the draft title of the slot */
} bb_plan_row;
/* draft title of a slot (NULL: none yet) */
typedef const char *(*bb_plan_title_fn)(int slot, void *user);
/* rows in slot order; every stored item inside the horizon is accounted for; *skipped = publishing days skipped
 * because they are blocked. rows allocated (bbf_free); returns the row count or < 0 */
int bb_plan_build_rows(const bb_plan_settings *s, const bb_plan_head *h, const bb_cnt_row *board, int nboard, bb_plan_title_fn title_of,
                       void *user, bb_plan_row **out, int *skipped);
int bb_title_equal(const char *a, const char *b);   /* trimmed, ASCII case-insensitive, otherwise byte-equal */

/* OD-PL-01 system time zone: 0 ok (out = validated IANA id), else BBF_E_UNAVAILABLE with why ("no_icu", "unmapped",
 * "invalid", "dst_disabled", "unknown") */
int bb_plan_system_zone(char out[BB_PLAN_ZONE_BUF], char why[32]);
int bb_plan_zone_valid(const char *z);              /* common.v1 IanaTimeZone pattern, not Etc/Unknown */
void bb_plan_set_zone_override(const char *zone);   /* tests only: NULL restores the system answer */

/* ---------------------------------------------------------------- services on the open workspace */
char *bb_plan_list_json(const bb_content_service *s, bbf_error *err);
/* create (head NULL / not present) or update on the exact head; new ref returned */
int bb_plan_save(const bb_content_service *s, const bb_plan_head *head, const char *doc, char out_id[37], long long *new_rev,
                 char new_sha[65], bbf_error *err);
typedef struct bb_plan_approval_view {
    int loaded, rc;
    int effective, linked;
    int n;                           /* approvals listed (newest first, at most 4) */
    struct { char id[37], approver[96], state[32], granted_at[32]; long long rev; } a[4];
    char effective_id[37];           /* the effective approval bound to the head ("" none) */
} bb_plan_approval_view;
int bb_plan_approval(const bb_content_service *s, const char *plan_id, bb_plan_approval_view *out, bbf_error *err);
int bb_plan_approve_head(const bb_content_service *s, const char *plan_id, long long rev, const char *sha, const char *approver,
                         char out_id[37], bbf_error *err);
/* the plan application: selected NEW / conflict rows are created (planned), every row's read head and the plan base are
 * preconditions, the plan record gets the created items; approval_id may be NULL. created ids in out_ids (n entries) */
typedef struct bb_plan_apply_in {
    const bb_plan_row *rows;
    int nrows;
    const char *format;
    const bb_plan_head *head;        /* the stored plan the preview read (present 0: a new plan record) */
    const char *doc;                 /* the plan document to write (settings applied; items appended by storage) */
    const char *approval_id;
    const bb_cnt_row *board;         /* every board row the preview read: each must still be at that exact head */
    int nboard;
    const char *board_digest;        /* REQUIRED (I02): the digest of the snapshot the preview was built from */
} bb_plan_apply_in;
/* I02 the preview snapshot: board rows, the stored plan and the board digest from ONE storage read snapshot
 * (bbf_board_snapshot_json). 0 ok; board_too_large (BBF_E_STATE) and every other refusal returned unchanged, outs empty. */
typedef struct bb_plan_snapshot {
    bb_cnt_row *board;               /* bbf_alloc'ed */
    int nboard;
    bb_plan_head head;
    char digest[65];
    long long heads;                 /* content + plan records (live and deleted) the digest covers */
} bb_plan_snapshot;
int bb_plan_snapshot_load(const bb_content_service *s, bb_plan_snapshot *out, bbf_error *err);
void bb_plan_snapshot_free(bb_plan_snapshot *x);
int bb_plan_apply(const bb_content_service *s, const bb_plan_apply_in *in, char (*out_ids)[37], int *ncreated, int64_t *failed_index,
                  char out_plan_id[37], long long *plan_rev, bbf_error *err);
#endif
