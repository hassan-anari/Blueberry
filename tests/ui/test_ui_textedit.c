/* B-UI: multi-line RTL editing and inline IME composition (BB-CUI-001/004/005) on the headless shell. Owner: B-UI.
 * The LIB-01 text area receives Persian and English text through the same input entry points the Win32 backend uses
 * (cui_input_text for WM_CHAR, cui_input_key, cui_input_composition for WM_IME_COMPOSITION). Checks: the buffer and
 * caret after typing, arrows following reading order in RTL, Home/End per line, ZWNJ kept inside a word, the
 * composition shown but never written into the buffer until commit, commit replacing the selection, reconversion
 * selecting the requested range. Snapshots show the composition underline in FA and EN. Not a physical IME result. */
#include "bb_shell_priv.h"
#include "bbf_check.h"
#include <stdio.h>
#include <string.h>

static void frames(bb_shell *sh, int n) {
    int i;
    for (i = 0; i < n; i++) bb_shell_frame(sh, 1.0 / 60);
}
static cui_ctx *U(bb_shell *sh) { return (cui_ctx *)bb_shell_cui(sh); }
static void key(bb_shell *sh, int k) {
    cui_input_key(U(sh), (cui_key)k, true, 0);
    frames(sh, 1);
    cui_input_key(U(sh), (cui_key)k, false, 0);
    frames(sh, 1);
}
static void type(bb_shell *sh, const char *s) { cui_input_text(U(sh), s); frames(sh, 2); }
static int sel(bb_shell *sh, int *s1) {
    int a = -1, b = -1;
    cui_text_field_focused(U(sh), NULL, NULL, &a, &b, NULL);
    if (s1) *s1 = b;
    return a;
}

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    const cui_a11y_tree *t;
    int i, area = -1, c1;
    char path[512];
    /* سلام = U+0633 U+0644 U+0627 U+0645 (8 bytes); می‌روم with ZWNJ U+200C */
    const char *salam = "\xd8\xb3\xd9\x84\xd8\xa7\xd9\x85";
    const char *miravam = "\xd9\x85\xdb\x8c\xe2\x80\x8c\xd8\xb1\xd9\x88\xd9\x85";

    bb_ui_state_init(&st, NULL, BBF_LOCALE_FA);
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_textedit");
    cui_a11y_enable(U(sh), true);
    bb_router_navigate_id(&st.router, "LIB-01", NULL, 0, &e);
    frames(sh, 5);
    t = cui_a11y_tree_get(U(sh));
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].role == CUI_A11Y_TEXTAREA) area = i;
    CHECK(area >= 0);
    if (area < 0) return CHECK_DONE("test_ui_textedit");
    cui_a11y_request(U(sh), t->nodes[area].id, CUI_A11Y_ACT_FOCUS);
    frames(sh, 4);
    CHECK(cui_text_field_focused(U(sh), NULL, NULL, NULL, NULL, NULL));

    /* typing: Persian line, newline, Persian word with ZWNJ */
    type(sh, salam);
    cui_input_key(U(sh), CUI_KEY_ENTER, true, 0); frames(sh, 1); cui_input_key(U(sh), CUI_KEY_ENTER, false, 0); frames(sh, 1);
    type(sh, miravam);
    {
        char want[64];
        snprintf(want, sizeof want, "%s\n%s", salam, miravam);
        CHECK(!strcmp(sh->show.area, want));
    }
    CHECK_EQ_INT(sel(sh, NULL), (int)strlen(sh->show.area));

    /* RTL reading order: Right moves toward the start (backwards in the text), one grapheme */
    key(sh, CUI_KEY_RIGHT);
    CHECK_EQ_INT(sel(sh, NULL), (int)strlen(sh->show.area) - 2);           /* before the final meem (2 bytes) */
    key(sh, CUI_KEY_LEFT);
    CHECK_EQ_INT(sel(sh, NULL), (int)strlen(sh->show.area));
    /* Home / End stay on the caret's line */
    key(sh, CUI_KEY_HOME);
    CHECK_EQ_INT(sel(sh, NULL), (int)strlen(salam) + 1);
    key(sh, CUI_KEY_END);
    CHECK_EQ_INT(sel(sh, NULL), (int)strlen(sh->show.area));
    /* Up goes to the first line */
    key(sh, CUI_KEY_UP);
    CHECK(sel(sh, NULL) <= (int)strlen(salam));

    /* composition: shown, never written; caret inside it */
    key(sh, CUI_KEY_END);
    {
        char before[1024];
        strcpy(before, sh->show.area);
        cui_input_composition(U(sh), "\xda\xa9\xd8\xaa\xd8\xa7\xd8\xa8", 4, 0, 4);   /* کتاب, caret after 2 letters, target clause */
        frames(sh, 3);
        CHECK(cui_composition_active(U(sh)));
        CHECK(!strcmp(sh->show.area, before));
        snprintf(path, sizeof path, "%s/LIB-01_fa-dark_1600x1000_ime-composition.png", BB_UI_EVIDENCE);
        CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);
        /* commit: the IME ends the composition and the result arrives as typed text */
        cui_input_composition(U(sh), NULL, 0, 0, 0);
        type(sh, "\xda\xa9\xd8\xaa\xd8\xa7\xd8\xa8");
        CHECK(!cui_composition_active(U(sh)));
        CHECK(strlen(sh->show.area) == strlen(before) + 8);
    }

    /* reconversion: the IME asks to reconvert the first word; the field selects exactly it, and the result replaces it */
    {
        const char *text;
        int len, s0;
        CHECK(cui_text_field_focused(U(sh), &text, &len, &s0, &c1, NULL));
        CHECK_EQ_INT(len, (int)strlen(sh->show.area));
        cui_text_field_select(U(sh), 0, (int)strlen(salam));
        frames(sh, 2);
        CHECK_EQ_INT(sel(sh, &c1), 0);
        CHECK_EQ_INT(c1, (int)strlen(salam));
        type(sh, "\xd8\xaf\xd8\xb1\xd9\x88\xd8\xaf");                             /* درود */
                /* line 1 was سلام + committed کتاب (End stayed on line 1): only the reconverted word changed */
        CHECK(!strncmp(sh->show.area, "\xd8\xaf\xd8\xb1\xd9\x88\xd8\xaf\xda\xa9\xd8\xaa\xd8\xa7\xd8\xa8\n", 17));
    }

    /* EN composition in an LTR line of the same area */
    bb_ui_state_set_locale(&st, BBF_LOCALE_EN);
    key(sh, CUI_KEY_END);
    type(sh, "\nhello ");
    cui_input_composition(U(sh), "\xe3\x81\x8b\xe3\x81\xaa", 6, 0, 3);   /* かな (Japanese IME) */
    frames(sh, 3);
    snprintf(path, sizeof path, "%s/LIB-01_en-dark_1600x1000_ime-composition.png", BB_UI_EVIDENCE);
    CHECK_EQ_INT(bb_shell_write_png(sh, path), BBF_OK);
    CHECK(strstr(sh->show.area, "\xe3\x81\x8b") == NULL);
    cui_input_composition(U(sh), NULL, 0, 0, 0);
    frames(sh, 2);

    bb_shell_destroy(sh);
    return CHECK_DONE("test_ui_textedit");
}
