/* BB-UX03-I02 permanent regression: the shell OWNS the focused control's name (owner: BB-UX03, shared UX).
 * Root cause (run 48836839604, ASan stack-use-after-return in test_ui_ux03 tab_to/nav_checks): bb_note_focus stored the
 * caller's pointer; bb_ws_sidebar passes its stack-local tip[300] through bb_icon_btn, so a later frame read a dead frame.
 *  DIR  bb_note_focus called from a function whose stack buffer then dies, the stack scribbled, the name read back.
 *  E2E  the real path: Tab onto the workspace switcher (bb_ws_sidebar tip -> bb_icon_btn -> bb_note_focus), the stack
 *       scribbled outside any frame, bb_shell_focus_name read and compared with the accessibility tree's focused name.
 *  EDGE NULL / empty / over-long (cut on a UTF-8 boundary, always NUL-terminated) / self-assignment.
 * On the old implementation (sh->focus_name = name) DIR and E2E report stack-use-after-return under ASan (gcc
 * -fsanitize=address; the option below makes detection independent of the runtime default) and FAIL their compare
 * without a sanitizer, because the scribble overwrites the dead buffer. */
#include "bb_shell_priv.h"
#include "bbf_check.h"
#include <stdio.h>
#include <string.h>

#if defined(__SANITIZE_ADDRESS__)
const char *__asan_default_options(void);
const char *__asan_default_options(void) { return "detect_stack_use_after_return=1"; }
#endif

#if defined(_MSC_VER)
#define BB_NOINLINE __declspec(noinline)
#else
#define BB_NOINLINE __attribute__((noinline))
#endif

static volatile unsigned char g_sink;

/* the caller shape of bb_ws_sidebar: a stack buffer formatted, handed in, then the frame returns */
static BB_NOINLINE void note_from_stack(bb_shell *sh, const char *text) {
    char tip[300];
    snprintf(tip, sizeof tip, "%s", text);
    bb_note_focus(sh, tip);
    g_sink = (unsigned char)tip[0];
}
/* reuse the same stack depth with different bytes, as the next frame's callees do */
static BB_NOINLINE void scribble(void) {
    volatile char junk[4096];
    size_t i;
    for (i = 0; i < sizeof junk; i++) junk[i] = (char)0x5A;
    g_sink = (unsigned char)junk[sizeof junk - 1];
}

static void direct_checks(bb_shell *sh) {
    char lng[BB_FOCUS_NAME_MAX + 64];
    size_t i, n;
    const char *got;

    note_from_stack(sh, "Workspace: Demo \xC2\xB7 Brand");
    scribble();
    got = bb_shell_focus_name(sh);
    printf("ux03-i02: DIR focus after caller return = \"%s\"\n", got);
    CHECK(!strcmp(got, "Workspace: Demo \xC2\xB7 Brand"));
    CHECK(got >= (const char *)sh && got < (const char *)sh + sizeof *sh);   /* the bytes live in the shell */

    bb_note_focus(sh, NULL);
    CHECK(!strcmp(bb_shell_focus_name(sh), ""));
    bb_note_focus(sh, "Overview");
    bb_note_focus(sh, bb_shell_focus_name(sh));   /* self-assignment is a no-op */
    CHECK(!strcmp(bb_shell_focus_name(sh), "Overview"));

    /* over-long: ASCII prefix then 2-byte letters (FA) straddling the bound: cut on a code-point boundary */
    n = 0;
    for (i = 0; i < BB_FOCUS_NAME_MAX - 2; i++) lng[n++] = 'a';
    while (n + 2 < sizeof lng) { lng[n++] = (char)0xD8; lng[n++] = (char)0xA8; }   /* U+0628 */
    lng[n] = '\0';
    bb_note_focus(sh, lng);
    got = bb_shell_focus_name(sh);
    n = strlen(got);
    printf("ux03-i02: EDGE long name stored %u bytes (cap %d)\n", (unsigned)n, BB_FOCUS_NAME_MAX - 1);
    CHECK(n <= BB_FOCUS_NAME_MAX - 1);
    CHECK(n == BB_FOCUS_NAME_MAX - 2);   /* the half letter at the bound is dropped, not split */
    CHECK(((unsigned char)got[n - 1] & 0xC0u) != 0xC0u);
    CHECK(!strcmp(bb_shell_focus_name(NULL), ""));
}

static cui_ctx *ui_of(bb_shell *sh) { return (cui_ctx *)bb_shell_cui(sh); }
static void frames(bb_shell *sh, int n) {
    int i;
    for (i = 0; i < n; i++) bb_shell_frame(sh, 1.0 / 60);
}
static void key(bb_shell *sh, int k, int mods) {
    cui_input_key(ui_of(sh), (cui_key)k, true, mods);
    bb_shell_frame(sh, 1.0 / 60);
    cui_input_key(ui_of(sh), (cui_key)k, false, mods);
    bb_shell_frame(sh, 1.0 / 60);
}
static const char *tree_focused_name(bb_shell *sh) {
    const cui_a11y_tree *t = cui_a11y_tree_get(ui_of(sh));
    int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].state & CUI_A11Y_FOCUSED) return t->nodes[i].name ? t->nodes[i].name : "";
    return NULL;
}
static void e2e_checks(bb_shell *sh, const char *L) {
    const char *pre = bb_t(sh, "ws.switcher");
    size_t pl = strlen(pre);
    int i, hit = 0;
    char want[BB_FOCUS_NAME_MAX];
    for (i = 1; i <= 80 && !hit; i++) {
        key(sh, CUI_KEY_TAB, 0);
        /* the shell keeps the LAST named control (unchanged semantics), so require the tree's focus to be it too */
        if (!strncmp(bb_shell_focus_name(sh), pre, pl) && tree_focused_name(sh) && !strncmp(tree_focused_name(sh), pre, pl))
            hit = i;
    }
    printf("ux03-i02: E2E %s workspace switcher reached after %d Tab\n", L, hit);
    CHECK(hit > 0);
    if (!hit) return;
    snprintf(want, sizeof want, "%s", tree_focused_name(sh) ? tree_focused_name(sh) : "");
    scribble();   /* bb_ws_sidebar's tip[] is dead and overwritten; the shell's copy must not be */
    printf("ux03-i02: E2E %s focus \"%s\" tree \"%s\"\n", L, bb_shell_focus_name(sh), want);
    CHECK(!strncmp(bb_shell_focus_name(sh), pre, pl));
    CHECK(!strcmp(bb_shell_focus_name(sh), want));
    frames(sh, 2);   /* the next frame re-notes the same control: unchanged */
    CHECK(!strcmp(bb_shell_focus_name(sh), want));
}

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    int loc;

    memset(&svc, 0, sizeof svc);
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    st.sidebar_collapsed = 0;
    sh = bb_shell_create_headless(&st, 1280, 720, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_focus_lifetime");
    direct_checks(sh);
    cui_a11y_enable(ui_of(sh), true);
    frames(sh, 5);
    for (loc = 0; loc < 2; loc++) {
        bb_ui_state_set_locale(&st, loc ? BBF_LOCALE_FA : BBF_LOCALE_EN);
        frames(sh, 5);
        e2e_checks(sh, loc ? "fa" : "en");
    }
    bb_shell_destroy(sh);
    return CHECK_DONE("test_ui_focus_lifetime");
}
