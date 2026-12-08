/* Core update manager — GitHub Releases discovery, signed update manifest, staging, deferral, trial boot, health
 * check, rollback with data restore. Owner: D-PACKAGES. See bbu_update.h for the model.
 * New in Phase 02 (PR #9 had no core updater). Reuses D's verifier (pkg_trust_verify), safe extraction (pkg_extract),
 * inventory check (pkg_verify_inventory) and A's transport/URL policy/atomic file writes; no second HTTP stack. */
#include "bbu_update.h"
#include <stdio.h>
#include <string.h>

#define BBU_MAX_RELEASES_BYTES (1024u * 1024u)
#define BBU_DAY_MS 86400000LL

struct bbu {
    char root[PKG_PATH_MAX], versions[PKG_PATH_MAX], temp[PKG_PATH_MAX], state_path[PKG_PATH_MAX];
    char running[PKG_VER_MAX], platform[32], url[PKG_PATH_MAX];
    uint32_t core_api;
    int64_t interval;
    int max_attempts;
    bbu_hooks hooks;
    const pkg_trust *trust;
    const bbf_transport *tr;
    cJSON *st;
};

const char *bbu_state_name(int s) {
    static const char *n[] = { "idle", "available", "staged", "pending_restart", "trial", "updated", "rolled_back", "failed" };
    return s >= 0 && s <= BBU_FAILED ? n[s] : "unknown";
}

static const char *sget(bbu *u, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(u->st, k);
    return cJSON_IsString(v) ? v->valuestring : "";
}
static int64_t nget(bbu *u, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(u->st, k);
    return cJSON_IsNumber(v) ? (int64_t)v->valuedouble : 0;
}
static void sset(bbu *u, const char *k, const char *v) {
    if (cJSON_GetObjectItemCaseSensitive(u->st, k)) cJSON_ReplaceItemInObjectCaseSensitive(u->st, k, cJSON_CreateString(v ? v : ""));
    else cJSON_AddStringToObject(u->st, k, v ? v : "");
}
static void nset(bbu *u, const char *k, int64_t v) {
    if (cJSON_GetObjectItemCaseSensitive(u->st, k)) cJSON_ReplaceItemInObjectCaseSensitive(u->st, k, cJSON_CreateNumber((double)v));
    else cJSON_AddNumberToObject(u->st, k, (double)v);
}
static int state(bbu *u) { return (int)nget(u, "state"); }
static void set_state(bbu *u, int s) { nset(u, "state", s); sset(u, "state_name", bbu_state_name(s)); }
static int save(bbu *u, bbf_error *err) {
    char *s = cJSON_Print(u->st);
    int rc;
    if (!s) return bbf_err(err, BBF_E_INTERNAL, "update", "serialisation failed");
    rc = bbf_write_file_atomic(u->state_path, s, strlen(s));
    cJSON_free(s);
    return rc == BBF_OK ? BBF_OK : bbf_err(err, rc, "update", "update state write failed (%s)", bbf_status_name(rc));
}
static int fail(bbu *u, bbf_error *err) {   /* persist the last error for SET-05 */
    if (err && err->code != BBF_OK) { sset(u, "last_error", err->message); save(u, NULL); }
    return err ? err->code : BBF_E_INTERNAL;
}
static int is_bad(bbu *u, const char *ver) {
    const cJSON *b, *x;
    b = cJSON_GetObjectItemCaseSensitive(u->st, "bad_versions");
    cJSON_ArrayForEach(x, b) if (cJSON_IsString(x) && bbf_version_identical(x->valuestring, ver)) return 1;
    return 0;
}
static void mark_bad(bbu *u, const char *ver) {
    cJSON *b = cJSON_GetObjectItemCaseSensitive(u->st, "bad_versions");
    if (!b) b = cJSON_AddArrayToObject(u->st, "bad_versions");
    if (!is_bad(u, ver)) cJSON_AddItemToArray(b, cJSON_CreateString(ver));
}
static void vdir(bbu *u, const char *ver, char *out, size_t cap) { if (bbf_path_join(out, cap, u->versions, ver) != BBF_OK) out[0] = 0; }

bbu *bbu_open(const bbu_config *cfg, const bbu_hooks *hooks, const pkg_trust *trust, const bbf_transport *transport, bbf_error *err) {
    bbu *u;
    char *d = NULL;
    size_t n = 0;
    if (!cfg || !cfg->app_root || !cfg->temp_root || !cfg->current_version || !cfg->platform || !trust) { bbf_err(err, BBF_E_ARG, "update", "incomplete config"); return NULL; }
    if (!bbf_version_package_valid(cfg->current_version)) { bbf_err(err, BBF_E_ARG, "update", "running version \"%s\" is not canonical SemVer", cfg->current_version); return NULL; }
    if (cfg->allow_prerelease) { bbf_err(err, BBF_E_UNSUPPORTED, "update", "pre-release channel is a future opt-in, not in Phase 02"); return NULL; }
    if (pkg_path_local(cfg->app_root, "app_root", err) != BBF_OK || pkg_path_local(cfg->temp_root, "temp_root", err) != BBF_OK) return NULL;
    if (strlen(cfg->app_root) > 700 || strlen(cfg->temp_root) > 700 || strlen(cfg->platform) >= 32) { bbf_err(err, BBF_E_ARG, "update", "path too long"); return NULL; }
    u = (bbu *)bbf_alloc(sizeof *u);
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
    u->max_attempts = cfg->max_boot_attempts > 0 ? cfg->max_boot_attempts : 2;
    if (hooks) u->hooks = *hooks;
    u->trust = trust;
    u->tr = transport;
    bbf_mkdirs(u->versions);
    bbf_mkdirs(u->temp);
    if (bbf_read_file(u->state_path, &d, &n) == BBF_OK && n) u->st = cJSON_ParseWithLength(d, n);
    bbf_free(d);
    if (!cJSON_IsObject(u->st)) {
        cJSON_Delete(u->st);
        u->st = cJSON_CreateObject();
        cJSON_AddNumberToObject(u->st, "schema", 1);
        set_state(u, BBU_IDLE);
        sset(u, "current", u->running);
        sset(u, "previous", "");
        sset(u, "floor", u->running);
        save(u, NULL);
    }
    if (!sget(u, "current")[0]) sset(u, "current", u->running);
    {   /* restart recovery: a staging interrupted by a crash/kill leaves <versions>/<v>.staging; it is never used */
        const cJSON *av = cJSON_GetObjectItemCaseSensitive(u->st, "available");
        const cJSON *ver = cJSON_IsObject(av) ? cJSON_GetObjectItemCaseSensitive(av, "version") : NULL;
        if (cJSON_IsString(ver) && bbf_version_package_valid(ver->valuestring)) {
            char vd[PKG_PATH_MAX], t[PKG_PATH_MAX + 16];
            vdir(u, ver->valuestring, vd, sizeof vd);
            snprintf(t, sizeof t, "%s.staging", vd);
            if (vd[0] && bbf_exists(t)) { bbf_rmtree(t); sset(u, "last_error", "interrupted staging discarded at start"); save(u, NULL); }
        }
    }
    return u;
}

void bbu_close(bbu *u) { if (!u) return; cJSON_Delete(u->st); bbf_free(u); }
int bbu_state_get(bbu *u) { return u ? state(u) : BBF_E_ARG; }
const char *bbu_current(bbu *u) { return u ? sget(u, "current") : ""; }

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

typedef struct umf { char version[PKG_VER_MAX], payload[256], sha[65], entry[256]; uint64_t bytes, unpacked; int migration; pkg_manifest inv; } umf;

static int parse_update_manifest(bbu *u, const char *d, size_t n, const char *tag_ver, umf *m, bbf_error *err) {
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
        if (strcmp(chan, "stable")) { rc = bbf_err(err, BBF_E_UNSUPPORTED, "update", "only the stable channel is accepted"); goto out; }
        if (!entry[0] || !bbf_path_component_safe(entry)) { rc = bbf_err(err, BBF_E_FORMAT, "update", "entry missing/unsafe"); goto out; }
        bbf_strlcpy(m->entry, entry, sizeof m->entry);
    }
    v = cJSON_GetObjectItemCaseSensitive(j, "data_migration");
    m->migration = cJSON_IsTrue(v);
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
static void backoff(bbu *u, int code) {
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

int bbu_check(bbu *u, int force, int *found, bbf_error *err) {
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
    if (s == BBU_STAGED || s == BBU_PENDING_RESTART || s == BBU_TRIAL) return bbf_err(err, BBF_E_STATE, "update", "an update is already %s", bbu_state_name(s));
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
        if (bbf_version_cmp(tv, sget(u, "current")) <= 0 || bbf_version_cmp(tv, sget(u, "floor")) <= 0 || is_bad(u, tv)) continue;
        if (best && bbf_version_cmp(tv, best_ver) <= 0) continue;
        best = r;
        bbf_strlcpy(best_ver, tv, sizeof best_ver);
    }
    if (!best) { cJSON_Delete(rels); sset(u, "last_error", ""); set_state(u, BBU_IDLE); return save(u, err); }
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
                set_state(u, BBU_AVAILABLE);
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

static int load_available(bbu *u, umf *m, bbf_error *err) {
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

int bbu_download_and_stage(bbu *u, const bbf_progress *pr, bbf_error *err) {
    umf m;
    char part[PKG_PATH_MAX + 8], dl[PKG_PATH_MAX], dst[PKG_PATH_MAX], tmpd[PKG_PATH_MAX + 16], h[65];
    uint64_t freeb = 0, nb = 0;
    uint32_t nf = 0;
    int rc;
    bbf_extract_limits lim;
    if (!u) return bbf_err(err, BBF_E_ARG, "update", "NULL handle");
    if (state(u) != BBU_AVAILABLE) return bbf_err(err, BBF_E_STATE, "update", "nothing to download (state %s)", bbu_state_name(state(u)));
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
        bbf_path_join(mp, sizeof mp, tmpd, "update-manifest.json");
        bbf_write_file_atomic(mp, cJSON_GetObjectItemCaseSensitive(a, "manifest")->valuestring, strlen(cJSON_GetObjectItemCaseSensitive(a, "manifest")->valuestring));
        bbf_path_join(mp, sizeof mp, tmpd, "update-manifest.json.sig");
        bbf_write_file_atomic(mp, cJSON_GetObjectItemCaseSensitive(a, "manifest_sig")->valuestring, strlen(cJSON_GetObjectItemCaseSensitive(a, "manifest_sig")->valuestring));
        bbf_crash_point("upd.stage.extracted");
        if (bbf_exists(dst)) bbf_rmtree(dst);         /* never the running/current/previous version (checked above) */
        rc = bbf_rename(tmpd, dst);
        if (rc != BBF_OK) rc = bbf_err(err, rc, "update", "staging rename failed");
    }
    if (rc != BBF_OK) { bbf_rmtree(tmpd); pkg_manifest_free(&m.inv); if (rc == BBF_CANCELLED) return rc; return fail(u, err); }
    sset(u, "staged", m.version);
    {   /* every version directory D created is recorded, so retention never needs to enumerate or guess */
        cJSON *vl = cJSON_GetObjectItemCaseSensitive(u->st, "version_dirs"), *x;
        int have = 0;
        if (!vl) vl = cJSON_AddArrayToObject(u->st, "version_dirs");
        cJSON_ArrayForEach(x, vl) if (cJSON_IsString(x) && bbf_version_identical(x->valuestring, m.version)) have = 1;
        if (!have) cJSON_AddItemToArray(vl, cJSON_CreateString(m.version));
    }
    set_state(u, BBU_STAGED);
    pkg_manifest_free(&m.inv);
    pkg_progress(pr, 1.0, "staged");
    return save(u, err);
}

int bbu_apply(bbu *u, bbf_error *err) {
    char backup[256] = "";
    int rc, jobs;
    umf m;
    if (!u) return bbf_err(err, BBF_E_ARG, "update", "NULL handle");
    if (state(u) != BBU_STAGED) return bbf_err(err, BBF_E_STATE, "update", "nothing staged");
    if (nget(u, "postponed_until") > bbf_unix_ms()) return bbf_err(err, BBF_E_STATE, "update", "postponed by the user");
    jobs = u->hooks.active_jobs ? u->hooks.active_jobs(u->hooks.user) : 0;
    if (jobs > 0) return bbf_err(err, BBF_E_BUSY, "update", "%d active job(s): finish or cancel them first; the update stays staged", jobs);
    if (u->hooks.save_work && (rc = u->hooks.save_work(u->hooks.user, err)) != BBF_OK) return rc;
    if ((rc = load_available(u, &m, err)) != BBF_OK) return fail(u, err);
    if (m.migration) {
        if (!u->hooks.backup_data) { pkg_manifest_free(&m.inv); return bbf_err(err, BBF_E_UNAVAILABLE, "update", "data migration needs the storage backup API (REQ D-03)"); }
        if ((rc = u->hooks.backup_data(u->hooks.user, sget(u, "current"), m.version, backup, sizeof backup, err)) != BBF_OK) { pkg_manifest_free(&m.inv); return fail(u, err); }
    }
    pkg_manifest_free(&m.inv);
    sset(u, "pending", sget(u, "staged"));
    sset(u, "backup_id", backup);
    nset(u, "attempts", 0);
    set_state(u, BBU_PENDING_RESTART);
    return save(u, err);   /* caller (A launcher) exits cleanly; bbu_boot_select starts the pending version */
}

int bbu_postpone(bbu *u, int64_t until_ms) {
    if (!u) return BBF_E_ARG;
    nset(u, "postponed_until", until_ms);
    return save(u, NULL);
}

static int do_rollback(bbu *u, const char *why, bbf_error *err) {
    const char *b = sget(u, "backup_id");
    int rc = BBF_OK;
    char failed[PKG_VER_MAX];
    bbf_strlcpy(failed, sget(u, "pending"), sizeof failed);
    if (b[0] && u->hooks.restore_data) rc = u->hooks.restore_data(u->hooks.user, b, err);   /* old data with old app */
    mark_bad(u, failed);
    sset(u, "pending", "");
    sset(u, "staged", "");
    sset(u, "last_error", why);
    nset(u, "attempts", 0);
    set_state(u, rc == BBF_OK ? BBU_ROLLED_BACK : BBU_FAILED);
    save(u, NULL);
    if (rc != BBF_OK) return bbf_err(err, rc, "update", "rolled back to %s but data restore failed: manual recovery needed (%s)", sget(u, "current"), err ? err->message : "");
    return bbf_err(err, BBF_E_STATE, "update", "update %s rolled back to %s: %s", failed, sget(u, "current"), why);
}

int bbu_boot_select(bbu *u, char *version, size_t cap, bbf_error *err) {
    int64_t a;
    char d[PKG_PATH_MAX];
    if (!u || !version || !cap) return bbf_err(err, BBF_E_ARG, "update", "bad arguments");
    if ((state(u) == BBU_PENDING_RESTART || state(u) == BBU_TRIAL) && sget(u, "pending")[0]) {
        a = nget(u, "attempts");
        vdir(u, sget(u, "pending"), d, sizeof d);
        if (a >= u->max_attempts || !bbf_exists(d)) {
            bbf_error e2;
            do_rollback(u, a >= u->max_attempts ? "new version did not report healthy within the allowed attempts" : "staged version missing", &e2);
            bbf_strlcpy(version, sget(u, "current"), cap);
            return BBF_OK;
        }
        nset(u, "attempts", a + 1);                       /* durable BEFORE launch: a crash loop cannot run forever */
        set_state(u, BBU_TRIAL);
        if (save(u, err) != BBF_OK) { bbf_strlcpy(version, sget(u, "current"), cap); return BBF_OK; }
        bbf_strlcpy(version, sget(u, "pending"), cap);
        return BBF_OK;
    }
    bbf_strlcpy(version, sget(u, "current"), cap);
    return BBF_OK;
}

int bbu_health_ok(bbu *u, bbf_error *err) {
    char prev[PKG_VER_MAX];
    if (!u) return bbf_err(err, BBF_E_ARG, "update", "NULL handle");
    if (state(u) != BBU_TRIAL) return BBF_OK;                       /* normal start: nothing to confirm */
    bbf_strlcpy(prev, sget(u, "current"), sizeof prev);
    sset(u, "previous", prev);                                      /* known-good retained */
    sset(u, "current", sget(u, "pending"));
    sset(u, "floor", sget(u, "pending"));
    sset(u, "pending", "");
    sset(u, "staged", "");
    sset(u, "backup_id", "");
    nset(u, "attempts", 0);
    cJSON_DeleteItemFromObjectCaseSensitive(u->st, "available");
    set_state(u, BBU_UPDATED);
    /* retention: current + previous (known-good) are kept; older version directories are never deleted
     * automatically in Phase 02 (cleanup needs A's launcher to prove they are not mapped: REQ D-08) */
    return save(u, err);
}

int bbu_health_failed(bbu *u, const char *reason, bbf_error *err) {
    if (!u) return bbf_err(err, BBF_E_ARG, "update", "NULL handle");
    if (state(u) != BBU_TRIAL) return bbf_err(err, BBF_E_STATE, "update", "no trial in progress");
    return do_rollback(u, reason ? reason : "health check failed", err);
}

int bbu_recover_last_known_good(bbu *u, bbf_error *err) {
    char prev[PKG_VER_MAX], d[PKG_PATH_MAX], cur[PKG_VER_MAX];
    if (!u) return bbf_err(err, BBF_E_ARG, "update", "NULL handle");
    bbf_strlcpy(prev, sget(u, "previous"), sizeof prev);
    if (!prev[0]) return bbf_err(err, BBF_E_STATE, "update", "no retained known-good version");
    vdir(u, prev, d, sizeof d);
    if (pkg_path_local(d, "known-good version", err) != BBF_OK) return err ? err->code : BBF_E_FORBIDDEN;
    {   /* the retained version must still carry its signed manifest and intact inventory */
        char mp[PKG_PATH_MAX], sp[PKG_PATH_MAX], *mb = NULL, *sb = NULL;
        size_t mn = 0, sn = 0;
        umf m;
        int rc;
        bbf_path_join(mp, sizeof mp, d, "update-manifest.json");
        bbf_path_join(sp, sizeof sp, d, "update-manifest.json.sig");
        if (bbf_read_file(mp, &mb, &mn) != BBF_OK || bbf_read_file(sp, &sb, &sn) != BBF_OK) {
            bbf_free(mb); bbf_free(sb);
            return bbf_err(err, BBF_E_VERIFY, "update", "known-good version %s has no signed manifest (the originally installed core is recovered by reinstall)", prev);
        }
        rc = pkg_trust_verify(u->trust, PKG_DOMAIN_UPDATE, mb, mn, sb, PKG_ALLOW_UPDATE, NULL, 0, err);
        if (rc == BBF_OK) rc = parse_update_manifest(u, mb, mn, prev, &m, err);
        if (rc == BBF_OK) { rc = pkg_verify_inventory(&m.inv, d, 1, err); pkg_manifest_free(&m.inv); }
        bbf_free(mb); bbf_free(sb);
        if (rc != BBF_OK) return rc;
    }
    bbf_strlcpy(cur, sget(u, "current"), sizeof cur);
    sset(u, "current", prev);
    sset(u, "previous", cur);
    set_state(u, BBU_ROLLED_BACK);
    sset(u, "last_error", "explicit last-known-good recovery");
    return save(u, err);
}

int bbu_gc(bbu *u, int *removed, bbf_error *err) {
    cJSON *vl, *keep;
    int i, n, rm = 0;
    if (removed) *removed = 0;
    if (!u) return bbf_err(err, BBF_E_ARG, "update", "NULL handle");
    if (!u->hooks.version_in_use) return bbf_err(err, BBF_E_UNAVAILABLE, "update", "no in-use query: old versions are kept (fail-closed, D-08)");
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
    cJSON_ReplaceItemInObjectCaseSensitive(u->st, "version_dirs", keep);
    if (!vl) cJSON_AddItemToObject(u->st, "version_dirs", keep);
    if (removed) *removed = rm;
    return save(u, err);
}

char *bbu_status_json(bbu *u) {
    cJSON *o;
    char *s, *r;
    const cJSON *a;
    if (!u) return NULL;
    o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "state", bbu_state_name(state(u)));
    cJSON_AddStringToObject(o, "current", sget(u, "current"));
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
    cJSON_AddBoolToObject(o, "restart_required", state(u) == BBU_PENDING_RESTART);
    cJSON_AddItemToObject(o, "bad_versions", cJSON_Duplicate(cJSON_GetObjectItemCaseSensitive(u->st, "bad_versions"), 1));
    cJSON_AddStringToObject(o, "trust_mode", pkg_trust_is_test_build() ? "test-fixture" : "production");
    s = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    r = s ? bbf_strdup(s) : NULL;
    cJSON_free(s);
    return r;
}
