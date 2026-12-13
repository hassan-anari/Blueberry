/* Native module host + capability registry (BB-CORE-016/018, TB-003/TB-004). Owner: A-CORE.
 * Provenance: PR #9 spikes/unified_foundation/src/core/bbf_registry.c @ e078bf7 — module table, lazy load
 * (LoadLibraryExW safe search order -> entry(host_abi) -> negotiate -> create), dependency edges recorded by
 * require(), A/B/C/D unload contract, unmap check after FreeLibrary, diagnostics JSON. Phase 02 changes: trust gate
 * (D) is the only way to obtain a native binary path (fail-closed when absent), TIMEOUT instead of BUSY for an
 * undrained cancel-and-unload, event-based drain wait (no sleep polling), capability states, main-thread assertions.
 *
 * One host per process (the module ABI's host callbacks carry no user pointer). Main-thread functions assert affinity
 * in assert builds; bbf_host_submit / bbf_host_is_loaded are callable from any thread (host mutex). */
#include "bbf_host_internal.h"
#include "bbf_admission.h"
#include "bbf_jobs_internal.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_crypto.h"
#include "bbf_assert.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bbf_host *g_host;   /* one host per process */

/* ------------------------------------------------------------------ helpers */
static int find_mod(bbf_host *h, const char *id) {
    int i;
    if (!id) return -1;
    for (i = 0; i < h->nmods; i++) if (!strcmp(h->mods[i].id, id)) return i;
    return -1;
}

static int is_loaded_state(int s) { return s == BBF_MOD_READY || s == BBF_MOD_BUSY || s == BBF_MOD_CANCELLING || s == BBF_MOD_UNLOADING; }

static int cap_state_of(const module *m) {
    switch (m->state) {
    case BBF_MOD_UNAVAILABLE: return BBF_CAP_NOT_INSTALLED;
    case BBF_MOD_INSTALLED: return m->incompatible ? BBF_CAP_INCOMPATIBLE : BBF_CAP_INSTALLED;
    case BBF_MOD_LOADING: return BBF_CAP_LOADING;
    case BBF_MOD_READY: return BBF_CAP_READY;
    case BBF_MOD_BUSY: case BBF_MOD_CANCELLING: case BBF_MOD_UNLOADING: return BBF_CAP_BUSY;
    case BBF_MOD_FAILED: return m->incompatible ? BBF_CAP_INCOMPATIBLE : BBF_CAP_FAILED;
    default: return BBF_CAP_NOT_IMPLEMENTED;
    }
}

/* register every capability in a comma list for module index mi (idempotent) */
static void learn_caps(bbf_host *h, int mi, const char *list) {
    const char *p = list;
    while (p && *p) {
        const char *e = strchr(p, ',');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        while (n && *p == ' ') { p++; n--; }
        while (n && p[n - 1] == ' ') n--;
        if (n && n < 64) {
            int i, found = 0;
            for (i = 0; i < h->ncaps; i++)
                if (strlen(h->caps[i].cap_id) == n && !strncmp(h->caps[i].cap_id, p, n)) { found = 1; h->caps[i].module = mi; }
            if (!found && h->ncaps < MAX_CAPS) {
                memcpy(h->caps[h->ncaps].cap_id, p, n);
                h->caps[h->ncaps].cap_id[n] = 0;
                h->caps[h->ncaps].module = mi;
                h->ncaps++;
            }
        }
        p = e ? e + 1 : NULL;
    }
}

static void notify(bbf_host *h, int mi) {
    int i, k, st = cap_state_of(&h->mods[mi]);
    for (i = 0; i < h->ncaps; i++) {
        if (h->caps[i].module != mi) continue;
        for (k = 0; k < h->nsubs; k++) h->subs[k].fn(h->subs[k].user, h->caps[i].cap_id, st);
    }
}

static void set_state(bbf_host *h, int mi, int st) {
    bbf_mutex_lock(h->mu);
    h->mods[mi].state = st;
    bbf_mutex_unlock(h->mu);
    notify(h, mi);
}

static int dependents_of(bbf_host *h, int mi) {
    int i, n = 0;
    for (i = 0; i < h->nmods; i++)
        if (i != mi && h->mods[i].depends_on[mi] && is_loaded_state(h->mods[i].state)) n++;
    return n;
}

static void basename_of(const char *path, char *out, size_t cap) {
    const char *b = path, *p;
    for (p = path; *p; p++) if (*p == '/' || *p == '\\') b = p + 1;
    bbf_strlcpy(out, b, cap);
}

/* ------------------------------------------------------------------ host API given to modules */
static void api_log(int level, const char *module_id, const char *msg) {
    bbf_log((bbf_log_level)(level < 0 ? 0 : level > 3 ? 3 : level), module_id ? module_id : "module", "%s", msg ? msg : "");
}
static const void *api_require(const char *module_id, const char *cap_id, bbf_module_inst **provider) {
    bbf_host *h = g_host;
    const void *t;
    int caller, pm;
    bbf_error e;
    if (provider) *provider = NULL;
    if (!h || !cap_id) return NULL;
    t = bbf_host_require(h, cap_id, provider, &e);
    if (!t) return NULL;
    caller = find_mod(h, module_id);
    for (pm = 0; pm < h->ncaps; pm++)
        if (!strcmp(h->caps[pm].cap_id, cap_id)) {
            if (caller >= 0 && h->caps[pm].module != caller) h->mods[caller].depends_on[h->caps[pm].module] = 1;
            break;
        }
    return t;
}
static const char *api_path(int root_kind) {
    if (!g_host || root_kind < 0 || root_kind >= BBF_ROOT_COUNT) return "";
    return g_host->roots[root_kind];
}
static const char *api_locale(void) { return g_host ? g_host->locale : "en"; }
static int api_network(void) { return bbf_net_available(); }

/* ------------------------------------------------------------------ lifecycle */
bbf_host *bbf_host_new(const bbf_host_config *cfg, bbf_error *err) {
    bbf_host *h;
    int i;
    BBF_ASSERT_MAIN_THREAD();
    if (!cfg || cfg->abi != 1 || cfg->size < (uint32_t)sizeof(bbf_host_config)) {
        bbf_err(err, BBF_E_INCOMPATIBLE, "host", "bbf_host_config abi/size mismatch");
        return NULL;
    }
    if (!cfg->jobs) { bbf_err(err, BBF_E_ARG, "host", "a job pool is required"); return NULL; }
    if (cfg->trust && (cfg->trust->abi != 1 || cfg->trust->size < (uint32_t)BBF_TRUST_GATE_V1_SIZE ||
                       !cfg->trust->verify_native_entry)) {
        bbf_err(err, BBF_E_INCOMPATIBLE, "host", "bbf_trust_gate abi/size mismatch or no verifier");
        return NULL;
    }
    if (g_host) { bbf_err(err, BBF_E_STATE, "host", "a host already exists in this process"); return NULL; }
    h = (bbf_host *)calloc(1, sizeof *h);
    if (!h || !(h->mu = bbf_mutex_new())) { free(h); bbf_err(err, BBF_E_INTERNAL, "host", "out of memory"); return NULL; }
    if (!(h->adm = bbf_adm__new())) { bbf_mutex_free(h->mu); free(h); bbf_err(err, BBF_E_INTERNAL, "host", "out of memory"); return NULL; }
    /* BB-CORE-RA01: creating the admission state reserves nothing and queries nothing (no startup probe) */
    h->jobs = cfg->jobs;
    if (cfg->trust) {   /* size-gated copy (CR-D2): members a legacy gate does not cover stay NULL */
        size_t n = cfg->trust->size < (uint32_t)sizeof h->trust ? cfg->trust->size : sizeof h->trust;
        memset(&h->trust, 0, sizeof h->trust);
        memcpy(&h->trust, cfg->trust, n);
        h->trust.size = (uint32_t)n;
        h->has_trust = 1;
    }
    if (cfg->root_paths)
        for (i = 0; i < BBF_ROOT_COUNT; i++) bbf_strlcpy(h->roots[i], cfg->root_paths[i] ? cfg->root_paths[i] : "", sizeof h->roots[i]);
    bbf_strlcpy(h->locale, (cfg->locale && !strcmp(cfg->locale, "fa")) ? "fa" : "en", sizeof h->locale);
    h->api.abi = BBF_MODULE_ABI;
    h->api.size = (uint32_t)sizeof h->api;
    h->api.core_api = BBF_CORE_API_VERSION;
    h->api.log = api_log;
    h->api.require = api_require;
    h->api.path = api_path;
    h->api.locale = api_locale;
    h->api.network_available = api_network;
    h->api.module_ctx = NULL;      /* 1.5.0: set per generation (host_generation_begin) */
    h->api.services = NULL;
    host_interop_init(h);
    g_host = h;
    bbf_err_clear(err);
    return h;
}

void bbf_host_free(bbf_host *h) {
    int progress = 1, i;
    bbf_error e;
    if (!h) return;
    BBF_ASSERT_MAIN_THREAD();
    bbf_adm_set_end_listener(h, NULL, NULL);   /* RA02: shutdown ends retained accounts without lifecycle notifications */
    /* unload in dependency order: modules nobody depends on first */
    while (progress) {
        progress = 0;
        for (i = 0; i < h->nmods; i++)
            if (is_loaded_state(h->mods[i].state) && dependents_of(h, i) == 0 &&
                bbf_host_unload(h, h->mods[i].id, 5000, &e) == BBF_OK)
                progress = 1;
    }
    for (i = 0; i < h->nmods; i++)
        if (is_loaded_state(h->mods[i].state))
            bbf_log(BBF_LOG_ERROR, "host", "module %s could not be unloaded at shutdown (left mapped)", h->mods[i].id);
    host_interop_free(h);   /* 1.5.0: reaper + process-pinned leases */
    bbf_adm__host_gone(h->adm);   /* BB-CORE-RA01: retained accounts end; tickets of jobs still in the pool keep it alive */
    h->adm = NULL;
    if (g_host == h) g_host = NULL;
    bbf_mutex_free(h->mu);
    free(h);
}

int bbf_host_declare(bbf_host *h, const char *module_id, const char *package_id, const bbf_module_desc *builtin) {
    module *m;
    if (!h || !module_id || !*module_id || strlen(module_id) >= 64) return BBF_E_ARG;
    BBF_ASSERT_MAIN_THREAD();
    if (!builtin && (!package_id || !*package_id)) return BBF_E_ARG;
    if (find_mod(h, module_id) >= 0) return BBF_E_STATE;   /* already declared */
    if (h->nmods >= MAX_MODULES) return BBF_E_BUSY;
    if (builtin) {
        bbf_error e;
        int r = bbf_module_negotiate(builtin, BBF_MODULE_ABI, BBF_CORE_API_VERSION, &e);
        if (r != BBF_OK) return r;
        if (strcmp(builtin->id, module_id) != 0) return BBF_E_ARG;
    }
    bbf_mutex_lock(h->mu);
    m = &h->mods[h->nmods];
    memset(m, 0, sizeof *m);
    bbf_strlcpy(m->id, module_id, sizeof m->id);
    bbf_strlcpy(m->package_id, package_id ? package_id : "", sizeof m->package_id);
    m->builtin = builtin;
    if (builtin) {
        m->state = BBF_MOD_INSTALLED;
        bbf_strlcpy(m->version, builtin->version, sizeof m->version);
        bbf_strlcpy(m->provides, builtin->provides, sizeof m->provides);
        learn_caps(h, h->nmods, builtin->provides);
    } else m->state = BBF_MOD_UNAVAILABLE;
    h->nmods++;
    bbf_mutex_unlock(h->mu);
    bbf_host_refresh(h);
    return BBF_OK;
}

static int do_unload(bbf_host *h, int mi);
void bbf_host_refresh(bbf_host *h) {
    int i;
    if (!h) return;
    BBF_ASSERT_MAIN_THREAD();
    host_reap(h);   /* 1.5.0: released runtime sets are unmapped here, on the main thread (Amendment A) */
    for (i = 0; i < h->nmods; i++) {   /* quarantine: unload only through the idle path, never while work is outstanding */
        module *m = &h->mods[i];
        if (m->quarantined && (m->state == BBF_MOD_READY || m->state == BBF_MOD_BUSY) && m->calls == 0 &&
            bbf_jobs_active(h->jobs, m->id) == 0 && !(m->desc->active_work && m->desc->active_work(m->inst) > 0) && dependents_of(h, i) == 0)
            do_unload(h, i);
    }
    for (i = 0; i < h->nmods; i++) {
        module *m = &h->mods[i];
        int old = m->state;
        if (is_loaded_state(m->state)) {
            int busy = m->calls > 0 || bbf_jobs_active(h->jobs, m->id) > 0 || (m->desc->active_work && m->desc->active_work(m->inst) > 0);
            if (m->state == BBF_MOD_READY || m->state == BBF_MOD_BUSY) m->state = busy ? BBF_MOD_BUSY : BBF_MOD_READY;
        } else if (!m->builtin && m->state != BBF_MOD_LOADING) {
            int ps = BBF_CAP_NOT_INSTALLED;
            char ver[64] = "";
            if (h->has_trust && h->trust.package_state) ps = h->trust.package_state(h->trust.user, m->package_id, ver, sizeof ver);
            if (ps == BBF_CAP_BUSY) {
                /* CR-D3: the package manager is busy (a package operation owns it): keep the last known state; an
                 * installed package is never reported as not installed because of it */
            } else if (ps == BBF_CAP_INSTALLED || ps == BBF_CAP_INCOMPATIBLE) {
                m->incompatible = ps == BBF_CAP_INCOMPATIBLE;
                if (m->state != BBF_MOD_FAILED) m->state = BBF_MOD_INSTALLED;
                bbf_strlcpy(m->version, ver, sizeof m->version);
            } else {
                m->state = BBF_MOD_UNAVAILABLE;
                m->version[0] = 0;
            }
        }
        if (m->state != old) notify(h, i);
    }
}

int bbf_host_count(bbf_host *h) { return h ? h->nmods : BBF_E_ARG; }

static int fill_info(bbf_host *h, int mi, bbf_mod_info *out) {
    module *m = &h->mods[mi];
    uint32_t abi, size;
    if (out->size < (uint32_t)sizeof *out) return BBF_E_INCOMPATIBLE;
    abi = out->abi; size = out->size;
    memset(out, 0, sizeof *out);
    out->abi = abi; out->size = size;
    bbf_strlcpy(out->id, m->id, sizeof out->id);
    bbf_strlcpy(out->package_id, m->package_id, sizeof out->package_id);
    bbf_strlcpy(out->version, m->version, sizeof out->version);
    bbf_strlcpy(out->provides, m->provides, sizeof out->provides);
    bbf_strlcpy(out->message, m->message, sizeof out->message);
    out->state = m->state;
    out->jobs_active = bbf_jobs_active(h->jobs, m->id);
    if (out->jobs_active < 0) out->jobs_active = 0;
    out->loads = m->loads;
    out->unloads = m->unloads;
    out->last_load_ms = m->last_load_ms;
    out->last_unload_ms = m->last_unload_ms;
    out->res.abi = 1;
    out->res.size = (uint32_t)sizeof out->res;
    if (is_loaded_state(m->state) && m->desc->resources) {
        m->desc->resources(m->inst, &out->res);
        out->res.abi = 1;
        out->res.size = (uint32_t)sizeof out->res;
    }
    out->builtin = m->builtin != NULL;
    return BBF_OK;
}

int bbf_host_info(bbf_host *h, int index, bbf_mod_info *out) {
    if (!h || !out) return BBF_E_ARG;
    if (index < 0 || index >= h->nmods) return BBF_E_NOT_FOUND;
    return fill_info(h, index, out);
}

int bbf_host_info_by_id(bbf_host *h, const char *id, bbf_mod_info *out) {
    int mi;
    if (!h || !out || !id) return BBF_E_ARG;
    if ((mi = find_mod(h, id)) < 0) return BBF_E_NOT_FOUND;
    return fill_info(h, mi, out);
}

/* CR-D2: every capability the loaded module declares must expose a table the gate accepts (signed table ABI and
 * minimum size); the verified pointers are remembered for this load generation */
static int verify_all_tables(bbf_host *h, int mi, char *msg, size_t mcap) {
    module *m = &h->mods[mi];
    const char *p = m->desc->provides ? m->desc->provides : "";
    m->nverified = 0;
    while (*p) {
        char cap[64];
        size_t n = 0;
        const void *t;
        bbf_error te;
        int r;
        while (*p == ',' || *p == ' ') p++;
        while (p[n] && p[n] != ',') n++;
        if (!n) break;
        if (n >= sizeof cap) { snprintf(msg, mcap, "capability id too long"); return BBF_E_INCOMPATIBLE; }
        memcpy(cap, p, n);
        cap[n] = 0;
        p += n;
        t = m->desc->query ? m->desc->query(m->inst, cap) : NULL;
        if (!t) { snprintf(msg, mcap, "declares %s but exposes no table", cap); return BBF_E_INCOMPATIBLE; }
        bbf_err_clear(&te);
        if ((r = h->trust.verify_table(h->trust.user, m->package_id, cap, t, &te)) != BBF_OK) {
            bbf_strlcpy(msg, te.message[0] ? te.message : "capability table refused by the trust gate", mcap);
            return r;
        }
        if (m->nverified >= (int)(sizeof m->verified / sizeof m->verified[0])) { snprintf(msg, mcap, "too many capabilities"); return BBF_E_INCOMPATIBLE; }
        bbf_strlcpy(m->verified[m->nverified].cap_id, cap, sizeof m->verified[m->nverified].cap_id);
        m->verified[m->nverified++].table = t;
    }
    return BBF_OK;
}

static int load_fail(bbf_host *h, int mi, int status, bbf_error *err, const char *msg) {
    module *m = &h->mods[mi];
    host_generation_end(h, mi);   /* 1.5.0: services refused; leftover references released */
    if (m->lib) { bbf_dl_close(m->lib); m->lib = NULL; }
    host_release_generation_maps(h, mi);
    host_reap(h);
    if (m->held) { bbf_file_close(m->held); m->held = NULL; }
    m->desc = NULL;
    m->inst = NULL;
    m->last_status = status;
    m->incompatible = status == BBF_E_INCOMPATIBLE;
    bbf_strlcpy(m->message, msg, sizeof m->message);
    set_state(h, mi, BBF_MOD_FAILED);
    bbf_log(BBF_LOG_WARN, "host", "load %s failed: %s (%s)", m->id, msg, bbf_status_name(status));
    return bbf_err(err, status, "host", "%s: %s", m->id, msg);
}

int bbf_host_load(bbf_host *h, const char *id, bbf_error *err) {
    module *m;
    int mi, r;
    double t0;
    char cerr[256] = "";
    if (!h || !id) return bbf_err(err, BBF_E_ARG, "host", "NULL host or id");
    BBF_ASSERT_MAIN_THREAD();
    if ((mi = find_mod(h, id)) < 0) return bbf_err(err, BBF_E_NOT_FOUND, "host", "module %s not declared", id);
    m = &h->mods[mi];
    if (is_loaded_state(m->state)) {
        if (m->state == BBF_MOD_UNLOADING || m->state == BBF_MOD_CANCELLING) return bbf_err(err, BBF_E_STATE, "host", "%s is unloading", id);
        bbf_err_clear(err);
        return BBF_OK;
    }
    if (m->state == BBF_MOD_UNAVAILABLE) return bbf_err(err, BBF_E_UNAVAILABLE, "host", "package %s is not installed", m->package_id);
    if (m->state == BBF_MOD_NOT_IMPLEMENTED) return bbf_err(err, BBF_E_NOT_IMPLEMENTED, "host", "%s is not implemented", id);
    t0 = bbf_now();
    memset(m->depends_on, 0, sizeof m->depends_on);   /* edges are re-recorded by require() during create() */
    set_state(h, mi, BBF_MOD_LOADING);
    m->engine_pkg = 0;
    if (m->builtin) {
        m->desc = m->builtin;
    } else {
        char dll[1024];
        memset(dll, 0, sizeof dll);
        void *sym;
        bbf_module_entry_fn entry;
        bbf_error te;
        if (!h->has_trust) return load_fail(h, mi, BBF_E_FORBIDDEN, err, "no trust gate: native modules cannot load");
        uint32_t eflags = 0;
        bbf_err_clear(&te);
        dll[0] = 0;
        if (h->trust.verify_native_entry_ex)
            r = h->trust.verify_native_entry_ex(h->trust.user, m->package_id, dll, sizeof dll, &eflags, &te);
        else
            r = h->trust.verify_native_entry(h->trust.user, m->package_id, dll, sizeof dll, &te);
        if (r != BBF_OK || !dll[0]) return load_fail(h, mi, r != BBF_OK ? r : BBF_E_VERIFY, err, te.message[0] ? te.message : "trust gate refused the binary");
        m->engine_pkg = (eflags & BBF_TRUST_ENTRY_ENGINE) != 0;
        /* 1.5.0 (CR-002 I01): load-time runtimes are leased and mapped (audited, System32-only search) BEFORE the
         * module, so its imports bind to verified images by name. The gate reports how many there are
         * (";runtimes=N"); a v1.5 gate that does not say is asked anyway (fail closed). */
        {
            const char *tl = dll + strlen(dll) + 1, *rk = strstr(tl, ";runtimes=");
            if ((!rk || atoi(rk + 10) > 0) && (r = host_load_runtimes(h, mi, cerr, sizeof cerr)) != BBF_OK) return load_fail(h, mi, r, err, cerr);
        }
        /* CR-D2: a signed native engine package needs both host verification hooks: fail closed before LoadLibrary */
        if ((eflags & BBF_TRUST_ENTRY_ENGINE) && (!h->trust.verify_descriptor || !h->trust.verify_table))
            return load_fail(h, mi, BBF_E_INCOMPATIBLE, err, "signed engine package: the trust gate provides no descriptor/table verification (CR-D2), load refused");
        m->gate_checked = h->trust.verify_table != NULL;
        m->nverified = 0;
        /* PH03 A03 R1: bind what is loaded to what was verified. The gate appends the signed SHA-256 of the entry after
         * the path ("<path>\0sha256=<hex>;bytes=<n>"). The host opens the entry itself (Windows: FILE_SHARE_READ only -
         * it cannot be written, deleted, renamed or replaced while held), hashes it THROUGH THAT HANDLE, and loads exactly
         * that open file (Windows: the handle's canonical final path, every alias/junction resolved; Linux:
         * /proc/self/fd/N). Any difference is refused before LoadLibrary, i.e. before any DllMain/constructor runs. */
        {
            const char *tail = dll + strlen(dll) + 1;
            char want[65] = "", got[65], lp[1100];
            unsigned long long wb = 0;
            uint64_t vol = 0, fid = 0, vol2 = 0, fid2 = 0, nb = 0;
            int have = (size_t)(tail - dll) < sizeof dll && !strncmp(tail, "sha256=", 7) && strlen(tail + 7) >= 64;
            if (have) { memcpy(want, tail + 7, 64); want[64] = 0; if (strstr(tail, ";bytes=")) wb = strtoull(strstr(tail, ";bytes=") + 7, NULL, 10); }
            if ((eflags & BBF_TRUST_ENTRY_ENGINE) && !have)
                return load_fail(h, mi, BBF_E_INCOMPATIBLE, err, "signed engine package: the trust gate did not bind the entry hash (v1.4 activation path required), load refused");
            if (have) {
                bbf_sha256_ctx c;
                uint8_t dg[32], buf[65536];
                size_t gn = 0;
                int rr;
                if (bbf_file_open(dll, BBF_FILE_READ, 0, &m->held, &te) != BBF_OK)
                    return load_fail(h, mi, BBF_E_VERIFY, err, "the verified entry binary cannot be opened for loading (replaced or locked): load refused");
                bbf_sha256_init(&c);
                while ((rr = bbf_file_read(m->held, buf, sizeof buf, &gn, &te)) == BBF_OK && gn) { bbf_sha256_update(&c, buf, gn); nb += gn; }
                bbf_sha256_final(&c, dg);
                bbf_hex_encode(dg, 32, got);
                if (rr != BBF_OK || strcmp(got, want) || (wb && nb != wb))
                    return load_fail(h, mi, BBF_E_VERIFY, err, "entry binary changed after verification (does not match the signed hash): load refused, nothing executed");
                if (bbf_file_identity(m->held, &vol, &fid) != BBF_OK || bbf_file_load_path(m->held, lp, sizeof lp) != BBF_OK)
                    return load_fail(h, mi, BBF_E_UNSAFE, err, "the verified entry binary cannot be bound to the loader on this platform: load refused");
                {   /* 1.5.0: LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | SYSTEM32 + mapping audit (RUNTIME_TRUST §3) */
                    int ms = BBF_OK;
                    m->lib = host_map_module(h, lp, cerr, sizeof cerr, &ms);
                    if (!m->lib) return load_fail(h, mi, ms, err, cerr);
                }
                /* defence in depth: the image the loader mapped is the held, verified file */
                if (bbf_dl_path(m->lib, BBF_MODULE_ENTRY_SYMBOL, lp, sizeof lp) != BBF_OK || bbf_path_identity(lp, &vol2, &fid2) != BBF_OK || vol2 != vol || fid2 != fid)
                    return load_fail(h, mi, BBF_E_VERIFY, err, "the loaded image is not the verified entry binary: load refused");
            } else {
                m->lib = bbf_dl_open(dll, &te);   /* legacy (non-engine) entries of fake/test gates */
                if (!m->lib) return load_fail(h, mi, BBF_E_MODULE, err, te.message);
            }
        }
        basename_of(dll, m->binary, sizeof m->binary);
        sym = bbf_dl_sym(m->lib, BBF_MODULE_ENTRY_SYMBOL);
        if (!sym) return load_fail(h, mi, BBF_E_MODULE, err, "entry point bbf_module_entry missing");
        memcpy(&entry, &sym, sizeof entry);
        m->desc = entry(BBF_MODULE_ABI);
        if ((r = bbf_module_negotiate(m->desc, BBF_MODULE_ABI, BBF_CORE_API_VERSION, &te)) != BBF_OK)
            return load_fail(h, mi, r, err, te.message);
        if (strcmp(m->desc->id, m->id) != 0) return load_fail(h, mi, BBF_E_INCOMPATIBLE, err, "descriptor id does not match the declared module");
        if (h->trust.verify_descriptor) {   /* CR-D2: the descriptor against the signed package binding, before create() */
            bbf_err_clear(&te);
            r = h->trust.verify_descriptor(h->trust.user, m->package_id, m->desc, &te);
            if (r != BBF_OK) return load_fail(h, mi, r, err, te.message[0] ? te.message : "descriptor does not match the signed package");
        }
        /* package directory = folder of the verified binary */
        {
            size_t n = strlen(dll);
            while (n && dll[n - 1] != '/' && dll[n - 1] != '\\') n--;
            if (n) dll[n - 1] = 0;
        }
        host_generation_begin(h, mi);   /* 1.5.0: this generation's module_ctx + host API copy (+ services) */
        r = m->desc->create(&m->ctx.api, dll, &m->inst, cerr, sizeof cerr);
        if (r != BBF_OK || !m->inst) return load_fail(h, mi, r != BBF_OK ? r : BBF_E_MODULE, err, cerr[0] ? cerr : "create() failed");
        if (m->gate_checked && (r = verify_all_tables(h, mi, cerr, sizeof cerr)) != BBF_OK) {
            /* roll back: the instance is destroyed and the library released before the module is ever READY */
            if (m->desc->cancel_all) m->desc->cancel_all(m->inst);
            m->desc->destroy(m->inst);
            return load_fail(h, mi, r, err, cerr);
        }
        /* PH03 A03 R2/O6/O7: immediately before READY, the exact active version (and, through the descriptor check, the
         * dependency binding) must still be the one this module was verified against */
        if (h->has_trust && h->trust.package_state && !m->builtin) {
            char av[64] = "";
            int ps = h->trust.package_state(h->trust.user, m->package_id, av, sizeof av);
            bbf_error te2;
            bbf_err_clear(&te2);
            if (ps != BBF_CAP_INSTALLED || strcmp(av, m->desc->version) ||
                (h->trust.verify_descriptor && (r = h->trust.verify_descriptor(h->trust.user, m->package_id, m->desc, &te2)) != BBF_OK)) {
                if (m->desc->cancel_all) m->desc->cancel_all(m->inst);
                m->desc->destroy(m->inst);
                return load_fail(h, mi, ps == BBF_CAP_BUSY ? BBF_E_BUSY : BBF_E_CONFLICT, err,
                                 ps == BBF_CAP_BUSY ? "the package manager is busy: activation not confirmed (retry)"
                                                    : te2.message[0] ? te2.message : "the active package version changed during activation: load rolled back");
            }
        }
        if (m->held) { bbf_file_close(m->held); m->held = NULL; }
    }
    if (m->builtin) {
        host_generation_begin(h, mi);
        r = m->desc->create(&m->ctx.api, "", &m->inst, cerr, sizeof cerr);
        if (r != BBF_OK || !m->inst) return load_fail(h, mi, r != BBF_OK ? r : BBF_E_MODULE, err, cerr[0] ? cerr : "create() failed");
    }
    {   /* BB-CORE-RA01 (RA-2): the signed threading.max_concurrent_jobs of an engine package becomes the module's running
         * slot limit. The verified binding is fetched once per generation (the interop path reuses it; it cannot change
         * while loaded: activation lease). No signed declaration (builtin/test modules, legacy gates): no limit. */
        int lim = 0, gpu = 0;
        if (m->engine_pkg && !m->binding && h->has_trust && h->trust.size >= (uint32_t)BBF_TRUST_GATE_V1_5_SIZE && h->trust.binding_json) {
            char *bj = NULL;
            bbf_error be;
            bbf_err_clear(&be);
            if (h->trust.binding_json(h->trust.user, m->package_id, &bj, &be) == BBF_OK && bj) {
                bbf_mutex_lock(h->mu);
                if (!m->binding) { m->binding = bj; bj = NULL; }
                bbf_mutex_unlock(h->mu);
            }
            bbf_free(bj);
        }
        if (m->binding && host_binding_threading(m->binding, &lim, &gpu) != 0) lim = 0;
        bbf_adm__module_limit(h->adm, m->id, lim);
    }
    bbf_mutex_lock(h->mu);
    bbf_strlcpy(m->version, m->desc->version, sizeof m->version);
    bbf_strlcpy(m->provides, m->desc->provides ? m->desc->provides : "", sizeof m->provides);
    learn_caps(h, mi, m->provides);
    m->loads++;
    m->last_load_ms = (bbf_now() - t0) * 1000.0;
    m->message[0] = 0;
    m->last_status = BBF_OK;
    m->incompatible = 0;
    bbf_mutex_unlock(h->mu);
    set_state(h, mi, BBF_MOD_READY);
    bbf_log(BBF_LOG_INFO, "host", "loaded %s %s in %.1f ms", m->id, m->version, m->last_load_ms);
    bbf_err_clear(err);
    return BBF_OK;
}

const void *bbf_host_require(bbf_host *h, const char *cap_id, bbf_module_inst **inst, bbf_error *err) {
    int i, pass;
    if (inst) *inst = NULL;
    if (!h || !cap_id) { bbf_err(err, BBF_E_ARG, "host", "NULL host or capability"); return NULL; }
    BBF_ASSERT_MAIN_THREAD();
    /* pass 0: known providers (loaded or builtin); pass 1: installed packaged modules not loaded yet */
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < h->nmods; i++) {
            module *m = &h->mods[i];
            const void *t;
            if (pass == 0 && !bbf_cap_list_contains(m->provides, cap_id)) continue;
            if (pass == 1 && (m->builtin || m->provides[0] || m->state != BBF_MOD_INSTALLED)) continue;
            if (!is_loaded_state(m->state) && bbf_host_load(h, m->id, err) != BBF_OK) {
                if (pass == 0) return NULL;
                continue;
            }
            if (m->state == BBF_MOD_UNLOADING || m->state == BBF_MOD_CANCELLING || m->quarantined) {
                bbf_err(err, BBF_E_STATE, "host", "provider %s is unloading or quarantined", m->id);
                return NULL;
            }
            if (!bbf_cap_list_contains(m->provides, cap_id)) continue;
            t = m->desc->query ? m->desc->query(m->inst, cap_id) : NULL;
            if (!t) { bbf_err(err, BBF_E_UNAVAILABLE, "host", "%s declares %s but returned no table", m->id, cap_id); return NULL; }
            if (m->gate_checked) {   /* CR-D2: signed ABI + minimum size; re-verified if query() hands out another table */
                int k, ok = 0;
                for (k = 0; k < m->nverified; k++) if (!strcmp(m->verified[k].cap_id, cap_id) && m->verified[k].table == t) ok = 1;
                if (!ok) {
                    bbf_error te;
                    int r;
                    bbf_err_clear(&te);
                    if ((r = h->trust.verify_table(h->trust.user, m->package_id, cap_id, t, &te)) != BBF_OK) {
                        bbf_err(err, r, "host", "%s: %s", m->id, te.message[0] ? te.message : "capability table refused by the trust gate");
                        return NULL;
                    }
                    for (k = 0; k < m->nverified; k++) if (!strcmp(m->verified[k].cap_id, cap_id)) { m->verified[k].table = t; ok = 1; }
                }
            } else if (bbf_cap_table_check(t, 1, 8, err) != BBF_OK) return NULL;
            if (inst) *inst = m->inst;
            bbf_err_clear(err);
            return t;
        }
    }
    bbf_err(err, BBF_E_UNAVAILABLE, "host", "no installed provider for %s", cap_id);
    return NULL;
}

int bbf_host_unload_check(bbf_host *h, const char *id, int *jobs_active, int *module_work, int *dependents) {
    int mi, ja, mw, dp;
    if (jobs_active) *jobs_active = 0;
    if (module_work) *module_work = 0;
    if (dependents) *dependents = 0;
    if (!h || !id) return BBF_E_ARG;
    BBF_ASSERT_MAIN_THREAD();
    if ((mi = find_mod(h, id)) < 0) return BBF_E_NOT_FOUND;
    if (!is_loaded_state(h->mods[mi].state)) return BBF_E_STATE;
    ja = bbf_jobs_active(h->jobs, id) + h->mods[mi].calls;   /* account 1: jobs + host-dispatched calls */
    mw = h->mods[mi].desc->active_work ? h->mods[mi].desc->active_work(h->mods[mi].inst) : 0;   /* account 2 */
    dp = dependents_of(h, mi);
    if (jobs_active) *jobs_active = ja;
    if (module_work) *module_work = mw;
    if (dependents) *dependents = dp;
    return (ja == 0 && mw == 0 && dp == 0) ? BBF_OK : BBF_E_BUSY;
}

static int do_unload(bbf_host *h, int mi) {
    module *m = &h->mods[mi];
    double t0 = bbf_now();
    int still_mapped = 0;
    int quarantined = m->quarantined;
    set_state(h, mi, BBF_MOD_UNLOADING);
    m->desc->destroy(m->inst);   /* the instance releases its own references (account 3) */
    m->inst = NULL;
    host_generation_end(h, mi);  /* leftovers force-released (logged), services refused */
    if (m->lib) {
        bbf_dl_close(m->lib);
        m->lib = NULL;
        still_mapped = m->binary[0] && bbf_dl_is_loaded(m->binary);
    }
    host_release_generation_maps(h, mi);   /* account 4 */
    host_reap(h);
    bbf_adm__module_unloaded(h->adm, m->id);   /* BB-CORE-RA01: the module's retained sessions are gone with it */
    bbf_mutex_lock(h->mu);
    m->desc = NULL;
    m->unloads++;
    m->last_unload_ms = (bbf_now() - t0) * 1000.0;
    memset(m->depends_on, 0, sizeof m->depends_on);
    if (still_mapped) bbf_strlcpy(m->message, "binary still mapped after FreeLibrary (another reference holds it)", sizeof m->message);
    m->state = quarantined ? BBF_MOD_FAILED : BBF_MOD_INSTALLED;
    if (quarantined) { bbf_strlcpy(m->message, "unloaded after an invalid result (quarantine); load again to retry", sizeof m->message); m->last_status = BBF_E_FORMAT; }
    m->quarantined = 0;
    bbf_mutex_unlock(h->mu);
    notify(h, mi);
    bbf_log(BBF_LOG_INFO, "host", "unloaded %s in %.1f ms%s", m->id, m->last_unload_ms, still_mapped ? " (still mapped)" : "");
    return BBF_OK;
}

int bbf_host_unload_if_idle(bbf_host *h, const char *id, bbf_error *err) {
    int r, ja, mw, dp;
    if (!h || !id) return bbf_err(err, BBF_E_ARG, "host", "NULL host or id");
    r = bbf_host_unload_check(h, id, &ja, &mw, &dp);
    if (r == BBF_E_BUSY) return bbf_err(err, BBF_E_BUSY, "host", "%s busy: jobs %d, module work %d, dependents %d", id, ja, mw, dp);
    if (r != BBF_OK) return bbf_err(err, r, "host", "%s cannot be unloaded (%s)", id, bbf_status_name(r));
    do_unload(h, find_mod(h, id));
    bbf_err_clear(err);
    return BBF_OK;
}

int bbf_host_unload(bbf_host *h, const char *id, int timeout_ms, bbf_error *err) {
    module *m;
    int mi;
    double deadline;
    uint64_t seq;
    if (!h || !id) return bbf_err(err, BBF_E_ARG, "host", "NULL host or id");
    BBF_ASSERT_MAIN_THREAD();
    if ((mi = find_mod(h, id)) < 0) return bbf_err(err, BBF_E_NOT_FOUND, "host", "module %s not declared", id);
    m = &h->mods[mi];
    if (!is_loaded_state(m->state)) return bbf_err(err, BBF_E_STATE, "host", "%s is not loaded", id);
    if (dependents_of(h, mi) > 0) return bbf_err(err, BBF_E_BUSY, "host", "%s is used by other loaded modules", id);
    set_state(h, mi, BBF_MOD_CANCELLING);
    bbf_jobs_cancel_owner(h->jobs, id);
    if (m->desc->cancel_all) m->desc->cancel_all(m->inst);
    deadline = bbf_now() + (timeout_ms < 0 ? 0 : timeout_ms) / 1000.0;
    seq = bbf_jobs_sequence(h->jobs);
    for (;;) {
        int jobs = bbf_jobs_active(h->jobs, id) + m->calls;
        int work = m->desc->active_work ? m->desc->active_work(m->inst) : 0;
        int left = (int)((deadline - bbf_now()) * 1000.0);
        if (jobs == 0 && work == 0) break;
        if (left <= 0) {
            set_state(h, mi, BBF_MOD_BUSY);
            return bbf_err(err, BBF_E_TIMEOUT, "host", "%s did not drain within %d ms (jobs %d, module work %d); still loaded",
                           id, timeout_ms, jobs, work);
        }
        /* job completions wake us immediately; module-internal work has no event, so re-check at most every 25 ms */
        seq = bbf_jobs_wait_change(h->jobs, seq, left < 25 ? left : 25);
    }
    do_unload(h, mi);
    bbf_err_clear(err);
    return BBF_OK;
}

/* BB-CORE-RA01: every host job carries an admission ticket: its running slot(s) (RA-2) are claimed when a worker
 * starts it and, with its reservation (RA-1), released by the job's own DONE - whatever the result, also for a job
 * cancelled while queued or dropped at pool shutdown. A failed submit releases the ticket before returning. */
static bbf_job *submit_ticket(bbf_host *h, bbf_adm_ticket *t, const char *title, bbf_job_fn fn, void *arg, bbf_error *err) {
    const char *module_id = bbf_adm__ticket_module(t);
    int mi, st;
    bbf_job *j;
    bbf_job_hooks hk;
    bbf_mutex_lock(h->mu);
    mi = find_mod(h, module_id);
    st = mi >= 0 ? h->mods[mi].state : -1;
    if ((st != BBF_MOD_READY && st != BBF_MOD_BUSY) || (mi >= 0 && h->mods[mi].quarantined)) {
        bbf_mutex_unlock(h->mu);
        bbf_err(err, mi < 0 ? BBF_E_NOT_FOUND : BBF_E_STATE, "host", "%s is not loaded, is unloading or is quarantined", module_id);
        bbf_adm_ticket_drop(t);
        return NULL;
    }
    bbf_adm__ticket_hooks(t, &hk);
    j = bbf_job__submit_hooked(h->jobs, module_id, title, fn, arg, &hk, err);   /* under the host mutex: unload cannot interleave */
    if (j) h->mods[mi].state = BBF_MOD_BUSY;
    bbf_mutex_unlock(h->mu);
    if (!j) bbf_adm_ticket_drop(t);   /* queue full / pool stopping: nothing was queued, nothing stays reserved */
    return j;
}

bbf_job *bbf_host_submit(bbf_host *h, const char *module_id, const char *title, bbf_job_fn fn, void *arg, bbf_error *err) {
    bbf_adm_ticket *t;
    if (!h || !module_id) { bbf_err(err, BBF_E_ARG, "host", "NULL host or module"); return NULL; }
    if (!(t = bbf_adm__light_ticket(h->adm, module_id, err))) return NULL;   /* light: no OS query, RA-2 slot only */
    return submit_ticket(h, t, title, fn, arg, err);
}

bbf_job *bbf_host_submit_admitted(bbf_host *h, bbf_adm_ticket **t, const char *title, bbf_job_fn fn, void *arg, bbf_error *err) {
    bbf_adm_ticket *tk = t ? *t : NULL;
    if (t) *t = NULL;
    if (!h || !tk) { bbf_adm_ticket_drop(tk); bbf_err(err, BBF_E_ARG, "host", "NULL host or ticket"); return NULL; }
    return submit_ticket(h, tk, title, fn, arg, err);
}

int bbf_host_is_loaded(bbf_host *h, const char *module_id) {
    int mi, r;
    if (!h || !module_id) return 0;
    bbf_mutex_lock(h->mu);
    mi = find_mod(h, module_id);
    /* PH03 A03 R2: LOADING counts as in use (verification -> READY); the package manager refuses changes meanwhile */
    r = mi >= 0 && (is_loaded_state(h->mods[mi].state) || h->mods[mi].state == BBF_MOD_LOADING);
    bbf_mutex_unlock(h->mu);
    return r;
}

char *bbf_host_diag_json(bbf_host *h) {
    size_t cap = 4096 + (size_t)(h ? h->nmods : 0) * 1024, n = 0;
    char *out;
    int i;
    if (!h) return NULL;
    out = (char *)bbf_alloc(cap);
    if (!out) return NULL;
    n += (size_t)snprintf(out + n, cap - n, "{\"core_api\":%d,\"module_abi\":%d,\"trust_gate\":%s,\"gate_verifies_descriptor\":%s,\"gate_verifies_tables\":%s,\"modules\":[",
                          BBF_CORE_API_VERSION, BBF_MODULE_ABI, h->has_trust ? "true" : "false",
                          h->has_trust && h->trust.verify_descriptor ? "true" : "false", h->has_trust && h->trust.verify_table ? "true" : "false");
    for (i = 0; i < h->nmods && n < cap; i++) {
        bbf_mod_info mi;
        BBF_STRUCT_INIT_HEADER(mi, bbf_mod_info, 1);
        fill_info(h, i, &mi);
        n += (size_t)snprintf(out + n, cap - n,
                              "%s{\"id\":\"%s\",\"package\":\"%s\",\"version\":\"%s\",\"state\":\"%s\",\"builtin\":%s,"
                              "\"loads\":%d,\"unloads\":%d,\"jobs_active\":%d,\"threads\":%d,\"bytes_reserved\":%llu,\"mapped\":%s}",
                              i ? "," : "", mi.id, mi.package_id, mi.version, bbf_mod_state_name(mi.state),
                              mi.builtin ? "true" : "false", mi.loads, mi.unloads, mi.jobs_active, mi.res.worker_threads,
                              (unsigned long long)mi.res.bytes_reserved,
                              h->mods[i].binary[0] && bbf_dl_is_loaded(h->mods[i].binary) ? "true" : "false");
    }
    if (n < cap) {   /* BB-CORE-RA01: admission accounts (last probed OS figure; reading diagnostics never probes) */
        char ad[512];
        bbf_adm__diag(h, ad, sizeof ad);
        snprintf(out + n, cap - n, "],\"admission\":%s}", ad);
    }
    return out;
}

/* ------------------------------------------------------------------ capability registry */
int bbf_caps_count(bbf_host *h) { return h ? h->ncaps : BBF_E_ARG; }

static int fill_cap(bbf_host *h, int ci, bbf_cap_info *out) {
    const module *m = &h->mods[h->caps[ci].module];
    uint32_t abi, size;
    if (out->size < (uint32_t)sizeof *out) return BBF_E_INCOMPATIBLE;
    abi = out->abi; size = out->size;
    memset(out, 0, sizeof *out);
    out->abi = abi; out->size = size;
    bbf_strlcpy(out->cap_id, h->caps[ci].cap_id, sizeof out->cap_id);
    bbf_strlcpy(out->provider_module, m->id, sizeof out->provider_module);
    bbf_strlcpy(out->package_id, m->package_id, sizeof out->package_id);
    bbf_strlcpy(out->version, m->state == BBF_MOD_UNAVAILABLE ? "" : m->version, sizeof out->version);
    out->state = cap_state_of(m);
    out->status = m->last_status;
    bbf_strlcpy(out->message, m->message, sizeof out->message);
    return BBF_OK;
}

int bbf_caps_get(bbf_host *h, int index, bbf_cap_info *out) {
    if (!h || !out) return BBF_E_ARG;
    if (index < 0 || index >= h->ncaps) return BBF_E_NOT_FOUND;
    return fill_cap(h, index, out);
}

int bbf_caps_find(bbf_host *h, const char *cap_id, bbf_cap_info *out) {
    int i;
    if (!h || !out || !cap_id) return BBF_E_ARG;
    for (i = 0; i < h->ncaps; i++) if (!strcmp(h->caps[i].cap_id, cap_id)) return fill_cap(h, i, out);
    return BBF_E_NOT_FOUND;
}

int bbf_caps_subscribe(bbf_host *h, void (*fn)(void *user, const char *cap_id, int state), void *user) {
    if (!h || !fn) return BBF_E_ARG;
    BBF_ASSERT_MAIN_THREAD();
    if (h->nsubs >= MAX_SUBS) return BBF_E_BUSY;
    h->subs[h->nsubs].fn = fn;
    h->subs[h->nsubs].user = user;
    h->nsubs++;
    return BBF_OK;
}

/* ------------------------------------------------------------------ 1.5.0 internal accessors (bbf_host_interop.c) */
int host_find_mod(bbf_host *h, const char *id) { return find_mod(h, id); }
int host_is_loaded_state(int s) { return is_loaded_state(s); }
void host_set_state(bbf_host *h, int mi, int st) { set_state(h, mi, st); }
