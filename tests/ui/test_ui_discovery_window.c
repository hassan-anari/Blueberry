/* PH04-DISC-I01 Discovery DISC-01 / DISC-02 / DISC-03 on the REAL Win32 window, with UI Automation interaction
 * (Windows only; owner: B-UI). Engineering evidence, not an owner GUI test (G-OWNER stays open).
 *
 * The shipped shell runs its BB_UI_SELFTEST loop on a hidden native window (Win32 backend) with a local workspace OPEN
 * on the real C storage (schema step 10, PROPOSED bbf_storage_research.h). The research records are written through
 * the storage API with documents built by the Discovery model the pages use (bb_rs_session_data, bb_rs_source_new,
 * bb_rs_finding_data); they are the user's own entries (basis user_provided, metrics user_entered). Nothing is fetched,
 * no provider is called, no value is presented as live research data.
 *
 *  DW-C  captures: DISC-01 / DISC-02 / DISC-03 x EN/FA x dark/light at 1600x1000, 1280x800 and 1280x720 (the
 *        supported window sizes of the design system), DISC-01 with the sidebar collapsed at 1280x800 (EN/FA); every
 *        frame is one the Win32 backend presented (cui_app_screenshot); an in-process UIA client walks one capture of
 *        each page per locale (names, focusability, patterns: the shell's existing UIA pass rule)
 *  DW-U  UIA interaction: an in-process UIA client (IUIAutomation, as Narrator or an automation tool would) INVOKES
 *        real controls on the live window, the provider queues each Invoke and the app applies it on its next frame:
 *          1 "Prepare brief" (EN)         -> the planning handoff preview of the selected session
 *          2 "Apply to brief" (EN)        -> the brief of the linked content item is written (bb_brief_save, exact base)
 *          3 "Archive" (EN)               -> the session is archived (exact-base research write)
 *          4 "بازگشایی" Reopen (FA, RTL)   -> the session is reopened
 *          5 "Mark verified" (EN, DISC-03) -> the reference's verification becomes user_verified
 *        A walk passes only when its control was found and Invoke returned S_OK; the shell fails the run otherwise.
 *        The invoke mechanism is the PH03-W06-I01 opt-in (bb_shell_selftest_invokes / bb_uia_walk_start_invoke), adopted
 *        unchanged so the two slices integrate without a second implementation.
 *        After the window closes, this test reads the DURABLE result of every invocation back from storage: the brief
 *        (filled members + references), the session revision history (archived, then open) and the reference.
 *  DW-G  G01: the live research modes and live sources stay disabled on the window (UIA walk TSVs carry their state);
 *        the brief references are the user's https links only.
 * The window runs at the CI machine's DPI (100 %): 125 % / 150 % physical scaling is not exercised here (the headless
 * suite renders those scales; physical monitors stay an owner check).
 * Output: $BB_UI_WINDOW_EVIDENCE/{*.png,manifest.tsv,uia_*.tsv,dw_result.txt}. */
#include "bb_ui_testkit.h"
#include "bb_content.h"
#include "bb_discovery.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_storage_research.h"
#include <cJSON.h>
#include <stdlib.h>
#include <string.h>
#include <direct.h>
#ifndef BB_TEST_WORK_DIR
#define BB_TEST_WORK_DIR "."
#endif
#ifndef BB_UI_WINDOW_EVIDENCE
#define BB_UI_WINDOW_EVIDENCE "ui-window-disc"
#endif

#define FA_SESSION "\xd9\xbe\xdb\x8c\xd8\xa7\xd8\xaf\xd9\x87\xe2\x80\x8c\xd8\xb1\xd9\x88\xdb\x8c \xd8\xac\xd9\x86\xda\xaf\xd9\x84 \xd9\x87\xdb\x8c\xd8\xb1\xda\xa9\xd8\xa7\xd9\x86\xdb\x8c"   /* پیاده‌روی جنگل هیرکانی */
#define FA_TOPIC "\xd8\xb3\xda\xa9\xd9\x88\xd8\xaa \xd8\xac\xd9\x86\xda\xaf\xd9\x84"   /* سکوت جنگل */
#define FA_REF "\xd8\xb3\xd9\x87 \xd8\xaf\xd9\x82\xdb\x8c\xd9\x82\xd9\x87 \xd8\xb3\xda\xa9\xd9\x88\xd8\xaa \xd8\xaf\xd8\xb1 \xd8\xac\xd9\x86\xda\xaf\xd9\x84"   /* سه دقیقه سکوت در جنگل */

static bbf_rev_ref ref0(void) { bbf_rev_ref r; BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1); return r; }

static int rs_create(bbf_store *s, const bbf_scope *sc, const char *kind, char *data, char id[37]) {
    bbf_error e;
    bbf_rev_ref r = ref0();
    int rc = data ? bbf_research_create(s, sc, kind, data, id, &r, &e) : BBF_E_ARG;
    if (rc) printf("setup %s: %s %s\n", kind, bbf_status_name(rc), data ? e.message : "no document");
    bbf_free(data);
    return rc;
}
/* head of a research record: rev (-1 absent), digest, data member (owned JSON text) */
static long long rs_head(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, char sha[65], char **data) {
    bbf_error e;
    char *j = bbf_research_get_json(s, sc, kind, id, &e);
    cJSON *o = j ? cJSON_Parse(j) : NULL;
    long long rev = -1;
    if (data) *data = NULL;
    if (o) {
        cJSON *r = cJSON_GetObjectItem(o, "rev"), *h = cJSON_GetObjectItem(o, "sha256"), *d = cJSON_GetObjectItem(o, "data");
        rev = cJSON_IsNumber(r) ? (long long)r->valuedouble : -1;
        if (sha) bbf_strlcpy(sha, cJSON_IsString(h) ? h->valuestring : "", 65);
        if (data && cJSON_IsObject(d)) { char *t = cJSON_PrintUnformatted(d); *data = t ? bbf_strdup(t) : NULL; cJSON_free(t); }
    }
    cJSON_Delete(o);
    bbf_free(j);
    return rev;
}
static int session_add_source(bbf_store *s, const bbf_scope *sc, const char *sid, const char *src) {
    bbf_error e;
    bbf_rev_ref r = ref0();
    char sha[65], *base = NULL, *d;
    long long rev = rs_head(s, sc, "research_session", sid, sha, &base);
    int rc;
    d = bb_rs_session_data(base, NULL, NULL, 0, NULL, src, NULL, &e);   /* status stays open */
    bbf_free(base);
    if (!d) return e.code ? e.code : BBF_E_ARG;
    rc = bbf_research_update(s, sc, "research_session", sid, rev, sha, d, &r, &e);
    bbf_free(d);
    return rc;
}

int main(void) {
    bbf_error e;
    int src_verified = 0, src_basis_user = 0;   /* C-4 */
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_ui_context ctx;
    bbf_paths p;
    bbf_store_config sc;
    bbf_store *wa;
    bbf_scope s1;
    char root[600], wsa[37], a1[37], content[37], sess[37], r_silence[37], r_desert[37], r_http[37], x[37];
    char ref_route[64];
    int rc, nshots = 0;
    long long sess_rev0 = -1, src_rev0 = -1;

    setvbuf(stdout, NULL, _IONBF, 0);
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/ui-discovery-window-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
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
    bb_services_bind(&ctx);
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Kooch Travel Studio", wsa, &e), BBF_OK);
    wa = bbf_store_open(&sc, wsa, &e);
    CHECK(wa != NULL);
    if (!wa) return CHECK_DONE("test_ui_discovery_window");
    CHECK_EQ_INT(bbf_store_schema_version(wa), BBF_STORAGE_SCHEMA_RESEARCH);
    CHECK_EQ_INT(bbf_brand_create(wa, "Kooch Travel", "fa", a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a1, &s1, &e), BBF_OK);

    /* ---- the user's own research (setup through the storage API with the pages' own document builders) */
    {
        char op[37];
        bbf_rev_ref ref = ref0();
        CHECK_EQ_INT(bbf_entity_create(wa, &s1, "content_item", NULL, "{\"title\":\"Forest walk Reel\",\"stage\":\"draft\"}", content, &ref, op, &e), BBF_OK);
    }
    CHECK_EQ_INT(rs_create(wa, &s1, "research_session", bb_rs_session_data(NULL, FA_SESSION, FA_TOPIC, 0, content, NULL, NULL, &e), sess), BBF_OK);
    {
        bb_rs_source_in in;
        memset(&in, 0, sizeof in);
        in.url = "https://www.instagram.com/reel/DW0001/";
        in.label = FA_REF;
        in.author = "@jangal.gard";
        in.media = BB_RS_MEDIA_REEL;
        in.views = "182400";
        in.likes = "";
        in.tags = "hook silence";
        in.note = "Opens on forest sound only.";
        CHECK_EQ_INT(rs_create(wa, &s1, "research_source", bb_rs_source_new(&in, "2026-12-06", &e), r_silence), BBF_OK);
        memset(&in, 0, sizeof in);
        in.url = "https://example.org/desert-road-diary";
        in.label = "Desert road diary";
        in.author = "Road notes";
        in.media = BB_RS_MEDIA_ARTICLE;
        in.tags = "story";
        CHECK_EQ_INT(rs_create(wa, &s1, "research_source", bb_rs_source_new(&in, "2026-12-07", &e), r_desert), BBF_OK);
        memset(&in, 0, sizeof in);
        in.url = "http://example.net/old-blog";   /* http: kept as a reference, never handed to the brief */
        in.label = "Old blog post (http)";
        in.media = BB_RS_MEDIA_OTHER;
        CHECK_EQ_INT(rs_create(wa, &s1, "research_source", bb_rs_source_new(&in, NULL, &e), r_http), BBF_OK);
    }
    CHECK_EQ_INT(session_add_source(wa, &s1, sess, r_silence), BBF_OK);
    CHECK_EQ_INT(session_add_source(wa, &s1, sess, r_desert), BBF_OK);
    CHECK_EQ_INT(session_add_source(wa, &s1, sess, r_http), BBF_OK);
    {
        const char *c1[1], *c2[1];
        c1[0] = r_silence;
        c2[0] = r_desert;
        CHECK_EQ_INT(rs_create(wa, &s1, "research_finding", bb_rs_finding_data(NULL, sess, "Opening", BB_RS_INTENT_HOOK,
                     "Opens with on-screen text and no speech for 3 s.", 1, c1, 1, &e), x), BBF_OK);
        CHECK_EQ_INT(rs_create(wa, &s1, "research_finding", bb_rs_finding_data(NULL, sess, "Opening", BB_RS_INTENT_OBSERVATION,
                     "Ambient forest sound carries the first 20 s.", 0, c1, 1, &e), x), BBF_OK);
        CHECK_EQ_INT(rs_create(wa, &s1, "research_finding", bb_rs_finding_data(NULL, sess, "Ending", BB_RS_INTENT_CTA,
                     "Save it for a stressful day.", 1, c2, 1, &e), x), BBF_OK);
        CHECK_EQ_INT(rs_create(wa, &s1, "research_finding", bb_rs_finding_data(NULL, sess, "Audience", BB_RS_INTENT_AUDIENCE,
                     "City workers who miss the north.", 1, NULL, 0, &e), x), BBF_OK);
    }
    sess_rev0 = rs_head(wa, &s1, "research_session", sess, NULL, NULL);
    src_rev0 = rs_head(wa, &s1, "research_source", r_silence, NULL, NULL);
    CHECK(sess_rev0 == 4 && src_rev0 == 1);
    {   /* no brief yet: the UIA-driven handoff creates it */
        char *l = bbf_entity_list_json(wa, &s1, "brief", 0, &e);
        bb_brief br;
        memset(&br, 0, sizeof br);
        CHECK(l && bb_brief_find(l, content, &br) == 0 && !br.present);
        bb_brief_free(&br);
        bbf_free(l);
    }
    ctx.workspace = wa;
    ctx.scope = s1;
    ctx.generation++;
    snprintf(ref_route, sizeof ref_route, "discovery/ref/%s", r_silence);

    {
        /* a route without '/' is a screen id for the self-test (bb_router_navigate_id): DISC-01, not "discovery" (CI run
         * 48788287771 kept the previous page for a bare "discovery" and the DISC-01 captures showed Overview / DISC-03).
         * DW-C: 3 pages x 4 looks x 3 sizes + collapsed; DW-U: the interaction sequence at the end (one look per step,
         * the next shot keeps the look so the queued Invoke lands on the same control) */
        static const struct { int w, h; } sizes[] = { { 1600, 1000 }, { 1280, 800 }, { 1280, 720 } };
        static bb_selftest_shot shots[64];
        static const char *inv[64];
        static char routes[64][64];
        int si, look, pg, ninv = 0;
        char dir[600];
        for (si = 0; si < 3; si++)
            for (look = 0; look < 4; look++)
                for (pg = 0; pg < 3; pg++) {
                    bb_selftest_shot *t = &shots[nshots];
                    int fa = look >= 2, light = look & 1;
                    snprintf(routes[nshots], sizeof routes[0], "%s", pg == 0 ? "DISC-01" : pg == 1 ? "discovery/saved" : ref_route);
                    t->route = routes[nshots];
                    t->light = light;
                    t->fa = fa;
                    t->w = sizes[si].w;
                    t->h = sizes[si].h;
                    t->collapsed = 0;
                    t->jobs = 0;
                    t->uia = si == 0 && !light;   /* one UIA walk per page and locale */
                    t->label = pg == 0 ? "DISC-01_research" : pg == 1 ? "DISC-02_library" : "DISC-03_reference";
                    nshots++;
                }
        for (look = 0; look < 2; look++) {
            bb_selftest_shot *t = &shots[nshots++];
            memset(t, 0, sizeof *t);
            t->route = "DISC-01";
            t->fa = look;
            t->w = 1280;
            t->h = 800;
            t->collapsed = 1;
            t->label = "DISC-01_research";
        }
#define DW_SHOT(route_, fa_, label_, uia_, invoke_)                                                                     \
        do {                                                                                                            \
            bb_selftest_shot *t = &shots[nshots];                                                                       \
            memset(t, 0, sizeof *t);                                                                                    \
            t->route = (route_); t->fa = (fa_); t->w = 1600; t->h = 1000; t->uia = (uia_); t->label = (label_);         \
            inv[nshots] = (invoke_); if (invoke_) ninv++;                                                               \
            nshots++;                                                                                                   \
        } while (0)
        DW_SHOT("DISC-01", 0, "DISC-01_uia-1-prepare", 1, "Prepare brief");
        DW_SHOT("DISC-01", 0, "DISC-01_uia-2-preview", 1, "Apply to brief");
        DW_SHOT("DISC-01", 0, "DISC-01_uia-3-applied", 1, "Archive");
        DW_SHOT("DISC-01", 0, "DISC-01_uia-4-archived", 0, (const char *)NULL);
        DW_SHOT("DISC-01", 1, "DISC-01_uia-5-archived", 1, "\xd8\xa8\xd8\xa7\xd8\xb2\xda\xaf\xd8\xb4\xd8\xa7\xdb\x8c\xdb\x8c");   /* بازگشایی */
        DW_SHOT("DISC-01", 1, "DISC-01_uia-6-reopened", 0, (const char *)NULL);
        DW_SHOT(ref_route, 0, "DISC-03_uia-7-detail", 1, "Mark verified");
        DW_SHOT(ref_route, 0, "DISC-03_uia-8-verified", 0, (const char *)NULL);
#undef DW_SHOT
        snprintf(dir, sizeof dir, "%s", BB_UI_WINDOW_EVIDENCE);
        _mkdir(dir);
        _putenv_s("BB_UI_SELFTEST", "1");
        _putenv_s("BB_UI_SELFTEST_DIR", dir);
        bb_shell_selftest_shots(shots, nshots);
        bb_shell_selftest_invokes(inv, nshots);   /* parallel to shots (PH03-W06-I01 opt-in, adopted unchanged) */
        sh = bb_shell_create(&st, &e);
        CHECK(sh != NULL);
        if (!sh) return CHECK_DONE("test_ui_discovery_window");
        rc = bb_shell_run(sh, &e);
        printf("ui_discovery_window rc=%s %s dir=%s shots=%d uia_invokes=%d real_storage=1 fixture=0 provider=none network=none dpi=ci-default\n",
               bbf_status_name(rc), e.message, dir, nshots, ninv);
        CHECK_EQ_INT(rc, BBF_OK);
        bb_shell_destroy(sh);
        bb_shell_selftest_shots(NULL, 0);
    }
    bb_services_bind(NULL);

    /* ---- DW-U durable results of the UIA invocations, read back from storage */
    {
        char *data = NULL, *hist, *brief, path[700];
        cJSON *h, *hb, *b, *refs, *bd;
        long long rev;
        int i, n, saw_archived = 0, last_open = 0, refs_https = 0, refs_http = 0;
        FILE *f;
        /* 1+2: the brief of the linked content item, written through the brief write */
        {
            char *l = bbf_entity_list_json(wa, &s1, "brief", 0, &e);
            bb_brief br;
            memset(&br, 0, sizeof br);
            brief = NULL;
            CHECK(l && bb_brief_find(l, content, &br) == 0 && br.present == 1 && br.live_count == 1 && br.rev == 1);
            if (br.data_json) brief = bbf_strdup(br.data_json);
            bb_brief_free(&br);
            bbf_free(l);
        }
        b = brief ? cJSON_Parse(brief) : NULL;
        bd = b;
        CHECK(b != NULL);
        CHECK(bd && cJSON_IsString(cJSON_GetObjectItem(bd, "hook")) && strstr(cJSON_GetObjectItem(bd, "hook")->valuestring, "no speech"));
        CHECK(bd && cJSON_IsString(cJSON_GetObjectItem(bd, "cta")) && strstr(cJSON_GetObjectItem(bd, "cta")->valuestring, "stressful"));
        CHECK(bd && cJSON_IsString(cJSON_GetObjectItem(bd, "audience")));
        CHECK(bd && cJSON_IsString(cJSON_GetObjectItem(bd, "topic")) && !strcmp(cJSON_GetObjectItem(bd, "topic")->valuestring, FA_TOPIC));
        refs = bd ? cJSON_GetObjectItem(bd, "references") : NULL;
        n = cJSON_IsArray(refs) ? cJSON_GetArraySize(refs) : 0;
        for (i = 0; i < n; i++) {
            const char *u = cJSON_GetStringValue(cJSON_GetObjectItem(cJSON_GetArrayItem(refs, i), "url"));
            if (u && !strncmp(u, "https://", 8)) refs_https++;
            if (u && !strncmp(u, "http://", 7)) refs_http++;
        }
        CHECK(refs_https == 2 && refs_http == 0);
        printf("DW-U brief: %s\n", brief ? brief : "(none)");
        cJSON_Delete(b);
        bbf_free(brief);
        /* 3+4: archive then reopen, two exact-base revisions on top of the setup head */
        rev = rs_head(wa, &s1, "research_session", sess, NULL, &data);
        CHECK(rev == sess_rev0 + 2);
        CHECK(data && strstr(data, "\"status\":\"open\""));
        bbf_free(data);
        hist = bbf_research_history_json(wa, &s1, "research_session", sess, NULL, BBF_RESEARCH_PAGE_MAX, &e);   /* one bounded page */
        hb = hist ? cJSON_Parse(hist) : NULL;
        CHECK(hb && cJSON_IsNull(cJSON_GetObjectItem(hb, "next_cursor")));
        h = cJSON_GetObjectItem(hb, "items");
        n = cJSON_IsArray(h) ? cJSON_GetArraySize(h) : 0;
        for (i = 0; i < n; i++) {
            cJSON *d = cJSON_GetObjectItem(cJSON_GetArrayItem(h, i), "data");
            const char *stt = cJSON_GetStringValue(cJSON_GetObjectItem(d, "status"));
            if (stt && !strcmp(stt, "archived")) saw_archived = (int)(i + 1);
            if (i == n - 1) last_open = stt && !strcmp(stt, "open");
        }
        CHECK(saw_archived == n - 1 && last_open);
        printf("DW-U session history: %d revisions, archived at %d, last open %d\n", n, saw_archived, last_open);
        cJSON_Delete(hb);
        bbf_free(hist);
        /* 5: the reference the user marked verified on DISC-03 */
        rev = rs_head(wa, &s1, "research_source", r_silence, NULL, &data);
        CHECK(rev == src_rev0 + 1);
        CHECK(data && strstr(data, "\"verification\":\"user_verified\"") && strstr(data, "\"basis\":\"user_provided\""));
        printf("DW-U reference: rev %lld %s\n", rev, data ? data : "");
        {   /* C-4: the fields read back go into the evidence file itself */
            int ver = data && strstr(data, "\"verification\":\"user_verified\"") != NULL;
            int bas = data && strstr(data, "\"basis\":\"user_provided\"") != NULL;
            src_verified = ver; src_basis_user = bas;
        }
        bbf_free(data);
        snprintf(path, sizeof path, "%s/dw_result.txt", BB_UI_WINDOW_EVIDENCE);
        f = fopen(path, "wb");
        if (f) {
            fprintf(f, "brief_refs_https=%d brief_refs_http=%d session_revisions=%d archived_at=%d last_open=%d source_rev=%lld"
                       " source_verification=%s source_basis=%s\n", refs_https, refs_http, n, saw_archived, last_open, rev,
                    src_verified ? "user_verified" : "other", src_basis_user ? "user_provided" : "other");
            fclose(f);
        }
    }
    bbf_store_close(wa);
    return CHECK_DONE("test_ui_discovery_window");
}
