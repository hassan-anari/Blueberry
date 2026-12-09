/* subtitle@1 compose: canonical Transcript -> canonical SubtitleDocument (SubtitleComposeInput). I-SUBTITLE, PH06-I01.
 *
 * Rules-only, deterministic, offline. The transcript is read, never modified, and every cue word is a transcript word
 * with its id, text and start/end copied verbatim (origin "asr"): no word, timing or confidence is created.
 * Cue grouping (documented in SUBTITLE_ENGINE.md §3):
 *   - a cue never spans two transcript segments, never exceeds rules.max_lines lines of rules.max_chars_per_line
 *     display characters (greedy wrap, words never split; a single word longer than a line occupies one line), never
 *     exceeds 64 words, and closes after sentence-final punctuation (. ! ? ؟ … ۔) or before a pause >= 700 ms;
 *   - cue start = first word start; cue end = max(last word end, start + rules.min_cue_us, start + chars / rules.max_cps)
 *     clipped to the next cue's start but never before its own last word end; cues never overlap and always have a
 *     positive duration (words that start at the same instant as the cue they would follow are kept in that cue);
 *   - Cue.lines = wrapped line count; Cue.direction from the transcript direction and the cue text's strong characters;
 *   - emphasis = 0 and highlight = false: the contract carries no semantic annotation (INTERFACE_REQUIREMENTS IR-01).
 * Identity: document_id/content_id from the request; transcript {transcript_id, sha256 = verified SHA-256(JCS)};
 * media/language/style_ref/style/rules copied verbatim from the request. */
#include "bbs_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BBS_PAUSE_BREAK_US 700000

static int next_cp(const char **s, uint32_t *cp) {
    const unsigned char *u = (const unsigned char *)*s;
    if (!u[0]) return 0;
    int n = u[0] < 0x80 ? 1 : (u[0] & 0xE0) == 0xC0 ? 2 : (u[0] & 0xF0) == 0xE0 ? 3 : 4;
    uint32_t c = n == 1 ? u[0] : u[0] & (n == 2 ? 0x1F : n == 3 ? 0x0F : 0x07);
    for (int i = 1; i < n; i++) { if (!u[i]) { n = i; break; } c = (c << 6) | (u[i] & 0x3F); }
    *s += n; *cp = c; return 1;
}
static int zero_width(uint32_t c) {
    return c == 0x200B || c == 0x200C || c == 0x200D || c == 0x200E || c == 0x200F || (c >= 0x202A && c <= 0x202E) ||
           (c >= 0x2066 && c <= 0x2069) || c == 0xFEFF || (c >= 0x064B && c <= 0x065F) || c == 0x0670 || (c >= 0x0300 && c <= 0x036F) ||
           (c >= 0xFE00 && c <= 0xFE0F) || (c >= 0x06D6 && c <= 0x06ED && c != 0x06DE && c != 0x06E9);
}
int bbs_display_len(const char *s) { uint32_t c; int n = 0; while (next_cp(&s, &c)) if (!zero_width(c)) n++; return n; }
static int strong_dir(uint32_t c) {
    if ((c >= 0x0590 && c <= 0x08FF) || (c >= 0xFB1D && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFC)) {
        if ((c >= 0x0660 && c <= 0x0669) || (c >= 0x06F0 && c <= 0x06F9) || (c >= 0x064B && c <= 0x065F) || c == 0x0670 || c == 0x060C || c == 0x061F || c == 0x061B) return -1;
        return 1;
    }
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= 0xC0 && c <= 0x24F && c != 0xD7 && c != 0xF7) || (c >= 0x370 && c <= 0x52F)) return 0;
    return -1;
}
int bbs_text_dir(const char *s) { uint32_t c; while (next_cp(&s, &c)) { int d = strong_dir(c); if (d >= 0) return d; } return -1; }
static int has_dir(const char *s, int want) { uint32_t c; while (next_cp(&s, &c)) if (strong_dir(c) == want) return 1; return 0; }

int bbs_wrap(const char *const *words, int n, int max_chars, int *line_of) {
    int line = 0, used = 0;
    for (int i = 0; i < n; i++) {
        int len = bbs_display_len(words[i]);
        if (i > 0 && used > 0 && used + 1 + len > max_chars) { line++; used = 0; }
        used += (used ? 1 : 0) + len;
        if (line_of) line_of[i] = line;
    }
    return n ? line + 1 : 0;
}
static int ends_sentence(const char *w) {
    size_t n = strlen(w);
    static const char *const P[] = {".", "!", "?", "\xD8\x9F" /* ؟ */, "\xE2\x80\xA6" /* … */, "\xDB\x94" /* ۔ */, 0};
    for (int i = 0; P[i]; i++) { size_t k = strlen(P[i]); if (n >= k && !memcmp(w + n - k, P[i], k)) return 1; }
    return 0;
}

typedef struct wref { const char *id, *text, *seg; int64_t s, e; } wref;

static cJSON *dup(const cJSON *x) { return cJSON_Duplicate(x, 1); }

int bbs_op_compose(bbs_ctx *c, const cJSON *in, bbs_out *o) {
    char err[400] = "";
    bbs_v V = {err, sizeof err, 0}, *v = &V;
    static const char *const K[] = {"schema", "document_id", "content_id", "transcript", "transcript_sha256", "media", "language",
                                    "style_ref", "style", "rules", 0};
    if (bbs_v_keys(v, in, "input", K, NULL)) goto bad;
    const char *sc = bbs_v_str(v, in, "input", "schema", 1, 64, NULL);
    if (sc && strcmp(sc, "blueberry.subtitle_compose_request.v1")) bbs_v_fail(v, "input", "schema must be blueberry.subtitle_compose_request.v1");
    const char *doc_id = bbs_v_str(v, in, "input", "document_id", 36, 36, bbs_pat_uuid);
    const char *content_id = bbs_v_str(v, in, "input", "content_id", 36, 36, bbs_pat_uuid);
    const char *tsha = bbs_v_str(v, in, "input", "transcript_sha256", 64, 64, bbs_pat_sha256);
    bbs_v_str(v, in, "input", "language", 2, 12, bbs_pat_lang);
    const cJSON *media = bbs_v_get(v, in, "input", "media", BJ_OBJ), *sref = bbs_v_get(v, in, "input", "style_ref", BJ_OBJ);
    const cJSON *style = bbs_v_get(v, in, "input", "style", BJ_OBJ), *rules = bbs_v_get(v, in, "input", "rules", BJ_OBJ);
    const cJSON *tr = bbs_v_get(v, in, "input", "transcript", BJ_OBJ);
    if (media) bbs_validate_media(v, media, "input.media");
    if (sref) bbs_validate_style_ref(v, sref, "input.style_ref");
    if (style) bbs_validate_style(v, style, "input.style");
    if (rules) bbs_validate_rules(v, rules, "input.rules");
    if (V.bad) goto bad;
    if (bbs_validate_transcript(tr, err, sizeof err)) goto bad;
    bbs_ctx_progress(c, 0.1, "verify");
    /* SHA-256(JCS(transcript)) must equal transcript_sha256 (the accepted canonicalisation, contractlib.canonical) */
    char hex[65];
    if (bbs_jcs_sha256(tr, hex)) { snprintf(o->msg, sizeof o->msg, "transcript cannot be canonicalised (JCS)"); return o->status = BBF_E_FORMAT; }
    if (strcmp(hex, tsha)) { snprintf(o->msg, sizeof o->msg, "transcript_sha256 mismatch: SHA-256(JCS(transcript)) = %s", hex); return o->status = BBF_E_VERIFY; }
    /* identity references */
    const cJSON *tci = cJSON_GetObjectItemCaseSensitive(tr, "content_id");
    if (cJSON_IsString(tci) && strcmp(tci->valuestring, content_id)) {
        snprintf(o->msg, sizeof o->msg, "input.content_id does not match transcript.content_id"); return o->status = BBF_E_ARG; }
    const cJSON *tsrc = cJSON_GetObjectItemCaseSensitive(tr, "source");
    if (strcmp(cJSON_GetObjectItemCaseSensitive(tsrc, "asset_id")->valuestring, cJSON_GetObjectItemCaseSensitive(media, "asset_id")->valuestring) ||
        strcmp(cJSON_GetObjectItemCaseSensitive(tsrc, "asset_sha256")->valuestring, cJSON_GetObjectItemCaseSensitive(media, "asset_sha256")->valuestring)) {
        snprintf(o->msg, sizeof o->msg, "input.media (asset_id/asset_sha256) does not match transcript.source"); return o->status = BBF_E_ARG; }
    if (bbs_ctx_stop(c)) return o->status = bbs_ctx_stop(c);

    int64_t L = (int64_t)cJSON_GetObjectItemCaseSensitive(rules, "max_chars_per_line")->valuedouble;
    int64_t N = (int64_t)cJSON_GetObjectItemCaseSensitive(rules, "max_lines")->valuedouble;
    int64_t min_cue = (int64_t)cJSON_GetObjectItemCaseSensitive(rules, "min_cue_us")->valuedouble;
    double max_cps = cJSON_GetObjectItemCaseSensitive(rules, "max_cps")->valuedouble;
    const char *tdir = cJSON_GetObjectItemCaseSensitive(tr, "direction")->valuestring;
    const cJSON *words = cJSON_GetObjectItemCaseSensitive(tr, "words");
    int nw = cJSON_GetArraySize(words);
    wref *w = (wref *)calloc((size_t)nw + 1, sizeof(wref));
    int *cstart = (int *)calloc((size_t)nw + 2, sizeof(int));
    if (!w || !cstart) { free(w); free(cstart); snprintf(o->msg, sizeof o->msg, "out of memory"); return o->status = BBF_E_INTERNAL; }
    { int i = 0; const cJSON *x;
      cJSON_ArrayForEach(x, words) {
        w[i].id = cJSON_GetObjectItemCaseSensitive(x, "id")->valuestring; w[i].text = cJSON_GetObjectItemCaseSensitive(x, "text")->valuestring;
        w[i].seg = cJSON_GetObjectItemCaseSensitive(x, "segment_id")->valuestring;
        w[i].s = (int64_t)cJSON_GetObjectItemCaseSensitive(x, "start_us")->valuedouble; w[i].e = (int64_t)cJSON_GetObjectItemCaseSensitive(x, "end_us")->valuedouble;
        i++; } }
    /* grouping */
    int ncue = 0;
    {
        const char *lw[64]; int i = 0;
        while (i < nw) {
            cstart[ncue++] = i;
            int n = 0; int64_t cue_start = w[i].s, max_end = w[i].e;
            lw[n++] = w[i].text;
            int j = i + 1;
            while (j < nw) {
                /* a split here would leave a zero-length cue, or overlap: the next word starts before a word of this cue ends */
                int must_join = w[j].s == cue_start || w[j].s < max_end;
                if (!must_join) {
                    if (n >= 64) break;
                    if (strcmp(w[j].seg, w[j - 1].seg)) break;
                    if (ends_sentence(w[j - 1].text)) break;
                    int64_t gap = w[j].s - w[j - 1].e;
                    if (gap >= BBS_PAUSE_BREAK_US) break;
                    lw[n] = w[j].text;
                    if (bbs_wrap(lw, n + 1, (int)L, NULL) > N) break;
                } else if (n >= 64) {   /* >64 words at one instant: cannot be represented without a zero-length cue */
                    free(w); free(cstart);
                    snprintf(o->msg, sizeof o->msg, "more than 64 transcript words overlap at %lld us: not representable as non-overlapping cues", (long long)cue_start);
                    return o->status = BBF_E_UNSUPPORTED;
                }
                if (w[j].e > max_end) max_end = w[j].e;
                lw[n++] = w[j].text; j++;
            }
            i = j;
            if ((ncue & 1023) == 0 && bbs_ctx_stop(c)) { int st = bbs_ctx_stop(c); free(w); free(cstart); return o->status = st; }
        }
        cstart[ncue] = nw;
    }
    if (ncue > 20000) { free(w); free(cstart); snprintf(o->msg, sizeof o->msg, "transcript needs %d cues, the document holds at most 20000", ncue); return o->status = BBF_E_UNSUPPORTED; }
    bbs_ctx_progress(c, 0.5, "compose");
    /* document */
    cJSON *doc = cJSON_CreateObject(), *cues = NULL;
    cJSON_AddStringToObject(doc, "schema", "blueberry.subtitle.v1");
    cJSON_AddStringToObject(doc, "document_id", doc_id);
    cJSON_AddStringToObject(doc, "content_id", content_id);
    cJSON *t = cJSON_AddObjectToObject(doc, "transcript");
    cJSON_AddStringToObject(t, "transcript_id", cJSON_GetObjectItemCaseSensitive(tr, "transcript_id")->valuestring);
    cJSON_AddStringToObject(t, "sha256", hex);
    cJSON_AddItemToObject(doc, "media", dup(media));
    cJSON_AddStringToObject(doc, "language", cJSON_GetObjectItemCaseSensitive(in, "language")->valuestring);
    cJSON_AddItemToObject(doc, "style_ref", dup(sref));
    cJSON_AddItemToObject(doc, "style", dup(style));
    cJSON_AddItemToObject(doc, "rules", dup(rules));
    cues = cJSON_AddArrayToObject(doc, "cues");
    for (int k = 0; k < ncue; k++) {
        int a = cstart[k], b = cstart[k + 1];
        int64_t s = w[a].s, last_end = w[a].e;
        int chars = 0; const char *lw[64]; int n = 0;
        for (int i = a; i < b; i++) { if (w[i].e > last_end) last_end = w[i].e; lw[n++] = w[i].text; chars += bbs_display_len(w[i].text) + (i > a); }
        int64_t e = last_end;
        if (s + min_cue > e) e = s + min_cue;
        int64_t read_us = (int64_t)ceil((double)chars / max_cps * 1e6);
        if (s + read_us > e) e = s + read_us;
        if (k + 1 < ncue && e > w[cstart[k + 1]].s) e = w[cstart[k + 1]].s;
        if (e < last_end) e = last_end;
        if (e <= s) e = s + 1;   /* only reachable when min_cue_us = 0 and the cue's words have zero duration; next cue starts later */
        if (k + 1 < ncue && e > w[cstart[k + 1]].s) { /* defensive: cannot happen (next cue starts after s, see must_join) */
            cJSON_Delete(doc); free(w); free(cstart); snprintf(o->msg, sizeof o->msg, "internal: overlapping cue"); return o->status = BBF_E_INTERNAL; }
        char id[16]; snprintf(id, sizeof id, "c%06d", k + 1);
        cJSON *cue = cJSON_CreateObject();
        cJSON_AddStringToObject(cue, "id", id);
        cJSON_AddNumberToObject(cue, "start_us", (double)s);
        cJSON_AddNumberToObject(cue, "end_us", (double)e);
        int nl = bbs_wrap(lw, n, (int)L, NULL);   /* > max_lines only for forced joins (overlapping/simultaneous words) */
        cJSON_AddNumberToObject(cue, "lines", (double)(nl < 1 ? 1 : nl > 3 ? 3 : nl));
        /* direction: explicit transcript direction unless the cue has only strong characters of the other direction */
        const char *dir;
        int any_rtl = 0, any_ltr = 0;
        for (int i = a; i < b; i++) { any_rtl |= has_dir(w[i].text, 1); any_ltr |= has_dir(w[i].text, 0); }
        if (!strcmp(tdir, "rtl")) dir = (!any_rtl && any_ltr) ? "ltr" : "rtl";
        else if (!strcmp(tdir, "ltr")) dir = (!any_ltr && any_rtl) ? "rtl" : "ltr";
        else { int d = -1; for (int i = a; i < b && d < 0; i++) d = bbs_text_dir(w[i].text); dir = d == 1 ? "rtl" : d == 0 ? "ltr" : "auto"; }
        cJSON_AddStringToObject(cue, "direction", dir);
        cJSON *ws = cJSON_AddArrayToObject(cue, "words");
        for (int i = a; i < b; i++) {
            cJSON *cw = cJSON_CreateObject();
            cJSON_AddStringToObject(cw, "word_id", w[i].id);
            cJSON_AddStringToObject(cw, "text", w[i].text);
            cJSON_AddNumberToObject(cw, "start_us", (double)w[i].s);
            cJSON_AddNumberToObject(cw, "end_us", (double)w[i].e);
            cJSON_AddNumberToObject(cw, "emphasis", 0);
            cJSON_AddFalseToObject(cw, "highlight");
            cJSON_AddStringToObject(cw, "origin", "asr");
            cJSON_AddItemToArray(ws, cw);
        }
        cJSON_AddNullToObject(cue, "style_override");
        cJSON_AddItemToArray(cues, cue);
        if ((k & 511) == 0) { int st = bbs_ctx_stop(c); if (st) { cJSON_Delete(doc); free(w); free(cstart); return o->status = st; } }
    }
    free(w); free(cstart);
    /* self-check: the produced document satisfies the SubtitleDocument schema and semantic rules */
    if (bbs_validate_document(doc, err, sizeof err)) {
        cJSON_Delete(doc); snprintf(o->msg, sizeof o->msg, "internal: composed document invalid: %s", err); return o->status = BBF_E_INTERNAL; }
    bbs_ctx_progress(c, 1.0, "done");
    o->output = doc;
    return o->status = BBF_OK;
bad:
    snprintf(o->msg, sizeof o->msg, "%s", err);
    return o->status = BBF_E_ARG;
}
