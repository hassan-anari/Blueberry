/* E-QA network boundary (local-first, no provider calls, no implicit network): bbf_net_url_policy, transport
 * registration, availability hint. Includes G0 finding F-02 regression (UNC / // paths, malformed IPv6 authority).
 * Contract: bbf_platform.h network section (PR #9 policy). */
#include "qa.h"
#include "bbf/bbf_platform.h"

typedef struct { const char *id; const char *url; int want; const char *why; } qa_url_case;

static int dl_calls, get_calls;
static int fake_download(void *u, const char *url, const char *dst, int resume, volatile int *cancel,
                         void (*progress)(void *, uint64_t, uint64_t), void *pu, bbf_error *err) {
    (void)u; (void)url; (void)dst; (void)resume; (void)cancel; (void)progress; (void)pu; (void)err; dl_calls++; return BBF_E_NETWORK;
}
static int fake_get(void *u, const char *url, size_t mx, char **d, size_t *l, bbf_error *err) {
    (void)u; (void)url; (void)mx; (void)d; (void)l; (void)err; get_calls++; return BBF_E_NETWORK;
}

#if defined(_WIN32) && !(BBF_CONTRACT_VERSION_MAJOR == 1 && BBF_CONTRACT_VERSION_MINOR < 1)
#include <winioctl.h>
/* ---- F-14 (contract v1.1.0 r3): network-targeted symlinks, junctions and reparse points (A2 delta review) ---- */
static int qa_w(const char *u8, wchar_t *w, int cap) { return MultiByteToWideChar(CP_UTF8, 0, u8, -1, w, cap) > 0; }
/* crafted mount point (junction) with an arbitrary substitute name; no privilege needed, never touches the target */
static int qa_mount_point(const wchar_t *dir, const wchar_t *subst) {
    unsigned char buf[2048]; size_t sl = wcslen(subst) * 2, k; DWORD got = 0; HANDLE h; BOOL ok;
    if (!CreateDirectoryW(dir, NULL)) return 0;
    memset(buf, 0, sizeof buf);
    if (16 + sl + 4 > sizeof buf) return 0;
    buf[0] = 0x03; buf[1] = 0x00; buf[2] = 0x00; buf[3] = 0xA0;                 /* IO_REPARSE_TAG_MOUNT_POINT */
    buf[4] = (unsigned char)((8 + sl + 4) & 0xFF); buf[5] = (unsigned char)((8 + sl + 4) >> 8);
    buf[8] = 0; buf[9] = 0; buf[10] = (unsigned char)(sl & 0xFF); buf[11] = (unsigned char)(sl >> 8);   /* substitute */
    buf[12] = (unsigned char)((sl + 2) & 0xFF); buf[13] = (unsigned char)((sl + 2) >> 8); buf[14] = 0; buf[15] = 0; /* print "" */
    for (k = 0; k < sl / 2; k++) { buf[16 + 2 * k] = (unsigned char)(subst[k] & 0xFF); buf[17 + 2 * k] = (unsigned char)(subst[k] >> 8); }
    h = CreateFileW(dir, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (h == INVALID_HANDLE_VALUE) { RemoveDirectoryW(dir); return 0; }
    ok = DeviceIoControl(h, FSCTL_SET_REPARSE_POINT, buf, (DWORD)(8 + 8 + sl + 4), NULL, 0, &got, NULL);
    CloseHandle(h);
    if (!ok) { RemoveDirectoryW(dir); return 0; }
    return 1;
}
/* crafted directory symlink (IO_REPARSE_TAG_SYMLINK) with an arbitrary substitute name and flags (1 = relative); the OS
 * stores the bytes verbatim, so drive-relative / rooted "relative" targets that CreateSymbolicLinkW would normalise can be
 * exercised. Needs SeCreateSymbolicLinkPrivilege (CI runners are elevated); failure is reported BLOCKED, never PASS */
static int qa_raw_symlink(const wchar_t *dir, const wchar_t *subst, unsigned flags) {
    unsigned char buf[2048]; size_t sl = wcslen(subst) * 2, k, dl; DWORD got = 0; HANDLE h; BOOL ok;
    if (!CreateDirectoryW(dir, NULL)) return 0;
    memset(buf, 0, sizeof buf);
    dl = 12 + sl + sl;                                                            /* header + substitute + print */
    if (8 + dl > sizeof buf) { RemoveDirectoryW(dir); return 0; }
    buf[0] = 0x0C; buf[1] = 0x00; buf[2] = 0x00; buf[3] = 0xA0;                 /* IO_REPARSE_TAG_SYMLINK */
    buf[4] = (unsigned char)(dl & 0xFF); buf[5] = (unsigned char)(dl >> 8);
    buf[8] = 0; buf[9] = 0; buf[10] = (unsigned char)(sl & 0xFF); buf[11] = (unsigned char)(sl >> 8);  /* substitute @0 */
    buf[12] = (unsigned char)(sl & 0xFF); buf[13] = (unsigned char)(sl >> 8);                          /* print @sl */
    buf[14] = (unsigned char)(sl & 0xFF); buf[15] = (unsigned char)(sl >> 8);
    buf[16] = (unsigned char)(flags & 0xFF);
    for (k = 0; k < sl / 2; k++) {
        buf[20 + 2 * k] = (unsigned char)(subst[k] & 0xFF); buf[21 + 2 * k] = (unsigned char)(subst[k] >> 8);
        buf[20 + sl + 2 * k] = (unsigned char)(subst[k] & 0xFF); buf[21 + sl + 2 * k] = (unsigned char)(subst[k] >> 8);
    }
    h = CreateFileW(dir, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (h == INVALID_HANDLE_VALUE) { RemoveDirectoryW(dir); return 0; }
    ok = DeviceIoControl(h, FSCTL_SET_REPARSE_POINT, buf, (DWORD)(8 + dl), NULL, 0, &got, NULL);
    CloseHandle(h);
    if (!ok) { RemoveDirectoryW(dir); return 0; }
    return 1;
}
static int qa_reachable(const wchar_t *p) {   /* does following the link actually reach the target? (evidence only) */
    HANDLE h = CreateFileW(p, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    CloseHandle(h); return 1;
}
typedef struct { const char *id, *why; int kind; const wchar_t *target; } qa_rp_case;   /* kind 1 dir symlink, 0 file symlink, 2 mount point */
static void qa_reparse_suite(const char *rd) {
    bbf_error e; char dir[512], u8[1200]; wchar_t wd[600], wl[700], wl2[700], wx[800], zt[16];
    static const qa_rp_case net[] = {
        { "F14-01", "dir symlink -> \\\\localhost\\C$\\Windows", 1, L"\\\\localhost\\C$\\Windows" },
        { "F14-02", "dir symlink -> \\\\?\\UNC\\localhost\\C$\\Windows", 1, L"\\\\?\\UNC\\localhost\\C$\\Windows" },
        { "F14-03", "dir symlink -> \\\\?\\unc\\... (lower-case NT prefix)", 1, L"\\\\?\\unc\\localhost\\C$\\Windows" },
        { "F14-04", "dir symlink -> \\\\?\\GLOBALROOT\\Device\\Mup\\...", 1, L"\\\\?\\GLOBALROOT\\Device\\Mup\\localhost\\C$\\Windows" },
        { "F14-05", "dir symlink -> \\\\?\\globalroot\\device\\mup\\... (lower case)", 1, L"\\\\?\\globalroot\\device\\mup\\localhost\\C$\\Windows" },
        { "F14-06", "dir symlink -> \\\\?\\Global\\UNC\\... (Global alias)", 1, L"\\\\?\\Global\\UNC\\localhost\\C$\\Windows" },
        { "F14-07", "dir symlink -> \\\\?\\global\\unc\\... (alias, lower case)", 1, L"\\\\?\\global\\unc\\localhost\\C$\\Windows" },
        { "F14-08", "junction (mount point) -> \\??\\UNC\\localhost\\C$\\Windows", 2, L"\\??\\UNC\\localhost\\C$\\Windows" },
        { "F14-09", "junction (mount point) -> \\??\\unc\\localhost\\C$\\Windows (lower case)", 2, L"\\??\\unc\\localhost\\C$\\Windows" },
        { "F14-10", "junction (mount point) -> \\??\\Global\\UNC\\localhost\\C$\\Windows", 2, L"\\??\\Global\\UNC\\localhost\\C$\\Windows" },
    };
    size_t i; int ran = 0;
    if (qa_tmpdir(dir, sizeof dir, "reparse") != 0 || !qa_w(dir, wd, 600)) { qa_blocked("F14-00", "temp dir"); return; }
    for (i = 0; i < sizeof net / sizeof *net; i++) {
        int made, st, reach;
        swprintf(wl, 700, L"%ls\\n%u", wd, (unsigned)i);
        made = net[i].kind == 2 ? qa_mount_point(wl, net[i].target) : (CreateSymbolicLinkW(wl, net[i].target, (net[i].kind ? 0x1 : 0) | 0x2) != 0);
        if (!made) { printf("   note: %s NOT RUN (link creation refused: %lu) %s\n", net[i].id, (unsigned long)GetLastError(), net[i].why); continue; }
        ran++;
        swprintf(wx, 800, L"%ls\\win.ini", wl);
        reach = qa_reachable(wx);
        WideCharToMultiByte(CP_UTF8, 0, wx, -1, u8, sizeof u8, NULL, NULL);
        st = bbf_path_is_local(u8, &e);
        qa_expect(net[i].id, st == BBF_E_FORBIDDEN && bbf_net_url_policy(u8, &e) == BBF_E_FORBIDDEN,
                  "%s: bbf_path_is_local -> %s (following it reaches the share: %s)", net[i].why, bbf_status_name(st), reach ? "yes" : "no");
        RemoveDirectoryW(wl);
    }
    {   /* file symlink: the final component itself is the link */
        swprintf(wl, 700, L"%ls\\file_link.ini", wd);
        if (CreateSymbolicLinkW(wl, L"\\\\localhost\\C$\\Windows\\win.ini", 0x2)) {
            int st; ran++;
            WideCharToMultiByte(CP_UTF8, 0, wl, -1, u8, sizeof u8, NULL, NULL);
            st = bbf_path_is_local(u8, &e);
            qa_expect("F14-11", st == BBF_E_FORBIDDEN, "file symlink -> \\\\localhost\\C$\\Windows\\win.ini: %s", bbf_status_name(st));
            DeleteFileW(wl);
        } else printf("   note: F14-11 NOT RUN (%lu)\n", (unsigned long)GetLastError());
    }
    {   /* chains, loops, depth, and no false positives on local links */
        int st, ok = 1; unsigned k;
        swprintf(wl, 700, L"%ls\\chain_a", wd); swprintf(wl2, 700, L"%ls\\chain_b", wd);
        if (CreateSymbolicLinkW(wl2, L"\\\\localhost\\C$\\Windows", 0x3) && CreateSymbolicLinkW(wl, L"chain_b", 0x3)) {
            swprintf(wx, 800, L"%ls\\win.ini", wl); WideCharToMultiByte(CP_UTF8, 0, wx, -1, u8, sizeof u8, NULL, NULL);
            st = bbf_path_is_local(u8, &e);
            qa_expect("F14-12", st == BBF_E_FORBIDDEN, "relative local link -> local link -> UNC: %s", bbf_status_name(st));
        } else printf("   note: F14-12 NOT RUN (%lu)\n", (unsigned long)GetLastError());
        RemoveDirectoryW(wl); RemoveDirectoryW(wl2);
        swprintf(wl, 700, L"%ls\\loop_a", wd); swprintf(wl2, 700, L"%ls\\loop_b", wd);
        if (CreateSymbolicLinkW(wl, L"loop_b", 0x3) && CreateSymbolicLinkW(wl2, L"loop_a", 0x3)) {
            swprintf(wx, 800, L"%ls\\x.zip", wl); WideCharToMultiByte(CP_UTF8, 0, wx, -1, u8, sizeof u8, NULL, NULL);
            st = bbf_path_is_local(u8, &e);
            qa_expect("F14-13", st == BBF_E_FORBIDDEN, "symlink loop fails closed: %s", bbf_status_name(st));
        } else printf("   note: F14-13 NOT RUN (%lu)\n", (unsigned long)GetLastError());
        RemoveDirectoryW(wl); RemoveDirectoryW(wl2);
        /* 18 local links in a row (> depth 16) ending at a local directory: fail closed, never followed further */
        swprintf(wl, 700, L"%ls\\real", wd); CreateDirectoryW(wl, NULL);
        for (k = 0; k < 18 && ok; k++) {
            wchar_t nm[700], tg[32];
            swprintf(nm, 700, L"%ls\\d%u", wd, k);
            if (k == 0) swprintf(tg, 32, L"real"); else swprintf(tg, 32, L"d%u", k - 1);
            ok = CreateSymbolicLinkW(nm, tg, 0x3) != 0;
        }
        if (ok) {
            swprintf(wx, 800, L"%ls\\d17\\x.zip", wd); WideCharToMultiByte(CP_UTF8, 0, wx, -1, u8, sizeof u8, NULL, NULL);
            st = bbf_path_is_local(u8, &e);
            qa_expect("F14-14", st == BBF_E_FORBIDDEN, "18 chained links (> depth 16) fail closed: %s", bbf_status_name(st));
            swprintf(wx, 800, L"%ls\\d3\\x.zip", wd); WideCharToMultiByte(CP_UTF8, 0, wx, -1, u8, sizeof u8, NULL, NULL);
            st = bbf_path_is_local(u8, &e);
            qa_expect("F14-15", st == BBF_OK, "4 chained local links to a local directory stay allowed: %s", bbf_status_name(st));
        } else printf("   note: F14-14/15 NOT RUN (%lu)\n", (unsigned long)GetLastError());
        for (k = 0; k < 18; k++) { wchar_t nm[700]; swprintf(nm, 700, L"%ls\\d%u", wd, k); RemoveDirectoryW(nm); }
        {   /* junction to a local directory (mklink /J equivalent, crafted): allowed */
            wchar_t sub[700];
            swprintf(wl2, 700, L"%ls\\jlocal", wd); swprintf(sub, 700, L"\\??\\%ls", wl);
            if (qa_mount_point(wl2, sub)) {
                swprintf(wx, 800, L"%ls\\x.zip", wl2); WideCharToMultiByte(CP_UTF8, 0, wx, -1, u8, sizeof u8, NULL, NULL);
                st = bbf_path_is_local(u8, &e);
                qa_expect("F14-16", st == BBF_OK, "junction to a local directory stays allowed: %s", bbf_status_name(st));
                RemoveDirectoryW(wl2);
            } else printf("   note: F14-16 NOT RUN (%lu)\n", (unsigned long)GetLastError());
        }
        RemoveDirectoryW(wl);
    }
    {   /* F-21 namespace classification (r4): crafted junctions with substitute names in every unsupported namespace,
         * case-variant local forms, and volume-GUID traversal through a real local volume */
        static const struct { const char *id, *why; const wchar_t *sub; int want_ok; } ns[] = {
            { "F14-19", "junction -> \\??\\UnC\\localhost\\C$ (mixed case)", L"\\??\\UnC\\localhost\\C$\\Windows", 0 },
            { "F14-20", "junction -> \\??\\GLOBAL??\\UNC\\localhost\\C$", L"\\??\\GLOBAL??\\UNC\\localhost\\C$\\Windows", 0 },
            { "F14-21", "junction -> \\??\\gLoBaLrOoT\\Device\\Mup\\localhost\\C$", L"\\??\\gLoBaLrOoT\\Device\\Mup\\localhost\\C$\\Windows", 0 },
            { "F14-22", "junction -> \\??\\pipe\\x", L"\\??\\pipe\\x", 0 },
            { "F14-23", "junction -> \\??\\Volume{not-a-guid}\\", L"\\??\\Volume{not-a-guid}\\", 0 },
            { "F14-24", "junction -> \\??\\Device\\Mup\\localhost\\C$", L"\\??\\Device\\Mup\\localhost\\C$", 0 },
        };
        size_t q; int st;
        for (q = 0; q < sizeof ns / sizeof *ns; q++) {
            swprintf(wl, 700, L"%ls\\ns%u", wd, (unsigned)q);
            if (!qa_mount_point(wl, ns[q].sub)) { printf("   note: %s NOT RUN (FSCTL refused: %lu)\n", ns[q].id, (unsigned long)GetLastError()); continue; }
            swprintf(wx, 800, L"%ls\\win.ini", wl); WideCharToMultiByte(CP_UTF8, 0, wx, -1, u8, sizeof u8, NULL, NULL);
            st = bbf_path_is_local(u8, &e);
            qa_expect(ns[q].id, st == BBF_E_FORBIDDEN, "%s: %s", ns[q].why, bbf_status_name(st));
            RemoveDirectoryW(wl);
        }
        {   /* local volume GUID of the temp drive: lower/upper case, trailing paths, '..' refused */
            wchar_t root3[4] = { wd[0], L':', L'\\', 0 }, vg[64], sub[160], lowc[160];
            if (GetVolumeNameForVolumeMountPointW(root3, vg, 64)) {      /* "\\?\Volume{...}\" */
                size_t L = wcslen(vg), c;
                swprintf(sub, 160, L"\\??\\%ls", vg + 4);                 /* "\??\Volume{...}\" */
                swprintf(wl, 700, L"%ls\\vol_up", wd);
                if (qa_mount_point(wl, sub)) {
                    swprintf(wx, 800, L"%ls\\Windows\\win.ini", wl); WideCharToMultiByte(CP_UTF8, 0, wx, -1, u8, sizeof u8, NULL, NULL);
                    st = bbf_path_is_local(u8, &e);
                    qa_expect("F14-25", st == BBF_OK, "junction -> local \\??\\Volume{GUID}\\ allowed and walked: %s", bbf_status_name(st));
                    RemoveDirectoryW(wl);
                } else printf("   note: F14-25 NOT RUN (%lu)\n", (unsigned long)GetLastError());
                wcscpy(lowc, sub); for (c = 0; lowc[c]; c++) if (lowc[c] >= L'A' && lowc[c] <= L'Z') lowc[c] = (wchar_t)(lowc[c] + 32);
                swprintf(wl, 700, L"%ls\\vol_low", wd);
                if (qa_mount_point(wl, lowc)) {
                    swprintf(wx, 800, L"%ls\\x.zip", wl); WideCharToMultiByte(CP_UTF8, 0, wx, -1, u8, sizeof u8, NULL, NULL);
                    st = bbf_path_is_local(u8, &e);
                    qa_expect("F14-26", st == BBF_OK, "junction -> \\??\\volume{guid}\\ (lower case) allowed: %s", bbf_status_name(st));
                    RemoveDirectoryW(wl);
                } else printf("   note: F14-26 NOT RUN (%lu)\n", (unsigned long)GetLastError());
                (void)L;
                {   /* volume GUID path that walks into a symlink to UNC: still refused after traversal */
                    wchar_t inner[700], rel[700], sub2[700];
                    swprintf(inner, 700, L"%ls\\vin", wd); CreateDirectoryW(inner, NULL);
                    swprintf(rel, 700, L"%ls\\vin\\to_unc", wd);
                    if (CreateSymbolicLinkW(rel, L"\\\\localhost\\C$\\Windows", 0x3)) {
                        swprintf(sub2, 700, L"%ls%ls", sub, wd + 3);          /* \??\Volume{..}\<temp path without X:\> */
                        swprintf(wl, 700, L"%ls\\vol_deep", wd);
                        if (qa_mount_point(wl, sub2)) {
                            swprintf(wx, 800, L"%ls\\vin\\to_unc\\win.ini", wl); WideCharToMultiByte(CP_UTF8, 0, wx, -1, u8, sizeof u8, NULL, NULL);
                            st = bbf_path_is_local(u8, &e);
                            qa_expect("F14-27", st == BBF_E_FORBIDDEN, "volume-GUID junction -> dir holding a symlink to UNC: %s", bbf_status_name(st));
                            RemoveDirectoryW(wl);
                        } else printf("   note: F14-27 NOT RUN (%lu)\n", (unsigned long)GetLastError());
                        RemoveDirectoryW(rel);
                    } else printf("   note: F14-27 NOT RUN (%lu)\n", (unsigned long)GetLastError());
                    RemoveDirectoryW(inner);
                }
            } else printf("   note: F14-25..27 NOT RUN (no volume GUID: %lu)\n", (unsigned long)GetLastError());
        }
        {   /* F14-28 (tightened, F-21 spec: a relative symlink whose target contains ':' or starts with a separator is
             * ambiguous -> BBF_E_FORBIDDEN). The reparse data is written verbatim with SYMLINK_FLAG_RELATIVE so the OS does
             * not normalise it (CreateSymbolicLinkW turned "d:" into an absolute target, which made the r4 case vacuous). */
            static const struct { const char *id; const wchar_t *sub; const char *why; } dr[] = {
                { "F14-28", L"C:Windows", "relative symlink, drive-relative target \"C:Windows\"" },
                { "F14-28b", L"\\Windows", "relative symlink, root-relative target \"\\Windows\"" },
                { "F14-28c", L"sub:stream", "relative symlink, target with ':' (stream syntax)" },
                { "F14-28d", L"\\\\localhost\\C$", "relative-flagged symlink, UNC target" },
            };
            wchar_t dl[8] = { (wchar_t)(wd[0] | 0x20), L':', 0 }, sub[700];
            size_t q2;
            (void)dl;
            for (q2 = 0; q2 < sizeof dr / sizeof *dr; q2++) {
                swprintf(wl, 700, L"%ls\\drel%u", wd, (unsigned)q2);
                if (qa_raw_symlink(wl, dr[q2].sub, 1u)) {
                    swprintf(wx, 800, L"%ls\\win.ini", wl); WideCharToMultiByte(CP_UTF8, 0, wx, -1, u8, sizeof u8, NULL, NULL);
                    st = bbf_path_is_local(u8, &e);
                    qa_expect(dr[q2].id, st == BBF_E_FORBIDDEN, "%s -> BBF_E_FORBIDDEN: %s", dr[q2].why, bbf_status_name(st));
                    RemoveDirectoryW(wl);
                } else qa_blocked(dr[q2].id, "FSCTL_SET_REPARSE_POINT for a raw relative symlink refused (%lu); case not exercised",
                                  (unsigned long)GetLastError());
            }
            swprintf(sub, 700, L"\\??\\%c:\\Windows", (wchar_t)(wd[0] | 0x20));
            swprintf(wl, 700, L"%ls\\jlowdrive", wd);
            if (qa_mount_point(wl, sub)) {
                swprintf(wx, 800, L"%ls\\win.ini", wl); WideCharToMultiByte(CP_UTF8, 0, wx, -1, u8, sizeof u8, NULL, NULL);
                st = bbf_path_is_local(u8, &e);
                qa_expect("F14-29", st == BBF_OK, "junction -> \\??\\%c:\\Windows (lower-case drive) allowed: %s", (char)(wd[0] | 0x20), bbf_status_name(st));
                RemoveDirectoryW(wl);
            } else printf("   note: F14-29 NOT RUN (%lu)\n", (unsigned long)GetLastError());
        }
    }
    if (rd && rd[0] && rd[1] == ':') {   /* links into the mapped network drive */
        int st;
        swprintf(zt, 16, L"%c:\\", (wchar_t)rd[0]);
        swprintf(wl, 700, L"%ls\\to_mapped", wd);
        if (CreateSymbolicLinkW(wl, zt, 0x3)) {
            ran++;
            swprintf(wx, 800, L"%ls\\Windows\\win.ini", wl); WideCharToMultiByte(CP_UTF8, 0, wx, -1, u8, sizeof u8, NULL, NULL);
            st = bbf_path_is_local(u8, &e);
            qa_expect("F14-17", st == BBF_E_FORBIDDEN, "symlink -> mapped drive %s: %s", rd, bbf_status_name(st));
            RemoveDirectoryW(wl);
        } else printf("   note: F14-17 NOT RUN (%lu)\n", (unsigned long)GetLastError());
        {
            wchar_t sub[32]; swprintf(sub, 32, L"\\??\\%c:\\", (wchar_t)rd[0]);
            swprintf(wl, 700, L"%ls\\j_mapped", wd);
            if (qa_mount_point(wl, sub)) {
                ran++;
                swprintf(wx, 800, L"%ls\\Windows\\win.ini", wl); WideCharToMultiByte(CP_UTF8, 0, wx, -1, u8, sizeof u8, NULL, NULL);
                st = bbf_path_is_local(u8, &e);
                qa_expect("F14-18", st == BBF_E_FORBIDDEN, "junction -> \\??\\%c:\\ (mapped drive): %s", rd[0], bbf_status_name(st));
                RemoveDirectoryW(wl);
            } else printf("   note: F14-18 NOT RUN (%lu)\n", (unsigned long)GetLastError());
        }
    } else printf("   note: F14-17/18 NOT RUN (no mapped drive)\n");
    if (!ran) qa_blocked("F14-00", "no network-targeted link could be created on this host (needs symlink privilege or developer mode)");
    else printf("   f14_network_links_ran=%d\n", ran);
}
#endif

int main(void) {
    bbf_error e; int i;
    static const qa_url_case cases[] = {
        { "URL-01", "http://127.0.0.1:8080/catalog.json", BBF_OK, "loopback fixture IPv4" },
        { "URL-02", "http://localhost/x", BBF_OK, "loopback fixture name" },
        { "URL-03", "http://[::1]:9/x", BBF_OK, "loopback fixture IPv6" },
        { "URL-04", "http://example.com/x", BBF_E_FORBIDDEN, "plain http to a public host" },
        { "URL-05", "http://127.0.0.1.evil.example/x", BBF_E_FORBIDDEN, "loopback-prefixed public host" },
        { "URL-06", "http://localhost.evil.example/x", BBF_E_FORBIDDEN, "localhost-prefixed public host" },
        { "URL-07", "http://localhost@evil.example/x", BBF_E_FORBIDDEN, "credentials / userinfo host confusion" },
        { "URL-08", "http://user:pw@127.0.0.1/x", BBF_E_FORBIDDEN, "credentials in loopback URL" },
        { "URL-09", "ftp://example.com/x", BBF_E_UNSUPPORTED, "unsupported scheme" },
        { "URL-10", "file:///C:/x.zip", BBF_E_UNSUPPORTED, "file:// scheme" },
        { "URL-11", "", BBF_E_ARG, "empty URL" },
        { "URL-12", "C:\\pkgs\\a.zip", BBF_OK, "local drive path (offline import)" },
        { "URL-13", "pkgs/a.zip", BBF_OK, "relative local path" },
        /* F-02 regressions (G0 finding, owner A-CORE). Expected per local-first policy: no implicit network. */
        { "F02-01", "\\\\attacker\\share\\pkg.zip", BBF_E_FORBIDDEN, "UNC path = implicit SMB network access" },
        { "F02-02", "//attacker/share/pkg.zip", BBF_E_FORBIDDEN, "//host path = UNC on Windows" },
        { "F02-03", "\\\\?\\UNC\\attacker\\share\\pkg.zip", BBF_E_FORBIDDEN, "extended-length UNC" },
        { "F02-04", "\\\\.\\pipe\\x", BBF_E_FORBIDDEN, "device namespace" },
        { "F02-05", "http://[::1]evil.example/x", BBF_E_FORBIDDEN, "garbage after bracketed loopback host" },
        { "F02-06", "/\\attacker\\share\\pkg.zip", BBF_E_FORBIDDEN, "mixed-separator UNC" },
        { "F02-07", "\\??\\UNC\\attacker\\share\\x", BBF_E_FORBIDDEN, "NT object namespace path" },
        { "F02-08", "http://127.0.0.1:99999/x", BBF_E_ARG, "port out of range" },
        { "F02-09", "http://127.0.0.1%2eevil.example/x", BBF_E_ARG, "percent-encoded authority" },
        { "F02-10", "http://127.0.0.1\\@evil.example/x", BBF_E_FORBIDDEN, "backslash/userinfo confusion" },
    };
    qa_begin("net_policy");
    for (i = 0; i < (int)(sizeof cases / sizeof cases[0]); i++) {
        int st = bbf_net_url_policy(cases[i].url, &e);
        int ok = (st == cases[i].want);
        /* F02-05: BBF_E_ARG is an acceptable rejection for a malformed authority */
        if (!ok && strcmp(cases[i].id, "F02-05") == 0 && st == BBF_E_ARG) ok = 1;
        if (!ok && strncmp(cases[i].id, "F02", 3) == 0 && (st == BBF_E_ARG || st == BBF_E_UNSUPPORTED)) ok = 1;
        if (st == BBF_E_NOT_IMPLEMENTED) qa_blocked(cases[i].id, "url policy not implemented");
        else qa_expect(cases[i].id, ok, "%s: \"%s\" -> %s (expected %s)", cases[i].why, cases[i].url, bbf_status_name(st),
                       bbf_status_name(cases[i].want));
    }
    qa_expect("URL-14", bbf_net_url_policy(NULL, &e) == BBF_E_ARG, "NULL URL -> ARG");
    {
        int st = bbf_net_url_policy("HTTP://example.com/x", &e);
        qa_expect("URL-15", st != BBF_OK, "upper-case scheme to public host is not allowed (%s)", bbf_status_name(st));
    }
    /* https without a registered transport is unavailable, never silently allowed */
    bbf_net_set_transport(NULL);
    qa_expect_status("NET-01", bbf_net_url_policy("https://example.com/c.json", &e), BBF_E_UNAVAILABLE,
                     "https:// without the production transport");
    {
        bbf_transport t; memset(&t, 0, sizeof t);
        t.abi = 1; t.size = (uint32_t)sizeof t; t.name = "qa-counting"; t.download = fake_download; t.get_small = fake_get;
        qa_expect_status("NET-02", bbf_net_set_transport(&t), BBF_OK, "register test transport");
        qa_expect_status("NET-03", bbf_net_url_policy("https://example.com/c.json", &e), BBF_OK, "https:// allowed once a transport exists");
        t.abi = 2;
        qa_expect_status("NET-04", bbf_net_set_transport(&t), BBF_E_INCOMPATIBLE, "transport with wrong ABI rejected");
        t.abi = 1; t.size = 8;
        qa_expect_status("NET-05", bbf_net_set_transport(&t), BBF_E_INCOMPATIBLE, "truncated transport rejected");
        t.size = (uint32_t)sizeof t; t.download = NULL;
        qa_expect_status("NET-06", bbf_net_set_transport(&t), BBF_E_INCOMPATIBLE, "transport without download rejected");
        qa_expect("NET-07", dl_calls == 0 && get_calls == 0, "policy checks never perform a transfer (calls=%d/%d)", dl_calls, get_calls);
        bbf_net_set_transport(NULL);
        qa_expect_status("NET-08", bbf_net_url_policy("https://example.com/c.json", &e), BBF_E_UNAVAILABLE, "transport removal takes effect");
    }
    qa_expect("NET-09", bbf_net_available() == 0 || bbf_net_available() == 1, "availability hint is a boolean, never a network call");
#if defined(_WIN32)
    {   /* F-09 (contract v1.1.0): mapped network drives. BB_TEST_REMOTE_DRIVE is set by CI when it mapped one (net use). */
        const char *rd = getenv("BB_TEST_REMOTE_DRIVE");
        DWORD drives = GetLogicalDrives(); char unused = 0, p[64]; int c;
        for (c = 'Z'; c >= 'D' && !unused; c--) if (!(drives & (1u << (c - 'A')))) unused = (char)c;
#if BBF_CONTRACT_VERSION_MAJOR == 1 && BBF_CONTRACT_VERSION_MINOR < 1
        /* QA fix 2026-12-08: mapped-drive refusal is contract v1.1.0 (F-09); a v1.0.0 tree does not promise it */
        qa_unavailable("F09-01..03", "contract %s in this tree; mapped-drive refusal is v1.1.0", BBF_CONTRACT_VERSION);
        (void)rd; unused = 0;
        if (0) {
#else
        if (unused) {
#endif
            snprintf(p, sizeof p, "%c:\\bbqa\\pkg.zip", unused);
            qa_expect_status("F09-01", bbf_net_url_policy(p, &e), BBF_E_FORBIDDEN, "drive letter that does not exist (cannot classify) fails closed");
        }
        qa_expect_status("F09-02", bbf_net_url_policy("C:\\Windows\\Temp\\bbqa.zip", &e), BBF_OK, "fixed local drive stays allowed");
#if BBF_CONTRACT_VERSION_MAJOR == 1 && BBF_CONTRACT_VERSION_MINOR < 1
        if (0) {
#else
        if (rd && rd[0] && rd[1] == ':') {
#endif
            static const char *fmt[] = { "%c:\\bbqa\\pkg.zip", "%c:/bbqa/pkg.zip", "%c:bbqa\\pkg.zip", "%c:", "%c:\\..\\..\\pkg.zip" };
            int i, ok = 1, st = 0; char low[64];
            for (i = 0; i < 5; i++) {
                snprintf(p, sizeof p, fmt[i], rd[0]);
                if ((st = bbf_net_url_policy(p, &e)) != BBF_E_FORBIDDEN) { ok = 0; break; }
            }
            snprintf(low, sizeof low, "%c:\\x", rd[0] | 0x20);
            qa_expect("F09-03", ok && bbf_net_url_policy(low, &e) == BBF_E_FORBIDDEN,
                      "mapped network drive %s refused in every spelling (drive-relative, forward slash, bare, dot-dot, lower case)%s%s",
                      rd, ok ? "" : ": accepted ", ok ? "" : p);
            (void)st;
        } else printf("   note: F09-03 NOT RUN (no mapped network drive in this environment; CI maps one)\n");
#if BBF_CONTRACT_VERSION_MAJOR == 1 && BBF_CONTRACT_VERSION_MINOR < 1
        qa_unavailable("F14", "contract %s in this tree; link resolution (bbf_path_is_local) is v1.1.0", BBF_CONTRACT_VERSION);
#else
        qa_reparse_suite(rd);
#endif
    }
#endif
    return qa_end();
}
