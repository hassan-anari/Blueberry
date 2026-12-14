/* PH06-MA-I03 B: atomic part-set creation (TRANSCRIPT_REF.md §2, native-1.6.0 HANDOFF §3 Media 2) on the REAL storage,
 * with the storage write policy, authority and content-stage rules of the Content Domain applied unchanged (Media calls
 * only bbf_tx_begin / bbf_tx_commit / bbf_tx_rollback and bbf_entity_create; the stage change of approved content is
 * storage's own canonical demotion inside the same transaction; nothing here is a second authority or transaction layer).
 *   TX-01 write-boundary faults on draft content: before each part create, after each part create, before the record,
 *         between the record and its index, instead of the commit, and a real SQLITE_FULL at the commit (fault VFS):
 *         every one leaves nothing (no document, no revision, no outbox op, no pin, no workspace setting, the job record
 *         byte-identical, no open transaction); then the same job stores normally
 *   TX-02 approved content: faults after part 0's create (the demotion already happened inside the transaction), before
 *         the record and at the commit leave the content head (rev, digest, stage approved) and its effective approval
 *         unchanged; the successful store makes exactly ONE content revision (approved -> review, canonical demotion)
 *   TX-03 scheduled and published content: refused BBF_E_STATE (publication_active / published_content_protected),
 *         nothing written
 *   TX-04 forbidden (linked viewer) and stale cached authority (older than the D-1 seven days): refused BBF_E_FORBIDDEN,
 *         nothing written, outbox untouched
 *   TX-05 stale-revision approval (content edited after approval, already demoted to review): stored, the content head
 *         is not changed by the transcript
 *   TX-06 process death: a child killed at storage's own crash point before COMMIT, and a child killed by Media's fault
 *         hook after part 3 with the transaction open: after reopen nothing of the set exists and the record is unchanged
 *   TX-07 (PH06-MA-INT01, I03_DISPOSITIONS §2) post-commit resource pins on a REAL bound package registry (the four exact
 *         identities installed, membership valid): a refused pin at each of the four positions leaves the set committed,
 *         the job SUCCEEDED and the failing pin named in the message; process death before pin 1 and before pin 4 (child
 *         killed after COMMIT), and death inside storage's own pin after its V1 commit (an "unverified" pin), leave the
 *         set committed and verifiable. In every case bb_ma_pins_reconcile (workspace open) re-establishes exactly the
 *         missing pins, releases the superseded unverified one, clears the pin note, changes no transcript revision and
 *         no transcript_ref byte; a second reconcile creates and writes nothing (idempotent)
 * Markers: ma_tx boundaries=<n> refusals=<n> crashes=<n> repins=<n> */
#if !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif
#include "bb_media.h"
#include "stg_test_util.h"
#include "bb_stg_sync_internal.h"
#include "bb_stg_policy.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_pkgreg.h"
#include "bbf_check.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ACC "1e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define TEN "2f3a4b5c-6d7e-4f2a-8b3c-4d5e6f7a8b9c"
#define DEV "0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7a"
#define ASSET "7a2b3c4d-5e6f-4a1b-9c2d-3e4f5a6b7c55"

static const char *g_self;
static char g_asha[65];

/* ------------------------------------------------------------------ helpers */
static void fill_job(bb_ma_job *j, const char *ws, const char *brand, const char *cid) {
    const bb_ma_model_decl *md;
    memset(j, 0, sizeof *j);
    bb_ma_model_decls(&md);
    bbf_strlcpy(j->workspace_id, ws, sizeof j->workspace_id);
    bbf_strlcpy(j->brand_id, brand, sizeof j->brand_id);
    bbf_strlcpy(j->content_id, cid, sizeof j->content_id);
    bbf_strlcpy(j->asset_id, ASSET, sizeof j->asset_id);
    bbf_strlcpy(j->asset_sha256, g_asha, sizeof j->asset_sha256);
    bbf_strlcpy(j->asset_name, "\xd9\x85\xd8\xb5\xd8\xa7\xd8\xad\xd8\xa8\xd9\x87 tx", sizeof j->asset_name);
    bbf_strlcpy(j->language, "fa", sizeof j->language);
    j->model = md[0].pin;
    j->runtime = *bb_ma_dep_pin(0); j->media = *bb_ma_dep_pin(1); j->asr = *bb_ma_dep_pin(2);
    bb_ma_job_init(j, NULL);
    j->state = BB_MA_JOB_RUNNING;
    bbf_strlcpy(j->stage, "transcribe", sizeof j->stage);
}
/* engine-shaped transcript, n_seg x 12 words (~2 KB per segment): 400 segments -> 4 parts */
static char *gen(const bb_ma_job *j, int n_seg) {
    size_t cap = (size_t)n_seg * 2400 + 4096, n;
    char *b = (char *)malloc(cap);
    int si, k, wi = 0;
    int64_t at = 0;
    if (!b) return NULL;
    n = (size_t)snprintf(b, cap, "{\"schema\":\"blueberry.transcript.v1\",\"transcript_id\":\"%s\",\"content_id\":\"%s\",\"source\":{\"asset_id\":\"%s\","
                         "\"asset_sha256\":\"%s\",\"audio_stream\":1,\"range_us\":null},\"language\":\"fa\",\"direction\":\"rtl\",\"engine\":{\"id\":\"sherpa-onnx\","
                         "\"version\":\"1.12.0\",\"package_id\":\"%s\",\"package_version\":\"%s\",\"word_timing\":\"native\"},\"low_confidence_threshold\":0.5,\"segments\":[",
                         j->transcript_id, j->content_id, j->asset_id, j->asset_sha256, j->model.package_id, j->model.version);
    for (si = 0; si < n_seg; si++)
        n += (size_t)snprintf(b + n, cap - n, "%s{\"id\":\"s%06d\",\"start_us\":%lld,\"end_us\":%lld,\"text\":\"\xd8\xb3\xd9\x84\xd8\xa7\xd9\x85 Blueberry %d\",\"confidence\":null}",
                              si ? "," : "", si + 1, (long long)(si * 5300000LL), (long long)(si * 5300000LL + 4900000LL), si);
    n += (size_t)snprintf(b + n, cap - n, "],\"words\":[");
    for (si = 0; si < n_seg; si++)
        for (k = 0; k < 12; k++, wi++) {
            at = si * 5300000LL + k * 400000LL;
            n += (size_t)snprintf(b + n, cap - n, "%s{\"id\":\"w%06d\",\"text\":\"\xd9\x85\xdb\x8c\xe2\x80\x8c\xd8\xb1\xd9\x88\xdb\x8c\xd9\x85 %d long word text padding padding padding\",\"start_us\":%lld,"
                                  "\"end_us\":%lld,\"confidence\":%s,\"segment_id\":\"s%06d\"}", wi ? "," : "", wi + 1, k, (long long)at, (long long)(at + 350000), k % 3 ? "0.75" : "null", si + 1);
        }
    snprintf(b + n, cap - n, "],\"created_at\":\"2026-12-11T09:00:00Z\"}");
    return b;
}
typedef struct snap { long long revs, ops, approvals, pins; char settings[65], content[200]; } snap;
static void snapshot(bbf_store *s, const char *cid, snap *o) {
    char *t, q[300];
    memset(o, 0, sizeof *o);
    o->revs = stg_sql_int(s, "SELECT count(*) FROM entity_revision");
    o->ops = stg_sql_int(s, "SELECT count(*) FROM pending_operation");
    o->approvals = stg_sql_int(s, "SELECT count(*) FROM approval");
    o->pins = stg_sql_int(s, "SELECT count(*) FROM package_pin");
    t = stg_sql_text(s, "SELECT group_concat(k || '=' || v, char(10)) FROM (SELECT k, v FROM workspace_setting ORDER BY k)");
    bbf_sha256_hex(t ? t : "", t ? strlen(t) : 0, o->settings);
    bbf_free(t);
    snprintf(q, sizeof q, "SELECT rev || ' ' || sha256 || ' ' || json_extract(data,'$.stage') FROM entity_head WHERE kind='content_item' AND id='%s'", cid);
    t = stg_sql_text(s, q);
    bbf_strlcpy(o->content, t ? t : "", sizeof o->content);
    bbf_free(t);
}
static int same(const snap *a, const snap *b) {
    int ok = a->revs == b->revs && a->ops == b->ops && a->approvals == b->approvals && a->pins == b->pins && !strcmp(a->settings, b->settings) &&
             !strcmp(a->content, b->content);
    if (!ok) printf("  snapshot differs: revs %lld/%lld ops %lld/%lld approvals %lld/%lld pins %lld/%lld settings %d content '%s' / '%s'\n", a->revs, b->revs,
                    a->ops, b->ops, a->approvals, b->approvals, a->pins, b->pins, !strcmp(a->settings, b->settings), a->content, b->content);
    return ok;
}
static long long transcript_docs(bbf_store *s) {
    return stg_sql_int(s, "SELECT count(*) FROM entity_head WHERE kind='document' AND json_extract(data,'$.doc_kind')='transcript'");
}
static bbf_store *fresh(stg_env *v, const char *name, char ws[37], char brand[37], bbf_scope *sc) {
    bbf_error e;
    bbf_store *s;
    memset(&e, 0, sizeof e);
    if (bbf_store_create_workspace(&v->cfg, name, ws, &e)) { printf("create: %s\n", e.message); return NULL; }
    if (!(s = bbf_store_open(&v->cfg, ws, &e))) return NULL;
    if (bbf_brand_create(s, "\xd8\xa8\xd8\xb1\xd9\x86\xd8\xaf", "fa", brand, &e)) { bbf_store_close(s); return NULL; }
    stg_scope(s, brand, sc);
    return s;
}
static int new_content(bbf_store *s, const bbf_scope *sc, char cid[37]) {
    bbf_error e;
    bb_rev_ref r;
    memset(&e, 0, sizeof e);
    return bb_entity_create(s, sc, "content_item", NULL, "{\"title\":\"tx \xd9\x85\xd8\xb5\xd8\xa7\xd8\xad\xd8\xa8\xd9\x87\",\"stage\":\"draft\"}", cid, &r, NULL, &e) == BBF_OK;
}
static void head(bbf_store *s, const char *cid, bb_rev_ref *r) {
    bb_stg_head h;
    bb_stg_head_load(s, "content_item", cid, &h);
    memset(r, 0, sizeof *r);
    r->rev = h.rev;
    bbf_strlcpy(r->sha256, h.sha256, sizeof r->sha256);
    bb_stg_head_free(&h);
}
static int walk_to(bbf_store *s, const bbf_scope *sc, const char *cid, const char *const *path) {
    bbf_error e;
    bb_rev_ref r;
    int i;
    for (i = 0; path[i]; i++) {
        memset(&e, 0, sizeof e);
        head(s, cid, &r);
        if (bb_content_stage_set(s, sc, cid, r.rev, r.sha256, path[i], &r, NULL, &e)) { printf("  walk %s: %s\n", path[i], e.message); return 0; }
    }
    return 1;
}
static const char *const TO_REVIEW[] = { "scripting", "pre_production", "filming", "editing", "review", NULL };
static int approve(bbf_store *s, const bbf_scope *sc, const char *cid) {
    bbf_error e;
    bb_rev_ref r, out;
    char appr[37], op[37];
    memset(&e, 0, sizeof e);
    if (!walk_to(s, sc, cid, TO_REVIEW)) return 0;
    head(s, cid, &r);
    if (bb_content_approve(s, sc, cid, r.rev, r.sha256, "owner", &out, appr, op, &e) != BBF_OK) { printf("  approve: %s\n", e.message); return 0; }
    return 1;
}
static int effective(bbf_store *s, const bbf_scope *sc, const char *cid) {
    bbf_error e;
    char *j;
    int r;
    memset(&e, 0, sizeof e);
    j = bb_content_approval_state_json(s, sc, cid, &e);
    r = j && strstr(j, "\"effective\":true") != NULL;
    bbf_free(j);
    return r;
}
static char *record(bbf_store *s, const char *job_id) {
    char k[80];
    snprintf(k, sizeof k, "media.job.%s", job_id);
    return bbf_ws_setting_get(s, k, "");
}
/* one refused store: rc as expected, nothing written, the caller's record and the stored record unchanged */
static int refused(bbf_store *s, const bbf_scope *sc, bb_ma_job *j, const char *t, int want_rc, const char *why_part, const char *label) {
    snap a, b;
    char *r0, *r1;
    bbf_error e;
    int rc, ok;
    bb_ma_job before = *j;
    memset(&e, 0, sizeof e);
    snapshot(s, j->content_id, &a);
    r0 = record(s, j->job_id);
    rc = bb_ma_transcript_store(s, sc, j, t, &e);
    snapshot(s, j->content_id, &b);
    r1 = record(s, j->job_id);
    ok = (want_rc ? rc == want_rc : rc != BBF_OK) && same(&a, &b) && r0 && r1 && !strcmp(r0, r1) && bbf_store_tx_depth(s) == 0 && j->nparts == 0 &&
         !j->transcript_doc_id[0] && j->state == before.state && (!why_part || strstr(e.message, why_part) || strstr(j->message, why_part));
    printf("  %-58s -> %s (%s) %s\n", label, bbf_status_name(rc), e.message, ok ? "nothing stored" : "FAILED");
    bbf_free(r0); bbf_free(r1);
    return ok;
}

/* ------------------------------------------------------------------ TX-01 */
static int tx01(stg_env *v) {
    static bb_ma_job j, probe;
    char ws[37], brand[37], cid[37], *t;
    bbf_scope sc;
    bbf_error e;
    bbf_store *s = fresh(v, "tx01", ws, brand, &sc);
    int n = 0, k, nparts, ok = 1;
    if (!s) { CHECK(0); return 0; }
    memset(&e, 0, sizeof e);
    CHECK(new_content(s, &sc, cid));
    /* the part count of this input (a throw-away job on the same content) */
    fill_job(&probe, ws, brand, cid);
    t = gen(&probe, 400);
    CHECK(bb_ma_transcript_store(s, &sc, &probe, t, &e) == BBF_OK);
    nparts = probe.nparts;
    free(t);
    printf("TX-01 write boundaries (%d parts per set)\n", nparts);
    CHECK(nparts >= 3);
    fill_job(&j, ws, brand, cid);
    CHECK(bb_ma_job_put(s, &j, &e) == BBF_OK);   /* the running record, as the product writes it before the engine runs */
    t = gen(&j, 400);
    for (k = 0; k < nparts; k++) {
        char l[80];
        bb_ma_test_store_fault(BB_MA_FAULT_PART, k, 0);
        snprintf(l, sizeof l, "fault before part %d create", k + 1);
        ok &= refused(s, &sc, &j, t, BBF_E_IO, "rolled back", l); n++;
        bb_ma_test_store_fault(BB_MA_FAULT_AFTER_PART, k, 0);
        snprintf(l, sizeof l, "fault after part %d create", k + 1);
        ok &= refused(s, &sc, &j, t, BBF_E_IO, "rolled back", l); n++;
    }
    bb_ma_test_store_fault(BB_MA_FAULT_RECORD, -1, 0);
    ok &= refused(s, &sc, &j, t, BBF_E_IO, "rolled back", "fault before the job record write"); n++;
    bb_ma_test_store_fault(BB_MA_FAULT_INDEX, -1, 0);
    ok &= refused(s, &sc, &j, t, BBF_E_IO, "rolled back", "fault between the record and its index"); n++;
    bb_ma_test_store_fault(BB_MA_FAULT_COMMIT, -1, 0);
    ok &= refused(s, &sc, &j, t, BBF_E_IO, "rolled back", "fault instead of the commit"); n++;
    bbf_store_close(s);
    {   /* a real storage failure: every write/sync reports SQLITE_FULL from the commit on (fault VFS) */
        snap a, b;
        char *r0, *r1;
        int rc;
        stg_fault_vfs_register();
        bb_stg_test_set_vfs("bbfault_util");
        s = bbf_store_open(&v->cfg, ws, &e);
        bb_stg_test_set_vfs(NULL);
        CHECK(s != NULL);
        if (s) {
            snapshot(s, cid, &a);
            r0 = record(s, j.job_id);
            stg_fault_vfs_full(1);
            memset(&e, 0, sizeof e);
            rc = bb_ma_transcript_store(s, &sc, &j, t, &e);
            stg_fault_vfs_full(0);
            bbf_store_close(s);
            s = bbf_store_open(&v->cfg, ws, &e);   /* what a restart sees */
            snapshot(s, cid, &b);
            r1 = record(s, j.job_id);
            printf("  %-58s -> %s (%s) %s\n", "SQLITE_FULL from storage (fault VFS)", bbf_status_name(rc), e.message,
                   rc != BBF_OK && same(&a, &b) && r0 && r1 && !strcmp(r0, r1) ? "nothing stored" : "FAILED");
            ok &= rc != BBF_OK && same(&a, &b) && r0 && r1 && !strcmp(r0, r1) && j.nparts == 0; n++;
            bbf_free(r0); bbf_free(r1);
        }
    }
    CHECK(ok);
    /* nothing left behind: the same job stores normally afterwards */
    if (s) {
        long long d0 = transcript_docs(s);
        memset(&e, 0, sizeof e);
        CHECK(bb_ma_transcript_store(s, &sc, &j, t, &e) == BBF_OK && j.nparts == nparts && transcript_docs(s) == d0 + nparts);
        {   bb_ma_job back; char *l;
            CHECK(bb_ma_job_get(s, j.job_id, &back, &e) == BBF_OK && back.state == BB_MA_JOB_SUCCEEDED && back.ref_v == 1 && back.nparts == nparts);
            l = bb_ma_transcript_load(s, &sc, &back, &e); CHECK(l != NULL); bbf_free(l); }
        bbf_store_close(s);
    }
    free(t);
    return n;
}

/* ------------------------------------------------------------------ TX-02 / TX-05 */
static int tx02(stg_env *v) {
    static bb_ma_job j, k2;
    char ws[37], brand[37], cid[37], cid2[37], *t;
    bbf_scope sc;
    bbf_error e;
    bbf_store *s = fresh(v, "tx02", ws, brand, &sc);
    bb_rev_ref h0, h1;
    int n = 0, ok = 1;
    if (!s) { CHECK(0); return 0; }
    memset(&e, 0, sizeof e);
    printf("TX-02 approved content (canonical demotion inside the transaction)\n");
    CHECK(new_content(s, &sc, cid) && approve(s, &sc, cid) && effective(s, &sc, cid));
    fill_job(&j, ws, brand, cid);
    CHECK(bb_ma_job_put(s, &j, &e) == BBF_OK);
    t = gen(&j, 400);
    bb_ma_test_store_fault(BB_MA_FAULT_AFTER_PART, 0, 0);
    ok &= refused(s, &sc, &j, t, BBF_E_IO, NULL, "approved: fault after part 1 (demotion done in the tx)"); n++;
    CHECK(effective(s, &sc, cid));
    bb_ma_test_store_fault(BB_MA_FAULT_RECORD, -1, 0);
    ok &= refused(s, &sc, &j, t, BBF_E_IO, NULL, "approved: fault before the record"); n++;
    bb_ma_test_store_fault(BB_MA_FAULT_COMMIT, -1, 0);
    ok &= refused(s, &sc, &j, t, BBF_E_IO, NULL, "approved: fault instead of the commit"); n++;
    CHECK(effective(s, &sc, cid) && ok);
    head(s, cid, &h0);
    CHECK(bb_ma_transcript_store(s, &sc, &j, t, &e) == BBF_OK);
    head(s, cid, &h1);
    {   char q[200], *st; snprintf(q, sizeof q, "SELECT json_extract(data,'$.stage') FROM entity_head WHERE id='%s'", cid); st = stg_sql_text(s, q);
        printf("  approved: stored -> content rev %lld -> %lld, stage %s, approval effective %d\n", (long long)h0.rev, (long long)h1.rev, st ? st : "?", effective(s, &sc, cid));
        CHECK(h1.rev == h0.rev + 1 && st && !strcmp(st, "review") && !effective(s, &sc, cid)); bbf_free(st); }
    free(t);
    /* TX-05 stale-revision approval: the content was edited after approval (storage demoted it to review then) */
    printf("TX-05 content whose approval is stale (edited after approval)\n");
    CHECK(new_content(s, &sc, cid2) && approve(s, &sc, cid2));
    {
        bb_rev_ref r, out;
        char op[37], *aj;
        head(s, cid2, &r);
        CHECK(bb_entity_update(s, &sc, "content_item", cid2, r.rev, r.sha256, "{\"title\":\"edited after approval\",\"stage\":\"approved\"}", &out, op, &e) == BBF_OK);
        aj = bb_content_approval_state_json(s, &sc, cid2, &e);
        CHECK(aj && strstr(aj, "\"effective\":false") && strstr(aj, "stale"));
        bbf_free(aj);
        head(s, cid2, &h0);
        fill_job(&k2, ws, brand, cid2);
        t = gen(&k2, 400);
        CHECK(bb_ma_transcript_store(s, &sc, &k2, t, &e) == BBF_OK);
        head(s, cid2, &h1);
        printf("  stale approval: stored %d parts, content rev %lld -> %lld (unchanged)\n", k2.nparts, (long long)h0.rev, (long long)h1.rev);
        CHECK(h1.rev == h0.rev && !strcmp(h1.sha256, h0.sha256));
        n++;
        free(t);
    }
    bbf_store_close(s);
    return n;
}

/* ------------------------------------------------------------------ TX-03 / TX-04 */
static int tx03_04(stg_env *v) {
    static bb_ma_job j;
    char ws[37], brand[37], cs[37], cp[37], cf[37], *t;
    bbf_scope sc;
    bbf_error e;
    bbf_store *s = fresh(v, "tx03", ws, brand, &sc);
    bb_rev_ref r, out;
    int n = 0;
    if (!s) { CHECK(0); return 0; }
    memset(&e, 0, sizeof e);
    printf("TX-03 scheduled / published content (server-only states, written as a legacy fixture)\n");
    CHECK(new_content(s, &sc, cs) && approve(s, &sc, cs) && new_content(s, &sc, cp) && approve(s, &sc, cp));
    bb_stg_test_legacy_stage_writes(s, 1);
    head(s, cs, &r);
    CHECK(bb_entity_update(s, &sc, "content_item", cs, r.rev, r.sha256, "{\"title\":\"scheduled\",\"stage\":\"scheduled\"}", &out, NULL, &e) == BBF_OK);
    head(s, cp, &r);
    CHECK(bb_entity_update(s, &sc, "content_item", cp, r.rev, r.sha256, "{\"title\":\"published\",\"stage\":\"published\"}", &out, NULL, &e) == BBF_OK);
    bb_stg_test_legacy_stage_writes(s, 0);
    fill_job(&j, ws, brand, cs); CHECK(bb_ma_job_put(s, &j, &e) == BBF_OK); t = gen(&j, 400);
    CHECK(refused(s, &sc, &j, t, BBF_E_STATE, "publication_active", "scheduled content")); n++; free(t);
    fill_job(&j, ws, brand, cp); CHECK(bb_ma_job_put(s, &j, &e) == BBF_OK); t = gen(&j, 400);
    CHECK(refused(s, &sc, &j, t, BBF_E_STATE, "published_content_protected", "published content")); n++; free(t);
    printf("TX-04 forbidden / stale authority (linked workspace)\n");
    CHECK(new_content(s, &sc, cf));
    CHECK(bbf_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    CHECK(bb_store_set_authority(s, "viewer", 1, ACC, 0, &e) == BBF_OK);
    fill_job(&j, ws, brand, cf); CHECK(bb_ma_job_put(s, &j, &e) == BBF_OK); t = gen(&j, 400);
    CHECK(refused(s, &sc, &j, t, BBF_E_FORBIDDEN, "forbidden", "viewer role")); n++;
    CHECK(bb_store_set_authority(s, "owner", 0, ACC, bbf_unix_ms() - BB_AUTHORITY_MAX_AGE_MS - 1000, &e) == BBF_OK);
    CHECK(refused(s, &sc, &j, t, BBF_E_FORBIDDEN, "stale", "owner role cached longer than 7 days (stale)")); n++;
    CHECK(bb_store_set_authority(s, "owner", 1, ACC, 0, &e) == BBF_OK);
    {   snap a, b; long long d0 = transcript_docs(s); int nparts;
        snapshot(s, cf, &a);
        memset(&e, 0, sizeof e);
        CHECK(bb_ma_transcript_store(s, &sc, &j, t, &e) == BBF_OK);
        nparts = j.nparts;
        snapshot(s, cf, &b);
        printf("  owner (live): stored %d parts, outbox ops %lld -> %lld (one per part), content unchanged %d\n", nparts, a.ops, b.ops, !strcmp(a.content, b.content));
        CHECK(transcript_docs(s) == d0 + nparts && b.ops == a.ops + nparts && !strcmp(a.content, b.content)); }
    free(t);
    bbf_store_close(s);
    return n;
}

/* ------------------------------------------------------------------ TX-06 process death */
static int child(const char *mode, const char *root) {
    stg_env v;
    char ids[1200], *txt, ws[37] = "", brand[37] = "", cid[37] = "", job[37] = "";
    bbf_scope sc;
    bbf_error e;
    bbf_store *s;
    static bb_ma_job j;
    char *t;
    stg_env_reuse(&v, root);
    snprintf(ids, sizeof ids, "%s/ids.txt", root);
    txt = NULL;
    { size_t n = 0; if (bbf_read_file(ids, &txt, &n) != BBF_OK || !txt) return 2; }
    if (sscanf(txt, "%36s %36s %36s %36s", ws, brand, cid, job) != 4) return 3;
    bbf_free(txt);
    memset(&e, 0, sizeof e);
    if (!(s = bbf_store_open(&v.cfg, ws, &e))) return 4;
    stg_scope(s, brand, &sc);
    if (bb_ma_job_get(s, job, &j, &e) != BBF_OK) return 5;
    t = gen(&j, 400);
    if (!strcmp(mode, "crash_mid")) bb_ma_test_store_fault(BB_MA_FAULT_AFTER_PART, 2, 1);
    /* crash_commit: storage's own crash point (exit 77) armed only now, so it can fire only at this transaction's COMMIT
     * (the depth-1 commit; the record/index writes inside it are savepoint releases) and never while the store opened */
#if defined(_WIN32)
    if (!strcmp(mode, "crash_commit")) _putenv_s("BBF_CRASH_AT", "storage.tx.before_commit");
#else
    if (!strcmp(mode, "crash_commit")) setenv("BBF_CRASH_AT", "storage.tx.before_commit", 1);
#endif
    bb_ma_transcript_store(s, &sc, &j, t, &e);
    if (!strcmp(mode, "crash_mid") && bbf_store_tx_depth(s) > 0) { fflush(NULL); _Exit(77); }   /* killed with the tx open */
    return 6;   /* not reached when the crash happened */
}
static int tx06(stg_env *v) {
    static bb_ma_job j;
    char ws[37], brand[37], cid[37], ids[1300], line[200];
    bbf_scope sc;
    bbf_error e;
    bbf_store *s = fresh(v, "tx06", ws, brand, &sc);
    const char *modes[2] = { "crash_commit", "crash_mid" };
    int i, n = 0;
    if (!s) { CHECK(0); return 0; }
    memset(&e, 0, sizeof e);
    printf("TX-06 process death inside the transaction\n");
    CHECK(new_content(s, &sc, cid));
    fill_job(&j, ws, brand, cid);
    CHECK(bb_ma_job_put(s, &j, &e) == BBF_OK);
    snprintf(ids, sizeof ids, "%s/ids.txt", v->root);
    snprintf(line, sizeof line, "%s %s %s %s\n", ws, brand, cid, j.job_id);
    CHECK(bbf_write_file_atomic(ids, line, strlen(line)) == BBF_OK);
    for (i = 0; i < 2; i++) {
        snap a, b;
        char *r0, *r1;
        int rc;
        snapshot(s, cid, &a);
        r0 = record(s, j.job_id);
        bbf_store_close(s);
        rc = stg_child(g_self, modes[i], v->root, NULL);
        s = bbf_store_open(&v->cfg, ws, &e);   /* crash recovery (WAL) */
        CHECK(s != NULL);
        if (!s) { bbf_free(r0); return n; }
        snapshot(s, cid, &b);
        r1 = record(s, j.job_id);
        printf("  child %-13s exit %d: after reopen %s, record unchanged %d\n", modes[i], rc, same(&a, &b) ? "nothing of the set exists" : "PARTIAL", r0 && r1 && !strcmp(r0, r1));
        CHECK(rc == 77 && same(&a, &b) && r0 && r1 && !strcmp(r0, r1));
        bbf_free(r0); bbf_free(r1);
        n++;
    }
    bbf_store_close(s);
    return n;
}


/* ------------------------------------------------------------------ TX-07 post-commit pins + re-pin at open */
static bbf_pkgreg_commit_req reg_req(void) { bbf_pkgreg_commit_req q; memset(&q, 0, sizeof q); q.abi = 1; q.size = (uint32_t)sizeof q; return q; }
static bbf_pkgreg_installed_change reg_chg(void) { bbf_pkgreg_installed_change m; memset(&m, 0, sizeof m); m.abi = 1; m.size = (uint32_t)sizeof m; return m; }
static int reg_cx(const char *root, const bbf_pkgreg_installed_change *m) {
    bbf_error e;
    bbf_pkgreg *r;
    bbf_pkgreg_commit_req q = reg_req();
    int64_t rev = -1, nr = 0;
    int rc;
    memset(&e, 0, sizeof e);
    if (!(r = bbf_pkgreg_open(root, NULL, &e))) return e.code ? e.code : BBF_E_INTERNAL;
    bbf_free(bbf_pkgreg_get(r, &rev, &e));
    q.expected_rev = rev;
    rc = bbf_pkgreg_commit_ex(r, &q, m, &nr, &e);
    if (rc) printf("  registry commit: %s\n", e.message);
    bbf_pkgreg_close(r);
    return rc;
}
/* binds storage to <root>/packages and makes the four exact identities of a TX job installed members (valid set) */
static int reg_bind(const stg_env *v, int install) {
    char pk[BB_STG_PATH_MAX];
    const bb_ma_model_decl *md;
    const bb_ma_pin *p[4];
    int i;
    if (stg_bind_registry(v, pk, sizeof pk) != BBF_OK) return 0;
    if (!install) return 1;
    bb_ma_model_decls(&md);
    p[0] = bb_ma_dep_pin(0); p[1] = bb_ma_dep_pin(1); p[2] = bb_ma_dep_pin(2); p[3] = &md[0].pin;
    for (i = 0; i < 4; i++) {
        bbf_pkgreg_installed_change m = reg_chg();
        m.add_id = p[i]->package_id; m.add_version = p[i]->version;
        if (reg_cx(pk, &m) != BBF_OK) return 0;
    }
    { bbf_pkgreg_installed_change m = reg_chg(); m.mark_valid = 1; if (reg_cx(pk, &m) != BBF_OK) return 0; }
    return 1;
}
/* unreleased pins of holder content/cid in `state` ("verified" / "unverified") */
static int pins_in(bbf_store *s, const bbf_scope *sc, const char *cid, const char *state) {
    bbf_error e;
    char *t;
    cJSON *a, *x;
    int n = 0;
    memset(&e, 0, sizeof e);
    t = bbf_pin_list_json(s, sc, &e);
    a = t ? cJSON_Parse(t) : NULL;
    bbf_free(t);
    cJSON_ArrayForEach(x, a) {
        const cJSON *rel = cJSON_GetObjectItemCaseSensitive(x, "released_ms");
        if (!strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(x, "holder_id")) ? cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(x, "holder_id")) : "", cid) &&
            (!rel || cJSON_IsNull(rel)) && cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(x, "state")) &&
            !strcmp(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(x, "state")), state)) n++;
    }
    cJSON_Delete(a);
    return n;
}
/* the stored set verifies (R0a..R14 + identity) and its transcript_ref text; sha = compose digest */
static int set_ok(bbf_store *s, const bbf_scope *sc, const bb_ma_job *j, char sha[65], char **ref) {
    bbf_error e;
    char *t;
    memset(&e, 0, sizeof e);
    t = bb_ma_transcript_load_ex(s, sc, j, sha, &e);
    if (!t) printf("  load: %s\n", e.message);
    bbf_free(t);
    *ref = bb_ma_transcript_ref_json(j, &e);
    return t != NULL && *ref != NULL && j->nparts == 4 && j->state == BB_MA_JOB_SUCCEEDED;
}
/* reconcile twice: the first creates exactly `want` pins and leaves four verified, no unverified, message without a pin
 * note, revisions and transcript_ref unchanged; the second creates and writes nothing */
static int repin_ok(bbf_store *s, const bbf_scope *sc, const char *job_id, int want, const char *label) {
    static bb_ma_job a, b;
    bbf_error e;
    char sha0[65], sha1[65], *ref0 = NULL, *ref1 = NULL, *r0, *r1;
    long long revs0, revs1, rows1, rows2;
    snap x, y;
    int c1, c2, ok;
    memset(&e, 0, sizeof e);
    if (bb_ma_job_get(s, job_id, &a, &e) != BBF_OK) return 0;
    ok = set_ok(s, sc, &a, sha0, &ref0);
    revs0 = stg_sql_int(s, "SELECT count(*) FROM entity_revision");
    c1 = bb_ma_pins_reconcile(s, sc, &e);
    rows1 = stg_sql_int(s, "SELECT count(*) FROM package_pin");
    bb_ma_job_get(s, job_id, &b, &e);
    ok = ok && set_ok(s, sc, &b, sha1, &ref1) && !strcmp(sha0, sha1) && !strcmp(ref0, ref1);
    revs1 = stg_sql_int(s, "SELECT count(*) FROM entity_revision");
    snapshot(s, b.content_id, &x);
    r0 = record(s, job_id);
    c2 = bb_ma_pins_reconcile(s, sc, &e);
    rows2 = stg_sql_int(s, "SELECT count(*) FROM package_pin");
    snapshot(s, b.content_id, &y);
    r1 = record(s, job_id);
    ok = ok && c1 == want && c2 == 0 && revs0 == revs1 && rows1 == rows2 && same(&x, &y) && r0 && r1 && !strcmp(r0, r1) &&
         pins_in(s, sc, b.content_id, "verified") == 4 && pins_in(s, sc, b.content_id, "unverified") == 0 && strncmp(b.message, "pin ", 4) != 0;
    printf("  %-40s re-pin created %d (want %d), again %d; 4 verified %d; set + ref unchanged %d; message '%s' %s\n", label, c1, want, c2,
           pins_in(s, sc, b.content_id, "verified") == 4, ref0 && ref1 && !strcmp(ref0, ref1) && !strcmp(sha0, sha1), b.message, ok ? "ok" : "FAILED");
    bbf_free(ref0); bbf_free(ref1); bbf_free(r0); bbf_free(r1);
    return ok;
}
static int child_pin(const char *mode, const char *root) {
    stg_env v;
    char ids[1200], *txt = NULL, ws[37] = "", brand[37] = "", cid[37] = "", job[37] = "";
    bbf_scope sc;
    bbf_error e;
    bbf_store *s;
    static bb_ma_job j;
    char *t;
    size_t n = 0;
    int rc;
    stg_env_reuse(&v, root);
    if (!reg_bind(&v, 0)) return 2;
    snprintf(ids, sizeof ids, "%s/ids7.txt", root);
    if (bbf_read_file(ids, &txt, &n) != BBF_OK || !txt) return 2;
    if (sscanf(txt, "%36s %36s %36s %36s", ws, brand, cid, job) != 4) { bbf_free(txt); return 3; }
    bbf_free(txt);
    memset(&e, 0, sizeof e);
    if (!(s = bbf_store_open(&v.cfg, ws, &e))) return 4;
    stg_scope(s, brand, &sc);
    if (bb_ma_job_get(s, job, &j, &e) != BBF_OK) return 5;
    t = gen(&j, 400);
    if (!strcmp(mode, "pin_die_1")) bb_ma_test_pin_fault(0, 1);
    if (!strcmp(mode, "pin_die_4")) bb_ma_test_pin_fault(3, 1);
    /* pin_die_v1: storage's own crash point inside bbf_pin_add_verified after V1 (first pin committed pending) */
#if defined(_WIN32)
    if (!strcmp(mode, "pin_die_v1")) _putenv_s("BBF_CRASH_AT", "storage.pinv.after_commit");
#else
    if (!strcmp(mode, "pin_die_v1")) setenv("BBF_CRASH_AT", "storage.pinv.after_commit", 1);
#endif
    rc = bb_ma_transcript_store(s, &sc, &j, t, &e);
    free(t);
    if (rc == BBF_E_INTERRUPTED) { fflush(NULL); _Exit(77); }   /* killed after COMMIT, before the pin */
    return 6;
}
static int tx07(stg_env *v) {
    static bb_ma_job j;
    char ws[37], brand[37], cid[37], ids[1300], line[200], *t;
    bbf_scope sc;
    bbf_error e;
    bbf_store *s;
    int i, n = 0;
    const char *modes[3] = { "pin_die_1", "pin_die_4", "pin_die_v1" };
    const int left[3] = { 0, 3, 0 }, unv[3] = { 0, 0, 1 };
    printf("TX-07 post-commit pins and idempotent re-pin at workspace open\n");
    CHECK(reg_bind(v, 1));
    if (!(s = fresh(v, "tx07", ws, brand, &sc))) { CHECK(0); return 0; }
    memset(&e, 0, sizeof e);
    /* success path first: four verified pins, nothing to re-pin */
    CHECK(new_content(s, &sc, cid));
    fill_job(&j, ws, brand, cid);
    CHECK(bb_ma_job_put(s, &j, &e) == BBF_OK);
    t = gen(&j, 400);
    CHECK(bb_ma_transcript_store(s, &sc, &j, t, &e) == BBF_OK);
    free(t);
    printf("  store, no fault: %d verified pins, message '%s'\n", pins_in(s, &sc, cid, "verified"), j.message);
    CHECK(pins_in(s, &sc, cid, "verified") == 4 && !j.message[0]);
    CHECK(repin_ok(s, &sc, j.job_id, 0, "no fault")); n++;
    /* a refused pin at each position: committed, SUCCEEDED, named in the message */
    for (i = 0; i < 4; i++) {
        char lab[80];
        CHECK(new_content(s, &sc, cid));
        fill_job(&j, ws, brand, cid);
        CHECK(bb_ma_job_put(s, &j, &e) == BBF_OK);
        t = gen(&j, 400);
        bb_ma_test_pin_fault(i, 0);
        CHECK(bb_ma_transcript_store(s, &sc, &j, t, &e) == BBF_OK);
        free(t);
        { static bb_ma_job r; bb_ma_job_get(s, j.job_id, &r, &e);
          printf("  pin %d refused: state %s, %d parts, %d verified pins, record message '%s'\n", i + 1, r.state == BB_MA_JOB_SUCCEEDED ? "succeeded" : "OTHER",
                 r.nparts, pins_in(s, &sc, cid, "verified"), r.message);
          CHECK(r.state == BB_MA_JOB_SUCCEEDED && r.nparts == 4 && pins_in(s, &sc, cid, "verified") == 3 && strstr(r.message, "test fault: pin") != NULL); }
        snprintf(lab, sizeof lab, "pin %d refused", i + 1);
        CHECK(repin_ok(s, &sc, j.job_id, 1, lab)); n++;
    }
    /* process death after COMMIT */
    for (i = 0; i < 3; i++) {
        int rc;
        static bb_ma_job r;
        CHECK(new_content(s, &sc, cid));
        fill_job(&j, ws, brand, cid);
        CHECK(bb_ma_job_put(s, &j, &e) == BBF_OK);
        snprintf(ids, sizeof ids, "%s/ids7.txt", v->root);
        snprintf(line, sizeof line, "%s %s %s %s\n", ws, brand, cid, j.job_id);
        CHECK(bbf_write_file_atomic(ids, line, strlen(line)) == BBF_OK);
        bbf_store_close(s);
        rc = stg_child(g_self, modes[i], v->root, NULL);
        s = bbf_store_open(&v->cfg, ws, &e);
        if (!s) { CHECK(0); return n; }
        bb_ma_job_get(s, j.job_id, &r, &e);
        printf("  child %-11s exit %d: state %s, %d parts, %d verified + %d unverified pins\n", modes[i], rc, r.state == BB_MA_JOB_SUCCEEDED ? "succeeded" : "OTHER",
               r.nparts, pins_in(s, &sc, cid, "verified"), pins_in(s, &sc, cid, "unverified"));
        CHECK(rc == 77 && r.state == BB_MA_JOB_SUCCEEDED && r.nparts == 4 && pins_in(s, &sc, cid, "verified") == left[i] && pins_in(s, &sc, cid, "unverified") == unv[i]);
        CHECK(repin_ok(s, &sc, j.job_id, 4 - left[i], modes[i])); n++;
    }
    bb_ma_test_pin_fault(-1, 0);
    bbf_store_close(s);
    return n;
}

int main(int argc, char **argv) {
    static stg_env v;
    int nb, nr = 0, nc, np;
    setvbuf(stdout, NULL, _IONBF, 0);
    bbf_platform_init(NULL);
    g_self = stg_arg(argc, argv, 0) ? stg_arg(argc, argv, 0) : argv[0];
    bbf_sha256_hex("tx asset", 8, g_asha);
    if (argc == 3 && !strncmp(argv[1], "pin_", 4)) return child_pin(argv[1], stg_arg(argc, argv, 2));
    if (argc == 3) return child(argv[1], stg_arg(argc, argv, 2));
    stg_env_init(&v, "ma tx");
    nb = tx01(&v);
    nb += tx02(&v);
    nr += tx03_04(&v);
    nc = tx06(&v);
    np = tx07(&v);   /* last: binds the process to a package registry */
    bb_ma_test_store_fault(BB_MA_FAULT_NONE, 0, 0);
    printf("ma_tx boundaries=%d refusals=%d crashes=%d repins=%d\n", nb, nr, nc, np);
    return CHECK_DONE("ma_tx_test");
}
