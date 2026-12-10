/* PH04-AB-QA04 (owner: E-QA; QA probe). C-02 visual check with QA-chosen content (independent of the author's goldens):
 * real shell + labelled fixture; the answer is QA's mixed-direction Markdown (wrapped paragraphs, nested brackets, URLs,
 * code span with Persian, filenames, links, emphasis, a fenced block, a list) and three user bubbles (Persian-first,
 * English-first, digit-first with Persian as first strong). EN/FA x Light/Dark at 1600x1000 and 1280x720.
 * Also records the logical source of each user bubble vs the model text (copy source). */
#include "bb_ui_testkit.h"
#include "bb_agent_preview.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const char ANSWER[] = "\xDA""\xAF""\xD8""\xB2""\xD8""\xA7""\xD8""\xB1""\xD8""\xB4"" \xD9""\x87""\xD9""\x81""\xD8""\xAA""\xDA""\xAF""\xDB""\x8C"" \xD8""\xA8""\xD8""\xB1""\xD9""\x86""\xD8""\xAF"" Blueberry Coffee: \xD8""\xAF""\xD8""\xB1"" \xD9""\x87""\xD9""\x81""\xD8""\xAA""\xD9""\x87"" 50 \xD8""\xAA""\xD8""\xB9""\xD8""\xAF""\xD8""\xA7""\xD8""\xAF"" 12 \xD9""\xBE""\xD8""\xB3""\xD8""\xAA"" \xD9""\x88"" 3 \xD8""\xB1""\xDB""\x8C""\xD9""\x84""\xD8""\xB2"" \xD9""\x85""\xD9""\x86""\xD8""\xAA""\xD8""\xB4""\xD8""\xB1"" \xD8""\xB4""\xD8""\xAF""\xD8""\x8C"" \xD9""\x86""\xD8""\xB1""\xD8""\xAE"" \xD8""\xAA""\xD8""\xB9""\xD8""\xA7""\xD9""\x85""\xD9""\x84"" 4.7% \xD8""\xA8""\xD9""\x88""\xD8""\xAF"" \xD9""\x88"" \xD8""\xA8""\xDB""\x8C""\xD8""\xB4""\xD8""\xAA""\xD8""\xB1""\xDB""\x8C""\xD9""\x86"" \xD8""\xA8""\xD8""\xA7""\xD8""\xB2""\xD8""\xAF""\xDB""\x8C""\xD8""\xAF"" \xD8""\xB3""\xD8""\xA7""\xD8""\xB9""\xD8""\xAA"" 18:30 \xD8""\xAB""\xD8""\xA8""\xD8""\xAA"" \xD8""\xB4""\xD8""\xAF"". \xD9""\x87""\xD8""\xAF""\xD9""\x81"" \xD8""\xA8""\xD8""\xB9""\xD8""\xAF""\xDB""\x8C"" 15 \xD9""\xBE""\xD8""\xB3""\xD8""\xAA"" \xD8""\xA8""\xD8""\xA7"" \xD8""\xA8""\xD9""\x88""\xD8""\xAF""\xD8""\xAC""\xD9""\x87"" 2,500,000 \xD8""\xB1""\xDB""\x8C""\xD8""\xA7""\xD9""\x84"" \xD8""\xA7""\xD8""\xB3""\xD8""\xAA"".\n\n\xD9""\x86""\xD8""\xB3""\xD8""\xAE""\xD9""\x87""\xD9""\x94"" \xD9""\x86""\xD9""\x87""\xD8""\xA7""\xDB""\x8C""\xDB""\x8C"" (v2 [draft]) \xD8""\xA2""\xD9""\x85""\xD8""\xA7""\xD8""\xAF""\xD9""\x87"" \xD8""\xA7""\xD8""\xB3""\xD8""\xAA"" \xD9""\x88"" \xD9""\x81""\xD8""\xA7""\xDB""\x8C""\xD9""\x84"" (report (final).docx) \xD8""\xB1""\xD8""\xA7"" \xD8""\xA8""\xD8""\xB1""\xD8""\xB1""\xD8""\xB3""\xDB""\x8C"" \xDA""\xA9""\xD9""\x86""\xDB""\x8C""\xD8""\xAF"".\n\n\xD9""\x84""\xDB""\x8C""\xD9""\x86""\xDA""\xA9"" https://example.com/assets/brand-kit?id=42&lang=fa#top \xD8""\xB1""\xD8""\xA7"" \xD8""\xA8""\xD8""\xA7""\xD8""\xB2"" \xDA""\xA9""\xD9""\x86""\xDB""\x8C""\xD8""\xAF""\xD8""\x8C"" \xD8""\xB3""\xD9""\xBE""\xD8""\xB3"" \xD8""\xA7""\xD8""\xAF""\xD8""\xA7""\xD9""\x85""\xD9""\x87"" \xD8""\xAF""\xD9""\x87""\xDB""\x8C""\xD8""\xAF"".\n\n\xD8""\xA8""\xD8""\xB1""\xD8""\xA7""\xDB""\x8C"" \xD8""\xA2""\xD8""\xB2""\xD9""\x85""\xD8""\xA7""\xDB""\x8C""\xD8""\xB4"" `print(\"\xD8""\xB3""\xD9""\x84""\xD8""\xA7""\xD9""\x85""\", 3)` \xD8""\xB1""\xD8""\xA7"" \xD8""\xA7""\xD8""\xAC""\xD8""\xB1""\xD8""\xA7"" \xDA""\xA9""\xD9""\x86""\xDB""\x8C""\xD8""\xAF"" \xD9""\x88"" \xD8""\xAE""\xD8""\xB1""\xD9""\x88""\xD8""\xAC""\xDB""\x8C"" \xD8""\xB1""\xD8""\xA7"" \xD8""\xA8""\xD8""\xA8""\xDB""\x8C""\xD9""\x86""\xDB""\x8C""\xD8""\xAF"".\n\n\xD9""\x81""\xD8""\xA7""\xDB""\x8C""\xD9""\x84"" \xDA""\xAF""\xD8""\xB2""\xD8""\xA7""\xD8""\xB1""\xD8""\xB4""_\xD9""\x86""\xD9""\x87""\xD8""\xA7""\xDB""\x8C""\xDB""\x8C""-v2.pdf \xD9""\x88"" report_2026-12.pdf \xD9""\xBE""\xDB""\x8C""\xD9""\x88""\xD8""\xB3""\xD8""\xAA"" \xD8""\xB4""\xD8""\xAF""\xD9""\x87""\xE2""\x80""\x8C""\xD8""\xA7""\xD9""\x86""\xD8""\xAF"".\n\nThe campaign '\xD8""\xAC""\xD8""\xB4""\xD9""\x86""\xD9""\x88""\xD8""\xA7""\xD8""\xB1""\xD9""\x87"" \xD8""\xB2""\xD9""\x85""\xD8""\xB3""\xD8""\xAA""\xD8""\xA7""\xD9""\x86""\xD9""\x87""' starts on \xDB""\xB1""\xDB""\xB2"" \xD8""\xAF""\xDB""\x8C"" and runs for 3 weeks with (2 reels, 5 posts) per week.\n\n\xD8""\xA8""\xD8""\xB1""\xD8""\xA7""\xDB""\x8C"" \xD8""\xAC""\xD8""\xB2""\xD8""\xA6""\xDB""\x8C""\xD8""\xA7""\xD8""\xAA"" [\xD8""\xB1""\xD8""\xA7""\xD9""\x87""\xD9""\x86""\xD9""\x85""\xD8""\xA7""\xDB""\x8C"" \xD8""\xA8""\xD8""\xB1""\xD9""\x86""\xD8""\xAF""](https://example.com/guide) \xD9""\x88"" [Brand guide](https://example.com/en) \xD8""\xB1""\xD8""\xA7"" \xD8""\xA8""\xD8""\xA8""\xDB""\x8C""\xD9""\x86""\xDB""\x8C""\xD8""\xAF"".\n\nSee [\xD8""\xB1""\xD8""\xA7""\xD9""\x87""\xD9""\x86""\xD9""\x85""\xD8""\xA7""\xDB""\x8C"" \xD8""\xA8""\xD8""\xB1""\xD9""\x86""\xD8""\xAF""](https://example.com/guide) for details (section 2).\n\n\xD8""\xA7""\xDB""\x8C""\xD9""\x86"" **\xD9""\xBE""\xDB""\x8C""\xD8""\xA7""\xD9""\x85"" \xD9""\x85""\xD9""\x87""\xD9""\x85""** \xD8""\xB4""\xD8""\xA7""\xD9""\x85""\xD9""\x84"" *English emphasis* \xD9""\x88"" \xD8""\xB9""\xD8""\xAF""\xD8""\xAF"" 42 \xD8""\xA7""\xD8""\xB3""\xD8""\xAA"".\n\n\xE2""\x80""\x94"" 3 \xD9""\x85""\xD9""\x88""\xD8""\xB1""\xD8""\xAF"" \xD8""\xA8""\xD8""\xA7""\xD9""\x82""\xDB""\x8C"" \xD9""\x85""\xD8""\xA7""\xD9""\x86""\xD8""\xAF""\xD9""\x87"": A, B \xD9""\x88"" C.\n\n\xD8""\xB4""\xD9""\x86""\xD8""\xA7""\xD8""\xB3""\xD9""\x87""\xD9""\x94"" \xD9""\x85""\xD8""\xAD""\xD8""\xAA""\xD9""\x88""\xD8""\xA7"" content_id=7f3a-9c2e \xD8""\xA8""\xD8""\xA7"" \xD9""\x86""\xD8""\xB3""\xD8""\xAE""\xD9""\x87""\xD9""\x94"" v1.5.0 \xD9""\x87""\xD9""\x85""\xD8""\xA7""\xD9""\x87""\xD9""\x86""\xDA""\xAF"" \xD8""\xA7""\xD8""\xB3""\xD8""\xAA"" (PLAN-01).\n\n```json\n{\"caption\": \"\xD9""\x82""\xD9""\x87""\xD9""\x88""\xD9""\x87""\xD9""\x94"" \xD8""\xAA""\xD8""\xA7""\xD8""\xB2""\xD9""\x87""\", \"posts\": 3}\n```\n\n- \xD9""\x85""\xD9""\x88""\xD8""\xB1""\xD8""\xAF"" \xD8""\xA7""\xD9""\x88""\xD9""\x84"" \xD8""\xA8""\xD8""\xA7"" `id=42`\n- second item \xD8""\xA8""\xD8""\xA7"" \xD9""\x85""\xD8""\xAA""\xD9""\x86"" \xD9""\x81""\xD8""\xA7""\xD8""\xB1""\xD8""\xB3""\xDB""\x8C""\n";
static const char *USERS[3] = { "\xDA""\xAF""\xD8""\xB2""\xD8""\xA7""\xD8""\xB1""\xD8""\xB4"" (\xD9""\x86""\xD8""\xB3""\xD8""\xAE""\xD9""\x87"" 2) \xD8""\xA2""\xD9""\x85""\xD8""\xA7""\xD8""\xAF""\xD9""\x87"" \xD8""\xA7""\xD8""\xB3""\xD8""\xAA"": report_2026-12.pdf \xD9""\x88"" https://example.com/r?id=7 \xD8""\xB3""\xD8""\xA7""\xD8""\xB9""\xD8""\xAA"" 10:30.", "Please check (3 posts, 2 reels) for \xDA""\xA9""\xD9""\x85""\xD9""\xBE""\xDB""\x8C""\xD9""\x86"" \xD8""\xB2""\xD9""\x85""\xD8""\xB3""\xD8""\xAA""\xD8""\xA7""\xD9""\x86""\xD9""\x87"" by 12/20, file brief_v2.pdf", "42 \xE2""\x80""\x94"" \xD8""\xB3""\xD9""\x84""\xD8""\xA7""\xD9""\x85""\xD8""\x8C"" \xD8""\xA7""\xDB""\x8C""\xD9""\x86"" \xD9""\xBE""\xDB""\x8C""\xD8""\xA7""\xD9""\x85"" \xD8""\xA8""\xD8""\xA7"" \xD8""\xB9""\xD8""\xAF""\xD8""\xAF"" \xD8""\xB4""\xD8""\xB1""\xD9""\x88""\xD8""\xB9"" \xD9""\x85""\xDB""\x8C""\xE2""\x80""\x8C""\xD8""\xB4""\xD9""\x88""\xD8""\xAF"" (first strong is Persian)." };
static int shots;
static const char *dir(void) { const char *d = getenv("QA_SHOTS"); return d && *d ? d : "out/qa04-bidi"; }
static void look(bb_shell *sh, bb_ui_state *st, int fa, int light, int w, int h) {
    bb_theme_cancel(&st->theme); bb_theme_set_mode(&st->theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(st, NULL); bb_ui_state_set_locale(st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
    bb_shell_resize(sh, w, h, 1.0f); tk_frames(sh, 30);
}
int main(void) {
    bb_ui_state st; bbf_error e; bb_shell *sh; fx_server *s; bb_agent *m; int u, fa, light, sz, i;
    bbf_mkdirs(dir());
    bb_ui_state_init(&st, NULL, BBF_LOCALE_EN);
    st.reduce_motion = 1; st.reduce_motion_follow_os = 0;
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    if (!sh) return 1;
    cui_a11y_enable(tk_ui(sh), true);
    tk_frames(sh, 3);
    bb_router_navigate_id(&st.router, "AGENT-01", NULL, 0, &e); tk_frames(sh, 4);
    m = bb_shell_agent_model(sh);
    s = fx_new(); fx_seed(s);
    agent_preview_bind(sh, s); tk_frames(sh, 6);
    bb_agent_new_chat(m); tk_frames(sh, 4);
    for (u = 0; u < 3; u++) {
        {   static char alt[8192]; const char *af = getenv("QA04_ANSWER_FILE"); FILE *f; size_t n;
            if (af && (f = fopen(af, "rb"))) { n = fread(alt, 1, sizeof alt - 1, f); alt[n] = 0; fclose(f); fx_set_text(s, alt); }
            else fx_set_text(s, ANSWER); }
        fx_set_script(s, FX_SCRIPT_TEXT);
        if (bb_agent_send(m, USERS[u], NULL) != BBF_OK) { printf("qa04b FAIL send %d\n", u); return 1; }
        for (i = 0; i < 300 && (bb_agent_busy(m) || bb_agent_stream_phase(m) != BB_AGS_TERMINAL); i++) { fx_advance(s, 1); tk_frames(sh, 2); }
        tk_frames(sh, 6);
    }
    {   int nu = 0, same = 0;
        for (i = 0; i < bb_agent_msg_count(m); i++) {
            const bb_ag_message *x = bb_agent_msg(m, i);
            if (x->role == BB_AGR_USER && x->nblocks && x->blocks[0].text) { if (nu < 3 && !strcmp(x->blocks[0].text, USERS[nu])) same++; nu++; }
        }
        printf("qa04b user_bubbles=%d logical_text_byte_exact=%d\n", nu, same);
    }
    for (sz = 0; sz < 2; sz++) for (fa = 0; fa < 2; fa++) for (light = 0; light < 2; light++) {
        char p[800];
        look(sh, &st, fa, light, sz ? 1280 : 1600, sz ? 720 : 1000);
        /* top of the transcript (the three user bubbles + first answer) and the bottom (latest answer) */
        snprintf(p, sizeof p, "%s/QA04_bidi-latest-answer_%s-%s_%s.png", dir(), fa ? "fa" : "en", light ? "light" : "dark", sz ? "1280x720" : "1600x1000");
        if (bb_shell_write_png(sh, p) == BBF_OK) shots++;
    }
    printf("qa04b shots=%d\n", shots);
    bb_shell_destroy(sh); fx_free(s);
    return 0;
}
