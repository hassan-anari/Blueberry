/* Shared heavy-job resource admission (BB-CORE-RA01/RA02: RA-1 + RA-2). Owner: A-CORE. Interface and accounting
 * model: bbf_admission.h; rationale and estimates: docs/development/product/bb-core-ra01/ADMISSION_MODEL.md.
 *
 * RA02 accounting (conservative): every heavy reservation counts IN FULL from reserve until its job is DONE (or the
 * ticket is dropped). A drop of the OS figure is never credited to Blueberry work - nothing here can tell our
 * allocation from another process's - and no two in-flight reservations are merged, whatever their session key.
 * A completed job that leaves a session behind becomes a retained account (one per module + session key, its
 * resident estimate): resident memory is already inside the OS figure, so it is accounted but not subtracted again.
 *
 * State lives in one reference-counted object per host (the host holds one reference, every live ticket and every
 * retained account one), so a job that finishes after bbf_host_free (the app frees the host before it joins the pool)
 * still releases into valid memory. Every record is allocated when its ticket is created; finishing a job or
 * converting it to a retained account never allocates, so accounting cannot be lost to a full table.
 * Lock order: host mutex -> pool mutex -> adm->mu; nothing here calls the pool, the host or a listener while holding
 * adm->mu (the Job Center refusal row and lifecycle notifications run after unlocking). */
#include "bbf_admission.h"
#include "bbf_host_internal.h"
#include "bbf_jobs_internal.h"
#include "../platform/bbf_platform_internal.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ADM_NMOD (1 + BBF_ADM_MAX_ALSO)

typedef struct adm_slot { struct adm_slot *next; char id[64]; int limit, running; } adm_slot;

enum { T_RESERVED = 1, T_BOUND = 2, T_RETAINED = 3 };

/* one record: a reservation (RESERVED until submitted, BOUND to a job until DONE) that may become a retained account */
struct bbf_adm_ticket {
    struct bbf_adm *a;
    bbf_adm_ticket *next, *prev;          /* adm->live (RESERVED/BOUND) or adm->kept (RETAINED) */
    uint64_t id;                          /* reservation id (never reused); a retained account keeps the id of the
                                           * ticket that last converted into it */
    int state;
    char mods[ADM_NMOD][64];
    adm_slot *slot[ADM_NMOD];             /* resolved at creation: claiming/returning a slot never allocates */
    int nmods;
    char klass[32], rmod[64], rkey[64];
    int64_t est;                          /* peak transient estimate while in flight */
    int64_t keep;                         /* resident session estimate once retained */
    int uses_gpu;
    int heavy;
    int no_retain;                        /* the owner released the session before DONE: DONE must not retain */
};

struct bbf_adm {
    bbf_mutex *mu;
    int refs;
    int gone;                             /* host freed: no new tickets */
    bbf_adm_ticket *live, *kept;
    adm_slot *slots;
    uint64_t next_id;
    int64_t last_total, last_avail;
    uint64_t admitted, refused_memory, refused_unknown, probes;
    void (*on_end)(void *user, const char *module_id, const char *retain_key, uint64_t reservation, int why);
    void *on_end_user;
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
    a->last_total = a->last_avail = -1;
    return a;
}
/* drops one reference; called WITHOUT a->mu */
static void adm_unref(struct bbf_adm *a) {
    int last;
    bbf_mutex_lock(a->mu);
    last = --a->refs == 0;
    bbf_mutex_unlock(a->mu);
    if (last) {
        while (a->slots) { adm_slot *s = a->slots; a->slots = s->next; free(s); }
        bbf_mutex_free(a->mu);
        free(a);
    }
}

/* ------------------------------------------------------------------ helpers (a->mu held) */
static adm_slot *slot_of(struct bbf_adm *a, const char *id, int create) {
    adm_slot *s;
    for (s = a->slots; s; s = s->next) if (!strcmp(s->id, id)) return s;
    if (!create || !(s = (adm_slot *)calloc(1, sizeof *s))) return NULL;
    bbf_strlcpy(s->id, id, sizeof s->id);
    s->next = a->slots;
    a->slots = s;
    return s;
}
static void list_add(bbf_adm_ticket **head, bbf_adm_ticket *t) {
    t->prev = NULL;
    t->next = *head;
    if (*head) (*head)->prev = t;
    *head = t;
}
static void list_del(bbf_adm_ticket **head, bbf_adm_ticket *t) {
    if (t->prev) t->prev->next = t->next; else if (*head == t) *head = t->next;
    if (t->next) t->next->prev = t->prev;
    t->next = t->prev = NULL;
}
static bbf_adm_ticket *kept_of(struct bbf_adm *a, const char *mod, const char *key) {
    bbf_adm_ticket *t;
    for (t = a->kept; t; t = t->next) if (!strcmp(t->rmod, mod) && !strcmp(t->rkey, key)) return t;
    return NULL;
}
/* in-flight heavy MiB: every heavy reservation, in full, no merging */
static int64_t inflight_locked(struct bbf_adm *a, int *nheavy) {
    bbf_adm_ticket *t;
    int64_t sum = 0;
    int n = 0;
    for (t = a->live; t; t = t->next) if (t->heavy) { sum += t->est; n++; }
    if (nheavy) *nheavy = n;
    return sum;
}

/* ------------------------------------------------------------------ RA-2 slots (job hooks, pool mutex held) */
static int hook_try_start(void *user) {
    bbf_adm_ticket *t = (bbf_adm_ticket *)user;
    struct bbf_adm *a = t->a;
    int i, ok = 1;
    bbf_mutex_lock(a->mu);
    for (i = 0; i < t->nmods && ok; i++) if (t->slot[i]->limit > 0 && t->slot[i]->running >= t->slot[i]->limit) ok = 0;
    if (ok) for (i = 0; i < t->nmods; i++) t->slot[i]->running++;
    bbf_mutex_unlock(a->mu);
    return ok;
}

/* DONE of a bound ticket, or drop of an unsubmitted one. Never allocates: the ticket itself becomes the retained
 * account, or is merged into the existing account of its (module, key) and freed. */
static void ticket_finish(bbf_adm_ticket *t, int result, int started) {
    struct bbf_adm *a = t->a;
    int i, keep = 0;
    bbf_mutex_lock(a->mu);
    if (started) for (i = 0; i < t->nmods; i++) if (t->slot[i]->running > 0) t->slot[i]->running--;
    list_del(&a->live, t);
    if (result == BBF_OK && t->heavy && t->rmod[0] && !t->no_retain && !a->gone) {
        /* the work left a resident session behind: completion is NOT "all released" */
        bbf_adm_ticket *k = kept_of(a, t->rmod, t->rkey);
        if (k) {   /* the same session (module + key) reused: one account, its latest reservation id */
            if (t->keep > k->keep) k->keep = t->keep;
            k->id = t->id;
            bbf_strlcpy(k->klass, t->klass, sizeof k->klass);
        } else {
            t->state = T_RETAINED;
            list_add(&a->kept, t);
            keep = 1;   /* the ticket's reference now belongs to the account */
        }
    }
    bbf_mutex_unlock(a->mu);
    if (!keep) { free(t); adm_unref(a); }
}
static void hook_on_done(void *user, int result, int started) { ticket_finish((bbf_adm_ticket *)user, result, started); }

void bbf_adm__ticket_hooks(bbf_adm_ticket *t, void *hooks_out) {
    bbf_job_hooks *hk = (bbf_job_hooks *)hooks_out;
    memset(hk, 0, sizeof *hk);
    hk->try_start = hook_try_start;
    hk->on_done = hook_on_done;
    hk->user = t;
    bbf_mutex_lock(t->a->mu);
    t->state = T_BOUND;
    bbf_mutex_unlock(t->a->mu);
}
const char *bbf_adm__ticket_module(const bbf_adm_ticket *t) { return t ? t->mods[0] : NULL; }
uint64_t bbf_adm_ticket_id(const bbf_adm_ticket *t) { return t ? t->id : 0; }
void bbf_adm_ticket_drop(bbf_adm_ticket *t) { if (t) ticket_finish(t, BBF_CANCELLED, 0); }

/* ------------------------------------------------------------------ retained accounts ending */
typedef struct adm_ended { char mod[64], key[64]; uint64_t id; } adm_ended;
/* unlinks retained accounts matching (mod or NULL, key or NULL, id or 0) into out (cap entries; returns count, the
 * rest stay for the next call). a->mu held. The records are freed by the caller after unlocking. */
static int take_kept_locked(struct bbf_adm *a, const char *mod, const char *key, uint64_t id, bbf_adm_ticket **out, int cap) {
    bbf_adm_ticket *t, *n;
    int k = 0;
    for (t = a->kept; t && k < cap; t = n) {
        n = t->next;
        if ((mod && strcmp(t->rmod, mod)) || (key && strcmp(t->rkey, key)) || (id && t->id != id)) continue;
        list_del(&a->kept, t);
        out[k++] = t;
    }
    return k;
}
static void end_accounts(struct bbf_adm *a, bbf_adm_ticket **v, int n, int why, int notify) {
    int i;
    adm_ended e[32];
    void (*fn)(void *, const char *, const char *, uint64_t, int);
    void *u;
    bbf_mutex_lock(a->mu);
    fn = a->on_end; u = a->on_end_user;
    bbf_mutex_unlock(a->mu);
    for (i = 0; i < n; i++) {
        bbf_strlcpy(e[i].mod, v[i]->rmod, sizeof e[i].mod);
        bbf_strlcpy(e[i].key, v[i]->rkey, sizeof e[i].key);
        e[i].id = v[i]->id;
        free(v[i]);
    }
    if (notify && fn) for (i = 0; i < n; i++) fn(u, e[i].mod, e[i].key, e[i].id, why);
    for (i = 0; i < n; i++) adm_unref(a);   /* last: the object may go away with the final account */
}

void bbf_adm__host_gone(struct bbf_adm *a) {
    bbf_adm_ticket *v[32];
    int n, total = 0;
    if (!a) return;
    bbf_mutex_lock(a->mu);
    a->gone = 1;
    a->on_end = NULL;   /* the host is gone: nobody to notify */
    bbf_mutex_unlock(a->mu);
    do {
        bbf_mutex_lock(a->mu);
        n = take_kept_locked(a, NULL, NULL, 0, v, 32);
        a->refs++;   /* keep a alive across end_accounts */
        bbf_mutex_unlock(a->mu);
        end_accounts(a, v, n, BBF_ADM_END_SHUTDOWN, 0);
        adm_unref(a);
        total += n;
    } while (n == 32);
    if (total) bbf_log(BBF_LOG_INFO, "admission", "host shutdown: %d retained session account(s) ended", total);
    adm_unref(a);
}

void bbf_adm__module_unloaded(struct bbf_adm *a, const char *module_id) {
    bbf_adm_ticket *v[32];
    int n, total = 0;
    if (!a || !module_id) return;
    do {
        bbf_mutex_lock(a->mu);
        n = take_kept_locked(a, module_id, NULL, 0, v, 32);
        a->refs++;
        bbf_mutex_unlock(a->mu);
        end_accounts(a, v, n, BBF_ADM_END_MODULE_UNLOADED, 1);   /* D-3: the owner learns its session is gone */
        adm_unref(a);
        total += n;
    } while (n == 32);
    if (total) bbf_log(BBF_LOG_INFO, "admission", "%s unloaded: %d retained session account(s) ended", module_id, total);
}

/* ------------------------------------------------------------------ module facts from the host */
void bbf_adm__module_limit(struct bbf_adm *a, const char *module_id, int limit) {
    adm_slot *s;
    if (!a || !module_id) return;
    bbf_mutex_lock(a->mu);
    if ((s = slot_of(a, module_id, 1)) != NULL) s->limit = limit < 0 ? 0 : limit;
    bbf_mutex_unlock(a->mu);
    if (!s) bbf_log(BBF_LOG_ERROR, "admission", "out of memory: %s limit not recorded", module_id);
}

/* ------------------------------------------------------------------ tickets */
static bbf_adm_ticket *ticket_new(const char *module_id) {
    bbf_adm_ticket *t = (bbf_adm_ticket *)calloc(1, sizeof *t);
    if (!t) return NULL;
    bbf_strlcpy(t->mods[0], module_id, sizeof t->mods[0]);
    t->nmods = 1;
    bbf_strlcpy(t->klass, "job", sizeof t->klass);
    return t;
}
/* resolves the slots (allocating missing ones) and links t; a->mu held. BBF_E_INTERNAL when a slot cannot be made. */
static int link_locked(struct bbf_adm *a, bbf_adm_ticket *t) {
    int i;
    for (i = 0; i < t->nmods; i++) if (!(t->slot[i] = slot_of(a, t->mods[i], 1))) return BBF_E_INTERNAL;
    t->a = a;
    t->id = ++a->next_id;
    t->state = T_RESERVED;
    list_add(&a->live, t);
    a->refs++;
    return BBF_OK;
}
bbf_adm_ticket *bbf_adm__light_ticket(struct bbf_adm *a, const char *module_id, bbf_error *err) {
    bbf_adm_ticket *t;
    int r;
    if (!a || !module_id) { bbf_err(err, BBF_E_ARG, "admission", "NULL admission or module"); return NULL; }
    if (!(t = ticket_new(module_id))) { bbf_err(err, BBF_E_INTERNAL, "admission", "out of memory"); return NULL; }
    bbf_mutex_lock(a->mu);
    r = a->gone ? BBF_E_STATE : link_locked(a, t);
    bbf_mutex_unlock(a->mu);
    if (r != BBF_OK) {
        free(t);
        bbf_err(err, r, "admission", r == BBF_E_STATE ? "host is shutting down" : "out of memory (running slot)");
        return NULL;
    }
    return t;
}

int bbf_adm_reserve(bbf_host *h, const char *module_id, const bbf_adm_request *rq, bbf_adm_ticket **out, int *reason,
                    bbf_error *err) {
    struct bbf_adm *a;
    bbf_adm_ticket *t;
    int i, st = BBF_OK, why = BBF_ADM_ADMITTED;
    int64_t total = -1, avail = -1, inflight = 0;
    char msg[400] = "";
    if (out) *out = NULL;
    if (reason) *reason = BBF_ADM_ADMITTED;
    if (!h || !module_id || !*module_id || strlen(module_id) >= 64 || !rq || !out)
        return bbf_err(err, BBF_E_ARG, "admission", "NULL host, module, request or out");
    if (rq->abi != 1 || rq->size < (uint32_t)sizeof *rq) return bbf_err(err, BBF_E_ARG, "admission", "bbf_adm_request abi/size mismatch");
    if (rq->mem_mib < 0 || rq->retain_mib < 0) return bbf_err(err, BBF_E_ARG, "admission", "negative estimate");
    if ((rq->retain_module && !rq->retain_key) || (!rq->retain_module && rq->retain_key) ||
        (rq->retain_module && (!*rq->retain_module || !*rq->retain_key || strlen(rq->retain_module) >= 64 || strlen(rq->retain_key) >= 64)))
        return bbf_err(err, BBF_E_ARG, "admission", "retain_module and retain_key go together (non-empty, < 64)");
    if (rq->retain_mib > rq->mem_mib) return bbf_err(err, BBF_E_ARG, "admission", "retained estimate exceeds the peak estimate");
    if (!(a = h->adm)) return bbf_err(err, BBF_E_STATE, "admission", "host has no admission state");
    if (!(t = ticket_new(module_id))) return bbf_err(err, BBF_E_INTERNAL, "admission", "out of memory");
    for (i = 0; i < BBF_ADM_MAX_ALSO && rq->also_modules[i]; i++) {
        int k, dup = 0;
        if (strlen(rq->also_modules[i]) >= 64) { free(t); return bbf_err(err, BBF_E_ARG, "admission", "module id too long"); }
        for (k = 0; k < t->nmods; k++) if (!strcmp(t->mods[k], rq->also_modules[i])) dup = 1;
        if (!dup) bbf_strlcpy(t->mods[t->nmods++], rq->also_modules[i], sizeof t->mods[0]);
    }
    if (rq->klass) bbf_strlcpy(t->klass, rq->klass, sizeof t->klass);
    if (rq->retain_module) { bbf_strlcpy(t->rmod, rq->retain_module, sizeof t->rmod); bbf_strlcpy(t->rkey, rq->retain_key, sizeof t->rkey); }
    t->est = rq->mem_mib;
    t->keep = rq->retain_mib > 0 ? rq->retain_mib : rq->mem_mib;   /* no separate resident figure: the peak (conservative) */
    t->heavy = rq->mem_mib > 0;
    t->uses_gpu = rq->uses_gpu != 0;

    bbf_mutex_lock(a->mu);   /* ---- atomic: probe + decision + reservation */
    if (a->gone) { st = BBF_E_STATE; why = BBF_ADM_REFUSED_STATE; snprintf(msg, sizeof msg, "host is shutting down"); }
    else if (t->heavy) {
        inflight = inflight_locked(a, NULL);
        if (probe_locked(a, &total, &avail) != 0) {
            st = BBF_E_UNAVAILABLE; why = BBF_ADM_REFUSED_MEMORY_UNKNOWN; a->refused_unknown++;
            snprintf(msg, sizeof msg, "%s for %s refused: OS memory figures are unavailable (fail closed)", t->klass, module_id);
        } else if (avail - inflight < t->est) {
            st = BBF_E_BUSY; why = BBF_ADM_REFUSED_MEMORY; a->refused_memory++;
            snprintf(msg, sizeof msg, "insufficient memory for %s on %s: needs %lld MiB, OS available %lld MiB of %lld, "
                     "reserved by admitted work still in flight %lld MiB (counted in full until it finishes)", t->klass,
                     module_id, (long long)t->est, (long long)avail, (long long)total, (long long)inflight);
        }
    }
    if (st == BBF_OK && (st = link_locked(a, t)) != BBF_OK) snprintf(msg, sizeof msg, "out of memory (running slot)");
    if (st == BBF_OK) a->admitted++;
    bbf_mutex_unlock(a->mu);

    if (st != BBF_OK) {
        free(t);
        if (reason) *reason = why;
        bbf_log(BBF_LOG_WARN, "admission", "%s", msg);
        if (rq->refusal_title && h->jobs && (why == BBF_ADM_REFUSED_MEMORY || why == BBF_ADM_REFUSED_MEMORY_UNKNOWN))
            bbf_jobs__record_refused(h->jobs, module_id, rq->refusal_title,
                                     why == BBF_ADM_REFUSED_MEMORY ? "adm.refused.memory" : "adm.refused.unknown", st);
        return bbf_err(err, st, "admission", "%s", msg);
    }
    if (t->heavy)
        bbf_log(BBF_LOG_INFO, "admission", "admitted %s for %s: %lld MiB (OS available %lld, in flight before %lld)%s",
                t->klass, module_id, (long long)t->est, (long long)avail, (long long)inflight, t->uses_gpu ? " [gpu]" : "");
    *out = t;
    bbf_err_clear(err);
    return BBF_OK;
}

int bbf_adm_release_id(bbf_host *h, uint64_t reservation) {
    struct bbf_adm *a;
    bbf_adm_ticket *t, *v[1];
    int n, r = BBF_E_NOT_FOUND;
    if (!h || !(a = h->adm) || !reservation) return BBF_E_ARG;
    bbf_mutex_lock(a->mu);
    for (t = a->live; t; t = t->next)
        if (t->id == reservation) {
            /* still in flight: whatever the job's result, DONE releases it and never turns it into a retained account
             * (the session it would have described is already gone) */
            if (t->no_retain) r = BBF_E_STATE; else { t->no_retain = 1; r = BBF_OK; }
            break;
        }
    n = r == BBF_E_NOT_FOUND ? take_kept_locked(a, NULL, NULL, reservation, v, 1) : 0;
    if (n) { r = BBF_OK; a->refs++; }
    bbf_mutex_unlock(a->mu);
    if (n) { end_accounts(a, v, n, BBF_ADM_END_RELEASED, 0); adm_unref(a); }
    return r;
}

int bbf_adm_retain_release(bbf_host *h, const char *module_id, const char *retain_key) {
    struct bbf_adm *a;
    bbf_adm_ticket *v[1];
    int n;
    if (!h || !(a = h->adm) || !module_id || !retain_key) return BBF_E_ARG;
    bbf_mutex_lock(a->mu);
    n = take_kept_locked(a, module_id, retain_key, 0, v, 1);   /* at most one account per (module, key) */
    if (n) a->refs++;
    bbf_mutex_unlock(a->mu);
    if (!n) return BBF_E_NOT_FOUND;
    end_accounts(a, v, n, BBF_ADM_END_RELEASED, 0);
    adm_unref(a);
    return BBF_OK;
}

int bbf_adm_reservation_state(bbf_host *h, uint64_t reservation) {
    struct bbf_adm *a;
    bbf_adm_ticket *t;
    int s = BBF_ADM_RES_ENDED;
    if (!h || !(a = h->adm) || !reservation) return BBF_E_ARG;
    bbf_mutex_lock(a->mu);
    for (t = a->live; t && s == BBF_ADM_RES_ENDED; t = t->next)
        if (t->id == reservation) s = t->state == T_BOUND ? BBF_ADM_RES_IN_FLIGHT : BBF_ADM_RES_RESERVED;
    for (t = a->kept; t && s == BBF_ADM_RES_ENDED; t = t->next) if (t->id == reservation) s = BBF_ADM_RES_RETAINED;
    bbf_mutex_unlock(a->mu);
    return s;
}

int bbf_adm_set_end_listener(bbf_host *h, void (*fn)(void *user, const char *module_id, const char *retain_key,
                                                     uint64_t reservation, int why), void *user) {
    if (!h || !h->adm) return BBF_E_ARG;
    bbf_mutex_lock(h->adm->mu);
    h->adm->on_end = fn;
    h->adm->on_end_user = fn ? user : NULL;
    bbf_mutex_unlock(h->adm->mu);
    return BBF_OK;
}

int bbf_adm_retained_mib(bbf_host *h, const char *module_id, const char *retain_key, int64_t *mib) {
    bbf_adm_ticket *k;
    if (mib) *mib = 0;
    if (!h || !h->adm || !module_id || !retain_key) return BBF_E_ARG;
    bbf_mutex_lock(h->adm->mu);
    k = kept_of(h->adm, module_id, retain_key);
    if (k && mib) *mib = k->keep;
    bbf_mutex_unlock(h->adm->mu);
    return k ? BBF_OK : BBF_E_NOT_FOUND;
}

int bbf_adm_stats_get(bbf_host *h, int probe, bbf_adm_stats *out) {
    struct bbf_adm *a;
    bbf_adm_ticket *t;
    int nh = 0;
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
    for (t = a->kept; t; t = t->next) { out->retained_sessions++; out->retained_mib += t->keep; }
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
int bbf_adm__diag(bbf_host *h, char *out, size_t cap) {
    bbf_adm_stats s;
    memset(&s, 0, sizeof s);
    s.abi = 1; s.size = (uint32_t)sizeof s;
    if (!out || !cap) return BBF_E_ARG;
    if (bbf_adm_stats_get(h, 0, &s) != BBF_OK) { snprintf(out, cap, "null"); return BBF_OK; }
    snprintf(out, cap, "{\"inflight_mib\":%lld,\"retained_mib\":%lld,\"retained_sessions\":%d,\"heavy_tickets\":%d,"
             "\"os_available_mib\":%lld,\"admitted\":%llu,\"refused_memory\":%llu,\"refused_unknown\":%llu}",
             (long long)s.inflight_mib, (long long)s.retained_mib, s.retained_sessions, s.heavy_tickets,
             (long long)s.os_available_mib, (unsigned long long)s.admitted, (unsigned long long)s.refused_memory,
             (unsigned long long)s.refused_unknown);
    return BBF_OK;
}
