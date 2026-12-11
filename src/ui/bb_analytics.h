/* PH08-ANL-I01 local Analytics and content performance model (owner: Phase 08 analytics slice; B-UI conventions).
 * Works on the ONE canonical content model of the open workspace (bb_content.h service, bbf_storage_sync.h entity API):
 *
 *  - a performance record is ONE revisioned `document` child of a content item (domain.v1 DocumentData, doc_kind
 *    "note", schema BB_ANL_SCHEMA). A content item has any number of records (observation snapshots). There is no
 *    second database and no cache that outlives a scope change. Every update states its exact base (rev + sha256);
 *    storage keeps every earlier revision (history), so a revised observation never erases the original.
 *  - every record binds the EXACT content identity it was entered against (content id + content revision + digest).
 *  - metrics are values the user read from a source and confirmed (provenance "manual_entry", verified = true). A metric
 *    that was not provided is JSON null and stays "not provided": it is never read as 0. An observed 0 is a value.
 *  - calculations are integer and deterministic (parts per million, round half up) and always carry their numerator and
 *    denominator; a missing part or a zero denominator makes the result UNAVAILABLE with that reason.
 *  - comparisons are observational (same format, similar post age, stated sample size); findings never claim a cause.
 *  - BB_ANL_SCHEMA is proposal ANL-CR-01 (not admitted): records are written only in never-linked local workspaces.
 *  - nothing here connects an account, calls a provider or fetches Instagram Insights; those states are BLOCKED.
 * Main (UI) thread only (the context's store handle belongs to it). */
#ifndef BB_ANALYTICS_H
#define BB_ANALYTICS_H
#include "bb_content.h"
#include <stddef.h>

#define BB_ANL_SCHEMA "blueberry.performance_record.v1"      /* ANL-CR-01 proposal (CONTRACT_PROPOSALS.md) */
#define BB_ANL_FINDINGS_SCHEMA "blueberry.analytics_findings.v1"   /* ANL-CR-02 proposal */
#define BB_ANL_DOC_KIND "note"
#define BB_ANL_PLATFORM "instagram"
#define BB_ANL_SOURCE_MANUAL "manual_entry"

#define BB_ANL_METRIC_MAX 1000000000000LL   /* 10^12: larger counts are refused as implausible input */
#define BB_ANL_REF_MAX_CP 500               /* provenance reference text, code points */
#define BB_ANL_REF_BUF (BB_ANL_REF_MAX_CP * 4 + 8)
#define BB_ANL_REMOTE_MAX 128               /* PublicationRef.remote_media_id maxLength */
#define BB_ANL_AGE_TOL_DAYS 3               /* cohort: post age at observation within +-3 days */
#define BB_ANL_MIN_COHORT 3                 /* fewer comparable records: no ratio, "too few" */
#define BB_ANL_HIGH_PPM 1500000LL           /* finding: >= 1.5x the cohort median */
#define BB_ANL_LOW_PPM 667000LL             /* finding: <= 0.667x the cohort median */

/* user-verified counts (Instagram Insights names; nothing here is fetched) */
enum { BB_ANL_M_VIEWS = 0, BB_ANL_M_REACH, BB_ANL_M_LIKES, BB_ANL_M_COMMENTS, BB_ANL_M_SHARES, BB_ANL_M_SAVES,
       BB_ANL_M_PROFILE_VISITS, BB_ANL_M_FOLLOWS, BB_ANL_M_COUNT };
const char *bb_anl_metric_name(int m);     /* "views" ... (JSON member, i18n "anl.m.<name>") */
int bb_anl_metric_of(const char *name);    /* BB_ANL_M_* or -1 */

/* ---------------------------------------------------------------- calendar dates ("YYYY-MM-DD", proleptic Gregorian) */
/* days since 1970-01-01 of a valid date; 0 ok, -1 malformed or not a calendar date (2026-02-29 is refused) */
int bb_anl_date_parse(const char *ymd, long long *days);
void bb_anl_date_format(long long days, char out[11]);
/* today's local calendar date (machine clock and zone) */
long long bb_anl_today(void);

/* ---------------------------------------------------------------- counts typed by the user */
/* "" / spaces = not provided (returns 0); digits (ASCII, Persian U+06F0-9, Arabic-Indic U+0660-9) with optional
 * grouping (",", U+066C, U+060C, spaces) = a value (returns 1, *v set); anything else, a sign, a decimal point or a value
 * above BB_ANL_METRIC_MAX = invalid (returns -1) */
int bb_anl_parse_count(const char *text, long long *v);

/* ---------------------------------------------------------------- record */
typedef struct bb_anl_fields {
    char period_start[11], period_end[11];   /* inclusive observation period (required) */
    char observed_on[11];                    /* date the values were read (required, >= period_end) */
    char published_on[11];                   /* user-provided publication date ("" = not provided) */
    char remote_id[BB_ANL_REMOTE_MAX * 4 + 8];   /* user-provided Instagram media id ("" = not provided) */
    char reference[BB_ANL_REF_BUF];          /* where the values were read (provenance note) */
    int verified;                            /* the user confirmed they read these values themselves */
    int has[BB_ANL_M_COUNT];                 /* 0 = not provided (null), 1 = value */
    long long val[BB_ANL_M_COUNT];
} bb_anl_fields;
int bb_anl_fields_equal(const bb_anl_fields *a, const bb_anl_fields *b);

enum { BB_ANL_V_OK = 0, BB_ANL_V_DATE, BB_ANL_V_PERIOD_ORDER, BB_ANL_V_OBSERVED_BEFORE_END, BB_ANL_V_FUTURE,
       BB_ANL_V_PUBLISHED_AFTER, BB_ANL_V_NOT_VERIFIED, BB_ANL_V_NO_METRIC, BB_ANL_V_METRIC, BB_ANL_V_REFERENCE,
       BB_ANL_V_REMOTE_ID, BB_ANL_V_IDENTITY, BB_ANL_V_COUNT };
/* validation of what the user entered; today < 0 skips the future check. *bad_metric (may be NULL) = metric index */
int bb_anl_fields_check(const bb_anl_fields *f, long long today, int *bad_metric);

typedef struct bb_anl_record {
    char id[37];
    long long rev;
    char sha256[65];
    int pending_ops, deleted;
    char updated_at[32];
    char content_id[37];
    long long content_rev;                   /* the content revision the record was entered against */
    char content_sha256[65];
    char source[32];                         /* provenance source ("manual_entry") */
    char entered_at[32];
    int unfit;                               /* a stored member cannot be held by the editor (shown, never rewritten) */
    bb_anl_fields f;
    long long d_start, d_end, d_obs, d_pub;  /* parsed dates (d_pub = -1: not provided) */
    char *data_json;                         /* owned copy of the head data (other members preserved on write) */
} bb_anl_record;
/* parse one DocumentData; 0 ok, < 0 not a performance record, 1 parsed but unfit */
int bb_anl_record_parse_data(const char *data_json, bb_anl_record *r);
/* every live performance record of the list (bbf_entity_list_json("document")); content_id NULL = all contents.
 * Allocated (bb_anl_records_free); returns the count (>= 0) or < 0. Order: content id, then observed date, period end,
 * id (deterministic). */
int bb_anl_records_of(const char *doc_list_json, const char *content_id, bb_anl_record **out);
void bb_anl_records_free(bb_anl_record *r, int n);
/* new DocumentData: base (NULL = new record) keeps every member it has; content_id / doc_kind / schema / content
 * identity are set on create only (immutable after); the rest is written from f. *why = BB_ANL_V_*. owned or NULL. */
char *bb_anl_record_build(const char *base_data_json, const char *content_id, long long content_rev,
                          const char *content_sha256, const bb_anl_fields *f, long long today, const char *entered_at,
                          int *why, bbf_error *err);

/* ---------------------------------------------------------------- calculations */
enum { BB_ANL_C_ENGAGEMENT = 0,   /* (likes + comments + shares + saves) / reach */
       BB_ANL_C_SAVE_RATE,        /* saves / reach */
       BB_ANL_C_SHARE_RATE,       /* shares / reach */
       BB_ANL_C_VIEWS_PER_REACH,  /* views / reach */
       BB_ANL_C_FOLLOW_RATE,      /* follows / profile visits */
       BB_ANL_C_COUNT };
enum { BB_ANL_R_OK = 0, BB_ANL_R_MISSING_NUM, BB_ANL_R_MISSING_DEN, BB_ANL_R_ZERO_DEN };
typedef struct bb_anl_ratio {
    int state;                   /* BB_ANL_R_* */
    long long num, den;          /* exact parts (num valid when every numerator part was provided) */
    long long ppm;               /* num / den in parts per million, round half up (state OK only) */
    int missing;                 /* first missing metric (BB_ANL_M_*), -1 none */
    int den_metric;              /* the denominator metric */
} bb_anl_ratio;
const char *bb_anl_calc_name(int c);    /* "engagement_rate" ... */
int bb_anl_calc(const bb_anl_fields *f, int c, bb_anl_ratio *out);
/* exact ppm of a / b (b > 0), round half up; -1 when b <= 0 or out of range */
long long bb_anl_ppm(long long a, long long b);
/* "1.90%" (percent, 2 decimals) or "2.40x" (ratio) from ppm, ASCII digits (caller localizes) */
void bb_anl_fmt_percent(long long ppm, char *out, size_t cap);
void bb_anl_fmt_ratio(long long ppm, char *out, size_t cap);

/* ---------------------------------------------------------------- summaries and comparisons */
/* one content item's representative record in a range: the latest record whose period lies ENTIRELY in [from, to]
 * (inclusive); latest = observed date, then period end, then revision, then id */
typedef struct bb_anl_entry {
    const bb_anl_record *rec;    /* borrowed */
    char content_id[37];
    char title[256];
    char format[16];             /* ContentFormat of the content item */
    long long content_head_rev;  /* the content's current head revision (identity drift when != rec->content_rev) */
    int age_days;                /* observed - published; -1 when the publication date was not provided */
} bb_anl_entry;
typedef struct bb_anl_metric_sum {
    int n_present, n_total;      /* entries reporting the metric / entries in the set */
    long long sum;               /* sum of the reported values (n_present > 0) */
    long long median_x2;         /* twice the median of the reported values (exact for even counts) */
} bb_anl_metric_sum;
typedef struct bb_anl_summary {
    long long from, to;          /* inclusive range (days) */
    int records_total;           /* records of the scope */
    int records_in_range;        /* records whose period lies in the range */
    int partial_overlap;         /* records whose period crosses a range boundary (excluded, counted) */
    int entries;                 /* content items with a record in the range */
    int contents_without;        /* live content items with no record in the range */
    int identity_drift;          /* entries recorded against an older content revision */
    bb_anl_metric_sum m[BB_ANL_M_COUNT];
    bb_anl_ratio engagement;     /* pooled: sum of numerators / sum of reach over entries reporting every part */
    int engagement_n;            /* entries contributing to the pooled engagement */
} bb_anl_summary;
/* content rows: the scope's live content items (id/title/format/head rev) */
typedef struct bb_anl_content { char id[37], title[256], format[16]; long long rev; char sha256[65]; int deleted; } bb_anl_content;
/* selects entries (out has room for ncontent) and fills the summary; returns the entry count */
int bb_anl_select(const bb_anl_record *recs, int nrec, const bb_anl_content *contents, int ncontent, long long from,
                  long long to, bb_anl_entry *out, bb_anl_summary *sum);
/* cohort comparison of entries[i] on metric m: other entries of the same format with a publication date, post age
 * within BB_ANL_AGE_TOL_DAYS and the metric reported */
enum { BB_ANL_K_OK = 0, BB_ANL_K_NO_VALUE, BB_ANL_K_NO_PUBLISHED, BB_ANL_K_SMALL, BB_ANL_K_ZERO_MEDIAN };
typedef struct bb_anl_cohort {
    int state;                   /* BB_ANL_K_* */
    int n;                       /* comparable records */
    long long value;             /* this entry's value */
    long long median_x2;         /* twice the cohort median */
    long long ratio_ppm;         /* value / median (state OK) */
} bb_anl_cohort;
int bb_anl_compare(const bb_anl_entry *entries, int n, int i, int m, bb_anl_cohort *out);
/* median of v[0..n) (sorted copy), doubled; 0 when n == 0 */
long long bb_anl_median_x2(const long long *v, int n);

/* ---------------------------------------------------------------- structured findings */
enum { BB_ANL_F_ABOVE = 0,       /* metric >= 1.5x the cohort median */
       BB_ANL_F_BELOW,           /* metric <= 0.667x the cohort median */
       BB_ANL_F_SMALL_COHORT,    /* fewer than BB_ANL_MIN_COHORT comparable records: no comparison */
       BB_ANL_F_NO_PUBLISHED,    /* publication date not provided: no age-normalized comparison */
       BB_ANL_F_RATE_UNAVAILABLE,/* engagement rate unavailable (missing part or zero reach) */
       BB_ANL_F_IDENTITY_DRIFT,  /* recorded against an older content revision */
       BB_ANL_F_NO_RECORD,       /* live content items without a record in the range (one finding, counted) */
       BB_ANL_F_COUNT };
typedef struct bb_anl_finding {
    int kind;                    /* BB_ANL_F_* */
    int entry;                   /* index into entries, -1 for scope findings */
    int metric;                  /* BB_ANL_M_* or -1 */
    long long n1, n2;            /* numbers the sentence names */
    bb_anl_cohort cohort;
    bb_anl_ratio rate;
} bb_anl_finding;
const char *bb_anl_finding_name(int kind);   /* "above_cohort" ... (i18n "anl.f.<name>") */
/* deterministic findings on metric m (views by default in the UI); returns the count written (<= cap) */
int bb_anl_findings(const bb_anl_entry *entries, int n, const bb_anl_summary *sum, int m, bb_anl_finding *out, int cap);
/* the findings as BB_ANL_FINDINGS_SCHEMA JSON (owned, bbf_free): every figure carries its record identity */
char *bb_anl_findings_json(const bb_anl_entry *entries, int n, const bb_anl_summary *sum, int m, const bb_anl_finding *f,
                           int nf, const char *workspace_id, const char *brand_id);

/* ---------------------------------------------------------------- service on the live context (bb_content_svc()) */
/* records are written only in a never-linked local workspace (ANL-CR-01); NULL = writable, else the i18n reason key */
const char *bb_anl_write_block(const bb_content_service *s);
char *bb_anl_doc_list_json(const bb_content_service *s, bbf_error *err);
/* live content items of the scope (allocated, bbf_free); count or < 0 */
int bb_anl_contents(const bb_content_service *s, bb_anl_content **out, bbf_error *err);
/* create (base_rev == 0) or update(base_rev, base_sha256) a record document; the write gate is applied first */
int bb_anl_record_save(const bb_content_service *s, const char *record_id, long long base_rev, const char *base_sha256,
                       const char *data_json, char out_id[37], long long *new_rev, char new_sha[65], bbf_error *err);
int bb_anl_autosave(const bb_content_service *s, const char *record_id, long long base_rev, const char *base_sha256,
                    const char *data_json, bbf_error *err);
typedef struct bb_anl_autosave_rec {
    int present, stale;
    long long base_rev;
    char base_sha256[65];
    long long updated_ms;
    char *data_json;             /* owned */
} bb_anl_autosave_rec;
int bb_anl_autosave_find(const bb_content_service *s, const char *record_id, bb_anl_autosave_rec *out, bbf_error *err);
void bb_anl_autosave_free(bb_anl_autosave_rec *r);
int bb_anl_autosave_discard(const bb_content_service *s, const char *record_id, bbf_error *err);
#endif
