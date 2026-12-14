/* C-STORAGE local research records (PH04-DISC-I01; workspace schema step 10, include/bbf/bbf_storage_research.h,
 * PROPOSED). Owner: C-STORAGE.
 *
 * Same revision rules as the Phase 03 entities (bb_stg_entity_write), applied to the local-only research tables:
 *  - identity: storage-generated UUIDs; every record binds the workspace AND brand of its scope (permanent, trigger);
 *  - revision: data kept verbatim, sha256 = SHA-256(JCS(data)), revision rows append-only, the head moves one stored
 *    revision forward at a time; create / update / delete are compare-and-write on the exact base rev + sha256 the caller
 *    saw (a stale base is BBF_E_CONFLICT and nothing is written or retried); a tombstone is final;
 *  - authority: every write passes the store's authority (bb_stg_authz, PH03-W02-I02 P-01) before any outcome;
 *  - atomicity: one write transaction per call (revision + head), crash point between them for recovery tests.
 * Research data never enters pending_operation (no sync, no server, no provider). Source identity: storage derives the
 * canonical key from data.url (research_source_key) and the partial unique index keeps one live source per key and brand.
 * Referential rules checked at write time inside the transaction: a finding's session must be a live session of the
 * same brand; cited sources and a session's sources must be live sources of the same brand; a session's content_id must
 * be a live content_item of the same brand. A later tombstone of a cited record is allowed and is reported by readers as
 * missing (it is never silently dropped from the stored data). */
#include "bb_stg_internal.h"
#include "bb_stg_json.h"
#include "bb_stg_sync_internal.h"
#include "bb_stg_policy.h"
#include "bbf/bbf_storage_research.h"
#include "bbf/bbf_crypto.h"
#include <stdlib.h>
#include <string.h>

#define RS_KIND_SESSION "research_session"
#define RS_KIND_SOURCE "research_source"
#define RS_KIND_FINDING "research_finding"
#define RS_SOURCES_PER_SESSION 200
#define RS_SOURCES_PER_FINDING 20
#define RS_TAGS_MAX 20

/* ---------------------------------------------------------------- small validators */
static int kind_ok(const char *k) {
    return k && (!strcmp(k, RS_KIND_SESSION) || !strcmp(k, RS_KIND_SOURCE) || !strcmp(k, RS_KIND_FINDING));
}
static size_t cps(const char *s) {   /* code points of (already validated) UTF-8 */
    size_t n = 0;
    for (; *s; s++) if (((unsigned char)*s & 0xC0) != 0x80) n++;
    return n;
}
static int has_ctl(const char *s, int allow_newline) {
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c < 0x20 && !(allow_newline && (c == '\n' || c == '\t'))) return 1;
        if (c == 0x7F) return 1;
    }
    return 0;
}
/* blank = only ASCII spaces / tabs / newlines */
static int blank(const char *s) {
    for (; *s; s++) if (*s != ' ' && *s != '\t' && *s != '\n' && *s != '\r') return 0;
    return 1;
}
static int text(const bb_json *d, const char *k, size_t minc, size_t maxc, int required, int multiline, bbf_error *err) {
    const bb_json *v = bb_json_get(d, k);
    size_t n;
    if (!v) return required ? bbf_err(err, BBF_E_ARG, "storage", "missing: data.%s is required", k) : BBF_OK;
    if (v->t != BB_JSTR) return bbf_err(err, BBF_E_ARG, "storage", "data.%s must be a string", k);
    n = cps(v->s);
    if (minc && (n < minc || blank(v->s))) return bbf_err(err, BBF_E_ARG, "storage", "missing: data.%s is empty", k);
    if (n > maxc) return bbf_err(err, BBF_E_ARG, "storage", "data.%s is longer than %u characters", k, (unsigned)maxc);
    if (has_ctl(v->s, multiline)) return bbf_err(err, BBF_E_ARG, "storage", "data.%s contains control characters", k);
    return BBF_OK;
}
static int one_of(const bb_json *d, const char *k, const char *const *allowed, int required, bbf_error *err) {
    const bb_json *v = bb_json_get(d, k);
    int i;
    if (!v) return required ? bbf_err(err, BBF_E_ARG, "storage", "missing: data.%s is required", k) : BBF_OK;
    if (v->t == BB_JSTR) for (i = 0; allowed[i]; i++) if (!strcmp(v->s, allowed[i])) return BBF_OK;
    return bbf_err(err, BBF_E_ARG, "storage", "data.%s is not an allowed value", k);
}
static int is_date(const char *t) {   /* common.v1 Date: a real Gregorian day YYYY-MM-DD, year 1..9999 */
    int y, m, d, i, ml;
    static const int dm[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (!t || strlen(t) != 10 || t[4] != '-' || t[7] != '-') return 0;
    for (i = 0; i < 10; i++) if (i != 4 && i != 7 && (t[i] < '0' || t[i] > '9')) return 0;
    y = atoi(t); m = atoi(t + 5); d = atoi(t + 8);
    if (y < 1 || m < 1 || m > 12 || d < 1) return 0;
    ml = dm[m - 1] + (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0));
    return d <= ml;
}
static int date_or_null(const bb_json *d, const char *k, bbf_error *err) {
    const bb_json *v = bb_json_get(d, k);
    if (!v || v->t == BB_JNULL) return BBF_OK;
    if (v->t != BB_JSTR || !is_date(v->s)) return bbf_err(err, BBF_E_ARG, "storage", "data.%s must be null or a date YYYY-MM-DD", k);
    return BBF_OK;
}
static int only_members(const bb_json *d, const char *const *allowed, bbf_error *err) {
    size_t i;
    int k;
    for (i = 0; i < d->n; i++) {
        int ok = 0;
        for (k = 0; allowed[k]; k++) if (!strcmp(d->keys[i], allowed[k])) { ok = 1; break; }
        if (!ok) return bbf_err(err, BBF_E_ARG, "storage", "data.%s is not a member of this record", d->keys[i]);
    }
    return BBF_OK;
}
/* array of unique canonical UUIDs (at most max) or absent */
static int uuid_list(const bb_json *d, const char *k, size_t max, bbf_error *err) {
    const bb_json *v = bb_json_get(d, k);
    size_t i, j;
    if (!v) return BBF_OK;
    if (v->t != BB_JARR) return bbf_err(err, BBF_E_ARG, "storage", "data.%s must be an array of ids", k);
    if (v->n > max) return bbf_err(err, BBF_E_ARG, "storage", "data.%s holds more than %u ids", k, (unsigned)max);
    for (i = 0; i < v->n; i++) {
        if (v->v[i]->t != BB_JSTR || !bb_stg_valid_id(v->v[i]->s)) return bbf_err(err, BBF_E_ARG, "storage", "data.%s[%u] is not an id", k, (unsigned)i);
        for (j = 0; j < i; j++) if (!strcmp(v->v[i]->s, v->v[j]->s)) return bbf_err(err, BBF_E_ARG, "storage", "data.%s repeats an id", k);
    }
    return BBF_OK;
}
static int token_ok(const char *t) {   /* a tag: 1..40 code points, no whitespace / control, no leading '#' needed */
    size_t n;
    const char *p;
    if (!t || !t[0]) return 0;
    for (p = t; *p; p++) if ((unsigned char)*p <= 0x20 || *p == 0x7F || *p == ',') return 0;
    n = cps(t);
    return n >= 1 && n <= 40;
}

/* ---------------------------------------------------------------- source identity
 * bbf_research_source_key (the canonical key of a user-provided URL, pure) lives in bb_stg_research_key.c, compiled in
 * the real AND the stub configuration so both answer it identically (PH04-DISC-I02, admission point DA-5). */

/* ---------------------------------------------------------------- data validation (blueberry.research.*.v1) */
static const char *const SESSION_MEMBERS[] = { "title", "status", "topic", "notes", "content_id", "source_ids", NULL };
static const char *const SOURCE_MEMBERS[] = { "url", "label", "basis", "media_type", "availability", "verification", "author_label",
                                              "note", "metrics", "metrics_basis", "observed_on", "checked_on", "tags", NULL };
static const char *const FINDING_MEMBERS[] = { "session_id", "topic", "intent", "text", "status", "source_ids", NULL };
static const char *const SESSION_STATUS[] = { "open", "archived", NULL };
static const char *const FINDING_STATUS[] = { "draft", "ready", NULL };
static const char *const MEDIA_TYPES[] = { "reel", "image", "carousel", "article", "video", "other", "unknown", NULL };
static const char *const AVAILABILITY[] = { "not_checked", "user_reported_reachable", "user_reported_unreachable", NULL };
static const char *const VERIFICATION[] = { "unverified", "user_verified", NULL };
static const char *const INTENTS[] = { "hook", "format", "story", "fact", "audience", "cta", "observation", "other", NULL };
static const char *const BASIS[] = { "user_provided", NULL };                 /* G01 BLOCKED: no provider basis exists */
static const char *const METRICS_BASIS[] = { "user_entered", NULL };
static const char *const METRIC_KEYS[] = { "views", "likes", "comments", "saves", "shares", NULL };

static int validate(const char *kind, const bb_json *d, bbf_error *err) {
    int rc;
    if (!d || d->t != BB_JOBJ) return bbf_err(err, BBF_E_FORMAT, "storage", "research data must be a JSON object");
    if (!strcmp(kind, RS_KIND_SESSION)) {
        const bb_json *c = bb_json_get(d, "content_id");
        if ((rc = only_members(d, SESSION_MEMBERS, err))) return rc;
        if ((rc = text(d, "title", 1, 200, 1, 0, err))) return rc;
        if ((rc = one_of(d, "status", SESSION_STATUS, 1, err))) return rc;
        if ((rc = text(d, "topic", 0, 500, 0, 0, err))) return rc;
        if ((rc = text(d, "notes", 0, 2000, 0, 1, err))) return rc;
        if (c && c->t != BB_JNULL && (c->t != BB_JSTR || !bb_stg_valid_id(c->s)))
            return bbf_err(err, BBF_E_ARG, "storage", "data.content_id must be null or an id");
        return uuid_list(d, "source_ids", RS_SOURCES_PER_SESSION, err);
    }
    if (!strcmp(kind, RS_KIND_SOURCE)) {
        const bb_json *m = bb_json_get(d, "metrics"), *t = bb_json_get(d, "tags");
        const char *u = bb_json_get_str(d, "url");
        char key[BBF_RESEARCH_KEY_MAX];
        int any_metric = 0;
        size_t i;
        if ((rc = only_members(d, SOURCE_MEMBERS, err))) return rc;
        if (!bb_json_get(d, "url")) return bbf_err(err, BBF_E_ARG, "storage", "missing: data.url is required");
        if (!u) return bbf_err(err, BBF_E_ARG, "storage", "data.url must be a string");
        if ((rc = bbf_research_source_key(u, key, err))) return rc;
        if ((rc = text(d, "label", 1, 500, 1, 0, err))) return rc;
        if ((rc = one_of(d, "basis", BASIS, 1, err)))
            return bbf_err(err, BBF_E_ARG, "storage", "data.basis must be user_provided (no authorized provider: gate G01)");
        if ((rc = one_of(d, "media_type", MEDIA_TYPES, 1, err))) return rc;
        if ((rc = one_of(d, "availability", AVAILABILITY, 1, err))) return rc;
        if ((rc = one_of(d, "verification", VERIFICATION, 1, err))) return rc;
        if ((rc = text(d, "author_label", 0, 200, 0, 0, err))) return rc;
        if ((rc = text(d, "note", 0, 2000, 0, 1, err))) return rc;
        if ((rc = date_or_null(d, "observed_on", err))) return rc;
        if ((rc = date_or_null(d, "checked_on", err))) return rc;
        if (m && m->t != BB_JNULL) {
            if (m->t != BB_JOBJ) return bbf_err(err, BBF_E_ARG, "storage", "data.metrics must be an object or null");
            if ((rc = only_members(m, METRIC_KEYS, err))) return rc;
            for (i = 0; i < m->n; i++) {
                const bb_json *x = m->v[i];
                if (x->t == BB_JNULL) continue;
                if (x->t != BB_JNUM || !x->is_int || x->num[0] == '-')
                    return bbf_err(err, BBF_E_ARG, "storage", "data.metrics.%s must be null or a whole number >= 0", m->keys[i]);
                if (strlen(x->num) > 15) return bbf_err(err, BBF_E_ARG, "storage", "data.metrics.%s is out of range", m->keys[i]);
                any_metric = 1;
            }
        }
        if (bb_json_get(d, "metrics_basis") && (rc = one_of(d, "metrics_basis", METRICS_BASIS, 0, err))) return rc;
        if (any_metric && !bb_json_get(d, "metrics_basis"))
            return bbf_err(err, BBF_E_ARG, "storage", "missing: data.metrics_basis (user_entered) is required with a metric");
        if (t) {
            if (t->t != BB_JARR || t->n > RS_TAGS_MAX) return bbf_err(err, BBF_E_ARG, "storage", "data.tags must be an array of at most %d tags", RS_TAGS_MAX);
            for (i = 0; i < t->n; i++) {
                size_t j;
                if (t->v[i]->t != BB_JSTR || !token_ok(t->v[i]->s)) return bbf_err(err, BBF_E_ARG, "storage", "data.tags[%u] is not a tag", (unsigned)i);
                for (j = 0; j < i; j++) if (!strcmp(t->v[i]->s, t->v[j]->s)) return bbf_err(err, BBF_E_ARG, "storage", "data.tags repeats a tag");
            }
        }
        return BBF_OK;
    }
    /* finding */
    {
        const bb_json *sid = bb_json_get(d, "session_id");
        if ((rc = only_members(d, FINDING_MEMBERS, err))) return rc;
        if (!sid) return bbf_err(err, BBF_E_ARG, "storage", "missing: data.session_id is required");
        if (sid->t != BB_JSTR || !bb_stg_valid_id(sid->s)) return bbf_err(err, BBF_E_ARG, "storage", "data.session_id must be an id");
        if ((rc = text(d, "topic", 1, 200, 1, 0, err))) return rc;
        if ((rc = one_of(d, "intent", INTENTS, 1, err))) return rc;
        if ((rc = text(d, "text", 1, 2000, 1, 1, err))) return rc;
        if ((rc = one_of(d, "status", FINDING_STATUS, 1, err))) return rc;
        return uuid_list(d, "source_ids", RS_SOURCES_PER_FINDING, err);
    }
}

/* members fixed at create: a source's url and basis (its identity and provenance), a finding's session */
static int immutable(const char *kind, const bb_json *base, const bb_json *next, bbf_error *err) {
    static const char *const SRC[] = { "url", "basis", NULL }, *const FND[] = { "session_id", NULL };
    const char *const *f = !strcmp(kind, RS_KIND_SOURCE) ? SRC : !strcmp(kind, RS_KIND_FINDING) ? FND : NULL;
    int i;
    for (i = 0; f && f[i]; i++) {
        const bb_json *a = bb_json_get(base, f[i]), *b = bb_json_get(next, f[i]);
        if ((a == NULL) != (b == NULL) || (a && !bb_json_equal(a, b)))
            return bbf_err(err, BBF_E_ARG, "storage", "data.%s is fixed when the record is created", f[i]);
    }
    return BBF_OK;
}

/* ---------------------------------------------------------------- heads */
typedef struct rs_head {
    int found, deleted;
    char workspace_id[37], brand_id[37], sha256[65];
    int64_t rev;
} rs_head;
static void head_load(bbf_store *s, const char *kind, const char *id, rs_head *h) {
    sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT workspace_id, brand_id, rev, sha256, deleted_ms IS NOT NULL FROM research_head WHERE kind=? AND id=?",
                                   "ss", kind, id);
    memset(h, 0, sizeof *h);
    if (st && sqlite3_step(st) == SQLITE_ROW) {
        h->found = 1;
        bbf_strlcpy(h->workspace_id, bb_stg_col(st, 0), sizeof h->workspace_id);
        bbf_strlcpy(h->brand_id, bb_stg_col(st, 1), sizeof h->brand_id);
        h->rev = sqlite3_column_int64(st, 2);
        bbf_strlcpy(h->sha256, bb_stg_col(st, 3), sizeof h->sha256);
        h->deleted = sqlite3_column_int(st, 4);
    }
    sqlite3_finalize(st);
}
/* NOT_FOUND when absent from the workspace, FORBIDDEN when it belongs to another brand (as bb_stg_head_scope) */
static int head_scope(const rs_head *h, const char *kind, const bbf_scope *sc, bbf_error *err) {
    if (!h->found || strcmp(h->workspace_id, sc->workspace_id)) return bbf_err(err, BBF_E_NOT_FOUND, "storage", "%s not found", kind);
    if (strcmp(h->brand_id, sc->brand_id)) return bbf_err(err, BBF_E_FORBIDDEN, "storage", "%s belongs to another brand", kind);
    return BBF_OK;
}
static char *head_data(bbf_store *s, const char *kind, const char *id) {
    sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT data FROM research_head WHERE kind=? AND id=?", "ss", kind, id);
    char *out = NULL;
    if (st && sqlite3_step(st) == SQLITE_ROW && sqlite3_column_type(st, 0) != SQLITE_NULL) out = bbf_strdup(bb_stg_col(st, 0));
    sqlite3_finalize(st);
    return out;
}
/* a referenced record must be live and in the brand of the scope */
static int ref_live(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const char *what, bbf_error *err) {
    rs_head h;
    head_load(s, kind, id, &h);
    if (!h.found || strcmp(h.workspace_id, sc->workspace_id)) return bbf_err(err, BBF_E_NOT_FOUND, "storage", "missing: %s %s is not in this workspace", what, id);
    if (strcmp(h.brand_id, sc->brand_id)) return bbf_err(err, BBF_E_FORBIDDEN, "storage", "%s %s belongs to another brand", what, id);
    if (h.deleted) return bbf_err(err, BBF_E_NOT_FOUND, "storage", "missing: %s %s was deleted", what, id);
    return BBF_OK;
}
static int refs_live(bbf_store *s, const bbf_scope *sc, const bb_json *d, const char *member, const char *what, bbf_error *err) {
    const bb_json *a = bb_json_get(d, member);
    size_t i;
    int rc;
    for (i = 0; a && a->t == BB_JARR && i < a->n; i++)
        if ((rc = ref_live(s, sc, RS_KIND_SOURCE, a->v[i]->s, what, err))) return rc;
    return BBF_OK;
}
/* only the ids that this write ADDS must be live (an earlier, since deleted citation is kept and shown as missing) */
static int added_refs_live(bbf_store *s, const bbf_scope *sc, const bb_json *base, const bb_json *d, const char *member, bbf_error *err) {
    const bb_json *a = bb_json_get(d, member), *b = base ? bb_json_get(base, member) : NULL;
    size_t i, j;
    int rc;
    if (!b) return refs_live(s, sc, d, member, "source", err);
    for (i = 0; a && a->t == BB_JARR && i < a->n; i++) {
        int had = 0;
        for (j = 0; b->t == BB_JARR && j < b->n; j++) if (b->v[j]->t == BB_JSTR && !strcmp(b->v[j]->s, a->v[i]->s)) { had = 1; break; }
        if (!had && (rc = ref_live(s, sc, RS_KIND_SOURCE, a->v[i]->s, "source", err))) return rc;
    }
    return BBF_OK;
}
static int content_live(bbf_store *s, const bbf_scope *sc, const char *cid, bbf_error *err) {
    bb_stg_head h;
    int rc;
    bb_stg_head_load(s, "content_item", cid, &h);
    rc = bb_stg_head_scope(&h, "content_item", sc, err);
    if (!rc && h.deleted) rc = bbf_err(err, BBF_E_NOT_FOUND, "storage", "missing: content item %s was deleted", cid);
    if (rc == BBF_E_NOT_FOUND && !h.deleted) rc = bbf_err(err, BBF_E_NOT_FOUND, "storage", "missing: content item %s is not in this workspace", cid);
    bb_stg_head_free(&h);
    return rc;
}

/* ---------------------------------------------------------------- write */
static int need10(bbf_store *s, const bbf_scope *sc, bbf_error *err) {
    int rc;
    if (!s) return bbf_err(err, BBF_E_ARG, "storage", "NULL handle");
    if ((rc = bb_stg_check_scope(s, sc, err))) return rc;
    if (s->schema < BBF_STORAGE_SCHEMA_RESEARCH) return bbf_err(err, BBF_E_STATE, "storage", "research records require workspace schema 10");
    return BBF_OK;
}

static int write_one(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const char *op, const char *data_json,
                     int64_t base_rev, const char *base_sha, bbf_rev_ref *out, char dup_id[37], bbf_error *err) {
    int create = !strcmp(op, "create"), del = !strcmp(op, "delete"), rc;
    rs_head h;
    bb_json *d = NULL, *bd = NULL;
    char *canon = NULL, *changed = NULL, *base_data = NULL, sha[65], key[BBF_RESEARCH_KEY_MAX];
    int64_t now = bbf_unix_ms(), rev;
    key[0] = 0;
    /* the store's authority before any outcome (every local writer passes here) */
    if ((rc = bb_stg_authz(s, del ? "delete" : "write", err))) return rc;
    head_load(s, kind, id, &h);
    if (create) {
        if (h.found) return bbf_err(err, BBF_E_CONFLICT, "storage", "already_exists: %s %s exists (ids are never reused)", kind, id);
    } else {
        if ((rc = head_scope(&h, kind, sc, err))) return rc;
        if (h.deleted) return bbf_err(err, BBF_E_STATE, "storage", "deleted: %s %s is a tombstone", kind, id);
        if (h.rev != base_rev || !base_sha || strcmp(base_sha, h.sha256))
            return bbf_err(err, BBF_E_CONFLICT, "storage", "stale_base: base rev %lld, head rev %lld", (long long)base_rev, (long long)h.rev);
        base_data = head_data(s, kind, id);
        if (base_data) bd = bb_json_parse(base_data, strlen(base_data), NULL, 0);
    }
    if (!del) {
        char perr[96];
        if (!data_json || strlen(data_json) > BB_STG_ENTITY_MAX_BYTES) { rc = bbf_err(err, BBF_E_ARG, "storage", "missing: research data, or larger than %u bytes", (unsigned)BB_STG_ENTITY_MAX_BYTES); goto done; }
        d = bb_json_parse(data_json, strlen(data_json), perr, sizeof perr);
        if (!d) { rc = bbf_err(err, BBF_E_FORMAT, "storage", "research data: %s", perr); goto done; }
        if ((rc = validate(kind, d, err))) goto done;
        if (bd && (rc = immutable(kind, bd, d, err))) goto done;
        /* referential rules (inside the write transaction) */
        if (!strcmp(kind, RS_KIND_FINDING)) {
            if ((rc = ref_live(s, sc, RS_KIND_SESSION, bb_json_get_str(d, "session_id"), "session", err))) goto done;
            if ((rc = added_refs_live(s, sc, bd, d, "source_ids", err))) goto done;
        } else if (!strcmp(kind, RS_KIND_SESSION)) {
            const char *cid = bb_json_get_str(d, "content_id");
            const char *old = bd ? bb_json_get_str(bd, "content_id") : NULL;
            if (cid && (!old || strcmp(old, cid)) && (rc = content_live(s, sc, cid, err))) goto done;
            if ((rc = added_refs_live(s, sc, bd, d, "source_ids", err))) goto done;
        } else {
            if ((rc = bbf_research_source_key(bb_json_get_str(d, "url"), key, err))) goto done;
        }
        if (bd) changed = bb_stg_changed_fields(bd, d);
        canon = bb_json_canonical(d);
        if (!canon) { rc = bbf_err(err, BBF_E_INTERNAL, "storage", "out of memory"); goto done; }
        bbf_sha256_hex(canon, strlen(canon), sha);
        if (!create && !strcmp(sha, h.sha256)) {   /* an identical document is not a new revision */
            if (out) { out->rev = h.rev; bbf_strlcpy(out->sha256, h.sha256, sizeof out->sha256); }
            rc = BBF_OK;
            goto done;
        }
    } else {
        bbf_strlcpy(sha, BB_JCS_NULL_SHA256, sizeof sha);
        if (!strcmp(kind, RS_KIND_SESSION)) {
            sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT count(*) FROM research_head WHERE kind='research_finding' AND deleted_ms IS NULL"
                                                  " AND workspace_id=? AND brand_id=? AND json_extract(data,'$.session_id')=?", "sss",
                                           sc->workspace_id, sc->brand_id, id);
            int live = (st && sqlite3_step(st) == SQLITE_ROW) ? sqlite3_column_int(st, 0) : -1;
            sqlite3_finalize(st);
            if (live != 0) { rc = bbf_err(err, BBF_E_STATE, "storage", "a session with findings is archived, not deleted (%d live findings)", live); goto done; }
        }
    }
    if (create && !strcmp(kind, RS_KIND_SOURCE)) {
        sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT id FROM research_head WHERE kind='research_source' AND deleted_ms IS NULL AND workspace_id=?"
                                              " AND brand_id=? AND identity_key=?", "sss", sc->workspace_id, sc->brand_id, key);
        int dup = st && sqlite3_step(st) == SQLITE_ROW;
        if (dup && dup_id) bbf_strlcpy(dup_id, bb_stg_col(st, 0), 37);
        sqlite3_finalize(st);
        if (dup) { rc = bbf_err(err, BBF_E_CONFLICT, "storage", "duplicate_source: this link is already saved in this brand"); goto done; }
    }
    rev = create ? 1 : h.rev + 1;
    rc = bb_stg_step_done(bb_stg_prep(s->db,
        "INSERT INTO research_revision(kind,id,rev,sha256,parent_sha256,workspace_id,brand_id,op,data,deleted,changed_fields,created_ms,scope_seq)"
        " VALUES(?,?,?,?,?,?,?,?,json(?),?,?,?,(SELECT COALESCE(MAX(q.scope_seq),0)+1 FROM research_revision q"
        " WHERE q.workspace_id=?6 AND q.brand_id=?7 AND q.kind=?1))", "ssIssssssIsI",
        kind, id, rev, sha, create ? NULL : h.sha256, sc->workspace_id, sc->brand_id, op, del ? NULL : data_json,
        (int64_t)del, changed, now));
    if (rc) { rc = bb_stg_map(s->db, rc, err, "research revision"); goto done; }
    bbf_crash_point("storage.research.after_revision");
    if (create)
        rc = bb_stg_step_done(bb_stg_prep(s->db,
            "INSERT INTO research_head(kind,id,workspace_id,brand_id,rev,sha256,data,deleted_ms,created_ms,updated_ms,identity_key)"
            " VALUES(?,?,?,?,1,?,json(?),NULL,?,?,?)", "ssssssIIs", kind, id, sc->workspace_id, sc->brand_id, sha, data_json, now, now,
            key[0] ? key : NULL));
    else
        rc = bb_stg_step_done(bb_stg_prep(s->db,
            "UPDATE research_head SET rev=?, sha256=?, data=json(?), deleted_ms=CASE WHEN ?=1 THEN ? ELSE NULL END, updated_ms=?"
            " WHERE kind=? AND id=?", "IssIIIss", rev, sha, del ? NULL : data_json, (int64_t)del, now, now, kind, id));
    if (rc) { rc = bb_stg_map(s->db, rc, err, "research head"); goto done; }
    if (!create && sqlite3_changes(s->db) != 1) { rc = bbf_err(err, BBF_E_INTERNAL, "storage", "research head vanished"); goto done; }
    if (out) { out->rev = rev; bbf_strlcpy(out->sha256, sha, sizeof out->sha256); }
done:
    bb_json_free(d); bb_json_free(bd); bbf_free(canon); bbf_free(changed); bbf_free(base_data);
    return rc;
}

#define REF_GATE(p) ((p) && ((p)->abi != BBF_STORAGE_SYNC_ABI || (p)->size < (uint32_t)sizeof(bbf_rev_ref)))
static void ref_clear(bbf_rev_ref *o) { if (o) { o->rev = 0; memset(o->sha256, 0, sizeof o->sha256); } }

int bbf_research_create(bbf_store *s, const bbf_scope *sc, const char *kind, const char *data_json, char out_id[37], bbf_rev_ref *out,
                        bbf_error *err) {
    char nid[37], dup[37] = "";
    int rc;
    if (out_id) out_id[0] = 0;
    if (REF_GATE(out)) return bbf_err(err, BBF_E_ARG, "storage", "bbf_rev_ref: abi must be 1 and size >= the v1 layout");
    ref_clear(out);
    if ((rc = need10(s, sc, err))) return rc;
    if (!kind_ok(kind)) return bbf_err(err, BBF_E_ARG, "storage", "unknown research kind");
    if (bb_stg_uuid(nid)) return bbf_err(err, BBF_E_INTERNAL, "storage", "no OS randomness for ids");
    if ((rc = bb_stg_wbegin(s, err))) return rc;
    rc = write_one(s, sc, kind, nid, "create", data_json, 0, NULL, out, dup, err);
    rc = bb_stg_wend(s, rc, err);
    if (rc) {
        ref_clear(out);
        if (rc == BBF_E_CONFLICT && dup[0] && out_id) bbf_strlcpy(out_id, dup, 37);
        return rc;
    }
    if (out_id) bbf_strlcpy(out_id, nid, 37);
    return BBF_OK;
}

int bbf_research_update(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev, const char *base_sha256,
                        const char *data_json, bbf_rev_ref *out, bbf_error *err) {
    int rc;
    if (REF_GATE(out)) return bbf_err(err, BBF_E_ARG, "storage", "bbf_rev_ref: abi must be 1 and size >= the v1 layout");
    ref_clear(out);
    if ((rc = need10(s, sc, err))) return rc;
    if (!kind_ok(kind) || !id || !bb_stg_valid_id(id) || base_rev < 1 || !base_sha256 || strlen(base_sha256) != 64)
        return bbf_err(err, BBF_E_ARG, "storage", "an update needs the record and its exact base revision (rev and sha256)");
    if ((rc = bb_stg_wbegin(s, err))) return rc;
    rc = write_one(s, sc, kind, id, "update", data_json, base_rev, base_sha256, out, NULL, err);
    rc = bb_stg_wend(s, rc, err);
    if (rc) ref_clear(out);
    return rc;
}

int bbf_research_delete(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t base_rev, const char *base_sha256,
                        bbf_error *err) {
    int rc;
    if ((rc = need10(s, sc, err))) return rc;
    if (!kind_ok(kind) || !id || !bb_stg_valid_id(id) || base_rev < 1 || !base_sha256 || strlen(base_sha256) != 64)
        return bbf_err(err, BBF_E_ARG, "storage", "a delete needs the record and its exact base revision (rev and sha256)");
    if ((rc = bb_stg_wbegin(s, err))) return rc;
    rc = write_one(s, sc, kind, id, "delete", NULL, base_rev, base_sha256, NULL, NULL, err);
    return bb_stg_wend(s, rc, err);
}

/* ---------------------------------------------------------------- reads */
#define RS_ENVELOPE(alias) \
    "json_object('kind'," alias ".kind,'id'," alias ".id,'workspace_id'," alias ".workspace_id,'brand_id'," alias ".brand_id,'rev'," alias ".rev," \
    "'parent_rev',CASE WHEN " alias ".rev>1 THEN " alias ".rev-1 ELSE NULL END,'sha256'," alias ".sha256,'created_at',bb_utc(" alias ".created_ms)," \
    "'updated_at',bb_utc(" alias ".updated_ms),'deleted_at',bb_utc(" alias ".deleted_ms),'identity_key'," alias ".identity_key,'data',json(" alias ".data))"

char *bbf_research_get_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, bbf_error *err) {
    rs_head h;
    char *out;
    if (need10(s, sc, err)) return NULL;
    if (!kind_ok(kind) || !id || !bb_stg_valid_id(id)) { bbf_err(err, BBF_E_ARG, "storage", "invalid research reference"); return NULL; }
    head_load(s, kind, id, &h);
    if (head_scope(&h, kind, sc, err)) return NULL;
    out = bb_stg_query_json(s->db, "SELECT " RS_ENVELOPE("h") " FROM research_head h WHERE h.kind=? AND h.id=?", "ss", kind, id);
    if (!out) bbf_err(err, BBF_E_DB, "storage", "research read failed");
    return out;
}

/* ---------------------------------------------------------------- bounded reads (PH04-DISC-I02, admission point DA-1, L-B)
 * One page per call: {"items":[...],"next_cursor":"..."|null}, at most max_items (1..BBF_RESEARCH_PAGE_MAX) items and
 * at most BBF_RESEARCH_PAGE_BYTES_MAX bytes for the whole string. A page ends only at an item boundary; whenever an item
 * remains, next_cursor is non-null, so following it reaches every record / revision and nothing is truncated or omitted.
 *
 * Listing order and snapshot. Every research revision holds scope_seq, its position in the dense, strictly increasing
 * revision sequence of its (workspace, brand, kind) (m0010 trigger research_revision_seq, unique index
 * research_revision_scope). A listing is ordered by the scope_seq of each record's latest revision, descending (last
 * change first; total, no wall-clock dependency). The first page fixes the snapshot S = the highest scope_seq of the
 * scope; every page then answers, for each record, its latest revision with scope_seq <= S, keyed strictly below the
 * previous page's last scope_seq. Revisions are append-only and positions are never reused, so everything at or below S
 * is immutable: a traversal returns every record of the snapshot exactly once, in the revision that was its head at S,
 * whatever is written meanwhile on any handle.
 *
 * Cursors. list "rl1.<S>.<after>.<tag>", history "rh1.<after_rev>.<tag>"; numbers are canonical decimal (no sign, no
 * leading zero); tag = the first 32 hex digits of SHA-256 over the listing shape (workspace, brand, kind,
 * include_deleted or record id) and the digests of the revisions the cursor stands on. A cursor of another scope, kind,
 * include_deleted or record, an altered one, or one whose revisions are not this store's (restored database) does not
 * reproduce its tag: BBF_E_ARG invalid_cursor, nothing returned. The tag binds; it is not a secret and grants nothing:
 * every page query is filtered by the caller's own scope anyway. */
#if defined(BB_STG_TEST_HOOKS)
extern size_t bb_stg_research_page_bytes;
size_t bb_stg_research_page_bytes = BBF_RESEARCH_PAGE_BYTES_MAX;   /* tests lower it to exercise byte-bounded pages */
#define RS_PAGE_BYTES (bb_stg_research_page_bytes)
#else
#define RS_PAGE_BYTES ((size_t)BBF_RESEARCH_PAGE_BYTES_MAX)
#endif
#define RS_TAG_HEX 32

/* canonical positive decimal (1..2^62), no sign, no leading zero; returns the end or NULL */
static const char *num_parse(const char *p, int64_t *v) {
    int64_t x = 0;
    int n = 0;
    if (*p < '1' || *p > '9') return NULL;
    while (*p >= '0' && *p <= '9') {
        if (++n > 18) return NULL;
        x = x * 10 + (*p - '0');
        p++;
    }
    *v = x;
    return p;
}
static int tag_ok(const char *p) {
    int i;
    for (i = 0; i < RS_TAG_HEX; i++) if (!((p[i] >= '0' && p[i] <= '9') || (p[i] >= 'a' && p[i] <= 'f'))) return 0;
    return p[RS_TAG_HEX] == 0;
}
static void tag_of(const char *shape, char out[RS_TAG_HEX + 1]) {
    char h[65];
    bbf_sha256_hex(shape, strlen(shape), h);
    memcpy(out, h, RS_TAG_HEX);
    out[RS_TAG_HEX] = 0;
}
/* digest of the revision at a scope position (list) or of a record's revision (history); 0 when absent */
static int seq_sha(bbf_store *s, const bbf_scope *sc, const char *kind, int64_t seq, char sha[65]) {
    sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT sha256 FROM research_revision WHERE workspace_id=? AND brand_id=? AND kind=? AND scope_seq=?",
                                   "sssI", sc->workspace_id, sc->brand_id, kind, seq);
    int ok = st && sqlite3_step(st) == SQLITE_ROW;
    if (ok) bbf_strlcpy(sha, bb_stg_col(st, 0), 65);
    sqlite3_finalize(st);
    return ok;
}
static int rev_sha(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, int64_t rev, char sha[65]) {
    sqlite3_stmt *st = bb_stg_prep(s->db, "SELECT sha256 FROM research_revision WHERE kind=? AND id=? AND rev=? AND workspace_id=? AND brand_id=?",
                                   "ssIss", kind, id, rev, sc->workspace_id, sc->brand_id);
    int ok = st && sqlite3_step(st) == SQLITE_ROW;
    if (ok) bbf_strlcpy(sha, bb_stg_col(st, 0), 65);
    sqlite3_finalize(st);
    return ok;
}
static void list_tag(const bbf_scope *sc, const char *kind, int incl, int64_t snap, const char *snap_sha, int64_t after,
                     const char *after_sha, char tag[RS_TAG_HEX + 1]) {
    char shape[400];
    snprintf(shape, sizeof shape, "bbf.research.cursor.v1\nlist\n%s\n%s\n%s\n%d\n%lld\n%s\n%lld\n%s", sc->workspace_id, sc->brand_id, kind,
             incl, (long long)snap, snap_sha, (long long)after, after_sha);
    tag_of(shape, tag);
}
static void hist_tag(const bbf_scope *sc, const char *kind, const char *id, int64_t after, const char *after_sha, char tag[RS_TAG_HEX + 1]) {
    char shape[400];
    snprintf(shape, sizeof shape, "bbf.research.cursor.v1\nhistory\n%s\n%s\n%s\n%s\n%lld\n%s", sc->workspace_id, sc->brand_id, kind, id,
             (long long)after, after_sha);
    tag_of(shape, tag);
}
static int bad_cursor(bbf_error *err) {
    return bbf_err(err, BBF_E_ARG, "storage", "invalid_cursor: not a cursor of this listing on this store; start again from the first page");
}
static int page_args(const char *cursor, int max_items, bbf_error *err) {
    if (max_items < 1 || max_items > BBF_RESEARCH_PAGE_MAX)
        return bbf_err(err, BBF_E_ARG, "storage", "max_items must be 1..%d", BBF_RESEARCH_PAGE_MAX);
    if (cursor && strlen(cursor) >= BBF_RESEARCH_CURSOR_MAX) return bad_cursor(err);
    return BBF_OK;
}

/* items: up to max_items + 1 rows (column 0 = key, column 1 = item JSON). Builds the page within RS_PAGE_BYTES; *last
 * receives the key of the last item placed and *more whether any row was left out. Owned string or NULL (err). */
static char *page_build(sqlite3_stmt *st, int max_items, size_t cursor_room, int64_t *last, int *more, bbf_error *err) {
    char *item[BBF_RESEARCH_PAGE_MAX];
    size_t len[BBF_RESEARCH_PAGE_MAX], total = 0, i, n = 0;
    /* {"items":[ ... ],"next_cursor":"<cursor>"} : fixed framing + cursor room */
    const size_t frame = strlen("{\"items\":[],\"next_cursor\":null}") + 2 + cursor_room;
    char *out = NULL, *p;
    int rc;
    *more = 0;
    *last = 0;
    if (!st) { bbf_err(err, BBF_E_DB, "storage", "research page query failed"); return NULL; }
    while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
        const char *j = bb_stg_col(st, 1);
        size_t l = strlen(j) + (n ? 1 : 0);
        if ((int)n >= max_items || frame + total + l > RS_PAGE_BYTES) {
            if (n == 0) {   /* one item larger than a page cannot happen (record ceiling) - never truncate it */
                sqlite3_finalize(st);
                bbf_err(err, BBF_E_INTERNAL, "storage", "a research item exceeds the page byte bound");
                return NULL;
            }
            *more = 1;
            break;
        }
        item[n] = bbf_strdup(j);
        len[n] = strlen(j);
        if (!item[n]) { rc = SQLITE_NOMEM; break; }
        *last = sqlite3_column_int64(st, 0);
        total += l;
        n++;
    }
    sqlite3_finalize(st);
    if (rc != SQLITE_ROW && rc != SQLITE_DONE) {
        for (i = 0; i < n; i++) bbf_free(item[i]);
        bbf_err(err, rc == SQLITE_NOMEM ? BBF_E_INTERNAL : BBF_E_DB, "storage", "research page read failed");
        return NULL;
    }
    out = (char *)bbf_alloc(frame + total + 1);
    if (!out) { for (i = 0; i < n; i++) bbf_free(item[i]); bbf_err(err, BBF_E_INTERNAL, "storage", "out of memory"); return NULL; }
    p = out;
    memcpy(p, "{\"items\":[", 10); p += 10;
    for (i = 0; i < n; i++) {
        if (i) *p++ = ',';
        memcpy(p, item[i], len[i]); p += len[i];
        bbf_free(item[i]);
    }
    *p++ = ']';
    *p = 0;   /* the caller appends ,"next_cursor":... } within the reserved frame */
    return out;
}
static void page_finish(char *out, const char *cursor) {   /* fits the frame page_build reserved */
    size_t o = strlen(out);
    if (cursor) snprintf(out + o, BBF_RESEARCH_CURSOR_MAX + 24, ",\"next_cursor\":\"%s\"}", cursor);
    else snprintf(out + o, BBF_RESEARCH_CURSOR_MAX + 24, ",\"next_cursor\":null}");
}

#define RS_ENVELOPE_AT \
    "json_object('kind',r.kind,'id',r.id,'workspace_id',r.workspace_id,'brand_id',r.brand_id,'rev',r.rev," \
    "'parent_rev',CASE WHEN r.rev>1 THEN r.rev-1 ELSE NULL END,'sha256',r.sha256,'created_at',bb_utc(h.created_ms)," \
    "'updated_at',bb_utc(r.created_ms),'deleted_at',CASE WHEN r.deleted=1 THEN bb_utc(r.created_ms) ELSE NULL END," \
    "'identity_key',h.identity_key,'data',json(r.data))"

char *bbf_research_list_json(bbf_store *s, const bbf_scope *sc, const char *kind, int include_deleted, const char *cursor, int max_items,
                             bbf_error *err) {
    int64_t snap = 0, after = 0, last = 0;
    int incl = include_deleted ? 1 : 0, more = 0;
    char *out, next[BBF_RESEARCH_CURSOR_MAX];
    sqlite3_stmt *st;
    if (need10(s, sc, err)) return NULL;
    if (!kind_ok(kind)) { bbf_err(err, BBF_E_ARG, "storage", "unknown research kind"); return NULL; }
    if (page_args(cursor, max_items, err)) return NULL;
    if (cursor && cursor[0]) {   /* rl1.<snap>.<after>.<tag> */
        const char *p = cursor;
        char ssha[65], asha[65], want[RS_TAG_HEX + 1];
        if (strncmp(p, "rl1.", 4) || !(p = num_parse(p + 4, &snap)) || *p != '.' || !(p = num_parse(p + 1, &after)) || *p != '.'
            || !tag_ok(p + 1) || after > snap || !seq_sha(s, sc, kind, snap, ssha) || !seq_sha(s, sc, kind, after, asha)) {
            bad_cursor(err);
            return NULL;
        }
        list_tag(sc, kind, incl, snap, ssha, after, asha, want);
        if (strcmp(want, p + 1)) { bad_cursor(err); return NULL; }
    } else {
        sqlite3_stmt *q = bb_stg_prep(s->db, "SELECT COALESCE(MAX(scope_seq),0) FROM research_revision WHERE workspace_id=? AND brand_id=? AND kind=?",
                                      "sss", sc->workspace_id, sc->brand_id, kind);
        if (!q || sqlite3_step(q) != SQLITE_ROW) { sqlite3_finalize(q); bbf_err(err, BBF_E_DB, "storage", "research list failed"); return NULL; }
        snap = sqlite3_column_int64(q, 0);
        sqlite3_finalize(q);
        after = snap + 1;
    }
    /* each record's latest revision at or below the snapshot, strictly below the previous page, last change first */
    st = bb_stg_prep(s->db,
        "SELECT r.scope_seq, " RS_ENVELOPE_AT " FROM research_revision r JOIN research_head h ON h.kind=r.kind AND h.id=r.id"
        " WHERE r.workspace_id=?1 AND r.brand_id=?2 AND r.kind=?3 AND r.scope_seq<=?4 AND r.scope_seq<?5 AND (?6=1 OR r.deleted=0)"
        " AND NOT EXISTS (SELECT 1 FROM research_revision n WHERE n.kind=r.kind AND n.id=r.id AND n.rev=r.rev+1 AND n.scope_seq<=?4)"
        " ORDER BY r.scope_seq DESC LIMIT ?7",
        "sssIIII", sc->workspace_id, sc->brand_id, kind, snap, after, (int64_t)incl, (int64_t)max_items + 1);
    out = page_build(st, max_items, BBF_RESEARCH_CURSOR_MAX, &last, &more, err);
    if (!out) return NULL;
    if (more) {
        char ssha[65], asha[65], tag[RS_TAG_HEX + 1];
        if (!seq_sha(s, sc, kind, snap, ssha) || !seq_sha(s, sc, kind, last, asha)) {
            bbf_free(out);
            bbf_err(err, BBF_E_DB, "storage", "research list failed");
            return NULL;
        }
        list_tag(sc, kind, incl, snap, ssha, last, asha, tag);
        snprintf(next, sizeof next, "rl1.%lld.%lld.%s", (long long)snap, (long long)last, tag);
    }
    page_finish(out, more ? next : NULL);
    return out;
}

char *bbf_research_history_json(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, const char *cursor, int max_items,
                                bbf_error *err) {
    rs_head h;
    int64_t after = 0, last = 0;
    int more = 0;
    char *out, next[BBF_RESEARCH_CURSOR_MAX];
    sqlite3_stmt *st;
    if (need10(s, sc, err)) return NULL;
    if (!kind_ok(kind) || !id || !bb_stg_valid_id(id)) { bbf_err(err, BBF_E_ARG, "storage", "invalid research reference"); return NULL; }
    if (page_args(cursor, max_items, err)) return NULL;
    head_load(s, kind, id, &h);
    if (head_scope(&h, kind, sc, err)) return NULL;
    if (cursor && cursor[0]) {   /* rh1.<after_rev>.<tag> */
        const char *p = cursor;
        char asha[65], want[RS_TAG_HEX + 1];
        if (strncmp(p, "rh1.", 4) || !(p = num_parse(p + 4, &after)) || *p != '.' || !tag_ok(p + 1) || !rev_sha(s, sc, kind, id, after, asha)) {
            bad_cursor(err);
            return NULL;
        }
        hist_tag(sc, kind, id, after, asha, want);
        if (strcmp(want, p + 1)) { bad_cursor(err); return NULL; }
    }
    st = bb_stg_prep(s->db, "SELECT r.rev, json_object('rev',r.rev,'sha256',r.sha256,'parent_sha256',r.parent_sha256,'op',r.op,"
                            "'deleted',json(CASE WHEN r.deleted=1 THEN 'true' ELSE 'false' END),'changed_fields',json(COALESCE(r.changed_fields,'null')),"
                            "'created_at',bb_utc(r.created_ms),'data',json(r.data))"
                            " FROM research_revision r WHERE r.kind=? AND r.id=? AND r.workspace_id=? AND r.brand_id=? AND r.rev>? ORDER BY r.rev LIMIT ?",
                     "ssssII", kind, id, sc->workspace_id, sc->brand_id, after, (int64_t)max_items + 1);
    out = page_build(st, max_items, BBF_RESEARCH_CURSOR_MAX, &last, &more, err);
    if (!out) return NULL;
    if (more) {
        char asha[65], tag[RS_TAG_HEX + 1];
        if (!rev_sha(s, sc, kind, id, last, asha)) { bbf_free(out); bbf_err(err, BBF_E_DB, "storage", "research history failed"); return NULL; }
        hist_tag(sc, kind, id, last, asha, tag);
        snprintf(next, sizeof next, "rh1.%lld.%s", (long long)last, tag);
    }
    page_finish(out, more ? next : NULL);
    return out;
}
