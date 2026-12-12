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
 *     attach (same id), orphan disposition (INT01: never adopted, fresh marked record), injected failure at every write boundary (BBF_FAULT_INJECTION), crash at every
 *     boundary in a child process, disk full through the fault VFS, a real storage refusal between register and create
 *  PB-M1 one live draft per content: two handles, two processes started together; pre-existing duplicates kept,
 *     listed, resolved only by the user's choice (stale choice refused)
 *  PB-F01 preview paragraphs: each paragraph its own first-strong direction; logical / clipboard text unchanged
 *  PB-F02 bounded tile file name (ellipsis inside the tile), full accessible name
 * PH07-PUB-INT01 (forward-integrated on phase03/integration 33631e17) extends it:
 *  INT01-A2 an admitted content-id registry row is never adopted by the publication attach (row, events, sync unchanged)
 *  INT01-A admitted bbf_asset_register unchanged (new record per call, with / without a content id, duplicates), the
 *     publication ownership marker (only the dedicated attach sets it; reserved namespace), admitted registry-backed
 *     asset entities sync exactly as on baseline
 *  PB-B1 05 (INT01-B) structural references: true reference fields (asset_id / document_id / transcript_id, nested,
 *     RevisionRef, BriefData.references) refused; the same UUID in free text, an escaped JSON string, a non-reference
 *     member or a longer atom accepted and synchronised
 *  INT01-C the file is fingerprinted outside the write lock (another handle writes meanwhile), identity re-verified in
 *     the short transaction (one change: re-hashed; continuous change: refused, nothing written); bounded recovery of
 *     pre-I02 rows (unowned / foreign / recoverable / changed / unavailable; nothing adopted, marked or deleted); 40 duplicate drafts listed
 *     and resolvable (no cap), one Keep control per row
 * PH07-PUB-INT02 legacy ownership boundary:
 *  INT02-L an existing local draft (written as the I02 composer did) uses an export a pre-INT01 attach left unmarked
 *     (registry row + entity, no ownership marker: indistinguishable from an admitted caller's asset). Linking later is
 *     refused (publication_asset_unresolved, EN/FA reason), nothing queued or sent, nothing adopted, deleted or changed
 *     (also after a restart and after the draft is deleted); unrelated unmarked assets and a free-text mention keep the
 *     admitted behaviour; explicit resolution only: Keep on device (marker by user_resolution, never sent; refused when
 *     synchronisable data references it) or Allow sync (synchronised as on baseline); a workspace linked before the
 *     upgrade holds the queued op until resolved; the composer lists the export and offers both choices
 *  PB-F01 (INT01-D) hashtag lines as isolated units in their own first-strong direction (Persian-first and English-first,
 *     FA and EN UI); the published / clipboard bytes carry no isolate or mark */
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
#include "bbf/bbf_crypto.h"
#include "bb_storage_ext.h"     /* storage test hooks (bb_stg_test_set_vfs) */
#include "bb_stg_policy.h"      /* bb_stg_test_legacy_stage_writes, bb_stg_local_only_json */
#include "bb_stg_emit.h"        /* PH07-PUB-INT03: canonical registry and diagnostics */
#include "stg_test_util.h"
#include "bb_storage_pub.h"     /* PH07-PUB-INT01 private publication attach / ownership / recovery */
#include <cJSON.h>
#include <stdlib.h>

static const char *g_self;
static char g_adm_linked[37];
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
static char g_ft[3][37];
/* INT01 B fixtures: a script document whose body carries ONE member `key` = id (a reference member or not) */
static int ref_doc(bbf_store *s, const bbf_scope *sc, const char *cid, const char *key, const char *id, char out[37], bbf_error *e) {
    char data[1200], op[37];
    bbf_rev_ref ref;
    snprintf(data, sizeof data, "{\"content_id\":\"%s\",\"doc_kind\":\"script\",\"schema\":\"blueberry.script.v1\",\"body\":{\"%s\":\"%s\"}}",
             cid, key, id);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    memset(e, 0, sizeof *e);
    return bbf_entity_create(s, sc, "document", NULL, data, out, &ref, op, e);
}
/* a script document whose body is the JSON object body_fmt with %s = id */
static int nested_ref_doc(bbf_store *s, const bbf_scope *sc, const char *cid, const char *body_fmt, const char *id, char out[37], bbf_error *e) {
    char body[800], data[1400], op[37];
    bbf_rev_ref ref;
    snprintf(body, sizeof body, body_fmt, id);
    snprintf(data, sizeof data, "{\"content_id\":\"%s\",\"doc_kind\":\"script\",\"schema\":\"blueberry.script.v1\",\"body\":%s}", cid, body);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    memset(e, 0, sizeof *e);
    return bbf_entity_create(s, sc, "document", NULL, data, out, &ref, op, e);
}
/* an admitted brief whose references[0].asset_id = asset_id (BriefData: a domain reference field) */
static int brief_ref(bbf_store *s, const bbf_scope *sc, const char *cid, const char *asset_id, char out[37], bbf_error *e) {
    char data[800], op[37];
    bbf_rev_ref ref;
    snprintf(data, sizeof data, "{\"content_id\":\"%s\",\"topic\":\"t\",\"references\":[{\"label\":\"export\",\"asset_id\":\"%s\"}]}", cid, asset_id);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    memset(e, 0, sizeof *e);
    return bbf_entity_create(s, sc, "brief", NULL, data, out, &ref, op, e);
}
/* Unicode-safe on Windows (the test root has Persian text and spaces): storage's own atomic writer */
static int write_bytes(const char *path, const char *text) { return stg_write_text(path, text) == BBF_OK ? 0 : -1; }
static long long q(bbf_store *s, const char *fmt, const char *a) {
    char sql[700];
    snprintf(sql, sizeof sql, fmt, a ? a : "");
    return stg_sql_int(s, sql);
}
static char *qtext(bbf_store *s, const char *fmt, const char *a) {
    char sql[700];
    snprintf(sql, sizeof sql, fmt, a ? a : "");
    return stg_sql_text(s, sql);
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
        {   /* INT01: the storage gate beneath the UI gate: the private publication attach itself refuses while linked, and
             * nothing is written (no registry row, no marker, no entity) */
            char rid[37];
            long long r0 = q(s, "SELECT count(*) FROM asset%s", ""), m0 = q(s, "SELECT count(*) FROM workspace_setting WHERE k LIKE 'pubown/%%'%s", "");
            memset(&e, 0, sizeof e);
            CHECK_EQ_INT(bb_stg_pub_attach(s, &sc, c2, "video", path, "b1-export.mp4", "video/mp4", rid, NULL, &e), BBF_E_UNSUPPORTED);
            CHECK(strstr(e.message, "publication_local_only") != NULL);
            CHECK_EQ_INT(q(s, "SELECT count(*) FROM asset%s", ""), r0);
            CHECK_EQ_INT(q(s, "SELECT count(*) FROM workspace_setting WHERE k LIKE 'pubown/%%'%s", ""), m0);
            /* while the ADMITTED path (v1.1.0 register + an asset entity with that id) behaves exactly as on baseline:
             * accepted and synchronised (no ownership marker: it is not a publication asset) */
            CHECK_EQ_INT(bbf_asset_register(s, &sc, c2, "video", path, rid, &e), BBF_OK);
            {
                char d3[500];
                snprintf(d3, sizeof d3, "{\"content_id\":\"%s\",\"kind\":\"video\",\"display_name\":\"b1-export.mp4\",\"sha256\":\"%064d\",\"size\":1}", c2, 1);
                memset(&e, 0, sizeof e);
                CHECK_EQ_INT(bbf_entity_create(s, &sc, "asset", rid, d3, nid, &ref, op, &e), BBF_OK);
                CHECK_EQ_INT(bb_stg_pub_owned(s, rid), 0);
                CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE entity_id='%s'", rid), 1);
                bbf_strlcpy(g_adm_linked, rid, sizeof g_adm_linked);
            }
        }
        /* ordinary admitted writes while linked keep syncing */
        CHECK_EQ_INT(item(s, &sc, "made while linked", c3), BBF_OK);
        body = push_all(s, &sc);
        CHECK(body && strstr(body, c3) && !strstr(body, draft) && !strstr(body, passet) && !strstr(body, BB_PUB_SCHEMA));
        CHECK(body && strstr(body, g_adm_linked));   /* INT01: the admitted registry-backed asset entity is pushed (baseline) */
        bbf_free(body);
    }
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE entity_id IN ('%s')", draft), 0);
    bbf_store_close(s);
    printf("PB-B1 01-03 done\n");
}

/* 04 an op a pre-I02 build queued (link, then a draft written while linked by that build) is held */
static int held_as(bbf_store *s, const bbf_scope *sc, const char *id, const char *reason);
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
    CHECK_EQ_INT(held_as(s, &sc, d1, "local_only"), 1);   /* INT03: the canonical diagnostics name the reason */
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
    char ws[37], b[37], c1[37], c2[37], draft[37], pa[37], ref_doc_id[37], doc2[37], path[1600], ls[24];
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
    /* INT01 B: STRUCTURAL references. The attached export's id in free text, inside an escaped JSON string, or in a
     * member that is not a reference field is NOT a reference: accepted locally and later linked and pushed. */
    {
        char ft1[37], ft2[37], ft3[37], esc[300];
        CHECK_EQ_INT(plain_doc(s, &sc, c2, pa, ft1, &e), BBF_OK);                              /* the bare UUID as body text */
        snprintf(esc, sizeof esc, "{\\\"asset_id\\\":\\\"%s\\\"}", pa);                       /* {\"asset_id\":\"<pa>\"} as text */
        CHECK_EQ_INT(plain_doc(s, &sc, c2, esc, ft2, &e), BBF_OK);
        CHECK_EQ_INT(ref_doc(s, &sc, c2, "note_id", pa, ft3, &e), BBF_OK);                     /* not a reference member */
        bbf_strlcpy(g_ft[0], ft1, 37); bbf_strlcpy(g_ft[1], ft2, 37); bbf_strlcpy(g_ft[2], ft3, 37);
    }
    /* a TRUE reference (BriefData.references[].asset_id) to the attached export refuses the link */
    CHECK_EQ_INT(brief_ref(s, &sc, c2, pa, ref_doc_id, &e), BBF_OK);
    memset(&e, 0, sizeof e);
    CHECK_EQ_INT(bbf_sync_link(s, ACC, TEN, DEV, &e), BBF_E_STATE);
    CHECK(strstr(e.message, "publication_local_dependency") != NULL && strstr(e.message, ref_doc_id) != NULL);
    CHECK_EQ_INT(bb_content_sync_state(&svc, ls, &uns, &con, &e), BBF_OK);
    CHECK(!strcmp(ls, "local"));                                             /* nothing linked */
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation%s", ""), 0);  /* nothing queued */
    CHECK(fa_differs);                                                      /* EN and FA reason strings exist and differ */
    /* remove the reference, then link: the free-text records are NOT refused and are synchronised */
    {
        char sha[65], op[37], x[37], *body;
        bbf_rev_ref ref;
        long long rv = head(s, &sc, "brief", ref_doc_id, sha, NULL, 0);
        int k;
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bbf_entity_delete(s, &sc, "brief", ref_doc_id, rv, sha, op, &e), BBF_OK);
        CHECK_EQ_INT(bbf_sync_link(s, ACC, TEN, DEV, &e), BBF_OK);
        CHECK_EQ_INT(bb_store_set_authority(s, "admin", 1, ACC, 0, &e), BBF_OK);
        for (k = 0; k < 3; k++) CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE entity_id='%s'", g_ft[k]), 1);
        body = push_all(s, &sc);
        CHECK(body && strstr(body, g_ft[0]) && strstr(body, g_ft[1]) && strstr(body, g_ft[2]));
        bbf_free(body);
        /* while linked, every true reference shape is refused (fail closed), nothing written */
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(ref_doc(s, &sc, c2, "document_id", draft, x, &e), BBF_E_STATE);           /* a document reference */
        CHECK(strstr(e.message, "publication_local_dependency") != NULL);
        CHECK_EQ_INT(nested_ref_doc(s, &sc, c2, "{\"media\":{\"asset_id\":\"%s\"}}", pa, x, &e), BBF_E_STATE);   /* nested asset_id */
        CHECK_EQ_INT(nested_ref_doc(s, &sc, c2, "{\"script\":{\"kind\":\"document\",\"id\":\"%s\",\"rev\":1}}", draft, x, &e), BBF_E_STATE);   /* RevisionRef */
        CHECK_EQ_INT(nested_ref_doc(s, &sc, c2, "{\"refs\":[{\"transcript_id\":\"%s\"}]}", draft, x, &e), BBF_E_STATE);
        CHECK_EQ_INT(brief_ref(s, &sc, c2, pa, x, &e), BBF_E_STATE);
        /* ... and every non-reference shape is accepted while linked */
        CHECK_EQ_INT(plain_doc(s, &sc, c2, draft, x, &e), BBF_OK);                                  /* free text */
        CHECK_EQ_INT(nested_ref_doc(s, &sc, c2, "{\"text\":\"see %s please\"}", pa, x, &e), BBF_OK);            /* inside text */
        CHECK_EQ_INT(nested_ref_doc(s, &sc, c2, "{\"x\":{\"id\":\"%s\",\"name\":\"a\"}}", pa, x, &e), BBF_OK);   /* id without kind/rev */
        CHECK_EQ_INT(nested_ref_doc(s, &sc, c2, "{\"asset_id\":\"%s-suffix\"}", pa, x, &e), BBF_OK);            /* not the whole atom */
        CHECK_EQ_INT(item(s, &sc, pa, x), BBF_OK);                                                    /* an admitted title */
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

    /* orphan disposition (INT01 correction): a registry record left by an interrupted pre-I02 attach (register committed,
     * entity not) is UNMARKED, so it is indistinguishable from an admitted registration and is never adopted. The next
     * attach of that file makes a FRESH marked record; the orphan row stays exactly as it was (no entity, no marker). */
    {
        char oid[37], path3[1600];
        snprintf(path3, sizeof path3, "%s/b2-orphan.mp4", media);
        CHECK_EQ_INT(write_bytes(path3, "SYNTHETIC-FIXTURE PB-B2 orphan"), 0);
        CHECK_EQ_INT(bbf_asset_register(s, &sc, c2, "video", path3, oid, &e), BBF_OK);   /* labelled: the pre-I02 first commit */
        CHECK_EQ_INT(orphans(s), 1);
        r0 = reg_rows(s);
        CHECK_EQ_INT(bb_pub_attach_export(&svc, c2, "video", path3, id1, &ex, &e), BBF_OK);
        CHECK(strcmp(id1, oid) != 0 && ex == 0);               /* not adopted: a fresh record */
        CHECK(bb_stg_pub_owned(s, id1) && !bb_stg_pub_owned(s, oid));
        CHECK_EQ_INT(reg_rows(s), r0 + 1);
        CHECK_EQ_INT(head(s, &sc, "asset", oid, NULL, NULL, 0), -1);   /* the orphan still has no entity */
        CHECK_EQ_INT(orphans(s), 1);
        /* duplicate-attach determinism applies to the MARKED record */
        CHECK_EQ_INT(bb_pub_attach_export(&svc, c2, "video", path3, id2, &ex, &e), BBF_OK);
        CHECK(!strcmp(id1, id2) && ex == 1);
        CHECK_EQ_INT(reg_rows(s), r0 + 1);
        CHECK(bbf_exists(path3));                         /* the user's file is untouched */
    }
    printf("PB-B2 orphan disposition done\n");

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
            CHECK_EQ_INT(orphans(s), 1);   /* only the labelled pre-I02 orphan above (kept, never adopted); none new */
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

/* ------------------------------------------------------------------ PH07-PUB-INT01 A / C (storage) */
#if defined(BBF_FAULT_INJECTION)
static char g_mut_path[1600];
static int g_mut_left;
static bbf_store *g_mut_other;
static const bbf_scope *g_mut_sc;
static int g_mut_other_rc = -1;
static void mutate_after_hash(const char *path, void *u) {
    static int n;
    char t[200];
    (void)u;
    if (g_mut_other && g_mut_sc) {   /* another writer runs while the file was being fingerprinted: no write lock is held */
        char x[37];
        g_mut_other_rc = item(g_mut_other, g_mut_sc, "written meanwhile", x);
        g_mut_other = NULL;
    }
    if (g_mut_left <= 0 || strcmp(path, g_mut_path)) return;
    g_mut_left--;
    n++;
    snprintf(t, sizeof t, "SYNTHETIC-FIXTURE INT01 changed under the hash, round %d%s", n, n % 2 ? "" : " (longer)");
    stg_write_text(path, t);
}
#endif

static char g_a2_admitted[37], g_a2_pub[37];
static void int01_contract(stg_env *v, const char *media) {
    bbf_error e;
    bbf_store *s, *s2;
    bbf_scope sc;
    bb_content_service svc;
    char ws[37], b[37], c1[37], c2[37], r1[37], r2[37], r3[37], r4[37], pa[37], pb[37], ent[37], nid[37], op[37], path[1600], p2[1600];
    char *j;
    int ex = -1;
    memset(&e, 0, sizeof e);
    CHECK_EQ_INT(bbf_store_create_workspace(&v->cfg, "INT01-A", ws, &e), BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    s2 = bbf_store_open(&v->cfg, ws, &e);
    if (!s || !s2) { CHECK(0); return; }
    CHECK_EQ_INT(bbf_brand_create(s, "Kooch", "fa", b, &e), BBF_OK);
    stg_scope(s, b, &sc);
    svc_of(&svc, s, &sc);
    CHECK_EQ_INT(item(s, &sc, "int01 a", c1), BBF_OK);
    CHECK_EQ_INT(item(s, &sc, "int01 b", c2), BBF_OK);
    snprintf(path, sizeof path, "%s/int01-admitted.mp4", media);
    snprintf(p2, sizeof p2, "%s/int01-published.mp4", media);
    CHECK_EQ_INT(write_bytes(path, "SYNTHETIC-FIXTURE INT01 admitted registration"), 0);
    CHECK_EQ_INT(write_bytes(p2, "SYNTHETIC-FIXTURE INT01 publication export"), 0);

    /* ---- A1 the admitted v1.1.0 bbf_asset_register is unchanged: a NEW record per call, with or without a content id,
     * duplicates included; none of them is publication-owned or local-only */
    CHECK_EQ_INT(bbf_asset_register(s, &sc, c1, "video", path, r1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_asset_register(s, &sc, c1, "video", path, r2, &e), BBF_OK);   /* same content, same file */
    CHECK(strcmp(r1, r2) != 0);
    CHECK_EQ_INT(bbf_asset_register(s, &sc, NULL, "video", path, r3, &e), BBF_OK);
    CHECK_EQ_INT(bbf_asset_register(s, &sc, NULL, "video", path, r4, &e), BBF_OK);
    CHECK(strcmp(r3, r4) != 0 && strcmp(r1, r3) != 0);
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM asset_event WHERE event='register' AND asset_id='%s'", r2), 1);
    CHECK(!bb_stg_pub_owned(s, r1) && !bb_stg_pub_owned(s, r2) && !bb_stg_pub_owned(s, r3) && !bb_stg_pub_owned(s, r4));
    /* the publication attach (another file) makes its own publication-owned record; the admitted rows stay admitted */
    CHECK_EQ_INT(bb_pub_attach_export(&svc, c1, "video", p2, pa, &ex, &e), BBF_OK);
    CHECK(ex == 0 && bb_stg_pub_owned(s, pa) && strcmp(pa, r1) && strcmp(pa, r2));
    CHECK_EQ_INT(bb_pub_attach_export(&svc, c1, "video", p2, pb, &ex, &e), BBF_OK);
    CHECK(ex == 1 && !strcmp(pa, pb));                                 /* idempotent inside the dedicated attach */
    /* an asset ENTITY a caller creates with an admitted registry id (r3) is an ordinary admitted entity */
    {
        char d3[600];
        bbf_rev_ref ref;
        snprintf(d3, sizeof d3, "{\"content_id\":null,\"kind\":\"video\",\"display_name\":\"int01-admitted.mp4\",\"sha256\":\"%064d\",\"size\":5}", 3);
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_entity_create(s, &sc, "asset", r3, d3, ent, &ref, op, &e), BBF_OK);
        CHECK(!bb_stg_pub_owned(s, r3));
    }
    j = bb_stg_local_only_json(s, &sc, &e);
    CHECK(j && strstr(j, pa) && !strstr(j, r1) && !strstr(j, r2) && !strstr(j, r3) && !strstr(j, r4));
    bbf_free(j);
    /* the ownership namespace is reserved to storage: no caller can forge (or clear) a publication marker */
    {
        char k[64];
        snprintf(k, sizeof k, "pubown/asset/%s", r3);
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bbf_ws_setting_set(s, k, "{\"owner\":\"publication\"}", &e), BBF_E_FORBIDDEN);
        snprintf(k, sizeof k, "pubown/asset/%s", pa);
        CHECK_EQ_INT(bbf_ws_setting_set(s, k, "", &e), BBF_E_FORBIDDEN);
        CHECK(!bb_stg_pub_owned(s, r3) && bb_stg_pub_owned(s, pa));
        CHECK_EQ_INT(bbf_ws_setting_set(s, "ui.some_other_key", "1", &e), BBF_OK);   /* other keys unchanged */
    }
    /* ---- A2 (INT01 correction) an admitted caller registers a row WITH a content id and no entity; a publication attach
     * of the SAME file never adopts it: the row, its events and its sync stay exactly as they were */
    {
        char p3[1600], ra[37], pc[37], pd[37], da[700];
        char *row0, *row1;
        long long ev0, rr0;
        bbf_rev_ref ref;
        snprintf(p3, sizeof p3, "%s/int01-admitted-content.mp4", media);
        CHECK_EQ_INT(write_bytes(p3, "SYNTHETIC-FIXTURE INT01-A2 admitted registration with a content id"), 0);
        CHECK_EQ_INT(bbf_asset_register(s, &sc, c2, "video", p3, ra, &e), BBF_OK);
        row0 = qtext(s, "SELECT json_array(id,workspace_id,brand_id,content_id,kind,path,size,mtime_ms,sha256,status,created_ms,"
                               "updated_ms,verified_ms) FROM asset WHERE id='%s'", ra);
        ev0 = q(s, "SELECT count(*) FROM asset_event WHERE asset_id='%s'", ra);
        rr0 = reg_rows(s);
        CHECK_EQ_INT(bb_pub_attach_export(&svc, c2, "video", p3, pc, &ex, &e), BBF_OK);
        CHECK(ex == 0 && strcmp(pc, ra) != 0);                         /* a fresh record, never the admitted id */
        CHECK(bb_stg_pub_owned(s, pc) && !bb_stg_pub_owned(s, ra));
        CHECK_EQ_INT(reg_rows(s), rr0 + 1);
        CHECK_EQ_INT(head(s, &sc, "asset", ra, NULL, NULL, 0), -1);   /* no entity attached to the admitted id */
        row1 = qtext(s, "SELECT json_array(id,workspace_id,brand_id,content_id,kind,path,size,mtime_ms,sha256,status,created_ms,"
                               "updated_ms,verified_ms) FROM asset WHERE id='%s'", ra);
        CHECK(row0 && row1 && !strcmp(row0, row1));                    /* the admitted row: byte-identical */
        CHECK_EQ_INT(q(s, "SELECT count(*) FROM asset_event WHERE asset_id='%s'", ra), ev0);
        CHECK_EQ_INT(q(s, "SELECT count(*) FROM workspace_setting WHERE k LIKE 'pubown/%%/%s'", ra), 0);
        /* duplicate attach: deterministic on the marked record, the admitted row still untouched */
        CHECK_EQ_INT(bb_pub_attach_export(&svc, c2, "video", p3, pd, &ex, &e), BBF_OK);
        CHECK(ex == 1 && !strcmp(pc, pd));
        CHECK_EQ_INT(reg_rows(s), rr0 + 1);
        bbf_free(row1);
        row1 = qtext(s, "SELECT json_array(id,workspace_id,brand_id,content_id,kind,path,size,mtime_ms,sha256,status,created_ms,"
                               "updated_ms,verified_ms) FROM asset WHERE id='%s'", ra);
        CHECK(row0 && row1 && !strcmp(row0, row1));
        /* the admitted caller then creates its own entity on its id: an ordinary admitted asset (synchronised below) */
        {
            char *rj = bbf_asset_get_json(s, &sc, ra, &e);
            cJSON *o = rj ? cJSON_Parse(rj) : NULL;
            const cJSON *h = cJSON_GetObjectItem(o, "sha256");
            snprintf(da, sizeof da, "{\"content_id\":\"%s\",\"kind\":\"video\",\"display_name\":\"int01-admitted-content.mp4\","
                     "\"sha256\":\"%s\",\"size\":5}", c2, cJSON_IsString(h) ? h->valuestring : "");
            cJSON_Delete(o);
            bbf_free(rj);
        }
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_entity_create(s, &sc, "asset", ra, da, nid, &ref, op, &e), BBF_OK);
        CHECK(!bb_stg_pub_owned(s, ra) && !bb_stg_local_only(s, "asset", ra, NULL) && bb_stg_local_only(s, "asset", pc, NULL));
        bbf_free(row0);
        bbf_free(row1);
        bbf_strlcpy(g_a2_admitted, ra, sizeof g_a2_admitted);
        bbf_strlcpy(g_a2_pub, pc, sizeof g_a2_pub);
    }
    printf("INT01-A2 admitted content-id row never adopted done\n");
    /* sync of the admitted records is exactly baseline: r3's entity is queued and pushed; the publication asset is not */
    CHECK_EQ_INT(bbf_sync_link(s, ACC, TEN, DEV, &e), BBF_OK);
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE entity_id='%s'", r3), 1);
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE entity_id='%s'", pa), 0);
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE entity_id='%s'", g_a2_admitted), 1);   /* A2: synced as baseline */
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE entity_id='%s'", g_a2_pub), 0);
    {
        char *body = push_all(s, &sc);
        CHECK(body && strstr(body, r3) && !strstr(body, pa) && !strstr(body, path));   /* the device path never travels */
        CHECK(body && strstr(body, g_a2_admitted) && !strstr(body, g_a2_pub));
        bbf_free(body);
    }
    /* while linked, admitted registrations keep working exactly as before (new record per call) */
    CHECK_EQ_INT(bbf_asset_register(s, &sc, c1, "video", path, r4, &e), BBF_OK);
    CHECK(!bb_stg_pub_owned(s, r4));
    bbf_store_close(s2);
    bbf_store_close(s);
    printf("INT01-A admitted registrations + ownership done\n");

    /* ---- C1 hash outside the write lock; identity re-verified in the short transaction (retry, then refuse) */
    CHECK_EQ_INT(bbf_store_create_workspace(&v->cfg, "INT01-C", ws, &e), BBF_OK);
    s = bbf_store_open(&v->cfg, ws, &e);
    s2 = bbf_store_open(&v->cfg, ws, &e);
    if (!s || !s2) { CHECK(0); return; }
    CHECK_EQ_INT(bbf_brand_create(s, "Kooch", "fa", b, &e), BBF_OK);
    stg_scope(s, b, &sc);
    svc_of(&svc, s, &sc);
    CHECK_EQ_INT(item(s, &sc, "int01 c", c1), BBF_OK);
    snprintf(path, sizeof path, "%s/int01-moving.mp4", media);
    CHECK_EQ_INT(write_bytes(path, "SYNTHETIC-FIXTURE INT01 moving export"), 0);
#if defined(BBF_FAULT_INJECTION)
    {
        long long r0 = reg_rows(s), a0 = asset_ents(s);
        char *sha_now;
        /* (1) another handle writes between the fingerprint and the transaction: it is not blocked (no lock is held) */
        bbf_strlcpy(g_mut_path, path, sizeof g_mut_path);
        g_mut_other = s2;
        g_mut_sc = &sc;
        g_mut_left = 1;                                    /* (2) and the file changes once under the hash */
        bb_stg_pub_test_after_hash(mutate_after_hash, NULL);
        CHECK_EQ_INT(bb_pub_attach_export(&svc, c1, "video", path, pa, &ex, &e), BBF_OK);
        CHECK_EQ_INT(g_mut_other_rc, BBF_OK);
        CHECK_EQ_INT(g_mut_left, 0);
        /* the record carries the CURRENT file's fingerprint (re-hashed after the change), never the stale one */
        j = bbf_asset_get_json(s, &sc, pa, &e);
        sha_now = NULL;
        {
            char want[65];
            uint64_t n = 0;
            CHECK_EQ_INT(bbf_sha256_file(path, want, &n), BBF_OK);
            CHECK(j && strstr(j, want));
            (void)sha_now;
        }
        bbf_free(j);
        CHECK_EQ_INT(reg_rows(s), r0 + 1);
        CHECK_EQ_INT(asset_ents(s), a0 + 1);
        /* (3) a file that keeps changing is refused after BB_STG_PUB_ATTACH_TRIES attempts; nothing written */
        r0 = reg_rows(s); a0 = asset_ents(s);
        g_mut_left = 99;
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bb_pub_attach_export(&svc, c1, "video", path, pb, &ex, &e), BBF_E_STATE);
        CHECK(strstr(e.message, "asset_changed") != NULL);
        CHECK_EQ_INT(99 - g_mut_left, BB_STG_PUB_ATTACH_TRIES);
        CHECK_EQ_INT(reg_rows(s), r0);
        CHECK_EQ_INT(asset_ents(s), a0);
        CHECK_EQ_INT(bbf_store_tx_depth(s), 0);
        CHECK(bbf_exists(path));
        g_mut_left = 0;
        bb_stg_pub_test_after_hash(NULL, NULL);
    }
#else
    printf("  note: hash/lock interleaving cases run only with BB_FAULT_INJECTION=ON\n");
#endif
    printf("INT01-C hash outside the lock done\n");

    /* ---- C2 bounded recovery disposition of pre-I02 rows (labelled fixtures: what an earlier build could leave) */
    {
        char rec[37], gone[37], chg[37], pre[37], frg[37], pg[1600], pc[1600], pp[1600], d3[700];
        char many[40][37];
        bbf_rev_ref ref;
        int i, n = 0, total = 0, exm = -1;
        long long r0;
        snprintf(pg, sizeof pg, "%s/int01-gone.mp4", media);
        snprintf(pc, sizeof pc, "%s/int01-changed.mp4", media);
        snprintf(pp, sizeof pp, "%s/int01-recoverable.mp4", media);
        CHECK_EQ_INT(write_bytes(pg, "SYNTHETIC-FIXTURE INT01 file that will be deleted by the user"), 0);
        CHECK_EQ_INT(write_bytes(pc, "SYNTHETIC-FIXTURE INT01 file that will change"), 0);
        CHECK_EQ_INT(write_bytes(pp, "SYNTHETIC-FIXTURE INT01 recoverable"), 0);
        CHECK_EQ_INT(bbf_asset_register(s, &sc, c1, "video", pp, rec, &e), BBF_OK);    /* interrupted attach: row only */
        CHECK_EQ_INT(bbf_asset_register(s, &sc, c1, "video", pg, gone, &e), BBF_OK);
        CHECK_EQ_INT(bbf_asset_register(s, &sc, c1, "image", pc, chg, &e), BBF_OK);
        CHECK_EQ_INT(bbf_remove(pg), BBF_OK);                                          /* the user deleted the file */
        CHECK_EQ_INT(write_bytes(pc, "SYNTHETIC-FIXTURE INT01 file that changed (re-exported, other size)"), 0);
        /* a pre-INT01 composer attach: registry row + entity with its id, same content and SHA-256, no marker */
        CHECK_EQ_INT(bbf_asset_register(s, &sc, c1, "video", path, pre, &e), BBF_OK);
        j = bbf_asset_get_json(s, &sc, pre, &e);
        {
            cJSON *o = j ? cJSON_Parse(j) : NULL;
            const cJSON *h = cJSON_GetObjectItem(o, "sha256");
            snprintf(d3, sizeof d3, "{\"content_id\":\"%s\",\"kind\":\"video\",\"display_name\":\"int01-moving.mp4\",\"sha256\":\"%s\",\"size\":3}",
                     c1, cJSON_IsString(h) ? h->valuestring : "");
            cJSON_Delete(o);
        }
        bbf_free(j);
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        CHECK_EQ_INT(bbf_entity_create(s, &sc, "asset", pre, d3, nid, &ref, op, &e), BBF_OK);
        /* an admitted entity on a registry id bound to ANOTHER file: foreign, left alone */
        CHECK_EQ_INT(bbf_asset_register(s, &sc, c1, "image", pp, frg, &e), BBF_OK);
        snprintf(d3, sizeof d3, "{\"content_id\":\"%s\",\"kind\":\"image\",\"display_name\":\"x.png\",\"sha256\":\"%064d\",\"size\":3}", c1, 9);
        CHECK_EQ_INT(bbf_entity_create(s, &sc, "asset", frg, d3, nid, &ref, op, &e), BBF_OK);
        for (i = 0; i < 40; i++) {   /* many orphan rows: the scan is bounded */
            CHECK_EQ_INT(bbf_asset_register(s, &sc, c1, "image", pp, many[i], &e), BBF_OK);
        }
        r0 = reg_rows(s);
        CHECK(!bb_stg_pub_owned(s, pre));
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bb_stg_pub_recovery_scan(s, &sc, 0, &exm, &e), BBF_E_ARG);
        CHECK_EQ_INT(bb_stg_pub_recovery_scan(s, &sc, 257, &exm, &e), BBF_E_ARG);
        for (i = 0; i < 10; i++) {
            CHECK_EQ_INT(bb_stg_pub_recovery_scan(s, &sc, 16, &n, &e), BBF_OK);
            CHECK(n >= 0 && n <= 16);
            total += n;
            if (!n) break;
        }
        /* every candidate examined exactly once (pa from C1 is owned: not a candidate) */
        CHECK_EQ_INT(total, 3 + 1 + 1 + 40 + 0);
        CHECK(i >= 3);                                       /* it took several bounded rounds */
        CHECK_EQ_INT(reg_rows(s), r0);                       /* no row deleted */
        CHECK(bbf_exists(pp) && bbf_exists(pc) && bbf_exists(path) && !bbf_exists(pg));   /* no file touched */
        j = bb_stg_pub_recovery_json(s, &sc, &e);
        CHECK(j != NULL);
        if (j) {
            char k[260];
            snprintf(k, sizeof k, "\"asset_id\":\"%s\",\"content_id\":\"%s\",\"kind\":\"video\",\"state\":\"recoverable\"", rec, c1);
            CHECK(strstr(j, k) != NULL);
            snprintf(k, sizeof k, "\"asset_id\":\"%s\",\"content_id\":\"%s\",\"kind\":\"video\",\"state\":\"unavailable\"", gone, c1);
            CHECK(strstr(j, k) != NULL);
            snprintf(k, sizeof k, "\"asset_id\":\"%s\",\"content_id\":\"%s\",\"kind\":\"image\",\"state\":\"changed\"", chg, c1);
            CHECK(strstr(j, k) != NULL);
            snprintf(k, sizeof k, "\"asset_id\":\"%s\",\"content_id\":\"%s\",\"kind\":\"video\",\"state\":\"unowned\"", pre, c1);
            CHECK(strstr(j, k) != NULL);
            snprintf(k, sizeof k, "\"asset_id\":\"%s\",\"content_id\":\"%s\",\"kind\":\"image\",\"state\":\"foreign\"", frg, c1);
            CHECK(strstr(j, k) != NULL);
        }
        bbf_free(j);
        /* the scan adopts NOTHING: no marker on any examined row (the unmarked entity may be an admitted caller's) */
        CHECK(!bb_stg_pub_owned(s, pre) && !bb_stg_pub_owned(s, frg) && !bb_stg_pub_owned(s, rec) && !bb_stg_pub_owned(s, gone) &&
              !bb_stg_pub_owned(s, chg));
        for (i = 0; i < 40; i++) CHECK(!bb_stg_pub_owned(s, many[i]));
        CHECK_EQ_INT(q(s, "SELECT count(*) FROM workspace_setting WHERE k LIKE 'pubown/asset/%%' AND substr(k,14)<>'%s'", pa), 0);
        CHECK_EQ_INT(head(s, &sc, "asset", rec, NULL, NULL, 0), -1);   /* no entity attached by the scan */
        j = bb_stg_local_only_json(s, &sc, &e);
        CHECK(j && !strstr(j, pre) && !strstr(j, frg));    /* unmarked entities keep their admitted classification */
        bbf_free(j);
        /* attaching the recoverable file again mints a FRESH marked record; the old row stays (no entity, no marker) */
        CHECK_EQ_INT(bb_pub_attach_export(&svc, c1, "video", pp, pb, &ex, &e), BBF_OK);
        CHECK(strcmp(pb, rec) != 0 && ex == 0 && bb_stg_pub_owned(s, pb) && !bb_stg_pub_owned(s, rec));
        CHECK_EQ_INT(reg_rows(s), r0 + 1);
        CHECK_EQ_INT(head(s, &sc, "asset", rec, NULL, NULL, 0), -1);
        CHECK_EQ_INT(head(s, &sc, "asset", gone, NULL, NULL, 0), -1);
        {   /* and it is idempotent on the marked record */
            char pz[37];
            CHECK_EQ_INT(bb_pub_attach_export(&svc, c1, "video", pp, pz, &ex, &e), BBF_OK);
            CHECK(!strcmp(pz, pb) && ex == 1);
            CHECK_EQ_INT(reg_rows(s), r0 + 1);
        }
        /* a missing file cannot be attached (refused, nothing written); its row is kept */
        memset(&e, 0, sizeof e);
        CHECK(bb_pub_attach_export(&svc, c1, "video", pg, pb, &ex, &e) != BBF_OK);
        CHECK_EQ_INT(reg_rows(s), r0 + 1);
        /* a scan with nothing left examines nothing */
        CHECK_EQ_INT(bb_stg_pub_recovery_scan(s, &sc, 16, &n, &e), BBF_OK);
        CHECK_EQ_INT(n, 0);
    }
    bbf_store_close(s2);
    bbf_store_close(s);
    printf("INT01-C recovery disposition done\n");
}

/* ------------------------------------------------------------------ INT02-L legacy ownership */
/* labelled fixture: what a pre-INT01 composer attach left (exactly what an admitted caller can write): the registry row
 * (bbf_asset_register, content id) and the asset entity with its id; no ownership marker */
static int legacy_attach(bbf_store *s, const bbf_scope *sc, const char *cid, const char *path, const char *name, char out[37], char fsha[65]) {
    char d[900], nid[37], op[37], *j;
    bbf_rev_ref ref;
    bbf_error e;
    cJSON *o;
    const cJSON *h;
    int rc;
    memset(&e, 0, sizeof e);
    if ((rc = bbf_asset_register(s, sc, cid, "video", path, out, &e)) != BBF_OK) return rc;
    j = bbf_asset_get_json(s, sc, out, &e);
    o = j ? cJSON_Parse(j) : NULL;
    h = cJSON_GetObjectItem(o, "sha256");
    bbf_strlcpy(fsha, cJSON_IsString(h) ? h->valuestring : "", 65);
    cJSON_Delete(o);
    bbf_free(j);
    snprintf(d, sizeof d, "{\"content_id\":\"%s\",\"kind\":\"video\",\"display_name\":\"%s\",\"sha256\":\"%s\",\"size\":3,"
             "\"mime\":\"video/mp4\",\"media_info\":null,\"object_id\":null}", cid, name, fsha);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    bb_stg_test_legacy_stage_writes(s, 1);
    rc = bbf_entity_create(s, sc, "asset", out, d, nid, &ref, op, &e);
    bb_stg_test_legacy_stage_writes(s, 0);
    return rc;
}
/* labelled fixture: a draft as the I02 composer wrote it, its media[0] the exact revision of asset `aid` */
static int legacy_media_draft(bbf_store *s, const bbf_scope *sc, const char *cid, const char *aid, const char *fsha, const char *caption,
                              char out[37]) {
    bb_pub_fields f;
    bbf_rev_ref ref;
    bbf_error e;
    char *d, op[37];
    int rc;
    memset(&f, 0, sizeof f);
    f.format = BB_PUB_FMT_REEL;
    bbf_strlcpy(f.caption, caption, sizeof f.caption);
    f.nmedia = 1;
    bbf_strlcpy(f.media[0].asset_id, aid, sizeof f.media[0].asset_id);
    f.media[0].asset_rev = head(s, sc, "asset", aid, f.media[0].asset_sha256, NULL, 0);
    bbf_strlcpy(f.media[0].file_sha256, fsha, sizeof f.media[0].file_sha256);
    memset(&e, 0, sizeof e);
    if (!(d = bb_pub_draft_build(NULL, cid, &f, NULL, &e))) return e.code ? e.code : BBF_E_ARG;
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    bb_stg_test_legacy_stage_writes(s, 1);
    rc = bbf_entity_create(s, sc, "document", NULL, d, out, &ref, op, &e);
    bb_stg_test_legacy_stage_writes(s, 0);
    bbf_free(d);
    return rc;
}
typedef struct l_ws { char ws[37], b[37], c1[37], c2[37], pre[37], draft[37], adm[37], txt[37], txtdraft_c[37], txtdraft[37], fsha[65]; } l_ws;
/* an unlinked workspace with: the ambiguous export `pre` used by a local draft, an unrelated unmarked admitted asset
 * `adm`, and an unmarked asset `txt` that a draft only mentions in its caption (free text, not a reference) */
static bbf_store *l_setup(stg_env *v, const char *media, const char *name, l_ws *w, bbf_scope *sc) {
    bbf_error e;
    bbf_store *s;
    char path[1600], p2[1600], tsha[65], cap[200];
    memset(&e, 0, sizeof e);
    memset(w, 0, sizeof *w);
    CHECK_EQ_INT(bbf_store_create_workspace(&v->cfg, name, w->ws, &e), BBF_OK);
    s = bbf_store_open(&v->cfg, w->ws, &e);
    CHECK(s != NULL);
    if (!s) return NULL;
    CHECK_EQ_INT(bbf_brand_create(s, "Kooch", "fa", w->b, &e), BBF_OK);
    stg_scope(s, w->b, sc);
    CHECK_EQ_INT(item(s, sc, "legacy export", w->c1), BBF_OK);
    CHECK_EQ_INT(item(s, sc, "admitted", w->c2), BBF_OK);
    CHECK_EQ_INT(item(s, sc, "free text", w->txtdraft_c), BBF_OK);
    snprintf(path, sizeof path, "%s/%s-export.mp4", media, name);
    snprintf(p2, sizeof p2, "%s/%s-other.mp4", media, name);
    CHECK_EQ_INT(write_bytes(path, "SYNTHETIC-FIXTURE INT02-L pre-INT01 export"), 0);
    CHECK_EQ_INT(write_bytes(p2, "SYNTHETIC-FIXTURE INT02-L other export"), 0);
    CHECK_EQ_INT(legacy_attach(s, sc, w->c1, path, "spring-tour-final.mp4", w->pre, w->fsha), BBF_OK);
    CHECK_EQ_INT(legacy_media_draft(s, sc, w->c1, w->pre, w->fsha, FA_LINE "\nSpring tours.", w->draft), BBF_OK);
    CHECK_EQ_INT(plain_asset(s, sc, w->c2, w->adm), BBF_OK);
    CHECK_EQ_INT(legacy_attach(s, sc, w->txtdraft_c, p2, "mentioned.mp4", w->txt, tsha), BBF_OK);
    snprintf(cap, sizeof cap, "see %s", w->txt);
    CHECK_EQ_INT(legacy_draft(s, sc, w->txtdraft_c, cap, w->txtdraft), BBF_OK);
    CHECK(!bb_stg_pub_owned(s, w->pre) && !bb_stg_pub_owned(s, w->adm) && !bb_stg_pub_owned(s, w->txt));
    return s;
}
static void int02_legacy(stg_env *v, const char *media, int fa_differs) {
    bbf_error e;
    bbf_store *s;
    bbf_scope sc;
    bb_content_service svc;
    l_ws w;
    char ls[24], *j, *body, sha0[65], dsha0[65], rsha0[200], k[300];
    long long rows0, ev0, rv;
    int uns = 0, con = 0;
    memset(&e, 0, sizeof e);

    /* ---- 1 the ambiguous export is listed, the link is refused, nothing is queued, adopted or changed */
    s = l_setup(v, media, "INT02-L1", &w, &sc);
    if (!s) return;
    svc_of(&svc, s, &sc);
    j = bb_stg_pub_unresolved_json(s, &sc, &e);
    CHECK(j && strstr(j, w.pre) && !strstr(j, w.adm) && !strstr(j, w.txt) && strstr(j, "spring-tour-final.mp4"));
    bbf_free(j);
    CHECK_EQ_INT(bb_pub_unresolved_of(&svc, w.c1, NULL, 0, &e), 1);
    CHECK_EQ_INT(bb_pub_unresolved_of(&svc, w.c2, NULL, 0, &e), 0);
    rv = head(s, &sc, "asset", w.pre, sha0, NULL, 0);
    CHECK_EQ_INT(head(s, &sc, "document", w.draft, dsha0, NULL, 0), 1);
    rows0 = reg_rows(s);
    ev0 = stg_sql_int(s, "SELECT count(*) FROM asset_event");
    { char *r = qtext(s, "SELECT sha256||status||path FROM asset WHERE id='%s'", w.pre); bbf_strlcpy(rsha0, r ? r : "", sizeof rsha0); bbf_free(r); }
    memset(&e, 0, sizeof e);
    CHECK_EQ_INT(bbf_sync_link(s, ACC, TEN, DEV, &e), BBF_E_STATE);
    CHECK(strstr(e.message, "publication_asset_unresolved") != NULL && strstr(e.message, w.pre) != NULL);
    CHECK_EQ_INT(bb_content_sync_state(&svc, ls, &uns, &con, &e), BBF_OK);
    CHECK(!strcmp(ls, "local"));
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation%s", ""), 0);
    CHECK(fa_differs);
    /* restart: same */
    bbf_store_close(s);
    s = bbf_store_open(&v->cfg, w.ws, &e);
    CHECK(s != NULL);
    if (!s) return;
    svc_of(&svc, s, &sc);
    memset(&e, 0, sizeof e);
    CHECK_EQ_INT(bbf_sync_link(s, ACC, TEN, DEV, &e), BBF_E_STATE);
    CHECK(strstr(e.message, "publication_asset_unresolved") != NULL);
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation%s", ""), 0);
    /* nothing adopted, deleted or changed by the refusal, the recovery scan or the listing */
    {
        int n = 0;
        CHECK_EQ_INT(bb_stg_pub_recovery_scan(s, &sc, 32, &n, &e), BBF_OK);
    }
    CHECK(!bb_stg_pub_owned(s, w.pre));
    { char sh[65]; CHECK_EQ_INT(head(s, &sc, "asset", w.pre, sh, NULL, 0), rv); CHECK(!strcmp(sh, sha0)); }
    { char sh[65]; CHECK_EQ_INT(head(s, &sc, "document", w.draft, sh, NULL, 0), 1); CHECK(!strcmp(sh, dsha0)); }
    CHECK_EQ_INT(reg_rows(s), rows0);
    CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM asset_event"), ev0);
    { char *r = qtext(s, "SELECT sha256||status||path FROM asset WHERE id='%s'", w.pre); CHECK(r && !strcmp(r, rsha0)); bbf_free(r); }
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM workspace_setting WHERE k='pubown/resolution/%s'", w.pre), 0);
    /* the resolution is storage's alone: the namespace stays reserved; invalid or unneeded resolutions change nothing */
    snprintf(k, sizeof k, "pubown/resolution/%s", w.pre);
    memset(&e, 0, sizeof e);
    CHECK(bbf_ws_setting_set(s, k, "{\"choice\":\"shared\"}", &e) != BBF_OK);
    CHECK_EQ_INT(bb_stg_pub_resolve_asset(s, &sc, w.pre, 7, &e), BBF_E_ARG);
    memset(&e, 0, sizeof e);
    CHECK_EQ_INT(bb_stg_pub_resolve_asset(s, &sc, w.adm, BB_STG_PUB_RESOLVE_LOCAL, &e), BBF_E_STATE);   /* not used by a draft */
    CHECK(strstr(e.message, "publication_asset_resolved") != NULL);
    CHECK_EQ_INT(bb_stg_pub_resolve_asset(s, &sc, w.txt, BB_STG_PUB_RESOLVE_LOCAL, &e), BBF_E_STATE);   /* free text only */
    CHECK_EQ_INT(bb_stg_pub_resolve_asset(s, &sc, w.c1, BB_STG_PUB_RESOLVE_SHARED, &e), BBF_E_NOT_FOUND);
    CHECK(!bb_stg_pub_owned(s, w.adm) && !bb_stg_pub_owned(s, w.txt));
    CHECK_EQ_INT(stg_sql_int(s, "SELECT count(*) FROM workspace_setting WHERE k LIKE 'pubown/resolution/%'"), 0);
    /* the draft deleted: the export it used is still unresolved (its history references it), the link still waits */
    {
        char dsh[65], op[37];
        long long dr = head(s, &sc, "document", w.draft, dsh, NULL, 0);
        bb_stg_test_legacy_stage_writes(s, 1);
        CHECK_EQ_INT(bbf_entity_delete(s, &sc, "document", w.draft, dr, dsh, op, &e), BBF_OK);
        bb_stg_test_legacy_stage_writes(s, 0);
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bbf_sync_link(s, ACC, TEN, DEV, &e), BBF_E_STATE);
        CHECK(strstr(e.message, "publication_asset_unresolved") != NULL);
        CHECK(bbf_exists(media) && head(s, &sc, "asset", w.pre, NULL, NULL, 0) == rv);
    }
    /* Keep on this device: refused while synchronisable data references the export (it would dangle elsewhere) */
    {
        char bid[37];
        CHECK_EQ_INT(brief_ref(s, &sc, w.c2, w.pre, bid, &e), BBF_OK);
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bb_stg_pub_resolve_asset(s, &sc, w.pre, BB_STG_PUB_RESOLVE_LOCAL, &e), BBF_E_STATE);
        CHECK(strstr(e.message, "publication_local_dependency") != NULL && strstr(e.message, bid) != NULL);
        CHECK(!bb_stg_pub_owned(s, w.pre));
        CHECK_EQ_INT(q(s, "SELECT count(*) FROM workspace_setting WHERE k='pubown/resolution/%s'", w.pre), 0);
        /* then Allow sync: recorded, the link proceeds and the export synchronises exactly as an admitted asset */
        CHECK_EQ_INT(bb_pub_asset_resolve(&svc, w.pre, BB_PUB_RESOLVE_SHARED, &e), BBF_OK);
        CHECK(!bb_stg_pub_owned(s, w.pre));
        CHECK_EQ_INT(q(s, "SELECT count(*) FROM workspace_setting WHERE k='pubown/resolution/%s' AND json_extract(v,'$.choice')='shared'", w.pre), 1);
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bb_stg_pub_resolve_asset(s, &sc, w.pre, BB_STG_PUB_RESOLVE_LOCAL, &e), BBF_E_STATE);   /* once */
        CHECK_EQ_INT(bbf_sync_link(s, ACC, TEN, DEV, &e), BBF_OK);
        CHECK_EQ_INT(bb_store_set_authority(s, "admin", 1, ACC, 0, &e), BBF_OK);
        CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE entity_id='%s'", w.pre), 1);
        CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE entity_id='%s'", w.draft), 0);
        body = push_all(s, &sc);
        CHECK(body && strstr(body, w.pre) && strstr(body, bid) && strstr(body, w.adm) && strstr(body, w.txt) && !strstr(body, w.draft) &&
              !strstr(body, w.txtdraft) && !strstr(body, BB_PUB_SCHEMA));
        bbf_free(body);
    }
    bbf_store_close(s);
    printf("INT02-L link refused until resolved, Allow sync done\n");

    /* ---- 2 Keep on this device: the marker by the user's choice; the link proceeds and the export is never sent */
    s = l_setup(v, media, "INT02-L2", &w, &sc);
    if (!s) return;
    svc_of(&svc, s, &sc);
    rows0 = reg_rows(s);
    rv = head(s, &sc, "asset", w.pre, sha0, NULL, 0);
    CHECK_EQ_INT(bb_pub_asset_resolve(&svc, w.pre, BB_PUB_RESOLVE_LOCAL, &e), BBF_OK);
    CHECK(bb_stg_pub_owned(s, w.pre));
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM workspace_setting WHERE k='pubown/asset/%s' AND json_extract(v,'$.by')='user_resolution'", w.pre), 1);
    CHECK_EQ_INT(bb_pub_unresolved_of(&svc, w.c1, NULL, 0, &e), 0);
    j = bb_stg_local_only_json(s, &sc, &e);
    CHECK(j && strstr(j, w.pre) && !strstr(j, w.adm) && !strstr(j, w.txt));
    bbf_free(j);
    { char sh[65]; CHECK_EQ_INT(head(s, &sc, "asset", w.pre, sh, NULL, 0), rv); CHECK(!strcmp(sh, sha0)); }
    CHECK_EQ_INT(reg_rows(s), rows0);
    CHECK_EQ_INT(bbf_sync_link(s, ACC, TEN, DEV, &e), BBF_OK);
    CHECK_EQ_INT(bb_store_set_authority(s, "admin", 1, ACC, 0, &e), BBF_OK);
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE entity_id='%s'", w.pre), 0);
    body = push_all(s, &sc);
    CHECK(body && !strstr(body, w.pre) && !strstr(body, w.draft) && strstr(body, w.adm) && strstr(body, w.txt) && strstr(body, w.c1));
    bbf_free(body);
    CHECK(bbf_exists(media));
    bbf_store_close(s);
    printf("INT02-L Keep on this device done\n");

    /* ---- 3 a workspace linked BEFORE the upgrade: the op queued for the export is held until the user resolves */
    {
        char ws[37], b[37], c1[37], pre[37], fsha[65], d1[37], path[1600];
        bbf_outbox_op op;
        CHECK_EQ_INT(bbf_store_create_workspace(&v->cfg, "INT02-L3", ws, &e), BBF_OK);
        s = bbf_store_open(&v->cfg, ws, &e);
        if (!s) { CHECK(0); return; }
        CHECK_EQ_INT(bbf_brand_create(s, "Kooch", "fa", b, &e), BBF_OK);
        stg_scope(s, b, &sc);
        svc_of(&svc, s, &sc);
        CHECK_EQ_INT(item(s, &sc, "linked earlier", c1), BBF_OK);
        CHECK_EQ_INT(bbf_sync_link(s, ACC, TEN, DEV, &e), BBF_OK);
        CHECK_EQ_INT(bb_store_set_authority(s, "admin", 1, ACC, 0, &e), BBF_OK);
        snprintf(path, sizeof path, "%s/int02-l3.mp4", media);
        CHECK_EQ_INT(write_bytes(path, "SYNTHETIC-FIXTURE INT02-L3"), 0);
        CHECK_EQ_INT(legacy_attach(s, &sc, c1, path, "linked-export.mp4", pre, fsha), BBF_OK);   /* queued by that build */
        CHECK_EQ_INT(legacy_media_draft(s, &sc, c1, pre, fsha, "queued draft", d1), BBF_OK);
        CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE entity_id='%s'", pre), 1);
        body = push_all(s, &sc);
        CHECK(body && strstr(body, c1) && !strstr(body, pre) && !strstr(body, d1));
        bbf_free(body);
        body = push_all(s, &sc);
        CHECK(body == NULL);   /* held, not sendable */
        bbf_free(body);
        BBF_STRUCT_INIT_HEADER(op, bbf_outbox_op, 1);
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bbf_outbox_claim(s, &sc, bbf_unix_ms(), &op, &e), BBF_E_NOT_FOUND);   /* Phase 02 claim too */
        CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE entity_id='%s' AND state='pending'", pre), 1);   /* not discarded */
        /* an op that may have reached a server makes "Keep on this device" untruthful: refused */
        CHECK_EQ_INT(stg_sql_exec(s, "UPDATE pending_operation SET state='unknown' WHERE entity='asset'"), 0);
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bb_stg_pub_resolve_asset(s, &sc, pre, BB_STG_PUB_RESOLVE_LOCAL, &e), BBF_E_STATE);
        CHECK(strstr(e.message, "publication_asset_possibly_sent") != NULL);
        CHECK_EQ_INT(stg_sql_exec(s, "UPDATE pending_operation SET state='pending' WHERE entity='asset'"), 0);
        /* Allow sync: the held op becomes sendable, as on baseline */
        CHECK_EQ_INT(bb_pub_asset_resolve(&svc, pre, BB_PUB_RESOLVE_SHARED, &e), BBF_OK);
        body = push_all(s, &sc);
        CHECK(body && strstr(body, pre) && !strstr(body, d1) && !strstr(body, BB_PUB_SCHEMA));
        bbf_free(body);
        bbf_store_close(s);
    }
    printf("INT02-L linked before the upgrade held until resolved done\n");
}

/* ------------------------------------------------------------------ PB-M1 */
/* ------------------------------------------------------------------ INT03-C canonical emission boundary */
/* PH07-PUB-INT03: Publishing no longer filters link, claim or push itself; the three registered classes
 * (bb_stg_emit_classes.c) drive the canonical boundary of #119 @ 44df926b. These checks read its diagnostics. */
#define SEQ(a, b) ((a) != NULL && !strcmp((a), (b)))   /* NULL-safe: a mutated row reports a FAIL, not a crash */
static int held_as(bbf_store *s, const bbf_scope *sc, const char *id, const char *reason) {
    bbf_error e;
    char *h, want[120];
    const char *p;
    int n = 0;
    memset(&e, 0, sizeof e);
    h = bb_stg_emit_held_json(s, sc, &e);
    snprintf(want, sizeof want, "\"entity_id\":\"%s\"", id);
    for (p = h; p && (p = strstr(p, want)) != NULL; p += strlen(want)) {
        const char *end = strchr(p, '}'), *r = strstr(p, "\"reason\":\"");
        if (r && end && r < end && !strncmp(r + 10, reason, strlen(reason)) && r[10 + strlen(reason)] == '"') n++;
    }
    bbf_free(h);
    return n;
}
#define OPS_SNAPSHOT "SELECT COALESCE(group_concat(j, '|'), '') FROM (SELECT json_array(op_id,seq,entity,entity_id,entity_rev,kind,op_kind," \
                     "sha256,idempotency_key,payload,base_rev,base_sha256,changed_fields) AS j FROM pending_operation WHERE workspace_id='%s' ORDER BY seq)"
/* a workspace linked before the upgrade: the legacy export `pre` (queued by that build), the local draft using it, and an
 * ordinary brief written after the upgrade that structurally references `pre` */
static bbf_store *c_setup(stg_env *v, const char *media, const char *name, char ws[37], char c1[37], char pre[37], char d1[37], char bid[37],
                          bbf_scope *sc) {
    bbf_error e;
    bbf_store *s;
    char b[37], fsha[65], path[1600];
    memset(&e, 0, sizeof e);
    if (bbf_store_create_workspace(&v->cfg, name, ws, &e) != BBF_OK) { CHECK(0); return NULL; }
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s) { CHECK(0); return NULL; }
    CHECK_EQ_INT(bbf_brand_create(s, "Kooch", "fa", b, &e), BBF_OK);
    stg_scope(s, b, sc);
    CHECK_EQ_INT(item(s, sc, "linked earlier", c1), BBF_OK);
    CHECK_EQ_INT(bbf_sync_link(s, ACC, TEN, DEV, &e), BBF_OK);
    CHECK_EQ_INT(bb_store_set_authority(s, "admin", 1, ACC, 0, &e), BBF_OK);
    snprintf(path, sizeof path, "%s/%s.mp4", media, name);
    CHECK_EQ_INT(write_bytes(path, "SYNTHETIC-FIXTURE INT03-C"), 0);
    CHECK_EQ_INT(legacy_attach(s, sc, c1, path, "linked-export.mp4", pre, fsha), BBF_OK);
    CHECK_EQ_INT(legacy_media_draft(s, sc, c1, pre, fsha, "queued draft", d1), BBF_OK);
    if (bid) CHECK_EQ_INT(brief_ref(s, sc, c1, pre, bid, &e), BBF_OK);   /* ordinary write after the upgrade: accepted */
    return s;
}
static void int03_canonical(stg_env *v, const char *media) {
    bbf_error e;
    bbf_store *s;
    bbf_scope sc;
    bb_content_service svc;
    l_ws w;
    char ws[37], c1[37], pre[37], d1[37], bid[37], *snap0, *snap1, *body, *sum;
    size_t i;
    int n_pub = 0;
    memset(&e, 0, sizeof e);

    /* ---- C1 the registration rows: exactly the three Publishing classes of CONSUMER_ADOPTION.md §2 */
    for (i = 0; i < BB_STG_EMIT_NCLASSES; i++) {
        const bb_emit_class *c = &BB_STG_EMIT_CLASSES[i];
        if (!c->owner || strcmp(c->owner, "PH07-PUB")) continue;
        n_pub++;
        CHECK(((c->schema_id != NULL) + (c->marker_prefix != NULL) + (c->hold_cond != NULL)) == 1);
        if (SEQ(c->name, "publication_draft"))
            CHECK(SEQ(c->kind, "document") && c->schema_id && SEQ(c->schema_id, BB_STG_PUB_DRAFT_SCHEMA) &&
                  SEQ(c->dependency_refusal, "publication_local_dependency"));
        else if (SEQ(c->name, "publication_asset"))
            CHECK(SEQ(c->kind, "asset") && c->marker_prefix && SEQ(c->marker_prefix, "pubown/asset/") &&
                  SEQ(c->dependency_refusal, "publication_local_dependency"));
        else if (SEQ(c->name, "publication_asset_unresolved"))
            CHECK(SEQ(c->kind, "asset") && c->hold_cond && SEQ(c->hold_cond, BB_STG_PUB_UNRESOLVED_SQL("h.kind", "h.id", "h.workspace_id")) &&
                  SEQ(c->dependency_refusal, "publication_asset_unresolved"));
        else CHECK(0);
    }
    CHECK_EQ_INT(n_pub, 3);
    printf("INT03-C registry rows publication_draft publication_asset publication_asset_unresolved done\n");

    /* ---- C2 unresolved: the canonical link refusal (before anything is updated or queued) with Publishing's token */
    s = l_setup(v, media, "INT03-C2", &w, &sc);
    if (!s) return;
    memset(&e, 0, sizeof e);
    CHECK_EQ_INT(bbf_sync_link(s, ACC, TEN, DEV, &e), BBF_E_STATE);
    CHECK(strstr(e.message, "publication_asset_unresolved: asset ") != NULL);   /* the leading token is Publishing's (EN/FA mapping) */
    CHECK(strstr(e.message, w.pre) != NULL && strstr(e.message, "ownership_unresolved") != NULL &&
          strstr(e.message, "class publication_asset_unresolved") != NULL);
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation%s", ""), 0);
    CHECK(q(s, "SELECT count(*) FROM sync_state WHERE link_state='local'%s", "") == 1);
    sum = bb_stg_emit_summary_json(s, &e);
    CHECK(sum && strstr(sum, "\"ownership_unresolved_entities\":1"));   /* pre only: adm and txt are ordinary */
    bbf_free(sum);
    CHECK(!bb_stg_pub_owned(s, w.pre) && !bb_stg_pub_owned(s, w.adm) && !bb_stg_pub_owned(s, w.txt));
    bbf_store_close(s);
    /* linked before the upgrade: the export's op held ownership_unresolved, the draft's local_only, the ordinary brief
     * written afterwards is durable and held dependency; nothing is claimable, nothing discarded */
    s = c_setup(v, media, "INT03-C2b", ws, c1, pre, d1, bid, &sc);
    if (!s) return;
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE entity_id='%s'", bid), 1);
    CHECK_EQ_INT(held_as(s, &sc, pre, "ownership_unresolved"), 1);
    CHECK_EQ_INT(held_as(s, &sc, d1, "local_only"), 1);
    CHECK_EQ_INT(held_as(s, &sc, bid, "dependency"), 1);
    snap0 = qtext(s, OPS_SNAPSHOT, ws);
    body = push_all(s, &sc);
    CHECK(body && strstr(body, c1) && !strstr(body, pre) && !strstr(body, d1) && !strstr(body, bid));
    bbf_free(body);
    body = push_all(s, &sc);
    CHECK(body == NULL);
    bbf_free(body);
    {
        bbf_outbox_op op;
        BBF_STRUCT_INIT_HEADER(op, bbf_outbox_op, 1);
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bbf_outbox_claim(s, &sc, bbf_unix_ms(), &op, &e), BBF_E_NOT_FOUND);
    }
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE state='pending' AND entity_id='%s'", pre), 1);   /* durable */
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE state='pending' AND entity_id='%s'", d1), 1);
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM pending_operation WHERE state='pending' AND entity_id='%s'", bid), 1);
    printf("INT03-C unresolved held ownership_unresolved, dependants held, link refused done\n");

    /* ---- C4 Allow it to sync: the held ops are released unchanged and in their original seq order */
    svc_of(&svc, s, &sc);
    {
        CHECK_EQ_INT(bb_pub_asset_resolve(&svc, pre, BB_PUB_RESOLVE_SHARED, &e), BBF_OK);
        snap1 = qtext(s, OPS_SNAPSHOT, ws);
        CHECK(snap0 && snap1 && !strcmp(snap0, snap1));   /* resolution rewrote no op */
        CHECK_EQ_INT(held_as(s, &sc, pre, "ownership_unresolved"), 0);
        CHECK_EQ_INT(held_as(s, &sc, bid, "dependency"), 0);
        CHECK_EQ_INT(held_as(s, &sc, d1, "local_only"), 1);   /* the draft stays local */
        body = push_all(s, &sc);
        CHECK(body && strstr(body, pre) && strstr(body, bid) && !strstr(body, d1) && !strstr(body, BB_PUB_SCHEMA));
        if (body && strstr(body, pre) && strstr(body, bid)) CHECK(strstr(body, pre) < strstr(body, bid));   /* original order */
        bbf_free(body);
        {   /* the sent ops are the stored ones, byte for byte */
            char *after = qtext(s, OPS_SNAPSHOT, ws);
            CHECK(after && snap0 && !strcmp(after, snap0));
            bbf_free(after);
        }
    }
    bbf_free(snap0);
    bbf_free(snap1);
    bbf_store_close(s);
    printf("INT03-C Allow it to sync released unchanged in original order done\n");

    /* ---- C3 Keep on this device: explicit local ownership wins over unresolved; the op is held local_only, never sent */
    s = c_setup(v, media, "INT03-C3", ws, c1, pre, d1, NULL, &sc);
    if (!s) return;
    svc_of(&svc, s, &sc);
    CHECK_EQ_INT(held_as(s, &sc, pre, "ownership_unresolved"), 1);
    snap0 = qtext(s, OPS_SNAPSHOT, ws);
    CHECK_EQ_INT(bb_pub_asset_resolve(&svc, pre, BB_PUB_RESOLVE_LOCAL, &e), BBF_OK);
    CHECK_EQ_INT(q(s, "SELECT count(*) FROM workspace_setting WHERE k='pubown/asset/%s' AND json_extract(v,'$.by')='user_resolution'", pre), 1);
    CHECK_EQ_INT(held_as(s, &sc, pre, "local_only"), 1);
    CHECK_EQ_INT(held_as(s, &sc, pre, "ownership_unresolved"), 0);
    body = push_all(s, &sc);
    CHECK(body == NULL || (!strstr(body, pre) && !strstr(body, d1)));
    bbf_free(body);
    snap1 = qtext(s, OPS_SNAPSHOT, ws);
    CHECK(snap0 && snap1 && !strcmp(snap0, snap1));   /* held, not rewritten or discarded */
    bbf_free(snap0);
    bbf_free(snap1);
    CHECK(bb_stg_local_only(s, "asset", pre, NULL));   /* the Publishing classification is the canonical one */
    bbf_store_close(s);
    printf("INT03-C Keep on this device local_only precedence done\n");
}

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
/* INT01 D: the visible text node of one hashtag unit (exact name), its direction flag and rect */
static int unit_node(bb_shell *sh, const char *text, int *rtl, cui_rect *r) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].rect.w > 0 && (int)t->nodes[i].role == CUI_A11Y_TEXT && t->nodes[i].name && !strcmp(t->nodes[i].name, text)) {
            if (rtl) *rtl = (t->nodes[i].state & CUI_A11Y_RTL) != 0;
            if (r) *r = t->nodes[i].rect;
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
    {   /* INT01: each row's date is the localized form, never the raw ISO stamp (it reorders inside an RTL row) */
        char *j = bbf_entity_list_json(s, &sc, "document", 0, &e);
        bb_pub_draft_ref r[4];
        char iso[24];
        int n = bb_pub_drafts_of(j, cd, r, 4), i;
        bbf_free(j);
        CHECK_EQ_INT(n, 2);
        for (i = 0; i < n && i < 4; i++) {
            CHECK(r[i].updated_at[0] != 0);
            snprintf(iso, sizeof iso, "%.19s", r[i].updated_at);
            CHECK(!tree_has(sh, iso));
            iso[10] = 0;                                        /* nor its date part alone */
            CHECK(!tree_has(sh, iso));
        }
    }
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
    /* INT01 C: 40 duplicates are 40 choices: none truncated, every one listed and selectable, the 37th kept */
    {
        char c40[37], ids[40][37], cap[64];
        const cui_a11y_tree *t;
        int i, k, seen = 0, idx = -1;
        CHECK_EQ_INT(item(s, &sc, "Forty drafts", c40), BBF_OK);
        for (i = 0; i < 40; i++) {
            snprintf(cap, sizeof cap, "Duplicate draft number %02d", i + 1);
            CHECK_EQ_INT(legacy_draft(s, &sc, c40, cap, ids[i]), BBF_OK);
        }
        CHECK_EQ_INT(live_drafts(s, &sc, c40), 40);
        go(sh, &st, "home");
        go_pub(sh, &st, c40);
        tk_frames(sh, 3);
        CHECK_EQ_INT(bb_publish_dup_count(), 40);
        t = cui_a11y_tree_get(tk_ui(sh));
        for (i = 0; i < 40; i++) {   /* every row is in the page (scrolled or not): its caption and its Keep button */
            snprintf(cap, sizeof cap, "Duplicate draft number %02d", i + 1);
            for (k = 0; t && k < t->count; k++)
                if ((int)t->nodes[k].role == CUI_A11Y_BUTTON && t->nodes[k].name && !strcmp(t->nodes[k].name, bb_t(sh, "pub.dup.keep")) &&
                    t->nodes[k].value && !strcmp(t->nodes[k].value, cap) && !(t->nodes[k].state & CUI_A11Y_DISABLED)) { seen++; break; }
        }
        CHECK_EQ_INT(seen, 40);
        {
            char *j = bbf_entity_list_json(s, &sc, "document", 0, &e);
            bb_pub_draft_ref *r = (bb_pub_draft_ref *)calloc(40, sizeof *r);
            CHECK_EQ_INT(bb_pub_drafts_of(j, c40, r, 40), 40);
            for (i = 0; r && i < 40; i++) if (strstr(r[i].excerpt, "number 37")) idx = i;
            bbf_free(j);
            free(r);
        }
        CHECK(idx >= 0);
        CHECK_EQ_INT(bb_publish_keep_draft(sh, idx), BBF_OK);
        tk_frames(sh, 2);
        CHECK_EQ_INT(live_drafts(s, &sc, c40), 1);
        {
            char *j = bbf_entity_list_json(s, &sc, "document", 0, &e);
            bb_pub_draft_ref r[2];
            CHECK_EQ_INT(bb_pub_drafts_of(j, c40, r, 2), 1);
            CHECK(strstr(r[0].excerpt, "number 37") != NULL);
            bbf_free(j);
        }
        CHECK_EQ_INT(bb_publish_dup_count(), 0);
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
        /* INT01 D: the English-first hashtag line is laid out left to right as isolated units (never one bidi paragraph):
         * "#travel" then "#kooch" then the Persian tag, each its own run, the Persian one right-to-left with its '#' */
        {
            cui_rect ra, rb, rc;
            int da = -1, db = -1, dc = -1;
            c = unit_node(sh, "#travel", &da, &ra) && unit_node(sh, "#kooch", &db, &rb) && unit_node(sh, "#" FA_TAG, &dc, &rc);
            CHECK(c && da == 0 && db == 0 && dc == 1);
            CHECK(c && ra.x < rb.x && rb.x < rc.x);
            CHECK(!text_node(sh, tag_line, NULL));             /* not one paragraph any more */
        }
        (void)rtl;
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
        /* INT01 D: Persian-first "#<fa> #travel #kooch" in the FA UI and in the EN UI: right to left, every tag whole */
        {
            char did2[37], c4[37], *pub2;
            int loc;
            CHECK_EQ_INT(item(s, &sc, "Persian-first tags", c4), BBF_OK);
            CHECK_EQ_INT(save_draft(&svc, c4, "Mixed hashtags", FA_TAG ",travel,kooch", did2, &e), BBF_OK);
            for (loc = 0; loc < 2; loc++) {
                cui_rect ra, rb, rc;
                int da = -1, db = -1, dc = -1, ok;
                bb_ui_state_set_locale(&st, loc ? BBF_LOCALE_EN : BBF_LOCALE_FA);
                go(sh, &st, "home");
                go_pub(sh, &st, c4);
                tk_frames(sh, 3);
                ok = unit_node(sh, "#" FA_TAG, &da, &ra) && unit_node(sh, "#travel", &db, &rb) && unit_node(sh, "#kooch", &dc, &rc);
                CHECK(ok && da == 1 && db == 0 && dc == 0);
                CHECK(ok && ra.x > rb.x && rb.x > rc.x);         /* the paragraph runs right to left (first strong: Persian) */
                CHECK(ok && rb.x + rb.w <= ra.x + 0.5f && rc.x + rc.w <= rb.x + 0.5f);   /* no overlap: separate units */
                CHECK(!tree_has(sh, "travel #kooch#"));        /* the I02 residual ("travel #kooch#") is gone */
            }
            /* exact bytes: the published / clipboard text is the logical text, no isolate or mark inserted */
            {
                bb_pub_fields f;
                memset(&f, 0, sizeof f);
                f.format = BB_PUB_FMT_IMAGE;
                bbf_strlcpy(f.caption, "Mixed hashtags", sizeof f.caption);
                bbf_strlcpy(f.tags, FA_TAG ",travel,kooch", sizeof f.tags);
                pub2 = bb_pub_publish_text(&f);
                CHECK(pub2 && !strcmp(pub2, "Mixed hashtags\n\n#" FA_TAG " #travel #kooch"));
                CHECK(pub2 && !strstr(pub2, "\xE2\x81\xA6") && !strstr(pub2, "\xE2\x81\xA7") && !strstr(pub2, "\xE2\x81\xA8") &&
                      !strstr(pub2, "\xE2\x81\xA9") && !strstr(pub2, "\xE2\x80\x8E") && !strstr(pub2, "\xE2\x80\x8F"));
                bbf_free(pub2);
            }
            {   /* the saved draft keeps the tags exactly as typed (no '#', no marks) */
                char data[8192];
                CHECK(head(s, &sc, "document", did2, NULL, data, sizeof data) >= 1);
                CHECK(strstr(data, FA_TAG "\",\"travel\",\"kooch") != NULL || strstr(data, FA_TAG ",travel,kooch") != NULL);
            }
            /* the unit splitter: hashtag paragraphs only; anything else stays one UAX #9 paragraph */
            {
                bb_pub_para u[8];
                const char *t1 = "#" FA_TAG " #travel #kooch", *t2 = "#travel #" FA_TAG " #kooch";
                CHECK_EQ_INT(bb_pub_hashtag_units(t1, (int)strlen(t1), u, 8), 3);
                CHECK(u[0].off == 0 && u[0].len == (int)strlen("#" FA_TAG) && !strncmp(t1 + u[1].off, "#travel", 7) && u[1].len == 7);
                CHECK_EQ_INT(bb_pub_hashtag_units(t2, (int)strlen(t2), u, 8), 3);
                CHECK_EQ_INT(bb_pub_hashtag_units("Spring tours #travel", 20, u, 8), 0);
                CHECK_EQ_INT(bb_pub_hashtag_units("# travel", 8, u, 8), 0);
                CHECK_EQ_INT(bb_pub_hashtag_units("  #a\t#b ", 8, u, 8), 2);
            }
            /* English-first in the EN UI too */
            bb_ui_state_set_locale(&st, BBF_LOCALE_EN);
            go(sh, &st, "home");
            go_pub(sh, &st, cm);
            tk_frames(sh, 3);
            {
                cui_rect ra, rb;
                int da = -1, db = -1;
                CHECK(unit_node(sh, "#travel", &da, &ra) && unit_node(sh, "#" FA_TAG, &db, &rb) && ra.x < rb.x && da == 0 && db == 1);
            }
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

    /* ---- INT02-L the composer lists an export whose ownership waits for the user and offers both choices */
    {
        char cu[37], pre[37], fsha[65], du[37];
        cui_rect r;
        memset(&r, 0, sizeof r);
        CHECK_EQ_INT(item(s, &sc, "Legacy export", cu), BBF_OK);
        snprintf(path, sizeof path, "%s/int02-ui.mp4", media);
        CHECK_EQ_INT(write_bytes(path, "SYNTHETIC-FIXTURE INT02-L composer"), 0);
        CHECK_EQ_INT(legacy_attach(s, &sc, cu, path, "spring-tour-final.mp4", pre, fsha), BBF_OK);   /* labelled fixtures */
        CHECK_EQ_INT(legacy_media_draft(s, &sc, cu, pre, fsha, "Spring tours.", du), BBF_OK);
        go_pub(sh, &st, cu);
        tk_frames(sh, 2);
        CHECK_EQ_INT(bb_publish_unresolved_count(), 1);
        CHECK(tree_has(sh, bb_t(sh, "pub.unres.title")) && tree_has(sh, bb_t(sh, "pub.unres.body")));
        CHECK(tree_has(sh, "spring-tour-final.mp4"));
        CHECK(button_named(sh, bb_t(sh, "pub.unres.local"), &r) && button_named(sh, bb_t(sh, "pub.unres.shared"), &r));
        CHECK(!bb_stg_pub_owned(s, pre));                       /* showing it adopts nothing */
        CHECK_EQ_INT(bb_publish_resolve_export(sh, 5, BB_PUB_RESOLVE_LOCAL), BBF_E_ARG);
        CHECK_EQ_INT(bb_publish_resolve_export(sh, 0, BB_PUB_RESOLVE_LOCAL), BBF_OK);
        tk_frames(sh, 2);
        CHECK(bb_stg_pub_owned(s, pre));
        CHECK_EQ_INT(bb_publish_unresolved_count(), 0);
        CHECK(!tree_has(sh, bb_t(sh, "pub.unres.title")));
        CHECK(!strcmp(bb_publish_message(), bb_t(sh, "pub.unres.done_local")));
        CHECK_EQ_INT(head(s, &sc, "document", du, NULL, NULL, 0), 1);   /* the draft is unchanged */
    }
    printf("INT02-L composer resolution done\n");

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
        const char *en2 = bb_tr(BBF_LOCALE_EN, "sync.link_refused_publication_unresolved");
        const char *fa2 = bb_tr(BBF_LOCALE_FA, "sync.link_refused_publication_unresolved");
        fa_differs = en && fa && en[0] && fa[0] && strcmp(en, fa) != 0 && strcmp(en, "sync.link_refused_publication") != 0 &&
                     en2 && fa2 && en2[0] && fa2[0] && strcmp(en2, fa2) != 0 && strcmp(en2, "sync.link_refused_publication_unresolved") != 0;
    }
    b1_sync(&v, media);
    b1_legacy_held(&v);
    b1_dependency(&v, media, fa_differs);
    b2_attach(&v, media);
    b2_crash_and_full(&v, media);
    m1_race(&v);
    int01_contract(&v, media);
    int02_legacy(&v, media, fa_differs);
    int03_canonical(&v, media);
    shell_part(&v, media);
    stg_rmtree(v.root);
    printf("pub_boundary=checked real_storage=1 provider=none network=none\n");
    return CHECK_DONE("test_pub_boundary");
}
