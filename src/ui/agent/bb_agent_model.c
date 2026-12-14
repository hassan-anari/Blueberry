/* Agent typed model: contract JSON -> bounded native structs (owner: L-AGENT-UI).
 * Reader profile (SPEC §1): unknown members ignored; a missing REQUIRED member makes the object invalid; a block whose
 * kind is unknown keeps its name and its fallback, and its disposition says how it must be shown (fallback text, or
 * "unavailable" when required). Payloads are never executed or interpreted beyond these fields. */
#include "bb_agent.h"
#include "bbf_json.h"
#include "bbf/bbf_crypto.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int bb_ag__jcs_val_sha(const void *val, char out[BB_AG_SHA]);
char *bb_ag__jcs_val(const void *val, size_t *out_len);

static const char *const k_kinds[BB_AGK_COUNT] = { "markdown", "image_ref", "file_ref", "citation", "tool_status",
                                                  "artifact_ref", "proposal_ref", "error", "local_action", "" };
const char *bb_ag_kind_name(bb_ag_kind k) { return (unsigned)k < BB_AGK_UNKNOWN ? k_kinds[k] : "unknown"; }
bb_ag_kind bb_ag_kind_of(const char *s) {
    int i;
    for (i = 0; s && i < BB_AGK_UNKNOWN; i++) if (!strcmp(s, k_kinds[i])) return (bb_ag_kind)i;
    return BB_AGK_UNKNOWN;
}

static const char *const k_rstates[] = { "none", "queued", "running", "waiting_approval", "cancel_requested", "completed",
                                         "failed", "cancelled", "unknown", "unrecognised" };
const char *bb_ag_rstate_name(bb_ag_rstate s) { return (unsigned)s <= BB_AGRUN_UNRECOGNISED ? k_rstates[s] : "unrecognised"; }
static bb_ag_rstate rstate_of(const char *s) {
    int i;
    for (i = 1; s && i <= BB_AGRUN_UNKNOWN; i++) if (!strcmp(s, k_rstates[i])) return (bb_ag_rstate)i;
    return BB_AGRUN_UNRECOGNISED;
}
int bb_ag_rstate_terminal(bb_ag_rstate s) {
    return s == BB_AGRUN_COMPLETED || s == BB_AGRUN_FAILED || s == BB_AGRUN_CANCELLED || s == BB_AGRUN_UNKNOWN;
}
static bb_ag_pstate pstate_of(const char *s) {
    static const char *const n[] = { "pending", "approved", "rejected", "expired", "applied", "stale", "failed" };
    int i;
    for (i = 0; s && i < 7; i++) if (!strcmp(s, n[i])) return (bb_ag_pstate)i;
    return BB_AGP_UNRECOGNISED;
}

/* ------------------------------------------------------------------ small readers */
static void cpy(char *dst, size_t cap, const bj_val *v) {
    const char *s = v ? bj_str(v) : NULL;
    if (!cap) return;
    if (!s) { dst[0] = 0; return; }
    {
        size_t n = strlen(s);
        if (n >= cap) {   /* cut on a UTF-8 boundary */
            n = cap - 1;
            while (n > 0 && (((unsigned char)s[n]) & 0xC0) == 0x80) n--;
        }
        memcpy(dst, s, n);
        dst[n] = 0;
    }
}
static int str_in(const bj_val *o, const char *k, char *dst, size_t cap) {
    const bj_val *v = bj_get(o, k);
    if (!v || !bj_is(v, BJ_STR)) { if (cap) dst[0] = 0; return 0; }
    cpy(dst, cap, v);
    return 1;
}
static int strnull_in(const bj_val *o, const char *k, char *dst, size_t cap) {   /* present (string or null) */
    const bj_val *v = bj_get(o, k);
    if (cap) dst[0] = 0;
    if (!v) return 0;
    if (bj_is(v, BJ_NULL)) return 1;
    if (!bj_is(v, BJ_STR)) return 0;
    cpy(dst, cap, v);
    return 1;
}
static int int_in(const bj_val *o, const char *k, int64_t *out) {
    const bj_val *v = bj_get(o, k);
    return v && bj_int(v, out);
}
static int bool_in(const bj_val *o, const char *k, int *out) {
    const bj_val *v = bj_get(o, k);
    if (!v) return 0;
    if (bj_is(v, BJ_TRUE)) { *out = 1; return 1; }
    if (bj_is(v, BJ_FALSE)) { *out = 0; return 1; }
    return 0;
}
static char *dup_str(const bj_val *v) {
    const char *s = v ? bj_str(v) : NULL;
    size_t n;
    char *r;
    if (!s) s = "";
    n = strlen(s);
    r = (char *)malloc(n + 1);
    if (r) memcpy(r, s, n + 1);
    return r;
}

static bj_doc *parse(const char *json, size_t n) {
    bbf_error e;
    return json ? bj_parse(json, n ? n : strlen(json), 64, &e) : NULL;
}

/* ------------------------------------------------------------------ Problem */
static int problem_from(const bj_val *o, bb_ag_problem *p) {
    int64_t st = 0, ra = -1;
    int rt = 0;
    memset(p, 0, sizeof *p);
    p->retry_after_s = -1;
    if (!o || !bj_is(o, BJ_OBJ)) return -1;
    if (!str_in(o, "code", p->code, sizeof p->code)) return -1;
    str_in(o, "title", p->title, sizeof p->title);
    str_in(o, "detail", p->detail, sizeof p->detail);
    str_in(o, "trace_id", p->trace_id, sizeof p->trace_id);
    if (int_in(o, "status", &st)) p->status = (int)st;
    if (bool_in(o, "retryable", &rt)) p->retryable = rt;
    if (int_in(o, "retry_after_s", &ra)) p->retry_after_s = ra;
    return 0;
}
int bb_ag_parse_problem(const char *json, size_t n, bb_ag_problem *out) {
    bj_doc *d = parse(json, n);
    int r = d ? problem_from(bj_root(d), out) : -1;
    if (!d) { memset(out, 0, sizeof *out); out->retry_after_s = -1; }
    bj_free(d);
    return r;
}

/* ------------------------------------------------------------------ Run */
static int run_from(const bj_val *o, bb_ag_run *r) {
    char st[32];
    int64_t les = -1;
    const bj_val *e, *u;
    memset(r, 0, sizeof *r);
    r->in_tokens = r->out_tokens = -1;
    if (!o || !bj_is(o, BJ_OBJ)) return -1;
    if (!str_in(o, "id", r->id, sizeof r->id) || !bj_is_uuid(r->id)) return -1;
    str_in(o, "conversation_id", r->conversation_id, sizeof r->conversation_id);
    str_in(o, "branch_id", r->branch_id, sizeof r->branch_id);
    str_in(o, "input_message_id", r->input_id, sizeof r->input_id);
    strnull_in(o, "output_message_id", r->output_id, sizeof r->output_id);
    strnull_in(o, "attempt_of", r->attempt_of, sizeof r->attempt_of);
    str_in(o, "updated_at", r->updated_at, sizeof r->updated_at);
    if (!str_in(o, "state", st, sizeof st)) return -1;
    r->state = rstate_of(st);
    bool_in(o, "partial", &r->partial);
    if (!int_in(o, "last_event_seq", &les) || les < 0) return -1;
    r->last_event_seq = les;
    e = bj_get(o, "error");
    if (e && bj_is(e, BJ_OBJ) && problem_from(e, &r->error) == 0) r->has_error = 1;
    u = bj_get(o, "usage");
    if (u && bj_is(u, BJ_OBJ)) {
        int m = 0;
        int64_t v;
        if (int_in(u, "input_tokens", &v)) r->in_tokens = v;
        if (int_in(u, "output_tokens", &v)) r->out_tokens = v;
        if (bool_in(u, "measured", &m)) r->usage_known = m;
    }
    return 0;
}
int bb_ag_parse_run(const char *json, size_t n, bb_ag_run *out) {
    bj_doc *d = parse(json, n);
    int r = d ? run_from(bj_root(d), out) : -1;
    bj_free(d);
    return r;
}

/* ------------------------------------------------------------------ Conversation */
static int conv_from(const bj_val *o, bb_ag_conv *c) {
    const bj_val *sc;
    char tmp[64];
    memset(c, 0, sizeof *c);
    if (!o || !bj_is(o, BJ_OBJ)) return -1;
    if (!str_in(o, "id", c->id, sizeof c->id) || !bj_is_uuid(c->id)) return -1;
    sc = bj_get(o, "scope");
    if (!sc || !bj_is(sc, BJ_OBJ)) return -1;
    str_in(sc, "workspace_id", c->workspace_id, sizeof c->workspace_id);
    strnull_in(sc, "brand_id", c->brand_id, sizeof c->brand_id);
    str_in(o, "title", c->title, sizeof c->title);
    str_in(o, "active_branch_id", c->active_branch, sizeof c->active_branch);
    str_in(o, "updated_at", c->updated_at, sizeof c->updated_at);
    strnull_in(o, "content_id", c->content_id, sizeof c->content_id);
    int_in(o, "revision", &c->revision);
    c->archived = strnull_in(o, "archived_at", tmp, sizeof tmp) && tmp[0];
    c->deleted = strnull_in(o, "deleted_at", tmp, sizeof tmp) && tmp[0];
    return 0;
}
int bb_ag_parse_conv(const char *json, size_t n, bb_ag_conv *out) {
    bj_doc *d = parse(json, n);
    int r = d ? conv_from(bj_root(d), out) : -1;
    bj_free(d);
    return r;
}

/* ------------------------------------------------------------------ Block */
void bb_ag_block_free(bb_ag_block *b) {
    if (!b) return;
    free(b->text);
    free(b->fallback);
    free(b->la_request);
    memset(b, 0, sizeof *b);
}

int bb_ag_block_append(bb_ag_block *b, const char *s, size_t n) {
    if (b->text_len + n > BB_AG_MD_MAX) return -1;
    if (b->text_len + n + 1 > b->text_cap) {
        size_t c = b->text_cap ? b->text_cap : 256;
        char *q;
        while (c < b->text_len + n + 1) c *= 2;
        q = (char *)realloc(b->text, c);
        if (!q) return -1;
        b->text = q;
        b->text_cap = c;
    }
    memcpy(b->text + b->text_len, s, n);
    b->text_len += n;
    b->text[b->text_len] = 0;
    return 0;
}

int bb_ag_block_copy(bb_ag_block *dst, const bb_ag_block *src) {
    *dst = *src;
    dst->text = NULL;
    dst->text_len = dst->text_cap = 0;
    dst->fallback = NULL;
    dst->la_request = NULL;
    if (src->la_request) {
        dst->la_request = (char *)malloc(src->la_request_len + 1);
        if (!dst->la_request) return -1;
        memcpy(dst->la_request, src->la_request, src->la_request_len + 1);
    }
    if (src->text && bb_ag_block_append(dst, src->text, src->text_len) != 0) return -1;
    if (src->fallback) {
        size_t l = strlen(src->fallback);
        dst->fallback = (char *)malloc(l + 1);
        if (!dst->fallback) return -1;
        memcpy(dst->fallback, src->fallback, l + 1);
    }
    return 0;
}

static int ref_from(const bj_val *o, bb_ag_ref *r) {
    memset(r, 0, sizeof *r);
    if (!o || !bj_is(o, BJ_OBJ)) return 0;
    if (!str_in(o, "id", r->id, sizeof r->id) || !int_in(o, "rev", &r->rev)) return 0;
    str_in(o, "kind", r->kind, sizeof r->kind);
    strnull_in(o, "sha256", r->sha256, sizeof r->sha256);
    return 1;
}

static int block_from(const bj_val *o, bb_ag_block *b) {
    char st[24];
    const bj_val *p;
    int64_t ord = 0;
    memset(b, 0, sizeof *b);
    if (!o || !bj_is(o, BJ_OBJ)) return -1;
    if (!str_in(o, "block_id", b->id, sizeof b->id) || !bj_is_uuid(b->id)) return -1;
    if (!str_in(o, "kind", b->kind_name, sizeof b->kind_name)) return -1;
    b->kind = bb_ag_kind_of(b->kind_name);
    if (int_in(o, "ordinal", &ord)) b->ordinal = (int)ord;
    int_in(o, "revision", &b->revision);
    bool_in(o, "required", &b->required);
    str_in(o, "state", st, sizeof st);
    b->state = !strcmp(st, "pending") ? BB_AGB_PENDING : !strcmp(st, "streaming") ? BB_AGB_STREAMING
             : !strcmp(st, "partial") ? BB_AGB_PARTIAL : !strcmp(st, "error") ? BB_AGB_ERROR : BB_AGB_COMPLETE;
    b->fallback = dup_str(bj_get(o, "fallback_text"));
    if (!b->fallback) return -1;
    p = bj_get(o, "payload");
    b->schema_ok = 0;
    b->pstate = BB_AGP_UNRECOGNISED;
    if (!p || !bj_is(p, BJ_OBJ)) return 0;   /* kept, shown by disposition */
    switch (b->kind) {
        case BB_AGK_MARKDOWN: {
            const bj_val *t = bj_get(p, "text");
            if (t && bj_is(t, BJ_STR)) {
                if (bb_ag_block_append(b, bj_str(t), t->n) != 0) return -1;
                if (!b->text) bb_ag_block_append(b, "", 0);
                str_in(p, "direction", b->direction, sizeof b->direction);
                b->schema_ok = 1;
            }
            break;
        }
        case BB_AGK_IMAGE_REF: {
            int64_t w = 0, h = 0;
            b->schema_ok = ref_from(bj_get(p, "ref"), &b->ref) && str_in(p, "alt", b->alt, sizeof b->alt) &&
                           str_in(p, "mime", b->mime, sizeof b->mime);
            if (int_in(p, "width", &w)) b->width = (int)w;
            if (int_in(p, "height", &h)) b->height = (int)h;
            break;
        }
        case BB_AGK_FILE_REF:
            b->schema_ok = ref_from(bj_get(p, "ref"), &b->ref) && str_in(p, "display_name", b->display_name, sizeof b->display_name) &&
                           str_in(p, "mime", b->mime, sizeof b->mime) && int_in(p, "size", &b->size) &&
                           str_in(p, "sha256", b->file_sha256, sizeof b->file_sha256) && str_in(p, "status", b->fstatus, sizeof b->fstatus);
            break;
        case BB_AGK_CITATION:
            b->schema_ok = str_in(p, "source_id", b->source_id, sizeof b->source_id) && str_in(p, "title", b->title, sizeof b->title) &&
                           str_in(p, "retrieved_at", b->retrieved_at, sizeof b->retrieved_at) &&
                           str_in(p, "provenance", b->provenance, sizeof b->provenance);
            strnull_in(p, "url", b->url, sizeof b->url);
            if (b->url[0] && strncmp(b->url, "https://", 8) != 0) b->url[0] = 0;   /* contract: https:// only */
            strnull_in(p, "excerpt", b->excerpt, sizeof b->excerpt);
            break;
        case BB_AGK_TOOL_STATUS: {
            const bj_val *dn = bj_get(p, "display_name");
            b->schema_ok = str_in(p, "tool_call_id", b->tool_call_id, sizeof b->tool_call_id) && str_in(p, "tool", b->tool, sizeof b->tool) &&
                           str_in(p, "status", b->tool_status, sizeof b->tool_status) && dn != NULL;
            if (dn && bj_is(dn, BJ_OBJ)) {
                str_in(dn, "en", b->tool_name_en, sizeof b->tool_name_en);
                str_in(dn, "fa", b->tool_name_fa, sizeof b->tool_name_fa);
            } else if (dn && bj_is(dn, BJ_STR)) {
                cpy(b->tool_name_en, sizeof b->tool_name_en, dn);
            }
            break;
        }
        case BB_AGK_ARTIFACT_REF:
            b->schema_ok = ref_from(bj_get(p, "ref"), &b->ref) && str_in(p, "artifact_kind", b->artifact_kind, sizeof b->artifact_kind) &&
                           str_in(p, "summary", b->summary, sizeof b->summary);
            break;
        case BB_AGK_PROPOSAL_REF: {
            char ps[24];
            b->schema_ok = str_in(p, "proposal_id", b->proposal_id, sizeof b->proposal_id) && str_in(p, "digest", b->digest, sizeof b->digest) &&
                           str_in(p, "status", ps, sizeof ps);
            b->pstate = pstate_of(ps);
            break;
        }
        case BB_AGK_ERROR:
            b->schema_ok = problem_from(bj_get(p, "problem"), &b->problem) == 0;
            break;
        case BB_AGK_LOCAL_ACTION: {
            const bj_val *rq = bj_get(p, "request"), *dn = bj_get(p, "display_name");
            if (rq && bj_is(rq, BJ_OBJ) && dn) {
                b->la_request = (char *)malloc(rq->rawlen + 1);
                if (!b->la_request) return -1;
                memcpy(b->la_request, rq->raw, rq->rawlen);
                b->la_request[rq->rawlen] = 0;
                b->la_request_len = rq->rawlen;
                str_in(rq, "action_id", b->la_action_id, sizeof b->la_action_id);
                str_in(rq, "op", b->la_op, sizeof b->la_op);
                if (bj_is(dn, BJ_OBJ)) {
                    str_in(dn, "en", b->la_name_en, sizeof b->la_name_en);
                    str_in(dn, "fa", b->la_name_fa, sizeof b->la_name_fa);
                } else {
                    cpy(b->la_name_en, sizeof b->la_name_en, dn);
                }
                /* structurally readable here; authenticity (digest over the complete identity) is the bridge's */
                b->schema_ok = bj_is_uuid(b->la_action_id) && b->la_op[0];
            }
            break;
        }
        default: break;
    }
    return 0;
}
int bb_ag_parse_block(const char *json, size_t n, bb_ag_block *out) {
    bj_doc *d = parse(json, n);
    int r = d ? block_from(bj_root(d), out) : -1;
    if (r != 0) bb_ag_block_free(out);
    bj_free(d);
    return r;
}

int bb_ag_block_disposition(const bb_ag_block *b) {
    if (b->kind != BB_AGK_UNKNOWN && b->schema_ok) return 0;
    if (b->required) return 2;                         /* never silently ignored */
    return 1;
}

/* ------------------------------------------------------------------ Message */
void bb_ag_message_free(bb_ag_message *m) {
    int i;
    if (!m) return;
    for (i = 0; i < m->nblocks; i++) bb_ag_block_free(&m->blocks[i]);
    free(m->blocks);
    memset(m, 0, sizeof *m);
}

static int msg_from(const bj_val *o, bb_ag_message *m) {
    char s[24];
    const bj_val *bl, *c, *at;
    memset(m, 0, sizeof *m);
    if (!o || !bj_is(o, BJ_OBJ)) return -1;
    if (!str_in(o, "id", m->id, sizeof m->id) || !bj_is_uuid(m->id)) return -1;
    str_in(o, "conversation_id", m->conversation_id, sizeof m->conversation_id);
    str_in(o, "branch_id", m->branch_id, sizeof m->branch_id);
    strnull_in(o, "parent_message_id", m->parent_id, sizeof m->parent_id);
    strnull_in(o, "client_message_id", m->client_id, sizeof m->client_id);
    strnull_in(o, "run_id", m->run_id, sizeof m->run_id);
    str_in(o, "created_at", m->created_at, sizeof m->created_at);
    int_in(o, "revision", &m->revision);
    str_in(o, "role", s, sizeof s);
    m->role = !strcmp(s, "user") ? BB_AGR_USER : !strcmp(s, "assistant") ? BB_AGR_ASSISTANT : !strcmp(s, "system_notice") ? BB_AGR_NOTICE : BB_AGR_UNKNOWN;
    str_in(o, "status", s, sizeof s);
    m->status = !strcmp(s, "pending") ? BB_AGM_PENDING : !strcmp(s, "streaming") ? BB_AGM_STREAMING : !strcmp(s, "completed") ? BB_AGM_COMPLETED
              : !strcmp(s, "partial") ? BB_AGM_PARTIAL : !strcmp(s, "failed") ? BB_AGM_FAILED : !strcmp(s, "cancelled") ? BB_AGM_CANCELLED : BB_AGM_UNKNOWN;
    bl = bj_get(o, "blocks");
    if (!bl || !bj_is(bl, BJ_ARR)) return -1;
    for (c = bl->child; c; c = c->next) {
        bb_ag_block b;
        if (m->nblocks >= BB_AG_MAX_BLOCKS) break;
        if (block_from(c, &b) != 0) { bb_ag_block_free(&b); continue; }   /* an unreadable block is skipped... */
        if (m->nblocks == m->cap_blocks) {
            int nc = m->cap_blocks ? m->cap_blocks * 2 : 4;
            bb_ag_block *q = (bb_ag_block *)realloc(m->blocks, (size_t)nc * sizeof *q);
            if (!q) { bb_ag_block_free(&b); return -1; }
            m->blocks = q;
            m->cap_blocks = nc;
        }
        m->blocks[m->nblocks++] = b;
    }
    /* keep ordinal order */
    {
        int i, j;
        for (i = 1; i < m->nblocks; i++) {
            bb_ag_block x = m->blocks[i];
            for (j = i - 1; j >= 0 && m->blocks[j].ordinal > x.ordinal; j--) m->blocks[j + 1] = m->blocks[j];
            m->blocks[j + 1] = x;
        }
    }
    at = bj_get(o, "attachments");
    if (at && bj_is(at, BJ_ARR))
        for (c = at->child; c && m->nattach < BB_AG_MAX_ATTACH; c = c->next) cpy(m->attach[m->nattach++], BB_AG_ID, c);
    return 0;
}
int bb_ag_parse_message(const char *json, size_t n, bb_ag_message *out) {
    bj_doc *d = parse(json, n);
    int r = d ? msg_from(bj_root(d), out) : -1;
    if (r != 0) bb_ag_message_free(out);
    bj_free(d);
    return r;
}

/* ------------------------------------------------------------------ Proposal */
void bb_ag_proposal_free(bb_ag_proposal *p) {
    int i;
    if (!p) return;
    for (i = 0; i < p->nops; i++) free(p->ops[i].data_json);
    memset(p, 0, sizeof *p);
}

int bb_ag_parse_proposal(const char *json, size_t n, bb_ag_proposal *p) {
    bj_doc *d;
    const bj_val *o, *ops, *c, *sc;
    char st[24];
    memset(p, 0, sizeof *p);
    if (!json) return -1;
    if (!n) n = strlen(json);
    d = parse(json, n);
    if (!d) return -1;
    o = bj_root(d);
    if (!bj_is(o, BJ_OBJ) || !str_in(o, "id", p->id, sizeof p->id) || !str_in(o, "digest", p->digest, sizeof p->digest) ||
        !str_in(o, "state", st, sizeof st) || !str_in(o, "tool", p->tool, sizeof p->tool)) { bj_free(d); return -1; }
    p->state = pstate_of(st);
    str_in(o, "run_id", p->run_id, sizeof p->run_id);
    str_in(o, "summary", p->summary, sizeof p->summary);
    str_in(o, "expires_at", p->expires_at, sizeof p->expires_at);
    strnull_in(o, "decided_at", p->decided_at, sizeof p->decided_at);
    sc = bj_get(o, "scope");
    if (sc && bj_is(sc, BJ_OBJ)) {
        str_in(sc, "workspace_id", p->workspace_id, sizeof p->workspace_id);
        strnull_in(sc, "brand_id", p->brand_id, sizeof p->brand_id);
    }
    ops = bj_get(o, "ops");
    if (ops && bj_is(ops, BJ_ARR))
        for (c = ops->child; c && p->nops < BB_AG_MAX_OPS; c = c->next) {
            bb_ag_op *op = &p->ops[p->nops++];
            const bj_val *t = bj_get(c, "target"), *data = bj_get(c, "data");
            str_in(c, "op", op->op, sizeof op->op);
            strnull_in(c, "sha256", op->sha256, sizeof op->sha256);
            if (t && bj_is(t, BJ_OBJ)) {
                str_in(t, "kind", op->target_kind, sizeof op->target_kind);
                str_in(t, "id", op->target_id, sizeof op->target_id);
                int_in(t, "base_rev", &op->base_rev);
                strnull_in(t, "base_sha256", op->base_sha, sizeof op->base_sha);
            }
            op->data_json = data ? bb_ag__jcs_val(data, NULL) : NULL;   /* canonical, shown as data (never executed) */
        }
    bj_free(d);
    p->digest_ok = bb_ag_proposal_digest(json, n, p->local_digest) == 0 && !strcmp(p->local_digest, p->digest);
    return 0;
}

/* ------------------------------------------------------------------ Capabilities */
int bb_ag_parse_caps(const char *json, size_t n, bb_ag_caps *c) {
    bj_doc *d = parse(json, n);
    const bj_val *o, *a, *x;
    memset(c, 0, sizeof *c);
    if (!d) return -1;
    o = bj_root(d);
    if (!bj_is(o, BJ_OBJ) || !str_in(o, "state", c->state, sizeof c->state)) { bj_free(d); return -1; }
    a = bj_get(o, "modes");
    if (a && bj_is(a, BJ_ARR)) for (x = a->child; x && c->nmodes < 3; x = x->next) cpy(c->modes[c->nmodes++], 16, x);
    a = bj_get(o, "block_kinds");
    if (a && bj_is(a, BJ_ARR))
        for (x = a->child; x; x = x->next) {
            bb_ag_kind k = bb_ag_kind_of(bj_str(x));
            if (k != BB_AGK_UNKNOWN) c->block_kinds |= 1u << k;
        }
    a = bj_get(o, "attachment_mimes");
    if (a && bj_is(a, BJ_ARR)) for (x = a->child; x && c->nmimes < 32; x = x->next) cpy(c->mimes[c->nmimes++], 96, x);
    a = bj_get(o, "quotas");
    if (a && bj_is(a, BJ_ARR))
        for (x = a->child; x && c->nquota < 8; x = x->next) {
            str_in(x, "name", c->quota[c->nquota].name, sizeof c->quota[0].name);
            str_in(x, "resets_at", c->quota[c->nquota].resets_at, sizeof c->quota[0].resets_at);
            int_in(x, "limit", &c->quota[c->nquota].limit);
            int_in(x, "used", &c->quota[c->nquota].used);
            int_in(x, "reserved", &c->quota[c->nquota].reserved);
            c->nquota++;
        }
    c->known = 1;
    bj_free(d);
    return 0;
}

/* ------------------------------------------------------------------ run vs job (QA-K-O11) */
const char *bb_ag_run_job_label(bb_ag_rstate run, const char *job_state) {
    if (run == BB_AGRUN_COMPLETED && job_state && !strcmp(job_state, "cancelled")) return "run_completed_job_cancelled";
    return bb_ag_rstate_name(run);
}

/* markdown payload hash as the backend computes block.completed: SHA-256(JCS({"text":..,"direction":..})) */
int bb_ag__md_sha(const bb_ag_block *b, char out[BB_AG_SHA]);
int bb_ag__md_sha(const bb_ag_block *b, char out[BB_AG_SHA]) {
    /* build a JSON object and canonicalise it with the same JCS code */
    size_t cap = b->text_len * 6 + 128, i, n = 0;
    char *j = (char *)malloc(cap);
    int r;
    if (!j) return -1;
    n += (size_t)snprintf(j + n, cap - n, "{\"direction\":\"%s\",\"text\":\"", b->direction[0] ? b->direction : "auto");
    for (i = 0; i < b->text_len; i++) {
        unsigned char c = (unsigned char)b->text[i];
        if (c == '"' || c == '\\') { j[n++] = '\\'; j[n++] = (char)c; }
        else if (c < 0x20) n += (size_t)snprintf(j + n, cap - n, "\\u%04x", c);
        else j[n++] = (char)c;
    }
    j[n++] = '"';
    j[n++] = '}';
    j[n] = 0;
    r = bb_ag_jcs_sha256(j, n, out);
    free(j);
    return r;
}
