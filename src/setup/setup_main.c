/* Blueberry setup (PH09-REL-I01) — per-user installer, uninstaller and recovery tool for the core-only Windows x64
 * engineering distribution. Owner: PH09 release engineering. NOT a second update/package system: it installs exactly the
 * layout Core's versioned activation defines (bbf_activation.h, CR-002 D-08) and drives that API; in-app updates stay
 * with bbf_update (D-PACKAGES); optional modules stay with the package manager (never installed here).
 *
 *   blueberry-setup install   [--source DIR] [--prefix DIR]
 *   blueberry-setup uninstall [--prefix DIR] [--remove-user-data] [--wait-pid PID]
 *   blueberry-setup rollback  [--prefix DIR]      explicit last-known-good recovery (bbf_activation_recover_previous)
 *   blueberry-setup recover   [--prefix DIR]      repair after an interruption: staging leftovers, damaged pending/current
 *   blueberry-setup status    [--prefix DIR]      JSON: activation record, installed versions (verified), registration
 *   blueberry-setup verify    [--source DIR]      verify a bundle only (manifest schema + SHA-256 + exact inventory)
 *   (no arguments)                                 PRV-R03-D01: install + essential media (beside-setup "packages" folder, else public)
 *   PRV-R03: install ... [--essentials DIR | --download-essentials]; provision (--essentials DIR | --download-essentials)
 *            essential media (runtime.ffmpeg-min + module.media) through the INSTALLED product's own provisioning
 *   blueberry-setup --version
 *
 * Layout: <prefix> (default %LOCALAPPDATA%\Programs\Blueberry, per-user, no elevation)
 *   blueberry-launcher.exe   Core launcher (selects current / pending trial; rolls back failed trials)
 *   blueberry-setup.exe      this tool (Apps & features "Uninstall")
 *   versions/<v>/            one immutable, verified directory per installed version (entry blueberry.exe)
 *   manifests/<v>.json       the verified update-manifest.v1 of each installed version (status/recover re-verify)
 *   activation.json          Core activation record; install.json receipt (setup-owned)
 * User data (%LOCALAPPDATA%\Blueberry: workspaces, settings, packages, logs, backups) is never inside <prefix>; install,
 * upgrade, rollback and a default uninstall never touch it. Only "uninstall --remove-user-data" removes it.
 *
 * Transaction (install): verify bundle -> copy into versions/<v>.staging -> verify the copy -> atomic rename to
 * versions/<v> -> activation (first install: current; upgrade: pending trial, confirmed by the new version's healthy
 * start, otherwise rolled back by the launcher) -> launcher -> receipt -> registration. Every step is idempotent and an
 * interruption at any point leaves the previous version runnable; a rerun (or "recover") completes or discards it.
 * Interruption tests use the existing crash hook (BBF_CRASH_AT=<point>, exit 77): setup.verified, setup.copy.partial,
 * setup.staged, setup.switched, setup.pending (upgrade), setup.activated, setup.launcher, setup.registered, uninstall.fenced,
 * uninstall.unregistered.
 * Exit codes: 0 ok, 2 usage, 3 verification failed, 4 I/O or malformed state, 5 refused by policy, 6 partial (rerun). */
#include "setup.h"
#if defined(__GNUC__) && !defined(__clang__)
/* diagnostic texts (why/detail buffers) are deliberately bounded: a truncated message is acceptable, an overflow is
 * impossible (snprintf). GCC's constant-propagated -Wformat-truncation estimates are not defects here. */
#pragma GCC diagnostic ignored "-Wformat-truncation"
#endif
#include "bbf/bbf_activation.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_platform.h"
#include "bbf_json.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#endif

#ifndef BB_RELEASE_VERSION
#define BB_RELEASE_VERSION "0.0.0"
#endif
#ifndef BB_BUILD_ID
#define BB_BUILD_ID "unknown"
#endif
/* PH09-REL-I02 (N6): distribution channel and trust mode of THIS setup build. Engineering builds accept only
 * "engineering" bundles (unsigned, integrity-verified, labelled NOT A RELEASE). A "stable" setup would have to verify a
 * production signature; production trust roots are empty (PH02-DEC-009), so such a build refuses every bundle
 * (fail-closed) instead of treating an unsigned bundle as a release. */
#ifndef BB_DIST_CHANNEL
#define BB_DIST_CHANNEL "engineering"
#endif
#ifndef BB_TRUST_MODE
#define BB_TRUST_MODE "engineering-unsigned"
#endif
#if defined(_WIN32)
#define EXE ".exe"
#else
#define EXE ""
#endif
#define LAUNCHER "blueberry-launcher" EXE
#define SETUP "blueberry-setup" EXE

static int g_quiet;
static void say(const char *fmt, ...) BBF_PRINTF(1, 2);
static void say(const char *fmt, ...) {
    va_list ap;
    if (g_quiet) return;
    va_start(ap, fmt);
    fputs("setup: ", stdout);
    vfprintf(stdout, fmt, ap);
    fputc('\n', stdout);
    va_end(ap);
    fflush(stdout);
}
static int result(const char *action, int code, const char *detail) {
    static const char *names[] = { "ok", "?", "usage", "verify_failed", "io_error", "refused", "partial" };
    printf("setup-result action=%s status=%s exit=%d%s%s\n", action, code >= 0 && code <= 6 ? names[code] : "?", code,
           detail && *detail ? " " : "", detail ? detail : "");
    fflush(stdout);
    return code;
}
static int channel_policy(const st_manifest *m, char *why, size_t cap) {
    if (strcmp(m->channel, BB_DIST_CHANNEL)) {
        snprintf(why, cap, "bundle channel \"%s\" is not accepted by this %s setup (trust %s)", m->channel, BB_DIST_CHANNEL, BB_TRUST_MODE);
        return BBF_E_UNTRUSTED;
    }
    if (!strcmp(BB_DIST_CHANNEL, "stable")) {
        snprintf(why, cap, "stable bundles require a production signature; production trust roots are empty (fail-closed)");
        return BBF_E_UNTRUSTED;
    }
    /* PH09-REL-INT01 (R4): the bundle's trust must be this setup's trust (an engineering-unsigned setup never installs an
     * engineering-test-trust bundle and vice versa), and the bundle must be a build that takes install.lock */
    if (strcmp(m->trust, BB_TRUST_MODE)) {
        snprintf(why, cap, "bundle trust \"%s\" is not accepted by this %s setup", m->trust[0] ? m->trust : "(none)", BB_TRUST_MODE);
        return BBF_E_UNTRUSTED;
    }
    if (!m->lock_aware) {
        snprintf(why, cap, "bundle does not declare install.lock coordination (%s): a legacy build is not installed by this setup", ST_COORDINATION);
        return BBF_E_UNTRUSTED;
    }
    return BBF_OK;
}
/* N1: the installation's coordination lock (shared with the launcher and the in-app update manager) */
static int lock_install(const char *prefix, bbf_file_lock **lk, char *why, size_t cap) {
    char lock[ST_PATH];
    bbf_error e;
    int rc;
    memset(&e, 0, sizeof e);
    *lk = NULL;
    if (bbf_path_join(lock, sizeof lock, prefix, ST_LOCK_NAME) != BBF_OK) { snprintf(why, cap, "path too long"); return BBF_E_ARG; }
    if (bbf_path_is_link(lock) == 1) { snprintf(why, cap, "%s is a link: refused", ST_LOCK_NAME); return BBF_E_FORBIDDEN; }
    rc = bbf_file_lock_acquire(lock, 0, lk, &e);
    /* R6: every acquisition error refuses (BUSY or not); nothing proceeds without the lock */
    if (rc != BBF_OK) snprintf(why, cap, "%s", rc == BBF_E_BUSY ? "another setup, a starting launcher or an in-app update holds the installation" : e.message[0] ? e.message : bbf_status_name(rc));
    return rc;
}
static int exit_for(int rc) {
    switch (rc) {
    case BBF_OK: return ST_EXIT_OK;
    case BBF_E_VERIFY: case BBF_E_FORMAT: case BBF_E_UNSAFE: case BBF_E_NOT_FOUND: case BBF_E_UNTRUSTED: return ST_EXIT_VERIFY;
    case BBF_E_CONFLICT: case BBF_E_STATE: case BBF_E_INCOMPATIBLE: case BBF_E_BUSY: case BBF_E_FORBIDDEN: return ST_EXIT_REFUSED;
    default: return ST_EXIT_IO;
    }
}

/* ------------------------------------------------------------------ paths */
static int default_prefix(char *out, size_t cap, char *data_root, size_t dcap) {
    bbf_paths p;
    char base[ST_PATH], *cut, *s1, *b1;
    bbf_error e;
    memset(&e, 0, sizeof e);
    if (bbf_paths_resolve(&p, NULL, &e) != BBF_OK) return e.code ? e.code : BBF_E_IO;
    bbf_strlcpy(data_root, bbf_root(&p, BBF_ROOT_BASE), dcap);
    bbf_strlcpy(base, data_root, sizeof base);
    s1 = strrchr(base, '/'); b1 = strrchr(base, '\\');
    cut = s1 > b1 ? s1 : b1;
    if (!cut) return BBF_E_IO;
    *cut = 0;                                  /* %LOCALAPPDATA% */
    if (bbf_path_join(out, cap, base, "Programs") != BBF_OK) return BBF_E_ARG;
    bbf_strlcpy(base, out, sizeof base);
    return bbf_path_join(out, cap, base, "Blueberry");
}
static void pj(char *out, size_t cap, const char *a, const char *b) { if (bbf_path_join(out, cap, a, b) != BBF_OK) out[0] = 0; }
static void vdir(char *out, size_t cap, const char *prefix, const char *ver) { char v[ST_PATH]; pj(v, sizeof v, prefix, "versions"); pj(out, cap, v, ver); }
static void mpath(char *out, size_t cap, const char *prefix, const char *ver) {
    char m[ST_PATH], f[128];
    pj(m, sizeof m, prefix, "manifests");
    snprintf(f, sizeof f, "%s.json", ver);
    pj(out, cap, m, f);
}

/* ------------------------------------------------------------------ legacy (lock-unaware) coexistence, R0-R2
 * A build is lock-aware when its verified metadata declares "coordination":"install.lock/1". The installed launcher is
 * lock-aware when its bytes are the launcher of a lock-aware installed version. Setup cannot coordinate with a legacy
 * launcher, app or in-app updater, so it refuses to change program files while one is active. */
typedef struct lscan { const char *prefix; int legacy_running; char why[400]; } lscan;
static int scan_legacy(void *user, const char *rel, int is_dir, bbf_error *err) {
    lscan *l = (lscan *)user;
    char vd[ST_PATH], busy[300];
    st_vinfo vi;
    size_t n = strlen(rel);
    char ver[64];
    (void)err;
    if (!is_dir || l->legacy_running) return BBF_OK;
    /* version directories and the legacy updater's "<v>.staging" (a staging is always treated as legacy-capable) */
    if (n > 8 && n - 8 < sizeof ver && !strcmp(rel + n - 8, ".staging")) { memcpy(ver, rel, n - 8); ver[n - 8] = 0; }
    else if (n < sizeof ver) bbf_strlcpy(ver, rel, sizeof ver);
    else return BBF_OK;
    if (!bbf_version_package_valid(ver)) return BBF_OK;
    if (!strcmp(rel, ver)) {
        /* the BUILD's coordination is what matters: a damaged file does not make a lock-aware build legacy (its
         * repair is fenced separately, R0); metadata that cannot be read counts as legacy */
        st_version_verify(l->prefix, ver, &vi);
        if (vi.lock_aware) return BBF_OK;
    }
    vdir(vd, sizeof vd, l->prefix, rel);
    if (st_tree_in_use(vd, busy, sizeof busy)) {
        l->legacy_running = 1;
        snprintf(l->why, sizeof l->why, "versions/%s is a build without install.lock coordination and is in use or cannot be probed (%s)", rel, busy);
    }
    return BBF_OK;
}
static int launcher_lock_aware(const char *prefix) {
    char vers[ST_PATH], l[ST_PATH];
    bbf_activation a;
    const char *cand[3];
    int i;
    pj(l, sizeof l, prefix, LAUNCHER);
    pj(vers, sizeof vers, prefix, "versions");
    if (!bbf_exists(l)) return 1;                       /* nothing to coordinate with */
    BBF_STRUCT_INIT_HEADER(a, bbf_activation, 1);
    if (bbf_activation_read(prefix, &a, NULL) != BBF_OK) return 0;
    cand[0] = a.current; cand[1] = a.pending; cand[2] = a.previous;
    for (i = 0; i < 3; i++) {
        char vd[ST_PATH], vl[ST_PATH];
        st_vinfo vi;
        if (!cand[i][0]) continue;
        vdir(vd, sizeof vd, prefix, cand[i]);
        pj(vl, sizeof vl, vd, LAUNCHER);
        st_version_verify(prefix, cand[i], &vi);   /* the build's declaration, even when another file of it is damaged */
        if (vi.lock_aware && st_files_equal(vl, l)) return 1;
    }
    return 0;
}
/* 1 when a legacy party is (or may be) active in this installation; why says which */
static int legacy_active(const char *prefix, char *why, size_t cap) {
    char vers[ST_PATH], busy[300];
    lscan ls;
    bbf_error e;
    memset(&e, 0, sizeof e);
    memset(&ls, 0, sizeof ls);
    ls.prefix = prefix;
    pj(vers, sizeof vers, prefix, "versions");
    if (bbf_exists(vers) && st_list(vers, scan_legacy, &ls, &e) != BBF_OK) { snprintf(why, cap, "cannot list versions/ (%s)", e.message); return 1; }
    if (ls.legacy_running) { bbf_strlcpy(why, ls.why, cap); return 1; }
    if (!launcher_lock_aware(prefix) && st_tree_in_use(prefix, busy, sizeof busy)) {
        snprintf(why, cap, "the installed launcher is a build without install.lock coordination and Blueberry is in use or cannot be probed (%s)", busy);
        return 1;
    }
    return 0;
}
#define LEGACY_REFUSAL "close every Blueberry window (the installed build cannot coordinate with setup) and run setup again; nothing was changed"

/* ------------------------------------------------------------------ leftovers of an interrupted run */
typedef struct sweep { const char *dir; int removed; } sweep;
static int sweep_one(void *user, const char *rel, int is_dir, bbf_error *err) {
    sweep *s = (sweep *)user;
    size_t n = strlen(rel);
    char full[ST_PATH];
    (void)err;
    /* N3: only "<canonical version>.staging|.damaged" directories, never a link, and only while the caller holds the
     * installation lock (the in-app updater stages under the same lock, so no live staging is ever discarded) */
    if (is_dir && n > 8 && n - 8 < 64 && (!strcmp(rel + n - 8, ".staging") || !strcmp(rel + n - 8, ".damaged"))) {
        char ver[64];
        memcpy(ver, rel, n - 8);
        ver[n - 8] = 0;
        if (!bbf_version_package_valid(ver)) return BBF_OK;
        pj(full, sizeof full, s->dir, rel);
        if (bbf_path_is_link(full) == 1) return BBF_OK;
        {   /* R0: a directory something still runs from (a moved-aside running version) is left for a later run */
            char busy[300];
            if (st_tree_in_use(full, busy, sizeof busy)) { say("kept versions/%s: in use or cannot be probed (%s)", rel, busy); return BBF_OK; }
        }
        if (bbf_rmtree(full) == BBF_OK) { s->removed++; say("discarded interrupted leftover versions/%s", rel); }
    }
    return BBF_OK;
}
/* removes versions/<v>.staging and versions/<v>.damaged directories and <prefix>/<file>.setup-new temporaries */
static int sweep_leftovers(const char *prefix) {
    char v[ST_PATH], l[ST_PATH];
    sweep s;
    bbf_error e;
    memset(&e, 0, sizeof e);
    pj(v, sizeof v, prefix, "versions");
    s.dir = v; s.removed = 0;
    if (bbf_exists(v)) st_list(v, sweep_one, &s, &e);
    pj(l, sizeof l, prefix, LAUNCHER ".setup-new");
    if (bbf_exists(l) && bbf_remove(l) == BBF_OK) { s.removed++; say("discarded interrupted leftover %s", LAUNCHER ".setup-new"); }
    pj(l, sizeof l, prefix, SETUP ".setup-new");
    if (bbf_exists(l) && bbf_remove(l) == BBF_OK) { s.removed++; say("discarded interrupted leftover %s", SETUP ".setup-new"); }
    return s.removed;
}

/* ------------------------------------------------------------------ helpers */
static int is_failed(const bbf_activation *a, const char *v) {
    int i;
    for (i = 0; i < a->failed_count && i < BBF_ACTIVATION_MAX_FAILED; i++) if (bbf_version_identical(a->failed[i], v)) return 1;
    return 0;
}
static int referenced(const bbf_activation *a, const char *v) {
    return bbf_version_identical(a->current, v) || bbf_version_identical(a->pending, v) || bbf_version_identical(a->previous, v);
}
/* replaces <prefix>/<name> with src through a temporary + rename; identical content is left alone */
static int place_file(const char *src, const char *prefix, const char *name, bbf_error *err) {
    char dst[ST_PATH], tmp[ST_PATH + 16];
    int rc;
    pj(dst, sizeof dst, prefix, name);
    if (bbf_exists(dst) && st_files_equal(src, dst)) return BBF_OK;
    snprintf(tmp, sizeof tmp, "%s.setup-new", dst);
    if ((rc = st_copy_file(src, tmp, err)) != BBF_OK) return rc;
    rc = bbf_rename(tmp, dst);
    if (rc != BBF_OK) { bbf_remove(tmp); return bbf_err(err, rc, "setup", "cannot replace %s (%s; is it running?)", name, bbf_status_name(rc)); }
    return BBF_OK;
}
/* registration follows the installation it describes: written only when absent or pointing at this prefix (B2) */
static int reg_update(const char *prefix, const char *version, uint64_t kb, bbf_error *err) {
    char loc[ST_PATH];
    if (st_reg_read_location(loc, sizeof loc) == BBF_OK && loc[0] && !st_same_path(loc, prefix)) {
        say("the Apps & features entry belongs to another installation (%s): left unchanged", loc);
        return BBF_OK;
    }
    return st_reg_write(prefix, version, kb, err);
}
static uint64_t tree_kb(const st_manifest *m) { return (m->unpacked + 1023) / 1024; }
static int write_receipt(const char *prefix, const st_manifest *m, const char *data_root, const char *mode, bbf_error *err) {
    char p[ST_PATH], body[8192], esc_prefix[2 * ST_PATH], esc_data[2 * ST_PATH];
    size_t i, j;
    const char *srcs[2];
    char *dsts[2];
    srcs[0] = prefix; srcs[1] = data_root; dsts[0] = esc_prefix; dsts[1] = esc_data;
    for (i = 0; i < 2; i++) {      /* JSON escape of '\\' and '"' (paths are UTF-8, control characters impossible) */
        const char *s = srcs[i];
        char *d = dsts[i];
        for (j = 0; *s && j + 3 < sizeof esc_prefix; s++) { if (*s == '\\' || *s == '"') d[j++] = '\\'; d[j++] = *s; }
        d[j] = 0;
    }
    snprintf(body, sizeof body,
             "{\"schema\":1,\"product\":\"blueberry-core\",\"installed_version\":\"%s\",\"mode\":\"%s\",\"build_id\":\"%s\","
             "\"source_sha\":\"%s\",\"prefix\":\"%s\",\"user_data_root\":\"%s\",\"per_user\":true,\"signed\":false,"
             "\"channel\":\"%s\",\"trust\":\"%s\",\"setup\":{\"release_version\":\"%s\",\"build_id\":\"%s\"}}\n",
             m->version, mode, m->build_id, m->source_sha, esc_prefix, esc_data, m->channel, m->trust, BB_RELEASE_VERSION, BB_BUILD_ID);
    pj(p, sizeof p, prefix, "install.json");
    if (bbf_write_file_atomic(p, body, strlen(body)) != BBF_OK) return bbf_err(err, BBF_E_IO, "setup", "cannot write install.json");
    return BBF_OK;
}

/* Post-install health probe (installer upgrades). An upgrade is made pending through Core activation and then started
 * exactly as the launcher would: bbf_activation_select counts the trial attempt durably, the new entry runs headless
 * ("--version" and the read-only "--status" startup probe, each bounded to 60 s) and the result is reported to Core:
 * bbf_activation_confirm (new current, old version retained as previous for rollback) or bbf_activation_fail (rolled
 * back, recorded as failed, never retried automatically). In-app updates keep their own trial path (bbf_update: the
 * running app's first-idle health check); this probe exists because an installer upgrade has no update-manager state
 * for the app to confirm. */
static int health_probe(const char *prefix, const char *ver, char *why, size_t cap) {
    char sel[64], entry[ST_PATH];
    const char *a1[4], *a2[4];
    int trial = 0, code = -1, rc;
    bbf_error e;
    memset(&e, 0, sizeof e);
    {   /* N4: the probe's verdict must be its own. The caller holds the installation lock (no launcher can start the
         * trial meanwhile, no in-app updater can change pending); refuse when anything already runs from the new
         * version's directory, before a trial attempt is counted. */
        char vd[ST_PATH], busy[300];
        vdir(vd, sizeof vd, prefix, ver);
        if (st_tree_in_use(vd, busy, sizeof busy)) { snprintf(why, cap, "version %s is already running or cannot be probed (%s)", ver, busy); return BBF_E_BUSY; }
    }
    if ((rc = bbf_activation_select(prefix, sel, sizeof sel, &trial, &e)) != BBF_OK) { snprintf(why, cap, "select: %s", e.message); return rc; }
    if (!trial || !bbf_version_identical(sel, ver)) { snprintf(why, cap, "launcher selected %s%s, not the trial of %s", sel, trial ? " (trial)" : "", ver); return BBF_E_STATE; }
    if ((rc = bbf_activation_entry_path(prefix, ver, entry, sizeof entry, &e)) != BBF_OK) { snprintf(why, cap, "entry: %s", e.message); return rc; }
    a1[0] = "--bb-version"; a1[1] = ver; a1[2] = "--bb-trial"; a1[3] = "--version";
    rc = bbf_process_spawn(entry, a1, 4, 60000, &code, &e);
    if (rc != BBF_OK || code != 0) { snprintf(why, cap, "--version: %s exit %d", rc != BBF_OK ? e.message : "ok", code); return rc != BBF_OK ? rc : BBF_E_MODULE; }
    a2[0] = "--bb-version"; a2[1] = ver; a2[2] = "--bb-trial"; a2[3] = "--status";
    code = -1;
    rc = bbf_process_spawn(entry, a2, 4, 60000, &code, &e);
    if (rc != BBF_OK || code != 0) { snprintf(why, cap, "--status: %s exit %d", rc != BBF_OK ? e.message : "ok", code); return rc != BBF_OK ? rc : BBF_E_MODULE; }
    return BBF_OK;
}

typedef struct receipt { int ok; char prefix[ST_PATH], data[ST_PATH], trust[32], why[200]; } receipt;
static void read_receipt(const char *prefix, receipt *r) {
    char p[ST_PATH], *d = NULL;
    size_t n = 0;
    bj_doc *doc;
    bbf_error e;
    memset(r, 0, sizeof *r);
    memset(&e, 0, sizeof e);
    pj(p, sizeof p, prefix, "install.json");
    if (bbf_path_is_link(p) == 1 || bbf_read_file(p, &d, &n) != BBF_OK) { bbf_strlcpy(r->why, "no setup receipt (install.json)", sizeof r->why); return; }
    doc = bj_parse(d, n, 8, &e);
    bbf_free(d);
    if (!doc) { bbf_strlcpy(r->why, "setup receipt malformed", sizeof r->why); return; }
    {
        const bj_val *o = bj_root(doc);
        const char *prod = bj_str(bj_get(o, "product")), *pf = bj_str(bj_get(o, "prefix")), *ud = bj_str(bj_get(o, "user_data_root"));
        if (!prod || strcmp(prod, "blueberry-core") || !pf || !ud) bbf_strlcpy(r->why, "setup receipt is not a blueberry-core receipt", sizeof r->why);
        else {
            const char *tr = bj_str(bj_get(o, "trust"));
            bbf_strlcpy(r->prefix, pf, sizeof r->prefix); bbf_strlcpy(r->data, ud, sizeof r->data);
            bbf_strlcpy(r->trust, tr ? tr : "", sizeof r->trust); r->ok = 1;
        }
    }
    bj_free(doc);
}
typedef struct opts { const char *source, *prefix; int remove_user_data; unsigned long wait_pid; const char *essentials; int download_essentials; } opts;

/* ------------------------------------------------------------------ PRV-R03: essential media provisioning
 * Setup never writes user data itself: on the user's explicit request (install --essentials DIR, install
 * --download-essentials, or provision ...) it runs the INSTALLED product's own provisioning
 * (<prefix>/versions/<current>/blueberry --provision install|download --select essential), i.e. the same package manager,
 * pins and verification the in-app Packages card uses. A failure never undoes the installed core: the result is
 * "partial" (exit 6) with the reason, and the app offers repair (Packages > Essential media) or a rerun. */
static int run_provision(const char *prefix, const char *ver, const opts *o, char *why, size_t cap) {
    char vd[ST_PATH], exe[ST_PATH];
    const char *args[8];
    int n = 0, code = -1, rc;
    bbf_error e;
    memset(&e, 0, sizeof e);
    vdir(vd, sizeof vd, prefix, ver);
    pj(exe, sizeof exe, vd, "blueberry" EXE);
    if (!bbf_exists(exe)) { snprintf(why, cap, "installed entry %s missing", exe); return BBF_E_NOT_FOUND; }
    args[n++] = "--provision";
    if (o->essentials) { args[n++] = "install"; args[n++] = "--source"; args[n++] = o->essentials; }
    else args[n++] = "download";
    args[n++] = "--select"; args[n++] = "essential";
    say("essential media: %s (%s)", o->essentials ? "installing from the verified local folder" : "downloading anonymously from the public package index",
        o->essentials ? o->essentials : "https");
    rc = bbf_process_spawn(exe, args, n, 30 * 60 * 1000, &code, &e);
    if (rc != BBF_OK) { snprintf(why, cap, "provisioning did not run: %s", e.message[0] ? e.message : bbf_status_name(rc)); return rc; }
    if (code != 0) { snprintf(why, cap, "provisioning exit %d (see the JSON above; the core stays installed)", code); return BBF_E_STATE; }
    return BBF_OK;
}

static int cmd_provision(const opts *o) {
    char prefix[ST_PATH], data_root[ST_PATH], why[400] = "", detail[600];
    bbf_activation a;
    bbf_error e;
    memset(&e, 0, sizeof e);
    if (!o->essentials && !o->download_essentials) { say("provision needs --essentials DIR or --download-essentials"); return result("provision", ST_EXIT_USAGE, NULL); }
    if (default_prefix(prefix, sizeof prefix, data_root, sizeof data_root) != BBF_OK) return result("provision", ST_EXIT_IO, NULL);
    if (o->prefix) bbf_strlcpy(prefix, o->prefix, sizeof prefix);
    BBF_STRUCT_INIT_HEADER(a, bbf_activation, 1);
    if (bbf_activation_read(prefix, &a, &e) != BBF_OK || !a.current[0]) { say("Blueberry is not installed at %s", prefix); return result("provision", ST_EXIT_REFUSED, "stage=activation"); }
    if (run_provision(prefix, a.current, o, why, sizeof why) != BBF_OK) {
        say("essential media NOT provisioned: %s", why);
        snprintf(detail, sizeof detail, "version=%s essentials=failed", a.current);
        return result("provision", ST_EXIT_PARTIAL, detail);
    }
    snprintf(detail, sizeof detail, "version=%s essentials=ready", a.current);
    return result("provision", ST_EXIT_OK, detail);
}

/* ------------------------------------------------------------------ install / upgrade */
static int cmd_install(const opts *o) {
    char src[ST_PATH], man[ST_PATH], payload[ST_PATH], prefix[ST_PATH], data_root[ST_PATH], vd[ST_PATH], staging[ST_PATH + 16];
    char vers[ST_PATH], detail[512], mp[ST_PATH], mdir[ST_PATH], why[400];
    char *mbytes = NULL;
    size_t mlen = 0;
    int reuse_update_origin = 0;
    st_manifest m;
    bbf_activation act;
    bbf_file_lock *lk = NULL;
    bbf_error e;
    int rc, have_act = 0, i;
    const char *mode;
    memset(&e, 0, sizeof e);
    bbf_strlcpy(src, o->source ? o->source : bbf_exe_dir(), sizeof src);
    pj(man, sizeof man, src, "release-manifest.json");
    pj(payload, sizeof payload, src, "payload");
    if ((rc = default_prefix(prefix, sizeof prefix, data_root, sizeof data_root)) != BBF_OK) { say("cannot resolve per-user folders (%s)", bbf_status_name(rc)); return result("install", ST_EXIT_IO, NULL); }
    if (o->prefix) bbf_strlcpy(prefix, o->prefix, sizeof prefix);

    /* 1. verify the bundle: manifest schema, platform, SHA-256 + exact inventory (nothing is written before this) */
    if ((rc = st_manifest_load_bytes(man, &m, &mbytes, &mlen, &e)) != BBF_OK) { say("bundle manifest rejected: %s", e.message); return result("install", ST_EXIT_VERIFY, "stage=manifest"); }
    if (channel_policy(&m, why, sizeof why) != BBF_OK) {
        say("%s", why);
        st_manifest_free(&m); bbf_free(mbytes);
        return result("install", ST_EXIT_VERIFY, "stage=trust");
    }
    if (strcmp(m.platform, bbf_platform_tag())) {
        say("bundle is for %s, this system is %s", m.platform, bbf_platform_tag());
        st_manifest_free(&m); bbf_free(mbytes);
        return result("install", ST_EXIT_REFUSED, "stage=platform");
    }
    if ((rc = st_verify_tree(payload, &m, &e)) != BBF_OK) {
        say("bundle payload rejected: %s", e.message);
        st_manifest_free(&m); bbf_free(mbytes);
        return result("install", ST_EXIT_VERIFY, "stage=payload");
    }
    say("bundle verified: blueberry-core %s (%s, channel %s), %d files, %llu bytes, build %s, source %s; signature: none (%s, NOT A RELEASE)",
        m.version, m.platform, m.channel, m.nfiles, (unsigned long long)m.unpacked, m.build_id[0] ? m.build_id : "-", m.source_sha[0] ? m.source_sha : "-", BB_TRUST_MODE);
    bbf_crash_point("setup.verified");

    /* 2. prefix: local, per-user, one setup at a time */
    if (bbf_mkdirs(prefix) != BBF_OK || bbf_path_is_local(prefix, &e) != BBF_OK) {
        say("install folder %s is not usable: %s", prefix, e.message[0] ? e.message : "cannot create");
        st_manifest_free(&m); bbf_free(mbytes);
        return result("install", ST_EXIT_IO, "stage=prefix");
    }
    pj(vers, sizeof vers, prefix, "versions");
    pj(mdir, sizeof mdir, prefix, "manifests");
    bbf_mkdirs(vers);
    bbf_mkdirs(mdir);
    if (bbf_path_is_link(prefix) == 1 || st_path_below(prefix, data_root) || st_same_path(prefix, data_root) || st_path_below(data_root, prefix)) {
        say("install folder %s overlaps the user data root %s or is a link: refused", prefix, data_root);
        st_manifest_free(&m); bbf_free(mbytes);
        return result("install", ST_EXIT_REFUSED, "stage=prefix");
    }
    if (lock_install(prefix, &lk, why, sizeof why) != BBF_OK) { say("%s", why); st_manifest_free(&m); bbf_free(mbytes); return result("install", ST_EXIT_REFUSED, "stage=lock"); }
    {   /* an interrupted uninstall left versions.removing: finish removing it; its activation record is void */
        char rm[ST_PATH], ap[ST_PATH];
        pj(rm, sizeof rm, prefix, "versions.removing");
        if (bbf_exists(rm)) {
            bbf_rmtree(rm);
            pj(ap, sizeof ap, prefix, "activation.json");
            bbf_remove(ap);
            say("completed an interrupted uninstall before installing");
        }
    }
    {   /* R1/R2: a legacy (lock-unaware) launcher, app or in-app updater may be active: refuse before any change */
        char lw[400];
        receipt r;
        if (legacy_active(prefix, lw, sizeof lw)) { say("%s: %s", lw, LEGACY_REFUSAL); st_manifest_free(&m); bbf_free(mbytes); bbf_file_unlock(lk); return result("install", ST_EXIT_REFUSED, "stage=legacy_active"); }
        /* R4: an installation keeps the trust it was installed with; switching needs an uninstall first */
        read_receipt(prefix, &r);
        if (r.ok && r.trust[0] && strcmp(r.trust, m.trust)) {
            say("this installation is %s; the bundle is %s: uninstall first to change trust (nothing was changed)", r.trust, m.trust);
            st_manifest_free(&m); bbf_free(mbytes); bbf_file_unlock(lk);
            return result("install", ST_EXIT_VERIFY, "stage=trust");
        }
    }
    sweep_leftovers(prefix);

    /* 3. decide: fresh install, same version (repair registration), upgrade (pending trial) or refuse */
    BBF_STRUCT_INIT_HEADER(act, bbf_activation, 1);
    rc = bbf_activation_read(prefix, &act, &e);
    if (rc == BBF_OK) have_act = 1;
    else if (rc != BBF_E_NOT_FOUND) { say("activation record unreadable (%s): run 'blueberry-setup recover'", e.message); rc = ST_EXIT_IO; goto done_code; }
    if (!have_act) mode = "fresh";
    else if (act.pending[0]) {
        if (!bbf_version_identical(act.pending, m.version)) { say("version %s is already pending a trial; start Blueberry once (or run recover) first", act.pending); rc = ST_EXIT_REFUSED; goto done_code; }
        mode = "resume-pending";
    } else if (is_failed(&act, m.version)) {
        say("version %s failed its trial earlier and is never retried automatically", m.version); rc = ST_EXIT_REFUSED; goto done_code;
    } else if (bbf_version_cmp(m.version, act.current) == 0 && bbf_version_identical(m.version, act.current)) mode = "same";
    else if (bbf_version_cmp(m.version, act.current) > 0) mode = "upgrade";
    else { say("refusing downgrade %s -> %s; use 'blueberry-setup rollback' for the retained previous version", act.current, m.version); rc = ST_EXIT_REFUSED; goto done_code; }
    say("install folder %s; user data %s (never modified by setup); mode %s%s%s", prefix, data_root, mode,
        have_act ? ", current " : "", have_act ? act.current : "");

    /* 4. versions/<v>: reuse when already complete and intact, else stage + verify + atomic switch */
    vdir(vd, sizeof vd, prefix, m.version);
    if (bbf_exists(vd)) {
        st_vinfo vi;
        st_version_verify(prefix, m.version, &vi);
        if (vi.state == ST_V_INTACT && !strcmp(vi.origin, "update")) {
            /* B1: a version the in-app updater installed and verified is the same build when its signed inventory is
             * identical to this bundle's: reuse it as is (its own metadata stays its verification record) */
            st_manifest um;
            char ump[ST_PATH];
            pj(ump, sizeof ump, vd, "update-manifest.json");
            if (st_manifest_load(ump, &um, &e) == BBF_OK) {
                reuse_update_origin = st_inventory_equal(&um, &m);
                st_manifest_free(&um);
            }
            if (reuse_update_origin) {
                say("versions/%s already present (installed by the in-app updater) and verified", m.version);
                if (vi.stale_record) {   /* R5: a setup record older than the in-app installation is stale: drop it */
                    char sr[ST_PATH];
                    mpath(sr, sizeof sr, prefix, m.version);
                    if (bbf_remove(sr) == BBF_OK) say("removed the stale setup record of %s (the in-app installation is the verified one)", m.version);
                }
            }
            else { bbf_strlcpy(vi.why, "in-app installed build differs from this bundle", sizeof vi.why); vi.state = ST_V_DAMAGED; }
        }
        if (reuse_update_origin) {}
        else if (vi.state == ST_V_INTACT && st_verify_tree(vd, &m, &e) == BBF_OK) say("versions/%s already present and verified", m.version);
        else if (have_act && referenced(&act, m.version)) {
            /* repair of the same (or pending) version: move the damaged copy aside, then stage a verified one. Renaming
             * fails while that version runs (Windows keeps the image open): nothing changes then. */
            char aside[ST_PATH + 16], busy[300];
            /* R0: renaming the parent of a running image succeeds on Windows 10+, so "rename fails while it runs" is
             * not a fence: probe first and refuse while anything runs from (or cannot be probed in) this version */
            if (st_tree_in_use(vd, busy, sizeof busy)) { say("cannot repair versions/%s while it is in use (%s); close Blueberry and run setup again", m.version, busy); rc = ST_EXIT_REFUSED; goto done_code; }
            snprintf(aside, sizeof aside, "%s.damaged", vd);
            if (bbf_exists(aside) && st_tree_in_use(aside, busy, sizeof busy)) { say("versions/%s.damaged is still in use (%s): refused", m.version, busy); rc = ST_EXIT_REFUSED; goto done_code; }
            bbf_rmtree(aside);
            say("installed versions/%s is damaged or differs (%s): repairing", m.version, vi.state == ST_V_INTACT ? e.message : vi.why);
            if (st_rename_dir(vd, aside) != BBF_OK) { say("cannot repair versions/%s while it is running", m.version); rc = ST_EXIT_REFUSED; goto done_code; }
        }
        else {
            char busy[300];
            if (st_tree_in_use(vd, busy, sizeof busy)) { say("unactivated versions/%s is in use (%s): refused", m.version, busy); rc = ST_EXIT_REFUSED; goto done_code; }
            say("discarding unactivated, unverifiable versions/%s (%s)", m.version, vi.state == ST_V_INTACT ? e.message : vi.why);
            bbf_rmtree(vd);
        }
    }
    if (!bbf_exists(vd)) {
        uint64_t freeb = 0;
        snprintf(staging, sizeof staging, "%s.staging", vd);
        if (bbf_disk_free_bytes(vers, &freeb) == BBF_OK && freeb < m.unpacked + 16u * 1024u * 1024u) {
            say("not enough free space: %llu bytes free, %llu needed", (unsigned long long)freeb, (unsigned long long)m.unpacked);
            rc = ST_EXIT_REFUSED; goto done_code;
        }
        bbf_rmtree(staging);
        if (bbf_mkdirs(staging) != BBF_OK) { say("cannot create %s", staging); rc = ST_EXIT_IO; goto done_code; }
        for (i = 0; i < m.nfiles; i++) {
            char from[ST_PATH], to[ST_PATH], parent[ST_PATH], *s1, *b1, *cut;
            pj(from, sizeof from, payload, m.files[i].path);
            pj(to, sizeof to, staging, m.files[i].path);
            bbf_strlcpy(parent, to, sizeof parent);
            s1 = strrchr(parent, '/'); b1 = strrchr(parent, '\\'); cut = s1 > b1 ? s1 : b1;
            if (cut) { *cut = 0; bbf_mkdirs(parent); }
            if ((rc = st_copy_file(from, to, &e)) != BBF_OK) { say("copy failed: %s", e.message); bbf_rmtree(staging); rc = ST_EXIT_IO; goto done_code; }
            if (i == 0) bbf_crash_point("setup.copy.partial");
        }
        if ((rc = st_verify_tree(staging, &m, &e)) != BBF_OK) { say("staged copy failed verification: %s", e.message); bbf_rmtree(staging); rc = ST_EXIT_VERIFY; goto done_code; }
        bbf_crash_point("setup.staged");
        if ((rc = st_rename_dir(staging, vd)) != BBF_OK) { say("atomic switch failed (%s)", bbf_status_name(rc)); bbf_rmtree(staging); rc = ST_EXIT_IO; goto done_code; }
        say("versions/%s staged, verified and switched atomically", m.version);
    }
    mpath(mp, sizeof mp, prefix, m.version);
    if (!reuse_update_origin) {   /* N5: persist exactly the verified bytes, then prove they landed */
        char *back = NULL;
        size_t bn = 0;
        if (bbf_write_file_atomic(mp, mbytes, mlen) != BBF_OK || bbf_read_file(mp, &back, &bn) != BBF_OK || bn != mlen || memcmp(back, mbytes, mlen)) {
            bbf_free(back);
            say("cannot record the verified manifest");
            rc = ST_EXIT_IO; goto done_code;
        }
        bbf_free(back);
    }
    bbf_crash_point("setup.switched");

    /* R2: before a trial is made pending, the installed launcher must be one that takes install.lock (a legacy launcher
     * could otherwise select and count the probe's trial). Replace it now; refuse while a legacy launcher runs. */
    if ((!strcmp(mode, "upgrade") || !strcmp(mode, "resume-pending")) && !launcher_lock_aware(prefix)) {
        char l[ST_PATH];
        pj(l, sizeof l, vd, LAUNCHER);
        if (!bbf_exists(l) || place_file(l, prefix, LAUNCHER, &e) != BBF_OK) {
            say("the installed launcher cannot coordinate with setup and cannot be replaced now (%s): %s", e.message[0] ? e.message : "missing in payload", LEGACY_REFUSAL);
            rc = ST_EXIT_REFUSED; goto done_code;
        }
        say("replaced the legacy launcher before the trial");
    }

    /* 5. activation (Core): first install -> current; upgrade -> pending trial confirmed by a healthy start */
    if (!strcmp(mode, "fresh")) rc = bbf_activation_init(prefix, m.version, &e);
    else if (!strcmp(mode, "upgrade")) rc = bbf_activation_set_pending(prefix, m.version, 0, &e);
    else rc = BBF_OK;
    if (rc != BBF_OK) { say("activation refused: %s", e.message); rc = exit_for(rc); goto done_code; }
    if (!strcmp(mode, "upgrade") || !strcmp(mode, "resume-pending")) {
        char pwhy[600] = "activation confirm failed";
        bbf_crash_point("setup.pending");
        if (health_probe(prefix, m.version, pwhy, sizeof pwhy) == BBF_OK && bbf_activation_confirm(prefix, m.version, &e) == BBF_OK) {
            say("health probe of %s passed: it is now current; %s is retained for rollback", m.version, act.current);
        } else {
            bbf_activation_fail(prefix, m.version, "post-install health probe failed", NULL);
            say("health probe of %s FAILED (%s): rolled back, %s stays current; %s is recorded as failed", m.version, pwhy, act.current, m.version);
            rc = ST_EXIT_REFUSED;
            goto done_code;
        }
    }
    bbf_crash_point("setup.activated");

    /* 6. launcher + setup copy at the prefix (atomic replace; identical files untouched) */
    {
        char l[ST_PATH], self[ST_PATH];
        pj(l, sizeof l, vd, LAUNCHER);
        if (!bbf_exists(l)) { say("payload has no %s", LAUNCHER); rc = ST_EXIT_VERIFY; goto done_code; }
        if ((rc = place_file(l, prefix, LAUNCHER, &e)) != BBF_OK) {
            char cur[ST_PATH];
            pj(cur, sizeof cur, prefix, LAUNCHER);
            if (!bbf_exists(cur)) { say("%s", e.message); rc = ST_EXIT_IO; goto done_code; }
            say("launcher kept (%s); the installed launcher is compatible (activation contract unchanged)", e.message);
        }
        if (st_self_path(self, sizeof self) == BBF_OK) {
            char inst[ST_PATH];
            pj(inst, sizeof inst, prefix, SETUP);
            if (strcmp(self, inst) && (rc = place_file(self, prefix, SETUP, &e)) != BBF_OK) say("setup copy not updated (%s)", e.message);
        }
    }
    bbf_crash_point("setup.launcher");
    if ((rc = write_receipt(prefix, &m, data_root, mode, &e)) != BBF_OK) { say("%s", e.message); rc = ST_EXIT_IO; goto done_code; }
    if ((rc = reg_update(prefix, m.version, tree_kb(&m), &e)) != BBF_OK) { say("%s", e.message); rc = ST_EXIT_IO; goto done_code; }
    bbf_crash_point("setup.registered");
    BBF_STRUCT_INIT_HEADER(act, bbf_activation, 1);
    bbf_activation_read(prefix, &act, NULL);
    say("start: \"%s%c%s\"", prefix, bbf_platform_tag()[0] == 'w' ? '\\' : '/', LAUNCHER);
    snprintf(detail, sizeof detail, "version=%s mode=%s current=%s pending=%s previous=%s", m.version, mode, act.current,
             act.pending[0] ? act.pending : "-", act.previous[0] ? act.previous : "-");
    bbf_file_unlock(lk);
    if (o->essentials || o->download_essentials) {   /* PRV-R03: only on the user's explicit request */
        char pw[400] = "";
        size_t dl = strlen(detail);
        if (run_provision(prefix, act.current[0] ? act.current : m.version, o, pw, sizeof pw) != BBF_OK) {
            say("Blueberry is installed, but essential media was NOT provisioned: %s. Open Settings > Packages > Essential media to repair, or rerun with \"provision\".", pw);
            snprintf(detail + dl, sizeof detail - dl, " essentials=failed");
            st_manifest_free(&m);
            bbf_free(mbytes);
            return result("install", ST_EXIT_PARTIAL, detail);
        }
        snprintf(detail + dl, sizeof detail - dl, " essentials=ready");
    }
    st_manifest_free(&m);
    bbf_free(mbytes);
    return result("install", ST_EXIT_OK, detail);
done_code:
    bbf_file_unlock(lk);
    snprintf(detail, sizeof detail, "version=%s", m.version);
    st_manifest_free(&m);
    bbf_free(mbytes);
    return result("install", rc, detail);
}

/* ------------------------------------------------------------------ uninstall
 * PH09-REL-I02 (B2, B3). Nothing is deleted until every fence below has passed:
 *  identity   - <prefix>/install.json is this product's receipt and records THIS prefix (canonical comparison), the
 *               prefix is local, not a link, not a drive or profile root, and does not overlap the user data root;
 *  in use     - no process runs from, and no image is mapped below, the prefix (fail-closed probe, N2);
 *  lock       - the installation lock is held (no launcher start, no in-app update, no other setup);
 *  data       - with --remove-user-data: the data root is the resolved per-user root of this profile, named exactly
 *               Blueberry / blueberry directly below %LOCALAPPDATA% / $XDG_DATA_HOME, not a link, equal to the
 *               receipt's user_data_root, and no Blueberry process runs anywhere.
 * Deletion boundary (documented in RELEASE_ENGINEERING.md §10): program files are the version directories, the setup
 * records and the named Core/update-manager files (activation record and lock, update-state.json, the update
 * manager's packages-db-before-<v>.bak registry backups and the atomic-writer temporaries of those files); user data
 * is the application-owned subdirectories of the data root (user, packages, shared, cache, temp, logs, backups -
 * including every workspace backup copy -, app, exports). Anything else is reported and kept; the folders are removed
 * only when nothing unrelated is left. The registry entry is removed only when its InstallLocation is this prefix. */
static const char *const k_prog_files[] = { LAUNCHER, "activation.json", "activation.lock", "update-state.json",
                                            LAUNCHER ".setup-new", SETUP ".setup-new", "setup.lock", NULL };
static const char *const k_data_dirs[] = { "user", "packages", "shared", "cache", "temp", "logs", "backups", "app", "exports", NULL };

static int hexrun(const char *s, size_t n) { size_t i; if (!n) return 0; for (i = 0; i < n; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0; return 1; }
/* "<owned>.<hex pid>-<hex n>.tmp" (bbf_write_file_atomic temporaries) */
static int atomic_tmp_of(const char *name, const char *owned) {
    size_t on = strlen(owned), n = strlen(name);
    const char *t, *dash;
    if (n <= on + 6 || strncmp(name, owned, on) || name[on] != '.' || strcmp(name + n - 4, ".tmp")) return 0;
    t = name + on + 1;
    dash = strchr(t, '-');
    return dash && dash < name + n - 4 && hexrun(t, (size_t)(dash - t)) && hexrun(dash + 1, (size_t)(name + n - 4 - dash - 1));
}
static int owned_prefix_file(const char *name) {
    int i;
    size_t n = strlen(name);
    for (i = 0; k_prog_files[i]; i++) if (!strcmp(name, k_prog_files[i]) || atomic_tmp_of(name, k_prog_files[i])) return 1;
    if (!strcmp(name, "install.json") || atomic_tmp_of(name, "install.json")) return 1;
    /* the update manager's pre-update registry backups (bbf_update apply, CR3-01) */
    if (n > 24 && !strncmp(name, "packages-db-before-", 19) && !strcmp(name + n - 4, ".bak")) {
        char v[64];
        size_t vn = n - 19 - 4;
        if (vn < sizeof v) { memcpy(v, name + 19, vn); v[vn] = 0; if (bbf_version_package_valid(v)) return 1; }
    }
    return 0;
}

typedef struct rm_ctx { const char *dir; int kept, partial; char kept_names[400]; } rm_ctx;
static void note_kept(rm_ctx *c, const char *name) {
    size_t l = strlen(c->kept_names);
    c->kept++;
    if (l + strlen(name) + 3 < sizeof c->kept_names) snprintf(c->kept_names + l, sizeof c->kept_names - l, "%s%s", l ? ", " : "", name);
}
static int rm_prefix_entry(void *user, const char *rel, int is_dir, bbf_error *err) {
    rm_ctx *c = (rm_ctx *)user;
    char full[ST_PATH];
    (void)err;
    pj(full, sizeof full, c->dir, rel);
    if (!full[0]) { c->partial = 1; return BBF_OK; }
    if (!strcmp(rel, "install.json") || !strcmp(rel, SETUP) || !strcmp(rel, ST_LOCK_NAME)) return BBF_OK;   /* last */
    if (is_dir && (!strcmp(rel, "manifests") || !strcmp(rel, "versions") || !strcmp(rel, "versions.removing"))) {
        if (bbf_rmtree(full) != BBF_OK) { c->partial = 1; say("could not remove %s", rel); }
        return BBF_OK;
    }
    if (!is_dir && owned_prefix_file(rel)) {
        if (bbf_remove(full) != BBF_OK) { c->partial = 1; say("could not remove %s", rel); }
        return BBF_OK;
    }
    note_kept(c, rel);
    return BBF_OK;
}
/* containment: the tree to delete holds no link / reparse point at any level (st_walk refuses them) */
static int no_links(void *u, const char *rel, int d, bbf_error *e) { (void)u; (void)rel; (void)d; (void)e; return BBF_OK; }
static int contained(const char *dir, char *why, size_t cap) {
    bbf_error e;
    memset(&e, 0, sizeof e);
    if (!bbf_exists(dir)) return 1;
    if (bbf_path_is_link(dir) == 1) { snprintf(why, cap, "%s is a link", dir); return 0; }
    if (st_walk(dir, no_links, NULL, &e) != BBF_OK) { bbf_strlcpy(why, e.message, cap); return 0; }
    return 1;
}

static const char *base_name(const char *p) {
    const char *s = strrchr(p, '/'), *b = strrchr(p, '\\');
    const char *c = s > b ? s : b;
    return c ? c + 1 : p;
}
static void parent_of(const char *p, char *out, size_t cap) {
    char *s, *b, *c;
    bbf_strlcpy(out, p, cap);
    s = strrchr(out, '/'); b = strrchr(out, '\\'); c = s > b ? s : b;
    if (c) *c = 0; else out[0] = 0;
}
/* B3: the data fence. data_root is the resolved per-user root; expected = receipt's record (may be NULL) */
static int data_fence(const char *data_root, const char *prefix, const char *expected, char *why, size_t cap) {
    char parent[ST_PATH], busy[300];
    const char *bn = base_name(data_root);
#if defined(_WIN32)
    const char *want = "Blueberry";
    const char *envv = getenv("LOCALAPPDATA");
#else
    const char *want = "blueberry";
    const char *envv = getenv("XDG_DATA_HOME");
#endif
    parent_of(data_root, parent, sizeof parent);
    if (strcmp(bn, want)) { snprintf(why, cap, "user data root %s is not named %s", data_root, want); return 0; }
    if (envv && *envv && !st_same_path(parent, envv)) { snprintf(why, cap, "user data root %s is not directly below the per-user data folder", data_root); return 0; }
    if (bbf_path_is_link(data_root) == 1) { snprintf(why, cap, "user data root %s is a link", data_root); return 0; }
    if (prefix && (st_same_path(prefix, data_root) || st_path_below(prefix, data_root) || st_path_below(data_root, prefix))) {
        snprintf(why, cap, "user data root %s overlaps the install folder", data_root); return 0;
    }
    if (expected && !st_same_path(expected, data_root)) {
        snprintf(why, cap, "user data root %s differs from the root this installation recorded (%s)", data_root, expected); return 0;
    }
    if (st_any_product_running(busy, sizeof busy)) { bbf_strlcpy(why, busy, cap); return 0; }
    return 1;
}
static int remove_user_data(const char *data_root, int *kept, char *kept_names, size_t kcap) {
    int i, partial = 0;
    *kept = 0;
    if (!bbf_exists(data_root)) return 0;
    for (i = 0; k_data_dirs[i]; i++) {
        char d[ST_PATH];
        pj(d, sizeof d, data_root, k_data_dirs[i]);
        if (!d[0] || !bbf_exists(d)) continue;
        /* a link at the top of an owned directory is removed as a link only (bbf_rmtree never follows links) */
        if (bbf_rmtree(d) != BBF_OK) { partial = 1; say("could not remove all of %s", k_data_dirs[i]); }
    }
    if (st_dir_empty(data_root)) { if (bbf_rmtree(data_root) != BBF_OK) partial = 1; }
    else { *kept = 1; bbf_strlcpy(kept_names, "unrelated entries", kcap); }
    return partial;
}

static int cmd_uninstall(const opts *o) {
    char prefix[ST_PATH], data_root[ST_PATH], removing[ST_PATH], vers[ST_PATH], self[ST_PATH], inst_setup[ST_PATH], why[400], detail[600];
    bbf_file_lock *lk = NULL;
    bbf_error e;
    receipt rc_;
    int rc, partial = 0, self_inside = 0, data_kept_unrelated = 0, data_done = 0;
    const char *data_state = "kept";
    memset(&e, 0, sizeof e);
    if ((rc = default_prefix(prefix, sizeof prefix, data_root, sizeof data_root)) != BBF_OK) return result("uninstall", ST_EXIT_IO, "stage=paths");
    if (o->prefix) bbf_strlcpy(prefix, o->prefix, sizeof prefix);
    pj(inst_setup, sizeof inst_setup, prefix, SETUP);
    self_inside = st_self_path(self, sizeof self) == BBF_OK && st_same_path(self, inst_setup);
    if (self_inside && !o->wait_pid) {
        /* a running .exe cannot delete itself: continue from a temporary copy that waits for this process to exit */
        char tmpd[ST_PATH], tmpexe[ST_PATH], name[64], pid[32];
        const char *args[8];
        int n = 0;
        if (st_temp_dir(tmpd, sizeof tmpd) != BBF_OK) return result("uninstall", ST_EXIT_IO, "stage=temp");
        snprintf(name, sizeof name, "blueberry-uninstall-%lu" EXE, (unsigned long)bbf_process_id());
        pj(tmpexe, sizeof tmpexe, tmpd, name);
        if (st_copy_file(self, tmpexe, &e) != BBF_OK) { say("%s", e.message); return result("uninstall", ST_EXIT_IO, "stage=temp"); }
        snprintf(pid, sizeof pid, "%lu", (unsigned long)bbf_process_id());
        args[n++] = "uninstall"; args[n++] = "--prefix"; args[n++] = prefix; args[n++] = "--wait-pid"; args[n++] = pid;
        if (o->remove_user_data) args[n++] = "--remove-user-data";
        if ((rc = bbf_process_spawn(tmpexe, args, n, 0, NULL, &e)) != BBF_OK) { say("cannot continue uninstall: %s", e.message); return result("uninstall", ST_EXIT_IO, "stage=relaunch"); }
        say("uninstall continues from %s after this process exits", tmpexe);
        return result("uninstall", ST_EXIT_OK, "stage=relaunched");
    }
    if (o->wait_pid && bbf_process_wait_exit((uint32_t)o->wait_pid, 60000) != BBF_OK) return result("uninstall", ST_EXIT_REFUSED, "stage=wait");

    if (!bbf_exists(prefix)) {
        /* nothing installed here: the registration is removed only when it names this prefix */
        if (st_reg_delete_if_location(prefix) == BBF_E_CONFLICT) say("the Apps & features entry belongs to another installation: left unchanged");
        say("nothing installed at %s", prefix);
        if (o->remove_user_data) {
            if (!data_fence(data_root, NULL, NULL, why, sizeof why)) { say("user data NOT removed: %s", why); return result("uninstall", ST_EXIT_REFUSED, "stage=data_fence user_data=kept"); }
        }
    } else {
        /* identity (B2) */
        read_receipt(prefix, &rc_);
        if (!rc_.ok) { say("%s at %s: not removing a folder this setup cannot identify as its installation", rc_.why, prefix); return result("uninstall", ST_EXIT_REFUSED, "stage=identity"); }
        if (!st_same_path(rc_.prefix, prefix)) { say("the receipt at %s records another install folder (%s): refused", prefix, rc_.prefix); return result("uninstall", ST_EXIT_REFUSED, "stage=identity"); }
        if (bbf_path_is_link(prefix) == 1 || bbf_path_is_local(prefix, &e) != BBF_OK || !strcmp(base_name(prefix), "") ||
            st_same_path(prefix, data_root) || st_path_below(data_root, prefix) || st_path_below(prefix, data_root)) {
            say("install folder %s is a link, not local, a root, or overlaps the user data root: refused", prefix);
            return result("uninstall", ST_EXIT_REFUSED, "stage=containment");
        }
        {
            char par[ST_PATH];
            parent_of(prefix, par, sizeof par);
            if (!par[0] || st_same_path(prefix, par) || strlen(par) < 4) { say("install folder %s is a filesystem root: refused", prefix); return result("uninstall", ST_EXIT_REFUSED, "stage=containment"); }
        }
        if (o->remove_user_data && !data_fence(data_root, prefix, rc_.data, why, sizeof why)) {
            say("user data removal refused: %s; nothing was removed", why);
            return result("uninstall", ST_EXIT_REFUSED, "stage=data_fence");
        }
        if (lock_install(prefix, &lk, why, sizeof why) != BBF_OK) { say("%s", why); return result("uninstall", ST_EXIT_REFUSED, "stage=lock"); }
        pj(vers, sizeof vers, prefix, "versions");
        pj(removing, sizeof removing, prefix, "versions.removing");
        if (!contained(vers, why, sizeof why) || !contained(removing, why, sizeof why)) {
            bbf_file_unlock(lk);
            say("program files are not contained (%s): nothing was removed", why);
            return result("uninstall", ST_EXIT_REFUSED, "stage=containment");
        }
        if (st_tree_in_use(prefix, why, sizeof why)) {
            bbf_file_unlock(lk);
            say("Blueberry is running from %s or cannot be probed (%s): close it and run uninstall again; nothing was removed", prefix, why);
            return result("uninstall", ST_EXIT_REFUSED, "stage=in_use");
        }
        if (bbf_exists(vers)) {
            if (bbf_exists(removing)) bbf_rmtree(removing);
            if ((rc = st_rename_dir(vers, removing)) != BBF_OK) {
                bbf_file_unlock(lk);
                say("Blueberry appears to be running (%s): close it and run uninstall again; nothing was removed", bbf_status_name(rc));
                return result("uninstall", ST_EXIT_REFUSED, "stage=fence");
            }
            /* R0: the rename is not a fence on Windows 10+ (a running image's parent can be renamed); close the window
             * between the probe and the rename by probing again and putting the folder back when anything runs */
            if (st_tree_in_use(removing, why, sizeof why)) {
                int back = st_rename_dir(removing, vers);
                bbf_file_unlock(lk);
                say("Blueberry started while uninstalling (%s): %s; nothing was removed", why, back == BBF_OK ? "versions restored" : "versions are kept in versions.removing");
                return result("uninstall", ST_EXIT_REFUSED, "stage=in_use");
            }
        }
        bbf_crash_point("uninstall.fenced");
        if (st_reg_delete_if_location(prefix) == BBF_E_CONFLICT) say("the Apps & features entry belongs to another installation: left unchanged");
        bbf_crash_point("uninstall.unregistered");
        {
            rm_ctx c;
            memset(&c, 0, sizeof c);
            c.dir = prefix;
            st_list(prefix, rm_prefix_entry, &c, &e);
            partial |= c.partial;
            if (!self_inside && bbf_exists(inst_setup) && bbf_remove(inst_setup) != BBF_OK) { partial = 1; say("could not remove %s", SETUP); }
            say("program files removed from %s%s", prefix, partial ? " (partially)" : "");
            /* R3: user data is removed only after a COMPLETE program removal, with the fence re-checked immediately
             * before deletion while the installation lock is still held (no launcher can start meanwhile) */
            if (o->remove_user_data) {
                if (partial) { say("user data NOT removed: program removal was partial (something may still be running)"); data_state = "kept_partial"; }
                else if (!data_fence(data_root, prefix, rc_.data, why, sizeof why)) { say("user data NOT removed: %s", why); data_state = "kept_fence"; partial = 1; }
                else {
                    char kn[64] = "";
                    int kept = 0;
                    if (remove_user_data(data_root, &kept, kn, sizeof kn)) { partial = 1; say("could not remove all user data at %s", data_root); }
                    else say("user data removed at %s (explicitly requested)%s", data_root, kept ? "; unrelated entries were kept" : "");
                    data_kept_unrelated = kept;
                    data_state = "removed";
                }
            }
            bbf_file_unlock(lk);
            lk = NULL;
            {   /* the receipt and the lock go last: an interrupted uninstall stays identifiable and can be completed */
                char d[ST_PATH];
                if (!partial) { pj(d, sizeof d, prefix, "install.json"); bbf_remove(d); }
                pj(d, sizeof d, prefix, ST_LOCK_NAME);
                bbf_remove(d);
            }
            if (c.kept) say("kept %s: it contains files setup did not install (%s)", prefix, c.kept_names);
            else if (st_dir_empty(prefix)) bbf_rmtree(prefix);
        }
        data_done = 1;
    }
    if (o->remove_user_data && !data_done) {
        /* nothing installed at this prefix: there is no installation lock; the fence is re-checked immediately before */
        char kn[64] = "";
        int kept = 0;
        if (!data_fence(data_root, NULL, NULL, why, sizeof why)) { say("user data NOT removed: %s", why); return result("uninstall", ST_EXIT_REFUSED, "stage=data_fence user_data=kept"); }
        if (remove_user_data(data_root, &kept, kn, sizeof kn)) { partial = 1; say("could not remove all user data at %s", data_root); }
        else say("user data removed at %s (explicitly requested)%s", data_root, kept ? "; unrelated entries were kept" : "");
        data_kept_unrelated = kept;
        data_state = "removed";
    } else if (!o->remove_user_data) {
        say("user data kept at %s (use --remove-user-data to delete it)", data_root);
    }
    snprintf(detail, sizeof detail, "user_data=%s%s", data_state, data_kept_unrelated ? " unrelated_kept=yes" : "");
    return result("uninstall", partial ? ST_EXIT_PARTIAL : ST_EXIT_OK, detail);
}

/* ------------------------------------------------------------------ rollback / recover / status */
static int cmd_rollback(const opts *o) {
    char prefix[ST_PATH], data_root[ST_PATH], detail[256];
    bbf_activation a;
    bbf_error e;
    int rc;
    memset(&e, 0, sizeof e);
    if (default_prefix(prefix, sizeof prefix, data_root, sizeof data_root) != BBF_OK) return result("rollback", ST_EXIT_IO, NULL);
    if (o->prefix) bbf_strlcpy(prefix, o->prefix, sizeof prefix);
    {
        bbf_file_lock *lk = NULL;
        char why[300];
        st_vinfo vi;
        BBF_STRUCT_INIT_HEADER(a, bbf_activation, 1);
        if (bbf_activation_read(prefix, &a, &e) != BBF_OK) { say("rollback refused: %s", e.message); return result("rollback", ST_EXIT_REFUSED, NULL); }
        if (a.previous[0] && st_version_verify(prefix, a.previous, &vi) != ST_V_INTACT) {
            say("rollback refused: retained %s is not intact (%s)", a.previous, vi.why);
            return result("rollback", ST_EXIT_REFUSED, "stage=verify");
        }
        if (lock_install(prefix, &lk, why, sizeof why) != BBF_OK) { say("%s", why); return result("rollback", ST_EXIT_REFUSED, "stage=lock"); }
        if (legacy_active(prefix, why, sizeof why)) { bbf_file_unlock(lk); say("%s: %s", why, LEGACY_REFUSAL); return result("rollback", ST_EXIT_REFUSED, "stage=legacy_active"); }
        rc = bbf_activation_recover_previous(prefix, &e);
        bbf_file_unlock(lk);
    }
    if (rc != BBF_OK) { say("rollback refused: %s", e.message); return result("rollback", exit_for(rc) == ST_EXIT_VERIFY ? ST_EXIT_REFUSED : exit_for(rc), NULL); }
    BBF_STRUCT_INIT_HEADER(a, bbf_activation, 1);
    bbf_activation_read(prefix, &a, NULL);
    reg_update(prefix, a.current, 0, NULL);
    say("rolled back from %s to the retained known-good %s; user data unchanged (installer upgrades never migrate data)", a.rolled_back_from, a.current);
    snprintf(detail, sizeof detail, "current=%s rolled_back_from=%s", a.current, a.rolled_back_from);
    return result("rollback", ST_EXIT_OK, detail);
}

/* B1: one verifier for both origins (setup_verify.c). 1 = intact; *nometa = no metadata at all */
static int version_intact(const char *prefix, const char *ver, char *why, size_t cap) {
    st_vinfo vi;
    st_version_verify(prefix, ver, &vi);
    if (vi.state != ST_V_INTACT) bbf_strlcpy(why, vi.why, cap);
    return vi.state == ST_V_INTACT;
}

static int cmd_recover(const opts *o) {
    char prefix[ST_PATH], data_root[ST_PATH], why[300], detail[300];
    bbf_activation a;
    bbf_error e;
    bbf_file_lock *lk = NULL;
    st_vinfo cv;
    int rc, actions = 0;
    memset(&e, 0, sizeof e);
    if (default_prefix(prefix, sizeof prefix, data_root, sizeof data_root) != BBF_OK) return result("recover", ST_EXIT_IO, NULL);
    if (o->prefix) bbf_strlcpy(prefix, o->prefix, sizeof prefix);
    if (!bbf_exists(prefix)) return result("recover", ST_EXIT_OK, "installed=no");
    {
        char lwhy[300];
        if (lock_install(prefix, &lk, lwhy, sizeof lwhy) != BBF_OK) { say("%s", lwhy); return result("recover", ST_EXIT_REFUSED, "stage=lock"); }
        if (legacy_active(prefix, lwhy, sizeof lwhy)) { bbf_file_unlock(lk); say("%s: %s", lwhy, LEGACY_REFUSAL); return result("recover", ST_EXIT_REFUSED, "stage=legacy_active"); }
    }
    actions += sweep_leftovers(prefix);
    BBF_STRUCT_INIT_HEADER(a, bbf_activation, 1);
    rc = bbf_activation_read(prefix, &a, &e);
    if (rc == BBF_E_NOT_FOUND) { bbf_file_unlock(lk); say("no activation record: nothing activated (run install to complete)"); return result("recover", ST_EXIT_OK, "activation=none"); }
    if (rc != BBF_OK) { bbf_file_unlock(lk); say("activation record malformed (%s); reinstall required", e.message); return result("recover", ST_EXIT_IO, NULL); }
    if (a.pending[0] && !version_intact(prefix, a.pending, why, sizeof why)) {
        say("pending %s is damaged (%s): rolled back", a.pending, why);
        bbf_activation_fail(prefix, a.pending, "setup recover: damaged pending version", NULL);
        actions++;
        bbf_activation_read(prefix, &a, NULL);
    }
    {   /* R5: a stale setup record next to a verified in-app installation is removed (never a reason to roll back) */
        const char *vs[3];
        int k;
        vs[0] = a.current; vs[1] = a.pending; vs[2] = a.previous;
        for (k = 0; k < 3; k++) {
            st_vinfo sv;
            char sr[ST_PATH];
            if (!vs[k][0] || st_version_verify(prefix, vs[k], &sv) != ST_V_INTACT || !sv.stale_record) continue;
            mpath(sr, sizeof sr, prefix, vs[k]);
            if (bbf_remove(sr) == BBF_OK) { actions++; say("removed the stale setup record of %s (verified in-app installation kept)", vs[k]); }
        }
    }
    if (!a.pending[0] && st_version_verify(prefix, a.current, &cv) == ST_V_NOMETA) {
        /* cannot be verified either way: never switch versions on an undecidable result (fail-closed = no change) */
        bbf_file_unlock(lk);
        say("current %s carries no verification metadata (%s): nothing changed; reinstall the bundle to repair", a.current, cv.why);
        return result("recover", ST_EXIT_VERIFY, "current=unverifiable");
    }
    if (!a.pending[0] && cv.state == ST_V_DAMAGED) {
        bbf_strlcpy(why, cv.why, sizeof why);
        say("current %s is damaged (%s)", a.current, why);
        if (a.previous[0] && version_intact(prefix, a.previous, why, sizeof why) && bbf_activation_recover_previous(prefix, &e) == BBF_OK) {
            actions++;
            bbf_activation_read(prefix, &a, NULL);
            say("recovered to retained known-good %s", a.current);
        } else {
            bbf_file_unlock(lk);
            say("no intact previous version: reinstall the bundle to repair");
            return result("recover", ST_EXIT_VERIFY, "current=damaged");
        }
    }
    {   /* launcher missing or damaged -> restore it from the current version (its own verified copy) */
        char l[ST_PATH], vd[ST_PATH], src[ST_PATH];
        pj(l, sizeof l, prefix, LAUNCHER);
        vdir(vd, sizeof vd, prefix, a.current);
        pj(src, sizeof src, vd, LAUNCHER);
        if (bbf_exists(src) && !st_files_equal(src, l) && place_file(src, prefix, LAUNCHER, &e) == BBF_OK) { actions++; say("launcher restored from versions/%s", a.current); }
    }
    {
        char rv[64];
        if (st_reg_read_version(rv, sizeof rv) != BBF_OK && bbf_platform_tag()[0] == 'w') { reg_update(prefix, a.current, 0, NULL); actions++; say("registration restored"); }
    }
    bbf_file_unlock(lk);
    snprintf(detail, sizeof detail, "actions=%d current=%s pending=%s previous=%s", actions, a.current, a.pending[0] ? a.pending : "-", a.previous[0] ? a.previous : "-");
    return result("recover", ST_EXIT_OK, detail);
}

typedef struct vlist { char out[4096]; size_t n; const char *prefix; } vlist;
static int list_ver(void *user, const char *rel, int is_dir, bbf_error *err) {
    vlist *l = (vlist *)user;
    char why[300];
    (void)err;
    if (!is_dir) return BBF_OK;
    if (!bbf_version_package_valid(rel)) {
        l->n += (size_t)snprintf(l->out + l->n, sizeof l->out - l->n, "%s{\"dir\":\"%s\",\"kind\":\"leftover\"}", l->n ? "," : "", rel);
    } else {
        st_vinfo vi;
        (void)why;
        st_version_verify(l->prefix, rel, &vi);
        l->n += (size_t)snprintf(l->out + l->n, sizeof l->out - l->n, "%s{\"version\":\"%s\",\"verified\":%s,\"state\":\"%s\",\"origin\":\"%s\",\"channel\":\"%s\",\"trust\":\"%s\",\"lock_aware\":%s,\"stale_setup_record\":%s}",
                                 l->n ? "," : "", rel, vi.state == ST_V_INTACT ? "true" : "false",
                                 vi.state == ST_V_INTACT ? "intact" : vi.state == ST_V_DAMAGED ? "damaged" : "unverifiable", vi.origin, vi.channel,
                                 vi.trust, vi.lock_aware ? "true" : "false", vi.stale_record ? "true" : "false");
    }
    if (l->n >= sizeof l->out) l->n = sizeof l->out - 1;
    return BBF_OK;
}
static int cmd_status(const opts *o) {
    char prefix[ST_PATH], data_root[ST_PATH], vers[ST_PATH], reg[64], l[ST_PATH];
    bbf_activation a;
    vlist vl;
    bbf_error e;
    int have, i;
    memset(&e, 0, sizeof e);
    if (default_prefix(prefix, sizeof prefix, data_root, sizeof data_root) != BBF_OK) return result("status", ST_EXIT_IO, NULL);
    if (o->prefix) bbf_strlcpy(prefix, o->prefix, sizeof prefix);
    BBF_STRUCT_INIT_HEADER(a, bbf_activation, 1);
    have = bbf_activation_read(prefix, &a, &e) == BBF_OK;
    memset(&vl, 0, sizeof vl);
    vl.prefix = prefix;
    pj(vers, sizeof vers, prefix, "versions");
    if (bbf_exists(vers)) st_list(vers, list_ver, &vl, &e);
    pj(l, sizeof l, prefix, LAUNCHER);
    st_reg_read_version(reg, sizeof reg);
    printf("{\"installed\":%s,\"activation\":", have ? "true" : "false");
    if (have) {
        printf("{\"current\":\"%s\",\"pending\":\"%s\",\"previous\":\"%s\",\"attempts\":%d,\"max_attempts\":%d,\"last_event\":\"%s\",\"rolled_back_from\":\"%s\",\"failed\":[",
               a.current, a.pending, a.previous, a.attempts, a.max_attempts, bbf_activation_event_name(a.last_event), a.rolled_back_from);
        for (i = 0; i < a.failed_count && i < BBF_ACTIVATION_MAX_FAILED; i++) printf("%s\"%s\"", i ? "," : "", a.failed[i]);
        printf("]}");
    } else printf("null");
    printf(",\"versions\":[%s],\"launcher\":%s,\"registered_version\":\"%s\",\"user_data_exists\":%s}\n", vl.out,
           bbf_exists(l) ? "true" : "false", reg, bbf_exists(data_root) ? "true" : "false");
    return ST_EXIT_OK;
}

static int cmd_verify(const opts *o) {
    char src[ST_PATH], man[ST_PATH], payload[ST_PATH], detail[200];
    st_manifest m;
    bbf_error e;
    memset(&e, 0, sizeof e);
    bbf_strlcpy(src, o->source ? o->source : bbf_exe_dir(), sizeof src);
    pj(man, sizeof man, src, "release-manifest.json");
    pj(payload, sizeof payload, src, "payload");
    if (st_manifest_load(man, &m, &e) != BBF_OK) { say("manifest rejected: %s", e.message); return result("verify", ST_EXIT_VERIFY, "stage=manifest"); }
    {
        char why[300];
        if (channel_policy(&m, why, sizeof why) != BBF_OK) { say("%s", why); st_manifest_free(&m); return result("verify", ST_EXIT_VERIFY, "stage=trust"); }
    }
    if (st_verify_tree(payload, &m, &e) != BBF_OK) { say("payload rejected: %s", e.message); st_manifest_free(&m); return result("verify", ST_EXIT_VERIFY, "stage=payload"); }
    snprintf(detail, sizeof detail, "version=%s files=%d bytes=%llu signed=no", m.version, m.nfiles, (unsigned long long)m.unpacked);
    st_manifest_free(&m);
    return result("verify", ST_EXIT_OK, detail);
}

int main(int argc, char **argv) {
    opts o;
    const char *cmd;
    int i;
    memset(&o, 0, sizeof o);
    bbf_platform_init(NULL);
    if (argc < 2) {
        /* PRV-R03-D01: started without arguments (double-click in Explorer) = the ordinary install, which includes the
         * Functional Core: essential media from a verified "packages" folder beside setup when present (packages the
         * owner already acquired), otherwise from the public package index. A failure keeps the installed core and
         * says how Blueberry offers the essentials again at first start (Overview / Packages). */
        char pk[ST_PATH];
        int rc;
        pj(pk, sizeof pk, bbf_exe_dir(), "packages");
        if (bbf_exists(pk)) o.essentials = pk; else o.download_essentials = 1;
        rc = cmd_install(&o);
        if (rc == ST_EXIT_PARTIAL)
            say("Essential media can be installed later from Blueberry itself: Overview > Set up essential media, or Settings > Packages & resources > Essential media.");
#ifdef _WIN32
        if (_isatty(_fileno(stdin))) { say("Press Enter to close."); (void)getchar(); }
#endif
        return rc;
    }
    cmd = argv[1];
    if (!strcmp(cmd, "--version")) {
        printf("blueberry-setup release=%s build=%s platform=%s channel=%s trust=%s signed=no\n", BB_RELEASE_VERSION, BB_BUILD_ID, bbf_platform_tag(), BB_DIST_CHANNEL, BB_TRUST_MODE);
        return 0;
    }
    for (i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "--source") && i + 1 < argc) o.source = argv[++i];
        else if (!strcmp(argv[i], "--prefix") && i + 1 < argc) o.prefix = argv[++i];
        else if (!strcmp(argv[i], "--remove-user-data")) o.remove_user_data = 1;
        else if (!strcmp(argv[i], "--wait-pid") && i + 1 < argc) o.wait_pid = strtoul(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--quiet")) g_quiet = 1;
        else if (!strcmp(argv[i], "--essentials") && i + 1 < argc) o.essentials = argv[++i];   /* PRV-R03 */
        else if (!strcmp(argv[i], "--download-essentials")) o.download_essentials = 1;      /* PRV-R03 */
        else goto usage;
    }
    if (!strcmp(cmd, "install")) return cmd_install(&o);
    if (!strcmp(cmd, "uninstall")) return cmd_uninstall(&o);
    if (!strcmp(cmd, "rollback")) return cmd_rollback(&o);
    if (!strcmp(cmd, "recover")) return cmd_recover(&o);
    if (!strcmp(cmd, "status")) return cmd_status(&o);
    if (!strcmp(cmd, "verify")) return cmd_verify(&o);
    if (!strcmp(cmd, "provision")) return cmd_provision(&o);
usage:
    fprintf(stderr, "usage: blueberry-setup install [--source DIR] [--prefix DIR] [--essentials DIR | --download-essentials] |\n"
                    "       provision (--essentials DIR | --download-essentials) [--prefix DIR] | uninstall [--prefix DIR] [--remove-user-data] |\n"
                    "       rollback [--prefix DIR] | recover [--prefix DIR] | status [--prefix DIR] | verify [--source DIR] | --version\n");
    return ST_EXIT_USAGE;
}
