#include "bb_subs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static FILE *bb_fopen(const char *p, const char *m) {
    wchar_t wp[1024], wm[8];
    MultiByteToWideChar(CP_UTF8, 0, p, -1, wp, 1024); MultiByteToWideChar(CP_UTF8, 0, m, -1, wm, 8);
    return _wfopen(wp, wm);
}
#else
#define bb_fopen fopen
#endif

const char *bb_anim_name(bb_anim a) {
    static const char *n[] = { "static", "highlight", "pop", "rise" };
    return a >= 0 && a < BB_ANIM_COUNT ? n[a] : "?";
}

int bb_subs_sanitize(bb_subs *s) {
    int fixes = 0;
    for (int i = 0; i < s->word_count; i++) {
        bb_word *w = &s->words[i];
        if (w->start_us < 0) { w->start_us = 0; fixes++; }
        if (i > 0 && w->start_us < s->words[i - 1].end_us) { s->words[i - 1].end_us = w->start_us; fixes++; }
        if (w->end_us <= w->start_us) { w->end_us = w->start_us + 40000; fixes++; }
    }
    return fixes;
}

void bb_subs_reflow(bb_subs *s, int max_words, int max_ms, int gap_ms) {
    s->cue_count = 0;
    for (int i = 0; i < s->word_count && s->cue_count < BB_SUB_MAX_CUES;) {
        bb_cue *c = &s->cues[s->cue_count++];
        c->first_word = i; c->word_count = 0; c->start_us = s->words[i].start_us;
        while (i < s->word_count) {
            const bb_word *w = &s->words[i];
            if (c->word_count > 0) {
                const bb_word *p = &s->words[i - 1];
                if (c->word_count >= max_words || (w->end_us - c->start_us) / 1000 > max_ms || (w->start_us - p->end_us) / 1000 > gap_ms) break;
            }
            c->word_count++; c->end_us = w->end_us; i++;
            /* sentence punctuation ends a cue (Persian and Latin) */
            size_t l = strlen(w->text);
            if (l && (w->text[l - 1] == '.' || w->text[l - 1] == '?' || w->text[l - 1] == '!' ||
                      (l >= 2 && !strcmp(w->text + l - 2, "\xd8\x9f")))) break;   /* ؟ */
        }
    }
}

int bb_subs_cue_text(const bb_subs *s, int cue, char *buf, size_t cap) {
    const bb_cue *c = &s->cues[cue];
    size_t o = 0; buf[0] = 0;
    for (int k = 0; k < c->word_count; k++) {
        int n = snprintf(buf + o, cap - o, "%s%s", k ? " " : "", s->words[c->first_word + k].text);
        if (n < 0 || (size_t)n >= cap - o) break;
        o += (size_t)n;
    }
    return (int)o;
}

static void srt_time(int64_t us, char *b) {
    int64_t ms = us / 1000;
    sprintf(b, "%02lld:%02lld:%02lld,%03lld", (long long)(ms / 3600000), (long long)(ms / 60000 % 60), (long long)(ms / 1000 % 60), (long long)(ms % 1000));
}

int bb_subs_write_srt(const bb_subs *s, const char *path) {
    FILE *f = bb_fopen(path, "wb");
    if (!f) return -1;
    char a[32], b[32], text[4096];
    for (int i = 0; i < s->cue_count; i++) {
        srt_time(s->cues[i].start_us, a); srt_time(s->cues[i].end_us, b);
        bb_subs_cue_text(s, i, text, sizeof text);
        /* RLE..PDF is not added: SRT consumers differ; base direction follows first strong letter */
        fprintf(f, "%d\r\n%s --> %s\r\n%s\r\n\r\n", i + 1, a, b, text);
    }
    return fclose(f) == 0 ? 0 : -1;
}

static void ass_time(int64_t us, char *b) {
    int64_t cs = us / 10000;
    sprintf(b, "%lld:%02lld:%02lld.%02lld", (long long)(cs / 360000), (long long)(cs / 6000 % 60), (long long)(cs / 100 % 60), (long long)(cs % 100));
}
/* 0xAARRGGBB (AA = transparency, 0 opaque) -> ASS &HAABBGGRR */
static void ass_color(uint32_t c, char *b) {
    sprintf(b, "&H%02X%02X%02X%02X", (c >> 24) & 255, c & 255, (c >> 8) & 255, (c >> 16) & 255);
}
static void ass_bgr(uint32_t c, char *b) { sprintf(b, "&H%02X%02X%02X&", c & 255, (c >> 8) & 255, (c >> 16) & 255); }

/* ASS override braces in user text are neutralised (no tag injection). */
static void ass_escape(const char *in, char *out, size_t cap) {
    size_t o = 0;
    for (const char *p = in; *p && o + 3 < cap; p++) {
        if (*p == '{') { out[o++] = '('; continue; }
        if (*p == '}') { out[o++] = ')'; continue; }
        if (*p == '\\') { out[o++] = '/'; continue; }
        if (*p == '\n' || *p == '\r') { out[o++] = ' '; continue; }
        out[o++] = *p;
    }
    out[o] = 0;
}

void bb_sub_preset(bb_anim anim, bb_sub_style *st, int W, int H) {
    memset(st, 0, sizeof *st);
    snprintf(st->name, sizeof st->name, "BB-%s", bb_anim_name(anim));
    snprintf(st->font, sizeof st->font, "Vazirmatn");
    st->anim = anim;
    float base = (float)(H > W ? W : H);
    st->size = base * 0.068f;
    st->primary = 0x00FFFFFF; st->highlight = 0x00FFD23F; st->outline_color = 0x00101018; st->shadow_color = 0x80000000;
    st->box_color = 0x40101018;
    st->outline = base * 0.006f; st->shadow = base * 0.004f;
    st->bold = true; st->alignment = 2;
    /* Instagram-style safe area: keep clear of the bottom caption/actions band (~20 % of height)
     * and the right-hand action rail (~12 % of width). Values are proposals, owner-tunable. */
    st->margin_v = (int)(H * 0.22f); st->margin_h = (int)(W * 0.12f);
    switch (anim) {
    case BB_ANIM_STATIC: st->box = true; st->outline = base * 0.012f; st->highlight = st->primary; break;
    case BB_ANIM_HIGHLIGHT: break;
    case BB_ANIM_POP: st->highlight = 0x0044E0FF; st->size = base * 0.075f; break;
    case BB_ANIM_RISE: st->highlight = 0x00FF6B9A; st->alignment = 5; st->margin_v = 0; break;
    default: break;
    }
}

int bb_subs_write_ass(const bb_subs *s, const bb_sub_style *st, const char *path) {
    FILE *f = bb_fopen(path, "wb");
    if (!f) return -1;
    char pc[16], hc[16], oc[16], sc[16], bc[16];
    ass_color(st->primary, pc); ass_color(st->highlight, hc); ass_color(st->outline_color, oc);
    ass_color(st->shadow_color, sc); ass_color(st->box_color, bc);
    fprintf(f, "\xEF\xBB\xBF[Script Info]\r\nScriptType: v4.00+\r\nPlayResX: %d\r\nPlayResY: %d\r\n"
               "WrapStyle: 0\r\nScaledBorderAndShadow: yes\r\nYCbCr Matrix: TV.709\r\n\r\n",
            s->canvas_w, s->canvas_h);
    /* Encoding -1: libass picks each event's base direction from its first strong character.
     * With the usual 1 (or 0) the paragraph is left-to-right and Persian word order comes out
     * reversed (measured, SUB-BIDI-ORDER). */
    fprintf(f, "[V4+ Styles]\r\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, "
               "Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, "
               "MarginL, MarginR, MarginV, Encoding\r\n");
    fprintf(f, "Style: %s,%s,%.1f,%s,%s,%s,%s,%d,0,0,0,100,100,0,0,%d,%.1f,%.1f,%d,%d,%d,%d,-1\r\n\r\n",
            st->name, st->font, st->size, pc, hc, st->box ? bc : oc, st->box ? bc : sc, st->bold ? -1 : 0,
            st->box ? 3 : 1, st->outline, st->shadow, st->alignment, st->margin_h, st->margin_h, st->margin_v);
    fprintf(f, "[Events]\r\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\r\n");
    char a[32], b[32], hl[16], pr[16], esc[512];
    ass_bgr(st->highlight, hl); ass_bgr(st->primary, pr);
    for (int i = 0; i < s->cue_count; i++) {
        const bb_cue *c = &s->cues[i];
        ass_time(c->start_us, a); ass_time(c->end_us, b);
        fprintf(f, "Dialogue: 0,%s,%s,%s,,0,0,0,,", a, b, st->name);
        if (st->anim == BB_ANIM_RISE) {
            int cx = s->canvas_w / 2, y = (int)(s->canvas_h * 0.62f);
            fprintf(f, "{\\move(%d,%d,%d,%d,0,220)\\fad(180,120)}", cx, y + 40, cx, y);
        }
        for (int k = 0; k < c->word_count; k++) {
            const bb_word *w = &s->words[c->first_word + k];
            long t0 = (long)((w->start_us - c->start_us) / 1000), t1 = (long)((w->end_us - c->start_us) / 1000);
            ass_escape(w->text, esc, sizeof esc);
            if (k) fputs(" ", f);
            switch (st->anim) {
            case BB_ANIM_HIGHLIGHT:
                fprintf(f, "{\\1c%s\\fscx100\\fscy100\\t(%ld,%ld,\\1c%s\\fscx110\\fscy110)\\t(%ld,%ld,\\1c%s\\fscx100\\fscy100)}%s",
                        pr, t0, t0 + 60, hl, t1, t1 + 60, pr, esc);
                break;
            case BB_ANIM_POP:
                fprintf(f, "{\\alpha&HFF&\\fscx60\\fscy60\\t(%ld,%ld,\\alpha&H00&\\fscx112\\fscy112)\\t(%ld,%ld,\\fscx100\\fscy100)"
                           "\\1c%s\\t(%ld,%ld,\\1c%s)\\t(%ld,%ld,\\1c%s)}%s",
                        t0, t0 + 90, t0 + 90, t0 + 160, pr, t0, t0 + 1, hl, t1, t1 + 1, pr, esc);
                break;
            case BB_ANIM_RISE:
                fprintf(f, "{\\1c%s\\t(%ld,%ld,\\1c%s)\\t(%ld,%ld,\\1c%s)}%s", pr, t0, t0 + 40, hl, t1, t1 + 40, pr, esc);
                break;
            default:
                if (w->emphasis) fprintf(f, "{\\1c%s}%s{\\1c%s}", hl, esc, pr);
                else fputs(esc, f);
                break;
            }
        }
        fputs("\r\n", f);
    }
    return fclose(f) == 0 ? 0 : -1;
}

int bb_subs_save_tsv(const bb_subs *s, const char *path) {
    FILE *f = bb_fopen(path, "wb");
    if (!f) return -1;
    for (int i = 0; i < s->word_count; i++)
        fprintf(f, "%lld\t%lld\t%.3f\t%s\n", (long long)(s->words[i].start_us / 1000), (long long)(s->words[i].end_us / 1000),
                s->words[i].confidence, s->words[i].text);
    return fclose(f) == 0 ? 0 : -1;
}

int bb_subs_load_tsv(bb_subs *s, const char *path) {
    FILE *f = bb_fopen(path, "rb");
    if (!f) return -1;
    char line[512];
    s->word_count = 0;
    while (fgets(line, sizeof line, f) && s->word_count < BB_SUB_MAX_WORDS) {
        long long a, b; float conf = -1; char text[128];
        int n = sscanf(line, "%lld\t%lld\t%f\t%127[^\r\n]", &a, &b, &conf, text);
        if (n < 4) { conf = -1; n = sscanf(line, "%lld\t%lld\t%127[^\r\n]", &a, &b, text); if (n < 3) continue; }
        bb_word *w = &s->words[s->word_count++];
        memset(w, 0, sizeof *w);
        w->start_us = a * 1000; w->end_us = b * 1000; w->confidence = conf;
        snprintf(w->text, sizeof w->text, "%s", text);
    }
    fclose(f);
    return s->word_count;
}

int bb_subs_load_srt(bb_subs *s, const char *path) {
    FILE *f = bb_fopen(path, "rb");
    if (!f) return -1;
    char line[2048];
    s->word_count = 0; s->cue_count = 0;
    int h1, m1, s1, ms1, h2, m2, s2, ms2;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, "%d:%d:%d,%d --> %d:%d:%d,%d", &h1, &m1, &s1, &ms1, &h2, &m2, &s2, &ms2) != 8) continue;
        int64_t a = ((h1 * 3600LL + m1 * 60 + s1) * 1000 + ms1) * 1000, b = ((h2 * 3600LL + m2 * 60 + s2) * 1000 + ms2) * 1000;
        if (!fgets(line, sizeof line, f)) break;
        line[strcspn(line, "\r\n")] = 0;
        bb_cue *c = &s->cues[s->cue_count++];
        c->first_word = s->word_count; c->word_count = 0; c->start_us = a; c->end_us = b;
        int nw = 1; for (char *p = line; *p; p++) if (*p == ' ') nw++;
        int k = 0;
        for (char *t = line; *t && s->word_count < BB_SUB_MAX_WORDS; k++) {
            while (*t == ' ') t++;
            if (!*t) break;
            char *e = t; while (*e && *e != ' ') e++;
            bb_word *w = &s->words[s->word_count++];
            memset(w, 0, sizeof *w);
            snprintf(w->text, sizeof w->text, "%.*s", (int)(e - t), t);
            t = e;
            w->start_us = a + (b - a) * k / nw; w->end_us = a + (b - a) * (k + 1) / nw; w->confidence = -1;
            c->word_count++;
        }
    }
    fclose(f);
    return s->cue_count;
}
