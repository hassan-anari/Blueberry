/* PH08-ANL-I01 populated ANL-01 / ANL-02 / ANL-03 on the REAL Win32 window (Windows only). Engineering evidence, not an
 * owner GUI test (G-OWNER stays open): the shipped shell runs its BB_UI_SELFTEST loop on a hidden native window (Win32
 * backend) with workspaces OPEN on the real C storage. Performance records are written through the analytics model's
 * own builder (bb_anl_record_build + bbf_entity_create); every metric value is a SYNTHETIC fixture labelled in the
 * record's provenance reference. Nothing is fetched from a provider. Each capture is a frame the Win32 backend presented;
 * an in-process UIA client walks the marked shots. Output: $BB_UI_WINDOW_EVIDENCE/{*.png,manifest.tsv,uia_*.tsv}. */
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
#include <string.h>
#include <stdarg.h>
#include <direct.h>
#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif
#ifndef BB_UI_WINDOW_EVIDENCE
#define BB_UI_WINDOW_EVIDENCE "ui-window-anl"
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
static bbf_ui_context g_ctx;
static bbf_store *g_wa, *g_wb;
static bbf_scope g_sa, g_sb;
static int g_linked_from = 1000;

static int item(bbf_store *s, const bbf_scope *sc, const char *title, const char *format, char id[37]) {
    char op[37], data[700];
    bbf_rev_ref ref;
    bbf_error e;
    sfmt(data, sizeof data, "{\"title\":\"%s\",\"stage\":\"draft\",\"format\":\"%s\"}", title, format);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    return bbf_entity_create(s, sc, "content_item", NULL, data, id, &ref, op, &e);
}
static long long head(bbf_store *s, const bbf_scope *sc, const char *id, char sha[65]) {
    char *j = bbf_entity_get_json(s, sc, "content_item", id, NULL);
    cJSON *o = j ? cJSON_Parse(j) : NULL;
    long long rev = -1;
    if (o) {
        rev = (long long)cJSON_GetObjectItem(o, "rev")->valuedouble;
        bbf_strlcpy(sha, cJSON_GetObjectItem(o, "sha256")->valuestring, 65);
    }
    cJSON_Delete(o);
    bbf_free(j);
    return rev;
}
/* views, reach, likes, comments, shares, saves; -1 = not provided */
static int rec(bbf_store *s, const bbf_scope *sc, const char *cid, const char *start, const char *end, const char *obs,
               const char *pub, const long long m[6]) {
    bb_anl_fields f;
    char sha[65], op[37], id[37], *d;
    long long rev = head(s, sc, cid, sha);
    bbf_rev_ref ref;
    bbf_error e;
    int i, why, rc;
    memset(&f, 0, sizeof f);
    bbf_strlcpy(f.period_start, start, sizeof f.period_start);
    bbf_strlcpy(f.period_end, end, sizeof f.period_end);
    bbf_strlcpy(f.observed_on, obs, sizeof f.observed_on);
    if (pub) bbf_strlcpy(f.published_on, pub, sizeof f.published_on);
    bbf_strlcpy(f.reference, "SYNTHETIC engineering fixture (not Instagram data)", sizeof f.reference);
    f.verified = 1;
    for (i = 0; i < 6; i++) if (m[i] >= 0) { f.has[i] = 1; f.val[i] = m[i]; }
    d = bb_anl_record_build(NULL, cid, rev, sha, &f, -1, "2026-12-08T06:00:00Z", &why, &e);
    if (!d) return BBF_E_ARG;
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    rc = bbf_entity_create(s, sc, "document", NULL, d, id, &ref, op, &e);
    bbf_free(d);
    return rc;
}
static void prepare(bb_shell *sh, int index, void *user) {
    (void)sh; (void)user;
    if (index >= g_linked_from && g_ctx.workspace != g_wb) {
        g_ctx.workspace = g_wb;
        g_ctx.scope = g_sb;
        g_ctx.generation++;
    }
}

static char r_c1[80], r_c2[80], r_linked[80];

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_paths p;
    bbf_store_config sc;
    char root[600], wsa[37], wsb[37], a1[37], b1[37], c1[37], c2[37], c3[37], c4[37], c5[37], lk[37];
    int rc;

    setvbuf(stdout, NULL, _IONBF, 0);
    bbf_platform_init(NULL);
    sfmt(root, sizeof root, "%s/ui-analytics-window-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
    CHECK(bbf_mkdirs(root) == BBF_OK);
    CHECK(bbf_paths_init(&p, root, &e) == BBF_OK);
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER);
    sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS);
    sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    BBF_STRUCT_INIT_HEADER(g_ctx, bbf_ui_context, 1);
    g_ctx.generation = 1;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.context = &g_ctx;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    st.reduce_motion = 1;
    st.reduce_motion_follow_os = 0;
    bb_services_bind(&g_ctx);
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Kooch Travel Studio", wsa, &e), BBF_OK);
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Kooch Shared (linked)", wsb, &e), BBF_OK);
    g_wa = bbf_store_open(&sc, wsa, &e);
    g_wb = bbf_store_open(&sc, wsb, &e);
    CHECK(g_wa && g_wb);
    if (!g_wa || !g_wb) return CHECK_DONE("test_ui_analytics_window");
    CHECK_EQ_INT(bbf_brand_create(g_wa, "Kooch Travel", "fa", a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_brand_create(g_wb, "Kooch Travel", "fa", b1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(g_wa, a1, &g_sa, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(g_wb, b1, &g_sb, &e), BBF_OK);

    /* ---- workspace A (local): four reels with publication dates, an image without one, a record missing reach */
    CHECK_EQ_INT(item(g_wa, &g_sa, "Zereshk polo with a guide's mom", "reel", c1), BBF_OK);
    CHECK_EQ_INT(item(g_wa, &g_sa, "Autumn forest", "reel", c2), BBF_OK);
    CHECK_EQ_INT(item(g_wa, &g_sa, "\xD8\xA8\xD8\xA7\xD9\x85\xE2\x80\x8C\xD9\x87\xD8\xA7\xDB\x8C \xD8\xAA\xD9\x87\xD8\xB1\xD8\xA7\xD9\x86", "reel", c3), BBF_OK);
    CHECK_EQ_INT(item(g_wa, &g_sa, "Bazaar morning", "reel", c4), BBF_OK);
    CHECK_EQ_INT(item(g_wa, &g_sa, "Saffron tea ritual", "image", c5), BBF_OK);
    {
        static const long long m1a[6] = { 58100, 61000, 2600, 120, 410, 1100 };
        static const long long m1b[6] = { 96400, 98900, 4100, 212, 740, 1880 };
        static const long long m2[6] = { 40000, 52000, 2000, 90, 300, 700 };
        static const long long m3[6] = { 38000, 47000, 1500, 60, 200, 500 };
        static const long long m4[6] = { 42000, -1, 1800, 70, 260, 640 };
        static const long long m5[6] = { 9000, 12000, 800, 30, 50, 410 };
        CHECK_EQ_INT(rec(g_wa, &g_sa, c1, "2026-11-30", "2026-12-03", "2026-12-03", "2026-11-30", m1a), BBF_OK);
        CHECK_EQ_INT(rec(g_wa, &g_sa, c1, "2026-11-30", "2026-12-07", "2026-12-07", "2026-11-30", m1b), BBF_OK);
        CHECK_EQ_INT(rec(g_wa, &g_sa, c2, "2026-11-23", "2026-11-30", "2026-11-30", "2026-11-23", m2), BBF_OK);
        CHECK_EQ_INT(rec(g_wa, &g_sa, c3, "2026-11-20", "2026-11-27", "2026-11-27", "2026-11-21", m3), BBF_OK);
        CHECK_EQ_INT(rec(g_wa, &g_sa, c4, "2026-11-24", "2026-12-01", "2026-12-01", "2026-11-25", m4), BBF_OK);
        CHECK_EQ_INT(rec(g_wa, &g_sa, c5, "2026-11-10", "2026-11-17", "2026-11-18", NULL, m5), BBF_OK);
    }

    /* ---- workspace B: linked WITH a local observation (PH08-ANL-INT01: the canonical emission boundary keeps the
     * performance_record class on the device, so the link proceeds and nothing of the record is queued). ANL-02 shows
     * the record read-only with the linked explanation (QA01 F08). */
    CHECK_EQ_INT(item(g_wb, &g_sb, "Shared brand teaser", "reel", lk), BBF_OK);
    {
        static const long long ml[6] = { 1200, 1500, 80, 4, 6, 12 };
        CHECK_EQ_INT(rec(g_wb, &g_sb, lk, "2026-12-01", "2026-12-05", "2026-12-06", "2026-12-01", ml), BBF_OK);
    }
    CHECK_EQ_INT(bbf_sync_link(g_wb, "0a0a0a0a-0000-4000-8000-0000000000a1", "0b0b0b0b-0000-4000-8000-0000000000b1",
                               "0d0d0d0d-0000-4000-8000-0000000000d1", &e), BBF_OK);
    {   /* the record stays live and local; nothing of it was queued */
        char *j = bbf_entity_list_json(g_wb, &g_sb, "document", 0, &e), *o = bbf_outbox_list_json(g_wb, &g_sb, &e);
        cJSON *arr = j ? cJSON_Parse(j) : NULL, *e0 = cJSON_GetArrayItem(arr, 0);
        const cJSON *id = cJSON_GetObjectItem(e0, "id");
        CHECK(cJSON_GetArraySize(arr) == 1 && cJSON_IsString(id));
        CHECK(o && cJSON_IsString(id) && !strstr(o, id->valuestring));
        cJSON_Delete(arr);
        bbf_free(j);
        bbf_free(o);
    }
    CHECK_EQ_INT(bb_store_set_authority(g_wb, "admin", 1, "0a0a0a0a-0000-4000-8000-0000000000a1", 0, &e), BBF_OK);
    g_ctx.workspace = g_wa;
    g_ctx.scope = g_sa;
    g_ctx.generation++;
    {   /* an explicit, inclusive range that holds every fixture (the presets follow the machine's date) */
        long long from = -1, to = -1;
        bb_anl_date_parse("2026-11-01", &from);
        bb_anl_date_parse("2026-12-07", &to);
        bb_analytics_set_range(from, to);
    }

    sfmt(r_c1, sizeof r_c1, "analytics/content/%s", c1);
    sfmt(r_c2, sizeof r_c2, "analytics/content/%s", c4);
    sfmt(r_linked, sizeof r_linked, "analytics/content/%s", lk);
    {
        static bb_selftest_shot shots[] = {
            { "ANL-01", 0, 0, 1600, 1000, 0, 0, 1, "ANL-01_overview" },
            { "ANL-01", 1, 0, 1600, 1000, 0, 0, 0, "ANL-01_overview" },
            { "ANL-01", 0, 1, 1600, 1000, 0, 0, 1, "ANL-01_overview" },
            { "ANL-01", 1, 1, 1600, 1000, 0, 0, 0, "ANL-01_overview" },
            { "ANL-01", 0, 0, 1280, 720, 0, 0, 0, "ANL-01_overview" },
            { "ANL-01", 1, 1, 1280, 720, 0, 0, 0, "ANL-01_overview" },
            { "ANL-01", 0, 0, 1366, 768, 0, 0, 0, "ANL-01_overview" },
            { NULL, 0, 0, 1600, 1000, 0, 0, 1, "ANL-02_content-insights" },
            { NULL, 1, 0, 1600, 1000, 0, 0, 0, "ANL-02_content-insights" },
            { NULL, 0, 1, 1600, 1000, 0, 0, 1, "ANL-02_content-insights" },
            { NULL, 1, 1, 1600, 1000, 0, 0, 0, "ANL-02_content-insights" },
            { NULL, 0, 0, 1280, 720, 0, 0, 0, "ANL-02_content-insights" },
            { NULL, 1, 1, 1280, 720, 0, 0, 0, "ANL-02_content-insights" },
            { NULL, 0, 0, 1600, 1000, 0, 0, 1, "ANL-02_missing-reach" },
            { "ANL-03", 0, 0, 1600, 1000, 0, 0, 1, "ANL-03_findings" },
            { "ANL-03", 1, 1, 1600, 1000, 0, 0, 0, "ANL-03_findings" },
            { "ANL-03", 0, 1, 1280, 720, 0, 0, 0, "ANL-03_findings" },
            { NULL, 0, 0, 1600, 1000, 0, 0, 1, "ANL-02_linked-readonly" },
            { NULL, 1, 1, 1600, 1000, 0, 0, 0, "ANL-02_linked-readonly" },
        };
        char dir[600];
        int k;
        for (k = 7; k <= 12; k++) shots[k].route = r_c1;
        shots[13].route = r_c2;
        shots[17].route = shots[18].route = r_linked;
        g_linked_from = 17;
        sfmt(dir, sizeof dir, "%s", BB_UI_WINDOW_EVIDENCE);
        _mkdir(dir);
        _putenv_s("BB_UI_SELFTEST", "1");
        _putenv_s("BB_UI_SELFTEST_DIR", dir);
        bb_shell_selftest_shots(shots, (int)(sizeof shots / sizeof shots[0]));
        bb_shell_selftest_set_prepare(prepare, NULL);
        sh = bb_shell_create(&st, &e);
        CHECK(sh != NULL);
        if (!sh) return CHECK_DONE("test_ui_analytics_window");
        rc = bb_shell_run(sh, &e);
        printf("ui_analytics_window rc=%s %s dir=%s real_storage=1 synthetic_metrics=1 provider=none network=none\n", bbf_status_name(rc), e.message, dir);
        CHECK_EQ_INT(rc, BBF_OK);
        bb_shell_destroy(sh);
        bb_shell_selftest_shots(NULL, 0);
    }
    /* QA01 F08: the real UIA client's IsEnabled / ValuePattern.IsReadOnly as answered (linked vs local contrast) */
    {
        char path[700];
        int k;
        static const char *const tsvs[2] = { "uia_ANL-02_linked-readonly_en-dark.tsv", "uia_ANL-02_content-insights_en-dark.tsv" };
        FILE *ev;
        sfmt(path, sizeof path, "%s/anl_f08_uia.txt", BB_UI_WINDOW_EVIDENCE);
        ev = fopen(path, "wb");
        if (ev) fprintf(ev, "PH08-ANL-INT01 QA01 F08: UIA values read by the in-process client (columns: control_type enabled read_only name)\n");
        for (k = 0; k < 2; k++) {
            FILE *f;
            char line[1400];
            int new_seen = 0, new_enabled = -1, save_enabled = -1, edits = 0, ro_banner = 0, local_only = 0;
            sfmt(path, sizeof path, "%s/%s", BB_UI_WINDOW_EVIDENCE, tsvs[k]);
            f = fopen(path, "rb");
            CHECK(f != NULL);
            if (ev) fprintf(ev, "# %s\n", tsvs[k]);
            while (f && fgets(line, sizeof line, f)) {
                char *col[12];
                int n = 0;
                char *c = line, *nl = strchr(line, '\n');
                if (nl) *nl = 0;
                if (line[0] == '#') continue;
                while (n < 11 && c) { col[n++] = c; c = strchr(c, '\t'); if (c) *c++ = 0; }
                if (n < 11) continue;
                if (strstr(col[10], "Local only") || strstr(col[10], "not synced")) local_only = 1;
                if (!strcmp(col[10], "Read only")) ro_banner = 1;
                if (!strcmp(col[10], "New observation") && atoi(col[2]) == 50000) { new_seen = 1; new_enabled = atoi(col[8]); }
                if (!strncmp(col[10], "Save", 4) && atoi(col[2]) == 50000) save_enabled = atoi(col[8]);
                if (atoi(col[2]) == 50004 || atoi(col[2]) == 50002 || !strcmp(col[10], "New observation") || !strncmp(col[10], "Save", 4) || !strcmp(col[10], "Read only")) {
                    if (atoi(col[2]) == 50004) edits++;
                    if (ev) fprintf(ev, "%s\t%s\t%s\t%s\n", col[2], col[8], col[9], col[10]);
                }
            }
            if (f) fclose(f);
            if (ev) fprintf(ev, "summary new_observation_enabled=%d save_enabled=%d edits=%d read_only_status=%d local_only_text=%d\n", new_enabled,
                            save_enabled, edits, ro_banner, local_only);
            printf("anl f08 uia %s: new_observation_enabled=%d save_enabled=%d edits=%d read_only_status=%d local_only_text=%d\n", tsvs[k],
                   new_enabled, save_enabled, edits, ro_banner, local_only);
            CHECK(new_seen);
            if (k == 0) {   /* linked: the action is disabled, the reason is exposed, no "Local only" text anywhere */
                CHECK_EQ_INT(new_enabled, 0);
                CHECK_EQ_INT(save_enabled, 0);
                CHECK(ro_banner);
                CHECK(!local_only);
            } else {        /* local: the same action is enabled */
                CHECK_EQ_INT(new_enabled, 1);
                CHECK(!ro_banner);
            }
        }
        if (ev) fclose(ev);
    }
    /* the window changed no stage and wrote nothing */
    {
        char *j = bbf_entity_list_json(g_wa, &g_sa, "content_item", 0, &e);
        CHECK(j && !strstr(j, "\"scheduled\"") && !strstr(j, "\"published\""));
        bbf_free(j);
    }
    bb_services_bind(NULL);
    bb_analytics_reset_view();
    bb_content_reset_view();
    bbf_store_close(g_wa);
    bbf_store_close(g_wb);
    return CHECK_DONE("test_ui_analytics_window");
}
