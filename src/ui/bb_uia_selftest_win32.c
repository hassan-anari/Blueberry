/* BB_UI_SELFTEST: in-process UI Automation client walk of the real window (owner: B-UI, Windows only).
 * Runs on a worker thread while the UI thread keeps drawing frames, exactly like an external client such as Narrator:
 * IUIAutomation::ElementFromHandle on the window, FindAll(descendants), then per element Name, ControlType,
 * IsKeyboardFocusable and the patterns a control should support. Results go to a TSV beside the screenshots and one
 * summary line. This proves the provider answers a real UIA client; it does not replace a Narrator session.
 * PH04-DISC-I01: a walk may also INVOKE one control the way an external client does (bb_uia_walk_start_invoke): the
 * first CUI Button whose UIA Name equals the requested UTF-8 name gets IUIAutomationInvokePattern::Invoke from this
 * client thread; the provider queues it and the app applies it on its next frame. The walk then passes only when the
 * control was found and Invoke returned S_OK; the TSV gets a "# invoke" line with the name, matches and HRESULT. */
#if defined(_WIN32)
#define COBJMACROS
#define CINTERFACE
#include <windows.h>
#include <ole2.h>
#include <oleauto.h>
#include <uiautomationclient.h>
#include <stdio.h>
#include <string.h>

static const CLSID BB_CLSID_CUIAutomation = { 0xff48dba4, 0x60ef, 0x4201, { 0xaa, 0x87, 0x54, 0x10, 0x3e, 0xef, 0x59, 0x4e } };
static const IID BB_IID_IUIAutomation = { 0x30cbe57d, 0xd9d0, 0x452a, { 0xab, 0x13, 0x7a, 0xc5, 0xac, 0x48, 0x25, 0xee } };
static const IID BB_IID_IUIAutomationInvokePattern = { 0xfb377fbe, 0x8ea6, 0x46d5, { 0x9c, 0x73, 0x64, 0x99, 0x64, 0x2d, 0x30, 0x59 } };

typedef struct bb_uia_walk {
    HWND hwnd;
    char tsv[520];
    int elements, cui_elements, focusable, focusable_named, buttons, invokable, edits, text_pattern;
    int ok;
    char invoke[400];          /* "" = walk only */
    int inv_matches, invoked;
    long inv_hr;
} bb_uia_walk;

static void utf8(BSTR b, char *out, int cap) {
    out[0] = 0;
    if (b) WideCharToMultiByte(CP_UTF8, 0, b, -1, out, cap, NULL, NULL);
}

static DWORD WINAPI walk_thread(LPVOID arg) {
    bb_uia_walk *w = (bb_uia_walk *)arg;
    IUIAutomation *uia = NULL;
    IUIAutomationElement *root = NULL;
    IUIAutomationCondition *all = NULL;
    IUIAutomationElementArray *arr = NULL;
    FILE *f = NULL;
    IUIAutomationElement *target = NULL;
    int tries, n = 0, i;
    if (FAILED(CoInitializeEx(NULL, COINIT_MULTITHREADED))) return 0;
    if (FAILED(CoCreateInstance(&BB_CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &BB_IID_IUIAutomation, (void **)&uia))) goto done;
    if (FAILED(IUIAutomation_ElementFromHandle(uia, w->hwnd, &root)) || !root) goto done;
    if (FAILED(IUIAutomation_CreateTrueCondition(uia, &all))) goto done;
    for (tries = 0; tries < 40; tries++) {   /* the tree is built from the first frame after the first request */
        if (arr) { IUIAutomationElementArray_Release(arr); arr = NULL; }
        if (SUCCEEDED(IUIAutomationElement_FindAll(root, TreeScope_Descendants, all, &arr)) && arr &&
            SUCCEEDED(IUIAutomationElementArray_get_Length(arr, &n)) && n > 10)
            break;
        Sleep(100);
    }
    if (!arr) goto done;
    f = fopen(w->tsv, "wb");
    if (f) fprintf(f, "# index\tframework\tcontrol_type\tfocusable\tinvoke\ttoggle\tvalue\ttext\tname\n");
    for (i = 0; i < n; i++) {
        IUIAutomationElement *e = NULL;
        BSTR name = NULL, fw = NULL;
        char fws[32];
        int ours;
        CONTROLTYPEID ct = 0;
        BOOL foc = FALSE;
        IUnknown *pi = NULL, *pt = NULL, *pv = NULL, *px = NULL;
        char nm[400];
        if (FAILED(IUIAutomationElementArray_GetElement(arr, i, &e)) || !e) continue;
        IUIAutomationElement_get_CurrentName(e, &name);
        IUIAutomationElement_get_CurrentFrameworkId(e, &fw);
        utf8(fw, fws, (int)sizeof fws);
        ours = !strcmp(fws, "CUI");   /* the window frame (title bar, system menu) belongs to Windows, not to the app */
        IUIAutomationElement_get_CurrentControlType(e, &ct);
        IUIAutomationElement_get_CurrentIsKeyboardFocusable(e, &foc);
        IUIAutomationElement_GetCurrentPattern(e, UIA_InvokePatternId, &pi);
        IUIAutomationElement_GetCurrentPattern(e, UIA_TogglePatternId, &pt);
        IUIAutomationElement_GetCurrentPattern(e, UIA_ValuePatternId, &pv);
        IUIAutomationElement_GetCurrentPattern(e, UIA_TextPatternId, &px);
        utf8(name, nm, (int)sizeof nm);
        w->elements++;
        if (ours) w->cui_elements++;
        if (ours && foc) { w->focusable++; if (nm[0]) w->focusable_named++; }
        if (ct == UIA_ButtonControlTypeId) w->buttons++;
        if (pi) w->invokable++;
        if (ct == UIA_EditControlTypeId) w->edits++;
        if (w->invoke[0] && ours && ct == UIA_ButtonControlTypeId && pi && !strcmp(nm, w->invoke)) {
            if (!w->inv_matches++) { target = e; IUIAutomationElement_AddRef(target); }
        }
        if (px) w->text_pattern++;
        if (f) fprintf(f, "%d\t%s\t%ld\t%d\t%d\t%d\t%d\t%d\t%s\n", i, fws[0] ? fws : "-", (long)ct, foc ? 1 : 0, pi != NULL, pt != NULL, pv != NULL, px != NULL, nm);
        if (pi) IUnknown_Release(pi);
        if (pt) IUnknown_Release(pt);
        if (pv) IUnknown_Release(pv);
        if (px) IUnknown_Release(px);
        if (name) SysFreeString(name);
        if (fw) SysFreeString(fw);
        IUIAutomationElement_Release(e);
    }
    w->ok = w->cui_elements > 10 && w->focusable > 0 && w->focusable_named == w->focusable && w->invokable > 0;
    if (w->invoke[0]) {   /* the interaction: Invoke on the control, exactly as an assistive client would */
        IUnknown *pat = NULL;
        IUIAutomationInvokePattern *ip = NULL;
        HRESULT hr = E_FAIL;
        if (target && SUCCEEDED(IUIAutomationElement_GetCurrentPattern(target, UIA_InvokePatternId, &pat)) && pat &&
            SUCCEEDED(IUnknown_QueryInterface(pat, &BB_IID_IUIAutomationInvokePattern, (void **)&ip)) && ip) {
            hr = IUIAutomationInvokePattern_Invoke(ip);
            IUIAutomationInvokePattern_Release(ip);
        }
        if (pat) IUnknown_Release(pat);
        w->inv_hr = (long)hr;
        w->invoked = target && SUCCEEDED(hr);
        if (f) fprintf(f, "# invoke\t%s\tmatches=%d\tinvoked=%d\thr=0x%08lx\n", w->invoke, w->inv_matches, w->invoked, (unsigned long)hr);
        w->ok = w->ok && w->invoked;
    }
done:
    if (target) IUIAutomationElement_Release(target);
    if (f) fclose(f);
    if (arr) IUIAutomationElementArray_Release(arr);
    if (all) IUIAutomationCondition_Release(all);
    if (root) IUIAutomationElement_Release(root);
    if (uia) IUIAutomation_Release(uia);
    CoUninitialize();
    return 0;
}

static bb_uia_walk g_walk;
static HANDLE g_thread;

/* starts a walk that also invokes the first CUI Button named `name` (UTF-8); 0 when it could not start */
int bb_uia_walk_start_invoke(void *hwnd, const char *tsv_path, const char *name);
int bb_uia_walk_start_invoke(void *hwnd, const char *tsv_path, const char *name) {
    if (g_thread) return 0;
    memset(&g_walk, 0, sizeof g_walk);
    g_walk.hwnd = (HWND)hwnd;
    snprintf(g_walk.tsv, sizeof g_walk.tsv, "%s", tsv_path);
    if (name) snprintf(g_walk.invoke, sizeof g_walk.invoke, "%s", name);
    g_thread = CreateThread(NULL, 0, walk_thread, &g_walk, 0, NULL);
    return g_thread != NULL;
}

/* starts a walk; returns 0 when a walk could not start */
int bb_uia_walk_start(void *hwnd, const char *tsv_path);
int bb_uia_walk_start(void *hwnd, const char *tsv_path) { return bb_uia_walk_start_invoke(hwnd, tsv_path, NULL); }

/* -1 still running, else 1 pass / 0 fail with the summary written */
int bb_uia_walk_poll(char *summary, size_t cap);
int bb_uia_walk_poll(char *summary, size_t cap) {
    if (!g_thread) return 0;
    if (WaitForSingleObject(g_thread, 0) != WAIT_OBJECT_0) return -1;
    CloseHandle(g_thread);
    g_thread = NULL;
    snprintf(summary, cap, "elements=%d cui=%d focusable=%d named=%d buttons=%d invoke=%d edits=%d text_pattern=%d %s", g_walk.elements,
             g_walk.cui_elements, g_walk.focusable, g_walk.focusable_named, g_walk.buttons, g_walk.invokable, g_walk.edits, g_walk.text_pattern,
             g_walk.ok ? "PASS" : "FAIL");
    if (g_walk.invoke[0]) {
        size_t k = strlen(summary);
        if (k < cap) snprintf(summary + k, cap - k, " invoke=\"%s\" matches=%d invoked=%d hr=0x%08lx", g_walk.invoke, g_walk.inv_matches,
                              g_walk.invoked, (unsigned long)g_walk.inv_hr);
    }
    return g_walk.ok;
}
#else
typedef int bb_uia_selftest_unused;   /* Windows-only file: keeps ISO C happy elsewhere */
#endif
