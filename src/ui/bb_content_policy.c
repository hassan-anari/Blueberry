/* PH03-W04-I01 Content Domain product services (bb_content_policy.h). Every function is one candidate public call on the
 * open workspace's store and returns its status unchanged; nothing is cached across calls, nothing is retried. */
#include "bb_content_policy.h"
#include "bb_services.h"
#include "bbf/bbf_content_policy.h"
#include "bbf/bbf_storage_revision.h"
#include "bbf/bbf_storage_ext.h"
#include <cJSON.h>
#include <stdio.h>
#include <string.h>
#include <stdarg.h>

/* PH03-W04-I01: bounded formatting for display text. Truncation of a display string is intended (the buffer is the
 * visible budget), so it goes through one checked wrapper instead of GCC's -Wformat-truncation heuristics. */
#if defined(__GNUC__)
__attribute__((format(printf, 3, 4)))
#endif
static void bb_fmt(char *out, size_t cap, const char *fmt, ...) {
    va_list ap;
    if (!out || !cap) return;
    va_start(ap, fmt);
    (void)vsnprintf(out, cap, fmt, ap);
    va_end(ap);
}

static void cpy(char *d, size_t cap, const char *s) { if (cap) bbf_strlcpy(d, s ? s : "", cap); }
static const char *jstr(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}
static long long jll(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? (long long)v->valuedouble : 0;
}
static int jtrue(const cJSON *o, const char *k) { return cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, k)); }

static int scope(const bb_content_service *s, bbf_scope *sc, bbf_error *err) {
    if (!s || !s->available || !s->store) return bbf_err(err, BBF_E_UNAVAILABLE, "ui", "no workspace is open");
    memset(sc, 0, sizeof *sc);
    bbf_strlcpy(sc->workspace_id, s->workspace_id, sizeof sc->workspace_id);
    bbf_strlcpy(sc->brand_id, s->brand_id, sizeof sc->brand_id);
    return BBF_OK;
}
static void ref(bbf_rev_ref *r, long long rev, const char *sha) {
    BBF_STRUCT_INIT_HEADER(*r, bbf_rev_ref, 1);
    r->rev = rev;
    cpy(r->sha256, sizeof r->sha256, sha);
}
static void ref_out(const bbf_rev_ref *r, long long *rev, char sha[65]) {
    if (rev) *rev = r->rev;
    if (sha) cpy(sha, 65, r->sha256);
}

void bb_refusal_code(const bbf_error *e, char *out, size_t cap) {
    size_t i = 0;
    const char *m = e ? e->message : "";
    if (!cap) return;
    while (m[i] && i + 1 < cap && ((m[i] >= 'a' && m[i] <= 'z') || m[i] == '_')) { out[i] = m[i]; i++; }
    out[i] = 0;
    /* only a whole token followed by ':' (or the end) is a code; free text is not */
    if (m[i] && m[i] != ':') out[0] = 0;
}

/* ---------------------------------------------------------------- authority */
int bb_content_authz(const bb_content_service *s, bb_authz *a, bbf_error *err) {
    char *j;
    cJSON *o, *acts, *it;
    memset(a, 0, sizeof *a);
    if (!s || !s->available) return bbf_err(err, BBF_E_UNAVAILABLE, "ui", "no workspace is open");
    j = bbf_store_get_authority((bbf_store *)s->store, err);
    o = j ? cJSON_Parse(j) : NULL;
    bbf_free(j);
    if (!o) { a->actions = BB_ACT_READ; return err && err->code ? err->code : BBF_E_FORMAT; }   /* fail closed */
    a->available = 1;
    cpy(a->basis, sizeof a->basis, jstr(o, "basis"));
    cpy(a->role, sizeof a->role, jstr(o, "role"));
    cpy(a->reason, sizeof a->reason, jstr(o, "reason"));
    acts = cJSON_GetObjectItemCaseSensitive(o, "actions");
    cJSON_ArrayForEach(it, acts) {
        if (!cJSON_IsString(it)) continue;
        if (!strcmp(it->valuestring, "read")) a->actions |= BB_ACT_READ;
        else if (!strcmp(it->valuestring, "write")) a->actions |= BB_ACT_WRITE;
        else if (!strcmp(it->valuestring, "delete")) a->actions |= BB_ACT_DELETE;
        else if (!strcmp(it->valuestring, "approve")) a->actions |= BB_ACT_APPROVE;
        else if (!strcmp(it->valuestring, "export")) a->actions |= BB_ACT_EXPORT;
    }
    a->linked = strcmp(a->basis, "local_owner") != 0 && (strncmp(a->basis, "linked", 6) == 0 || strcmp(a->reason, "no_authority") != 0);
    cJSON_Delete(o);
    return BBF_OK;
}

const char *bb_authz_reason_key(const bb_authz *a) {
    static char key[64];
    if (!a->available) return "cnt.auth.unavailable";
    if (strcmp(a->basis, "unknown")) return (a->actions & BB_ACT_WRITE) ? NULL : "cnt.auth.read_only_role";
    bb_fmt(key, sizeof key, "cnt.auth.%.31s", a->reason[0] ? a->reason : "no_authority");
    return key;
}

/* ---------------------------------------------------------------- stage */
int bb_content_stage_check(const bb_content_service *s, const char *id, long long base_rev, const char *base_sha,
                           const char *to_stage, bb_stage_verdict *v, bbf_error *err) {
    bbf_scope sc;
    bbf_rev_ref b;
    char *j;
    cJSON *o, *rs, *h;
    int rc;
    memset(v, 0, sizeof *v);
    cpy(v->to, sizeof v->to, to_stage);
    if ((rc = scope(s, &sc, err))) return rc;
    ref(&b, base_rev, base_sha);
    if (!(j = bbf_content_stage_check_json((bbf_store *)s->store, &sc, id, &b, to_stage, err))) return err && err->code ? err->code : BBF_E_IO;
    o = cJSON_Parse(j);
    bbf_free(j);
    if (!o) return bbf_err(err, BBF_E_FORMAT, "ui", "stage verdict");
    v->allowed = jtrue(o, "allowed");
    cpy(v->from, sizeof v->from, jstr(o, "from"));
    cpy(v->event, sizeof v->event, jstr(o, "event"));
    rs = cJSON_GetObjectItemCaseSensitive(o, "reasons");
    if (cJSON_GetArraySize(rs) > 0) cpy(v->reason, sizeof v->reason, jstr(cJSON_GetArrayItem(rs, 0), "code"));
    h = cJSON_GetObjectItemCaseSensitive(o, "head");
    v->head_rev = jll(h, "rev");
    cpy(v->head_sha, sizeof v->head_sha, jstr(h, "sha256"));
    cJSON_Delete(o);
    return BBF_OK;
}

int bb_content_stage_move(const bb_content_service *s, const char *id, long long base_rev, const char *base_sha, const char *to_stage,
                          long long *new_rev, char new_sha[65], bbf_error *err) {
    bbf_scope sc;
    bbf_rev_ref b, out;
    char op[37];
    int rc;
    if ((rc = scope(s, &sc, err))) return rc;
    ref(&b, base_rev, base_sha);
    ref(&out, 0, "");
    rc = bbf_content_stage_set((bbf_store *)s->store, &sc, id, &b, to_stage, &out, op, err);
    ref_out(&out, new_rev, new_sha);
    return rc;
}

/* ---------------------------------------------------------------- approval */
const char *bb_approval_state_key(const char *state) {
    static char key[64];
    bb_fmt(key, sizeof key, "cnt.appr.%.40s", state && state[0] ? state : "none");
    return key;
}

int bb_content_approval(const bb_content_service *s, const char *id, bb_approval_view *v, bbf_error *err) {
    bbf_scope sc;
    char *j;
    cJSON *o, *arr, *h;
    int rc, i, n, k;
    memset(v, 0, sizeof *v);
    v->effective_idx = -1;
    v->loaded = 1;
    if ((rc = scope(s, &sc, err))) return v->rc = rc;
    if (!(j = bbf_content_approval_state_json((bbf_store *)s->store, &sc, id, err))) return v->rc = (err && err->code ? err->code : BBF_E_IO);
    o = cJSON_Parse(j);
    bbf_free(j);
    if (!o) return v->rc = bbf_err(err, BBF_E_FORMAT, "ui", "approval state");
    v->effective = jtrue(o, "effective");
    v->claims_without = jtrue(o, "stage_claims_approved_without_approval");
    h = cJSON_GetObjectItemCaseSensitive(o, "head");
    cpy(v->head_stage, sizeof v->head_stage, jstr(h, "stage"));
    v->head_rev = jll(h, "rev");
    arr = cJSON_GetObjectItemCaseSensitive(o, "approvals");
    n = cJSON_GetArraySize(arr);
    v->total = n;
    for (i = n > BB_APPROVALS_MAX ? n - BB_APPROVALS_MAX : 0, k = 0; i < n; i++, k++) {   /* newest BB_APPROVALS_MAX, oldest first */
        const cJSON *e = cJSON_GetArrayItem(arr, i);
        bb_approval_row *r = &v->a[k];
        cpy(r->id, sizeof r->id, jstr(e, "id"));
        cpy(r->approver, sizeof r->approver, jstr(e, "approver"));
        cpy(r->state, sizeof r->state, jstr(e, "state"));
        cpy(r->granted_at, sizeof r->granted_at, jstr(e, "granted_at"));
        r->bound_rev = jll(cJSON_GetObjectItemCaseSensitive(e, "bound"), "rev");
        if (!strcmp(r->state, "effective")) v->effective_idx = k;
        if (!strcmp(r->state, "linked_approval_unavailable")) v->linked_unavailable = 1;
    }
    v->n = k;
    cJSON_Delete(o);
    return v->rc = BBF_OK;
}

int bb_content_approve_head(const bb_content_service *s, const char *id, long long rev, const char *sha, const char *approver,
                            long long *new_rev, char new_sha[65], bbf_error *err) {
    bbf_scope sc;
    bbf_rev_ref d, out;
    char aid[37], op[37];
    int rc;
    if ((rc = scope(s, &sc, err))) return rc;
    ref(&d, rev, sha);
    ref(&out, 0, "");
    rc = bbf_content_approve((bbf_store *)s->store, &sc, id, &d, approver, &out, aid, op, err);
    ref_out(&out, new_rev, new_sha);
    return rc;
}

int bb_content_revoke(const bb_content_service *s, const char *approval_id, bbf_error *err) {
    bbf_scope sc;
    int rc;
    if ((rc = scope(s, &sc, err))) return rc;
    return bbf_approval_revoke((bbf_store *)s->store, &sc, approval_id, err);
}

/* ---------------------------------------------------------------- revisions */
int bb_rev_rows(const char *json, bb_rev_row *out, int cap, int *total) {
    cJSON *a = json ? cJSON_Parse(json) : NULL;
    int n, i, k = 0;
    if (total) *total = 0;
    if (!cJSON_IsArray(a)) { cJSON_Delete(a); return -1; }
    n = cJSON_GetArraySize(a);
    if (total) *total = n;
    for (i = n > cap ? n - cap : 0; i < n; i++) {
        const cJSON *e = cJSON_GetArrayItem(a, i), *p = cJSON_GetObjectItemCaseSensitive(e, "provenance");
        bb_rev_row *r = &out[k++];
        const char *pl = jstr(e, "payload");
        memset(r, 0, sizeof *r);
        r->rev = jll(e, "rev");
        cpy(r->sha256, sizeof r->sha256, jstr(e, "sha256"));
        cpy(r->op, sizeof r->op, jstr(e, "op"));
        cpy(r->origin, sizeof r->origin, jstr(e, "origin"));
        cpy(r->created_at, sizeof r->created_at, jstr(e, "created_at"));
        r->on_head = jtrue(e, "on_head");
        r->deleted = jtrue(e, "deleted");
        r->purged = pl && !strcmp(pl, "purged");
        if (cJSON_IsObject(p)) {
            cpy(r->kind_of, sizeof r->kind_of, jstr(p, "action"));
            if (jll(p, "source_rev") > 0) bb_fmt(r->restored_from, sizeof r->restored_from, "r%lld", jll(p, "source_rev"));
        }
    }
    cJSON_Delete(a);
    return k;
}

char *bb_content_history_ex(const bb_content_service *s, const char *kind, const char *id, bbf_error *err) {
    bbf_scope sc;
    if (scope(s, &sc, err)) return NULL;
    return bbf_entity_history_ex_json((bbf_store *)s->store, &sc, kind, id, err);
}

char *bb_content_revision_data(const bb_content_service *s, const char *kind, const char *id, long long rev, const char *sha,
                               char state[16], bbf_error *err) {
    bbf_scope sc;
    bbf_rev_ref r;
    char *j, *out = NULL;
    cJSON *o, *d;
    if (state) state[0] = 0;
    if (scope(s, &sc, err)) return NULL;
    ref(&r, rev, sha);
    if (state && bbf_entity_revision_state((bbf_store *)s->store, &sc, kind, id, &r, state, err) != BBF_OK) return NULL;
    if (!(j = bbf_entity_revision_get_json((bbf_store *)s->store, &sc, kind, id, &r, err))) return NULL;
    o = cJSON_Parse(j);
    bbf_free(j);
    d = cJSON_GetObjectItemCaseSensitive(o, "data");
    if (cJSON_IsObject(d)) {
        char *t = cJSON_PrintUnformatted(d);
        if (t) { out = bbf_strdup(t); cJSON_free(t); }
    }
    cJSON_Delete(o);
    return out;
}

static void val_text(const cJSON *v, char *out, size_t cap) {
    if (!v) { out[0] = 0; return; }
    if (cJSON_IsString(v)) { cpy(out, cap, v->valuestring); return; }
    {
        char *t = cJSON_PrintUnformatted(v);
        cpy(out, cap, t);
        cJSON_free(t);
    }
}
int bb_content_diff(const char *data_a, const char *data_b, bb_diff_row *out, int cap, int *total) {
    cJSON *a = data_a ? cJSON_Parse(data_a) : NULL, *b = data_b ? cJSON_Parse(data_b) : NULL, *it;
    int k = 0, t = 0;
    /* members of a (in a's order), then members only in b */
    cJSON_ArrayForEach(it, a) {
        const cJSON *o = cJSON_GetObjectItemCaseSensitive(b, it->string);
        if (o && cJSON_Compare(it, o, 1)) continue;
        t++;
        if (k < cap) {
            bb_diff_row *r = &out[k++];
            memset(r, 0, sizeof *r);
            cpy(r->key, sizeof r->key, it->string);
            val_text(it, r->a, sizeof r->a);
            val_text(o, r->b, sizeof r->b);
            r->only_a = !o;
        }
    }
    cJSON_ArrayForEach(it, b) {
        if (cJSON_GetObjectItemCaseSensitive(a, it->string)) continue;
        t++;
        if (k < cap) {
            bb_diff_row *r = &out[k++];
            memset(r, 0, sizeof *r);
            cpy(r->key, sizeof r->key, it->string);
            val_text(it, r->b, sizeof r->b);
            r->only_b = 1;
        }
    }
    cJSON_Delete(a);
    cJSON_Delete(b);
    if (total) *total = t;
    return k;
}

int bb_content_head_check(const bb_content_service *s, const char *kind, const char *id, long long rev, const char *sha,
                          long long *head_rev, char head_sha[65], bbf_error *err) {
    bbf_scope sc;
    bbf_rev_ref e, h;
    int rc;
    if ((rc = scope(s, &sc, err))) return rc;
    ref(&e, rev, sha);
    ref(&h, 0, "");
    rc = bbf_entity_head_check((bbf_store *)s->store, &sc, kind, id, &e, &h, err);
    ref_out(&h, head_rev, head_sha);
    return rc;
}

int bb_content_restore(const bb_content_service *s, const char *kind, const char *id, long long src_rev, const char *src_sha,
                       long long base_rev, const char *base_sha, long long *new_rev, char new_sha[65], bbf_error *err) {
    bbf_scope sc;
    bbf_rev_ref src, base, out;
    char op[37];
    int rc;
    if ((rc = scope(s, &sc, err))) return rc;
    ref(&src, src_rev, src_sha);
    ref(&base, base_rev, base_sha);
    ref(&out, 0, "");
    rc = bbf_entity_restore((bbf_store *)s->store, &sc, kind, id, &src, &base, "local user", &out, op, err);
    ref_out(&out, new_rev, new_sha);
    return rc;
}

int bb_content_undo(const bb_content_service *s, const char *kind, const char *id, long long applied_rev, const char *applied_sha,
                    long long prev_rev, const char *prev_sha, long long *new_rev, char new_sha[65], bbf_error *err) {
    bbf_scope sc;
    bbf_rev_ref ap, pv, out;
    char op[37];
    int rc;
    if ((rc = scope(s, &sc, err))) return rc;
    ref(&ap, applied_rev, applied_sha);
    ref(&pv, prev_rev, prev_sha);
    ref(&out, 0, "");
    rc = bbf_entity_undo((bbf_store *)s->store, &sc, kind, id, &ap, prev_rev > 0 ? &pv : NULL, "local user", &out, op, err);
    ref_out(&out, new_rev, new_sha);
    return rc;
}

/* ---------------------------------------------------------------- card media */
int bb_content_media(const bb_content_service *s, bb_media_row **out, int *n, bbf_error *err) {
    bbf_scope sc;
    char *j;
    cJSON *a, *e;
    int rc, cap, k = 0;
    *out = NULL;
    *n = 0;
    if ((rc = scope(s, &sc, err))) return rc;
    if (!(j = bbf_entity_list_json((bbf_store *)s->store, &sc, "asset", 0, err))) return err && err->code ? err->code : BBF_E_IO;
    a = cJSON_Parse(j);
    bbf_free(j);
    if (!cJSON_IsArray(a)) { cJSON_Delete(a); return bbf_err(err, BBF_E_FORMAT, "ui", "asset list"); }
    cap = cJSON_GetArraySize(a);
    if (cap > 0 && !(*out = (bb_media_row *)bbf_alloc((size_t)cap * sizeof **out))) { cJSON_Delete(a); return bbf_err(err, BBF_E_INTERNAL, "ui", "out of memory (media)"); }
    cJSON_ArrayForEach(e, a) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(e, "data"), *mi;
        bb_media_row *m;
        const char *cid = jstr(d, "content_id"), *id = jstr(e, "id");
        if (!id || !cid || !bb_uuid_valid(cid)) continue;
        m = &(*out)[k++];
        memset(m, 0, sizeof *m);
        cpy(m->asset_id, sizeof m->asset_id, id);
        cpy(m->content_id, sizeof m->content_id, cid);
        cpy(m->kind, sizeof m->kind, jstr(d, "kind"));
        cpy(m->name, sizeof m->name, jstr(d, "display_name"));
        mi = cJSON_GetObjectItemCaseSensitive(d, "media_info");
        m->duration_us = jll(mi, "duration_us");
        {   /* device-local file (never synchronised); absent on other devices */
            bbf_error ae;
            char *g;
            memset(&ae, 0, sizeof ae);
            g = bbf_asset_get_json((bbf_store *)s->store, &sc, id, &ae);
            if (g) {
                cJSON *o = cJSON_Parse(g);
                cpy(m->path, sizeof m->path, jstr(o, "path"));
                cpy(m->status, sizeof m->status, jstr(o, "status"));
                cJSON_Delete(o);
                bbf_free(g);
            }
        }
    }
    cJSON_Delete(a);
    *n = k;
    return BBF_OK;
}

/* ---------------------------------------------------------------- PRV-R06 content operations */
static int head_doc(const bb_content_service *s, const bbf_scope *sc, const char *id, long long base_rev, const char *base_sha,
                    cJSON **out, bbf_error *err) {
    char *j;
    cJSON *o;
    *out = NULL;
    if (!bb_uuid_valid(id)) return bbf_err(err, BBF_E_ARG, "ui", "not a canonical content id");
    if (base_rev < 1 || !base_sha || strlen(base_sha) != 64) return bbf_err(err, BBF_E_ARG, "ui", "no base revision");
    if (!(j = bbf_entity_get_json((bbf_store *)s->store, sc, "content_item", id, err))) return err && err->code ? err->code : BBF_E_IO;
    o = cJSON_Parse(j);
    bbf_free(j);
    if (!cJSON_IsObject(o)) { cJSON_Delete(o); return bbf_err(err, BBF_E_FORMAT, "ui", "content envelope"); }
    if (cJSON_IsString(cJSON_GetObjectItemCaseSensitive(o, "deleted_at"))) {
        cJSON_Delete(o);
        return bbf_err(err, BBF_E_STATE, "ui", "tombstoned: the content item is deleted");
    }
    if (jll(o, "rev") != base_rev || strcmp(jstr(o, "sha256"), base_sha)) {
        long long hr = jll(o, "rev");
        cJSON_Delete(o);
        return bbf_err(err, BBF_E_CONFLICT, "ui", "stale_revision: base rev %lld, head rev %lld", base_rev, hr);
    }
    *out = o;
    return BBF_OK;
}

int bb_content_rename(const bb_content_service *s, const char *id, long long base_rev, const char *base_sha, const char *title,
                      long long *new_rev, char new_sha[65], int *unchanged, bbf_error *err) {
    bbf_scope sc;
    bbf_rev_ref out;
    cJSON *o = NULL, *d, *t;
    char *txt, op[37];
    int rc;
    if (new_rev) *new_rev = 0;
    if (new_sha) new_sha[0] = 0;
    if (unchanged) *unchanged = 0;
    if ((rc = scope(s, &sc, err))) return rc;
    switch (bb_text_check(title ? title : "", 1, BB_TITLE_MAX_CP, 0, NULL)) {
    case BB_TEXT_OK: break;
    case BB_TEXT_INVALID: return bbf_err(err, BBF_E_FORMAT, "ui", "title is not valid UTF-8 text");
    default: return bbf_err(err, BBF_E_ARG, "ui", "title must be 1..500 characters");
    }
    if ((rc = head_doc(s, &sc, id, base_rev, base_sha, &o, err))) return rc;
    d = cJSON_GetObjectItemCaseSensitive(o, "data");
    if (!cJSON_IsObject(d)) { cJSON_Delete(o); return bbf_err(err, BBF_E_FORMAT, "ui", "content data"); }
    t = cJSON_GetObjectItemCaseSensitive(d, "title");
    if (cJSON_IsString(t) && !strcmp(t->valuestring, title)) {   /* a no-op is not a revision */
        if (new_rev) *new_rev = base_rev;
        if (new_sha) cpy(new_sha, 65, base_sha);
        if (unchanged) *unchanged = 1;
        cJSON_Delete(o);
        return BBF_OK;
    }
    if (t) cJSON_ReplaceItemInObjectCaseSensitive(d, "title", cJSON_CreateString(title));
    else cJSON_AddStringToObject(d, "title", title);
    txt = cJSON_PrintUnformatted(d);
    cJSON_Delete(o);
    if (!txt) return bbf_err(err, BBF_E_INTERNAL, "ui", "content serialisation");
    ref(&out, 0, "");
    rc = bbf_entity_update((bbf_store *)s->store, &sc, "content_item", id, (int64_t)base_rev, base_sha, txt, &out, op, err);
    cJSON_free(txt);
    if (rc == BBF_OK) ref_out(&out, new_rev, new_sha);
    return rc;
}

/* live entities of kind whose data.content_id is id */
static int count_children(const bb_content_service *s, const bbf_scope *sc, const char *kind, const char *id, int *n, bbf_error *err) {
    char *j;
    cJSON *a, *e;
    *n = 0;
    if (!(j = bbf_entity_list_json((bbf_store *)s->store, sc, kind, 0, err))) return err && err->code ? err->code : BBF_E_IO;
    a = cJSON_Parse(j);
    bbf_free(j);
    if (!cJSON_IsArray(a)) { cJSON_Delete(a); return bbf_err(err, BBF_E_FORMAT, "ui", "%s list", kind); }
    cJSON_ArrayForEach(e, a) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(e, "data");
        if (!strcmp(jstr(d, "content_id"), id)) (*n)++;
    }
    cJSON_Delete(a);
    return BBF_OK;
}
/* live plans with a PlanItem for id (PlanData.items[].content_id) */
static int count_plans(const bb_content_service *s, const bbf_scope *sc, const char *id, int *n, bbf_error *err) {
    char *j;
    cJSON *a, *e, *it;
    *n = 0;
    if (!(j = bbf_entity_list_json((bbf_store *)s->store, sc, "plan", 0, err))) return err && err->code ? err->code : BBF_E_IO;
    a = cJSON_Parse(j);
    bbf_free(j);
    if (!cJSON_IsArray(a)) { cJSON_Delete(a); return bbf_err(err, BBF_E_FORMAT, "ui", "plan list"); }
    cJSON_ArrayForEach(e, a) {
        const cJSON *items = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(e, "data"), "items");
        int hit = 0;
        cJSON_ArrayForEach(it, items) if (!strcmp(jstr(it, "content_id"), id)) hit = 1;
        *n += hit;
    }
    cJSON_Delete(a);
    return BBF_OK;
}

int bb_content_dependents(const bb_content_service *s, const char *id, bb_content_deps *d, bbf_error *err) {
    bbf_scope sc;
    int rc;
    memset(d, 0, sizeof *d);
    if ((rc = scope(s, &sc, err))) return d->rc = rc;
    if (!bb_uuid_valid(id)) return d->rc = bbf_err(err, BBF_E_ARG, "ui", "not a canonical content id");
    if ((rc = count_children(s, &sc, "brief", id, &d->briefs, err)) ||
        (rc = count_children(s, &sc, "document", id, &d->documents, err)) ||
        (rc = count_children(s, &sc, "asset", id, &d->assets, err)) ||
        (rc = count_children(s, &sc, "calendar_entry", id, &d->calendar, err)) ||
        (rc = count_plans(s, &sc, id, &d->plans, err)))
        return d->rc = rc;
    return d->rc = BBF_OK;
}
int bb_content_deps_blocking(const bb_content_deps *d) {
    return d->rc != BBF_OK ? 1 : d->documents + d->assets + d->calendar + d->plans;
}

#if BB_CONTENT_DELETE_ADMITTED
static void (*g_del_hook)(const char *content_id, void *ctx);
static void *g_del_hook_ctx;
void bb_content_delete_set_test_hook(void (*fn)(const char *content_id, void *ctx), void *ctx) { g_del_hook = fn; g_del_hook_ctx = ctx; }

/* PRV-R06-D01: the dependent check and the tombstone are ONE storage transaction. bbf_tx_begin (bbf_storage.h, admitted
 * since the Phase 02 contract) opens BEGIN IMMEDIATE on the workspace database: the write lock is held from before the
 * exact-head check and the dependent reads until the commit, and bbf_entity_delete joins it as a SAVEPOINT (storage's
 * own writer, authority and publication guards unchanged). A writer on another handle or process either committed
 * before (its dependent is seen: has_dependents, nothing written) or waits for the commit (bounded busy wait) and
 * writes after the tombstone; it can never write between the check and the delete. Any failure rolls the whole
 * transaction back. No new operation or contract. */
int bb_content_delete(const bb_content_service *s, const char *id, long long base_rev, const char *base_sha, bbf_error *err) {
    bbf_scope sc;
    bb_content_deps d;
    bbf_store *st;
    cJSON *o = NULL;
    char op[37];
    int rc;
    if ((rc = scope(s, &sc, err))) return rc;
    st = (bbf_store *)s->store;
    if ((rc = bbf_tx_begin(st, err))) return rc;   /* fails closed (BUSY, stub build: NOT_IMPLEMENTED) */
    rc = head_doc(s, &sc, id, base_rev, base_sha, &o, err);
    cJSON_Delete(o);
    if (!rc) rc = bb_content_dependents(s, id, &d, err);
    if (!rc && bb_content_deps_blocking(&d))
        rc = bbf_err(err, BBF_E_STATE, "ui", "has_dependents: %d documents, %d assets, %d calendar entries, %d plans",
                     d.documents, d.assets, d.calendar, d.plans);
    if (!rc && g_del_hook) g_del_hook(id, g_del_hook_ctx);   /* tests only: a concurrent writer inside the window */
    if (!rc) rc = bbf_entity_delete(st, &sc, "content_item", id, (int64_t)base_rev, base_sha, op, err);
    if (rc) { bbf_tx_rollback(st); return rc; }
    return bbf_tx_commit(st, err);
}
#else
void bb_content_delete_set_test_hook(void (*fn)(const char *content_id, void *ctx), void *ctx) { (void)fn; (void)ctx; }
/* PRV-R06-D02: fail closed (see bb_content_policy.h). Archive is the admitted way to take content off the board. */
int bb_content_delete(const bb_content_service *s, const char *id, long long base_rev, const char *base_sha, bbf_error *err) {
    (void)s; (void)id; (void)base_rev; (void)base_sha;
    return bbf_err(err, BBF_E_UNSUPPORTED, "ui", "delete_not_admitted: a live-parent rule for content children is not admitted");
}
#endif
