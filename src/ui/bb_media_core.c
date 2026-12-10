/* Media workflow model: identities, dependency gate, job records, recovery, transcript identity and handoff
 * (PH06-MA-I01). See bb_media.h. No engine call happens here (bb_media_run.c); everything else is the real product
 * path over the admitted package-manager and storage contracts. */
#include "bb_media.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_platform.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ identities (pins.json -> issued) */
static const bb_ma_pin DEPS[BB_MA_DEP_COUNT] = {
    { "runtime.ffmpeg-min", "8.1.4-bb.4", "9d9eb3eef6bc64d22f837c86892b0b533f24563734ba0908f5badf251eac816f" },
    { "module.media", "1.1.1", "589837560a54d20443ad09f4d2d4350a8ed37907cafd35949ea2bb628e0ccd18" },
    { "module.asr", "1.1.0", "6459b72e6aa3d62d704e4f63a85821885382115bc96b131fd6f9931559a7020e" },
};
static const bb_ma_model_decl MODELS[] = {
    { { "bb.asr.fa.shenava-rizeh-v1.5", "1.5.0", "17bfef4a3307f8ee82a93100f76d5fb6fb9e471b4db7b4aa95ffd48d6fbcc1b9" }, "fa",
      "Shenava Rizeh v1.5 (Persian)", "\xd8\xb4\xd9\x86\xd9\x88\xd8\xa7 \xd8\xb1\xdb\x8c\xd8\xb2\xd9\x87 \xdb\xb1\xd9\xab\xdb\xb5 (\xd9\x81\xd8\xa7\xd8\xb1\xd8\xb3\xdb\x8c)" },
    { { "bb.asr.fa.shenava-rizeh-v1.6", "1.6.0", "7d9cd9fe10b359d555b1420b1b8e289f1367d4bba2b9395b9d73a3471848205c" }, "fa",
      "Shenava Rizeh v1.6 (Persian)", "\xd8\xb4\xd9\x86\xd9\x88\xd8\xa7 \xd8\xb1\xdb\x8c\xd8\xb2\xd9\x87 \xdb\xb1\xd9\xab\xdb\xb6 (\xd9\x81\xd8\xa7\xd8\xb1\xd8\xb3\xdb\x8c)" },
    { { "bb.asr.fa.tinyasr-en-fa", "2026.12.5", "760bd60d1dc5732d9631040f9c147e31819758670a503d3952b8710702a9e10c" }, "en,fa",
      "TinyASR (English + Persian)", "TinyASR (\xd8\xa7\xd9\x86\xda\xaf\xd9\x84\xdb\x8c\xd8\xb3\xdb\x8c + \xd9\x81\xd8\xa7\xd8\xb1\xd8\xb3\xdb\x8c)" },
};
const bb_ma_pin *bb_ma_dep_pin(int which) { return which >= 0 && which < BB_MA_DEP_COUNT ? &DEPS[which] : NULL; }
int bb_ma_model_decls(const bb_ma_model_decl **out) { if (out) *out = MODELS; return (int)(sizeof MODELS / sizeof MODELS[0]); }

static void cpy(char *d, size_t cap, const char *s) { if (cap) { bbf_strlcpy(d, s ? s : "", cap); } }
static const char *jstr(const cJSON *o, const char *k) { const char *s = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(o, k)); return s ? s : ""; }

/* ------------------------------------------------------------------ dependency gate */
/* one package row of bbf_pkg_list_json for an exact pin */
static int eval_pin(const cJSON *pkgs, const bb_ma_pin *p, char *fv, size_t fvc, char *fs, size_t fsc, char *fst, size_t fstc,
                    double *disk) {
    const cJSON *r;
    int any = 0, exact = -1;
    cpy(fv, fvc, ""); cpy(fs, fsc, ""); cpy(fst, fstc, "");
    if (disk) *disk = -1;
    cJSON_ArrayForEach(r, pkgs) {
        if (strcmp(jstr(r, "id"), p->package_id)) continue;
        if (!any || strcmp(jstr(r, "version"), p->version) == 0) {   /* report the exact version when present */
            cpy(fv, fvc, jstr(r, "version")); cpy(fs, fsc, jstr(r, "manifest_sha256")); cpy(fst, fstc, jstr(r, "state"));
        }
        any = 1;
        if (strcmp(jstr(r, "version"), p->version)) continue;
        if (disk && cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(r, "disk_bytes"))) *disk = cJSON_GetObjectItemCaseSensitive(r, "disk_bytes")->valuedouble;
        if (strcmp(jstr(r, "manifest_sha256"), p->manifest_sha256)) { exact = BB_MA_DEP_INCOMPATIBLE; continue; }   /* same version, other bytes */
        if (!strcmp(jstr(r, "state"), "verification_pending") || strcmp(jstr(r, "state"), "installed")) { exact = BB_MA_DEP_UNVERIFIED; continue; }
        exact = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(r, "active")) ? BB_MA_DEP_OK : BB_MA_DEP_INACTIVE;
    }
    if (exact >= 0) return exact;
    return any ? BB_MA_DEP_INCOMPATIBLE : BB_MA_DEP_MISSING;
}
int bb_ma_deps_eval(const char *list_json, bb_ma_dep out[BB_MA_DEP_COUNT]) {
    cJSON *j = list_json ? cJSON_Parse(list_json) : NULL;
    const cJSON *pkgs = j ? cJSON_GetObjectItemCaseSensitive(j, "packages") : NULL;
    int i, bad = 0;
    for (i = 0; i < BB_MA_DEP_COUNT; i++) {
        memset(&out[i], 0, sizeof out[i]);
        out[i].pin = DEPS[i];
        out[i].verify_rc = 1000;
        out[i].state = cJSON_IsArray(pkgs) ? eval_pin(pkgs, &DEPS[i], out[i].found_version, sizeof out[i].found_version, out[i].found_sha256,
                                                      sizeof out[i].found_sha256, out[i].found_state, sizeof out[i].found_state, NULL)
                                           : BB_MA_DEP_UNKNOWN;
        if (out[i].state != BB_MA_DEP_OK) bad++;
    }
    cJSON_Delete(j);
    return bad;
}
int bb_ma_deps_check(struct bbf_pkgmgr *pm, int deep, bb_ma_dep out[BB_MA_DEP_COUNT]) {
    bbf_error e;
    char *l;
    int i, bad;
    memset(&e, 0, sizeof e);
    l = pm ? bbf_pkg_list_json(pm, &e) : NULL;
    bad = bb_ma_deps_eval(l, out);
    bbf_free(l);
    if (!deep || !pm) return bad;
    for (i = 0; i < BB_MA_DEP_COUNT; i++) {
        if (out[i].state != BB_MA_DEP_OK) continue;
        memset(&e, 0, sizeof e);
        out[i].verify_rc = bbf_pkg_verify(pm, out[i].pin.package_id, &e);   /* active version re-hashed against its inventory */
        if (out[i].verify_rc != BBF_OK) { out[i].state = BB_MA_DEP_UNVERIFIED; bad++; }
    }
    return bad;
}
const char *bb_ma_dep_state_key(int s) {
    switch (s) {
    case BB_MA_DEP_OK: return "ma.dep.ok";
    case BB_MA_DEP_MISSING: return "ma.dep.missing";
    case BB_MA_DEP_UNVERIFIED: return "ma.dep.unverified";
    case BB_MA_DEP_INCOMPATIBLE: return "ma.dep.incompatible";
    case BB_MA_DEP_INACTIVE: return "ma.dep.inactive";
    default: return "ma.dep.unknown";
    }
}

/* ------------------------------------------------------------------ models */
int bb_ma_models_eval(const char *list_json, bb_ma_model *out, int cap) {
    cJSON *j = list_json ? cJSON_Parse(list_json) : NULL;
    const cJSON *pkgs = j ? cJSON_GetObjectItemCaseSensitive(j, "packages") : NULL;
    int i, n = bb_ma_model_decls(NULL);
    char fv[65], fs[65], fst[32];
    for (i = 0; i < n && i < cap; i++) {
        memset(&out[i], 0, sizeof out[i]);
        out[i].pin = MODELS[i].pin;
        out[i].decl = &MODELS[i];
        out[i].download_bytes = -1;
        out[i].plan_rc = 1000;
        out[i].state = cJSON_IsArray(pkgs) ? eval_pin(pkgs, &MODELS[i].pin, fv, sizeof fv, fs, sizeof fs, fst, sizeof fst, &out[i].disk_bytes)
                                           : BB_MA_DEP_UNKNOWN;
        if (!cJSON_IsArray(pkgs)) out[i].disk_bytes = -1;
    }
    cJSON_Delete(j);
    return i;
}
void bb_ma_models_plan(struct bbf_pkgmgr *pm, bb_ma_model *m, int n) {
    int i;
    for (i = 0; i < n; i++) {
        char con[80], *plan = NULL;
        bbf_error e;
        cJSON *p;
        if (m[i].state == BB_MA_DEP_OK || !pm) continue;
        snprintf(con, sizeof con, "=%s", m[i].pin.version);   /* exact version only: never a range, never a substitute */
        memset(&e, 0, sizeof e);
        m[i].plan_rc = bbf_pkg_plan(pm, m[i].pin.package_id, con, &plan, &e);
        p = plan ? cJSON_Parse(plan) : NULL;
        if (m[i].plan_rc == BBF_OK && p && cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(p, "download_bytes")))
            m[i].download_bytes = cJSON_GetObjectItemCaseSensitive(p, "download_bytes")->valuedouble;
        cJSON_Delete(p);
        bbf_free(plan);
    }
}
int bb_ma_model_supports(const bb_ma_model_decl *d, const char *lang) {
    const char *p;
    size_t n;
    if (!d || !lang || !lang[0]) return 0;
    n = strlen(lang);
    for (p = d->languages; p && *p;) {
        const char *c = strchr(p, ',');
        size_t k = c ? (size_t)(c - p) : strlen(p);
        if (k == n && !strncmp(p, lang, n)) return 1;
        p = c ? c + 1 : NULL;
    }
    return 0;
}

/* ------------------------------------------------------------------ job records */
static const char *const STATES[BB_MA_JOB_STATE_COUNT] = { "queued", "running", "cancel_requested", "succeeded", "failed", "cancelled", "interrupted" };
const char *bb_ma_job_state_name(int s) { return s >= 0 && s < BB_MA_JOB_STATE_COUNT ? STATES[s] : "unknown"; }
int bb_ma_job_state_parse(const char *s) { int i; for (i = 0; s && i < BB_MA_JOB_STATE_COUNT; i++) if (!strcmp(s, STATES[i])) return i; return -1; }
int bb_ma_job_terminal(int s) { return s == BB_MA_JOB_SUCCEEDED || s == BB_MA_JOB_FAILED || s == BB_MA_JOB_CANCELLED || s == BB_MA_JOB_INTERRUPTED; }

static cJSON *pin_obj(const bb_ma_pin *p) {
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "package_id", p->package_id);
    cJSON_AddStringToObject(o, "version", p->version);
    cJSON_AddStringToObject(o, "manifest_sha256", p->manifest_sha256);
    return o;
}
static int pin_read(const cJSON *o, bb_ma_pin *p) {
    if (!cJSON_IsObject(o)) return 0;
    cpy(p->package_id, sizeof p->package_id, jstr(o, "package_id"));
    cpy(p->version, sizeof p->version, jstr(o, "version"));
    cpy(p->manifest_sha256, sizeof p->manifest_sha256, jstr(o, "manifest_sha256"));
    return p->package_id[0] && p->version[0] && strlen(p->manifest_sha256) == 64;
}
static void add_str_or_null(cJSON *o, const char *k, const char *v) { if (v && v[0]) cJSON_AddStringToObject(o, k, v); else cJSON_AddNullToObject(o, k); }
static char *print_owned(cJSON *o) {
    char *s = cJSON_PrintUnformatted(o), *r = s ? bbf_strdup(s) : NULL;
    if (s) cJSON_free(s);
    return r;
}
char *bb_ma_job_to_json(const bb_ma_job *j) {
    cJSON *o = cJSON_CreateObject(), *pins;
    char *r;
    cJSON_AddNumberToObject(o, "v", 1);
    cJSON_AddStringToObject(o, "job_id", j->job_id);
    cJSON_AddNumberToObject(o, "attempt", j->attempt);
    add_str_or_null(o, "retry_of", j->retry_of);
    cJSON_AddStringToObject(o, "workspace_id", j->workspace_id);
    cJSON_AddStringToObject(o, "brand_id", j->brand_id);
    cJSON_AddStringToObject(o, "content_id", j->content_id);
    cJSON_AddStringToObject(o, "asset_id", j->asset_id);
    cJSON_AddStringToObject(o, "asset_sha256", j->asset_sha256);
    cJSON_AddStringToObject(o, "asset_name", j->asset_name);
    cJSON_AddStringToObject(o, "language", j->language);
    cJSON_AddItemToObject(o, "model", pin_obj(&j->model));
    pins = cJSON_AddObjectToObject(o, "pins");
    cJSON_AddItemToObject(pins, "runtime", pin_obj(&j->runtime));
    cJSON_AddItemToObject(pins, "media", pin_obj(&j->media));
    cJSON_AddItemToObject(pins, "asr", pin_obj(&j->asr));
    cJSON_AddStringToObject(o, "state", bb_ma_job_state_name(j->state));
    add_str_or_null(o, "stage", j->stage);
    add_str_or_null(o, "result", j->result);
    add_str_or_null(o, "message", j->message);
    add_str_or_null(o, "transcript_doc_id", j->transcript_doc_id);
    add_str_or_null(o, "transcript_id", j->transcript_id);
    cJSON_AddNumberToObject(o, "created_ms", (double)j->created_ms);
    cJSON_AddNumberToObject(o, "started_ms", (double)j->started_ms);
    cJSON_AddNumberToObject(o, "finished_ms", (double)j->finished_ms);
    r = print_owned(o);
    cJSON_Delete(o);
    return r;
}
static int64_t jnum(const cJSON *o, const char *k) { const cJSON *n = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsNumber(n) ? (int64_t)n->valuedouble : 0; }
int bb_ma_job_from_json(const char *json, bb_ma_job *j) {
    cJSON *o = json ? cJSON_Parse(json) : NULL;
    const cJSON *pins;
    int ok;
    memset(j, 0, sizeof *j);
    if (!cJSON_IsObject(o) || jnum(o, "v") != 1) { cJSON_Delete(o); return BBF_E_FORMAT; }
    cpy(j->job_id, sizeof j->job_id, jstr(o, "job_id"));
    j->attempt = (int)jnum(o, "attempt");
    cpy(j->retry_of, sizeof j->retry_of, jstr(o, "retry_of"));
    cpy(j->workspace_id, sizeof j->workspace_id, jstr(o, "workspace_id"));
    cpy(j->brand_id, sizeof j->brand_id, jstr(o, "brand_id"));
    cpy(j->content_id, sizeof j->content_id, jstr(o, "content_id"));
    cpy(j->asset_id, sizeof j->asset_id, jstr(o, "asset_id"));
    cpy(j->asset_sha256, sizeof j->asset_sha256, jstr(o, "asset_sha256"));
    cpy(j->asset_name, sizeof j->asset_name, jstr(o, "asset_name"));
    cpy(j->language, sizeof j->language, jstr(o, "language"));
    pins = cJSON_GetObjectItemCaseSensitive(o, "pins");
    ok = pin_read(cJSON_GetObjectItemCaseSensitive(o, "model"), &j->model) && pin_read(cJSON_GetObjectItemCaseSensitive(pins, "runtime"), &j->runtime) &&
         pin_read(cJSON_GetObjectItemCaseSensitive(pins, "media"), &j->media) && pin_read(cJSON_GetObjectItemCaseSensitive(pins, "asr"), &j->asr);
    j->state = bb_ma_job_state_parse(jstr(o, "state"));
    cpy(j->stage, sizeof j->stage, jstr(o, "stage"));
    cpy(j->result, sizeof j->result, jstr(o, "result"));
    cpy(j->message, sizeof j->message, jstr(o, "message"));
    cpy(j->transcript_doc_id, sizeof j->transcript_doc_id, jstr(o, "transcript_doc_id"));
    cpy(j->transcript_id, sizeof j->transcript_id, jstr(o, "transcript_id"));
    j->created_ms = jnum(o, "created_ms");
    j->started_ms = jnum(o, "started_ms");
    j->finished_ms = jnum(o, "finished_ms");
    cJSON_Delete(o);
    if (!ok || j->state < 0 || !bbf_uuid_is_canonical(j->job_id) || j->attempt < 1) return BBF_E_FORMAT;
    return BBF_OK;
}
int bb_ma_job_init(bb_ma_job *j, const bb_ma_job *prev) {
    int rc;
    if (prev) {
        bb_ma_job keep = *prev;
        *j = keep;
        cpy(j->retry_of, sizeof j->retry_of, prev->job_id);
        j->attempt = prev->attempt + 1;
        j->stage[0] = j->result[0] = j->message[0] = j->transcript_doc_id[0] = j->transcript_id[0] = 0;
        j->started_ms = j->finished_ms = 0;
        j->host_job_id = 0;
    } else if (j->attempt < 1) j->attempt = 1;
    j->state = BB_MA_JOB_QUEUED;
    j->created_ms = bbf_unix_ms();
    if ((rc = bbf_uuid_v4(j->job_id)) != BBF_OK) return rc;
    return bbf_uuid_v4(j->transcript_id);
}

#define IDX_KEY "media.jobs"
static void rec_key(const char *id, char *k, size_t cap) { snprintf(k, cap, "media.job.%s", id); }
static cJSON *index_read(struct bbf_store *s) {
    char *v = bbf_ws_setting_get(s, IDX_KEY, "[]");
    cJSON *a = v ? cJSON_Parse(v) : NULL;
    bbf_free(v);
    if (!cJSON_IsArray(a)) { cJSON_Delete(a); a = cJSON_CreateArray(); }
    return a;
}
int bb_ma_job_put(struct bbf_store *s, const bb_ma_job *j, bbf_error *err) {
    char key[80], *v;
    cJSON *a, *x;
    int rc, have = 0;
    if (!s || !j || !bbf_uuid_is_canonical(j->job_id)) return bbf_err(err, BBF_E_ARG, "media", "job record");
    if (!(v = bb_ma_job_to_json(j))) return bbf_err(err, BBF_E_INTERNAL, "media", "serialise job");
    rec_key(j->job_id, key, sizeof key);
    rc = bbf_ws_setting_set(s, key, v, err);   /* the record first: an index entry never points at nothing */
    bbf_free(v);
    if (rc != BBF_OK) return rc;
    a = index_read(s);
    cJSON_ArrayForEach(x, a) if (cJSON_IsString(x) && !strcmp(x->valuestring, j->job_id)) have = 1;
    if (!have) {
        cJSON_AddItemToArray(a, cJSON_CreateString(j->job_id));
        v = print_owned(a);
        rc = v ? bbf_ws_setting_set(s, IDX_KEY, v, err) : bbf_err(err, BBF_E_INTERNAL, "media", "serialise index");
        bbf_free(v);
    }
    cJSON_Delete(a);
    return rc;
}
int bb_ma_job_get(struct bbf_store *s, const char *id, bb_ma_job *j, bbf_error *err) {
    char key[80], *v;
    int rc;
    if (!s || !id || !bbf_uuid_is_canonical(id)) return bbf_err(err, BBF_E_ARG, "media", "job id");
    rec_key(id, key, sizeof key);
    v = bbf_ws_setting_get(s, key, "");
    if (!v || !v[0]) { bbf_free(v); return bbf_err(err, BBF_E_NOT_FOUND, "media", "no job record %s", id); }
    rc = bb_ma_job_from_json(v, j);
    bbf_free(v);
    return rc == BBF_OK ? BBF_OK : bbf_err(err, rc, "media", "job record %s is malformed", id);
}
int bb_ma_jobs_list(struct bbf_store *s, bb_ma_job *out, int cap, bbf_error *err) {
    cJSON *a;
    int n, i, k = 0, total = 0;
    if (!s) return bbf_err(err, BBF_E_ARG, "media", "NULL store");
    a = index_read(s);
    n = cJSON_GetArraySize(a);
    for (i = n - 1; i >= 0; i--) {   /* newest first */
        const cJSON *x = cJSON_GetArrayItem(a, i);
        bb_ma_job tmp;
        bbf_error e;
        if (!cJSON_IsString(x)) continue;
        memset(&e, 0, sizeof e);
        if (bb_ma_job_get(s, x->valuestring, &tmp, &e) != BBF_OK) continue;   /* a malformed record is skipped, never invented */
        total++;
        if (k < cap) out[k++] = tmp;
    }
    cJSON_Delete(a);
    return total;
}
int bb_ma_jobs_recover(struct bbf_store *s, bbf_error *err) {
    bb_ma_job *v;
    int n, i, changed = 0, rc = BBF_OK;
    if (!s) return bbf_err(err, BBF_E_ARG, "media", "NULL store");
    v = (bb_ma_job *)calloc(BB_MA_MAX_JOBS * 4, sizeof *v);
    if (!v) return bbf_err(err, BBF_E_INTERNAL, "media", "oom");
    n = bb_ma_jobs_list(s, v, BB_MA_MAX_JOBS * 4, err);
    if (n > BB_MA_MAX_JOBS * 4) n = BB_MA_MAX_JOBS * 4;
    for (i = 0; i < n && rc == BBF_OK; i++) {
        if (bb_ma_job_terminal(v[i].state)) continue;
        /* the process that ran it is gone: interrupted. Never resubmitted; the user retries explicitly. */
        v[i].state = BB_MA_JOB_INTERRUPTED;
        cpy(v[i].result, sizeof v[i].result, "BBF_E_INTERRUPTED");
        if (!v[i].finished_ms) v[i].finished_ms = bbf_unix_ms();
        rc = bb_ma_job_put(s, &v[i], err);
        if (rc == BBF_OK) changed++;
    }
    free(v);
    return rc == BBF_OK ? changed : rc;
}
int bb_ma_job_retry(struct bbf_store *s, const char *id, bb_ma_job *out, bbf_error *err) {
    bb_ma_job old;
    int rc = bb_ma_job_get(s, id, &old, err);
    if (rc != BBF_OK) return rc;
    if (old.state != BB_MA_JOB_INTERRUPTED && old.state != BB_MA_JOB_FAILED && old.state != BB_MA_JOB_CANCELLED)
        return bbf_err(err, BBF_E_STATE, "media", "job %s is %s: only an interrupted, failed or cancelled job can be retried", id,
                       bb_ma_job_state_name(old.state));
    if ((rc = bb_ma_job_init(out, &old)) != BBF_OK) return bbf_err(err, rc, "media", "job id");
    return bb_ma_job_put(s, out, err);
}

/* ------------------------------------------------------------------ transcript identity */
static int why(char *w, size_t cap, int rc, const char *what, const char *a) { if (w && cap) snprintf(w, cap, "%s%s%s", what, a && a[0] ? ": " : "", a ? a : ""); return rc; }
int bb_ma_transcript_check(const char *json, const bb_ma_job *j, char *w, size_t cap) {
    cJSON *t = json ? cJSON_Parse(json) : NULL;
    const cJSON *src, *eng, *segs, *words, *x;
    int rc = BBF_OK;
    long long last = -1;
    if (!cJSON_IsObject(t)) { cJSON_Delete(t); return why(w, cap, BBF_E_FORMAT, "transcript is not a JSON object", ""); }
    src = cJSON_GetObjectItemCaseSensitive(t, "source");
    eng = cJSON_GetObjectItemCaseSensitive(t, "engine");
    segs = cJSON_GetObjectItemCaseSensitive(t, "segments");
    words = cJSON_GetObjectItemCaseSensitive(t, "words");
    if (strcmp(jstr(t, "schema"), "blueberry.transcript.v1")) rc = why(w, cap, BBF_E_FORMAT, "schema", jstr(t, "schema"));
    else if (strcmp(jstr(t, "transcript_id"), j->transcript_id)) rc = why(w, cap, BBF_E_VERIFY, "transcript_id is not the job's", jstr(t, "transcript_id"));
    else if (strcmp(jstr(t, "content_id"), j->content_id)) rc = why(w, cap, BBF_E_VERIFY, "content_id is not the job's", jstr(t, "content_id"));
    else if (strcmp(jstr(src, "asset_id"), j->asset_id)) rc = why(w, cap, BBF_E_VERIFY, "asset_id is not the job's", jstr(src, "asset_id"));
    else if (strcmp(jstr(src, "asset_sha256"), j->asset_sha256)) rc = why(w, cap, BBF_E_VERIFY, "asset digest is not the job's", jstr(src, "asset_sha256"));
    else if (strcmp(jstr(t, "language"), j->language)) rc = why(w, cap, BBF_E_VERIFY, "language is not the job's", jstr(t, "language"));
    else if (strcmp(jstr(eng, "package_id"), j->model.package_id) || strcmp(jstr(eng, "package_version"), j->model.version))
        rc = why(w, cap, BBF_E_VERIFY, "engine model is not the pinned model", jstr(eng, "package_id"));
    else if (!cJSON_IsArray(segs) || !cJSON_IsArray(words)) rc = why(w, cap, BBF_E_FORMAT, "segments/words missing", "");
    if (rc == BBF_OK) cJSON_ArrayForEach(x, words) {
        const cJSON *s0 = cJSON_GetObjectItemCaseSensitive(x, "start_us"), *e0 = cJSON_GetObjectItemCaseSensitive(x, "end_us"),
                    *c = cJSON_GetObjectItemCaseSensitive(x, "confidence"), *sg;
        int found = 0;
        if (!cJSON_IsNumber(s0) || !cJSON_IsNumber(e0) || s0->valuedouble < 0 || e0->valuedouble < s0->valuedouble ||
            (long long)s0->valuedouble < last) { rc = why(w, cap, BBF_E_FORMAT, "word timing", jstr(x, "id")); break; }
        if (!(cJSON_IsNull(c) || (cJSON_IsNumber(c) && c->valuedouble >= 0 && c->valuedouble <= 1))) { rc = why(w, cap, BBF_E_FORMAT, "word confidence", jstr(x, "id")); break; }
        last = (long long)s0->valuedouble;
        cJSON_ArrayForEach(sg, segs) if (!strcmp(jstr(sg, "id"), jstr(x, "segment_id"))) found = 1;
        if (!found) { rc = why(w, cap, BBF_E_FORMAT, "word names an unknown segment", jstr(x, "id")); break; }
    }
    cJSON_Delete(t);
    return rc;
}
char *bb_ma_provenance_json(const bb_ma_job *j) {
    cJSON *o = cJSON_CreateObject(), *p;
    char *r;
    cJSON_AddStringToObject(o, "schema", "blueberry.media_asr_provenance.local.v1");   /* local record, not a shared contract */
    cJSON_AddStringToObject(o, "job_id", j->job_id);
    cJSON_AddNumberToObject(o, "attempt", j->attempt);
    add_str_or_null(o, "retry_of", j->retry_of);
    cJSON_AddStringToObject(o, "transcript_id", j->transcript_id);
    add_str_or_null(o, "transcript_doc_id", j->transcript_doc_id);
    cJSON_AddStringToObject(o, "content_id", j->content_id);
    cJSON_AddStringToObject(o, "asset_id", j->asset_id);
    cJSON_AddStringToObject(o, "asset_sha256", j->asset_sha256);
    cJSON_AddStringToObject(o, "language", j->language);
    p = cJSON_AddObjectToObject(o, "pins");
    cJSON_AddItemToObject(p, "runtime", pin_obj(&j->runtime));
    cJSON_AddItemToObject(p, "media", pin_obj(&j->media));
    cJSON_AddItemToObject(p, "asr", pin_obj(&j->asr));
    cJSON_AddItemToObject(p, "model", pin_obj(&j->model));
    cJSON_AddNumberToObject(o, "started_ms", (double)j->started_ms);
    cJSON_AddNumberToObject(o, "finished_ms", (double)j->finished_ms);
    r = print_owned(o);
    cJSON_Delete(o);
    return r;
}
int bb_ma_transcript_store(struct bbf_store *s, const struct bbf_scope *sc, bb_ma_job *j, const char *tjson, bbf_error *err) {
    char w[256] = "", id[37], out_id[37], op[37], title[300];
    cJSON *data, *body;
    char *dj;
    bbf_rev_ref ref;
    int rc;
    const bb_ma_pin *pins[4];
    int i;
    if (!s || !sc || !j || !tjson) return bbf_err(err, BBF_E_ARG, "media", "transcript store");
    if ((rc = bb_ma_transcript_check(tjson, j, w, sizeof w)) != BBF_OK) return bbf_err(err, rc, "media", "transcript refused: %s", w);
    if (j->transcript_doc_id[0]) return bbf_err(err, BBF_E_STATE, "media", "job already stored transcript %s", j->transcript_doc_id);
    body = cJSON_Parse(tjson);
    data = cJSON_CreateObject();
    cJSON_AddStringToObject(data, "content_id", j->content_id);
    cJSON_AddStringToObject(data, "doc_kind", "transcript");
    cJSON_AddStringToObject(data, "schema", "blueberry.transcript.v1");
    bbf_strlcpy(title, j->asset_name[0] ? j->asset_name : "transcript", sizeof title);
    cJSON_AddStringToObject(data, "title", title);
    cJSON_AddItemToObject(data, "body", body);
    dj = print_owned(data);
    cJSON_Delete(data);
    if (!dj) return bbf_err(err, BBF_E_INTERNAL, "media", "serialise document");
    if ((rc = bbf_uuid_v4(id)) != BBF_OK) { bbf_free(dj); return bbf_err(err, rc, "media", "uuid"); }
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    rc = bbf_entity_create(s, sc, "document", id, dj, out_id, &ref, op, err);   /* always a NEW document */
    bbf_free(dj);
    if (rc != BBF_OK) return rc;
    cpy(j->transcript_doc_id, sizeof j->transcript_doc_id, out_id);
    pins[0] = &j->runtime; pins[1] = &j->media; pins[2] = &j->asr; pins[3] = &j->model;
    for (i = 0; i < 4; i++) {   /* the transcript's content keeps exactly the versions it was made with (GC guard) */
        char pin_id[37];
        bbf_error e;
        memset(&e, 0, sizeof e);
        if (bbf_pin_add_verified(s, sc, "content", j->content_id, pins[i]->package_id, pins[i]->version, pin_id, &e) != BBF_OK)
            { char m[sizeof j->message + sizeof e.message + 300]; snprintf(m, sizeof m, "pin %s@%s: %s", pins[i]->package_id, pins[i]->version, e.message); bbf_strlcpy(j->message, m, sizeof j->message); }
    }
    return BBF_OK;
}
int bb_ma_transcript_export(struct bbf_store *s, const struct bbf_scope *sc, const char *doc_id, const char *path, bbf_error *err) {
    char *ej;
    cJSON *o, *data, *body;
    char *bj;
    size_t n;
    int rc;
    if (!s || !sc || !doc_id || !path) return bbf_err(err, BBF_E_ARG, "media", "export");
    if (!(ej = bbf_entity_get_json(s, sc, "document", doc_id, err))) return err && err->code ? err->code : BBF_E_NOT_FOUND;
    o = cJSON_Parse(ej);
    bbf_free(ej);
    data = cJSON_GetObjectItemCaseSensitive(o, "data");
    body = cJSON_GetObjectItemCaseSensitive(data, "body");
    if (strcmp(jstr(data, "doc_kind"), "transcript") || strcmp(jstr(data, "schema"), "blueberry.transcript.v1") || !cJSON_IsObject(body)) {
        cJSON_Delete(o);
        return bbf_err(err, BBF_E_FORMAT, "media", "document %s is not a blueberry.transcript.v1 transcript", doc_id);
    }
    bj = print_owned(body);
    cJSON_Delete(o);
    if (!bj) return bbf_err(err, BBF_E_INTERNAL, "media", "serialise");
    n = strlen(bj);
    rc = bbf_write_file_atomic(path, bj, n);
    bbf_free(bj);
    return rc == BBF_OK ? BBF_OK : bbf_err(err, rc, "media", "cannot write %s", path);
}

/* ------------------------------------------------------------------ refusal presentation */
static const char *const R_NAME[BB_MA_R_COUNT] = { "none", "busy", "not_found", "verify", "cancelled", "interrupted", "unsupported_media",
                                                   "missing_deps", "failed" };
static const char *const R_ICON[BB_MA_R_COUNT] = { "info", "loader", "search", "shield", "circle-x", "history", "file", "package", "circle-alert" };
int bb_ma_refusal_of(int st, int job_state) {
    if (job_state == BB_MA_JOB_INTERRUPTED) return BB_MA_R_INTERRUPTED;
    if (job_state == BB_MA_JOB_CANCELLED || st == BBF_CANCELLED) return BB_MA_R_CANCELLED;
    switch (st) {
    case BBF_OK: return BB_MA_R_NONE;
    case BBF_E_BUSY: return BB_MA_R_BUSY;
    case BBF_E_NOT_FOUND: return BB_MA_R_NOT_FOUND;
    case BBF_E_VERIFY: case BBF_E_UNTRUSTED: return BB_MA_R_VERIFY;
    case BBF_E_FORMAT: case BBF_E_UNSUPPORTED: return BB_MA_R_UNSUPPORTED_MEDIA;
    case BBF_E_UNAVAILABLE: case BBF_E_DEPENDENCY: case BBF_E_INCOMPATIBLE: return BB_MA_R_MISSING_DEPS;
    default: return BB_MA_R_FAILED;
    }
}
static char g_rk[3][BB_MA_R_COUNT][48];
static const char *rkey(int which, int r, const char *suffix) {
    if (r < 0 || r >= BB_MA_R_COUNT) r = BB_MA_R_FAILED;
    snprintf(g_rk[which][r], sizeof g_rk[which][r], "ma.r.%s.%s", R_NAME[r], suffix);
    return g_rk[which][r];
}
const char *bb_ma_refusal_title_key(int r) { return rkey(0, r, "title"); }
const char *bb_ma_refusal_body_key(int r) { return rkey(1, r, "body"); }
const char *bb_ma_refusal_action_key(int r) { return rkey(2, r, "action"); }
const char *bb_ma_refusal_icon(int r) { return r >= 0 && r < BB_MA_R_COUNT ? R_ICON[r] : "circle-alert"; }

/* ------------------------------------------------------------------ media library records */
#define AIDX_KEY "media.assets"
static void arec_key(const char *id, char *k, size_t cap) { snprintf(k, cap, "media.asset.%s", id); }
static const char *const ASTATES[] = { "probing", "ready", "unsupported", "probe_failed" };
int bb_ma_asset_put(struct bbf_store *s, const bb_ma_asset *a, bbf_error *err) {
    cJSON *o, *idx, *x;
    char key[80], *v, *iv;
    int rc, have = 0;
    if (!s || !a || !bbf_uuid_is_canonical(a->asset_id)) return bbf_err(err, BBF_E_ARG, "media", "asset record");
    o = cJSON_CreateObject();
    cJSON_AddNumberToObject(o, "v", 1);
    cJSON_AddStringToObject(o, "asset_id", a->asset_id);
    cJSON_AddStringToObject(o, "content_id", a->content_id);
    cJSON_AddStringToObject(o, "sha256", a->sha256);
    cJSON_AddStringToObject(o, "name", a->name);
    cJSON_AddStringToObject(o, "path", a->path);   /* device-local, like asset.path (never synchronised) */
    cJSON_AddStringToObject(o, "container", a->container);
    cJSON_AddStringToObject(o, "codec", a->codec);
    cJSON_AddStringToObject(o, "state", a->state >= 0 && a->state <= 3 ? ASTATES[a->state] : "probe_failed");
    cJSON_AddNumberToObject(o, "audio_stream", a->audio_stream);
    cJSON_AddNumberToObject(o, "duration_us", (double)a->duration_us);
    cJSON_AddNumberToObject(o, "size", (double)a->size);
    cJSON_AddBoolToObject(o, "has_video", a->has_video);
    cJSON_AddNumberToObject(o, "probe_rc", a->probe_rc);
    cJSON_AddNumberToObject(o, "imported_ms", (double)a->imported_ms);
    v = print_owned(o);
    cJSON_Delete(o);
    if (!v) return bbf_err(err, BBF_E_INTERNAL, "media", "serialise asset");
    arec_key(a->asset_id, key, sizeof key);
    rc = bbf_ws_setting_set(s, key, v, err);
    bbf_free(v);
    if (rc != BBF_OK) return rc;
    iv = bbf_ws_setting_get(s, AIDX_KEY, "[]");
    idx = iv ? cJSON_Parse(iv) : NULL;
    bbf_free(iv);
    if (!cJSON_IsArray(idx)) { cJSON_Delete(idx); idx = cJSON_CreateArray(); }
    cJSON_ArrayForEach(x, idx) if (cJSON_IsString(x) && !strcmp(x->valuestring, a->asset_id)) have = 1;
    if (!have) {
        cJSON_AddItemToArray(idx, cJSON_CreateString(a->asset_id));
        v = print_owned(idx);
        rc = v ? bbf_ws_setting_set(s, AIDX_KEY, v, err) : BBF_E_INTERNAL;
        bbf_free(v);
    }
    cJSON_Delete(idx);
    return rc;
}
int bb_ma_asset_get(struct bbf_store *s, const char *id, bb_ma_asset *a, bbf_error *err) {
    char key[80], *v;
    cJSON *o;
    int i;
    memset(a, 0, sizeof *a);
    if (!s || !id || !bbf_uuid_is_canonical(id)) return bbf_err(err, BBF_E_ARG, "media", "asset id");
    arec_key(id, key, sizeof key);
    v = bbf_ws_setting_get(s, key, "");
    o = v && v[0] ? cJSON_Parse(v) : NULL;
    bbf_free(v);
    if (!cJSON_IsObject(o) || jnum(o, "v") != 1) { cJSON_Delete(o); return bbf_err(err, BBF_E_NOT_FOUND, "media", "no asset record %s", id); }
    cpy(a->asset_id, sizeof a->asset_id, jstr(o, "asset_id"));
    cpy(a->content_id, sizeof a->content_id, jstr(o, "content_id"));
    cpy(a->sha256, sizeof a->sha256, jstr(o, "sha256"));
    cpy(a->name, sizeof a->name, jstr(o, "name"));
    cpy(a->path, sizeof a->path, jstr(o, "path"));
    cpy(a->container, sizeof a->container, jstr(o, "container"));
    cpy(a->codec, sizeof a->codec, jstr(o, "codec"));
    a->state = BB_MA_ASSET_PROBE_FAILED;
    for (i = 0; i < 4; i++) if (!strcmp(jstr(o, "state"), ASTATES[i])) a->state = i;
    a->audio_stream = (int)jnum(o, "audio_stream");
    a->duration_us = jnum(o, "duration_us");
    a->size = jnum(o, "size");
    a->has_video = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "has_video"));
    a->probe_rc = (int)jnum(o, "probe_rc");
    a->imported_ms = jnum(o, "imported_ms");
    cJSON_Delete(o);
    return bbf_uuid_is_canonical(a->asset_id) ? BBF_OK : bbf_err(err, BBF_E_FORMAT, "media", "asset record %s malformed", id);
}
int bb_ma_assets_list(struct bbf_store *s, bb_ma_asset *out, int cap, bbf_error *err) {
    char *iv;
    cJSON *idx;
    int n, i, k = 0, total = 0;
    if (!s) return bbf_err(err, BBF_E_ARG, "media", "NULL store");
    iv = bbf_ws_setting_get(s, AIDX_KEY, "[]");
    idx = iv ? cJSON_Parse(iv) : NULL;
    bbf_free(iv);
    n = cJSON_IsArray(idx) ? cJSON_GetArraySize(idx) : 0;
    for (i = n - 1; i >= 0; i--) {
        const cJSON *x = cJSON_GetArrayItem(idx, i);
        bb_ma_asset t;
        bbf_error e;
        memset(&e, 0, sizeof e);
        if (!cJSON_IsString(x) || bb_ma_asset_get(s, x->valuestring, &t, &e) != BBF_OK) continue;
        total++;
        if (k < cap) out[k++] = t;
    }
    cJSON_Delete(idx);
    return total;
}
int bb_ma_asset_from_probe(const char *mi, bb_ma_asset *a) {
    cJSON *o = mi ? cJSON_Parse(mi) : NULL;
    const cJSON *au, *vi, *a0;
    if (!cJSON_IsObject(o) || strcmp(jstr(o, "schema"), "blueberry.media_info.v1")) { cJSON_Delete(o); a->state = BB_MA_ASSET_PROBE_FAILED; return BBF_E_FORMAT; }
    au = cJSON_GetObjectItemCaseSensitive(o, "audio");
    vi = cJSON_GetObjectItemCaseSensitive(o, "video");
    cpy(a->container, sizeof a->container, jstr(o, "container"));
    a->duration_us = cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(o, "duration_us")) ? jnum(o, "duration_us") : -1;
    a->size = cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(o, "size")) ? jnum(o, "size") : -1;
    a->has_video = cJSON_IsArray(vi) && cJSON_GetArraySize(vi) > 0;
    a0 = cJSON_IsArray(au) ? cJSON_GetArrayItem(au, 0) : NULL;
    if (a0) {
        a->audio_stream = (int)jnum(a0, "index");
        cpy(a->codec, sizeof a->codec, jstr(a0, "codec"));
        a->state = BB_MA_ASSET_READY;
    } else {
        a->audio_stream = -1;
        a->codec[0] = 0;
        a->state = BB_MA_ASSET_UNSUPPORTED;   /* no audio track: nothing to transcribe (MA-07 unsupported media) */
    }
    cJSON_Delete(o);
    return a->state == BB_MA_ASSET_READY ? BBF_OK : BBF_E_UNSUPPORTED;
}
