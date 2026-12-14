/* Media workflow model (PH06-MA-I01; owner: Media workflow task, compiled into B-UI's bb_ui only in the isolated
 * engineering configuration -DBB_ENG_MEDIA_WORKFLOW=ON). Main (UI) thread unless stated otherwise.
 *
 * Everything here is the real product path; nothing is a mockup:
 *   - package availability (MA-01/04) is read from the real package manager: bbf_pkg_list_json (state, manifest_sha256)
 *     and bbf_pkg_verify. A package is usable only when the EXACT pinned (package_id, version, manifest_sha256) is
 *     installed, active and verifies; any other installed version/bytes is INCOMPATIBLE and is never substituted;
 *   - assets (MA-01) are registered with the admitted external-asset registry (bbf_asset_register: path + SHA-256; the
 *     user's file is never moved, copied or modified) and attached to a content item;
 *   - a transcription (MA-02/04) is one host job (bbf_host_submit, owner module.media) running the accepted
 *     Media->PCM->ASR sequence (bb_mt_reader per-reader cancel + bb_mpcm adapter + asr@1 transcribe through
 *     bbf_host_engine_call with the exact model_pin): bb_media_run.c;
 *   - job records (MA-03) are persisted with the admitted workspace-settings mechanism (no migration, no new job-state
 *     contract): one JSON record per job under "media.job.<id>" and the ordered id index "media.jobs";
 *   - the transcript (MA-05/06) is a domain.v1 `document` (doc_kind "transcript", schema "blueberry.transcript.v1",
 *     body = the engine's validated transcript, absolute microsecond times, confidence null preserved) attached to the
 *     asset's content item. Re-transcription always creates a NEW document; an existing transcript (and therefore any
 *     Subtitle Studio project made from it) is never updated by this module. */
#ifndef BB_MEDIA_H
#define BB_MEDIA_H
#include "bbf/bbf_core.h"
#include <stddef.h>
#include <stdint.h>

struct bbf_store;
struct bbf_pkgmgr;
struct bbf_scope;

/* ------------------------------------------------------------------ exact identities */
typedef struct bb_ma_pin { char package_id[129], version[65], manifest_sha256[65]; } bb_ma_pin;
enum { BB_MA_DEP_RUNTIME = 0, BB_MA_DEP_MEDIA, BB_MA_DEP_ASR, BB_MA_DEP_COUNT };
const bb_ma_pin *bb_ma_dep_pin(int which);            /* runtime.ffmpeg-min 8.1.4-bb.4, module.media 1.1.1, module.asr 1.1.0 */
#define BB_MA_MAX_MODELS 8
typedef struct bb_ma_model_decl { bb_ma_pin pin; const char *languages; /* "fa" | "en,fa" */ const char *name_en, *name_fa; } bb_ma_model_decl;
int bb_ma_model_decls(const bb_ma_model_decl **out); /* the accepted (issued) model identities; returns the count */

/* ------------------------------------------------------------------ dependency gate (MA-01) */
enum {
    BB_MA_DEP_OK = 0,           /* exact pin installed, active, verified */
    BB_MA_DEP_MISSING,          /* not installed (no version of the package) */
    BB_MA_DEP_UNVERIFIED,       /* the pinned version is present but verification is pending or failed */
    BB_MA_DEP_INCOMPATIBLE,     /* only other versions/bytes are installed (never substituted) */
    BB_MA_DEP_INACTIVE,         /* the pinned version is installed but another version is active */
    BB_MA_DEP_UNKNOWN           /* the package manager is unavailable: nothing can be claimed */
};
typedef struct bb_ma_dep {
    bb_ma_pin pin;
    int state;                  /* BB_MA_DEP_* */
    char found_version[65], found_sha256[65], found_state[32];
    int verify_rc;              /* bbf_pkg_verify of the pinned version (1000 = not run) */
} bb_ma_dep;
/* pure: evaluate a bbf_pkg_list_json document; NULL list -> UNKNOWN for every row. Returns the number of rows not OK. */
int bb_ma_deps_eval(const char *pkg_list_json, bb_ma_dep out[BB_MA_DEP_COUNT]);
/* list + (deep) bbf_pkg_verify of each pinned package; thread: the pm's owner (UI thread or a ui job). */
int bb_ma_deps_check(struct bbf_pkgmgr *pm, int deep, bb_ma_dep out[BB_MA_DEP_COUNT]);
const char *bb_ma_dep_state_key(int state);           /* i18n key */
/* PRV-R04 (PRV-005/006): what each operation needs. Import, inspection (probe) and preview need the exact verified
 * runtime + Media engine only; transcription additionally needs module.asr (and a verified model, checked at submit).
 * A missing ASR never blocks importing or previewing a file. */
#define BB_MA_NEED_IMPORT ((1u << BB_MA_DEP_RUNTIME) | (1u << BB_MA_DEP_MEDIA))
#define BB_MA_NEED_TRANSCRIBE ((1u << BB_MA_DEP_RUNTIME) | (1u << BB_MA_DEP_MEDIA) | (1u << BB_MA_DEP_ASR))
/* pure: the number of rows named in mask (BB_MA_NEED_*) that are not BB_MA_DEP_OK */
int bb_ma_deps_bad_for(const bb_ma_dep d[BB_MA_DEP_COUNT], unsigned mask);

/* ------------------------------------------------------------------ models (MA-04) */
typedef struct bb_ma_model {
    bb_ma_pin pin;
    const bb_ma_model_decl *decl;
    int state;                  /* BB_MA_DEP_* for the exact model pin */
    double disk_bytes;          /* from the installed manifest (registry), -1 unknown */
    double download_bytes;      /* from bbf_pkg_plan of the exact version, -1 unknown (no catalogue) */
    int plan_rc;
} bb_ma_model;
int bb_ma_models_eval(const char *pkg_list_json, bb_ma_model *out, int cap);   /* pure; one row per declared model */
/* fills download_bytes for models that are not installed, from bbf_pkg_plan("=version") (no download happens) */
void bb_ma_models_plan(struct bbf_pkgmgr *pm, bb_ma_model *m, int n);
int bb_ma_model_supports(const bb_ma_model_decl *d, const char *language);     /* 1 when the model declares the language */

/* ------------------------------------------------------------------ job records (MA-03) */
enum {
    BB_MA_JOB_QUEUED = 0, BB_MA_JOB_RUNNING, BB_MA_JOB_CANCEL_REQUESTED, BB_MA_JOB_SUCCEEDED, BB_MA_JOB_FAILED,
    BB_MA_JOB_CANCELLED, BB_MA_JOB_INTERRUPTED, BB_MA_JOB_STATE_COUNT
};
const char *bb_ma_job_state_name(int s);              /* "queued", ... (persisted form) */
int bb_ma_job_state_parse(const char *s);             /* -1 unknown */
int bb_ma_job_terminal(int s);                        /* succeeded/failed/cancelled/interrupted */
#define BB_MA_MAX_JOBS 64
/* PH06-MA-I02 F2: a transcript longer than one document's limit is stored as ordered range parts (each a NEW document
 * holding a complete, valid blueberry.transcript.v1 body over a contiguous source.range_us, split only at segment
 * boundaries; same transcript_id; word/segment ids unchanged). Nothing is ever truncated.
 * PH06-MA-I03 (shared transcript contract candidate, PR #115 TRANSCRIPT_REF.md): every part and the job record naming
 * them are written in ONE storage transaction (bbf_tx_begin .. bbf_tx_commit, bbf_tx_rollback on any failure: nothing
 * stored); the record carries the exact contract `transcript_ref` (subtitle_project.v1.json#/$defs/TranscriptRef,
 * digest_basis "sha256-jcs-rfc8785"): per part document_id, rev 1, revision_sha256 (= the bbf_rev_ref.sha256 returned by
 * create = SHA-256(JCS(data))), body_sha256 (= SHA-256(JCS(data.body))) and range_us. The compose digest
 * (SHA-256(JCS(reassembled))) is computed when the transcript is read, never stored. Transcript documents are never
 * updated (rev 1 only). Records written before I03 (ref_v 0) stay readable unchanged (TRANSCRIPT_REF.md §8). */
#define BB_MA_DOC_MAX_BYTES 262144u   /* = contracts/v1/policy/limits.v1.json entity.snapshot_max_bytes default (tested) */
#define BB_MA_MAX_PARTS 64
#define BB_MA_DIGEST_BASIS "sha256-jcs-rfc8785"
typedef struct bb_ma_tpart {
    char doc_id[37];
    char sha256[65];                                  /* ref_v 0 ONLY (records before I03): SHA-256 of the cJSON print of
                                                       * the body (read compatibility; never written by I03) */
    char body_sha256[65];                             /* ref_v 1: source-body digest SHA-256(JCS(data.body)) */
    char revision_sha256[65];                         /* ref_v 1: storage-revision digest (bbf_rev_ref.sha256 of create) */
    int64_t rev;                                      /* ref_v 1: always 1 */
    int range_null;                                   /* ref_v 1: range_us null (single part over the whole source) */
    int64_t start_us, end_us;                         /* the part's source.range_us (whole-transcript bounds when null) */
    int words, segments;                              /* Media-private display counts */
} bb_ma_tpart;
/* ref_v 0 records only (read compatibility, TRANSCRIPT_REF.md §8): CONT-B write-ahead states. I03 writes none of these. */
enum { BB_MA_PARTS_NONE = 0, BB_MA_PARTS_PENDING, BB_MA_PARTS_COMPLETE, BB_MA_PARTS_CLEANED };
typedef struct bb_ma_job {
    char job_id[37], retry_of[37];                    /* retry_of "" = first attempt */
    int attempt;                                      /* 1.. */
    char workspace_id[37], brand_id[37], content_id[37], asset_id[37], asset_sha256[65];
    char asset_name[256];                             /* display name (UTF-8, may be mixed direction) */
    char language[16];
    bb_ma_pin model, runtime, media, asr;             /* the exact identities the job runs with */
    int state;                                        /* BB_MA_JOB_* */
    char stage[16];                                   /* "open" | "decode" | "transcribe" | "" */
    char result[32];                                  /* bbf_status_name at the end, "" before */
    char message[256];                                /* engineering detail (not user text) */
    char transcript_doc_id[37], transcript_id[37];    /* doc id = the first part ("" until the whole transcript is stored) */
    int ref_v;                                        /* 1: I03 record with transcript_ref (sha256-jcs-rfc8785);
                                                       * 0: engineering record before I03 (I01 single document / I02 parts) */
    int nparts;                                       /* 0 = I01 record (single document, no part list) */
    bb_ma_tpart part[BB_MA_MAX_PARTS];
    /* ref_v 1, final contract (TRANSCRIPT_REF.md §2): the completeness commitment written once with the parts and carried
     * verbatim in the transcript_ref. commit_v 0 = an I03 record written before the commitment existed: its ref is
     * emitted without one and every reader refuses it (R0c), never upgraded silently. */
    int commit_v;                                     /* 1: commitment recorded */
    int commit_whole;                                 /* scope: 1 whole_source, 0 requested_range */
    int commit_ext_null;                              /* extent_us null (one whole-source part with a null range) */
    int64_t commit_start_us, commit_end_us;           /* extent_us */
    int commit_count;                                 /* part_count */
    /* ref_v 0 only (read compatibility; never written by I03, never handed off): */
    char transcript_sha256[65];                       /* SHA-256 of the whole body as printed by cJSON */
    char parts_set_id[37], parts_set_sha256[65];      /* CONT-B proposal (producer-private, dropped by the contract) */
    int parts_state;
    int transcript_words;
    int64_t range_start_us, range_end_us;             /* the engine transcript's source.range_us; -1/-1 = null */
    int64_t created_ms, started_ms, finished_ms;
    uint64_t host_job_id;                             /* bbf_job_info.id while this process runs it (not persisted) */
} bb_ma_job;
char *bb_ma_job_to_json(const bb_ma_job *j);          /* owned (bbf_free) */
int bb_ma_job_from_json(const char *json, bb_ma_job *j);   /* BBF_E_FORMAT on anything malformed */
/* a new queued record with a fresh id (caller fills asset, language and pins first; attempt/retry_of from prev) */
int bb_ma_job_init(bb_ma_job *j, const bb_ma_job *retry_of_prev);
int bb_ma_job_put(struct bbf_store *s, const bb_ma_job *j, bbf_error *err);    /* record + index (durable) */
int bb_ma_job_get(struct bbf_store *s, const char *job_id, bb_ma_job *j, bbf_error *err);
/* newest first; returns the number of records available (may exceed cap) or < 0 */
int bb_ma_jobs_list(struct bbf_store *s, bb_ma_job *out, int cap, bbf_error *err);
/* restart recovery: every record still queued / running / cancel_requested becomes interrupted (never resubmitted).
 * Returns the number of records changed or < 0. */
int bb_ma_jobs_recover(struct bbf_store *s, bbf_error *err);
/* PH06-MA-INT01 (I03_DISPOSITIONS §2): idempotent re-pin at workspace open, after bb_ma_jobs_recover. For every
 * SUCCEEDED record of sc's brand with a stored transcript, each of its four exact package identities (runtime, media,
 * asr, model) must hold an unreleased "verified" pin (holder "content", content_id). A missing, released, "unverified"
 * or "restored" one is re-established with bbf_pin_add_verified; superseded "unverified" pins of the same key are then
 * released. Transcript documents, revisions and the transcript_ref are never touched; the record's message is cleared
 * only when all four are verified, and names the failing pin otherwise. A second run with nothing missing creates
 * nothing and writes nothing. Returns the number of pins created, or < 0. */
int bb_ma_pins_reconcile(struct bbf_store *s, const struct bbf_scope *sc, bbf_error *err);
/* explicit retry: only an interrupted, failed or cancelled record; creates and stores a NEW queued record (retry_of =
 * the old id, attempt + 1) and leaves the old one unchanged. BBF_E_STATE for any other state. */
int bb_ma_job_retry(struct bbf_store *s, const char *job_id, bb_ma_job *out, bbf_error *err);

/* ------------------------------------------------------------------ transcript identity + handoff (MA-05/06) */
/* checks an asr@1 transcript (output of transcribe) against the job: schema, transcript/content/asset ids and the asset
 * digest equal the job's; language equal; engine.package_id/version equal the model pin; words ordered by start,
 * end >= start, every word's segment exists, times absolute (>= 0); confidence is a number in 0..1 or null (kept).
 * BBF_OK or BBF_E_VERIFY / BBF_E_FORMAT with why. */
int bb_ma_transcript_check(const char *transcript_json, const bb_ma_job *j, char *why, size_t cap);
/* the provenance object shown in the product and stored with the job (owned JSON) */
char *bb_ma_provenance_json(const bb_ma_job *j);
/* stores the transcript as NEW document(s) (doc_kind "transcript", rev 1; one document, or ordered range parts when it
 * exceeds BB_MA_DOC_MAX_BYTES) on the job's content item. I03: every part document AND the job record that names them
 * (state succeeded, transcript_ref) are written in ONE storage transaction; on any failure the transaction is rolled back
 * and nothing is stored (no part, no record change, no content-stage change, no pin). The storage write policy applies
 * unchanged inside the transaction: scheduled/published content is refused (BBF_E_STATE), a role without write is
 * refused (BBF_E_FORBIDDEN), approved content is demoted to review by storage's canonical demotion in the same
 * transaction. Each create's returned bbf_rev_ref.sha256 must equal Media's own SHA-256(JCS(data)) (else BBF_E_VERIFY,
 * rolled back). After the commit, every package used is pinned (bbf_pin_add_verified, holder "content"; storage commits a
 * pin on its own, outside any transaction). Never updates an existing document. */
int bb_ma_transcript_store(struct bbf_store *s, const struct bbf_scope *sc, bb_ma_job *j, const char *transcript_json,
                           bbf_error *err);
/* MA-06 producer-side handoff: the exact blueberry.transcript.v1 document Subtitle Studio (PR #93) imports
 * (bb_ss_import_file / doc_kind "transcript"), written to path as UTF-8 JSON; word ids, segment ids, times and
 * confidence are byte-preserved from the stored body. */
int bb_ma_transcript_export(struct bbf_store *s, const struct bbf_scope *sc, const char *doc_id, const char *path,
                            bbf_error *err);
/* the job's whole transcript, verified and reassembled. ref_v 1: bb_ma_tref_verify of the record's transcript_ref over
 * the exact stored revisions (R0a..R14, project content = the job's content item), then the job identity
 * (bb_ma_transcript_check); the result is the reassembled transcript as RFC 8785 canonical text, and its SHA-256 is the
 * compose transcript_sha256 (out_sha may be NULL). ref_v 0: the I01/I02 engineering reader, unchanged (cJSON digests).
 * Owned JSON (bbf_free) or NULL with BBF_E_VERIFY / BBF_E_FORMAT / BBF_E_STATE / BBF_E_NOT_FOUND / BBF_E_ARG in err. */
char *bb_ma_transcript_load_ex(struct bbf_store *s, const struct bbf_scope *sc, const bb_ma_job *j, char out_sha[65], bbf_error *err);
char *bb_ma_transcript_load(struct bbf_store *s, const struct bbf_scope *sc, const bb_ma_job *j, bbf_error *err);
/* the contract handoff (TRANSCRIPT_REF.md, subtitle_project.v1.json#/$defs/TranscriptRef): owned JSON {transcript_id,
 * content_id, digest_basis, parts[{document_id, rev, revision_sha256, body_sha256, range_us}]} exactly as recorded at
 * creation, ordered. BBF_E_STATE (NULL) for a job without a stored transcript or a record before I03 (no silent upgrade). */
char *bb_ma_transcript_ref_json(const bb_ma_job *j, bbf_error *err);
/* consumer view: the content item's transcript documents grouped by transcript_id, parts ordered by
 * source.range_us.start_us. Owned JSON [{transcript_id, parts:[{doc_id,start_us,end_us,words}], words}] or NULL. */
char *bb_ma_transcripts_grouped(struct bbf_store *s, const struct bbf_scope *sc, const char *content_id, bbf_error *err);
/* engineering TEST hook (atomic part-set write, I03 B): makes the next bb_ma_transcript_store fail at one write boundary
 * inside its transaction. which: BB_MA_FAULT_PART (before part `index` is created), BB_MA_FAULT_AFTER_PART (after part
 * `index` was created, e.g. after part 0's create demoted approved content), BB_MA_FAULT_RECORD (before the job record),
 * BB_MA_FAULT_INDEX (after the record, before the job index), BB_MA_FAULT_COMMIT (instead of the commit). crash=0: an
 * error (the transaction is rolled back); crash=1: return with the transaction left open, as a killed process leaves it
 * (the caller closes the store; SQLite discards it). Disarmed after it fires; BB_MA_FAULT_NONE disarms. */
enum { BB_MA_FAULT_NONE = 0, BB_MA_FAULT_PART, BB_MA_FAULT_AFTER_PART, BB_MA_FAULT_RECORD, BB_MA_FAULT_INDEX, BB_MA_FAULT_COMMIT };
void bb_ma_test_store_fault(int which, int index, int crash);
/* engineering TEST hook (PH06-MA-INT01): the next bb_ma_transcript_store fails AFTER its commit at pin `index` (0 runtime,
 * 1 media, 2 asr, 3 model). crash=0: that pin is refused (recorded in the message, the store still returns BBF_OK);
 * crash=1: the store returns BBF_E_INTERRUPTED before that pin, as a process killed there (the set is committed; the
 * caller exits). index < 0 disarms. Disarmed after it fires. */
void bb_ma_test_pin_fault(int index, int crash);
/* engineering TEST hook (producer checkpoint, I03 C): base != NULL makes part document ids deterministic, part k gets
 * base with its last 4 hex digits replaced by k+1 ("...0001", "...0002"); NULL restores bbf_uuid_v4. */
void bb_ma_test_doc_ids(const char *base);

/* ------------------------------------------------------------------ transcript_ref reader / verifier (bb_media_tref.c)
 * Media's own implementation of TRANSCRIPT_REF.md R0a..R14 (normative precedence) and §4 reassembly over the core canonicaliser (bbf_jcs). */
/* exact stored revision reader: BBF_OK with the stored data (owned, bbf_free) and the stored row digest; BBF_E_NOT_FOUND
 * when (document_id, rev) is not stored or has no payload; BBF_E_VERIFY when the store reports that the stored payload no
 * longer hashes to its recorded digest (reason revision_tampered). */
typedef int (*bb_ma_rev_read_fn)(void *ctx, const char *document_id, int64_t rev, char **out_data, char out_sha256[65], bbf_error *err);
typedef struct bb_ma_store_ctx { struct bbf_store *s; const struct bbf_scope *sc; } bb_ma_store_ctx;
/* the workspace store: bbf_entity_history_json (row digest of the exact revision) + bbf_entity_revision_get_json */
int bb_ma_rev_read_store(void *ctx, const char *document_id, int64_t rev, char **out_data, char out_sha256[65], bbf_error *err);
/* R14 stored-set enumerator: BBF_OK with the ids (owned array of owned strings, bb_ma_set_list_free) of every stored
 * revision-1 transcript document (doc_kind transcript, schema transcript.v1) whose data.content_id and body.transcript_id
 * are the given ones, as the reader sees the store */
typedef int (*bb_ma_set_list_fn)(void *ctx, const char *content_id, const char *transcript_id, char ***out_ids, int *out_n, bbf_error *err);
void bb_ma_set_list_free(char **ids, int n);
/* the workspace store: bbf_entity_list_json("document", include_deleted 1), rev 1 read exactly when the head is later */
int bb_ma_set_list_store(void *ctx, const char *content_id, const char *transcript_id, char ***out_ids, int *out_n, bbf_error *err);
typedef struct bb_ma_tref_result {
    char reason[32];
    char rule[8];                    /* the deciding check (R0a..R14), "" when accepted */                 /* "" when accepted, else the contract reason (digest_basis, missing_part, ...) */
    char transcript_sha256[65];      /* accepted: compose digest SHA-256(JCS(reassembled)) */
    int parts, segments, words;
    int range_null;                  /* reassembled source.range_us null */
    int64_t start_us, end_us;        /* reassembled source.range_us when not null */
    char *reassembled;               /* want_text: the reassembled transcript, RFC 8785 canonical text (owned) */
} bb_ma_tref_result;
/* verify ref_json in the normative order (the first failing rule decides status AND reason); project_content_id NULL
 * skips the R0 project check. Returns BBF_OK or the contract status (BBF_E_FORMAT / BBF_E_VERIFY / BBF_E_NOT_FOUND /
 * BBF_E_ARG); out->reason names the rule. Nothing is written. */
int bb_ma_tref_verify(const char *ref_json, const char *project_content_id, bb_ma_rev_read_fn rd, bb_ma_set_list_fn ls, void *ctx,
                      int want_text, bb_ma_tref_result *out, bbf_error *err);
void bb_ma_tref_result_free(bb_ma_tref_result *r);
/* producer digests of one document data text: revision = SHA-256(JCS(data)), body = SHA-256(JCS(data.body)), JCS length */
int bb_ma_data_digests(const char *data_json, char rev_sha[65], char body_sha[65], size_t *jcs_len, bbf_error *err);
int bb_ma_jcs_sha256_text(const char *json, char out[65], bbf_error *err);
char *bb_ma_jcs_text(const char *json, bbf_error *err);   /* owned RFC 8785 text (bbf_free) or NULL */
/* the handoff file for a job (whole transcript, verified) */
int bb_ma_transcript_export_job(struct bbf_store *s, const struct bbf_scope *sc, const bb_ma_job *j, const char *path,
                                bbf_error *err);

/* ------------------------------------------------------------------ media library records (MA-01)
 * The external-asset registry has no list call, so the library index is a workspace-settings record (admitted
 * mechanism) "media.assets": [asset_id ...] plus one "media.asset.<id>" record with the probe summary. */
#define BB_MA_MAX_ASSETS 64
enum { BB_MA_ASSET_PROBING = 0, BB_MA_ASSET_READY, BB_MA_ASSET_UNSUPPORTED, BB_MA_ASSET_PROBE_FAILED,
       /* I02 F3: an import in progress or one that did not finish; never usable, never shown as a ready asset. The
        * record id is provisional (the registry id exists only after registration) and the record is replaced by the
        * real asset record when the import completes. */
       BB_MA_ASSET_IMPORTING, BB_MA_ASSET_IMPORT_INTERRUPTED, BB_MA_ASSET_IMPORT_CANCELLED, BB_MA_ASSET_IMPORT_FAILED,
       BB_MA_ASSET_STATE_COUNT };
typedef struct bb_ma_asset {
    char asset_id[37], content_id[37], sha256[65];
    char name[256], path[1024], container[64], codec[32];
    int state;                       /* BB_MA_ASSET_* */
    int audio_stream;                /* index of the first audio stream, -1 none */
    int64_t duration_us, size;       /* -1 unknown */
    int has_video, probe_rc;
    int64_t imported_ms;
    /* I02 MEDIA-02 probe facts (from blueberry.media_info.v1; 0 / "" = not reported) */
    char dup_of[37];                  /* import_failed with BBF_E_CONFLICT: the asset that already has these bytes */
    char vcodec[32], afmt[16];
    int width, height, disp_w, disp_h, rotation, fps_num, fps_den, vfr, tb_num, tb_den, a_rate, a_ch;
    int64_t start_us, frame_count;    /* start of the first audio (else video) stream, absolute; -1 unknown */
} bb_ma_asset;
int bb_ma_asset_put(struct bbf_store *s, const bb_ma_asset *a, bbf_error *err);
int bb_ma_asset_get(struct bbf_store *s, const char *asset_id, bb_ma_asset *a, bbf_error *err);
int bb_ma_assets_list(struct bbf_store *s, bb_ma_asset *out, int cap, bbf_error *err);    /* newest first */
/* I02: removes a record that is not an asset (an import that did not finish) from the library; BBF_E_STATE for a
 * registered asset (removal of a real asset goes through the usage check, not here) */
int bb_ma_asset_dismiss(struct bbf_store *s, const char *id, bbf_error *err);
int bb_ma_asset_remove_record(struct bbf_store *s, const char *id, bbf_error *err);   /* record + index entry */
/* restart recovery: an import still marked importing becomes import_interrupted (never resumed silently) */
int bb_ma_assets_recover(struct bbf_store *s, bbf_error *err);
int bb_ma_asset_is_import(int state);   /* 1 for the four import states */
/* pure: a blueberry.media_info.v1 document -> a (audio_stream -1 + UNSUPPORTED when there is no audio stream) */
int bb_ma_asset_from_probe(const char *media_info_json, bb_ma_asset *a);

/* ------------------------------------------------------------------ runtime (bb_media_run.c): the real host path.
 * One process-wide runner bound to the composition root's host, job pool, package manager and open workspace. */
struct bbf_host;
struct bbf_jobs;
typedef struct bb_ma_rt { struct bbf_host *host; struct bbf_jobs *jobs; struct bbf_pkgmgr *pm; struct bbf_store *store; const struct bbf_scope *sc; } bb_ma_rt;
/* MA-01: registers the file (SHA-256, never moved), creates its content item, then probes it with media@1 on a host
 * job; the record is READY / UNSUPPORTED when the probe finishes (bb_ma_poll). Refused with BBF_E_UNAVAILABLE when the
 * exact dependencies are not OK (deps[] says which). */
int bb_ma_import(const bb_ma_rt *rt, const char *path, char out_asset_id[37], bb_ma_dep deps[BB_MA_DEP_COUNT], bbf_error *err);
/* BB-PRODUCT-I01: as bb_ma_import, attached to EXACTLY content_id (no new content item). The job verifies on its own
 * handle that the item exists in the scope and is not deleted; otherwise the import fails (NOT_FOUND / FORBIDDEN / STATE)
 * and nothing is registered. content_id NULL/"" = bb_ma_import. */
int bb_ma_import_into(const bb_ma_rt *rt, const char *path, const char *content_id, char out_asset_id[37], bb_ma_dep deps[BB_MA_DEP_COUNT], bbf_error *err);
/* I02 F3: bb_ma_import now returns at once with a PROVISIONAL record id (state importing); a pool job fingerprints the
 * file with real byte progress and cooperative cancel, then registers it on the job's own store handle (the registry
 * re-reads the file once more: that pass is shown as "verifying", without a percentage, and is not interruptible); the
 * UI thread then replaces the provisional record by the real asset record and starts the probe. A file whose
 * fingerprint equals an asset already in the library is not registered again (import_failed, BBF_E_CONFLICT). */
double bb_ma_import_progress(const char *provisional_id, char *stage, size_t cap);   /* 0..1, -1 indeterminate / none */
int bb_ma_import_cancel(const char *provisional_id);    /* BBF_E_NOT_FOUND when not running */
/* I02 MEDIA-01/02 previews (read-only, local, in memory; nothing is written to disk): a poster/scrub frame from media@1
 * (seek + read_video RGBA, scaled to fit 960x540, rotation applied) and a waveform from the same 16 kHz mono PCM the
 * transcription reads (peak per bin). Each request is one host job (owner module.media) with progress and cancel. */
#define BB_MA_PEAKS 600
typedef struct bb_ma_preview {
    char asset_id[37];
    /* frame */
    int frame_state;                 /* 0 none, 1 running, 2 ready, 3 failed, 4 cancelled */
    int64_t frame_req_us, frame_pts_us;
    int fw, fh, src_w, src_h;
    unsigned char *rgba;             /* fw*fh*4, owned by the cache */
    uint64_t frame_seq;              /* bumps when a new frame is ready */
    int frame_rc;
    /* waveform */
    int wave_state;                  /* as frame_state */
    double wave_frac;                /* 0..1 while running, -1 unknown */
    int npeaks;
    float peaks[BB_MA_PEAKS];        /* 0..1 absolute peak per bin over the PCM the engine reads */
    double peak_dbfs;
    int64_t wave_start_us, wave_dur_us;
    int wave_rc;
} bb_ma_preview;
int bb_ma_preview_frame(const bb_ma_rt *rt, const char *asset_id, int64_t t_us, bbf_error *err);   /* BBF_E_BUSY: one already running */
int bb_ma_preview_waveform(const bb_ma_rt *rt, const char *asset_id, bbf_error *err);
const bb_ma_preview *bb_ma_preview_get(const char *asset_id);   /* NULL when nothing was requested */
void bb_ma_preview_cancel(const char *asset_id);                /* both kinds; results already made stay */
/* I02 relink (OV-06 relink mode): the new file is fingerprinted off the UI thread and must be the same bytes; then the
 * registry records the new path (bbf_asset_relink, never accept_changed). Result: bb_ma_relink_result (1000 = none yet). */
int bb_ma_relink(const bb_ma_rt *rt, const char *asset_id, const char *new_path, bbf_error *err);
int bb_ma_relink_result(char *msg, size_t cap);
/* I02 OV-06 pre-check: media@1 probe of a file BEFORE it is imported (nothing registered, nothing written). state:
 * 0 none, 1 running, 2 has audio (importable), 3 no audio track, 4 unreadable/unsupported */
int bb_ma_precheck(const bb_ma_rt *rt, const char *path, bbf_error *err);
int bb_ma_precheck_get(const char *path, bb_ma_asset *facts);   /* returns the state; facts filled when 2 or 3 */
/* OV-03 (I02): the asset name of the live transcription behind a job-center row (1) or 0 */
int bb_ma_host_job_name(uint64_t host_job_id, char *name, size_t cap);
/* the registry asset id a completed provisional import became (this process, last 16 imports); BBF_E_NOT_FOUND otherwise */
int bb_ma_import_resolve(const char *provisional_id, char out_asset_id[37]);
/* MA-02/04: validated before anything starts (deps deep-verified, model exact pin installed, language declared by the
 * model, asset re-hashed: BBF_E_VERIFY when the file changed, BBF_E_NOT_FOUND when it is missing); then the record is
 * stored (queued) and the host job submitted. retry_of: an interrupted/failed/cancelled job id or NULL. */
int bb_ma_transcribe(const bb_ma_rt *rt, const char *asset_id, const char *language, const bb_ma_pin *model,
                     const char *retry_of, char out_job_id[37], bbf_error *err);
/* MA-03: per-job cancel (job flag + host-gated per-reader media@1 cancel; never cancel_all). BBF_E_STATE when done. */
int bb_ma_cancel(const bb_ma_rt *rt, const char *job_id);
/* UI thread, every frame: mirrors host job state/stage/progress into the records, finalises finished jobs (transcript
 * check + store), releases engines when idle. Returns 1 while work is pending. */
int bb_ma_poll(const bb_ma_rt *rt);
/* live progress of a job this process runs: fraction 0..1 of the PCM the engine consumed against the probed length,
 * or -1 when not known (indeterminate; never invented). stage "open" | "decode" | "transcribe" | "". */
double bb_ma_job_progress(const char *job_id, char *stage, size_t cap);
int bb_ma_pending(void);
/* BB-CORE-RA02 OV-03 gate: ENGINEERING SELF-TEST ONLY (BB_MA_SELFTEST, bb_shell_media.c). A transcription that has
 * consumed permille/1000 of its PCM holds there (still running, still cancellable through its job flag) until the hold
 * is cleared with 0, so the Job Center list stays one running + the queued transcriptions while the keyboard traversal
 * of the open OV-03 drawer is recorded. 0 (the default, and always outside the self-test) changes nothing. */
void bb_ma__selftest_hold(int permille);
/* engineering configuration only: inserts the pins.json engineering TEST keys into this package manager (once) */
void bb_ma_engineering_trust(struct bbf_pkgmgr *pm);
/* bounded shutdown: cancels this module's jobs one by one (per job) and waits; BBF_E_BUSY if one still runs */
int bb_ma_quiesce(const bb_ma_rt *rt, int timeout_ms);

/* ------------------------------------------------------------------ refusal presentation (MA-07) */
enum {
    BB_MA_R_NONE = 0, BB_MA_R_BUSY, BB_MA_R_NOT_FOUND, BB_MA_R_VERIFY, BB_MA_R_CANCELLED, BB_MA_R_INTERRUPTED,
    BB_MA_R_UNSUPPORTED_MEDIA, BB_MA_R_MISSING_DEPS, BB_MA_R_FAILED, BB_MA_R_COUNT
};
/* the refusal a job / operation result is presented as (status from bbf_status, job state, dependency rows) */
int bb_ma_refusal_of(int bbf_status, int job_state);
const char *bb_ma_refusal_title_key(int r);           /* i18n keys: "ma.r.<name>.title" / ".body" / ".action" */
const char *bb_ma_refusal_body_key(int r);
const char *bb_ma_refusal_action_key(int r);
const char *bb_ma_refusal_icon(int r);                /* Hugeicons name from assets/ui/icons/hugeicons-map.tsv */
#endif
