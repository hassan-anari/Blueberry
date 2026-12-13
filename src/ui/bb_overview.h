/* PRV-R07 (Issue #136 PRV-016 / PRV-018) Overview read model and the plan-slot projection (owner: B-UI, internal).
 * Portable, read-only logic over the documents the accepted read models already return for the OPEN brand scope:
 *   - content_item list (bb_content_list_json, bb_cnt_rows_all) -> pipeline counts in the Board's own column grouping
 *     (bb_stage_column: the same six first columns the Board shows), recent / continue items, attention;
 *   - plan list (bb_plan_list_json) -> the APPLIED plan slots: every live plan record's items[] {content_id, slot_date}
 *     that bb_plan_apply wrote in its one batch (content created draft -> planned). Slot dates are Gregorian date-only
 *     strings (common.v1 Date): parsed to whole days, never shifted through a time zone;
 *   - calendar_entry list (bb_cal_rows_all) -> the week strip and the de-duplication of slots;
 *   - document list (one bbf_entity_list_json("document") read) -> local publication drafts and manually entered
 *     performance records, counted, never shown as published or as online metrics.
 * A plan slot is a LOCAL planning date of a content item, not a calendar_entry and not a scheduled publication: it is
 * projected (nothing is written, so there is never a second event or a duplicated write). A slot is dropped when its
 * content is deleted / not in this scope, archived (counted as hidden), already projected for that day by another plan
 * record, or already covered by a stored publication calendar_entry of the same content on that day.
 * Main (UI) thread only. */
#ifndef BB_OVERVIEW_H
#define BB_OVERVIEW_H
#include "bb_content.h"
#include "bb_calendar.h"

/* the Overview pipeline buckets: the Board's first six columns (Ideas = draft + planned, ...) */
#define BB_OVW_PIPE 6

typedef struct bb_ovw_slot {
    char content_id[37];
    char plan_id[37];
    int day;                          /* days since 1970-01-01 (Gregorian slot_date) */
    int row;                          /* index of the content row in the board array the projection was built from */
} bb_ovw_slot;

typedef struct bb_ovw_slot_stats {
    int items;                        /* plan items read (every live plan) */
    int projected;                    /* slots returned */
    int archived;                     /* hidden: content archived */
    int missing;                      /* hidden: content deleted / not in this scope / invalid reference */
    int undated;                      /* hidden: no valid slot_date */
    int duplicate;                    /* hidden: the same content + day already decided (another plan record repeats it) */
    int covered;                      /* hidden: a stored publication entry of that content covers the day */
    int plans;                        /* live plan records */
} bb_ovw_slot_stats;

/* project the applied slots of every live plan in plan_list_json onto the board rows (cal may be NULL / 0). Slots are
 * sorted by day, then content id (stable). out allocated (bbf_free), count returned (>= 0) or < 0 (list unreadable,
 * out NULL). stats may be NULL. */
int bb_ovw_plan_slots(const char *plan_list_json, const bb_cnt_row *board, int nboard, const bb_cal_entry *cal, int ncal,
                      bb_ovw_slot **out, bb_ovw_slot_stats *stats);

/* pipeline counts in the Board grouping over live (not deleted) rows; returns live rows counted. archived / published /
 * unknown (may be NULL) receive the other columns' counts. */
int bb_ovw_pipeline(const bb_cnt_row *rows, int n, int out[BB_OVW_PIPE], int *published, int *archived, int *unknown);

/* "Continue working": up to cap live rows that are not archived / published, newest updated_at first (ties: id), as
 * indices into rows; returns the number written */
int bb_ovw_recent(const bb_cnt_row *rows, int n, int *idx, int cap);

/* attention that the accepted read models already state: sync refusals / conflicts / blocked ops of a row, or review
 * content without an effective approval (approval[i] = 1 when row i is in review and has no effective approval; NULL:
 * not known). Returns how many rows need attention; idx (may be NULL) receives the first cap. */
int bb_ovw_attention(const bb_cnt_row *rows, int n, const unsigned char *review_unapproved, int *idx, int cap);

/* local documents of the scope (one document list): live publication drafts (blueberry.publication_draft.v1, Instagram)
 * bound to a live content row, and the content rows that have one; live performance records (manual entries). 0 ok,
 * < 0 the list is unreadable. */
typedef struct bb_ovw_docs {
    int pub_drafts;                   /* live local publication drafts of live content */
    int pub_contents;                 /* content items with at least one */
    int perf_records;                 /* live performance records (blueberry.performance_record.v1, manual entry) */
    int perf_contents;
} bb_ovw_docs;
int bb_ovw_docs_count(const char *doc_list_json, const bb_cnt_row *rows, int n, bb_ovw_docs *out);

/* first index of the live row with this id, else -1 */
int bb_ovw_row_of(const bb_cnt_row *rows, int n, const char *id);
#endif
