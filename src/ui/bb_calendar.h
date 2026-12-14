/* PLAN-02 Calendar model (PH03-W03-A; owner: B-UI, internal). The calendar reads and writes the ONE canonical
 * calendar_entry model of the open brand scope through the admitted native storage contract (bbf_storage_sync.h 1.4.0:
 * bbf_entity_list/create/update/delete_json on the live REQ-9 context, the same service as the Content Workspace).
 * No new ABI, no wire change, no second store, no cache that outlives a scope change.
 *
 * What this version writes (domain.v1 CalendarEntryData, built and checked here because storage keeps entity data
 * verbatim): ALL-DAY filming / editing / approval entries {kind, all_day:true, start_date, end_date, content_id|null,
 * title|null?, depends_on[]} with Gregorian dates. A move rewrites only start_date / end_date of the stored data (every
 * other member byte-for-byte the same value); create / move / delete are bound to the exact base rev + sha256 the user
 * saw, a stale base is the storage refusal (BBF_E_CONFLICT), never retried.
 *
 * What it never writes: timed entries (ScheduledTime needs IANA zone resolution, PRE-01 / OD-PL-01: never a guessed UTC,
 * never a silently resolved DST time), publication entries, custom / unknown kinds, content_item (no stage transition,
 * no approval grant: an "approval" entry is a date, not an approval), plans, blocked dates.
 *
 * Authority (OD-PO-03 / OD-PL-04, Issue #79): a write is admitted only on an UNLINKED local workspace (sync link_state
 * "local", the unlinked local owner who retains offline use). A linked workspace, or one whose link state cannot be
 * read, is read-only until the coordinated I02 authority (effective permission, server reauthorisation of queued
 * writes) is integrated. The check is re-read from storage before every write, here in the model, not only in the UI.
 * Main (UI) thread only. */
#ifndef BB_CALENDAR_H
#define BB_CALENDAR_H
#include "bb_content.h"

/* CalendarEntryData.kind (domain.v1; extensible enum: an unknown token is shown as custom, data kept verbatim) */
enum { BB_CALK_FILMING = 0, BB_CALK_EDITING, BB_CALK_APPROVAL, BB_CALK_PUBLICATION, BB_CALK_CUSTOM, BB_CALK_COUNT };
const char *bb_cal_kind_name(int kind);               /* "filming" ... "custom" */
int bb_cal_kind_of(const char *name);                 /* BB_CALK_*; unknown token -> BB_CALK_CUSTOM */
int bb_cal_kind_creatable(int kind);                  /* filming / editing / approval (all-day only) */

#define BB_CAL_DEPS_MAX 20                            /* CalendarEntryData.depends_on maxItems */
#define BB_CAL_SPAN_MAX 31                            /* longest all-day span this page creates (days) */

/* Gregorian calendar dates as days since 1970-01-01 (bb_days_from_civil). Strict "YYYY-MM-DD" (common.v1 Date, a real
 * day of a year 1..9999); 0 ok, < 0 not a date. */
int bb_cal_date_parse(const char *s, int *days);
void bb_cal_date_fmt(int days, char out[11]);
/* Jalali month helpers over the validated converter (bb_to_jalali / bb_from_jalali): first day (days since epoch) of
 * Jalali month jy/jm and its length; 0 ok, < 0 outside the converter's range */
int bb_cal_jalali_month(int jy, int jm, int *first_day, int *length);
int bb_cal_greg_month_len(int y, int m);

/* one calendar_entry envelope as the calendar reads it */
typedef struct bb_cal_entry {
    char id[37];
    long long rev;
    char sha256[65];
    int deleted;
    int kind;                         /* BB_CALK_* */
    char kind_raw[66];                /* the stored token (shown for an unknown kind) */
    int all_day;
    int dated;                        /* start (and end) known: start_day..end_day are meaningful */
    int start_day, end_day;           /* days since epoch; all-day: start_date .. end_date (end null = start) */
    char local[40], zone[72];         /* timed: ScheduledTime.local and .time_zone exactly as stored (never resolved) */
    char content_id[37];              /* "" = no content (null) */
    int has_title;
    char title[BB_TITLE_BUF];
    int ndeps;
    char deps[BB_CAL_DEPS_MAX][37];
    int deps_unfit;                   /* depends_on missing / not an array of Uuids / over 20 */
    int editable_shape;               /* all-day, creatable kind, valid dates and refs: this version may move it */
    int pending_ops;
    long long synced_rev;
    int refused, conflicts, blocked;  /* outbox outcomes of revisions the server never acknowledged */
    char refused_reason[96];
    char *data_json;                  /* owned copy of the head's data (bbf_free via bb_cal_entries_free) */
} bb_cal_entry;
/* every entry of a list (bbf_entity_list_json("calendar_entry")), allocated; count (>= 0) or < 0 (out NULL) */
int bb_cal_rows_all(const char *list_json, bb_cal_entry **out);
void bb_cal_entries_free(bb_cal_entry *e, int n);
int bb_cal_find(const bb_cal_entry *e, int n, const char *id);   /* index or -1 */

/* new all-day entry data: kind creatable, content_id NULL/"" or a Uuid, title NULL/"" (none) or 1..500 code points,
 * start <= end, end - start < BB_CAL_SPAN_MAX, deps unique Uuids (<= 20). owned JSON, NULL with err (BBF_E_ARG /
 * BBF_E_FORMAT) */
char *bb_cal_build_new(int kind, const char *content_id, const char *title, int start_day, int end_day,
                       const char *const *deps, int ndeps, bbf_error *err);
/* move: the stored data with start_date / end_date set to new_start .. new_start + (end - start); refused (BBF_E_STATE)
 * for an entry this version may not move (timed, publication, custom, invalid data) */
char *bb_cal_build_move(const bb_cal_entry *e, int new_start, bbf_error *err);

/* depends_on check of placing entry idx at [new_start, new_end] (an entry that is not moving: its own dates).
 *  B depends on A: B must not start before A ends (B.start < A.end is a violation; the same day is allowed).
 *  Checked both ways: idx's own dependencies, and every live entry that depends on idx.
 *  unresolved: a reference that is not a live entry of this scope, or whose dates cannot be compared without a time zone
 *  (a timed entry): reported as such, never guessed. */
typedef struct bb_cal_dep_report {
    int violations;                   /* ordering violations */
    int unresolved;                   /* references that cannot be checked */
    int first_other;                  /* index of the first violating counterpart (-1 none) */
    int first_is_dependent;           /* 1: the counterpart depends on idx; 0: idx depends on it */
} bb_cal_dep_report;
void bb_cal_dep_check(const bb_cal_entry *e, int n, int idx, int new_start, int new_end, bb_cal_dep_report *out);

/* authority for writes (see header comment) */
enum { BB_CAL_AUTH_LOCAL = 0, BB_CAL_AUTH_LINKED, BB_CAL_AUTH_UNKNOWN };
int bb_cal_authority(const bb_content_service *s, char link_state[24]);

/* storage calls on the live scope (statuses unchanged). Every write first re-reads the authority and answers
 * BBF_E_FORBIDDEN on anything but BB_CAL_AUTH_LOCAL. */
char *bb_cal_list_json(const bb_content_service *s, bbf_error *err);
int bb_cal_sync(const bb_content_service *s, bb_cal_entry *e, int n, int *refused_total, int *conflict_total, bbf_error *err);
int bb_cal_create(const bb_content_service *s, const char *data_json, char out_id[37], bbf_error *err);
int bb_cal_update(const bb_content_service *s, const char *id, long long base_rev, const char *base_sha256, const char *data_json,
                  long long *new_rev, bbf_error *err);
int bb_cal_delete(const bb_content_service *s, const char *id, long long base_rev, const char *base_sha256, bbf_error *err);
#endif
