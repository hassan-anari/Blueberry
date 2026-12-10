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
 *   - emphasis = 0 and highlight = false when the request carries no `semantic` member (unchanged I01/I02 output);
 *     with `semantic` (native 1.5.0, feature semantic_rules) the private Rules semantic sets them (bbs_semantic.c).
 * Identity: document_id/content_id from the request; transcript {transcript_id, sha256 = verified SHA-256(JCS)};
 * media/language/style_ref/style/rules copied verbatim from the request. */
#include "bbs_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BBS_PAUSE_BREAK_US 700000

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
    static const char *const KO[] = {"semantic", 0};   /* 1.5.0, feature semantic_rules (PH06-IJ-ADOPT01) */
    if (bbs_v_keys(v, in, "input", K, KO)) goto bad;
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

    /* private Rules semantic (PH06-IJ-ADOPT01): recommendations + user overrides per transcript word, before grouping */
    const cJSON *sem = cJSON_GetObjectItemCaseSensitive(in, "semantic");
    double *s_emph = NULL; int *s_hl = NULL; unsigned char *s_brk = NULL;
    if (sem) {
        int nws = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(tr, "words"));
        s_emph = (double *)calloc((size_t)nws + 1, sizeof *s_emph); s_hl = (int *)calloc((size_t)nws + 1, sizeof *s_hl);
        s_brk = (unsigned char *)calloc((size_t)nws + 1, 1);
        if (!s_emph || !s_hl || !s_brk) { free(s_emph); free(s_hl); free(s_brk); snprintf(o->msg, sizeof o->msg, "out of memory"); return o->status = BBF_E_INTERNAL; }
        int ss = bbs_semantic_apply(c, sem, tr, hex, doc_id, nws, s_emph, s_hl, s_brk, o->msg, sizeof o->msg, err, sizeof err);
        if (ss != BBF_OK) { free(s_emph); free(s_hl); free(s_brk); o->msg[0] = 0; snprintf(o->msg, sizeof o->msg, "%s", err); return o->status = ss; }
    }
    int64_t L = (int64_t)cJSON_GetObjectItemCaseSensitive(rules, "max_chars_per_line")->valuedouble;
    int64_t N = (int64_t)cJSON_GetObjectItemCaseSensitive(rules, "max_lines")->valuedouble;
    int64_t min_cue = (int64_t)cJSON_GetObjectItemCaseSensitive(rules, "min_cue_us")->valuedouble;
    double max_cps = cJSON_GetObjectItemCaseSensitive(rules, "max_cps")->valuedouble;
    const char *tdir = cJSON_GetObjectItemCaseSensitive(tr, "direction")->valuestring;
    const cJSON *words = cJSON_GetObjectItemCaseSensitive(tr, "words");
    int nw = cJSON_GetArraySize(words);
    wref *w = (wref *)calloc((size_t)nw + 1, sizeof(wref));
    int *cstart = (int *)calloc((size_t)nw + 2, sizeof(int));
    if (!w || !cstart) { free(w); free(cstart); free(s_emph); free(s_hl); free(s_brk); snprintf(o->msg, sizeof o->msg, "out of memory"); return o->status = BBF_E_INTERNAL; }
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
                    if (s_brk && s_brk[j - 1]) break;   /* user break_after override (semantic) */
                    int64_t gap = w[j].s - w[j - 1].e;
                    if (gap >= BBS_PAUSE_BREAK_US) break;
                    lw[n] = w[j].text;
                    if (bbs_wrap(lw, n + 1, (int)L, NULL) > N) break;
                } else if (n >= 64) {   /* >64 words at one instant: cannot be represented without a zero-length cue */
                    free(w); free(cstart); free(s_emph); free(s_hl); free(s_brk);
                    snprintf(o->msg, sizeof o->msg, "more than 64 transcript words overlap at %lld us: not representable as non-overlapping cues", (long long)cue_start);
                    return o->status = BBF_E_UNSUPPORTED;
                }
                if (w[j].e > max_end) max_end = w[j].e;
                lw[n++] = w[j].text; j++;
            }
            i = j;
            if ((ncue & 1023) == 0 && bbs_ctx_stop(c)) { int st = bbs_ctx_stop(c); free(w); free(cstart); free(s_emph); free(s_hl); free(s_brk); return o->status = st; }
        }
        cstart[ncue] = nw;
    }
    if (ncue > 20000) { free(w); free(cstart); free(s_emph); free(s_hl); free(s_brk); snprintf(o->msg, sizeof o->msg, "transcript needs %d cues, the document holds at most 20000", ncue); return o->status = BBF_E_UNSUPPORTED; }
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
        /* PH06-I02 (F5): s <= 2^53-1 and min_cue_us <= 2^53-1, so s + min_cue_us cannot overflow int64 but can pass the
         * contract's media-time maximum when nothing clips it (last cue). That is a predictable input limit, reported as
         * BBF_E_UNSUPPORTED (no clamping: the rule end >= start + min_cue_us would silently not hold) instead of failing the
         * self-check with BBF_E_INTERNAL. Transcript words and their timings are untouched either way. */
        if (e > BBS_MAX_US) {
            cJSON_Delete(doc); free(w); free(cstart); free(s_emph); free(s_hl); free(s_brk);
            snprintf(o->msg, sizeof o->msg, "cue c%06d would end at %.0f us (start + rules.min_cue_us / reading time), beyond the maximum media time %lld us",
                     k + 1, (double)e, (long long)BBS_MAX_US);
            return o->status = BBF_E_UNSUPPORTED;
        }
        if (k + 1 < ncue && e > w[cstart[k + 1]].s) { /* defensive: cannot happen (next cue starts after s, see must_join) */
            cJSON_Delete(doc); free(w); free(cstart); free(s_emph); free(s_hl); free(s_brk); snprintf(o->msg, sizeof o->msg, "internal: overlapping cue"); return o->status = BBF_E_INTERNAL; }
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
        for (int i = a; i < b; i++) { any_rtl |= bbs_has_dir(w[i].text, 1); any_ltr |= bbs_has_dir(w[i].text, 0); }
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
            cJSON_AddNumberToObject(cw, "emphasis", s_emph ? s_emph[i] : 0);
            cJSON_AddBoolToObject(cw, "highlight", s_hl ? s_hl[i] : 0);
            cJSON_AddStringToObject(cw, "origin", "asr");
            cJSON_AddItemToArray(ws, cw);
        }
        cJSON_AddNullToObject(cue, "style_override");
        cJSON_AddItemToArray(cues, cue);
        if ((k & 511) == 0) { int st = bbs_ctx_stop(c); if (st) { cJSON_Delete(doc); free(w); free(cstart); free(s_emph); free(s_hl); free(s_brk); return o->status = st; } }
    }
    free(w); free(cstart); free(s_emph); free(s_hl); free(s_brk);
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
