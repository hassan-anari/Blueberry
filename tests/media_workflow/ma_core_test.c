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
 *   M08 refusal presentation: distinct state per refusal, every key present in EN and FA
 *   M09 (I02 F2, I03) long transcripts as range parts: every part within entity.snapshot_max_bytes, contiguous, written in
 *       ONE transaction with the record; the record's transcript_ref (sha256-jcs-rfc8785, rev 1, revision + body digests)
 *       validates against the shared schema and verifies R0a..R14; reassembly equals the engine output (range_us per
 *       TRANSCRIPT_REF.md 4); an update by someone else never changes the exact rev 1 the ref names; single document
 *   M10 (I03) a storage fault mid-set leaves nothing; records written before I03 (cJSON digests, parts_set_sha256) are
 *       read exactly as written and never converted or cleaned up (TRANSCRIPT_REF.md 8) */
#include "bb_media.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_platform.h"
#include "bbf_check.h"
#include "cJSON.h"
#include "bbf_jschema.h"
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

/* the shared schema (contracts/v1/schemas/native/subtitle_project.v1.json, embedded unchanged in bbf_core) */
static int ref_schema_ok(const char *ref) {
    bbf_error e; bj_doc *d; char msg[256] = ""; int r;
    memset(&e, 0, sizeof e);
    d = bj_parse(ref, strlen(ref), 64, &e);
    r = d ? bbf_jschema_validate("native/subtitle_project.v1.json#/$defs/TranscriptRef", bj_root(d), msg, sizeof msg) : BBF_E_FORMAT;
    if (r != BBF_OK) printf("transcript_ref schema: %d %s\n", r, msg);
    if (d) bj_free(d);
    return r == BBF_OK;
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
    /* PRV-R04 (PRV-005/006): import / preview need runtime + media only; ASR decides transcription only */
    snprintf(l, sizeof l, "{\"packages\":[");
    row(l, sizeof l, rt->package_id, rt->version, rt->manifest_sha256, "installed", 1);
    row(l, sizeof l, md->package_id, md->version, md->manifest_sha256, "installed", 1);
    strcat(l, "]}");
    CHECK_EQ_INT(bb_ma_deps_eval(l, d), 1);
    CHECK_EQ_INT(d[BB_MA_DEP_ASR].state, BB_MA_DEP_MISSING);
    CHECK_EQ_INT(bb_ma_deps_bad_for(d, BB_MA_NEED_IMPORT), 0);          /* ASR absent: import is allowed */
    CHECK_EQ_INT(bb_ma_deps_bad_for(d, BB_MA_NEED_TRANSCRIBE), 1);      /* ... transcription is not */
    /* media unverified: import refused whatever ASR is */
    snprintf(l, sizeof l, "{\"packages\":[");
    row(l, sizeof l, rt->package_id, rt->version, rt->manifest_sha256, "installed", 1);
    row(l, sizeof l, md->package_id, md->version, md->manifest_sha256, "verification_pending", 1);
    row(l, sizeof l, as->package_id, as->version, as->manifest_sha256, "installed", 1);
    strcat(l, "]}");
    bb_ma_deps_eval(l, d);
    CHECK_EQ_INT(bb_ma_deps_bad_for(d, BB_MA_NEED_IMPORT), 1);
    CHECK_EQ_INT(bb_ma_deps_bad_for(d, BB_MA_NEED_TRANSCRIBE), 1);
    /* no package manager: nothing is claimed, both refused */
    bb_ma_deps_eval(NULL, d);
    CHECK_EQ_INT(bb_ma_deps_bad_for(d, BB_MA_NEED_IMPORT), 2);
    CHECK_EQ_INT(bb_ma_deps_bad_for(NULL, BB_MA_NEED_IMPORT), BB_MA_DEP_COUNT);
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
    static bb_ma_job q, r, c, ok, f, list[16], nj;   /* I02: records carry the part list (keep off the stack) */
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

/* ------------------------------------------------------------------ M09 (I02 F2): long transcripts as range parts */
/* a synthetic long transcript in the asr@1 shape: n_seg segments of 12 words, ~2.4 words/s, mixed Persian (with ZWNJ),
 * Latin names and digits, confidence null or a number; absolute times start at offset_us */
static char *dupm(const char *p) { size_t n = strlen(p) + 1; char *r = (char *)malloc(n); if (r) memcpy(r, p, n); return r; }
static char *long_transcript(const bb_ma_job *j, const char *sha, int n_seg, int64_t offset_us, int giant_segment) {
    static const char *const W[8] = { "\xd8\xb3\xd9\x84\xd8\xa7\xd9\x85", "\xd9\x85\xdb\x8c\xe2\x80\x8c\xd8\xb1\xd9\x88\xdb\x8c\xd9\x85",
                                      "Blueberry", "\xd8\xaa\xd9\x87\xd8\xb1\xd8\xa7\xd9\x86", "2026", "\xdb\xb1\xdb\xb4\xdb\xb0\xdb\xb5",
                                      "Kooch", "\xd8\xa8\xd8\xa7\xd8\xb2\xd8\xa7\xd8\xb1" };
    cJSON *t = cJSON_CreateObject(), *src, *eng, *segs, *words;
    char id[24], *out;
    int si, wi = 0, k;
    int64_t at = offset_us;
    cJSON_AddStringToObject(t, "schema", "blueberry.transcript.v1");
    cJSON_AddStringToObject(t, "transcript_id", j->transcript_id);
    cJSON_AddStringToObject(t, "content_id", j->content_id);
    src = cJSON_AddObjectToObject(t, "source");
    cJSON_AddStringToObject(src, "asset_id", j->asset_id);
    cJSON_AddStringToObject(src, "asset_sha256", sha);
    cJSON_AddNumberToObject(src, "audio_stream", 1);
    cJSON_AddNullToObject(src, "range_us");
    cJSON_AddStringToObject(t, "language", "fa");
    cJSON_AddStringToObject(t, "direction", "rtl");
    eng = cJSON_AddObjectToObject(t, "engine");
    cJSON_AddStringToObject(eng, "id", "sherpa-onnx");
    cJSON_AddStringToObject(eng, "version", "1.12.0");
    cJSON_AddStringToObject(eng, "package_id", j->model.package_id);
    cJSON_AddStringToObject(eng, "package_version", j->model.version);
    cJSON_AddStringToObject(eng, "word_timing", "native");
    cJSON_AddNumberToObject(t, "low_confidence_threshold", 0.5);
    segs = cJSON_AddArrayToObject(t, "segments");
    words = cJSON_AddArrayToObject(t, "words");
    for (si = 0; si < n_seg; si++) {
        cJSON *sg = cJSON_CreateObject();
        int nw = giant_segment && si == 0 ? 4000 : 12;
        int64_t s0 = at;
        char text[400] = "";
        snprintf(id, sizeof id, "s%06d", si + 1);
        for (k = 0; k < nw; k++) {
            cJSON *w = cJSON_CreateObject();
            char wid[24];
            snprintf(wid, sizeof wid, "w%06d", ++wi);
            cJSON_AddStringToObject(w, "id", wid);
            cJSON_AddStringToObject(w, "text", W[(si + k) % 8]);
            cJSON_AddNumberToObject(w, "start_us", (double)at);
            cJSON_AddNumberToObject(w, "end_us", (double)(at + 350000));
            if ((si + k) % 3) cJSON_AddNumberToObject(w, "confidence", 0.5 + ((si * 7 + k) % 50) / 100.0); else cJSON_AddNullToObject(w, "confidence");
            cJSON_AddStringToObject(w, "segment_id", id);
            cJSON_AddItemToArray(words, w);
            if (k < 12) { if (k) strcat(text, " "); strcat(text, W[(si + k) % 8]); }
            at += 416000;
        }
        cJSON_AddStringToObject(sg, "id", id);
        cJSON_AddNumberToObject(sg, "start_us", (double)s0);
        cJSON_AddNumberToObject(sg, "end_us", (double)(at - 66000));
        cJSON_AddStringToObject(sg, "text", text);
        cJSON_AddNullToObject(sg, "confidence");
        cJSON_AddItemToArray(segs, sg);
        at += 300000;   /* pause between segments */
    }
    cJSON_AddStringToObject(t, "created_at", "2026-12-11T00:00:00Z");
    { char *p = cJSON_PrintUnformatted(t); out = p ? dupm(p) : NULL; if (p) cJSON_free(p); }
    cJSON_Delete(t);
    return out;
}
static size_t stored_data_len(env *v, const char *doc_id) {
    bbf_error e;
    char *ej, *d;
    cJSON *o;
    size_t n = 0;
    memset(&e, 0, sizeof e);
    ej = bbf_entity_get_json(v->s, &v->sc, "document", doc_id, &e);
    o = ej ? cJSON_Parse(ej) : NULL;
    d = o ? cJSON_PrintUnformatted(cJSON_GetObjectItemCaseSensitive(o, "data")) : NULL;
    if (d) { n = strlen(d); cJSON_free(d); }
    cJSON_Delete(o);
    bbf_free(ej);
    return n;
}
static char *canon(const char *json) {   /* cJSON print of a parse (the digest form) */
    cJSON *o = cJSON_Parse(json);
    char *p = o ? cJSON_PrintUnformatted(o) : NULL, *r = p ? dupm(p) : NULL;
    if (p) cJSON_free(p);
    cJSON_Delete(o);
    return r;
}
/* JCS text of a JSON text (the core canonicaliser, through Media's helper) */
static int jcs_sha(const char *json, char out[65]) { bbf_error e; memset(&e, 0, sizeof e); return bb_ma_jcs_sha256_text(json, out, &e) == BBF_OK; }
/* number of live transcript documents in the workspace (nothing stored == unchanged count) */
static int doc_count(env *v) {
    bbf_error e; char *lj; cJSON *a, *o; int n = 0;
    memset(&e, 0, sizeof e);
    lj = bbf_entity_list_json(v->s, &v->sc, "document", 0, &e);
    a = lj ? cJSON_Parse(lj) : NULL;
    cJSON_ArrayForEach(o, a) if (!strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(o, "data"), "doc_kind")) ?
                                         cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(o, "data"), "doc_kind")) : "", "transcript")) n++;
    cJSON_Delete(a); bbf_free(lj);
    return n;
}
/* the reassembled transcript equals the engine output member by member under JCS, except source.range_us, which the
 * contract's reassembly (TRANSCRIPT_REF.md §4) sets to {parts[0].start_us, parts[last].end_us} for a multi-part set */
static int same_as_engine(const char *loaded, const char *engine, int64_t want_a, int64_t want_b) {
    cJSON *l = cJSON_Parse(loaded), *g = cJSON_Parse(engine), *m;
    int ok = l && g && cJSON_GetArraySize(l) == cJSON_GetArraySize(g);
    cJSON_ArrayForEach(m, g) {
        cJSON *x = cJSON_GetObjectItemCaseSensitive(l, m->string);
        char *pa, *pb, ha[65] = "", hb[65] = "";
        if (!x) { ok = 0; break; }
        if (!strcmp(m->string, "source")) {
            cJSON *r = cJSON_GetObjectItemCaseSensitive(x, "range_us");
            if (want_a < 0) ok = ok && cJSON_IsNull(r);
            else ok = ok && cJSON_IsObject(r) && (int64_t)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(r, "start_us")) == want_a &&
                      (int64_t)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(r, "end_us")) == want_b;
            cJSON_DeleteItemFromObjectCaseSensitive(x, "range_us");
            cJSON_DeleteItemFromObjectCaseSensitive(m, "range_us");
        }
        pa = cJSON_PrintUnformatted(x); pb = cJSON_PrintUnformatted(m);
        ok = ok && pa && pb && jcs_sha(pa, ha) && jcs_sha(pb, hb) && !strcmp(ha, hb);
        if (pa) cJSON_free(pa);
        if (pb) cJSON_free(pb);
    }
    cJSON_Delete(l); cJSON_Delete(g);
    return ok;
}
static void m09(env *v) {
    static bb_ma_job j, back, k2, small;
    bbf_error e;
    char w[256], *t, *loaded, path[1300], sha[65], sha2[65], *ref;
    int i, total_words = 0, before;
    memset(&e, 0, sizeof e);
    /* the media constant is the admitted policy value (never raised, never a private bypass) */
    {
        char p[1200], *lim;
        cJSON *o, *x;
        snprintf(p, sizeof p, "%s/contracts/v1/policy/limits.v1.json", MA_SOURCE_DIR);
        lim = slurp(p);
        o = lim ? cJSON_Parse(lim) : NULL;
        x = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(o, "limits"), "entity.snapshot_max_bytes"), "default");
        CHECK(cJSON_IsNumber(x) && (unsigned)x->valuedouble == BB_MA_DOC_MAX_BYTES);
        cJSON_Delete(o);
        free(lim);
    }
    /* a 3 h 20 min recording: 2000 segments x 12 words = 24 000 words, ~3.2 MB of transcript */
    fill_job(&j, v->ws, v->brand, v->cid, v->aid, v->sha);
    bb_ma_job_init(&j, NULL);
    j.state = BB_MA_JOB_RUNNING;
    t = long_transcript(&j, v->sha, 2000, 16745000, 0);
    CHECK(t && strlen(t) > 4u * BB_MA_DOC_MAX_BYTES);
    CHECK_EQ_INT(bb_ma_transcript_check(t, &j, w, sizeof w), BBF_OK);
    before = doc_count(v);
    CHECK_EQ_INT(bb_ma_transcript_store(v->s, &v->sc, &j, t, &e), BBF_OK);
    printf("M09 long transcript: %u bytes, %d parts, %d words\n", (unsigned)strlen(t), j.nparts, j.transcript_words);
    CHECK(j.nparts > 4 && j.nparts <= BB_MA_MAX_PARTS && j.transcript_words == 24000 && j.ref_v == 1);
    CHECK(doc_count(v) == before + j.nparts);
    CHECK(j.state == BB_MA_JOB_SUCCEEDED && !strcmp(j.result, "BBF_OK"));                /* the committed record is the succeeded one */
    CHECK(!strcmp(j.transcript_doc_id, j.part[0].doc_id) && !j.transcript_sha256[0] && !j.parts_set_id[0]);   /* no compose digest, no set digest stored */
    for (i = 0; i < j.nparts; i++) {
        size_t n = stored_data_len(v, j.part[i].doc_id);
        CHECK(n > 0 && n <= BB_MA_DOC_MAX_BYTES);                                  /* every part within the unchanged limit */
        CHECK(i == 0 || j.part[i].start_us == j.part[i - 1].end_us);               /* contiguous ranges */
        CHECK(j.part[i].rev == 1 && !j.part[i].range_null && strcmp(j.part[i].body_sha256, j.part[i].revision_sha256));
        total_words += j.part[i].words;
    }
    CHECK(total_words == 24000);                                                   /* no word lost or duplicated */
    CHECK(j.part[0].start_us == 0);
    /* the record committed WITH the parts (same transaction): a fresh read is the same record, with its transcript_ref */
    CHECK_EQ_INT(bb_ma_job_get(v->s, j.job_id, &back, &e), BBF_OK);
    CHECK(back.ref_v == 1 && back.nparts == j.nparts && back.state == BB_MA_JOB_SUCCEEDED && back.range_start_us == -1 &&
          !strcmp(back.part[back.nparts - 1].doc_id, j.part[j.nparts - 1].doc_id) && back.part[2].end_us == j.part[2].end_us &&
          !strcmp(back.part[3].revision_sha256, j.part[3].revision_sha256) && !strcmp(back.part[3].body_sha256, j.part[3].body_sha256));
    {   /* the record holds no parts_set_sha256 / parts_state / transcript_sha256 (not contract surfaces) */
        char key[80], *rec;
        snprintf(key, sizeof key, "media.job.%s", j.job_id);
        rec = bbf_ws_setting_get(v->s, key, "");
        CHECK(rec && strstr(rec, "\"transcript_ref\"") && !strstr(rec, "parts_set") && !strstr(rec, "parts_state") && !strstr(rec, "transcript_sha256") &&
              strstr(rec, "\"digest_basis\":\"sha256-jcs-rfc8785\""));
        bbf_free(rec);
    }
    /* the handoff surface: transcript_ref validates against the shared schema (embedded subtitle_project.v1.json) */
    ref = bb_ma_transcript_ref_json(&back, &e);
    CHECK(ref && strstr(ref, j.part[0].doc_id) && !strstr(ref, "parts_set"));
    CHECK(ref && ref_schema_ok(ref));
    bbf_free(ref);
    /* reopen the store (a new process would see exactly this) and reassemble */
    bbf_store_close(v->s);
    v->s = bbf_store_open(&v->cfg, v->ws, &e);
    CHECK(v->s != NULL);
    if (!v->s) { free(t); return; }
    CHECK_EQ_INT(bb_ma_job_get(v->s, j.job_id, &back, &e), BBF_OK);
    loaded = bb_ma_transcript_load_ex(v->s, &v->sc, &back, sha, &e);
    if (!loaded) printf("M09 load: %d %s\n", e.code, e.message);
    CHECK(loaded != NULL);
    CHECK(loaded && same_as_engine(loaded, t, 0, back.part[back.nparts - 1].end_us));   /* every word/segment byte-identical under JCS */
    CHECK(loaded && jcs_sha(loaded, sha2) && !strcmp(sha, sha2));                        /* compose digest = SHA-256(JCS(reassembled)) */
    CHECK(loaded && bb_ma_transcript_check(loaded, &back, w, sizeof w) == BBF_OK);
    /* the handoff file is the whole transcript */
    snprintf(path, sizeof path, "%s/long \xd9\x85\xd8\xaa\xd9\x86.transcript.json", v->root);
    CHECK_EQ_INT(bb_ma_transcript_export_job(v->s, &v->sc, &back, path, &e), BBF_OK);
    { char *f = slurp(path); CHECK(f && loaded && !strcmp(f, loaded)); free(f); }
    /* immutability: someone else's update of part 1 makes a rev 2 the ref does not name: the exact rev 1 still verifies
     * (the ref defines the transcript, R2/R3), and a ref naming rev 2 is refused transcript_mutated */
    {
        char *ej = bbf_entity_get_json(v->s, &v->sc, "document", back.part[1].doc_id, &e), *nd, *ld, *r2;
        cJSON *o = ej ? cJSON_Parse(ej) : NULL, *d, *ws;
        bbf_rev_ref rf;
        char op[37], s3[65] = "";
        bb_ma_store_ctx c;
        bb_ma_tref_result res;
        int64_t rev = (int64_t)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(o, "rev"));
        const char *esha = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(o, "sha256"));
        d = cJSON_GetObjectItemCaseSensitive(o, "data");
        ws = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(d, "body"), "words");
        cJSON_DeleteItemFromArray(ws, 0);   /* one word removed by someone else, as a new revision */
        nd = cJSON_PrintUnformatted(d);
        BBF_STRUCT_INIT_HEADER(rf, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_entity_update(v->s, &v->sc, "document", back.part[1].doc_id, rev, esha, nd, &rf, op, &e), BBF_OK);
        memset(&e, 0, sizeof e);
        ld = bb_ma_transcript_load_ex(v->s, &v->sc, &back, s3, &e);
        CHECK(ld && loaded && !strcmp(ld, loaded) && !strcmp(s3, sha));
        bbf_free(ld);
        r2 = bb_ma_transcript_ref_json(&back, &e);
        if (r2) { char *q = strstr(r2, back.part[1].doc_id); q = q ? strstr(q, "\"rev\":1") : NULL; if (q) q[6] = '2'; }
        c.s = v->s; c.sc = &v->sc;
        memset(&e, 0, sizeof e);
        CHECK(r2 && bb_ma_tref_verify(r2, v->cid, bb_ma_rev_read_store, bb_ma_set_list_store, &c, 0, &res, &e) == BBF_E_VERIFY && !strcmp(res.reason, "transcript_mutated"));
        bb_ma_tref_result_free(&res);
        bbf_free(r2);
        cJSON_free(nd);
        cJSON_Delete(o);
        bbf_free(ej);
    }
    bbf_free(loaded);
    /* a transcript that fits stays one document: transcript_ref with one part whose range_us is the engine's (null) and
     * whose body digest IS the compose digest (TRANSCRIPT_REF.md §1) */
    fill_job(&small, v->ws, v->brand, v->cid, v->aid, v->sha);
    bb_ma_job_init(&small, NULL);
    { char *st = long_transcript(&small, v->sha, 50, 0, 0), *l, s4[65] = "", s5[65] = ""; memset(&e, 0, sizeof e);
      CHECK_EQ_INT(bb_ma_transcript_store(v->s, &v->sc, &small, st, &e), BBF_OK); CHECK(small.nparts == 1 && small.part[0].range_null);
      l = bb_ma_transcript_load_ex(v->s, &v->sc, &small, s4, &e);
      CHECK(l && jcs_sha(st, s5) && !strcmp(s4, s5) && !strcmp(s4, small.part[0].body_sha256));   /* engine output == reassembled, exactly */
      { char *r1 = bb_ma_transcript_ref_json(&small, &e); CHECK(r1 && strstr(r1, "\"range_us\":null") && ref_schema_ok(r1)); bbf_free(r1); }
      bbf_free(l); free(st); }
    /* one segment larger than a document: refused with a reason, nothing stored, nothing truncated, record unchanged */
    fill_job(&k2, v->ws, v->brand, v->cid, v->aid, v->sha);
    bb_ma_job_init(&k2, NULL);
    { char *g = long_transcript(&k2, v->sha, 3, 0, 1); int n0 = doc_count(v); memset(&e, 0, sizeof e);
      CHECK_EQ_INT(bb_ma_transcript_store(v->s, &v->sc, &k2, g, &e), BBF_E_ARG);
      CHECK(k2.nparts == 0 && !k2.transcript_doc_id[0] && k2.ref_v == 0 && strstr(e.message, "nothing truncated") && doc_count(v) == n0); free(g); }
    free(t);
}

/* ------------------------------------------------------------------ M10 (I03 B): one transaction; records before I03
 * read as written (no conversion, no cleanup). The full write-boundary / content-stage matrix is ma_tx_test. */
static void legacy_sha(cJSON *x, char out[65]) { char *p = cJSON_PrintUnformatted(x); bbf_sha256_hex(p ? p : "", p ? strlen(p) : 0, out); if (p) cJSON_free(p); }
static void m10(env *v) {
    static bb_ma_job a, b, leg, back;
    bbf_error e;
    char *t, *l, key[80], *rec0, *rec1;
    int n0, k;
    memset(&e, 0, sizeof e);
    /* 1. a storage error at part 3 of N: the transaction is rolled back, nothing is stored, the record is unchanged */
    fill_job(&a, v->ws, v->brand, v->cid, v->aid, v->sha); bb_ma_job_init(&a, NULL); a.state = BB_MA_JOB_RUNNING;
    CHECK_EQ_INT(bb_ma_job_put(v->s, &a, &e), BBF_OK);
    snprintf(key, sizeof key, "media.job.%s", a.job_id);
    rec0 = bbf_ws_setting_get(v->s, key, "");
    t = long_transcript(&a, v->sha, 600, 5000000, 0);
    n0 = doc_count(v);
    bb_ma_test_store_fault(BB_MA_FAULT_PART, 2, 0);
    CHECK_EQ_INT(bb_ma_transcript_store(v->s, &v->sc, &a, t, &e), BBF_E_IO);
    rec1 = bbf_ws_setting_get(v->s, key, "");
    printf("M10 fault at part 3: docs %d -> %d, record unchanged %d, message '%s'\n", n0, doc_count(v), rec0 && rec1 && !strcmp(rec0, rec1), a.message);
    CHECK(doc_count(v) == n0 && rec0 && rec1 && !strcmp(rec0, rec1) && a.nparts == 0 && !a.transcript_doc_id[0] && a.state == BB_MA_JOB_RUNNING &&
          strstr(a.message, "rolled back"));
    bbf_free(rec0); bbf_free(rec1);
    /* ... and the same job then stores normally (nothing left behind to clean up) */
    memset(&e, 0, sizeof e);
    CHECK_EQ_INT(bb_ma_transcript_store(v->s, &v->sc, &a, t, &e), BBF_OK);
    CHECK(doc_count(v) == n0 + a.nparts && a.nparts > 1);
    /* 2. a record written by I02 (CONT-B: cJSON digests, parts_set_sha256, parts_state complete) is read exactly as
     * written: same bytes after the read, no transcript_ref offered (no silent upgrade), its own digests verified */
    leg = a;
    leg.ref_v = 0;
    bbf_uuid_v4(leg.job_id);
    snprintf(leg.parts_set_id, sizeof leg.parts_set_id, "%s", "0b6a2a4e-3c1d-4f5e-8a7b-9c0d1e2f3a4b");
    leg.parts_state = BB_MA_PARTS_COMPLETE;
    for (k = 0; k < leg.nparts; k++) {   /* the I02 per-part digest: SHA-256 of the cJSON print of the stored body */
        char *ej = bbf_entity_get_json(v->s, &v->sc, "document", leg.part[k].doc_id, &e);
        cJSON *o = ej ? cJSON_Parse(ej) : NULL;
        legacy_sha(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(o, "data"), "body"), leg.part[k].sha256);
        cJSON_Delete(o); bbf_free(ej);
    }
    { cJSON *whole = cJSON_Parse(t); legacy_sha(whole, leg.transcript_sha256); cJSON_Delete(whole); }
    {   /* the I02 set digest formula (bb.ma.parts.v0), recomputed here from its specification */
        char buf[64 * 220 + 300];
        size_t n = (size_t)snprintf(buf, sizeof buf, "bb.ma.parts.v0\n%s\n%s\n%d\n", leg.parts_set_id, leg.transcript_id, leg.nparts);
        for (k = 0; k < leg.nparts; k++)
            n += (size_t)snprintf(buf + n, sizeof buf - n, "%s %s %lld %lld %d %d\n", leg.part[k].doc_id, leg.part[k].sha256, (long long)leg.part[k].start_us,
                                  (long long)leg.part[k].end_us, leg.part[k].words, leg.part[k].segments);
        n += (size_t)snprintf(buf + n, sizeof buf - n, "%s\n", leg.transcript_sha256);
        bbf_sha256_hex(buf, n, leg.parts_set_sha256);
    }
    CHECK_EQ_INT(bb_ma_job_put(v->s, &leg, &e), BBF_OK);
    snprintf(key, sizeof key, "media.job.%s", leg.job_id);
    rec0 = bbf_ws_setting_get(v->s, key, "");
    CHECK(rec0 && strstr(rec0, "\"parts_set_sha256\"") && strstr(rec0, "\"transcript_parts\"") && !strstr(rec0, "transcript_ref"));
    CHECK_EQ_INT(bb_ma_job_get(v->s, leg.job_id, &back, &e), BBF_OK);
    CHECK(back.ref_v == 0 && back.parts_state == BB_MA_PARTS_COMPLETE && !strcmp(back.parts_set_sha256, leg.parts_set_sha256));
    l = bb_ma_transcript_load(v->s, &v->sc, &back, &e);
    { char *c = canon(t); CHECK(l && c && !strcmp(l, c)); free(c); }   /* the I02 reader, unchanged */
    bbf_free(l);
    memset(&e, 0, sizeof e);
    l = bb_ma_transcript_ref_json(&back, &e);
    CHECK(!l && e.code == BBF_E_STATE);                                  /* never converted into a contract ref */
    bbf_free(l);
    rec1 = bbf_ws_setting_get(v->s, key, "");
    CHECK(rec1 && !strcmp(rec0, rec1));                                  /* reading wrote nothing */
    bbf_free(rec1);
    /* a pending I02 record (an interrupted write-ahead set) is never handed off and never cleaned up by this build */
    back.parts_state = BB_MA_PARTS_PENDING; back.transcript_doc_id[0] = 0;
    memset(&e, 0, sizeof e);
    l = bb_ma_transcript_load(v->s, &v->sc, &back, &e);
    CHECK(!l && e.code == BBF_E_STATE);
    bbf_free(l);
    CHECK(doc_count(v) == n0 + a.nparts);                                 /* nothing deleted */
    bbf_free(rec0);
    /* 3. grouping by transcript_id still lists the content item's transcripts */
    fill_job(&b, v->ws, v->brand, v->cid, v->aid, v->sha); bb_ma_job_init(&b, NULL);
    { char *st = long_transcript(&b, v->sha, 30, 0, 0); memset(&e, 0, sizeof e);
      CHECK_EQ_INT(bb_ma_transcript_store(v->s, &v->sc, &b, st, &e), BBF_OK); free(st); }
    {
        char *gj = bb_ma_transcripts_grouped(v->s, &v->sc, v->cid, &e);
        cJSON *g = gj ? cJSON_Parse(gj) : NULL, *x;
        int found_small = 0, found_long = 0;
        cJSON_ArrayForEach(x, g) {
            const char *tid = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(x, "transcript_id"));
            cJSON *pa = cJSON_GetObjectItemCaseSensitive(x, "parts"), *p;
            int kk = 0, okord = 1;
            cJSON_ArrayForEach(p, pa) {
                if (!strcmp(tid, a.transcript_id) && strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(p, "doc_id")), a.part[kk].doc_id)) okord = 0;
                kk++;
            }
            CHECK(okord);
            if (!strcmp(tid, b.transcript_id)) found_small = kk == 1;
            if (!strcmp(tid, a.transcript_id)) found_long = kk == a.nparts;
        }
        printf("M10 grouped: %d groups, long %d parts\n", cJSON_GetArraySize(g), a.nparts);
        CHECK(found_small && found_long);
        cJSON_Delete(g); bbf_free(gj);
    }
    bb_ma_test_store_fault(BB_MA_FAULT_NONE, 0, 0);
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
        printf("stage M09\n"); m09(&v);
        printf("stage M10\n"); m10(&v);
        if (v.s) bbf_store_close(v.s);
    }
    printf("stage M08\n"); m08();
    return CHECK_DONE("ma_core_test");
}
