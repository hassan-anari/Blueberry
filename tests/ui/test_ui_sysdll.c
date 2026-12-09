/* B-UI: secure system DLL resolution (CUI patch 0005, BB-CUI-SEC-01). Owner: B-UI.
 * Every DLL the UI loads at run time (UIAutomationCore, shcore, opengl32, combase, CoreMessaging) goes through
 * cui_win32_load_system_dll: LoadLibraryExW(name, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32), then the resolved module path
 * must be <System32>\<name>, else it is released and NULL is returned; there is no LoadLibraryW fallback.
 * Everywhere: the pure name and path checks. On Windows, with a planted copy of a probe DLL named
 * UIAutomationCore.dll in a directory on the DLL search path (SetDllDirectoryW):
 *   - the secure loader still returns the System32 module (no probe export, the UIA exports present);
 *   - a DLL that exists only outside System32 is refused, although unrestricted LoadLibraryW finds it;
 *   - once an impostor with the same name is resident, the secure loader refuses it (fail closed);
 *   - names with a directory, drive or no .dll suffix are refused before any load. */
#include "cui/cui_sysdll.h"
#include "bbf_check.h"
#include <stdio.h>
#include <string.h>

static void pure_checks(void) {
    const wchar_t *sys = L"C:\\Windows\\system32";
    CHECK(cui_sysdll_name_ok(L"UIAutomationCore.dll"));
    CHECK(cui_sysdll_name_ok(L"shcore.DLL"));
    CHECK(!cui_sysdll_name_ok(NULL));
    CHECK(!cui_sysdll_name_ok(L""));
    CHECK(!cui_sysdll_name_ok(L".dll"));
    CHECK(!cui_sysdll_name_ok(L"UIAutomationCore"));
    CHECK(!cui_sysdll_name_ok(L"UIAutomationCore.exe"));
    CHECK(!cui_sysdll_name_ok(L"..\\UIAutomationCore.dll"));
    CHECK(!cui_sysdll_name_ok(L"sub/UIAutomationCore.dll"));
    CHECK(!cui_sysdll_name_ok(L"C:UIAutomationCore.dll"));
    CHECK(!cui_sysdll_name_ok(L"C:\\Windows\\System32\\UIAutomationCore.dll"));
    CHECK(!cui_sysdll_name_ok(L"ui automation.dll"));
    CHECK(!cui_sysdll_name_ok(L"a..dll"));
    CHECK(cui_sysdll_path_is(sys, L"UIAutomationCore.dll", L"C:\\Windows\\system32\\UIAutomationCore.dll"));
    CHECK(cui_sysdll_path_is(sys, L"UIAutomationCore.dll", L"c:\\WINDOWS\\SYSTEM32\\uiautomationcore.DLL"));
    CHECK(cui_sysdll_path_is(L"C:\\Windows\\system32\\", L"shcore.dll", L"C:\\Windows\\system32\\shcore.dll"));
    CHECK(cui_sysdll_path_is(sys, L"shcore.dll", L"\\\\?\\C:\\Windows\\system32\\shcore.dll"));
    CHECK(!cui_sysdll_path_is(sys, L"shcore.dll", L"C:\\Windows\\system32\\sub\\shcore.dll"));
    CHECK(!cui_sysdll_path_is(sys, L"shcore.dll", L"C:\\Windows\\system32evil\\shcore.dll"));
    CHECK(!cui_sysdll_path_is(sys, L"shcore.dll", L"C:\\Windows\\system3\\shcore.dll"));
    CHECK(!cui_sysdll_path_is(sys, L"shcore.dll", L"C:\\Windows\\SysWOW64\\shcore.dll"));
    CHECK(!cui_sysdll_path_is(sys, L"shcore.dll", L"C:\\app\\shcore.dll"));
    CHECK(!cui_sysdll_path_is(sys, L"shcore.dll", L"C:\\Windows\\system32\\shcore.dll.bak"));
    CHECK(!cui_sysdll_path_is(sys, L"shcore.dll", L"C:\\Windows\\system32\\xhcore.dll"));
    CHECK(!cui_sysdll_path_is(sys, L"shcore.dll", L"D:\\Windows\\system32\\shcore.dll"));
    CHECK(!cui_sysdll_path_is(sys, L"..\\shcore.dll", L"C:\\Windows\\shcore.dll"));
    CHECK(!cui_sysdll_path_is(L"", L"shcore.dll", L"\\shcore.dll"));
    CHECK(!cui_sysdll_path_is(NULL, L"shcore.dll", L"C:\\Windows\\system32\\shcore.dll"));
}

#ifdef _WIN32
static wchar_t g_sys[MAX_PATH + 1];

static int module_in_system32(HMODULE h, const wchar_t *name) {
    wchar_t p[4096];
    DWORD n = GetModuleFileNameW(h, p, 4096);
    if (!n || n >= 4096) return 0;
    printf("  %ls -> %ls\n", name, p);
    return cui_sysdll_path_is(g_sys, name, p);
}

static void windows_checks(void) {
    wchar_t probe[MAX_PATH], plant[MAX_PATH], dst[MAX_PATH], *slash;
    const wchar_t *sys_names[] = { L"UIAutomationCore.dll", L"shcore.dll", L"opengl32.dll", L"combase.dll",
                                   L"CoreMessaging.dll" };
    HMODULE h, ctl;
    size_t i;
    CHECK(GetSystemDirectoryW(g_sys, MAX_PATH + 1) > 0);
    CHECK(MultiByteToWideChar(CP_UTF8, 0, BB_SYSDLL_PROBE, -1, probe, MAX_PATH) > 0);
    CHECK(GetModuleFileNameW(NULL, plant, MAX_PATH) > 0);
    slash = wcsrchr(plant, L'\\');
    if (!slash) { CHECK(slash != NULL); return; }
    wcscpy(slash + 1, L"sysdll_plant");
    CreateDirectoryW(plant, NULL);
    swprintf(dst, MAX_PATH, L"%ls\\UIAutomationCore.dll", plant);
    CHECK(CopyFileW(probe, dst, FALSE));
    swprintf(dst, MAX_PATH, L"%ls\\bb_sysdll_probe.dll", plant);
    CHECK(CopyFileW(probe, dst, FALSE));
    CHECK(SetDllDirectoryW(plant));     /* the planted directory is now searched before System32 by LoadLibraryW */

    /* bad names: refused before any load */
    SetLastError(0);
    CHECK(cui_win32_load_system_dll(L"..\\UIAutomationCore.dll") == NULL);
    CHECK_EQ_INT(GetLastError(), ERROR_INVALID_PARAMETER);
    CHECK(cui_win32_load_system_dll(L"C:\\Windows\\System32\\UIAutomationCore.dll") == NULL);
    CHECK(cui_win32_load_system_dll(L"UIAutomationCore") == NULL);

    /* 1. the real UIAutomationCore from System32 despite the plant */
    printf("  UIAutomationCore resident before: %s\n", GetModuleHandleW(L"UIAutomationCore.dll") ? "yes" : "no");
    h = cui_win32_load_system_dll(L"UIAutomationCore.dll");
    CHECK(h != NULL);
    if (h) {
        CHECK(module_in_system32(h, L"UIAutomationCore.dll"));
        CHECK(GetProcAddress(h, "UiaReturnRawElementProvider") != NULL);
        CHECK(GetProcAddress(h, "UiaHostProviderFromHwnd") != NULL);
        CHECK(GetProcAddress(h, "bb_sysdll_probe_marker") == NULL);
    }

    /* 2. every system DLL the UI loads resolves to System32 */
    for (i = 0; i < sizeof sys_names / sizeof *sys_names; i++) {
        HMODULE m = cui_win32_load_system_dll(sys_names[i]);
        CHECK(m != NULL);
        if (m) { CHECK(module_in_system32(m, sys_names[i])); FreeLibrary(m); }
    }

    /* 3. a DLL that exists only outside System32: refused, though unrestricted search finds it */
    SetLastError(0);
    CHECK(cui_win32_load_system_dll(L"bb_sysdll_probe.dll") == NULL);
    CHECK(GetLastError() != 0);
    CHECK(GetModuleHandleW(L"bb_sysdll_probe.dll") == NULL);
    ctl = LoadLibraryW(L"bb_sysdll_probe.dll");               /* control: the unsafe call the patch removed */
    CHECK(ctl != NULL);
    if (ctl) {
        CHECK(GetProcAddress(ctl, "bb_sysdll_probe_marker") != NULL);
        /* 4. resident impostor of the same name: still refused (path check), and its count is left alone */
        CHECK(cui_win32_load_system_dll(L"bb_sysdll_probe.dll") == NULL);
        CHECK(GetModuleHandleW(L"bb_sysdll_probe.dll") == ctl);
        FreeLibrary(ctl);
    }

    /* 5. resident impostor named UIAutomationCore.dll (only when the real one can be unloaded first) */
    if (h) FreeLibrary(h);
    if (GetModuleHandleW(L"UIAutomationCore.dll") == NULL) {
        ctl = LoadLibraryW(L"UIAutomationCore.dll");
        CHECK(ctl != NULL);
        if (ctl) {
            int planted = GetProcAddress(ctl, "bb_sysdll_probe_marker") != NULL;
            printf("  unrestricted LoadLibraryW(UIAutomationCore.dll) picked the %s copy\n",
                   planted ? "PLANTED" : "System32");
            /* the attack the old code was open to; if Windows ever resolves the System32 copy here, the
             * secure loader must still return a System32 module */
            if (planted) CHECK(cui_win32_load_system_dll(L"UIAutomationCore.dll") == NULL);
            else {
                HMODULE again = cui_win32_load_system_dll(L"UIAutomationCore.dll");
                CHECK(again != NULL && module_in_system32(again, L"UIAutomationCore.dll"));
                if (again) FreeLibrary(again);
            }
            FreeLibrary(ctl);
        }
    } else {
        printf("  SKIP impostor-resident case: UIAutomationCore.dll stays loaded by another module\n");
    }
    SetDllDirectoryW(NULL);
}
#endif

int main(void) {
    pure_checks();
#ifdef _WIN32
    windows_checks();
#else
    printf("  (Windows loader checks run on Windows only)\n");
#endif
    return CHECK_DONE("test_ui_sysdll");
}
