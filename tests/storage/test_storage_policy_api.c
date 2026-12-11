/* PH03-W04-I01 — engineering candidate N-7..N-13 public wrappers (include/bbf/bbf_content_policy.h). Real SQLite, isolated
 * roots, no network. Asserts that each wrapper is the storage-private form unchanged (same status, same JSON, same
 * revision) plus the 1.5.0 conventions the wrapper adds (abi/size guards with nothing read or written, outs cleared on
 * every path). Policy behaviour itself is covered by test_storage_stage / test_storage_i02r01 / test_storage_d1 and is
 * not re-tested here.
 *  PA-01 guards: bad abi/size or NULL required ref -> BBF_E_ARG, outs cleared, no revision written
 *  PA-02 create_staged draft -> planned through the public form (two revisions, one call)
 *  PA-03 stage_check_json == bb_content_stage_check_json (allowed and stale_revision verdicts, byte-equal)
 *  PA-04 stage_set exact base; stale base refused, nothing written, outs cleared
 *  PA-05 approve (unlinked) binds the resulting revision; approval_state_json == private form; revoke demotes
 *  PA-06 authority view == bb_store_authority_json; local owner on never-linked; linked unknown until /me; set/clear
 *  PA-07 linked approve refused linked_approval_unavailable, nothing written
 *  PA-08 brief duplicates == private form */
#include "stg_test_util.h"
#include "bbf_check.h"
#include "bb_stg_sync_internal.h"
#include "bb_stg_policy.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_content_policy.h"
#include <stdlib.h>
#include <string.h>

#define ACC "1e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define TEN "2f3a4b5c-6d7e-4f2a-8b3c-4d5e6f7a8b9c"
#define DEV "0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7a"

static long long revs(bbf_store *s) { return stg_sql_int(s, "SELECT count(*) FROM entity_revision"); }
static void ref_init(bbf_rev_ref *r) { BBF_STRUCT_INIT_HEADER(*r, bbf_rev_ref, 1); }
static void head(bbf_store *s, const char *id, bbf_rev_ref *r) {
    bb_stg_head h;
    bb_stg_head_load(s, "content_item", id, &h);
    ref_init(r);
    r->rev = h.rev;
    bbf_strlcpy(r->sha256, h.sha256, sizeof r->sha256);
    bb_stg_head_free(&h);
}
static int same(const char *a, const char *b) {
    int ok = a && b && !strcmp(a, b);
    if (!ok) printf("  differs:\n   %s\n   %s\n", a ? a : "(null)", b ? b : "(null)");
    return ok;
}
static bbf_store *fresh(stg_env *v, const char *name, char b1[37], bbf_scope *sc) {
    bbf_error e;
    char ws[37];
    bbf_store *s;
    if (bbf_store_create_workspace(&v->cfg, name, ws, &e)) return NULL;
    s = bbf_store_open(&v->cfg, ws, &e);
    if (!s || bbf_brand_create(s, "A", "fa", b1, &e)) { bbf_store_close(s); return NULL; }
    stg_scope(s, b1, sc);
    return s;
}

static void test_unlinked(stg_env *v) {
    bbf_error e;
    char b1[37], cid[37], op[37], aid[37], *a, *b;
    bbf_scope sc;
    bbf_rev_ref out, base, bad, stale;
    long long before;
    const char *path[] = {"scripting", "pre_production", "filming", "editing", "review", NULL};
    int i;
    long long r0;
    bbf_store *s = fresh(v, "policy api", b1, &sc);
    if (!s) { CHECK(0); return; }
    r0 = revs(s);   /* workspace + brand revisions */
    /* PA-01 guards */
    ref_init(&out);
    out.rev = 7;
    cid[0] = 'x';
    memset(&bad, 0, sizeof bad);
    bad.abi = 2; bad.size = sizeof bad;
    CHECK(bbf_content_create_staged(s, &sc, "{\"title\":\"x\",\"format\":\"reel\"}", "planned", cid, (bbf_rev_ref *)&bad, &e) == BBF_E_ARG && cid[0] == 0);
    CHECK(revs(s) == r0);
    /* PA-02 create staged */
    ref_init(&out);
    CHECK(bbf_content_create_staged(s, &sc, "{\"title\":\"Forest walk\",\"format\":\"reel\"}", "planned", cid, &out, &e) == BBF_OK);
    CHECK(bb_stg_valid_id(cid) && out.rev == 2 && strlen(out.sha256) == 64 && revs(s) == r0 + 2);
    /* PA-03 check == private form */
    head(s, cid, &base);
    a = bbf_content_stage_check_json(s, &sc, cid, &base, "scripting", &e);
    b = bb_content_stage_check_json(s, &sc, cid, base.rev, base.sha256, "scripting", &e);
    CHECK(same(a, b) && stg_contains(a, "\"allowed\":true"));
    bbf_free(a); bbf_free(b);
    stale = base;
    stale.sha256[0] = stale.sha256[0] == 'a' ? 'b' : 'a';
    a = bbf_content_stage_check_json(s, &sc, cid, &stale, "scripting", &e);
    b = bb_content_stage_check_json(s, &sc, cid, stale.rev, stale.sha256, "scripting", &e);
    CHECK(same(a, b) && stg_contains(a, "stale_revision") && stg_contains(a, "\"allowed\":false"));
    bbf_free(a); bbf_free(b);
    CHECK(bbf_content_stage_check_json(s, &sc, cid, NULL, "scripting", &e) == NULL && e.code == BBF_E_ARG);
    /* PA-04 stale base refused, nothing written, outs cleared */
    before = revs(s);
    ref_init(&out); out.rev = 9; op[0] = 'x';
    CHECK(bbf_content_stage_set(s, &sc, cid, &stale, "scripting", &out, op, &e) != BBF_OK && out.rev == 0 && op[0] == 0 && revs(s) == before);
    CHECK(bbf_content_stage_set(s, &sc, cid, &base, "scripting", &bad, op, &e) == BBF_E_ARG && op[0] == 0 && revs(s) == before);
    for (i = 0; path[i]; i++) {
        head(s, cid, &base);
        ref_init(&out);
        CHECK(bbf_content_stage_set(s, &sc, cid, &base, path[i], &out, op, &e) == BBF_OK && out.rev == base.rev + 1);
    }
    /* PA-05 approve (unlinked local owner), state, revoke */
    head(s, cid, &base);
    ref_init(&out);
    CHECK(bbf_content_approve(s, &sc, cid, &base, "local owner", &out, aid, op, &e) == BBF_OK && out.rev == base.rev + 1 && aid[0]);
    a = bbf_content_approval_state_json(s, &sc, cid, &e);
    b = bb_content_approval_state_json(s, &sc, cid, &e);
    CHECK(same(a, b) && stg_contains(a, "\"effective\":true") && stg_contains(a, "\"state\":\"effective\""));
    bbf_free(a); bbf_free(b);
    CHECK(bbf_approval_revoke(s, &sc, aid, &e) == BBF_OK);
    a = bbf_content_approval_state_json(s, &sc, cid, &e);
    CHECK(a && stg_contains(a, "\"stage\":\"review\"") && stg_contains(a, "\"state\":\"revoked\""));
    bbf_free(a);
    /* PA-06 authority view: never-linked = local owner, every action, no expiry */
    a = bbf_store_get_authority(s, &e);
    b = bb_store_authority_json(s, &e);
    CHECK(same(a, b) && stg_contains(a, "\"basis\":\"local_owner\"") && stg_contains(a, "\"approve\""));
    bbf_free(a); bbf_free(b);
    /* PA-08 duplicates */
    a = bbf_brief_duplicates_json(s, &sc, &e);
    b = bb_brief_duplicates_json(s, &sc, &e);
    CHECK(same(a, b) && !strcmp(a, "[]"));
    bbf_free(a); bbf_free(b);
    bbf_store_close(s);
}

static void test_linked(stg_env *v) {
    bbf_error e;
    char b1[37], cid[37], op[37], aid[37], *a;
    bbf_scope sc;
    bbf_rev_ref out, base;
    long long before;
    const char *path[] = {"scripting", "pre_production", "filming", "editing", "review", NULL};
    int i;
    bbf_store *s = fresh(v, "policy api linked", b1, &sc);
    if (!s) { CHECK(0); return; }
    CHECK(bbf_sync_link(s, ACC, TEN, DEV, &e) == BBF_OK);
    /* PA-06 linked: unknown / awaiting membership, read only, until the composition root records /me */
    a = bbf_store_get_authority(s, &e);
    CHECK(a && stg_contains(a, "\"basis\":\"unknown\"") && stg_contains(a, "awaiting_membership") && stg_contains(a, "[\"read\"]"));
    bbf_free(a);
    ref_init(&out);
    CHECK(bbf_content_create_staged(s, &sc, "{\"title\":\"x\",\"format\":\"reel\"}", "draft", cid, &out, &e) == BBF_E_FORBIDDEN && cid[0] == 0 && out.rev == 0);
    CHECK(bbf_store_set_authority(s, "admin", 1, ACC, 0, &e) == BBF_OK);
    a = bbf_store_get_authority(s, &e);
    CHECK(a && stg_contains(a, "\"basis\":\"linked_live\"") && stg_contains(a, "\"role\":\"admin\""));
    bbf_free(a);
    CHECK(bbf_content_create_staged(s, &sc, "{\"title\":\"x\",\"format\":\"reel\"}", "draft", cid, &out, &e) == BBF_OK);
    for (i = 0; path[i]; i++) {
        head(s, cid, &base);
        CHECK(bbf_content_stage_set(s, &sc, cid, &base, path[i], &out, op, &e) == BBF_OK);
    }
    /* PA-07 linked approval unavailable (until W-5) */
    head(s, cid, &base);
    before = revs(s);
    ref_init(&out); aid[0] = 'x'; op[0] = 'x';
    CHECK(bbf_content_approve(s, &sc, cid, &base, "admin", &out, aid, op, &e) == BBF_E_UNSUPPORTED && stg_contains(e.message, "linked_approval_unavailable"));
    CHECK(out.rev == 0 && aid[0] == 0 && op[0] == 0 && revs(s) == before);
    a = bbf_content_stage_check_json(s, &sc, cid, &base, "approved", &e);
    CHECK(a && stg_contains(a, "\"allowed\":false"));
    bbf_free(a);
    CHECK(bbf_store_set_authority(s, NULL, 0, ACC, 0, &e) == BBF_OK);   /* clear -> unknown, read-only */
    a = bbf_store_get_authority(s, &e);
    CHECK(a && stg_contains(a, "\"basis\":\"unknown\""));
    bbf_free(a);
    bbf_store_close(s);
}

int main(void) {
    stg_env v;
    bb_stg_test_set_target_schema(0);
    stg_env_init(&v, "policy_api");
    test_unlinked(&v);
    test_linked(&v);
    stg_rmtree(v.root);
    return CHECK_DONE("test_storage_policy_api");
}
