/* Runtime library packages (native contract 1.5.0, PH03-CR-002 I01). Owner: D-PACKAGES.
 * Design: docs/development/phase03/contracts/cr002-design/RUNTIME_TRUST.md §2.2 (OD-2, OD-3, OD-7).
 *   - kind "runtime" / "hw-accel": class NATIVE, `entry` must be "runtime.manifest.json" (a data file of the signed
 *     inventory; an older host that LoadLibrary()s it fails closed), never a module;
 *   - runtime.manifest.json (blueberry.runtime_manifest.v1): identity equal to the package, every listed library in the
 *     signed inventory and every binary of the inventory listed, base names unique (case-folded), no System32 /
 *     system-library name shadowed (shadows_system must be empty: OD-7 forbids it for product packages);
 *   - closure: every import / delay import (PE) or DT_NEEDED (ELF) of every library resolves to a library of this
 *     package, of an exact-bound runtime dependency, to an API set (Windows) or to a declared system import that is not
 *     a Visual C++ runtime name (VC++ is never "system", Semantic F15).
 * The same checks run at install/import (before the version enters the store) and at every lease (pkg_lease.c).
 * Not a sandbox (Amendment C): this proves what is mapped, not what mapped code does. */
#include "pkg_internal.h"
#include <string.h>

int pkg_is_runtime_kind(const char *kind) { return kind && (!strcmp(kind, "runtime") || !strcmp(kind, "hw-accel")); }

static void lower(char *s) { for (; *s; s++) if (*s >= 'A' && *s <= 'Z') *s = (char)(*s - 'A' + 'a'); }
static int eq_ci(const char *a, const char *b) {
    for (; *a && *b; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
        if (x != y) return 0;
    }
    return *a == *b;
}
static int prefix_ci(const char *s, const char *p) {
    for (; *p; s++, p++) {
        char x = *s;
        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (x != *p) return 0;
    }
    return 1;
}
static const char *base_of(const char *p) {
    const char *b = p, *q;
    for (q = p; *q; q++) if (*q == '/' || *q == '\\') b = q + 1;
    return b;
}
static int is_binary_name(const char *p) {
    size_t n = strlen(p);
    static const char *const ext[] = { ".dll", ".so", ".dylib", ".exe", ".sys" };
    int i;
    for (i = 0; i < 5; i++) {
        size_t k = strlen(ext[i]);
        if (n > k && eq_ci(p + n - k, ext[i])) return 1;
    }
    return strstr(p, ".so.") != NULL;
}
static int is_vcrt(const char *name) {   /* Visual C++ runtime DLL names: never a "system" import */
    static const char *const P[] = { "vcruntime", "msvcp", "concrt", "vccorlib", "vcomp", "mfc", NULL };
    int i;
    char l[128];
    bbf_strlcpy(l, name, sizeof l);
    lower(l);
    for (i = 0; P[i]; i++) if (!strncmp(l, P[i], strlen(P[i]))) return 1;
    if (!strncmp(l, "ucrtbase", 8) && strstr(l, "d.dll")) return 1;   /* debug UCRT */
    return 0;
}

/* ------------------------------------------------------------------ image import tables */
static uint32_t rd16(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint64_t rd64(const uint8_t *p) { return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32); }

typedef struct pe_img { const uint8_t *b; size_t n; const uint8_t *sec; uint32_t nsec; uint64_t image_base; } pe_img;
static int pe_off(const pe_img *pe, uint64_t rva, size_t *off) {
    uint32_t i;
    for (i = 0; i < pe->nsec; i++) {
        const uint8_t *s = pe->sec + (size_t)i * 40;
        uint64_t va = rd32(s + 12), vs = rd32(s + 8), raw = rd32(s + 16), ptr = rd32(s + 20);
        uint64_t span = vs > raw ? vs : raw;
        if (rva >= va && rva < va + span) {
            uint64_t o = ptr + (rva - va);
            if (rva - va >= raw || o >= pe->n) return 0;
            *off = (size_t)o;
            return 1;
        }
    }
    return 0;
}
static int pe_str(const pe_img *pe, uint64_t rva, char *out, size_t cap) {
    size_t off, i;
    if (!pe_off(pe, rva, &off)) return 0;
    for (i = 0; off + i < pe->n && i + 1 < cap; i++) {
        uint8_t c = pe->b[off + i];
        if (!c) { out[i] = 0; return i > 0; }
        if (c < 0x20 || c > 0x7e || c == '/' || c == '\\') return 0;
        out[i] = (char)c;
    }
    return 0;
}
static int add_name(char (*out)[128], int cap, int *n, const char *name) {
    int i;
    for (i = 0; i < *n; i++) if (eq_ci(out[i], name)) return 1;
    if (*n >= cap) return 0;
    bbf_strlcpy(out[(*n)++], name, 128);
    return 1;
}
static int pe_imports(const uint8_t *b, size_t n, char (*out)[128], int cap) {
    pe_img pe;
    uint32_t lfanew, nsec, optsz, magic, ddoff, nrva, i;
    const uint8_t *opt;
    int cnt = 0, pass;
    if (n < 0x40) return BBF_E_FORMAT;
    lfanew = rd32(b + 0x3c);
    if ((uint64_t)lfanew + 24 > n || memcmp(b + lfanew, "PE\0\0", 4)) return BBF_E_FORMAT;
    nsec = rd16(b + lfanew + 6);
    optsz = rd16(b + lfanew + 20);
    opt = b + lfanew + 24;
    if ((uint64_t)lfanew + 24 + optsz + (uint64_t)nsec * 40 > n || optsz < 2 || nsec > 96) return BBF_E_FORMAT;
    magic = rd16(opt);
    if (magic == 0x20b) { if (optsz < 112) return BBF_E_FORMAT; ddoff = 112; pe.image_base = rd64(opt + 24); nrva = rd32(opt + 108); }
    else if (magic == 0x10b) { if (optsz < 96) return BBF_E_FORMAT; ddoff = 96; pe.image_base = rd32(opt + 28); nrva = rd32(opt + 92); }
    else return BBF_E_FORMAT;
    pe.b = b; pe.n = n; pe.sec = opt + optsz; pe.nsec = nsec;
    for (pass = 0; pass < 2; pass++) {   /* 0: import directory (1), 1: delay-import directory (13) */
        uint32_t dir = pass ? 13 : 1, rva, sz, step = pass ? 32 : 20;
        size_t off;
        if (dir >= nrva || ddoff + dir * 8 + 8 > optsz) continue;
        rva = rd32(opt + ddoff + dir * 8);
        sz = rd32(opt + ddoff + dir * 8 + 4);
        if (!rva || !sz) continue;
        if (!pe_off(&pe, rva, &off)) return BBF_E_FORMAT;
        for (i = 0; i < 4096; i++) {
            const uint8_t *d;
            uint64_t name_rva;
            char name[128];
            if (off + (size_t)(i + 1) * step > n) return BBF_E_FORMAT;
            d = b + off + (size_t)i * step;
            if (pass == 0) {
                static const uint8_t z[20] = { 0 };
                if (!memcmp(d, z, 20)) break;
                name_rva = rd32(d + 12);
            } else {
                uint32_t attrs = rd32(d);
                name_rva = rd32(d + 4);
                if (!name_rva) break;
                if (!(attrs & 1)) { if (name_rva < pe.image_base) return BBF_E_FORMAT; name_rva -= pe.image_base; }   /* old VA form */
            }
            if (!pe_str(&pe, name_rva, name, sizeof name)) return BBF_E_FORMAT;
            if (!add_name(out, cap, &cnt, name)) return BBF_E_FORMAT;
        }
        if (i >= 4096) return BBF_E_FORMAT;
    }
    return cnt;
}
static int elf_imports(const uint8_t *b, size_t n, char (*out)[128], int cap) {
    uint64_t phoff, dynoff = 0, dynsz = 0, strtab = 0, strsz = 0, stroff = 0;
    uint32_t phent, phnum, i;
    int cnt = 0, have_str = 0;
    if (n < 64 || b[4] != 2 /* ELFCLASS64 */ || b[5] != 1 /* LSB */) return BBF_E_FORMAT;
    phoff = rd64(b + 0x20);
    phent = rd16(b + 0x36);
    phnum = rd16(b + 0x38);
    if (phent < 56 || phnum > 256 || phoff > n || phoff + (uint64_t)phent * phnum > n) return BBF_E_FORMAT;
    for (i = 0; i < phnum; i++) {
        const uint8_t *ph = b + phoff + (uint64_t)i * phent;
        if (rd32(ph) == 2) { dynoff = rd64(ph + 8); dynsz = rd64(ph + 32); }
    }
    if (!dynoff) return 0;   /* static object: nothing needed */
    if (dynoff > n || dynsz > n - dynoff) return BBF_E_FORMAT;
    for (i = 0; (uint64_t)(i + 1) * 16 <= dynsz; i++) {
        uint64_t tag = rd64(b + dynoff + (uint64_t)i * 16), val = rd64(b + dynoff + (uint64_t)i * 16 + 8);
        if (tag == 0) break;
        if (tag == 5) { strtab = val; have_str = 1; }
        if (tag == 10) strsz = val;
    }
    if (!have_str) return BBF_E_FORMAT;
    for (i = 0; i < phnum; i++) {   /* map the string table's vaddr to a file offset through PT_LOAD */
        const uint8_t *ph = b + phoff + (uint64_t)i * phent;
        uint64_t va = rd64(ph + 16), off = rd64(ph + 8), fs = rd64(ph + 32);
        if (rd32(ph) == 1 && strtab >= va && strtab < va + fs) { stroff = off + (strtab - va); break; }
    }
    if (!stroff || stroff > n || (strsz && strsz > n - stroff)) return BBF_E_FORMAT;
    if (!strsz) strsz = n - stroff;
    for (i = 0; (uint64_t)(i + 1) * 16 <= dynsz; i++) {
        uint64_t tag = rd64(b + dynoff + (uint64_t)i * 16), val = rd64(b + dynoff + (uint64_t)i * 16 + 8);
        char name[128];
        size_t k;
        if (tag == 0) break;
        if (tag != 1) continue;
        if (val >= strsz) return BBF_E_FORMAT;
        for (k = 0; k + 1 < sizeof name && val + k < strsz; k++) {
            uint8_t c = b[stroff + val + k];
            if (!c) break;
            if (c < 0x20 || c > 0x7e || c == '/') return BBF_E_FORMAT;
            name[k] = (char)c;
        }
        if (!k || val + k >= strsz || b[stroff + val + k]) return BBF_E_FORMAT;
        name[k] = 0;
        if (!add_name(out, cap, &cnt, name)) return BBF_E_FORMAT;
    }
    return cnt;
}
int pkg_image_imports(const uint8_t *img, size_t n, char (*out)[128], int cap) {
    if (!img || !out || cap <= 0) return BBF_E_ARG;
    if (n >= 2 && img[0] == 'M' && img[1] == 'Z') return pe_imports(img, n, out, cap);
    if (n >= 4 && !memcmp(img, "\x7f" "ELF", 4)) return elf_imports(img, n, out, cap);
    return BBF_E_FORMAT;
}

/* ------------------------------------------------------------------ runtime.manifest.json */
static int keys_only(const cJSON *o, const char *const *allowed, char *bad, size_t cap) {
    const cJSON *x;
    cJSON_ArrayForEach(x, o) {
        int i, ok = 0;
        for (i = 0; allowed[i]; i++) if (!strcmp(x->string, allowed[i])) ok = 1;
        if (!ok) { bbf_strlcpy(bad, x->string, cap); return 0; }
    }
    return 1;
}
static int safe_rel(const char *p) {
    const char *s = p;
    if (!p || !*p || strlen(p) >= 256 || *p == '/' || strchr(p, '\\') || strchr(p, ':')) return 0;
    while (*s) {
        size_t l = strcspn(s, "/");
        if (!l || (l == 1 && s[0] == '.') || (l == 2 && s[0] == '.' && s[1] == '.')) return 0;
        s += l;
        if (*s == '/') s++;
    }
    return 1;
}

int pkg_runtime_parse(const char *bytes, size_t n, const pkg_manifest *m, pkg_runtime *out, bbf_error *err) {
    static const char *const TOP[] = { "schema", "runtime_id", "version", "platform", "libraries", "interface", "system_imports",
                                       "unload_policy", "shadows_system", "provenance", NULL };
    static const char *const LIB[] = { "path", "role", NULL };
    static const char *const IFC[] = { "library", "symbol", "abi", NULL };
    cJSON *j = NULL;
    const cJSON *v, *x;
    char bad[64];
    int rc = BBF_E_FORMAT, i, k;
    memset(out, 0, sizeof *out);
#define FAIL(code, ...) do { rc = bbf_err(err, code, "pkg", __VA_ARGS__); goto done; } while (0)
    if (!bytes || !n || n > 65536) FAIL(BBF_E_FORMAT, "%s: runtime manifest missing or larger than 64 KiB", m->id);
    j = cJSON_ParseWithLength(bytes, n);
    if (!cJSON_IsObject(j)) FAIL(BBF_E_FORMAT, "%s: runtime manifest is not a JSON object", m->id);
    if (!keys_only(j, TOP, bad, sizeof bad)) FAIL(BBF_E_FORMAT, "%s: runtime manifest: unknown key \"%s\"", m->id, bad);
    for (i = 0; TOP[i]; i++)
        if (strcmp(TOP[i], "provenance") && !cJSON_GetObjectItemCaseSensitive(j, TOP[i])) FAIL(BBF_E_FORMAT, "%s: runtime manifest: \"%s\" required", m->id, TOP[i]);
    v = cJSON_GetObjectItemCaseSensitive(j, "schema");
    if (!cJSON_IsString(v) || strcmp(v->valuestring, "blueberry.runtime_manifest.v1")) FAIL(BBF_E_FORMAT, "%s: unknown runtime manifest schema", m->id);
    v = cJSON_GetObjectItemCaseSensitive(j, "runtime_id");
    if (!cJSON_IsString(v) || strcmp(v->valuestring, m->id)) FAIL(BBF_E_UNTRUSTED, "%s: runtime manifest runtime_id differs from the package id", m->id);
    bbf_strlcpy(out->runtime_id, v->valuestring, sizeof out->runtime_id);
    v = cJSON_GetObjectItemCaseSensitive(j, "version");
    if (!cJSON_IsString(v) || !bbf_version_identical(v->valuestring, m->version)) FAIL(BBF_E_UNTRUSTED, "%s@%s: runtime manifest version differs from the package version", m->id, m->version);
    bbf_strlcpy(out->version, v->valuestring, sizeof out->version);
    v = cJSON_GetObjectItemCaseSensitive(j, "platform");
    if (!cJSON_IsString(v) || strlen(v->valuestring) >= sizeof out->platform) FAIL(BBF_E_FORMAT, "%s: runtime manifest platform required", m->id);
    for (i = 0, k = 0; i < m->nplatforms; i++) if (!strcmp(m->platforms[i], v->valuestring)) k = 1;
    if (!k) FAIL(BBF_E_UNTRUSTED, "%s: runtime manifest platform %s is not a platform of the signed package", m->id, v->valuestring);
    bbf_strlcpy(out->platform, v->valuestring, sizeof out->platform);
    v = cJSON_GetObjectItemCaseSensitive(j, "unload_policy");
    if (!cJSON_IsString(v) || (strcmp(v->valuestring, "lease") && strcmp(v->valuestring, "process"))) FAIL(BBF_E_FORMAT, "%s: unload_policy must be \"lease\" or \"process\"", m->id);
    bbf_strlcpy(out->unload_policy, v->valuestring, sizeof out->unload_policy);
    v = cJSON_GetObjectItemCaseSensitive(j, "shadows_system");
    if (!cJSON_IsArray(v)) FAIL(BBF_E_FORMAT, "%s: shadows_system must be an array", m->id);
    if (cJSON_GetArraySize(v) > 0) FAIL(BBF_E_UNSAFE, "%s: shadowing a system library is not permitted (OD-7: no owner exception exists)", m->id);
    v = cJSON_GetObjectItemCaseSensitive(j, "system_imports");
    if (!cJSON_IsArray(v) || cJSON_GetArraySize(v) > 64) FAIL(BBF_E_FORMAT, "%s: system_imports: array (<= 64)", m->id);
    cJSON_ArrayForEach(x, v) {
        if (!cJSON_IsString(x) || !x->valuestring[0] || strlen(x->valuestring) >= 64 || strchr(x->valuestring, '/') || strchr(x->valuestring, '\\'))
            FAIL(BBF_E_FORMAT, "%s: system_imports entries must be plain library names", m->id);
        if (is_vcrt(x->valuestring)) FAIL(BBF_E_UNSAFE, "%s: %s is a Visual C++ runtime library: it is never a system import (ship it in the closure)", m->id, x->valuestring);
        bbf_strlcpy(out->sys_imports[out->nsys++], x->valuestring, sizeof out->sys_imports[0]);
    }
    v = cJSON_GetObjectItemCaseSensitive(j, "libraries");
    if (!cJSON_IsArray(v) || cJSON_GetArraySize(v) < 1 || cJSON_GetArraySize(v) > 64) FAIL(BBF_E_FORMAT, "%s: libraries: 1..64 entries", m->id);
    cJSON_ArrayForEach(x, v) {
        const cJSON *p = cJSON_GetObjectItemCaseSensitive(x, "path"), *r = cJSON_GetObjectItemCaseSensitive(x, "role");
        pkg_rt_lib *L = &out->libs[out->nlibs];
        int listed = 0;
        if (!cJSON_IsObject(x) || !keys_only(x, LIB, bad, sizeof bad) || !cJSON_IsString(p) || !cJSON_IsString(r) ||
            (strcmp(r->valuestring, "library") && strcmp(r->valuestring, "interface")))
            FAIL(BBF_E_FORMAT, "%s: libraries entry invalid ({path, role: library|interface})", m->id);
        if (!safe_rel(p->valuestring) || !is_binary_name(p->valuestring)) FAIL(BBF_E_FORMAT, "%s: library path \"%s\" invalid", m->id, p->valuestring);
        for (i = 0; i < m->nfiles; i++) if (!strcmp(m->files[i].path, p->valuestring)) listed = 1;
        if (!listed) FAIL(BBF_E_UNTRUSTED, "%s: library %s is not in the signed inventory", m->id, p->valuestring);
        bbf_strlcpy(L->path, p->valuestring, sizeof L->path);
        bbf_strlcpy(L->base, base_of(p->valuestring), sizeof L->base);
        for (k = 0; k < out->nlibs; k++) if (eq_ci(out->libs[k].base, L->base)) FAIL(BBF_E_UNSAFE, "%s: library base name %s appears twice (ambiguous resolution)", m->id, L->base);
        if (bbf_dl_system_has(L->base)) FAIL(BBF_E_UNSAFE, "%s: library %s shadows a system library of the same name (OD-7)", m->id, L->base);
        out->nlibs++;
    }
    for (i = 0; i < m->nfiles; i++) {   /* no unlisted code in a runtime package */
        int found = 0;
        if (!is_binary_name(m->files[i].path)) continue;
        for (k = 0; k < out->nlibs; k++) if (!strcmp(out->libs[k].path, m->files[i].path)) found = 1;
        if (!found) FAIL(BBF_E_UNTRUSTED, "%s: binary %s is in the package but not listed in the runtime manifest", m->id, m->files[i].path);
    }
    v = cJSON_GetObjectItemCaseSensitive(j, "interface");
    if (cJSON_IsObject(v)) {
        const cJSON *l = cJSON_GetObjectItemCaseSensitive(v, "library"), *s = cJSON_GetObjectItemCaseSensitive(v, "symbol"), *a = cJSON_GetObjectItemCaseSensitive(v, "abi");
        int f = 0;
        if (!keys_only(v, IFC, bad, sizeof bad) || !cJSON_IsString(l) || !cJSON_IsString(s) || !cJSON_IsString(a) ||
            strlen(l->valuestring) >= sizeof out->iface_lib || strlen(s->valuestring) >= sizeof out->iface_symbol || strlen(a->valuestring) >= sizeof out->iface_abi)
            FAIL(BBF_E_FORMAT, "%s: interface {library, symbol, abi} invalid", m->id);
        for (k = 0; k < out->nlibs; k++) if (eq_ci(out->libs[k].base, l->valuestring)) f = 1;
        if (!f) FAIL(BBF_E_FORMAT, "%s: interface library %s is not a listed library", m->id, l->valuestring);
        bbf_strlcpy(out->iface_lib, l->valuestring, sizeof out->iface_lib);
        bbf_strlcpy(out->iface_symbol, s->valuestring, sizeof out->iface_symbol);
        bbf_strlcpy(out->iface_abi, a->valuestring, sizeof out->iface_abi);
    } else if (!cJSON_IsNull(v)) FAIL(BBF_E_FORMAT, "%s: interface must be an object or null", m->id);
    v = cJSON_GetObjectItemCaseSensitive(j, "provenance");
    if (v && !cJSON_IsObject(v)) FAIL(BBF_E_FORMAT, "%s: provenance must be an object (recorded, never trust)", m->id);
    rc = BBF_OK;
done:
#undef FAIL
    cJSON_Delete(j);
    if (rc != BBF_OK) memset(out, 0, sizeof *out);
    return rc;
}

/* base names of the libraries of the exact-bound runtime dependencies of m (active versions, as recorded) */
static int dep_bases(bbf_pkgmgr *pm, const pkg_manifest *m, char (*out)[128], int cap, int *n, bbf_error *err) {
    int i;
    for (i = 0; i < m->ndeps; i++) {
        const char *a = pkg_reg_active(pm, m->deps[i].id);
        pkg_manifest dm;
        pkg_runtime rt;
        char dir[PKG_PATH_MAX], payload[PKG_PATH_MAX], p[PKG_PATH_MAX], *d = NULL;
        size_t dn = 0;
        int k, rc;
        if (!a) continue;   /* the install resolver guarantees dependencies; a missing one is caught at lease */
        if (pkg_load_installed(pm, m->deps[i].id, a, &dm, dir, sizeof dir, err) != BBF_OK) continue;
        if (!pkg_is_runtime_kind(dm.kind)) { pkg_manifest_free(&dm); continue; }
        bbf_path_join(payload, sizeof payload, dir, "payload");
        bbf_path_join(p, sizeof p, payload, PKG_RUNTIME_MANIFEST);
        if (bbf_read_file(p, &d, &dn) != BBF_OK) { pkg_manifest_free(&dm); continue; }
        rc = pkg_runtime_parse(d, dn, &dm, &rt, NULL);
        bbf_free(d);
        pkg_manifest_free(&dm);
        if (rc != BBF_OK) continue;
        for (k = 0; k < rt.nlibs; k++) if (!add_name(out, cap, n, rt.libs[k].base)) return bbf_err(err, BBF_E_FORMAT, "pkg", "%s: too many dependency libraries", m->id);
    }
    return BBF_OK;
}

int pkg_runtime_load(bbf_pkgmgr *pm, const pkg_manifest *m, const char *payload_dir, pkg_runtime *out, bbf_error *err) {
    char p[PKG_PATH_MAX], h[65], (*imp)[128] = NULL, (*deps)[128] = NULL;
    char *d = NULL;
    size_t n = 0;
    int i, listed = -1, rc, nd = 0;
    memset(out, 0, sizeof *out);
    if (!pkg_is_runtime_kind(m->kind)) return bbf_err(err, BBF_E_ARG, "pkg", "%s is not a runtime package", m->id);
    if (strcmp(m->entry, PKG_RUNTIME_MANIFEST)) return bbf_err(err, BBF_E_UNTRUSTED, "pkg", "%s: a runtime package's entry must be %s (OD-3)", m->id, PKG_RUNTIME_MANIFEST);
    for (i = 0; i < m->nfiles; i++) if (!strcmp(m->files[i].path, PKG_RUNTIME_MANIFEST)) listed = i;
    if (listed < 0) return bbf_err(err, BBF_E_UNTRUSTED, "pkg", "%s: runtime package without a signed %s", m->id, PKG_RUNTIME_MANIFEST);
    if (bbf_path_join(p, sizeof p, payload_dir, PKG_RUNTIME_MANIFEST) != BBF_OK) return bbf_err(err, BBF_E_ARG, "pkg", "path too long");
    if ((rc = pkg_path_local(p, "runtime manifest", err)) != BBF_OK) return rc;
    if (bbf_read_file(p, &d, &n) != BBF_OK) return bbf_err(err, BBF_E_VERIFY, "pkg", "%s: %s missing", m->id, PKG_RUNTIME_MANIFEST);
    if (bbf_sha256_hex(d, n, h) != BBF_OK || n != m->files[listed].bytes || strcmp(h, m->files[listed].sha256)) {
        bbf_free(d);
        return bbf_err(err, BBF_E_VERIFY, "pkg", "%s: %s does not match the signed inventory", m->id, PKG_RUNTIME_MANIFEST);
    }
    rc = pkg_runtime_parse(d, n, m, out, err);
    bbf_free(d);
    if (rc != BBF_OK) return rc;
    imp = (char (*)[128])bbf_alloc(sizeof(*imp) * 256);
    deps = (char (*)[128])bbf_alloc(sizeof(*deps) * 256);
    if (!imp || !deps) { bbf_free(imp); bbf_free(deps); return bbf_err(err, BBF_E_INTERNAL, "pkg", "out of memory"); }
    if ((rc = dep_bases(pm, m, deps, 256, &nd, err)) != BBF_OK) goto out;
    for (i = 0; i < out->nlibs && rc == BBF_OK; i++) {
        uint8_t *img = NULL;
        size_t in = 0;
        int ni, k;
        if (bbf_path_join(p, sizeof p, payload_dir, out->libs[i].path) != BBF_OK || bbf_read_file(p, (char **)&img, &in) != BBF_OK) {
            rc = bbf_err(err, BBF_E_VERIFY, "pkg", "%s: library %s unreadable", m->id, out->libs[i].path);
            break;
        }
        ni = pkg_image_imports(img, in, imp, 256);
        bbf_free(img);
        if (ni < 0) { rc = bbf_err(err, BBF_E_FORMAT, "pkg", "%s: %s is not a parsable PE/ELF image (closure cannot be proven)", m->id, out->libs[i].path); break; }
        for (k = 0; k < ni; k++) {
            int ok = 0, q;
            for (q = 0; q < out->nlibs && !ok; q++) if (eq_ci(out->libs[q].base, imp[k])) ok = 1;
            for (q = 0; q < nd && !ok; q++) if (eq_ci(deps[q], imp[k])) ok = 1;
            if (!ok && (prefix_ci(imp[k], "api-ms-win-") || prefix_ci(imp[k], "ext-ms-win-"))) ok = 1;
            for (q = 0; q < out->nsys && !ok; q++) if (eq_ci(out->sys_imports[q], imp[k]) && !is_vcrt(imp[k])) ok = 1;
            if (!ok) {
                rc = bbf_err(err, is_vcrt(imp[k]) ? BBF_E_UNSAFE : BBF_E_DEPENDENCY, "pkg",
                             "%s: %s imports %s, which is neither in the closure, an exact-bound runtime dependency nor a declared system import%s",
                             m->id, out->libs[i].base, imp[k], is_vcrt(imp[k]) ? " (Visual C++ runtime must be shipped in a runtime closure)" : "");
                break;
            }
        }
    }
out:
    bbf_free(imp);
    bbf_free(deps);
    if (rc != BBF_OK) memset(out, 0, sizeof *out);
    return rc;
}
