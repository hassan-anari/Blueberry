/* Package manifest schema v1: strict parse + validation, compatibility. Owner: D-PACKAGES.
 * Provenance: PR #9 spikes/unified_foundation/src/core/bbf_pkg.c validate_manifest @ e078bf7 (field vocabulary:
 * id/version/kind/platforms/core_api/dependencies/provides/files/entry). Phase 02 changes: schema number, unknown keys
 * rejected, strict SemVer (F-08), signing_class must equal the class derived from kind, archive object with
 * sha256/bytes/unpacked_bytes, licence + source + provenance required, case-insensitive duplicate file detection,
 * declared sizes must add up, data-only classes may not declare executable files, native requires entry + module_abi.
 * Schema documentation: packaging/manifests/package-manifest.v1.md. */
#include "pkg_internal.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

int pkg_id_valid(const char *id) {
    size_t i, n;
    if (!id) return 0;
    n = strlen(id);
    if (n == 0 || n >= PKG_ID_MAX) return 0;
    if (!((id[0] >= 'a' && id[0] <= 'z') || (id[0] >= '0' && id[0] <= '9'))) return 0;
    for (i = 0; i < n; i++) {
        char c = id[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')) return 0;
        if (c == '.' && (id[i + 1] == '.' || id[i + 1] == 0)) return 0;
    }
    return 1;
}

int pkg_sha256_hex_valid(const char *h) {
    int i;
    if (!h) return 0;
    for (i = 0; i < 64; i++) if (!((h[i] >= '0' && h[i] <= '9') || (h[i] >= 'a' && h[i] <= 'f'))) return 0;
    return h[64] == 0;
}

#define BAD(err, ...) bbf_err((err), BBF_E_FORMAT, "pkg", __VA_ARGS__)

static int get_str(const cJSON *o, const char *k, char *out, size_t cap, int required, bbf_error *err) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    if (!v) { if (required) return BAD(err, "manifest: missing \"%s\"", k); out[0] = 0; return BBF_OK; }
    if (!cJSON_IsString(v) || !v->valuestring || !*v->valuestring) return BAD(err, "manifest: \"%s\" must be a non-empty string", k);
    if (strlen(v->valuestring) >= cap) return BAD(err, "manifest: \"%s\" too long", k);
    bbf_strlcpy(out, v->valuestring, cap);
    return BBF_OK;
}

/* non-negative integer that a double represents exactly */
static int get_u64(const cJSON *o, const char *k, uint64_t *out, uint64_t max, bbf_error *err) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    double d;
    if (!cJSON_IsNumber(v)) return BAD(err, "manifest: \"%s\" must be a number", k);
    d = v->valuedouble;
    if (d < 0 || d > 9007199254740991.0 || d != (double)(uint64_t)d || (uint64_t)d > max)
        return BAD(err, "manifest: \"%s\" must be a non-negative integer in range", k);
    *out = (uint64_t)d;
    return BBF_OK;
}

static int keys_allowed(const cJSON *o, const char *const *allowed, const char *where, bbf_error *err) {
    const cJSON *c;
    for (c = o->child; c; c = c->next) {
        int i, ok = 0;
        for (i = 0; allowed[i]; i++) if (c->string && !strcmp(c->string, allowed[i])) { ok = 1; break; }
        if (!ok) return bbf_err(err, BBF_E_FORMAT, "pkg", "%s: unknown key \"%s\" (schema 1)", where, c->string ? c->string : "?");
        /* cJSON keeps duplicate keys: a second occurrence would be ignored by lookups -> ambiguity, reject */
        { const cJSON *d; for (d = c->next; d; d = d->next) if (d->string && c->string && !strcmp(d->string, c->string))
              return bbf_err(err, BBF_E_FORMAT, "pkg", "%s: duplicate key \"%s\"", where, c->string); }
    }
    return BBF_OK;
}

void pkg_manifest_free(pkg_manifest *m) {
    int i;
    if (!m) return;
    for (i = 0; i < m->nfiles; i++) bbf_free(m->files[i].path);
    bbf_free(m->files);
    m->files = NULL;
    m->nfiles = 0;
}

static void fold(const char *in, char *out, size_t cap) {
    size_t i;
    for (i = 0; in[i] && i + 1 < cap; i++) out[i] = in[i] == '\\' ? '/' : (char)tolower((unsigned char)in[i]);
    out[i] = 0;
}
static int cmp_folded(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

int pkg_manifest_parse(const char *bytes, size_t n, pkg_manifest *m, bbf_error *err) {
    static const char *const top[] = { "schema", "id", "version", "kind", "title", "description", "license",
        "signing_class", "platforms", "core_api", "module_abi", "locales", "capabilities", "dependencies", "archive",
        "files", "entry", "source", "provenance", NULL };
    static const char *const arch_keys[] = { "url", "sha256", "bytes", "unpacked_bytes", NULL };
    cJSON *root;
    const cJSON *v, *it;
    int rc = BBF_OK, i;
    uint64_t sum = 0, u;
    memset(m, 0, sizeof *m);
    if (!bytes || n == 0 || n > PKG_MAX_MANIFEST_BYTES) return bbf_err(err, BBF_E_FORMAT, "pkg", "manifest: empty or over %u bytes", PKG_MAX_MANIFEST_BYTES);
    if (memchr(bytes, 0, n)) return bbf_err(err, BBF_E_FORMAT, "pkg", "manifest: embedded NUL");
    root = cJSON_ParseWithLength(bytes, n);
    if (!cJSON_IsObject(root)) { cJSON_Delete(root); return bbf_err(err, BBF_E_FORMAT, "pkg", "manifest: not a JSON object"); }
#define TRY(x) do { if ((rc = (x)) != BBF_OK) goto done; } while (0)
    TRY(keys_allowed(root, top, "manifest", err));
    v = cJSON_GetObjectItemCaseSensitive(root, "schema");
    if (!cJSON_IsNumber(v) || v->valuedouble != 1.0) { rc = BAD(err, "manifest: unsupported schema (need 1)"); goto done; }
    m->schema = 1;
    TRY(get_str(root, "id", m->id, sizeof m->id, 1, err));
    if (!pkg_id_valid(m->id)) { rc = BAD(err, "manifest: invalid id \"%s\" (a-z0-9._-)", m->id); goto done; }
    TRY(get_str(root, "version", m->version, sizeof m->version, 1, err));
    if (!bbf_version_package_valid(m->version)) { rc = bbf_err(err, BBF_E_FORMAT, "pkg", "manifest: version \"%s\" is not a package version (canonical SemVer, no build metadata; F-08/F-13)", m->version); goto done; }
    TRY(get_str(root, "kind", m->kind, sizeof m->kind, 1, err));
    m->cls = bbf_pkg_class_of(m->kind);
    if (m->cls == BBF_PKG_UNKNOWN) { rc = bbf_err(err, BBF_E_UNTRUSTED, "pkg", "manifest: unknown kind \"%s\" (PH02-DEC-014)", m->kind); goto done; }
    TRY(get_str(root, "license", m->license, sizeof m->license, 1, err));
    TRY(get_str(root, "signing_class", m->signing_class, sizeof m->signing_class, 1, err));
    if (strcmp(m->signing_class, bbf_pkg_class_name(m->cls)) != 0) {
        rc = bbf_err(err, BBF_E_UNTRUSTED, "pkg", "manifest: signing_class \"%s\" does not match kind \"%s\" (class %s)",
                     m->signing_class, m->kind, bbf_pkg_class_name(m->cls));
        goto done;
    }
    v = cJSON_GetObjectItemCaseSensitive(root, "source");
    if (!(cJSON_IsString(v) && v->valuestring[0]) && !cJSON_IsObject(v)) { rc = BAD(err, "manifest: \"source\" required"); goto done; }
    if (!cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(root, "provenance"))) { rc = BAD(err, "manifest: \"provenance\" object required"); goto done; }
    /* platforms */
    v = cJSON_GetObjectItemCaseSensitive(root, "platforms");
    if (!cJSON_IsArray(v) || cJSON_GetArraySize(v) < 1 || cJSON_GetArraySize(v) > 8) { rc = BAD(err, "manifest: \"platforms\" must be a 1..8 element array"); goto done; }
    cJSON_ArrayForEach(it, v) {
        if (!cJSON_IsString(it) || !it->valuestring[0] || strlen(it->valuestring) >= 32) { rc = BAD(err, "manifest: bad platform entry"); goto done; }
        bbf_strlcpy(m->platforms[m->nplatforms++], it->valuestring, 32);
    }
    /* core api range */
    v = cJSON_GetObjectItemCaseSensitive(root, "core_api");
    if (!cJSON_IsObject(v)) { rc = BAD(err, "manifest: \"core_api\" {min,max} required"); goto done; }
    { static const char *const ck[] = { "min", "max", NULL }; TRY(keys_allowed(v, ck, "core_api", err)); }
    TRY(get_u64(v, "min", &u, 0xffffffffu, err)); m->core_api_min = (uint32_t)u;
    TRY(get_u64(v, "max", &u, 0xffffffffu, err)); m->core_api_max = (uint32_t)u;
    if (m->core_api_min == 0 || m->core_api_min > m->core_api_max) { rc = BAD(err, "manifest: core_api range invalid"); goto done; }
    if (cJSON_GetObjectItemCaseSensitive(root, "module_abi")) { TRY(get_u64(root, "module_abi", &u, 0xffffffffu, err)); m->module_abi = (uint32_t)u; }
    /* capabilities: "<name>@<major>" */
    v = cJSON_GetObjectItemCaseSensitive(root, "capabilities");
    if (v) {
        if (!cJSON_IsArray(v) || cJSON_GetArraySize(v) > PKG_MAX_CAPS) { rc = BAD(err, "manifest: \"capabilities\" must be an array"); goto done; }
        cJSON_ArrayForEach(it, v) {
            const char *at;
            if (!cJSON_IsString(it) || strlen(it->valuestring) >= 64 || !(at = strchr(it->valuestring, '@')) || at == it->valuestring || !at[1])
                { rc = BAD(err, "manifest: capability must be \"name@major\""); goto done; }
            { const char *q; for (q = at + 1; *q; q++) if (*q < '0' || *q > '9') { rc = BAD(err, "manifest: capability major must be numeric"); goto done; } }
            bbf_strlcpy(m->caps[m->ncaps++], it->valuestring, 64);
        }
    }
    v = cJSON_GetObjectItemCaseSensitive(root, "locales");
    if (v) {
        if (!cJSON_IsArray(v)) { rc = BAD(err, "manifest: \"locales\" must be an array"); goto done; }
        cJSON_ArrayForEach(it, v) if (!cJSON_IsString(it) || (strcmp(it->valuestring, "fa") && strcmp(it->valuestring, "en") && strcmp(it->valuestring, "any")))
            { rc = BAD(err, "manifest: locale must be fa|en|any"); goto done; }
    }
    /* dependencies */
    v = cJSON_GetObjectItemCaseSensitive(root, "dependencies");
    if (v) {
        if (!cJSON_IsArray(v) || cJSON_GetArraySize(v) > PKG_MAX_DEPS) { rc = BAD(err, "manifest: \"dependencies\" must be an array (<= 32)"); goto done; }
        cJSON_ArrayForEach(it, v) {
            static const char *const dk[] = { "id", "version", NULL };
            pkg_dep *d = &m->deps[m->ndeps];
            if (!cJSON_IsObject(it)) { rc = BAD(err, "manifest: dependency must be {id, version}"); goto done; }
            TRY(keys_allowed(it, dk, "dependency", err));
            TRY(get_str(it, "id", d->id, sizeof d->id, 1, err));
            TRY(get_str(it, "version", d->constraint, sizeof d->constraint, 1, err));
            if (!pkg_id_valid(d->id) || !strcmp(d->id, m->id)) { rc = BAD(err, "manifest: invalid or self dependency \"%s\"", d->id); goto done; }
            if (!bbf_version_range_valid(d->constraint)) { rc = BAD(err, "manifest: dependency constraint \"%s\" invalid (bbf_version_range_valid)", d->constraint); goto done; }
            for (i = 0; i < m->ndeps; i++) if (!strcmp(m->deps[i].id, d->id)) { rc = BAD(err, "manifest: duplicate dependency \"%s\"", d->id); goto done; }
            m->ndeps++;
        }
    }
    /* archive + files */
    v = cJSON_GetObjectItemCaseSensitive(root, "archive");
    it = cJSON_GetObjectItemCaseSensitive(root, "files");
    if (m->cls == BBF_PKG_PLACEHOLDER) {
        if (v || (it && cJSON_GetArraySize(it) > 0)) { rc = BAD(err, "manifest: placeholder packages carry no payload"); goto done; }
    } else {
        const cJSON *f;
        char **keys;
        int nf;
        if (!cJSON_IsObject(v)) { rc = BAD(err, "manifest: \"archive\" object required"); goto done; }
        TRY(keys_allowed(v, arch_keys, "archive", err));
        TRY(get_str(v, "url", m->archive_url, sizeof m->archive_url, 1, err));
        TRY(get_str(v, "sha256", m->archive_sha256, sizeof m->archive_sha256, 1, err));
        if (!pkg_sha256_hex_valid(m->archive_sha256)) { rc = BAD(err, "manifest: archive.sha256 must be 64 lowercase hex"); goto done; }
        TRY(get_u64(v, "bytes", &m->archive_bytes, (uint64_t)1 << 40, err));
        TRY(get_u64(v, "unpacked_bytes", &m->unpacked_bytes, (uint64_t)1 << 42, err));
        if (!cJSON_IsArray(it) || (nf = cJSON_GetArraySize(it)) < 1 || nf > PKG_MAX_FILES) { rc = BAD(err, "manifest: \"files\" must list 1..4096 entries"); goto done; }
        m->files = (pkg_file *)bbf_alloc(sizeof(pkg_file) * (size_t)nf);
        keys = (char **)bbf_alloc(sizeof(char *) * (size_t)nf);
        if (!m->files || !keys) { bbf_free(keys); rc = bbf_err(err, BBF_E_INTERNAL, "pkg", "out of memory"); goto done; }
        memset(m->files, 0, sizeof(pkg_file) * (size_t)nf);
        cJSON_ArrayForEach(f, it) {
            static const char *const fk[] = { "path", "sha256", "bytes", NULL };
            pkg_file *pf = &m->files[m->nfiles];
            char p[512], k[512];
            if (!cJSON_IsObject(f) || (rc = keys_allowed(f, fk, "file", err)) != BBF_OK ||
                (rc = get_str(f, "path", p, sizeof p, 1, err)) != BBF_OK ||
                (rc = get_str(f, "sha256", pf->sha256, sizeof pf->sha256, 1, err)) != BBF_OK ||
                (rc = get_u64(f, "bytes", &pf->bytes, (uint64_t)1 << 40, err)) != BBF_OK) {
                if (rc == BBF_OK) rc = BAD(err, "manifest: file entry must be {path, sha256, bytes}");
                for (i = 0; i < m->nfiles; i++) bbf_free(keys[i]);
                bbf_free(keys);
                goto done;
            }
            if (!bbf_path_component_safe(p) || strchr(p, '\\') || !pkg_sha256_hex_valid(pf->sha256) ||
                (m->cls != BBF_PKG_NATIVE && pkg_is_executable_content(p, NULL, 0))) {
                rc = bbf_err(err, m->cls != BBF_PKG_NATIVE && bbf_path_component_safe(p) ? BBF_E_UNSAFE : BBF_E_FORMAT, "pkg",
                             "manifest: file \"%s\" rejected (unsafe path, bad hash, or executable in a data-only class)", p);
                for (i = 0; i < m->nfiles; i++) bbf_free(keys[i]);
                bbf_free(keys);
                goto done;
            }
            pf->path = bbf_strdup(p);
            fold(p, k, sizeof k);
            keys[m->nfiles] = bbf_strdup(k);
            sum += pf->bytes;
            m->nfiles++;
        }
        qsort(keys, (size_t)m->nfiles, sizeof *keys, cmp_folded);
        for (i = 1; i < m->nfiles; i++) if (!strcmp(keys[i], keys[i - 1])) { rc = bbf_err(err, BBF_E_UNSAFE, "pkg", "manifest: duplicate file \"%s\" (case-insensitive)", keys[i]); break; }
        /* a file and a directory with the same folded name ("a" and "a/b") cannot coexist on disk */
        for (i = 1; rc == BBF_OK && i < m->nfiles; i++) {
            size_t l = strlen(keys[i - 1]);
            if (!strncmp(keys[i], keys[i - 1], l) && keys[i][l] == '/') rc = bbf_err(err, BBF_E_UNSAFE, "pkg", "manifest: \"%s\" is both a file and a directory", keys[i - 1]);
        }
        for (i = 0; i < m->nfiles; i++) bbf_free(keys[i]);
        bbf_free(keys);
        if (rc != BBF_OK) goto done;
        if (sum != m->unpacked_bytes) { rc = BAD(err, "manifest: file sizes do not add up to archive.unpacked_bytes"); goto done; }
    }
    /* native specifics */
    TRY(get_str(root, "entry", m->entry, sizeof m->entry, 0, err));
    if (m->cls == BBF_PKG_NATIVE) {
        int found = 0;
        if (!m->entry[0] || m->module_abi == 0) { rc = BAD(err, "manifest: native packages need \"entry\" and \"module_abi\""); goto done; }
        for (i = 0; i < m->nfiles; i++) if (!strcmp(m->files[i].path, m->entry)) found = 1;
        if (!found) { rc = BAD(err, "manifest: entry \"%s\" is not in the signed file inventory", m->entry); goto done; }
        for (i = 0; i < m->nplatforms; i++) if (!strcmp(m->platforms[i], "any")) { rc = BAD(err, "manifest: native code cannot target platform \"any\""); goto done; }
    } else if (m->entry[0] || m->module_abi) {
        rc = bbf_err(err, BBF_E_UNSAFE, "pkg", "manifest: data-only class \"%s\" cannot declare an executable entry", bbf_pkg_class_name(m->cls));
        goto done;
    }
#undef TRY
done:
    cJSON_Delete(root);
    if (rc != BBF_OK) pkg_manifest_free(m);
    return rc;
}

int pkg_manifest_compatible(const pkg_manifest *m, const char *platform, uint32_t core_api, bbf_error *err) {
    int i, ok = 0;
    for (i = 0; i < m->nplatforms; i++)
        if (!strcmp(m->platforms[i], platform) || (!strcmp(m->platforms[i], "any") && m->cls != BBF_PKG_NATIVE)) ok = 1;
    if (!ok) return bbf_err(err, BBF_E_INCOMPATIBLE, "pkg", "%s@%s does not support platform %s", m->id, m->version, platform);
    if (core_api < m->core_api_min || core_api > m->core_api_max)
        return bbf_err(err, BBF_E_INCOMPATIBLE, "pkg", "%s@%s needs core API %u..%u, this core is %u", m->id, m->version,
                       m->core_api_min, m->core_api_max, core_api);
    if (m->cls == BBF_PKG_NATIVE && m->module_abi != BBF_MODULE_ABI)
        return bbf_err(err, BBF_E_INCOMPATIBLE, "pkg", "%s@%s module ABI %u, host ABI %u", m->id, m->version, m->module_abi, (unsigned)BBF_MODULE_ABI);
    return BBF_OK;
}
