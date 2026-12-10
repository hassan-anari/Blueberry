/* PH06-MA-I01 model tests on the REAL storage (SQLite workspace database, real entity/asset/settings contracts).
 * Package-manager inputs here are bbf_pkg_list_json-shaped documents (labelled: synthetic registry rows); the real
 * package manager with the exact issued package bytes is exercised by ma_func on Windows CI.
 *   M01 dependency gate: exact / missing / other version / other bytes / pending / inactive / unknown
 *   M02 models: exact pin rows, language support, no substitute for a missing pin
 *   M03 job record round trip (every field), malformed records refused
 *   M04 restart recovery: queued/running/cancel_requested -> interrupted, terminal records untouched, idempotent
 *   M05 explicit retry: new record (retry_of, attempt+1), old unchanged, never for succeeded/running
 *   M06 transcript identity: absolute times, null confidence kept, asset digest / ids / model pin refused on mismatch
 *   M07 transcript store + producer-side handoff: byte-preserved word ids/timings/confidence, re-transcription makes a
 *       NEW document and leaves the existing one (rev, sha256) unchanged
 *   M08 refusal presentation: distinct state per refusal, every key present in EN and FA */
#include "bb_media.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_platform.h"
#include "bbf_check.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef MA_SOURCE_DIR
#define MA_SOURCE_DIR "."
#endif

static char *slurp(const char *p) {   /* UTF-8 path on every platform (Persian names): bbf_read_file, never narrow fopen */
    char *d = NULL, *b;
    size_t n = 0;
    if (bbf_read_file(p, &d, &n) != BBF_OK || !d) { bbf_free(d); return NULL; }
    b = (char *)malloc(n + 1);
    if (b) { memcpy(b, d, n); b[n] = 0; }
    bbf_free(d);
    return b;
}

#define ROW "{\"id\":\"%s\",\"version\":\"%s\",\"manifest_sha256\":\"%s\",\"state\":\"%s\",\"active\":%s,\"disk_bytes\":%d}"
static void row(char *b, size_t cap, const char *id, const char *v, const char *sha, const char *st, int active) {
    size_t n = strlen(b);
    snprintf(b + n, cap - n, "%s", n > 13 ? "," : "");
    n = strlen(b);
    snprintf(b + n, cap - n, ROW, id, v, sha, st, active ? "true" : "false", 1234);
}

static void m01(void) {
    char l[4096];
    bb_ma_dep d[BB_MA_DEP_COUNT];
    const bb_ma_pin *rt = bb_ma_dep_pin(BB_MA_DEP_RUNTIME), *md = bb_ma_dep_pin(BB_MA_DEP_MEDIA), *as = bb_ma_dep_pin(BB_MA_DEP_ASR);
    CHECK(!strcmp(rt->version, "8.1.4-bb.4") && !strcmp(md->version, "1.1.1") && !strcmp(as->version, "1.1.0"));
    CHECK(!strcmp(as->manifest_sha256, "6459b72e6aa3d62d704e4f63a85821885382115bc96b131fd6f9931559a7020e"));
    /* unknown: no package manager */
    CHECK_EQ_INT(bb_ma_deps_eval(NULL, d), 3);
    CHECK_EQ_INT(d[0].state, BB_MA_DEP_UNKNOWN);
    /* all exact */
    snprintf(l, sizeof l, "{\"packages\":[");
    row(l, sizeof l, rt->package_id, rt->version, rt->manifest_sha256, "installed", 1);
    row(l, sizeof l, md->package_id, md->version, md->manifest_sha256, "installed", 1);
    row(l, sizeof l, as->package_id, as->version, as->manifest_sha256, "installed", 1);
    strcat(l, "]}");
    CHECK_EQ_INT(bb_ma_deps_eval(l, d), 0);
    /* missing asr, runtime other version (accepted 8.1.4-bb.3 is NOT a substitute), media same version other bytes */
    snprintf(l, sizeof l, "{\"packages\":[");
    row(l, sizeof l, rt->package_id, "8.1.4-bb.3", "50bfd312c838aa065e5a92f89cded890ec8ed537bdee50097918339fb328c910", "installed", 1);
    row(l, sizeof l, md->package_id, md->version, "77be30a300000000000000000000000000000000000000000000000000000000", "installed", 1);
    strcat(l, "]}");
    CHECK_EQ_INT(bb_ma_deps_eval(l, d), 3);
    CHECK_EQ_INT(d[BB_MA_DEP_RUNTIME].state, BB_MA_DEP_INCOMPATIBLE);
    CHECK(!strcmp(d[BB_MA_DEP_RUNTIME].found_version, "8.1.4-bb.3"));
    CHECK_EQ_INT(d[BB_MA_DEP_MEDIA].state, BB_MA_DEP_INCOMPATIBLE);
    CHECK_EQ_INT(d[BB_MA_DEP_ASR].state, BB_MA_DEP_MISSING);
    /* pending verification, inactive exact version beside an active other version */
    snprintf(l, sizeof l, "{\"packages\":[");
    row(l, sizeof l, rt->package_id, rt->version, rt->manifest_sha256, "verification_pending", 0);
    row(l, sizeof l, md->package_id, "1.0.2", "b0ca5d28a33ead63efd5c4cb690c64a555e0043bed8b05c46c750a6ae7d7d8d7", "installed", 1);
    row(l, sizeof l, md->package_id, md->version, md->manifest_sha256, "installed", 0);
    row(l, sizeof l, as->package_id, as->version, as->manifest_sha256, "installed", 1);
    strcat(l, "]}");
    CHECK_EQ_INT(bb_ma_deps_eval(l, d), 2);
    CHECK_EQ_INT(d[BB_MA_DEP_RUNTIME].state, BB_MA_DEP_UNVERIFIED);
    CHECK_EQ_INT(d[BB_MA_DEP_MEDIA].state, BB_MA_DEP_INACTIVE);
    CHECK(!strcmp(d[BB_MA_DEP_MEDIA].found_version, "1.1.1"));
    CHECK_EQ_INT(d[BB_MA_DEP_ASR].state, BB_MA_DEP_OK);
    CHECK(strcmp(bb_ma_dep_state_key(BB_MA_DEP_MISSING), bb_ma_dep_state_key(BB_MA_DEP_UNVERIFIED)) &&
          strcmp(bb_ma_dep_state_key(BB_MA_DEP_UNVERIFIED), bb_ma_dep_state_key(BB_MA_DEP_INCOMPATIBLE)));
}

static void m02(void) {
    const bb_ma_model_decl *md;
    int n = bb_ma_model_decls(&md), k;
    bb_ma_model m[BB_MA_MAX_MODELS];
    char l[2048];
    CHECK_EQ_INT(n, 3);
    snprintf(l, sizeof l, "{\"packages\":[");
    row(l, sizeof l, md[0].pin.package_id, md[0].pin.version, md[0].pin.manifest_sha256, "installed", 1);
    /* the superseded v1.6 identity (QA #50/#56 era bytes): never usable under the issued pin */
    row(l, sizeof l, md[1].pin.package_id, md[1].pin.version, "699fdc7a25bc702cba5f5da56c69956b0e7a2fbc837fe06da952d8c332adb44f", "installed", 1);
    strcat(l, "]}");
    k = bb_ma_models_eval(l, m, BB_MA_MAX_MODELS);
    CHECK_EQ_INT(k, 3);
    CHECK_EQ_INT(m[0].state, BB_MA_DEP_OK);
    CHECK(m[0].disk_bytes == 1234);
    CHECK_EQ_INT(m[1].state, BB_MA_DEP_INCOMPATIBLE);
    CHECK_EQ_INT(m[2].state, BB_MA_DEP_MISSING);
    CHECK(m[2].download_bytes < 0);          /* unknown until the package manager plans it: never invented */
    bb_ma_models_plan(NULL, m, k);
    CHECK(m[2].download_bytes < 0);
    CHECK(bb_ma_model_supports(&md[2], "en") && bb_ma_model_supports(&md[2], "fa") && !bb_ma_model_supports(&md[0], "en"));
    CHECK(!bb_ma_model_supports(&md[0], "") && !bb_ma_model_supports(&md[0], "f"));
}

static void fill_job(bb_ma_job *j, const char *ws, const char *brand, const char *cid, const char *aid, const char *sha) {
    const bb_ma_model_decl *md;
    memset(j, 0, sizeof *j);
    bb_ma_model_decls(&md);
    snprintf(j->workspace_id, sizeof j->workspace_id, "%s", ws);
    snprintf(j->brand_id, sizeof j->brand_id, "%s", brand);
    snprintf(j->content_id, sizeof j->content_id, "%s", cid);
    snprintf(j->asset_id, sizeof j->asset_id, "%s", aid);
    snprintf(j->asset_sha256, sizeof j->asset_sha256, "%s", sha);
    snprintf(j->asset_name, sizeof j->asset_name, "%s", "\xd9\x85\xd8\xb5\xd8\xa7\xd8\xad\xd8\xa8\xd9\x87 interview 2026 (\xdb\xb1).wav");
    snprintf(j->language, sizeof j->language, "fa");
    j->model = md[0].pin;
    j->runtime = *bb_ma_dep_pin(0); j->media = *bb_ma_dep_pin(1); j->asr = *bb_ma_dep_pin(2);
}

static void m03(void) {
    bb_ma_job a, b;
    char *s;
    fill_job(&a, "11111111-1111-4111-8111-111111111111", "22222222-2222-4222-8222-222222222222", "33333333-3333-4333-8333-333333333333",
             "44444444-4444-4444-8444-444444444444", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK_EQ_INT(bb_ma_job_init(&a, NULL), BBF_OK);
    CHECK(bbf_uuid_is_canonical(a.job_id) && bbf_uuid_is_canonical(a.transcript_id) && a.attempt == 1 && a.state == BB_MA_JOB_QUEUED);
    snprintf(a.stage, sizeof a.stage, "decode");
    s = bb_ma_job_to_json(&a);
    CHECK(s != NULL);
    CHECK_EQ_INT(bb_ma_job_from_json(s, &b), BBF_OK);
    CHECK(!strcmp(a.job_id, b.job_id) && !strcmp(a.asset_name, b.asset_name) && !strcmp(a.model.manifest_sha256, b.model.manifest_sha256) &&
          !strcmp(a.runtime.version, b.runtime.version) && !strcmp(b.stage, "decode") && b.created_ms == a.created_ms && b.retry_of[0] == 0);
    bbf_free(s);
    CHECK_EQ_INT(bb_ma_job_from_json("{\"v\":2}", &b), BBF_E_FORMAT);
    CHECK_EQ_INT(bb_ma_job_from_json("not json", &b), BBF_E_FORMAT);
    {   /* a record without the model manifest digest is refused (no pin can be inferred) */
        a.model.manifest_sha256[0] = 0;
        s = bb_ma_job_to_json(&a);
        CHECK_EQ_INT(bb_ma_job_from_json(s, &b), BBF_E_FORMAT);
        bbf_free(s);
    }
    {
        int i;
        for (i = 0; i < BB_MA_JOB_STATE_COUNT; i++) CHECK_EQ_INT(bb_ma_job_state_parse(bb_ma_job_state_name(i)), i);
        CHECK_EQ_INT(bb_ma_job_state_parse("done"), -1);
    }
}

typedef struct env { char root[1024], user[1100], backups[1100], temp[1100], ws[37], brand[37], cid[37], aid[37], sha[65], media_path[1200]; bbf_store_config cfg; bbf_store *s; bbf_scope sc; } env;

static int env_open(env *v) {
    bbf_error e;
    int64_t rev;
    char *aj;
    cJSON *a;
    memset(&e, 0, sizeof e);
    snprintf(v->root, sizeof v->root, "ma core \xd9\x85\xd8\xaf\xdb\x8c\xd8\xa7");
    bbf_rmtree(v->root);
    snprintf(v->user, sizeof v->user, "%s/user", v->root);
    snprintf(v->backups, sizeof v->backups, "%s/backups", v->root);
    bbf_mkdirs(v->user);
    snprintf(v->temp, sizeof v->temp, "%s/temp", v->root);
    bbf_mkdirs(v->backups);
    bbf_mkdirs(v->temp);
    BBF_STRUCT_INIT_HEADER(v->cfg, bbf_store_config, 1);
    v->cfg.user_root = v->user;
    v->cfg.backups_root = v->backups;
    v->cfg.temp_root = v->temp;
    if (bbf_store_create_workspace(&v->cfg, "Media \xd8\xb1\xd8\xb3\xd8\xa7\xd9\x86\xd9\x87", v->ws, &e)) { printf("create: %s\n", e.message); return 0; }
    if (!(v->s = bbf_store_open(&v->cfg, v->ws, &e))) { printf("open: %s\n", e.message); return 0; }
    if (bbf_brand_create(v->s, "\xd8\xa8\xd8\xb1\xd9\x86\xd8\xaf", "fa", v->brand, &e) || bbf_scope_for(v->s, v->brand, &v->sc, &e)) return 0;
    if (bbf_content_create(v->s, &v->sc, "\xd9\x85\xd8\xb5\xd8\xa7\xd8\xad\xd8\xa8\xd9\x87 interview", v->cid, &rev, &e)) { printf("content: %s\n", e.message); return 0; }
    snprintf(v->media_path, sizeof v->media_path, "%s/\xd9\x85\xd8\xb5\xd8\xa7\xd8\xad\xd8\xa8\xd9\x87 interview.wav", v->root);
    if (bbf_write_file_atomic(v->media_path, "RIFF....WAVE", 12) != BBF_OK) return 0;
    if (bbf_asset_register(v->s, &v->sc, v->cid, "audio", v->media_path, v->aid, &e)) { printf("asset: %s\n", e.message); return 0; }
    aj = bbf_asset_get_json(v->s, &v->sc, v->aid, &e);
    a = aj ? cJSON_Parse(aj) : NULL;
    snprintf(v->sha, sizeof v->sha, "%s", a ? cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(a, "sha256")) : "");
    cJSON_Delete(a);
    bbf_free(aj);
    return strlen(v->sha) == 64;
}

static void m04_m05(env *v) {
    bb_ma_job q, r, c, ok, f, list[16], nj;
    bbf_error e;
    int n, i, changed;
    memset(&e, 0, sizeof e);
    fill_job(&q, v->ws, v->brand, v->cid, v->aid, v->sha); bb_ma_job_init(&q, NULL);
    fill_job(&r, v->ws, v->brand, v->cid, v->aid, v->sha); bb_ma_job_init(&r, NULL); r.state = BB_MA_JOB_RUNNING; snprintf(r.stage, sizeof r.stage, "transcribe");
    fill_job(&c, v->ws, v->brand, v->cid, v->aid, v->sha); bb_ma_job_init(&c, NULL); c.state = BB_MA_JOB_CANCEL_REQUESTED;
    fill_job(&ok, v->ws, v->brand, v->cid, v->aid, v->sha); bb_ma_job_init(&ok, NULL); ok.state = BB_MA_JOB_SUCCEEDED; snprintf(ok.result, sizeof ok.result, "BBF_OK");
    fill_job(&f, v->ws, v->brand, v->cid, v->aid, v->sha); bb_ma_job_init(&f, NULL); f.state = BB_MA_JOB_FAILED; snprintf(f.result, sizeof f.result, "BBF_E_VERIFY");
    CHECK_EQ_INT(bb_ma_job_put(v->s, &q, &e), BBF_OK);
    CHECK_EQ_INT(bb_ma_job_put(v->s, &r, &e), BBF_OK);
    CHECK_EQ_INT(bb_ma_job_put(v->s, &c, &e), BBF_OK);
    CHECK_EQ_INT(bb_ma_job_put(v->s, &ok, &e), BBF_OK);
    CHECK_EQ_INT(bb_ma_job_put(v->s, &f, &e), BBF_OK);
    CHECK_EQ_INT(bb_ma_job_put(v->s, &f, &e), BBF_OK);   /* rewrite: no duplicate index entry */
    CHECK_EQ_INT(bb_ma_jobs_list(v->s, list, 16, &e), 5);
    CHECK(!strcmp(list[0].job_id, f.job_id));              /* newest first */
    /* "restart": close and reopen the real database, then recover */
    bbf_store_close(v->s);
    v->s = bbf_store_open(&v->cfg, v->ws, &e);
    CHECK(v->s != NULL);
    changed = bb_ma_jobs_recover(v->s, &e);
    CHECK_EQ_INT(changed, 3);
    CHECK_EQ_INT(bb_ma_jobs_recover(v->s, &e), 0);          /* idempotent */
    n = bb_ma_jobs_list(v->s, list, 16, &e);
    CHECK_EQ_INT(n, 5);                                     /* nothing resubmitted, nothing added */
    for (i = 0; i < n; i++) {
        if (!strcmp(list[i].job_id, ok.job_id)) CHECK(list[i].state == BB_MA_JOB_SUCCEEDED && !strcmp(list[i].result, "BBF_OK"));
        else if (!strcmp(list[i].job_id, f.job_id)) CHECK(list[i].state == BB_MA_JOB_FAILED && !strcmp(list[i].result, "BBF_E_VERIFY"));
        else CHECK(list[i].state == BB_MA_JOB_INTERRUPTED && !strcmp(list[i].result, "BBF_E_INTERRUPTED") && list[i].finished_ms > 0);
        if (!strcmp(list[i].job_id, r.job_id)) CHECK(!strcmp(list[i].stage, "transcribe"));   /* where it was interrupted */
    }
    /* M05 explicit retry */
    CHECK_EQ_INT(bb_ma_job_retry(v->s, ok.job_id, &nj, &e), BBF_E_STATE);
    CHECK_EQ_INT(bb_ma_job_retry(v->s, r.job_id, &nj, &e), BBF_OK);
    CHECK(!strcmp(nj.retry_of, r.job_id) && nj.attempt == 2 && nj.state == BB_MA_JOB_QUEUED && strcmp(nj.job_id, r.job_id) &&
          strcmp(nj.transcript_id, r.transcript_id) && !strcmp(nj.model.manifest_sha256, r.model.manifest_sha256) && nj.stage[0] == 0);
    {
        bb_ma_job old;
        CHECK_EQ_INT(bb_ma_job_get(v->s, r.job_id, &old, &e), BBF_OK);
        CHECK(old.state == BB_MA_JOB_INTERRUPTED);           /* the old record is history, unchanged */
    }
    CHECK_EQ_INT(bb_ma_jobs_list(v->s, list, 16, &e), 6);
    CHECK_EQ_INT(bb_ma_job_retry(v->s, f.job_id, &nj, &e), BBF_OK);
    CHECK_EQ_INT(bb_ma_job_retry(v->s, "00000000-0000-4000-8000-000000000000", &nj, &e), BBF_E_NOT_FOUND);
}

static char *transcript_for(const bb_ma_job *j, const char *sha) {
    char *b = (char *)malloc(8192);
    snprintf(b, 8192,
             "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"%s\",\"content_id\":\"%s\",\"source\":{\"asset_id\":\"%s\","
             "\"asset_sha256\":\"%s\",\"audio_stream\":1,\"range_us\":null},\"language\":\"fa\",\"direction\":\"rtl\",\"engine\":{\"id\":\"sherpa-onnx\","
             "\"version\":\"1.12.0\",\"package_id\":\"%s\",\"package_version\":\"%s\",\"word_timing\":\"native\"},\"low_confidence_threshold\":0.5,"
             "\"segments\":[{\"id\":\"s000001\",\"start_us\":12345000,\"end_us\":13900000,\"text\":\"\xd8\xb3\xd9\x84\xd8\xa7\xd9\x85 Blueberry 2026\",\"confidence\":null}],"
             "\"words\":[{\"id\":\"w000001\",\"text\":\"\xd8\xb3\xd9\x84\xd8\xa7\xd9\x85\",\"start_us\":12345000,\"end_us\":12700000,\"confidence\":null,\"segment_id\":\"s000001\"},"
             "{\"id\":\"w000002\",\"text\":\"Blueberry\",\"start_us\":12760000,\"end_us\":13300000,\"confidence\":0.875,\"segment_id\":\"s000001\"},"
             "{\"id\":\"w000003\",\"text\":\"2026\",\"start_us\":13350000,\"end_us\":13900000,\"confidence\":null,\"segment_id\":\"s000001\"}],"
             "\"created_at\":\"2026-12-10T18:00:00Z\"}",
             j->transcript_id, j->content_id, j->asset_id, sha, j->model.package_id, j->model.version);
    return b;
}

static void m06_m07(env *v) {
    bb_ma_job j, j2;
    bbf_error e;
    char w[256], *t, *bad, path[1300], *exp, *before, *after;
    cJSON *x, *words;
    memset(&e, 0, sizeof e);
    fill_job(&j, v->ws, v->brand, v->cid, v->aid, v->sha);
    bb_ma_job_init(&j, NULL);
    t = transcript_for(&j, v->sha);
    CHECK_EQ_INT(bb_ma_transcript_check(t, &j, w, sizeof w), BBF_OK);
    bad = transcript_for(&j, "0000000000000000000000000000000000000000000000000000000000000000");
    CHECK_EQ_INT(bb_ma_transcript_check(bad, &j, w, sizeof w), BBF_E_VERIFY);   /* other asset bytes */
    free(bad);
    j2 = j; snprintf(j2.model.version, sizeof j2.model.version, "1.6.0");
    CHECK_EQ_INT(bb_ma_transcript_check(t, &j2, w, sizeof w), BBF_E_VERIFY);   /* not the pinned model */
    {
        char *s = bbf_strdup(t), *p = strstr(s, "12760000");
        memcpy(p, "11760000", 8);                                                 /* out of order */
        CHECK_EQ_INT(bb_ma_transcript_check(s, &j, w, sizeof w), BBF_E_FORMAT);
        bbf_free(s);
    }
    j.state = BB_MA_JOB_SUCCEEDED;
    CHECK_EQ_INT(bb_ma_transcript_store(v->s, &v->sc, &j, t, &e), BBF_OK);
    CHECK(bbf_uuid_is_canonical(j.transcript_doc_id));
    CHECK_EQ_INT(bb_ma_transcript_store(v->s, &v->sc, &j, t, &e), BBF_E_STATE);   /* one document per job */
    CHECK_EQ_INT(bb_ma_job_put(v->s, &j, &e), BBF_OK);
    snprintf(path, sizeof path, "%s/handoff \xd9\x85\xd8\xaa\xd9\x86.transcript.json", v->root);
    CHECK_EQ_INT(bb_ma_transcript_export(v->s, &v->sc, j.transcript_doc_id, path, &e), BBF_OK);
    exp = slurp(path);
    x = exp ? cJSON_Parse(exp) : NULL;
    words = cJSON_GetObjectItemCaseSensitive(x, "words");
    CHECK(cJSON_GetArraySize(words) == 3);
    CHECK(cJSON_GetArraySize(words) == 3 && !strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(words, 0), "id")), "w000001"));
    CHECK(cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(words, 0), "confidence")));   /* never invented */
    if (cJSON_GetArraySize(words) == 3) {
        CHECK(cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(words, 1), "confidence")->valuedouble == 0.875);
        CHECK((long long)cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(words, 0), "start_us")->valuedouble == 12345000LL);   /* absolute */
        CHECK(!strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(x, "source"), "asset_sha256")), v->sha));
    }
    CHECK(bb_ma_transcript_check(exp, &j, w, sizeof w) == BBF_OK);             /* the handoff is itself a valid job transcript */
    cJSON_Delete(x);
    free(exp);
    /* provenance: every pin with its manifest digest, the job id and the asset digest */
    {
        char *p = bb_ma_provenance_json(&j);
        CHECK(p && strstr(p, j.job_id) && strstr(p, v->sha) && strstr(p, "9d9eb3eef6bc64d22f837c86892b0b533f24563734ba0908f5badf251eac816f") &&
              strstr(p, j.model.manifest_sha256) && strstr(p, j.transcript_doc_id));
        bbf_free(p);
    }
    /* re-transcription: a retry stores a NEW document; the first one is byte-for-byte unchanged (rev 1, same sha) */
    before = bbf_entity_get_json(v->s, &v->sc, "document", j.transcript_doc_id, &e);
    {
        bb_ma_job k;
        char *t2;
        j.state = BB_MA_JOB_FAILED;   /* (state only for the retry rule) */
        bb_ma_job_put(v->s, &j, &e);
        CHECK_EQ_INT(bb_ma_job_retry(v->s, j.job_id, &k, &e), BBF_OK);
        t2 = transcript_for(&k, v->sha);
        CHECK_EQ_INT(bb_ma_transcript_store(v->s, &v->sc, &k, t2, &e), BBF_OK);
        CHECK(strcmp(k.transcript_doc_id, j.transcript_doc_id));
        free(t2);
    }
    after = bbf_entity_get_json(v->s, &v->sc, "document", j.transcript_doc_id, &e);
    CHECK(before && after && !strcmp(before, after));
    bbf_free(before);
    bbf_free(after);
    free(t);
}

static void m08(void) {
    char p[1200];
    char *en, *fa;
    cJSON *je, *jf;
    int r, k, i;
    const char *seen[BB_MA_R_COUNT];
    snprintf(p, sizeof p, "%s/assets/i18n/en.json", MA_SOURCE_DIR);
    en = slurp(p);
    snprintf(p, sizeof p, "%s/assets/i18n/fa.json", MA_SOURCE_DIR);
    fa = slurp(p);
    je = en ? cJSON_Parse(en) : NULL;
    jf = fa ? cJSON_Parse(fa) : NULL;
    CHECK(je && jf);
    CHECK_EQ_INT(bb_ma_refusal_of(BBF_E_BUSY, BB_MA_JOB_FAILED), BB_MA_R_BUSY);
    CHECK_EQ_INT(bb_ma_refusal_of(BBF_E_NOT_FOUND, BB_MA_JOB_FAILED), BB_MA_R_NOT_FOUND);
    CHECK_EQ_INT(bb_ma_refusal_of(BBF_E_VERIFY, BB_MA_JOB_FAILED), BB_MA_R_VERIFY);
    CHECK_EQ_INT(bb_ma_refusal_of(BBF_CANCELLED, BB_MA_JOB_CANCELLED), BB_MA_R_CANCELLED);
    CHECK_EQ_INT(bb_ma_refusal_of(BBF_OK, BB_MA_JOB_INTERRUPTED), BB_MA_R_INTERRUPTED);
    CHECK_EQ_INT(bb_ma_refusal_of(BBF_E_FORMAT, BB_MA_JOB_FAILED), BB_MA_R_UNSUPPORTED_MEDIA);
    CHECK_EQ_INT(bb_ma_refusal_of(BBF_E_UNAVAILABLE, BB_MA_JOB_FAILED), BB_MA_R_MISSING_DEPS);
    for (r = 1; r < BB_MA_R_COUNT; r++) {
        const char *keys[3];
        keys[0] = bb_ma_refusal_title_key(r); keys[1] = bb_ma_refusal_body_key(r); keys[2] = bb_ma_refusal_action_key(r);
        for (k = 0; k < 3; k++) {
            const char *ve = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(je, keys[k]));
            const char *vf = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(jf, keys[k]));
            if (!ve || !vf || !ve[0] || !vf[0] || !strcmp(ve, vf)) printf("missing/untranslated %s\n", keys[k]);
            CHECK(ve && vf && ve[0] && vf[0] && strcmp(ve, vf));
        }
        seen[r] = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(je, bb_ma_refusal_title_key(r)));
        for (i = 1; i < r; i++) CHECK(seen[i] && seen[r] && strcmp(seen[i], seen[r]));   /* no generic error state */
    }
    for (r = BB_MA_DEP_OK; r <= BB_MA_DEP_UNKNOWN; r++) {
        CHECK(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(je, bb_ma_dep_state_key(r))) &&
              cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(jf, bb_ma_dep_state_key(r))));
    }
    cJSON_Delete(je); cJSON_Delete(jf);
    free(en); free(fa);
}

int main(void) {
    static env v;
    setvbuf(stdout, NULL, _IONBF, 0);   /* a crash still shows the last stage */
    bbf_platform_init(NULL);
    memset(&v, 0, sizeof v);
    printf("stage M01\n"); m01();
    printf("stage M02\n"); m02();
    printf("stage M03\n"); m03();
    printf("stage env\n"); CHECK(env_open(&v));
    if (v.s) {
        printf("stage M04/M05\n"); m04_m05(&v);
        printf("stage M06/M07\n"); m06_m07(&v);
        bbf_store_close(v.s);
    }
    printf("stage M08\n"); m08();
    return CHECK_DONE("ma_core_test");
}
