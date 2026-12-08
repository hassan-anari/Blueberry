/* Safe ZIP extraction (miniz 3.0.2, A-built target bb_dep_miniz). Owner: D-PACKAGES.
 * Provenance: PR #9 spikes/unified_foundation/src/core/bbf_archive.c @ e078bf7 (bbf_path_component_safe,
 * bbf_is_executable_content, two-pass listing check then streamed extraction counting real bytes). Adaptations:
 *   - uses only public platform API (bbf_read_file / bbf_write_file_atomic / bbf_mkdirs): the archive is read into
 *     memory under a hard cap and each entry is written atomically, instead of PR #9's private bbf_fopen and
 *     bbf_is_reparse_or_link (not in contract v1.0.0; streaming writer + link query requested as REQ D-02);
 *   - link/reparse safety by construction: the destination must NOT exist and is created by the extractor, so no
 *     pre-existing link can sit inside it; symlink entries are rejected; no entry may overwrite another;
 *   - entries rejected for: unsupported method/encryption, symlink mode, unsafe path (traversal, absolute, drive,
 *     reserved device, ADS, trailing dot/space, empty component), backslash separators, case-insensitive duplicates,
 *     file-vs-directory collisions, declared or real size over limits, ratio bomb, executable content in data class;
 *   - cooperative cancellation between entries and inside inflate (internal pkg_extract). */
#include "pkg_internal.h"
#include "bbf/bbf_file.h"
#include "miniz.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

int bbf_path_component_safe(const char *rel) {
    static const char *reserved[] = { "CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7",
                                      "COM8", "COM9", "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8",
                                      "LPT9", "CONIN$", "CONOUT$", NULL };
    const char *p = rel;
    size_t total;
    if (!rel) return 0;
    total = strlen(rel);
    if (!total || total > 400) return 0;
    if (rel[0] == '/' || rel[0] == '\\') return 0;                          /* absolute / UNC */
    if (total >= 2 && rel[1] == ':') return 0;                              /* drive letter */
    while (*p) {
        const char *e = p;
        size_t n;
        char comp[256];
        int i;
        while (*e && *e != '/' && *e != '\\') e++;
        n = (size_t)(e - p);
        if (n == 0 || n >= sizeof comp) return 0;                           /* empty component or too long */
        memcpy(comp, p, n);
        comp[n] = 0;
        if (!strcmp(comp, ".") || !strcmp(comp, "..")) return 0;           /* traversal */
        if (comp[n - 1] == '.' || comp[n - 1] == ' ') return 0;             /* Windows strips these: aliasing */
        for (i = 0; comp[i]; i++) {
            unsigned char c = (unsigned char)comp[i];
            if (c < 0x20 || c == 0x7f || strchr("<>:\"|?*", c)) return 0;   /* invalid on Windows (also ADS ':') */
        }
        for (i = 0; reserved[i]; i++) {
            size_t rl = strlen(reserved[i]), k;
            int eq = 1;
            for (k = 0; k < rl; k++) if (toupper((unsigned char)comp[k]) != (unsigned char)reserved[i][k]) { eq = 0; break; }
            if (eq && (comp[rl] == 0 || comp[rl] == '.')) return 0;
        }
        p = *e ? e + 1 : e;
    }
    return 1;
}

int pkg_is_executable_content(const char *name, const uint8_t *head, size_t n) {
    static const char *ext[] = { ".exe", ".dll", ".so", ".dylib", ".sys", ".bat", ".cmd", ".ps1", ".psm1", ".vbs",
                                 ".vbe", ".js", ".jse", ".wsf", ".wsh", ".com", ".scr", ".msi", ".msp", ".lnk", ".cpl",
                                 ".hta", ".jar", ".py", ".pyw", ".sh", ".ocx", ".drv", ".efi", ".appx", ".msix",
                                 ".reg", ".inf", ".url", ".pif", NULL };
    const char *dot = name ? strrchr(name, '.') : NULL;
    int i;
    if (dot) for (i = 0; ext[i]; i++) {
        size_t k, l = strlen(ext[i]);
        int eq = strlen(dot) == l;
        for (k = 0; eq && k < l; k++) if (tolower((unsigned char)dot[k]) != ext[i][k]) eq = 0;
        if (eq) return 1;
    }
    if (!head) return 0;
    if (n >= 2 && head[0] == 'M' && head[1] == 'Z') return 1;                                       /* PE */
    if (n >= 4 && head[0] == 0x7f && head[1] == 'E' && head[2] == 'L' && head[3] == 'F') return 1;  /* ELF */
    if (n >= 4 && ((head[0] == 0xcf && head[1] == 0xfa && head[2] == 0xed && head[3] == 0xfe) ||
                   (head[0] == 0xfe && head[1] == 0xed && head[2] == 0xfa) ||
                   (head[0] == 0xca && head[1] == 0xfe && head[2] == 0xba && head[3] == 0xbe))) return 1; /* Mach-O */
    if (n >= 2 && head[0] == '#' && head[1] == '!') return 1;                                       /* script */
    return 0;
}

static void fold(const char *in, char *out, size_t cap) {
    size_t i;
    for (i = 0; in[i] && i + 1 < cap; i++) out[i] = in[i] == '\\' ? '/' : (char)tolower((unsigned char)in[i]);
    out[i] = 0;
}
static int cmpstr(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

/* ---- streaming I/O over A's bbf_file (v1.2.0, D-02): the archive is read through a forward-only cursor (miniz reads
 * the central directory once, then local entries in ascending order; a backward seek reopens and skips), and each
 * entry is inflated straight into a NEW file bounded by its declared size. Neither the archive nor an entry is held
 * whole in memory. */
typedef struct zsrc { const char *path; bbf_file *f; uint64_t pos, size; int failed; } zsrc;
static size_t zsrc_read(void *op, mz_uint64 ofs, void *buf, size_t n) {
    zsrc *z = (zsrc *)op;
    unsigned char skip[16384];
    size_t done = 0;
    if (z->failed) return 0;
    if (ofs < z->pos || !z->f) {
        bbf_file_close(z->f);
        z->f = NULL;
        z->pos = 0;
        if (bbf_file_open(z->path, BBF_FILE_READ, 0, &z->f, NULL) != BBF_OK) { z->failed = 1; return 0; }
    }
    while (z->pos < ofs) {
        size_t want = (size_t)((ofs - z->pos) < sizeof skip ? (ofs - z->pos) : sizeof skip), got = 0;
        if (bbf_file_read(z->f, skip, want, &got, NULL) != BBF_OK || !got) { z->failed = 1; return 0; }
        z->pos += got;
    }
    while (done < n) {
        size_t got = 0;
        if (bbf_file_read(z->f, (char *)buf + done, n - done, &got, NULL) != BBF_OK) { z->failed = 1; return done; }
        if (!got) break;
        done += got;
        z->pos += got;
    }
    return done;
}

typedef struct wsink { bbf_file *f; const char *name; uint64_t n, limit, *total, total_limit; int over, exec, io, cancelled, allow_exec;
                       unsigned char head[16]; size_t hn; const bbf_progress *pr; bbf_error *err; } wsink;
static int sink_flush_head(wsink *w) {
    if (!w->allow_exec && pkg_is_executable_content(w->name, w->head, w->hn)) { w->exec = 1; return 0; }
    if (w->hn && bbf_file_write(w->f, w->head, w->hn, w->err) != BBF_OK) { w->io = 1; return 0; }
    w->hn = (size_t)-1;   /* head released: later chunks go straight to the file */
    return 1;
}
static size_t write_cb(void *op, mz_uint64 ofs, const void *buf, size_t n) {
    wsink *w = (wsink *)op;
    (void)ofs;
    if (pkg_cancelled(w->pr)) { w->cancelled = 1; return 0; }
    if (w->n + n > w->limit || *w->total + n > w->total_limit) { w->over = 1; return 0; }   /* abort the inflate */
    if (w->hn != (size_t)-1) {   /* executable signature check on the first bytes before anything is written */
        size_t take = sizeof w->head - w->hn < n ? sizeof w->head - w->hn : n;
        memcpy(w->head + w->hn, buf, take);
        w->hn += take;
        w->n += take;
        *w->total += take;
        if (w->hn < sizeof w->head) return n;
        if (!sink_flush_head(w)) return 0;
        buf = (const char *)buf + take;
        if (take == n) return n;
        if (bbf_file_write(w->f, buf, n - take, w->err) != BBF_OK) { w->io = 1; return 0; }
        w->n += n - take;
        *w->total += n - take;
        return n;
    }
    if (bbf_file_write(w->f, buf, n, w->err) != BBF_OK) { w->io = 1; return 0; }
    w->n += n;
    *w->total += n;
    return n;
}

int pkg_extract(const char *zip_path, const char *dst, const bbf_extract_limits *lim, int allow_exec,
                const bbf_progress *pr, uint32_t *files_out, uint64_t *bytes_out, bbf_error *err) {
    uint32_t nfiles = 0;
    mz_zip_archive z;
    char **keys = NULL;
    zsrc src;
    mz_uint i, n = 0;
    int rc = BBF_OK, inited = 0;
    uint64_t total = 0, declared = 0, zcap;
    if (!zip_path || !dst || !lim) return bbf_err(err, BBF_E_ARG, "archive", "NULL argument");
    if (!lim->max_files || !lim->max_file_bytes || !lim->max_total_bytes || !lim->max_ratio)
        return bbf_err(err, BBF_E_ARG, "archive", "all limits must be set");
    /* v1.1.0: archive and destination must be local through every existing component (no SMB, no link to a share) */
    if ((rc = pkg_path_local(zip_path, "archive", err)) != BBF_OK || (rc = pkg_path_local(dst, "extraction destination", err)) != BBF_OK) return rc;
    if (bbf_exists(dst)) return bbf_err(err, BBF_E_UNSAFE, "archive", "destination exists (must be a fresh directory)");
    memset(&src, 0, sizeof src);
    src.path = zip_path;
    if ((rc = bbf_file_open(zip_path, BBF_FILE_READ, 0, &src.f, err)) != BBF_OK) return rc;   /* no-follow, local, regular */
    bbf_file_size(src.f, &src.size);
    zcap = lim->max_total_bytes + 1024u * 1024u;
    if (src.size > zcap) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "archive larger than the extraction limit"); goto done; }
    memset(&z, 0, sizeof z);
    z.m_pRead = zsrc_read;
    z.m_pIO_opaque = &src;
    if (!mz_zip_reader_init(&z, src.size, 0)) { rc = bbf_err(err, BBF_E_FORMAT, "archive", "not a valid zip archive"); goto done; }
    inited = 1;
    n = mz_zip_reader_get_num_files(&z);
    if (n > lim->max_files) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "too many entries (%u > %u)", n, lim->max_files); goto done; }
    keys = (char **)bbf_alloc(sizeof *keys * (n ? n : 1));
    if (!keys) { rc = bbf_err(err, BBF_E_INTERNAL, "archive", "out of memory"); goto done; }
    memset(keys, 0, sizeof *keys * (n ? n : 1));
    /* pass 1: listing; nothing written */
    for (i = 0; i < n; i++) {
        mz_zip_archive_file_stat st;
        unsigned mode;
        char k[512];
        size_t l;
        if (!mz_zip_reader_file_stat(&z, i, &st)) { rc = bbf_err(err, BBF_E_FORMAT, "archive", "unreadable entry %u", i); goto done; }
        if (!st.m_is_supported || st.m_is_encrypted) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "%s: unsupported compression/encryption", st.m_filename); goto done; }
        if (st.m_method != 0 && st.m_method != MZ_DEFLATED) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "%s: compression method %u", st.m_filename, (unsigned)st.m_method); goto done; }
        mode = (st.m_external_attr >> 16) & 0xF000u;
        if (mode == 0xA000u) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "%s: symbolic link entries are not allowed", st.m_filename); goto done; }
        if (st.m_external_attr & 0x400u) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "%s: reparse-point attribute", st.m_filename); goto done; }
        bbf_strlcpy(k, st.m_filename, sizeof k);
        if (strlen(st.m_filename) >= sizeof k - 1) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "entry name too long"); goto done; }
        l = strlen(k);
        if (st.m_is_directory && l > 1 && k[l - 1] == '/') k[l - 1] = 0;
        if (strchr(k, '\\') || !bbf_path_component_safe(k)) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "unsafe path in archive: \"%s\"", st.m_filename); goto done; }
        if (st.m_uncomp_size > lim->max_file_bytes) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "%s: declared size %llu over limit", st.m_filename, (unsigned long long)st.m_uncomp_size); goto done; }
        if (st.m_uncomp_size > 65536 && (st.m_comp_size == 0 || st.m_uncomp_size / st.m_comp_size > lim->max_ratio)) {
            rc = bbf_err(err, BBF_E_UNSAFE, "archive", "%s: compression ratio over %u:1 (decompression bomb)", st.m_filename, lim->max_ratio); goto done;
        }
        declared += st.m_uncomp_size;
        if (!allow_exec && !st.m_is_directory && pkg_is_executable_content(k, NULL, 0)) {
            rc = bbf_err(err, BBF_E_UNSAFE, "archive", "%s: executable content in a non-native package", st.m_filename); goto done;
        }
        fold(k, k, sizeof k);
        keys[i] = bbf_strdup(k);
    }
    if (declared > lim->max_total_bytes) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "declared total %llu over limit", (unsigned long long)declared); goto done; }
    qsort(keys, n, sizeof *keys, cmpstr);
    for (i = 1; i < n; i++)
        if (!strcmp(keys[i], keys[i - 1])) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "duplicate/conflicting entry \"%s\" (case-insensitive)", keys[i]); goto done; }
    if ((rc = bbf_mkdirs(dst)) != BBF_OK) { rc = bbf_err(err, rc, "archive", "cannot create destination"); goto done; }
    /* pass 2: extract, counting the real decompressed bytes (header sizes are attacker-controlled) */
    for (i = 0; i < n; i++) {
        mz_zip_archive_file_stat st;
        char out[PKG_PATH_MAX], dir[PKG_PATH_MAX], *s;
        wsink w;
        if (pkg_cancelled(pr)) { rc = BBF_CANCELLED; bbf_err(err, BBF_CANCELLED, "archive", "cancelled"); goto done; }
        mz_zip_reader_file_stat(&z, i, &st);
        if (bbf_path_join(out, sizeof out, dst, st.m_filename) != BBF_OK) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "path too long"); goto done; }
        if (st.m_is_directory) {
            size_t l = strlen(out);
            if (l && out[l - 1] == '/') out[l - 1] = 0;
            if ((rc = bbf_mkdirs(out)) != BBF_OK) { rc = bbf_err(err, rc, "archive", "mkdir failed"); goto done; }
            continue;
        }
        bbf_strlcpy(dir, out, sizeof dir);
        s = strrchr(dir, '/');
        { char *s2 = strrchr(dir, '\\'); if (s2 > s) s = s2; }
        if (s && (size_t)(s - dir) > strlen(dst)) { *s = 0; if ((rc = bbf_mkdirs(dir)) != BBF_OK) { rc = bbf_err(err, rc, "archive", "mkdir failed"); goto done; } }
        if (bbf_exists(out)) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "%s: would overwrite an existing entry", st.m_filename); goto done; }
        if ((rc = pkg_path_local(out, "extracted entry", err)) != BBF_OK) goto done;   /* re-checked right before the open */
        memset(&w, 0, sizeof w);
        w.name = st.m_filename; w.limit = st.m_uncomp_size; w.total = &total; w.total_limit = lim->max_total_bytes; w.pr = pr;
        w.allow_exec = allow_exec; w.err = err;
        /* NEW file only (never replaces, never follows a link), bounded by the entry's declared size */
        if ((rc = bbf_file_open(out, BBF_FILE_CREATE_NEW, st.m_uncomp_size ? st.m_uncomp_size : 1, &w.f, err)) != BBF_OK) {
            rc = bbf_err(err, rc == BBF_E_CONFLICT ? BBF_E_UNSAFE : rc, "archive", "%s: cannot create (%s)", st.m_filename, bbf_status_name(rc));
            goto done;
        }
        if (!mz_zip_reader_extract_to_callback(&z, i, write_cb, &w, 0) || w.over || w.cancelled || w.exec || w.io ||
            (w.hn != (size_t)-1 && !sink_flush_head(&w))) {
            bbf_file_close(w.f);
            if (w.cancelled) { rc = BBF_CANCELLED; bbf_err(err, BBF_CANCELLED, "archive", "cancelled"); }
            else if (w.exec) rc = bbf_err(err, BBF_E_UNSAFE, "archive", "%s: executable content (by signature) in a non-native package", st.m_filename);
            else if (w.over) rc = bbf_err(err, BBF_E_UNSAFE, "archive", "%s: decompressed beyond the size limit (bomb)", st.m_filename);
            else if (w.io) rc = err && err->code ? err->code : BBF_E_IO;
            else rc = bbf_err(err, BBF_E_FORMAT, "archive", "%s: corrupt data (CRC/inflate error)", st.m_filename);
            goto done;
        }
        rc = bbf_file_flush(w.f, err);
        bbf_file_close(w.f);
        if (rc != BBF_OK) goto done;
        if (w.n != st.m_uncomp_size) { rc = bbf_err(err, BBF_E_FORMAT, "archive", "%s: size differs from header", st.m_filename); goto done; }
        nfiles++;
        if (pr && pr->report && n) pkg_progress(pr, (double)(i + 1) / (double)n, "extract");
    }
    if (files_out) *files_out = nfiles;
    if (bytes_out) *bytes_out = total;
done:
    if (keys) { for (i = 0; i < n; i++) bbf_free(keys[i]); bbf_free(keys); }
    if (inited) mz_zip_reader_end(&z);
    bbf_file_close(src.f);
    if (rc != BBF_OK && bbf_exists(dst)) bbf_rmtree(dst);   /* never leave a partial tree */
    return rc;
}

int bbf_extract_zip_safe(const char *zip_path, const char *dst, const bbf_extract_limits *lim, int allow_exec, bbf_error *err) {
    return pkg_extract(zip_path, dst, lim, allow_exec, NULL, NULL, NULL, err);
}
