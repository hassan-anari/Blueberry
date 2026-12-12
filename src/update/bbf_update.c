/* Core update manager — public contract bbf_update.h (contract v1.2.0, PH02-CR-002 D-07). Owner: D-PACKAGES.
 * GitHub Releases discovery, signed update manifest, staging into a NEW versions/<v>/ directory, active-job deferral,
 * data backup, then Core's versioned activation (bbf_activation.h, D-08): apply -> bbf_activation_set_pending; the
 * launcher's bbf_activation_select counts trial attempts and rolls back; health_ok -> bbf_activation_confirm;
 * health_failed -> bbf_activation_fail; last-known-good -> bbf_activation_recover_previous. D keeps only its policy
 * state in <app_root>/update-state.json (available release, staged version, backups, restore plan, failed versions,
 * backoff, recorded version directories); WHICH version runs is Core's activation record.
 * Rollback restores are a persisted plan of individually atomic, idempotent steps (packages.db first, then workspace
 * data), resumed at the next start until every step is done (bbf_pkgreg.h). A downgrade across the DEC-011 registry
 * migration (target manifest registry_format lower than this installation's) is refused.
 * Network only through pkg_net.c (bbf_net); D never authorizes network access itself. Reuses D's verifier, safe
 * streaming extraction and inventory check. */
#include "bbf_update_internal.h"
#include "bbf/bbf_activation.h"
#include "bbf/bbf_file.h"
#include <stdio.h>
#include <string.h>

#define BBU_MAX_RELEASES_BYTES (1024u * 1024u)
#define BBU_DAY_MS 86400000LL

struct bbf_update {
    char root[PKG_PATH_MAX], versions[PKG_PATH_MAX], temp[PKG_PATH_MAX], state_path[PKG_PATH_MAX];
    char running[PKG_VER_MAX], platform[32], url[PKG_PATH_MAX];
    uint32_t core_api;
    int64_t interval;
    int max_attempts;
    int activation_ok;              /* an activation record exists (or was created) for app_root */
    bbf_update_hooks hooks;
    bbf_pkgmgr *pm;
    const pkg_trust *trust;
    const bbf_transport *tr;        /* test-trust library only (bbf_update__set_transport); production: bbf_net */
    cJSON *st;
};

const char *bbf_update_state_name(int s) {
    static const char *n[] = { "idle", "available", "staged", "pending_restart", "trial", "updated", "rolled_back", "failed" };
    return s >= 0 && s <= BBF_UPD_FAILED ? n[s] : "unknown";
}
static int registry_format_now(bbf_update *u);
static int sync_activation(bbf_update *u);
static int run_restore_plan(bbf_update *u, int pm_less, int *done, bbf_error *err);

static const char *sget(bbf_update *u, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(u->st, k);
    return cJSON_IsString(v) ? v->valuestring : "";
}
static int64_t nget(bbf_update *u, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(u->st, k);
    return cJSON_IsNumber(v) ? (int64_t)v->valuedouble : 0;
}
static void sset(bbf_update *u, const char *k, const char *v) {
    if (cJSON_GetObjectItemCaseSensitive(u->st, k)) cJSON_ReplaceItemInObjectCaseSensitive(u->st, k, cJSON_CreateString(v ? v : ""));
    else cJSON_AddStringToObject(u->st, k, v ? v : "");
}
static void nset(bbf_update *u, const char *k, int64_t v) {
    if (cJSON_GetObjectItemCaseSensitive(u->st, k)) cJSON_ReplaceItemInObjectCaseSensitive(u->st, k, cJSON_CreateNumber((double)v));
    else cJSON_AddNumberToObject(u->st, k, (double)v);
}
static int state(bbf_update *u) { return (int)nget(u, "state"); }
static void set_state(bbf_update *u, int s) { nset(u, "state", s); sset(u, "state_name", bbf_update_state_name(s)); }
static int save(bbf_update *u, bbf_error *err) {
    char *s = cJSON_Print(u->st);
    int rc;
    if (!s) return bbf_err(err, BBF_E_INTERNAL, "update", "serialisation failed");
    rc = bbf_write_file_atomic(u->state_path, s, strlen(s));
    cJSON_free(s);
    return rc == BBF_OK ? BBF_OK : bbf_err(err, rc, "update", "update state write failed (%s)", bbf_status_name(rc));
}
static int fail(bbf_update *u, bbf_error *err) {   /* persist the last error for SET-05 */
    if (err && err->code != BBF_OK) { sset(u, "last_error", err->message); save(u, NULL); }
    return err ? err->code : BBF_E_INTERNAL;
}
static int is_bad(bbf_update *u, const char *ver) {
    const cJSON *b, *x;
    b = cJSON_GetObjectItemCaseSensitive(u->st, "bad_versions");
    cJSON_ArrayForEach(x, b) if (cJSON_IsString(x) && bbf_version_identical(x->valuestring, ver)) return 1;
    return 0;
}
static void mark_bad(bbf_update *u, const char *ver) {
    cJSON *b = cJSON_GetObjectItemCaseSensitive(u->st, "bad_versions");
    if (!b) b = cJSON_AddArrayToObject(u->st, "bad_versions");
    if (!is_bad(u, ver)) cJSON_AddItemToArray(b, cJSON_CreateString(ver));
}
static void vdir(bbf_update *u, const char *ver, char *out, size_t cap) { if (bbf_path_join(out, cap, u->versions, ver) != BBF_OK) out[0] = 0; }

/* PH09-REL-I02 (N1): <app_root>/install.lock is the installation's coordination lock, shared with blueberry-setup
 * (exclusive for every installer mutation) and the launcher (shared while it selects and starts a version). The update
 * manager holds it exclusively while it creates, discards or prunes a version directory and while it changes the
 * activation record, so setup never sweeps a live staging and no launcher starts a half-applied update. Never waits:
 * a busy installation is BBF_E_BUSY ("try again"), nothing changed. */
static int inst_lock(bbf_update *u, bbf_file_lock **lk, bbf_error *err) {
    char p[PKG_PATH_MAX];
    int rc;
    *lk = NULL;
    if (bbf_path_join(p, sizeof p, u->root, "install.lock") != BBF_OK) return bbf_err(err, BBF_E_ARG, "update", "path too long");
    if (bbf_path_is_link(p) == 1) return bbf_err(err, BBF_E_FORBIDDEN, "update", "install.lock is a link: refused");
    rc = bbf_file_lock_acquire(p, 0, lk, NULL);
    if (rc == BBF_E_BUSY) return bbf_err(err, BBF_E_BUSY, "update", "the installation is being changed by setup or a starting launcher; try again");
    if (rc != BBF_OK) return bbf_err(err, rc, "update", "installation lock unavailable (%s)", bbf_status_name(rc));
    return BBF_OK;
}
/* N5: the persisted metadata is exactly the verified bytes, proven by reading it back */
static int write_exact(const char *path, const char *data, size_t n, bbf_error *err) {
    char *back = NULL;
    size_t bn = 0;
    int ok = bbf_write_file_atomic(path, data, n) == BBF_OK && bbf_read_file(path, &back, &bn) == BBF_OK && bn == n && !memcmp(back, data, n);
    bbf_free(back);
    return ok ? BBF_OK : bbf_err(err, BBF_E_IO, "update", "cannot persist the verified update manifest exactly");
}

bbf_update *bbf_update_open(const bbf_update_config *cfg, const bbf_update_hooks *hooks, bbf_pkgmgr *pm, bbf_error *err) {
    bbf_update *u;
    char *d = NULL;
    size_t n = 0;
    bbf_activation act;
    if (!cfg || !cfg->app_root || !cfg->temp_root || !cfg->current_version || !cfg->platform || !pkg_handle_live(pm)) { bbf_err(err, BBF_E_ARG, "update", "incomplete config or no package manager"); return NULL; }
    if (cfg->abi != 1 || cfg->size < (uint32_t)sizeof *cfg) { bbf_err(err, BBF_E_INCOMPATIBLE, "update", "config abi/size"); return NULL; }
    if (hooks && (hooks->abi != 1 || hooks->size < (uint32_t)sizeof *hooks)) { bbf_err(err, BBF_E_INCOMPATIBLE, "update", "hooks abi/size"); return NULL; }
    if (!bbf_version_package_valid(cfg->current_version)) { bbf_err(err, BBF_E_ARG, "update", "running version \"%s\" is not canonical SemVer", cfg->current_version); return NULL; }
    if (cfg->allow_prerelease) { bbf_err(err, BBF_E_UNSUPPORTED, "update", "pre-release channel is a future opt-in, not in Phase 02"); return NULL; }
    if (cfg->max_boot_attempts < 0 || cfg->max_boot_attempts > BBF_ACTIVATION_MAX_ATTEMPTS) { bbf_err(err, BBF_E_ARG, "update", "max_boot_attempts out of range"); return NULL; }
    if (pkg_path_local(cfg->app_root, "app_root", err) != BBF_OK || pkg_path_local(cfg->temp_root, "temp_root", err) != BBF_OK) return NULL;
    if (strlen(cfg->app_root) > 700 || strlen(cfg->temp_root) > 700 || strlen(cfg->platform) >= 32) { bbf_err(err, BBF_E_ARG, "update", "path too long"); return NULL; }
    u = (bbf_update *)bbf_alloc(sizeof *u);
    if (!u) { bbf_err(err, BBF_E_INTERNAL, "update", "out of memory"); return NULL; }
    memset(u, 0, sizeof *u);
    bbf_strlcpy(u->root, cfg->app_root, sizeof u->root);
    bbf_path_join(u->versions, sizeof u->versions, u->root, "versions");
    bbf_path_join(u->state_path, sizeof u->state_path, u->root, "update-state.json");
    bbf_path_join(u->temp, sizeof u->temp, cfg->temp_root, "update-dl");
    bbf_strlcpy(u->running, cfg->current_version, sizeof u->running);
    bbf_strlcpy(u->platform, cfg->platform, sizeof u->platform);
    bbf_strlcpy(u->url, cfg->releases_url ? cfg->releases_url : "", sizeof u->url);
    u->core_api = cfg->core_api ? cfg->core_api : BBF_CORE_API_VERSION;
    u->interval = cfg->check_interval_ms > 0 ? cfg->check_interval_ms : BBU_DAY_MS;
    u->max_attempts = cfg->max_boot_attempts > 0 ? cfg->max_boot_attempts : BBF_ACTIVATION_DEFAULT_ATTEMPTS;
    if (hooks) u->hooks = *hooks;
    u->pm = pm;
    u->trust = pkg_mgr_trust(pm);
    bbf_mkdirs(u->versions);
    bbf_mkdirs(u->temp);
    if (bbf_read_file(u->state_path, &d, &n) == BBF_OK && n) u->st = cJSON_ParseWithLength(d, n);
    bbf_free(d);
    if (!cJSON_IsObject(u->st)) {
        cJSON_Delete(u->st);
        u->st = cJSON_CreateObject();
        cJSON_AddNumberToObject(u->st, "schema", 2);
        set_state(u, BBF_UPD_IDLE);
        sset(u, "floor", u->running);
        save(u, NULL);
    }
    /* activation record (Core): created on first run for the running version when its entry is installed in
     * versions/<v>/; without one nothing can be made pending (apply -> BBF_E_STATE), nothing else changes */
    BBF_STRUCT_INIT_HEADER(act, bbf_activation, 1);
    if (bbf_activation_read(u->root, &act, NULL) == BBF_OK) u->activation_ok = 1;
    else if (bbf_activation_init(u->root, u->running, NULL) == BBF_OK) u->activation_ok = 1;
    {   /* restart recovery: a staging interrupted by a crash/kill leaves <versions>/<v>.staging; it is never used */
        const cJSON *av = cJSON_GetObjectItemCaseSensitive(u->st, "available");
        const cJSON *ver = cJSON_IsObject(av) ? cJSON_GetObjectItemCaseSensitive(av, "version") : NULL;
        if (cJSON_IsString(ver) && bbf_version_package_valid(ver->valuestring)) {
            char vd[PKG_PATH_MAX], t[PKG_PATH_MAX + 16];
            vdir(u, ver->valuestring, vd, sizeof vd);
            snprintf(t, sizeof t, "%s.staging", vd);
            if (vd[0] && bbf_exists(t)) {
                bbf_file_lock *lk = NULL;
                if (inst_lock(u, &lk, NULL) == BBF_OK) {   /* busy: setup owns the folder now; retried at the next start */
                    bbf_rmtree(t); sset(u, "last_error", "interrupted staging discarded at start"); save(u, NULL);
                    bbf_file_unlock(lk);
                }
            }
        }
    }
    sync_activation(u);              /* trial detection / launcher rollback -> restore plan */
    /* resumes an unfinished rollback restore (each step idempotent). A packages.db step never runs here: this process
     * holds a package manager (storage's exclusive lock) -> it stays pending for bbf_update_resume_restore (v1.3.0) */
    run_restore_plan(u, 0, NULL, NULL);
    return u;
}

void bbf_update_close(bbf_update *u) { if (!u) return; cJSON_Delete(u->st); bbf_free(u); }
int bbf_update_state_get(bbf_update *u) { return u ? state(u) : BBF_E_ARG; }
/* borrowed: the activation record's current (Core), else the running version */
const char *bbf_update_current(bbf_update *u) {
    if (!u) return "";
    return sget(u, "current")[0] ? sget(u, "current") : u->running;
}
#ifdef BBF_PKG_TEST_TRUST
int bbf_update__set_transport(bbf_update *u, const bbf_transport *t) { if (!u) return BBF_E_ARG; u->tr = t; return BBF_OK; }
#endif

/* release asset URLs come from GitHub metadata: only GitHub hosts over https, or the loopback fixture over http */
static int asset_url_ok(const char *url, bbf_error *err) {
    static const char *hosts[] = { "https://github.com/", "https://objects.githubusercontent.com/",
                                   "https://release-assets.githubusercontent.com/", "https://api.github.com/", NULL };
    int i, ok = 0;
    if (!strncmp(url, "https://", 8)) {
        for (i = 0; hosts[i]; i++) if (!strncmp(url, hosts[i], strlen(hosts[i]))) ok = 1;
        if (!ok) return bbf_err(err, BBF_E_FORBIDDEN, "update", "asset URL is not a GitHub Releases host: %s", url);
    }
    /* A's policy: https needs the production transport; http only for the loopback fixture; everything else refused */
    return bbf_net_url_policy(url, err);
}

static const cJSON *find_asset(const cJSON *rel, const char *name) {
    const cJSON *a;
    cJSON_ArrayForEach(a, cJSON_GetObjectItemCaseSensitive(rel, "assets")) {
        const cJSON *n = cJSON_GetObjectItemCaseSensitive(a, "name");
        if (cJSON_IsString(n) && !strcmp(n->valuestring, name)) return a;
    }
    return NULL;
}

static const char *jstr(const cJSON *j, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(j, k);
    return cJSON_IsString(v) && v->valuestring ? v->valuestring : "";
}

typedef struct umf { char version[PKG_VER_MAX], payload[256], sha[65], entry[256]; uint64_t bytes, unpacked; int migration, registry_format; pkg_manifest inv; } umf;

static int parse_update_manifest(bbf_update *u, const char *d, size_t n, const char *tag_ver, umf *m, bbf_error *err) {
    cJSON *j = cJSON_ParseWithLength(d, n);
    const cJSON *v, *p, *f;
    int rc = BBF_OK;
    memset(m, 0, sizeof *m);
    if (!cJSON_IsObject(j)) { cJSON_Delete(j); return bbf_err(err, BBF_E_FORMAT, "update", "update manifest is not JSON"); }
    {
        const char *product = jstr(j, "product"), *ver = jstr(j, "version"), *plat = jstr(j, "platform"),
                   *chan = jstr(j, "channel"), *entry = jstr(j, "entry");
        v = cJSON_GetObjectItemCaseSensitive(j, "schema");
        if (!cJSON_IsNumber(v) || v->valuedouble != 1.0 || strcmp(product, "blueberry-core")) {
            rc = bbf_err(err, BBF_E_FORMAT, "update", "not a schema-1 blueberry-core update manifest"); goto out;
        }
        if (!bbf_version_package_valid(ver) || !bbf_version_identical(ver, tag_ver)) {
            rc = bbf_err(err, BBF_E_VERIFY, "update", "signed version does not match the release tag %s (tag alone is never trusted)", tag_ver); goto out;
        }
        bbf_strlcpy(m->version, ver, sizeof m->version);
        if (strcmp(plat, u->platform)) { rc = bbf_err(err, BBF_E_INCOMPATIBLE, "update", "update is for %s, this is %s", plat[0] ? plat : "?", u->platform); goto out; }
        /* PH09-REL-I02 (N6): production accepts only "stable" (signed by a production root, none exist yet); the
         * test-trust library additionally accepts "engineering" manifests (engineering bundles signed with a fixture
         * key), so a test-trust update is never presented as a stable release and production never takes one */
        if (strcmp(chan, "stable") && !(pkg_trust_is_test_build() && !strcmp(chan, "engineering"))) {
            rc = bbf_err(err, BBF_E_UNSUPPORTED, "update", "channel \"%s\" is not accepted by this %s build", chan, pkg_trust_is_test_build() ? "test-trust" : "production"); goto out;
        }
        {   /* PH09-REL-INT01 (R4): engineering channel separation. An "engineering" manifest must declare its engineering
             * trust; a manifest that declares an engineering trust is never accepted as "stable", in any build. */
            const char *tr = jstr(j, "trust");
            int eng_trust = !strcmp(tr, "engineering-unsigned") || !strcmp(tr, "engineering-test-trust");
            if (tr[0] && !eng_trust) { rc = bbf_err(err, BBF_E_FORMAT, "update", "unknown trust \"%s\"", tr); goto out; }
            if (!strcmp(chan, "engineering") && !eng_trust) { rc = bbf_err(err, BBF_E_UNSUPPORTED, "update", "engineering manifest without an engineering trust declaration"); goto out; }
            if (!strcmp(chan, "stable") && eng_trust) { rc = bbf_err(err, BBF_E_UNSUPPORTED, "update", "a %s build is never a stable update", tr); goto out; }
        }
        if (!entry[0] || !bbf_path_component_safe(entry)) { rc = bbf_err(err, BBF_E_FORMAT, "update", "entry missing/unsafe"); goto out; }
        /* the launcher starts exactly versions/<v>/BBF_ACTIVATION_ENTRY (bbf_activation.h) */
        if (strcmp(entry, BBF_ACTIVATION_ENTRY)) { rc = bbf_err(err, BBF_E_FORMAT, "update", "entry must be %s for this platform's launcher", BBF_ACTIVATION_ENTRY); goto out; }
        bbf_strlcpy(m->entry, entry, sizeof m->entry);
    }
    v = cJSON_GetObjectItemCaseSensitive(j, "data_migration");
    m->migration = cJSON_IsTrue(v);
    /* DEC-011 boundary marker: 1 = registry.json era, 2 = packages.db (bbf_pkgreg). Absent = 1 (older manifests). */
    v = cJSON_GetObjectItemCaseSensitive(j, "registry_format");
    m->registry_format = v ? (cJSON_IsNumber(v) ? (int)v->valuedouble : -1) : 1;
    /* 3 = packages.db with the v1.3.0 installed-version membership schema increment (CR-003 / CR3-01) */
    if (m->registry_format < 1 || m->registry_format > 3) { rc = bbf_err(err, BBF_E_FORMAT, "update", "registry_format must be 1, 2 or 3"); goto out; }
    p = cJSON_GetObjectItemCaseSensitive(j, "payload");
    if (!cJSON_IsObject(p) || !cJSON_IsString(cJSON_GetObjectItemCaseSensitive(p, "name")) ||
        !cJSON_IsString(cJSON_GetObjectItemCaseSensitive(p, "sha256")) || !pkg_sha256_hex_valid(cJSON_GetObjectItemCaseSensitive(p, "sha256")->valuestring) ||
        !cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(p, "bytes")) || !cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(p, "unpacked_bytes"))) {
        rc = bbf_err(err, BBF_E_FORMAT, "update", "payload {name, sha256, bytes, unpacked_bytes} required"); goto out;
    }
    bbf_strlcpy(m->payload, cJSON_GetObjectItemCaseSensitive(p, "name")->valuestring, sizeof m->payload);
    bbf_strlcpy(m->sha, cJSON_GetObjectItemCaseSensitive(p, "sha256")->valuestring, sizeof m->sha);
    m->bytes = (uint64_t)cJSON_GetObjectItemCaseSensitive(p, "bytes")->valuedouble;
    m->unpacked = (uint64_t)cJSON_GetObjectItemCaseSensitive(p, "unpacked_bytes")->valuedouble;
    {
        const cJSON *ca = cJSON_GetObjectItemCaseSensitive(j, "core_api");
        if (!cJSON_IsNumber(ca) || (uint32_t)ca->valuedouble < 1) { rc = bbf_err(err, BBF_E_FORMAT, "update", "core_api required"); goto out; }
    }
    f = cJSON_GetObjectItemCaseSensitive(j, "files");
    if (!cJSON_IsArray(f) || cJSON_GetArraySize(f) < 1 || cJSON_GetArraySize(f) > PKG_MAX_FILES) { rc = bbf_err(err, BBF_E_FORMAT, "update", "files inventory required"); goto out; }
    {
        const cJSON *x;
        uint64_t sum = 0;
        int found = 0;
        m->inv.files = (pkg_file *)bbf_alloc(sizeof(pkg_file) * (size_t)cJSON_GetArraySize(f));
        bbf_strlcpy(m->inv.id, "blueberry-core", sizeof m->inv.id);
        bbf_strlcpy(m->inv.version, m->version, sizeof m->inv.version);
        cJSON_ArrayForEach(x, f) {
            const cJSON *pp = cJSON_GetObjectItemCaseSensitive(x, "path"), *hh = cJSON_GetObjectItemCaseSensitive(x, "sha256"), *bb = cJSON_GetObjectItemCaseSensitive(x, "bytes");
            pkg_file *pf = &m->inv.files[m->inv.nfiles];
            if (!cJSON_IsString(pp) || !bbf_path_component_safe(pp->valuestring) || strchr(pp->valuestring, '\\') || !cJSON_IsString(hh) ||
                !pkg_sha256_hex_valid(hh->valuestring) || !cJSON_IsNumber(bb) || bb->valuedouble < 0) { rc = bbf_err(err, BBF_E_FORMAT, "update", "bad inventory entry"); goto out; }
            pf->path = bbf_strdup(pp->valuestring);
            bbf_strlcpy(pf->sha256, hh->valuestring, sizeof pf->sha256);
            pf->bytes = (uint64_t)bb->valuedouble;
            sum += pf->bytes;
            if (!strcmp(pf->path, m->entry)) found = 1;
            m->inv.nfiles++;
        }
        if (sum != m->unpacked || !found) { rc = bbf_err(err, BBF_E_FORMAT, "update", "inventory sizes/entry inconsistent"); goto out; }
    }
out:
    cJSON_Delete(j);
    if (rc != BBF_OK) pkg_manifest_free(&m->inv);
    return rc;
}

/* transport errors -> bounded exponential backoff, persisted (no retry storm, no startup dependency) */
static void backoff(bbf_update *u, int code) {
    int64_t b = nget(u, "backoff_ms");
    /* only transport failures back off; "not authorized" (the user has not allowed network access) or a policy
     * refusal is not a server problem and must not delay the user's next explicit check */
    if (code != BBF_E_NETWORK && code != BBF_E_BUSY && code != BBF_E_TIMEOUT && code != BBF_E_INTERRUPTED) return;
    b = b ? b * 2 : 15 * 60 * 1000LL;
    if (code == BBF_E_BUSY && b < 60 * 60 * 1000LL) b = 60 * 60 * 1000LL;   /* rate limit: at least an hour */
    if (b > BBU_DAY_MS) b = BBU_DAY_MS;
    nset(u, "backoff_ms", b);
    nset(u, "next_check_ms", bbf_unix_ms() + b);
}

static int upd_u_check(bbf_update *u, int force, int *found, bbf_error *err) {
    char *d = NULL;
    size_t n = 0;
    cJSON *rels = NULL;
    const cJSON *r, *best = NULL;
    char best_ver[PKG_VER_MAX] = "", h[65];
    int rc, s;
    int64_t now = bbf_unix_ms();
    if (found) *found = 0;
    if (!u) return bbf_err(err, BBF_E_ARG, "update", "NULL handle");
    s = state(u);
    if (s == BBF_UPD_STAGED || s == BBF_UPD_PENDING_RESTART || s == BBF_UPD_TRIAL) return bbf_err(err, BBF_E_STATE, "update", "an update is already %s", bbf_update_state_name(s));
    if (now < nget(u, "next_check_ms") && (!force || nget(u, "backoff_ms"))) {
        return bbf_err(err, nget(u, "backoff_ms") ? BBF_E_BUSY : BBF_OK, "update", "next check not before %lld", (long long)nget(u, "next_check_ms"));
    }
    if (!u->url[0]) return bbf_err(err, BBF_E_UNAVAILABLE, "update", "no release source configured");
    if ((rc = asset_url_ok(u->url, err)) != BBF_OK) return fail(u, err);
    rc = pkg_net_get_small(u->tr, u->url, BBU_MAX_RELEASES_BYTES, &d, &n, err);
    nset(u, "last_check_ms", now);
    if (rc != BBF_OK) { backoff(u, rc); fail(u, err); return rc; }
    nset(u, "backoff_ms", 0);
    nset(u, "next_check_ms", now + u->interval);
    bbf_sha256_hex(d, n, h);
    rels = cJSON_ParseWithLength(d, n);
    bbf_free(d);
    if (!cJSON_IsArray(rels)) { cJSON_Delete(rels); rc = bbf_err(err, BBF_E_FORMAT, "update", "release metadata is not a list"); return fail(u, err); }
    sset(u, "metadata_sha256", h);   /* cache key (ETag needs transport header support: REQ D-01) */
    cJSON_ArrayForEach(r, rels) {
        const cJSON *tag = cJSON_GetObjectItemCaseSensitive(r, "tag_name");
        const char *tv;
        if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(r, "draft")) || cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(r, "prerelease"))) continue;
        if (!cJSON_IsString(tag) || tag->valuestring[0] != 'v' || !bbf_version_package_valid(tag->valuestring + 1)) continue;   /* never lexicographic */
        tv = tag->valuestring + 1;
        if (strchr(tv, '-')) continue;                                       /* stable channel: no pre-release tags */
        if (bbf_version_cmp(tv, bbf_update_current(u)) <= 0 || bbf_version_cmp(tv, sget(u, "floor")) <= 0 || is_bad(u, tv)) continue;
        if (best && bbf_version_cmp(tv, best_ver) <= 0) continue;
        best = r;
        bbf_strlcpy(best_ver, tv, sizeof best_ver);
    }
    if (!best) { cJSON_Delete(rels); sset(u, "last_error", ""); set_state(u, BBF_UPD_IDLE); return save(u, err); }
    {   /* signed update manifest from the release's own assets */
        char mname[96], *mb = NULL, *sb = NULL, surl[PKG_PATH_MAX + 8];
        size_t mn = 0, sn = 0;
        const cJSON *ma, *sa, *pa;
        umf m;
        snprintf(mname, sizeof mname, "blueberry-update-%s.json", u->platform);
        ma = find_asset(best, mname);
        { char sname[110]; snprintf(sname, sizeof sname, "%s.sig", mname); sa = find_asset(best, sname); }
        if (!ma || !sa) { cJSON_Delete(rels); rc = bbf_err(err, BBF_E_NOT_FOUND, "update", "release v%s has no signed update manifest for %s", best_ver, u->platform); return fail(u, err); }
        {
            const char *mu = cJSON_GetObjectItemCaseSensitive(ma, "browser_download_url")->valuestring, *su = cJSON_GetObjectItemCaseSensitive(sa, "browser_download_url")->valuestring;
            if ((rc = asset_url_ok(mu, err)) != BBF_OK || (rc = asset_url_ok(su, err)) != BBF_OK) { cJSON_Delete(rels); return fail(u, err); }
            if ((rc = pkg_net_get_small(u->tr, mu, PKG_MAX_MANIFEST_BYTES, &mb, &mn, err)) != BBF_OK) { cJSON_Delete(rels); backoff(u, rc); return fail(u, err); }
            if ((rc = pkg_net_get_small(u->tr, su, PKG_MAX_SIG_BYTES, &sb, &sn, err)) != BBF_OK) { bbf_free(mb); cJSON_Delete(rels); backoff(u, rc); return fail(u, err); }
            snprintf(surl, sizeof surl, "%s", mu);
        }
        rc = (sb && !memchr(sb, 0, sn)) ? pkg_trust_verify(u->trust, PKG_DOMAIN_UPDATE, mb, mn, sb, PKG_ALLOW_UPDATE, NULL, 0, err)
                                        : bbf_err(err, BBF_E_FORMAT, "update", "bad signature document");
        if (rc == BBF_OK) rc = parse_update_manifest(u, mb, mn, best_ver, &m, err);
        if (rc == BBF_OK) {
            pa = find_asset(best, m.payload);
            if (!pa) rc = bbf_err(err, BBF_E_NOT_FOUND, "update", "payload asset %s missing from the release", m.payload);
            else if ((rc = asset_url_ok(cJSON_GetObjectItemCaseSensitive(pa, "browser_download_url")->valuestring, err)) == BBF_OK) {
                cJSON *a = cJSON_CreateObject();
                const cJSON *notes = cJSON_GetObjectItemCaseSensitive(best, "body");
                cJSON_AddStringToObject(a, "version", m.version);
                cJSON_AddStringToObject(a, "manifest_url", surl);
                cJSON_AddStringToObject(a, "payload_url", cJSON_GetObjectItemCaseSensitive(pa, "browser_download_url")->valuestring);
                cJSON_AddNumberToObject(a, "bytes", (double)m.bytes);
                cJSON_AddNumberToObject(a, "unpacked_bytes", (double)m.unpacked);
                cJSON_AddBoolToObject(a, "data_migration", m.migration);
                cJSON_AddStringToObject(a, "notes", cJSON_IsString(notes) ? notes->valuestring : "");
                cJSON_AddStringToObject(a, "manifest", mb);
                cJSON_AddStringToObject(a, "manifest_sig", sb);
                cJSON_DeleteItemFromObjectCaseSensitive(u->st, "available");
                cJSON_AddItemToObject(u->st, "available", a);
                set_state(u, BBF_UPD_AVAILABLE);
                sset(u, "last_error", "");
                if (found) *found = 1;
            }
            pkg_manifest_free(&m.inv);
        }
        bbf_free(mb);
        bbf_free(sb);
    }
    cJSON_Delete(rels);
    if (rc != BBF_OK) return fail(u, err);
    return save(u, err);
}

static int load_available(bbf_update *u, umf *m, bbf_error *err) {
    const cJSON *a = cJSON_GetObjectItemCaseSensitive(u->st, "available"), *mf, *sg;
    int rc;
    if (!cJSON_IsObject(a)) return bbf_err(err, BBF_E_STATE, "update", "no update available");
    mf = cJSON_GetObjectItemCaseSensitive(a, "manifest");
    sg = cJSON_GetObjectItemCaseSensitive(a, "manifest_sig");
    /* the persisted manifest is re-verified every time it is used (state file is not a trust anchor) */
    if (!cJSON_IsString(mf) || !cJSON_IsString(sg)) return bbf_err(err, BBF_E_VERIFY, "update", "persisted manifest missing");
    if ((rc = pkg_trust_verify(u->trust, PKG_DOMAIN_UPDATE, mf->valuestring, strlen(mf->valuestring), sg->valuestring, PKG_ALLOW_UPDATE, NULL, 0, err)) != BBF_OK) return rc;
    return parse_update_manifest(u, mf->valuestring, strlen(mf->valuestring), cJSON_GetObjectItemCaseSensitive(a, "version")->valuestring, m, err);
}

static int upd_u_download_and_stage(bbf_update *u, const bbf_progress *pr, bbf_error *err) {
    umf m;
    char part[PKG_PATH_MAX + 8], dl[PKG_PATH_MAX], dst[PKG_PATH_MAX], tmpd[PKG_PATH_MAX + 16], h[65];
    uint64_t freeb = 0, nb = 0;
    uint32_t nf = 0;
    int rc;
    bbf_file_lock *ilk = NULL;
    bbf_extract_limits lim;
    if (!u) return bbf_err(err, BBF_E_ARG, "update", "NULL handle");
    if (state(u) != BBF_UPD_AVAILABLE) return bbf_err(err, BBF_E_STATE, "update", "nothing to download (state %s)", bbf_update_state_name(state(u)));
    if ((rc = load_available(u, &m, err)) != BBF_OK) return fail(u, err);
    vdir(u, m.version, dst, sizeof dst);
    if (!dst[0] || (u->hooks.version_in_use && u->hooks.version_in_use(u->hooks.user, m.version))) { pkg_manifest_free(&m.inv); return bbf_err(err, BBF_E_BUSY, "update", "target version directory is in use"); }
    if (bbf_disk_free_bytes(u->root, &freeb) == BBF_OK && freeb < m.bytes + m.unpacked + PKG_DISK_MARGIN_BYTES) {
        pkg_manifest_free(&m.inv);
        bbf_err(err, BBF_E_DISK_FULL, "update", "update needs %llu bytes free, %llu available", (unsigned long long)(m.bytes + m.unpacked + PKG_DISK_MARGIN_BYTES), (unsigned long long)freeb);
        return fail(u, err);
    }
    bbf_path_join(dl, sizeof dl, u->temp, m.sha);
    if ((rc = pkg_path_local(dl, "update download", err)) != BBF_OK || (rc = pkg_path_local(dst, "update version directory", err)) != BBF_OK) { pkg_manifest_free(&m.inv); return fail(u, err); }
    snprintf(part, sizeof part, "%s.part", dl);
    if (!bbf_exists(dl)) {
        const char *purl = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(u->st, "available"), "payload_url")->valuestring;
        volatile int never = 0;
        if ((rc = asset_url_ok(purl, err)) != BBF_OK) { pkg_manifest_free(&m.inv); return fail(u, err); }
        rc = pkg_net_download(u->tr, purl, part, bbf_exists(part), pr && pr->cancel ? pr->cancel : &never, m.bytes, err);
        if (rc == BBF_CANCELLED || pkg_cancelled(pr)) { pkg_manifest_free(&m.inv); return bbf_err(err, BBF_CANCELLED, "update", "download cancelled; resumable"); }
        if (rc != BBF_OK) { pkg_manifest_free(&m.inv); return fail(u, err); }
        if (bbf_sha256_file(part, h, &nb) != BBF_OK || nb != m.bytes || strcmp(h, m.sha)) {
            bbf_remove(part);
            pkg_manifest_free(&m.inv);
            bbf_err(err, BBF_E_VERIFY, "update", "downloaded payload does not match the signed hash/size");
            return fail(u, err);
        }
        if ((rc = bbf_rename(part, dl)) != BBF_OK) { pkg_manifest_free(&m.inv); return bbf_err(err, rc, "update", "rename failed"); }
    } else if (bbf_sha256_file(dl, h, &nb) != BBF_OK || nb != m.bytes || strcmp(h, m.sha)) {
        bbf_remove(dl);
        pkg_manifest_free(&m.inv);
        bbf_err(err, BBF_E_VERIFY, "update", "cached payload corrupt (removed; retry downloads again)");
        return fail(u, err);
    }
    pkg_progress(pr, 0.5, "extract");
    if ((rc = inst_lock(u, &ilk, err)) != BBF_OK) { pkg_manifest_free(&m.inv); return rc; }
    snprintf(tmpd, sizeof tmpd, "%s.staging", dst);
    bbf_rmtree(tmpd);
    lim.max_total_bytes = m.unpacked ? m.unpacked : 1;
    lim.max_file_bytes = m.unpacked ? m.unpacked : 1;
    lim.max_files = (uint32_t)m.inv.nfiles * 2u + 64u;
    lim.max_ratio = 1000;
    rc = pkg_extract(dl, tmpd, &lim, 1, pr, &nf, &nb, err);
    if (rc == BBF_OK && (nf != (uint32_t)m.inv.nfiles || nb != m.unpacked)) rc = bbf_err(err, BBF_E_VERIFY, "update", "payload content differs from the signed inventory");
    if (rc == BBF_OK) rc = pkg_verify_inventory(&m.inv, tmpd, 1, err);
    if (rc == BBF_OK && pkg_cancelled(pr)) rc = bbf_err(err, BBF_CANCELLED, "update", "cancelled before staging completed");
    if (rc == BBF_OK) {
        char mp[PKG_PATH_MAX];
        const cJSON *a = cJSON_GetObjectItemCaseSensitive(u->st, "available");
        const char *mtxt = cJSON_GetObjectItemCaseSensitive(a, "manifest")->valuestring, *stxt = cJSON_GetObjectItemCaseSensitive(a, "manifest_sig")->valuestring;
        /* N5: the bytes written are the bytes load_available just re-verified (signature + parse), re-read to prove it */
        bbf_path_join(mp, sizeof mp, tmpd, "update-manifest.json");
        rc = write_exact(mp, mtxt, strlen(mtxt), err);
        if (rc == BBF_OK) { bbf_path_join(mp, sizeof mp, tmpd, "update-manifest.json.sig"); rc = write_exact(mp, stxt, strlen(stxt), err); }
        if (rc == BBF_OK) {
            bbf_crash_point("upd.stage.extracted");
            if (bbf_exists(dst)) bbf_rmtree(dst);         /* never the running/current/previous version (checked above) */
            rc = bbf_rename(tmpd, dst);
            if (rc != BBF_OK) rc = bbf_err(err, rc, "update", "staging rename failed");
        }
    }
    if (rc != BBF_OK) { bbf_rmtree(tmpd); bbf_file_unlock(ilk); pkg_manifest_free(&m.inv); if (rc == BBF_CANCELLED) return rc; return fail(u, err); }
    bbf_file_unlock(ilk);
    sset(u, "staged", m.version);
    {   /* every version directory D created is recorded, so retention never needs to enumerate or guess */
        cJSON *vl = cJSON_GetObjectItemCaseSensitive(u->st, "version_dirs"), *x;
        int have = 0;
        if (!vl) vl = cJSON_AddArrayToObject(u->st, "version_dirs");
        cJSON_ArrayForEach(x, vl) if (cJSON_IsString(x) && bbf_version_identical(x->valuestring, m.version)) have = 1;
        if (!have) cJSON_AddItemToArray(vl, cJSON_CreateString(m.version));
    }
    set_state(u, BBF_UPD_STAGED);
    pkg_manifest_free(&m.inv);
    pkg_progress(pr, 1.0, "staged");
    return save(u, err);
}

/* ------------------------------------------------------------------ DEC-011 boundary */
static int registry_format_now(bbf_update *u) {
    int f = PKG_REGISTRY_FORMAT;   /* this build: 1 registry.json, 2 packages.db, 3 packages.db + membership schema */
    /* an installation that was ever migrated further records it in its registry document */
    const cJSON *rf = u->pm && u->pm->reg ? cJSON_GetObjectItemCaseSensitive(u->pm->reg, "registry_format") : NULL;
    if (cJSON_IsNumber(rf) && (int)rf->valuedouble > f) f = (int)rf->valuedouble;
    return f;
}

/* ------------------------------------------------------------------ restore plan (rollback data) */
/* steps: [ {"kind":"packages_db","backup":path,"done":bool}, {"kind":"workspace","backup_id":id,"done":bool} ],
 * packages.db first. Each step is atomic on its own (storage) and idempotent; "done" is persisted after each one, so a
 * crash in between repeats only what is missing. A step that cannot run now (e.g. BBF_E_BUSY: handles open) keeps the
 * plan pending; bbf_update_status_json reports "restore_pending". */
static void plan_add(bbf_update *u, const char *kind, const char *key, const char *val) {
    cJSON *pl = cJSON_GetObjectItemCaseSensitive(u->st, "restore_plan"), *x;
    if (!val || !val[0]) return;
    if (!pl) pl = cJSON_AddArrayToObject(u->st, "restore_plan");
    x = cJSON_CreateObject();
    cJSON_AddStringToObject(x, "kind", kind);
    cJSON_AddStringToObject(x, key, val);
    cJSON_AddBoolToObject(x, "done", 0);
    cJSON_AddItemToArray(pl, x);
}
/* packages.db step (always first). required = the target build's storage predates the current packages.db schema
 * (CR3-01): the step is recorded even without a backup, so the plan can never complete and the registry stays
 * quarantined instead of being shared with the older build. */
static void plan_add_db(bbf_update *u, const cJSON *b, int required) {
    cJSON *pl = cJSON_GetObjectItemCaseSensitive(u->st, "restore_plan"), *x;
    const char *bk = b ? jstr(b, "packages_db") : "", *root = b ? jstr(b, "packages_root") : "";
    if (!bk[0] && !required) return;
    if (!pl) pl = cJSON_AddArrayToObject(u->st, "restore_plan");
    x = cJSON_CreateObject();
    cJSON_AddStringToObject(x, "kind", "packages_db");
    cJSON_AddStringToObject(x, "backup", bk);
    cJSON_AddStringToObject(x, "packages_root", root[0] ? root : (u->pm ? u->pm->root : ""));
    cJSON_AddBoolToObject(x, "required", required);
    cJSON_AddBoolToObject(x, "done", 0);
    cJSON_InsertItemInArray(pl, 0, x);
}

static int run_restore_plan(bbf_update *u, int pm_less, int *done, bbf_error *err) {
    cJSON *pl = cJSON_GetObjectItemCaseSensitive(u->st, "restore_plan"), *x;
    bbf_error local;
    int rc = BBF_OK;
    if (!err) err = &local;
    bbf_err_clear(err);
    if (done) *done = 0;
    if (!cJSON_IsArray(pl) || !cJSON_GetArraySize(pl)) return BBF_OK;
    cJSON_ArrayForEach(x, pl) {
        const cJSON *dn = cJSON_GetObjectItemCaseSensitive(x, "done"), *k = cJSON_GetObjectItemCaseSensitive(x, "kind");
        if (cJSON_IsTrue(dn)) continue;
        if (cJSON_IsString(k) && !strcmp(k->valuestring, "packages_db")) {
            const char *bk = jstr(x, "backup"), *root = jstr(x, "packages_root");
            if (!pm_less) rc = bbf_err(err, BBF_E_BUSY, "update", "packages.db restore pending: it runs only through bbf_update_resume_restore before bbf_pkg_open (registry quarantined until then)");
            else if (!bk[0]) rc = bbf_err(err, BBF_E_NOT_FOUND, "update", "no compatible pre-update packages.db backup: the registry stays quarantined (never shared with an older build)");
            else if (!root[0]) rc = bbf_err(err, BBF_E_FORMAT, "update", "packages.db restore step without packages_root (written by a pre-v1.3.0 build): "
                                            "registry stays quarantined, plan kept unchanged (N-13: see the owner diagnostic procedure)");
            else rc = pkg_registry_restore_root(root, bk, err);
        } else if (cJSON_IsString(k) && !strcmp(k->valuestring, "workspace")) {
            const cJSON *id = cJSON_GetObjectItemCaseSensitive(x, "backup_id");
            rc = u->hooks.restore_data ? u->hooks.restore_data(u->hooks.user, cJSON_IsString(id) ? id->valuestring : "", err)
                                       : bbf_err(err, BBF_E_UNAVAILABLE, "update", "no data restore hook");
        } else rc = bbf_err(err, BBF_E_FORMAT, "update", "unknown restore step kind \"%s\": registry stays quarantined, plan kept unchanged (N-13)",
                            cJSON_IsString(k) ? k->valuestring : "?");
        if (rc != BBF_OK) {
            sset(u, "last_error", err->message[0] ? err->message : "restore step pending");
            save(u, NULL);
            return rc;                   /* later steps never run before an earlier one is done */
        }
        cJSON_ReplaceItemInObjectCaseSensitive(x, "done", cJSON_CreateBool(1));
        if (done) (*done)++;
        if (save(u, err) != BBF_OK) return err->code ? err->code : BBF_E_IO;
    }
    cJSON_DeleteItemFromObjectCaseSensitive(u->st, "restore_plan");
    return save(u, err);
}

/* rollback of the pending version (failed trial): record it as bad, plan its backups' restore (packages.db first when
 * the update migrated data or the build rolled back to predates the current registry format, CR3-01) */
static void plan_rollback_of(bbf_update *u, const char *failed, const char *why) {
    const cJSON *b = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(u->st, "backups"), failed);
    const cJSON *ff = cJSON_IsObject(b) ? cJSON_GetObjectItemCaseSensitive(b, "from_registry_format") : NULL;
    int from_fmt = cJSON_IsNumber(ff) ? (int)ff->valuedouble : registry_format_now(u);
    int required = from_fmt < registry_format_now(u) && from_fmt >= 2;
    mark_bad(u, failed);
    if (cJSON_IsObject(b)) {
        plan_add_db(u, cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(b, "data_migration")) || required ? b : NULL, required);
        plan_add(u, "workspace", "backup_id", jstr(b, "workspace"));
    } else if (required) plan_add_db(u, NULL, 1);
    sset(u, "pending", "");
    sset(u, "staged", "");
    sset(u, "last_error", why);
    set_state(u, BBF_UPD_ROLLED_BACK);
}

/* the activation record is the truth about versions; D mirrors current/previous and reacts to Core's events */
static int sync_activation(bbf_update *u) {
    bbf_activation a;
    int s = state(u), i, failed = 0;
    const char *pend = sget(u, "pending");
    BBF_STRUCT_INIT_HEADER(a, bbf_activation, 1);
    if (!u->activation_ok || bbf_activation_read(u->root, &a, NULL) != BBF_OK) return BBF_OK;
    for (i = 0; i < a.failed_count && i < BBF_ACTIVATION_MAX_FAILED; i++) if (pend[0] && !strcmp(a.failed[i], pend)) failed = 1;
    if ((s == BBF_UPD_PENDING_RESTART || s == BBF_UPD_TRIAL) && pend[0]) {
        if (a.pending[0] && !strcmp(a.pending, pend) && !strcmp(u->running, pend) && a.attempts > 0) set_state(u, BBF_UPD_TRIAL);
        else if (failed || (!a.pending[0] && strcmp(a.current, pend))) {
            /* the launcher rolled the trial back (attempts exhausted, entry unusable) or it failed itself */
            plan_rollback_of(u, pend, a.last_event == BBF_ACT_ROLLED_BACK ? "new version did not report healthy within the allowed attempts (launcher rolled back)" : "update rolled back");
        } else if (!strcmp(a.current, pend)) {   /* confirmed by a previous run whose D state was not saved */
            sset(u, "floor", pend);
            sset(u, "pending", "");
            sset(u, "staged", "");
            set_state(u, BBF_UPD_UPDATED);
        }
    }
    sset(u, "current", a.current);
    sset(u, "previous", a.previous);
    return save(u, NULL);
}

static int upd_u_apply(bbf_update *u, bbf_error *err) {
    char backup[256] = "", rbk[PKG_PATH_MAX] = "";
    int rc, jobs;
    umf m;
    if (!u) return bbf_err(err, BBF_E_ARG, "update", "NULL handle");
    if (state(u) != BBF_UPD_STAGED) return bbf_err(err, BBF_E_STATE, "update", "nothing staged");
    if (!u->activation_ok) return bbf_err(err, BBF_E_STATE, "update", "no activation record for this installation (the running version is not a versioned install)");
    if (nget(u, "postponed_until") > bbf_unix_ms()) return bbf_err(err, BBF_E_STATE, "update", "postponed by the user");
    jobs = u->hooks.active_jobs ? u->hooks.active_jobs(u->hooks.user) : 0;
    if (jobs > 0) return bbf_err(err, BBF_E_BUSY, "update", "%d active job(s): finish or cancel them first; the update stays staged", jobs);
    if (u->hooks.save_work && (rc = u->hooks.save_work(u->hooks.user, err)) != BBF_OK) return rc;
    if ((rc = load_available(u, &m, err)) != BBF_OK) return fail(u, err);
    if (m.registry_format < registry_format_now(u)) {   /* a build that cannot open this registry is never made pending */
        int f = m.registry_format;
        pkg_manifest_free(&m.inv);
        return bbf_err(err, BBF_E_INCOMPATIBLE, "update", "update %s uses registry format %d < %d of this installation: refused", m.version, f, registry_format_now(u));
    }
    if (m.migration) {
        if (!u->hooks.backup_data) { pkg_manifest_free(&m.inv); return bbf_err(err, BBF_E_UNAVAILABLE, "update", "data migration needs the storage backup hook"); }
        if ((rc = u->hooks.backup_data(u->hooks.user, bbf_update_current(u), m.version, backup, sizeof backup, err)) != BBF_OK) { pkg_manifest_free(&m.inv); return fail(u, err); }
    }
    if (PKG_BACKEND_PKGREG) {   /* CR3-01: verified pre-update packages.db backup on EVERY apply (storage-verified copy) */
        char bn[PKG_VER_MAX + 40];
        snprintf(bn, sizeof bn, "packages-db-before-%s.bak", m.version);
        if (bbf_path_join(rbk, sizeof rbk, u->root, bn) != BBF_OK) { pkg_manifest_free(&m.inv); return bbf_err(err, BBF_E_ARG, "update", "path too long"); }
        if (bbf_exists(rbk)) bbf_remove(rbk);
        if ((rc = bbf_pkg__registry_backup(u->pm, rbk, err)) != BBF_OK) { pkg_manifest_free(&m.inv); return fail(u, err); }
    }
    {   /* backups of THIS transition, keyed by the version they protect against */
        cJSON *bs = cJSON_GetObjectItemCaseSensitive(u->st, "backups"), *b = cJSON_CreateObject();
        if (!bs) bs = cJSON_AddObjectToObject(u->st, "backups");
        cJSON_AddStringToObject(b, "workspace", backup);
        cJSON_AddStringToObject(b, "packages_db", rbk);
        cJSON_AddStringToObject(b, "packages_root", u->pm->root);
        cJSON_AddNumberToObject(b, "packages_db_schema", u->pm->schema_version);
        cJSON_AddStringToObject(b, "from", bbf_update_current(u));
        cJSON_AddNumberToObject(b, "from_registry_format", registry_format_now(u));
        cJSON_AddNumberToObject(b, "registry_format", m.registry_format);
        cJSON_AddBoolToObject(b, "data_migration", m.migration);
        cJSON_DeleteItemFromObjectCaseSensitive(bs, m.version);
        cJSON_AddItemToObject(bs, m.version, b);
    }
    pkg_manifest_free(&m.inv);
    if ((rc = save(u, err)) != BBF_OK) return rc;          /* backups recorded BEFORE the version becomes pending */
    {
        bbf_file_lock *ilk = NULL;
        if ((rc = inst_lock(u, &ilk, err)) != BBF_OK) return rc;   /* busy: stays staged, nothing pending */
        rc = bbf_activation_set_pending(u->root, sget(u, "staged"), u->max_attempts, err);
        bbf_file_unlock(ilk);
        if (rc != BBF_OK) return fail(u, err);
    }
    sset(u, "pending", sget(u, "staged"));
    set_state(u, BBF_UPD_PENDING_RESTART);
    return save(u, err);   /* the caller offers the restart (bbf_restart_via_launcher); the launcher starts the trial */
}

int bbf_update_postpone(bbf_update *u, int64_t until_ms) {
    if (!u) return BBF_E_ARG;
    nset(u, "postponed_until", until_ms);
    return save(u, NULL);
}

static void retention(bbf_update *u) {
    int removed = 0;
    if (u->hooks.version_in_use) bbf_update__gc(u, &removed, NULL);   /* without the in-use query nothing is deleted */
}

static int upd_u_health_ok(bbf_update *u, bbf_error *err) {
    int rc;
    if (!u) return bbf_err(err, BBF_E_ARG, "update", "NULL handle");
    if (state(u) != BBF_UPD_TRIAL) return BBF_OK;                       /* normal start: nothing to confirm */
    if ((rc = bbf_activation_confirm(u->root, u->running, err)) != BBF_OK) return fail(u, err);
    sset(u, "floor", u->running);
    sset(u, "pending", "");
    sset(u, "staged", "");
    cJSON_DeleteItemFromObjectCaseSensitive(u->st, "available");
    set_state(u, BBF_UPD_UPDATED);
    sync_activation(u);
    if ((rc = save(u, err)) != BBF_OK) return rc;
    retention(u);
    return BBF_OK;
}

static int upd_u_health_failed(bbf_update *u, const char *reason, bbf_error *err) {
    int rc;
    char failed[PKG_VER_MAX];
    if (!u) return bbf_err(err, BBF_E_ARG, "update", "NULL handle");
    if (state(u) != BBF_UPD_TRIAL) return bbf_err(err, BBF_E_STATE, "update", "no trial in progress");
    bbf_strlcpy(failed, u->running, sizeof failed);
    if ((rc = bbf_activation_fail(u->root, u->running, reason ? reason : "health check failed", err)) != BBF_OK) return fail(u, err);
    plan_rollback_of(u, failed, reason ? reason : "health check failed");
    sync_activation(u);
    save(u, NULL);
    /* the restore steps run before the known-good build uses the registry: the composition root closes the package
     * manager and calls bbf_update_resume_restore (packages.db first) before restarting; a launcher-driven start of an
     * older build without it finds the newer-schema registry INCOMPATIBLE and runs quarantined (CR3-01) */
    return bbf_err(err, BBF_E_STATE, "update", "update %s rolled back to %s: %s (restart required)", failed, bbf_update_current(u), reason ? reason : "health check failed");
}

static int upd_u_recover_last_known_good(bbf_update *u, bbf_error *err) {
    char prev[PKG_VER_MAX], d[PKG_PATH_MAX], cur[PKG_VER_MAX];
    int rc, prev_fmt = 1;
    bbf_activation a;
    if (!u) return bbf_err(err, BBF_E_ARG, "update", "NULL handle");
    if (!u->activation_ok) return bbf_err(err, BBF_E_STATE, "update", "no activation record");
    if (cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(u->st, "restore_plan"))) return bbf_err(err, BBF_E_STATE, "update", "a previous restore is still pending");
    BBF_STRUCT_INIT_HEADER(a, bbf_activation, 1);
    if ((rc = bbf_activation_read(u->root, &a, err)) != BBF_OK) return rc;
    bbf_strlcpy(prev, a.previous, sizeof prev);
    bbf_strlcpy(cur, a.current, sizeof cur);
    if (!prev[0]) return bbf_err(err, BBF_E_STATE, "update", "no retained known-good version");
    vdir(u, prev, d, sizeof d);
    if (pkg_path_local(d, "known-good version", err) != BBF_OK) return err ? err->code : BBF_E_FORBIDDEN;
    {   /* the retained version must still carry its signed manifest and intact inventory */
        char mp[PKG_PATH_MAX], sp[PKG_PATH_MAX], *mb = NULL, *sb = NULL;
        size_t mn = 0, sn = 0;
        umf m;
        bbf_path_join(mp, sizeof mp, d, "update-manifest.json");
        bbf_path_join(sp, sizeof sp, d, "update-manifest.json.sig");
        if (bbf_read_file(mp, &mb, &mn) != BBF_OK || bbf_read_file(sp, &sb, &sn) != BBF_OK) {
            bbf_free(mb); bbf_free(sb);
            return bbf_err(err, BBF_E_VERIFY, "update", "known-good version %s has no signed manifest (the originally installed core is recovered by reinstall)", prev);
        }
        rc = pkg_trust_verify(u->trust, PKG_DOMAIN_UPDATE, mb, mn, sb, PKG_ALLOW_UPDATE, NULL, 0, err);
        if (rc == BBF_OK) rc = parse_update_manifest(u, mb, mn, prev, &m, err);
        if (rc == BBF_OK) { prev_fmt = m.registry_format; rc = pkg_verify_inventory(&m.inv, d, 1, err); pkg_manifest_free(&m.inv); }
        bbf_free(mb); bbf_free(sb);
        if (rc != BBF_OK) return rc;
    }
    /* D11-8: a build from before packages.db would write registry.json, which is never re-imported */
    if (prev_fmt < 2 && registry_format_now(u) >= 2)
        return bbf_err(err, BBF_E_INCOMPATIBLE, "update", "%s predates the packages.db migration (registry format %d < %d): recovery refused", prev, prev_fmt, registry_format_now(u));
    {   /* the backups taken when moving to the current version restore the known-good version's data; a known-good
         * build whose storage predates the current packages.db schema (CR3-01) REQUIRES the compatible pre-update
         * registry taken when leaving it, else recovery is refused (the newer registry is never shared) */
        const cJSON *b = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(u->st, "backups"), cur);
        int required = prev_fmt < registry_format_now(u);
        if (required && (!cJSON_IsObject(b) || !jstr(b, "packages_db")[0] || !bbf_version_identical(jstr(b, "from")[0] ? jstr(b, "from") : "0.0.0", prev)))
            return bbf_err(err, BBF_E_INCOMPATIBLE, "update", "%s predates this registry schema (format %d < %d) and no compatible pre-update packages.db backup exists: recovery refused", prev, prev_fmt, registry_format_now(u));
        if (cJSON_IsObject(b)) {
            plan_add_db(u, cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(b, "data_migration")) || required ? b : NULL, required);
            plan_add(u, "workspace", "backup_id", jstr(b, "workspace"));
        }
    }
    if ((rc = save(u, err)) != BBF_OK) return rc;   /* plan durable before the activation changes */
    {
        bbf_file_lock *ilk = NULL;
        if ((rc = inst_lock(u, &ilk, err)) != BBF_OK) return rc;
        rc = bbf_activation_recover_previous(u->root, err);
        bbf_file_unlock(ilk);
        if (rc != BBF_OK) return fail(u, err);
    }
    set_state(u, BBF_UPD_ROLLED_BACK);
    sset(u, "last_error", "explicit last-known-good recovery (restart required)");
    sync_activation(u);
    run_restore_plan(u, 0, NULL, NULL);   /* packages.db step: bbf_update_resume_restore before the next bbf_pkg_open */
    return save(u, err);
}

int bbf_update__gc(bbf_update *u, int *removed, bbf_error *err) {
    cJSON *vl, *keep;
    bbf_file_lock *ilk = NULL;
    int i, n, rm = 0;
    if (removed) *removed = 0;
    if (!u) return bbf_err(err, BBF_E_ARG, "update", "NULL handle");
    if (!u->hooks.version_in_use) return bbf_err(err, BBF_E_UNAVAILABLE, "update", "no in-use query: old versions are kept (fail-closed, D-08)");
    if (inst_lock(u, &ilk, err) != BBF_OK) return err ? err->code : BBF_E_BUSY;   /* pruning waits for a later run */
    vl = cJSON_GetObjectItemCaseSensitive(u->st, "version_dirs");
    keep = cJSON_CreateArray();
    n = cJSON_GetArraySize(vl);
    for (i = 0; i < n; i++) {
        const char *v = cJSON_GetArrayItem(vl, i)->valuestring;
        char d[PKG_PATH_MAX];
        int k = bbf_version_identical(v, sget(u, "current")) || bbf_version_identical(v, sget(u, "previous")) ||
                bbf_version_identical(v, sget(u, "pending")) || bbf_version_identical(v, sget(u, "staged")) ||
                bbf_version_identical(v, u->running) || u->hooks.version_in_use(u->hooks.user, v);
        vdir(u, v, d, sizeof d);
        if (!k && d[0] && pkg_path_local(d, "old version", NULL) == BBF_OK && bbf_rmtree(d) == BBF_OK) { rm++; continue; }
        cJSON_AddItemToArray(keep, cJSON_CreateString(v));
    }
    bbf_file_unlock(ilk);
    cJSON_ReplaceItemInObjectCaseSensitive(u->st, "version_dirs", keep);
    if (!vl) cJSON_AddItemToObject(u->st, "version_dirs", keep);
    if (removed) *removed = rm;
    return save(u, err);
}

char *bbf_update_status_json(bbf_update *u) {
    cJSON *o;
    char *s, *r;
    const cJSON *a;
    if (!u) return NULL;
    o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "state", bbf_update_state_name(state(u)));
    cJSON_AddStringToObject(o, "current", bbf_update_current(u));
    cJSON_AddStringToObject(o, "running", u->running);
    cJSON_AddStringToObject(o, "known_good", sget(u, "previous"));
    cJSON_AddStringToObject(o, "pending", sget(u, "pending"));
    a = cJSON_GetObjectItemCaseSensitive(u->st, "available");
    if (cJSON_IsObject(a)) {
        cJSON_AddStringToObject(o, "available", cJSON_GetObjectItemCaseSensitive(a, "version")->valuestring);
        cJSON_AddNumberToObject(o, "download_bytes", cJSON_GetObjectItemCaseSensitive(a, "bytes")->valuedouble);
        cJSON_AddStringToObject(o, "notes", cJSON_GetObjectItemCaseSensitive(a, "notes")->valuestring);
    }
    cJSON_AddStringToObject(o, "last_error", sget(u, "last_error"));
    cJSON_AddNumberToObject(o, "next_check_ms", (double)nget(u, "next_check_ms"));
    cJSON_AddBoolToObject(o, "restart_required", state(u) == BBF_UPD_PENDING_RESTART);
    cJSON_AddItemToObject(o, "bad_versions", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(u->st, "bad_versions"), 1));
    cJSON_AddStringToObject(o, "trust_mode", pkg_trust_is_test_build() ? "test-fixture" : "production");
    cJSON_AddBoolToObject(o, "restore_pending", cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(u->st, "restore_plan")) > 0);
    {   /* a pending packages.db step means the root must quarantine the registry until bbf_update_resume_restore ran */
        const cJSON *x;
        int db = 0;
        cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(u->st, "restore_plan"))
            if (!strcmp(jstr(x, "kind"), "packages_db") && !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(x, "done"))) db = 1;
        cJSON_AddBoolToObject(o, "registry_restore_pending", db);
    }
    cJSON_AddBoolToObject(o, "activation", u->activation_ok);
    cJSON_AddNumberToObject(o, "registry_format", registry_format_now(u));
    s = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    r = s ? bbf_strdup(s) : NULL;
    cJSON_free(s);
    return r;
}

/* ------------------------------------------------------------------ v1.3.0 REQ D-10: pm-less restore-plan resume */
int bbf_update_resume_restore(const bbf_update_config *cfg, const bbf_update_hooks *hooks, int *resumed, bbf_error *err) {
    bbf_update *u;
    char *d = NULL;
    size_t n = 0;
    int rc, done = 0, ws_pending = 0;
    const cJSON *x;
    bbf_activation act;
    if (resumed) *resumed = 0;
    if (!resumed || !cfg || !cfg->app_root || !cfg->temp_root || !cfg->current_version) return bbf_err(err, BBF_E_ARG, "update", "incomplete config");
    if (cfg->abi != 1 || cfg->size < (uint32_t)sizeof *cfg) return bbf_err(err, BBF_E_INCOMPATIBLE, "update", "config abi/size");
    if (hooks && (hooks->abi != 1 || hooks->size < (uint32_t)sizeof *hooks)) return bbf_err(err, BBF_E_INCOMPATIBLE, "update", "hooks abi/size");
    if (!bbf_version_package_valid(cfg->current_version)) return bbf_err(err, BBF_E_ARG, "update", "running version is not canonical SemVer");
    if ((rc = pkg_path_local(cfg->app_root, "app_root", err)) != BBF_OK) return rc;
    if (strlen(cfg->app_root) > 700 || strlen(cfg->temp_root) > 700) return bbf_err(err, BBF_E_ARG, "update", "path too long");
    u = (bbf_update *)bbf_alloc(sizeof *u);
    if (!u) return bbf_err(err, BBF_E_INTERNAL, "update", "out of memory");
    memset(u, 0, sizeof *u);
    bbf_strlcpy(u->root, cfg->app_root, sizeof u->root);
    bbf_path_join(u->versions, sizeof u->versions, u->root, "versions");
    bbf_path_join(u->state_path, sizeof u->state_path, u->root, "update-state.json");
    bbf_strlcpy(u->running, cfg->current_version, sizeof u->running);
    if (hooks) u->hooks = *hooks;
    if (bbf_read_file(u->state_path, &d, &n) != BBF_OK || !n) { bbf_free(d); bbf_free(u); return BBF_OK; }   /* never updated */
    u->st = cJSON_ParseWithLength(d, n);
    bbf_free(d);
    if (!cJSON_IsObject(u->st)) { cJSON_Delete(u->st); bbf_free(u); return bbf_err(err, BBF_E_FORMAT, "update", "update state unreadable: registry stays quarantined"); }
    BBF_STRUCT_INIT_HEADER(act, bbf_activation, 1);
    if (bbf_activation_read(u->root, &act, NULL) == BBF_OK) u->activation_ok = 1;
    /* a launcher-driven rollback this build could not take part in is detected here (CR3-01) */
    sync_activation(u);
    cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(u->st, "restore_plan")) {
        if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(x, "done"))) continue;
        if (!strcmp(jstr(x, "kind"), "workspace")) ws_pending = 1;
        if (!strcmp(jstr(x, "kind"), "packages_db") && pkg_live_on_root(jstr(x, "packages_root"))) {
            cJSON_Delete(u->st); bbf_free(u);
            return bbf_err(err, BBF_E_BUSY, "update", "a package manager is open on the registry to restore (nothing changed)");
        }
    }
    if (ws_pending && (!hooks || !hooks->restore_data)) {
        cJSON_Delete(u->st); bbf_free(u);
        return bbf_err(err, BBF_E_ARG, "update", "a workspace restore step is pending: hooks->restore_data required (nothing changed)");
    }
    rc = run_restore_plan(u, 1, &done, err);
    *resumed = done;
    cJSON_Delete(u->st);
    bbf_free(u);
    return rc;
}

int bbf_update_check(bbf_update *u, int force, int *found, bbf_error *err) {   /* N-12: under the package manager's single owner */
    int r;
    if (!u || !u->pm || !pkg_handle_live(u->pm)) return upd_u_check(u, force, found, err);
    if (pkg_owner_enter(u->pm, err) != BBF_OK) return BBF_E_BUSY;
    r = upd_u_check(u, force, found, err);
    pkg_owner_leave(u->pm);
    return r;
}

int bbf_update_download_and_stage(bbf_update *u, const bbf_progress *pr, bbf_error *err) {   /* N-12: under the package manager's single owner */
    int r;
    if (!u || !u->pm || !pkg_handle_live(u->pm)) return upd_u_download_and_stage(u, pr, err);
    if (pkg_owner_enter(u->pm, err) != BBF_OK) return BBF_E_BUSY;
    r = upd_u_download_and_stage(u, pr, err);
    pkg_owner_leave(u->pm);
    return r;
}

int bbf_update_apply(bbf_update *u, bbf_error *err) {   /* N-12: under the package manager's single owner */
    int r;
    if (!u || !u->pm || !pkg_handle_live(u->pm)) return upd_u_apply(u, err);
    if (pkg_owner_enter(u->pm, err) != BBF_OK) return BBF_E_BUSY;
    r = upd_u_apply(u, err);
    pkg_owner_leave(u->pm);
    return r;
}

int bbf_update_health_ok(bbf_update *u, bbf_error *err) {   /* N-12: under the package manager's single owner */
    int r;
    if (!u || !u->pm || !pkg_handle_live(u->pm)) return upd_u_health_ok(u, err);
    if (pkg_owner_enter(u->pm, err) != BBF_OK) return BBF_E_BUSY;
    r = upd_u_health_ok(u, err);
    pkg_owner_leave(u->pm);
    return r;
}

int bbf_update_health_failed(bbf_update *u, const char *reason, bbf_error *err) {   /* N-12: under the package manager's single owner */
    int r;
    if (!u || !u->pm || !pkg_handle_live(u->pm)) return upd_u_health_failed(u, reason, err);
    if (pkg_owner_enter(u->pm, err) != BBF_OK) return BBF_E_BUSY;
    r = upd_u_health_failed(u, reason, err);
    pkg_owner_leave(u->pm);
    return r;
}

int bbf_update_recover_last_known_good(bbf_update *u, bbf_error *err) {   /* N-12: under the package manager's single owner */
    int r;
    if (!u || !u->pm || !pkg_handle_live(u->pm)) return upd_u_recover_last_known_good(u, err);
    if (pkg_owner_enter(u->pm, err) != BBF_OK) return BBF_E_BUSY;
    r = upd_u_recover_last_known_good(u, err);
    pkg_owner_leave(u->pm);
    return r;
}
