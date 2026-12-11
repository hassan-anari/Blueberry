/* PH05-M-ADOPT01 — verified asset selection through host services. See dir_assets.h. */
#include "dir_assets.h"
#include "../core/bb3d_sys.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DIR_LEASE_MAX (DIR_MAX_PACKAGES * 2)

static const char *stname(int st) {   /* diagnostics text only */
    switch (st) { case BBF_E_NOT_FOUND: return "NOT_FOUND"; case BBF_E_VERIFY: return "VERIFY"; case BBF_E_STATE: return "STATE";
    case BBF_E_BUSY: return "BUSY"; case BBF_E_FORBIDDEN: return "FORBIDDEN"; case BBF_E_UNAVAILABLE: return "UNAVAILABLE"; case BBF_E_ARG: return "ARG";
    default: return "error"; }
}

typedef struct dir_leases dir_leases_t;
typedef struct lease_ent {
    const bbf_host_services_v1 *svc;
    dir_leases_t *owner;
    bbf_asset_lease *lease;
    char root[32];                       /* bb3d mount, "" when not mounted */
    char id[129], version[65];
} lease_ent;

struct dir_leases {
    dir_asset_src src;
    lease_ent e[DIR_LEASE_MAX]; int n;
    int pin_status[DIR_MAX_PACKAGES];    /* asset_acquire status per scene pin */
    char pin_msg[DIR_MAX_PACKAGES][160];
    int dep_status; char dep_msg[200];   /* first dependency failure (BBF_OK when none) */
    dir_catalog *cat;
    volatile int read_status; char read_msg[200];   /* first verified-read failure (BBF_E_VERIFY ...) */
};

static volatile int g_live;
static pthread_mutex_t g_live_mu = PTHREAD_MUTEX_INITIALIZER;
void dir_assets_unload(void) { pthread_mutex_destroy(&g_live_mu); { pthread_mutex_t z = PTHREAD_MUTEX_INITIALIZER; g_live_mu = z; } }   /* see bb3d_sys_unload */
static void live_add(int d) { pthread_mutex_lock(&g_live_mu); g_live += d; pthread_mutex_unlock(&g_live_mu); }
int dir_assets_live(void) { int n; pthread_mutex_lock(&g_live_mu); n = g_live; pthread_mutex_unlock(&g_live_mu); return n; }

int dir_asset_src_usable(const dir_asset_src *src) {
    const bbf_host_services_v1 *s = src ? src->svc : NULL;
    return s && s->abi == 1 && s->size >= (uint32_t)BBF_HOST_SERVICES_V1_SIZE && s->asset_acquire && s->asset_file_open &&
           s->asset_file_read && s->asset_file_close && s->asset_release && s->asset_list && s->host_free;
}

/* bb3d mount provider: one inventory file through the host-held, verified handle (view, or bounded streaming reads) */
static int lease_read(void *ctx, const char *rel, size_t max, char **data, size_t *len) {
    lease_ent *le = (lease_ent *)ctx; bbf_asset_file *f = NULL; bbf_asset_view v; bbf_error e; char *buf;
    memset(&v, 0, sizeof v); v.abi = 1; v.size = (uint32_t)sizeof v; memset(&e, 0, sizeof e);
    int st = le->svc->asset_file_open(le->lease, rel, &f, &v, &e);
    if (st != BBF_OK || !f) {
        /* a digest failure is never degraded to a missing texture: the request fails BBF_E_VERIFY (dir_leases_read_status) */
        if (st != BBF_E_NOT_FOUND && le->owner->read_status == BBF_OK) {
            snprintf(le->owner->read_msg, sizeof le->owner->read_msg, "%s@%s/%s: %s %.120s", le->id, le->version, rel, stname(st), e.message);
            le->owner->read_status = st != BBF_OK ? st : BBF_E_INTERNAL;
        }
        return -1;
    }
    if (v.bytes > (uint64_t)max) { le->svc->asset_file_close(f); return -1; }
    if (!(buf = (char *)malloc((size_t)v.bytes + 1))) { le->svc->asset_file_close(f); return -1; }
    if (v.data) memcpy(buf, v.data, (size_t)v.bytes);
    else {
        uint64_t off = 0; size_t got;
        while (off < v.bytes) {
            got = 0;
            if (le->svc->asset_file_read(f, off, buf + off, (size_t)(v.bytes - off), &got, &e) != BBF_OK || !got) { free(buf); le->svc->asset_file_close(f); return -1; }
            off += got;
        }
    }
    buf[v.bytes] = 0;
    le->svc->asset_file_close(f);
    *data = buf; *len = (size_t)v.bytes;
    return 0;
}

static int hex64(const char *s) {
    int i; if (!s || strlen(s) != 64) return 0;
    for (i = 0; i < 64; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0;
    return 1;
}

static int find_lease(const dir_leases *ls, const char *id, const char *ver) {
    int i; for (i = 0; i < ls->n; i++) if (!strcmp(ls->e[i].id, id) && !strcmp(ls->e[i].version, ver)) return i;
    return -1;
}

/* acquire id@ver exactly (content pin optional), mount it and index it; returns the service status */
static int lease_one(dir_leases *ls, const char *id, const char *ver, const char *content_sha, char *msg, size_t mc) {
    bbf_asset_ref ref; bbf_asset_info info; bbf_error e; bbf_asset_lease *l = NULL; lease_ent *le; int st;
    if (!content_sha && find_lease(ls, id, ver) >= 0) return BBF_OK;   /* dependency already leased (a pin always re-checks) */
    if (ls->n >= DIR_LEASE_MAX) { snprintf(msg, mc, "too many asset packages"); return BBF_E_ARG; }
    memset(&ref, 0, sizeof ref); ref.abi = 1; ref.size = (uint32_t)sizeof ref;
    ref.package_id = id; ref.version = ver; ref.flags = BBF_ASSET_PIN_EXACT;
    if (content_sha) { ref.content_path = "pack.json"; ref.content_sha256 = content_sha; }
    memset(&info, 0, sizeof info); info.abi = 1; info.size = (uint32_t)sizeof info; memset(&e, 0, sizeof e);
    st = ls->src.svc->asset_acquire(ls->src.module_ctx, &ref, &l, &info, &e);
    if (st != BBF_OK || !l) {
        snprintf(msg, mc, "%s@%s: %s%s%.120s", id, ver, stname(st != BBF_OK ? st : BBF_E_INTERNAL), e.message[0] ? ": " : "", e.message);
        return st != BBF_OK ? st : BBF_E_INTERNAL;
    }
    live_add(1);
    le = &ls->e[ls->n++]; memset(le, 0, sizeof *le);
    le->svc = ls->src.svc; le->lease = l; le->owner = ls;
    snprintf(le->id, sizeof le->id, "%s", id); snprintf(le->version, sizeof le->version, "%s", ver);
    /* the host reports what it leased; an exact pin is never substituted (defence in depth) */
    if (!info.version || strcmp(info.version, ver) || !info.package_id || strcmp(info.package_id, id)) {
        snprintf(msg, mc, "%s@%s: host leased a different identity", id, ver); return BBF_E_VERIFY;
    }
    if (bb3d_vfs_mount(lease_read, le, le->root, sizeof le->root)) { le->root[0] = 0; snprintf(msg, mc, "%s@%s: no mount slot", id, ver); return BBF_E_BUSY; }
    if (dir_catalog_add_pack(ls->cat, le->root, id, ver) != 0) {
        if (ls->read_status != BBF_OK) { snprintf(msg, mc, "%s", ls->read_msg); return ls->read_status; }   /* e.g. BBF_E_VERIFY */
        snprintf(msg, mc, "%s@%s: pack.json is not a Director asset pack of that identity", id, ver); return BBF_E_FORMAT;
    }
    return BBF_OK;
}

static int is_fatal(int st) { return st != BBF_OK && st != BBF_E_NOT_FOUND && st != BBF_E_VERIFY; }

int dir_leases_resolve(const dir_asset_src *src, const dir_scene *s, dir_leases **out, dir_resolution *r, char *msg, size_t mc) {
    dir_leases *ls; int i, k, st, round;
    *out = NULL; memset(r, 0, sizeof *r);
    if (!dir_asset_src_usable(src)) { snprintf(msg, mc, "host offers no asset services"); return BBF_E_UNAVAILABLE; }
    if (!(ls = (dir_leases *)calloc(1, sizeof *ls)) || !(ls->cat = dir_catalog_create())) { free(ls); return BBF_E_INTERNAL; }
    ls->src = *src;
    for (i = 0; i < s->n_packages; i++) {
        const dir_pkgref *p = &s->packages[i];
        if (!hex64(p->sha256)) { ls->pin_status[i] = BBF_E_VERIFY; snprintf(ls->pin_msg[i], sizeof ls->pin_msg[i], "%s@%s: pin is not a SHA-256", p->package_id, p->version); continue; }
        st = lease_one(ls, p->package_id, p->version, p->sha256, ls->pin_msg[i], sizeof ls->pin_msg[i]);
        ls->pin_status[i] = st;
        if (is_fatal(st)) { snprintf(msg, mc, "%s", ls->pin_msg[i]); dir_leases_release(ls); return st; }
    }
    /* exact-version dependency closure of the leased packs (bounded: one round per nesting level) */
    for (round = 0; round < 8; round++) {
        int added = 0, np = dir_catalog_pack_count(ls->cat);
        for (i = 0; i < np; i++) for (k = 0; ; k++) {
            const char *d = dir_catalog_pack_dep(ls->cat, i, k), *at; char id[129], ver[65], m2[200];
            if (!d) break;
            if (!(at = strchr(d, '@')) || at == d || (size_t)(at - d) >= sizeof id || strlen(at + 1) >= sizeof ver) continue;
            memcpy(id, d, (size_t)(at - d)); id[at - d] = 0; snprintf(ver, sizeof ver, "%s", at + 1);
            if (find_lease(ls, id, ver) >= 0) continue;
            st = lease_one(ls, id, ver, NULL, m2, sizeof m2);
            if (st == BBF_OK) { added++; continue; }
            if (is_fatal(st)) { snprintf(msg, mc, "dependency %s", m2); dir_leases_release(ls); return st; }
            if (ls->dep_status == BBF_OK) { ls->dep_status = st; snprintf(ls->dep_msg, sizeof ls->dep_msg, "dependency %s", m2); }
        }
        if (!added) break;
    }
    if (dir_catalog_resolve(ls->cat, s, r)) { dir_leases_release(ls); return BBF_E_INTERNAL; }
    /* the lease outcome is authoritative for each pin (the catalogue sees only what was leased) */
    for (i = 0; i < s->n_packages && i < r->n_pins; i++) {
        if (ls->pin_status[i] == BBF_E_VERIFY) { r->pin_state[i] = DIR_PIN_HASH_MISMATCH; r->complete = 0; }
        else if (ls->pin_status[i] == BBF_E_NOT_FOUND) { r->pin_state[i] = DIR_PIN_NOT_INSTALLED; r->complete = 0; }
    }
    *out = ls;
    return BBF_OK;
}

const dir_catalog *dir_leases_catalog(const dir_leases *ls) { return ls ? ls->cat : NULL; }
int dir_leases_count(const dir_leases *ls) { return ls ? ls->n : 0; }
int dir_leases_read_status(const dir_leases *ls, char *msg, size_t mc) {
    if (!ls || ls->read_status == BBF_OK) return BBF_OK;
    if (msg && mc) snprintf(msg, mc, "verified read failed: %s", ls->read_msg);
    return ls->read_status;
}

int dir_leases_pin_status(const dir_leases *ls, const dir_resolution *r, char *msg, size_t mc) {
    int i, worst = BBF_OK, wi = -1;
    for (i = 0; i < r->n_pins; i++) if (r->pin_state[i] != DIR_PIN_OK) {
        int st = r->pin_state[i] == DIR_PIN_HASH_MISMATCH || (ls && ls->pin_status[i] == BBF_E_VERIFY) ? BBF_E_VERIFY
               : (r->pin_state[i] == DIR_PIN_DEPENDENCY && ls && ls->dep_status == BBF_E_VERIFY) ? BBF_E_VERIFY : BBF_E_NOT_FOUND;
        if (worst == BBF_OK || (st == BBF_E_VERIFY && worst != BBF_E_VERIFY)) { worst = st; wi = i; }
    }
    if (wi >= 0 && msg && mc) {
        const char *m = ls && ls->pin_msg[wi][0] ? ls->pin_msg[wi] : (ls && r->pin_state[wi] == DIR_PIN_DEPENDENCY && ls->dep_msg[0]) ? ls->dep_msg : "";
        snprintf(msg, mc, "pinned asset package %d is %s%s%s", wi, dir_pin_state_name(r->pin_state[wi]), m[0] ? ": " : "", m);
    }
    return worst;
}

void dir_leases_release(dir_leases *ls) {
    int i;
    if (!ls) return;
    for (i = ls->n - 1; i >= 0; i--) {          /* unmount first: no read can start on a released lease */
        if (ls->e[i].root[0]) bb3d_vfs_unmount(ls->e[i].root);
        ls->e[i].svc->asset_release(ls->e[i].lease);
        live_add(-1);
    }
    dir_catalog_free(ls->cat);
    free(ls);
}

int dir_assets_list_json(const dir_asset_src *src, char **out_json, char *msg, size_t mc) {
    char *j = NULL; bbf_error e; int st; size_t n;
    *out_json = NULL;
    if (!dir_asset_src_usable(src)) { snprintf(msg, mc, "host offers no asset services"); return BBF_E_UNAVAILABLE; }
    memset(&e, 0, sizeof e);
    if ((st = src->svc->asset_list(src->module_ctx, "asset-pack", &j, &e)) != BBF_OK) { snprintf(msg, mc, "asset_list: %s %.200s", stname(st), e.message); return st; }
    n = j ? strlen(j) : 0;
    if (!(*out_json = (char *)malloc(n + 1))) { src->svc->host_free(src->module_ctx, j); return BBF_E_INTERNAL; }
    memcpy(*out_json, j ? j : "", n + 1);
    src->svc->host_free(src->module_ctx, j);
    return BBF_OK;
}
