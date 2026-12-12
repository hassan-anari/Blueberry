/* Discovery research workspace model (PH04-DISC-I01; owner: B-UI, internal). DISC-01 Research, DISC-02 Inspiration
 * library and DISC-03 Reference detail read and write the brand's LOCAL research records through the PROPOSED storage
 * API (include/bbf/bbf_storage_research.h, workspace schema step 10) on the live REQ-9 context (bb_content_svc: the
 * open workspace + brand). No second store, no cache that outlives a scope change, no provider, no network: every
 * value shown is what the user entered, read back from storage; every refusal is the storage status.
 *
 * Planning handoff: a session's READY findings and its sources are prepared as a BriefData delta of the session's
 * content item and written only through the Content Workspace brief write (bb_brief_save: exact base, the store's
 * authority). Existing brief text is never overwritten; references are appended (https only, <= 20, no duplicates).
 * Main (UI) thread only. */
#ifndef BB_DISCOVERY_H
#define BB_DISCOVERY_H
#include "bb_content.h"

#define BB_RS_LABEL_MAX_CP 500
#define BB_RS_LABEL_BUF (BB_RS_LABEL_MAX_CP * 4 + 8)
#define BB_RS_SHORT_BUF (200 * 4 + 8)          /* session title / topic, author label, finding topic */
#define BB_RS_URL_BUF 2056
#define BB_RS_SESSION_SOURCES 200
#define BB_RS_FINDING_SOURCES 20

/* content intents of a finding (storage tokens, in this order) */
enum { BB_RS_INTENT_HOOK = 0, BB_RS_INTENT_FORMAT, BB_RS_INTENT_STORY, BB_RS_INTENT_FACT, BB_RS_INTENT_AUDIENCE, BB_RS_INTENT_CTA,
       BB_RS_INTENT_OBSERVATION, BB_RS_INTENT_OTHER, BB_RS_INTENT_COUNT };
const char *bb_rs_intent_name(int i);         /* "hook" ... */
int bb_rs_intent_of(const char *token);       /* BB_RS_INTENT_*, unknown -> BB_RS_INTENT_OTHER */
enum { BB_RS_MEDIA_REEL = 0, BB_RS_MEDIA_IMAGE, BB_RS_MEDIA_CAROUSEL, BB_RS_MEDIA_ARTICLE, BB_RS_MEDIA_VIDEO, BB_RS_MEDIA_OTHER,
       BB_RS_MEDIA_UNKNOWN, BB_RS_MEDIA_COUNT };
const char *bb_rs_media_name(int m);
int bb_rs_media_of(const char *token);
enum { BB_RS_AVAIL_NOT_CHECKED = 0, BB_RS_AVAIL_REACHABLE, BB_RS_AVAIL_UNREACHABLE, BB_RS_AVAIL_COUNT };
const char *bb_rs_avail_name(int a);
int bb_rs_avail_of(const char *token);
enum { BB_RS_METRIC_VIEWS = 0, BB_RS_METRIC_LIKES, BB_RS_METRIC_COMMENTS, BB_RS_METRIC_SAVES, BB_RS_METRIC_SHARES, BB_RS_METRIC_COUNT };
const char *bb_rs_metric_name(int m);

typedef struct bb_rs_session {
    char id[37], sha256[65];
    long long rev;
    char title[BB_RS_SHORT_BUF], topic[2008], updated_at[32], created_at[32];
    int archived;
    char content_id[37];                       /* "" = no planning target */
    int nsrc;
    char (*src)[37];                           /* allocated: nsrc ids (bb_rs_sessions_free) */
    int has_notes;
    char *data_json;                           /* owned: the head's data (members preserved on write) */
} bb_rs_session;

typedef struct bb_rs_source {
    char id[37], sha256[65];
    long long rev;
    int deleted;
    char url[BB_RS_URL_BUF], key[BB_RS_URL_BUF];
    char label[BB_RS_LABEL_BUF], author[BB_RS_SHORT_BUF];
    int media, avail, verified;
    long long metric[BB_RS_METRIC_COUNT];      /* -1 = not provided (never shown as 0) */
    int metrics_user;                          /* metrics_basis == user_entered */
    char observed_on[11], checked_on[11], created_at[32], updated_at[32];
    char tags[256];                            /* "#a #b" for display */
    char *note;                                /* owned ("" when none) */
    char *data_json;                           /* owned */
} bb_rs_source;

typedef struct bb_rs_finding {
    char id[37], sha256[65], session_id[37];
    long long rev;
    char topic[BB_RS_SHORT_BUF];
    int intent, ready;
    int nsrc;
    char src[BB_RS_FINDING_SOURCES][37];
    char *text;                                /* owned */
    char *data_json;                           /* owned */
} bb_rs_finding;

/* list parsing (the arrays bb_rs_list_json assembles from bbf_research_list_json pages); count (>= 0) or < 0 (out NULL) */
int bb_rs_sessions_parse(const char *json, bb_rs_session **out);
int bb_rs_sources_parse(const char *json, bb_rs_source **out);
int bb_rs_findings_parse(const char *json, bb_rs_finding **out);
void bb_rs_sessions_free(bb_rs_session *a, int n);
void bb_rs_sources_free(bb_rs_source *a, int n);
void bb_rs_findings_free(bb_rs_finding *a, int n);
int bb_rs_source_find(const bb_rs_source *a, int n, const char *id);   /* index or -1 */

/* data documents (blueberry.research.*.v1). Text is validated (strict UTF-8, limits) and never truncated: a refusal
 * answers NULL with err BBF_E_ARG / BBF_E_FORMAT. base (may be NULL) keeps every member not named here. */
char *bb_rs_session_data(const char *base, const char *title, const char *topic, int archived, const char *content_id,
                         const char *add_source, const char *remove_source, bbf_error *err);
typedef struct bb_rs_source_in {
    const char *url, *label, *author, *note;
    int media;                                  /* BB_RS_MEDIA_* */
    const char *views, *likes;                  /* user-typed digits ("" = not provided) */
    const char *tags;                           /* space separated, "#" optional */
} bb_rs_source_in;
char *bb_rs_source_new(const bb_rs_source_in *in, const char *today, bbf_error *err);   /* today: YYYY-MM-DD (observed_on) */
/* edit of a stored source: avail / verified < 0 keep; note NULL keep */
char *bb_rs_source_edit(const char *base, int avail, int verified, const char *note, const char *today, bbf_error *err);
char *bb_rs_finding_data(const char *base, const char *session_id, const char *topic, int intent, const char *text, int ready,
                         const char *const *sources, int nsources, bbf_error *err);

/* planning handoff: the BriefData document to write for the session's content item. base_brief NULL = new brief.
 * Fills topic / hook / audience / cta from the session topic and the first READY finding of each intent ONLY where
 * the brief has no text yet; appends {label,url} references of the cited (and session) sources that are https, live
 * and not already referenced, up to 20. report (may be NULL) counts what it did. owned JSON or NULL (err). */
typedef struct bb_rs_handoff_report {
    int filled;                    /* brief members filled */
    int kept;                      /* brief members left as the user wrote them */
    int refs_added, refs_present, refs_skipped_http, refs_skipped_missing, refs_over_limit;
    int ready_findings;
} bb_rs_handoff_report;
char *bb_rs_handoff_build(const char *base_brief, const char *content_id, const bb_rs_session *sess, const bb_rs_finding *f, int nf,
                          const bb_rs_source *src, int nsrc, bb_rs_handoff_report *report, bbf_error *err);

/* local search over saved references (no network): case-insensitive ASCII + exact UTF-8 substring over label,
 * author, note, url and tags; Persian ي/ك folded to ی/ک, ZWNJ ignored. 1 = match. */
int bb_rs_source_matches(const bb_rs_source *s, const char *query);

/* storage calls on the live scope (statuses unchanged). bb_rs_list_json walks the bounded pages of
 * bbf_research_list_json (PH04-DISC-I02) to the end and answers one JSON array of the traversal's snapshot */
char *bb_rs_list_json(const bb_content_service *s, const char *kind, int include_deleted, bbf_error *err);
int bb_rs_create(const bb_content_service *s, const char *kind, const char *data, char out_id[37], bbf_error *err);
int bb_rs_update(const bb_content_service *s, const char *kind, const char *id, long long base_rev, const char *base_sha,
                 const char *data, long long *new_rev, bbf_error *err);
int bb_rs_delete(const bb_content_service *s, const char *kind, const char *id, long long base_rev, const char *base_sha, bbf_error *err);
#endif
