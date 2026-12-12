/* Blueberry setup — per-user "Apps & features" registration (PH09-REL-I01).
 * HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\Blueberry only: per-user, no elevation, no HKLM, no services,
 * no file associations, no PATH changes. Other platforms: no registration (local contract checks only). */
#if defined(_WIN32)
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#include "setup.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#define ST_UNINST L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Blueberry"

static wchar_t *w8(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    wchar_t *w;
    if (n <= 0) return NULL;
    w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)n);
    if (w && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n) <= 0) { free(w); w = NULL; }
    return w;
}
static LONG set_str(HKEY k, const wchar_t *name, const char *v) {
    wchar_t *w = w8(v);
    LONG r;
    if (!w) return ERROR_INVALID_DATA;
    r = RegSetValueExW(k, name, 0, REG_SZ, (const BYTE *)w, (DWORD)((wcslen(w) + 1) * sizeof(wchar_t)));
    free(w);
    return r;
}
static LONG set_dw(HKEY k, const wchar_t *name, DWORD v) { return RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE *)&v, sizeof v); }
#endif

int st_reg_write(const char *prefix, const char *version, uint64_t size_kb, bbf_error *err) {
#if defined(_WIN32)
    HKEY k;
    char cmd[ST_PATH + 64], icon[ST_PATH + 64];
    LONG r = RegCreateKeyExW(HKEY_CURRENT_USER, ST_UNINST, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL);
    if (r != ERROR_SUCCESS) return bbf_err(err, BBF_E_IO, "setup", "cannot create the per-user uninstall entry (%ld)", (long)r);
    snprintf(cmd, sizeof cmd, "\"%s\\blueberry-setup.exe\" uninstall", prefix);
    snprintf(icon, sizeof icon, "%s\\blueberry-launcher.exe", prefix);
    r = set_str(k, L"DisplayName", "Blueberry (engineering build, unsigned)");
    if (!r) r = set_str(k, L"DisplayVersion", version);
    if (!r) r = set_str(k, L"Publisher", "Blueberry engineering (not a release)");
    if (!r) r = set_str(k, L"InstallLocation", prefix);
    if (!r) r = set_str(k, L"UninstallString", cmd);
    if (!r) r = set_str(k, L"DisplayIcon", icon);
    if (!r) r = set_dw(k, L"NoModify", 1);
    if (!r) r = set_dw(k, L"NoRepair", 1);
    if (!r) r = set_dw(k, L"EstimatedSize", (DWORD)(size_kb > 0xffffffffu ? 0xffffffffu : size_kb));
    RegCloseKey(k);
    if (r != ERROR_SUCCESS) return bbf_err(err, BBF_E_IO, "setup", "cannot write the per-user uninstall entry (%ld)", (long)r);
    return BBF_OK;
#else
    (void)prefix; (void)version; (void)size_kb; (void)err;
    return BBF_OK;
#endif
}

int st_reg_read_version(char *out, size_t cap) {
#if defined(_WIN32)
    wchar_t w[128];
    DWORD n = sizeof w, type = 0;
    LONG r = RegGetValueW(HKEY_CURRENT_USER, ST_UNINST, L"DisplayVersion", RRF_RT_REG_SZ, &type, w, &n);
    if (r != ERROR_SUCCESS) { if (cap) out[0] = 0; return BBF_E_NOT_FOUND; }
    return WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL) > 0 ? BBF_OK : BBF_E_FORMAT;
#else
    if (cap) out[0] = 0;
    return BBF_E_NOT_FOUND;
#endif
}

int st_reg_delete(void) {
#if defined(_WIN32)
    LONG r = RegDeleteKeyW(HKEY_CURRENT_USER, ST_UNINST);
    return (r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND) ? BBF_OK : BBF_E_IO;
#else
    return BBF_OK;
#endif
}

/* PH09-REL-I02 (B2): the entry is only ever removed by the installation it describes */
int st_reg_read_location(char *out, size_t cap) {
#if defined(_WIN32)
    wchar_t w[1100];
    DWORD n = sizeof w, type = 0;
    LONG r = RegGetValueW(HKEY_CURRENT_USER, ST_UNINST, L"InstallLocation", RRF_RT_REG_SZ, &type, w, &n);
    if (r != ERROR_SUCCESS) { if (cap) out[0] = 0; return BBF_E_NOT_FOUND; }
    return WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)cap, NULL, NULL) > 0 ? BBF_OK : BBF_E_FORMAT;
#else
    if (cap) out[0] = 0;
    return BBF_E_NOT_FOUND;
#endif
}

int st_reg_delete_if_location(const char *prefix) {
#if defined(_WIN32)
    char loc[ST_PATH];
    HKEY k;
    LONG r = RegOpenKeyExW(HKEY_CURRENT_USER, ST_UNINST, 0, KEY_QUERY_VALUE, &k);
    if (r == ERROR_FILE_NOT_FOUND) return BBF_OK;   /* nothing registered */
    if (r != ERROR_SUCCESS) return BBF_E_IO;
    RegCloseKey(k);
    if (st_reg_read_location(loc, sizeof loc) != BBF_OK || !loc[0] || !st_same_path(loc, prefix)) return BBF_E_CONFLICT;
    return st_reg_delete();
#else
    (void)prefix;
    return BBF_OK;
#endif
}
