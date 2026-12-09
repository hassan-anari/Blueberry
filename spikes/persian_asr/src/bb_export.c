/* TXT / SRT / JSON export of an engine-independent bb_asr_result. */
#include "bb_export.h"
#include "bb_platform.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *ts_name(bb_word_ts_kind k) {
    switch (k) {
    case BB_WORD_TS_NATIVE: return "native";
    case BB_WORD_TS_CTC_AGGREGATED: return "ctc_aggregated";
    case BB_WORD_TS_TOKEN: return "token";
    default: return "none";
    }
}
const char *bb_word_ts_name(bb_word_ts_kind k) { return ts_name(k); }

int bb_export_txt(const bb_asr_result *r, const char *path) {
    char *t = bb_asr_result_text(r);
    size_t n = strlen(t);
    int rc = bb_write_file_atomic(path, t, n);
    free(t);
    return rc;
}

static void srt_time(char *o, double s) {
    if (s < 0) s = 0;
    long ms = (long)(s * 1000 + 0.5);
    sprintf(o, "%02ld:%02ld:%02ld,%03ld", ms / 3600000, (ms / 60000) % 60, (ms / 1000) % 60, ms % 1000);
}
static int utf8_len(const char *s) { int n = 0; for (; *s; s++) if ((*s & 0xC0) != 0x80) n++; return n; }

static int ends_with(const char *s, const char *suf) { size_t a = strlen(s), b = strlen(suf); return a >= b && !memcmp(s + a - b, suf, b); }
static int ends_sentence(const char *w) { return ends_with(w, ".") || ends_with(w, "!") || ends_with(w, "?") || ends_with(w, "\xD8\x9F"); }
/* cues: split segments at word boundaries to <= max_chars and <= max_s; without word times, one cue per segment */
int bb_export_srt(const bb_asr_result *r, const char *path, int max_chars, double max_s) {
    FILE *f = bb_fopen(path, "wb"); if (!f) return -1;
    int cue = 0; char a[32], b[32];
    for (int i = 0; i < r->n_segs; i++) {
        const bb_asr_segment *s = &r->segs[i];
        if (!s->text[0]) continue;
        if (s->n_words == 0) {
            srt_time(a, s->start); srt_time(b, s->end > s->start ? s->end : s->start + 1);
            fprintf(f, "%d\r\n%s --> %s\r\n%s\r\n\r\n", ++cue, a, b, s->text);
            continue;
        }
        int k = 0;
        while (k < s->n_words) {
            int j = k, chars = 0; char line[4096]; line[0] = 0;
            while (j < s->n_words) {
                int wl = utf8_len(s->words[j].text) + (j > k);
                if (j > k && (chars + wl > max_chars || s->words[j].end - s->words[k].start > max_s)) break;
                if (j > k) strcat(line, " ");
                if (strlen(line) + strlen(s->words[j].text) + 2 < sizeof line) strcat(line, s->words[j].text);
                chars += wl; j++;
                if (ends_sentence(s->words[j - 1].text) && chars > max_chars / 2) break;
            }
            double st = s->words[k].start, en = s->words[j - 1].end;
            if (en <= st) en = st + 0.3;
            srt_time(a, st); srt_time(b, en);
            fprintf(f, "%d\r\n%s --> %s\r\n%s\r\n\r\n", ++cue, a, b, line);
            k = j;
        }
    }
    return fclose(f);
}

char *bb_result_json(const bb_asr_result *r, const char *extra_json) {
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "schema", "blueberry.asr.result/1");
    cJSON_AddStringToObject(o, "engine", r->engine);
    cJSON_AddStringToObject(o, "package_id", r->package_id);
    cJSON_AddStringToObject(o, "package_version", r->package_version);
    cJSON_AddStringToObject(o, "word_timestamps", ts_name(r->word_ts));
    cJSON_AddNumberToObject(o, "audio_s", r->audio_s);
    cJSON_AddNumberToObject(o, "infer_s", r->infer_s);
    cJSON_AddNumberToObject(o, "rtf", r->audio_s > 0 ? r->infer_s / r->audio_s : 0);
    char *t = bb_asr_result_text(r); cJSON_AddStringToObject(o, "text", t); free(t);
    cJSON *segs = cJSON_AddArrayToObject(o, "segments");
    for (int i = 0; i < r->n_segs; i++) {
        const bb_asr_segment *s = &r->segs[i];
        cJSON *js = cJSON_CreateObject();
        cJSON_AddNumberToObject(js, "start", s->start); cJSON_AddNumberToObject(js, "end", s->end);
        cJSON_AddStringToObject(js, "text", s->text);
        if (s->n_words) {
            cJSON *ws = cJSON_AddArrayToObject(js, "words");
            for (int k = 0; k < s->n_words; k++) {
                cJSON *w = cJSON_CreateObject();
                cJSON_AddStringToObject(w, "w", s->words[k].text);
                cJSON_AddNumberToObject(w, "s", s->words[k].start); cJSON_AddNumberToObject(w, "e", s->words[k].end);
                if (s->words[k].has_confidence) cJSON_AddNumberToObject(w, "c", s->words[k].confidence);
                cJSON_AddItemToArray(ws, w);
            }
        }
        cJSON_AddItemToArray(segs, js);
    }
    if (extra_json) { cJSON *x = cJSON_Parse(extra_json); if (x) cJSON_AddItemToObject(o, "metrics", x); }
    char *s = cJSON_PrintUnformatted(o); cJSON_Delete(o);
    return s;
}

int bb_export_json(const bb_asr_result *r, const char *path, const char *extra_json) {
    char *s = bb_result_json(r, extra_json);
    int rc = bb_write_file_atomic(path, s, strlen(s));
    free(s);
    return rc;
}
