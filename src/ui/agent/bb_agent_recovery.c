/* Device-local Agent recovery store (owner: L-AGENT-UI, PH04-AG-DRAFT-PERSIST). See bb_agent_recovery.h. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bb_agent_recovery.h"
#include "bbf_json.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_file.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#include <wincrypt.h>
#endif

#define REVS 16
#define ENVELOPE_MAX ((size_t)12 << 20)   /* base64 of BB_AGREC_MAX_PAYLOAD + protection overhead + envelope */

struct bb_agrec {
    char dir[1024];
    bb_agrec_protector p;
    struct { char h[33]; int64_t rev; } revs[REVS];
    int nrevs;
};

/* ------------------------------------------------------------------ helpers */
static void acc_hash(const char *account_id, char full[65], char shortn[33]) {
    char h[65];
    bbf_sha256_hex(account_id, strlen(account_id), h);
    if (full) memcpy(full, h, 65);
    if (shortn) { memcpy(shortn, h, 32); shortn[32] = 0; }
}
static int64_t *rev_slot(bb_agrec *s, const char *h, int create) {
    int i;
    for (i = 0; i < s->nrevs; i++) if (!strcmp(s->revs[i].h, h)) return &s->revs[i].rev;
    if (!create) return NULL;
    if (s->nrevs == REVS) { memmove(&s->revs[0], &s->revs[1], (REVS - 1) * sizeof s->revs[0]); s->nrevs--; }
    snprintf(s->revs[s->nrevs].h, sizeof s->revs[0].h, "%s", h);
    s->revs[s->nrevs].rev = -1;
    return &s->revs[s->nrevs++].rev;
}
static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
static char *b64_enc(const unsigned char *in, size_t n) {
    size_t i, o = 0;
    char *out = (char *)malloc(((n + 2) / 3) * 4 + 1);
    if (!out) return NULL;
    for (i = 0; i + 2 < n; i += 3) {
        unsigned v = ((unsigned)in[i] << 16) | ((unsigned)in[i + 1] << 8) | in[i + 2];
        out[o++] = B64[(v >> 18) & 63]; out[o++] = B64[(v >> 12) & 63]; out[o++] = B64[(v >> 6) & 63]; out[o++] = B64[v & 63];
    }
    if (i < n) {
        unsigned v = (unsigned)in[i] << 16;
        if (i + 1 < n) v |= (unsigned)in[i + 1] << 8;
        out[o++] = B64[(v >> 18) & 63]; out[o++] = B64[(v >> 12) & 63];
        out[o++] = i + 1 < n ? B64[(v >> 6) & 63] : '=';
        out[o++] = '=';
    }
    out[o] = 0;
    return out;
}
static int b64v(char c) {
    const char *p = c ? strchr(B64, c) : NULL;
    return p ? (int)(p - B64) : -1;
}
/* strict: length multiple of 4, padding only at the end */
static unsigned char *b64_dec(const char *in, size_t n, size_t *out_n) {
    size_t i, o = 0;
    unsigned char *out;
    if (n % 4) return NULL;
    out = (unsigned char *)malloc(n / 4 * 3 + 1);
    if (!out) return NULL;
    for (i = 0; i < n; i += 4) {
        int a = b64v(in[i]), b = b64v(in[i + 1]), c = in[i + 2] == '=' ? -2 : b64v(in[i + 2]), d = in[i + 3] == '=' ? -2 : b64v(in[i + 3]);
        int last = i + 4 == n;
        if (a < 0 || b < 0 || c == -1 || d == -1 || ((c == -2 || d == -2) && !last) || (c == -2 && d != -2)) { free(out); return NULL; }
        out[o++] = (unsigned char)((a << 2) | (b >> 4));
        if (c >= 0) out[o++] = (unsigned char)(((b & 15) << 4) | (c >> 2));
        if (d >= 0) out[o++] = (unsigned char)(((c & 3) << 6) | d);
    }
    *out_n = o;
    return out;
}

/* ------------------------------------------------------------------ protectors */
#if defined(_WIN32)
/* DPAPI lives in crypt32.dll, which is not in the product's static import set (system DLL gate of the Windows builds).
 * It is resolved at first use from %SystemRoot%\System32 only (LOAD_LIBRARY_SEARCH_SYSTEM32: never the application
 * directory or PATH). Unavailable -> no platform protector: the Agent stays memory-only (truthfully). PERSIST.md D-6. */
typedef BOOL (WINAPI *dpapi_fn)(DATA_BLOB *, LPCWSTR, DATA_BLOB *, PVOID, CRYPTPROTECT_PROMPTSTRUCT *, DWORD, DATA_BLOB *);
typedef BOOL (WINAPI *undpapi_fn)(DATA_BLOB *, LPWSTR *, DATA_BLOB *, PVOID, CRYPTPROTECT_PROMPTSTRUCT *, DWORD, DATA_BLOB *);
static dpapi_fn g_protect;
static undpapi_fn g_unprotect;
static int dpapi_resolve(void) {
    static int done;
    if (!done) {
        HMODULE m = LoadLibraryExW(L"crypt32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        done = 1;
        if (m) {
            g_protect = (dpapi_fn)(void (*)(void))GetProcAddress(m, "CryptProtectData");
            g_unprotect = (undpapi_fn)(void (*)(void))GetProcAddress(m, "CryptUnprotectData");
        }
        if (!g_protect || !g_unprotect) g_protect = NULL, g_unprotect = NULL;
    }
    return g_protect != NULL;
}
static int dpapi_entropy(const char *account_id, char *buf, size_t cap) {
    int n = snprintf(buf, cap, "%s|%s", BB_AGREC_FORMAT, account_id);
    return n > 0 && (size_t)n < cap ? n : -1;
}
static int dpapi_protect(void *u, const char *acc, const unsigned char *in, size_t n, unsigned char **out, size_t *out_n) {
    DATA_BLOB din, dout, ent;
    char e[200];
    int en = dpapi_entropy(acc, e, sizeof e);
    (void)u;
    if (en < 0 || n > 0xFFFFFFFFu) return BBF_E_ARG;
    din.pbData = (BYTE *)in; din.cbData = (DWORD)n;
    ent.pbData = (BYTE *)e; ent.cbData = (DWORD)en;
    if (!dpapi_resolve()) return BBF_E_UNSUPPORTED;
    if (!g_protect(&din, L"Blueberry Agent recovery", &ent, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &dout)) return BBF_E_IO;
    *out = (unsigned char *)malloc(dout.cbData ? dout.cbData : 1);
    if (!*out) { SecureZeroMemory(dout.pbData, dout.cbData); LocalFree(dout.pbData); return BBF_E_INTERNAL; }
    memcpy(*out, dout.pbData, dout.cbData);
    *out_n = dout.cbData;
    LocalFree(dout.pbData);
    return BBF_OK;
}
static int dpapi_unprotect(void *u, const char *acc, const unsigned char *in, size_t n, unsigned char **out, size_t *out_n) {
    DATA_BLOB din, dout, ent;
    char e[200];
    int en = dpapi_entropy(acc, e, sizeof e);
    (void)u;
    if (en < 0 || n > 0xFFFFFFFFu) return BBF_E_ARG;
    din.pbData = (BYTE *)in; din.cbData = (DWORD)n;
    ent.pbData = (BYTE *)e; ent.cbData = (DWORD)en;
    if (!dpapi_resolve()) return BBF_E_UNSUPPORTED;
    if (!g_unprotect(&din, NULL, &ent, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &dout)) return BBF_E_VERIFY;
    *out = (unsigned char *)malloc(dout.cbData + 1);
    if (!*out) { SecureZeroMemory(dout.pbData, dout.cbData); LocalFree(dout.pbData); return BBF_E_INTERNAL; }
    memcpy(*out, dout.pbData, dout.cbData);
    *out_n = dout.cbData;
    SecureZeroMemory(dout.pbData, dout.cbData);
    LocalFree(dout.pbData);
    return BBF_OK;
}
static const bb_agrec_protector k_dpapi = { "dpapi", NULL, dpapi_protect, dpapi_unprotect };
const bb_agrec_protector *bb_agrec_platform_protector(void) { return dpapi_resolve() ? &k_dpapi : NULL; }
#else
const bb_agrec_protector *bb_agrec_platform_protector(void) { return NULL; }
#endif

/* TEST ONLY: "TST1" + bytes XOR a SHA-256 keystream of the account. Reversible by anyone: no confidentiality. It binds
 * the bytes to the account (another account's keystream yields bytes that fail the payload digest). */
static void tst_xor(const char *acc, const unsigned char *in, unsigned char *out, size_t n) {
    size_t i;
    uint8_t blk[32];
    for (i = 0; i < n; i++) {
        if (i % 32 == 0) {
            bbf_sha256_ctx c;
            char ctr[32];
            snprintf(ctr, sizeof ctr, "|%lu", (unsigned long)(i / 32));
            bbf_sha256_init(&c);
            bbf_sha256_update(&c, "blueberry-agent-recovery-test|", 30);
            bbf_sha256_update(&c, acc, strlen(acc));
            bbf_sha256_update(&c, ctr, strlen(ctr));
            bbf_sha256_final(&c, blk);
        }
        out[i] = in[i] ^ blk[i % 32];
    }
}
static int tst_protect(void *u, const char *acc, const unsigned char *in, size_t n, unsigned char **out, size_t *out_n) {
    (void)u;
    *out = (unsigned char *)malloc(n + 4);
    if (!*out) return BBF_E_INTERNAL;
    memcpy(*out, "TST1", 4);
    tst_xor(acc, in, *out + 4, n);
    *out_n = n + 4;
    return BBF_OK;
}
static int tst_unprotect(void *u, const char *acc, const unsigned char *in, size_t n, unsigned char **out, size_t *out_n) {
    (void)u;
    if (n < 4 || memcmp(in, "TST1", 4)) return BBF_E_VERIFY;
    *out = (unsigned char *)malloc(n - 4 + 1);
    if (!*out) return BBF_E_INTERNAL;
    tst_xor(acc, in + 4, *out, n - 4);
    *out_n = n - 4;
    return BBF_OK;
}
static const bb_agrec_protector k_test = { "test-only-not-protected", NULL, tst_protect, tst_unprotect };
const bb_agrec_protector *bb_agrec_test_protector(void) { return &k_test; }

/* ------------------------------------------------------------------ store */
bb_agrec *bb_agrec_open(const char *dir, const bb_agrec_protector *protector, bbf_error *err) {
    bb_agrec *s;
    int rc;
    if (!dir || !dir[0] || strlen(dir) > 900) { bbf_err(err, BBF_E_ARG, "agent", "recovery directory"); return NULL; }
    if (!protector) protector = bb_agrec_platform_protector();
    if (!protector || !protector->protect || !protector->unprotect || !protector->name) {
        bbf_err(err, BBF_E_UNSUPPORTED, "agent", "no protected local storage on this platform: Agent recovery stays in memory");
        return NULL;
    }
    rc = bbf_mkdirs(dir);
    if (rc != BBF_OK) { bbf_err(err, rc, "agent", "cannot create the recovery directory"); return NULL; }
    s = (bb_agrec *)calloc(1, sizeof *s);
    if (!s) { bbf_err(err, BBF_E_INTERNAL, "agent", "out of memory"); return NULL; }
    snprintf(s->dir, sizeof s->dir, "%s", dir);
    s->p = *protector;
    return s;
}
void bb_agrec_close(bb_agrec *s) { free(s); }

static int file_for(const bb_agrec *s, const char *account_id, const char *ext, char *out, size_t cap) {
    char h[33], name[48];
    acc_hash(account_id, NULL, h);
    snprintf(name, sizeof name, "%s.%s", h, ext);
    return bbf_path_join(out, cap, s->dir, name);
}
int bb_agrec_path(const bb_agrec *s, const char *account_id, char *out, size_t cap) {
    if (!s || !account_id || !out) return BBF_E_ARG;
    return file_for(s, account_id, "agrec", out, cap);
}
int64_t bb_agrec_rev(const bb_agrec *s, const char *account_id) {
    char h[33];
    int64_t *r;
    if (!s || !account_id) return -1;
    acc_hash(account_id, NULL, h);
    r = rev_slot((bb_agrec *)s, h, 0);
    return r ? *r : -1;
}

static int lock_account(bb_agrec *s, const char *account_id, bbf_file_lock **l) {
    char p[1100];
    bbf_error e;
    if (file_for(s, account_id, "lock", p, sizeof p) != BBF_OK) return BBF_E_ARG;
    return bbf_file_lock_acquire(p, 0, l, &e);
}

/* sets a file aside beside itself; never deletes it */
static void set_aside(const char *path) {
    char dst[1200];
    int i;
    for (i = 0; i < 8; i++) {
        snprintf(dst, sizeof dst, "%s.set-aside-%lld%s%d", path, (long long)bbf_unix_ms(), i ? "-" : "", i);
        if (bbf_rename_noreplace(path, dst) != BBF_E_CONFLICT) return;
    }
}

/* reads and verifies the file. 1: newer format; 0: ok (*plain set, *rev); <0: BBF_E_NOT_FOUND, BBF_E_VERIFY (corrupt,
 * *foreign = 1 when it names another account), I/O */
static int read_verified(bb_agrec *s, const char *account_id, const char *path, unsigned char **plain, size_t *plen,
                         int64_t *rev, int *foreign) {
    char *raw = NULL, full[65], dig[65];
    size_t rawn = 0, bn = 0, pn = 0;
    bj_doc *d;
    bbf_error e;
    const bj_val *o;
    const char *fmt, *acc, *prot, *psha, *pay;
    unsigned char *blob, *pt = NULL;
    uint64_t sz = 0;
    int rc;
    *plain = NULL;
    *plen = 0;
    *rev = -1;
    *foreign = 0;
    rc = bbf_path_is_link(path);
    if (rc == BBF_E_NOT_FOUND) return BBF_E_NOT_FOUND;
    if (rc != 0) return BBF_E_VERIFY;   /* a link, or cannot be inspected: never followed */
    {
        bbf_file *f = NULL;
        if (bbf_file_open(path, BBF_FILE_READ, 0, &f, &e) != BBF_OK) return BBF_E_IO;
        bbf_file_size(f, &sz);
        bbf_file_close(f);
        if (sz > ENVELOPE_MAX) return BBF_E_VERIFY;
    }
    rc = bbf_read_file(path, &raw, &rawn);
    if (rc == BBF_E_NOT_FOUND) return rc;
    if (rc != BBF_OK) return BBF_E_IO;
    d = bj_parse(raw, rawn, 4, &e);
    if (!d) { bbf_free(raw); return BBF_E_VERIFY; }
    o = bj_root(d);
    fmt = bj_str(bj_get(o, "format"));
    if (bj_is(o, BJ_OBJ) && fmt && !strncmp(fmt, "blueberry.agent.recovery.v", 26) && strcmp(fmt, BB_AGREC_FORMAT)) {
        int newer = atoi(fmt + 26) > 1;
        bj_free(d);
        bbf_free(raw);
        return newer ? 1 : BBF_E_VERIFY;
    }
    acc = bj_str(bj_get(o, "account"));
    prot = bj_str(bj_get(o, "protection"));
    psha = bj_str(bj_get(o, "payload_sha256"));
    pay = bj_str(bj_get(o, "payload"));
    acc_hash(account_id, full, NULL);
    if (!bj_is(o, BJ_OBJ) || !fmt || !acc || !prot || !psha || !pay || !bj_int(bj_get(o, "rev"), rev) || *rev < 1) {
        bj_free(d); bbf_free(raw); return BBF_E_VERIFY;
    }
    if (strcmp(acc, full)) { *foreign = 1; bj_free(d); bbf_free(raw); return BBF_E_VERIFY; }
    if (strcmp(prot, s->p.name)) { bj_free(d); bbf_free(raw); return BBF_E_VERIFY; }
    blob = b64_dec(pay, strlen(pay), &bn);
    if (!blob) { bj_free(d); bbf_free(raw); return BBF_E_VERIFY; }
    rc = s->p.unprotect(s->p.user, account_id, blob, bn, &pt, &pn);
    free(blob);
    if (rc != BBF_OK || pn > BB_AGREC_MAX_PAYLOAD) { free(pt); bj_free(d); bbf_free(raw); return BBF_E_VERIFY; }
    bbf_sha256_hex(pt, pn, dig);
    if (strcmp(dig, psha)) { memset(pt, 0, pn); free(pt); bj_free(d); bbf_free(raw); return BBF_E_VERIFY; }
    bj_free(d);
    bbf_free(raw);
    pt[pn] = 0;
    *plain = pt;
    *plen = pn;
    return 0;
}

int bb_agrec_load(bb_agrec *s, const char *account_id, char **json, size_t *len, bb_agrec_status *status) {
    char path[1100], h[33];
    unsigned char *pt;
    size_t pn;
    int64_t rev, *slot;
    int foreign, rc;
    bbf_file_lock *l = NULL;
    bb_agrec_status z;
    if (!status) status = &z;
    *status = BB_AGREC_NONE;
    if (json) *json = NULL;
    if (len) *len = 0;
    if (!s || !account_id || !json) return BBF_E_ARG;
    if (file_for(s, account_id, "agrec", path, sizeof path) != BBF_OK) return BBF_E_ARG;
    acc_hash(account_id, NULL, h);
    rc = lock_account(s, account_id, &l);
    if (rc != BBF_OK) return rc == BBF_E_BUSY ? BBF_E_BUSY : rc;
    rc = read_verified(s, account_id, path, &pt, &pn, &rev, &foreign);
    slot = rev_slot(s, h, 1);
    if (rc == 1) { *slot = -2; bbf_file_unlock(l); *status = BB_AGREC_NEWER; return BBF_E_INCOMPATIBLE; }
    if (rc == BBF_E_NOT_FOUND) { *slot = 0; bbf_file_unlock(l); return BBF_E_NOT_FOUND; }
    if (rc == BBF_E_VERIFY) {
        set_aside(path);   /* kept beside, never deleted; the account starts with nothing restored */
        *slot = 0;
        bbf_file_unlock(l);
        *status = foreign ? BB_AGREC_FOREIGN : BB_AGREC_CORRUPT;
        return BBF_E_VERIFY;
    }
    if (rc != 0) { bbf_file_unlock(l); return rc; }
    *slot = rev;
    bbf_file_unlock(l);
    *json = (char *)pt;
    if (len) *len = pn;
    *status = BB_AGREC_LOADED;
    return BBF_OK;
}

int bb_agrec_save(bb_agrec *s, const char *account_id, const char *json, size_t len) {
    char path[1100], h[33], full[65], dig[65], head[512];
    unsigned char *blob = NULL;
    size_t bn = 0, hn;
    char *b64 = NULL, *out = NULL;
    int64_t *slot, disk_rev = 0;
    int rc;
    bbf_file_lock *l = NULL;
    if (!s || !account_id || !json) return BBF_E_ARG;
    if (len > BB_AGREC_MAX_PAYLOAD) return BBF_E_ARG;
    if (file_for(s, account_id, "agrec", path, sizeof path) != BBF_OK) return BBF_E_ARG;
    acc_hash(account_id, full, h);
    slot = rev_slot(s, h, 1);
    if (*slot == -2) return BBF_E_INCOMPATIBLE;   /* a newer build's file: never overwritten */
    rc = lock_account(s, account_id, &l);
    if (rc != BBF_OK) return rc == BBF_E_BUSY ? BBF_E_BUSY : rc;
    {   /* the revision on disk now (stale-writer check) */
        unsigned char *pt = NULL;
        size_t pn = 0;
        int foreign = 0;
        int64_t r = -1;
        int vr = read_verified(s, account_id, path, &pt, &pn, &r, &foreign);
        if (pt) { memset(pt, 0, pn); free(pt); }
        if (vr == 1) { *slot = -2; bbf_file_unlock(l); return BBF_E_INCOMPATIBLE; }
        if (vr == 0) disk_rev = r;
        else if (vr == BBF_E_VERIFY) { set_aside(path); disk_rev = 0; }
        else if (vr != BBF_E_NOT_FOUND) { bbf_file_unlock(l); return vr; }
        if (*slot < 0 ? disk_rev != 0 : disk_rev != *slot) {
            bbf_file_unlock(l);
            return BBF_E_CONFLICT;   /* another writer moved it on (or this store never read it): merge first */
        }
    }
    rc = s->p.protect(s->p.user, account_id, (const unsigned char *)json, len, &blob, &bn);
    if (rc != BBF_OK) { bbf_file_unlock(l); return rc; }
    b64 = b64_enc(blob, bn);
    free(blob);
    if (!b64) { bbf_file_unlock(l); return BBF_E_INTERNAL; }
    bbf_sha256_hex(json, len, dig);
    hn = (size_t)snprintf(head, sizeof head,
                          "{\"format\":\"%s\",\"rev\":%lld,\"account\":\"%s\",\"protection\":\"%s\",\"payload_sha256\":\"%s\",\"payload\":\"",
                          BB_AGREC_FORMAT, (long long)(disk_rev + 1), full, s->p.name, dig);
    out = (char *)malloc(hn + strlen(b64) + 4);
    if (!out) { free(b64); bbf_file_unlock(l); return BBF_E_INTERNAL; }
    memcpy(out, head, hn);
    memcpy(out + hn, b64, strlen(b64));
    memcpy(out + hn + strlen(b64), "\"}\n", 4);
    bbf_crash_point("agent.recovery.before_write");
    rc = bbf_write_file_atomic(path, out, strlen(out));
    free(b64);
    free(out);
    if (rc == BBF_OK) *slot = disk_rev + 1;
    bbf_file_unlock(l);
    bbf_crash_point("agent.recovery.after_write");
    return rc;
}

int bb_agrec_set_aside(bb_agrec *s, const char *account_id) {
    char path[1100], h[33];
    bbf_file_lock *l = NULL;
    int rc;
    if (!s || !account_id) return BBF_E_ARG;
    if (file_for(s, account_id, "agrec", path, sizeof path) != BBF_OK) return BBF_E_ARG;
    rc = lock_account(s, account_id, &l);
    if (rc != BBF_OK) return rc;
    if (bbf_path_is_link(path) != BBF_E_NOT_FOUND) set_aside(path);
    bbf_file_unlock(l);
    acc_hash(account_id, NULL, h);
    *rev_slot(s, h, 1) = 0;
    return BBF_OK;
}

int bb_agrec_purge(bb_agrec *s, const char *account_id) {
    char path[1100], h[33];
    int rc;
    bbf_file_lock *l = NULL;
    int64_t *slot;
    if (!s || !account_id) return BBF_E_ARG;
    if (file_for(s, account_id, "agrec", path, sizeof path) != BBF_OK) return BBF_E_ARG;
    rc = lock_account(s, account_id, &l);
    if (rc != BBF_OK) return rc;
    rc = bbf_remove(path);
    bbf_file_unlock(l);
    acc_hash(account_id, NULL, h);
    slot = rev_slot(s, h, 1);
    *slot = 0;
    return rc == BBF_E_NOT_FOUND ? BBF_OK : rc;
}
