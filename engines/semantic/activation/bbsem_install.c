/* PH06-SEM-ACT01 — Semantic FP32 optional package installation. See bbsem_install.h. */
#include "bbsem_install.h"
#include "bbf/bbf_core.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_platform.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <stdarg.h>
#if defined(__GNUC__)
static int fail(char *err, size_t cap, int rc, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
#endif
static int fail(char *err, size_t cap, int rc, const char *fmt, ...) {
    va_list ap;
    if (err && cap) { va_start(ap, fmt); vsnprintf(err, cap, fmt, ap); va_end(ap); }
    return rc;
}

static int path3(char *out, size_t cap, const char *dir, const char *id, const char *ver, const char *suffix) {
    int n = snprintf(out, cap, "%s/%s-%s%s", dir, id, ver, suffix);
    return n > 0 && (size_t)n < cap ? BBF_OK : BBF_E_ARG;
}

static int read_manifest(const char *dir, const char *id, const char *ver, cJSON **out, char sha[65], char *err, size_t cap) {
    char p[1024]; char *d = NULL; size_t n = 0; uint64_t b = 0;
    *out = NULL;
    if (path3(p, sizeof p, dir, id, ver, ".manifest.json") != BBF_OK) return fail(err, cap, BBF_E_ARG, "path too long for %s", id);
    if (bbf_read_file(p, &d, &n) != BBF_OK) return fail(err, cap, BBF_E_NOT_FOUND, "%s %s: package manifest not found in the chosen folder", id, ver);
    if (n > 4u * 1024 * 1024) { bbf_free(d); return fail(err, cap, BBF_E_FORMAT, "%s: manifest too large", id); }
    if (bbf_sha256_file(p, sha, &b) != BBF_OK) { bbf_free(d); return fail(err, cap, BBF_E_IO, "%s: manifest unreadable", id); }
    *out = cJSON_ParseWithLength(d, n);
    bbf_free(d);
    if (!*out) return fail(err, cap, BBF_E_FORMAT, "%s: manifest is not JSON", id);
    {   /* the archive and signature must be present beside it */
        char q[1024];
        if (path3(q, sizeof q, dir, id, ver, ".zip") != BBF_OK || !bbf_exists(q) ||
            path3(q, sizeof q, dir, id, ver, ".manifest.json.sig") != BBF_OK || !bbf_exists(q)) {
            cJSON_Delete(*out); *out = NULL;
            return fail(err, cap, BBF_E_NOT_FOUND, "%s %s: archive or signature missing in the chosen folder", id, ver);
        }
    }
    return BBF_OK;
}

static int sizes(const cJSON *m, int64_t *dl, int64_t *inst) {
    const cJSON *a = cJSON_GetObjectItemCaseSensitive(m, "archive");
    const cJSON *b = cJSON_GetObjectItemCaseSensitive(a, "bytes"), *u = cJSON_GetObjectItemCaseSensitive(a, "unpacked_bytes");
    if (!cJSON_IsNumber(b) || !cJSON_IsNumber(u) || b->valuedouble < 0 || u->valuedouble < 0) return BBF_E_FORMAT;
    *dl = (int64_t)b->valuedouble; *inst = (int64_t)u->valuedouble;
    return BBF_OK;
}

static const char *jstr(const cJSON *o, const char *k) { const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsString(v) ? v->valuestring : NULL; }

int bbsem_install_plan_from(const char *src_dir, const bbsem_install_pins *p, bbsem_install_plan *out, char *err, size_t cap) {
    cJSON *rm = NULL, *mm = NULL; int rc; const cJSON *f; int onnx_ok = 0, vocab_ok = 0;
    if (!src_dir || !p || !out || !p->runtime_id || !p->runtime_version || !p->runtime_manifest_sha256 || !p->model_id || !p->model_version ||
        !p->model_onnx_name || !p->model_onnx_sha256 || !p->model_vocab_sha256) return fail(err, cap, BBF_E_ARG, "%s", "install plan: missing arguments");
    memset(out, 0, sizeof *out);
    if ((rc = read_manifest(src_dir, p->runtime_id, p->runtime_version, &rm, out->runtime_manifest_sha256, err, cap)) != BBF_OK) return rc;
    if (strcmp(out->runtime_manifest_sha256, p->runtime_manifest_sha256)) {
        cJSON_Delete(rm);
        return fail(err, cap, BBF_E_VERIFY, "runtime package manifest %.12s is not the pinned identity %.12s (refused, nothing installed)",
                    out->runtime_manifest_sha256, p->runtime_manifest_sha256);
    }
    if (sizes(rm, &out->runtime_download, &out->runtime_installed) != BBF_OK || !jstr(rm, "id") || strcmp(jstr(rm, "id"), p->runtime_id) ||
        !jstr(rm, "version") || strcmp(jstr(rm, "version"), p->runtime_version)) {
        cJSON_Delete(rm); return fail(err, cap, BBF_E_FORMAT, "%s", "runtime manifest identity or sizes malformed");
    }
    cJSON_Delete(rm);
    if ((rc = read_manifest(src_dir, p->model_id, p->model_version, &mm, out->model_manifest_sha256, err, cap)) != BBF_OK) return rc;
    if (!jstr(mm, "id") || strcmp(jstr(mm, "id"), p->model_id) || !jstr(mm, "version") || strcmp(jstr(mm, "version"), p->model_version) ||
        !jstr(mm, "kind") || strcmp(jstr(mm, "kind"), "semantic-model") || sizes(mm, &out->model_download, &out->model_installed) != BBF_OK) {
        cJSON_Delete(mm); return fail(err, cap, BBF_E_FORMAT, "model manifest is not %s %s (semantic-model)", p->model_id, p->model_version);
    }
    cJSON_ArrayForEach(f, cJSON_GetObjectItemCaseSensitive(mm, "files")) {
        const char *path = jstr(f, "path"), *sha = jstr(f, "sha256");
        if (!path || !sha) continue;
        if (!strcmp(path, p->model_onnx_name)) onnx_ok = !strcmp(sha, p->model_onnx_sha256);
        if (!strcmp(path, "vocab.txt")) vocab_ok = !strcmp(sha, p->model_vocab_sha256);
    }
    cJSON_Delete(mm);
    if (!onnx_ok || !vocab_ok)
        return fail(err, cap, BBF_E_VERIFY, "model package does not carry the pinned content (%s%s); refused, nothing installed",
                    onnx_ok ? "" : "ONNX digest differs from the FP32 content pin ", vocab_ok ? "" : "vocab digest differs from its pin");
    if (p->engine_id) {   /* BB-PRODUCT-INT06: the FP32 engineering engine from the same folder, exact identity */
        cJSON *em = NULL;
        if (!p->engine_version || !p->engine_manifest_sha256) return fail(err, cap, BBF_E_ARG, "%s", "install plan: engine pin incomplete");
        if ((rc = read_manifest(src_dir, p->engine_id, p->engine_version, &em, out->engine_manifest_sha256, err, cap)) != BBF_OK) return rc;
        if (strcmp(out->engine_manifest_sha256, p->engine_manifest_sha256)) {
            cJSON_Delete(em);
            return fail(err, cap, BBF_E_VERIFY, "engine package manifest %.12s is not the pinned identity %s %s %.12s (refused, nothing installed)",
                        out->engine_manifest_sha256, p->engine_id, p->engine_version, p->engine_manifest_sha256);
        }
        if (sizes(em, &out->engine_download, &out->engine_installed) != BBF_OK || !jstr(em, "id") || strcmp(jstr(em, "id"), p->engine_id) ||
            !jstr(em, "version") || strcmp(jstr(em, "version"), p->engine_version)) {
            cJSON_Delete(em); return fail(err, cap, BBF_E_FORMAT, "%s", "engine manifest identity or sizes malformed");
        }
        cJSON_Delete(em);
    }
    out->download_bytes = out->runtime_download + out->model_download + out->engine_download;
    out->installed_bytes = out->runtime_installed + out->model_installed + out->engine_installed;
    out->required_bytes = out->installed_bytes + out->download_bytes + BBSEM_INSTALL_MARGIN_BYTES;
    return BBF_OK;
}

int bbsem_install_status(bbf_pkgmgr *pm, const bbsem_install_pins *p, char *detail, size_t cap) {
    char v1[64] = "", v2[64] = "", d[1024] = "";
    int r1, r2;
    if (!pm || !p) return BBF_E_ARG;
    char v3[64] = ""; int r3 = 1, e_ok = 1;
    r1 = bbf_pkg_active(pm, p->runtime_id, v1, sizeof v1, d, sizeof d);
    r2 = bbf_pkg_active(pm, p->model_id, v2, sizeof v2, d, sizeof d);
    if (p->engine_id) { r3 = bbf_pkg_active(pm, p->engine_id, v3, sizeof v3, d, sizeof d); e_ok = r3 == 1 && p->engine_version && !strcmp(v3, p->engine_version); }
    if (r1 == 1 && r2 == 1 && e_ok && !strcmp(v1, p->runtime_version) && !strcmp(v2, p->model_version)) { if (detail && cap) detail[0] = 0; return 1; }
    if (detail && cap)
        snprintf(detail, cap, "runtime %s, model %s%s%s", r1 == 1 ? (strcmp(v1, p->runtime_version) ? "other version" : "installed") : "not installed",
                 r2 == 1 ? (strcmp(v2, p->model_version) ? "other version" : "installed") : "not installed",
                 p->engine_id ? ", FP32 engine " : "", !p->engine_id ? "" : e_ok ? "installed" : r3 == 1 ? "other version" : "not installed");
    return 0;
}

typedef struct sub_pr { const bbf_progress *up; double base, span; } sub_pr;
static void sub_report(void *u, double f, const char *stage) {
    sub_pr *s = (sub_pr *)u;
    if (s->up && s->up->report) s->up->report(s->up->user, s->base + s->span * (f < 0 ? 0 : f > 1 ? 1 : f), stage);
}

int bbsem_install_run(bbf_pkgmgr *pm, const char *packages_root, const char *src_dir, const bbsem_install_pins *p,
                      const bbsem_install_plan *pl, const bbf_progress *pr, char *err, size_t cap) {
    uint64_t freeb = 0; bbf_error e; char v[64] = "", d[1024] = ""; int rc, added_rt = 0, added_model = 0; double rt_share, eng_share;
    static volatile int never = 0;
    volatile int *cancel = pr && pr->cancel ? pr->cancel : &never;
    sub_pr s1, s2, s3; bbf_progress p1, p2, p3;
    if (!pm || !packages_root || !src_dir || !p || !pl) return fail(err, cap, BBF_E_ARG, "%s", "install: missing arguments");
    memset(&e, 0, sizeof e);
    if (bbf_disk_free_bytes(packages_root, &freeb) != BBF_OK) return fail(err, cap, BBF_E_IO, "free space of %s could not be read", packages_root);
    if ((int64_t)freeb < pl->required_bytes) {
        char a[32], b[32];
        snprintf(a, sizeof a, "%.1f", pl->required_bytes / 1e6); snprintf(b, sizeof b, "%.1f", (double)freeb / 1e6);
        return fail(err, cap, BBF_E_DISK_FULL, "not enough free disk space: %s MB needed, %s MB free (nothing installed)", a, b);
    }
    if (*cancel) return BBF_CANCELLED;
    {   /* BB-PRODUCT-INT06: engineering TEST keys compiled into the pins (never read from the folder). A production build
         * refuses runtime trust insertion (BBF_E_FORBIDDEN): reported, nothing installed. CONFLICT = already present. */
        const char *kid[2] = { p->runtime_key_id, p->model_key_id }, *kpub[2] = { p->runtime_key_pub, p->model_key_pub }, *allow[2] = { "native", "model" };
        int k;
        for (k = 0; k < 2; k++) if (kid[k] && kpub[k]) {
            memset(&e, 0, sizeof e);
            rc = bbf_pkg_trust_add(pm, kid[k], kpub[k], allow[k], &e);
            if (rc != BBF_OK && rc != BBF_E_CONFLICT) return fail(err, cap, rc, "engineering key %s not accepted by this build (%s); nothing installed", kid[k], e.message);
        }
        memset(&e, 0, sizeof e);
    }
    rt_share = pl->download_bytes > 0 ? (double)pl->runtime_download / (double)pl->download_bytes : 0.1;
    eng_share = pl->download_bytes > 0 ? (double)pl->engine_download / (double)pl->download_bytes : 0;
    s1.up = pr; s1.base = 0; s1.span = rt_share; p1.user = &s1; p1.report = sub_report; p1.cancel = cancel;
    s2.up = pr; s2.base = rt_share; s2.span = 1 - rt_share - eng_share; p2.user = &s2; p2.report = sub_report; p2.cancel = cancel;
    s3.up = pr; s3.base = 1 - eng_share; s3.span = eng_share; p3.user = &s3; p3.report = sub_report; p3.cancel = cancel;
    if (!(bbf_pkg_active(pm, p->runtime_id, v, sizeof v, d, sizeof d) == 1 && !strcmp(v, p->runtime_version))) {
        rc = bbf_pkg_import(pm, src_dir, p->runtime_id, p->runtime_version, &p1, &e);
        if (rc == BBF_CANCELLED || *cancel) return BBF_CANCELLED;
        if (rc != BBF_OK) return fail(err, cap, rc, "runtime package refused: %s", e.message);
        added_rt = 1;
    }
    if (*cancel) rc = BBF_CANCELLED;
    else {
        memset(&e, 0, sizeof e);
        rc = bbf_pkg_import(pm, src_dir, p->model_id, p->model_version, &p2, &e);
        if (*cancel && rc != BBF_OK) rc = BBF_CANCELLED;
        if (rc == BBF_OK) added_model = 1;
        else if (rc != BBF_CANCELLED) fail(err, cap, rc, "model package refused: %s", e.message);
    }
    /* BB-PRODUCT-INT06: the FP32 engineering engine last (it becomes the active bb.subtitle; the previous one, e.g. the
     * accepted 1.1.0, stays installed as the package manager's retained previous version) */
    if (rc == BBF_OK && p->engine_id && !(bbf_pkg_active(pm, p->engine_id, v, sizeof v, d, sizeof d) == 1 && !strcmp(v, p->engine_version))) {
        if (*cancel) rc = BBF_CANCELLED;
        else {
            memset(&e, 0, sizeof e);
            rc = bbf_pkg_import(pm, src_dir, p->engine_id, p->engine_version, &p3, &e);
            if (*cancel && rc != BBF_OK) rc = BBF_CANCELLED;
            if (rc != BBF_OK && rc != BBF_CANCELLED)
                fail(err, cap, rc, "FP32 engine package %s %s refused%s: %s", p->engine_id, p->engine_version,
                     rc == BBF_E_BUSY ? " (the subtitle engine is in use; finish the Studio's running work and try again)" : "", e.message);
        }
    }
    if (rc != BBF_OK) {   /* recovery: take back what this run added; the user's state is as before */
        bbf_error e2;
        if (added_model) { memset(&e2, 0, sizeof e2); bbf_pkg_remove(pm, p->model_id, p->model_version, 0, NULL, 0, &e2); }
        if (added_rt) { memset(&e2, 0, sizeof e2); bbf_pkg_remove(pm, p->runtime_id, p->runtime_version, 0, NULL, 0, &e2); }
        return rc;
    }
    if (pr && pr->report) pr->report(pr->user, 1.0, "sem.install.done");
    return BBF_OK;
}

int bbsem_install_remove(bbf_pkgmgr *pm, bbsem_act *act, const bbsem_install_pins *p, char *err, size_t cap) {
    bbf_error e; int rc;
    if (err && cap) err[0] = 0;   /* ACT02: a successful removal reports an empty message (never stale or unset bytes) */
    if (!pm || !p) return BBF_E_ARG;
    if (act && (rc = bbsem_act_prepare_remove(act)) != BBF_OK)
        return fail(err, cap, rc, "%s", "Semantic FP32 is in use; finish or cancel the running request first");
    if (p->engine_id && p->engine_version) {   /* BB-PRODUCT-INT06: engine first; nothing else changes when it is in use */
        memset(&e, 0, sizeof e);
        rc = bbf_pkg_remove(pm, p->engine_id, p->engine_version, 0, NULL, 0, &e);
        if (rc != BBF_OK && rc != BBF_E_NOT_FOUND) {
            if (act) bbsem_act_refresh(act);
            return fail(err, cap, rc, "FP32 engine %s %s not removed (%s); nothing else changed", p->engine_id, p->engine_version, e.message);
        }
    }
    memset(&e, 0, sizeof e);
    rc = bbf_pkg_remove(pm, p->model_id, p->model_version, 0, NULL, 0, &e);
    if (rc != BBF_OK && rc != BBF_E_NOT_FOUND) { if (act) bbsem_act_refresh(act); return fail(err, cap, rc, "model package not removed: %s", e.message); }
    memset(&e, 0, sizeof e);
    rc = bbf_pkg_remove(pm, p->runtime_id, p->runtime_version, 0, NULL, 0, &e);
    if (act) bbsem_act_refresh(act);
    if (rc == BBF_E_BUSY) {
        /* runtime manifest unload_policy "process". Two truthful outcomes, told apart by the registry, never guessed:
         *  - still active: this process still holds the runtime lease (a host keeps process-lifetime runtimes leased
         *    until it is freed): nothing changed for the runtime;
         *  - no longer active: the package manager committed the removal but could not delete the library files that
         *    stay mapped in this process (Windows); the committed removal is finished by the package manager's own
         *    recovery when it next opens (next start), nothing for the user to repeat. */
        char v[64], d[1024];
        if (bbf_pkg_active(pm, p->runtime_id, v, sizeof v, d, sizeof d) == 1)
            return fail(err, cap, rc, "the model was removed; the runtime library stays loaded until Blueberry restarts (process-lifetime runtime), remove again after a restart to finish (%s)", e.message);
        return fail(err, cap, rc, "the model and the runtime were removed; the runtime library files are still mapped by this process (process-lifetime runtime) and are deleted when Blueberry next starts (%s)", e.message);
    }
    if (rc != BBF_OK && rc != BBF_E_NOT_FOUND) return fail(err, cap, rc, "runtime package not removed: %s", e.message);
    return BBF_OK;
}
