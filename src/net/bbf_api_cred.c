/* Desktop session credential store for the API client (internal). Owner: A-CORE. PH03-CR-001 (SPEC §8).
 * Windows: Credential Manager, CRED_TYPE_GENERIC, target "Blueberry/api/<origin>/<account_id>", UserName = account id,
 * CredentialBlob = the refresh token (UTF-8), CRED_PERSIST_LOCAL_MACHINE (this user on this computer: per-user DPAPI
 * protection, never roaming/ENTERPRISE). The access token is never persisted. Buffers holding a token are wiped.
 * Other hosts: process memory only (fixture builds; nothing is written to disk). */
#include "bbf_api_internal.h"
#include <string.h>
#include <stdio.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wincred.h>
#include <stdlib.h>

static wchar_t *w8(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    wchar_t *w;
    if (n <= 0) return NULL;
    w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)n);
    if (w && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n) <= 0) { free(w); w = NULL; }
    return w;
}

int bbf__cred_save(const char *origin, const char *account_id, const char *refresh) {
    char target[512];
    wchar_t *wt, *wu;
    CREDENTIALW c;
    BOOL ok;
    if (snprintf(target, sizeof target, "Blueberry/api/%s/%s", origin, account_id) >= (int)sizeof target) return BBF_E_ARG;
    if (!(wt = w8(target))) return BBF_E_ARG;
    if (!(wu = w8(account_id))) { free(wt); return BBF_E_ARG; }
    memset(&c, 0, sizeof c);
    c.Type = CRED_TYPE_GENERIC;
    c.TargetName = wt;
    c.UserName = wu;
    c.CredentialBlobSize = (DWORD)strlen(refresh);
    c.CredentialBlob = (LPBYTE)refresh;
    c.Persist = CRED_PERSIST_LOCAL_MACHINE;
    ok = CredWriteW(&c, 0);
    free(wt);
    free(wu);
    return ok ? BBF_OK : BBF_E_IO;
}

int bbf__cred_load(const char *origin, char account_id[37], char *refresh, size_t cap) {
    char filter[512];
    wchar_t *wf;
    DWORD n = 0, i;
    PCREDENTIALW *list = NULL;
    int rc = BBF_E_NOT_FOUND;
    account_id[0] = 0;
    refresh[0] = 0;
    if (snprintf(filter, sizeof filter, "Blueberry/api/%s/*", origin) >= (int)sizeof filter) return BBF_E_ARG;
    if (!(wf = w8(filter))) return BBF_E_ARG;
    if (CredEnumerateW(wf, 0, &n, &list)) {
        for (i = 0; i < n && rc != BBF_OK; i++) {
            PCREDENTIALW c = list[i];
            char acct[64];
            int al;
            if (c->Type != CRED_TYPE_GENERIC || !c->UserName || c->CredentialBlobSize == 0 || c->CredentialBlobSize >= cap) continue;
            al = WideCharToMultiByte(CP_UTF8, 0, c->UserName, -1, acct, (int)sizeof acct, NULL, NULL);
            if (al <= 0 || !bbf_uuid_is_canonical(acct)) continue;
            memcpy(refresh, c->CredentialBlob, c->CredentialBlobSize);
            refresh[c->CredentialBlobSize] = 0;
            if (!bbf__api_token_ok(refresh, "bbrt_")) { SecureZeroMemory(refresh, cap); continue; }
            bbf_strlcpy(account_id, acct, 37);
            rc = BBF_OK;
        }
        CredFree(list);
    }
    free(wf);
    return rc;
}

int bbf__cred_delete(const char *origin, const char *account_id) {
    char target[512];
    wchar_t *wt;
    BOOL ok;
    if (snprintf(target, sizeof target, "Blueberry/api/%s/%s", origin, account_id) >= (int)sizeof target) return BBF_E_ARG;
    if (!(wt = w8(target))) return BBF_E_ARG;
    ok = CredDeleteW(wt, CRED_TYPE_GENERIC, 0);
    free(wt);
    return ok || GetLastError() == ERROR_NOT_FOUND ? BBF_OK : BBF_E_IO;
}

void bbf__wipe(void *p, size_t n) { SecureZeroMemory(p, n); }
const char *bbf__cred_backend(void) { return "credential-manager"; }
#else
/* fixture hosts: one in-memory slot per process, never persisted */
static char g_origin[256], g_acct[37], g_refresh[192];

int bbf__cred_save(const char *origin, const char *account_id, const char *refresh) {
    if (strlen(origin) >= sizeof g_origin || strlen(refresh) >= sizeof g_refresh) return BBF_E_ARG;
    bbf_strlcpy(g_origin, origin, sizeof g_origin);
    bbf_strlcpy(g_acct, account_id, sizeof g_acct);
    bbf_strlcpy(g_refresh, refresh, sizeof g_refresh);
    return BBF_OK;
}
int bbf__cred_load(const char *origin, char account_id[37], char *refresh, size_t cap) {
    account_id[0] = 0;
    refresh[0] = 0;
    if (!g_refresh[0] || strcmp(origin, g_origin) || strlen(g_refresh) >= cap) return BBF_E_NOT_FOUND;
    bbf_strlcpy(account_id, g_acct, 37);
    bbf_strlcpy(refresh, g_refresh, cap);
    return BBF_OK;
}
int bbf__cred_delete(const char *origin, const char *account_id) {
    if (!strcmp(origin, g_origin) && !strcmp(account_id, g_acct)) { bbf__wipe(g_refresh, sizeof g_refresh); g_acct[0] = 0; }
    return BBF_OK;
}
void bbf__wipe(void *p, size_t n) { volatile unsigned char *v = (volatile unsigned char *)p; while (n--) *v++ = 0; }
const char *bbf__cred_backend(void) { return "memory"; }
#endif
