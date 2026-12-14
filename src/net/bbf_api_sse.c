/* SSE byte parser, envelope/seq tracker and scope-recovery driver. Owner: A-CORE. PH03-CR-001 (SPEC §5.3-5.5).
 * Pure code: no I/O, no threads. The transport (bbf_api.c) and the UI-side recovery driver share these exact rules. */
#include "bbf/bbf_api.h"
#include "bbf_api_internal.h"
#include "bbf_json.h"
#include "bbf_sse.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ================================================================== byte parser */
int bbf_sse_init(bbf_sse_parser *p, size_t line_max, size_t event_max, bbf_sse_frame_fn fn, void *user) {
    memset(p, 0, sizeof *p);
    p->line_max = line_max;
    p->event_max = event_max;
    p->line = (char *)malloc(line_max + 1);
    p->data = (char *)malloc(event_max + 2);
    p->first = 1;
    p->fn = fn;
    p->user = user;
    if (!p->line || !p->data) { bbf_sse_free(p); return BBF_E_INTERNAL; }
    return BBF_OK;
}

void bbf_sse_free(bbf_sse_parser *p) {
    free(p->line);
    free(p->data);
    p->line = p->data = NULL;
}

static void field(bbf_sse_parser *p, const char *line, size_t n) {
    const char *colon = (const char *)memchr(line, ':', n), *v;
    size_t nl = colon ? (size_t)(colon - line) : n, vl;
    v = colon ? colon + 1 : line + n;
    vl = colon ? n - nl - 1 : 0;
    if (vl && *v == ' ') { v++; vl--; }
    if (nl == 4 && !memcmp(line, "data", 4)) {
        size_t need = (p->has_data ? 1 : 0) + vl;
        /* refmodel: sum(len(d) + 1 for d in data) > event_max -> oversized */
        if (p->data_len + need + 1 > p->event_max) { p->error = BBF_SSE_ERR_OVERSIZED; return; }
        if (p->has_data) p->data[p->data_len++] = '\n';
        memcpy(p->data + p->data_len, v, vl);
        p->data_len += vl;
        p->has_data = 1;
    } else if (nl == 5 && !memcmp(line, "event", 5)) {
        if (vl < sizeof p->event) { memcpy(p->event, v, vl); p->event[vl] = 0; p->event_bad = 0; }
        else { p->event[0] = 0; p->event_bad = 1; }
    } else if (nl == 2 && !memcmp(line, "id", 2)) {
        if (memchr(v, 0, vl)) return;
        if (vl < sizeof p->id) { memcpy(p->id, v, vl); p->id[vl] = 0; p->id_bad = 0; }
        else { p->id[0] = 0; p->id_bad = 1; }
        p->has_id = 1;
    }
    /* retry and unknown fields: ignored */
}

static int dispatch_line(bbf_sse_parser *p, const char *line, size_t n) {
    if (!bj_utf8_valid(line, n)) { p->error = BBF_SSE_ERR_UTF8; return p->error; }
    if (p->first) {
        p->first = 0;
        if (n >= 3 && (unsigned char)line[0] == 0xEF && (unsigned char)line[1] == 0xBB && (unsigned char)line[2] == 0xBF) { line += 3; n -= 3; }
    }
    if (n == 0) {
        if (p->has_data) {
            int stop;
            p->data[p->data_len] = 0;
            stop = p->fn(p->user, p->has_id ? (p->id_bad ? "" : p->id) : NULL, p->event_bad ? "" : (p->event[0] ? p->event : "message"),
                         p->data, p->data_len);
            if (stop) p->error = BBF_SSE_STOPPED;
        }
        p->data_len = 0;
        p->has_data = 0;
        p->event[0] = 0;
        p->event_bad = 0;
        return p->error;
    }
    if (line[0] == ':') { p->comments++; return BBF_SSE_OK; }
    field(p, line, n);
    return p->error;
}

int bbf_sse_feed(bbf_sse_parser *p, const char *buf, size_t n) {
    size_t i;
    if (p->error) return p->error;
    for (i = 0; i < n; i++) {
        char c = buf[i];
        if (p->pending_cr) {
            p->pending_cr = 0;
            if (c == '\n') continue;           /* CRLF: the line was already dispatched at the CR */
        }
        if (c == '\n' || c == '\r') {
            if (c == '\r') p->pending_cr = 1;
            if (dispatch_line(p, p->line, p->line_len)) return p->error;
            p->line_len = 0;
            continue;
        }
        if (p->line_len >= p->line_max) { p->error = BBF_SSE_ERR_OVERSIZED; return p->error; }
        p->line[p->line_len++] = c;
    }
    return p->error;
}

int bbf_sse_end(bbf_sse_parser *p) {
    /* a CR already dispatched its line; an unterminated line or event is discarded (refmodel close()) */
    p->line_len = 0;
    p->data_len = 0;
    p->has_data = 0;
    return p->error;
}

/* ================================================================== envelope + seq tracker */
static const char *const k_types[] = {
    "job.updated", "sync.changed", "run.started", "run.status", "plan.created", "step.updated", "block.started",
    "message.delta", "block.snapshot", "block.completed", "block.failed", "message.snapshot", "tool.started",
    "tool.completed", "proposal.created", "approval.required", "artifact.ready", "usage.updated", "run.completed",
    "run.failed", "run.cancelled", "stream.reset"
};

int bbf_api_event_type_known(const char *type) {
    size_t i;
    if (!type) return 0;
    for (i = 0; i < sizeof k_types / sizeof k_types[0]; i++) if (!strcmp(type, k_types[i])) return 1;
    return 0;
}

static int is_token(const char *s) {          /* compat token_pattern ^[a-z][a-z0-9_.]{0,63}$ */
    size_t i;
    if (!s || !(s[0] >= 'a' && s[0] <= 'z')) return 0;
    for (i = 1; s[i]; i++) {
        char c = s[i];
        if (i > 63) return 0;
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.')) return 0;
    }
    return 1;
}
static int hexdash36(const char *s) {
    int i;
    for (i = 0; i < 36; i++) { char c = s[i]; if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || c == '-')) return 0; }
    return 1;
}
static int is_stream_id(const char *s) {      /* ^(run:[0-9a-f-]{36}|scope:[0-9a-f-]{36}(:[0-9a-f-]{36})?)$ */
    size_t n = s ? strlen(s) : 0;
    if (n == 40 && !strncmp(s, "run:", 4)) return hexdash36(s + 4);
    if (n == 42 && !strncmp(s, "scope:", 6)) return hexdash36(s + 6);
    if (n == 79 && !strncmp(s, "scope:", 6) && s[42] == ':') return hexdash36(s + 6) && hexdash36(s + 43);
    return 0;
}
static int d2(const char *s, int lo, int hi) {
    int v;
    if (s[0] < '0' || s[0] > '9' || s[1] < '0' || s[1] > '9') return 0;
    v = (s[0] - '0') * 10 + (s[1] - '0');
    return v >= lo && v <= hi;
}
int bbf__api_utc_timestamp_ok(const char *s) {   /* common.v1 UtcTimestamp */
    size_t n = s ? strlen(s) : 0, i;
    if (n < 20) return 0;
    for (i = 0; i < 4; i++) if (s[i] < '0' || s[i] > '9') return 0;
    if (s[4] != '-' || !d2(s + 5, 1, 12) || s[7] != '-' || !d2(s + 8, 1, 31) || s[10] != 'T' || !d2(s + 11, 0, 23) ||
        s[13] != ':' || !d2(s + 14, 0, 59) || s[16] != ':' || !d2(s + 17, 0, 59)) return 0;
    i = 19;
    if (s[i] == '.') {
        size_t k = 0;
        i++;
        while (s[i] >= '0' && s[i] <= '9') { i++; k++; }
        if (k < 1 || k > 3) return 0;
    }
    return s[i] == 'Z' && s[i + 1] == 0;
}

int bbf_api_sse_frame(const char *stream, int64_t *last, const char *id, const char *event, const char *data, size_t len,
                      bbf_api_frame_info *info) {
    bj_doc *d;
    const bj_val *r, *v;
    int64_t seq, sv;
    const char *type, *st;
    char idbuf[24];
    int mu = 0, res;
    if (info) memset(info, 0, sizeof *info);
    if (!last || !data) return BBF_API_FRAME_MALFORMED;
    if (!(d = bj_parse(data, len, 64, NULL))) return BBF_API_FRAME_MALFORMED;
    r = bj_root(d);
    /* reader profile of events.v1.json Envelope: required members, types, patterns, const; unknown members ignored */
    if (!bj_is(r, BJ_OBJ) || !bj_int(bj_get(r, "schema_version"), &sv) || sv != 1 ||
        !(st = bj_str(bj_get(r, "stream"))) || !is_stream_id(st) || !bj_int(bj_get(r, "seq"), &seq) || seq < 1 ||
        !(type = bj_str(bj_get(r, "type"))) || !is_token(type) || !bbf__api_utc_timestamp_ok(bj_str(bj_get(r, "created_at"))) ||
        !bj_is(bj_get(r, "data"), BJ_OBJ)) {
        bj_free(d);
        return BBF_API_FRAME_MALFORMED;
    }
    if ((v = bj_get(r, "must_understand")) != NULL) {
        if (v->type == BJ_TRUE) mu = 1;
        else if (v->type != BJ_FALSE) { bj_free(d); return BBF_API_FRAME_MALFORMED; }
    }
    snprintf(idbuf, sizeof idbuf, "%lld", (long long)seq);
    if (!stream || strcmp(st, stream) != 0 || !id || strcmp(id, idbuf) != 0 || !event || strcmp(event, type) != 0) {
        bj_free(d);
        return BBF_API_FRAME_MALFORMED;
    }
    if (info) { info->seq = seq; bbf_strlcpy(info->type, type, sizeof info->type); info->must_understand = mu; }
    if (seq <= *last) res = BBF_API_FRAME_DUPLICATE;
    else if (seq != *last + 1) res = BBF_API_FRAME_GAP;
    else {
        *last = seq;
        if (!bbf_api_event_type_known(type)) res = mu ? BBF_API_FRAME_UNSUPPORTED : BBF_API_FRAME_IGNORED;
        else if (!strcmp(type, "stream.reset")) res = BBF_API_FRAME_RESET;
        else res = BBF_API_FRAME_APPLY;
    }
    bj_free(d);
    return res;
}

/* ================================================================== scope-recovery driver (SPEC §5.3) */
typedef struct rframe { char *id, *event, *data; size_t len; } rframe;
struct bbf_api_recovery {
    char stream[96];
    int buffer_max, attempts_max;
    uint32_t initial_ms, max_ms;
    int mode, fresh_sub, attempts, reconnects;
    int64_t last, watermark;
    rframe *buf;
    int nbuf, pos;
    char *cur;                   /* frame handed out by next_buffered (borrowed until the next call) */
};

static void buf_clear(bbf_api_recovery *r) {
    int i;
    for (i = 0; i < r->nbuf; i++) { free(r->buf[i].id); free(r->buf[i].event); free(r->buf[i].data); }
    r->nbuf = r->pos = 0;
}
static uint32_t backoff(const bbf_api_recovery *r, int n) {
    uint64_t ms;
    if (n <= 1) return 0;
    ms = (uint64_t)r->initial_ms << (n - 2 > 20 ? 20 : n - 2);
    return ms > r->max_ms ? r->max_ms : (uint32_t)ms;
}
static int start_recovery(bbf_api_recovery *r, uint32_t *bo) {
    buf_clear(r);
    r->watermark = -1;
    if (++r->attempts > r->attempts_max) { r->mode = BBF_API_RMODE_DEGRADED; return BBF_API_RECOVER_DEGRADED; }
    r->mode = BBF_API_RMODE_RECOVERING;
    r->fresh_sub = 1;
    if (bo) *bo = backoff(r, r->attempts);
    return BBF_API_RECOVER_SUBSCRIBE_FRESH;
}

int bbf_api_recovery_new(const bbf_api_recovery_config *cfg, bbf_api_recovery **out) {
    bbf_api_recovery *r;
    if (!out) return BBF_E_ARG;
    *out = NULL;
    if (!cfg || cfg->abi != 1 || cfg->size < (uint32_t)sizeof *cfg) return BBF_E_INCOMPATIBLE;
    if (!is_stream_id(cfg->stream) || strncmp(cfg->stream, "scope:", 6)) return BBF_E_ARG;
    if (!(r = (bbf_api_recovery *)calloc(1, sizeof *r))) return BBF_E_INTERNAL;
    bbf_strlcpy(r->stream, cfg->stream, sizeof r->stream);
    r->buffer_max = cfg->buffer_max_events > 0 ? cfg->buffer_max_events : 1024;
    r->attempts_max = cfg->attempts_max > 0 ? cfg->attempts_max : 5;
    r->initial_ms = cfg->reconnect_initial_ms ? cfg->reconnect_initial_ms : 1000;
    r->max_ms = cfg->reconnect_max_ms ? cfg->reconnect_max_ms : 60000;
    r->buf = (rframe *)calloc((size_t)r->buffer_max, sizeof(rframe));
    if (!r->buf) { free(r); return BBF_E_INTERNAL; }
    r->last = r->watermark = -1;
    r->mode = BBF_API_RMODE_DISCONNECTED;
    *out = r;
    return BBF_OK;
}

void bbf_api_recovery_free(bbf_api_recovery *r) {
    if (!r) return;
    buf_clear(r);
    free(r->buf);
    free(r->cur);
    free(r);
}

int bbf_api_recovery_connect(bbf_api_recovery *r, uint32_t *bo) {
    if (bo) *bo = 0;
    if (!r) return BBF_E_ARG;
    if (r->mode == BBF_API_RMODE_DEGRADED) return BBF_API_RECOVER_DEGRADED;      /* never auto-reconnects */
    if (r->last >= 0 && r->mode == BBF_API_RMODE_DISCONNECTED) {
        r->fresh_sub = 0;
        if (bo) *bo = backoff(r, ++r->reconnects);
        return BBF_API_RECOVER_SUBSCRIBE_REPLAY;
    }
    return start_recovery(r, bo);
}

int bbf_api_recovery_opened(bbf_api_recovery *r, int64_t watermark) {
    if (!r) return BBF_E_ARG;
    if (r->fresh_sub) {
        if (r->mode != BBF_API_RMODE_RECOVERING || watermark < 0) return BBF_E_STATE;
        r->watermark = watermark;
        return BBF_API_RECOVER_SNAPSHOT;
    }
    r->mode = BBF_API_RMODE_LIVE;
    return BBF_API_RECOVER_NONE;
}

static char *dupn(const char *s, size_t n) { char *d = (char *)malloc(n + 1); if (d) { memcpy(d, s, n); d[n] = 0; } return d; }

static int live_frame(bbf_api_recovery *r, const char *id, const char *event, const char *data, size_t len, uint32_t *bo) {
    switch (bbf_api_sse_frame(r->stream, &r->last, id, event, data, len, NULL)) {
        case BBF_API_FRAME_APPLY: r->reconnects = 0; return BBF_API_RECOVER_APPLY;
        case BBF_API_FRAME_DUPLICATE: case BBF_API_FRAME_IGNORED: return BBF_API_RECOVER_NONE;
        case BBF_API_FRAME_UNSUPPORTED: r->mode = BBF_API_RMODE_DEGRADED; buf_clear(r); return BBF_API_RECOVER_DEGRADED;
        default: return start_recovery(r, bo);       /* gap, malformed, reset (last advanced past it: no loop) */
    }
}

int bbf_api_recovery_frame(bbf_api_recovery *r, const char *id, const char *event, const char *data, size_t len, uint32_t *bo) {
    if (bo) *bo = 0;
    if (!r || !data) return BBF_E_ARG;
    if (r->mode == BBF_API_RMODE_RECOVERING) {
        rframe *f;
        if (r->watermark < 0) return BBF_E_STATE;
        if (r->nbuf >= r->buffer_max) return start_recovery(r, bo);   /* overflow: drop, new watermark (bounded) */
        f = &r->buf[r->nbuf];
        f->id = id ? dupn(id, strlen(id)) : NULL;
        f->event = dupn(event ? event : "message", strlen(event ? event : "message"));
        f->data = dupn(data, len);
        f->len = len;
        if ((id && !f->id) || !f->event || !f->data) { free(f->id); free(f->event); free(f->data); return start_recovery(r, bo); }
        r->nbuf++;
        return BBF_API_RECOVER_BUFFERED;
    }
    if (r->mode != BBF_API_RMODE_LIVE) return BBF_API_RECOVER_NONE;
    return live_frame(r, id, event, data, len, bo);
}

int bbf_api_recovery_snapshot_done(bbf_api_recovery *r) {
    if (!r) return BBF_E_ARG;
    if (r->mode != BBF_API_RMODE_RECOVERING || r->watermark < 0) return BBF_E_STATE;
    r->last = r->watermark;
    r->mode = BBF_API_RMODE_LIVE;
    r->pos = 0;
    return BBF_API_RECOVER_NONE;
}

int bbf_api_recovery_next_buffered(bbf_api_recovery *r, const char **data, size_t *len, uint32_t *bo) {
    if (bo) *bo = 0;
    if (data) *data = NULL;
    if (len) *len = 0;
    if (!r) return BBF_E_ARG;
    free(r->cur);
    r->cur = NULL;
    while (r->mode == BBF_API_RMODE_LIVE && r->pos < r->nbuf) {
        rframe *f = &r->buf[r->pos++];
        int a = live_frame(r, f->id, f->event, f->data, f->len, bo);
        if (a == BBF_API_RECOVER_APPLY) {
            r->cur = f->data;
            f->data = NULL;
            if (data) *data = r->cur;
            if (len) *len = f->len;
            return a;
        }
        if (a != BBF_API_RECOVER_NONE) return a;     /* recovery restarted or degraded (buffer already cleared) */
    }
    if (r->mode == BBF_API_RMODE_LIVE) { buf_clear(r); r->attempts = 0; }
    return BBF_API_RECOVER_NONE;
}

int bbf_api_recovery_closed(bbf_api_recovery *r, int snapshot_required, uint32_t *bo) {
    if (bo) *bo = 0;
    if (!r) return BBF_E_ARG;
    if (r->mode == BBF_API_RMODE_DEGRADED) return BBF_API_RECOVER_DEGRADED;
    if (snapshot_required || r->mode == BBF_API_RMODE_RECOVERING || r->last < 0) return start_recovery(r, bo);
    r->mode = BBF_API_RMODE_DISCONNECTED;
    return bbf_api_recovery_connect(r, bo);
}

int bbf_api_recovery_mode(const bbf_api_recovery *r) { return r ? r->mode : BBF_E_ARG; }
int64_t bbf_api_recovery_last(const bbf_api_recovery *r) { return r ? r->last : -1; }

int bbf_api_recovery_restart(bbf_api_recovery *r) {
    if (!r) return BBF_E_ARG;
    buf_clear(r);
    r->attempts = r->reconnects = 0;
    r->mode = BBF_API_RMODE_DISCONNECTED;
    if (r->last < 0) r->watermark = -1;
    return BBF_OK;
}
