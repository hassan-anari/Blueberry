/* BB_UI_SELFTEST: in-process UI Automation client walk of the real window (owner: B-UI, Windows only).
 * Runs on a worker thread while the UI thread keeps drawing frames, exactly like an external client such as Narrator:
 * IUIAutomation::ElementFromHandle on the window, FindAll(descendants), then per element Name, ControlType,
 * IsKeyboardFocusable and the patterns a control should support. Results go to a TSV beside the screenshots and one
 * summary line. This proves the provider answers a real UIA client; it does not replace a Narrator session.
 * Opt-in (PH03-W06-I01): bb_uia_walk_start_invoke additionally invokes ONE element by its UIA Name through the
 * IUIAutomationInvokePattern, as an external client would press it ("Name*" matches a name prefix; the first match in
 * tree order that supports Invoke is used). The walk then passes only when that Invoke call succeeded; the TSV gets a
 * "# invoke" line. bb_uia_walk_start is unchanged for every existing caller.
 * PH08-ANL-INT01 (QA01 F08 evidence): two columns before the name, read from the client side exactly as answered:
 * enabled = IUIAutomationElement::CurrentIsEnabled (1/0), read_only = IUIAutomationValuePattern::CurrentIsReadOnly
 * (1/0; "-" when the element has no Value pattern). Existing columns keep their positions; name stays last. */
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
static const IID BB_IID_IUIAutomationValuePattern = { 0xa94cd8b1, 0x0844, 0x4cd6, { 0x9d, 0x2d, 0x64, 0x05, 0x37, 0xab, 0x39, 0xe9 } };

typedef struct bb_uia_walk {
    HWND hwnd;
    char tsv[520];
    char ext[520];   /* BB-UX03: optional second TSV with each element's BoundingRectangle (screen pixels); "" none */
    int elements, cui_elements, focusable, focusable_named, buttons, invokable, edits, text_pattern;
    int ok;
    char invoke_name[256];           /* "" = walk only (the default); else the Name to invoke ("Name*" = prefix) */
    char invoked_name[400];
    int invoke_state;                /* 0 not found, 1 invoked, -1 Invoke failed */
} bb_uia_walk;

static int name_matches(const char *want, const char *have) {
    size_t n = strlen(want);
    if (n && want[n - 1] == '*') return strncmp(want, have, n - 1) == 0;
    return strcmp(want, have) == 0;
}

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
    FILE *f = NULL, *fx = NULL;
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
    if (f) fprintf(f, "# index\tframework\tcontrol_type\tfocusable\tinvoke\ttoggle\tvalue\ttext\tenabled\tread_only\tname\n");
    if (w->ext[0]) fx = fopen(w->ext, "wb");
    if (fx) fprintf(fx, "# index\tframework\tcontrol_type\tfocusable\tleft\ttop\tright\tbottom\tname\n");
    for (i = 0; i < n; i++) {
        IUIAutomationElement *e = NULL;
        BSTR name = NULL, fw = NULL;
        char fws[32];
        int ours;
        CONTROLTYPEID ct = 0;
        BOOL foc = FALSE, en = FALSE;
        int ro = -1;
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
        IUIAutomationElement_get_CurrentIsEnabled(e, &en);
        if (pv) {
            IUIAutomationValuePattern *vp = NULL;
            BOOL r = FALSE;
            if (SUCCEEDED(IUnknown_QueryInterface(pv, &BB_IID_IUIAutomationValuePattern, (void **)&vp)) && vp) {
                if (SUCCEEDED(IUIAutomationValuePattern_get_CurrentIsReadOnly(vp, &r))) ro = r ? 1 : 0;
                IUIAutomationValuePattern_Release(vp);
            }
        }
        w->elements++;
        if (ours) w->cui_elements++;
        if (ours && foc) { w->focusable++; if (nm[0]) w->focusable_named++; }
        if (ct == UIA_ButtonControlTypeId) w->buttons++;
        if (pi) w->invokable++;
        if (ct == UIA_EditControlTypeId) w->edits++;
        if (px) w->text_pattern++;
        if (f) fprintf(f, "%d\t%s\t%ld\t%d\t%d\t%d\t%d\t%d\t%d\t%s\t%s\n", i, fws[0] ? fws : "-", (long)ct, foc ? 1 : 0, pi != NULL, pt != NULL, pv != NULL,
                       px != NULL, en ? 1 : 0, ro < 0 ? "-" : ro ? "1" : "0", nm);
        if (fx) {
            RECT br;
            memset(&br, 0, sizeof br);
            IUIAutomationElement_get_CurrentBoundingRectangle(e, &br);
            fprintf(fx, "%d\t%s\t%ld\t%d\t%ld\t%ld\t%ld\t%ld\t%s\n", i, fws[0] ? fws : "-", (long)ct, foc ? 1 : 0, (long)br.left, (long)br.top,
                    (long)br.right, (long)br.bottom, nm);
        }
        if (w->invoke_name[0] && ours && pi && w->invoke_state == 0 && name_matches(w->invoke_name, nm)) {
            IUIAutomationInvokePattern *ip = NULL;
            w->invoke_state = -1;
            snprintf(w->invoked_name, sizeof w->invoked_name, "%s", nm);
            if (SUCCEEDED(IUnknown_QueryInterface(pi, &BB_IID_IUIAutomationInvokePattern, (void **)&ip)) && ip) {
                if (SUCCEEDED(IUIAutomationInvokePattern_Invoke(ip))) w->invoke_state = 1;
                IUIAutomationInvokePattern_Release(ip);
            }
        }
        if (pi) IUnknown_Release(pi);
        if (pt) IUnknown_Release(pt);
        if (pv) IUnknown_Release(pv);
        if (px) IUnknown_Release(px);
        if (name) SysFreeString(name);
        if (fw) SysFreeString(fw);
        IUIAutomationElement_Release(e);
    }
    w->ok = w->cui_elements > 10 && w->focusable > 0 && w->focusable_named == w->focusable && w->invokable > 0;
    if (w->invoke_name[0]) {
        if (f) fprintf(f, "# invoke\t%s\t%s\t%s\n", w->invoke_name, w->invoked_name,
                       w->invoke_state == 1 ? "OK" : w->invoke_state < 0 ? "INVOKE_FAILED" : "NOT_FOUND");
        if (w->invoke_state != 1) w->ok = 0;
    }
done:
    if (f) fclose(f);
    if (fx) fclose(fx);
    if (arr) IUIAutomationElementArray_Release(arr);
    if (all) IUIAutomationCondition_Release(all);
    if (root) IUIAutomationElement_Release(root);
    if (uia) IUIAutomation_Release(uia);
    CoUninitialize();
    return 0;
}

static bb_uia_walk g_walk;
static HANDLE g_thread;

/* BB-PRODUCT-INT05 union: BB-UX03 bounds TSV (ext_path) and PH03-W06-I01 Invoke by name, each optional */
int bb_uia_walk_start_full(void *hwnd, const char *tsv_path, const char *ext_path, const char *invoke_name);
int bb_uia_walk_start_full(void *hwnd, const char *tsv_path, const char *ext_path, const char *invoke_name) {
    if (g_thread) return 0;
    memset(&g_walk, 0, sizeof g_walk);
    g_walk.hwnd = (HWND)hwnd;
    snprintf(g_walk.tsv, sizeof g_walk.tsv, "%s", tsv_path);
    snprintf(g_walk.ext, sizeof g_walk.ext, "%s", ext_path ? ext_path : "");
    if (invoke_name) snprintf(g_walk.invoke_name, sizeof g_walk.invoke_name, "%s", invoke_name);
    g_thread = CreateThread(NULL, 0, walk_thread, &g_walk, 0, NULL);
    return g_thread != NULL;
}
/* starts a walk; returns 0 when a walk could not start. ext_path (may be NULL): BB-UX03 bounds TSV */
int bb_uia_walk_start_ex(void *hwnd, const char *tsv_path, const char *ext_path);
int bb_uia_walk_start_ex(void *hwnd, const char *tsv_path, const char *ext_path) { return bb_uia_walk_start_full(hwnd, tsv_path, ext_path, NULL); }
/* starts a walk (and, when invoke_name is non-empty, one Invoke by name); returns 0 when a walk could not start */
int bb_uia_walk_start_invoke(void *hwnd, const char *tsv_path, const char *invoke_name);
int bb_uia_walk_start_invoke(void *hwnd, const char *tsv_path, const char *invoke_name) { return bb_uia_walk_start_full(hwnd, tsv_path, NULL, invoke_name); }
/* starts a walk; returns 0 when a walk could not start (unchanged: no invoke, no bounds) */
int bb_uia_walk_start(void *hwnd, const char *tsv_path);
int bb_uia_walk_start(void *hwnd, const char *tsv_path) { return bb_uia_walk_start_full(hwnd, tsv_path, NULL, NULL); }

/* -1 still running, else 1 pass / 0 fail with the summary written */
int bb_uia_walk_poll(char *summary, size_t cap);
int bb_uia_walk_poll(char *summary, size_t cap) {
    if (!g_thread) return 0;
    if (WaitForSingleObject(g_thread, 0) != WAIT_OBJECT_0) return -1;
    CloseHandle(g_thread);
    g_thread = NULL;
    snprintf(summary, cap, "elements=%d cui=%d focusable=%d named=%d buttons=%d invoke=%d edits=%d text_pattern=%d%s%.80s%s %s", g_walk.elements,
             g_walk.cui_elements, g_walk.focusable, g_walk.focusable_named, g_walk.buttons, g_walk.invokable, g_walk.edits, g_walk.text_pattern,
             g_walk.invoke_name[0] ? " invoked[" : "", g_walk.invoke_name[0] ? g_walk.invoked_name : "",
             g_walk.invoke_name[0] ? (g_walk.invoke_state == 1 ? "]=OK" : g_walk.invoke_state < 0 ? "]=INVOKE_FAILED" : "]=NOT_FOUND") : "",
             g_walk.ok ? "PASS" : "FAIL");
    return g_walk.ok;
}
#else
typedef int bb_uia_selftest_unused;   /* Windows-only file: keeps ISO C happy elsewhere */
#endif
