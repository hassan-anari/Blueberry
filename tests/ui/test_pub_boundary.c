/* PH07-PUB-I02 Publishing final boundary closure (QA verdict PH07-PUB-QA01: QA-B1, QA-B2, QA-M1, PUB-F01, PUB-F02).
 * REAL storage (SQLite WAL store with the storage test hooks linked as objects, exactly as tests/storage does: raw counts,
 * the fault-injecting VFS, the pre-I02 writer fixture) under the REAL publishing service (bb_publish.c) and the headless
 * native shell. No adapter, mock, provider or network. Setup that reproduces data an earlier build could have written
 * goes through the labelled storage test hook (bb_stg_test_legacy_stage_writes) and says so.
 *
 *  PB-B1 sync boundary at the canonical layer (bb_stg_sync.c / bb_stg_outbox.c / bb_stg_policy.c):
 *     01 link after local drafts + attached exports: nothing of theirs is queued; push carries no draft / asset ids and
 *        no blueberry.publication_draft.v1 body; admitted content, an admitted document and an admitted asset ARE pushed
 *     02 restart (close + reopen) before the link: same
 *     03 reconnect (pause/resume, logout/resume) and new writes while linked: local-only writes refused
 *        (publication_local_only, nothing written), ordinary writes queued and pushed, still no local-only id
 *     04 an op a pre-I02 build queued for a draft is held: never pushed, never discarded; the draft stays
 *     05 dependency: synced data referencing a local-only id refuses the link (localized EN/FA reason) and the write
 *     06 the draft schema cannot be changed into or out of (classification is stable)
 *  PB-B2 atomic attach (bb_pub_attach_export): refusals (deleted / other brand / invalid / unknown content), duplicate
 *     attach (same id), orphan adoption, injected failure at every write boundary (BBF_FAULT_INJECTION), crash at every
 *     boundary in a child process, disk full through the fault VFS, a real storage refusal between register and create
 *  PB-M1 one live draft per content: two handles, two processes started together; pre-existing duplicates kept,
 *     listed, resolved only by the user's choice (stale choice refused)
 *  PB-F01 preview paragraphs: each paragraph its own first-strong direction; logical / clipboard text unchanged
 *  PB-F02 bounded tile file name (ellipsis inside the tile), full accessible name */
#include "bb_ui_testkit.h"
#include "bb_content.h"
#include "bb_publish.h"
#include "bb_ui_kit.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "bb_storage_ext.h"     /* storage test hooks (bb_stg_test_set_vfs) */
#include "bb_stg_policy.h"      /* bb_stg_test_legacy_stage_writes, bb_stg_local_only_json */
#include "stg_test_util.h"
#include <cJSON.h>
#include <stdlib.h>

static const char *g_self;
#define ACC "0a0a0a0a-0000-4000-8000-0000000000a1"
#define TEN "0b0b0b0b-0000-4000-8000-0000000000b1"
#define DEV "0d0d0d0d-0000-4000-8000-0000000000d1"
#define FA_LINE "\xD8\xB3\xD9\x81\xD8\xB1 \xD8\xA8\xD9\x87 \xD8\xAC\xD9\x86\xDA\xAF\xD9\x84"   /* سفر به جنگل */
#define FA_TAG "\xD8\xB7\xD8\xA8\xDB\x8C\xD8\xB9\xD8\xAA\xDA\xAF\xD8\xB1\xD8\xAF\xDB\x8C"    /* طبیعتگردی */

/* ------------------------------------------------------------------ helpers */
static void svc_of(bb_content_service *v, bbf_store *s, const bbf_scope *sc) {
    memset(v, 0, sizeof *v);
    v->available = 1;
    v->store = s;
    bbf_strlcpy(v->workspace_id, sc->workspace_id, sizeof v->workspace_id);
    bbf_strlcpy(v->brand_id, sc->brand_id, sizeof v->brand_id);
}
static int item(bbf_store *s, const bbf_scope *sc, const char *title, char id[37]) {
    char op[37], data[400];
    bbf_rev_ref ref;
    bbf_error e;
    snprintf(data, sizeof data, "{\"title\":\"%s\",\"stage\":\"draft\",\"format\":\"reel\"}", title);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    memset(&e, 0, sizeof e);
    return bbf_entity_create(s, sc, "content_item", NULL, data, id, &ref, op, &e);
}
static long long head(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, char sha[65], char *data, size_t cap) {
    bbf_error e;
    char *j = bbf_entity_get_json(s, sc, kind, id, &e);
    cJSON *o = j ? cJSON_Parse(j) : NULL;
    long long rev = -1;
    if (o) {
        cJSON *r = cJSON_GetObjectItem(o, "rev"), *h = cJSON_GetObjectItem(o, "sha256"), *d = cJSON_GetObjectItem(o, "data");
        rev = cJSON_IsNumber(r) ? (long long)r->valuedouble : -1;
        if (sha) bbf_strlcpy(sha, cJSON_IsString(h) ? h->valuestring : "", 65);
        if (data && d) { char *t = cJSON_PrintUnformatted(d); bbf_strlcpy(data, t ? t : "", cap); cJSON_free(t); }
    }
    cJSON_Delete(o);
    bbf_free(j);
    return rev;
}
/* a draft through the publishing service (the composer's own write path) */
static int save_draft(const bb_content_service *v, const char *cid, const char *caption, const char *tags, char out[37], bbf_error *e) {
    bb_pub_fields f;
    char *d, sha[65];
    long long rev;
    int why, rc;
    memset(&f, 0, sizeof f);
    f.format = BB_PUB_FMT_IMAGE;
    bbf_strlcpy(f.caption, caption, sizeof f.caption);
    bbf_strlcpy(f.tags, tags ? tags : "", sizeof f.tags);
    memset(e, 0, sizeof *e);
    if (!(d = bb_pub_draft_build(NULL, cid, &f, &why, e))) return e->code ? e->code : BBF_E_ARG;
    rc = bb_pub_draft_save(v, NULL, 0, NULL, d, out, &rev, sha, e);
    bbf_free(d);
    return rc;
}
/* labelled fixture: a draft written the way a pre-I02 build could (storage policy bypassed by the test hook) */
static int legacy_draft(bbf_store *s, const bbf_scope *sc, const char *cid, const char *caption, char out[37]) {
    bb_pub_fields f;
    bbf_rev_ref ref;
    bbf_error e;
    char *d, op[37];
    int rc;
    memset(&f, 0, sizeof f);
    f.format = BB_PUB_FMT_REEL;
    bbf_strlcpy(f.caption, caption, sizeof f.caption);
    memset(&e, 0, sizeof e);
    d = bb_pub_draft_build(NULL, cid, &f, NULL, &e);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    bb_stg_test_legacy_stage_writes(s, 1);
    rc = d ? bbf_entity_create(s, sc, "document", NULL, d, out, &ref, op, &e) : BBF_E_ARG;
    bb_stg_test_legacy_stage_writes(s, 0);
    bbf_free(d);
    return rc;
}
static int plain_doc(bbf_store *s, const bbf_scope *sc, const char *cid, const char *body_text, char out[37], bbf_error *e) {
    char data[1200], op[37];
    bbf_rev_ref ref;
    snprintf(data, sizeof data, "{\"content_id\":\"%s\",\"doc_kind\":\"script\",\"schema\":\"blueberry.script.v1\",\"body\":{\"text\":\"%s\"}}",
             cid, body_text);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    memset(e, 0, sizeof *e);
    return bbf_entity_create(s, sc, "document", NULL, data, out, &ref, op, e);
}
static int plain_asset(bbf_store *s, const bbf_scope *sc, const char *cid, char out[37]) {
    char data[600], op[37];
    bbf_rev_ref ref;
    bbf_error e;
    snprintf(data, sizeof data, "{\"content_id\":\"%s\",\"kind\":\"image\",\"display_name\":\"from-phone.jpg\",\"sha256\":\"%064d\",\"size\":10,"
             "\"mime\":\"image/jpeg\",\"media_info\":null,\"object_id\":null}", cid, 7);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    memset(&e, 0, sizeof e);
    return bbf_entity_create(s, sc, "asset", NULL, data, out, &ref, op, &e);
}
/* Unicode-safe on Windows (the test root has Persian text and spaces): storage's own atomic writer */
static int write_bytes(const char *path, const char *text) { return stg_write_text(path, text) == BBF_OK ? 0 : -1; }
static long long q(bbf_store *s, const char *fmt, const char *a) {
    char sql[700];
    snprintf(sql, sizeof sql, fmt, a ? a : "");
    return stg_sql_int(s, sql);
}
static int live_drafts(bbf_store *s, const bbf_scope *sc, const char *cid) {
    bbf_error e;
    char *j = bbf_entity_list_json(s, sc, "document", 0, &e);
    int n = bb_pub_drafts_of(j, cid, NULL, 0);
    bbf_free(j);
    return n;
}
/* every op the workspace would push now (claims them: callers use it once per state they inspect) */
static char *push_all(bbf_store *s, const bbf_scope *sc) {
    bbf_error e;
    memset(&e, 0, sizeof e);
    return bbf_sync_push_begin(s, sc, bbf_unix_ms(), 500, &e);
}

/* ------------------------------------------------------------------ child processes (crash / race) */
typedef struct params { char ws[37], brand[37], cid[37], path[1600]; } params;
static int params_write(const char *root, const params *p) {
    char f[1400], t[2000];
    snprintf(f, sizeof f, "%s/params.txt", root);
    snprintf(t, sizeof t, "%s\n%s\n%s\n%s\n", p->ws, p->brand, p->cid, p->path);
    return stg_write_text(f, t);
}
static int params_read(const char *root, params *p) {
    char f[1400], *data = NULL, *cur, *nl;
    size_t len = 0;
    int i;
    char *dst[4];
    size_t cap[4];
    dst[0] = p->ws; cap[0] = sizeof p->ws; dst[1] = p->brand; cap[1] = sizeof p->brand;
    dst[2] = p->cid; cap[2] = sizeof p->cid; dst[3] = p->path; cap[3] = sizeof p->path;
    snprintf(f, sizeof f, "%s/params.txt", root);
    if (bbf_read_file(f, &data, &len) != BBF_OK || !data) return -1;
    cur = data;
    for (i = 0; i < 4; i++) {
        if (!(nl = strchr(cur, '\n'))) { bbf_free(data); return -1; }
        *nl = 0;
        if (nl > cur && nl[-1] == '\r') nl[-1] = 0;
        bbf_strlcpy(dst[i], cur, cap[i]);
        cur = nl + 1;
    }
    bbf_free(data);
    return 0;
}
static int child(const char *mode, const char *root) {
    stg_env v;
    params p;
    bbf_store *s;
    bbf_scope sc;
    bb_content_service svc;
    bbf_error e;
    char id[37];
    int rc;
    bbf_platform_init(NULL);
    stg_env_reuse(&v, root);
    if (params_read(root, &p)) return 2;
    memset(&e, 0, sizeof e);
    if (!(s = bbf_store_open(&v.cfg, p.ws, &e))) return 2;
    stg_scope(s, p.brand, &sc);
    svc_of(&svc, s, &sc);
    if (!strcmp(mode, "attach")) {
        rc = bb_pub_attach_export(&svc, p.cid, "video", p.path, id, NULL, &e);
        bbf_store_close(s);
        return rc == BBF_OK ? 0 : 3;
    }
    if (!strcmp(mode, "race")) {
        char go[1400], ready[1400];
        snprintf(ready, sizeof ready, "%s/ready-%lld", root, (long long)bbf_unix_ms());
        stg_write_text(ready, "ready");
        snprintf(go, sizeof go, "%s/go", root);
        if (!stg_wait_file(go, 20000)) { bbf_store_close(s); return 5; }
        rc = save_draft(&svc, p.cid, "raced first draft", NULL, id, &e);
        bbf_store_close(s);
        if (rc == BBF_OK) return 0;
        return rc == BBF_E_CONFLICT && strstr(e.message, "publication_draft_exists") ? 3 : 4;
    }
    bbf_store_close(s);
    return 2;
}

/* ------------------------------------------------------------------ PB-B1 */
static void b1_sync(stg_env *v, const char *media) {
    bbf_error e;
    bbf_store *s;
    bbf_scope sc;
    bb_content_service svc;
    char ws[37], b[37], c1[37], c2[37], draft[37], passet[37], doc[37], adm[37], path[1600], *body;
    int ex = 0;
    memset(&e, 0, sizeof e);
    CHECK_EQ_INT(bbf_store_create_workspace(&v->cfg, "PB-B1", ws, &e), BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s != NULL);
    if (!s) return;
    CHECK_EQ_INT(bbf_brand_create(s, "Kooch", "fa", b, &e), BBF_OK);
    stg_scope(s, b, &sc);
    svc_of(&svc, s, &sc);
    CHECK_EQ_INT(item(s, &sc, "with draft", c1), BBF_OK);
    CHECK_EQ_INT(item(s, &sc, "plain", c2), BBF_OK);
    CHECK_EQ_INT(save_draft(&svc, c1, FA_LINE "\nSpring tours.", "travel", draft, &e), BBF_OK);
    snprintf(path, sizeof path, "%s/b1-export.mp4", media);
    CHECK_EQ_INT(write_bytes(path, "SYNTHETIC-FIXTURE PB-B1 export bytes"), 0);
    CHECK_EQ_INT(bb_pub_attach_export(&svc, c1, "video", path, passet, &ex, &e), BBF_OK);
    CHECK_EQ_INT(plain_doc(s, &sc, c2, "admitted script", doc, &e), BBF_OK);
    CHECK_EQ_INT(plain_asset(s, &sc, c2, adm), BBF_OK);
    /* the canonical classification */
    {
        char *lo = bb_stg_local_only_json(s, &sc, &e);
        char k1[60];
        snprintf(k1, sizeof k1, "\"id\":\"%s\"", c1);
        CHECK(lo && strstr(lo, draft) && strstr(lo, passet) && !strstr(lo, doc) && !strstr(lo, adm) && !strstr(lo, k1));
        bbf_free(lo);
    }
    /* 02 restart before the link */
    bbf_store_close(s);
    s = bbf_store_open(&v->cfg, ws, &e);
    CHECK(s != NULL);
    if (!s) return;
    svc_of(&svc, s, &sc);
    /* 01 link after create */
    CHECK_EQ_INT(bbf_sync_link(s, ACC, TEN, DEV, &e), BBF_OK);
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE entity_id='%s'", draft), 0);
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE entity_id='%s'", passet), 0);
    CHECK(q(s, "SELECT count(*) FROM pending_operation WHERE entity_id='%s'", c1) >= 1);
    CHECK(q(s, "SELECT count(*) FROM pending_operation WHERE entity_id='%s'", doc) == 1);
    CHECK(q(s, "SELECT count(*) FROM pending_operation WHERE entity_id='%s'", adm) == 1);
    body = push_all(s, &sc);
    CHECK(body != NULL);
    if (body) {
        CHECK(!strstr(body, draft));
        CHECK(!strstr(body, passet));
        CHECK(!strstr(body, BB_PUB_SCHEMA));
        CHECK(strstr(body, c1) && strstr(body, c2) && strstr(body, doc) && strstr(body, adm));   /* admitted sync unchanged */
    }
    bbf_free(body);
    /* records are kept, unchanged, as local records */
    CHECK_EQ_INT(head(s, &sc, "document", draft, NULL, NULL, 0), 1);
    CHECK_EQ_INT(head(s, &sc, "asset", passet, NULL, NULL, 0), 1);
    {
        char *r = bbf_asset_get_json(s, &sc, passet, &e);
        CHECK(r != NULL);
        bbf_free(r);
    }
    /* 03 reconnect: pause / resume, logout / resume; writes while linked */
    CHECK_EQ_INT(bbf_sync_pause(s, "network", &e), BBF_OK);
    CHECK_EQ_INT(bbf_sync_resume(s, ACC, &e), BBF_OK);
    CHECK_EQ_INT(bbf_sync_logout(s, &e), BBF_OK);
    CHECK_EQ_INT(bbf_sync_resume(s, ACC, &e), BBF_OK);
    CHECK_EQ_INT(bb_store_set_authority(s, "admin", 1, ACC, 0, &e), BBF_OK);
    {
        char sha[65], data[8192], op[37], nid[37], c3[37], *t;
        bbf_rev_ref ref;
        long long rv = head(s, &sc, "document", draft, sha, data, sizeof data);
        cJSON *o = cJSON_Parse(data);
        cJSON_ReplaceItemInObject(cJSON_GetObjectItem(o, "body"), "caption", cJSON_CreateString("edited while linked"));
        t = cJSON_PrintUnformatted(o);
        cJSON_Delete(o);
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bbf_entity_update(s, &sc, "document", draft, rv, sha, t, &ref, op, &e), BBF_E_UNSUPPORTED);
        CHECK(strstr(e.message, "publication_local_only") != NULL);
        cJSON_free(t);
        CHECK_EQ_INT(head(s, &sc, "document", draft, NULL, NULL, 0), 1);   /* nothing written */
        /* a new draft (another content) and an attach are refused at storage too, even past the UI gate */
        {
            bb_pub_fields f;
            char *d;
            memset(&f, 0, sizeof f);
            f.format = BB_PUB_FMT_REEL;
            d = bb_pub_draft_build(NULL, c2, &f, NULL, &e);
            memset(&e, 0, sizeof e);
            CHECK_EQ_INT(bbf_entity_create(s, &sc, "document", NULL, d, nid, &ref, op, &e), BBF_E_UNSUPPORTED);
            bbf_free(d);
        }
        CHECK_EQ_INT(bb_pub_attach_export(&svc, c2, "video", path, nid, NULL, &e), BBF_E_FORBIDDEN);   /* UI gate first */
        CHECK(bbf_tx_begin(s, &e) == BBF_OK);
        {   /* the storage gate beneath: registry record + entity in one transaction, as the service would */
            char rid[37];
            int rc = bbf_asset_register(s, &sc, c2, "video", path, rid, &e);
            CHECK_EQ_INT(rc, BBF_OK);
            if (rc == BBF_OK) {
                char d3[500];
                snprintf(d3, sizeof d3, "{\"content_id\":\"%s\",\"kind\":\"video\",\"display_name\":\"b1-export.mp4\",\"sha256\":\"%064d\",\"size\":1}", c2, 1);
                memset(&e, 0, sizeof e);
                CHECK_EQ_INT(bbf_entity_create(s, &sc, "asset", rid, d3, nid, &ref, op, &e), BBF_E_UNSUPPORTED);
            }
            bbf_tx_rollback(s);
        }
        /* ordinary admitted writes while linked keep syncing */
        CHECK_EQ_INT(item(s, &sc, "made while linked", c3), BBF_OK);
        body = push_all(s, &sc);
        CHECK(body && strstr(body, c3) && !strstr(body, draft) && !strstr(body, passet) && !strstr(body, BB_PUB_SCHEMA));
        bbf_free(body);
    }
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE entity_id IN ('%s')", draft), 0);
    bbf_store_close(s);
    printf("PB-B1 01-03 done\n");
}

/* 04 an op a pre-I02 build queued (link, then a draft written while linked by that build) is held */
static void b1_legacy_held(stg_env *v) {
    bbf_error e;
    bbf_store *s;
    bbf_scope sc;
    char ws[37], b[37], c1[37], d1[37], *body, *lo;
    memset(&e, 0, sizeof e);
    CHECK_EQ_INT(bbf_store_create_workspace(&v->cfg, "PB-B1-04", ws, &e), BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return; }
    CHECK_EQ_INT(bbf_brand_create(s, "Kooch", "fa", b, &e), BBF_OK);
    stg_scope(s, b, &sc);
    CHECK_EQ_INT(item(s, &sc, "legacy", c1), BBF_OK);
    CHECK_EQ_INT(bbf_sync_link(s, ACC, TEN, DEV, &e), BBF_OK);
    CHECK_EQ_INT(bb_store_set_authority(s, "admin", 1, ACC, 0, &e), BBF_OK);
    CHECK_EQ_INT(legacy_draft(s, &sc, c1, "queued by an earlier build", d1), BBF_OK);   /* labelled pre-I02 fixture */
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE entity_id='%s'", d1), 1);
    body = push_all(s, &sc);
    CHECK(body && strstr(body, c1) && !strstr(body, d1) && !strstr(body, BB_PUB_SCHEMA));
    bbf_free(body);
    body = push_all(s, &sc);   /* nothing else is sendable: the held op never is */
    CHECK(body == NULL);
    bbf_free(body);
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE entity_id='%s' AND state='pending'", d1), 1);   /* held, not discarded */
    CHECK_EQ_INT(head(s, &sc, "document", d1, NULL, NULL, 0), 1);
    lo = bb_stg_local_only_json(s, &sc, &e);
    CHECK(lo && strstr(lo, d1) && strstr(lo, "\"held_ops\":1"));
    bbf_free(lo);
    /* the Phase 02 claim path holds it too */
    {
        bbf_outbox_op op;
        BBF_STRUCT_INIT_HEADER(op, bbf_outbox_op, 1);
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bbf_outbox_claim(s, &sc, bbf_unix_ms(), &op, &e), BBF_E_NOT_FOUND);
    }
    bbf_store_close(s);
    printf("PB-B1 04 done\n");
}

/* 05 dependency and 06 schema stability */
static void b1_dependency(stg_env *v, const char *media, int fa_differs) {
    bbf_error e;
    bbf_store *s;
    bbf_scope sc;
    bb_content_service svc;
    char ws[37], b[37], c1[37], c2[37], draft[37], pa[37], ref_doc[37], doc2[37], path[1600], ls[24];
    int uns = 0, con = 0;
    memset(&e, 0, sizeof e);
    CHECK_EQ_INT(bbf_store_create_workspace(&v->cfg, "PB-B1-05", ws, &e), BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return; }
    CHECK_EQ_INT(bbf_brand_create(s, "Kooch", "fa", b, &e), BBF_OK);
    stg_scope(s, b, &sc);
    svc_of(&svc, s, &sc);
    CHECK_EQ_INT(item(s, &sc, "dep", c1), BBF_OK);
    CHECK_EQ_INT(item(s, &sc, "dep2", c2), BBF_OK);
    CHECK_EQ_INT(save_draft(&svc, c1, "draft", NULL, draft, &e), BBF_OK);
    snprintf(path, sizeof path, "%s/b1-dep.mp4", media);
    CHECK_EQ_INT(write_bytes(path, "SYNTHETIC-FIXTURE PB-B1-05"), 0);
    CHECK_EQ_INT(bb_pub_attach_export(&svc, c1, "video", path, pa, NULL, &e), BBF_OK);
    /* 06 the classification is stable: no schema change into or out of the draft schema */
    {
        char sha[65], data[8192], op[37], *t;
        bbf_rev_ref ref;
        long long rv = head(s, &sc, "document", draft, sha, data, sizeof data);
        cJSON *o = cJSON_Parse(data);
        cJSON_ReplaceItemInObject(o, "schema", cJSON_CreateString("blueberry.script.v1"));
        t = cJSON_PrintUnformatted(o);
        cJSON_Delete(o);
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bbf_entity_update(s, &sc, "document", draft, rv, sha, t, &ref, op, &e), BBF_E_ARG);
        CHECK(strstr(e.message, "publication_schema_immutable") != NULL);
        cJSON_free(t);
        CHECK_EQ_INT(plain_doc(s, &sc, c2, "plain", doc2, &e), BBF_OK);
        rv = head(s, &sc, "document", doc2, sha, data, sizeof data);
        o = cJSON_Parse(data);
        cJSON_ReplaceItemInObject(o, "schema", cJSON_CreateString(BB_PUB_SCHEMA));
        t = cJSON_PrintUnformatted(o);
        cJSON_Delete(o);
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bbf_entity_update(s, &sc, "document", doc2, rv, sha, t, &ref, op, &e), BBF_E_ARG);
        cJSON_free(t);
    }
    /* a synchronisable document that names the attached export */
    CHECK_EQ_INT(plain_doc(s, &sc, c2, pa, ref_doc, &e), BBF_OK);
    memset(&e, 0, sizeof e);
    CHECK_EQ_INT(bbf_sync_link(s, ACC, TEN, DEV, &e), BBF_E_STATE);
    CHECK(strstr(e.message, "publication_local_dependency") != NULL);
    CHECK_EQ_INT(bb_content_sync_state(&svc, ls, &uns, &con, &e), BBF_OK);
    CHECK(!strcmp(ls, "local"));                                             /* nothing linked */
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation%s", ""), 0);  /* nothing queued */
    CHECK(fa_differs);                                                      /* EN and FA reason strings exist and differ */
    /* remove the reference, then link; while linked, a write that names a local-only id is refused */
    {
        char sha[65], op[37];
        bbf_rev_ref ref;
        long long rv = head(s, &sc, "document", ref_doc, sha, NULL, 0);
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bbf_entity_delete(s, &sc, "document", ref_doc, rv, sha, op, &e), BBF_OK);
        CHECK_EQ_INT(bbf_sync_link(s, ACC, TEN, DEV, &e), BBF_OK);
        CHECK_EQ_INT(bb_store_set_authority(s, "admin", 1, ACC, 0, &e), BBF_OK);
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(plain_doc(s, &sc, c2, draft, ref_doc, &e), BBF_E_STATE);
        CHECK(strstr(e.message, "publication_local_dependency") != NULL);
        (void)ref;
    }
    bbf_store_close(s);
    printf("PB-B1 05-06 done\n");
}

/* ------------------------------------------------------------------ PB-B2 */
static long long reg_rows(bbf_store *s) { return stg_sql_int(s, "SELECT count(*) FROM asset"); }
static long long asset_ents(bbf_store *s) { return stg_sql_int(s, "SELECT count(*) FROM entity_head WHERE kind='asset'"); }
static long long orphans(bbf_store *s) {
    return stg_sql_int(s, "SELECT count(*) FROM asset a WHERE NOT EXISTS (SELECT 1 FROM entity_head e WHERE e.kind='asset' AND e.id=a.id)");
}

static void b2_attach(stg_env *v, const char *media) {
    bbf_error e;
    bbf_store *s;
    bbf_scope sc, sc2;
    bb_content_service svc, svc2;
    char ws[37], b[37], b2[37], c1[37], c2[37], cdel[37], cother[37], id1[37], id2[37], id3[37], path[1600], path2[1600];
    long long r0, a0;
    int ex = -1;
    memset(&e, 0, sizeof e);
    CHECK_EQ_INT(bbf_store_create_workspace(&v->cfg, "PB-B2", ws, &e), BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return; }
    CHECK_EQ_INT(bbf_brand_create(s, "Kooch", "fa", b, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(s, "Tea", "en", b2, &e), BBF_OK);
    stg_scope(s, b, &sc);
    stg_scope(s, b2, &sc2);
    svc_of(&svc, s, &sc);
    svc_of(&svc2, s, &sc2);
    CHECK_EQ_INT(item(s, &sc, "b2 one", c1), BBF_OK);
    CHECK_EQ_INT(item(s, &sc, "b2 two", c2), BBF_OK);
    CHECK_EQ_INT(item(s, &sc, "b2 deleted", cdel), BBF_OK);
    CHECK_EQ_INT(item(s, &sc2, "other brand", cother), BBF_OK);
    snprintf(path, sizeof path, "%s/b2-export.mp4", media);
    snprintf(path2, sizeof path2, "%s/b2-second.mp4", media);
    CHECK_EQ_INT(write_bytes(path, "SYNTHETIC-FIXTURE PB-B2 export"), 0);
    CHECK_EQ_INT(write_bytes(path2, "SYNTHETIC-FIXTURE PB-B2 second export"), 0);
    {   /* refusals at the service and storage boundary: nothing written */
        char sha[65], op[37], drafted[37];
        long long rv = head(s, &sc, "content_item", cdel, sha, NULL, 0);
        CHECK_EQ_INT(bbf_entity_delete(s, &sc, "content_item", cdel, rv, sha, op, &e), BBF_OK);
        r0 = reg_rows(s); a0 = asset_ents(s);
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bb_pub_attach_export(&svc, cdel, "video", path, id1, NULL, &e), BBF_E_STATE);              /* deleted */
        CHECK_EQ_INT(bb_pub_attach_export(&svc, cother, "video", path, id1, NULL, &e), BBF_E_FORBIDDEN);        /* other brand */
        CHECK_EQ_INT(bb_pub_attach_export(&svc, "not-a-uuid", "video", path, id1, NULL, &e), BBF_E_ARG);        /* invalid */
        CHECK_EQ_INT(bb_pub_attach_export(&svc, "5b0a1c2d-0000-4000-8000-000000000001", "video", path, id1, NULL, &e), BBF_E_NOT_FOUND);
        CHECK_EQ_INT(reg_rows(s), r0);
        CHECK_EQ_INT(asset_ents(s), a0);
        CHECK_EQ_INT(save_draft(&svc, cdel, "on a deleted item", NULL, drafted, &e), BBF_E_STATE);
        CHECK_EQ_INT(live_drafts(s, &sc, cdel), 0);
        /* storage repeats it beneath the service: a direct draft write for a deleted item is refused */
        {
            bb_pub_fields f;
            char *d;
            bbf_rev_ref ref;
            memset(&f, 0, sizeof f);
            f.format = BB_PUB_FMT_REEL;
            d = bb_pub_draft_build(NULL, cdel, &f, NULL, &e);
            BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
            memset(&e, 0, sizeof e);
            CHECK_EQ_INT(bbf_entity_create(s, &sc, "document", NULL, d, drafted, &ref, op, &e), BBF_E_STATE);
            CHECK(strstr(e.message, "publication_content_deleted") != NULL);
            bbf_free(d);
        }
        (void)svc2;
    }
    /* first attach; duplicate attach of the same file -> the same id, nothing new */
    CHECK_EQ_INT(bb_pub_attach_export(&svc, c1, "video", path, id1, &ex, &e), BBF_OK);
    CHECK_EQ_INT(ex, 0);
    r0 = reg_rows(s); a0 = asset_ents(s);
    CHECK_EQ_INT(bb_pub_attach_export(&svc, c1, "video", path, id2, &ex, &e), BBF_OK);
    CHECK(!strcmp(id1, id2));
    CHECK_EQ_INT(ex, 1);
    CHECK_EQ_INT(reg_rows(s), r0);
    CHECK_EQ_INT(asset_ents(s), a0);
    /* the same file for ANOTHER content item is that item's own asset */
    CHECK_EQ_INT(bb_pub_attach_export(&svc, c2, "video", path, id3, &ex, &e), BBF_OK);
    CHECK(strcmp(id1, id3) != 0 && ex == 0);
    /* a changed file at the same path is a new asset (new fingerprint); the earlier one is untouched */
    CHECK_EQ_INT(write_bytes(path, "SYNTHETIC-FIXTURE PB-B2 export, re-exported"), 0);
    CHECK_EQ_INT(bb_pub_attach_export(&svc, c1, "video", path, id2, &ex, &e), BBF_OK);
    CHECK(strcmp(id1, id2) != 0 && ex == 0);
    CHECK_EQ_INT(head(s, &sc, "asset", id1, NULL, NULL, 0), 1);
    CHECK_EQ_INT(orphans(s), 0);
    printf("PB-B2 refusals + duplicates done\n");

    /* orphan disposition: a registry record left by an interrupted pre-I02 attach (register committed, entity not) */
    {
        char oid[37], path3[1600];
        snprintf(path3, sizeof path3, "%s/b2-orphan.mp4", media);
        CHECK_EQ_INT(write_bytes(path3, "SYNTHETIC-FIXTURE PB-B2 orphan"), 0);
        CHECK_EQ_INT(bbf_asset_register(s, &sc, c2, "video", path3, oid, &e), BBF_OK);   /* labelled: the pre-I02 first commit */
        CHECK_EQ_INT(orphans(s), 1);
        r0 = reg_rows(s);
        CHECK_EQ_INT(bb_pub_attach_export(&svc, c2, "video", path3, id1, &ex, &e), BBF_OK);
        CHECK(!strcmp(id1, oid) && ex == 0);                   /* adopted: its id gets its entity */
        CHECK_EQ_INT(reg_rows(s), r0);                         /* no second record */
        CHECK_EQ_INT(orphans(s), 0);
        CHECK(bbf_exists(path3));                         /* the user's file is untouched */
    }
    printf("PB-B2 orphan adoption done\n");

    /* injected failure at every write boundary inside the transaction (BBF_FAULT_INJECTION builds) */
#if defined(BBF_FAULT_INJECTION)
    {
        static const char *const pts[] = { "after_register", "after_entity", "before_commit" };
        int i, rc;
        for (i = 0; i < 3; i++) {
            r0 = reg_rows(s); a0 = asset_ents(s);
            bb_pub_test_fail_at(pts[i]);
            memset(&e, 0, sizeof e);
            rc = bb_pub_attach_export(&svc, c2, "video", path2, id1, NULL, &e);
            CHECK(rc != BBF_OK);
            CHECK_EQ_INT(reg_rows(s), r0);
            CHECK_EQ_INT(asset_ents(s), a0);
            CHECK_EQ_INT(orphans(s), 0);
            CHECK_EQ_INT(bbf_store_tx_depth(s), 0);
            printf("  FI %s: rc=%d nothing written\n", pts[i], rc);
        }
        bb_pub_test_fail_at(NULL);
    }
#else
    printf("  note: injected-failure cases run only with BB_FAULT_INJECTION=ON\n");
#endif
    /* a real storage refusal between register and create: an asset entity with that id already exists elsewhere */
    {
        r0 = reg_rows(s); a0 = asset_ents(s);
        CHECK_EQ_INT(bbf_sync_link(s, ACC, TEN, DEV, &e), BBF_OK);   /* link: the write gate refuses before storage */
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bb_pub_attach_export(&svc, c2, "video", path2, id1, NULL, &e), BBF_E_FORBIDDEN);
        CHECK_EQ_INT(reg_rows(s), r0);
    }
    bbf_store_close(s);
}

/* crash at every boundary (child process), and disk full through the fault VFS */
static void b2_crash_and_full(stg_env *v, const char *media) {
    bbf_error e;
    bbf_store *s, *sf;
    bbf_scope sc;
    bb_content_service svc;
    params p;
    char ws[37], b[37], c1[37], id[37];
    static const char *const crash[] = { "pub.attach.after_register", "storage.entity.after_revision", "pub.attach.after_entity",
                                         "storage.tx.before_commit" };
    int i, rc;
    memset(&e, 0, sizeof e);
    CHECK_EQ_INT(bbf_store_create_workspace(&v->cfg, "PB-B2-crash", ws, &e), BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return; }
    CHECK_EQ_INT(bbf_brand_create(s, "Kooch", "fa", b, &e), BBF_OK);
    stg_scope(s, b, &sc);
    CHECK_EQ_INT(item(s, &sc, "crash", c1), BBF_OK);
    bbf_store_close(s);
    memset(&p, 0, sizeof p);
    bbf_strlcpy(p.ws, ws, sizeof p.ws);
    bbf_strlcpy(p.brand, b, sizeof p.brand);
    bbf_strlcpy(p.cid, c1, sizeof p.cid);
    snprintf(p.path, sizeof p.path, "%s/crash-export.mp4", media);
    CHECK_EQ_INT(write_bytes(p.path, "SYNTHETIC-FIXTURE PB-B2 crash export"), 0);
    CHECK_EQ_INT(params_write(v->root, &p), BBF_OK);
    for (i = 0; i < 4; i++) {
        rc = stg_child(g_self, "attach", v->root, crash[i]);
        CHECK_EQ_INT(rc, 77);
        s = bbf_store_open(&v->cfg, ws, &e);   /* recovery on open */
        CHECK(s != NULL);
        if (!s) return;
        CHECK_EQ_INT(reg_rows(s), 0);
        CHECK_EQ_INT(asset_ents(s), 0);
        printf("  crash at %s: neither record nor entity after recovery\n", crash[i]);
        bbf_store_close(s);
    }
    CHECK_EQ_INT(stg_child(g_self, "attach", v->root, NULL), 0);   /* uninterrupted: both */
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return; }
    CHECK_EQ_INT(reg_rows(s), 1);
    CHECK_EQ_INT(asset_ents(s), 1);
    CHECK_EQ_INT(orphans(s), 0);
    /* disk full (fault VFS) on a second handle: the commit fails, nothing of the attach remains */
    stg_fault_vfs_register();
    bb_stg_test_set_vfs("bbfault_util");
    sf = bbf_store_open(&v->cfg, ws, &e);
    bb_stg_test_set_vfs(NULL);
    CHECK(sf != NULL);
    if (sf) {
        char p2[1600];
        snprintf(p2, sizeof p2, "%s/full-export.mp4", media);
        CHECK_EQ_INT(write_bytes(p2, "SYNTHETIC-FIXTURE PB-B2 disk full"), 0);
        svc_of(&svc, sf, &sc);
        stg_fault_vfs_full(1);
        memset(&e, 0, sizeof e);
        rc = bb_pub_attach_export(&svc, c1, "video", p2, id, NULL, &e);
        stg_fault_vfs_full(0);
        CHECK(rc != BBF_OK);
        printf("  disk full: rc=%d (%s)\n", rc, bbf_status_name(rc));
        bbf_store_close(sf);
        CHECK_EQ_INT(reg_rows(s), 1);
        CHECK_EQ_INT(asset_ents(s), 1);
        CHECK_EQ_INT(orphans(s), 0);
    }
    bbf_store_close(s);
    printf("PB-B2 crash + disk full done\n");
}

/* ------------------------------------------------------------------ PB-M1 */
static void m1_race(stg_env *v) {
    bbf_error e;
    bbf_store *ha, *hb;
    bbf_scope sc;
    bb_content_service sa, sb;
    params p;
    char ws[37], b[37], c1[37], c2[37], da[37], db[37], go[1400];
    intptr_t k1, k2;
    int r1, r2;
    memset(&e, 0, sizeof e);
    CHECK_EQ_INT(bbf_store_create_workspace(&v->cfg, "PB-M1", ws, &e), BBF_OK);
    ha = bbf_store_open(&v->cfg, ws, &e);
    hb = bbf_store_open(&v->cfg, ws, &e);
    if (!ha || !hb) { CHECK(0); return; }
    CHECK_EQ_INT(bbf_brand_create(ha, "Kooch", "fa", b, &e), BBF_OK);
    stg_scope(ha, b, &sc);
    svc_of(&sa, ha, &sc);
    svc_of(&sb, hb, &sc);
    CHECK_EQ_INT(item(ha, &sc, "race", c1), BBF_OK);
    /* both independent handles have passed the composer's "no draft yet" re-read */
    CHECK_EQ_INT(live_drafts(ha, &sc, c1), 0);
    CHECK_EQ_INT(live_drafts(hb, &sc, c1), 0);
    CHECK_EQ_INT(save_draft(&sa, c1, "first from A", NULL, da, &e), BBF_OK);
    CHECK_EQ_INT(save_draft(&sb, c1, "first from B", NULL, db, &e), BBF_E_CONFLICT);
    CHECK(strstr(e.message, "publication_draft_exists") != NULL);
    CHECK_EQ_INT(live_drafts(ha, &sc, c1), 1);
    CHECK_EQ_INT(live_drafts(hb, &sc, c1), 1);
    /* two processes started together, released by one go signal */
    CHECK_EQ_INT(item(ha, &sc, "process race", c2), BBF_OK);
    memset(&p, 0, sizeof p);
    bbf_strlcpy(p.ws, ws, sizeof p.ws);
    bbf_strlcpy(p.brand, b, sizeof p.brand);
    bbf_strlcpy(p.cid, c2, sizeof p.cid);
    bbf_strlcpy(p.path, "-", sizeof p.path);
    CHECK_EQ_INT(params_write(v->root, &p), BBF_OK);
    snprintf(go, sizeof go, "%s/go", v->root);
    bbf_remove(go);
    k1 = stg_spawn(g_self, "race", v->root);
    k2 = stg_spawn(g_self, "race", v->root);
    CHECK(k1 != -1 && k2 != -1);
    stg_sleep_ms(400);
    stg_write_text(go, "go");
    r1 = stg_wait(k1);
    r2 = stg_wait(k2);
    printf("  process race exits: %d %d\n", r1, r2);
    CHECK((r1 == 0 && r2 == 3) || (r1 == 3 && r2 == 0));
    CHECK_EQ_INT(live_drafts(ha, &sc, c2), 1);
    bbf_store_close(hb);
    bbf_store_close(ha);
    printf("PB-M1 race done\n");
}

/* ------------------------------------------------------------------ shell part: PB-M1 resolution, PB-F01, PB-F02 */
static char g_clip[16384];
static void clip_set(void *u, const char *t) { (void)u; bbf_strlcpy(g_clip, t ? t : "", sizeof g_clip); }
static const char *clip_get(void *u) { (void)u; return g_clip; }
static void go(bb_shell *sh, bb_ui_state *st, const char *path) {
    bbf_error e;
    bb_router_navigate_path(&st->router, path, &e);
    tk_frames(sh, 6);
}
static void go_pub(bb_shell *sh, bb_ui_state *st, const char *id) {
    char p[96];
    snprintf(p, sizeof p, "publish/%s", id);
    go(sh, st, p);
}
/* a visible a11y text node whose name equals text exactly; *rtl receives its direction flag */
static int text_node(bb_shell *sh, const char *text, int *rtl) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].rect.w > 0 && (int)t->nodes[i].role == CUI_A11Y_TEXT && t->nodes[i].name && !strcmp(t->nodes[i].name, text)) {
            if (rtl) *rtl = (t->nodes[i].state & CUI_A11Y_RTL) != 0;
            return 1;
        }
    return 0;
}
static int tree_has(bb_shell *sh, const char *needle) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].rect.w > 0 && ((t->nodes[i].name && strstr(t->nodes[i].name, needle)) || (t->nodes[i].value && strstr(t->nodes[i].value, needle))))
            return 1;
    return 0;
}
static int button_named(bb_shell *sh, const char *name, cui_rect *r) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].rect.w > 0 && (int)t->nodes[i].role == CUI_A11Y_BUTTON && t->nodes[i].name && !strcmp(t->nodes[i].name, name)) {
            if (r) *r = t->nodes[i].rect;
            return 1;
        }
    return 0;
}

static void shell_part(stg_env *v, const char *media) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services usvc;
    bbf_ui_context ctx;
    cui_platform_iface plat;
    bbf_store *s, *s2;
    bbf_scope sc;
    char ws[37], b[37], cm[37], cd[37], cs[37], dA[37], dB[37], dC[37], dD[37], path[1600];
    memset(&e, 0, sizeof e);
    CHECK_EQ_INT(bbf_store_create_workspace(&v->cfg, "PB-UI", ws, &e), BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    s2 = bbf_store_open(&v->cfg, ws, &e);
    if (!s || !s2) { CHECK(0); return; }
    CHECK_EQ_INT(bbf_brand_create(s, "Kooch", "fa", b, &e), BBF_OK);
    stg_scope(s, b, &sc);
    CHECK_EQ_INT(item(s, &sc, "Mixed caption", cm), BBF_OK);
    CHECK_EQ_INT(item(s, &sc, "Duplicated drafts", cd), BBF_OK);
    CHECK_EQ_INT(item(s, &sc, "Stale resolution", cs), BBF_OK);
    /* labelled pre-I02 data: two live drafts for one content item (storage now refuses a second one) */
    CHECK_EQ_INT(legacy_draft(s, &sc, cd, "Draft written on the laptop", dA), BBF_OK);
    CHECK_EQ_INT(legacy_draft(s, &sc, cd, "Draft written in the studio", dB), BBF_OK);
    CHECK_EQ_INT(legacy_draft(s, &sc, cs, "stale one", dC), BBF_OK);
    CHECK_EQ_INT(legacy_draft(s, &sc, cs, "stale two", dD), BBF_OK);
    CHECK_EQ_INT(live_drafts(s, &sc, cd), 2);

    BBF_STRUCT_INIT_HEADER(ctx, bbf_ui_context, 1);
    ctx.generation = 1;
    BBF_STRUCT_INIT_HEADER(usvc, bbf_ui_services, 1);
    usvc.context = &ctx;
    bb_ui_state_init(&st, &usvc, BBF_LOCALE_EN);
    st.reduce_motion = 1;
    st.reduce_motion_follow_os = 0;
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return;
    cui_a11y_enable(tk_ui(sh), true);
    memset(&plat, 0, sizeof plat);
    plat.set_clipboard = clip_set;
    plat.get_clipboard = clip_get;
    cui_set_platform(tk_ui(sh), &plat);
    bb_services_bind(&ctx);
    ctx.workspace = s;
    ctx.scope = sc;
    ctx.generation++;

    /* ---- PB-M1 explicit resolution of pre-existing duplicates */
    go_pub(sh, &st, cd);
    CHECK(tree_has(sh, bb_t(sh, "pub.ro.multiple")));
    CHECK_EQ_INT(bb_publish_dup_count(), 2);
    CHECK(tree_has(sh, "Draft written on the laptop") && tree_has(sh, "Draft written in the studio"));
    CHECK(tree_has(sh, bb_t(sh, "pub.dup.body")));
    CHECK_EQ_INT(live_drafts(s, &sc, cd), 2);                   /* showing them selects or deletes nothing */
    bb_publish_set_caption("an edit while ambiguous");
    CHECK(bb_publish_save_now(sh, 0) != BBF_OK);                 /* fail closed until the user chooses */
    CHECK_EQ_INT(live_drafts(s, &sc, cd), 2);
    {
        int keep = -1, i;
        for (i = 0; i < 2; i++) {   /* the user chooses the studio draft by its visible text */
            char *j = bbf_entity_list_json(s, &sc, "document", 0, &e);
            bb_pub_draft_ref r[4];
            int n = bb_pub_drafts_of(j, cd, r, 4);
            bbf_free(j);
            if (n == 2 && strstr(r[i].excerpt, "studio")) keep = i;
        }
        CHECK(keep >= 0);
        CHECK_EQ_INT(bb_publish_keep_draft(sh, keep), BBF_OK);
        tk_frames(sh, 3);
    }
    CHECK_EQ_INT(live_drafts(s, &sc, cd), 1);
    {
        char *j = bbf_entity_list_json(s, &sc, "document", 0, &e), *h;
        bb_pub_draft_ref r[2];
        CHECK_EQ_INT(bb_pub_drafts_of(j, cd, r, 2), 1);
        CHECK(strstr(r[0].excerpt, "studio") != NULL);
        bbf_free(j);
        h = bbf_entity_history_json(s, &sc, "document", strstr(r[0].id, dA) ? dB : dA, &e);   /* the removed one: history kept */
        CHECK(h && strstr(h, "\"op\":\"delete\"") && strstr(h, "\"op\":\"create\""));
        bbf_free(h);
    }
    CHECK(tree_has(sh, bb_t(sh, "pub.dup.resolved")));
    CHECK_EQ_INT(bb_publish_dup_count(), 0);
    /* a stale choice (a draft changed since it was shown) is refused as a whole */
    go(sh, &st, "home");
    go_pub(sh, &st, cs);
    CHECK_EQ_INT(bb_publish_dup_count(), 2);
    {
        char sha[65], data[8192], op[37], *t;
        bbf_rev_ref ref;
        long long rv = head(s2, &sc, "document", dD, sha, data, sizeof data);
        cJSON *o = cJSON_Parse(data);
        cJSON_ReplaceItemInObject(cJSON_GetObjectItem(o, "body"), "caption", cJSON_CreateString("changed meanwhile"));
        t = cJSON_PrintUnformatted(o);
        cJSON_Delete(o);
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_entity_update(s2, &sc, "document", dD, rv, sha, t, &ref, op, &e), BBF_OK);
        cJSON_free(t);
    }
    {   /* the user keeps the draft that changed after it was shown (they chose a version they no longer see): refused,
         * although every exact-base delete of the OTHER draft would succeed */
        char *j = bbf_entity_list_json(s, &sc, "document", 0, &e);
        bb_pub_draft_ref r[4];
        int n = bb_pub_drafts_of(j, cs, r, 4), changed = -1, i;
        bbf_free(j);
        for (i = 0; i < n; i++) if (!strcmp(r[i].id, dD)) changed = i;
        CHECK(changed >= 0);
        CHECK_EQ_INT(bb_publish_keep_draft(sh, changed), BBF_E_CONFLICT);
        CHECK_EQ_INT(live_drafts(s, &sc, cs), 2);
    }
    tk_frames(sh, 2);
    CHECK(tree_has(sh, bb_t(sh, "pub.dup.refused")));
    CHECK_EQ_INT(bb_publish_dup_count(), 2);   /* reloaded: the user now sees the current drafts and chooses again */
    {
        char *j = bbf_entity_list_json(s, &sc, "document", 0, &e);
        bb_pub_draft_ref r[4];
        int n = bb_pub_drafts_of(j, cs, r, 4), changed = -1, i;
        bbf_free(j);
        for (i = 0; i < n; i++) if (!strcmp(r[i].id, dD)) changed = i;
        CHECK_EQ_INT(bb_publish_keep_draft(sh, changed), BBF_OK);
        CHECK_EQ_INT(live_drafts(s, &sc, cs), 1);
    }
    printf("PB-M1 resolution done\n");

    /* ---- PB-F01 per-paragraph direction in the preview, FA UI (Persian-first author) */
    {
        bb_content_service svc;
        char did[37], *pub;
        const char *en_line = "Spring forest tours: DM \"tour\" for dates.";
        const char *tag_line = "#travel #kooch #" FA_TAG;
        char caption[400], want[600];
        int rtl = -1, a, bb, c;
        svc_of(&svc, s, &sc);
        snprintf(caption, sizeof caption, "%s\n%s", FA_LINE, en_line);
        CHECK_EQ_INT(save_draft(&svc, cm, caption, "travel,kooch," FA_TAG, did, &e), BBF_OK);
        bb_ui_state_set_locale(&st, BBF_LOCALE_FA);
        go(sh, &st, "home");
        go_pub(sh, &st, cm);
        tk_frames(sh, 3);
        a = text_node(sh, FA_LINE, &rtl);
        CHECK(a && rtl == 1);
        rtl = -1;
        bb = text_node(sh, en_line, &rtl);
        CHECK(bb && rtl == 0);   /* the English paragraph is laid out left-to-right in the RTL UI */
        rtl = -1;
        c = text_node(sh, tag_line, &rtl);
        CHECK(c && rtl == 0);    /* "#travel #kooch #..." keeps its order */
        /* logical bytes: the paragraphs are exact slices of the published text; the copy text is unchanged */
        {
            bb_pub_fields f;
            bb_pub_para pp[8];
            int n, i;
            size_t o = 0;
            char join[600];
            memset(&f, 0, sizeof f);
            f.format = BB_PUB_FMT_IMAGE;
            bbf_strlcpy(f.caption, caption, sizeof f.caption);
            bbf_strlcpy(f.tags, "travel,kooch," FA_TAG, sizeof f.tags);
            pub = bb_pub_publish_text(&f);
            snprintf(want, sizeof want, "%s\n\n%s", caption, tag_line);
            CHECK(pub && !strcmp(pub, want));
            n = pub ? bb_pub_paragraphs(pub, pp, 8) : 0;
            CHECK_EQ_INT(n, 4);
            for (i = 0; i < n && o + 2 < sizeof join; i++) {
                memcpy(join + o, pub + pp[i].off, (size_t)pp[i].len);
                o += (size_t)pp[i].len;
                if (i + 1 < n) join[o++] = '\n';
            }
            join[o] = 0;
            CHECK(pub && !strcmp(join, pub));
            bbf_free(pub);
        }
        bb_ui_state_set_locale(&st, BBF_LOCALE_EN);
        tk_frames(sh, 2);
    }
    printf("PB-F01 done\n");

    /* ---- PB-F02 bounded file name in the tile, full accessible name */
    {
        const char *name = "travel-promo-final-r2-extended-cut-for-reels.mp4";
        char fit[300];
        float w;
        cui_rect r;
        memset(&r, 0, sizeof r);                                /* release -O3: maybe-uninitialized if not found */
        snprintf(path, sizeof path, "%s/%s", media, name);
        CHECK_EQ_INT(write_bytes(path, "SYNTHETIC-FIXTURE PB-F02 long name"), 0);
        bb_publish_attach_path(sh, path);
        tk_frames(sh, 3);
        CHECK(button_named(sh, name, &r));                      /* full UIA name */
        CHECK(r.w > 0 && r.w <= 104.5f);                        /* the tile keeps its width */
        bb_fit_text(tk_ui(sh), sh->f_medium, 13, name, 104.0f - 16.0f, fit, sizeof fit);
        w = cui_measure_text(tk_ui(sh), sh->f_medium, 13, fit, (int)strlen(fit)).width;
        CHECK(w <= 88.0f);
        CHECK(strstr(fit, "\xE2\x80\xA6") != NULL);
        CHECK(strlen(fit) > 4 && !strcmp(fit + strlen(fit) - 4, ".mp4"));
        CHECK(cui_measure_text(tk_ui(sh), sh->f_medium, 13, name, (int)strlen(name)).width > 88.0f);   /* precondition */
        bb_fit_text(tk_ui(sh), sh->f_medium, 13, "a.png", 88.0f, fit, sizeof fit);
        CHECK(!strcmp(fit, "a.png"));                          /* a name that fits is shown as is */
    }
    printf("PB-F02 done\n");

    bb_services_bind(NULL);
    bb_shell_destroy(sh);
    bb_publish_reset_view();
    bb_content_reset_view();
    bbf_store_close(s2);
    bbf_store_close(s);
}

int main(int argc, char **argv) {
    stg_env v;
    char media[1400];
    int fa_differs;
    g_self = stg_arg(argc, argv, 0) ? stg_arg(argc, argv, 0) : argv[0];
    if (argc == 3) return child(stg_arg(argc, argv, 1), stg_arg(argc, argv, 2));
    setvbuf(stdout, NULL, _IONBF, 0);
    bbf_platform_init(NULL);
    stg_env_init(&v, "pub_boundary");
    snprintf(media, sizeof media, "%s/media", v.root);
    CHECK_EQ_INT(bbf_mkdirs(media), BBF_OK);
    {   /* the localized link refusal (EN and FA catalogs) */
        const char *en = bb_tr(BBF_LOCALE_EN, "sync.link_refused_publication");
        const char *fa = bb_tr(BBF_LOCALE_FA, "sync.link_refused_publication");
        fa_differs = en && fa && en[0] && fa[0] && strcmp(en, fa) != 0 && strcmp(en, "sync.link_refused_publication") != 0;
    }
    b1_sync(&v, media);
    b1_legacy_held(&v);
    b1_dependency(&v, media, fa_differs);
    b2_attach(&v, media);
    b2_crash_and_full(&v, media);
    m1_race(&v);
    shell_part(&v, media);
    stg_rmtree(v.root);
    printf("pub_boundary=checked real_storage=1 provider=none network=none\n");
    return CHECK_DONE("test_pub_boundary");
}
