/* N-12 (Phase 03): the single package-manager owner. Owner: D-PACKAGES.
 *
 * G3 finding N-12: the host trust gate (A's bbf_pkg_trust_gate adapter -> bbf_pkg_native_entry / bbf_pkg_active)
 * called the package manager outside the UI serialiser, so a gate call on the main thread could interleave with an
 * install/remove running in a host job. The contract said "one thread at a time" but nothing enforced it.
 * Now the package manager enforces it itself: every public entry point that takes a bbf_pkgmgr runs under that
 * manager's owner (one owner lock for the process, a per-manager owner token):
 *   - re-entrant on the owning thread (internal calls between public functions are free);
 *   - other threads WAIT for their turn (host jobs, UI jobs);
 *   - the MAIN thread NEVER waits: a contended call returns BBF_E_BUSY (bbf_pkg_active: 0, i.e. "not active", the
 *     predicate's fail-closed value; the gate's package_state maps it to NOT_INSTALLED until the job finishes and a
 *     native load is refused with BBF_E_BUSY, so the user can retry; nothing is half-read);
 *   - bbf_pkg_close takes ownership (waits), retires the handle under the lock and wakes every waiter, which then
 *     sees a dead handle (BBF_E_ARG) instead of touching freed memory.
 * The UI serialiser (B, src/ui/bb_services.c) keeps working unchanged: it orders UI calls among themselves, D's owner
 * orders everything (UI, gate, updater) per manager. Lock order is always UI mutex -> D owner -> storage, and D never
 * waits for the UI mutex, so no cycle exists. The updater's entry points that use the manager take the same owner. */
#include "pkg_internal.h"
#include <string.h>

#if defined(_MSC_VER)
#define PKG_TLS __declspec(thread)
#else
#define PKG_TLS __thread
#endif
static PKG_TLS char t_me;   /* its address is this thread's owner token */
static bbf_mutex *g_mu;
static bbf_cond *g_cv;

void pkg_owner_init(void) {   /* first bbf_pkg_open (owner thread, before any manager can be shared) */
    if (!g_mu) { g_mu = bbf_mutex_new(); g_cv = bbf_cond_new(); }
    pkg_leases_init();
}

/* wait_ms: 0 = never wait (BBF_E_BUSY), <0 = wait as long as it takes, >0 = wait at most that long (1.5.0 services) */
static int enter_mode(bbf_pkgmgr *pm, int wait_ms, bbf_error *err) {
    double until = wait_ms > 0 ? bbf_now() + wait_ms / 1000.0 : 0;
    if (!g_mu || !g_cv) return BBF_OK;   /* no manager was ever opened: nothing to serialise */
    bbf_mutex_lock(g_mu);
    for (;;) {
        if (!pkg_handle_live(pm)) { bbf_mutex_unlock(g_mu); return bbf_err(err, BBF_E_ARG, "pkg", "package manager closed"); }
        if (pm->own_tok == &t_me) { pm->own_depth++; bbf_mutex_unlock(g_mu); return BBF_OK; }
        if (!pm->own_tok) break;
        if (!wait_ms || (wait_ms > 0 && bbf_now() >= until)) {
            bbf_mutex_unlock(g_mu);
            return bbf_err(err, BBF_E_BUSY, "pkg", wait_ms ? "the package manager stayed busy beyond the caller's bound (retry)"
                                                         : "the package manager is busy with another operation (the main thread never waits; retry)");
        }
        bbf_cond_wait(g_cv, g_mu, wait_ms > 0 ? 50 : 1000);
    }
    pm->own_tok = &t_me;
    pm->own_depth = 1;
    bbf_mutex_unlock(g_mu);
    return BBF_OK;
}
int pkg_owner_enter(bbf_pkgmgr *pm, bbf_error *err) { return enter_mode(pm, bbf_thread_is_main() ? 0 : -1, err); }
int pkg_owner_enter_wait(bbf_pkgmgr *pm, bbf_error *err) { return enter_mode(pm, -1, err); }
/* 1.5.0 (CR-002 I01): leases from host services; the main thread never waits, other threads at most max_ms */
int pkg_owner_enter_bounded(bbf_pkgmgr *pm, int max_ms, bbf_error *err) {
    return enter_mode(pm, bbf_thread_is_main() ? 0 : (max_ms > 0 ? max_ms : 1), err);
}
void pkg_owner_leave(bbf_pkgmgr *pm) {
    if (!g_mu) return;
    bbf_mutex_lock(g_mu);
    if (pkg_handle_live(pm) && pm->own_tok == &t_me && --pm->own_depth <= 0) { pm->own_tok = NULL; pm->own_depth = 0; bbf_cond_broadcast(g_cv); }
    bbf_mutex_unlock(g_mu);
}
int pkg_owner_close(bbf_pkgmgr *pm) {
    bbf_error e;
    int r;
    /* N-12: waits for the current owner without a bound (-1). CR-002 I01 fix: c714f85 changed enter_mode's second
     * argument from a flag to a bound in ms and left the literal 1 here, so close waited at most 1 ms and could retire
     * and free a manager another thread still owned (W CI: test_pkg_native_pkgreg_fx 0xC0000005, intermittent).
     * Final I01 (lifetime review, CONTRACT_DELTA §12.15):
     *   - a close from the thread that currently OWNS the manager (i.e. from inside a package-manager call or callback
     *     on that thread) is refused: it would free the manager under the owner's own stack frames. Nothing is retired;
     *     the caller closes again after the call returned (logged contract violation, never a use-after-free);
     *   - a second, concurrent close of the same handle finds it retired and returns without touching it (the first
     *     close owns the free);
     *   - a close that waits longer than 5 s logs that it is waiting for the current owner (diagnosable, still
     *     unbounded: the owner is a bounded package operation, and the composition root cancels and joins jobs before
     *     closing, N-7). */
    if (g_mu) {
        int mine;
        bbf_mutex_lock(g_mu);
        mine = pkg_handle_live(pm) && pm->own_tok == &t_me;
        bbf_mutex_unlock(g_mu);
        if (mine) {
            bbf_log(BBF_LOG_ERROR, "pkg", "contract violation: bbf_pkg_close called by the thread that owns the package manager (re-entrant close refused, handle kept)");
            return BBF_E_STATE;
        }
    }
    if ((r = enter_mode(pm, bbf_thread_is_main() ? 5000 : -1, &e)) == BBF_E_BUSY) {
        bbf_log(BBF_LOG_WARN, "pkg", "bbf_pkg_close waits for the current package-manager owner (> 5 s)");
        r = enter_mode(pm, -1, &e);
    }
    if (r != BBF_OK) return r;   /* already retired by a concurrent close: nothing to do */
    if (!g_mu) { pkg_live_del(pm); return BBF_OK; }
    bbf_mutex_lock(g_mu);
    pkg_live_del(pm);
    bbf_cond_broadcast(g_cv);
    bbf_mutex_unlock(g_mu);
    return BBF_OK;
}

#ifdef BBF_PKG_TEST_TRUST
void bbf_pkg__test_hold_owner(bbf_pkgmgr *pm, volatile int *release, volatile int *held) {
    bbf_error e;
    if (enter_mode(pm, -1, &e) != BBF_OK) { if (held) *held = -1; return; }   /* waits like a job (was 1 = flag) */
    if (held) *held = 1;
    while (release && !*release) bbf_sleep_ms(2);
    pkg_owner_leave(pm);
    if (held) *held = 2;
}
#endif

/* ------------------------------------------------------------------ public entry points under the owner */

int bbf_pkg_trust_add(bbf_pkgmgr *pm, const char *key_id, const char *pub_hex, const char *allow, bbf_error *err) {
    int r;
    if (!pkg_handle_live(pm)) return pkg_u_trust_add(pm, key_id, pub_hex, allow, err);
    if (pkg_owner_enter(pm, err) != BBF_OK) return BBF_E_BUSY;
    r = pkg_u_trust_add(pm, key_id, pub_hex, allow, err);
    pkg_owner_leave(pm);
    return r;
}

int bbf_pkg_trust_count(bbf_pkgmgr *pm) {
    int r;
    if (!pkg_handle_live(pm)) return pkg_u_trust_count(pm);
    if (pkg_owner_enter(pm, NULL) != BBF_OK) return BBF_E_BUSY;
    r = pkg_u_trust_count(pm);
    pkg_owner_leave(pm);
    return r;
}

int bbf_pkg_catalog_fetch(bbf_pkgmgr *pm, const char *url, bbf_error *err) {
    int r;
    if (!pkg_handle_live(pm)) return pkg_u_catalog_fetch(pm, url, err);
    if (pkg_owner_enter(pm, err) != BBF_OK) return BBF_E_BUSY;
    r = pkg_u_catalog_fetch(pm, url, err);
    pkg_owner_leave(pm);
    return r;
}

int bbf_pkg_catalog_load_cached(bbf_pkgmgr *pm, bbf_error *err) {
    int r;
    if (!pkg_handle_live(pm)) return pkg_u_catalog_load_cached(pm, err);
    if (pkg_owner_enter(pm, err) != BBF_OK) return BBF_E_BUSY;
    r = pkg_u_catalog_load_cached(pm, err);
    pkg_owner_leave(pm);
    return r;
}

char *bbf_pkg_catalog_json(bbf_pkgmgr *pm, bbf_error *err) {
    char *r;
    if (!pkg_handle_live(pm)) return pkg_u_catalog_json(pm, err);
    if (pkg_owner_enter(pm, err) != BBF_OK) return NULL;
    r = pkg_u_catalog_json(pm, err);
    pkg_owner_leave(pm);
    return r;
}

int bbf_pkg_plan(bbf_pkgmgr *pm, const char *id, const char *constraint, char **plan_json, bbf_error *err) {
    int r;
    if (!pkg_handle_live(pm)) return pkg_u_plan(pm, id, constraint, plan_json, err);
    if (pkg_owner_enter(pm, err) != BBF_OK) return BBF_E_BUSY;
    r = pkg_u_plan(pm, id, constraint, plan_json, err);
    pkg_owner_leave(pm);
    return r;
}

int bbf_pkg_install(bbf_pkgmgr *pm, const char *id, const char *constraint, const bbf_progress *pr, bbf_error *err) {
    int r;
    if (!pkg_handle_live(pm)) return pkg_u_install(pm, id, constraint, pr, err);
    if (pkg_owner_enter(pm, err) != BBF_OK) return BBF_E_BUSY;
    r = pkg_u_install(pm, id, constraint, pr, err);
    pkg_owner_leave(pm);
    return r;
}

int bbf_pkg_import(bbf_pkgmgr *pm, const char *dir, const char *id, const char *version, const bbf_progress *pr, bbf_error *err) {
    int r;
    if (!pkg_handle_live(pm)) return pkg_u_import(pm, dir, id, version, pr, err);
    if (pkg_owner_enter(pm, err) != BBF_OK) return BBF_E_BUSY;
    r = pkg_u_import(pm, dir, id, version, pr, err);
    pkg_owner_leave(pm);
    return r;
}

int bbf_pkg_remove(bbf_pkgmgr *pm, const char *id, const char *version, int force, char *impact, size_t icap, bbf_error *err) {
    int r;
    if (!pkg_handle_live(pm)) return pkg_u_remove(pm, id, version, force, impact, icap, err);
    if (pkg_owner_enter(pm, err) != BBF_OK) return BBF_E_BUSY;
    r = pkg_u_remove(pm, id, version, force, impact, icap, err);
    pkg_owner_leave(pm);
    return r;
}

int bbf_pkg_rollback(bbf_pkgmgr *pm, const char *id, bbf_error *err) {
    int r;
    if (!pkg_handle_live(pm)) return pkg_u_rollback(pm, id, err);
    if (pkg_owner_enter(pm, err) != BBF_OK) return BBF_E_BUSY;
    r = pkg_u_rollback(pm, id, err);
    pkg_owner_leave(pm);
    return r;
}

int bbf_pkg_verify(bbf_pkgmgr *pm, const char *id, bbf_error *err) {
    int r;
    if (!pkg_handle_live(pm)) return pkg_u_verify(pm, id, err);
    if (pkg_owner_enter(pm, err) != BBF_OK) return BBF_E_BUSY;
    r = pkg_u_verify(pm, id, err);
    pkg_owner_leave(pm);
    return r;
}

int bbf_pkg_active(bbf_pkgmgr *pm, const char *id, char *version, size_t vcap, char *dir, size_t dcap) {
    int r;
    if (version && vcap) version[0] = 0;
    if (dir && dcap) dir[0] = 0;
    if (!pkg_handle_live(pm)) return pkg_u_active(pm, id, version, vcap, dir, dcap);
    if (pkg_owner_enter(pm, NULL) != BBF_OK) return 0;
    r = pkg_u_active(pm, id, version, vcap, dir, dcap);
    pkg_owner_leave(pm);
    return r;
}

char *bbf_pkg_list_json(bbf_pkgmgr *pm, bbf_error *err) {
    char *r;
    if (!pkg_handle_live(pm)) return pkg_u_list_json(pm, err);
    if (pkg_owner_enter(pm, err) != BBF_OK) return NULL;
    r = pkg_u_list_json(pm, err);
    pkg_owner_leave(pm);
    return r;
}

int bbf_pkg_provider(bbf_pkgmgr *pm, const char *cap_id, char *package_id, size_t cap) {
    int r;
    if (package_id && cap) package_id[0] = 0;
    if (!pkg_handle_live(pm)) return pkg_u_provider(pm, cap_id, package_id, cap);
    if (pkg_owner_enter(pm, NULL) != BBF_OK) return BBF_E_BUSY;
    r = pkg_u_provider(pm, cap_id, package_id, cap);
    pkg_owner_leave(pm);
    return r;
}

int bbf_pkg_pin(bbf_pkgmgr *pm, const char *project_id, const char *id, const char *version, bbf_error *err) {
    int r;
    if (!pkg_handle_live(pm)) return pkg_u_pin(pm, project_id, id, version, err);
    if (pkg_owner_enter(pm, err) != BBF_OK) return BBF_E_BUSY;
    r = pkg_u_pin(pm, project_id, id, version, err);
    pkg_owner_leave(pm);
    return r;
}

void bbf_pkg_set_loaded_query(bbf_pkgmgr *pm, int (*is_loaded)(void *user, const char *id), void *user) {
    if (!pkg_handle_live(pm)) { pkg_u_set_loaded_query(pm, is_loaded, user); return; }
    if (pkg_owner_enter_wait(pm, NULL) != BBF_OK) return;
    pkg_u_set_loaded_query(pm, is_loaded, user);
    pkg_owner_leave(pm);
}

/* PH03 A03 R3 (behaviour change, recorded for the coordinated 1.4.0 adoption): the legacy entry point never hands out a
 * signed engine binary. Every loadable native package carries a verified signed engine manifest, so it is verified as
 * before (state, signature, inventory, engine manifest, dependencies) and then refused: engines load only through
 * bbf_pkg_native_entry_ex + a host that verifies descriptor and tables. Data-only packages are refused as before. */
int bbf_pkg_native_entry(bbf_pkgmgr *pm, const char *id, char *dll_path, size_t cap, bbf_error *err) {
    int r;
    if (dll_path && cap && pkg_handle_live(pm)) dll_path[0] = 0;
    if (!pkg_handle_live(pm)) return pkg_u_native_entry(pm, id, dll_path, cap, err);
    if (pkg_owner_enter(pm, err) != BBF_OK) return err && err->code ? err->code : BBF_E_BUSY;
    r = pkg_u_native_entry(pm, id, dll_path, cap, err);
    pkg_owner_leave(pm);
    if (r == BBF_OK) {
        if (dll_path && cap) dll_path[0] = 0;
        return bbf_err(err, BBF_E_INCOMPATIBLE, "pkg", "%s is a signed engine package: it is handed out only through bbf_pkg_native_entry_ex to a host that verifies the module descriptor and capability tables (1.4.0)", id);
    }
    return r;
}

int bbf_pkg_bind_storage(bbf_pkgmgr *pm, const bbf_store_config *cfg, bbf_error *err) {
    int r;
    if (!pkg_handle_live(pm)) return pkg_u_bind_storage(pm, cfg, err);
    if (pkg_owner_enter(pm, err) != BBF_OK) return BBF_E_BUSY;
    r = pkg_u_bind_storage(pm, cfg, err);
    pkg_owner_leave(pm);
    return r;
}

int bbf_pkg_reconcile_pins(bbf_pkgmgr *pm, const char *pin_list_json, char **report_json, bbf_error *err) {
    int r;
    if (!pkg_handle_live(pm)) return pkg_u_reconcile_pins(pm, pin_list_json, report_json, err);
    if (pkg_owner_enter(pm, err) != BBF_OK) return BBF_E_BUSY;
    r = pkg_u_reconcile_pins(pm, pin_list_json, report_json, err);
    pkg_owner_leave(pm);
    return r;
}

/* ---- PH03 CR-D3 / CR-D2 public adoption (A-CORE, approved D proposals) */
int bbf_pkg_active_ex(bbf_pkgmgr *pm, const char *id, char *version, size_t vcap, char *dir, size_t dcap, bbf_error *err) {
    int r;
    if (version && vcap) version[0] = 0;
    if (dir && dcap) dir[0] = 0;
    /* O2: an invalid or closed handle is BBF_E_ARG, never BUSY */
    if (!pkg_handle_live(pm)) return bbf_err(err, BBF_E_ARG, "pkg", "invalid or closed package manager handle");
    if ((r = pkg_owner_enter(pm, err)) != BBF_OK) return r == BBF_E_BUSY ? bbf_err(err, BBF_E_BUSY, "pkg", "package manager busy") : r;
    r = pkg_u_active(pm, id, version, vcap, dir, dcap);
    pkg_owner_leave(pm);
    bbf_err_clear(err);
    return r;
}

/* v1.4 activation path (R1/R2): verified through handles kept in an activation lease; output "<path>\0sha256=...;bytes=N\0" */
int bbf_pkg_native_entry_ex(bbf_pkgmgr *pm, const char *id, char *dll_path, size_t cap, uint32_t *flags, bbf_error *err) {
    int r;
    if (flags) *flags = 0;
    if (dll_path && cap) dll_path[0] = 0;
    if (!pkg_handle_live(pm)) return bbf_err(err, BBF_E_ARG, "pkg", "invalid or closed package manager handle");
    if ((r = pkg_owner_enter(pm, err)) != BBF_OK) return r;
    r = pkg_u_native_entry_lease(pm, id, dll_path, cap, err);
    pkg_owner_leave(pm);
    if (r == BBF_OK && flags) *flags = BBF_PKG_ENTRY_ENGINE;
    return r;
}
