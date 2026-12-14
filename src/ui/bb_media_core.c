/* Media workflow model: identities, dependency gate, job records, recovery, transcript identity and handoff
 * (PH06-MA-I01). See bb_media.h. No engine call happens here (bb_media_run.c); everything else is the real product
 * path over the admitted package-manager and storage contracts. */
#include "bb_media.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_crypto.h"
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
int bb_ma_deps_bad_for(const bb_ma_dep d[BB_MA_DEP_COUNT], unsigned mask) {
    int i, bad = 0;
    if (!d) return BB_MA_DEP_COUNT;
    for (i = 0; i < BB_MA_DEP_COUNT; i++) if ((mask & (1u << i)) && d[i].state != BB_MA_DEP_OK) bad++;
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
static const char *const PSTATES[4] = { "none", "pending", "complete", "cleaned" };
static void add_str_or_null(cJSON *o, const char *k, const char *v) { if (v && v[0]) cJSON_AddStringToObject(o, k, v); else cJSON_AddNullToObject(o, k); }
static char *print_owned(cJSON *o) {
    char *s = cJSON_PrintUnformatted(o), *r = s ? bbf_strdup(s) : NULL;
    if (s) cJSON_free(s);
    return r;
}
static void add_range(cJSON *o, const char *k, int64_t a, int64_t b) {
    if (a >= 0) {
        cJSON *rg = cJSON_AddObjectToObject(o, k);
        cJSON_AddNumberToObject(rg, "start_us", (double)a);
        cJSON_AddNumberToObject(rg, "end_us", (double)b);
    } else cJSON_AddNullToObject(o, k);
}
/* I03: the exact contract TranscriptRef (subtitle_project.v1.json#/$defs/TranscriptRef) of an I03 record */
static cJSON *tref_obj(const bb_ma_job *j) {
    cJSON *r = cJSON_CreateObject(), *a;
    int i;
    cJSON_AddStringToObject(r, "transcript_id", j->transcript_id);
    cJSON_AddStringToObject(r, "content_id", j->content_id);
    cJSON_AddStringToObject(r, "digest_basis", BB_MA_DIGEST_BASIS);
    if (j->commit_v) {   /* final contract: carried verbatim; never constructed for a record that lacks it */
        cJSON *c = cJSON_AddObjectToObject(r, "commitment");
        cJSON_AddStringToObject(c, "scope", j->commit_whole ? "whole_source" : "requested_range");
        add_range(c, "extent_us", j->commit_ext_null ? -1 : j->commit_start_us, j->commit_end_us);
        cJSON_AddNumberToObject(c, "part_count", j->commit_count);
    }
    a = cJSON_AddArrayToObject(r, "parts");
    for (i = 0; i < j->nparts; i++) {
        const bb_ma_tpart *t = &j->part[i];
        cJSON *p = cJSON_CreateObject();
        cJSON_AddStringToObject(p, "document_id", t->doc_id);
        cJSON_AddNumberToObject(p, "rev", (double)t->rev);
        cJSON_AddStringToObject(p, "revision_sha256", t->revision_sha256);
        cJSON_AddStringToObject(p, "body_sha256", t->body_sha256);
        add_range(p, "range_us", t->range_null ? -1 : t->start_us, t->end_us);
        cJSON_AddItemToArray(a, p);
    }
    return r;
}
static int hex64(const char *s) { size_t i; if (!s || strlen(s) != 64) return 0; for (i = 0; i < 64; i++) if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0; return 1; }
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
    if (j->nparts > 0 && j->ref_v == 1) {   /* I03: the contract transcript_ref + Media-private display counts */
        cJSON *a;
        int i;
        cJSON_AddItemToObject(o, "transcript_ref", tref_obj(j));
        a = cJSON_AddArrayToObject(o, "transcript_part_counts");
        for (i = 0; i < j->nparts; i++) {
            cJSON *p = cJSON_CreateObject();
            cJSON_AddNumberToObject(p, "words", j->part[i].words);
            cJSON_AddNumberToObject(p, "segments", j->part[i].segments);
            cJSON_AddItemToArray(a, p);
        }
        cJSON_AddNumberToObject(o, "transcript_words", j->transcript_words);
        add_range(o, "transcript_range_us", j->range_start_us, j->range_end_us);
    } else if (j->nparts > 0) {   /* records before I03 are re-written (state changes) exactly in their own form */
        cJSON *a = cJSON_AddArrayToObject(o, "transcript_parts");
        int i;
        for (i = 0; i < j->nparts; i++) {
            cJSON *p = cJSON_CreateObject();
            cJSON_AddStringToObject(p, "doc_id", j->part[i].doc_id);
            cJSON_AddStringToObject(p, "sha256", j->part[i].sha256);
            cJSON_AddNumberToObject(p, "start_us", (double)j->part[i].start_us);
            cJSON_AddNumberToObject(p, "end_us", (double)j->part[i].end_us);
            cJSON_AddNumberToObject(p, "words", j->part[i].words);
            cJSON_AddNumberToObject(p, "segments", j->part[i].segments);
            cJSON_AddItemToArray(a, p);
        }
        add_str_or_null(o, "transcript_sha256", j->transcript_sha256);
        if (j->parts_set_id[0] || j->parts_set_sha256[0]) {
            add_str_or_null(o, "parts_set_id", j->parts_set_id);
            add_str_or_null(o, "parts_set_sha256", j->parts_set_sha256);
        }
        if (j->parts_state != BB_MA_PARTS_NONE || j->parts_set_id[0])
            cJSON_AddStringToObject(o, "parts_state", PSTATES[j->parts_state >= 0 && j->parts_state < 4 ? j->parts_state : 0]);
        cJSON_AddNumberToObject(o, "transcript_words", j->transcript_words);
        add_range(o, "transcript_range_us", j->range_start_us, j->range_end_us);
    }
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
    j->range_start_us = j->range_end_us = -1;
    {
        const cJSON *a = cJSON_GetObjectItemCaseSensitive(o, "transcript_parts"), *p, *r = cJSON_GetObjectItemCaseSensitive(o, "transcript_range_us");
        const cJSON *tr = cJSON_GetObjectItemCaseSensitive(o, "transcript_ref");
        if (tr) {   /* I03 record: the contract transcript_ref (validated in shape; content is verified when read) */
            const cJSON *pa = cJSON_GetObjectItemCaseSensitive(tr, "parts"), *cn = cJSON_GetObjectItemCaseSensitive(o, "transcript_part_counts");
            const cJSON *cm = cJSON_GetObjectItemCaseSensitive(tr, "commitment");
            j->ref_v = 1;
            if (cm) {   /* shape only; the verifier (R0c, R13) decides */
                const cJSON *ex = cJSON_GetObjectItemCaseSensitive(cm, "extent_us");
                j->commit_v = 1;
                j->commit_whole = !strcmp(jstr(cm, "scope"), "whole_source");
                j->commit_count = (int)jnum(cm, "part_count");
                j->commit_ext_null = !cJSON_IsObject(ex);
                if (cJSON_IsObject(ex)) { j->commit_start_us = jnum(ex, "start_us"); j->commit_end_us = jnum(ex, "end_us"); }
                if (!cJSON_IsObject(cm) || (strcmp(jstr(cm, "scope"), "whole_source") && strcmp(jstr(cm, "scope"), "requested_range")) ||
                    !(cJSON_IsNull(ex) || cJSON_IsObject(ex)) || !cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(cm, "part_count"))) ok = 0;
            }
            if (!cJSON_IsObject(tr) || strcmp(jstr(tr, "digest_basis"), BB_MA_DIGEST_BASIS) || strcmp(jstr(tr, "transcript_id"), j->transcript_id) ||
                strcmp(jstr(tr, "content_id"), j->content_id) || !cJSON_IsArray(pa) || cJSON_GetArraySize(pa) < 1 || cJSON_GetArraySize(pa) > BB_MA_MAX_PARTS)
                ok = 0;
            else cJSON_ArrayForEach(p, pa) {
                bb_ma_tpart *t = &j->part[j->nparts];
                const cJSON *rg = cJSON_GetObjectItemCaseSensitive(p, "range_us"), *c = cJSON_GetArrayItem(cn, j->nparts);
                cpy(t->doc_id, sizeof t->doc_id, jstr(p, "document_id"));
                cpy(t->revision_sha256, sizeof t->revision_sha256, jstr(p, "revision_sha256"));
                cpy(t->body_sha256, sizeof t->body_sha256, jstr(p, "body_sha256"));
                t->rev = jnum(p, "rev");
                t->range_null = cJSON_IsNull(rg);
                if (cJSON_IsObject(rg)) { t->start_us = jnum(rg, "start_us"); t->end_us = jnum(rg, "end_us"); }
                t->words = (int)jnum(c, "words"); t->segments = (int)jnum(c, "segments");
                if (!bbf_uuid_is_canonical(t->doc_id) || t->rev != 1 || !hex64(t->revision_sha256) || !hex64(t->body_sha256) ||
                    !(t->range_null || cJSON_IsObject(rg)) || t->end_us < t->start_us) ok = 0;
                j->nparts++;
            }
            if (j->nparts > 1) { int q; for (q = 0; q < j->nparts; q++) if (j->part[q].range_null) ok = 0; }
            j->parts_state = BB_MA_PARTS_NONE;
            j->transcript_words = (int)jnum(o, "transcript_words");
            if (cJSON_IsObject(r)) { j->range_start_us = jnum(r, "start_us"); j->range_end_us = jnum(r, "end_us"); }
        } else if (a) {   /* records before I03: read exactly as written (no conversion, TRANSCRIPT_REF.md §8) */
            if (!cJSON_IsArray(a) || cJSON_GetArraySize(a) < 1 || cJSON_GetArraySize(a) > BB_MA_MAX_PARTS) ok = 0;
            else cJSON_ArrayForEach(p, a) {
                bb_ma_tpart *t = &j->part[j->nparts++];
                cpy(t->doc_id, sizeof t->doc_id, jstr(p, "doc_id"));
                cpy(t->sha256, sizeof t->sha256, jstr(p, "sha256"));
                t->start_us = jnum(p, "start_us"); t->end_us = jnum(p, "end_us");
                t->words = (int)jnum(p, "words"); t->segments = (int)jnum(p, "segments");
                if (!bbf_uuid_is_canonical(t->doc_id) || strlen(t->sha256) != 64 || t->end_us < t->start_us) ok = 0;
            }
            cpy(j->transcript_sha256, sizeof j->transcript_sha256, jstr(o, "transcript_sha256"));
            cpy(j->parts_set_id, sizeof j->parts_set_id, jstr(o, "parts_set_id"));
            cpy(j->parts_set_sha256, sizeof j->parts_set_sha256, jstr(o, "parts_set_sha256"));
            {   const char *ps = jstr(o, "parts_state"); int q;
                j->parts_state = -1;
                for (q = 1; q < 4; q++) if (!strcmp(ps, PSTATES[q])) j->parts_state = q;
                if (!ps[0]) j->parts_state = j->transcript_sha256[0] && j->transcript_doc_id[0] ? BB_MA_PARTS_COMPLETE : BB_MA_PARTS_PENDING;   /* I02-CP records */
                if (j->parts_state < 0) ok = 0;
                if (j->parts_set_id[0] && (!bbf_uuid_is_canonical(j->parts_set_id) || strlen(j->parts_set_sha256) != 64)) ok = 0; }
            j->transcript_words = (int)jnum(o, "transcript_words");
            if (cJSON_IsObject(r)) { j->range_start_us = jnum(r, "start_us"); j->range_end_us = jnum(r, "end_us"); }
        }
    }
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
        j->stage[0] = j->result[0] = j->message[0] = j->transcript_doc_id[0] = j->transcript_id[0] = j->transcript_sha256[0] = 0;
        j->nparts = j->transcript_words = j->ref_v = 0;
        memset(j->part, 0, sizeof j->part);
        j->parts_state = BB_MA_PARTS_NONE; j->commit_v = 0; j->parts_set_id[0] = j->parts_set_sha256[0] = 0;
        j->range_start_us = j->range_end_us = -1;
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
/* PH06-MA-INT01: idempotent re-pin of the packages a stored transcript was made with (I03_DISPOSITIONS §2 item 1).
 * Key (holder "content", content_id, package_id, version). A key is satisfied only by an unreleased "verified" pin; a
 * missing, released-only, "unverified" or "restored" key gets ONE bbf_pin_add_verified, and "unverified" pins of the
 * same key (a pin whose V2..V4 a dead process never finished) are released once the verified pin exists. Never touches
 * a transcript document, a revision or the transcript_ref; the record changes only in `message`. */
static int pin_key_state(const cJSON *list, const char *cid, const bb_ma_pin *p) {
    const cJSON *x;
    cJSON_ArrayForEach(x, list) {
        const cJSON *rel = cJSON_GetObjectItemCaseSensitive(x, "released_ms");
        if (strcmp(jstr(x, "holder_kind"), "content") || strcmp(jstr(x, "holder_id"), cid) || strcmp(jstr(x, "package_id"), p->package_id) ||
            strcmp(jstr(x, "version"), p->version)) continue;
        if (rel && !cJSON_IsNull(rel)) continue;
        if (!strcmp(jstr(x, "state"), "verified")) return 1;
    }
    return 0;
}
static void release_unverified(struct bbf_store *s, const struct bbf_scope *sc, const cJSON *list, const char *cid, const bb_ma_pin *p, const char *keep) {
    const cJSON *x;
    cJSON_ArrayForEach(x, list) {
        const cJSON *rel = cJSON_GetObjectItemCaseSensitive(x, "released_ms");
        bbf_error e;
        if (strcmp(jstr(x, "holder_kind"), "content") || strcmp(jstr(x, "holder_id"), cid) || strcmp(jstr(x, "package_id"), p->package_id) ||
            strcmp(jstr(x, "version"), p->version) || (rel && !cJSON_IsNull(rel)) || strcmp(jstr(x, "state"), "unverified") || !strcmp(jstr(x, "id"), keep)) continue;
        memset(&e, 0, sizeof e);
        bbf_pin_release(s, sc, jstr(x, "id"), &e);   /* best effort: an unreleased unverified pin only over-protects */
    }
}
static cJSON *pin_list(struct bbf_store *s, const struct bbf_scope *sc, bbf_error *err) {
    char *t = bbf_pin_list_json(s, sc, err);
    cJSON *a = t ? cJSON_Parse(t) : NULL;
    bbf_free(t);
    if (t && !cJSON_IsArray(a)) { cJSON_Delete(a); a = NULL; bbf_err(err, BBF_E_FORMAT, "media", "pin list is not an array"); }
    return a;
}
int bb_ma_pins_reconcile(struct bbf_store *s, const struct bbf_scope *sc, bbf_error *err) {
    bb_ma_job *v;
    cJSON *list;
    int n, i, k, created = 0, rc = BBF_OK;
    if (!s || !sc) return bbf_err(err, BBF_E_ARG, "media", "pins reconcile");
    if (!(list = pin_list(s, sc, err))) return err && err->code ? err->code : BBF_E_INTERNAL;
    v = (bb_ma_job *)calloc(BB_MA_MAX_JOBS * 4, sizeof *v);
    if (!v) { cJSON_Delete(list); return bbf_err(err, BBF_E_INTERNAL, "media", "oom"); }
    n = bb_ma_jobs_list(s, v, BB_MA_MAX_JOBS * 4, err);
    if (n < 0) rc = n;
    if (n > BB_MA_MAX_JOBS * 4) n = BB_MA_MAX_JOBS * 4;
    for (i = 0; i < n && rc == BBF_OK; i++) {
        bb_ma_job *j = &v[i];
        const bb_ma_pin *p[4];
        char msg[sizeof j->message] = "";
        int all = 1;
        if (j->state != BB_MA_JOB_SUCCEEDED || !j->transcript_doc_id[0] || strcmp(j->brand_id, sc->brand_id)) continue;
        p[0] = &j->runtime; p[1] = &j->media; p[2] = &j->asr; p[3] = &j->model;
        for (k = 0; k < 4; k++) {
            char pin_id[37];
            bbf_error e;
            if (!p[k]->package_id[0] || pin_key_state(list, j->content_id, p[k])) continue;
            memset(&e, 0, sizeof e);
            if (bbf_pin_add_verified(s, sc, "content", j->content_id, p[k]->package_id, p[k]->version, pin_id, &e) == BBF_OK) {
                cJSON *nl;
                created++;
                release_unverified(s, sc, list, j->content_id, p[k], pin_id);
                if ((nl = pin_list(s, sc, err))) { cJSON_Delete(list); list = nl; }
                else { rc = err && err->code ? err->code : BBF_E_INTERNAL; break; }
            } else {
                all = 0;
                snprintf(msg, sizeof msg, "pin %s@%s: %s", p[k]->package_id, p[k]->version, e.message);
            }
        }
        if (rc != BBF_OK) break;
        if (all && !strncmp(j->message, "pin ", 4)) j->message[0] = 0;          /* every key verified: the pin note is cleared */
        else if (!all && strcmp(j->message, msg)) bbf_strlcpy(j->message, msg, sizeof j->message);
        else continue;
        rc = bb_ma_job_put(s, j, err);
    }
    free(v);
    cJSON_Delete(list);
    return rc == BBF_OK ? created : rc;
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
/* I03 B: test-only write-boundary fault (bb_ma_test_store_fault) */
static int g_pin_fault_index = -1, g_pin_fault_crash;
void bb_ma_test_pin_fault(int index, int crash) { g_pin_fault_index = index >= 0 && index < 4 ? index : -1; g_pin_fault_crash = crash; }
static int g_fault_which, g_fault_index, g_fault_crash, g_fired_crash;
void bb_ma_test_store_fault(int which, int index, int crash) { g_fault_which = which; g_fault_index = index; g_fault_crash = crash; }
static char g_id_base[37];
void bb_ma_test_doc_ids(const char *base) { g_id_base[0] = 0; if (base && bbf_uuid_is_canonical(base)) bbf_strlcpy(g_id_base, base, sizeof g_id_base); }
static int part_doc_id(int k, char out[37]) {
    if (!g_id_base[0]) return bbf_uuid_v4(out);
    bbf_strlcpy(out, g_id_base, 37);
    snprintf(out + 32, 5, "%04x", (unsigned)(k + 1) & 0xffffu);
    return BBF_OK;
}
static int fault_at(int which, int index, bbf_error *err) {
    static const char *const W[] = { "", "before part create", "after part create", "before record write", "before index write", "commit" };
    if (!g_fault_which || g_fault_which != which || (index >= 0 && g_fault_index != index)) return BBF_OK;
    g_fault_which = BB_MA_FAULT_NONE;
    g_fired_crash = g_fault_crash;
    return bbf_err(err, g_fault_crash ? BBF_E_INTERRUPTED : BBF_E_IO, "media", "test fault: %s %d", W[which], index + 1);
}
/* ---- I02 F2 range parts -------------------------------------------------------------------------------------- */
static char *doc_data_json(const char *content_id, const char *title, cJSON *body /* borrowed */) {
    cJSON *data = cJSON_CreateObject();
    char *dj;
    cJSON_AddStringToObject(data, "content_id", content_id);
    cJSON_AddStringToObject(data, "doc_kind", "transcript");
    cJSON_AddStringToObject(data, "schema", "blueberry.transcript.v1");
    cJSON_AddStringToObject(data, "title", title);
    cJSON_AddItemReferenceToObject(data, "body", body);
    dj = print_owned(data);
    cJSON_Delete(data);
    return dj;
}
/* records before I03 only (read compatibility): SHA-256 of the cJSON print. Never written, never handed off. */
static int legacy_body_sha(cJSON *body, char out[65]) {
    char *b = print_owned(body);
    if (!b) return BBF_E_INTERNAL;
    bbf_sha256_hex(b, strlen(b), out);
    bbf_free(b);
    return BBF_OK;
}
static size_t printed_len(const cJSON *x) {
    char *p = cJSON_PrintUnformatted(x);
    size_t n = p ? strlen(p) : 0;
    if (p) cJSON_free(p);
    return n;
}
static void set_range(cJSON *body, int64_t a, int64_t b) {
    cJSON *src = cJSON_GetObjectItemCaseSensitive(body, "source"), *r;
    if (!cJSON_IsObject(src)) return;
    if (a < 0) r = cJSON_CreateNull();
    else { r = cJSON_CreateObject(); cJSON_AddNumberToObject(r, "start_us", (double)a); cJSON_AddNumberToObject(r, "end_us", (double)b); }
    if (cJSON_GetObjectItemCaseSensitive(src, "range_us")) cJSON_ReplaceItemInObjectCaseSensitive(src, "range_us", r);
    else cJSON_AddItemToObject(src, "range_us", r);
}
static void set_arrays(cJSON *body, cJSON *segs, cJSON *words) {
    cJSON_ReplaceItemInObjectCaseSensitive(body, "segments", segs);
    cJSON_ReplaceItemInObjectCaseSensitive(body, "words", words);
}
static int64_t num(const cJSON *o, const char *k) { const cJSON *n = cJSON_GetObjectItemCaseSensitive(o, k); return cJSON_IsNumber(n) ? (int64_t)n->valuedouble : -1; }
static void part_title(char *out, size_t cap, const char *name, int k, int n) {
    if (n <= 1) bbf_strlcpy(out, name, cap);
    else snprintf(out, cap, "%s (%d/%d)", name, k + 1, n);
}

/* plan: first_seg[k] = index of the first segment of part k. Sizes are exact: a part's printed document is the base
 * (empty arrays, the widest range and title a part can have) plus each segment/word printed plus one separator each.
 * Returns the number of parts (>= 1) or < 0 with why (-2 format, -3 one segment too large, -4 too many parts). */
static int plan_parts(cJSON *body, const char *content_id, const char *name, int *first_seg, char *w, size_t wc) {
    cJSON *segs = cJSON_GetObjectItemCaseSensitive(body, "segments"), *words = cJSON_GetObjectItemCaseSensitive(body, "words");
    cJSON *probe;
    const cJSON *sg, *wd, *cs;
    int nseg = cJSON_GetArraySize(segs), i = 0, si = 0, k = 0;
    size_t base, cur = 0, *seg_bytes;
    char title[400], *dj;
    probe = cJSON_Duplicate(body, 1);
    set_arrays(probe, cJSON_CreateArray(), cJSON_CreateArray());
    set_range(probe, 9007199254740991LL, 9007199254740991LL);
    snprintf(title, sizeof title, "%s (%d/%d)", name, BB_MA_MAX_PARTS, BB_MA_MAX_PARTS);
    dj = doc_data_json(content_id, title, probe);
    base = dj ? strlen(dj) : 0;
    bbf_free(dj);
    cJSON_Delete(probe);
    if (!base || nseg < 1) { why(w, wc, BBF_E_INTERNAL, "serialise", ""); return -1; }
    if (!(seg_bytes = calloc((size_t)nseg, sizeof *seg_bytes))) return -1;
    cJSON_ArrayForEach(sg, segs) seg_bytes[i++] = printed_len(sg) + 1;
    /* words must be grouped by segment in segment order, so a split at a segment boundary moves no word */
    cs = segs->child;
    cJSON_ArrayForEach(wd, words) {
        const char *wsid = jstr(wd, "segment_id");
        while (cs && strcmp(jstr(cs, "id"), wsid)) { cs = cs->next; si++; }
        if (!cs) { free(seg_bytes); why(w, wc, BBF_E_FORMAT, "cannot split at segment boundaries: words are not grouped in segment order", jstr(wd, "id")); return -2; }
        seg_bytes[si] += printed_len(wd) + 1;
    }
    for (i = 0; i < nseg; i++) {   /* greedy: whole segments (with their words) while the part stays within the limit */
        if (base + seg_bytes[i] > BB_MA_DOC_MAX_BYTES) {
            char sid[32];
            snprintf(sid, sizeof sid, "segment %d", i + 1);
            free(seg_bytes);
            why(w, wc, BBF_E_ARG, "one segment with its words exceeds the document limit (nothing stored, nothing truncated)", sid);
            return -3;
        }
        if (i == 0 || cur + seg_bytes[i] > BB_MA_DOC_MAX_BYTES) {
            if (k >= BB_MA_MAX_PARTS) { free(seg_bytes); why(w, wc, BBF_E_ARG, "transcript needs more parts than supported (nothing stored)", ""); return -4; }
            first_seg[k++] = i;
            cur = base;
        }
        cur += seg_bytes[i];
    }
    free(seg_bytes);
    return k;
}

/* the job record and its index entry, inside the caller's transaction (I03: one transaction with the part documents) */
static int job_put_tx(struct bbf_store *s, const bb_ma_job *j, bbf_error *err) {
    char key[80], *v;
    cJSON *a, *x;
    int rc, have = 0;
    if (!(v = bb_ma_job_to_json(j))) return bbf_err(err, BBF_E_INTERNAL, "media", "serialise job");
    rec_key(j->job_id, key, sizeof key);
    rc = bbf_ws_setting_set(s, key, v, err);
    bbf_free(v);
    if (rc == BBF_OK) rc = fault_at(BB_MA_FAULT_INDEX, -1, err);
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

int bb_ma_transcript_store(struct bbf_store *s, const struct bbf_scope *sc, bb_ma_job *j, const char *tjson, bbf_error *err) {
    char w[256] = "", title[400], name[300];
    cJSON *body, *segs, *words, *src, *r;
    char *dj;
    int rc, i, k, nseg, nparts, first[BB_MA_MAX_PARTS + 1];
    const bb_ma_pin *pins[4];
    char *part_json[BB_MA_MAX_PARTS];
    bb_ma_job saved;
    if (!s || !sc || !j || !tjson) return bbf_err(err, BBF_E_ARG, "media", "transcript store");
    if ((rc = bb_ma_transcript_check(tjson, j, w, sizeof w)) != BBF_OK) return bbf_err(err, rc, "media", "transcript refused: %s", w);
    if (j->transcript_doc_id[0] || j->nparts) return bbf_err(err, BBF_E_STATE, "media", "job already stored transcript %s", j->transcript_doc_id);
    saved = *j;   /* restored on every refusal: the caller's record is unchanged when nothing was stored */
    memset(j->part, 0, sizeof j->part);
    j->parts_state = BB_MA_PARTS_NONE; j->commit_v = 0; j->parts_set_id[0] = j->parts_set_sha256[0] = 0; j->transcript_sha256[0] = 0;
    body = cJSON_Parse(tjson);
    segs = cJSON_GetObjectItemCaseSensitive(body, "segments");
    words = cJSON_GetObjectItemCaseSensitive(body, "words");
    src = cJSON_GetObjectItemCaseSensitive(body, "source");
    r = cJSON_GetObjectItemCaseSensitive(src, "range_us");
    j->range_start_us = cJSON_IsObject(r) ? num(r, "start_us") : -1;
    j->range_end_us = cJSON_IsObject(r) ? num(r, "end_us") : -1;
    j->transcript_words = cJSON_GetArraySize(words);
    nseg = cJSON_GetArraySize(segs);
    bbf_strlcpy(name, j->asset_name[0] ? j->asset_name : "transcript", sizeof name);
    dj = doc_data_json(j->content_id, name, body);
    if (!dj) { cJSON_Delete(body); *j = saved; return bbf_err(err, BBF_E_INTERNAL, "media", "serialise document"); }
    if (strlen(dj) <= BB_MA_DOC_MAX_BYTES || nseg == 0) { nparts = 1; first[0] = 0; }
    else if ((nparts = plan_parts(body, j->content_id, name, first, w, sizeof w)) <= 0) {
        bbf_free(dj); cJSON_Delete(body); *j = saved;
        return bbf_err(err, nparts == -2 ? BBF_E_FORMAT : nparts == -1 ? BBF_E_INTERNAL : BBF_E_ARG, "media", "transcript not stored: %s", w);
    }
    bbf_free(dj);
    first[nparts] = nseg;
    memset(part_json, 0, sizeof part_json);
    {   /* build every part document first (nothing is written unless every part is valid and fits) */
        const cJSON *sg = segs ? segs->child : NULL, *wd = words ? words->child : NULL;
        int64_t whole_a = j->range_start_us >= 0 ? j->range_start_us : 0, last_end = 0;
        { const cJSON *x; cJSON_ArrayForEach(x, segs) if (num(x, "end_us") > last_end) last_end = num(x, "end_us"); cJSON_ArrayForEach(x, words) if (num(x, "end_us") > last_end) last_end = num(x, "end_us"); }
        rc = BBF_OK;
        for (k = 0; k < nparts && rc == BBF_OK; k++) {
            cJSON *ps = cJSON_CreateArray(), *pw = cJSON_CreateArray(), *pb = cJSON_Duplicate(body, 1);
            int64_t a, b;
            size_t jl = 0;
            bb_ma_tpart *t = &j->part[k];
            /* a copy of the whole body whose segments, words and range are replaced in place (key order is kept) */
            for (i = first[k]; i < first[k + 1] && sg; i++, sg = sg->next) {
                const char *sid = jstr(sg, "id");
                cJSON_AddItemToArray(ps, cJSON_Duplicate(sg, 1));
                t->segments++;
                while (wd && !strcmp(jstr(wd, "segment_id"), sid)) { cJSON_AddItemToArray(pw, cJSON_Duplicate(wd, 1)); t->words++; wd = wd->next; }
            }
            a = k == 0 ? whole_a : num(cJSON_GetArrayItem(ps, 0), "start_us");
            if (k + 1 < nparts) b = sg ? num(sg, "start_us") : last_end;
            else b = j->range_end_us >= 0 ? j->range_end_us : last_end;
            if (b < a) b = a;
            set_arrays(pb, ps, pw);
            if (nparts > 1) set_range(pb, a, b);
            t->rev = 1;
            t->range_null = nparts == 1 && j->range_start_us < 0;   /* a single part keeps the engine's range (null = whole source) */
            t->start_us = nparts > 1 ? a : j->range_start_us;
            t->end_us = nparts > 1 ? b : j->range_end_us;
            if (t->start_us < 0) { t->start_us = whole_a; t->end_us = last_end; }
            part_title(title, sizeof title, name, k, nparts);
            part_json[k] = doc_data_json(j->content_id, title, pb);
            cJSON_Delete(pb);
            if (!part_json[k]) { rc = BBF_E_INTERNAL; break; }
            /* the producer's own canonical digests of exactly the text storage receives (bbf_jcs, RFC 8785) */
            if ((rc = bb_ma_data_digests(part_json[k], t->revision_sha256, t->body_sha256, &jl, err)) != BBF_OK) break;
            if (jl > BB_MA_DOC_MAX_BYTES || strlen(part_json[k]) > BB_MA_DOC_MAX_BYTES) {   /* R10: never a part the reader refuses */
                rc = bbf_err(err, BBF_E_ARG, "media", "part %d: canonical data %lld bytes exceeds entity.snapshot_max_bytes (nothing stored)", k + 1, (long long)jl);
                break;
            }
        }
        if (rc == BBF_OK && wd) rc = bbf_err(err, BBF_E_FORMAT, "media", "a word was not assigned to a part");   /* refuse rather than lose it */
        cJSON_Delete(body);
        if (rc != BBF_OK) {
            for (k = 0; k < nparts; k++) bbf_free(part_json[k]);
            *j = saved;
            return err && err->code ? err->code : bbf_err(err, rc, "media", "transcript parts could not be prepared (nothing stored)");
        }
    }
    j->nparts = nparts;
    j->ref_v = 1;
    /* the completeness commitment (TRANSCRIPT_REF.md §2): intended extent = parts[0].start .. parts[last].end, null only
     * for one whole-source part with a null range; scope whole_source unless the engine transcribed a requested range */
    j->commit_v = 1;
    j->commit_count = nparts;
    j->commit_whole = j->range_start_us < 0;
    j->commit_ext_null = nparts == 1 && j->part[0].range_null;
    j->commit_start_us = j->commit_ext_null ? 0 : j->part[0].start_us;
    j->commit_end_us = j->commit_ext_null ? 0 : j->part[nparts - 1].end_us;
    for (k = 0; k < nparts && rc == BBF_OK; k++) rc = part_doc_id(k, j->part[k].doc_id);
    cpy(j->transcript_doc_id, sizeof j->transcript_doc_id, j->part[0].doc_id);
    j->state = BB_MA_JOB_SUCCEEDED;                    /* the record that names the parts is the succeeded record */
    cpy(j->result, sizeof j->result, "BBF_OK");
    if (!j->finished_ms) j->finished_ms = bbf_unix_ms();
    /* ---- ONE transaction: every part document + the job record (+ index) that names them (TRANSCRIPT_REF.md §2) */
    if (rc == BBF_OK) rc = bbf_tx_begin(s, err);
    if (rc != BBF_OK) {
        for (k = 0; k < nparts; k++) bbf_free(part_json[k]);
        *j = saved;
        return bbf_err(err, rc, "media", "transaction could not start (nothing stored)");
    }
    for (k = 0; k < nparts && rc == BBF_OK; k++) {   /* always NEW documents, rev 1 */
        char out_id[37], op[37];
        bbf_rev_ref ref;
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        rc = fault_at(BB_MA_FAULT_PART, k, err);
        if (rc == BBF_OK) rc = bbf_entity_create(s, sc, "document", j->part[k].doc_id, part_json[k], out_id, &ref, op, err);
        if (rc == BBF_OK && strcmp(out_id, j->part[k].doc_id)) rc = bbf_err(err, BBF_E_INTERNAL, "media", "storage assigned another id");
        if (rc == BBF_OK && (ref.rev != 1 || strcmp(ref.sha256, j->part[k].revision_sha256)))
            rc = bbf_err(err, BBF_E_VERIFY, "media", "part %d: storage revision %lld/%s differs from SHA-256(JCS(data)) %s", k + 1,
                         (long long)ref.rev, ref.sha256, j->part[k].revision_sha256);
        if (rc == BBF_OK) rc = fault_at(BB_MA_FAULT_AFTER_PART, k, err);
    }
    for (k = 0; k < nparts; k++) bbf_free(part_json[k]);
    if (rc == BBF_OK) rc = fault_at(BB_MA_FAULT_RECORD, -1, err);
    if (rc == BBF_OK) rc = job_put_tx(s, j, err);
    if (rc == BBF_OK) rc = fault_at(BB_MA_FAULT_COMMIT, -1, err);
    if (rc == BBF_OK) rc = bbf_tx_commit(s, err);
    if (rc != BBF_OK) {
        int crash = rc == BBF_E_INTERRUPTED && g_fired_crash;
        if (!crash) bbf_tx_rollback(s);   /* a killed process leaves it open; SQLite discards it when the handle goes */
        g_fired_crash = 0;
        {   char m[sizeof j->message];
            snprintf(m, sizeof m, "transcript not stored (%d part%s rolled back): %s", nparts, nparts == 1 ? "" : "s", err && err->message[0] ? err->message : bbf_status_name(rc));
            *j = saved;
            bbf_strlcpy(j->message, m, sizeof j->message); }
        return rc;
    }
    /* committed: pin every package the transcript was made with (GC guard). Storage commits a pin on its own and refuses
     * one inside an open transaction (D11-3), so this follows the commit; a failed pin is recorded, never fatal. A pin
     * that is missing after a failure or a process death is re-established by bb_ma_pins_reconcile at workspace open. */
    pins[0] = &j->runtime; pins[1] = &j->media; pins[2] = &j->asr; pins[3] = &j->model;
    {
        int pin_fail = 0;
        for (i = 0; i < 4; i++) {
            char pin_id[37];
            bbf_error e;
            int prc;
            memset(&e, 0, sizeof e);
            if (g_pin_fault_index == i) {   /* test-only (bb_ma_test_pin_fault) */
                g_pin_fault_index = -1;
                if (g_pin_fault_crash) return bbf_err(err, BBF_E_INTERRUPTED, "media", "test fault: process death before pin %d (set committed)", i + 1);
                prc = bbf_err(&e, BBF_E_IO, "media", "test fault: pin %d refused", i + 1);
            } else prc = bbf_pin_add_verified(s, sc, "content", j->content_id, pins[i]->package_id, pins[i]->version, pin_id, &e);
            if (prc != BBF_OK) {
                char m[sizeof j->message + sizeof e.message + 300];
                snprintf(m, sizeof m, "pin %s@%s: %s", pins[i]->package_id, pins[i]->version, e.message);
                bbf_strlcpy(j->message, m, sizeof j->message);
                pin_fail = 1;
            }
        }
        if (pin_fail) { bbf_error e; memset(&e, 0, sizeof e); bb_ma_job_put(s, j, &e); }   /* the message only */
    }
    return BBF_OK;
}

static int legacy_set_digest(const bb_ma_job *j, char out[65]);
static cJSON *read_body(struct bbf_store *s, const struct bbf_scope *sc, const char *doc_id, cJSON **owner, bbf_error *err) {
    char *ej = bbf_entity_get_json(s, sc, "document", doc_id, err);
    cJSON *data, *body;
    *owner = NULL;
    if (!ej) { if (err && !err->code) bbf_err(err, BBF_E_NOT_FOUND, "media", "transcript document %s not found", doc_id); return NULL; }
    *owner = cJSON_Parse(ej);
    bbf_free(ej);
    data = cJSON_GetObjectItemCaseSensitive(*owner, "data");
    body = cJSON_GetObjectItemCaseSensitive(data, "body");
    if (strcmp(jstr(data, "doc_kind"), "transcript") || strcmp(jstr(data, "schema"), "blueberry.transcript.v1") || !cJSON_IsObject(body)) {
        bbf_err(err, BBF_E_FORMAT, "media", "document %s is not a blueberry.transcript.v1 transcript", doc_id);
        return NULL;
    }
    return body;
}
static int id_cmp(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }
static int ids_unique(const cJSON *arr) {
    int n = cJSON_GetArraySize(arr), i = 0, ok = 1;
    const char **v = n ? malloc((size_t)n * sizeof *v) : NULL;
    const cJSON *x;
    if (n && !v) return 0;
    cJSON_ArrayForEach(x, arr) v[i++] = jstr(x, "id");
    if (n) qsort(v, (size_t)n, sizeof *v, id_cmp);
    for (i = 1; i < n && ok; i++) if (!strcmp(v[i - 1], v[i])) ok = 0;
    free(v);
    return ok;
}
/* records before I03 (ref_v 0): the I01/I02 engineering reader, unchanged (read compatibility, TRANSCRIPT_REF.md §8) */
static char *legacy_load(struct bbf_store *s, const struct bbf_scope *sc, const bb_ma_job *j, bbf_error *err) {
    cJSON *whole = NULL, *segs, *words, *owner = NULL, *body;
    char sha[65], *out;
    int k;
    int64_t last_start = -1;
    if (!s || !sc || !j) { bbf_err(err, BBF_E_ARG, "media", "load"); return NULL; }
    if (!j->transcript_doc_id[0]) { bbf_err(err, BBF_E_STATE, "media", "job %s has no complete transcript", j->job_id); return NULL; }
    if (j->nparts == 0) {   /* record from before I02: one document */
        body = read_body(s, sc, j->transcript_doc_id, &owner, err);
        out = body ? print_owned(body) : NULL;
        cJSON_Delete(owner);
        return out;
    }
    if (!j->transcript_sha256[0] || j->parts_state != BB_MA_PARTS_COMPLETE) { bbf_err(err, BBF_E_STATE, "media", "job %s transcript is incomplete (part set %s)", j->job_id, PSTATES[j->parts_state & 3]); return NULL; }
    if (j->parts_set_id[0]) {   /* CONT-B set-level digest: the recorded list itself (ids, order, digests, ranges, counts) */
        char d[65];
        if (legacy_set_digest(j, d) != BBF_OK || strcmp(d, j->parts_set_sha256)) { bbf_err(err, BBF_E_VERIFY, "media", "part set digest differs from the record"); return NULL; }
    }
    segs = cJSON_CreateArray();
    words = cJSON_CreateArray();
    for (k = 0; k < j->nparts; k++) {
        const bb_ma_tpart *t = &j->part[k];
        const cJSON *src, *r, *x;
        int nw = 0, ns = 0;
        if (!(body = read_body(s, sc, t->doc_id, &owner, err))) goto fail;
        if (legacy_body_sha(body, sha) != BBF_OK || strcmp(sha, t->sha256)) { bbf_err(err, BBF_E_VERIFY, "media", "part %d digest differs from the record", k + 1); goto fail; }
        if (strcmp(jstr(body, "transcript_id"), j->transcript_id)) { bbf_err(err, BBF_E_VERIFY, "media", "part %d is another transcript", k + 1); goto fail; }
        src = cJSON_GetObjectItemCaseSensitive(body, "source");
        if (strcmp(jstr(src, "asset_id"), j->asset_id) || strcmp(jstr(src, "asset_sha256"), j->asset_sha256)) { bbf_err(err, BBF_E_VERIFY, "media", "part %d names another source", k + 1); goto fail; }
        if (j->nparts > 1) {
            r = cJSON_GetObjectItemCaseSensitive(src, "range_us");
            if (num(r, "start_us") != t->start_us || num(r, "end_us") != t->end_us || (k > 0 && t->start_us != j->part[k - 1].end_us)) { bbf_err(err, BBF_E_VERIFY, "media", "part %d range is not contiguous", k + 1); goto fail; }
        }
        cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(body, "segments")) { cJSON_AddItemToArray(segs, cJSON_Duplicate(x, 1)); ns++; }
        cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(body, "words")) {
            if (num(x, "start_us") < last_start) { bbf_err(err, BBF_E_VERIFY, "media", "part %d word order", k + 1); goto fail; }
            last_start = num(x, "start_us");
            cJSON_AddItemToArray(words, cJSON_Duplicate(x, 1)); nw++;
        }
        if (nw != t->words || ns != t->segments) { bbf_err(err, BBF_E_VERIFY, "media", "part %d word/segment count differs from the record", k + 1); goto fail; }
        if (k == 0) { whole = cJSON_Duplicate(body, 1); }
        cJSON_Delete(owner); owner = NULL;
    }
    if (cJSON_GetArraySize(words) != j->transcript_words || !ids_unique(words) || !ids_unique(segs)) { bbf_err(err, BBF_E_VERIFY, "media", "reassembled transcript: word count or id uniqueness"); goto fail; }
    set_arrays(whole, segs, words); segs = words = NULL;
    if (j->nparts > 1) set_range(whole, j->range_start_us, j->range_end_us);
    if (legacy_body_sha(whole, sha) != BBF_OK || strcmp(sha, j->transcript_sha256)) { bbf_err(err, BBF_E_VERIFY, "media", "reassembled transcript digest differs from the record"); cJSON_Delete(whole); return NULL; }
    out = print_owned(whole);
    cJSON_Delete(whole);
    return out;
fail:
    cJSON_Delete(owner); cJSON_Delete(segs); cJSON_Delete(words); cJSON_Delete(whole);
    if (err && !err->code) bbf_err(err, BBF_E_VERIFY, "media", "transcript parts");
    return NULL;
}
static int legacy_set_digest(const bb_ma_job *j, char out[65]) {
    size_t cap = 160 + (size_t)(j->nparts > 0 ? j->nparts : 0) * 200, n;
    char *b;
    int k;
    if (!j || j->nparts < 1 || j->nparts > BB_MA_MAX_PARTS || !j->parts_set_id[0]) return BBF_E_ARG;
    if (!(b = malloc(cap))) return BBF_E_INTERNAL;
    n = (size_t)snprintf(b, cap, "bb.ma.parts.v0\n%s\n%s\n%d\n", j->parts_set_id, j->transcript_id, j->nparts);
    for (k = 0; k < j->nparts; k++)
        n += (size_t)snprintf(b + n, cap - n, "%s %s %lld %lld %d %d\n", j->part[k].doc_id, j->part[k].sha256, (long long)j->part[k].start_us,
                              (long long)j->part[k].end_us, j->part[k].words, j->part[k].segments);
    n += (size_t)snprintf(b + n, cap - n, "%s\n", j->transcript_sha256);
    bbf_sha256_hex(b, n, out);
    free(b);
    return BBF_OK;
}
char *bb_ma_transcript_ref_json(const bb_ma_job *j, bbf_error *err) {
    cJSON *r;
    char *out;
    if (!j) { bbf_err(err, BBF_E_ARG, "media", "transcript_ref"); return NULL; }
    if (!j->transcript_doc_id[0] || j->nparts < 1) { bbf_err(err, BBF_E_STATE, "media", "job %s has no stored transcript", j->job_id); return NULL; }
    if (j->ref_v != 1) {
        bbf_err(err, BBF_E_STATE, "media", "job %s is an engineering record from before PH06-MA-I03 (no transcript_ref; it is not converted: transcribe again)", j->job_id);
        return NULL;
    }
    r = tref_obj(j);
    out = print_owned(r);
    cJSON_Delete(r);
    if (!out) bbf_err(err, BBF_E_INTERNAL, "media", "serialise transcript_ref");
    return out;
}
char *bb_ma_transcript_load_ex(struct bbf_store *s, const struct bbf_scope *sc, const bb_ma_job *j, char out_sha[65], bbf_error *err) {
    bb_ma_store_ctx c;
    bb_ma_tref_result res;
    char *ref, w[256] = "";
    int rc, k, words = 0, segments = 0;
    if (out_sha) out_sha[0] = 0;
    if (!s || !sc || !j) { bbf_err(err, BBF_E_ARG, "media", "load"); return NULL; }
    if (j->ref_v != 1) {
        char *t = legacy_load(s, sc, j, err);
        if (t && out_sha) bb_ma_jcs_sha256_text(t, out_sha, NULL);
        return t;
    }
    if (!(ref = bb_ma_transcript_ref_json(j, err))) return NULL;
    c.s = s; c.sc = sc;
    rc = bb_ma_tref_verify(ref, j->content_id, bb_ma_rev_read_store, bb_ma_set_list_store, &c, 1, &res, err);
    bbf_free(ref);
    if (rc != BBF_OK) { bb_ma_tref_result_free(&res); return NULL; }
    for (k = 0; k < j->nparts; k++) { words += j->part[k].words; segments += j->part[k].segments; }
    /* Media-private consistency with its own record (display counts) and the job's identity (asset, model, language) */
    if (res.parts != j->nparts || res.words != j->transcript_words || res.words != words || res.segments != segments) {
        bbf_err(err, BBF_E_VERIFY, "media", "reassembled transcript: %d parts / %d words / %d segments differ from the record (%d / %d / %d)",
                res.parts, res.words, res.segments, j->nparts, j->transcript_words, segments);
        bb_ma_tref_result_free(&res);
        return NULL;
    }
    if ((rc = bb_ma_transcript_check(res.reassembled, j, w, sizeof w)) != BBF_OK) {
        bbf_err(err, BBF_E_VERIFY, "media", "reassembled transcript is not this job's: %s", w);
        bb_ma_tref_result_free(&res);
        return NULL;
    }
    if (out_sha) bbf_strlcpy(out_sha, res.transcript_sha256, 65);
    return res.reassembled;   /* ownership passes to the caller */
}
char *bb_ma_transcript_load(struct bbf_store *s, const struct bbf_scope *sc, const bb_ma_job *j, bbf_error *err) {
    return bb_ma_transcript_load_ex(s, sc, j, NULL, err);
}
typedef struct { const char *doc_id; int64_t a, b; int words; } gpart;
static int gpart_cmp(const void *x, const void *y) { const gpart *p = x, *q = y; return p->a < q->a ? -1 : p->a > q->a; }
char *bb_ma_transcripts_grouped(struct bbf_store *s, const struct bbf_scope *sc, const char *content_id, bbf_error *err) {
    char *lj = s && sc && content_id ? bbf_entity_list_json(s, sc, "document", 0, err) : NULL, *out;
    cJSON *a = lj ? cJSON_Parse(lj) : NULL, *res = cJSON_CreateArray(), *o;
    bbf_free(lj);
    if (!cJSON_IsArray(a)) { cJSON_Delete(a); cJSON_Delete(res); if (err && !err->code) bbf_err(err, BBF_E_ARG, "media", "grouped"); return NULL; }
    cJSON_ArrayForEach(o, a) {   /* one group per transcript_id, first seen order */
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(o, "data"), *b = cJSON_GetObjectItemCaseSensitive(d, "body"), *g;
        const char *tid = jstr(b, "transcript_id");
        int have = 0;
        if (strcmp(jstr(d, "doc_kind"), "transcript") || strcmp(jstr(d, "content_id"), content_id) || !tid[0]) continue;
        cJSON_ArrayForEach(g, res) if (!strcmp(jstr(g, "transcript_id"), tid)) have = 1;
        if (!have) { cJSON *g2 = cJSON_CreateObject(); cJSON_AddStringToObject(g2, "transcript_id", tid); cJSON_AddItemToArray(res, g2); }
    }
    {
        cJSON *g;
        cJSON_ArrayForEach(g, res) {
            gpart v[BB_MA_MAX_PARTS * 2];
            int n = 0, k, words = 0;
            cJSON *pa;
            cJSON_ArrayForEach(o, a) {
                const cJSON *d = cJSON_GetObjectItemCaseSensitive(o, "data"), *b = cJSON_GetObjectItemCaseSensitive(d, "body");
                const cJSON *r = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(b, "source"), "range_us");
                if (strcmp(jstr(d, "doc_kind"), "transcript") || strcmp(jstr(d, "content_id"), content_id) || strcmp(jstr(b, "transcript_id"), jstr(g, "transcript_id"))) continue;
                if (n >= (int)(sizeof v / sizeof v[0])) break;
                v[n].doc_id = jstr(o, "id");
                v[n].a = cJSON_IsObject(r) ? num(r, "start_us") : 0;
                v[n].b = cJSON_IsObject(r) ? num(r, "end_us") : -1;
                v[n].words = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(b, "words"));
                n++;
            }
            qsort(v, (size_t)n, sizeof v[0], gpart_cmp);
            pa = cJSON_AddArrayToObject(g, "parts");
            for (k = 0; k < n; k++) {
                cJSON *p = cJSON_CreateObject();
                cJSON_AddStringToObject(p, "doc_id", v[k].doc_id);
                cJSON_AddNumberToObject(p, "start_us", (double)v[k].a);
                cJSON_AddNumberToObject(p, "end_us", (double)v[k].b);
                cJSON_AddNumberToObject(p, "words", v[k].words);
                cJSON_AddItemToArray(pa, p);
                words += v[k].words;
            }
            cJSON_AddNumberToObject(g, "words", words);
        }
    }
    out = print_owned(res);
    cJSON_Delete(res);
    cJSON_Delete(a);
    return out;
}
int bb_ma_transcript_export_job(struct bbf_store *s, const struct bbf_scope *sc, const bb_ma_job *j, const char *path, bbf_error *err) {
    char *t;
    int rc;
    if (!path) return bbf_err(err, BBF_E_ARG, "media", "export");
    if (!(t = bb_ma_transcript_load(s, sc, j, err))) return err && err->code ? err->code : BBF_E_VERIFY;
    rc = bbf_write_file_atomic(path, t, strlen(t));
    bbf_free(t);
    return rc == BBF_OK ? BBF_OK : bbf_err(err, rc, "media", "cannot write %s", path);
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
static const char *const ASTATES[BB_MA_ASSET_STATE_COUNT] = { "probing", "ready", "unsupported", "probe_failed", "importing", "import_interrupted",
                                                             "import_cancelled", "import_failed" };
int bb_ma_asset_is_import(int st) { return st >= BB_MA_ASSET_IMPORTING && st <= BB_MA_ASSET_IMPORT_FAILED; }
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
    cJSON_AddStringToObject(o, "state", a->state >= 0 && a->state < BB_MA_ASSET_STATE_COUNT ? ASTATES[a->state] : "probe_failed");
    cJSON_AddNumberToObject(o, "audio_stream", a->audio_stream);
    cJSON_AddNumberToObject(o, "duration_us", (double)a->duration_us);
    cJSON_AddNumberToObject(o, "size", (double)a->size);
    cJSON_AddBoolToObject(o, "has_video", a->has_video);
    cJSON_AddNumberToObject(o, "probe_rc", a->probe_rc);
    cJSON_AddNumberToObject(o, "imported_ms", (double)a->imported_ms);
    if (a->dup_of[0]) cJSON_AddStringToObject(o, "dup_of", a->dup_of);
    if (a->vcodec[0] || a->a_rate) {   /* I02 probe facts */
        cJSON *f = cJSON_AddObjectToObject(o, "facts");
        cJSON_AddStringToObject(f, "vcodec", a->vcodec);
        cJSON_AddStringToObject(f, "afmt", a->afmt);
        cJSON_AddNumberToObject(f, "width", a->width); cJSON_AddNumberToObject(f, "height", a->height);
        cJSON_AddNumberToObject(f, "disp_w", a->disp_w); cJSON_AddNumberToObject(f, "disp_h", a->disp_h);
        cJSON_AddNumberToObject(f, "rotation", a->rotation);
        cJSON_AddNumberToObject(f, "fps_num", a->fps_num); cJSON_AddNumberToObject(f, "fps_den", a->fps_den); cJSON_AddBoolToObject(f, "vfr", a->vfr);
        cJSON_AddNumberToObject(f, "tb_num", a->tb_num); cJSON_AddNumberToObject(f, "tb_den", a->tb_den);
        cJSON_AddNumberToObject(f, "a_rate", a->a_rate); cJSON_AddNumberToObject(f, "a_ch", a->a_ch);
        cJSON_AddNumberToObject(f, "start_us", (double)a->start_us); cJSON_AddNumberToObject(f, "frame_count", (double)a->frame_count);
    }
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
    for (i = 0; i < BB_MA_ASSET_STATE_COUNT; i++) if (!strcmp(jstr(o, "state"), ASTATES[i])) a->state = i;
    a->audio_stream = (int)jnum(o, "audio_stream");
    a->duration_us = jnum(o, "duration_us");
    a->size = jnum(o, "size");
    a->has_video = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "has_video"));
    a->probe_rc = (int)jnum(o, "probe_rc");
    a->imported_ms = jnum(o, "imported_ms");
    cpy(a->dup_of, sizeof a->dup_of, jstr(o, "dup_of"));
    a->start_us = a->frame_count = -1;
    {
        const cJSON *f = cJSON_GetObjectItemCaseSensitive(o, "facts");
        if (cJSON_IsObject(f)) {
            cpy(a->vcodec, sizeof a->vcodec, jstr(f, "vcodec")); cpy(a->afmt, sizeof a->afmt, jstr(f, "afmt"));
            a->width = (int)jnum(f, "width"); a->height = (int)jnum(f, "height"); a->disp_w = (int)jnum(f, "disp_w"); a->disp_h = (int)jnum(f, "disp_h");
            a->rotation = (int)jnum(f, "rotation"); a->fps_num = (int)jnum(f, "fps_num"); a->fps_den = (int)jnum(f, "fps_den");
            a->vfr = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(f, "vfr")); a->tb_num = (int)jnum(f, "tb_num"); a->tb_den = (int)jnum(f, "tb_den");
            a->a_rate = (int)jnum(f, "a_rate"); a->a_ch = (int)jnum(f, "a_ch"); a->start_us = jnum(f, "start_us"); a->frame_count = jnum(f, "frame_count");
        }
    }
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
int bb_ma_asset_remove_record(struct bbf_store *s, const char *id, bbf_error *err) {
    char key[80], *iv, *v;
    cJSON *idx, *x, *keep;
    int rc;
    if (!s || !id || !bbf_uuid_is_canonical(id)) return bbf_err(err, BBF_E_ARG, "media", "asset id");
    iv = bbf_ws_setting_get(s, AIDX_KEY, "[]");
    idx = iv ? cJSON_Parse(iv) : NULL;
    bbf_free(iv);
    keep = cJSON_CreateArray();
    if (cJSON_IsArray(idx)) cJSON_ArrayForEach(x, idx) if (cJSON_IsString(x) && strcmp(x->valuestring, id)) cJSON_AddItemToArray(keep, cJSON_CreateString(x->valuestring));
    cJSON_Delete(idx);
    v = print_owned(keep);
    cJSON_Delete(keep);
    rc = v ? bbf_ws_setting_set(s, AIDX_KEY, v, err) : bbf_err(err, BBF_E_INTERNAL, "media", "serialise index");   /* index first: */
    bbf_free(v);                                                                                                       /* never a dangling entry */
    if (rc != BBF_OK) return rc;
    arec_key(id, key, sizeof key);
    return bbf_ws_setting_set(s, key, "", err);
}
int bb_ma_asset_dismiss(struct bbf_store *s, const char *id, bbf_error *err) {
    bb_ma_asset a;
    int rc = bb_ma_asset_get(s, id, &a, err);
    if (rc != BBF_OK) return rc;
    if (!bb_ma_asset_is_import(a.state) || a.state == BB_MA_ASSET_IMPORTING) return bbf_err(err, BBF_E_STATE, "media", "record %s is not a finished import", id);
    return bb_ma_asset_remove_record(s, id, err);
}
int bb_ma_assets_recover(struct bbf_store *s, bbf_error *err) {
    static bb_ma_asset list[BB_MA_MAX_ASSETS];
    int n = bb_ma_assets_list(s, list, BB_MA_MAX_ASSETS, err), i, changed = 0;
    if (n < 0) return n;
    if (n > BB_MA_MAX_ASSETS) n = BB_MA_MAX_ASSETS;
    for (i = 0; i < n; i++) if (list[i].state == BB_MA_ASSET_IMPORTING) {
        list[i].state = BB_MA_ASSET_IMPORT_INTERRUPTED;
        if (bb_ma_asset_put(s, &list[i], err) == BBF_OK) changed++;
    }
    return changed;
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
    a->start_us = a->frame_count = -1;
    {   /* I02: the facts MEDIA-02 shows, exactly as probed */
        const cJSON *v0 = cJSON_IsArray(vi) ? cJSON_GetArrayItem(vi, 0) : NULL, *fr, *tb, *st, *fmt;
        if (v0) {
            cpy(a->vcodec, sizeof a->vcodec, jstr(v0, "codec"));
            a->width = (int)jnum(v0, "width"); a->height = (int)jnum(v0, "height");
            a->disp_w = (int)jnum(v0, "display_width"); a->disp_h = (int)jnum(v0, "display_height");
            a->rotation = (int)jnum(v0, "rotation");
            fr = cJSON_GetObjectItemCaseSensitive(v0, "frame_rate");
            if (cJSON_IsObject(fr)) { a->fps_num = (int)jnum(fr, "num"); a->fps_den = (int)jnum(fr, "den"); }
            a->vfr = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(v0, "vfr"));
            tb = cJSON_GetObjectItemCaseSensitive(v0, "timebase");
            if (cJSON_IsObject(tb)) { a->tb_num = (int)jnum(tb, "num"); a->tb_den = (int)jnum(tb, "den"); }
            if (cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(v0, "frame_count"))) a->frame_count = jnum(v0, "frame_count");
            st = cJSON_GetObjectItemCaseSensitive(v0, "start");
            tb = cJSON_GetObjectItemCaseSensitive(st, "timebase");
            if (cJSON_IsObject(st) && cJSON_IsObject(tb) && jnum(tb, "den") > 0) a->start_us = jnum(st, "pts") * 1000000LL * jnum(tb, "num") / jnum(tb, "den");
        }
        if (a0) {
            fmt = cJSON_GetObjectItemCaseSensitive(a0, "format");
            a->a_rate = (int)jnum(fmt, "sample_rate"); a->a_ch = (int)jnum(fmt, "channels");
            cpy(a->afmt, sizeof a->afmt, jstr(fmt, "layout"));
            st = cJSON_GetObjectItemCaseSensitive(a0, "start");
            tb = cJSON_GetObjectItemCaseSensitive(st, "timebase");
            if (cJSON_IsObject(st) && cJSON_IsObject(tb) && jnum(tb, "den") > 0) a->start_us = jnum(st, "pts") * 1000000LL * jnum(tb, "num") / jnum(tb, "den");
        }
    }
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
