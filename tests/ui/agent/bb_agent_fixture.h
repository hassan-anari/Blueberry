/* LABELLED fixture backend for the Agent UI (owner: L-AGENT-UI). TEST AND OWNER-PREVIEW CODE ONLY: never linked into
 * blueberry.exe. It speaks the accepted HTTP/SSE contract (contracts/v1 1.0.0) through the bb_agent_transport (the
 * bbf_api request/event shape), emulating the accepted backend's MockProvider profile with synthetic data:
 *   - conversations, branches (edit / regenerate / retry fork a new branch), messages and typed blocks;
 *   - durable runs whose events are committed together with the message content they describe (so a snapshot may be
 *     ahead of a replay, as on the real server), run:<id> SSE with Last-Event-ID replay, 409 snapshot_required when
 *     the cursor is outside the retained window, connection-local stream.reset (seq = cursor + 1, QA-K-O3), and the
 *     same frame classification as the transport (bbf_api_sse_frame);
 *   - digest-bound proposals (stale / expired / applied), artifacts with download intents (bytes written to the
 *     staging path, SHA-256 verified like bbf_api DOWNLOAD), consent-bound upload intents;
 *   - Problems: capability_unavailable, blocked, quota_exceeded, rate_limited (Retry-After), provider_error, unknown.
 * Everything it returns is synthetic. The UI shows its label as a "Test fixture" badge. */
#ifndef BB_AGENT_FIXTURE_H
#define BB_AGENT_FIXTURE_H
#include "bb_agent.h"

#define FX_WS "6f1c2a4e-8b7d-4c3e-9a21-5d4e3f2a1b0c"
#define FX_BRAND "1a2b3c4d-5e6f-4a1b-8c2d-3e4f5a6b7c8d"
#define FX_BRAND2 "2b3c4d5e-6f7a-4b2c-8d3e-4f5a6b7c8d9e"
#define FX_LABEL "Test fixture - synthetic MockProvider data, not a live service"

typedef enum fx_script {
    FX_SCRIPT_RICH = 0,        /* Persian + English markdown (table, code, list), tool status, citation, artifact, proposal, file */
    FX_SCRIPT_SHORT,           /* one short markdown answer */
    FX_SCRIPT_FAIL_PARTIAL,    /* streams some text, then run.failed provider_error (partial kept) */
    FX_SCRIPT_UNKNOWN,         /* ends in run.status unknown (uncertain effect) */
    FX_SCRIPT_UNKNOWN_BLOCKS,  /* an unknown optional kind and an unknown REQUIRED kind */
    FX_SCRIPT_SLOW,            /* long Persian stream (for cancel tests) */
    FX_SCRIPT_LOCAL_ACTION     /* PH04-L02: a short answer carrying the local_action block set by fx_set_local_action (1.1.0
                                * candidate block kind, as the M1 server sends it) */
    , FX_SCRIPT_TEXT = 100     /* C-02: one markdown answer with the text set by fx_set_text (bidi goldens) */
} fx_script;

/* faults the next events subscription (or the next request) suffers; each fires once */
enum {
    FX_F_NONE = 0,
    FX_F_GAP = 1 << 0,          /* skip one seq on the wire */
    FX_F_DUPLICATE = 1 << 1,    /* deliver a frame twice */
    FX_F_MALFORMED = 1 << 2,    /* id != seq */
    FX_F_RESET = 1 << 3,        /* stream.reset (connection-local seq) after 2 frames */
    FX_F_BAD_OFFSET = 1 << 4,   /* a message.delta whose byte_offset is not the block length */
    FX_F_SNAPSHOT_REQUIRED = 1 << 5,   /* 409 snapshot_required on the next subscription with Last-Event-ID */
    FX_F_MUST_UNDERSTAND = 1 << 6,     /* an unknown event type with must_understand */
    FX_F_CLOSE_EARLY = 1 << 7,  /* close the stream cleanly after 2 frames (server lifetime) */
    FX_F_SPLIT_OFFSET = 1 << 8, /* a delta whose byte_offset falls inside a multi-byte Persian character */
    FX_F_BAD_HASH = 1 << 9,     /* block.completed with a wrong sha256 once */
    FX_F_OFFLINE = 1 << 10      /* the next request fails with no response (http_status 0) */
};

typedef struct fx_server fx_server;

fx_server *fx_new(void);
void fx_free(fx_server *s);
/* the transport the UI binds (labelled) */
bb_agent_transport fx_transport(fx_server *s);
/* populate the history: a few conversations in FX_BRAND (and one in FX_BRAND2 for isolation tests) */
void fx_seed(fx_server *s);
void fx_set_script(fx_server *s, fx_script sc);
void fx_set_faults(fx_server *s, unsigned faults);
/* capabilities state: "enabled" (default) | "disabled" | "not_implemented" | "blocked" */
void fx_set_caps_state(fx_server *s, const char *state);
/* the next send/edit/regenerate answers with this Problem (code, http status, retry_after_s or -1) */
void fx_fail_next_send(fx_server *s, const char *code, int http, int retry_after_s);
/* C-01: the next POST /conversations is refused with this Problem (nothing is created) */
void fx_fail_next_create(fx_server *s, const char *code, int http);
/* C-01: the next POST /conversations IS applied, but its answer is lost (no response, outcome_unknown) */
void fx_lose_next_create_reply(fx_server *s);
/* C-02: the markdown FX_SCRIPT_TEXT answers with (copied; at most 8 KiB) */
void fx_set_text(fx_server *s, const char *markdown);
/* auto: every poll advances each active run by one step (preview). manual: fx_advance (tests). */
void fx_set_auto(fx_server *s, int auto_advance, int polls_per_step);
/* advance every active run by n script steps; returns how many steps happened */
int fx_advance(fx_server *s, int n);
/* run every active run to its end */
void fx_finish(fx_server *s);
/* proposals: mark the newest pending proposal stale / expired (target changed / time passed) */
void fx_proposal_force(fx_server *s, const char *state);
/* artifact bytes served by the download: 1 = tamper (bytes differ from the advertised SHA-256) */
void fx_set_tamper(fx_server *s, int tamper);
/* PH04-L02 (F-M1-07 evidence): the LocalActionRequest the next FX_SCRIPT_LOCAL_ACTION run carries, verbatim (the test
 * builds it with its digest over the complete identity, as the server does), and its display name. The fixture answers
 * the M1 endpoints the bridge controller calls: POST /agent/local-actions/{id}/ack -> "acknowledged", POST .../outcome
 * -> the reported state, GET /agent/local-actions/{id} -> the last accepted state. Nothing is executed here: the
 * effect is the shell's own router, through the real controller and ledger. */
void fx_set_local_action(fx_server *s, const char *request_json, const char *name_en, const char *name_fa);
typedef struct fx_la_stats { int acks, outcomes, reads; char last_state[24]; char last_action[37]; } fx_la_stats;
const fx_la_stats *fx_get_la_stats(const fx_server *s);
/* PH04-L02 L-O8: start this server's synthetic ids at `base` (call before fx_seed), so separate servers never hand out
 * the same conversation / branch ids (the Agent model remembers device-local versions per conversation id) */
void fx_set_id_base(fx_server *s, int base);
/* counters for assertions */
typedef struct fx_stats { int subscribes, subscribes_with_lei, snapshots_run, cancels, retries, decisions, sends, uploads, intents, conv_posts, convs_created; int64_t last_lei; char last_digest[65]; char last_decision[16]; } fx_stats;
const fx_stats *fx_get_stats(const fx_server *s);
/* id of the newest run (for O11 checks), and the job state the Job Center would show for it */
const char *fx_last_run_id(const fx_server *s);
/* emulate the documented QA-K-O11 race: the run completes, then the job is recorded `cancelled` */
const char *fx_job_state(const fx_server *s);
void fx_o11_race(fx_server *s);
#endif
