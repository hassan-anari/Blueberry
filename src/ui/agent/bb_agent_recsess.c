/* Agent recovery session (owner: L-AGENT-UI, PH04-AG-DRAFT-PERSIST-I02). See bb_agent_recsess.h. */
#include "bb_agent_recsess.h"
#include "bbf/bbf_crypto.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct accst {
    char acc[40];
    int loaded;                /* this session owns the account and has read its file once */
    int init;                  /* I03 B-3: the model holds this account's restored state (read once, ever): a file
                                * replaced afterwards is never imported into it again */
    int pending;               /* a write of this account failed: retried by bb_agrs_check */
    bb_agrs_reason reason;
    char saved_sha[65];        /* SHA-256 of the export last written ("" = write on the next check) */
} accst;

struct bb_agrs {
    bb_agent *m;
    char dir[1024];
    bb_agrec_protector prot;
    int have_prot;
    bb_agrec *store;           /* NULL: could not be opened (reason in open_reason) */
    bb_agrs_reason open_reason;
    int loading;               /* an import is running: its own changes are not written back */
    accst *a;
    int na, cap;
    bb_agrec_status last_status;
    int last_import_rc;
    bb_ag_recovery_stats last_stats;
};

static accst *acc_get(bb_agrs *s, const char *acc) {
    int i;
    for (i = 0; i < s->na; i++) if (!strcmp(s->a[i].acc, acc)) return &s->a[i];
    if (s->na == s->cap) {
        int nc = s->cap ? s->cap * 2 : 8;
        accst *n = (accst *)realloc(s->a, (size_t)nc * sizeof *n);
        if (!n) return NULL;
        s->a = n;
        s->cap = nc;
    }
    memset(&s->a[s->na], 0, sizeof s->a[0]);
    snprintf(s->a[s->na].acc, sizeof s->a[0].acc, "%s", acc);
    s->a[s->na].reason = BB_AGRS_UNWRITABLE;
    return &s->a[s->na++];
}

static void open_store(bb_agrs *s) {
    bbf_error e;
    if (s->store) return;
    memset(&e, 0, sizeof e);
    s->store = bb_agrec_open(s->dir, s->have_prot ? &s->prot : NULL, &e);
    if (!s->store) s->open_reason = e.code == BBF_E_UNSUPPORTED ? BB_AGRS_NO_PROTECTION : BB_AGRS_UNWRITABLE;
}

static bb_agrs_reason reason_of_write(int rc) {
    if (rc == BBF_E_INCOMPATIBLE) return BB_AGRS_NEWER;
    if (rc == BBF_E_CONFLICT) return BB_AGRS_CHANGED;
    if (rc == BBF_E_BUSY) return BB_AGRS_BUSY;
    return BB_AGRS_WRITE_FAILED;
}

/* writes acc's state when it changed since the last write. Only an owned, read account is ever written. */
static int save_acc(bb_agrs *s, const char *acc) {
    accst *st;
    char *j, sha[65];
    size_t n = 0;
    int rc;
    if (!acc || !acc[0]) return BBF_OK;   /* no account: nothing is kept, nothing can be submitted */
    st = acc_get(s, acc);
    if (!st) return BBF_E_INTERNAL;
    if (!st->loaded || !s->store) return BBF_E_UNAVAILABLE;
    j = bb_agent_recovery_export(s->m, acc, &n);
    if (!j) { st->pending = 1; st->reason = BB_AGRS_WRITE_FAILED; return BBF_E_INTERNAL; }
    bbf_sha256_hex(j, n, sha);
    if (st->saved_sha[0] && !strcmp(sha, st->saved_sha)) { memset(j, 0, n); free(j); return BBF_OK; }
    rc = bb_agrec_save(s->store, acc, j, n);
    memset(j, 0, n);
    free(j);
    if (rc == BBF_OK) {
        memcpy(st->saved_sha, sha, sizeof sha);
        st->pending = 0;
        st->reason = BB_AGRS_OK;
        return BBF_OK;
    }
    st->saved_sha[0] = 0;
    st->pending = 1;
    st->reason = reason_of_write(rc);
    if (st->reason == BB_AGRS_NEWER || st->reason == BB_AGRS_CHANGED) st->loaded = 0;   /* never written again until re-read */
    return rc;
}

/* makes acc available: open the store, take ownership, read the file once into the model (only for the current
 * account: the model restores into its current account only), then write the merged state */
static void activate(bb_agrs *s, const char *acc) {
    accst *st;
    char *j = NULL;
    size_t n = 0;
    int rc;
    if (!acc || !acc[0] || strcmp(acc, bb_agent_account(s->m))) return;
    st = acc_get(s, acc);
    if (!st || st->loaded) return;
    open_store(s);
    if (!s->store) { st->reason = s->open_reason; return; }
    rc = bb_agrec_acquire(s->store, acc);
    if (rc != BBF_OK) { st->reason = rc == BBF_E_BUSY ? BB_AGRS_BUSY : BB_AGRS_UNWRITABLE; return; }
    s->last_status = BB_AGREC_NONE;
    s->last_import_rc = BBF_OK;
    memset(&s->last_stats, 0, sizeof s->last_stats);
    rc = bb_agrec_load(s->store, acc, &j, &n, &s->last_status);
    s->last_import_rc = rc;
    if (rc == BBF_E_INCOMPATIBLE) { st->reason = BB_AGRS_NEWER; return; }   /* left untouched, never overwritten */
    if (rc != BBF_OK && rc != BBF_E_NOT_FOUND && rc != BBF_E_VERIFY) { st->reason = BB_AGRS_UNWRITABLE; return; }
    if (rc == BBF_OK && j) {
        s->loading = 1;
        s->last_import_rc = bb_agent_recovery_import(s->m, acc, j, n, &s->last_stats);   /* only into acc; nothing is sent */
        s->loading = 0;
        if (s->last_import_rc == BBF_E_FORMAT || s->last_import_rc == BBF_E_FORBIDDEN) {   /* verified, but not acc's v1 state */
            bb_agrec_set_aside(s->store, acc);
            s->last_status = BB_AGREC_CORRUPT;
        }
    }
    if (j) { memset(j, 0, n); free(j); }
    st->loaded = 1;
    st->init = 1;
    st->saved_sha[0] = 0;
    st->reason = BB_AGRS_OK;   /* saved_sha "": the next check or write-ahead writes the restored state, including
                                * anything this session held in memory before it owned the account */
}

static int hook(void *u, int urgent) {
    bb_agrs *s = (bb_agrs *)u;
    (void)urgent;   /* every hook call is written at once: they happen at user actions, never per frame */
    if (!s || s->loading) return BBF_OK;
    return save_acc(s, bb_agent_account(s->m));
}

bb_agrs *bb_agrs_new(bb_agent *m, const char *dir, const bb_agrec_protector *protector) {
    bb_agrs *s;
    if (!m || !dir || !dir[0]) return NULL;
    s = (bb_agrs *)calloc(1, sizeof *s);
    if (!s) return NULL;
    s->m = m;
    snprintf(s->dir, sizeof s->dir, "%s", dir);
    if (protector) { s->prot = *protector; s->have_prot = 1; }
    bb_agent_set_durable_fn(m, hook, s);   /* from here on, a write-ahead that is not durable stops its submission */
    activate(s, bb_agent_account(m));
    return s;
}

static void release(bb_agrs *s) {
    bb_agent_set_durable_fn(s->m, NULL, NULL);
    bb_agrec_close(s->store);
    free(s->a);
    free(s);
}
void bb_agrs_free(bb_agrs *s) {
    int i;
    if (!s) return;
    save_acc(s, bb_agent_account(s->m));
    for (i = 0; i < s->na; i++) if (s->a[i].pending) save_acc(s, s->a[i].acc);
    release(s);
}
void bb_agrs_abandon(bb_agrs *s) {
    if (s) release(s);
}

void bb_agrs_account_changed(bb_agrs *s, const char *old_account) {
    if (!s) return;
    if (old_account && old_account[0] && strcmp(old_account, bb_agent_account(s->m))) save_acc(s, old_account);
    activate(s, bb_agent_account(s->m));
}

int bb_agrs_check(bb_agrs *s) {
    int i, rc;
    if (!s) return BBF_OK;
    rc = save_acc(s, bb_agent_account(s->m));
    for (i = 0; i < s->na; i++)
        if (s->a[i].pending && s->a[i].loaded && strcmp(s->a[i].acc, bb_agent_account(s->m))) save_acc(s, s->a[i].acc);
    return rc;
}
int bb_agrs_save_now(bb_agrs *s) {
    return s ? save_acc(s, bb_agent_account(s->m)) : BBF_E_ARG;
}
int bb_agrs_retry(bb_agrs *s) {
    const char *acc;
    accst *st;
    if (!s) return BBF_E_ARG;
    acc = bb_agent_account(s->m);
    if (!acc[0]) return BBF_OK;
    st = acc_get(s, acc);
    if (!st) return BBF_E_INTERNAL;
    if (!st->loaded) {
        if (st->init && s->store && bb_agrec_owns(s->store, acc)) {
            /* I03 B-3: this session already holds the account's authoritative state (a dismissed record stays
             * dismissed, a sent draft stays consumed). A file that changed outside the protocol, or a newer file that
             * was later replaced by a supported copy, is only inspected, never imported: a supported file is set aside
             * (renamed beside itself, never deleted) and the owner's state is written; a newer file still present is
             * left byte-identical. If setting aside or writing fails, recovery stays unavailable (save refuses while
             * any file other than the owner's revision is there) and submissions stay blocked. */
            char *j = NULL;
            size_t n = 0;
            bb_agrec_status z = BB_AGREC_NONE;
            int rc = bb_agrec_load(s->store, acc, &j, &n, &z);   /* inspection only: the content is discarded */
            if (j) { memset(j, 0, n); free(j); }
            if (rc == BBF_E_INCOMPATIBLE) { st->reason = BB_AGRS_NEWER; return BBF_E_UNAVAILABLE; }
            if (rc == BBF_OK && bb_agrec_set_aside(s->store, acc) != BBF_OK) { st->reason = BB_AGRS_CHANGED; return BBF_E_UNAVAILABLE; }
            if (rc != BBF_OK && rc != BBF_E_NOT_FOUND && rc != BBF_E_VERIFY) { st->reason = BB_AGRS_UNWRITABLE; return BBF_E_UNAVAILABLE; }
            st->loaded = 1;   /* the file is gone (set aside or absent): the owner's state is written below */
        } else if (st->reason == BB_AGRS_NEWER && s->store && bb_agrec_owns(s->store, acc)) {
            /* never restored in this session (a newer file was there at the first read): the newer file may have
             * been removed or replaced by the user; this is the session's first read of the account (initial load) */
            char *j = NULL;
            size_t n = 0;
            int rc = bb_agrec_load(s->store, acc, &j, &n, &s->last_status);
            if (rc == BBF_OK && j) {
                s->loading = 1;
                bb_agent_recovery_import(s->m, acc, j, n, &s->last_stats);
                s->loading = 0;
            }
            if (j) { memset(j, 0, n); free(j); }
            if (rc == BBF_OK || rc == BBF_E_NOT_FOUND || rc == BBF_E_VERIFY) { st->loaded = 1; st->init = 1; st->saved_sha[0] = 0; }
        } else {
            activate(s, acc);   /* never owned here: acquire and read once (initial load, ownership hand-over) */
        }
        if (!st->loaded) return BBF_E_UNAVAILABLE;
    }
    st->saved_sha[0] = 0;
    return save_acc(s, acc);
}

bb_agrs_reason bb_agrs_reason_now(const bb_agrs *s) {
    const char *acc;
    int i;
    if (!s) return BB_AGRS_UNWRITABLE;
    acc = bb_agent_account(s->m);
    if (!acc[0]) return BB_AGRS_NO_ACCOUNT;
    for (i = 0; i < s->na; i++) if (!strcmp(s->a[i].acc, acc)) return s->a[i].loaded && !s->a[i].pending ? BB_AGRS_OK : s->a[i].reason;
    return s->store ? BB_AGRS_UNWRITABLE : s->open_reason;
}
int bb_agrs_available(const bb_agrs *s) {
    bb_agrs_reason r = bb_agrs_reason_now(s);
    return r == BB_AGRS_OK || r == BB_AGRS_NO_ACCOUNT;
}
bb_agrec_status bb_agrs_last_status(const bb_agrs *s) { return s ? s->last_status : BB_AGREC_NONE; }
int bb_agrs_last_import_rc(const bb_agrs *s) { return s ? s->last_import_rc : BBF_E_ARG; }
const bb_ag_recovery_stats *bb_agrs_last_stats(const bb_agrs *s) { return s ? &s->last_stats : NULL; }
bb_agrec *bb_agrs_store(bb_agrs *s) { return s ? s->store : NULL; }
