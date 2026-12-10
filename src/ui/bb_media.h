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
    char transcript_doc_id[37], transcript_id[37];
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
/* stores the transcript as a NEW document (doc_kind "transcript") on the job's content item and pins every package it
 * used (bbf_pin_add_verified, holder "content"); writes doc id into j. Never updates an existing document. */
int bb_ma_transcript_store(struct bbf_store *s, const struct bbf_scope *sc, bb_ma_job *j, const char *transcript_json,
                           bbf_error *err);
/* MA-06 producer-side handoff: the exact blueberry.transcript.v1 document Subtitle Studio (PR #93) imports
 * (bb_ss_import_file / doc_kind "transcript"), written to path as UTF-8 JSON; word ids, segment ids, times and
 * confidence are byte-preserved from the stored body. */
int bb_ma_transcript_export(struct bbf_store *s, const struct bbf_scope *sc, const char *doc_id, const char *path,
                            bbf_error *err);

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
