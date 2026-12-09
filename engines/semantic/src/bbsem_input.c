/* J1: immutable projection of a canonical blueberry.transcript.v1 (contracts/v1/schemas/native/transcript.v1.json).
 * The projection copies, never rewrites: word ids, text bytes, order, start/end microseconds and segment ids are kept
 * exactly. Validation follows the frozen schema for the members the projection uses; unknown optional members are
 * ignored as contracts/v1/SPEC.md requires of v1.0 readers. The component does not compute the host's JCS transcript
 * digest; it computes its own projection digest (documented in INTERFACE_PROPOSAL.md) for revision binding. */
#include "bbsem_internal.h"
#include "bbsem_sha256.h"
#include "cJSON.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define MAX_WORDS 200000

static int match_id(const char *s, char lead) { /* ^<lead>[0-9]{6,9}$ */
    size_t n, i;
    if (!s || s[0] != lead) return 0;
    n = strlen(s);
    if (n < 7 || n > 10) return 0;
    for (i = 1; i < n; i++) if (s[i] < '0' || s[i] > '9') return 0;
    return 1;
}
static int match_uuid(const char *s) { /* lowercase canonical UUID (common.v1 Uuid) */
    size_t i;
    if (!s || strlen(s) != 36) return 0;
    for (i = 0; i < 36; i++) {
        char c = s[i];
        if (i == 8 || i == 13 || i == 18 || i == 23) { if (c != '-') return 0; }
        else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return 0;
    }
    return strcmp(s, "00000000-0000-0000-0000-000000000000") != 0;
}
static int match_lang(const char *s) { /* ^[a-z]{2,3}(-[A-Za-z0-9]{2,8})?$ */
    size_t i = 0, n;
    if (!s) return 0;
    while (s[i] >= 'a' && s[i] <= 'z') i++;
    if (i < 2 || i > 3) return 0;
    if (!s[i]) return 1;
    if (s[i] != '-') return 0;
    n = strlen(s + i + 1);
    if (n < 2 || n > 8) return 0;
    for (i = i + 1; s[i]; i++) if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= '0' && s[i] <= '9'))) return 0;
    return 1;
}
static int match_sha(const char *s) {
    size_t i;
    if (!s || strlen(s) != 64) return 0;
    for (i = 0; i < 64; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0;
    return 1;
}
static int get_us(const cJSON *o, const char *k, int64_t *v) {
    const cJSON *x = cJSON_GetObjectItemCaseSensitive(o, k);
    double d;
    if (!cJSON_IsNumber(x)) return 0;
    d = x->valuedouble;
    if (d < 0 || d > 9007199254740991.0 || floor(d) != d) return 0;
    *v = (int64_t)d;
    return 1;
}

static void projection_digest(bbsem_input *in) {
    bbsem_sha256_ctx c; uint8_t d[32]; char num[64]; int i;
    static const char *H = "0123456789abcdef";
    bbsem_sha256_init(&c);
    bbsem_sha256_update(&c, "bbsem-projection-v1\n", 20);
#define PUT(s) do { const char *s_ = (s); bbsem_sha256_update(&c, s_, strlen(s_)); } while (0)
    PUT(in->transcript_id); PUT("\n"); PUT(in->language); PUT("\n"); PUT(in->direction); PUT("\n");
    for (i = 0; i < in->n; i++) {
        const bbsem_word *w = &in->w[i];
        PUT(w->id); PUT("\t");
        snprintf(num, sizeof num, "%lld\t%lld\t", (long long)w->start_us, (long long)w->end_us); PUT(num);
        PUT(w->segment_id); PUT("\t"); PUT(w->text); PUT("\n");
    }
#undef PUT
    bbsem_sha256_final(&c, d);
    for (i = 0; i < 32; i++) { in->projection_sha256[2 * i] = H[d[i] >> 4]; in->projection_sha256[2 * i + 1] = H[d[i] & 15]; }
    in->projection_sha256[64] = 0;
}

static void input_free(bbsem_input *in) {
    int i;
    if (!in) return;
    for (i = 0; i < in->n; i++) { free((char *)in->w[i].id); free((char *)in->w[i].text); free((char *)in->w[i].segment_id); }
    free(in->w); free(in->transcript_id); free(in->language); free(in->direction); free(in->transcript_sha256); free(in->host_revision);
    free(in);
}

static int cmp_str(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }

static int validate_words(const bbsem_word *w, int n, bbsem_err *e) {
    int i, j;
    for (i = 0; i < n; i++) {
        size_t tl; int cps;
        if (!match_id(w[i].id, 'w')) { bbsem_seterr(e, BBSEM_E_SCHEMA, "words[%d].id invalid", i); return 0; }
        if (!match_id(w[i].segment_id, 's')) { bbsem_seterr(e, BBSEM_E_SCHEMA, "words[%d].segment_id invalid", i); return 0; }
        if (!w[i].text) { bbsem_seterr(e, BBSEM_E_SCHEMA, "words[%d].text missing", i); return 0; }
        tl = strlen(w[i].text);
        if (!bbsem_utf8_valid(w[i].text, tl)) { bbsem_seterr(e, BBSEM_E_SCHEMA, "words[%d].text is not valid UTF-8", i); return 0; }
        cps = bbsem_utf8_len(w[i].text);
        if (cps < 1 || cps > 200) { bbsem_seterr(e, BBSEM_E_SCHEMA, "words[%d].text length %d outside 1..200", i, cps); return 0; }
        if (w[i].start_us < 0 || w[i].end_us < w[i].start_us) { bbsem_seterr(e, BBSEM_E_SCHEMA, "words[%d] end_us < start_us", i); return 0; }
        if (i > 0 && w[i].start_us < w[i - 1].start_us) { bbsem_seterr(e, BBSEM_E_SCHEMA, "words not ordered by start_us at %d", i); return 0; }
    }
    /* unique ids */
    if (n > 1) {
        const char **ids = (const char **)malloc(sizeof(char *) * (size_t)n);
        if (!ids) { bbsem_seterr(e, BBSEM_E_NOMEM, "out of memory"); return 0; }
        for (i = 0; i < n; i++) ids[i] = w[i].id;
        qsort(ids, (size_t)n, sizeof *ids, cmp_str);
        for (j = 1; j < n; j++) if (!strcmp(ids[j - 1], ids[j])) { bbsem_seterr(e, BBSEM_E_SCHEMA, "duplicate word id %s", ids[j]); free(ids); return 0; }
        free(ids);
    }
    return 1;
}

bbsem_input *bbsem_input_from_words(const char *transcript_id, const char *language, const char *direction,
                                    const bbsem_word *words, int n, const char *transcript_sha256,
                                    const char *host_revision, bbsem_err *e) {
    bbsem_input *in; int i;
    if (n < 0 || n > MAX_WORDS || (n > 0 && !words)) { bbsem_seterr(e, BBSEM_E_ARG, "bad word array"); return NULL; }
    if (!match_uuid(transcript_id)) { bbsem_seterr(e, BBSEM_E_SCHEMA, "transcript_id is not a canonical UUID"); return NULL; }
    if (!match_lang(language)) { bbsem_seterr(e, BBSEM_E_SCHEMA, "language invalid"); return NULL; }
    if (!direction || (strcmp(direction, "rtl") && strcmp(direction, "ltr") && strcmp(direction, "auto"))) { bbsem_seterr(e, BBSEM_E_SCHEMA, "direction invalid"); return NULL; }
    if (transcript_sha256 && transcript_sha256[0] && !match_sha(transcript_sha256)) { bbsem_seterr(e, BBSEM_E_ARG, "transcript_sha256 must be 64 lowercase hex"); return NULL; }
    if (host_revision && strlen(host_revision) > 256) { bbsem_seterr(e, BBSEM_E_ARG, "host_revision too long"); return NULL; }
    if (!validate_words(words, n, e)) return NULL;
    in = (bbsem_input *)calloc(1, sizeof *in);
    if (!in) { bbsem_seterr(e, BBSEM_E_NOMEM, "out of memory"); return NULL; }
    in->refs = 1;
    in->transcript_id = bbsem_strdup(transcript_id); in->language = bbsem_strdup(language); in->direction = bbsem_strdup(direction);
    in->transcript_sha256 = bbsem_strdup(transcript_sha256 ? transcript_sha256 : "");
    in->host_revision = bbsem_strdup(host_revision ? host_revision : "");
    in->w = (bbsem_word *)calloc((size_t)(n ? n : 1), sizeof(bbsem_word));
    if (!in->w || !in->transcript_id || !in->language || !in->direction || !in->transcript_sha256 || !in->host_revision) {
        input_free(in); bbsem_seterr(e, BBSEM_E_NOMEM, "out of memory"); return NULL;
    }
    for (i = 0; i < n; i++) {
        in->w[i].id = bbsem_strdup(words[i].id); in->w[i].text = bbsem_strdup(words[i].text);
        in->w[i].segment_id = bbsem_strdup(words[i].segment_id);
        in->w[i].start_us = words[i].start_us; in->w[i].end_us = words[i].end_us;
        in->n = i + 1;
        if (!in->w[i].id || !in->w[i].text || !in->w[i].segment_id) { input_free(in); bbsem_seterr(e, BBSEM_E_NOMEM, "out of memory"); return NULL; }
    }
    in->n = n;
    projection_digest(in);
    return in;
}

bbsem_input *bbsem_input_from_transcript_json(const char *json, size_t len, const char *transcript_sha256,
                                              const char *host_revision, bbsem_err *e) {
    cJSON *root; const cJSON *x, *words, *it; bbsem_word *w = NULL; int n = 0, i = 0; bbsem_input *in = NULL;
    const char *tid, *lang, *dir;
    if (!json || !len || len > (64u << 20)) { bbsem_seterr(e, BBSEM_E_ARG, "empty or oversized transcript"); return NULL; }
    if (!bbsem_utf8_valid(json, len)) { bbsem_seterr(e, BBSEM_E_SCHEMA, "transcript is not valid UTF-8"); return NULL; }
    root = cJSON_ParseWithLength(json, len);
    if (!root) { bbsem_seterr(e, BBSEM_E_SCHEMA, "transcript is not valid JSON"); return NULL; }
    x = cJSON_GetObjectItemCaseSensitive(root, "schema");
    if (!cJSON_IsString(x) || strcmp(x->valuestring, "blueberry.transcript.v1")) { bbsem_seterr(e, BBSEM_E_SCHEMA, "schema is not blueberry.transcript.v1"); goto done; }
    x = cJSON_GetObjectItemCaseSensitive(root, "transcript_id"); tid = cJSON_IsString(x) ? x->valuestring : NULL;
    x = cJSON_GetObjectItemCaseSensitive(root, "language"); lang = cJSON_IsString(x) ? x->valuestring : NULL;
    x = cJSON_GetObjectItemCaseSensitive(root, "direction"); dir = cJSON_IsString(x) ? x->valuestring : NULL;
    if (!tid || !lang || !dir) { bbsem_seterr(e, BBSEM_E_SCHEMA, "transcript_id/language/direction missing"); goto done; }
    words = cJSON_GetObjectItemCaseSensitive(root, "words");
    if (!cJSON_IsArray(words)) { bbsem_seterr(e, BBSEM_E_SCHEMA, "words missing"); goto done; }
    n = cJSON_GetArraySize(words);
    if (n > MAX_WORDS) { bbsem_seterr(e, BBSEM_E_ARG, "too many words"); goto done; }
    w = (bbsem_word *)calloc((size_t)(n ? n : 1), sizeof *w);
    if (!w) { bbsem_seterr(e, BBSEM_E_NOMEM, "out of memory"); goto done; }
    cJSON_ArrayForEach(it, words) {
        const cJSON *id = cJSON_GetObjectItemCaseSensitive(it, "id"), *tx = cJSON_GetObjectItemCaseSensitive(it, "text"),
                    *sg = cJSON_GetObjectItemCaseSensitive(it, "segment_id"), *cf = cJSON_GetObjectItemCaseSensitive(it, "confidence");
        if (!cJSON_IsObject(it) || !cJSON_IsString(id) || !cJSON_IsString(tx) || !cJSON_IsString(sg)) { bbsem_seterr(e, BBSEM_E_SCHEMA, "words[%d] missing id/text/segment_id", i); goto done; }
        if (!get_us(it, "start_us", &w[i].start_us) || !get_us(it, "end_us", &w[i].end_us)) { bbsem_seterr(e, BBSEM_E_SCHEMA, "words[%d] start_us/end_us invalid", i); goto done; }
        /* confidence is ASR confidence: validated (null or 0..1) and deliberately NOT carried into the projection */
        if (!cf || !(cJSON_IsNull(cf) || (cJSON_IsNumber(cf) && cf->valuedouble >= 0 && cf->valuedouble <= 1))) { bbsem_seterr(e, BBSEM_E_SCHEMA, "words[%d].confidence invalid", i); goto done; }
        w[i].id = id->valuestring; w[i].text = tx->valuestring; w[i].segment_id = sg->valuestring;
        i++;
    }
    in = bbsem_input_from_words(tid, lang, dir, w, n, transcript_sha256, host_revision, e);
done:
    free(w);
    cJSON_Delete(root);
    return in;
}

void bbsem_input_retain(bbsem_input *in) { if (in) bbsem_atomic_add(&in->refs, 1); }
void bbsem_input_release(bbsem_input *in) { if (in && bbsem_atomic_add(&in->refs, -1) == 0) input_free(in); }
int bbsem_input_count(const bbsem_input *in) { return in ? in->n : 0; }
const bbsem_word *bbsem_input_word(const bbsem_input *in, int i) { return (in && i >= 0 && i < in->n) ? &in->w[i] : NULL; }
const char *bbsem_input_transcript_id(const bbsem_input *in) { return in ? in->transcript_id : ""; }
const char *bbsem_input_language(const bbsem_input *in) { return in ? in->language : ""; }
const char *bbsem_input_transcript_sha256(const bbsem_input *in) { return in ? in->transcript_sha256 : ""; }
const char *bbsem_input_projection_sha256(const bbsem_input *in) { return in ? in->projection_sha256 : ""; }
const char *bbsem_input_host_revision(const bbsem_input *in) { return in ? in->host_revision : ""; }
