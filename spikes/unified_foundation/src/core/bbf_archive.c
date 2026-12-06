/* Safe zip extraction for packages (miniz 3.0.2). Validation happens in two passes: a full listing check before
 * anything is written, then streaming extraction that counts the real decompressed bytes (header sizes are
 * attacker-controlled and are only used as an early hint). */
#include "bbf/bbf_pkg.h"
#include "miniz.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

extern FILE *bbf_fopen(const char *path, const char *mode);

int bbf_path_component_safe(const char *rel) {
    static const char *reserved[] = { "CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
                                      "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9", NULL };
    const char *p = rel; size_t total = strlen(rel);
    if (!total || total > 200) return 0;
    if (rel[0] == '/' || rel[0] == '\\') return 0;                         /* absolute */
    if (total >= 2 && rel[1] == ':') return 0;                             /* drive letter */
    while (*p) {
        const char *e = p; size_t n; char comp[256]; int i;
        while (*e && *e != '/' && *e != '\\') e++;
        n = (size_t)(e - p);
        if (n == 0 || n >= sizeof comp) return 0;                          /* empty component ("a//b") or too long */
        memcpy(comp, p, n); comp[n] = 0;
        if (!strcmp(comp, ".") || !strcmp(comp, "..")) return 0;          /* traversal */
        if (comp[n - 1] == '.' || comp[n - 1] == ' ') return 0;            /* Windows strips these: aliasing */
        for (i = 0; comp[i]; i++) {
            unsigned char c = (unsigned char)comp[i];
            if (c < 0x20 || strchr("<>:\"|?*", c)) return 0;               /* invalid on Windows (also blocks ADS ':') */
        }
        for (i = 0; reserved[i]; i++) {
            size_t rl = strlen(reserved[i]);
#ifdef _WIN32
            if (!_strnicmp(comp, reserved[i], rl) && (comp[rl] == 0 || comp[rl] == '.')) return 0;
#else
            size_t k; int eq = 1;
            for (k = 0; k < rl; k++) if (toupper((unsigned char)comp[k]) != reserved[i][k]) { eq = 0; break; }
            if (eq && (comp[rl] == 0 || comp[rl] == '.')) return 0;
#endif
        }
        p = *e ? e + 1 : e;
    }
    return 1;
}

int bbf_is_executable_content(const char *name, const uint8_t *head, size_t n) {
    static const char *ext[] = { ".exe", ".dll", ".so", ".dylib", ".sys", ".bat", ".cmd", ".ps1", ".psm1", ".vbs", ".js", ".jse",
                                 ".wsf", ".com", ".scr", ".msi", ".lnk", ".cpl", ".hta", ".jar", ".py", ".sh", NULL };
    const char *dot = strrchr(name, '.'); int i;
    if (dot) for (i = 0; ext[i]; i++) {
#ifdef _WIN32
        if (!_stricmp(dot, ext[i])) return 1;
#else
        size_t k, l = strlen(ext[i]); int eq = strlen(dot) == l;
        for (k = 0; eq && k < l; k++) if (tolower((unsigned char)dot[k]) != ext[i][k]) eq = 0;
        if (eq) return 1;
#endif
    }
    if (n >= 2 && head[0] == 'M' && head[1] == 'Z') return 1;              /* PE */
    if (n >= 4 && head[0] == 0x7f && head[1] == 'E' && head[2] == 'L' && head[3] == 'F') return 1;
    if (n >= 4 && ((head[0] == 0xcf && head[1] == 0xfa && head[2] == 0xed && head[3] == 0xfe) ||
                   (head[0] == 0xfe && head[1] == 0xed && head[2] == 0xfa))) return 1; /* Mach-O */
    if (n >= 2 && head[0] == '#' && head[1] == '!') return 1;              /* script */
    return 0;
}

/* case-folded, '/'-normalised key for duplicate detection (Windows file systems are case-insensitive) */
static void fold(const char *in, char *out, size_t cap) {
    size_t i;
    for (i = 0; in[i] && i + 1 < cap; i++) out[i] = in[i] == '\\' ? '/' : (char)tolower((unsigned char)in[i]);
    out[i] = 0;
}
static int cmpstr(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

typedef struct wctx { FILE *f; uint64_t written, file_limit, *total, total_limit; int over; uint8_t head[8]; size_t headn; } wctx;
static size_t write_cb(void *op, mz_uint64 ofs, const void *buf, size_t n) {
    wctx *w = (wctx *)op;
    (void)ofs;
    if (w->headn < sizeof w->head) { size_t k = n < sizeof w->head - w->headn ? n : sizeof w->head - w->headn; memcpy(w->head + w->headn, buf, k); w->headn += k; }
    w->written += n; *w->total += n;
    if (w->written > w->file_limit || *w->total > w->total_limit) { w->over = 1; return 0; }   /* abort the inflate */
    return fwrite(buf, 1, n, w->f);
}

int bbf_extract_zip_safe(const char *zip_path, const char *dst, const bbf_extract_limits *lim, int allow_exec, bbf_error *err) {
    mz_zip_archive z; FILE *zf; mz_uint i, n; char **keys = NULL; int rc = BBF_OK; uint64_t total = 0, declared = 0; int64_t zsize;
    memset(&z, 0, sizeof z);
    zf = bbf_fopen(zip_path, "rb");
    if (!zf) return bbf_err(err, BBF_E_IO, "archive", "cannot open %s", zip_path);
    zsize = bbf_file_size(zip_path);
    if (!mz_zip_reader_init_cfile(&z, zf, (mz_uint64)zsize, 0)) { fclose(zf); return bbf_err(err, BBF_E_FORMAT, "archive", "not a valid zip archive"); }
    n = mz_zip_reader_get_num_files(&z);
    if (n > lim->max_files) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "too many entries (%u > %u)", n, lim->max_files); goto done; }
    if (bbf_is_reparse_or_link(dst)) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "staging directory is a link/reparse point"); goto done; }
    keys = (char **)calloc(n ? n : 1, sizeof *keys);
    /* pass 1: listing */
    for (i = 0; i < n; i++) {
        mz_zip_archive_file_stat st; unsigned mode; char k[512];
        if (!mz_zip_reader_file_stat(&z, i, &st)) { rc = bbf_err(err, BBF_E_FORMAT, "archive", "unreadable entry %u", i); goto done; }
        if (!st.m_is_supported) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "%s: unsupported compression/encryption", st.m_filename); goto done; }
        mode = (st.m_external_attr >> 16) & 0xF000u;
        if (mode == 0xA000u) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "%s: symbolic link entries are not allowed", st.m_filename); goto done; }
        bbf_strlcpy(k, st.m_filename, sizeof k);
        { size_t l = strlen(k); if (st.m_is_directory && l > 1 && (k[l - 1] == '/' || k[l - 1] == '\\')) k[l - 1] = 0; }  /* dirs end with '/' */
        if (!bbf_path_component_safe(k)) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "unsafe path in archive: \"%s\"", st.m_filename); goto done; }
        if (st.m_uncomp_size > lim->max_file_bytes) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "%s: declared size %llu over limit", st.m_filename, (unsigned long long)st.m_uncomp_size); goto done; }
        if (st.m_uncomp_size > (1u << 20) && st.m_comp_size > 0 && st.m_uncomp_size / st.m_comp_size > lim->max_ratio) {
            rc = bbf_err(err, BBF_E_UNSAFE, "archive", "%s: compression ratio %llu:1 (decompression bomb heuristic)", st.m_filename, (unsigned long long)(st.m_uncomp_size / st.m_comp_size)); goto done;
        }
        declared += st.m_uncomp_size;
        if (!allow_exec && !st.m_is_directory && bbf_is_executable_content(st.m_filename, NULL, 0)) {
            rc = bbf_err(err, BBF_E_UNSAFE, "archive", "%s: executable content in a non-native package", st.m_filename); goto done;
        }
        fold(st.m_filename, k, sizeof k);
        { size_t l = strlen(k); if (l && k[l - 1] == '/') k[l - 1] = 0; }
        keys[i] = bbf_strdup(k);
    }
    if (declared > lim->max_total_bytes) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "declared total %llu over limit", (unsigned long long)declared); goto done; }
    qsort(keys, n, sizeof *keys, cmpstr);
    for (i = 1; i < n; i++) if (!strcmp(keys[i], keys[i - 1])) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "duplicate/conflicting entry \"%s\" (case-insensitive)", keys[i]); goto done; }
    /* pass 2: extract */
    for (i = 0; i < n; i++) {
        mz_zip_archive_file_stat st; char out[1400], dir[1400], *s; wctx w;
        mz_zip_reader_file_stat(&z, i, &st);
        bbf_path_join(out, sizeof out, dst, st.m_filename);
        if (st.m_is_directory) { bbf_mkdirs(out); continue; }
        bbf_strlcpy(dir, out, sizeof dir);
        s = strrchr(dir, '/'); { char *s2 = strrchr(dir, '\\'); if (s2 > s) s = s2; }
        if (s) { *s = 0; bbf_mkdirs(dir); if (bbf_is_reparse_or_link(dir)) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "reparse point in path"); goto done; } }
        if (bbf_exists(out)) { rc = bbf_err(err, BBF_E_UNSAFE, "archive", "%s: would overwrite an existing file", st.m_filename); goto done; }
        memset(&w, 0, sizeof w);
        w.f = bbf_fopen(out, "wb"); w.file_limit = lim->max_file_bytes; w.total = &total; w.total_limit = lim->max_total_bytes;
        if (!w.f) { rc = bbf_err(err, BBF_E_IO, "archive", "cannot create %s", out); goto done; }
        if (!mz_zip_reader_extract_to_callback(&z, i, write_cb, &w, 0) || w.over) {
            fclose(w.f);
            if (w.over) rc = bbf_err(err, BBF_E_UNSAFE, "archive", "%s: decompressed beyond the size limit (bomb)", st.m_filename);
            else rc = bbf_err(err, BBF_E_FORMAT, "archive", "%s: corrupt data (CRC/inflate error)", st.m_filename);
            goto done;
        }
        fclose(w.f);
        if (w.written != st.m_uncomp_size) { rc = bbf_err(err, BBF_E_FORMAT, "archive", "%s: size differs from header", st.m_filename); goto done; }
        if (!allow_exec && bbf_is_executable_content(st.m_filename, w.head, w.headn)) {
            rc = bbf_err(err, BBF_E_UNSAFE, "archive", "%s: executable content (by signature) in a non-native package", st.m_filename); goto done;
        }
    }
done:
    if (keys) { for (i = 0; i < n; i++) free(keys[i]); free(keys); }
    mz_zip_reader_end(&z);
    fclose(zf);
    return rc;
}
