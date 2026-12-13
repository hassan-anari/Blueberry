/* Subtitle Studio model and host binding (PH06-SS-I01; owner: Subtitle Studio task, compiled into B-UI's bb_ui only in
 * the isolated engineering configuration -DBB_ENG_SUBTITLE_STUDIO=ON). Main (UI) thread unless stated otherwise.
 *
 * Everything the Studio shows comes from the real product services; nothing here is a mockup:
 *   - the engine is the CANONICAL packaged bb.subtitle 1.1.0 (subtitle@1 only) loaded by the real native host through
 *     the package manager's trust gate (bbf_host_require on the UI thread). Every engine call is a 1.5.0 host engine call
 *     (bbf_host_engine_call: host-side request/result schema validation, quarantine) on a host job of "bb.subtitle"
 *     (bbf_host_submit), one at a time: compose (with the component-private Rules semantic and the user's overrides),
 *     render_preview, export_srt / export_ass / export_vtt and import_srt. Templates and fonts reach the engine only as
 *     verified asset leases (no packages path);
 *   - the template catalog is read from the installed bb.tpl.core through a verified asset lease (bbf_pkg_lease_asset:
 *     signed inventory; each template.json read through a held, hash-checked handle); every pin is the exact template id,
 *     version and content SHA-256. A pinned template that is not installed is NOT_FOUND and one with other bytes is
 *     VERIFY: never substituted;
 *   - persistence is the admitted storage contract only, no migration: a domain.v1 `document` entity (doc_kind
 *     "subtitle_doc", schema "blueberry.subtitle_compose_request.v1", body = the operations.v1 SubtitleComposeInput: the
 *     edited transcript, its JCS digest, style_ref pin, style, rules and the semantic options with the user's
 *     overrides) attached to a content item, written with bbf_entity_create / bbf_entity_update against the exact
 *     (rev, sha256) base the Studio opened (stale -> BBF_E_CONFLICT, nothing written); the imported source transcript is
 *     kept unchanged as a `document` (doc_kind "transcript", schema "blueberry.transcript.v1"); imported and exported
 *     files are registered as external assets (bbf_asset_register: path + SHA-256, never moved); package pins of the
 *     template pack and fonts are verified pins (bbf_pin_add_verified, holder "content");
 *   - the optional Semantic model is NOT available: it is shown as unavailable, never enabled, never requested. */
#ifndef BB_SUBTITLE_H
#define BB_SUBTITLE_H
#include "bbf/bbf_core.h"
#include <stdint.h>
#include <stddef.h>

#define BB_SS_MAX_WORDS 1000000      /* transcript.v1 words maxItems; the mirror grows on demand (I02 D) */
#define BB_SS_MAX_CUES 20000         /* subtitle.v1 cues maxItems */
#define BB_SS_MAX_TPL 24
#define BB_SS_MAX_PROJ 64
#define BB_SS_MAX_ORPHANS 64
#define BB_SS_UNDO 64
#define BB_SS_UNDO_BYTES (48u * 1024u * 1024u)   /* undo + redo snapshots together (long transcripts) */
#define BB_SS_PARTS_MAX 64           /* range parts of one transcript (Media TRANSCRIPT_PARTS_PROPOSAL) */

/* overall state of the Studio page */
enum {
    BB_SS_NO_HOST = 0,          /* no native host / package manager in this run */
    BB_SS_NOT_INSTALLED,        /* bb.subtitle is not installed (the engineering kit may install the canonical packages) */
    BB_SS_ENGINE_UNAVAILABLE,   /* installed but the host refused it (load / table): reason in last_status / err */
    BB_SS_NO_WORKSPACE,         /* no workspace / brand open */
    BB_SS_LIST,                 /* engine ready, no project open: the project chooser */
    BB_SS_READY                 /* a project is open */
};
/* template pin of the open project, as the installed bb.tpl.core answers now */
enum { BB_PIN_UNKNOWN = 0, BB_PIN_OK, BB_PIN_NOT_FOUND, BB_PIN_VERIFY };
/* Style.highlight tri-state (D1): absent = template, null = emphasis colour off, value = colour */
enum { BB_EMPH_TEMPLATE = 0, BB_EMPH_OFF, BB_EMPH_COLOR };
/* export formats */
enum { BB_FMT_SRT = 0, BB_FMT_ASS, BB_FMT_VTT, BB_FMT_COUNT };

typedef struct bb_ss_word {
    char id[16], seg[16];
    const char *text;                /* <= 200 code points; points into the open body, valid until the next change */
    long long start_us, end_us;
    double conf; int has_conf;
    int low;                         /* has_conf && conf < the transcript's own low_confidence_threshold (P1: unknown is never low) */
    int timing_edited;               /* start/end differ from the verified source word (a user edit; the source is unchanged) */
    /* from the last compose (the document) */
    int cue;                         /* cue index, -1 when not composed */
    double emphasis; int highlight;
    /* Rules baseline (compose without overrides; only computed when overrides exist) */
    double rules_emphasis; int rules_highlight;
    /* manual overrides (semantic.overrides) */
    int ov_highlight, ov_highlight_v;   /* set, value */
    int ov_break, ov_break_v;
} bb_ss_word;
typedef struct bb_ss_cue { char id[16]; long long start_us, end_us; int first, n, rtl; } bb_ss_cue;
typedef struct bb_ss_tpl {
    char id[100], version[40], sha[65], name_en[120], name_fa[160];
    int has_active;                  /* template defines states.active (the currently spoken word) */
    char active_param[40];           /* colour parameter bound ONLY to states.active / background.active_color ("" none) */
    int active_shared;               /* the template's active colour parameter also drives states.highlight (not independent) */
    char active_default[16];
    /* the template's own look (M5: a new project's Style starts from it instead of a fixed white fill + black outline,
     * which the engine applies OVER the template: "the resolved Style wins") */
    char def_fill[16]; double def_size; int def_weight; int has_stroke, has_shadow, has_background;
    char desc_en[300], desc_fa[400];
} bb_ss_tpl;
typedef struct bb_ss_proj { char id[37], content_id[37], title[200], tpl[100]; long long rev; int words; int parts;
                           int legacy; /* 0 subtitle_project.v1 + transcript_ref, 1 D-SS-01 A, 2 D-SS-02 parts (read-only) */ } bb_ss_proj;
typedef struct bb_ss_orphan { char word_id[16], field[16]; } bb_ss_orphan;

typedef struct bb_ss {
    int state;
    int last_status;                 /* bbf status of the last operation */
    char err[480];                   /* engineering detail (the UI shows localised text) */
    char engine_version[32];
    int busy; const char *busy_what; /* i18n key of the running job */
    int install_running, install_status;
    /* project chooser */
    bb_ss_proj proj[BB_SS_MAX_PROJ]; int nproj, proj_status;
    int import_status; char import_err[300]; int import_kind; /* 1 transcript json, 2 srt */
    int import_warnings, import_cues;
    char import_reason_key[64];      /* localized reason of a refused import ("" none) */
    int import_rollback;             /* last failed import: 1 rolled back and verified (nothing left), -1 NOT verified */
    /* the open project */
    char doc_id[37], content_id[37], title[200], transcript_doc_id[37];
    long long doc_rev; char doc_sha[65];
    int dirty, save_status, pins_status, pins_added; long long saved_rev;
    /* Content Domain stage policy (storage enforces it; the Studio shows why): stage of the content item as last read,
     * whether a save is blocked before it is tried (key of the reason) and the outcome of the last save */
    char content_stage[16];
    char save_block_key[64];         /* "" = Save allowed; else the i18n key of why it is not */
    char save_reason_key[64];        /* i18n key of the last refused save's reason ("" none) */
    int save_demoted;                /* the last save moved approved content back to review (storage policy) */
    int pins_released_verified;      /* a failed save released the pins it added and the release was read back */
    /* persistence (I03 B, PR #115 candidate): the project references its immutable source transcript (transcript_ref);
     * edits and overrides live in the project document. legacy: 0 current, 1 D-SS-01 A compose request, 2 D-SS-02 parts
     * project - previous engineering records, opened read-only (never rewritten, migrated or deleted) */
    int parts; int nparts; int legacy; int nedits;
    char transcript_id[37];
    int ref_status; char ref_reason[40];      /* last transcript_ref verification (reason, "" OK) */
    char ref_rule[8];                         /* the deciding check R0a..R14 ("" OK) */
    /* section 4a of the admitted contract, for the open project's verified source (I04) */
    char src_scope[20];                       /* whole_source | requested_range (the producer's commitment) */
    long long src_extent_start_us, src_extent_end_us;   /* -1 when the extent is null (one whole-source part) */
    int src_part_count;
    int conf_unknown, conf_low;               /* words with null confidence (unknown) / below the threshold (low) */
    double low_threshold;                     /* the transcript's own low_confidence_threshold */
    char word_timing[16];                     /* engine.word_timing as stored: native | token | ctc | none */
    int timing_edited;                        /* words whose timing the user edited (project edits only) */
    int ref_words, ref_parts;                 /* last bb_ss_import_ref verification */
    char open_reason_key[64];                 /* localized reason of a refused open ("" none) */
    int import_reopened;                      /* the last import / handoff reopened the existing project (nothing written) */
    char language[16]; int rtl; int media_w, media_h;
    bb_ss_word *w; int nwords;       /* w: BB_SS_MAX_WORDS entries */
    bb_ss_cue *cue; int ncues;
    int provider_rules;              /* 1 Rules (default), 0 Off (manual only) */
    int provider_model;              /* PH06-SEM-ACT01: 1 when the document asks the optional FP32 model explicitly (never substituted) */
    int noverrides;
    bb_ss_orphan orphan[BB_SS_MAX_ORPHANS]; int norphans;
    int compose_status; char compose_msg[400]; unsigned composes; int engine_orphans, engine_applied;
    unsigned doc_seq;                /* increments with every accepted compose */
    /* style / template */
    bb_ss_tpl tpl[BB_SS_MAX_TPL]; int ntpl, catalog_status; char tpl_pack_version[40];
    char pin_id[100], pin_version[40], pin_sha[65]; int pin_state, pin_index;
    char active_color[16];           /* "" = template default */
    int emph_mode; char emph_color[16];
    double font_size_px; int weight; char fill[16]; int outline_on; double outline_px; char anchor[24];
    /* selection, playhead, preview */
    int sel; long long playhead_us, duration_us;
    uint64_t pv_tex; int pv_w, pv_h; int preview_status; long long pv_at_us; unsigned pv_doc_seq; char pv_sha[65]; unsigned previews;
    int timing_status; char timing_msg_key[64];
    /* SUB-04 spot check (beginning / middle / end frames, the same render_preview as the Studio) */
    uint64_t spot_tex[3]; int spot_status[3]; long long spot_at_us[3]; unsigned spot_seq[3]; int spot_running;
    /* export */
    int exp_status[BB_FMT_COUNT]; int exp_cues[BB_FMT_COUNT]; char exp_path[BB_FMT_COUNT][1024]; char exp_sha[BB_FMT_COUNT][65];
    char export_dir[1024];
    /* undo / redo */
    int can_undo, can_redo;
    int undo_depth, redo_depth;      /* recorded user operations (one per Apply / control change) */
    unsigned edits, undos, redos;
} bb_ss;

const bb_ss *bb_ss_get(void);
/* once per frame on the UI thread: binds the host and the open workspace, completes the finished job, starts the next.
 * ui is the cui_ctx* the preview texture belongs to (NULL: headless model tests). 1 while work is pending. */
int bb_ss_poll(void *ui, void *host /* bbf_host* */, void *jobs /* bbf_jobs* */);
int bb_ss_pending(void);
int bb_ss_wait_idle(void *ui, int timeout_ms);
int bb_ss_quiesce(int timeout_ms);
void bb_ss_forget_textures(void);
const char *bb_ss_status_key(int status);

/* chooser */
int bb_ss_install_engineering(void);
int bb_ss_refresh_projects(void);
int bb_ss_import_file(const char *path);              /* blueberry.transcript.v1 JSON or .srt -> a new project */
/* Media handoff (MA-06): open an existing transcript document of an existing content item as a new Studio project of
 * THAT content item (content identity, word ids, absolute times, source/engine provenance kept; nothing re-registered) */
int bb_ss_import_transcript(const char *content_id, const char *transcript_doc_id);
int bb_ss_import_sample(void);
/* PRV-R04 (PRV-022): the import's own checks, before any engine or storage work. bb_ss_import_file normalises the
 * path (surrounding whitespace and quotes), refuses a media file (Import video is the route) and any other extension than
 * .srt / .json (BBF_E_UNSUPPORTED), and a path that does not exist (BBF_E_NOT_FOUND, ss.reason.file_missing); a file that
 * cannot be read is ss.reason.file_unreadable, a network path ss.reason.file_not_local. None of these needs Media or ASR. */
enum { BB_SS_FILE_OTHER = 0, BB_SS_FILE_JSON, BB_SS_FILE_SRT, BB_SS_FILE_MEDIA };
int bb_ss_path_normalize(const char *in, char *out, size_t cap);
int bb_ss_file_kind(const char *path);
int bb_ss_sample_available(void);                      /* 1 when the built-in sample ships with this installation */
/* PRV-R04: the exact active version of a Studio package ("bb.subtitle", "bb.tpl.core", "font.base"): 1 active (ver
 * filled), 0 not installed/active, -1 no package manager. Registry read only. */
int bb_ss_pkg_active(const char *package_id, char *ver, size_t cap);
/* I03 B: an explicit transcript_ref (JSON). Every part verified (R0..R12); more than one part -> BBF_E_UNSUPPORTED
 * (ss.reason.long_gated, nothing written: long-transcript editing is not enabled); one part -> the document's handoff */
int bb_ss_import_ref(const char *ref_json);
/* verification only (no project, nothing written): words / segments / compose digest / reason of a transcript_ref */
int bb_ss_verify_ref(const char *ref_json, const char *project_content_id, int *words, int *segments, char transcript_sha[65], char reason[40]);
/* producer-side helper (D1 harness): the reference to stored documents named in time order; owned JSON (free) */
char *bb_ss_ref_from_documents(const char *const *doc_ids, int n);                        /* engineering kit sample transcript (a valid persisted fixture) */
int bb_ss_open(const char *doc_id);
int bb_ss_close(void);
int bb_ss_reopen(void);                               /* discard local edits, open the stored head */
int bb_ss_save(void);
/* transcript editing (SS-01/02): word ids are kept; every accepted edit is undoable and re-runs Rules analysis */
int bb_ss_select(int word);
int bb_ss_seek(long long t_us);
int bb_ss_set_text(int word, const char *text);
int bb_ss_set_timing(int word, long long start_us, long long end_us);
/* one user Apply of the word editor: text and timing validated together, all or nothing, ONE undo step; unchanged
 * values create no undo step */
int bb_ss_apply_word(int word, const char *text, long long start_us, long long end_us);
int bb_ss_delete_word(int word);
int bb_ss_undo(void);
int bb_ss_redo(void);
/* semantic (SS-03): provider Rules (default) or Off; manual overrides win over Rules and survive re-analysis */
int bb_ss_set_provider_rules(int on);
/* PH06-SEM-ACT01: "rules" | "off" | "model" (explicit FP32 request; the engine refuses it truthfully until admitted) */
int bb_ss_set_provider(const char *provider);
/* PH06-SEM-ACT03 (Option A): an explicit FP32 compose (document provider "model") is not submitted by the Studio as a
 * plain host job. When a model route is set (engineering Studio: the Semantic activation controller), the compose is
 * handed to it: it admits the request (shared Resource Admission), prepares bb.subtitle and submits the ONE FP32 job,
 * whose worker calls work() (the same subtitle@1 compose through the host, signed-feature gate included). submit
 * returns BBF_OK (done() then reports completion) or the refusal status and message, which the Studio shows as the
 * compose result: never a Rules substitute. With no route set, the compose goes to the host as before and the host's
 * signed-feature gate decides (unchanged). */
typedef struct bb_ss_model_route {
    void *user;
    int (*submit)(void *user, int (*work)(void *arg, volatile int *cancel, char *msg, size_t cap), void *arg, char *msg, size_t cap);
    int (*done)(void *user);        /* 1 when the submitted work has finished (its status is in the work's result) */
    void (*cancel)(void *user);
} bb_ss_model_route;
void bb_ss_set_model_route(const bb_ss_model_route *r);   /* NULL removes it */
int bb_ss_compose_now(void);                              /* queue a compose of the open document (BBF_E_STATE without one) */
int bb_ss_set_override_highlight(int word, int value /* 0/1, -1 clears */);
int bb_ss_set_override_break(int word, int value /* 0/1, -1 clears */);
int bb_ss_drop_orphans(void);
int bb_ss_reanalyse(void);
/* style (SS-04/05/06) */
int bb_ss_set_template(int catalog_index);
int bb_ss_set_active_color(const char *hex8 /* "" or NULL = template default */);
int bb_ss_set_emphasis(int mode, const char *hex8);
int bb_ss_set_style(double font_size_px, const char *fill_hex8, int outline_on, const char *anchor); /* changes only what differs */
/* one property each: the other style members (and the outline's colour/width) are kept */
int bb_ss_set_font_size(double font_size_px);
int bb_ss_set_fill(const char *fill_hex8);
int bb_ss_set_outline(int on);
int bb_ss_set_anchor(const char *anchor);
int bb_ss_refresh_catalog(void);
/* preview (SS-07) and export/import (SS-08) */
int bb_ss_preview(void);
int bb_ss_spot_check(void);                            /* SUB-04: render the beginning / middle / end frames */
void bb_ss_preview_size(int w, int h);
int bb_ss_export(int fmt);
void bb_ss_set_export_dir(const char *dir);
/* tests: the composed document / the persisted body (owned copies, bbf_free) and the last preview PNG path */
char *bb_ss_document_json(void);
char *bb_ss_body_json(void);
const char *bb_ss_preview_path(void);
/* cached template sample frames (SUB-02 picker / SUB-03 cards): the engine's own render_preview of a fixed sample line
 * with each installed template, keyed by template id + version + SHA-256; 0 until rendered */
uint64_t bb_ss_tpl_preview(int catalog_index);
int bb_ss_tpl_preview_status(int catalog_index);
#endif
