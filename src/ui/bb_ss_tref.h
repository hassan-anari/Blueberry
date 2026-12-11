/* PH06-SS-I03 B — Subtitle Studio consumer of the shared transcript contract candidate (PR #115, NOT ADMITTED):
 * blueberry.subtitle_project.v1 transcript_ref verification (TRANSCRIPT_REF.md section 3, rules R0..R12 in their
 * normative order: the first failing rule decides the reason), reassembly (section 4) and word edits (section 5).
 * The executable reference is tools/contracts/transcript_ref.py at PR #115; the shared fixtures
 * contracts/v1/fixtures/transcript/{jcs,store,cases,projects}.json are consumed verbatim by
 * tests/subtitle_studio/ss_tref_conformance.c. Pure: no storage, no UI; the stored revisions are read through a callback.
 * Digests are taken on the stored TEXT with the core RFC 8785 canonicaliser (src/core/bbf_jcs.c), never on a cJSON
 * re-serialisation (jcs.json noncanonical_sha256 must never verify). */
#ifndef BB_SS_TREF_H
#define BB_SS_TREF_H
#include <stddef.h>
#include <cJSON.h>

#define BB_SS_TREF_BASIS "sha256-jcs-rfc8785"
#define BB_SS_TREF_MAX_PARTS 64
#define BB_SS_PROJECT_SCHEMA "blueberry.subtitle_project.v1"

/* returns the stored revision (document_id, rev) as owned JSON text {"sha256": <stored RevisionRef digest>, "data":
 * {content_id, doc_kind, schema, title, body}} (malloc; freed by the caller with free), or NULL when that exact revision
 * does not exist */
typedef char *(*bb_ss_tref_get_fn)(void *user, const char *document_id, long long rev);

typedef struct bb_ss_tref_result {
    int status;                      /* BBF_OK or the rule's status */
    char reason[40];                 /* rule reason ("" when OK): digest_basis, part_count, cross_content, ... */
    char detail[200];
    int nparts, nwords, nsegments;
    long long range_start_us, range_end_us;   /* -1 when the reassembled range is null (whole source) */
    char transcript_sha256[65];      /* compose digest SHA-256(JCS(reassembled)) */
} bb_ss_tref_result;

/* R0..R12. project_content_id may be NULL (no project check). On BBF_OK *out_whole (when out_whole != NULL) receives
 * the reassembled transcript.v1 body (owned cJSON); on refusal nothing is returned. */
int bb_ss_tref_verify(const cJSON *ref, const char *project_content_id, size_t snapshot_max_bytes, bb_ss_tref_get_fn get,
                      void *user, cJSON **out_whole, bb_ss_tref_result *res);
/* section 5 edits: duplicate_edit (FORMAT), unknown_word (VERIFY), edit_timing (FORMAT); reason "" when OK */
int bb_ss_tref_check_edits(const cJSON *edits, const cJSON *whole, char reason[40], char *detail, size_t dcap);
/* applies checked edits to the reassembled transcript in memory: text / start_us+end_us replaced, deleted words removed */
int bb_ss_tref_apply_edits(cJSON *whole, const cJSON *edits);
/* the edits that turn `source` into `edited` (both transcript.v1 bodies; words matched by stable id). BBF_E_ARG when
 * `edited` holds a word the source does not (an edit can never add a word). Owned array. */
int bb_ss_tref_diff(const cJSON *source, const cJSON *edited, cJSON **out_edits);
/* structural verdict on a subtitle_project.v1 body (the members, required set and additionalProperties of the PR #115
 * schema that a consumer relies on): BBF_OK or BBF_E_FORMAT with the member in why */
int bb_ss_project_check(const cJSON *body, char *why, size_t wcap);

/* SHA-256(JCS(v)) of JSON text (exact digits kept); BBF_OK / BBF_E_FORMAT */
int bb_ss_jcs_sha_text(const char *json, size_t len, char out[65]);
/* SHA-256(JCS(member)) / canonical byte length of a member of a JSON text object; member NULL = the whole value */
int bb_ss_jcs_member(const char *json, const char *member, char out_sha[65], size_t *out_len);
#endif
