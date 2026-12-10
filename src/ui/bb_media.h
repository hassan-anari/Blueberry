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
/* PH06-MA-I02 F2: a transcript longer than one document's limit is stored as ordered range parts (each a NEW document
 * holding a complete, valid blueberry.transcript.v1 body over a contiguous source.range_us, split only at segment
 * boundaries; same transcript_id; word/segment ids unchanged). The job lists the parts with the SHA-256 of each stored
 * body and of the whole transcript; reading reassembles and verifies both. Nothing is ever truncated. */
#define BB_MA_DOC_MAX_BYTES 262144u   /* = contracts/v1/policy/limits.v1.json entity.snapshot_max_bytes default (tested) */
#define BB_MA_MAX_PARTS 64
typedef struct bb_ma_tpart {
    char doc_id[37], sha256[65];                      /* sha256 = SHA-256 of the part body as printed by cJSON */
    int64_t start_us, end_us;                         /* the part's source.range_us */
    int words, segments;
} bb_ma_tpart;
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
    int nparts;                                       /* 0 = record from before I02 (single document) */
    bb_ma_tpart part[BB_MA_MAX_PARTS];
    char transcript_sha256[65];                       /* SHA-256 of the whole body (cJSON print); "" = not complete */
    /* CONT-B part-set identity (proposal validation, not an admitted convention): the set id, the ordered part list and
     * the set digest are written to this record BEFORE any part document is created, so an interrupted write is always
     * discoverable (reconcile) and removable (cleanup). parts_state: BB_MA_PARTS_* ("" in records before CONT-B). */
    char parts_set_id[37], parts_set_sha256[65];
    int parts_state;
    int transcript_words;
    int64_t range_start_us, range_end_us;             /* the whole transcript's source.range_us; -1/-1 = null */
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
/* I02: the job's whole transcript, reassembled from its parts (or its single document) and verified: every part's
 * stored body digest, schema, transcript/asset identity, contiguous ranges, unique ids, start order, and the whole
 * digest. Owned JSON (bbf_free) or NULL with BBF_E_VERIFY / BBF_E_FORMAT / BBF_E_STATE / BBF_E_NOT_FOUND in err. */
char *bb_ma_transcript_load(struct bbf_store *s, const struct bbf_scope *sc, const bb_ma_job *j, bbf_error *err);
/* CONT-B part sets (proposal validation). The set digest is SHA-256 over "bb.ma.parts.v0\n" + set id + per part
 * "doc_id sha256 start_us end_us words segments\n" + the whole-transcript digest; load verifies it against the record. */
int bb_ma_parts_set_digest(const bb_ma_job *j, char out[65]);
/* reconcile an incomplete (PENDING) set after a restart: counts the listed parts that exist with their recorded digest.
 * All present and the reassembled whole verifies -> the set becomes COMPLETE (an interrupted job whose output is fully
 * stored becomes SUCCEEDED, "recovered") and the record is written. Some missing -> BBF_E_STATE, record unchanged (use
 * cleanup). A listed id holding another body -> BBF_E_VERIFY (never touched). present/total may be NULL. */
int bb_ma_transcript_reconcile(struct bbf_store *s, const struct bbf_scope *sc, bb_ma_job *j, int *present, bbf_error *err);
/* explicit cleanup of an incomplete set: deletes exactly the listed parts that exist with their recorded digest
 * (bbf_entity_delete at their head), marks the set CLEANED (no transcript) and writes the record. A COMPLETE set is
 * never cleaned (BBF_E_STATE). Returns the number of documents deleted or < 0. */
int bb_ma_transcript_cleanup(struct bbf_store *s, const struct bbf_scope *sc, bb_ma_job *j, bbf_error *err);
/* restart pass over every job record with a PENDING set: reconcile, else clean up. Returns sets handled or < 0. */
int bb_ma_transcripts_reconcile_all(struct bbf_store *s, const struct bbf_scope *sc, int *recovered, int *cleaned, bbf_error *err);
/* consumer view: the content item's transcript documents grouped by transcript_id, parts ordered by
 * source.range_us.start_us. Owned JSON [{transcript_id, parts:[{doc_id,start_us,end_us,words}], words}] or NULL. */
char *bb_ma_transcripts_grouped(struct bbf_store *s, const struct bbf_scope *sc, const char *content_id, bbf_error *err);
/* engineering test hook: the next part-set write stops after `after_parts` documents; crash=1 returns as a killed
 * process would (record left PENDING, nothing cleaned), crash=0 as a storage error (inline cleanup). -1 disarms. */
void bb_ma_test_parts_fault(int after_parts, int crash);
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
