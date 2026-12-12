/* Discovery research workspace model (PH04-DISC-I01; owner: B-UI). See bb_discovery.h. */
#include "bb_discovery.h"
#include "bbf/bbf_storage_research.h"
#include <cJSON.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const k_intent[BB_RS_INTENT_COUNT] = { "hook", "format", "story", "fact", "audience", "cta", "observation", "other" };
static const char *const k_media[BB_RS_MEDIA_COUNT] = { "reel", "image", "carousel", "article", "video", "other", "unknown" };
static const char *const k_avail[BB_RS_AVAIL_COUNT] = { "not_checked", "user_reported_reachable", "user_reported_unreachable" };
static const char *const k_metric[BB_RS_METRIC_COUNT] = { "views", "likes", "comments", "saves", "shares" };

static int idx_of(const char *const *names, int n, const char *t, int dflt) {
    int i;
    if (t) for (i = 0; i < n; i++) if (!strcmp(names[i], t)) return i;
    return dflt;
}
const char *bb_rs_intent_name(int i) { return k_intent[i >= 0 && i < BB_RS_INTENT_COUNT ? i : BB_RS_INTENT_OTHER]; }
int bb_rs_intent_of(const char *t) { return idx_of(k_intent, BB_RS_INTENT_COUNT, t, BB_RS_INTENT_OTHER); }
const char *bb_rs_media_name(int m) { return k_media[m >= 0 && m < BB_RS_MEDIA_COUNT ? m : BB_RS_MEDIA_UNKNOWN]; }
int bb_rs_media_of(const char *t) { return idx_of(k_media, BB_RS_MEDIA_COUNT, t, BB_RS_MEDIA_UNKNOWN); }
const char *bb_rs_avail_name(int a) { return k_avail[a >= 0 && a < BB_RS_AVAIL_COUNT ? a : 0]; }
int bb_rs_avail_of(const char *t) { return idx_of(k_avail, BB_RS_AVAIL_COUNT, t, BB_RS_AVAIL_NOT_CHECKED); }
const char *bb_rs_metric_name(int m) { return k_metric[m >= 0 && m < BB_RS_METRIC_COUNT ? m : 0]; }

static void cpy(char *d, size_t cap, const char *s) {
    size_t n;
    if (!cap) return;
    if (!s) { d[0] = 0; return; }
    n = strlen(s);
    if (n >= cap) {   /* never cut inside a UTF-8 sequence (display copy) */
        n = cap - 1;
        while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
    }
    memcpy(d, s, n);
    d[n] = 0;
}
static const char *jstr(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}
static long long jll(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? (long long)v->valuedouble : 0;
}
static char *print_owned(const cJSON *d) {
    char *t = cJSON_PrintUnformatted(d), *o;
    if (!t) return NULL;
    o = bbf_strdup(t);
    cJSON_free(t);
    return o;
}
/* common envelope members; 0 ok */
static int env(const cJSON *e, char id[37], long long *rev, char sha[65]) {
    const char *i = jstr(e, "id"), *h = jstr(e, "sha256");
    if (!i || !bb_uuid_valid(i) || !h || strlen(h) != 64) return -1;
    cpy(id, 37, i);
    cpy(sha, 65, h);
    *rev = jll(e, "rev");
    return 0;
}

/* ------------------------------------------------------------------ parsing */
int bb_rs_sessions_parse(const char *json, bb_rs_session **out) {
    cJSON *a = json ? cJSON_Parse(json) : NULL, *e;
    int n = 0, cap;
    bb_rs_session *r;
    *out = NULL;
    if (!a || !cJSON_IsArray(a)) { cJSON_Delete(a); return -1; }
    cap = cJSON_GetArraySize(a);
    r = (bb_rs_session *)bbf_alloc((size_t)(cap > 0 ? cap : 1) * sizeof *r);
    if (!r) { cJSON_Delete(a); return -1; }
    cJSON_ArrayForEach(e, a) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(e, "data"), *ids, *x;
        bb_rs_session *s = &r[n];
        memset(s, 0, sizeof *s);
        if (!cJSON_IsObject(d) || env(e, s->id, &s->rev, s->sha256)) continue;
        cpy(s->title, sizeof s->title, jstr(d, "title"));
        cpy(s->topic, sizeof s->topic, jstr(d, "topic"));
        cpy(s->updated_at, sizeof s->updated_at, jstr(e, "updated_at"));
        cpy(s->created_at, sizeof s->created_at, jstr(e, "created_at"));
        s->archived = jstr(d, "status") && !strcmp(jstr(d, "status"), "archived");
        if (jstr(d, "content_id") && bb_uuid_valid(jstr(d, "content_id"))) cpy(s->content_id, sizeof s->content_id, jstr(d, "content_id"));
        s->has_notes = jstr(d, "notes") && jstr(d, "notes")[0];
        ids = cJSON_GetObjectItemCaseSensitive(d, "source_ids");
        if (cJSON_IsArray(ids) && cJSON_GetArraySize(ids) > 0) {
            s->src = (char (*)[37])bbf_alloc((size_t)cJSON_GetArraySize(ids) * 37);
            if (s->src) cJSON_ArrayForEach(x, ids) if (cJSON_IsString(x) && bb_uuid_valid(x->valuestring)) cpy(s->src[s->nsrc++], 37, x->valuestring);
        }
        s->data_json = print_owned(d);
        n++;
    }
    cJSON_Delete(a);
    *out = r;
    return n;
}
void bb_rs_sessions_free(bb_rs_session *a, int n) {
    int i;
    for (i = 0; a && i < n; i++) { bbf_free(a[i].src); bbf_free(a[i].data_json); }
    bbf_free(a);
}

int bb_rs_sources_parse(const char *json, bb_rs_source **out) {
    cJSON *a = json ? cJSON_Parse(json) : NULL, *e;
    int n = 0, cap;
    bb_rs_source *r;
    *out = NULL;
    if (!a || !cJSON_IsArray(a)) { cJSON_Delete(a); return -1; }
    cap = cJSON_GetArraySize(a);
    r = (bb_rs_source *)bbf_alloc((size_t)(cap > 0 ? cap : 1) * sizeof *r);
    if (!r) { cJSON_Delete(a); return -1; }
    cJSON_ArrayForEach(e, a) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(e, "data"), *m, *t, *x;
        bb_rs_source *s = &r[n];
        int k;
        memset(s, 0, sizeof *s);
        if (env(e, s->id, &s->rev, s->sha256)) continue;
        for (k = 0; k < BB_RS_METRIC_COUNT; k++) s->metric[k] = -1;
        s->deleted = jstr(e, "deleted_at") != NULL;
        cpy(s->key, sizeof s->key, jstr(e, "identity_key"));
        cpy(s->created_at, sizeof s->created_at, jstr(e, "created_at"));
        cpy(s->updated_at, sizeof s->updated_at, jstr(e, "updated_at"));
        if (cJSON_IsObject(d)) {
            cpy(s->url, sizeof s->url, jstr(d, "url"));
            cpy(s->label, sizeof s->label, jstr(d, "label"));
            cpy(s->author, sizeof s->author, jstr(d, "author_label"));
            s->media = bb_rs_media_of(jstr(d, "media_type"));
            s->avail = bb_rs_avail_of(jstr(d, "availability"));
            s->verified = jstr(d, "verification") && !strcmp(jstr(d, "verification"), "user_verified");
            s->metrics_user = jstr(d, "metrics_basis") && !strcmp(jstr(d, "metrics_basis"), "user_entered");
            m = cJSON_GetObjectItemCaseSensitive(d, "metrics");
            if (cJSON_IsObject(m) && s->metrics_user)
                for (k = 0; k < BB_RS_METRIC_COUNT; k++) {
                    x = cJSON_GetObjectItemCaseSensitive(m, k_metric[k]);
                    if (cJSON_IsNumber(x) && x->valuedouble >= 0) s->metric[k] = (long long)x->valuedouble;
                }
            cpy(s->observed_on, sizeof s->observed_on, jstr(d, "observed_on"));
            cpy(s->checked_on, sizeof s->checked_on, jstr(d, "checked_on"));
            t = cJSON_GetObjectItemCaseSensitive(d, "tags");
            if (cJSON_IsArray(t)) cJSON_ArrayForEach(x, t) {
                size_t l = strlen(s->tags);
                if (!cJSON_IsString(x)) continue;
                snprintf(s->tags + l, sizeof s->tags - l, "%s%s%s", l ? " " : "", x->valuestring[0] == '#' ? "" : "#", x->valuestring);
            }
            s->note = bbf_strdup(jstr(d, "note") ? jstr(d, "note") : "");
            s->data_json = print_owned(d);
        } else s->note = bbf_strdup("");
        n++;
    }
    cJSON_Delete(a);
    *out = r;
    return n;
}
void bb_rs_sources_free(bb_rs_source *a, int n) {
    int i;
    for (i = 0; a && i < n; i++) { bbf_free(a[i].note); bbf_free(a[i].data_json); }
    bbf_free(a);
}
int bb_rs_source_find(const bb_rs_source *a, int n, const char *id) {
    int i;
    if (!id || !id[0]) return -1;
    for (i = 0; i < n; i++) if (!strcmp(a[i].id, id)) return i;
    return -1;
}

int bb_rs_findings_parse(const char *json, bb_rs_finding **out) {
    cJSON *a = json ? cJSON_Parse(json) : NULL, *e;
    int n = 0, cap;
    bb_rs_finding *r;
    *out = NULL;
    if (!a || !cJSON_IsArray(a)) { cJSON_Delete(a); return -1; }
    cap = cJSON_GetArraySize(a);
    r = (bb_rs_finding *)bbf_alloc((size_t)(cap > 0 ? cap : 1) * sizeof *r);
    if (!r) { cJSON_Delete(a); return -1; }
    cJSON_ArrayForEach(e, a) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(e, "data"), *ids, *x;
        bb_rs_finding *f = &r[n];
        memset(f, 0, sizeof *f);
        if (!cJSON_IsObject(d) || env(e, f->id, &f->rev, f->sha256)) continue;
        cpy(f->session_id, sizeof f->session_id, jstr(d, "session_id"));
        cpy(f->topic, sizeof f->topic, jstr(d, "topic"));
        f->intent = bb_rs_intent_of(jstr(d, "intent"));
        f->ready = jstr(d, "status") && !strcmp(jstr(d, "status"), "ready");
        ids = cJSON_GetObjectItemCaseSensitive(d, "source_ids");
        if (cJSON_IsArray(ids)) cJSON_ArrayForEach(x, ids)
            if (cJSON_IsString(x) && bb_uuid_valid(x->valuestring) && f->nsrc < BB_RS_FINDING_SOURCES) cpy(f->src[f->nsrc++], 37, x->valuestring);
        f->text = bbf_strdup(jstr(d, "text") ? jstr(d, "text") : "");
        f->data_json = print_owned(d);
        n++;
    }
    cJSON_Delete(a);
    *out = r;
    return n;
}
void bb_rs_findings_free(bb_rs_finding *a, int n) {
    int i;
    for (i = 0; a && i < n; i++) { bbf_free(a[i].text); bbf_free(a[i].data_json); }
    bbf_free(a);
}

/* ------------------------------------------------------------------ documents */
static int check_text(const char *s, size_t minc, size_t maxc, const char *what, bbf_error *err) {
    int w = bb_text_check(s ? s : "", minc, maxc, 0, NULL);
    if (w == BB_TEXT_OK) return BBF_OK;
    if (w == BB_TEXT_INVALID) return bbf_err(err, BBF_E_FORMAT, "ui", "%s: not valid text", what);
    if (w == BB_TEXT_EMPTY) return bbf_err(err, BBF_E_ARG, "ui", "missing: %s", what);
    return bbf_err(err, BBF_E_ARG, "ui", "%s: too long", what);
}
static int blank(const char *s) {
    if (!s) return 1;
    for (; *s; s++) if (*s != ' ' && *s != '\t' && *s != '\n' && *s != '\r') return 0;
    return 1;
}
static void set_str(cJSON *d, const char *k, const char *v) {   /* "" removes an optional member */
    cJSON_DeleteItemFromObjectCaseSensitive(d, k);
    if (v && v[0]) cJSON_AddStringToObject(d, k, v);
}
static cJSON *base_obj(const char *base, bbf_error *err) {
    cJSON *d = base ? cJSON_Parse(base) : cJSON_CreateObject();
    if (!d || !cJSON_IsObject(d)) { cJSON_Delete(d); bbf_err(err, BBF_E_FORMAT, "ui", "stored data is not an object"); return NULL; }
    return d;
}
static char *finish(cJSON *d, bbf_error *err) {
    char *o = print_owned(d);
    cJSON_Delete(d);
    if (!o) bbf_err(err, BBF_E_INTERNAL, "ui", "serialisation");
    return o;
}

char *bb_rs_session_data(const char *base, const char *title, const char *topic, int archived, const char *content_id,
                         const char *add_source, const char *remove_source, bbf_error *err) {
    cJSON *d, *ids;
    if (title && (check_text(title, 1, 200, "title", err) || blank(title))) { if (blank(title)) bbf_err(err, BBF_E_ARG, "ui", "missing: title"); return NULL; }
    if (topic && check_text(topic, 0, 500, "topic", err)) return NULL;
    if (content_id && content_id[0] && !bb_uuid_valid(content_id)) { bbf_err(err, BBF_E_ARG, "ui", "content id"); return NULL; }
    if (!(d = base_obj(base, err))) return NULL;
    if (title) set_str(d, "title", title);
    if (topic) set_str(d, "topic", topic);
    cJSON_DeleteItemFromObjectCaseSensitive(d, "status");
    cJSON_AddStringToObject(d, "status", archived ? "archived" : "open");
    if (content_id) {
        cJSON_DeleteItemFromObjectCaseSensitive(d, "content_id");
        if (content_id[0]) cJSON_AddStringToObject(d, "content_id", content_id);
        else cJSON_AddNullToObject(d, "content_id");
    }
    ids = cJSON_GetObjectItemCaseSensitive(d, "source_ids");
    if ((add_source && add_source[0]) || (remove_source && remove_source[0])) {
        cJSON *x;
        int i = 0, found = 0;
        if (!ids) ids = cJSON_AddArrayToObject(d, "source_ids");
        if (!cJSON_IsArray(ids)) { cJSON_Delete(d); bbf_err(err, BBF_E_FORMAT, "ui", "source_ids"); return NULL; }
        cJSON_ArrayForEach(x, ids) {
            if (cJSON_IsString(x) && add_source && !strcmp(x->valuestring, add_source)) found = 1;
        }
        if (remove_source && remove_source[0]) {
            for (i = cJSON_GetArraySize(ids) - 1; i >= 0; i--) {
                x = cJSON_GetArrayItem(ids, i);
                if (cJSON_IsString(x) && !strcmp(x->valuestring, remove_source)) cJSON_DeleteItemFromArray(ids, i);
            }
        }
        if (add_source && add_source[0] && !found) {
            if (!bb_uuid_valid(add_source)) { cJSON_Delete(d); bbf_err(err, BBF_E_ARG, "ui", "source id"); return NULL; }
            if (cJSON_GetArraySize(ids) >= BB_RS_SESSION_SOURCES) { cJSON_Delete(d); bbf_err(err, BBF_E_ARG, "ui", "a session holds at most 200 sources"); return NULL; }
            cJSON_AddItemToArray(ids, cJSON_CreateString(add_source));
        }
        if (cJSON_GetArraySize(ids) == 0) cJSON_DeleteItemFromObjectCaseSensitive(d, "source_ids");
    }
    return finish(d, err);
}

/* "182400", "182,400", "۱۸۲٬۴۰۰" -> 182400; "" -> -1 (not provided); invalid -> -2 */
static long long parse_count(const char *s) {
    long long v = 0;
    int digits = 0;
    if (!s || blank(s)) return -1;
    while (*s) {
        unsigned char c = (unsigned char)*s;
        int d = -1;
        if (c >= '0' && c <= '9') { d = c - '0'; s++; }
        else if (c == 0xDB && (unsigned char)s[1] >= 0xB0 && (unsigned char)s[1] <= 0xB9) { d = (unsigned char)s[1] - 0xB0; s += 2; }   /* ۰..۹ */
        else if (c == 0xD9 && (unsigned char)s[1] >= 0xA0 && (unsigned char)s[1] <= 0xA9) { d = (unsigned char)s[1] - 0xA0; s += 2; }   /* ٠..٩ */
        else if (c == ',' || c == ' ' || c == '_') { s++; continue; }
        else if (c == 0xD9 && (unsigned char)s[1] == 0xAC) { s += 2; continue; }   /* ٬ */
        else return -2;
        if (v > 99999999999999LL) return -2;
        v = v * 10 + d;
        digits++;
    }
    return digits ? v : -2;
}

char *bb_rs_source_new(const bb_rs_source_in *in, const char *today, bbf_error *err) {
    cJSON *d, *m = NULL, *tags = NULL;
    char key[BBF_RESEARCH_KEY_MAX], url[BB_RS_URL_BUF];
    long long views, likes;
    const char *u;
    size_t ul;
    if (!in || !in->url || blank(in->url)) { bbf_err(err, BBF_E_ARG, "ui", "missing: link"); return NULL; }
    u = in->url;
    while (*u == ' ' || *u == '\t') u++;
    cpy(url, sizeof url, u);
    ul = strlen(url);
    while (ul && (url[ul - 1] == ' ' || url[ul - 1] == '\t')) url[--ul] = 0;
    if (bbf_research_source_key(url, key, err)) return NULL;
    if (!in->label || blank(in->label)) { bbf_err(err, BBF_E_ARG, "ui", "missing: title"); return NULL; }
    if (check_text(in->label, 1, BB_RS_LABEL_MAX_CP, "title", err)) return NULL;
    if (in->author && check_text(in->author, 0, 200, "author", err)) return NULL;
    if (in->note && check_text(in->note, 0, 2000, "note", err)) return NULL;
    views = parse_count(in->views);
    likes = parse_count(in->likes);
    if (views == -2 || likes == -2) { bbf_err(err, BBF_E_ARG, "ui", "metric: a whole number"); return NULL; }
    d = cJSON_CreateObject();
    cJSON_AddStringToObject(d, "url", url);
    cJSON_AddStringToObject(d, "label", in->label);
    cJSON_AddStringToObject(d, "basis", "user_provided");
    cJSON_AddStringToObject(d, "media_type", bb_rs_media_name(in->media));
    cJSON_AddStringToObject(d, "availability", "not_checked");
    cJSON_AddStringToObject(d, "verification", "unverified");
    if (in->author && !blank(in->author)) cJSON_AddStringToObject(d, "author_label", in->author);
    if (in->note && !blank(in->note)) cJSON_AddStringToObject(d, "note", in->note);
    if (views >= 0 || likes >= 0) {
        m = cJSON_AddObjectToObject(d, "metrics");
        if (views >= 0) cJSON_AddNumberToObject(m, "views", (double)views); else cJSON_AddNullToObject(m, "views");
        if (likes >= 0) cJSON_AddNumberToObject(m, "likes", (double)likes); else cJSON_AddNullToObject(m, "likes");
        cJSON_AddStringToObject(d, "metrics_basis", "user_entered");
        if (today && strlen(today) == 10) cJSON_AddStringToObject(d, "observed_on", today);
    }
    if (in->tags && !blank(in->tags)) {
        const char *p = in->tags;
        tags = cJSON_AddArrayToObject(d, "tags");
        while (*p) {
            char t[200];
            size_t n = 0, j;
            int dup = 0;
            while (*p == ' ' || *p == ',' || *p == '\t') p++;
            if (*p == '#') p++;
            while (*p && *p != ' ' && *p != ',' && *p != '\t' && n + 1 < sizeof t) t[n++] = *p++;
            t[n] = 0;
            if (!n) continue;
            if (bb_text_check(t, 1, 40, 0, NULL) != BB_TEXT_OK) { cJSON_Delete(d); bbf_err(err, BBF_E_ARG, "ui", "tag: at most 40 characters"); return NULL; }
            for (j = 0; j < (size_t)cJSON_GetArraySize(tags); j++) if (!strcmp(cJSON_GetArrayItem(tags, (int)j)->valuestring, t)) dup = 1;
            if (!dup) {
                if (cJSON_GetArraySize(tags) >= 20) { cJSON_Delete(d); bbf_err(err, BBF_E_ARG, "ui", "at most 20 tags"); return NULL; }
                cJSON_AddItemToArray(tags, cJSON_CreateString(t));
            }
        }
        if (cJSON_GetArraySize(tags) == 0) cJSON_DeleteItemFromObjectCaseSensitive(d, "tags");
    }
    return finish(d, err);
}

char *bb_rs_source_edit(const char *base, int avail, int verified, const char *note, const char *today, bbf_error *err) {
    cJSON *d;
    if (note && check_text(note, 0, 2000, "note", err)) return NULL;
    if (!(d = base_obj(base, err))) return NULL;
    if (avail >= 0 && avail < BB_RS_AVAIL_COUNT) {
        cJSON_DeleteItemFromObjectCaseSensitive(d, "availability");
        cJSON_AddStringToObject(d, "availability", bb_rs_avail_name(avail));
        cJSON_DeleteItemFromObjectCaseSensitive(d, "checked_on");
        if (avail != BB_RS_AVAIL_NOT_CHECKED && today && strlen(today) == 10) cJSON_AddStringToObject(d, "checked_on", today);
    }
    if (verified >= 0) {
        cJSON_DeleteItemFromObjectCaseSensitive(d, "verification");
        cJSON_AddStringToObject(d, "verification", verified ? "user_verified" : "unverified");
    }
    if (note) set_str(d, "note", blank(note) ? "" : note);
    return finish(d, err);
}

char *bb_rs_finding_data(const char *base, const char *session_id, const char *topic, int intent, const char *text, int ready,
                         const char *const *sources, int nsources, bbf_error *err) {
    cJSON *d, *ids;
    int i;
    if (!base && (!session_id || !bb_uuid_valid(session_id))) { bbf_err(err, BBF_E_ARG, "ui", "missing: session"); return NULL; }
    if (topic && (blank(topic) || check_text(topic, 1, 200, "topic", err))) { if (blank(topic)) bbf_err(err, BBF_E_ARG, "ui", "missing: topic"); return NULL; }
    if (text && (blank(text) || check_text(text, 1, 2000, "finding", err))) { if (blank(text)) bbf_err(err, BBF_E_ARG, "ui", "missing: finding"); return NULL; }
    if (nsources > BB_RS_FINDING_SOURCES) { bbf_err(err, BBF_E_ARG, "ui", "at most 20 sources"); return NULL; }
    if (!(d = base_obj(base, err))) return NULL;
    if (!base) cJSON_AddStringToObject(d, "session_id", session_id);
    if (topic) set_str(d, "topic", topic);
    if (intent >= 0) { cJSON_DeleteItemFromObjectCaseSensitive(d, "intent"); cJSON_AddStringToObject(d, "intent", bb_rs_intent_name(intent)); }
    if (text) set_str(d, "text", text);
    if (ready >= 0) { cJSON_DeleteItemFromObjectCaseSensitive(d, "status"); cJSON_AddStringToObject(d, "status", ready ? "ready" : "draft"); }
    if (sources) {
        cJSON_DeleteItemFromObjectCaseSensitive(d, "source_ids");
        if (nsources > 0) {
            ids = cJSON_AddArrayToObject(d, "source_ids");
            for (i = 0; i < nsources; i++) {
                int j, dup = 0;
                if (!bb_uuid_valid(sources[i])) { cJSON_Delete(d); bbf_err(err, BBF_E_ARG, "ui", "source id"); return NULL; }
                for (j = 0; j < i; j++) if (!strcmp(sources[i], sources[j])) dup = 1;
                if (!dup) cJSON_AddItemToArray(ids, cJSON_CreateString(sources[i]));
            }
        }
    }
    if (!cJSON_GetObjectItemCaseSensitive(d, "intent") || !cJSON_GetObjectItemCaseSensitive(d, "status") ||
        !cJSON_GetObjectItemCaseSensitive(d, "topic") || !cJSON_GetObjectItemCaseSensitive(d, "text")) {
        cJSON_Delete(d);
        bbf_err(err, BBF_E_ARG, "ui", "missing: topic, intent, finding and status are required");
        return NULL;
    }
    return finish(d, err);
}

/* ------------------------------------------------------------------ planning handoff */
static const bb_rs_finding *first_ready(const bb_rs_finding *f, int nf, const char *sid, int intent) {
    int i;
    for (i = 0; i < nf; i++) if (f[i].ready && f[i].intent == intent && !strcmp(f[i].session_id, sid)) return &f[i];
    return NULL;
}
static int ref_has_url(const cJSON *refs, const char *url) {
    const cJSON *x;
    cJSON_ArrayForEach(x, refs) {
        const char *u = jstr(x, "url");
        char a[BBF_RESEARCH_KEY_MAX], b[BBF_RESEARCH_KEY_MAX];
        if (!u) continue;
        if (!strcmp(u, url)) return 1;
        if (bbf_research_source_key(u, a, NULL) == BBF_OK && bbf_research_source_key(url, b, NULL) == BBF_OK && !strcmp(a, b)) return 1;
    }
    return 0;
}
static void add_ref(cJSON *refs, const bb_rs_source *src, int nsrc, const char *id, bb_rs_handoff_report *r) {
    int i = bb_rs_source_find(src, nsrc, id);
    cJSON *o;
    if (i < 0 || src[i].deleted || !src[i].url[0]) { r->refs_skipped_missing++; return; }
    if (strncmp(src[i].url, "https://", 8)) { r->refs_skipped_http++; return; }
    if (ref_has_url(refs, src[i].url)) { r->refs_present++; return; }
    if (cJSON_GetArraySize(refs) >= 20) { r->refs_over_limit++; return; }
    if (strlen(src[i].url) > 2048) { r->refs_skipped_http++; return; }
    o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "label", src[i].label);
    cJSON_AddStringToObject(o, "url", src[i].url);
    cJSON_AddItemToArray(refs, o);
    r->refs_added++;
}
char *bb_rs_handoff_build(const char *base_brief, const char *content_id, const bb_rs_session *sess, const bb_rs_finding *f, int nf,
                          const bb_rs_source *src, int nsrc, bb_rs_handoff_report *report, bbf_error *err) {
    bb_rs_handoff_report r;
    cJSON *d, *refs;
    static const struct { const char *member; int intent; } map[] = {
        { "hook", BB_RS_INTENT_HOOK }, { "audience", BB_RS_INTENT_AUDIENCE }, { "cta", BB_RS_INTENT_CTA } };
    size_t k;
    int i, j;
    memset(&r, 0, sizeof r);
    if (report) memset(report, 0, sizeof *report);
    if (!sess || !content_id || !bb_uuid_valid(content_id)) { bbf_err(err, BBF_E_ARG, "ui", "missing: the session has no content item"); return NULL; }
    for (i = 0; i < nf; i++) if (f[i].ready && !strcmp(f[i].session_id, sess->id)) r.ready_findings++;
    if (!r.ready_findings) { bbf_err(err, BBF_E_STATE, "ui", "missing: no ready finding to hand off"); return NULL; }
    if (!(d = base_obj(base_brief, err))) return NULL;
    if (!cJSON_GetObjectItemCaseSensitive(d, "content_id")) cJSON_AddStringToObject(d, "content_id", content_id);
    else if (!jstr(d, "content_id") || strcmp(jstr(d, "content_id"), content_id)) {
        cJSON_Delete(d);
        bbf_err(err, BBF_E_ARG, "ui", "the brief belongs to another content item");
        return NULL;
    }
    /* topic: the session topic (else its title) when the brief has none */
    {
        const char *have = jstr(d, "topic");
        const char *want = sess->topic[0] ? sess->topic : sess->title;
        if (have && !blank(have)) r.kept++;
        else if (want[0] && bb_text_check(want, 1, 2000, 0, NULL) == BB_TEXT_OK) { set_str(d, "topic", want); r.filled++; }
    }
    for (k = 0; k < sizeof map / sizeof map[0]; k++) {
        const bb_rs_finding *x = first_ready(f, nf, sess->id, map[k].intent);
        const char *have = jstr(d, map[k].member);
        if (!x) continue;
        if (have && !blank(have)) { r.kept++; continue; }
        if (bb_text_check(x->text, 1, 2000, 0, NULL) == BB_TEXT_OK) { set_str(d, map[k].member, x->text); r.filled++; }
    }
    refs = cJSON_GetObjectItemCaseSensitive(d, "references");
    if (!refs) refs = cJSON_AddArrayToObject(d, "references");
    if (!cJSON_IsArray(refs)) { cJSON_Delete(d); bbf_err(err, BBF_E_FORMAT, "ui", "brief references are not a list"); return NULL; }
    /* cited sources of the ready findings first (in finding order), then the session's own sources */
    for (i = 0; i < nf; i++) {
        if (!f[i].ready || strcmp(f[i].session_id, sess->id)) continue;
        for (j = 0; j < f[i].nsrc; j++) add_ref(refs, src, nsrc, f[i].src[j], &r);
    }
    for (j = 0; j < sess->nsrc; j++) add_ref(refs, src, nsrc, sess->src[j], &r);
    if (cJSON_GetArraySize(refs) == 0) cJSON_DeleteItemFromObjectCaseSensitive(d, "references");
    if (report) *report = r;
    return finish(d, err);
}

/* ------------------------------------------------------------------ local search */
/* fold ASCII case, Arabic yeh / kaf to Persian, drop ZWNJ */
static void fold(const char *in, char *out, size_t cap) {
    size_t o = 0;
    while (*in && o + 3 < cap) {
        unsigned char c = (unsigned char)*in;
        if (c == 0xD9 && (unsigned char)in[1] == 0x8A) { out[o++] = (char)0xDB; out[o++] = (char)0x8C; in += 2; continue; }   /* ي -> ی */
        if (c == 0xD9 && (unsigned char)in[1] == 0x83) { out[o++] = (char)0xDA; out[o++] = (char)0xA9; in += 2; continue; }   /* ك -> ک */
        if (c == 0xE2 && (unsigned char)in[1] == 0x80 && (unsigned char)in[2] == 0x8C) { in += 3; continue; }                  /* ZWNJ */
        out[o++] = (char)((c >= 'A' && c <= 'Z') ? c + 32 : c);
        in++;
    }
    out[o] = 0;
}
static int has(const char *hay, const char *needle) {
    char h[4200];
    if (!hay || !hay[0]) return 0;
    fold(hay, h, sizeof h);
    return strstr(h, needle) != NULL;
}
int bb_rs_source_matches(const bb_rs_source *s, const char *query) {
    char q[512];
    if (!query || blank(query)) return 1;
    while (*query == ' ') query++;
    fold(query, q, sizeof q);
    { size_t n = strlen(q); while (n && q[n - 1] == ' ') q[--n] = 0; }
    if (q[0] == '#') memmove(q, q + 1, strlen(q));
    if (!q[0]) return 1;
    return has(s->label, q) || has(s->author, q) || has(s->note, q) || has(s->url, q) || has(s->tags, q);
}

/* ------------------------------------------------------------------ storage */
static int scope_of(const bb_content_service *s, bbf_scope *sc, bbf_error *err) {
    memset(sc, 0, sizeof *sc);
    if (!s || !s->available || !s->store) return bbf_err(err, BBF_E_UNAVAILABLE, "ui", "no open workspace");
    cpy(sc->workspace_id, sizeof sc->workspace_id, s->workspace_id);
    cpy(sc->brand_id, sizeof sc->brand_id, s->brand_id);
    return BBF_OK;
}
/* PH04-DISC-I02: storage answers bounded pages; the view follows next_cursor until it is null and hands its parsers the
 * one array of every record of the traversal's snapshot (no record is dropped; a page error refuses the whole list) */
char *bb_rs_list_json(const bb_content_service *s, const char *kind, int include_deleted, bbf_error *err) {
    bbf_scope sc;
    cJSON *all, *page, *items, *x;
    char cursor[BBF_RESEARCH_CURSOR_MAX] = "", *j, *out;
    if (scope_of(s, &sc, err)) return NULL;
    if (!(all = cJSON_CreateArray())) { bbf_err(err, BBF_E_INTERNAL, "ui", "out of memory"); return NULL; }
    for (;;) {
        const char *next;
        if (!(j = bbf_research_list_json((bbf_store *)s->store, &sc, kind, include_deleted, cursor[0] ? cursor : NULL, BBF_RESEARCH_PAGE_MAX, err))) {
            cJSON_Delete(all);
            return NULL;
        }
        page = cJSON_Parse(j);
        bbf_free(j);
        items = page ? cJSON_GetObjectItemCaseSensitive(page, "items") : NULL;
        if (!cJSON_IsArray(items)) { cJSON_Delete(page); cJSON_Delete(all); bbf_err(err, BBF_E_FORMAT, "ui", "research page is not a list"); return NULL; }
        while ((x = cJSON_DetachItemFromArray(items, 0)) != NULL) cJSON_AddItemToArray(all, x);
        next = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(page, "next_cursor"));
        if (!next) { cJSON_Delete(page); break; }
        if (strlen(next) >= sizeof cursor || !strcmp(next, cursor)) {   /* a cursor that does not advance is refused, never looped on */
            cJSON_Delete(page);
            cJSON_Delete(all);
            bbf_err(err, BBF_E_FORMAT, "ui", "research paging did not advance");
            return NULL;
        }
        bbf_strlcpy(cursor, next, sizeof cursor);
        cJSON_Delete(page);
    }
    out = cJSON_PrintUnformatted(all);
    cJSON_Delete(all);
    if (!out) { bbf_err(err, BBF_E_INTERNAL, "ui", "out of memory"); return NULL; }
    j = bbf_strdup(out);
    cJSON_free(out);
    if (!j) bbf_err(err, BBF_E_INTERNAL, "ui", "out of memory");
    return j;
}
int bb_rs_create(const bb_content_service *s, const char *kind, const char *data, char out_id[37], bbf_error *err) {
    bbf_scope sc;
    bbf_rev_ref r;
    int rc;
    if (out_id) out_id[0] = 0;
    if ((rc = scope_of(s, &sc, err))) return rc;
    BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
    return bbf_research_create((bbf_store *)s->store, &sc, kind, data, out_id, &r, err);
}
int bb_rs_update(const bb_content_service *s, const char *kind, const char *id, long long base_rev, const char *base_sha,
                 const char *data, long long *new_rev, bbf_error *err) {
    bbf_scope sc;
    bbf_rev_ref r;
    int rc;
    if (new_rev) *new_rev = 0;
    if ((rc = scope_of(s, &sc, err))) return rc;
    BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
    rc = bbf_research_update((bbf_store *)s->store, &sc, kind, id, (int64_t)base_rev, base_sha, data, &r, err);
    if (rc == BBF_OK && new_rev) *new_rev = (long long)r.rev;
    return rc;
}
int bb_rs_delete(const bb_content_service *s, const char *kind, const char *id, long long base_rev, const char *base_sha, bbf_error *err) {
    bbf_scope sc;
    int rc;
    if ((rc = scope_of(s, &sc, err))) return rc;
    return bbf_research_delete((bbf_store *)s->store, &sc, kind, id, (int64_t)base_rev, base_sha, err);
}
