/* PH08-ANL-I01 local Analytics workspace acceptance. Model checks plus the headless native shell on the REAL C storage
 * (SQLite WAL store, bbf_storage_sync) bound through bbf_ui_context exactly as the composition root binds it: no adapter,
 * no mock, no provider, no network. Every metric value in this test is a SYNTHETIC fixture typed or written by the test
 * and labelled as such; nothing is fetched or presented as Instagram data.
 *
 *  ANL-T01 unavailable states: no workspace; malformed id; unknown id; another brand's id (nothing of it shown)
 *  ANL-T02 deterministic calculations: ppm rounding, percent/ratio text, explicit numerator/denominator, zero
 *          denominators, missing numerator/denominator, medians (odd/even), count parsing (Persian digits, grouping,
 *          empty vs 0, negative / decimal / overflow refused)
 *  ANL-T03 date boundaries: calendar validity (leap years), period order, observed before end, future, publication
 *          after observation; range selection inclusive at both ends, boundary-crossing periods excluded and counted,
 *          year boundary
 *  ANL-T04 exact content identity: ANL-02 opens analytics/content/<exact uuid>; a new record binds id + rev + digest;
 *          after the content changes the record states the older revision (identity drift), never re-binds silently
 *  ANL-T05 manual entry + persistence: typed through the real input path; not provided -> null, 0 -> 0; verification
 *          required; one document revision per save; a new store handle (restart) shows it unchanged
 *  ANL-T06 missing data: "—" with reason, never 0; n of N; rates unavailable with the missing part
 *  ANL-T07 revisions + conflicts: a revision keeps history; a concurrent update -> save refused (CONFLICT), edit kept,
 *          head untouched; reload shows the other writer's values
 *  ANL-T08 workspace isolation + authority: another brand's records never counted or shown; a scope switch drops the
 *          view; a linked workspace is read only (UI gate) and storage refuses the write (nothing written)
 *  ANL-T09 restart recovery: an unsaved revision is autosaved in storage; after a restart it is offered and restored; a
 *          stale autosave can only be discarded
 *  ANL-T10 summaries, comparisons and structured findings: cohort (same format, similar age), small sample, no
 *          publication date, pooled engagement, findings JSON (schema, caveat, record identity), deterministic output;
 *          gated provider / AI rows
 *  ANL-T11 EN/FA x dark/light, 1600x1000 and 1280x720 snapshots (headless evidence) */
#include "bb_ui_testkit.h"
#include "bb_analytics.h"
#include "bb_content.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_sync.h"
#include "../../src/storage/bb_stg_policy.h"
#include <cJSON.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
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
#ifndef BB_UI_EVIDENCE
#define BB_UI_EVIDENCE "."
#endif

/* GCC -Wformat-truncation (-O3, MinGW) cannot see that UI text is bounded; display strings are composed through this
 * vsnprintf wrapper (always terminated; a cut display string is never data: stored values are never built here) */
static int sfmt(char *out, size_t cap, const char *fmt, ...) BBF_PRINTF(3, 4);
static int sfmt(char *out, size_t cap, const char *fmt, ...) {
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(out, cap, fmt, ap);
    va_end(ap);
    return n;
}
static char g_clip[65536];
static void clip_set(void *u, const char *t) { (void)u; bbf_strlcpy(g_clip, t ? t : "", sizeof g_clip); }
static const char *clip_get(void *u) { (void)u; return g_clip; }

static int snap(bb_shell *sh, const char *name) {
    char path[512];
    sfmt(path, sizeof path, "%s/ANL_%s.png", BB_UI_EVIDENCE, name);
    return bb_shell_write_png(sh, path);
}
static void set_look(bb_ui_state *st, int fa, int light) {
    bb_theme_cancel(&st->theme);
    bb_theme_set_mode(&st->theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(st, NULL);
    bb_ui_state_set_locale(st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
}
static void go(bb_shell *sh, bb_ui_state *st, const char *path) {
    bbf_error e;
    bb_router_navigate_path(&st->router, path, &e);
    tk_frames(sh, 6);
}
static void go_c(bb_shell *sh, bb_ui_state *st, const char *id) {
    char p[96];
    sfmt(p, sizeof p, "analytics/content/%s", id);
    go(sh, st, p);
}
static int tree_has(bb_shell *sh, const char *needle) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++) {
        if (t->nodes[i].rect.w <= 0) continue;
        if (t->nodes[i].name && strstr(t->nodes[i].name, needle)) return 1;
        if (t->nodes[i].value && strstr(t->nodes[i].value, needle)) return 1;
    }
    return 0;
}
static void dump(bb_shell *sh, const char *tag) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    if (!getenv("ANL_DUMP")) return;
    printf("-- dump %s\n", tag);
    for (i = 0; t && i < t->count; i++)
        printf("  a11y[%d] role=%d w=%.0f name=%s value=%.80s state=%x\n", i, (int)t->nodes[i].role, t->nodes[i].rect.w,
               t->nodes[i].name ? t->nodes[i].name : "", t->nodes[i].value ? t->nodes[i].value : "", t->nodes[i].state);
}
static unsigned state_of(bb_shell *sh, const char *name) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i = tk_find(sh, name, NULL);
    return i >= 0 ? t->nodes[i].state : 0xFFFFFFFFu;
}
static const char *value_of(bb_shell *sh, const char *name) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i = tk_find(sh, name, NULL);
    return i >= 0 && t->nodes[i].value ? t->nodes[i].value : "";
}
static int count_docs(bbf_store *s, const bbf_scope *sc) {
    bbf_error e;
    char *j = bbf_entity_list_json(s, sc, "document", 0, &e);
    cJSON *a = j ? cJSON_Parse(j) : NULL;
    int n = a ? cJSON_GetArraySize(a) : -1;
    cJSON_Delete(a);
    bbf_free(j);
    return n;
}
static long long head(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, char sha[65], char *data_out, size_t cap) {
    bbf_error e;
    char *j = bbf_entity_get_json(s, sc, kind, id, &e);
    cJSON *o = j ? cJSON_Parse(j) : NULL;
    long long rev = -1;
    if (o) {
        cJSON *r = cJSON_GetObjectItem(o, "rev"), *h = cJSON_GetObjectItem(o, "sha256"), *d = cJSON_GetObjectItem(o, "data");
        rev = cJSON_IsNumber(r) ? (long long)r->valuedouble : -1;
        if (sha) bbf_strlcpy(sha, cJSON_IsString(h) ? h->valuestring : "", 65);
        if (data_out && d) { char *t = cJSON_PrintUnformatted(d); bbf_strlcpy(data_out, t ? t : "", cap); cJSON_free(t); }
    }
    cJSON_Delete(o);
    bbf_free(j);
    return rev;
}
static int create_item(bbf_store *s, const bbf_scope *sc, const char *title, const char *format, char id[37]) {
    char op[37], data[600];
    bbf_rev_ref ref;
    bbf_error e;
    sfmt(data, sizeof data, "{\"title\":\"%s\",\"stage\":\"draft\",\"format\":\"%s\"}", title, format);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    return bbf_entity_create(s, sc, "content_item", NULL, data, id, &ref, op, &e);
}
static int retitle(bbf_store *s, const bbf_scope *sc, const char *id, const char *title) {
    char data[2048], sha[65], op[37];
    long long rev = head(s, sc, "content_item", id, sha, data, sizeof data);
    cJSON *o = cJSON_Parse(data);
    bbf_rev_ref ref;
    bbf_error e;
    char *t;
    int rc;
    cJSON_ReplaceItemInObject(o, "title", cJSON_CreateString(title));
    t = cJSON_PrintUnformatted(o);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    rc = bbf_entity_update(s, sc, "content_item", id, rev, sha, t, &ref, op, &e);
    cJSON_free(t);
    cJSON_Delete(o);
    return rc;
}
/* fixture (labelled SYNTHETIC): a record written through the model's own builder at the content's exact head */
static int record(bbf_store *s, const bbf_scope *sc, const char *cid, const char *start, const char *end, const char *obs,
                  const char *pub, long long views, long long reach, long long likes, long long comments, long long shares,
                  long long saves, char out_id[37]) {
    bb_anl_fields f;
    char sha[65], op[37], id[37];
    long long rev = head(s, sc, "content_item", cid, sha, NULL, 0);
    bbf_rev_ref ref;
    bbf_error e;
    char *d;
    int why, rc;
    memset(&f, 0, sizeof f);
    bbf_strlcpy(f.period_start, start, sizeof f.period_start);
    bbf_strlcpy(f.period_end, end, sizeof f.period_end);
    bbf_strlcpy(f.observed_on, obs, sizeof f.observed_on);
    if (pub) bbf_strlcpy(f.published_on, pub, sizeof f.published_on);
    bbf_strlcpy(f.reference, "SYNTHETIC test fixture (not Instagram data)", sizeof f.reference);
    f.verified = 1;
#define SETM(m, x) do { if ((x) >= 0) { f.has[m] = 1; f.val[m] = (x); } } while (0)
    SETM(BB_ANL_M_VIEWS, views);
    SETM(BB_ANL_M_REACH, reach);
    SETM(BB_ANL_M_LIKES, likes);
    SETM(BB_ANL_M_COMMENTS, comments);
    SETM(BB_ANL_M_SHARES, shares);
    SETM(BB_ANL_M_SAVES, saves);
#undef SETM
    d = bb_anl_record_build(NULL, cid, rev, sha, &f, -1, "2026-12-08T06:00:00Z", &why, &e);
    if (!d) return BBF_E_ARG;
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    rc = bbf_entity_create(s, sc, "document", NULL, d, id, &ref, op, &e);
    bbf_free(d);
    if (out_id) bbf_strlcpy(out_id, id, 37);
    return rc;
}
static long long D(const char *ymd) {
    long long d = -1;
    bb_anl_date_parse(ymd, &d);
    return d;
}
static void bump(bbf_ui_context *ctx) { ctx->generation++; }
/* the editable field named `field` (its label text shares the name) */
static int click_field(bb_shell *sh, const char *field) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].rect.w > 0 && ((int)t->nodes[i].role == CUI_A11Y_EDIT || (int)t->nodes[i].role == CUI_A11Y_TEXTAREA) &&
            t->nodes[i].name && !strcmp(t->nodes[i].name, field)) {
            cui_rect r = t->nodes[i].rect;
            tk_click_at(sh, r.x + r.w / 2, r.y + r.h / 2);
            return 1;
        }
    fprintf(stderr, "field not found: %s\n", field);
    return 0;
}
static void type_into(bb_shell *sh, const char *field, const char *text) {
    cui_ctx *ui = tk_ui(sh);
    CHECK(click_field(sh, field));
    cui_input_text(ui, text);
    tk_frames(sh, 3);
}

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_ui_context ctx;
    bbf_paths p;
    bbf_store_config sc;
    bbf_store *wa = NULL, *wl = NULL;
    bbf_scope s1, s2, sl;
    cui_platform_iface plat;
    char root[600], wsa[37], wsl[37], b1[37], b2[37], bl[37];
    char reel1[37], reel2[37], reel3[37], reel4[37], img1[37], car1[37], other[37], lk[37];
    char r_id[37] = "", sha[65], data[8192];
    long long rev;
    int i, rc;

    setvbuf(stdout, NULL, _IONBF, 0);
    MKDIR(BB_UI_EVIDENCE);
    bbf_platform_init(NULL);

    /* ---- ANL-T02 deterministic calculations (model) */
    {
        bb_anl_fields f;
        bb_anl_ratio r;
        char t[48];
        long long v = 0, a[4] = { 9, 1, 5, 3 };
        CHECK_EQ_INT((int)bb_anl_ppm(1, 3), 333333);
        CHECK_EQ_INT((int)bb_anl_ppm(2, 3), 666667);            /* half up */
        CHECK_EQ_INT((int)bb_anl_ppm(1, 2000000), 1);           /* 0.5 ppm rounds up */
        CHECK_EQ_INT((int)bb_anl_ppm(1, 0), -1);                /* zero denominator: no value */
        CHECK(bb_anl_ppm(BB_ANL_METRIC_MAX, 1) == 1000000000000000000LL);   /* no overflow at the input limit */
        bb_anl_fmt_percent(19000, t, sizeof t);
        CHECK(!strcmp(t, "1.90%"));
        bb_anl_fmt_percent(5, t, sizeof t);
        CHECK(!strcmp(t, "0.00%"));
        bb_anl_fmt_percent(50, t, sizeof t);
        CHECK(!strcmp(t, "0.01%"));
        bb_anl_fmt_ratio(2400000, t, sizeof t);
        CHECK(!strcmp(t, "2.40x"));
        memset(&f, 0, sizeof f);
        f.has[BB_ANL_M_REACH] = 1; f.val[BB_ANL_M_REACH] = 98900;
        f.has[BB_ANL_M_LIKES] = 1; f.val[BB_ANL_M_LIKES] = 4100;
        f.has[BB_ANL_M_COMMENTS] = 1; f.val[BB_ANL_M_COMMENTS] = 212;
        f.has[BB_ANL_M_SHARES] = 1; f.val[BB_ANL_M_SHARES] = 740;
        f.has[BB_ANL_M_SAVES] = 1; f.val[BB_ANL_M_SAVES] = 1880;
        bb_anl_calc(&f, BB_ANL_C_ENGAGEMENT, &r);
        CHECK_EQ_INT(r.state, BB_ANL_R_OK);
        CHECK(r.num == 6932 && r.den == 98900 && r.den_metric == BB_ANL_M_REACH);
        CHECK(r.ppm == (6932LL * 1000000 + 49450) / 98900);
        bb_anl_calc(&f, BB_ANL_C_SAVE_RATE, &r);
        CHECK(r.state == BB_ANL_R_OK && r.num == 1880 && r.den == 98900 && r.ppm == 19009);
        bb_anl_calc(&f, BB_ANL_C_VIEWS_PER_REACH, &r);   /* views not provided: never 0 */
        CHECK(r.state == BB_ANL_R_MISSING_NUM && r.missing == BB_ANL_M_VIEWS && r.ppm == 0);
        bb_anl_calc(&f, BB_ANL_C_FOLLOW_RATE, &r);       /* follows and profile visits both missing */
        CHECK(r.state == BB_ANL_R_MISSING_NUM && r.missing == BB_ANL_M_FOLLOWS);
        f.has[BB_ANL_M_FOLLOWS] = 1; f.val[BB_ANL_M_FOLLOWS] = 0;   /* an observed 0 is a value */
        bb_anl_calc(&f, BB_ANL_C_FOLLOW_RATE, &r);
        CHECK(r.state == BB_ANL_R_MISSING_DEN && r.missing == BB_ANL_M_PROFILE_VISITS);
        f.has[BB_ANL_M_PROFILE_VISITS] = 1; f.val[BB_ANL_M_PROFILE_VISITS] = 0;
        bb_anl_calc(&f, BB_ANL_C_FOLLOW_RATE, &r);
        CHECK(r.state == BB_ANL_R_ZERO_DEN && r.num == 0 && r.den == 0);
        f.val[BB_ANL_M_REACH] = 0;
        bb_anl_calc(&f, BB_ANL_C_ENGAGEMENT, &r);
        CHECK(r.state == BB_ANL_R_ZERO_DEN);
        f.has[BB_ANL_M_COMMENTS] = 0;
        bb_anl_calc(&f, BB_ANL_C_ENGAGEMENT, &r);
        CHECK(r.state == BB_ANL_R_MISSING_NUM && r.missing == BB_ANL_M_COMMENTS);
        CHECK(bb_anl_median_x2(a, 4) == 8);            /* (3 + 5) */
        CHECK(bb_anl_median_x2(a, 3) == 10);           /* 5 */
        CHECK(bb_anl_median_x2(a, 2) == 10);           /* (1 + 9) */
        CHECK(bb_anl_median_x2(a, 0) == 0);
        CHECK(bb_anl_parse_count("", &v) == 0 && bb_anl_parse_count("   ", &v) == 0);
        CHECK(bb_anl_parse_count("0", &v) == 1 && v == 0);
        CHECK(bb_anl_parse_count("96,400", &v) == 1 && v == 96400);
        CHECK(bb_anl_parse_count("\xDB\xB9\xDB\xB6\xD9\xAC\xDB\xB4\xDB\xB0\xDB\xB0", &v) == 1 && v == 96400);   /* ۹۶٬۴۰۰ */
        CHECK(bb_anl_parse_count("\xD9\xA1\xD9\xA2", &v) == 1 && v == 12);                                      /* ١٢ */
        CHECK(bb_anl_parse_count("-5", &v) == -1);
        CHECK(bb_anl_parse_count("1.5", &v) == -1);
        CHECK(bb_anl_parse_count("12k", &v) == -1);
        CHECK(bb_anl_parse_count("1000000000000", &v) == 1 && v == BB_ANL_METRIC_MAX);
        CHECK(bb_anl_parse_count("1000000000001", &v) == -1);
        CHECK(bb_anl_parse_count("99999999999999999999999", &v) == -1);
    }
    printf("ANL-T02 done\n");

    /* ---- ANL-T03 date validity and boundaries (model) */
    {
        bb_anl_fields f;
        long long d = 0;
        char t[11];
        CHECK(bb_anl_date_parse("2028-02-29", &d) == 0);
        CHECK(bb_anl_date_parse("2026-02-29", &d) == -1);
        CHECK(bb_anl_date_parse("2000-02-29", &d) == 0);
        CHECK(bb_anl_date_parse("2100-02-29", &d) == -1);
        CHECK(bb_anl_date_parse("2026-13-01", &d) == -1);
        CHECK(bb_anl_date_parse("2026-11-31", &d) == -1);
        CHECK(bb_anl_date_parse("2026-1-01", &d) == -1);
        CHECK(bb_anl_date_parse("1970-01-01", &d) == 0 && d == 0);
        CHECK(D("2027-01-01") - D("2026-12-31") == 1);
        CHECK(D("2028-03-01") - D("2028-02-28") == 2);
        bb_anl_date_format(D("2028-02-29"), t);
        CHECK(!strcmp(t, "2028-02-29"));
        memset(&f, 0, sizeof f);
        strcpy(f.period_start, "2026-11-01");
        strcpy(f.period_end, "2026-11-07");
        strcpy(f.observed_on, "2026-11-07");   /* same day as the period end: allowed */
        f.has[BB_ANL_M_VIEWS] = 1;
        f.val[BB_ANL_M_VIEWS] = 10;
        CHECK_EQ_INT(bb_anl_fields_check(&f, D("2026-12-01"), NULL), BB_ANL_V_NOT_VERIFIED);
        f.verified = 1;
        CHECK_EQ_INT(bb_anl_fields_check(&f, D("2026-12-01"), NULL), BB_ANL_V_OK);
        strcpy(f.period_start, "2026-11-08");
        CHECK_EQ_INT(bb_anl_fields_check(&f, D("2026-12-01"), NULL), BB_ANL_V_PERIOD_ORDER);
        strcpy(f.period_start, "2026-11-01");
        strcpy(f.observed_on, "2026-11-06");
        CHECK_EQ_INT(bb_anl_fields_check(&f, D("2026-12-01"), NULL), BB_ANL_V_OBSERVED_BEFORE_END);
        strcpy(f.observed_on, "2026-12-02");
        CHECK_EQ_INT(bb_anl_fields_check(&f, D("2026-12-01"), NULL), BB_ANL_V_FUTURE);
        CHECK_EQ_INT(bb_anl_fields_check(&f, -1, NULL), BB_ANL_V_OK);   /* no clock: future check skipped */
        strcpy(f.observed_on, "2026-11-07");
        strcpy(f.published_on, "2026-11-08");
        CHECK_EQ_INT(bb_anl_fields_check(&f, D("2026-12-01"), NULL), BB_ANL_V_PUBLISHED_AFTER);
        strcpy(f.published_on, "2026-02-30");
        CHECK_EQ_INT(bb_anl_fields_check(&f, D("2026-12-01"), NULL), BB_ANL_V_DATE);
        f.published_on[0] = 0;
        f.has[BB_ANL_M_VIEWS] = 0;
        CHECK_EQ_INT(bb_anl_fields_check(&f, D("2026-12-01"), NULL), BB_ANL_V_NO_METRIC);
        f.has[BB_ANL_M_VIEWS] = 1;
        strcpy(f.remote_id, "1798 4");
        CHECK_EQ_INT(bb_anl_fields_check(&f, D("2026-12-01"), NULL), BB_ANL_V_REMOTE_ID);
    }

    /* ---- shell + storage */
    sfmt(root, sizeof root, "%s/ui-analytics-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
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
    if (!sh) return CHECK_DONE("test_ui_analytics");
    cui_a11y_enable(tk_ui(sh), true);
    memset(&plat, 0, sizeof plat);
    plat.set_clipboard = clip_set;
    plat.get_clipboard = clip_get;
    cui_set_platform(tk_ui(sh), &plat);

    /* ---- ANL-T01 unavailable: no workspace, ids */
    bb_services_bind(&ctx);
    go(sh, &st, "analytics");
    CHECK(tree_has(sh, bb_t(sh, "anl.no_workspace_title")));
    go(sh, &st, "analytics/content/5b0a1c2d-0000-4000-8000-000000000001");
    CHECK(tree_has(sh, bb_t(sh, "anl.no_workspace_title")));
    snap(sh, "ANL-01_no-workspace_en-dark_1600x1000");
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Kooch Travel Studio", wsa, &e), BBF_OK);
    wa = bbf_store_open(&sc, wsa, &e);
    CHECK(wa != NULL);
    if (!wa) return CHECK_DONE("test_ui_analytics");
    CHECK_EQ_INT(bbf_brand_create(wa, "Kooch Travel", "fa", b1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(wa, "Kooch Tea", "en", b2, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, b1, &s1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, b2, &s2, &e), BBF_OK);
    ctx.workspace = wa;
    ctx.scope = s1;
    bump(&ctx);
    CHECK_EQ_INT(create_item(wa, &s1, "Zereshk polo with a guide's mom", "reel", reel1), BBF_OK);
    CHECK_EQ_INT(create_item(wa, &s1, "Autumn forest", "reel", reel2), BBF_OK);
    CHECK_EQ_INT(create_item(wa, &s1, "Tehran rooftops", "reel", reel3), BBF_OK);
    CHECK_EQ_INT(create_item(wa, &s1, "Bazaar morning", "reel", reel4), BBF_OK);
    CHECK_EQ_INT(create_item(wa, &s1, "Saffron tea ritual", "image", img1), BBF_OK);
    CHECK_EQ_INT(create_item(wa, &s1, "Hyrcanian forest carousel", "carousel", car1), BBF_OK);
    CHECK_EQ_INT(create_item(wa, &s2, "Tea brand only", "reel", other), BBF_OK);
    go(sh, &st, "analytics");
    CHECK(tree_has(sh, bb_t(sh, "anl.compare_empty")));
    CHECK(tree_has(sh, bb_t(sh, "anl.gate.insights")));
    go(sh, &st, "analytics/content/not-a-uuid");
    CHECK(tree_has(sh, bb_t(sh, "anl.bad_id_title")));
    go(sh, &st, "analytics/content/5b0a1c2d-0000-4000-8000-000000000001");
    CHECK(tree_has(sh, bb_t(sh, "anl.unavailable_item")));
    go_c(sh, &st, other);   /* another brand's item: refused by scope, nothing of it shown */
    CHECK(!tree_has(sh, "Tea brand only"));
    CHECK(tree_has(sh, bb_t(sh, "anl.unavailable_item")));
    {   /* the tab without an id: choose content */
        bb_router_navigate_id(&st.router, "ANL-02", NULL, 0, &e);
        tk_frames(sh, 6);
        dump(sh, "pick");
    }
    CHECK(tree_has(sh, bb_t(sh, "anl.pick_title")));
    CHECK_EQ_INT(count_docs(wa, &s1), 0);
    printf("ANL-T01 done\n");

    /* ---- ANL-T04 + ANL-T05 exact identity, manual entry typed through the real input path, persistence */
    {
        char want[160], d[8192];
        cJSON *o, *b, *m;
        bb_shell_resize(sh, 1600, 1700, 1.0f);   /* the whole editor in the viewport: every click is a real click */
        go_c(sh, &st, reel1);
        rev = head(wa, &s1, "content_item", reel1, sha, NULL, 0);
        sfmt(want, sizeof want, "%s \xC2\xB7 r%lld \xC2\xB7 %.12s", reel1, rev, sha);
        CHECK(!strcmp(value_of(sh, bb_t(sh, "anl.identity")), want));
        CHECK(tree_has(sh, bb_t(sh, "anl.editor_none")));
        CHECK(tk_click(sh, bb_t(sh, "anl.new_record")));
        tk_frames(sh, 3);
        dump(sh, "new");
        type_into(sh, bb_t(sh, "anl.period_start"), "2026-11-30");
        type_into(sh, bb_t(sh, "anl.period_end"), "2026-12-07");
        {   /* prefilled with today's date */
            const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
            int k, hit = 0;
            for (k = 0; t && k < t->count; k++)
                if ((int)t->nodes[k].role == CUI_A11Y_EDIT && t->nodes[k].name && !strcmp(t->nodes[k].name, bb_t(sh, "anl.observed_on")))
                    hit = t->nodes[k].value && strlen(t->nodes[k].value) == 10;
            CHECK(hit);
        }
        bb_analytics_set_text(-3, "");   /* nothing focused yet */
        tk_frames(sh, 2);
        type_into(sh, bb_t(sh, "anl.observed_on"), "2026-12-07");
        type_into(sh, bb_t(sh, "anl.published_on"), "2026-11-30");
        type_into(sh, bb_t(sh, "anl.m.views"), "96,400");
        type_into(sh, bb_t(sh, "anl.m.reach"), "\xDB\xB9\xDB\xB8\xD9\xAC\xDB\xB9\xDB\xB0\xDB\xB0");   /* ۹۸٬۹۰۰ typed in Persian digits */
        type_into(sh, bb_t(sh, "anl.m.saves"), "1880");
        type_into(sh, bb_t(sh, "anl.m.shares"), "0");   /* an observed zero */
        tk_frames(sh, 2);
        dump(sh, "typed");
        CHECK(bb_analytics_dirty());
        /* verification is required: nothing is saved before the user confirms */
        CHECK(bb_analytics_save_now(sh) != BBF_OK);
        CHECK(!strcmp(bb_analytics_message(), bb_t(sh, "anl.v.6")));
        if (strcmp(bb_analytics_message(), bb_t(sh, "anl.v.6"))) printf("message: %s\n", bb_analytics_message());
        CHECK_EQ_INT(count_docs(wa, &s1), 0);
        {   /* the confirmation through the accessibility toggle (the path of Space on the focused check box) */
            const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
            int k = tk_find(sh, bb_t(sh, "anl.verified"), NULL);
            CHECK(k >= 0);
            if (k >= 0) cui_a11y_request(tk_ui(sh), t->nodes[k].id, CUI_A11Y_ACT_TOGGLE);
            tk_frames(sh, 4);
            CHECK((state_of(sh, bb_t(sh, "anl.verified")) & CUI_A11Y_CHECKED) != 0);
        }
        type_into(sh, bb_t(sh, "anl.reference"), "SYNTHETIC fixture typed by the test: Insights screen, 7 Dec");
        /* an invalid count is refused before storage and named */
        type_into(sh, bb_t(sh, "anl.m.likes"), "12k");
        CHECK(bb_analytics_save_now(sh) == BBF_E_ARG);
        CHECK(strstr(bb_analytics_message(), bb_t(sh, "anl.m.likes")) != NULL);
        CHECK_EQ_INT(count_docs(wa, &s1), 0);
        CHECK(click_field(sh, bb_t(sh, "anl.reference")));   /* focus leaves the field before it is cleared */
        tk_frames(sh, 2);
        bb_analytics_set_text(BB_ANL_M_LIKES, "");   /* cleared again: not provided */
        tk_frames(sh, 2);
        CHECK((state_of(sh, bb_t(sh, "anl.save_new")) & CUI_A11Y_DISABLED) == 0);
        CHECK(tk_click(sh, bb_t(sh, "anl.save_new")));
        tk_frames(sh, 3);
        if (bb_analytics_count(0) != 1u) printf("message: %s\n", bb_analytics_message());
        CHECK_EQ_INT(bb_analytics_count(0), 1u);
        CHECK_EQ_INT(count_docs(wa, &s1), 1);
        bbf_strlcpy(r_id, bb_analytics_record_id(), sizeof r_id);
        CHECK(bb_uuid_valid(r_id));
        CHECK(head(wa, &s1, "document", r_id, NULL, d, sizeof d) == 1);
        o = cJSON_Parse(d);
        b = cJSON_GetObjectItem(o, "body");
        m = cJSON_GetObjectItem(b, "metrics");
        CHECK(!strcmp(cJSON_GetObjectItem(o, "doc_kind")->valuestring, "note"));
        CHECK(!strcmp(cJSON_GetObjectItem(o, "schema")->valuestring, BB_ANL_SCHEMA));
        CHECK(!strcmp(cJSON_GetObjectItem(o, "content_id")->valuestring, reel1));
        CHECK(!strcmp(cJSON_GetObjectItem(cJSON_GetObjectItem(b, "content"), "sha256")->valuestring, sha));
        CHECK((long long)cJSON_GetObjectItem(cJSON_GetObjectItem(b, "content"), "rev")->valuedouble == rev);
        CHECK(cJSON_GetObjectItem(m, "views")->valuedouble == 96400.0);
        CHECK(cJSON_GetObjectItem(m, "reach")->valuedouble == 98900.0);
        CHECK(cJSON_IsNumber(cJSON_GetObjectItem(m, "shares")) && cJSON_GetObjectItem(m, "shares")->valuedouble == 0.0);
        CHECK(cJSON_IsNull(cJSON_GetObjectItem(m, "likes")));          /* not provided: null, never 0 */
        CHECK(cJSON_IsNull(cJSON_GetObjectItem(m, "comments")));
        CHECK(!strcmp(cJSON_GetObjectItem(cJSON_GetObjectItem(b, "provenance"), "source")->valuestring, "manual_entry"));
        CHECK(cJSON_IsTrue(cJSON_GetObjectItem(cJSON_GetObjectItem(b, "provenance"), "verified_by_user")));
        CHECK(cJSON_IsFalse(cJSON_GetObjectItem(cJSON_GetObjectItem(b, "provenance"), "provider_fetched")));
        CHECK(!strcmp(cJSON_GetObjectItem(cJSON_GetObjectItem(b, "period"), "start")->valuestring, "2026-11-30"));
        cJSON_Delete(o);
        tk_frames(sh, 3);
        /* ANL-T06 missing data on the page: rates name the missing part, the observed zero is a value */
        CHECK(strstr(value_of(sh, bb_t(sh, "anl.calc.engagement_rate")), "\xE2\x80\x94") != NULL);
        CHECK(strstr(value_of(sh, bb_t(sh, "anl.calc.engagement_rate")), bb_t(sh, "anl.m.likes")) != NULL);
        CHECK(strstr(value_of(sh, bb_t(sh, "anl.calc.save_rate")), "1.90%") != NULL);
        CHECK(strstr(value_of(sh, bb_t(sh, "anl.calc.share_rate")), "0.00%") != NULL);
        CHECK(strstr(value_of(sh, bb_t(sh, "anl.calc.views_per_reach")), "0.97") != NULL);
        CHECK(strstr(value_of(sh, bb_t(sh, "anl.calc.follow_rate")), "\xE2\x80\x94") != NULL);
        CHECK(tree_has(sh, bb_t(sh, "anl.retention_off")));
        CHECK(tree_has(sh, bb_t(sh, "anl.outcomes_off")));
        snap(sh, "ANL-02_saved_en-dark_1600x1700");
        bb_shell_resize(sh, 1600, 1000, 1.0f);
        tk_frames(sh, 3);
        /* identity drift: the content changes after the record; the record keeps its revision and says so */
        CHECK_EQ_INT(retitle(wa, &s1, reel1, "Zereshk polo with a guide's mom (r2)"), BBF_OK);
        go(sh, &st, "analytics");   /* re-entry re-reads storage */
        go_c(sh, &st, reel1);
        {
            char rv[48], ln[200];
            const char *t = bb_t(sh, "anl.bound_older");
            const char *at = strstr(t, "{1}");
            bb_fmt_number(st.locale, st.digits, rev, rv, sizeof rv);
            sfmt(ln, sizeof ln, "%.*s%s%s", (int)(at - t), t, rv, at + 3);
            CHECK(tree_has(sh, ln));                                                   /* "Recorded against content revision 1" */
            CHECK(strstr(value_of(sh, bb_t(sh, "anl.identity")), " \xC2\xB7 r2 \xC2\xB7 ") != NULL);   /* the content is at r2 */
        }
        CHECK(head(wa, &s1, "document", r_id, NULL, NULL, 0) == 1);   /* never re-bound silently */
    }
    printf("ANL-T04 done\n");
    printf("ANL-T05 done\n");

    /* restart: a new store handle and a fresh view show the record unchanged */
    {
        char before[8192], after[8192];
        head(wa, &s1, "document", r_id, NULL, before, sizeof before);
        bb_analytics_reset_view();
        bbf_store_close(wa);
        wa = bbf_store_open(&sc, wsa, &e);
        CHECK(wa != NULL);
        ctx.workspace = wa;
        bump(&ctx);
        go_c(sh, &st, reel1);
        CHECK(!strcmp(bb_analytics_record_id(), r_id));
        CHECK(bb_analytics_record_rev() == 1);
        head(wa, &s1, "document", r_id, NULL, after, sizeof after);
        CHECK(!strcmp(before, after));
        CHECK(strstr(value_of(sh, bb_t(sh, "anl.calc.save_rate")), "1.90%") != NULL);
    }

    /* ---- ANL-T07 revision + conflict */
    {
        char d1[8192];
        int rc2;
        bb_analytics_set_text(BB_ANL_M_LIKES, "4100");
        bb_analytics_set_text(BB_ANL_M_COMMENTS, "212");
        tk_frames(sh, 2);
        CHECK_EQ_INT(bb_analytics_save_now(sh), BBF_OK);
        CHECK(bb_analytics_record_rev() == 2);
        tk_frames(sh, 3);
        CHECK(tree_has(sh, "1880 \xC3\xB7") || strstr(value_of(sh, bb_t(sh, "anl.calc.engagement_rate")), "%") != NULL);
        CHECK(strstr(value_of(sh, bb_t(sh, "anl.calc.engagement_rate")), "\xE2\x80\x94") == NULL);
        /* history keeps both revisions */
        {
            char *hj = bbf_entity_history_json(wa, &s1, "document", r_id, &e);
            bb_hist_row hr[8];
            int tot = 0;
            CHECK(hj && bb_hist_rows_total(hj, hr, 8, &tot) == 2 && tot == 2);
            bbf_free(hj);
        }
        /* a second writer updates the same record (labelled fixture, the public storage API) */
        {
            char sh2[65], op[37];
            bbf_rev_ref ref;
            long long r2 = head(wa, &s1, "document", r_id, sh2, d1, sizeof d1);
            cJSON *o = cJSON_Parse(d1), *m = cJSON_GetObjectItem(cJSON_GetObjectItem(o, "body"), "metrics");
            char *t;
            cJSON_ReplaceItemInObject(m, "views", cJSON_CreateNumber(97000));
            t = cJSON_PrintUnformatted(o);
            BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
            rc2 = bbf_entity_update(wa, &s1, "document", r_id, r2, sh2, t, &ref, op, &e);
            cJSON_free(t);
            cJSON_Delete(o);
            CHECK_EQ_INT(rc2, BBF_OK);
        }
        bb_analytics_set_text(BB_ANL_M_SAVES, "1900");   /* the user's own edit on the old base */
        rev = head(wa, &s1, "document", r_id, sha, d1, sizeof d1);
        CHECK(rev == 3);
        rc2 = bb_analytics_save_now(sh);
        CHECK_EQ_INT(rc2, BBF_E_CONFLICT);
        CHECK(bb_analytics_stale());
        CHECK(bb_analytics_dirty());               /* the edit is kept */
        CHECK_EQ_INT(bb_analytics_count(2), 1u);
        {
            char d2[8192], s2h[65];
            CHECK(head(wa, &s1, "document", r_id, s2h, d2, sizeof d2) == 3 && !strcmp(s2h, sha) && !strcmp(d1, d2));   /* untouched */
            CHECK(strstr(d2, "97000") != NULL && strstr(d2, "1900") == NULL);
        }
        tk_frames(sh, 3);
        CHECK(tree_has(sh, bb_t(sh, "anl.stale")));
        dump(sh, "stale");
        snap(sh, "ANL-02_conflict_en-light_1600x1000");
        CHECK(tk_click(sh, bb_t(sh, "anl.reload")));
        tk_frames(sh, 3);
        CHECK(!bb_analytics_stale() && !bb_analytics_dirty());
        CHECK(bb_analytics_record_rev() == 3);
    }
    printf("ANL-T07 done\n");

    /* ---- ANL-T09 restart recovery of an unsaved revision */
    {
        int k;
        bb_analytics_set_text(BB_ANL_M_PROFILE_VISITS, "5240");
        bb_analytics_set_text(BB_ANL_M_FOLLOWS, "131");
        for (k = 0; k < 150 && bb_analytics_count(3) == 0; k++) tk_frames(sh, 1);   /* quiet period, then autosave */
        CHECK(bb_analytics_count(3) >= 1u);
        CHECK_EQ_INT(count_docs(wa, &s1), 1);
        CHECK(head(wa, &s1, "document", r_id, NULL, NULL, 0) == 3);   /* nothing saved as a revision */
        bb_analytics_reset_view();
        bbf_store_close(wa);
        wa = bbf_store_open(&sc, wsa, &e);
        CHECK(wa != NULL);
        ctx.workspace = wa;
        bump(&ctx);
        go_c(sh, &st, reel1);
        CHECK(bb_analytics_recovery_offered());
        CHECK(tree_has(sh, bb_t(sh, "anl.recover")));
        snap(sh, "ANL-02_recovery_en-dark_1600x1000");
        bb_analytics_restore_now();
        tk_frames(sh, 3);
        CHECK(bb_analytics_dirty());
        CHECK(strstr(value_of(sh, bb_t(sh, "anl.calc.follow_rate")), "2.50%") != NULL);   /* 131 / 5240 */
        CHECK_EQ_INT(bb_analytics_save_now(sh), BBF_OK);
        CHECK(bb_analytics_record_rev() == 4);
        {
            char *aj = bbf_autosave_list_json(wa, &s1, &e);
            CHECK(aj && !strstr(aj, r_id));   /* the saved revision superseded the autosave */
            bbf_free(aj);
        }
        /* a stale autosave (the record moved on afterwards) cannot be restored */
        bb_analytics_set_text(BB_ANL_M_FOLLOWS, "140");
        for (k = 0; k < 150 && bb_analytics_count(3) < 2; k++) tk_frames(sh, 1);
        {
            char d1[8192], s1h[65], op[37];
            bbf_rev_ref ref;
            long long r4 = head(wa, &s1, "document", r_id, s1h, d1, sizeof d1);
            CHECK(strstr(d1, "\"follows\":131") != NULL);
            BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
            CHECK_EQ_INT(bbf_entity_update(wa, &s1, "document", r_id, r4, s1h, d1, &ref, op, &e), BBF_OK);
        }
        bb_analytics_reset_view();
        bump(&ctx);
        go_c(sh, &st, reel1);
        CHECK(bb_analytics_recovery_offered());
        CHECK(tree_has(sh, bb_t(sh, "anl.recover_stale")));
        bb_analytics_restore_now();
        CHECK(!bb_analytics_dirty());   /* not applied */
        CHECK(tk_click(sh, bb_t(sh, "anl.discard")));
        tk_frames(sh, 2);
        CHECK(!bb_analytics_recovery_offered());
    }
    printf("ANL-T09 done\n");

    /* ---- ANL-T10 summaries, comparisons, findings (SYNTHETIC fixture records) */
    {
        char rid2[37], rid3[37], rid4[37], ridimg[37], ridx[37];
        const bb_anl_summary *s;
        const bb_anl_entry *en;
        const bb_anl_finding *fd;
        int n, nf, k, above = 0, small = 0, nopub = 0, rate_na = 0, drift = 0;
        /* reels at day 7 after publication: the cohort of reel1 is reel2..reel4 */
        CHECK_EQ_INT(record(wa, &s1, reel2, "2026-11-23", "2026-11-30", "2026-11-30", "2026-11-23", 40000, 52000, 2000, 90, 300, 700, rid2), BBF_OK);
        CHECK_EQ_INT(record(wa, &s1, reel3, "2026-11-20", "2026-11-27", "2026-11-27", "2026-11-21", 38000, 47000, 1500, 60, 200, 500, rid3), BBF_OK);
        CHECK_EQ_INT(record(wa, &s1, reel4, "2026-11-24", "2026-12-01", "2026-12-01", "2026-11-25", 42000, -1, 1800, 70, 260, 640, rid4), BBF_OK);
        /* an earlier snapshot of reel2 (superseded by the later one in the same range) */
        CHECK_EQ_INT(record(wa, &s1, reel2, "2026-11-23", "2026-11-25", "2026-11-25", "2026-11-23", 21900, 30000, 900, 40, 100, 300, ridx), BBF_OK);
        /* image with no publication date; carousel period crossing the range start */
        CHECK_EQ_INT(record(wa, &s1, img1, "2026-11-10", "2026-11-17", "2026-11-18", NULL, 9000, 12000, 800, 30, 50, 410, ridimg), BBF_OK);
        CHECK_EQ_INT(record(wa, &s1, car1, "2026-10-28", "2026-11-04", "2026-11-05", "2026-10-28", 5000, 7000, 300, 10, 20, 90, NULL), BBF_OK);
        /* other brand: never counted */
        CHECK_EQ_INT(record(wa, &s2, other, "2026-11-01", "2026-11-07", "2026-11-07", "2026-11-01", 999999, 999999, 1, 1, 1, 1, NULL), BBF_OK);
        go(sh, &st, "analytics");
        bb_analytics_set_range(D("2026-11-01"), D("2026-12-07"));
        bb_analytics_set_metric(BB_ANL_M_VIEWS);
        tk_frames(sh, 3);
        s = bb_analytics_summary();
        n = bb_analytics_entries(&en);
        CHECK_EQ_INT(n, 5);                          /* reel1..4 + image; carousel crosses 2026-11-01 */
        CHECK_EQ_INT(s->entries, 5);
        CHECK_EQ_INT(s->partial_overlap, 1);
        CHECK_EQ_INT(s->contents_without, 1);        /* the carousel */
        CHECK_EQ_INT(s->records_total, 7);           /* brand 1 only */
        CHECK_EQ_INT(s->records_in_range, 6);
        CHECK_EQ_INT(s->m[BB_ANL_M_REACH].n_present, 4);   /* reel4 did not provide reach */
        CHECK_EQ_INT(s->m[BB_ANL_M_VIEWS].n_present, 5);
        CHECK(s->m[BB_ANL_M_VIEWS].sum == 97000LL + 40000 + 38000 + 42000 + 9000);
        CHECK(s->identity_drift == 1);               /* reel1 was recorded at its first revision */
        for (k = 0; k < n; k++) if (!strcmp(en[k].content_id, reel2)) CHECK(!strcmp(en[k].rec->id, rid2));   /* latest snapshot */
        /* pooled engagement over entries that report every part (reel4 lacks reach) */
        CHECK_EQ_INT(s->engagement_n, 4);
        CHECK(s->engagement.den == 98900LL + 52000 + 47000 + 12000);
        /* inclusive boundaries: a range ending the day before reel4's period end excludes it and counts the crossing */
        bb_analytics_set_range(D("2026-11-20"), D("2026-11-30"));
        CHECK_EQ_INT(bb_analytics_summary()->entries, 2);   /* reel3 (20..27) at the exact start, reel2 (23..30) at the exact end */
        CHECK_EQ_INT(bb_analytics_summary()->records_in_range, 3);   /* + reel2's earlier snapshot (23..25) */
        bb_analytics_set_range(D("2026-11-21"), D("2026-11-29"));
        /* one day inside on each side: reel3 (20..27), reel2 (23..30) and reel4 (24..12-01) cross and are counted, never
         * cut; reel2's earlier snapshot (23..25) lies inside and represents reel2 here */
        CHECK_EQ_INT(bb_analytics_summary()->entries, 1);
        CHECK_EQ_INT(bb_analytics_summary()->partial_overlap, 3);
        bb_analytics_entries(&en);
        CHECK(!strcmp(en[0].rec->id, ridx));
        bb_analytics_set_range(D("2026-12-31"), D("2027-01-01"));   /* year boundary, nothing inside */
        CHECK_EQ_INT(bb_analytics_summary()->entries, 0);
        bb_analytics_set_range(D("2026-11-01"), D("2026-12-07"));
        tk_frames(sh, 3);
        /* cohort: reel1 (age 7) vs reel2 (7), reel3 (6), reel4 (6): median 40000 -> 97000 / 40000 = 2.43x, n = 3 */
        n = bb_analytics_entries(&en);
        for (k = 0; k < n; k++)
            if (!strcmp(en[k].content_id, reel1)) {
                bb_anl_cohort c;
                bb_anl_compare(en, n, k, BB_ANL_M_VIEWS, &c);
                CHECK_EQ_INT(c.state, BB_ANL_K_OK);
                CHECK_EQ_INT(c.n, 3);
                CHECK(c.median_x2 == 80000 && c.ratio_ppm == 2425000);
                bb_anl_compare(en, n, k, BB_ANL_M_LIKES, &c);   /* reach of reel4 missing does not matter for likes */
                CHECK_EQ_INT(c.state, BB_ANL_K_OK);
            } else if (!strcmp(en[k].content_id, img1)) {
                bb_anl_cohort c;
                bb_anl_compare(en, n, k, BB_ANL_M_VIEWS, &c);
                CHECK_EQ_INT(c.state, BB_ANL_K_NO_PUBLISHED);
            } else if (!strcmp(en[k].content_id, reel4)) {
                bb_anl_cohort c;
                bb_anl_compare(en, n, k, BB_ANL_M_REACH, &c);
                CHECK_EQ_INT(c.state, BB_ANL_K_NO_VALUE);
            }
        nf = bb_analytics_findings(&fd);
        for (k = 0; k < nf; k++) {
            if (fd[k].kind == BB_ANL_F_ABOVE) above++;
            if (fd[k].kind == BB_ANL_F_SMALL_COHORT) small++;
            if (fd[k].kind == BB_ANL_F_NO_PUBLISHED) nopub++;
            if (fd[k].kind == BB_ANL_F_RATE_UNAVAILABLE) rate_na++;
            if (fd[k].kind == BB_ANL_F_IDENTITY_DRIFT) drift++;
        }
        CHECK_EQ_INT(above, 1);
        CHECK_EQ_INT(nopub, 1);
        CHECK_EQ_INT(rate_na, 1);    /* reel4: reach not provided */
        CHECK_EQ_INT(drift, 1);
        CHECK(small == 0);
        /* the page: totals with n of N, "—" never 0, the provider gate */
        CHECK(strstr(value_of(sh, "Views (total)"), "226,000") != NULL);
        CHECK(strstr(value_of(sh, "Views (total)"), "5 of 5") != NULL);
        CHECK(strstr(value_of(sh, "Accounts reached (total)"), "4 of 5") != NULL);
        CHECK(tree_has(sh, bb_t(sh, "anl.gate.insights")));
        CHECK(tree_has(sh, bb_t(sh, "anl.observational")));
        CHECK(!tree_has(sh, "Tea brand only"));
        CHECK(!tree_has(sh, "999,999"));
        snap(sh, "ANL-01_populated_en-dark_1600x1000");
        /* ANL-03: structured findings, copied deterministically */
        go(sh, &st, "analytics/review");
        tk_frames(sh, 2);
        CHECK(tree_has(sh, bb_t(sh, "anl.ai_review_off")));
        CHECK(tree_has(sh, bb_t(sh, "anl.proposal_off")));
        CHECK(tk_click(sh, bb_t(sh, "anl.copy_findings")));
        tk_frames(sh, 2);
        {
            char first[65536];
            cJSON *o = cJSON_Parse(g_clip), *arr, *f0;
            int hit = 0;
            bbf_strlcpy(first, g_clip, sizeof first);
            CHECK(o != NULL);
            CHECK(!strcmp(cJSON_GetObjectItem(o, "schema")->valuestring, BB_ANL_FINDINGS_SCHEMA));
            arr = cJSON_GetObjectItem(o, "findings");
            CHECK(cJSON_GetArraySize(arr) == nf);
            cJSON_ArrayForEach(f0, arr) {
                CHECK(cJSON_IsString(cJSON_GetObjectItem(f0, "caveat")));
                if (!strcmp(cJSON_GetObjectItem(f0, "kind")->valuestring, "above_cohort")) {
                    cJSON *c = cJSON_GetObjectItem(f0, "comparison"), *r = cJSON_GetObjectItem(f0, "record");
                    CHECK(!strcmp(cJSON_GetObjectItem(c, "ratio")->valuestring, "2.43"));
                    CHECK(!strcmp(cJSON_GetObjectItem(c, "cohort_median")->valuestring, "40000"));
                    CHECK(!strcmp(cJSON_GetObjectItem(r, "id")->valuestring, r_id));
                    hit = 1;
                }
            }
            CHECK(hit);
            CHECK(strstr(g_clip, "cause") != NULL);
            CHECK(strstr(g_clip, "999999") == NULL);   /* the other brand never appears */
            cJSON_Delete(o);
            CHECK(tk_click(sh, bb_t(sh, "anl.copy_findings")));
            tk_frames(sh, 2);
            CHECK(!strcmp(first, g_clip));   /* deterministic */
        }
        snap(sh, "ANL-03_findings_en-dark_1600x1000");
        (void)rid3; (void)rid4; (void)ridimg; (void)ridx;
    }
    printf("ANL-T10 done\n");
    printf("ANL-T06 done\n");
    printf("ANL-T03 done\n");

    /* ---- ANL-T08 isolation + authority */
    {
        int before;
        ctx.scope = s2;
        bump(&ctx);
        go(sh, &st, "analytics");
        bb_analytics_set_range(D("2026-11-01"), D("2026-12-07"));
        tk_frames(sh, 3);
        CHECK_EQ_INT(bb_analytics_summary()->entries, 1);
        CHECK(!tree_has(sh, "Zereshk"));
        CHECK(tree_has(sh, "Tea brand only"));
        ctx.scope = s1;
        bump(&ctx);
        go(sh, &st, "analytics");
        tk_frames(sh, 2);
        CHECK(!tree_has(sh, "Tea brand only"));
        /* a linked workspace: read only in the UI, refused in the model, nothing written */
        CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Kooch Shared (linked)", wsl, &e), BBF_OK);
        wl = bbf_store_open(&sc, wsl, &e);
        CHECK(wl != NULL);
        CHECK_EQ_INT(bbf_brand_create(wl, "Kooch Travel", "fa", bl, &e), BBF_OK);
        CHECK_EQ_INT(bbf_scope_for(wl, bl, &sl, &e), BBF_OK);
        CHECK_EQ_INT(create_item(wl, &sl, "Shared brand teaser", "reel", lk), BBF_OK);
        CHECK_EQ_INT(bbf_sync_link(wl, "0a0a0a0a-0000-4000-8000-0000000000a1", "0b0b0b0b-0000-4000-8000-0000000000b1",
                                   "0d0d0d0d-0000-4000-8000-0000000000d1", &e), BBF_OK);
        CHECK_EQ_INT(bb_store_set_authority(wl, "admin", 1, "0a0a0a0a-0000-4000-8000-0000000000a1", 0, &e), BBF_OK);
        ctx.workspace = wl;
        ctx.scope = sl;
        bump(&ctx);
        go_c(sh, &st, lk);
        tk_frames(sh, 2);
        CHECK(tree_has(sh, bb_t(sh, "anl.ro.linked")));
        CHECK((state_of(sh, bb_t(sh, "anl.new_record")) & CUI_A11Y_DISABLED) != 0);
        before = count_docs(wl, &sl);
        {
            bb_anl_fields f;
            char sh2[65], *d, nid[37];
            long long r2 = head(wl, &sl, "content_item", lk, sh2, NULL, 0), nr;
            int why;
            memset(&f, 0, sizeof f);
            strcpy(f.period_start, "2026-11-01");
            strcpy(f.period_end, "2026-11-07");
            strcpy(f.observed_on, "2026-11-07");
            f.has[0] = 1; f.val[0] = 5; f.verified = 1;
            d = bb_anl_record_build(NULL, lk, r2, sh2, &f, -1, NULL, &why, &e);
            CHECK(d != NULL);
            CHECK_EQ_INT(bb_anl_record_save(bb_content_svc(), NULL, 0, NULL, d, nid, &nr, sh2, &e), BBF_E_FORBIDDEN);
            bbf_free(d);
        }
        CHECK_EQ_INT(count_docs(wl, &sl), before);
        snap(sh, "ANL-02_linked-readonly_en-dark_1600x1000");
        ctx.workspace = wa;
        ctx.scope = s1;
        bump(&ctx);
    }
    printf("ANL-T08 done\n");

    /* ---- ANL-T11 EN/FA x dark/light, wide and narrow */
    {
        static const struct { int fa, light, w, h; } looks[] = { { 0, 0, 1600, 1000 }, { 0, 1, 1600, 1000 }, { 1, 0, 1600, 1000 },
                                                                 { 1, 1, 1600, 1000 }, { 0, 0, 1280, 720 }, { 1, 1, 1280, 720 } };
        static const char *const routes[] = { "analytics", NULL, "analytics/review" };
        char name[160], rpath[96];
        int k, q;
        sfmt(rpath, sizeof rpath, "analytics/content/%s", reel1);
        for (k = 0; k < (int)(sizeof looks / sizeof looks[0]); k++) {
            set_look(&st, looks[k].fa, looks[k].light);
            bb_shell_resize(sh, looks[k].w, looks[k].h, 1.0f);
            for (q = 0; q < 3; q++) {
                go(sh, &st, routes[q] ? routes[q] : rpath);
                if (q != 1) { bb_analytics_set_range(D("2026-11-01"), D("2026-12-07")); tk_frames(sh, 3); }
                sfmt(name, sizeof name, "%s_%s-%s_%dx%d", q == 0 ? "ANL-01" : q == 1 ? "ANL-02" : "ANL-03",
                         looks[k].fa ? "fa" : "en", looks[k].light ? "light" : "dark", looks[k].w, looks[k].h);
                CHECK_EQ_INT(snap(sh, name), BBF_OK);
                if (looks[k].fa && q == 0) CHECK(tree_has(sh, bb_t(sh, "anl.gate.insights")));
            }
        }
        set_look(&st, 0, 0);
    }
    printf("ANL-T11 done\n");

    /* nothing here created a publication or changed a stage */
    {
        char *j = bbf_entity_list_json(wa, &s1, "content_item", 0, &e);
        CHECK(j && !strstr(j, "\"scheduled\"") && !strstr(j, "\"published\""));
        bbf_free(j);
    }
    bb_services_bind(NULL);
    bb_analytics_reset_view();
    bb_content_reset_view();
    bb_shell_destroy(sh);
    bbf_store_close(wa);
    if (wl) bbf_store_close(wl);
    (void)i; (void)rc; (void)data;
    printf("ui_analytics real_storage=1 synthetic_metrics=1 provider=none network=none\n");
    return CHECK_DONE("test_ui_analytics");
}
