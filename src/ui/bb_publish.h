/* PH07-PUB-I01 local Publishing workspace and SOC-03 Post Composer model (owner: Phase 07 publishing slice; B-UI
 * conventions). Instagram is the only V1 target. The composer works on the ONE canonical content model of the open
 * workspace (bb_content.h service, bbf_storage_sync.h 1.4.0/1.5.0 entity API, bbf_storage_ext.h asset registry):
 *
 *  - a local publication draft is ONE revisioned `document` child of the content item (domain.v1 DocumentData,
 *    doc_kind "caption", schema BB_PUB_SCHEMA). There is no second database and no cache outliving a scope change.
 *    Every write states its exact base (rev + sha256); the storage stage / authority policy runs inside every write
 *    (a deliverable change of approved content returns it to review; scheduled / published content is refused).
 *  - unsaved edits of an existing draft are kept as storage autosave (bbf_autosave_*) for restart recovery.
 *  - media are `asset` entities of the content whose local file is verified through the asset registry record with the
 *    SAME id (deep SHA-256 re-check). PUB-CR-02 (proposal, not admitted) documents that binding.
 *  - BB_PUB_SCHEMA is proposal PUB-CR-01 (not admitted): drafts are written only in never-linked local workspaces.
 *  - nothing here connects an account, uploads, schedules or publishes; those readiness rows are BLOCKED.
 * Main (UI) thread only (the context's store handle belongs to it). */
#ifndef BB_PUBLISH_H
#define BB_PUBLISH_H
#include "bb_content.h"
#include <stddef.h>

#define BB_PUB_SCHEMA "blueberry.publication_draft.v1"   /* PUB-CR-01 proposal (CONTRACT_PROPOSALS.md) */
#define BB_PUB_DOC_KIND "caption"
#define BB_PUB_PLATFORM "instagram"

/* Instagram limits used by the readiness checklist (Instagram Help Center / Graph API content publishing limits) */
#define BB_PUB_CAPTION_MAX_CP 2200      /* published text: caption + appended hashtags, in code points */
#define BB_PUB_HASHTAG_MAX 30           /* hashtags in the published text (caption tokens + chips) */
#define BB_PUB_TAG_MAX_CP 100           /* one hashtag, without '#' */
#define BB_PUB_CAROUSEL_MIN 2
#define BB_PUB_CAROUSEL_MAX 10
#define BB_PUB_MEDIA_MAX BB_PUB_CAROUSEL_MAX
#define BB_PUB_CAPTION_BUF (BB_PUB_CAPTION_MAX_CP * 4 + 8)   /* full limit of 4-byte UTF-8 + slack: never cut silently */
#define BB_PUB_TAGS_BUF (BB_PUB_HASHTAG_MAX * (BB_PUB_TAG_MAX_CP * 4 + 2) + 8)
#define BB_PUB_ASSETS_MAX 64            /* assets of one content item listed by the composer (more are counted) */

/* Instagram formats (domain.v1 ContentFormat + the gated story) */
enum { BB_PUB_FMT_REEL = 0, BB_PUB_FMT_IMAGE, BB_PUB_FMT_CAROUSEL, BB_PUB_FMT_STORY, BB_PUB_FMT_COUNT, BB_PUB_FMT_UNKNOWN = -1 };
const char *bb_pub_format_name(int fmt);          /* "reel" ... */
int bb_pub_format_of(const char *name);           /* BB_PUB_FMT_* or BB_PUB_FMT_UNKNOWN */
/* format suggested for a content item's ContentFormat ("reel"/"image"/"carousel"; undecided/other -> reel) */
int bb_pub_format_for_content(const char *content_format);

/* asset verification against the local registry record with the same id */
enum { BB_PUB_AV_UNCHECKED = 0,     /* not verified in this session */
       BB_PUB_AV_VERIFIED,          /* registry deep check ok AND registry sha256 == asset entity sha256 */
       BB_PUB_AV_MISSING,           /* file not found at the registered path */
       BB_PUB_AV_MISMATCH,          /* file content changed (re-hashed SHA-256 differs) */
       BB_PUB_AV_STALE,             /* size / mtime differ (stat only) */
       BB_PUB_AV_NO_LOCAL,          /* no registry record on this device (synced from elsewhere / not registered) */
       BB_PUB_AV_FINGERPRINT,       /* registry record and asset entity name different files */
       BB_PUB_AV_REFUSED,           /* path refused by the local-path policy (UNC / remote) */
       BB_PUB_AV_ERROR,             /* storage error */
       BB_PUB_AV_COUNT };
const char *bb_pub_av_key(int av);   /* i18n key "pub.av.<token>" */

/* asset kinds the composer can publish (AssetData.kind) */
enum { BB_PUB_MEDIA_VIDEO = 0, BB_PUB_MEDIA_IMAGE, BB_PUB_MEDIA_OTHER };

typedef struct bb_pub_asset {
    char id[37];
    long long rev;
    char sha256[65];                 /* entity revision digest */
    char file_sha256[65];            /* AssetData.sha256 (file fingerprint) */
    char kind[24];                   /* AssetData.kind */
    int media;                       /* BB_PUB_MEDIA_* */
    char name[256];                  /* AssetData.display_name */
    char mime[80];
    long long size;
    int deleted;
    /* local registry facts (filled by bb_pub_asset_verify) */
    int av;                          /* BB_PUB_AV_* */
    char path[1024];                 /* registered local path ("" unknown) */
} bb_pub_asset;

/* the asset entities of content_id from bbf_entity_list_json("asset"); rows (>= 0) or < 0. *total (may be NULL) = all
 * assets of the content (more than cap are counted, never silently dropped). Order: storage order. */
int bb_pub_assets_of(const char *asset_list_json, const char *content_id, bb_pub_asset *out, int cap, int *total);

/* one selected media item of a draft: the exact asset revision and file fingerprint chosen */
typedef struct bb_pub_media_ref {
    char asset_id[37];
    long long asset_rev;
    char asset_sha256[65];
    char file_sha256[65];
} bb_pub_media_ref;

/* the editable members of a local publication draft */
typedef struct bb_pub_fields {
    int format;                                  /* BB_PUB_FMT_* */
    char caption[BB_PUB_CAPTION_BUF];
    char tags[BB_PUB_TAGS_BUF];                  /* comma separated, without '#' (cui_tag_input form) */
    int nmedia;
    bb_pub_media_ref media[BB_PUB_MEDIA_MAX];
} bb_pub_fields;
int bb_pub_fields_equal(const bb_pub_fields *a, const bb_pub_fields *b);

typedef struct bb_pub_draft {
    int present;                     /* a live draft exists for the content */
    int live_count;                  /* live drafts bound to the content (> 1: editing refused) */
    char id[37];
    long long rev;
    char sha256[65];
    int pending_ops;
    char updated_at[32];
    int unfit;                       /* a stored member cannot be held by the editor (shown, never rewritten) */
    bb_pub_fields f;
    char *data_json;                 /* owned copy of the head data (other members preserved verbatim on write) */
} bb_pub_draft;
/* find the publication draft of content_id in a document list (bbf_entity_list_json("document")) */
int bb_pub_draft_find(const char *doc_list_json, const char *content_id, bb_pub_draft *out);
void bb_pub_draft_free(bb_pub_draft *d);
/* parse the fields of one DocumentData (data object); 0 ok, < 0 not a publication draft, 1 parsed but unfit */
int bb_pub_fields_parse(const char *data_json, bb_pub_fields *out);
/* new DocumentData: base (may be NULL = new draft) keeps every member it has; content_id / doc_kind / schema are set
 * on create only (immutable after); body.platform/format/caption/hashtags/media are written from f. Validation: strict
 * UTF-8; caption <= BB_PUB_CAPTION_MAX_CP code points; each tag valid; refusals set *why (BB_PUB_V_*). owned or NULL. */
enum { BB_PUB_V_OK = 0, BB_PUB_V_CAPTION_INVALID, BB_PUB_V_CAPTION_TOO_LONG, BB_PUB_V_TAG_INVALID, BB_PUB_V_TAG_TOO_LONG,
       BB_PUB_V_TOO_MANY_TAGS, BB_PUB_V_TEXT_TOO_LONG, BB_PUB_V_FORMAT, BB_PUB_V_MEDIA };
char *bb_pub_draft_build(const char *base_data_json, const char *content_id, const bb_pub_fields *f, int *why, bbf_error *err);

/* hashtags: tags split from the comma list (trimmed, a leading '#' removed); returns count (>= 0) or -BB_PUB_V_* when a
 * tag is invalid (whitespace, '#', ',', control characters) or too long; out (may be NULL) receives up to cap tags */
int bb_pub_tags_split(const char *tags, char out[][BB_PUB_TAG_MAX_CP * 4 + 2], int cap);
/* '#tag' tokens written inside the caption itself */
int bb_pub_caption_hashtags(const char *caption);
/* the exact text a manual publish pastes: caption, a blank line, then "#a #b" (no tag block when there are no tags);
 * owned (bbf_free) */
char *bb_pub_publish_text(const bb_pub_fields *f);

/* ---------------------------------------------------------------- readiness */
enum { BB_PUB_R_PASS = 0, BB_PUB_R_WARN, BB_PUB_R_FAIL, BB_PUB_R_BLOCKED, BB_PUB_R_INFO };
enum { BB_PUB_CHK_IDENTITY = 0, BB_PUB_CHK_FORMAT, BB_PUB_CHK_MEDIA, BB_PUB_CHK_VERIFIED, BB_PUB_CHK_CAPTION, BB_PUB_CHK_DRAFT,
       BB_PUB_CHK_APPROVAL, BB_PUB_CHK_ACCOUNT, BB_PUB_CHK_LIVE, BB_PUB_CHK_COUNT };
typedef struct bb_pub_check {
    int id;                          /* BB_PUB_CHK_* */
    int state;                       /* BB_PUB_R_* */
    char key[64];                    /* i18n key of the sentence ("pub.r.<check>.<state>") */
    long long n1, n2;                /* numbers the sentence names (revisions, counts) */
} bb_pub_check;
typedef struct bb_pub_inputs {
    int content_ok;                  /* the content item was read at its exact head */
    long long content_rev, opened_rev;   /* head and the revision the opener displayed (0 = none claimed) */
    const char *content_stage;
    int content_deleted;
    const bb_pub_fields *f;          /* what the composer holds now */
    const bb_pub_asset *media[BB_PUB_MEDIA_MAX];   /* resolved assets of f->media (NULL = not found among the content's assets) */
    int draft_present, dirty, draft_failed, draft_stale, unfit;
    long long draft_rev;
} bb_pub_inputs;
/* fills out[BB_PUB_CHK_COUNT]; returns 1 when the manual publishing fallback is ready (no FAIL in identity..draft and the
 * format is not gated) */
int bb_pub_readiness(const bb_pub_inputs *in, bb_pub_check out[BB_PUB_CHK_COUNT]);

/* ---------------------------------------------------------------- service on the live context (bb_content_svc()) */
/* drafts are written only in a never-linked local workspace (PUB-CR-01); 0 = writable, else the i18n reason key */
const char *bb_pub_write_block(const bb_content_service *s);
char *bb_pub_doc_list_json(const bb_content_service *s, bbf_error *err);
char *bb_pub_asset_list_json(const bb_content_service *s, bbf_error *err);
/* create (base_rev == 0) or update(base_rev, base_sha256) the draft document; the write gate is applied first */
int bb_pub_draft_save(const bb_content_service *s, const char *draft_id, long long base_rev, const char *base_sha256,
                      const char *data_json, char out_id[37], long long *new_rev, char new_sha[65], bbf_error *err);
/* storage autosave of an existing draft (restart recovery); list finds the draft's autosave */
int bb_pub_autosave(const bb_content_service *s, const char *draft_id, long long base_rev, const char *base_sha256,
                    const char *data_json, bbf_error *err);
typedef struct bb_pub_autosave_rec {
    int present, stale;
    long long base_rev;
    char base_sha256[65];
    long long updated_ms;
    char *data_json;                 /* owned */
} bb_pub_autosave_rec;
int bb_pub_autosave_find(const bb_content_service *s, const char *draft_id, bb_pub_autosave_rec *out, bbf_error *err);
void bb_pub_autosave_free(bb_pub_autosave_rec *r);
int bb_pub_autosave_discard(const bb_content_service *s, const char *draft_id, bbf_error *err);
/* deep verification of one asset through the registry record with the same id; fills a->av and a->path */
int bb_pub_asset_verify(const bb_content_service *s, bb_pub_asset *a, int deep, bbf_error *err);
/* attach a local export file to the content: registry record (bbf_asset_register) + asset entity with the same id and
 * the registry fingerprint (PUB-CR-02), written in ONE storage transaction (QA-B2): both or neither, also on a crash.
 * kind = AssetData.kind ("video" / "image"). out_id receives the asset id.
 * Refused before anything is written: a content item that is unknown, of another brand (FORBIDDEN) or deleted (STATE),
 * an invalid content id (ARG), a linked workspace (FORBIDDEN, write gate). Storage repeats these checks (bb_stg_policy).
 * Duplicate attach is deterministic: the same file (same content, kind, path and SHA-256) answers the SAME id with
 * *out_existing = 1 and writes nothing new (only MARKED publication-owned records are matched, PH07-PUB-INT01). An
 * UNMARKED registry record of the same file (an admitted bbf_asset_register record, or one an interrupted pre-I02
 * attach left behind) is never adopted: the attach makes a fresh marked record and leaves that row exactly as it is.
 * A changed file (other SHA-256) is a new asset.
 * User media files are never written, moved or deleted. out_existing may be NULL. */
int bb_pub_attach_export(const bb_content_service *s, const char *content_id, const char *kind, const char *path,
                         char out_id[37], int *out_existing, bbf_error *err);
/* BBF_FAULT_INJECTION builds only (a no-op otherwise): the next attach fails at `point` ("after_register",
 * "after_entity", "before_commit") as a storage write failure would, inside its transaction */
void bb_pub_test_fail_at(const char *point);

/* QA-M1: the live publication drafts of a content item (storage keeps at most one for new writes; drafts that existed
 * before I02 or arrived otherwise can be more). Never resolved silently: the composer lists them and the user keeps one. */
/* PH07-PUB-INT01: no cap. Every live draft is listed for the user (40 duplicates are 40 choices); nothing is truncated */
typedef struct bb_pub_draft_ref {
    char id[37];
    long long rev;
    char sha256[65];
    char updated_at[32];
    char excerpt[160];               /* caption start (valid UTF-8, never cut mid code point) */
    int nmedia, format;
} bb_pub_draft_ref;
int bb_pub_drafts_of(const char *doc_list_json, const char *content_id, bb_pub_draft_ref *out, int cap);   /* TOTAL count (>= 0, may exceed cap: out holds the first cap) or < 0 */
/* keep `keep_id`: every OTHER live draft in `others` is deleted at its exact (rev, sha256) in ONE transaction; a draft
 * that changed or appeared since the user saw the list refuses the whole resolution (CONFLICT, nothing written). The
 * deleted drafts' revisions stay in storage history (a tombstone; nothing is purged). */
int bb_pub_draft_resolve(const bb_content_service *s, const char *content_id, const char *keep_id, const bb_pub_draft_ref *seen,
                         int nseen, bbf_error *err);

/* PH07-PUB-INT01 C: bounded recovery of pre-I02 registry rows (bb_stg_pub_recovery_scan, private storage helper):
 * at most max_rows rows per call, stat only, one private disposition each (unowned / synchronised / foreign /
 * recoverable / changed / unavailable); nothing adopted, marked, attached or deleted. The list is private: [{"asset_id","content_id","kind","state","checked_ms"}] */
#define BB_PUB_RECOVERY_BATCH 32
int bb_pub_recovery_scan(const bb_content_service *s, int max_rows, int *out_examined, bbf_error *err);
char *bb_pub_recovery_json(const bb_content_service *s, bbf_error *err);
/* PH07-PUB-INT02 legacy ownership: assets a local draft uses whose ownership storage cannot establish
 * (bb_storage_pub.h). bb_pub_unresolved_of fills at most cap entries for content_id (asset id + display name) and
 * answers how many there are (-1 on error). bb_pub_asset_resolve records the user's explicit choice
 * (BB_PUB_RESOLVE_LOCAL: stays on this device; BB_PUB_RESOLVE_SHARED: may synchronise). Nothing is deleted. */
#define BB_PUB_RESOLVE_LOCAL 1
#define BB_PUB_RESOLVE_SHARED 2
typedef struct bb_pub_unresolved { char asset_id[37]; char name[256]; } bb_pub_unresolved;
int bb_pub_unresolved_of(const bb_content_service *s, const char *content_id, bb_pub_unresolved *out, int cap, bbf_error *err);
int bb_pub_asset_resolve(const bb_content_service *s, const char *asset_id, int choice, bbf_error *err);

/* PUB-F01: the preview shows the published text as paragraphs, each laid out with its own first-strong direction
 * (CUI_DIRECTION_AUTO per paragraph). Splits `text` at '\n' into byte ranges [off, off+len) of the ORIGINAL bytes
 * (nothing rewritten); empty paragraphs are kept (len 0). Returns the count (<= cap). */
typedef struct bb_pub_para { int off, len; } bb_pub_para;
int bb_pub_paragraphs(const char *text, bb_pub_para *out, int cap);
/* PH07-PUB-INT01 D: a HASHTAG paragraph (only '#' tokens separated by spaces/tabs, e.g. the published tag line) is laid
 * out as isolated directional units: each tag its own first-strong text run (its '#' kept with it, logical order kept),
 * the units placed in the paragraph's own first-strong direction (never forced LTR). Splits p[0..len) into the byte
 * ranges of its tokens (offsets relative to p; nothing rewritten). Returns the token count (<= cap), or 0 when the
 * paragraph is not a hashtag paragraph (any other text: the paragraph is laid out as one UAX #9 paragraph). */
int bb_pub_hashtag_units(const char *p, int len, bb_pub_para *out, int cap);
/* media kind from a file name extension (".mp4"/".mov" video, ".jpg"/".jpeg"/".png" image, else other) */
int bb_pub_media_of_name(const char *name);
#endif
