/* PRV-R09-D02 B/C — operating-system preflight of a preparation recipe (see src/prep/api/bb_prep.h). Owner: PRV-R09.
 * Runs before any download. Windows path limits and the Microsoft Visual C++ runtime the conversion toolchain needs.
 * Nothing here installs, elevates or redirects anything: it answers OK or an actionable refusal. */
#include "prep_internal.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif

#define WIN_MAX_PATH 259u      /* MAX_PATH - 1 (terminator) */
#define WIN_MAX_CWD 258u       /* SetCurrentDirectory / lpCurrentDirectory: MAX_PATH - 2 */
/* fixed parts of the layout (prep.c): "/env/<12>/w/<16>/" and "/env/<12>/py/python.exe" and "/j/<12>/" */
#define LAYOUT_WHEEL (5u + 12u + 3u + 16u + 1u)
#define LAYOUT_INTERP (5u + 12u + 4u + 10u)
#define LAYOUT_JOB (3u + 12u + 1u)
#define JOB_WORK_DEFAULT 64u   /* out/<package>.zip.tmp and the step's own files unless the recipe states work_path_chars */

static int g_test_long = -1, g_test_enforce = -1, g_test_redist_set = 0;
static char g_test_redist[32];

#ifdef BBF_PREP_TEST_SEAMS
void bbf_prep__test_os_policy(int long_paths_enabled, int enforce_windows_paths, const char *redist_version) {
    g_test_long = long_paths_enabled;
    g_test_enforce = enforce_windows_paths;
    g_test_redist_set = redist_version != NULL;
    g_test_redist[0] = 0;
    if (redist_version) bbf_strlcpy(g_test_redist, redist_version, sizeof g_test_redist);
}
#endif

static int long_paths_enabled(void) {
    if (g_test_long >= 0) return g_test_long;
#ifdef _WIN32
    {
        DWORD v = 0, sz = sizeof v;
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\FileSystem", L"LongPathsEnabled",
                         RRF_RT_REG_DWORD, NULL, &v, &sz) == ERROR_SUCCESS)
            return v == 1;
    }
#endif
    return 0;
}
static int enforce_windows_paths(void) {
    if (g_test_enforce >= 0) return g_test_enforce;
#ifdef _WIN32
    return 1;
#else
    return 0;
#endif
}

static size_t max_rel(const cJSON *arr, const char *key) {
    const cJSON *x;
    size_t m = 0;
    cJSON_ArrayForEach(x, arr) {
        const char *s = key ? (cJSON_IsString(cJSON_GetObjectItemCaseSensitive(x, key)) ? cJSON_GetObjectItemCaseSensitive(x, key)->valuestring : NULL)
                            : (cJSON_IsString(x) ? x->valuestring : x->string);
        if (s && strlen(s) > m) m = strlen(s);
    }
    return m;
}

int prep_os_path_preflight(const char *work_root, const cJSON *recipe, const cJSON *toolchain, const cJSON *sources_obj,
                           bbf_error *err) {
    size_t root = strlen(work_root), deep_job, deep_tc = 0, cwd, interp, deepest, src = 0, dl, budget;
    const cJSON *s;
    int lp;
    if (!enforce_windows_paths()) return BBF_OK;
    /* the job folder: src/<repo-relative sources>, <download destinations>, out/<manifest>, plus the step's own files */
    cJSON_ArrayForEach(s, cJSON_GetObjectItemCaseSensitive(recipe, "sources")) if (cJSON_IsString(s) && strlen(s->valuestring) > src) src = strlen(s->valuestring);
    (void)sources_obj;
    dl = max_rel(cJSON_GetObjectItemCaseSensitive(recipe, "downloads"), "dest");
    {
        const cJSON *wp = cJSON_GetObjectItemCaseSensitive(recipe, "work_path_chars");
        size_t work = cJSON_IsNumber(wp) ? (size_t)wp->valuedouble : JOB_WORK_DEFAULT, m = src + 4u;   /* "src/" + source */
        if (dl > m) m = dl;
        if (work > m) m = work;
        deep_job = root + LAYOUT_JOB + m;
    }
    if (toolchain) {
        const cJSON *mp = cJSON_GetObjectItemCaseSensitive(toolchain, "max_path_chars");
        deep_tc = root + LAYOUT_WHEEL + (size_t)(cJSON_IsNumber(mp) ? mp->valuedouble : 0);
    }
    cwd = root + LAYOUT_JOB + 3u;               /* j/<12>/src */
    interp = root + LAYOUT_INTERP;
    deepest = deep_job > deep_tc ? deep_job : deep_tc;
    lp = long_paths_enabled();
    /* hard limits: hold even with long paths enabled */
    if (cwd > WIN_MAX_CWD || interp > WIN_MAX_PATH) {
        size_t a = WIN_MAX_CWD - (LAYOUT_JOB + 3u), b = WIN_MAX_PATH - LAYOUT_INTERP;
        return bbf_err(err, BBF_E_INCOMPATIBLE, "prep",
                       "the data folder path is too long for model preparation on Windows (preparation folder %u characters; "
                       "it may have at most %u, even with Windows long paths). Choose a data folder with a shorter path; "
                       "nothing was downloaded", (unsigned)root, (unsigned)(a < b ? a : b));
    }
    if (deepest > WIN_MAX_PATH && !lp) {
        budget = root - (deepest - WIN_MAX_PATH);
        return bbf_err(err, BBF_E_INCOMPATIBLE, "prep",
                       "model preparation needs paths up to %u characters under this data folder, beyond the Windows limit of "
                       "260. Enable Windows long paths (LongPathsEnabled, needs an administrator) or use a data folder whose "
                       "preparation folder is at most %u characters (now %u); nothing was downloaded",
                       (unsigned)deepest, (unsigned)budget, (unsigned)root);
    }
    return BBF_OK;
}

static int ver_ge(unsigned a1, unsigned a2, unsigned b1, unsigned b2) { return a1 > b1 || (a1 == b1 && a2 >= b2); }

/* installed version of one system DLL as major.minor; 0 when absent */
static int dll_version(const char *dll, unsigned *maj, unsigned *min) {
    *maj = *min = 0;
    if (g_test_redist_set) {
        if (!g_test_redist[0]) return 0;
        return sscanf(g_test_redist, "%u.%u", maj, min) == 2;
    }
#ifdef _WIN32
    {
        wchar_t sys[MAX_PATH], path[MAX_PATH + 64], wdll[64];
        DWORD h = 0, sz;
        UINT n = 0;
        void *buf;
        VS_FIXEDFILEINFO *fi = NULL;
        int ok = 0;
        if (!GetSystemDirectoryW(sys, MAX_PATH)) return 0;
        if (!MultiByteToWideChar(CP_UTF8, 0, dll, -1, wdll, 64)) return 0;
        _snwprintf(path, sizeof path / sizeof path[0], L"%ls\\%ls", sys, wdll);
        path[sizeof path / sizeof path[0] - 1] = 0;
        sz = GetFileVersionInfoSizeW(path, &h);
        if (!sz || !(buf = malloc(sz))) return 0;
        if (GetFileVersionInfoW(path, 0, sz, buf) && VerQueryValueW(buf, L"\\", (void **)&fi, &n) && fi && n >= sizeof *fi) {
            *maj = HIWORD(fi->dwFileVersionMS); *min = LOWORD(fi->dwFileVersionMS); ok = 1;
        }
        free(buf);
        return ok;
    }
#else
    (void)dll;
    return 0;
#endif
}

int prep_os_system_preflight(const cJSON *toolchain, bbf_error *err) {
    const cJSON *req;
    if (!toolchain) return BBF_OK;
    cJSON_ArrayForEach(req, cJSON_GetObjectItemCaseSensitive(toolchain, "system_requirements")) {
        const cJSON *d, *mv = cJSON_GetObjectItemCaseSensitive(req, "min_version"), *u = cJSON_GetObjectItemCaseSensitive(req, "official_url"),
                    *nm = cJSON_GetObjectItemCaseSensitive(req, "name");
        unsigned m1 = 0, m2 = 0;
        if (!cJSON_IsString(mv) || sscanf(mv->valuestring, "%u.%u", &m1, &m2) != 2)
            return bbf_err(err, BBF_E_FORMAT, "prep", "malformed system requirement");
        if (!g_test_redist_set && !enforce_windows_paths()) continue;   /* only Windows hosts run the toolchain */
        cJSON_ArrayForEach(d, cJSON_GetObjectItemCaseSensitive(req, "dlls")) {
            unsigned v1, v2;
            if (!cJSON_IsString(d)) continue;
            if (!dll_version(d->valuestring, &v1, &v2) || !ver_ge(v1, v2, m1, m2))
                return bbf_err(err, BBF_E_DEPENDENCY, "prep",
                               "%s %u.%u or newer is required (%s %s). Install it from Microsoft (%s), then prepare again; "
                               "Blueberry does not install it and nothing was downloaded",
                               cJSON_IsString(nm) ? nm->valuestring : "Microsoft Visual C++ Redistributable (x64)", m1, m2,
                               d->valuestring, v1 || v2 ? "is older" : "is missing",
                               cJSON_IsString(u) ? u->valuestring : "https://aka.ms/vc14/vc_redist.x64.exe");
        }
    }
    return BBF_OK;
}
