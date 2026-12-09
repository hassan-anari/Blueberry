/* B-UI: semantic theme resolver, validation, preview/apply/cancel/reset, persistence mapping. Owner: B-UI. */
#include "bb_ui_core.h"
#include "bbf_check.h"
#include <string.h>

static uint32_t hex(const char *s) { uint32_t v = 0; bb_color_parse(s, &v); return v; }

int main(void) {
    bb_theme t;
    bb_validation v;
    bbf_appearance a;
    int fb, i;
    char buf[8];

    /* colour parsing: exact #RRGGBB only */
    CHECK(bb_color_parse("#1B1B19", NULL) == 0);
    CHECK(bb_color_parse("1B1B19", NULL) != 0 && bb_color_parse("#1B1B1", NULL) != 0 && bb_color_parse("#1B1B1G", NULL) != 0);
    CHECK(bb_color_parse("#1b1b19ff", NULL) != 0 && bb_color_parse(NULL, NULL) != 0);
    bb_color_format(0xb7b3a8, buf);
    CHECK(!strcmp(buf, "#B7B3A8"));
    CHECK(bb_contrast(0x000000, 0xFFFFFF) > 20.9 && bb_contrast(0x777777, 0x777777) < 1.0001);

    /* approved defaults: every essential check passes in both modes */
    for (i = 0; i < 2; i++) {
        bb_palette p;
        bb_palette_default(&p, i);
        bb_palette_validate(&p, i, &v);
        CHECK(v.ok);
        CHECK(v.text_ratio >= 4.5 && v.focus_ratio >= 3.0);
    }
    /* derived roles unchanged when the editable roles are the defaults (design values verbatim) */
    {
        bb_palette p;
        bb_palette_default(&p, BB_PAL_DARK);
        p.custom = 1;
        bb_palette_derive(&p, BB_PAL_DARK);
        CHECK(p.c[BB_ROLE_TEXT_MUTED] == hex("#8F8B80") && p.c[BB_ROLE_ON_ACCENT] == hex("#24231E"));
    }

    /* mode: System default, Dark fallback when the OS appearance is unknown */
    bb_theme_init(&t);
    CHECK_EQ_INT(t.mode, BBF_THEME_SYSTEM);
    CHECK_EQ_INT(bb_theme_effective(&t, 0), BB_PAL_DARK);
    bb_theme_set_os(&t, 1, 0);
    CHECK_EQ_INT(bb_theme_effective(&t, 0), BB_PAL_LIGHT);
    CHECK(bb_theme_colors(&t, 0)[BB_ROLE_BACKGROUND] == hex("#F3F2EF"));
    CHECK_EQ_INT(bb_theme_set_mode(&t, 7), BBF_E_ARG);

    /* SET-01 design case: secondary text #7A776F on the dark surface is 3.9:1 -> rejected, suggestion #B7B3A8 */
    CHECK_EQ_INT(bb_theme_set_role(&t, BB_PAL_DARK, BB_ROLE_TEXT_SECONDARY, "#7A776F"), BBF_OK);
    CHECK(t.editing);
    bb_palette_validate(&t.draft[BB_PAL_DARK], BB_PAL_DARK, &v);
    CHECK(!v.ok && v.count >= 1);
    {
        int found = 0;
        for (i = 0; i < v.count; i++)
            if (v.issue[i].role == BB_ROLE_TEXT_SECONDARY && v.issue[i].against == BB_ROLE_SURFACE) {
                found = 1;
                CHECK(v.issue[i].ratio > 3.85 && v.issue[i].ratio < 3.95);
                CHECK(v.issue[i].suggestion == hex("#B7B3A8"));
            }
        CHECK(found);
    }
    /* apply rejects the inaccessible draft and keeps the saved palette */
    CHECK_EQ_INT(bb_theme_apply(&t, &v), BBF_E_ARG);
    CHECK(t.saved[BB_PAL_DARK].c[BB_ROLE_TEXT_SECONDARY] == hex("#B7B3A8"));
    /* live preview sees the draft, saved state does not */
    bb_theme_set_mode(&t, BBF_THEME_DARK);
    CHECK(bb_theme_colors(&t, 1)[BB_ROLE_TEXT_SECONDARY] == hex("#7A776F"));
    CHECK(bb_theme_colors(&t, 0)[BB_ROLE_TEXT_SECONDARY] != hex("#7A776F"));
    /* cancel restores */
    bb_theme_cancel(&t);
    CHECK(!t.editing && t.draft[BB_PAL_DARK].c[BB_ROLE_TEXT_SECONDARY] == hex("#B7B3A8"));
    CHECK_EQ_INT(t.draft_mode, BBF_THEME_SYSTEM);

    /* editable roles only; invalid syntax refused */
    CHECK_EQ_INT(bb_theme_set_role(&t, BB_PAL_DARK, BB_ROLE_FOCUS, "#FFFFFF"), BBF_E_ARG);
    CHECK_EQ_INT(bb_theme_set_role(&t, BB_PAL_DARK, BB_ROLE_ACCENT, "blue"), BBF_E_FORMAT);
    CHECK_EQ_INT(bb_theme_set_role(&t, 2, BB_ROLE_ACCENT, "#FFFFFF"), BBF_E_ARG);

    /* a valid custom dark accent: derived states recomputed and accessible; light palette untouched (independent) */
    {
        unsigned g = t.generation;
        CHECK_EQ_INT(bb_theme_set_role(&t, BB_PAL_DARK, BB_ROLE_ACCENT, "#B9C4A6"), BBF_OK);
        CHECK(t.generation != g);
        CHECK(t.draft[BB_PAL_DARK].custom);
        CHECK(bb_contrast(t.draft[0].c[BB_ROLE_ON_ACCENT], t.draft[0].c[BB_ROLE_ACCENT]) >= 4.5);
        CHECK(bb_contrast(t.draft[0].c[BB_ROLE_FOCUS], t.draft[0].c[BB_ROLE_BACKGROUND]) >= 3.0);
        CHECK(bb_contrast(t.draft[0].c[BB_ROLE_TEXT_MUTED], t.draft[0].c[BB_ROLE_ELEVATED]) >= 4.5);
        CHECK_EQ_INT(bb_theme_apply(&t, &v), BBF_OK);
        CHECK(v.ok);
        CHECK(t.saved[BB_PAL_DARK].c[BB_ROLE_ACCENT] == hex("#B9C4A6"));
        CHECK(!t.saved[BB_PAL_LIGHT].custom);
    }
    /* persistence roundtrip through the settings contract structure */
    bb_theme_set_mode(&t, BBF_THEME_LIGHT);
    CHECK_EQ_INT(bb_theme_apply(&t, NULL), BBF_OK);
    bb_theme_to_appearance(&t, BBF_LOCALE_FA, &a);
    CHECK(!strcmp(a.dark.preset, "custom") && !strcmp(a.dark.accent, "#B9C4A6") && !strcmp(a.light.preset, "default"));
    CHECK_EQ_INT(a.mode, BBF_THEME_LIGHT);
    CHECK_EQ_INT(a.locale, BBF_LOCALE_FA);
    {
        bb_theme u;
        bb_theme_from_appearance(&u, &a, &fb);
        CHECK_EQ_INT(fb, 0);
        CHECK_EQ_INT(u.mode, BBF_THEME_LIGHT);
        CHECK(u.saved[BB_PAL_DARK].c[BB_ROLE_ACCENT] == hex("#B9C4A6"));
        CHECK(!memcmp(u.saved[0].c, t.saved[0].c, sizeof u.saved[0].c));
    }
    /* corrupt / unknown stored values fall back to safe defaults and report it */
    {
        bb_theme u;
        bbf_appearance b = a;
        bbf_strlcpy(b.dark.accent, "#ZZZZZZ", sizeof b.dark.accent);
        b.mode = 42;
        bb_theme_from_appearance(&u, &b, &fb);
        CHECK_EQ_INT(fb, 1);
        CHECK_EQ_INT(u.mode, BBF_THEME_SYSTEM);
        CHECK(!u.saved[BB_PAL_DARK].custom && u.saved[BB_PAL_DARK].c[BB_ROLE_ACCENT] == hex("#C9C3A3"));
        b = a;
        bbf_strlcpy(b.dark.text_secondary, "#2A2A28", sizeof b.dark.text_secondary);   /* stored but inaccessible */
        bb_theme_from_appearance(&u, &b, &fb);
        CHECK_EQ_INT(fb, 1);
        b = a;
        b.abi = 9;
        bb_theme_from_appearance(&u, &b, &fb);
        CHECK_EQ_INT(fb, 1);
        bb_theme_from_appearance(&u, NULL, &fb);
        CHECK_EQ_INT(fb, 1);
    }
    /* reset current palette and reset all (draft until applied) */
    bb_theme_reset_palette(&t, BB_PAL_DARK);
    CHECK(!t.draft[BB_PAL_DARK].custom && t.saved[BB_PAL_DARK].custom);
    bb_theme_reset_all(&t);
    CHECK_EQ_INT(t.draft_mode, BBF_THEME_SYSTEM);
    CHECK_EQ_INT(bb_theme_apply(&t, NULL), BBF_OK);
    CHECK(!t.saved[0].custom && !t.saved[1].custom && t.mode == BBF_THEME_SYSTEM);

    /* a light custom palette that hides text is rejected with a correction that passes */
    bb_theme_init(&t);
    CHECK_EQ_INT(bb_theme_set_role(&t, BB_PAL_LIGHT, BB_ROLE_TEXT, "#C8C8C8"), BBF_OK);
    CHECK_EQ_INT(bb_theme_apply(&t, &v), BBF_E_ARG);
    CHECK(v.count >= 1 && bb_contrast(v.issue[0].suggestion, t.draft[1].c[v.issue[0].against]) >= v.issue[0].required);
    return CHECK_DONE("test_ui_theme");
}
