/* PH03-W05-R01 Brand Profile boundary regressions (owner: B-UI) for the PH03-W05-QA01 conditions QA-F1 and QA-F2
 * (PR #110, Issue #112). Model checks on bb_brand directly, then the headless native shell on the REAL C storage bound
 * through bbf_ui_context as test_ui_brand binds it (no fixture, no adapter, no server). Documents BRAND-01 cannot write
 * itself (extreme numbers, items without ids written by "another client") go through the public storage API and are
 * labelled. Built and run under -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all, every
 * conversion below is a defined operation or this suite aborts.
 *
 *  W05R-B01 QA-F1 checked conversions: bb_br_json_int at +-1e300, +-inf, NaN, 2^53, LLONG_MAX/MIN as doubles, -0.0,
 *           fractions, the exact range edges; bb_br_text_int at 15/16/19/20 digits, signs, spaces, exponents
 *  W05R-B02 QA-F1 read path: stored pillar weight / budget amount / hours at +-1e300, 1e400 (inf), 50.5, 101, 1e16,
 *           -1 -> the section is unfit (number) and nothing is converted; edge values 0, 100, 999999999999999 fit;
 *           envelope rev / pending_ops out of range -> not an envelope (no cast)
 *  W05R-B03 QA-F1 write path: weight / hours / budget text beyond range or 16+ digits refused by validate AND build,
 *           nothing produced; edge values written exactly
 *  W05R-B04 QA-F2 identity: goals / audience / products / pillars items with no id, a null id, a non-UUID id or a
 *           duplicate id -> the section is unfit (identity); bb_brand_build refuses to rebuild such a section
 *           (BB_BR_BAD_IDENTITY) and, when another section is rebuilt, keeps the id-less item byte-for-byte
 *  W05R-B05 page on real storage: id-less goal with an unknown member + pillar weight 1e300 + budget -1e300 stored by
 *           another client: both sections read-only with their explanation (EN and FA), editing them refused,
 *           another section saves one revision and the stored goals / pillars / constraints stay byte-for-byte
 *  W05R-B06 QA-O4 (PH03-W05-INT01): bb_brand_build refuses to rebuild ANY masked section the parse classified unfit,
 *           NUMBER (weight 1e300, budget 1e30, hours -1e300) and VALUE (goals "x", voice [1], budget [], summary 7,
 *           colors 7) as well as IDENTITY: nothing produced, issue names the section; a mask holding one unfit and one
 *           valid section is refused whole; rebuilding an unrelated valid section succeeds and keeps every unfit member,
 *           unknown top-level / item members and every other stored member byte-for-byte
 *  W05R-B07 PH03-W05-INT02 Shared UX adoption (bb_present.h) on the real-storage page: goal due / product valid-until
 *           shown as localized dates (EN Gregorian, FA Jalali with Persian digits) and never as the stored ISO text; one
 *           price-validity badge (D-B1); target / objection / prohibited user text in FSI..PDI isolates with every byte
 *           kept; the brand name through bb_display_name; a later section save still writes one exact-base revision and
 *           the stored ISO dates / items stay byte-for-byte
 *  snapshots: W05R_* (headless, labelled) */
#include "bb_ui_testkit.h"
#include "bb_brand.h"
#include "bb_content.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include <cJSON.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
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

#define G1 "11111111-1111-4111-8111-111111111111"
#define G2 "22222222-2222-4222-8222-222222222222"
#define G3 "33333333-3333-4333-8333-333333333333"

static int snap(bb_shell *sh, const char *name) {
    char path[512];
    snprintf(path, sizeof path, "%s/W05R_%s.png", BB_UI_EVIDENCE, name);
    return bb_shell_write_png(sh, path);
}
static void go(bb_shell *sh, bb_ui_state *st, const char *path) {
    bbf_error e;
    bb_router_navigate_path(&st->router, path, &e);
    tk_frames(sh, 6);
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

/* an envelope around data (rev 3 unless the caller gives the whole envelope) */
static int parse_data(const char *data, bb_brand_profile *p) {
    static char env[8192];
    snprintf(env, sizeof env, "{\"rev\":3,\"sha256\":\"%064d\",\"data\":%s}", 0, data);
    return bb_brand_parse(env, p);
}
/* the canonical text of one member of a JSON object document (owned, free with cJSON_free) */
static char *member(const char *doc, const char *k) {
    cJSON *o = cJSON_Parse(doc);
    char *t = o && cJSON_GetObjectItemCaseSensitive(o, k) ? cJSON_PrintUnformatted(cJSON_GetObjectItemCaseSensitive(o, k)) : NULL;
    cJSON_Delete(o);
    return t;
}
static int same_member(const char *a, const char *b, const char *k) {
    char *x = member(a, k), *y = member(b, k);
    int r = x && y && !strcmp(x, y);
    cJSON_free(x);
    cJSON_free(y);
    return r;
}

/* one stored read case: section unfit with the given why */
static void read_case(const char *data, int sec, int unfit, int why, const char *label) {
    bb_brand_profile *p = (bb_brand_profile *)calloc(1, sizeof *p);
    CHECK_EQ_INT(parse_data(data, p), 0);
    CHECK_EQ_INT(p->unfit[sec], unfit);
    CHECK_EQ_INT(p->unfit_why[sec], why);
    printf("W05R-B02/B04 %-44s -> %s unfit=%d why=%d\n", label, bb_br_section_key(sec), p->unfit[sec], p->unfit_why[sec]);
    bb_brand_free(p);
    free(p);
}

static void b01(void) {
    long long v = 7;
    const double two53 = 9007199254740992.0;
    /* non-finite and far out of range: refused before any conversion */
    CHECK(!bb_br_json_int(1e300, 0, BB_BR_INT_MAX, &v) && v == 0);
    CHECK(!bb_br_json_int(-1e300, 0, BB_BR_INT_MAX, &v));
    CHECK(!bb_br_json_int(-1e300, -BB_BR_REV_MAX, BB_BR_REV_MAX, &v));
    CHECK(!bb_br_json_int(INFINITY, 0, BB_BR_INT_MAX, &v));
    CHECK(!bb_br_json_int(-INFINITY, 0, BB_BR_INT_MAX, &v));
    CHECK(!bb_br_json_int(NAN, 0, BB_BR_INT_MAX, &v));
    CHECK(!bb_br_json_int(DBL_MAX, 0, BB_BR_REV_MAX, &v));
    CHECK(!bb_br_json_int(9223372036854775807.0, 0, BB_BR_REV_MAX, &v));   /* LLONG_MAX as a double = 2^63 */
    CHECK(!bb_br_json_int(-9223372036854775808.0, -BB_BR_REV_MAX, BB_BR_REV_MAX, &v));
    CHECK(!bb_br_json_int(two53, 1, BB_BR_REV_MAX, &v));
    CHECK(bb_br_json_int(two53 - 1, 1, BB_BR_REV_MAX, &v) && v == BB_BR_REV_MAX);
    /* the editor's integer range edges */
    CHECK(bb_br_json_int(999999999999999.0, 0, BB_BR_INT_MAX, &v) && v == BB_BR_INT_MAX);
    CHECK(!bb_br_json_int(1e15, 0, BB_BR_INT_MAX, &v));
    CHECK(bb_br_json_int(0.0, 0, 100, &v) && v == 0);
    CHECK(bb_br_json_int(-0.0, 0, 100, &v) && v == 0);
    CHECK(bb_br_json_int(100.0, 0, 100, &v) && v == 100);
    CHECK(!bb_br_json_int(100.00000000001, 0, 100, &v));
    CHECK(!bb_br_json_int(101.0, 0, 100, &v));
    CHECK(!bb_br_json_int(-1.0, 0, 100, &v));
    CHECK(!bb_br_json_int(-DBL_MIN, 0, 100, &v));
    CHECK(!bb_br_json_int(50.5, 0, 100, &v));
    CHECK(!bb_br_json_int(DBL_MIN, 0, 100, &v));
    /* text -> integer: digits only, <= 15 digits, <= hi */
    CHECK(bb_br_text_int("0", 100, &v) && v == 0);
    CHECK(bb_br_text_int("100", 100, &v) && v == 100);
    CHECK(!bb_br_text_int("101", 100, &v));
    CHECK(bb_br_text_int("999999999999999", BB_BR_INT_MAX, &v) && v == BB_BR_INT_MAX);
    CHECK(!bb_br_text_int("1000000000000000", BB_BR_INT_MAX, &v));
    CHECK(!bb_br_text_int("9223372036854775807", BB_BR_INT_MAX, &v));
    CHECK(!bb_br_text_int("9223372036854775808", BB_BR_INT_MAX, &v));
    CHECK(!bb_br_text_int("99999999999999999999", BB_BR_INT_MAX, &v));
    CHECK(!bb_br_text_int("", 100, &v));
    CHECK(!bb_br_text_int("-1", 100, &v));
    CHECK(!bb_br_text_int("+1", 100, &v));
    CHECK(!bb_br_text_int(" 5", 100, &v));
    CHECK(!bb_br_text_int("5 ", 100, &v));
    CHECK(!bb_br_text_int("1e3", BB_BR_INT_MAX, &v));
    CHECK(!bb_br_text_int("1e300", BB_BR_INT_MAX, &v));
    CHECK(!bb_br_text_int("0x10", BB_BR_INT_MAX, &v));
    CHECK(!bb_br_text_int("inf", BB_BR_INT_MAX, &v));
    CHECK(!bb_br_text_int(NULL, 100, &v));
    printf("W05R-B01 done\n");
}

static void b02(void) {
    static const char *const weights[] = { "1e300", "-1e300", "1e400", "-1e400", "1.7976931348623157e308", "9223372036854775808",
                                           "50.5", "101", "-1", "1e16", "100.000001", NULL };
    char d[600];
    int i;
    for (i = 0; weights[i]; i++) {
        char lb[64];
        snprintf(d, sizeof d, "{\"pillars\":[{\"id\":\"" G1 "\",\"name\":\"A\",\"weight\":%s}]}", weights[i]);
        snprintf(lb, sizeof lb, "pillar weight %s", weights[i]);
        read_case(d, BB_BR_PILLARS, 1, BB_BR_UNFIT_NUMBER, lb);
    }
    read_case("{\"pillars\":[{\"id\":\"" G1 "\",\"name\":\"A\",\"weight\":\"40\"}]}", BB_BR_PILLARS, 1, BB_BR_UNFIT_NUMBER, "pillar weight \"40\" (string)");
    read_case("{\"pillars\":[{\"id\":\"" G1 "\",\"name\":\"A\",\"weight\":0},{\"id\":\"" G2 "\",\"name\":\"B\",\"weight\":100},"
              "{\"id\":\"" G3 "\",\"name\":\"C\",\"weight\":-0}]}", BB_BR_PILLARS, 0, 0, "pillar weights 0, 100, -0");
    {
        static const char *const amounts[] = { "1e300", "-1e300", "1e400", "1.5", "1e15", "-1", "9223372036854775807", NULL };
        for (i = 0; amounts[i]; i++) {
            char lb[64];
            snprintf(d, sizeof d, "{\"constraints\":{\"budget\":{\"amount\":%s,\"currency\":\"IRT\",\"period\":\"month\"}}}", amounts[i]);
            snprintf(lb, sizeof lb, "budget amount %s", amounts[i]);
            read_case(d, BB_BR_CONSTRAINTS, 1, BB_BR_UNFIT_NUMBER, lb);
        }
    }
    read_case("{\"constraints\":{\"budget\":{\"amount\":999999999999999,\"currency\":\"IRT\",\"period\":\"month\"}}}", BB_BR_CONSTRAINTS, 0, 0,
              "budget amount 999999999999999");
    read_case("{\"constraints\":{\"filming_hours_max\":1e300}}", BB_BR_CONSTRAINTS, 1, BB_BR_UNFIT_NUMBER, "filming hours 1e300");
    read_case("{\"constraints\":{\"travel_days_max\":-1e300}}", BB_BR_CONSTRAINTS, 1, BB_BR_UNFIT_NUMBER, "travel days -1e300");
    read_case("{\"constraints\":{\"filming_hours_max\":6,\"travel_days_max\":2}}", BB_BR_CONSTRAINTS, 0, 0, "hours 6, days 2");
    read_case("{\"summary\":5}", BB_BR_PROFILE, 1, BB_BR_UNFIT_VALUE, "summary not a string (value)");
    {   /* envelope numbers: rev / pending_ops outside their range are refused before any conversion */
        static const char *const revs[] = { "1e300", "-1e300", "1e400", "0", "1.5", "9007199254740992", "-1", NULL };
        bb_brand_profile *p = (bb_brand_profile *)calloc(1, sizeof *p);
        char env[400];
        for (i = 0; revs[i]; i++) {
            snprintf(env, sizeof env, "{\"rev\":%s,\"sha256\":\"%064d\",\"data\":{}}", revs[i], 0);
            CHECK_EQ_INT(bb_brand_parse(env, p), -1);
            CHECK(!p->present);
            printf("W05R-B02 envelope rev %s -> refused\n", revs[i]);
        }
        snprintf(env, sizeof env, "{\"rev\":9007199254740991,\"sha256\":\"%064d\",\"data\":{}}", 0);
        CHECK_EQ_INT(bb_brand_parse(env, p), 0);
        CHECK(p->present && p->rev == BB_BR_REV_MAX);
        bb_brand_free(p);
        snprintf(env, sizeof env, "{\"rev\":2,\"sha256\":\"%064d\",\"data\":{},\"local\":{\"pending_ops\":1e300}}", 0);
        CHECK_EQ_INT(bb_brand_parse(env, p), -1);
        snprintf(env, sizeof env, "{\"rev\":2,\"sha256\":\"%064d\",\"data\":{},\"local\":{\"pending_ops\":-1e300}}", 0);
        CHECK_EQ_INT(bb_brand_parse(env, p), -1);
        snprintf(env, sizeof env, "{\"rev\":2,\"sha256\":\"%064d\",\"data\":{},\"local\":{\"pending_ops\":3}}", 0);
        CHECK_EQ_INT(bb_brand_parse(env, p), 0);
        CHECK_EQ_INT(p->pending_ops, 3);
        bb_brand_free(p);
        free(p);
    }
    printf("W05R-B02 done\n");
}

static void b03(void) {
    bb_brand_profile *p = (bb_brand_profile *)calloc(1, sizeof *p);
    bb_br_issue is;
    bbf_error e;
    char *out;
    static const char *const bad[] = { "1e300", "-1e300", "99999999999999999999", "9223372036854775808", "101", "-0", "1.5", " 5", NULL };
    int i;
    for (i = 0; bad[i]; i++) {
        memset(p, 0, sizeof *p);
        p->npillars = 1;
        strcpy(p->pillars[0].name, "A");
        strcpy(p->pillars[0].weight, bad[i]);
        CHECK_EQ_INT(bb_brand_validate(p, 1u << BB_BR_PILLARS, &is), BB_BR_BAD_NUMBER);
        memset(&e, 0, sizeof e);
        out = bb_brand_build("{}", p, 1u << BB_BR_PILLARS, &is, &e);
        CHECK(out == NULL && e.code == BBF_E_ARG && is.why == BB_BR_BAD_NUMBER && !strcmp(is.field, "weight"));
        CHECK_EQ_INT(bb_brand_pillar_weight(&p->pillars[0]), 0);
        bbf_free(out);
        printf("W05R-B03 weight \"%s\" refused (validate + build)\n", bad[i]);
    }
    for (i = 0; bad[i]; i++) {
        memset(p, 0, sizeof *p);
        strcpy(p->budget_amount, bad[i]);
        strcpy(p->budget_currency, "IRT");
        strcpy(p->budget_period, "month");
        if (!strcmp(bad[i], "101")) continue;   /* 101 is a valid budget */
        CHECK_EQ_INT(bb_brand_validate(p, 1u << BB_BR_CONSTRAINTS, &is), BB_BR_BAD_NUMBER);
        out = bb_brand_build(NULL, p, 1u << BB_BR_CONSTRAINTS, &is, &e);
        CHECK(out == NULL && is.why == BB_BR_BAD_NUMBER);
        bbf_free(out);
    }
    memset(p, 0, sizeof *p);
    strcpy(p->filming_hours_max, "99999999999999999999");
    CHECK_EQ_INT(bb_brand_validate(p, 1u << BB_BR_CONSTRAINTS, &is), BB_BR_BAD_NUMBER);
    /* the edges are written exactly */
    memset(p, 0, sizeof *p);
    p->npillars = 2;
    strcpy(p->pillars[0].id, G1); strcpy(p->pillars[0].name, "A"); strcpy(p->pillars[0].weight, "100");
    strcpy(p->pillars[1].id, G2); strcpy(p->pillars[1].name, "B"); strcpy(p->pillars[1].weight, "0");
    strcpy(p->budget_amount, "999999999999999"); strcpy(p->budget_currency, "IRT"); strcpy(p->budget_period, "year");
    strcpy(p->filming_hours_max, "24"); strcpy(p->travel_days_max, "31");
    out = bb_brand_build(NULL, p, (1u << BB_BR_PILLARS) | (1u << BB_BR_CONSTRAINTS), &is, &e);
    CHECK(out != NULL);
    CHECK(out && strstr(out, "\"weight\":100") && strstr(out, "\"weight\":0"));
    CHECK(out && strstr(out, "\"amount\":999999999999999,"));
    CHECK(out && strstr(out, "\"filming_hours_max\":24") && strstr(out, "\"travel_days_max\":31"));
    CHECK_EQ_INT(bb_brand_pillar_total(p), 100);
    {   /* and they read back as fit with the same text */
        bb_brand_profile *q = (bb_brand_profile *)calloc(1, sizeof *q);
        CHECK_EQ_INT(parse_data(out ? out : "{}", q), 0);
        CHECK(!q->unfit[BB_BR_PILLARS] && !q->unfit[BB_BR_CONSTRAINTS]);
        CHECK(!strcmp(q->budget_amount, "999999999999999") && !strcmp(q->pillars[0].weight, "100"));
        bb_brand_free(q);
        free(q);
    }
    bbf_free(out);
    free(p);
    printf("W05R-B03 done\n");
}

static void b04(void) {
    static const struct { int sec; const char *doc; const char *label; } C[] = {
        { BB_BR_GOALS, "{\"goals\":[{\"title\":\"No id\",\"x_future\":{\"k\":1}}]}", "goal without id" },
        { BB_BR_GOALS, "{\"goals\":[{\"id\":null,\"title\":\"Null id\"}]}", "goal with null id" },
        { BB_BR_GOALS, "{\"goals\":[{\"id\":\"goal-1\",\"title\":\"Bad id\"}]}", "goal with non-UUID id" },
        { BB_BR_GOALS, "{\"goals\":[{\"id\":\"" G1 "\",\"title\":\"A\"},{\"id\":\"" G1 "\",\"title\":\"B\",\"x\":2}]}", "goals with duplicate id" },
        { BB_BR_AUDIENCE, "{\"audience\":[{\"name\":\"No id\",\"age\":30}]}", "persona without id" },
        { BB_BR_AUDIENCE, "{\"audience\":[{\"id\":7,\"name\":\"Numeric id\"}]}", "persona with numeric id" },
        { BB_BR_OFFERS, "{\"products\":[{\"kind\":\"product\",\"name\":\"No id\",\"sku\":\"X\"}]}", "product without id" },
        { BB_BR_OFFERS, "{\"products\":[{\"id\":\"" G2 "\",\"kind\":\"offer\",\"name\":\"A\"},{\"id\":\"" G2 "\",\"kind\":\"offer\",\"name\":\"B\"}]}",
          "products with duplicate id" },
        { BB_BR_PILLARS, "{\"pillars\":[{\"name\":\"No id\",\"weight\":40}]}", "pillar without id" },
        { BB_BR_PILLARS, "{\"pillars\":[{\"id\":\"" G1 "\",\"name\":\"A\",\"weight\":1e300},{\"name\":\"B\"}]}", "pillar id-less + weight 1e300" },
    };
    size_t k;
    for (k = 0; k < sizeof C / sizeof C[0]; k++) read_case(C[k].doc, C[k].sec, 1, BB_BR_UNFIT_IDENTITY, C[k].label);
    read_case("{\"goals\":[{\"id\":\"" G1 "\",\"title\":\"A\"},{\"id\":\"" G2 "\",\"title\":\"B\"}]}", BB_BR_GOALS, 0, 0, "goals with two valid ids");
    read_case("{\"goals\":[]}", BB_BR_GOALS, 0, 0, "empty goals");
    {   /* build: refuses to rebuild a list holding an id-less item; rebuilding another section keeps it byte-for-byte */
        const char *base = "{\"goals\":[{\"title\":\"No id\",\"x_future\":{\"k\":1}},{\"id\":\"" G1 "\",\"title\":\"A\"}],"
                           "\"audience\":[{\"name\":\"P\",\"age\":30}],\"voice\":{\"tone\":\"calm\"}}";
        bb_brand_profile *p = (bb_brand_profile *)calloc(1, sizeof *p);
        bb_br_issue is;
        bbf_error e;
        char *out;
        CHECK_EQ_INT(parse_data(base, p), 0);
        CHECK(p->unfit[BB_BR_GOALS] && p->unfit[BB_BR_AUDIENCE] && !p->unfit[BB_BR_VOICE]);
        CHECK(p->goals[0].id[0] == 0);   /* never given an id by the parse */
        memset(&e, 0, sizeof e);
        out = bb_brand_build(base, p, 1u << BB_BR_GOALS, &is, &e);
        CHECK(out == NULL && e.code == BBF_E_ARG && is.why == BB_BR_BAD_IDENTITY && is.section == BB_BR_GOALS && is.item == 0 && !strcmp(is.field, "id"));
        bbf_free(out);
        out = bb_brand_build(base, p, 1u << BB_BR_AUDIENCE, &is, &e);
        CHECK(out == NULL && is.why == BB_BR_BAD_IDENTITY && is.section == BB_BR_AUDIENCE);
        bbf_free(out);
        out = bb_brand_build("{\"goals\":[{\"id\":\"" G1 "\",\"title\":\"A\"},{\"id\":\"" G1 "\",\"title\":\"B\",\"x\":2}]}", p, 1u << BB_BR_GOALS, &is, &e);
        CHECK(out == NULL && is.why == BB_BR_BAD_IDENTITY && is.item == 1);
        bbf_free(out);
        strcpy(p->tone, "warm");
        out = bb_brand_build(base, p, 1u << BB_BR_VOICE, &is, &e);
        CHECK(out != NULL);
        CHECK(out && same_member(base, out, "goals") && same_member(base, out, "audience"));
        CHECK(out && strstr(out, "\"x_future\":{\"k\":1}") && strstr(out, "\"tone\":\"warm\""));
        bbf_free(out);
        bb_brand_free(p);
        free(p);
    }
    printf("W05R-B04 done\n");
}

static int skipped(const char *skip, const char *k) {
    size_t n = strlen(k);
    const char *p = skip;
    while ((p = strstr(p, k)) != NULL) {
        if ((p == skip || p[-1] == '|') && (p[n] == 0 || p[n] == '|')) return 1;
        p += n;
    }
    return 0;
}
/* QA-O4: every top-level member of a except skip is byte-for-byte in b, and b has no member a lacks besides skip */
static int same_except(const char *a, const char *b, const char *skip) {   /* skip: "k" or "k1|k2" */
    cJSON *x = cJSON_Parse(a), *y = cJSON_Parse(b), *it;
    int ok = x && y;
    if (ok) cJSON_ArrayForEach(it, x) if (!skipped(skip, it->string) && !same_member(a, b, it->string)) ok = 0;
    if (ok) cJSON_ArrayForEach(it, y) if (!skipped(skip, it->string) && !cJSON_GetObjectItemCaseSensitive(x, it->string)) ok = 0;
    cJSON_Delete(x);
    cJSON_Delete(y);
    return ok;
}
static void b06(void) {
    static const struct { int sec; int why; int issue_why; const char *doc; const char *label; } C[] = {
        { BB_BR_PILLARS, BB_BR_UNFIT_NUMBER, BB_BR_BAD_NUMBER,
          "{\"pillars\":[{\"id\":\"" G1 "\",\"name\":\"A\",\"weight\":1e300}]}", "pillar weight 1e300" },
        { BB_BR_PILLARS, BB_BR_UNFIT_NUMBER, BB_BR_BAD_NUMBER,
          "{\"pillars\":[{\"id\":\"" G1 "\",\"name\":\"A\",\"weight\":50.5}]}", "pillar weight 50.5" },
        { BB_BR_CONSTRAINTS, BB_BR_UNFIT_NUMBER, BB_BR_BAD_NUMBER,
          "{\"constraints\":{\"budget\":{\"amount\":1e30,\"currency\":\"USD\"},\"x_c\":1}}", "budget amount 1e30" },
        { BB_BR_CONSTRAINTS, BB_BR_UNFIT_NUMBER, BB_BR_BAD_NUMBER,
          "{\"constraints\":{\"filming_hours_max\":-1e300}}", "filming hours -1e300" },
        { BB_BR_GOALS, BB_BR_UNFIT_VALUE, BB_TEXT_INVALID, "{\"goals\":\"x\"}", "goals \"x\"" },
        { BB_BR_VOICE, BB_BR_UNFIT_VALUE, BB_TEXT_INVALID, "{\"voice\":[1]}", "voice [1]" },
        { BB_BR_CONSTRAINTS, BB_BR_UNFIT_VALUE, BB_TEXT_INVALID, "{\"constraints\":{\"budget\":[]}}", "budget []" },
        { BB_BR_PROFILE, BB_BR_UNFIT_VALUE, BB_TEXT_INVALID, "{\"summary\":7}", "summary 7" },
        { BB_BR_VISUAL, BB_BR_UNFIT_VALUE, BB_TEXT_INVALID, "{\"visual_kit\":{\"colors\":7}}", "visual colors 7" },
        { BB_BR_GOALS, BB_BR_UNFIT_IDENTITY, BB_BR_BAD_IDENTITY, "{\"goals\":[{\"title\":\"No id\"}]}", "goal without id" },
    };
    size_t k;
    for (k = 0; k < sizeof C / sizeof C[0]; k++) {
        bb_brand_profile *p = (bb_brand_profile *)calloc(1, sizeof *p);
        bb_br_issue is;
        bbf_error e;
        char *out;
        CHECK_EQ_INT(parse_data(C[k].doc, p), 0);
        CHECK_EQ_INT(p->unfit[C[k].sec], 1);
        CHECK_EQ_INT(p->unfit_why[C[k].sec], C[k].why);
        memset(&e, 0, sizeof e);
        memset(&is, 0, sizeof is);
        out = bb_brand_build(C[k].doc, p, 1u << C[k].sec, &is, &e);   /* the editor's own (fit) values never matter */
        CHECK(out == NULL && e.code == BBF_E_ARG && is.section == C[k].sec && is.why == C[k].issue_why);
        printf("W05R-B06 %-26s -> %s unfit why=%d: build %s (issue why=%d)\n", C[k].label, bb_br_section_key(C[k].sec),
               C[k].why, out ? "PRODUCED A DOCUMENT" : "refused", is.why);
        bbf_free(out);
        bb_brand_free(p);
        free(p);
    }
    {   /* one document holding every kind of unfit section plus unknown members; profile (valid) is the unrelated edit */
        const char *base =
            "{\"x_top\":{\"keep\":[1,2]},\"summary\":\"Old\",\"extensions\":{\"identity\":{\"tagline\":\"t\"},\"other\":{\"z\":1}},"
            "\"goals\":\"x\",\"voice\":[1],"
            "\"pillars\":[{\"id\":\"" G1 "\",\"name\":\"A\",\"weight\":1e300}],"
            "\"constraints\":{\"budget\":{\"amount\":1e30},\"filming_hours_max\":-1e300,\"x_c\":true},"
            "\"products\":[{\"id\":\"" G2 "\",\"kind\":\"offer\",\"name\":\"P\",\"x_p\":\"kept\"}],"
            "\"audience\":[{\"id\":\"" G3 "\",\"name\":\"N\",\"x_a\":{\"deep\":null}}]}";
        const int unfit[] = { BB_BR_GOALS, BB_BR_VOICE, BB_BR_PILLARS, BB_BR_CONSTRAINTS };
        bb_brand_profile *p = (bb_brand_profile *)calloc(1, sizeof *p);
        bb_br_issue is;
        bbf_error e;
        char *out, *out2;
        size_t u;
        CHECK_EQ_INT(parse_data(base, p), 0);
        for (u = 0; u < sizeof unfit / sizeof unfit[0]; u++) CHECK_EQ_INT(p->unfit[unfit[u]], 1);
        CHECK(!p->unfit[BB_BR_PROFILE] && !p->unfit[BB_BR_OFFERS] && !p->unfit[BB_BR_AUDIENCE] && !p->unfit[BB_BR_VISUAL]);
        memset(&e, 0, sizeof e);
        for (u = 0; u < sizeof unfit / sizeof unfit[0]; u++) {   /* unfit + valid in one mask: refused whole */
            out = bb_brand_build(base, p, (1u << unfit[u]) | (1u << BB_BR_PROFILE), &is, &e);
            CHECK(out == NULL && e.code == BBF_E_ARG && is.section == unfit[u]);
            bbf_free(out);
        }
        out = bb_brand_build(base, p, BB_BR_ALL_SECTIONS, &is, &e);
        CHECK(out == NULL && e.code == BBF_E_ARG);
        bbf_free(out);
        printf("W05R-B06 mixed masks (unfit + profile) and all sections: refused, nothing produced\n");
        /* unrelated valid sections still save; every other stored member byte-for-byte */
        strcpy(p->summary, "New summary");
        out = bb_brand_build(base, p, 1u << BB_BR_PROFILE, &is, &e);
        CHECK(out != NULL);
        /* the profile section owns summary + extensions.identity; extensions is rebuilt on its stored copy, so its other
         * members are compared by value (member order inside extensions is not part of the document's meaning) */
        CHECK(out && same_except(base, out, "summary|extensions") && strstr(out, "\"summary\":\"New summary\""));
        {
            cJSON *x = cJSON_Parse(base), *y = cJSON_Parse(out ? out : "{}");
            CHECK(cJSON_Compare(cJSON_GetObjectItemCaseSensitive(x, "extensions"), cJSON_GetObjectItemCaseSensitive(y, "extensions"), 1));
            cJSON_Delete(x);
            cJSON_Delete(y);
        }
        CHECK(out && strstr(out, "\"x_top\":{\"keep\":[1,2]}") && strstr(out, "\"other\":{\"z\":1}") && strstr(out, "1e+300"));
        strcpy(p->products[0].name, "P2");
        out2 = bb_brand_build(base, p, 1u << BB_BR_OFFERS, &is, &e);
        CHECK(out2 != NULL);
        CHECK(out2 && same_except(base, out2, "products") && strstr(out2, "\"x_p\":\"kept\"") && strstr(out2, "\"name\":\"P2\"")
              && strstr(out2, "\"id\":\"" G2 "\""));
        bbf_free(out2);
        strcpy(p->personas[0].name, "N2");
        out2 = bb_brand_build(base, p, (1u << BB_BR_AUDIENCE) | (1u << BB_BR_VISUAL), &is, &e);
        CHECK(out2 != NULL);
        CHECK(out2 && same_member(base, out2, "goals") && same_member(base, out2, "voice") && same_member(base, out2, "pillars")
              && same_member(base, out2, "constraints") && same_member(base, out2, "x_top") && strstr(out2, "\"x_a\":{\"deep\":null}"));
        bbf_free(out2);
        /* the rebuilt document still parses with the same sections unfit (nothing was silently repaired) */
        {
            bb_brand_profile *q = (bb_brand_profile *)calloc(1, sizeof *q);
            CHECK_EQ_INT(parse_data(out ? out : "{}", q), 0);
            for (u = 0; u < sizeof unfit / sizeof unfit[0]; u++) CHECK_EQ_INT(q->unfit[unfit[u]], 1);
            CHECK_EQ_INT(q->unfit_why[BB_BR_PILLARS], BB_BR_UNFIT_NUMBER);
            CHECK_EQ_INT(q->unfit_why[BB_BR_GOALS], BB_BR_UNFIT_VALUE);
            bb_brand_free(q);
            free(q);
        }
        bbf_free(out);
        printf("W05R-B06 profile / offers / audience+visual rebuilt; unfit and unknown members byte-for-byte\n");
        bb_brand_free(p);
        free(p);
    }
    printf("W05R-B06 done\n");
}

static long long head(bbf_store *s, const bbf_scope *sc, char sha[65], char *data, size_t cap) {
    bbf_error e;
    char *j;
    cJSON *o;
    long long rev = -1;
    memset(&e, 0, sizeof e);
    j = bbf_entity_get_json(s, sc, "brand_profile", sc->brand_id, &e);
    o = j ? cJSON_Parse(j) : NULL;
    if (o) {
        cJSON *r = cJSON_GetObjectItem(o, "rev"), *h = cJSON_GetObjectItem(o, "sha256"), *d = cJSON_GetObjectItem(o, "data");
        long long v = -1;
        rev = cJSON_IsNumber(r) && bb_br_json_int(r->valuedouble, 1, BB_BR_REV_MAX, &v) ? v : -1;
        if (sha) bbf_strlcpy(sha, cJSON_IsString(h) ? h->valuestring : "", 65);
        if (data && d) { char *t = cJSON_PrintUnformatted(d); bbf_strlcpy(data, t ? t : "", cap); cJSON_free(t); }
    }
    cJSON_Delete(o);
    bbf_free(j);
    return rev;
}

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_ui_context ctx;
    bbf_paths pp;
    bbf_store_config sc;
    bbf_store *ws = NULL;
    bbf_scope s1;
    char root[600], wsid[37], b1[37], sha0[65], sha1[65], op[37], pid[37];
    static char d0[65536], d1[65536];
    long long r0, r1;
    bbf_rev_ref ref;
    int fa;

    setvbuf(stdout, NULL, _IONBF, 0);
    MKDIR(BB_UI_EVIDENCE);
    bbf_platform_init(NULL);
    b01();
    b02();
    b03();
    b04();
    b06();

    /* ---- W05R-B05 the page on real storage */
    snprintf(root, sizeof root, "%s/ui-brand-bounds-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
    CHECK(bbf_mkdirs(root) == BBF_OK);
    CHECK(bbf_paths_init(&pp, root, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&pp, BBF_ROOT_USER);
    sc.backups_root = bbf_root(&pp, BBF_ROOT_BACKUPS);
    sc.temp_root = bbf_root(&pp, BBF_ROOT_TEMP);
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Bounds Studio", wsid, &e), BBF_OK);
    ws = bbf_store_open(&sc, wsid, &e);
    CHECK(ws != NULL);
    if (!ws) return CHECK_DONE("test_ui_brand_bounds");
    CHECK_EQ_INT(bbf_brand_create(ws, "Bounds Brand", "en", b1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(ws, b1, &s1, &e), BBF_OK);
    {   /* labelled setup: another client stored an id-less goal (with an unknown member), a pillar weight of 1e300 and a
         * budget of -1e300 (local storage accepts them: QA-O3, foundation behaviour, recorded only) */
        const char *doc = "{\"summary\":\"Stored by another client\","
                          "\"goals\":[{\"title\":\"Legacy goal\",\"x_future\":{\"k\":1}},{\"id\":\"" G1 "\",\"title\":\"Kept goal\"}],"
                          "\"pillars\":[{\"id\":\"" G2 "\",\"name\":\"Huge\",\"weight\":1e300}],"
                          "\"constraints\":{\"budget\":{\"amount\":-1e300,\"currency\":\"IRT\",\"period\":\"month\"},\"notes\":\"n\"},"
                          "\"voice\":{\"tone\":\"calm\",\"x_voice\":true}}";
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        memset(&e, 0, sizeof e);
        CHECK_EQ_INT(bbf_entity_create(ws, &s1, "brand_profile", b1, doc, pid, &ref, op, &e), BBF_OK);
        if (e.code) printf("setup create: %d %s\n", e.code, e.message);
    }
    r0 = head(ws, &s1, sha0, d0, sizeof d0);
    CHECK_EQ_INT((int)r0, 1);

    BBF_STRUCT_INIT_HEADER(ctx, bbf_ui_context, 1);
    ctx.generation = 1;
    ctx.workspace = ws;
    ctx.scope = s1;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.context = &ctx;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    st.reduce_motion = 1;
    st.reduce_motion_follow_os = 0;
    bb_services_bind(&ctx);
    sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    CHECK(sh != NULL);
    if (!sh) return CHECK_DONE("test_ui_brand_bounds");
    cui_a11y_enable(tk_ui(sh), true);
    go(sh, &st, "home");
    go(sh, &st, "brand/profile");
    CHECK(bb_brand_current() && bb_brand_current()->present && bb_brand_current()->rev == r0);
    CHECK(bb_brand_current()->unfit[BB_BR_GOALS] && bb_brand_current()->unfit_why[BB_BR_GOALS] == BB_BR_UNFIT_IDENTITY);
    CHECK(bb_brand_current()->unfit[BB_BR_PILLARS] && bb_brand_current()->unfit_why[BB_BR_PILLARS] == BB_BR_UNFIT_NUMBER);
    CHECK(bb_brand_current()->unfit[BB_BR_CONSTRAINTS] && bb_brand_current()->unfit_why[BB_BR_CONSTRAINTS] == BB_BR_UNFIT_NUMBER);
    CHECK(!bb_brand_current()->unfit[BB_BR_VOICE]);
    CHECK(tree_has(sh, "Legacy goal") && tree_has(sh, "Kept goal"));   /* shown, not hidden */
    for (fa = 0; fa < 2; fa++) {   /* the explanations, in both languages */
        bb_ui_state_set_locale(&st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
        bb_brand_set_tab(1 + BB_BR_GOALS);
        tk_frames(sh, 4);
        CHECK(tree_has(sh, bb_t(sh, "brand.unfit_identity")));
        snap(sh, fa ? "BRAND-01_goals-identity_fa-dark_1600x1000" : "BRAND-01_goals-identity_en-dark_1600x1000");
        bb_brand_set_tab(1 + BB_BR_PILLARS);
        tk_frames(sh, 4);
        CHECK(tree_has(sh, bb_t(sh, "brand.unfit_number")));
        bb_brand_set_tab(0);
        tk_frames(sh, 4);
        CHECK(tree_has(sh, bb_t(sh, "brand.unfit_identity")) && tree_has(sh, bb_t(sh, "brand.unfit_number")));
        printf("W05R-B05 %s explanations shown\n", fa ? "FA" : "EN");
    }
    CHECK(strcmp(bb_t(sh, "brand.unfit_identity"), "brand.unfit_identity") != 0);
    bb_ui_state_set_locale(&st, BBF_LOCALE_EN);
    tk_frames(sh, 3);
    /* editing an unfit section is refused: no edit starts, nothing is written */
    bb_brand_edit_now(BB_BR_GOALS);
    CHECK_EQ_INT(bb_brand_editing(), -1);
    bb_brand_edit_now(BB_BR_PILLARS);
    CHECK_EQ_INT(bb_brand_editing(), -1);
    bb_brand_edit_now(BB_BR_CONSTRAINTS);
    CHECK_EQ_INT(bb_brand_editing(), -1);
    CHECK(head(ws, &s1, sha1, d1, sizeof d1) == r0 && !strcmp(sha0, sha1) && !strcmp(d0, d1));
    /* another section saves exactly one revision; the unfit sections stay byte-for-byte */
    bb_brand_set_tab(1 + BB_BR_VOICE);
    tk_frames(sh, 3);
    bb_brand_edit_now(BB_BR_VOICE);
    CHECK_EQ_INT(bb_brand_editing(), BB_BR_VOICE);
    strcpy(bb_brand_draft()->tone, "warm");
    tk_frames(sh, 2);
    CHECK_EQ_INT(bb_brand_save_now(sh), BBF_OK);
    r1 = head(ws, &s1, sha1, d1, sizeof d1);
    CHECK(r1 == r0 + 1);
    CHECK(same_member(d0, d1, "goals") && same_member(d0, d1, "pillars") && same_member(d0, d1, "constraints"));
    CHECK(same_member(d0, d1, "summary"));
    CHECK(strstr(d1, "\"x_future\":{\"k\":1}") && strstr(d1, "\"x_voice\":true") && strstr(d1, "\"tone\":\"warm\""));
    CHECK(strstr(d1, "{\"title\":\"Legacy goal\"") != NULL);   /* still id-less: no identity was minted */
    printf("W05R-B05 voice saved r%lld; goals / pillars / constraints byte-for-byte\n", r1);
    CHECK(bb_brand_current()->unfit[BB_BR_GOALS] && bb_brand_current()->unfit_why[BB_BR_GOALS] == BB_BR_UNFIT_IDENTITY);
    printf("W05R-B05 done\n");

    /* ---- W05R-B07 Shared UX adoption: localized dates, one validity badge, isolated mixed-direction user text */
    {
        static char d2[65536], d3[65536];
        char sha2[65], sha3[65], want[256], iso[96], fsi[160];
        long long r2, r3;
        const char *doc = "{\"summary\":\"Dates\","
                          "\"goals\":[{\"id\":\"" G1 "\",\"title\":\"Reach\",\"target\":\"\xD9\x87\xD8\xAF\xD9\x81 1.2k / mo\",\"due\":\"2026-12-11\"}],"
                          "\"audience\":[{\"id\":\"" G2 "\",\"name\":\"Buyers\",\"objection\":\"\xD9\x82\xDB\x8C\xD9\x85\xD8\xAA price 2x\"}],"
                          "\"products\":[{\"id\":\"" G3 "\",\"kind\":\"offer\",\"name\":\"Winter\",\"price\":\"9\",\"valid_until\":\"2099-01-31\",\"x_p\":1}],"
                          "\"voice\":{\"tone\":\"calm\",\"prohibited\":\"\xD8\xAA\xD8\xAE\xD9\x81\xDB\x8C\xD9\x81 50% off\"}}";
        BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
        memset(&e, 0, sizeof e);   /* labelled setup: another client replaces the document (exact base r1) */
        CHECK_EQ_INT(bbf_entity_update(ws, &s1, "brand_profile", b1, r1, sha1, doc, &ref, op, &e), BBF_OK);
        r2 = head(ws, &s1, sha2, d2, sizeof d2);
        CHECK(r2 == r1 + 1);
        bb_brand_reload();
        bb_ui_state_set_locale(&st, BBF_LOCALE_EN);
        st.calendar_jalali = 0;
        bb_brand_set_tab(0);
        tk_frames(sh, 5);
        CHECK(bb_brand_current() && bb_brand_current()->rev == r2 && !bb_brand_current()->unfit[BB_BR_GOALS]);
        /* the page's own formatting seams (plain text runs are not in the a11y tree; the snapshots show the render) */
        bb_brand_date_text(sh, "2026-12-11", iso, sizeof iso);
        CHECK(!strcmp(iso, "11 December 2026"));                    /* D-B2: goal due */
        bb_brand_date_text(sh, "2099-01-31", iso, sizeof iso);
        snprintf(want, sizeof want, "%s %s", bb_t(sh, "brand.valid_until"), iso);
        CHECK(!strcmp(want, "Valid until 31 January 2099"));      /* D-B1: the one badge's text */
        bb_brand_date_text(sh, "2026-02-30", iso, sizeof iso);
        CHECK(!strcmp(iso, "2026-02-30"));                          /* not a date: shown as stored, never reinterpreted */
        bb_brand_date_text(sh, "", iso, sizeof iso);
        CHECK(iso[0] == 0);
        bb_brand_labelled_text("target", " ", "\xD9\x87\xD8\xAF\xD9\x81 1.2k / mo", fsi, sizeof fsi);
        CHECK(!strcmp(fsi, "target \xE2\x81\xA8\xD9\x87\xD8\xAF\xD9\x81 1.2k / mo\xE2\x81\xA9"));   /* FSI..PDI, bytes kept */
        bb_brand_labelled_text("Objection", ": ", "\xD9\x82\xDB\x8C\xD9\x85\xD8\xAA price 2x", fsi, sizeof fsi);
        CHECK(strstr(fsi, "\xE2\x81\xA8\xD9\x82\xDB\x8C\xD9\x85\xD8\xAA price 2x\xE2\x81\xA9") != NULL);
        bb_display_name(BBF_LOCALE_EN, BB_NAME_BRAND, "Bounds Brand", want, sizeof want);
        CHECK(!strcmp(want, "Bounds Brand"));
        bb_display_name(BBF_LOCALE_EN, BB_NAME_BRAND, "", want, sizeof want);
        CHECK(want[0] && !bb_looks_like_id(want));                 /* an unnamed brand: "Untitled brand", never an id */
        CHECK(tree_has(sh, "Reach"));                               /* the dated goal renders */
        snap(sh, "BRAND-01_overview-dates_en-dark_1600x1000");
        bb_brand_set_tab(1 + BB_BR_OFFERS);
        tk_frames(sh, 4);
        CHECK(tree_has(sh, "Winter"));                              /* the dated offer renders */
        snap(sh, "BRAND-01_offers-validity_en-dark_1600x1000");
        bb_ui_state_set_locale(&st, BBF_LOCALE_FA);
        st.calendar_jalali = 1;
        tk_frames(sh, 5);
        bb_brand_date_text(sh, "2026-12-11", iso, sizeof iso);
        CHECK(strstr(iso, "\xD8\xA2\xD8\xB0\xD8\xB1") && !strstr(iso, "2026") && !strstr(iso, "12"));   /* Azar 1405, Persian digits */
        snap(sh, "BRAND-01_offers-validity_fa-dark_1600x1000");
        bb_brand_set_tab(0);
        tk_frames(sh, 4);
        snap(sh, "BRAND-01_overview-dates_fa-dark_1600x1000");
        printf("W05R-B07 EN \"11 December 2026\" / FA \"%s\"; one validity badge; user text isolated\n", iso);
        /* presentation only: a voice save is one exact-base revision and every dated item stays byte-for-byte */
        bb_ui_state_set_locale(&st, BBF_LOCALE_EN);
        st.calendar_jalali = 0;
        bb_brand_set_tab(1 + BB_BR_VOICE);
        tk_frames(sh, 3);
        bb_brand_edit_now(BB_BR_VOICE);
        CHECK_EQ_INT(bb_brand_editing(), BB_BR_VOICE);
        strcpy(bb_brand_draft()->tone, "bright");
        tk_frames(sh, 2);
        CHECK_EQ_INT(bb_brand_save_now(sh), BBF_OK);
        r3 = head(ws, &s1, sha3, d3, sizeof d3);
        CHECK(r3 == r2 + 1);
        CHECK(same_member(d2, d3, "goals") && same_member(d2, d3, "audience") && same_member(d2, d3, "products"));
        CHECK(strstr(d3, "\"due\":\"2026-12-11\"") && strstr(d3, "\"valid_until\":\"2099-01-31\"") && strstr(d3, "\"x_p\":1"));
        printf("W05R-B07 voice saved r%lld; dated items byte-for-byte\n", r3);
    }
    printf("W05R-B07 done\n");

    bb_services_bind(NULL);
    bb_shell_destroy(sh);
    bb_brand_reset_view();
    bbf_store_close(ws);
    return CHECK_DONE("test_ui_brand_bounds");
}
