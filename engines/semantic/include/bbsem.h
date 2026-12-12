/* Blueberry semantic analysis component — COMPONENT-PRIVATE internal interface (PH06-J01, J-SEMANTIC).
 *
 * Status: internal, versioned (BBSEM_IFACE_VERSION). This is NOT a public native engine capability. The frozen native
 * contract (contracts/v1, bbf_interop_v1.h) defines no semantic@1 capability and none is added here; a possible public
 * amendment is a proposal only (docs/development/phase06/agents/J-SEMANTIC/INTERFACE_PROPOSAL.md).
 *
 * Input  : an immutable projection of a canonical blueberry.transcript.v1 (transcript id, language, direction, word ids,
 *          original text, order, start/end microseconds, segment ids). The projection is a read-only view; nothing in
 *          this component rewrites, drops, merges, re-times or re-orders words.
 * Output : semantic recommendations keyed by stable word id, plus provenance (provider, rules version, model identity,
 *          runtime) and revision binding (transcript id + transcript digest + projection digest + host revision).
 *          Recommendations carry no visual style, colour, layout, animation or cue geometry.
 * Model  : optional ShenavaSanj-v1.0 (pinned revision) via an optional provider plugin (Tract INT8 provisional). Rules
 *          mode never needs a model, a plugin, an inference runtime or the network.
 *
 * Threading: bbsem_input / bbsem_result are immutable after creation and may be read from any thread. A bbsem_ctx is
 * thread-safe. bbsem_analyze() and bbsem_ctx_load_model() are blocking job bodies designed to run on host job threads;
 * when the host supplies an is_ui_thread callback they refuse to run on the UI thread (BBSEM_E_THREAD).
 */
#ifndef BBSEM_H
#define BBSEM_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BBSEM_IFACE_VERSION 2   /* PH06-J02: projection digest v2, runtime identity in provenance, bbss ABI 3 */
#define BBSEM_VERSION "1.1.0-dev"
#define BBSEM_RULES_VERSION "bbsem-rules-1.0.0" /* PR #8 rule set (fa_text.c/semantic.c @62cd866) adapted, see SEMANTIC_ENGINE.md */
#define BBSEM_PROJECTION_DIGEST_TAG "bbsem-projection-v2" /* length-prefixed, injective (J02, QA F7) */
#define BBSEM_RESULT_SCHEMA "blueberry.internal.semantic_result.v1" /* component-private, not a contracts/v1 schema */

typedef enum {
    BBSEM_OK = 0,
    BBSEM_E_ARG = 1,         /* invalid argument / malformed input */
    BBSEM_E_SCHEMA = 2,      /* input is not a valid canonical transcript projection */
    BBSEM_E_MISSING = 3,     /* optional resource missing (model, plugin, vocab) */
    BBSEM_E_INCOMPATIBLE = 4,/* resource present but incompatible (ABI, model identity, descriptor version) */
    BBSEM_E_CORRUPT = 5,     /* resource present but fails hash / size / integrity checks */
    BBSEM_E_INFERENCE = 6,   /* runtime failure during inference */
    BBSEM_E_CANCELLED = 7,
    BBSEM_E_BUSY = 8,        /* concurrency limit reached, or unload refused while work/results are owned */
    BBSEM_E_UNAVAILABLE = 9, /* requested provider not loaded */
    BBSEM_E_STALE = 10,      /* result superseded by newer analysis or bound to another revision */
    BBSEM_E_THREAD = 11,     /* blocking call on the UI thread */
    BBSEM_E_NOMEM = 12,
    BBSEM_E_IO = 13,
    BBSEM_E_TIMEOUT = 14
} bbsem_status;
const char *bbsem_status_name(int st);

typedef struct { int code; char msg[512]; } bbsem_err;

/* ------------------------------------------------------------------ input projection (J1) */
typedef struct {
    const char *id;         /* stable transcript word id ("w000001") */
    const char *text;       /* original text, byte-identical to the transcript */
    int64_t start_us, end_us;
    const char *segment_id;
} bbsem_word;

typedef struct bbsem_input bbsem_input;
/* Parse a canonical blueberry.transcript.v1 JSON document (UTF-8). transcript_sha256 = the host's digest of the
 * transcript (SHA-256 of JCS, as SubtitleComposeInput.transcript_sha256) or NULL when the host has none; the component
 * never fabricates it. host_revision = opaque host document/revision token (e.g. subtitle document revision) or NULL. */
bbsem_input *bbsem_input_from_transcript_json(const char *json, size_t len, const char *transcript_sha256,
                                              const char *host_revision, bbsem_err *e);
/* Build a projection directly from words (copied). */
bbsem_input *bbsem_input_from_words(const char *transcript_id, const char *language, const char *direction,
                                    const bbsem_word *words, int n, const char *transcript_sha256,
                                    const char *host_revision, bbsem_err *e);
void bbsem_input_retain(bbsem_input *in);
void bbsem_input_release(bbsem_input *in);
int bbsem_input_count(const bbsem_input *in);
const bbsem_word *bbsem_input_word(const bbsem_input *in, int i);
const char *bbsem_input_transcript_id(const bbsem_input *in);
const char *bbsem_input_language(const bbsem_input *in);
const char *bbsem_input_transcript_sha256(const bbsem_input *in); /* "" when the host supplied none */
const char *bbsem_input_projection_sha256(const bbsem_input *in);  /* computed over the projection, always present */
const char *bbsem_input_host_revision(const bbsem_input *in);      /* "" when none */

/* ------------------------------------------------------------------ recommendations (J1/J2/J5) */
typedef enum {
    BBSEM_SRC_UNAVAILABLE = 0, /* no recommendation (not analysed / provider failed / not scored) */
    BBSEM_SRC_RULES = 1,       /* deterministic Rules provider */
    BBSEM_SRC_MODEL = 2,       /* ShenavaSanj model provider */
    BBSEM_SRC_OVERRIDE = 3     /* explicit user override / approved decision (host-owned) */
} bbsem_source;
const char *bbsem_source_name(bbsem_source s);

typedef enum { BBSEM_BREAK_NONE = 0, BBSEM_BREAK_PHRASE = 1, BBSEM_BREAK_SENTENCE = 2 } bbsem_break;

/* lexical/linguistic flags (rules analysis; informational, never visual) */
enum {
    BBSEM_F_FILLER = 1u << 0, BBSEM_F_FUNCTION = 1u << 1, BBSEM_F_NUMBER = 1u << 2, BBSEM_F_CURRENCY = 1u << 3,
    BBSEM_F_PERCENT = 1u << 4, BBSEM_F_LATIN = 1u << 5, BBSEM_F_NAME = 1u << 6, BBSEM_F_QUESTION_WORD = 1u << 7,
    BBSEM_F_NEGATION = 1u << 8, BBSEM_F_CTA = 1u << 9, BBSEM_F_SENTENCE_END = 1u << 10, BBSEM_F_COMMA = 1u << 11,
    BBSEM_F_PRICE = 1u << 12, BBSEM_F_UNIT = 1u << 13, BBSEM_F_EMOJI = 1u << 14, BBSEM_F_MIXED_SCRIPT = 1u << 15,
    BBSEM_F_QUESTION_END = 1u << 16, BBSEM_F_INTENSIFIER = 1u << 17, BBSEM_F_REPEAT = 1u << 18,
    BBSEM_F_EXCLAMATION = 1u << 19, BBSEM_F_QUANTITY = 1u << 20, BBSEM_F_TRUNCATED = 1u << 21, BBSEM_F_ZWNJ = 1u << 22
};
const char *bbsem_flag_name(uint32_t bit);

typedef struct {
    const char *word_id;        /* stable id from the input (pointer into the bound input) */
    double importance;          /* semantic importance 0..1 from score_source; -1 = unavailable. NOT ASR confidence */
    double confidence;          /* recommendation confidence 0..1 (uncalibrated, see SEMANTIC_ENGINE.md); -1 = none */
    double emphasis;            /* recommended emphasis 0..1 (maps to CueWord.emphasis); -1 = unavailable */
    int highlight;              /* recommended highlight 0/1 (maps to CueWord.highlight); -1 = unavailable */
    bbsem_break break_after;    /* recommended phrase/sentence boundary after this word (rules) */
    uint32_t flags;             /* BBSEM_F_* */
    bbsem_source score_source;  /* who produced importance */
    bbsem_source emphasis_source;  /* who decided emphasis */
    bbsem_source highlight_source; /* who decided highlight */
    bbsem_source break_source;     /* who decided break_after */
    int uncertain;              /* 1 when the provider marks this recommendation uncertain */
    int approved;               /* 1 when an approved user decision covers this word */
} bbsem_rec;

typedef struct {
    const char *word_id;
    int set_emphasis; double emphasis;     /* 0..1 */
    int set_highlight; int highlight;      /* 0/1 */
    int set_break; bbsem_break break_after;
    int approved;                          /* explicitly approved decision (all set fields are locked) */
} bbsem_override;

typedef enum { BBSEM_PROVIDER_RULES = 0, BBSEM_PROVIDER_MODEL = 1, BBSEM_PROVIDER_AUTO = 2 } bbsem_provider_kind;

typedef struct {
    bbsem_provider_kind provider;   /* default RULES (frozen F07) */
    int64_t phrase_pause_us;        /* pause >= this -> phrase boundary recommendation (default 280000) */
    int64_t sentence_pause_us;      /* pause >= this -> sentence boundary recommendation (default 700000) */
    double highlight_threshold;     /* default 0.62 */
    double max_highlight_ratio;     /* per phrase, default 0.34 */
    int suppress_fillers;           /* default 1 */
    double uncertain_margin;        /* model: |score-0.5| < margin -> uncertain (default 0.1) */
    /* PH06-J02 R4 PROPOSAL for owner review, default 0 = disabled (current decision policy, the one QA measured).
     * > 0: automatic highlight ranking compares emphasis quantised to this step (floor(e/q)); candidates in the same
     * step are ordered by the deterministic Rules importance, then by word order, so INT8 noise below the step cannot
     * reorder near-ties. The 0.62 threshold test itself is unchanged. Valid 0..0.25. */
    double decision_quantum;
} bbsem_options;
void bbsem_options_default(bbsem_options *o);

typedef struct {
    const char *provider_id;        /* "rules" | "shenavasanj" */
    const char *provider_version;   /* rules version or model descriptor version */
    const char *rules_version;      /* rules version used for boundaries/flags (always) */
    const char *model_repo;         /* "" for rules */
    const char *model_revision;     /* "" for rules */
    const char *model_file_sha256;  /* ONNX sha256, "" for rules */
    const char *vocab_sha256;       /* "" for rules */
    const char *model_variant;      /* "int8" ... */
    const char *runtime;            /* plugin info string (runtime + version), "" for rules */
    const char *tokenizer;          /* "bbsem-wordpiece-1 (BERT uncased normaliser)" or "" */
    int threads;
    const char *fallback_reason;    /* AUTO fell back to rules: why ("" otherwise) */
    /* PH06-J02 R3/R5: runtime identity, "" for rules. Integrity/identity facts only, never a trust claim. */
    const char *runtime_id;               /* manifest runtime_id, or "undeclared" when the plugin has no runtime manifest */
    const char *runtime_manifest_sha256;  /* SHA-256 of bbsem-runtime.json, "" when absent */
    const char *runtime_plugin_sha256;    /* SHA-256 of the loaded plugin file */
    const char *runtime_library_sha256;   /* SHA-256 of the manifest's runtime library (e.g. onnxruntime.dll), "" if none */
    const char *runtime_closure;          /* verified dependency closure loaded from the bundle, in load order */
    const char *model_handoff;            /* "verified-bytes-in-memory" (ABI 3) or "path-reopen-after-verify (ABI n)" */
    const char *runtime_trust;            /* always "unverified-engineering: ..." until D4 is adopted */
} bbsem_provenance;

typedef struct bbsem_result bbsem_result;
int bbsem_result_count(const bbsem_result *r);
const bbsem_rec *bbsem_result_rec(const bbsem_result *r, int i);
const bbsem_rec *bbsem_result_find(const bbsem_result *r, const char *word_id);
const bbsem_provenance *bbsem_result_provenance(const bbsem_result *r);
const bbsem_input *bbsem_result_input(const bbsem_result *r);   /* bound input (revision binding) */
uint64_t bbsem_result_generation(const bbsem_result *r);
int bbsem_result_orphan_overrides(const bbsem_result *r);       /* overrides naming unknown word ids (kept, reported) */
double bbsem_result_elapsed_ms(const bbsem_result *r);
/* JSON (component-private schema BBSEM_RESULT_SCHEMA). include_timing=0 gives a deterministic document. malloc'd. */
char *bbsem_result_to_json(const bbsem_result *r, int include_timing);
/* digest of the deterministic JSON with scores rounded to `decimals` (reproducibility checks) */
void bbsem_result_digest(const bbsem_result *r, int decimals, char hex[65]);
void bbsem_result_retain(bbsem_result *r);
void bbsem_result_release(bbsem_result *r);

/* ------------------------------------------------------------------ cancellation */
typedef struct bbsem_cancel bbsem_cancel;
bbsem_cancel *bbsem_cancel_new(void);
void bbsem_cancel_request(bbsem_cancel *c);   /* any thread; idempotent */
int bbsem_cancel_requested(const bbsem_cancel *c);
void bbsem_cancel_free(bbsem_cancel *c);

/* ------------------------------------------------------------------ context, model lifecycle (J3/J7) */
typedef struct {
    int max_concurrent;               /* concurrent analyses admitted (default 2); excess -> BBSEM_E_BUSY */
    int (*is_ui_thread)(void *user);  /* optional; blocking calls refuse on UI thread */
    void *user;
} bbsem_ctx_config;

typedef struct {
    const char *model_dir;    /* installed model data package directory (contains bbsem-model.json) */
    const char *plugin_path;  /* provider plugin DLL (runtime package) */
    int threads;              /* inference threads (default 4) */
} bbsem_model_spec;

/* PH06-J-MODEL01 (CR-002 plan §4.6): Foundation 1.5.0 verified-runtime / exact-pin route, a separate spec so that every
 * existing caller of bbsem_model_spec is unchanged. The model comes ONLY from the exact model package pin through the
 * host's asset service (identity, content pin, verified bytes) and the runtime ONLY from runtime_acquire of the leased,
 * trust-gated runtime package (plugin + ONNX Runtime + closure); no path, no environment, no search order. Product
 * builds refuse this route (BBSEM_E_UNAVAILABLE) until the owner activates the optional model; engineering builds use
 * it with whatever trust the host's gate establishes (test trust in CI). */
struct bbf_host_services_v1;   /* include/bbf/bbf_interop.h (Foundation 1.5.0) */
typedef struct {
    int struct_size;                       /* sizeof(bbsem_model_services_spec) */
    const struct bbf_host_services_v1 *services;
    void *module_ctx;                      /* the calling module's host context */
    const char *model_package_id;          /* exact model data package, e.g. "bb.semantic.shenavasanj-int8" */
    const char *model_package_version;     /* exact version (BBF_ASSET_PIN_EXACT); never substituted */
    const char *model_manifest_sha256;     /* optional package identity pin (64 lowercase hex) or NULL */
    const char *runtime_id;                /* runtime package, e.g. "runtime.semantic-ort" */
    const char *plugin_library;            /* base name of the plugin inside the runtime package, e.g. "bbss_ort.dll" */
    const char *runtime_library;           /* base name of the runtime library, e.g. "onnxruntime.dll" */
    int threads;
    /* PH06-J-MODEL03 (resource-aware optional FP32 path, J-MODEL03_CRITERIA.md section 3). Appended. Evaluated before
     * any model byte is read or any runtime is leased; a refusal returns BBSEM_E_NOMEM and leaves the context
     * Rules-capable.
     * PH06-J-MODEL-INT01 (QA03 follow-up): resource admission is MANDATORY in every product library variant (built
     * without BBSEM_ENGINEERING_RUNTIME): a product caller must pass the full struct with min_available_mib > 0 AND
     * min_total_mib > 0, otherwise the route returns BBSEM_E_ARG ("explicit resource admission required") before the
     * activation gate, the host services or any byte is touched. There is no zero/default bypass in product paths.
     * Only engineering/test builds (BBSEM_ENGINEERING_RUNTIME, never shipped) keep the J-MODEL03 measurement semantics
     * (V1-size struct or 0 = no check) so recorded evidence stays reproducible; BBSEM_ADMISSION_REQUIRED forces the
     * product rule in an engineering build too. */
    int min_available_mib;                 /* refuse when OS-reported available physical memory is below this (product: 2048) */
    int min_total_mib;                     /* refuse when total physical memory is below this (device suitability, product: 7168) */
} bbsem_model_services_spec;
#define BBSEM_MODEL_SERVICES_SPEC_V1_SIZE ((int)offsetof(bbsem_model_services_spec, min_available_mib))
/* 1 when this library variant requires explicit resource admission on the services route (all product variants). */
int bbsem_admission_required(void);
/* PH06-J-MODEL03: OS memory facts used by the admission check (also for the host's install-time suitability check).
 * Returns 0 and fills both values in MiB, or -1 when the platform cannot report them. */
int bbsem_system_memory_mib(int64_t *total_mib, int64_t *available_mib);

typedef struct bbsem_ctx bbsem_ctx;
bbsem_ctx *bbsem_ctx_create(const bbsem_ctx_config *cfg);
/* Blocking model load (host job thread). Verifies descriptor, identity, sizes and SHA-256 of every file before the
 * runtime sees them. Failure leaves the context Rules-capable. A load while a model is loaded fails BUSY. */
int bbsem_ctx_load_model(bbsem_ctx *c, const bbsem_model_spec *spec, bbsem_cancel *cancel, bbsem_err *e);
/* Same contract as bbsem_ctx_load_model, through the Foundation services route (spec above). */
int bbsem_ctx_load_model_services(bbsem_ctx *c, const bbsem_model_services_spec *spec, bbsem_cancel *cancel, bbsem_err *e);
int bbsem_ctx_model_loaded(bbsem_ctx *c);
double bbsem_ctx_model_load_ms(bbsem_ctx *c);
/* non-destructive: BBSEM_OK when unload would succeed now, BBSEM_E_BUSY while analyses run or model results are owned */
int bbsem_ctx_unload_check(bbsem_ctx *c);
int bbsem_ctx_unload_if_idle(bbsem_ctx *c);
/* cancel active analyses, wait up to timeout_ms for them and for owned model results; stays loaded on timeout */
int bbsem_ctx_cancel_and_unload(bbsem_ctx *c, int timeout_ms);
int bbsem_ctx_active(bbsem_ctx *c);        /* analyses in flight */
int bbsem_ctx_model_leases(bbsem_ctx *c);  /* live results that reference the loaded model */
/* destroy: refuses (BBSEM_E_BUSY) while analyses run; results must be released first */
int bbsem_ctx_destroy(bbsem_ctx *c);

/* Blocking analysis job body. overrides may be NULL. generation = host-assigned monotonically increasing number per
 * (document) analysis target; carried in the result for stale-result rejection. */
int bbsem_analyze(bbsem_ctx *c, bbsem_input *in, const bbsem_options *o, const bbsem_override *ov, int nov,
                  uint64_t generation, bbsem_cancel *cancel, bbsem_result **out, bbsem_err *e);

/* ------------------------------------------------------------------ stale-result guard (J7) */
/* Latest-wins acceptance slot per analysis target. begin() issues a new generation; accept() takes ownership of a
 * result only when its generation is the newest begun and its input revision matches the expected projection digest.
 * Older results are refused with BBSEM_E_STALE and released by the caller. */
typedef struct bbsem_slot bbsem_slot;
bbsem_slot *bbsem_slot_new(void);
uint64_t bbsem_slot_begin(bbsem_slot *s);
int bbsem_slot_accept(bbsem_slot *s, bbsem_result *r, const char *expected_projection_sha256);
bbsem_result *bbsem_slot_current(bbsem_slot *s); /* retained; caller releases */
void bbsem_slot_free(bbsem_slot *s);

/* ------------------------------------------------------------------ tokenizer (J4; exposed for parity tests) */
typedef struct bbsem_wordpiece bbsem_wordpiece;
bbsem_wordpiece *bbsem_wp_load(const char *vocab_path, bbsem_err *e);
void bbsem_wp_free(bbsem_wordpiece *wp);
int bbsem_wp_size(const bbsem_wordpiece *wp);
const char *bbsem_wp_normalizer_source(void); /* identity of the generated upstream normaliser table (J02 R1) */
/* HF BertTokenizer(is_split_into_words) equivalent: [CLS] tokens [SEP]; word_of[t] = word index or -1.
 * max_len > 0 truncates to max_len tokens including specials. Returns token count (may exceed cap: then grow). */
int bbsem_wp_encode(const bbsem_wordpiece *wp, const char *const *words, int n, int max_len, int32_t *ids,
                    int *word_of, int cap);

/* ------------------------------------------------------------------ Persian text helpers (rules) */
uint32_t bbsem_fa_flags(const char *word);
void bbsem_fa_key(const char *word, char *out, size_t cap);
int bbsem_utf8_len(const char *s);
int bbsem_utf8_next(const char *s, uint32_t *cp);
int bbsem_utf8_valid(const char *s, size_t n);

#ifdef __cplusplus
}
#endif
#endif
