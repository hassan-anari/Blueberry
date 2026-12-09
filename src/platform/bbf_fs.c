/* Filesystem, data roots, disk space, temp cleanup, fault injection. UTF-8 paths; Win32 uses W APIs only.
 * Owner: A-CORE. Provenance: PR #9 spikes/unified_foundation/src/core/bbf_platform.c + bbf_util.c @ e078bf7
 * (UTF-8 <-> UTF-16 conversion, mkdirs, atomic write = tmp + flush + fsync + rename, rmtree refusing to follow
 * reparse points, data roots incl. portable.flag). Phase 02 additions: BBF_E_DISK_FULL mapping, disk-space query and
 * temp cleanup (TB-006), deterministic fault injection (compiled only with BBF_FAULT_INJECTION). */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#include "bbf/bbf_platform.h"
#include "bbf_platform_internal.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#else
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/types.h>
#include <unistd.h>
#endif

/* ------------------------------------------------------------------ fault injection */
#if defined(BBF_FAULT_INJECTION)
static int g_fault_disk_full, g_fault_io;
static char g_fault_prefix[1024];
static int64_t g_clock_offset_ms;
int bbf_fault_set(bbf_fault f, const char *path_prefix, int64_t arg) {
    bbf_strlcpy(g_fault_prefix, path_prefix ? path_prefix : "", sizeof g_fault_prefix);
    switch (f) {
    case BBF_FAULT_DISK_FULL: g_fault_disk_full = 1; return BBF_OK;
    case BBF_FAULT_IO: g_fault_io = 1; return BBF_OK;
    case BBF_FAULT_CLOCK_OFFSET: g_clock_offset_ms = arg; return BBF_OK;
    case BBF_FAULT_NETWORK_DOWN: return BBF_E_UNSUPPORTED;   /* no production transport yet */
    default: return BBF_E_ARG;
    }
}
void bbf_fault_clear_all(void) { g_fault_disk_full = g_fault_io = 0; g_fault_prefix[0] = 0; g_clock_offset_ms = 0; }
static int fault_for(const char *path) {
    if (!g_fault_disk_full && !g_fault_io) return BBF_OK;
    if (g_fault_prefix[0] && strncmp(path, g_fault_prefix, strlen(g_fault_prefix)) != 0) return BBF_OK;
    return g_fault_disk_full ? BBF_E_DISK_FULL : BBF_E_IO;
}
int64_t bbf__fault_clock_offset(void) { return g_clock_offset_ms; }
#else
int bbf_fault_set(bbf_fault f, const char *path_prefix, int64_t arg) {
    (void)f; (void)path_prefix; (void)arg;
    return BBF_E_UNSUPPORTED;   /* production build: hooks compiled out */
}
void bbf_fault_clear_all(void) { }
static int fault_for(const char *path) { (void)path; return BBF_OK; }
int64_t bbf__fault_clock_offset(void) { return 0; }
#endif

/* ------------------------------------------------------------------ UTF-8 <-> UTF-16 */
#if defined(_WIN32)
static wchar_t *wide_raw(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    wchar_t *w;
    if (n <= 0) return NULL;                      /* invalid UTF-8 is refused, never guessed */
    w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)n);
    if (w && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n) <= 0) { free(w); w = NULL; }
    return w;
}
/* CR-C-05 long paths. A drive path (absolute "X:\...", drive-relative or relative) whose UTF-16 form reaches
 * BBF__LP_THRESHOLD units is normalised exactly as Win32 would (GetFullPathNameW: '/', '.', '..', trailing dots and
 * spaces) and only then given the "\\?\" prefix, so the long form names the same object as the short form would.
 * UNC, "\\?\", "\\.\", "\??\" and other rooted forms are passed through verbatim: they are never prefixed or
 * rewritten here, and the locality policy (bbf_path_is_local) is unchanged. Owned (free()). */
#define BBF__LP_THRESHOLD 240
static wchar_t *lp_prefix_w(const wchar_t *full) {
    size_t n = wcslen(full);
    wchar_t *o;
    if (n < BBF__LP_THRESHOLD || !(((full[0] | 0x20) >= L'a' && (full[0] | 0x20) <= L'z') && full[1] == L':' && full[2] == L'\\'))
        return NULL;
    o = (wchar_t *)malloc(sizeof(wchar_t) * (n + 5));
    if (!o) return NULL;
    wcscpy(o, L"\\\\?\\");
    wcscat(o, full);
    return o;
}
static wchar_t *wide(const char *s) {
    wchar_t *w = wide_raw(s), *full, *o;
    DWORD need, got;
    if (!w) return NULL;
    if (wcslen(w) < BBF__LP_THRESHOLD) return w;
    if (w[0] == L'\\' || w[0] == L'/') return w;              /* UNC / device / NT / rooted: verbatim */
    need = GetFullPathNameW(w, 0, NULL, NULL);
    if (need == 0 || need > 32767) return w;                 /* the OS call reports the error */
    full = (wchar_t *)malloc(sizeof(wchar_t) * (need + 1));
    if (!full) { free(w); return NULL; }
    got = GetFullPathNameW(w, need + 1, full, NULL);
    if (got == 0 || got > need) { free(full); return w; }
    free(w);
    o = lp_prefix_w(full);
    if (o) { free(full); return o; }
    return full;
}
wchar_t *bbf__wpath(const char *utf8) { return utf8 ? wide(utf8) : NULL; }
static int narrow(const wchar_t *w, char *out, size_t cap) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL);
    if (n <= 0) { if (cap) out[0] = 0; return BBF_E_FORMAT; }
    return BBF_OK;
}
static int map_win_err(DWORD e) {
    switch (e) {
    case ERROR_DISK_FULL: case ERROR_HANDLE_DISK_FULL: return BBF_E_DISK_FULL;
    case ERROR_FILE_NOT_FOUND: case ERROR_PATH_NOT_FOUND: return BBF_E_NOT_FOUND;
    case ERROR_ACCESS_DENIED: case ERROR_SHARING_VIOLATION: case ERROR_LOCK_VIOLATION: return BBF_E_BUSY;
    default: return BBF_E_IO;
    }
}
#else
static int map_errno(int e) {
    switch (e) {
    case ENOSPC: case EDQUOT: return BBF_E_DISK_FULL;
    case ENOENT: case ENOTDIR: return BBF_E_NOT_FOUND;
    case EBUSY: case ETXTBSY: return BBF_E_BUSY;
    default: return BBF_E_IO;
    }
}
#endif

FILE *bbf__fopen_utf8(const char *path, const char *mode) {
    if (!path || !mode) return NULL;
#if defined(_WIN32)
    {
        wchar_t *w = wide(path), *m = wide(mode);
        FILE *f = (w && m) ? _wfopen(w, m) : NULL;
        free(w); free(m);
        return f;
    }
#else
    return fopen(path, mode);
#endif
}

/* ------------------------------------------------------------------ local-path safety (F-09, F-14)
 * bbf_path_is_local: lexical checks (UNC, device, NT namespace) PLUS a walk over every existing component of the
 * resolved path. Reparse points are inspected without being followed (FILE_FLAG_OPEN_REPARSE_POINT, local volume
 * metadata only, so the check itself never touches the network):
 *   - symbolic link / junction to a drive path: the target (plus the rest of the path) is checked again, depth <= 16
 *   - target classification is fail-closed (F-21, bbf__nt_target_classify): only "\??\" or "\\?\" followed by a
 *     local drive "X:\" or "Volume{GUID}\" (case-insensitive) is accepted; UNC in any case, Global/GLOBALROOT aliases,
 *     \Device\, \GLOBAL??\ and every other namespace -> FORBIDDEN; an unknown prefix is never stripped
 *   - remote/unknown/SUBST-to-UNC drive or remote/unknown volume -> FORBIDDEN
 *   - volume GUID targets are walked component by component like drive paths
 *   - any other reparse tag (cloud placeholders, AppExecLink, WCI, unknown) -> FORBIDDEN (fail closed)
 *   - a component that exists but cannot be inspected -> FORBIDDEN; non-existent tail components are fine
 * POSIX: symlinks are resolved the same way (depth <= 16, loops fail closed); network filesystems are not classified
 * (cheap-check host only). Time-of-check: callers that open a security-sensitive file must check again right
 * before use and open it with the platform helpers (they refuse to follow reparse points they did not check). */
#define BBF_LINK_DEPTH 16

/* Portable, bounds-checked parser for a REPARSE_DATA_BUFFER as returned by FSCTL_GET_REPARSE_POINT (little-endian
 * bytes; read byte-wise, so no alignment or aliasing assumptions). Everything the caller needs is COPIED out of `buf`
 * (tag, flags, substitute name), so the raw buffer can be released immediately afterwards: ownership of the reparse
 * buffer never outlives the parse (root cause of the A2-r2 use-after-free, CI run 47978498690).
 *   symbolic link (0xA000000C): tag,len,res | sub_off,sub_len,print_off,print_len | flags | PathBuffer @ 20
 *   mount point   (0xA0000003): tag,len,res | sub_off,sub_len,print_off,print_len | PathBuffer @ 16
 * Returns BBF__REPARSE_OK with *target an owned, NUL-terminated UTF-16 copy (free()), BBF__REPARSE_UNSUPPORTED for
 * any other tag (*tag still set), BBF__REPARSE_MALFORMED for a truncated/inconsistent buffer, BBF__REPARSE_NOMEM. */
static uint32_t rp_le16(const unsigned char *b) { return (uint32_t)b[0] | ((uint32_t)b[1] << 8); }
static uint32_t rp_le32(const unsigned char *b) { return rp_le16(b) | (rp_le16(b + 2) << 16); }
int bbf__reparse_parse(const unsigned char *buf, size_t len, uint32_t *tag, uint32_t *flags, uint16_t **target,
                       size_t *target_len) {
    size_t data_len, path_at, sub_off, sub_len, k;
    uint16_t *t;
    if (tag) *tag = 0;
    if (flags) *flags = 0;
    if (target) *target = NULL;
    if (target_len) *target_len = 0;
    if (!buf || !tag || !flags || !target || !target_len || len < 8) return BBF__REPARSE_MALFORMED;
    *tag = rp_le32(buf);
    data_len = rp_le16(buf + 4);
    if (*tag == BBF__REPARSE_TAG_SYMLINK) path_at = 20;
    else if (*tag == BBF__REPARSE_TAG_MOUNT_POINT) path_at = 16;
    else return BBF__REPARSE_UNSUPPORTED;
    if (8 + data_len > len || 8 + data_len < path_at) return BBF__REPARSE_MALFORMED;
    sub_off = rp_le16(buf + 8);
    sub_len = rp_le16(buf + 10);
    if (*tag == BBF__REPARSE_TAG_SYMLINK) *flags = rp_le32(buf + 16);
    if ((sub_off | sub_len) & 1u) return BBF__REPARSE_MALFORMED;               /* UTF-16 code units only */
    if (sub_len == 0 || path_at + sub_off + sub_len > 8 + data_len) return BBF__REPARSE_MALFORMED;
    t = (uint16_t *)malloc(sub_len + sizeof(uint16_t));
    if (!t) return BBF__REPARSE_NOMEM;
    for (k = 0; k < sub_len / 2; k++) {
        t[k] = (uint16_t)rp_le16(buf + path_at + sub_off + 2 * k);
        if (t[k] == 0) { free(t); return BBF__REPARSE_MALFORMED; }            /* embedded NUL: never truncate silently */
    }
    t[sub_len / 2] = 0;
    *target = t;
    *target_len = sub_len / 2;
    return BBF__REPARSE_OK;
}

/* F-21: fail-closed classification of a reparse substitute name (UTF-16 code units, portable for unit tests).
 * Absolute targets (junctions, absolute symlinks) must be in the NT DOS-device namespace, spelled exactly "\??\" or
 * "\\?\", followed by one of the two supported local forms, compared case-insensitively:
 *   X:\...                      drive path (X = A-Z/a-z; "X:" alone allowed)         -> BBF__NT_DRIVE
 *   Volume{8-4-4-4-12 hex}\...  volume GUID path ("Volume{..}" alone allowed)         -> BBF__NT_VOLUME
 * Everything else is BBF__NT_FORBIDDEN: UNC (any case), Global / GLOBALROOT aliases, \Device\, \GLOBAL??\, \\.\,
 * pipes, rooted paths without a namespace, an empty remainder, forward-slash separators after the namespace, ... An
 * unrecognised prefix is NEVER stripped and the remainder is never reinterpreted as a relative path.
 * Relative symlinks (SYMLINK_FLAG_RELATIVE): only plain relative paths -> BBF__NT_RELATIVE; a leading "\" or "/"
 * (drive-root-relative or namespace), or any ":" (drive-relative, stream) is ambiguous -> BBF__NT_FORBIDDEN.
 * *path_off receives the index where the usable path starts (after the namespace prefix; 0 for relative). */
static int nt_lower(uint16_t c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
static int nt_hex(uint16_t c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
/* length of a valid "Volume{GUID}" token at t (case-insensitive), followed by end or '\'; 0 if not valid */
size_t bbf__nt_volume_token(const uint16_t *t, size_t n) {
    static const char vol[] = "volume{";
    static const unsigned char grp[5] = { 8, 4, 4, 4, 12 };
    size_t k = 0, g, j;
    for (j = 0; vol[j]; j++, k++) if (k >= n || nt_lower(t[k]) != (uint16_t)vol[j]) return 0;
    for (g = 0; g < 5; g++) {
        for (j = 0; j < grp[g]; j++, k++) if (k >= n || !nt_hex(t[k])) return 0;
        if (g < 4) { if (k >= n || t[k] != '-') return 0; k++; }
    }
    if (k >= n || t[k] != '}') return 0;
    k++;
    if (k < n && t[k] != '\\') return 0;
    return k;
}
int bbf__nt_target_classify(const uint16_t *t, size_t n, int relative, size_t *path_off) {
    const uint16_t *r;
    size_t rn, k;
    if (path_off) *path_off = 0;
    if (!t || n == 0) return BBF__NT_FORBIDDEN;
    for (k = 0; k < n; k++) if (t[k] == 0) return BBF__NT_FORBIDDEN;
    if (relative) {
        if (t[0] == '\\' || t[0] == '/') return BBF__NT_FORBIDDEN;
        for (k = 0; k < n; k++) if (t[k] == ':') return BBF__NT_FORBIDDEN;
        return BBF__NT_RELATIVE;
    }
    if (n < 4 || t[0] != '\\' || t[3] != '\\' || t[2] != '?' || !(t[1] == '?' || t[1] == '\\')) return BBF__NT_FORBIDDEN;
    r = t + 4;
    rn = n - 4;
    if (rn >= 2 && ((r[0] >= 'A' && r[0] <= 'Z') || (r[0] >= 'a' && r[0] <= 'z')) && r[1] == ':' &&
        (rn == 2 || r[2] == '\\')) {
        if (path_off) *path_off = 4;
        return BBF__NT_DRIVE;
    }
    if (bbf__nt_volume_token(r, rn)) {
        if (path_off) *path_off = 4;
        return BBF__NT_VOLUME;
    }
    return BBF__NT_FORBIDDEN;
}

#if defined(_WIN32)
#include <winioctl.h>
typedef char bb_wchar_is_utf16[sizeof(wchar_t) == sizeof(uint16_t) ? 1 : -1];

/* REQ-7 reason for a reparse point that is not a symlink/junction (no handle is opened for these) */
#define BBF__TAG_ONEDRIVE 0x80000021UL
static int reparse_reason(uint32_t tag, DWORD attrs) {
    if ((tag & 0xFFFF0FFFUL) == 0x9000001AUL || tag == BBF__TAG_ONEDRIVE)          /* cloud files (CLOUD, CLOUD_1..F) */
        return (attrs & (FILE_ATTRIBUTE_OFFLINE | 0x00040000UL /* RECALL_ON_OPEN */ | 0x00400000UL /* RECALL_ON_DATA_ACCESS */))
                   ? BBF_PATH_ONLINE_ONLY : BBF_PATH_CLOUD_PROVIDER;
    return BBF_PATH_UNSUPPORTED_LINK;
}
/* REQ-7 reason for a refused link target (lexical, case-insensitive; the target is never opened) */
static int target_reason(const wchar_t *t) {
    wchar_t lo[24];
    size_t i;
    for (i = 0; i < 23 && t[i]; i++) lo[i] = (t[i] >= L'A' && t[i] <= L'Z') ? (wchar_t)(t[i] + 32) : t[i];
    lo[i] = 0;
    if (!wcsncmp(lo, L"\\??\\unc\\", 8) || !wcsncmp(lo, L"\\\\?\\unc\\", 8) ||
        (lo[0] == L'\\' && lo[1] == L'\\' && lo[2] != L'?' && lo[2] != L'.') || (lo[0] == L'/' && lo[1] == L'/'))
        return BBF_PATH_NETWORK;
    if (wcsstr(lo, L"device\\") || wcsstr(lo, L"globalroot") || wcsstr(lo, L"global??") || wcsstr(lo, L"pipe\\") ||
        !wcsncmp(lo, L"\\\\.\\", 4))
        return BBF_PATH_DEVICE;
    return BBF_PATH_UNSUPPORTED_LINK;
}
static int drive_is_remote_w(const wchar_t *full) {
    wchar_t root[4], target[1024];
    if (!((full[0] >= L'A' && full[0] <= L'Z') || (full[0] >= L'a' && full[0] <= L'z')) || full[1] != L':') return BBF_PATH_INVALID;
    root[0] = full[0]; root[1] = L':'; root[2] = L'\\'; root[3] = 0;
    switch (GetDriveTypeW(root)) {
    case DRIVE_REMOTE: return BBF_PATH_NETWORK;
    case DRIVE_NO_ROOT_DIR: return BBF_PATH_INVALID;
    case DRIVE_UNKNOWN: return BBF_PATH_UNKNOWN_OR_UNSAFE;
    default: break;
    }
    root[2] = 0;                                               /* "X:" for QueryDosDeviceW (SUBST targets) */
    if (QueryDosDeviceW(root, target, 1024)) {
        if (!wcsncmp(target, L"\\??\\UNC\\", 8) || !wcsncmp(target, L"\\Device\\LanmanRedirector", 24) ||
            !wcsncmp(target, L"\\Device\\Mup", 11))
            return BBF_PATH_NETWORK;
    }
    return 0;
}

/* Reads and parses the reparse data of the existing object `p` without following it. The raw buffer is local to this
 * function; on BBF__REPARSE_OK the caller owns *target (free()). */
static int read_reparse(const wchar_t *p, uint32_t *tag, uint32_t *flags, wchar_t **target) {
    static const DWORD cap = MAXIMUM_REPARSE_DATA_BUFFER_SIZE;
    unsigned char *rb;
    DWORD got = 0;
    BOOL ok;
    size_t tl = 0;
    uint16_t *t = NULL;
    int rc;
    HANDLE h = CreateFileW(p, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                           FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
    *target = NULL;
    *tag = *flags = 0;
    if (h == INVALID_HANDLE_VALUE) return BBF__REPARSE_MALFORMED;
    rb = (unsigned char *)malloc(cap);
    if (!rb) { CloseHandle(h); return BBF__REPARSE_NOMEM; }
    ok = DeviceIoControl(h, FSCTL_GET_REPARSE_POINT, NULL, 0, rb, cap, &got, NULL);
    CloseHandle(h);
    rc = ok ? bbf__reparse_parse(rb, (size_t)got, tag, flags, &t, &tl) : BBF__REPARSE_MALFORMED;
    free(rb);                                                  /* nothing below refers to rb */
    *target = (wchar_t *)t;
    return rc;
}

/* "." / ".." / empty components in a volume-GUID remainder are refused: \\?\ paths are not normalised by Win32, so a
 * lexical step there would be interpreted differently by the walk and by the OS (ambiguous -> fail closed) */
static int volume_rest_ambiguous(const wchar_t *p) {
    while (*p) {
        const wchar_t *c;
        size_t l;
        if (*p != L'\\') return 1;
        c = ++p;
        while (*p && *p != L'\\') p++;
        l = (size_t)(p - c);
        if (l == 0 && *p) return 1;                            /* "\\" */
        if ((l == 1 && c[0] == L'.') || (l == 2 && c[0] == L'.' && c[1] == L'.')) return 1;
        { size_t q; for (q = 0; q < l; q++) if (c[q] == L'/' || c[q] == L':') return 1; }
    }
    return 0;
}

/* returns BBF_OK or BBF_E_FORBIDDEN; `full` is an absolute drive path ("X:\...", from GetFullPathNameW) or, after a
 * link to a volume GUID, "\\?\Volume{GUID}\..." (validated by bbf__nt_volume_token, never normalised) */
static int local_walk_w(const wchar_t *full, int depth, int *why, bbf_error *err) {
    size_t n = wcslen(full), i, root;
    static const size_t cap = 32768;
    if (depth > BBF_LINK_DEPTH) return (*why = BBF_PATH_UNSUPPORTED_LINK, bbf_err(err, BBF_E_FORBIDDEN, "fs", "too many links (loop?)"));
    if (n >= 4 && full[0] == L'\\' && full[1] == L'\\' && full[2] == L'?' && full[3] == L'\\') {
        size_t vt = bbf__nt_volume_token((const uint16_t *)full + 4, n - 4);
        wchar_t vroot[64];
        UINT dt;
        if (!vt || vt + 4 + 2 > 64) return (*why = BBF_PATH_DEVICE, bbf_err(err, BBF_E_FORBIDDEN, "fs", "unsupported NT namespace path"));
        memcpy(vroot, full, (4 + vt) * sizeof(wchar_t));
        vroot[4 + vt] = L'\\';
        vroot[4 + vt + 1] = 0;
        dt = GetDriveTypeW(vroot);
        if (dt == DRIVE_REMOTE || dt == DRIVE_UNKNOWN || dt == DRIVE_NO_ROOT_DIR)
            return (*why = dt == DRIVE_REMOTE ? BBF_PATH_NETWORK : BBF_PATH_UNKNOWN_OR_UNSAFE, bbf_err(err, BBF_E_FORBIDDEN, "fs", "volume is remote or unknown"));
        if (volume_rest_ambiguous(full + 4 + vt)) return (*why = BBF_PATH_INVALID, bbf_err(err, BBF_E_FORBIDDEN, "fs", "ambiguous volume path"));
        root = 4 + vt + 1;                                     /* index after "\\?\Volume{..}\" */
        if (root > n) root = n;
    } else {
        if (n < 3 || full[0] == L'\\' || full[0] == L'/') return (*why = (full[0] == L'\\' && full[1] == L'\\' && (full[2] == L'?' || full[2] == L'.')) ? BBF_PATH_DEVICE : BBF_PATH_NETWORK, bbf_err(err, BBF_E_FORBIDDEN, "fs", "UNC or device path"));
        { int dr = drive_is_remote_w(full); if (dr) return (*why = dr, bbf_err(err, BBF_E_FORBIDDEN, "fs", "path is on a remote, mapped or unknown drive")); }
        if (full[2] != L'\\' && full[2] != L'/') return (*why = BBF_PATH_INVALID, bbf_err(err, BBF_E_FORBIDDEN, "fs", "drive path is not absolute"));
        root = 3;
    }
    for (i = root; i <= n; i++) {
        wchar_t *prefix;
        DWORD attr, gle;
        if (i < n && full[i] != L'\\' && full[i] != L'/') continue;
        if (i == root) continue;                                /* the root itself was classified above */
        prefix = (wchar_t *)malloc(sizeof(wchar_t) * (i + 1));
        if (!prefix) return bbf_err(err, BBF_E_INTERNAL, "fs", "out of memory");
        memcpy(prefix, full, sizeof(wchar_t) * i);
        prefix[i] = 0;
        {
            wchar_t *lp = lp_prefix_w(prefix);           /* CR-C-05: inspect long components too (never skipped) */
            attr = GetFileAttributesW(lp ? lp : prefix);
            gle = attr == INVALID_FILE_ATTRIBUTES ? GetLastError() : 0;
            free(lp);
        }
        if (attr == INVALID_FILE_ATTRIBUTES) {
            DWORD e = gle;
            free(prefix);
            if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) return BBF_OK;   /* rest does not exist yet */
            return (*why = BBF_PATH_UNKNOWN_OR_UNSAFE, bbf_err(err, BBF_E_FORBIDDEN, "fs", "path component cannot be inspected (%lu)", (unsigned long)e));
        }
        if (attr & FILE_ATTRIBUTE_REPARSE_POINT) {
            uint32_t tag = 0, flags = 0;
            {   /* REQ-7 / F-22: read the tag from the directory entry (no handle on the object, so a cloud placeholder
                 * is never opened, recalled or hydrated); only symlinks and junctions are opened for their target */
                WIN32_FIND_DATAW fd;
                wchar_t *lp = lp_prefix_w(prefix);
                HANDLE fh = FindFirstFileExW(lp ? lp : prefix, FindExInfoBasic, &fd, FindExSearchNameMatch, NULL, 0);
                free(lp);
                if (fh == INVALID_HANDLE_VALUE) {
                    free(prefix);
                    return (*why = BBF_PATH_UNKNOWN_OR_UNSAFE, bbf_err(err, BBF_E_FORBIDDEN, "fs", "reparse point cannot be inspected"));
                }
                FindClose(fh);
                if (fd.dwReserved0 != BBF__REPARSE_TAG_SYMLINK && fd.dwReserved0 != BBF__REPARSE_TAG_MOUNT_POINT) {
                    free(prefix);
                    *why = reparse_reason((uint32_t)fd.dwReserved0, attr);
                    return bbf_err(err, BBF_E_FORBIDDEN, "fs", "unsupported reparse point (tag 0x%08lx%s): refused",
                                   (unsigned long)fd.dwReserved0, *why == BBF_PATH_ONLINE_ONLY ? ", online-only cloud file" :
                                   *why == BBF_PATH_CLOUD_PROVIDER ? ", cloud-provider file" : "");
                }
            }
            wchar_t *tgt = NULL, *next = NULL;
            size_t rest_len = n - i, off = 0;
            int res, kind;
            {
                wchar_t *lp = lp_prefix_w(prefix);
                res = read_reparse(lp ? lp : prefix, &tag, &flags, &tgt);
                free(lp);
            }
            if (res == BBF__REPARSE_UNSUPPORTED) {
                free(prefix);
                return (*why = reparse_reason(tag, 0), bbf_err(err, BBF_E_FORBIDDEN, "fs", "unsupported reparse point (tag 0x%08lx): refused", (unsigned long)tag));
            }
            if (res == BBF__REPARSE_NOMEM) { free(prefix); return bbf_err(err, BBF_E_INTERNAL, "fs", "out of memory"); }
            if (res != BBF__REPARSE_OK) { free(prefix); return (*why = BBF_PATH_UNKNOWN_OR_UNSAFE, bbf_err(err, BBF_E_FORBIDDEN, "fs", "reparse point cannot be inspected")); }
            kind = bbf__nt_target_classify((const uint16_t *)tgt, wcslen(tgt),
                                           tag == BBF__REPARSE_TAG_SYMLINK && (flags & 1u), &off);
            if (kind == BBF__NT_FORBIDDEN) {
                *why = target_reason(tgt);
                free(tgt); free(prefix);
                return bbf_err(err, BBF_E_FORBIDDEN, "fs",
                               "link target is not a local drive or volume path (network share, device or unsupported namespace)");
            }
            if (kind == BBF__NT_RELATIVE) {                          /* parent dir of the link + target + rest */
                size_t pl = i;
                while (pl > 0 && prefix[pl - 1] != L'\\' && prefix[pl - 1] != L'/') pl--;
                next = (wchar_t *)malloc(sizeof(wchar_t) * (pl + wcslen(tgt) + rest_len + 2));
                if (next) {
                    memcpy(next, prefix, pl * sizeof(wchar_t));
                    wcscpy(next + pl, tgt);
                    wcscat(next, full + i);
                }
            } else if (kind == BBF__NT_DRIVE) {                      /* "X:\..." after the namespace prefix */
                next = (wchar_t *)malloc(sizeof(wchar_t) * (wcslen(tgt + off) + rest_len + 3));
                if (next) {
                    wcscpy(next, tgt + off);
                    if (next[2] == 0) { next[2] = L'\\'; next[3] = 0; }  /* "X:" -> "X:\" (never drive-relative) */
                    wcscat(next, full + i);
                }
            } else {                                                 /* BBF__NT_VOLUME: "\\?\Volume{..}..." + rest */
                next = (wchar_t *)malloc(sizeof(wchar_t) * (4 + wcslen(tgt + off) + rest_len + 2));
                if (next) {
                    size_t tl = wcslen(tgt + off);
                    wcscpy(next, L"\\\\?\\");
                    wcscat(next, tgt + off);
                    if (tl && tgt[off + tl - 1] == L'\\' && full[i] == L'\\') next[4 + tl - 1] = 0;   /* "Volume{..}\" + "\x" */
                    wcscat(next, full + i);
                }
                free(tgt); free(prefix);
                if (!next) return bbf_err(err, BBF_E_INTERNAL, "fs", "out of memory");
                res = local_walk_w(next, depth + 1, why, err);          /* \\?\ paths are walked verbatim, not normalised */
                free(next);
                return res;
            }
            free(tgt); free(prefix);
            if (!next) return bbf_err(err, BBF_E_INTERNAL, "fs", "out of memory");
            {
                wchar_t *resolved = (wchar_t *)malloc(sizeof(wchar_t) * cap);
                DWORD rn = resolved ? GetFullPathNameW(next, (DWORD)cap, resolved, NULL) : 0;
                free(next);
                if (rn == 0 || rn >= cap) { free(resolved); return (*why = BBF_PATH_UNSUPPORTED_LINK, bbf_err(err, BBF_E_FORBIDDEN, "fs", "link target cannot be resolved")); }
                res = local_walk_w(resolved, depth + 1, why, err);
                free(resolved);
                return res;
            }
        }
        free(prefix);
    }
    return BBF_OK;
}
#else
#include <sys/stat.h>
static int local_walk_posix(const char *path, int depth, int *why, bbf_error *err) {
    size_t n = strlen(path), i;
    char *prefix;
    if (depth > BBF_LINK_DEPTH) return (*why = BBF_PATH_UNSUPPORTED_LINK, bbf_err(err, BBF_E_FORBIDDEN, "fs", "too many links (loop?)"));
    prefix = (char *)malloc(n + 1);
    if (!prefix) return bbf_err(err, BBF_E_INTERNAL, "fs", "out of memory");
    for (i = 1; i <= n; i++) {
        struct stat st;
        if (i < n && path[i] != '/') continue;
        memcpy(prefix, path, i);
        prefix[i] = 0;
        if (lstat(prefix, &st) != 0) {
            int e = errno;
            free(prefix);
            if (e == ENOENT || e == ENOTDIR) return BBF_OK;
            return (*why = BBF_PATH_UNKNOWN_OR_UNSAFE, bbf_err(err, BBF_E_FORBIDDEN, "fs", "path component cannot be inspected"));
        }
        if (S_ISLNK(st.st_mode)) {
            char tgt[4096], *next;
            ssize_t l = readlink(prefix, tgt, sizeof tgt - 1);
            size_t pl = i, need;
            int res;
            if (l <= 0) { free(prefix); return (*why = BBF_PATH_UNKNOWN_OR_UNSAFE, bbf_err(err, BBF_E_FORBIDDEN, "fs", "link cannot be read")); }
            tgt[l] = 0;
            if (tgt[0] == '/' && tgt[1] == '/') { free(prefix); return (*why = BBF_PATH_NETWORK, bbf_err(err, BBF_E_FORBIDDEN, "fs", "link targets a network path")); }
            while (pl > 0 && prefix[pl - 1] != '/') pl--;
            need = (tgt[0] == '/' ? 0 : pl) + (size_t)l + (n - i) + 1;
            next = (char *)malloc(need);
            if (!next) { free(prefix); return bbf_err(err, BBF_E_INTERNAL, "fs", "out of memory"); }
            if (tgt[0] == '/') snprintf(next, need, "%s%s", tgt, path + i);
            else snprintf(next, need, "%.*s%s%s", (int)pl, prefix, tgt, path + i);
            free(prefix);
            res = local_walk_posix(next, depth + 1, why, err);
            free(next);
            return res;
        }
    }
    free(prefix);
    return BBF_OK;
}
#endif

static int lexical_unc_reason(const char *p) {
    return (p[2] == '?' || p[2] == '.') && (p[3] == '\\' || p[3] == '/') ? BBF_PATH_DEVICE : BBF_PATH_NETWORK;
}

int bbf_path_check_local(const char *path, int *reason, bbf_error *err) {
    int r, why = BBF_PATH_UNKNOWN_OR_UNSAFE, dummy;
    if (!reason) reason = &dummy;
    *reason = BBF_PATH_INVALID;
    if (!path || !*path) return bbf_err(err, BBF_E_ARG, "fs", "no path");
    if ((path[0] == '\\' || path[0] == '/') && (path[1] == '\\' || path[1] == '/')) {
        *reason = lexical_unc_reason(path);
        return bbf_err(err, BBF_E_FORBIDDEN, "fs", "UNC, device and network-share paths are refused");
    }
    if (path[0] == '\\' && path[1] == '?' && path[2] == '?' && path[3] == '\\') {
        *reason = BBF_PATH_DEVICE;
        return bbf_err(err, BBF_E_FORBIDDEN, "fs", "NT namespace paths are refused");
    }
#if defined(_WIN32)
    {
        static const DWORD cap = 32768;
        wchar_t *w = wide_raw(path), *full;   /* the walk works on the normalised drive form, never on \\?\ */
        DWORD n;
        if (!w) return bbf_err(err, BBF_E_ARG, "fs", "path is not valid UTF-8");
        full = (wchar_t *)malloc(sizeof(wchar_t) * cap);
        n = full ? GetFullPathNameW(w, cap, full, NULL) : 0;
        free(w);
        if (n == 0 || n >= cap) { free(full); return bbf_err(err, BBF_E_FORBIDDEN, "fs", "path cannot be resolved"); }
        r = local_walk_w(full, 0, &why, err);
        free(full);
    }
#else
    if (path[0] == '/') r = local_walk_posix(path, 0, &why, err);
    else {
        char cwd[4096], *abs;
        size_t need;
        if (!getcwd(cwd, sizeof cwd)) { *reason = BBF_PATH_UNKNOWN_OR_UNSAFE; return bbf_err(err, BBF_E_FORBIDDEN, "fs", "current directory cannot be resolved"); }
        need = strlen(cwd) + strlen(path) + 2;
        abs = (char *)malloc(need);
        if (!abs) { *reason = BBF_PATH_UNKNOWN_OR_UNSAFE; return bbf_err(err, BBF_E_INTERNAL, "fs", "out of memory"); }
        snprintf(abs, need, "%s/%s", cwd, path);
        r = local_walk_posix(abs, 0, &why, err);
        free(abs);
    }
#endif
    if (r == BBF_OK) { *reason = BBF_PATH_LOCAL; bbf_err_clear(err); }
    else *reason = r == BBF_E_FORBIDDEN ? why : BBF_PATH_UNKNOWN_OR_UNSAFE;
    return r;
}

int bbf_path_is_local(const char *path, bbf_error *err) { return bbf_path_check_local(path, NULL, err); }

const char *bbf_path_reason_name(int reason) {
    static const char *n[] = { "LOCAL", "ONLINE_ONLY", "NETWORK", "DEVICE", "UNSUPPORTED_LINK", "INVALID_PATH",
                               "UNKNOWN_OR_UNSAFE", "CLOUD_PROVIDER" };
    return (reason >= 0 && reason <= BBF_PATH_CLOUD_PROVIDER) ? n[reason] : "UNKNOWN_OR_UNSAFE";
}

/* ------------------------------------------------------------------ basic operations */
int bbf_exists(const char *path) {
    if (!path || !*path) return 0;
#if defined(_WIN32)
    {
        wchar_t *w = wide(path);
        DWORD a;
        if (!w) return 0;
        a = GetFileAttributesW(w);
        free(w);
        return a != INVALID_FILE_ATTRIBUTES;
    }
#else
    {
        struct stat st;
        return lstat(path, &st) == 0;
    }
#endif
}

static int is_dir(const char *path) {
#if defined(_WIN32)
    wchar_t *w = wide(path);
    DWORD a;
    if (!w) return 0;
    a = GetFileAttributesW(w);
    free(w);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
#else
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

static int mkdir_one(const char *path) {
#if defined(_WIN32)
    wchar_t *w = wide(path);
    int r;
    if (!w) return BBF_E_FORMAT;
    r = CreateDirectoryW(w, NULL) ? BBF_OK : (GetLastError() == ERROR_ALREADY_EXISTS ? BBF_OK : map_win_err(GetLastError()));
    free(w);
    return r;
#else
    return (mkdir(path, 0700) == 0 || errno == EEXIST) ? BBF_OK : map_errno(errno);
#endif
}

int bbf_mkdirs(const char *path) {
    char *buf;
    size_t i, n;
    int r = BBF_OK;
    if (!path || !*path) return BBF_E_ARG;
    n = strlen(path);
    if (n > 32767 * 3) return BBF_E_ARG;
    buf = (char *)malloc(n + 1);                         /* CR-C-05: no fixed 1 KiB limit */
    if (!buf) return BBF_E_INTERNAL;
    memcpy(buf, path, n + 1);
    for (i = 1; i < n && r == BBF_OK; i++) {
        if (buf[i] == '/' || buf[i] == '\\') {
            char c = buf[i];
            if (i == 2 && buf[1] == ':') continue;            /* "C:\" */
            if (i == 1 && (buf[0] == '/' || buf[0] == '\\')) continue;
            buf[i] = 0;
            if (!is_dir(buf)) r = mkdir_one(buf);
            buf[i] = c;
        }
    }
    if (r == BBF_OK && !is_dir(buf)) {
        r = mkdir_one(buf);
        if (r == BBF_OK && !is_dir(buf)) r = BBF_E_IO;
    }
    free(buf);
    return r;
}

int bbf_remove(const char *path) {
    if (!path || !*path) return BBF_E_ARG;
#if defined(_WIN32)
    {
        wchar_t *w = wide(path);
        int r;
        if (!w) return BBF_E_FORMAT;
        r = DeleteFileW(w) ? BBF_OK : map_win_err(GetLastError());
        free(w);
        return r;
    }
#else
    return unlink(path) == 0 ? BBF_OK : map_errno(errno);
#endif
}

int bbf_rename(const char *src, const char *dst) {
    if (!src || !dst) return BBF_E_ARG;
#if defined(_WIN32)
    {
        wchar_t *a = wide(src), *b = wide(dst);
        int r;
        if (!a || !b) { free(a); free(b); return BBF_E_FORMAT; }
        r = MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ? BBF_OK : map_win_err(GetLastError());
        free(a); free(b);
        return r;
    }
#else
    return rename(src, dst) == 0 ? BBF_OK : map_errno(errno);
#endif
}

/* v1.4 additive (PH03 A03 R4): rename that never replaces an existing destination (BBF_E_CONFLICT), durable on Windows
 * (MOVEFILE_WRITE_THROUGH); POSIX: link + unlink (EEXIST -> CONFLICT), parent directories fsync'd */
int bbf_rename_noreplace(const char *src, const char *dst) {
    if (!src || !dst) return BBF_E_ARG;
#if defined(_WIN32)
    {
        wchar_t *a = wide(src), *b = wide(dst);
        int r;
        if (!a || !b) { free(a); free(b); return BBF_E_FORMAT; }
        if (MoveFileExW(a, b, MOVEFILE_WRITE_THROUGH)) r = BBF_OK;
        else { DWORD e = GetLastError(); r = (e == ERROR_ALREADY_EXISTS || e == ERROR_FILE_EXISTS) ? BBF_E_CONFLICT : map_win_err(e); }
        free(a); free(b);
        return r;
    }
#else
    {
        int r;
        if (link(src, dst) != 0) return errno == EEXIST ? BBF_E_CONFLICT : map_errno(errno);
        r = unlink(src) == 0 ? BBF_OK : map_errno(errno);
        {
            char d[4096];
            const char *ps[2];
            int i;
            ps[0] = src; ps[1] = dst;
            for (i = 0; i < 2; i++) {
                const char *sl = strrchr(ps[i], '/');
                size_t n = sl ? (size_t)(sl - ps[i]) : 0;
                if (!n || n >= sizeof d) continue;
                memcpy(d, ps[i], n);
                d[n] = 0;
                {
                    int fd = open(d, O_RDONLY);
                    if (fd >= 0) { fsync(fd); close(fd); }
                }
            }
        }
        return r;
    }
#endif
}

/* recursive delete that never follows symlinks / junctions / reparse points (removes the link itself) */
int bbf_rmtree(const char *path) {
    if (!path || !*path) return BBF_E_ARG;
    if (!bbf_exists(path)) return BBF_OK;
#if defined(_WIN32)
    {
        wchar_t *w = wide(path);
        DWORD a;
        int r = BBF_OK;
        if (!w) return BBF_E_FORMAT;
        a = GetFileAttributesW(w);
        if ((a & FILE_ATTRIBUTE_DIRECTORY) && !(a & FILE_ATTRIBUTE_REPARSE_POINT)) {
            WIN32_FIND_DATAW fd;
            size_t n = wcslen(w);
            wchar_t *pat = (wchar_t *)malloc(sizeof(wchar_t) * (n + 3));
            HANDLE h;
            if (!pat) { free(w); return BBF_E_INTERNAL; }
            memcpy(pat, w, n * sizeof(wchar_t));
            pat[n] = L'\\'; pat[n + 1] = L'*'; pat[n + 2] = 0;
            h = FindFirstFileW(pat, &fd);
            free(pat);
            if (h != INVALID_HANDLE_VALUE) {
                do {
                    char name[1100], *child;
                    size_t cn;
                    if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
                    if (narrow(fd.cFileName, name, sizeof name) != BBF_OK) { r = BBF_E_FORMAT; continue; }
                    cn = strlen(path) + strlen(name) + 2;
                    if ((child = (char *)malloc(cn)) == NULL) { r = BBF_E_INTERNAL; continue; }
                    if (bbf_path_join(child, cn, path, name) != BBF_OK) r = BBF_E_ARG;
                    else if (bbf_rmtree(child) != BBF_OK) r = BBF_E_IO;
                    free(child);
                } while (FindNextFileW(h, &fd));
                FindClose(h);
            }
            if (!RemoveDirectoryW(w) && r == BBF_OK) r = map_win_err(GetLastError());
        } else if (a & FILE_ATTRIBUTE_DIRECTORY) {
            if (!RemoveDirectoryW(w)) r = map_win_err(GetLastError());   /* junction: remove the link only */
        } else {
            SetFileAttributesW(w, FILE_ATTRIBUTE_NORMAL);
            if (!DeleteFileW(w)) r = map_win_err(GetLastError());
        }
        free(w);
        return r;
    }
#else
    {
        struct stat st;
        int r = BBF_OK;
        if (lstat(path, &st) != 0) return map_errno(errno);
        if (S_ISDIR(st.st_mode)) {
            DIR *d = opendir(path);
            struct dirent *e;
            if (d) {
                while ((e = readdir(d)) != NULL) {
                    char *child;
                    size_t cn;
                    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
                    cn = strlen(path) + strlen(e->d_name) + 2;
                    if ((child = (char *)malloc(cn)) == NULL) { r = BBF_E_INTERNAL; continue; }
                    if (bbf_path_join(child, cn, path, e->d_name) != BBF_OK) r = BBF_E_ARG;
                    else if (bbf_rmtree(child) != BBF_OK) r = BBF_E_IO;
                    free(child);
                }
                closedir(d);
            }
            if (rmdir(path) != 0 && r == BBF_OK) r = map_errno(errno);
        } else if (unlink(path) != 0) r = map_errno(errno);
        return r;
    }
#endif
}

/* chunked shared read: the common reader of bbf_read_file and bbf_sha256_file (CR-C-05: long paths, sharing violation
 * -> BBF_E_BUSY, not found -> BBF_E_NOT_FOUND). Directories are refused (BBF_E_IO).
 * Sharing (F-37, v1.3.0): FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE. Delete sharing lets
 * bbf_write_file_atomic's rename replace the file while a reader holds it open (before, the rename failed with
 * BBF_E_BUSY for the reader's lifetime). The reader keeps reading the object it opened, so it sees the complete old
 * content or, if it opens after the rename, the complete new content, never a mix. Path and security guarantees are
 * unchanged: the open itself is identical (same path conversion, OPEN_EXISTING, FILE_TYPE_DISK check); no check after
 * the open depends on the name, and the bytes returned are those of the object opened. Like before, nothing pins the
 * name after the handle is closed, so callers that verify then use a file (D's native entry) must keep re-verifying. */
int bbf__read_chunks(const char *path, int (*fn)(void *user, const void *data, size_t n), void *user) {
    static const size_t chunk = 65536;
    unsigned char *buf;
    int r = BBF_OK;
    if (!path || !*path || !fn) return BBF_E_ARG;
    buf = (unsigned char *)malloc(chunk);
    if (!buf) return BBF_E_INTERNAL;
#if defined(_WIN32)
    {
        wchar_t *w = wide(path);
        HANDLE h;
        if (!w) { free(buf); return BBF_E_FORMAT; }
        h = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                        FILE_FLAG_SEQUENTIAL_SCAN, NULL);
        if (h == INVALID_HANDLE_VALUE) { r = map_win_err(GetLastError()); free(w); free(buf); return r; }
        free(w);
        if (GetFileType(h) != FILE_TYPE_DISK) { CloseHandle(h); free(buf); return BBF_E_IO; }
        for (;;) {
            DWORD got = 0;
            if (!ReadFile(h, buf, (DWORD)chunk, &got, NULL)) { r = map_win_err(GetLastError()); break; }
            if (got == 0) break;
            if ((r = fn(user, buf, got)) != BBF_OK) break;
        }
        CloseHandle(h);
    }
#else
    {
        int fd = open(path, O_RDONLY | O_CLOEXEC);
        struct stat st;
        if (fd < 0) { r = map_errno(errno); free(buf); return r; }
        if (fstat(fd, &st) != 0 || S_ISDIR(st.st_mode)) { close(fd); free(buf); return BBF_E_IO; }
        for (;;) {
            ssize_t got = read(fd, buf, chunk);
            if (got < 0) { if (errno == EINTR) continue; r = map_errno(errno); break; }
            if (got == 0) break;
            if ((r = fn(user, buf, (size_t)got)) != BBF_OK) break;
        }
        close(fd);
    }
#endif
    free(buf);
    return r;
}

typedef struct rf_acc { char *buf; size_t n, cap; } rf_acc;
static int rf_take(void *u, const void *d, size_t n) {
    rf_acc *a = (rf_acc *)u;
    if (a->n + n + 1 > a->cap) {
        size_t nc = a->cap ? a->cap : 65536 + 1;
        char *nb;
        while (nc < a->n + n + 1) nc *= 2;
        nb = (char *)bbf_alloc(nc);
        if (!nb) return BBF_E_INTERNAL;
        if (a->n) memcpy(nb, a->buf, a->n);
        bbf_free(a->buf);
        a->buf = nb;
        a->cap = nc;
    }
    memcpy(a->buf + a->n, d, n);
    a->n += n;
    return BBF_OK;
}

int bbf_read_file(const char *path, char **data, size_t *len) {
    rf_acc a;
    int r;
    if (data) *data = NULL;
    if (len) *len = 0;
    if (!path || !data) return BBF_E_ARG;
    memset(&a, 0, sizeof a);
    r = bbf__read_chunks(path, rf_take, &a);
    if (r != BBF_OK) { bbf_free(a.buf); return r; }
    if (!a.buf && (a.buf = (char *)bbf_alloc(1)) == NULL) return BBF_E_INTERNAL;
    a.buf[a.n] = 0;
    *data = a.buf;
    if (len) *len = a.n;
    return BBF_OK;
}

/* F-26 / F-32 / CR-C-05: the temporary file is a NEW, uniquely named regular file (CREATE_NEW / O_CREAT|O_EXCL|
 * O_NOFOLLOW): a pre-placed file, symlink or hard link at a temporary name is never opened or truncated. The rename then
 * replaces the destination's directory entry (MoveFileExW REPLACE_EXISTING|WRITE_THROUGH / rename), so an existing hard
 * link or symlink at `path` is replaced, never written through. */
#if defined(_WIN32)
/* F-37 (v1.3.0): replace `dst` with the file open on `h` (opened with DELETE access) using POSIX rename semantics
 * (SetFileInformationByHandle FileRenameInfoEx, FILE_RENAME_FLAG_REPLACE_IF_EXISTS | FILE_RENAME_FLAG_POSIX_SEMANTICS,
 * Windows 10 1607+ on NTFS/ReFS). Legacy MoveFileExW refuses to replace a destination that any process holds open, even
 * with delete sharing (measured: run 48151475732, BBF_E_BUSY); POSIX semantics replace the directory entry while such
 * handles stay valid and keep reading the old object. Renaming through the handle also means the object renamed is
 * exactly the temporary this call created (no second open by name). Returns BBF_OK, a mapped status, or 1 when the
 * volume/OS does not support the operation (the caller then falls back to MoveFileExW, the v1.2.0 behaviour). The
 * destination name is resolved like Win32 (GetFullPathNameW) and passed in "\\?\X:\..." form; rooted forms (UNC,
 * device, NT) are not handled here (1: fallback, where the existing rules apply). */
typedef struct bbf__rename_info_ex { DWORD flags; HANDLE root; DWORD name_bytes; WCHAR name[1]; } bbf__rename_info_ex;
static int rename_by_handle_posix(HANDLE h, const char *dst) {
    wchar_t *w = wide_raw(dst), *full;
    DWORD need, got, e;
    size_t n, bytes;
    bbf__rename_info_ex *ri;
    BOOL ok;
    if (!w) return BBF_E_FORMAT;
    if (w[0] == L'\\' || w[0] == L'/') { free(w); return 1; }
    need = GetFullPathNameW(w, 0, NULL, NULL);
    if (need == 0 || need > 32767) { free(w); return 1; }
    full = (wchar_t *)malloc(sizeof(wchar_t) * (need + 5));
    if (!full) { free(w); return BBF_E_INTERNAL; }
    wcscpy(full, L"\\\\?\\");
    got = GetFullPathNameW(w, need + 1, full + 4, NULL);
    free(w);
    if (got == 0 || got > need || !(((full[4] | 0x20) >= L'a' && (full[4] | 0x20) <= L'z') && full[5] == L':' && full[6] == L'\\')) {
        free(full);
        return 1;
    }
    n = wcslen(full);
    bytes = offsetof(bbf__rename_info_ex, name) + (n + 1) * sizeof(WCHAR);
    ri = (bbf__rename_info_ex *)calloc(1, bytes);
    if (!ri) { free(full); return BBF_E_INTERNAL; }
    ri->flags = 0x1 /* FILE_RENAME_FLAG_REPLACE_IF_EXISTS */ | 0x2 /* FILE_RENAME_FLAG_POSIX_SEMANTICS */;
    ri->root = NULL;
    ri->name_bytes = (DWORD)(n * sizeof(WCHAR));
    memcpy((char *)ri + offsetof(bbf__rename_info_ex, name), full, (n + 1) * sizeof(WCHAR));   /* variable-length tail */
    free(full);
    ok = SetFileInformationByHandle(h, (FILE_INFO_BY_HANDLE_CLASS)22 /* FileRenameInfoEx */, ri, (DWORD)bytes);
    e = ok ? 0 : GetLastError();
    free(ri);
    if (ok) return BBF_OK;
    if (e == ERROR_INVALID_PARAMETER || e == ERROR_NOT_SUPPORTED || e == ERROR_INVALID_FUNCTION || e == ERROR_CALL_NOT_IMPLEMENTED)
        return 1;
    return map_win_err(e);
}
#endif

int bbf_write_file_atomic(const char *path, const void *data, size_t len) {
    static volatile long seq;
    char *tmp;
    size_t tn;
    int r, attempt;
    if (!path || !*path || (!data && len)) return BBF_E_ARG;
    if ((r = fault_for(path)) != BBF_OK) return r;
    tn = strlen(path) + 48;
    if ((tmp = (char *)malloc(tn)) == NULL) return BBF_E_INTERNAL;
    for (attempt = 0; attempt < 16; attempt++) {
        unsigned long pid, n;
#if defined(_WIN32)
        pid = (unsigned long)GetCurrentProcessId();
        n = (unsigned long)InterlockedIncrement((volatile LONG *)&seq);
#else
        pid = (unsigned long)getpid();
        n = (unsigned long)__atomic_add_fetch(&seq, 1, __ATOMIC_SEQ_CST);
#endif
        snprintf(tmp, tn, "%s.%lx-%lx.tmp", path, pid, n);
#if defined(_WIN32)
        {
            wchar_t *w = wide(tmp);
            HANDLE h;
            DWORD wr = 0, e;
            if (!w) { free(tmp); return BBF_E_FORMAT; }
            h = CreateFileW(w, GENERIC_WRITE | DELETE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
            if (h == INVALID_HANDLE_VALUE) {
                e = GetLastError();
                free(w);
                if (e == ERROR_FILE_EXISTS || e == ERROR_ALREADY_EXISTS) continue;   /* never reuse a name */
                free(tmp);
                return map_win_err(e);
            }
            r = BBF_OK;
            {
                const char *p = (const char *)data;
                size_t left = len;
                while (left && r == BBF_OK) {
                    DWORD want = left > 0x40000000u ? 0x40000000u : (DWORD)left;
                    if (!WriteFile(h, p, want, &wr, NULL) || wr == 0) r = map_win_err(GetLastError());
                    else { p += wr; left -= wr; }
                }
            }
            if (r == BBF_OK && !FlushFileBuffers(h)) r = map_win_err(GetLastError());
            if (r != BBF_OK) { CloseHandle(h); DeleteFileW(w); free(w); free(tmp); return r; }
            bbf_crash_point("fs.atomic.before_rename");
            r = rename_by_handle_posix(h, path);              /* F-37: replaces even while readers hold the target */
            CloseHandle(h);
            if (r == 1) r = bbf_rename(tmp, path);           /* unsupported volume/OS: v1.2.0 MoveFileExW path */
            if (r != BBF_OK) DeleteFileW(w);                 /* the temporary is still at its own name */
            free(w);
            free(tmp);
            return r;
        }
#else
        {
            int fd = open(tmp, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
            const char *p = (const char *)data;
            size_t left = len;
            if (fd < 0) {
                if (errno == EEXIST) continue;
                r = map_errno(errno);
                free(tmp);
                return r;
            }
            while (left) {
                ssize_t k = write(fd, p, left);
                if (k < 0) { if (errno == EINTR) continue; r = map_errno(errno); close(fd); unlink(tmp); free(tmp); return r; }
                p += k; left -= (size_t)k;
            }
            if (fsync(fd) != 0) { r = map_errno(errno); close(fd); unlink(tmp); free(tmp); return r; }
            close(fd);
        }
#endif
        bbf_crash_point("fs.atomic.before_rename");
        if ((r = bbf_rename(tmp, path)) != BBF_OK) bbf_remove(tmp);
        free(tmp);
        return r;
    }
    free(tmp);
    return BBF_E_CONFLICT;
}

int bbf_path_join(char *out, size_t cap, const char *a, const char *b) {
    size_t na, nb;
    int sep;
    if (!out || !cap || !a || !b) return BBF_E_ARG;
    na = strlen(a);
    nb = strlen(b);
    sep = na && a[na - 1] != '/' && a[na - 1] != '\\';
    if (na + (size_t)sep + nb + 1 > cap) { out[0] = 0; return BBF_E_ARG; }
    memmove(out, a, na);
#if defined(_WIN32)
    if (sep) out[na++] = '\\';
#else
    if (sep) out[na++] = '/';
#endif
    memcpy(out + na, b, nb + 1);
    return BBF_OK;
}

int bbf_disk_free_bytes(const char *path, uint64_t *free_bytes) {
    if (free_bytes) *free_bytes = 0;
    if (!path || !free_bytes) return BBF_E_ARG;
#if defined(_WIN32)
    {
        wchar_t *w = wide(path);
        ULARGE_INTEGER avail;
        int r;
        if (!w) return BBF_E_FORMAT;
        r = GetDiskFreeSpaceExW(w, &avail, NULL, NULL) ? BBF_OK : map_win_err(GetLastError());
        free(w);
        if (r == BBF_OK) *free_bytes = avail.QuadPart;
        return r;
    }
#else
    {
        struct statvfs s;
        if (statvfs(path, &s) != 0) return map_errno(errno);
        *free_bytes = (uint64_t)s.f_bavail * (uint64_t)s.f_frsize;
        return BBF_OK;
    }
#endif
}

/* removes regular files older than max_age_s directly under temp_root and in its subdirectories (not following
 * links); directories left empty are removed. Returns count removed. */
static int temp_walk(const char *dir, int64_t cutoff_s, int *count) {
#if defined(_WIN32)
    wchar_t *w = wide(dir);
    WIN32_FIND_DATAW fd;
    HANDLE h;
    size_t n;
    wchar_t *pat;
    if (!w) return BBF_E_FORMAT;
    n = wcslen(w);
    pat = (wchar_t *)malloc(sizeof(wchar_t) * (n + 3));
    if (!pat) { free(w); return BBF_E_INTERNAL; }
    memcpy(pat, w, n * sizeof(wchar_t)); pat[n] = L'\\'; pat[n + 1] = L'*'; pat[n + 2] = 0;
    h = FindFirstFileW(pat, &fd);
    free(pat); free(w);
    if (h == INVALID_HANDLE_VALUE) return BBF_OK;
    do {
        char name[1100], child[4096];
        ULARGE_INTEGER t;
        int64_t mtime_s;
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        if (narrow(fd.cFileName, name, sizeof name) != BBF_OK) continue;
        if (bbf_path_join(child, sizeof child, dir, name) != BBF_OK) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { temp_walk(child, cutoff_s, count); continue; }
        t.LowPart = fd.ftLastWriteTime.dwLowDateTime; t.HighPart = fd.ftLastWriteTime.dwHighDateTime;
        mtime_s = (int64_t)((t.QuadPart - 116444736000000000ULL) / 10000000ULL);
        if (mtime_s < cutoff_s && bbf_remove(child) == BBF_OK) (*count)++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return BBF_OK;
#else
    DIR *d = opendir(dir);
    struct dirent *e;
    if (!d) return BBF_OK;
    while ((e = readdir(d)) != NULL) {
        char child[2048];
        struct stat st;
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (bbf_path_join(child, sizeof child, dir, e->d_name) != BBF_OK) continue;
        if (lstat(child, &st) != 0 || S_ISLNK(st.st_mode)) continue;
        if (S_ISDIR(st.st_mode)) { temp_walk(child, cutoff_s, count); continue; }
        if (S_ISREG(st.st_mode) && (int64_t)st.st_mtime < cutoff_s && unlink(child) == 0) (*count)++;
    }
    closedir(d);
    return BBF_OK;
#endif
}

int bbf_temp_cleanup(const char *temp_root, int64_t max_age_s) {
    int count = 0;
    if (!temp_root || !*temp_root || max_age_s < 0) return BBF_E_ARG;
    if (!is_dir(temp_root)) return BBF_E_NOT_FOUND;
    temp_walk(temp_root, (int64_t)(bbf_unix_ms() / 1000) - max_age_s, &count);
    return count;
}

/* ------------------------------------------------------------------ executable dir and data roots */
const char *bbf_exe_dir(void) {
    static char dir[1024];
    if (dir[0]) return dir;
#if defined(_WIN32)
    {
        wchar_t w[1024];
        DWORD n = GetModuleFileNameW(NULL, w, 1024);
        if (n == 0 || n >= 1024) return "";
        while (n > 0 && w[n - 1] != L'\\' && w[n - 1] != L'/') n--;
        if (n > 0) n--;
        w[n] = 0;
        if (narrow(w, dir, sizeof dir) != BBF_OK) dir[0] = 0;
    }
#else
    {
        ssize_t n = readlink("/proc/self/exe", dir, sizeof dir - 1);
        if (n <= 0) { dir[0] = 0; return dir; }
        dir[n] = 0;
        while (n > 0 && dir[n - 1] != '/') n--;
        if (n > 1) n--;
        dir[n] = 0;
    }
#endif
    return dir;
}

static int paths_init(bbf_paths *p, const char *base, int create, bbf_error *err) {
    static const char *sub[BBF_ROOT_COUNT] = { "", "user", "packages", "shared", "cache", "temp", "logs", "backups" };
    char b[1024];
    int i, r;
    if (!p) return bbf_err(err, BBF_E_ARG, "paths", "NULL paths");
    memset(p, 0, sizeof *p);
    if (base && *base) {
        if (bbf_strlcpy(b, base, sizeof b) >= sizeof b) return bbf_err(err, BBF_E_ARG, "paths", "base path too long");
    } else {
        char flag[1100];
        if (bbf_path_join(flag, sizeof flag, bbf_exe_dir(), "portable.flag") != BBF_OK)
            return bbf_err(err, BBF_E_ARG, "paths", "executable path too long");
        if (bbf_exists(flag)) {
            if (bbf_path_join(b, sizeof b, bbf_exe_dir(), "BlueberryData") != BBF_OK)
                return bbf_err(err, BBF_E_ARG, "paths", "path too long");
            p->portable = 1;
        } else {
#if defined(_WIN32)
            wchar_t *la = _wgetenv(L"LOCALAPPDATA");
            char la8[1024];
            if (!la || narrow(la, la8, sizeof la8) != BBF_OK) return bbf_err(err, BBF_E_IO, "paths", "LOCALAPPDATA not set");
            if (bbf_path_join(b, sizeof b, la8, "Blueberry") != BBF_OK) return bbf_err(err, BBF_E_ARG, "paths", "path too long");
#else
            const char *x = getenv("XDG_DATA_HOME"), *h = getenv("HOME");
            char t[1024];
            if (x && *x) bbf_path_join(b, sizeof b, x, "blueberry");
            else { snprintf(t, sizeof t, "%s/.local/share", h ? h : "/tmp"); bbf_path_join(b, sizeof b, t, "blueberry"); }
#endif
        }
    }
    for (i = 0; i < BBF_ROOT_COUNT; i++) {
        if (i == 0) bbf_strlcpy(p->root[0], b, sizeof p->root[0]);
        else if (bbf_path_join(p->root[i], sizeof p->root[i], b, sub[i]) != BBF_OK)
            return bbf_err(err, BBF_E_ARG, "paths", "path too long");
        if (create && (r = bbf_mkdirs(p->root[i])) != BBF_OK)
            return bbf_err(err, r, "paths", "cannot create %s", p->root[i]);
    }
    bbf_err_clear(err);
    return BBF_OK;
}

int bbf_paths_init(bbf_paths *p, const char *base, bbf_error *err) { return paths_init(p, base, 1, err); }
/* v1.4 additive (CR-D1): the same roots, nothing created (read-only diagnostics) */
int bbf_paths_resolve(bbf_paths *p, const char *base, bbf_error *err) { return paths_init(p, base, 0, err); }

const char *bbf_root(const bbf_paths *p, bbf_root_kind k) {
    if (!p || (int)k < 0 || k >= BBF_ROOT_COUNT) return "";
    return p->root[k];
}
