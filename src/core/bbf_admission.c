/* Shared heavy-job resource admission (BB-CORE-RA01: RA-1 + RA-2). Owner: A-CORE. Interface and accounting model:
 * bbf_admission.h; rationale and estimates: docs/development/product/bb-core-ra01/ADMISSION_MODEL.md.
 *
 * State lives in one reference-counted object per host (the host holds one reference, every live ticket one), so a
 * job that finishes after bbf_host_free (the app frees the host before it joins the pool) still releases into valid
 * memory. Lock order: host mutex -> pool mutex -> adm->mu; nothing here calls the pool or the host while holding
 * adm->mu (the Job Center refusal row is written after unlocking). */
#include "bbf_admission.h"
#include "bbf_host_internal.h"
#include "bbf_jobs_internal.h"
#include "../platform/bbf_platform_internal.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ADM_MAX_SLOTS 96
#define ADM_MAX_RETAINED 32
#define ADM_NMOD (1 + BBF_ADM_MAX_ALSO)

typedef struct adm_slot { char id[64]; int limit, running; } adm_slot;
typedef struct adm_ret { char mod[64], key[64], klass[32]; int64_t mib; int used; } adm_ret;

struct bbf_adm_ticket {
    struct bbf_adm *a;
    bbf_adm_ticket *next, *prev;          /* live list (adm->mu) */
    char mods[ADM_NMOD][64];
    int nmods;
    char klass[32], rmod[64], rkey[64];
    int64_t est;                          /* declared estimate */
    int64_t eff;                          /* estimate less the retained session it reuses (at reserve) */
    int uses_gpu;
    int heavy;
};

struct bbf_adm {
    bbf_mutex *mu;
    int refs;
    int gone;                             /* host freed: no new tickets */
    bbf_adm_ticket *live;
    adm_slot slots[ADM_MAX_SLOTS];
    int nslots;
    adm_ret ret[ADM_MAX_RETAINED];
    int64_t baseline;                     /* OS available at the start of the in-flight epoch; -1 = no epoch */
    int64_t last_total, last_avail;
    uint64_t admitted, refused_memory, refused_unknown, probes;
};

/* ------------------------------------------------------------------ OS probe (demand-driven; replaceable in tests) */
static int default_probe(void *user, int64_t *t, int64_t *a) { (void)user; return bbf__system_memory_mib(t, a); }
static int (*g_probe)(void *, int64_t *, int64_t *) = default_probe;
static void *g_probe_user;
void bbf_adm__set_memory_probe(int (*fn)(void *user, int64_t *total_mib, int64_t *available_mib), void *user) {
    g_probe = fn ? fn : default_probe;
    g_probe_user = fn ? user : NULL;
}
static int probe_locked(struct bbf_adm *a, int64_t *total, int64_t *avail) {
    int64_t t = -1, v = -1;
    a->probes++;
    if (g_probe(g_probe_user, &t, &v) != 0 || t <= 0 || v < 0) { *total = *avail = -1; return -1; }
    a->last_total = *total = t;
    a->last_avail = *avail = v;
    return 0;
}

/* ------------------------------------------------------------------ lifetime */
struct bbf_adm *bbf_adm__new(void) {
    struct bbf_adm *a = (struct bbf_adm *)calloc(1, sizeof *a);
    if (!a) return NULL;
    if (!(a->mu = bbf_mutex_new())) { free(a); return NULL; }
    a->refs = 1;
    a->baseline = -1;
    a->last_total = a->last_avail = -1;
    return a;
}
/* drops one reference; called WITHOUT a->mu */
static void adm_unref(struct bbf_adm *a) {
    int last;
    bbf_mutex_lock(a->mu);
    last = --a->refs == 0;
    bbf_mutex_unlock(a->mu);
    if (last) { bbf_mutex_free(a->mu); free(a); }
}
void bbf_adm__host_gone(struct bbf_adm *a) {
    int i, n = 0;
    if (!a) return;
    bbf_mutex_lock(a->mu);
    a->gone = 1;
    for (i = 0; i < ADM_MAX_RETAINED; i++) if (a->ret[i].used) { a->ret[i].used = 0; n++; }
    bbf_mutex_unlock(a->mu);
    if (n) bbf_log(BBF_LOG_INFO, "admission", "host shutdown: %d retained session account(s) ended", n);
    adm_unref(a);
}

/* ------------------------------------------------------------------ helpers (a->mu held) */
static adm_slot *slot_of(struct bbf_adm *a, const char *id, int create) {
    int i;
    for (i = 0; i < a->nslots; i++) if (!strcmp(a->slots[i].id, id)) return &a->slots[i];
    if (!create || a->nslots >= ADM_MAX_SLOTS) return NULL;
    memset(&a->slots[a->nslots], 0, sizeof a->slots[0]);
    bbf_strlcpy(a->slots[a->nslots].id, id, sizeof a->slots[0].id);
    return &a->slots[a->nslots++];
}
static adm_ret *ret_of(struct bbf_adm *a, const char *mod, const char *key) {
    int i;
    if (!mod || !key || !*mod || !*key) return NULL;
    for (i = 0; i < ADM_MAX_RETAINED; i++)
        if (a->ret[i].used && !strcmp(a->ret[i].mod, mod) && !strcmp(a->ret[i].key, key)) return &a->ret[i];
    return NULL;
}
static int same_key(const bbf_adm_ticket *x, const bbf_adm_ticket *y) {
    return x->rmod[0] && x->rkey[0] && !strcmp(x->rmod, y->rmod) && !strcmp(x->rkey, y->rkey);
}
/* in-flight heavy MiB: unkeyed tickets add up; tickets of one session key count once, at their largest eff */
static int64_t inflight_locked(struct bbf_adm *a, int *nheavy) {
    bbf_adm_ticket *t, *u;
    int64_t sum = 0;
    int n = 0;
    for (t = a->live; t; t = t->next) {
        int64_t mx;
        int first = 1;
        if (!t->heavy) continue;
        n++;
        if (!t->rkey[0]) { sum += t->eff; continue; }
        for (u = a->live; u != t; u = u->next) if (u->heavy && same_key(u, t)) { first = 0; break; }
        if (!first) continue;                     /* its key group was counted at its first member */
        mx = t->eff;
        for (u = t->next; u; u = u->next) if (u->heavy && same_key(u, t) && u->eff > mx) mx = u->eff;
        sum += mx;
    }
    if (nheavy) *nheavy = n;
    return sum;
}
static int64_t realised_of(const struct bbf_adm *a, int64_t inflight, int64_t avail) {
    int64_t r;
    if (inflight <= 0 || a->baseline < 0 || avail < 0) return 0;
    r = a->baseline - avail;
    return r < 0 ? 0 : r > inflight ? inflight : r;
}
static void unlink_locked(struct bbf_adm *a, bbf_adm_ticket *t) {
    int64_t before, after;
    int nh;
    before = inflight_locked(a, NULL);
    if (t->prev) t->prev->next = t->next; else if (a->live == t) a->live = t->next;
    if (t->next) t->next->prev = t->prev;
    t->next = t->prev = NULL;
    after = inflight_locked(a, &nh);
    /* a departing reservation lowers the epoch baseline by its full share: what it realised is no longer attributed to
     * the reservations that remain (conservative whether its memory was freed or stays retained) */
    if (a->baseline >= 0 && before > after) a->baseline -= before - after;
    if (nh == 0) a->baseline = -1;   /* epoch over */
}

/* ------------------------------------------------------------------ RA-2 slots (job hooks, pool mutex held) */
static int hook_try_start(void *user) {
    bbf_adm_ticket *t = (bbf_adm_ticket *)user;
    struct bbf_adm *a = t->a;
    int i, ok = 1;
    bbf_mutex_lock(a->mu);
    for (i = 0; i < t->nmods && ok; i++) {
        adm_slot *s = slot_of(a, t->mods[i], 1);
        if (s && s->limit > 0 && s->running >= s->limit) ok = 0;
    }
    if (ok)
        for (i = 0; i < t->nmods; i++) { adm_slot *s = slot_of(a, t->mods[i], 1); if (s) s->running++; }
    bbf_mutex_unlock(a->mu);
    return ok;
}
static void ticket_finish(bbf_adm_ticket *t, int result, int started) {
    struct bbf_adm *a = t->a;
    int i;
    bbf_mutex_lock(a->mu);
    if (started)
        for (i = 0; i < t->nmods; i++) { adm_slot *s = slot_of(a, t->mods[i], 0); if (s && s->running > 0) s->running--; }
    unlink_locked(a, t);
    if (result == BBF_OK && t->heavy && t->rmod[0] && t->rkey[0] && !a->gone) {
        /* the work leaves a resident session behind: completion is NOT "all released" */
        adm_ret *r = ret_of(a, t->rmod, t->rkey);
        for (i = 0; !r && i < ADM_MAX_RETAINED; i++)
            if (!a->ret[i].used) {
                r = &a->ret[i];
                memset(r, 0, sizeof *r);
                r->used = 1;
                bbf_strlcpy(r->mod, t->rmod, sizeof r->mod);
                bbf_strlcpy(r->key, t->rkey, sizeof r->key);
            }
        if (r) {
            if (t->est > r->mib) r->mib = t->est;
            bbf_strlcpy(r->klass, t->klass, sizeof r->klass);
        } else bbf_log(BBF_LOG_WARN, "admission", "retained session table full: %s/%s not accounted", t->rmod, t->rkey);
    }
    bbf_mutex_unlock(a->mu);
    free(t);
    adm_unref(a);
}
static void hook_on_done(void *user, int result, int started) { ticket_finish((bbf_adm_ticket *)user, result, started); }

void bbf_adm__ticket_hooks(bbf_adm_ticket *t, void *hooks_out) {
    bbf_job_hooks *hk = (bbf_job_hooks *)hooks_out;
    memset(hk, 0, sizeof *hk);
    hk->try_start = hook_try_start;
    hk->on_done = hook_on_done;
    hk->user = t;
}
const char *bbf_adm__ticket_module(const bbf_adm_ticket *t) { return t ? t->mods[0] : NULL; }
void bbf_adm_ticket_drop(bbf_adm_ticket *t) { if (t) ticket_finish(t, BBF_CANCELLED, 0); }

/* ------------------------------------------------------------------ module facts from the host */
void bbf_adm__module_limit(struct bbf_adm *a, const char *module_id, int limit) {
    adm_slot *s;
    if (!a || !module_id) return;
    bbf_mutex_lock(a->mu);
    if ((s = slot_of(a, module_id, 1)) != NULL) s->limit = limit < 0 ? 0 : limit;
    bbf_mutex_unlock(a->mu);
}
void bbf_adm__module_unloaded(struct bbf_adm *a, const char *module_id) {
    int i, n = 0;
    int64_t mib = 0;
    if (!a || !module_id) return;
    bbf_mutex_lock(a->mu);
    for (i = 0; i < ADM_MAX_RETAINED; i++)
        if (a->ret[i].used && !strcmp(a->ret[i].mod, module_id)) { mib += a->ret[i].mib; a->ret[i].used = 0; n++; }
    bbf_mutex_unlock(a->mu);
    if (n) bbf_log(BBF_LOG_INFO, "admission", "%s unloaded: %d retained session account(s) ended (%lld MiB)", module_id, n, (long long)mib);
}

/* ------------------------------------------------------------------ tickets */
static bbf_adm_ticket *ticket_new(struct bbf_adm *a, const char *module_id) {
    bbf_adm_ticket *t = (bbf_adm_ticket *)calloc(1, sizeof *t);
    if (!t) return NULL;
    t->a = a;
    bbf_strlcpy(t->mods[0], module_id, sizeof t->mods[0]);
    t->nmods = 1;
    bbf_strlcpy(t->klass, "job", sizeof t->klass);
    return t;
}
static void link_locked(struct bbf_adm *a, bbf_adm_ticket *t) {
    t->prev = NULL;
    t->next = a->live;
    if (a->live) a->live->prev = t;
    a->live = t;
    a->refs++;
}
bbf_adm_ticket *bbf_adm__light_ticket(struct bbf_adm *a, const char *module_id, bbf_error *err) {
    bbf_adm_ticket *t;
    if (!a || !module_id) { bbf_err(err, BBF_E_ARG, "admission", "NULL admission or module"); return NULL; }
    if (!(t = ticket_new(a, module_id))) { bbf_err(err, BBF_E_INTERNAL, "admission", "out of memory"); return NULL; }
    bbf_mutex_lock(a->mu);
    if (a->gone) { bbf_mutex_unlock(a->mu); free(t); bbf_err(err, BBF_E_STATE, "admission", "host is shutting down"); return NULL; }
    link_locked(a, t);
    bbf_mutex_unlock(a->mu);
    return t;
}

int bbf_adm_reserve(bbf_host *h, const char *module_id, const bbf_adm_request *rq, bbf_adm_ticket **out, int *reason,
                    bbf_error *err) {
    struct bbf_adm *a;
    bbf_adm_ticket *t, *u;
    int i, st = BBF_OK, why = BBF_ADM_ADMITTED;
    int64_t total = -1, avail = -1, inflight = 0, realised = 0, pending = 0, need = 0;
    char msg[400] = "";
    if (out) *out = NULL;
    if (reason) *reason = BBF_ADM_ADMITTED;
    if (!h || !module_id || !*module_id || strlen(module_id) >= 64 || !rq || !out)
        return bbf_err(err, BBF_E_ARG, "admission", "NULL host, module, request or out");
    if (rq->abi != 1 || rq->size < (uint32_t)sizeof *rq) return bbf_err(err, BBF_E_ARG, "admission", "bbf_adm_request abi/size mismatch");
    if (rq->mem_mib < 0) return bbf_err(err, BBF_E_ARG, "admission", "negative estimate");
    if ((rq->retain_module && !rq->retain_key) || (!rq->retain_module && rq->retain_key))
        return bbf_err(err, BBF_E_ARG, "admission", "retain_module and retain_key go together");
    if (!(a = h->adm)) return bbf_err(err, BBF_E_STATE, "admission", "host has no admission state");
    if (!(t = ticket_new(a, module_id))) return bbf_err(err, BBF_E_INTERNAL, "admission", "out of memory");
    for (i = 0; i < BBF_ADM_MAX_ALSO && rq->also_modules[i]; i++) {
        int k, dup = 0;
        if (strlen(rq->also_modules[i]) >= 64) { free(t); return bbf_err(err, BBF_E_ARG, "admission", "module id too long"); }
        for (k = 0; k < t->nmods; k++) if (!strcmp(t->mods[k], rq->also_modules[i])) dup = 1;
        if (!dup) bbf_strlcpy(t->mods[t->nmods++], rq->also_modules[i], sizeof t->mods[0]);
    }
    if (rq->klass) bbf_strlcpy(t->klass, rq->klass, sizeof t->klass);
    if (rq->retain_module) { bbf_strlcpy(t->rmod, rq->retain_module, sizeof t->rmod); bbf_strlcpy(t->rkey, rq->retain_key, sizeof t->rkey); }
    t->est = rq->mem_mib;
    t->heavy = rq->mem_mib > 0;
    t->uses_gpu = rq->uses_gpu != 0;

    bbf_mutex_lock(a->mu);   /* ---- atomic: probe + decision + reservation */
    if (a->gone) { st = BBF_E_STATE; why = BBF_ADM_REFUSED_STATE; snprintf(msg, sizeof msg, "host is shutting down"); }
    else if (t->heavy) {
        adm_ret *r = ret_of(a, t->rmod, t->rkey);
        int64_t key_max = 0;
        t->eff = t->est - (r ? r->mib : 0);
        if (t->eff < 0) t->eff = 0;
        for (u = a->live; u; u = u->next) if (u->heavy && same_key(u, t) && u->eff > key_max) key_max = u->eff;
        need = t->rkey[0] ? (t->eff > key_max ? t->eff - key_max : 0) : t->eff;
        inflight = inflight_locked(a, NULL);
        if (probe_locked(a, &total, &avail) != 0) {
            st = BBF_E_UNAVAILABLE; why = BBF_ADM_REFUSED_MEMORY_UNKNOWN; a->refused_unknown++;
            snprintf(msg, sizeof msg, "%s for %s refused: OS memory figures are unavailable (fail closed)", t->klass, module_id);
        } else {
            realised = realised_of(a, inflight, avail);
            pending = inflight - realised;
            if (avail - pending < need) {
                st = BBF_E_BUSY; why = BBF_ADM_REFUSED_MEMORY; a->refused_memory++;
                snprintf(msg, sizeof msg, "insufficient memory for %s on %s: needs %lld MiB, OS available %lld MiB of %lld, "
                         "pending reservations %lld MiB (in flight %lld, realised %lld)", t->klass, module_id, (long long)need,
                         (long long)avail, (long long)total, (long long)pending, (long long)inflight, (long long)realised);
            } else if (a->baseline < 0) a->baseline = avail;   /* first heavy reservation of a new epoch */
        }
    }
    if (st == BBF_OK) { link_locked(a, t); a->admitted++; }
    bbf_mutex_unlock(a->mu);

    if (st != BBF_OK) {
        free(t);
        if (reason) *reason = why;
        bbf_log(BBF_LOG_WARN, "admission", "%s", msg);
        if (rq->refusal_title && h->jobs && why != BBF_ADM_REFUSED_STATE)
            bbf_jobs__record_refused(h->jobs, module_id, rq->refusal_title,
                                     why == BBF_ADM_REFUSED_MEMORY ? "adm.refused.memory" : "adm.refused.unknown", st);
        return bbf_err(err, st, "admission", "%s", msg);
    }
    if (t->heavy)
        bbf_log(BBF_LOG_INFO, "admission", "admitted %s for %s: %lld MiB (needs %lld; OS available %lld, pending %lld)%s",
                t->klass, module_id, (long long)t->est, (long long)need, (long long)avail, (long long)pending, t->uses_gpu ? " [gpu]" : "");
    *out = t;
    bbf_err_clear(err);
    return BBF_OK;
}

int bbf_adm_retain_release(bbf_host *h, const char *module_id, const char *retain_key) {
    adm_ret *r;
    if (!h || !h->adm || !module_id || !retain_key) return BBF_E_ARG;
    bbf_mutex_lock(h->adm->mu);
    r = ret_of(h->adm, module_id, retain_key);
    if (r) r->used = 0;
    bbf_mutex_unlock(h->adm->mu);
    return r ? BBF_OK : BBF_E_NOT_FOUND;
}

int bbf_adm_retained_mib(bbf_host *h, const char *module_id, const char *retain_key, int64_t *mib) {
    adm_ret *r;
    if (mib) *mib = 0;
    if (!h || !h->adm || !module_id || !retain_key) return BBF_E_ARG;
    bbf_mutex_lock(h->adm->mu);
    r = ret_of(h->adm, module_id, retain_key);
    if (r && mib) *mib = r->mib;
    bbf_mutex_unlock(h->adm->mu);
    return r ? BBF_OK : BBF_E_NOT_FOUND;
}

int bbf_adm_stats_get(bbf_host *h, int probe, bbf_adm_stats *out) {
    struct bbf_adm *a;
    bbf_adm_ticket *t;
    int i, nh = 0;
    if (!h || !h->adm || !out) return BBF_E_ARG;
    if (out->abi != 1 || out->size < (uint32_t)sizeof *out) return BBF_E_INCOMPATIBLE;
    a = h->adm;
    memset((char *)out + 2 * sizeof(uint32_t), 0, sizeof *out - 2 * sizeof(uint32_t));
    bbf_mutex_lock(a->mu);
    if (probe) { int64_t tt, aa; probe_locked(a, &tt, &aa); }
    out->os_total_mib = a->last_total;
    out->os_available_mib = a->last_avail;
    out->inflight_mib = inflight_locked(a, &nh);
    out->heavy_tickets = nh;
    for (t = a->live; t; t = t->next) out->inflight_tickets++;
    out->realised_mib = realised_of(a, out->inflight_mib, a->last_avail);
    out->pending_mib = out->inflight_mib - out->realised_mib;
    for (i = 0; i < ADM_MAX_RETAINED; i++) if (a->ret[i].used) { out->retained_sessions++; out->retained_mib += a->ret[i].mib; }
    out->admitted = a->admitted;
    out->refused_memory = a->refused_memory;
    out->refused_unknown = a->refused_unknown;
    out->probes = a->probes;
    bbf_mutex_unlock(a->mu);
    return BBF_OK;
}

int bbf_adm_module_slots(bbf_host *h, const char *module_id, int *running, int *limit) {
    adm_slot *s;
    if (running) *running = 0;
    if (limit) *limit = 0;
    if (!h || !h->adm || !module_id) return BBF_E_ARG;
    bbf_mutex_lock(h->adm->mu);
    s = slot_of(h->adm, module_id, 0);
    if (s) { if (running) *running = s->running; if (limit) *limit = s->limit; }
    bbf_mutex_unlock(h->adm->mu);
    return BBF_OK;
}

int bbf_adm__set_module_limit(bbf_host *h, const char *module_id, int limit) {
    if (!h || !h->adm || !module_id) return BBF_E_ARG;
    bbf_adm__module_limit(h->adm, module_id, limit);
    return BBF_OK;
}

/* diagnostics fragment for bbf_host_diag_json (no probe: the last figure) */
int bbf_adm__diag(bbf_host *h, char *out, size_t cap);
int bbf_adm__diag(bbf_host *h, char *out, size_t cap) {
    bbf_adm_stats s;
    memset(&s, 0, sizeof s);
    s.abi = 1; s.size = (uint32_t)sizeof s;
    if (!out || !cap) return BBF_E_ARG;
    if (bbf_adm_stats_get(h, 0, &s) != BBF_OK) { snprintf(out, cap, "null"); return BBF_OK; }
    snprintf(out, cap, "{\"inflight_mib\":%lld,\"pending_mib\":%lld,\"retained_mib\":%lld,\"retained_sessions\":%d,"
             "\"heavy_tickets\":%d,\"os_available_mib\":%lld,\"admitted\":%llu,\"refused_memory\":%llu,\"refused_unknown\":%llu}",
             (long long)s.inflight_mib, (long long)s.pending_mib, (long long)s.retained_mib, s.retained_sessions, s.heavy_tickets,
             (long long)s.os_available_mib, (unsigned long long)s.admitted, (unsigned long long)s.refused_memory,
             (unsigned long long)s.refused_unknown);
    return BBF_OK;
}
