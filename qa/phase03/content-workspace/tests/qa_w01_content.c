/* PH03-W-QA01 (QA-owned, independent): targeted probes of the PLAN-01 / PLAN-04 supported slice on the REAL C storage
 * through bbf_ui_context, exactly as the reviewed test binds it. Compiled against the reviewed source UNCHANGED via a
 * runner-local CMake include (see qa_targets.cmake); no reviewed file is edited.
 *
 * Every probe prints one machine-readable line:
 *   QA-W01 <id> result=<PASS|DEFECT|OBSERVED> <detail>
 * PASS    = the reviewed behaviour meets the obligation.
 * DEFECT  = the reviewed behaviour violates a stated obligation (finding; does not fail CTest).
 * OBSERVED= a measured fact recorded without a verdict.
 * CHECK() is used only for harness preconditions (a setup failure fails the test: evidence would be meaningless).
 *
 *  Q01 negative controls: identity (uppercase / nil / truncated UUID routes), scope (other brand / other workspace
 *      write through storage), revision (right rev + wrong sha, wrong rev + right sha) — storage refuses, head unchanged
 *  Q02 requested-revision display (bb_content_request with an old rev): head shown, mismatch stated
 *  Q03 unedited-field preservation, short fields (control) and long Persian fields (> 1001 characters, <= 2000)
 *  Q04 duplicate first-brief creation while the page edits a new brief (second handle creates one meanwhile)
 *  Q05 multiple live briefs: editing locked, warning shown, nothing written
 *  Q06 large content list (300 items > BB_CNT_MAX 256): count line and newest item visibility
 *  Q07 history limit (70 brief revisions > BB_HIST_MAX 64): head row present?
 *  Q08 server refusal (storage-level push_result status=rejected forbidden, NO server): item/board sync indicators
 *  Q09 long Persian title (400 characters, valid <= 500): board row title integrity (bytes, UTF-8 validity)
 *  Q10 stale save after the item was deleted elsewhere (tombstone): refused, draft kept */
#include "bb_ui_testkit.h"
#include "bb_content.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include <cJSON.h>
#include <stdlib.h>
#include <stdarg.h>
#if defined(_WIN32)
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MKDIR(p) mkdir(p, 0755)
#endif
#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif
#ifndef QA_EVIDENCE
#define QA_EVIDENCE "."
#endif

static int g_defects, g_pass, g_obs;
#if defined(__MINGW32__)
#define QA_PRINTF gnu_printf
#else
#define QA_PRINTF printf
#endif
#if defined(__GNUC__)
/* gnu_printf: UCRT vprintf supports C99 %zu / %lld (ms_printf checking would reject %zu) */
static void report(const char *id, int ok, const char *fmt, ...) __attribute__((format(QA_PRINTF, 3, 4)));
#endif
static void report(const char *id, int ok, const char *fmt, ...) {
    va_list ap;
    printf("QA-W01 %s result=%s ", id, ok > 0 ? "PASS" : ok == 0 ? "DEFECT" : "OBSERVED");
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    if (ok > 0) g_pass++; else if (ok == 0) g_defects++; else g_obs++;
}
static int snap(bb_shell *sh, const char *name) {
    char path[512];
    snprintf(path, sizeof path, "%s/QA_%s.png", QA_EVIDENCE, name);
    return bb_shell_write_png(sh, path);
}
static void go(bb_shell *sh, bb_ui_state *st, const char *path) {
    bbf_error e;
    bb_router_navigate_path(&st->router, path, &e);
    tk_frames(sh, 6);
}
static void go_content(bb_shell *sh, bb_ui_state *st, const char *id) {
    char p[96];
    snprintf(p, sizeof p, "work/content/%s", id);
    go(sh, st, p);
}
static int tree_has(bb_shell *sh, const char *needle) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++) {
        if (t->nodes[i].name && strstr(t->nodes[i].name, needle)) return 1;
        if (t->nodes[i].value && strstr(t->nodes[i].value, needle)) return 1;
    }
    return 0;
}
static void dump(bb_shell *sh, const char *tag, const char *const *needles, int nn) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i, k;
    for (i = 0; t && i < t->count; i++)
        for (k = 0; k < nn; k++)
            if ((t->nodes[i].name && strstr(t->nodes[i].name, needles[k])) || (t->nodes[i].value && strstr(t->nodes[i].value, needles[k]))) {
                printf("QA-W01-TREE %s name=[%s] value=[%s]\n", tag, t->nodes[i].name ? t->nodes[i].name : "", t->nodes[i].value ? t->nodes[i].value : "");
                break;
            }
}
static unsigned state_of(bb_shell *sh, const char *name) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i = tk_find(sh, name, NULL);
    return i >= 0 ? t->nodes[i].state : 0xFFFFFFFFu;
}
static long long head(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, char sha[65], char **data_out) {
    bbf_error e;
    char *j = bbf_entity_get_json(s, sc, kind, id, &e);
    cJSON *o = j ? cJSON_Parse(j) : NULL;
    long long rev = -1;
    if (data_out) *data_out = NULL;
    if (o) {
        cJSON *r = cJSON_GetObjectItem(o, "rev"), *h = cJSON_GetObjectItem(o, "sha256"), *d = cJSON_GetObjectItem(o, "data");
        rev = cJSON_IsNumber(r) ? (long long)r->valuedouble : -1;
        if (sha) bbf_strlcpy(sha, cJSON_IsString(h) ? h->valuestring : "", 65);
        if (data_out && d) *data_out = cJSON_PrintUnformatted(d);
    }
    cJSON_Delete(o);
    bbf_free(j);
    return rev;
}
static int count_live_briefs(bbf_store *s, const bbf_scope *sc, const char *cid) {
    bbf_error e;
    char *j = bbf_entity_list_json(s, sc, "brief", 0, &e);
    bb_brief b;
    int n = -1;
    if (j && bb_brief_find(j, cid, &b) == 0) n = b.live_count;
    bb_brief_free(&b);
    bbf_free(j);
    return n;
}
static char *jstr_member(const char *data, const char *k) {   /* owned copy of data[k] or NULL */
    cJSON *o = data ? cJSON_Parse(data) : NULL, *v = o ? cJSON_GetObjectItem(o, k) : NULL;
    char *r = NULL;
    if (cJSON_IsString(v)) r = bbf_strdup(v->valuestring);
    cJSON_Delete(o);
    return r;
}
static int utf8_valid(const char *s) {
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        int n = *p < 0x80 ? 0 : (*p & 0xE0) == 0xC0 ? 1 : (*p & 0xF0) == 0xE0 ? 2 : (*p & 0xF8) == 0xF0 ? 3 : -1;
        if (n < 0) return 0;
        p++;
        while (n--) { if ((*p & 0xC0) != 0x80) return 0; p++; }
    }
    return 1;
}
static size_t cps(const char *s) { size_t n = 0; for (; s && *s; s++) if (((unsigned char)*s & 0xC0) != 0x80) n++; return n; }
/* n Persian characters (each 2 bytes, U+0634 SHEEN) with a ZWNJ (3 bytes) every 7th: realistic mixed widths */
static char *persian(int n) {
    char *b = (char *)malloc((size_t)n * 3 + 1), *p = b;
    int i;
    for (i = 0; i < n; i++) {
        if (i % 7 == 6) { *p++ = (char)0xE2; *p++ = (char)0x80; *p++ = (char)0x8C; }
        else { *p++ = (char)0xD8; *p++ = (char)0xB4; }
    }
    *p = 0;
    return b;
}
static char *persian_pure(int n) {   /* n x U+0634, exactly 2 bytes each (no ZWNJ) */
    char *b = (char *)malloc((size_t)n * 2 + 1), *p = b;
    int i;
    for (i = 0; i < n; i++) { *p++ = (char)0xD8; *p++ = (char)0xB4; }
    *p = 0;
    return b;
}
static int create(bbf_store *s, const bbf_scope *sc, const char *kind, const char *data, char id[37]) {
    char op[37];
    bbf_rev_ref ref;
    bbf_error e;
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    return bbf_entity_create(s, sc, kind, NULL, data, id, &ref, op, &e);
}
static int update(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, long long rev, const char *sha, const char *data) {
    char op[37];
    bbf_rev_ref ref;
    bbf_error e;
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    return bbf_entity_update(s, sc, kind, id, rev, sha, data, &ref, op, &e);
}
static char *brief_json(const char *cid, const char *topic, const char *hook, const char *audience) {
    cJSON *d = cJSON_CreateObject();
    char *t, *r;
    cJSON_AddStringToObject(d, "content_id", cid);
    if (topic) cJSON_AddStringToObject(d, "topic", topic);
    if (hook) cJSON_AddStringToObject(d, "hook", hook);
    if (audience) cJSON_AddStringToObject(d, "audience", audience);
    t = cJSON_PrintUnformatted(d);
    cJSON_Delete(d);
    r = bbf_strdup(t);
    cJSON_free(t);
    return r;
}
static void bump(bbf_ui_context *ctx) { ctx->generation++; }

/* Q03 helper: brief with a given hook; page edits ONLY audience; returns 1 if hook preserved byte-exact */
static int preserve_probe(bb_shell *sh, bb_ui_state *st, bbf_store *s, const bbf_scope *sc, const char *title, const char *hook,
                          int *save_rc, long long *rev_after, int *valid_after, size_t *cps_after) {
    char cid[37], bid[37], sha[65], *data = NULL, *after;
    char tj[600];
    int ok;
    snprintf(tj, sizeof tj, "{\"title\":\"%s\",\"stage\":\"draft\"}", title);
    CHECK_EQ_INT(create(s, sc, "content_item", tj, cid), BBF_OK);
    data = brief_json(cid, "Topic kept", hook, NULL);
    CHECK_EQ_INT(create(s, sc, "brief", data, bid), BBF_OK);
    bbf_free(data);
    go(sh, st, "work/board");
    go_content(sh, st, cid);
    bb_content_edit_now();
    bb_content_draft_set(BB_BRIEF_AUDIENCE, "Only this field edited");
    *save_rc = bb_content_save_now(sh);
    tk_frames(sh, 3);
    *rev_after = head(s, sc, "brief", bid, sha, &data);
    after = jstr_member(data, "hook");
    ok = after && !strcmp(after, hook);
    *valid_after = after ? utf8_valid(after) : -1;
    *cps_after = after ? cps(after) : 0;
    bbf_free(after);
    cJSON_free(data);
    if (bb_content_editing()) { bb_content_edit_now(); }
    return ok;
}

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_ui_context ctx;
    bbf_paths p;
    bbf_store_config sc;
    bbf_store *wa, *wb;
    bbf_scope s1, s2, sb;
    char root[600], wsa[37], wsb[37], a1[37], a2[37], b1[37], cid[37], cid2[37], cidb[37], sha[65], sha2[65];
    char *data;
    long long rev;
    int i, rc;

    setvbuf(stdout, NULL, _IONBF, 0);
    MKDIR(QA_EVIDENCE);
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/qa-w01-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
    CHECK(bbf_mkdirs(root) == BBF_OK);
    CHECK(bbf_paths_init(&p, root, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER);
    sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS);
    sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    BBF_STRUCT_INIT_HEADER(ctx, bbf_ui_context, 1);
    ctx.generation = 1;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.context = &ctx;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    st.reduce_motion = 1;
    st.reduce_motion_follow_os = 0;
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("qa_w01_content");
    cui_a11y_enable(tk_ui(sh), true);
    bb_services_bind(&ctx);
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "QA Alpha", wsa, &e), BBF_OK);
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "QA Beta", wsb, &e), BBF_OK);
    wa = bbf_store_open(&sc, wsa, &e);
    wb = bbf_store_open(&sc, wsb, &e);
    CHECK(wa && wb);
    if (!wa || !wb) return CHECK_DONE("qa_w01_content");
    CHECK_EQ_INT(bbf_brand_create(wa, "QA Brand 1", "fa", a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(wa, "QA Brand 2", "en", a2, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(wb, "QA Brand B", "fa", b1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a1, &s1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a2, &s2, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wb, b1, &sb, &e), BBF_OK);
    ctx.workspace = wa;
    ctx.scope = s1;
    bump(&ctx);
    CHECK_EQ_INT(create(wa, &s1, "content_item", "{\"title\":\"QA identity item\",\"stage\":\"draft\"}", cid), BBF_OK);
    CHECK_EQ_INT(create(wa, &s2, "content_item", "{\"title\":\"QA other brand item\",\"stage\":\"draft\"}", cid2), BBF_OK);
    CHECK_EQ_INT(create(wb, &sb, "content_item", "{\"title\":\"QA other workspace item\",\"stage\":\"draft\"}", cidb), BBF_OK);

    /* ---------------- Q01 negative controls */
    {
        char up[37], trunc[37];
        int ok;
        bbf_strlcpy(up, cid, sizeof up);
        for (i = 0; up[i]; i++) if (up[i] >= 'a' && up[i] <= 'f') up[i] = (char)(up[i] - 32);
        go_content(sh, &st, up);
        ok = tree_has(sh, bb_t(sh, "cnt.bad_id")) && !tree_has(sh, "QA identity item");
        go_content(sh, &st, "00000000-0000-0000-0000-000000000000");
        ok = ok && tree_has(sh, bb_t(sh, "cnt.bad_id"));
        bbf_strlcpy(trunc, cid, 30);
        go_content(sh, &st, trunc);
        ok = ok && tree_has(sh, bb_t(sh, "cnt.bad_id"));
        report("Q01a-identity", ok, "uppercase/nil/truncated UUID routes -> not a content identity, nothing shown");
        go_content(sh, &st, cid2);
        ok = tree_has(sh, bb_t(sh, "cnt.wrong_scope")) && !tree_has(sh, "QA other brand item");
        go_content(sh, &st, cidb);
        ok = ok && tree_has(sh, bb_t(sh, "cnt.not_found")) && !tree_has(sh, "QA other workspace item");
        report("Q01b-scope-read", ok, "other brand -> wrong scope, other workspace -> not found, no title leaked");
        rev = head(wa, &s2, "content_item", cid2, sha, NULL);
        rc = update(wa, &s1, "content_item", cid2, rev, sha, "{\"title\":\"hijack\",\"stage\":\"draft\"}");
        ok = rc == BBF_E_FORBIDDEN && head(wa, &s2, "content_item", cid2, NULL, NULL) == rev;
        rc = update(wa, &s1, "content_item", cidb, 1, "0000000000000000000000000000000000000000000000000000000000000000",
                    "{\"title\":\"hijack\",\"stage\":\"draft\"}");
        ok = ok && rc != BBF_OK && head(wb, &sb, "content_item", cidb, NULL, NULL) == 1;
        report("Q01c-scope-write", ok, "storage refuses cross-brand (%s) and cross-workspace writes; heads unchanged", bbf_status_name(BBF_E_FORBIDDEN));
        rev = head(wa, &s1, "content_item", cid, sha, NULL);
        bbf_strlcpy(sha2, sha, sizeof sha2);
        sha2[0] = sha2[0] == 'a' ? 'b' : 'a';
        rc = update(wa, &s1, "content_item", cid, rev, sha2, "{\"title\":\"x\",\"stage\":\"draft\"}");
        ok = rc == BBF_E_CONFLICT;
        rc = update(wa, &s1, "content_item", cid, rev + 1, sha, "{\"title\":\"x\",\"stage\":\"draft\"}");
        ok = ok && rc == BBF_E_CONFLICT && head(wa, &s1, "content_item", cid, NULL, NULL) == rev;
        report("Q01d-revision", ok, "right rev + wrong sha and wrong rev + right sha both BBF_E_CONFLICT; head r%lld unchanged", rev);
    }

    /* ---------------- Q02 requested revision */
    {
        char *d;
        rev = head(wa, &s1, "content_item", cid, sha, NULL);
        CHECK_EQ_INT(update(wa, &s1, "content_item", cid, rev, sha, "{\"title\":\"QA identity item v2\",\"stage\":\"draft\"}"), BBF_OK);
        go(sh, &st, "work/board");
        bb_content_request(sh, cid, 1);
        tk_frames(sh, 6);
        d = NULL;
        report("Q02-requested-rev", tree_has(sh, bb_t(sh, "cnt.rev_requested")) && tree_has(sh, "QA identity item v2"),
               "request r1 while head r2: mismatch stated, head payload shown (old payload never substituted)");
        (void)d;
    }

    /* ---------------- Q03 unedited-field preservation */
    {
        int src, valid;
        size_t n;
        long long ra;
        int ok = preserve_probe(sh, &st, wa, &s1, "QA preserve short", "Short hook kept", &src, &ra, &valid, &n);
        report("Q03a-preserve-short", ok && src == BBF_OK, "edit audience only; hook byte-exact after save (rc=%s rev=%lld)", bbf_status_name(src), ra);
        {
            char *h = persian(1000);   /* ~2143 bytes > 2003-byte buffer, 1000 characters <= ShortText 2000 */
            size_t hb = strlen(h);
            ok = preserve_probe(sh, &st, wa, &s1, "QA preserve FA 1000", h, &src, &ra, &valid, &n);
            report("Q03b-preserve-fa-1000", ok && src == BBF_OK ? 1 : 0,
                   "hook=1000 FA chars (%zu bytes, valid ShortText); edit audience only -> save rc=%s rev=%lld hook_after_chars=%zu utf8_valid=%d",
                   hb, bbf_status_name(src), ra, n, valid);
            free(h);
            snap(sh, "Q03b_after_save_en-dark_1600x1000");
        }
        {
            char *h = persian(1900);
            size_t hb = strlen(h);
            ok = preserve_probe(sh, &st, wa, &s1, "QA preserve FA 1900", h, &src, &ra, &valid, &n);
            report("Q03c-preserve-fa-1900", ok && src == BBF_OK ? 1 : 0,
                   "hook=1900 FA chars (%zu bytes); edit audience only -> save rc=%s rev=%lld hook_after_chars=%zu utf8_valid=%d",
                   hb, bbf_status_name(src), ra, n, valid);
            free(h);
        }
    }

    {
        int src, valid;
        size_t n;
        long long ra;
        char *h = persian_pure(1500);
        int ok = preserve_probe(sh, &st, wa, &s1, "QA preserve FA pure 1500", h, &src, &ra, &valid, &n);
        report("Q03d-preserve-fa-pure-1500", ok && src == BBF_OK ? 1 : 0,
               "hook=1500 two-byte FA chars (%zu bytes); edit audience only -> save rc=%s brief_rev_after=%lld hook_after_chars=%zu utf8_valid=%d",
               strlen(h), bbf_status_name(src), ra, n, valid);
        snap(sh, "Q03d_after_save_en-dark_1600x1000");
        free(h);
        if (bb_content_editing()) { bb_content_edit_now(); }
    }

    /* ---------------- Q04 duplicate first-brief creation */
    {
        char c4[37], other_bid[37];
        bbf_store *other;
        CHECK_EQ_INT(create(wa, &s1, "content_item", "{\"title\":\"QA dup brief\",\"stage\":\"draft\"}", c4), BBF_OK);
        go(sh, &st, "work/board");
        go_content(sh, &st, c4);
        bb_content_edit_now();                                 /* new brief (no head) */
        bb_content_draft_set(BB_BRIEF_TOPIC, "Page topic");
        other = bbf_store_open(&sc, wsa, &e);
        CHECK(other != NULL);
        data = brief_json(c4, "Created elsewhere", NULL, NULL);
        CHECK_EQ_INT(create(other, &s1, "brief", data, other_bid), BBF_OK);
        bbf_free(data);
        bbf_store_close(other);
        rc = bb_content_save_now(sh);
        tk_frames(sh, 3);
        i = count_live_briefs(wa, &s1, c4);
        report("Q04-duplicate-brief", i == 1 && rc != BBF_OK ? 1 : 0,
               "page began a NEW brief, a second handle created one meanwhile; page save rc=%s live_briefs=%d (expected refusal, 1)",
               bbf_status_name(rc), i);
        go(sh, &st, "work/board");
        go_content(sh, &st, c4);
        tk_frames(sh, 4);
        /* ---------------- Q05 multiple live briefs (state produced by Q04 if it reproduced; else force it) */
        if (i < 2) { data = brief_json(c4, "Forced second", NULL, NULL); CHECK_EQ_INT(create(wa, &s1, "brief", data, other_bid), BBF_OK); bbf_free(data); go(sh, &st, "work/board"); go_content(sh, &st, c4); }
        {
            unsigned s8 = state_of(sh, bb_t(sh, "cnt.edit_brief"));
            int ok = tree_has(sh, bb_t(sh, "cnt.brief_multiple")) && s8 != 0xFFFFFFFFu && (s8 & CUI_A11Y_DISABLED);
            report("Q05-multiple-live", ok, "two live briefs -> warning shown, Edit disabled (no resolution path offered in this slice)");
            snap(sh, "Q05_multiple-briefs_en-dark_1600x1000");
        }
    }

    /* ---------------- Q09 long Persian title on the board */
    {
        char *t = persian(400), c9[37], tj[2000];
        bb_cnt_row row;
        char *j;
        int ok;
        snprintf(tj, sizeof tj, "{\"title\":\"%s\",\"stage\":\"draft\"}", t);
        CHECK_EQ_INT(create(wa, &s1, "content_item", tj, c9), BBF_OK);
        j = bbf_entity_get_json(wa, &s1, "content_item", c9, &e);
        CHECK(j != NULL);
        CHECK_EQ_INT(bb_cnt_parse(j, &row), 0);
        bbf_free(j);
        ok = !strcmp(row.title, t);
        report("Q09-fa-title-400", ok ? 1 : 0, "title=400 FA chars (%zu bytes, valid <= 500): model title %zu bytes, %zu chars, utf8_valid=%d",
               strlen(t), strlen(row.title), cps(row.title), utf8_valid(row.title));
        {   /* quick add of a 300-character Persian title (valid) through the page's own buffer */
            char *q = persian(300);
            rc = bb_content_quick_add(sh, q);
            {   /* what storage actually holds for the newest item */
                char *lj = bbf_entity_list_json(wa, &s1, "content_item", 0, &e);
                cJSON *a = lj ? cJSON_Parse(lj) : NULL, *last = a ? cJSON_GetArrayItem(a, cJSON_GetArraySize(a) - 1) : NULL;
                cJSON *d = last ? cJSON_GetObjectItem(last, "data") : NULL, *tt = d ? cJSON_GetObjectItem(d, "title") : NULL;
                const char *stored = cJSON_IsString(tt) ? tt->valuestring : "";
                report("Q09b-fa-quickadd-300", rc == BBF_OK && !strcmp(stored, q) ? 1 : 0,
                       "quick add of a valid 300-char FA title (%zu bytes) -> rc=%s; stored %zu chars / %zu bytes, identical=%d",
                       strlen(q), bbf_status_name(rc), cps(stored), strlen(stored), !strcmp(stored, q));
                cJSON_Delete(a);
                bbf_free(lj);
            }
            free(q);
        }
        {
            char *q = persian_pure(300);
            rc = bb_content_quick_add(sh, q);
            report("Q09c-fa-quickadd-pure-300", rc == BBF_OK ? 1 : 0, "quick add of a valid 300-char two-byte FA title (%zu bytes) -> rc=%s",
                   strlen(q), bbf_status_name(rc));
            free(q);
        }
        free(t);
    }

    /* ---------------- Q07 history limit */
    {
        char c7[37], b7[37];
        char txt[64];
        CHECK_EQ_INT(create(wa, &s1, "content_item", "{\"title\":\"QA history item\",\"stage\":\"draft\"}", c7), BBF_OK);
        data = brief_json(c7, "rev 1", NULL, NULL);
        CHECK_EQ_INT(create(wa, &s1, "brief", data, b7), BBF_OK);
        bbf_free(data);
        for (i = 2; i <= 70; i++) {
            snprintf(txt, sizeof txt, "rev %d", i);
            rev = head(wa, &s1, "brief", b7, sha, NULL);
            data = brief_json(c7, txt, NULL, NULL);
            CHECK_EQ_INT(update(wa, &s1, "brief", b7, rev, sha, data), BBF_OK);
            bbf_free(data);
        }
        go(sh, &st, "work/board");
        go_content(sh, &st, c7);
        tk_frames(sh, 4);
        {
            /* the page's own parser and cap on the storage history (what hist_list draws, newest first) */
            char *hj = bbf_entity_history_json(wa, &s1, "brief", b7, &e);
            static bb_hist_row hr[BB_HIST_MAX];
            int n = bb_hist_rows(hj, hr, BB_HIST_MAX), on_head = 0, k;
            long long maxrev = 0;
            for (k = 0; k < n; k++) { if (hr[k].on_head) on_head = 1; if (hr[k].rev > maxrev) maxrev = hr[k].rev; }
            bbf_free(hj);
            report("Q07-history-70", on_head && maxrev == 70 ? 1 : 0,
                   "70 brief revisions: page model keeps %d rows (BB_HIST_MAX=%d), newest kept rev=%lld, head row present=%d, oldest kept rev=%lld",
                   n, BB_HIST_MAX, maxrev, on_head, n > 0 ? hr[0].rev : 0);
            snap(sh, "Q07_history-70_en-dark_1600x1000");
        }
    }

    /* ---------------- Q08 server refusal (storage-level rejected result; NO server) */
    {
        char c8[37], b8[37];
        int refused = 0, shown_refusal, shown_synced, shown_pending;
        CHECK_EQ_INT(bbf_sync_link(wa, "0a0a0a0a-0000-4000-8000-0000000000a1", "0b0b0b0b-0000-4000-8000-0000000000b1",
                                   "0d0d0d0d-0000-4000-8000-0000000000d1", &e), BBF_OK);
        CHECK_EQ_INT(create(wa, &s1, "content_item", "{\"title\":\"QA item eight\",\"stage\":\"draft\"}", c8), BBF_OK);
        data = brief_json(c8, "before", NULL, NULL);
        CHECK_EQ_INT(create(wa, &s1, "brief", data, b8), BBF_OK);
        bbf_free(data);
        {   /* settle everything pending so far with exact accepted results (labelled storage-level ACK) */
            int round, seq = 1;
            for (round = 0; round < 40; round++) {
                char *req = bbf_sync_push_begin(wa, &s1, bbf_unix_ms(), 25, &e);
                cJSON *rq = req ? cJSON_Parse(req) : NULL, *ops = rq ? cJSON_GetObjectItem(rq, "ops") : NULL, *op;
                if (!req) break;
                cJSON_ArrayForEach(op, ops) {
                    cJSON *oid = cJSON_GetObjectItem(op, "op_id"), *er = cJSON_GetObjectItem(op, "entity_rev"), *es = cJSON_GetObjectItem(op, "sha256");
                    char res[400], s8[16];
                    if (!cJSON_IsString(oid) || !cJSON_IsNumber(er)) continue;
                    snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"accepted\",\"acked_rev\":%lld,\"acked_sha256\":%s%s%s,\"server_seq\":%d,\"duplicate\":false}",
                             oid->valuestring, (long long)er->valuedouble, cJSON_IsString(es) ? "\"" : "", cJSON_IsString(es) ? es->valuestring : "null",
                             cJSON_IsString(es) ? "\"" : "", seq++);
                    bbf_sync_push_result(wa, &s1, oid->valuestring, res, bbf_unix_ms(), 0, s8, &e);
                }
                cJSON_Delete(rq);
                bbf_free(req);
            }
        }
        /* the page edits the brief (local revision), then the server REFUSES it (viewer -> forbidden, contract fixture 08) */
        go(sh, &st, "work/board");
        go_content(sh, &st, c8);
        bb_content_edit_now();
        bb_content_draft_set(BB_BRIEF_GOAL, "Q08 goal edit");
        CHECK_EQ_INT(bb_content_save_now(sh), BBF_OK);
        tk_frames(sh, 3);
        {
            char *req = bbf_sync_push_begin(wa, &s1, bbf_unix_ms(), 25, &e);
            cJSON *rq = req ? cJSON_Parse(req) : NULL, *ops = rq ? cJSON_GetObjectItem(rq, "ops") : NULL, *op;
            cJSON_ArrayForEach(op, ops) {
                cJSON *oid = cJSON_GetObjectItem(op, "op_id");
                char res[300], s8[16];
                if (!cJSON_IsString(oid)) continue;
                snprintf(res, sizeof res, "{\"op_id\":\"%s\",\"status\":\"rejected\",\"problem\":{\"code\":\"forbidden\",\"status\":403,\"title\":\"Forbidden\"}}", oid->valuestring);
                if (bbf_sync_push_result(wa, &s1, oid->valuestring, res, bbf_unix_ms(), 0, s8, &e) == BBF_OK && !strcmp(s8, "failed")) refused++;
            }
            cJSON_Delete(rq);
            bbf_free(req);
        }
        CHECK(refused >= 1);
        go(sh, &st, "work/board");
        go_content(sh, &st, c8);
        tk_frames(sh, 4);
        { static const char *const nd[] = { "ync", "efused", "orbidden", "ailed", "ejected", "ending" }; dump(sh, "Q08-detail", nd, 6); }
        shown_synced = tree_has(sh, bb_t(sh, "cnt.item_synced"));
        shown_pending = tree_has(sh, bb_t(sh, "cnt.pending_badge")) || tree_has(sh, bb_t(sh, "cnt.item_pending"));
        shown_refusal = tree_has(sh, "orbidden") || tree_has(sh, "efused") || tree_has(sh, "ejected") || tree_has(sh, "ailed");
        rev = head(wa, &s1, "brief", b8, NULL, NULL);
        snap(sh, "Q08_server-refused_en-dark_1600x1000");
        report("Q08a-refusal-item", shown_refusal ? 1 : 0,
               "%d op(s) refused by the (storage-level) server result 'forbidden'; local brief head b%lld stays; detail shows synced=%d pending=%d refusal=%d",
               refused, rev, shown_synced, shown_pending, shown_refusal);
        go(sh, &st, "work/board");
        tk_frames(sh, 4);
        snap(sh, "Q08_board_server-refused_en-dark_1600x1000");
        { static const char *const nd[] = { "ync", "efused", "orbidden", "ailed", "ejected", "waiting" }; dump(sh, "Q08-board", nd, 6); }
        report("Q08b-refusal-board", (tree_has(sh, "orbidden") || tree_has(sh, "ailed") || tree_has(sh, "efused") || tree_has(sh, "ejected")) ? 1 : 0,
               "board sync line after refusal mentions the refusal=%d, says pending=%d",
               tree_has(sh, "orbidden") || tree_has(sh, "ailed") || tree_has(sh, "efused") || tree_has(sh, "ejected"), tree_has(sh, bb_t(sh, "cnt.sync_pending_n")));
    }

    /* ---------------- Q10 tombstone during edit */
    {
        char c10[37], b10[37];
        CHECK_EQ_INT(create(wa, &s1, "content_item", "{\"title\":\"QA tombstone\",\"stage\":\"draft\"}", c10), BBF_OK);
        data = brief_json(c10, "will be deleted", NULL, NULL);
        CHECK_EQ_INT(create(wa, &s1, "brief", data, b10), BBF_OK);
        bbf_free(data);
        go(sh, &st, "work/board");
        go_content(sh, &st, c10);
        bb_content_edit_now();
        bb_content_draft_set(BB_BRIEF_GOAL, "draft after delete");
        rev = head(wa, &s1, "brief", b10, sha, NULL);
        {
            char op[37];
            rc = bbf_entity_delete(wa, &s1, "brief", b10, rev, sha, op, &e);
        }
        if (rc != BBF_OK) report("Q10-tombstone", -1, "bbf_entity_delete unavailable rc=%s; probe NOT RUN", bbf_status_name(rc));
        else {
            rc = bb_content_save_now(sh);
            report("Q10-tombstone", rc != BBF_OK && bb_content_editing() ? 1 : 0, "brief deleted elsewhere during edit: save rc=%s, draft kept=%d",
                   bbf_status_name(rc), bb_content_editing());
        }
    }

    /* ---------------- Q06 large content list (last: it changes the board for everything after) */
    {
        char t[64], last[37];
        int n0 = 0;
        {
            char *j = bbf_entity_list_json(wa, &s1, "content_item", 0, &e);
            cJSON *a = j ? cJSON_Parse(j) : NULL;
            n0 = a ? cJSON_GetArraySize(a) : 0;
            cJSON_Delete(a);
            bbf_free(j);
        }
        for (i = n0; i < 300; i++) {
            snprintf(t, sizeof t, "{\"title\":\"QA bulk %03d\",\"stage\":\"draft\"}", i);
            CHECK_EQ_INT(create(wa, &s1, "content_item", t, last), BBF_OK);
        }
        go(sh, &st, "home");
        go(sh, &st, "work/board");
        tk_frames(sh, 4);
        {
            char line[64];
            int nrows = bb_content_visible_rows();
            snprintf(line, sizeof line, "300 %s", bb_t(sh, "cnt.items"));
            bb_content_board_filters(0, 0, 0, "QA bulk 299");
            tk_frames(sh, 4);
            {
                char opn[96];
                int found;
                snprintf(opn, sizeof opn, "%s QA bulk 299", bb_t(sh, "cnt.open"));
                found = tk_find(sh, opn, NULL) >= 0;
                report("Q06-large-list", nrows == 300 && found ? 1 : 0,
                       "300 items in scope: board model rows=%d (BB_CNT_MAX=%d), count line shows '300 items'=%d, newest card 'QA bulk 299' reachable by filter=%d",
                       nrows, BB_CNT_MAX, tree_has(sh, line), found);
            }
            snap(sh, "Q06_filter-newest_en-dark_1600x1000");
            bb_content_board_filters(0, 0, 0, "");
            (void)line;
        }
    }

    printf("QA-W01 SUMMARY pass=%d defect=%d observed=%d real_storage=1 server=none\n", g_pass, g_defects, g_obs);
    bb_shell_destroy(sh);
    bb_services_bind(NULL);
    bb_content_reset_view();
    bbf_store_close(wa);
    bbf_store_close(wb);
    return CHECK_DONE("qa_w01_content");
}
