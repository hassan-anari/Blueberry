/* PH03-W06-I01 — PLAN-03 Plan Builder on the REAL C storage (headless shell, no fixture service, no mocks). The page's
 * own paths are used: pointer clicks on the real controls ("Apply plan", "Save plan", "Approve plan", the created-id
 * link) and the bb_plan_t_* hooks that call exactly what those controls call. Other-writer changes are labelled storage
 * calls. Every "nothing written" claim is checked on storage directly. Output: PNG evidence in $BB_UI_EVIDENCE
 * (W06_*.png), EN/FA x Dark/Light at 1600x1000 and 1280x720.
 *  P01 the page opens on a never-linked workspace: system time zone (OD-PL-01), defaults, horizons week / 30 days /
 *      custom (validated: end < start, > 92 days), typed blocked dates (OD-PL-03) validated and skipped by the slots
 *  P02 preview diff vs the board: new / conflict (title already on the board, empty title) with reasons; counts match an
 *      independent count of publishing days minus blocked days
 *  P03 save the plan (plan entity, exact base) -> approve exactly that revision (OD-PL-02, unlinked)
 *  P04 ONE "Apply plan" (pointer click): every selected row created as planned (draft r1 + planned r2), the plan record
 *      gets the items, the approval is reused and becomes stale on the new revision; created ids listed; the link opens
 *      PLAN-04 on the exact UUID
 *  P05 re-preview: applied slots are Unchanged (never replaced); the duplicate-title conflict, when selected, adds a
 *      separate item and leaves the existing one untouched
 *  P06 stale preconditions: another writer changes an item the preview shows -> nothing written, preview re-read with
 *      the reason (stale_base); a stored item on a newly blocked date is a Conflict, kept
 *  P07 time zone unavailable -> nothing written (no guessed UTC)
 *  P08 linked workspace: unknown authority -> read only, apply refused by storage (permission_unknown), nothing written;
 *      verified editor -> applies; plan approval unavailable (OD-PL-04)
 *  P09 FA/EN x Dark/Light screenshots, 1600x1000 and 1280x720
 * PH03-W06-I02:
 *  P03 the approval panel is truthful: the approval covers the plan settings only; typed titles / selection are named
 *      as NOT approved
 *  P10 board_too_large (10 001 content heads, fixture rows cloned in SQL): the preview refuses as its own state, Apply is
 *      disabled and refused, nothing written; EN and FA text on the page
 *  P11 stale_base in FA: a record created after the preview -> the FA reason; nothing written
 *  P12 duplicate first Apply from one preview through the model (two sessions): one plan; a separate plan from a fresh
 *      preview commits (no one-plan-per-workspace rule); the page's snapshot digest equals storage's
 *  P13 S-W06-1 blocked_dates.kind: an unknown valid stored kind is shown and written back verbatim; a kind outside the
 *      schema refuses Save / Apply blocked_kind_unreadable (EN/FA), plan unchanged; new input offers only the six kinds
 * PH03-W06-I03 (QA02 AC-2/AC-3, emission gate of the PLAN-03 PlanData members, domain.v1 x-since 1.2.0):
 *  P08 now records a 1.2.0 server (what the composition root does on /capabilities) before the linked checks
 *  P14 a) old linked server (1.1.0) and unknown version: the page states the reason (EN/FA), Save and Apply disabled and
 *         refused plan_schema_unsupported, nothing written, nothing queued, the settings stay on the page
 *      b) new linked server (1.2.0): Save + Apply accepted, the members are written and the ops queued
 *      c) reconnect: the advertised version changes (1.2.0 -> 1.1.0 -> 1.3.0): refused, then accepted again
 *      d) local (never linked) workspace without any recorded version: Save + Apply persist, nothing queued
 *      e) later linking: a plan built locally, then linked to an old / unknown-version server -> the link is refused
 *         plan_schema_unsupported, the workspace stays local, nothing queued, plan unchanged; to a 1.2.0 server -> linked
 *         and the plan queued; the EN/FA account text for the refused link exists
 *      f) AC-3: a stored kind with '.' (reader token) is kept verbatim
 *  P15 QA02 O-2: EXACTLY 10 000 heads through bb_plan_apply with the full 10 000-head diagnostic inventory (a change of
 *      head 10 000 after the preview is named by the per-row diagnostic, nothing written), then the page's Apply at the
 *      bound commits; afterwards the brand is past the bound for good (deleting does not lower the count) */
#include "bb_ui_testkit.h"
#include "bb_content.h"
#include "bb_plan.h"
#include "bb_calendar.h"
#include "bb_shell_plan.h"
#include "bb_services.h"
#include "bbf_check.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_content_policy.h"
#include "bbf/bbf_content_batch.h"
#include "bbf/bbf_storage_ext.h"
#include <cJSON.h>
/* Native 1.6.0 (forward integration, BB-SYNC-I01): N-12 set_authority is storage-private; the composition root's writer */
int bb_store_set_authority(bbf_store *s, const char *role, int live, const char *account_id, int64_t as_of_ms, bbf_error *err);
#include "../../src/storage/bb_stg_emit.h"   /* BB-SYNC-I01: capability evidence through storage's own entry point */
/* BB-SYNC-I01 (A-D3): the page's gate is driven by capability evidence recorded the way the composition root records a
 * real GET /capabilities answer (bound to the origin and this account/tenant), never by writing a setting. The real
 * connection paths themselves are exercised against real servers in tests/e2e/test_e2e_sync_emit.c. */
static int cap_rec(bbf_store *ws, const char *ver, bbf_error *e) {
    return bb_sync_capability_record(ws, "https://plan03.blueberry.test", ver, "1e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b",
                                     "2f3a4b5c-6d7e-4f2a-8b3c-4d5e6f7a8b9c", e);
}
#include <sqlite3.h>
#include <stdio.h>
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
#define ACC "1e2f3a4b-5c6d-4e1f-9a2b-3c4d5e6f7a8b"
#define TEN "2f3a4b5c-6d7e-4f2a-8b3c-4d5e6f7a8b9c"
#define DEV "0d1e2f3a-4b5c-4d0e-8f1a-2b3c4d5e6f7a"

static int snap(bb_shell *sh, const char *name) {
    char path[512];
    snprintf(path, sizeof path, "%s/W06_%s.png", BB_UI_EVIDENCE, name);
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
static unsigned state_of(bb_shell *sh, const char *name) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
    int i = tk_find(sh, name, NULL);
    return i >= 0 ? t->nodes[i].state : 0xFFFFFFFFu;
}
static void set_look(bb_ui_state *st, int fa, int light) {
    bb_theme_cancel(&st->theme);
    bb_theme_set_mode(&st->theme, light ? BBF_THEME_LIGHT : BBF_THEME_DARK);
    bb_ui_state_apply_theme(st, NULL);
    bb_ui_state_set_locale(st, fa ? BBF_LOCALE_FA : BBF_LOCALE_EN);
}
static void bump(bbf_ui_context *ctx) { ctx->generation++; }

/* storage facts, read directly */
static int count_kind(bbf_store *s, const bbf_scope *sc, const char *kind) {
    bbf_error e;
    char *j = bbf_entity_list_json(s, sc, kind, 0, &e);
    cJSON *a = j ? cJSON_Parse(j) : NULL;
    int n = a ? cJSON_GetArraySize(a) : -1;
    cJSON_Delete(a);
    bbf_free(j);
    return n;
}
static long long head(bbf_store *s, const bbf_scope *sc, const char *kind, const char *id, char sha[65], char *stage, char *title) {
    bbf_error e;
    char *j = bbf_entity_get_json(s, sc, kind, id, &e);
    cJSON *o = j ? cJSON_Parse(j) : NULL, *d = o ? cJSON_GetObjectItem(o, "data") : NULL;
    long long rev = -1;
    if (o) {
        cJSON *r = cJSON_GetObjectItem(o, "rev"), *h = cJSON_GetObjectItem(o, "sha256"), *st = cJSON_GetObjectItem(d, "stage"), *t = cJSON_GetObjectItem(d, "title");
        rev = cJSON_IsNumber(r) ? (long long)r->valuedouble : -1;
        if (sha) bbf_strlcpy(sha, cJSON_IsString(h) ? h->valuestring : "", 65);
        if (stage) bbf_strlcpy(stage, cJSON_IsString(st) ? st->valuestring : "", 32);
        if (title) bbf_strlcpy(title, cJSON_IsString(t) ? t->valuestring : "", 200);
    }
    cJSON_Delete(o);
    bbf_free(j);
    return rev;
}
/* the only plan of the scope: id, rev and its items count */
static long long the_plan(bbf_store *s, const bbf_scope *sc, char id[37], int *nitems, char *zone) {
    bbf_error e;
    char *j = bbf_entity_list_json(s, sc, "plan", 0, &e);
    cJSON *a = j ? cJSON_Parse(j) : NULL, *p = cJSON_GetArrayItem(a, 0);
    long long rev = -1;
    id[0] = 0;
    if (nitems) *nitems = -1;
    if (p) {
        cJSON *d = cJSON_GetObjectItem(p, "data");
        bbf_strlcpy(id, cJSON_GetObjectItem(p, "id")->valuestring, 37);
        rev = (long long)cJSON_GetObjectItem(p, "rev")->valuedouble;
        if (nitems) *nitems = cJSON_GetArraySize(cJSON_GetObjectItem(d, "items"));
        if (zone) bbf_strlcpy(zone, cJSON_GetObjectItem(cJSON_GetObjectItem(d, "horizon"), "time_zone")->valuestring, 72);
    }
    cJSON_Delete(a);
    bbf_free(j);
    return rev;
}
static int create_item(bbf_store *s, const bbf_scope *sc, const char *title, char id[37]) {   /* labelled other writer */
    bbf_error e;
    bbf_rev_ref r;
    char op[37], d[400];
    snprintf(d, sizeof d, "{\"title\":\"%s\",\"stage\":\"draft\",\"format\":\"carousel\"}", title);
    BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
    return bbf_entity_create(s, sc, "content_item", NULL, d, id, &r, op, &e);
}
static int other_title(bbf_store *s, const bbf_scope *sc, const char *id, const char *title) {   /* labelled other writer */
    char sha[65], stage[32], data[600], op[37];
    bbf_rev_ref ref;
    bbf_error e;
    long long rev = head(s, sc, "content_item", id, sha, stage, NULL);
    snprintf(data, sizeof data, "{\"title\":\"%s\",\"stage\":\"%s\",\"format\":\"reel\"}", title, stage);
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    return bbf_entity_update(s, sc, "content_item", id, rev, sha, data, &ref, op, &e);
}
/* independent count: publishing days (mask, bit 0 = Monday) in [a, b] not inside any blocked range */
static int expect_slots(int a, int b, unsigned mask, const int *bs, const int *be, int nb, int *skipped) {
    int d, n = 0, k;
    *skipped = 0;
    for (d = a; d <= b; d++) {
        int blocked = 0;
        if (!(mask & (1u << bb_weekday(d)))) continue;
        for (k = 0; k < nb; k++) if (d >= bs[k] && d <= be[k]) blocked = 1;
        if (blocked) (*skipped)++; else n++;
    }
    return n;
}
static int day(const char *s) { int d = 0; bb_cal_date_parse(s, &d); return d; }
/* the composition root's read-only workspace operations, so the shell shows the open workspace and brand by name */
#include "bbf/bbf_ui.h"
typedef struct ws_user { const bbf_store_config *cfg; bbf_store *ws; } ws_user;
static char *ws_list(void *user, bbf_error *err) { return bbf_store_list_workspaces_json(((ws_user *)user)->cfg, err); }
static char *ws_brands(void *user, bbf_error *err) { return bbf_brand_list_json(((ws_user *)user)->ws, err); }
static void ws_ops(bbf_ui_context *ctx, const bbf_store_config *cfg, bbf_store *ws) {
    static bbf_ui_workspace_ops o;
    static ws_user u;
    memset(&o, 0, sizeof o);
    BBF_STRUCT_INIT_HEADER(o, bbf_ui_workspace_ops, 1);
    u.cfg = cfg;
    u.ws = ws;
    o.user = &u;
    o.list_json = ws_list;
    o.brands_json = ws_brands;
    ctx->workspace_ops = &o;
}

/* fixture fill (labelled): the template content item's revision + head rows cloned n times under new ids, through a
 * second raw SQLite connection to the workspace database (10 000 API creates take minutes on slow CI disks) */
static int clone_items(bbf_store *st, const char *tmpl, int n) {
    static const char *const tabs[2] = { "entity_revision", "entity_head" };
    sqlite3 *db = NULL;
    int t, rc = sqlite3_open_v2(bbf_store_db_path(st), &db, SQLITE_OPEN_READWRITE, NULL);
    if (rc == SQLITE_OK) sqlite3_busy_timeout(db, 10000);
    for (t = 0; t < 2 && rc == SQLITE_OK; t++) {
        char q[8192], cols[2000], sel[2400], buf[2000], *tok;
        sqlite3_stmt *x = NULL;
        snprintf(q, sizeof q, "SELECT group_concat(name, ',') FROM pragma_table_info('%s')", tabs[t]);
        cols[0] = 0;
        if (sqlite3_prepare_v2(db, q, -1, &x, NULL) == SQLITE_OK && sqlite3_step(x) == SQLITE_ROW)
            snprintf(cols, sizeof cols, "%s", (const char *)sqlite3_column_text(x, 0));
        sqlite3_finalize(x);
        if (!cols[0]) { rc = SQLITE_ERROR; break; }
        snprintf(buf, sizeof buf, "%s", cols);
        sel[0] = 0;
        for (tok = strtok(buf, ","); tok; tok = strtok(NULL, ",")) {
            if (sel[0]) strncat(sel, ",", sizeof sel - strlen(sel) - 1);
            strncat(sel, strcmp(tok, "id") ? tok : "printf('%08x-0000-4000-8000-%012x', c.i, c.i)", sizeof sel - strlen(sel) - 1);
        }
        snprintf(q, sizeof q, "WITH RECURSIVE c(i) AS (SELECT 1 UNION ALL SELECT i + 1 FROM c WHERE i < %d)"
                              " INSERT INTO %s(%s) SELECT %s FROM %s, c WHERE kind='content_item' AND id='%s'", n, tabs[t], cols, sel, tabs[t], tmpl);
        rc = sqlite3_exec(db, q, NULL, NULL, NULL);
        if (rc != SQLITE_OK) printf("  clone %s: %s\n", tabs[t], sqlite3_errmsg(db));
    }
    sqlite3_close(db);
    return rc;
}
static int plan_with_kinds(bbf_store *s, const bbf_scope *sc, const char *kinds_json, char id[37]) {   /* labelled other writer */
    bbf_error e;
    bbf_rev_ref r;
    char op[37], d[1200];
    snprintf(d, sizeof d, "{\"title\":\"Plan with kinds\",\"status\":\"draft\",\"horizon\":{\"start_date\":\"2026-12-09\",\"end_date\":\"2026-12-15\","
                          "\"time_zone\":\"Asia/Tehran\"},\"horizon_kind\":\"week\",\"publishing_days\":[\"mon\",\"wed\"],\"item_format\":\"reel\",\"items\":[],"
                          "\"blocked_dates\":%s}", kinds_json);
    BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
    return bbf_entity_create(s, sc, "plan", NULL, d, id, &r, op, &e);
}
static int stg_has(const char *h, const char *n) { return h && n && strstr(h, n) != NULL; }
/* I03: queued sync operations of the workspace (all scopes), read directly; kind NULL = every entity kind */
static long long ops_count(bbf_store *st, const char *kind) {
    sqlite3 *db = NULL;
    sqlite3_stmt *x = NULL;
    long long n = -1;
    if (sqlite3_open_v2(bbf_store_db_path(st), &db, SQLITE_OPEN_READONLY, NULL) == SQLITE_OK &&
        sqlite3_prepare_v2(db, "SELECT count(*) FROM pending_operation WHERE ?1 IS NULL OR entity = ?1", -1, &x, NULL) == SQLITE_OK) {
        if (kind) sqlite3_bind_text(x, 1, kind, -1, SQLITE_STATIC);
        if (sqlite3_step(x) == SQLITE_ROW) n = sqlite3_column_int64(x, 0);
    }
    sqlite3_finalize(x);
    sqlite3_close(db);
    return n;
}
static char *link_state_of(bbf_store *st) {   /* owned (malloc) copy of sync_state.link_state */
    bbf_error e;
    char *j = bbf_sync_state_json(st, &e), *out = NULL;
    cJSON *o = j ? cJSON_Parse(j) : NULL, *l = o ? cJSON_GetObjectItem(o, "link_state") : NULL;
    if (cJSON_IsString(l)) { out = (char *)malloc(strlen(l->valuestring) + 1); if (out) strcpy(out, l->valuestring); }
    cJSON_Delete(o);
    bbf_free(j);
    return out;
}
static int has_member(const char *data, const char *m) { return data && m && strstr(data, m) != NULL; }
static const char *p12_title(int slot, void *u) { (void)slot; (void)u; return "Planned post"; }
static int plan_set_kinds(bbf_store *s, const bbf_scope *sc, const char *id, const char *kinds_json) {   /* labelled other writer */
    bbf_error e;
    bbf_rev_ref r;
    char op[37], d[1200], sha[65];
    long long rev = head(s, sc, "plan", id, sha, NULL, NULL);
    snprintf(d, sizeof d, "{\"title\":\"Plan with kinds\",\"status\":\"draft\",\"horizon\":{\"start_date\":\"2026-12-09\",\"end_date\":\"2026-12-15\","
                          "\"time_zone\":\"Asia/Tehran\"},\"horizon_kind\":\"week\",\"publishing_days\":[\"mon\",\"wed\"],\"item_format\":\"reel\",\"items\":[],"
                          "\"blocked_dates\":%s}", kinds_json);
    BBF_STRUCT_INIT_HEADER(r, bbf_rev_ref, 1);
    return bbf_entity_update(s, sc, "plan", id, rev, sha, d, &r, op, &e);
}
static char *plan_data_of(bbf_store *s, const bbf_scope *sc, const char *id) {   /* owned printed data */
    bbf_error e;
    char *j = bbf_entity_get_json(s, sc, "plan", id, &e), *out = NULL;
    cJSON *o = j ? cJSON_Parse(j) : NULL;
    if (o) out = cJSON_PrintUnformatted(cJSON_GetObjectItem(o, "data"));
    cJSON_Delete(o);
    bbf_free(j);
    return out;
}

int main(void) {
    bbf_error e;
    bb_ui_state st;
    bb_shell *sh;
    bbf_ui_services svc;
    bbf_ui_context ctx;
    bbf_paths p;
    bbf_store_config sc;
    bbf_store *wa, *wl;
    bbf_scope s1, sl;
    char root[600], wsa[37], wsl[37], a1[37], l1[37], tea[37], gear[37], plan[37], zone[72], why[32], id0[37], sha[65], stage[32], title[200];
    int nn, nu, nc, ns, nsk, n_items, n_plan_items, fa, light, k, i;
    const unsigned MASK = (1u << 0) | (1u << 2) | (1u << 3) | (1u << 5);   /* Mon Wed Thu Sat */
    long long prev;

    setvbuf(stdout, NULL, _IONBF, 0);
    MKDIR(BB_UI_EVIDENCE);
    bbf_platform_init(NULL);
    snprintf(root, sizeof root, "%s/ui-plan-w06-%lld", BB_TEST_WORK_DIR, (long long)bbf_unix_ms());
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
    if (!sh) return CHECK_DONE("test_ui_plan_w06");
    cui_a11y_enable(tk_ui(sh), true);
    bb_services_bind(&ctx);

    /* ---- OD-PL-01: the system zone, never a guess */
    {
        int rc = bb_plan_system_zone(zone, why);
        printf("EVIDENCE W06-TZ system zone rc=%s zone=%s why=%s\n", bbf_status_name(rc), zone, why);
        CHECK(rc == BBF_OK ? bb_plan_zone_valid(zone) : (zone[0] == 0 && why[0] != 0));
        CHECK(bb_plan_zone_valid("Asia/Tehran") && bb_plan_zone_valid("UTC") && bb_plan_zone_valid("America/Argentina/Buenos_Aires"));
        CHECK(!bb_plan_zone_valid("EST5EDT") && !bb_plan_zone_valid("Etc/Unknown") && !bb_plan_zone_valid("") && !bb_plan_zone_valid("asia/tehran") &&
              !bb_plan_zone_valid("Asia/") && !bb_plan_zone_valid("+03:30"));
        if (rc != BBF_OK) bb_plan_set_zone_override("Asia/Tehran");   /* labelled: a host without a resolvable zone */
    }

    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Kooch Travel Studio", wsa, &e), BBF_OK);
    wa = bbf_store_open(&sc, wsa, &e);
    CHECK(wa != NULL);
    if (!wa) return CHECK_DONE("test_ui_plan_w06");
    CHECK_EQ_INT(bbf_brand_create(wa, "Kooch Travel", "fa", a1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wa, a1, &s1, &e), BBF_OK);
    ctx.workspace = wa;
    ctx.scope = s1;
    ws_ops(&ctx, &sc, wa);
    bump(&ctx);
    /* the board already holds two items (labelled other writer) */
    CHECK_EQ_INT(create_item(wa, &s1, "Saffron tea ritual", tea), BBF_OK);
    CHECK_EQ_INT(create_item(wa, &s1, "Gear check in 60 seconds", gear), BBF_OK);
    bb_plan_t_reset();
    go(sh, &st, "home");
    go(sh, &st, "work/plan");

    /* ---- P01 page, defaults, horizons, blocked dates */
    CHECK(tree_has(sh, bb_t(sh, "pb.proposed")) && tree_has(sh, bb_t(sh, "pb.apply")));
    CHECK(bb_plan_t_writable());
    CHECK(!(state_of(sh, bb_t(sh, "pb.apply")) & CUI_A11Y_DISABLED));   /* defaults: 30 days from today, Mon/Wed/Thu/Sat */
    CHECK(state_of(sh, bb_t(sh, "pb.approve")) & CUI_A11Y_DISABLED);   /* nothing saved yet */
    bb_plan_t_horizon(BB_HZ_WEEK, "2026-12-09", NULL);
    tk_frames(sh, 2);
    bb_plan_t_counts(&nn, &nu, &nc, &ns, &nsk);
    CHECK(nn == 4 && nu == 0 && nc == 0 && ns == 4);                    /* Wed 9, Thu 10, Sat 12, Mon 14 */
    bb_plan_t_horizon(BB_HZ_CUSTOM, "2026-12-09", "2026-12-01");
    tk_frames(sh, 2);
    CHECK(tree_has(sh, bb_t(sh, "pb.pv.range")));
    CHECK(state_of(sh, bb_t(sh, "pb.apply")) & CUI_A11Y_DISABLED);
    CHECK(bb_plan_t_apply(sh) == BBF_E_ARG && count_kind(wa, &s1, "content_item") == 2);
    bb_plan_t_horizon(BB_HZ_CUSTOM, "2026-12-09", "2027-03-20");          /* 102 days */
    tk_frames(sh, 2);
    CHECK(tree_has(sh, bb_t(sh, "pb.pv.too_long")));
    CHECK(bb_plan_t_apply(sh) == BBF_E_ARG && count_kind(wa, &s1, "content_item") == 2);
    bb_plan_t_horizon(BB_HZ_30, "2026-12-09", NULL);                       /* 9 Dec 2026 - 7 Jan 2027 */
    bb_plan_t_days(MASK);
    CHECK_EQ_INT(bb_plan_t_add_blocked(sh, "2026-12-28", "2026-12-30", BB_BLK_CREW, "Reza"), BB_PV_OK);
    CHECK_EQ_INT(bb_plan_t_add_blocked(sh, "2026-12-21", NULL, BB_BLK_HOLIDAY, "\xD8\xB4\xD8\xA8 \xDB\x8C\xD9\x84\xD8\xAF\xD8\xA7"), BB_PV_OK);
    CHECK_EQ_INT(bb_plan_t_add_blocked(sh, "2026-12-30", "2026-12-28", BB_BLK_OTHER, NULL), BB_PV_RANGE);
    CHECK_EQ_INT(bb_plan_t_add_blocked(sh, "2026-12-31", NULL, BB_BLK_COUNT, NULL), BB_PV_KIND);
    CHECK_EQ_INT(bb_plan_t_add_blocked(sh, "not a date", NULL, BB_BLK_OTHER, NULL), BB_PV_RANGE);
    CHECK_EQ_INT(bb_plan_t_add_blocked(sh, "\xDB\xB2\xDB\xB0\xDB\xB2\xDB\xB7-01-01", NULL, BB_BLK_DAY_OFF, NULL), BB_PV_OK);   /* Persian digits */
    CHECK_EQ_INT(bb_plan_t_remove_blocked(2), BBF_OK);                     /* the 2027-01-01 day off again */
    {
        char longnote[1000];
        memset(longnote, 'x', 300);
        longnote[300] = 0;
        CHECK_EQ_INT(bb_plan_t_add_blocked(sh, "2027-01-02", NULL, BB_BLK_OTHER, longnote), BB_PV_NOTE);
    }
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "pb.blk.crew_unavailable")) && tree_has(sh, "Reza"));
    printf("W06-P01 done\n");

    /* ---- P02 preview diff */
    {
        int bs[2], be[2], want, wsk;
        bs[0] = day("2026-12-28"); be[0] = day("2026-12-30"); bs[1] = be[1] = day("2026-12-21");
        want = expect_slots(day("2026-12-09"), day("2027-01-07"), MASK, bs, be, 2, &wsk);
        CHECK_EQ_INT(bb_plan_t_set_title("2026-12-12", "Saffron tea ritual"), BBF_OK);     /* a title already on the board */
        CHECK_EQ_INT(bb_plan_t_set_title("2026-12-14", ""), BBF_OK);                       /* emptied */
        CHECK_EQ_INT(bb_plan_t_set_title("2026-12-10", "Forest Walk"), BBF_OK);
        CHECK_EQ_INT(bb_plan_t_set_title("2026-12-17", "\xDB\x8C\xD9\x84\xD8\xAF\xD8\xA7: \xD9\x85\xDB\x8C\xD8\xB2 \xDA\x86\xD8\xA7\xDB\x8C"), BBF_OK);
        tk_frames(sh, 3);
        bb_plan_t_counts(&nn, &nu, &nc, &ns, &nsk);
        printf("EVIDENCE W06-P02 preview new=%d unchanged=%d conflicts=%d selected=%d skipped=%d (independent: slots=%d skipped=%d)\n", nn, nu, nc, ns,
               nsk, want, wsk);
        CHECK(nn + nc == want && nu == 0 && nc == 2 && ns == want - 2 && nsk == wsk && wsk == 3);   /* Mon 21, Mon 28, Wed 30 */
        {
            int kind, reason;
            CHECK(bb_plan_t_row("2026-12-12", &kind, &reason) == 0 && kind == BB_ROW_CONFLICT && reason == BB_RC_TITLE_DUP);
            CHECK(bb_plan_t_row("2026-12-14", &kind, &reason) == 0 && kind == BB_ROW_CONFLICT && reason == BB_RC_TITLE_INVALID);
            CHECK(bb_plan_t_row("2026-12-10", &kind, &reason) == 0 && kind == BB_ROW_NEW);
            CHECK(bb_plan_t_row("2026-12-21", &kind, &reason) != 0);   /* blocked (holiday): no slot */
            CHECK(bb_plan_t_row("2026-12-28", &kind, &reason) != 0);   /* blocked (crew): no slot */
        }
        CHECK(tree_has(sh, bb_t(sh, "pb.badge.conflict")) && tree_has(sh, "Forest Walk"));
        n_items = want - 2;
    }
    snap(sh, "PLAN-03_preview_en-dark_1600x1000");
    printf("W06-P02 done\n");

    /* ---- P03 save + exact local approval */
    CHECK(tk_click(sh, bb_t(sh, "pb.save")));
    tk_frames(sh, 3);
    prev = the_plan(wa, &s1, plan, &n_plan_items, zone);
    CHECK(prev == 1 && n_plan_items == 0 && bb_plan_zone_valid(zone));
    printf("EVIDENCE W06-P03 plan saved %s rev %lld zone %s\n", plan, prev, zone);
    CHECK(!bb_plan_t_dirty());
    CHECK(!(state_of(sh, bb_t(sh, "pb.approve")) & CUI_A11Y_DISABLED));
    CHECK(tk_click(sh, bb_t(sh, "pb.approve")));
    tk_frames(sh, 3);
    CHECK(bb_plan_t_approval_effective());
    CHECK(tree_has(sh, bb_t(sh, "pb.apply_reuses")));
    /* I02: the approval covers the plan settings only; the typed titles of P02 are named as not approved */
    CHECK(tree_has(sh, bb_t(sh, "pb.appr.scope")));
    CHECK(bb_plan_t_payload_edited());
    CHECK(tree_has(sh, bb_t(sh, "pb.apply_edits_unapproved")));
    printf("EVIDENCE W06-P03 approval scope: \"%s\" / \"%s\"\n", bb_t(sh, "pb.appr.scope"), bb_t(sh, "pb.apply_edits_unapproved"));
    CHECK(count_kind(wa, &s1, "approval") == 1);
    printf("W06-P03 done\n");

    /* ---- P04 ONE Apply plan (pointer) */
    {
        int before = count_kind(wa, &s1, "content_item");
        CHECK(tk_click(sh, bb_t(sh, "pb.apply")));
        tk_frames(sh, 4);
        printf("EVIDENCE W06-P04 %s\n", bb_plan_t_message());
        CHECK_EQ_INT(count_kind(wa, &s1, "content_item"), before + n_items);
        CHECK(the_plan(wa, &s1, plan, &n_plan_items, NULL) == 2 && n_plan_items == n_items);
        for (i = 0; i < n_items; i++) {
            CHECK_EQ_INT(bb_plan_t_created(i, id0), BBF_OK);
            CHECK(bb_uuid_valid(id0));
            CHECK(head(wa, &s1, "content_item", id0, NULL, stage, NULL) == 2 && !strcmp(stage, "planned"));
        }
        CHECK(bb_plan_t_created(n_items, id0) != BBF_OK);
        CHECK(!bb_plan_t_approval_effective());   /* the applied plan revision is new: the r1 approval is stale, kept */
        CHECK(tree_has(sh, bb_t(sh, "pb.created")) && tree_has(sh, "Forest Walk"));
        snap(sh, "PLAN-03_applied_en-dark_1600x1000");
        /* the created-id link opens PLAN-04 on the exact UUID */
        CHECK_EQ_INT(bb_plan_t_created(0, id0), BBF_OK);
        CHECK(tree_has(sh, id0));
        {
            char nm[300], t0[200];
            head(wa, &s1, "content_item", id0, NULL, NULL, t0);
            snprintf(nm, sizeof nm, "%s", bb_t(sh, "pb.open_item"));
            {   /* "Open %s" with the title */
                char *ps = strstr(nm, "%s");
                char full[800];   /* nm (300) + title (200) + rest: no truncation (gcc -Wformat-truncation) */
                if (ps) { *ps = 0; snprintf(full, sizeof full, "%s%s%s", nm, t0, ps + 2); } else snprintf(full, sizeof full, "%s", nm);
                CHECK(tk_click(sh, full));
            }
            tk_frames(sh, 6);
            {
                const bb_location *loc = bb_router_current(&st.router);
                CHECK(!strcmp(bb_router_id(loc->index), "PLAN-04") && loc->nparams == 1 && !strcmp(loc->val[0], id0));
                CHECK(tree_has(sh, t0));
            }
        }
        go(sh, &st, "work/plan");
    }
    printf("W06-P04 done\n");

    /* ---- P05 re-preview: unchanged, never replaced; the duplicate added only by explicit selection */
    tk_frames(sh, 3);
    bb_plan_t_counts(&nn, &nu, &nc, &ns, &nsk);
    printf("EVIDENCE W06-P05 re-preview new=%d unchanged=%d conflicts=%d selected=%d\n", nn, nu, nc, ns);
    CHECK(nu == n_items && ns == 0);
    CHECK(state_of(sh, bb_t(sh, "pb.apply")) & CUI_A11Y_DISABLED);
    {
        long long tea_rev = head(wa, &s1, "content_item", tea, sha, NULL, NULL);
        int kind, reason, before = count_kind(wa, &s1, "content_item");
        CHECK(bb_plan_t_row("2026-12-12", &kind, &reason) == 0 && kind == BB_ROW_CONFLICT && reason == BB_RC_TITLE_DUP);
        CHECK_EQ_INT(bb_plan_t_select("2026-12-12", 1), BBF_OK);
        CHECK_EQ_INT(bb_plan_t_apply(sh), BBF_OK);
        CHECK_EQ_INT(count_kind(wa, &s1, "content_item"), before + 1);
        CHECK(head(wa, &s1, "content_item", tea, NULL, NULL, NULL) == tea_rev);   /* the existing item is untouched */
    }
    printf("W06-P05 done\n");

    /* ---- P06 stale preconditions + a stored item on a newly blocked date */
    {
        int before = count_kind(wa, &s1, "content_item"), kind, reason, pi_before;
        long long prev_rev = the_plan(wa, &s1, plan, &pi_before, NULL);
        CHECK_EQ_INT(bb_plan_t_created(0, id0), BBF_OK);   /* "Forest Walk" slot of the dup run? the first created id of the last run */
        bb_plan_t_horizon(BB_HZ_CUSTOM, "2026-12-09", "2027-01-20");      /* extend: new slots after 7 Jan */
        CHECK_EQ_INT(bb_plan_t_add_blocked(sh, "2026-12-10", NULL, BB_BLK_EQUIPMENT, "drone"), BB_PV_OK);
        tk_frames(sh, 3);
        CHECK(bb_plan_t_row("2026-12-10", &kind, &reason) == 0 && kind == BB_ROW_CONFLICT && reason == BB_RC_BLOCKED);
        bb_plan_t_counts(&nn, &nu, &nc, &ns, &nsk);
        CHECK(ns > 0);
        {   /* another writer changes an item the preview shows (no frame: the page still shows the old head) */
            char fw[37];
            int found = 0;
            char *j = bbf_entity_list_json(wa, &s1, "content_item", 0, &e);
            cJSON *a = cJSON_Parse(j), *it;
            cJSON_ArrayForEach(it, a) {
                const char *t = cJSON_GetObjectItem(cJSON_GetObjectItem(it, "data"), "title")->valuestring;
                if (!strcmp(t, "Forest Walk")) { bbf_strlcpy(fw, cJSON_GetObjectItem(it, "id")->valuestring, sizeof fw); found = 1; }
            }
            cJSON_Delete(a);
            bbf_free(j);
            CHECK(found);
            if (found) CHECK_EQ_INT(other_title(wa, &s1, fw, "Forest Walk (v2)"), BBF_OK);
            before = count_kind(wa, &s1, "content_item");
            CHECK(bb_plan_t_apply(sh) == BBF_E_CONFLICT);
            CHECK(!strcmp(bb_plan_t_refusal(), "stale_base"));
            CHECK_EQ_INT(count_kind(wa, &s1, "content_item"), before);              /* nothing written */
            CHECK(the_plan(wa, &s1, plan, &n_plan_items, NULL) == prev_rev && n_plan_items == pi_before);
            printf("EVIDENCE W06-P06 stale refused: %s\n", bb_plan_t_message());
            tk_frames(sh, 3);
            CHECK(tree_has(sh, "Forest Walk (v2)"));                               /* the preview was re-read */
            CHECK(tree_has(sh, bb_t(sh, "pb.why.stale_base")));
            snap(sh, "PLAN-03_stale-refused_en-dark_1600x1000");
            CHECK_EQ_INT(bb_plan_t_apply(sh), BBF_OK);                             /* recovery: on the live state */
            CHECK(count_kind(wa, &s1, "content_item") > before);
            CHECK(head(wa, &s1, "content_item", fw, NULL, NULL, title) > 0 && !strcmp(title, "Forest Walk (v2)"));   /* kept, not replaced */
        }
    }
    printf("W06-P06 done\n");

    /* ---- P07 time zone unavailable: nothing written */
    {
        int before = count_kind(wa, &s1, "content_item"), pi;
        long long pr = the_plan(wa, &s1, plan, &pi, NULL);
        bb_plan_t_horizon(BB_HZ_CUSTOM, "2026-12-09", "2027-01-31");
        bb_plan_set_zone_override("EST5EDT");   /* labelled: a zone that is not a validated IANA id */
        go(sh, &st, "home");
        go(sh, &st, "work/plan");
        CHECK(tree_has(sh, bb_t(sh, "pb.zone_unavailable")));
        CHECK(state_of(sh, bb_t(sh, "pb.apply")) & CUI_A11Y_DISABLED);
        CHECK(bb_plan_t_apply(sh) == BBF_E_UNAVAILABLE && !strcmp(bb_plan_t_refusal(), "time_zone_unavailable"));
        CHECK(count_kind(wa, &s1, "content_item") == before && the_plan(wa, &s1, plan, &pi, NULL) == pr);
        bb_plan_set_zone_override(NULL);
        {
            int rc = bb_plan_system_zone(zone, why);
            if (rc != BBF_OK) bb_plan_set_zone_override("Asia/Tehran");
        }
    }
    printf("W06-P07 done\n");

    /* ---- P09 looks: FA/EN x Dark/Light, 1600x1000 and 1280x720 (populated, real storage) */
    go(sh, &st, "home");
    go(sh, &st, "work/plan");
    for (fa = 0; fa < 2; fa++)
        for (light = 0; light < 2; light++) {
            char n[96];
            set_look(&st, fa, light);
            tk_frames(sh, 4);
            snprintf(n, sizeof n, "PLAN-03_populated_%s-%s_1600x1000", fa ? "fa" : "en", light ? "light" : "dark");
            CHECK_EQ_INT(snap(sh, n), BBF_OK);
            if (fa) CHECK(tree_has(sh, bb_t(sh, "pb.apply")) && bb_text_has_rtl(bb_t(sh, "pb.apply")));
        }
    bb_shell_resize(sh, 1280, 720, 1.0f);
    for (k = 0; k < 2; k++) {
        char n[96];
        set_look(&st, k, k);
        tk_frames(sh, 4);
        snprintf(n, sizeof n, "PLAN-03_populated_%s-%s_1280x720", k ? "fa" : "en", k ? "light" : "dark");
        CHECK_EQ_INT(snap(sh, n), BBF_OK);
        if (!tree_has(sh, bb_t(sh, "pb.apply"))) {
            const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(sh));
            int q;
            for (q = 0; t && q < t->count; q++)
                if (t->nodes[q].name && t->nodes[q].role == CUI_A11Y_BUTTON) printf("DBG node %s w=%.0f\n", t->nodes[q].name, t->nodes[q].rect.w);
            printf("DBG count=%d\n", t ? t->count : -1);
        }
        CHECK(tree_has(sh, bb_t(sh, "pb.apply")));
    }
    bb_shell_resize(sh, 1600, 1000, 1.0f);
    set_look(&st, 0, 0);
    tk_frames(sh, 3);
    printf("W06-P09 done\n");

    /* ---- P11 stale_base in FA: a record created after the preview (no frame: the page still shows the old snapshot) */
    {
        char x[37];
        int before, pi;
        long long pr;
        go(sh, &st, "home");
        go(sh, &st, "work/plan");
        set_look(&st, 1, 0);
        bb_plan_t_horizon(BB_HZ_CUSTOM, "2026-12-09", "2027-02-20");
        tk_frames(sh, 3);
        bb_plan_t_counts(&nn, &nu, &nc, &ns, &nsk);
        CHECK(ns > 0);
        CHECK_EQ_INT(create_item(wa, &s1, "Created after the preview", x), BBF_OK);
        before = count_kind(wa, &s1, "content_item");
        pr = the_plan(wa, &s1, plan, &pi, NULL);
        CHECK(bb_plan_t_apply(sh) == BBF_E_CONFLICT && !strcmp(bb_plan_t_refusal(), "stale_base"));
        CHECK(count_kind(wa, &s1, "content_item") == before && the_plan(wa, &s1, plan, &pi, NULL) == pr);
        tk_frames(sh, 3);
        CHECK(bb_text_has_rtl(bb_t(sh, "pb.why.stale_base")) && tree_has(sh, bb_t(sh, "pb.why.stale_base")));
        printf("EVIDENCE W06-P11 FA stale_base: %s\n", bb_plan_t_message());
        snap(sh, "PLAN-03_stale-refused_fa-dark_1600x1000");
        set_look(&st, 0, 0);
        tk_frames(sh, 2);
    }
    printf("W06-P11 done\n");

    /* ---- P10 board_too_large: 10 001 content heads */
    {
        char wsb[37], bb1[37], t0[37];
        bbf_store *wb;
        bbf_scope sb;
        CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Big Board", wsb, &e), BBF_OK);
        wb = bbf_store_open(&sc, wsb, &e);
        CHECK(wb != NULL);
        if (wb) {
            CHECK_EQ_INT(bbf_brand_create(wb, "Big Brand", "en", bb1, &e), BBF_OK);
            CHECK_EQ_INT(bbf_scope_for(wb, bb1, &sb, &e), BBF_OK);
            CHECK_EQ_INT(create_item(wb, &sb, "Board item", t0), BBF_OK);
            CHECK_EQ_INT(clone_items(wb, t0, BB_PLAN_BOARD_MAX), SQLITE_OK);    /* 1 + 10 000 */
            CHECK_EQ_INT(count_kind(wb, &sb, "content_item"), BB_PLAN_BOARD_MAX + 1);
            ctx.workspace = wb;
            ctx.scope = sb;
            ws_ops(&ctx, &sc, wb);
            bump(&ctx);
            go(sh, &st, "home");
            go(sh, &st, "work/plan");
            bb_plan_t_horizon(BB_HZ_WEEK, "2026-12-09", NULL);
            bb_plan_t_days(MASK);
            tk_frames(sh, 3);
            CHECK(bb_plan_t_board_too_large() && !bb_plan_t_digest()[0]);
            CHECK(tree_has(sh, bb_t(sh, "pb.board_too_large")));
            CHECK(state_of(sh, bb_t(sh, "pb.apply")) & CUI_A11Y_DISABLED);
            CHECK(bb_plan_t_apply(sh) == BBF_E_STATE && !strcmp(bb_plan_t_refusal(), "board_too_large"));
            CHECK(count_kind(wb, &sb, "content_item") == BB_PLAN_BOARD_MAX + 1 && count_kind(wb, &sb, "plan") == 0);
            tk_frames(sh, 2);
            CHECK(tree_has(sh, bb_t(sh, "pb.why.board_too_large")));
            printf("EVIDENCE W06-P10 EN: %s | %s\n", bb_t(sh, "pb.board_too_large"), bb_plan_t_message());
            snap(sh, "PLAN-03_board-too-large_en-dark_1600x1000");
            set_look(&st, 1, 1);
            tk_frames(sh, 4);
            CHECK(bb_text_has_rtl(bb_t(sh, "pb.board_too_large")) && tree_has(sh, bb_t(sh, "pb.board_too_large")));
            CHECK(bb_text_has_rtl(bb_t(sh, "pb.why.board_too_large")) && tree_has(sh, bb_t(sh, "pb.why.board_too_large")));
            CHECK(strcmp(bb_t(sh, "pb.board_too_large"), "pb.board_too_large") && strcmp(bb_t(sh, "pb.why.board_too_large"), "pb.why.board_too_large"));
            printf("EVIDENCE W06-P10 FA: %s | %s\n", bb_t(sh, "pb.board_too_large"), bb_plan_t_message());
            snap(sh, "PLAN-03_board-too-large_fa-light_1600x1000");
            set_look(&st, 0, 0);
            {   /* the model refuses a board past the bound as a whole as well (never a truncated inventory) */
                bb_plan_apply_in in;
                bb_plan_row row;
                bb_cnt_row *big = (bb_cnt_row *)calloc(BB_PLAN_BOARD_MAX + 1, sizeof *big);
                char ids1[BB_PLAN_APPLY_MAX][37], pid[37];
                int nc1 = 0;
                int64_t fi = 0;
                long long pr = 0;
                memset(&in, 0, sizeof in);
                memset(&row, 0, sizeof row);
                row.selectable = row.selected = 1;
                row.slot = day("2026-12-09");
                row.title = "One";
                in.rows = &row; in.nrows = 1; in.format = "reel"; in.doc = "{}"; in.board = big; in.nboard = BB_PLAN_BOARD_MAX + 1;
                in.board_digest = "0000000000000000000000000000000000000000000000000000000000000000";
                memset(&e, 0, sizeof e);
                CHECK(big != NULL && bb_plan_apply(bb_content_svc(), &in, ids1, &nc1, &fi, pid, &pr, &e) == BBF_E_STATE && stg_has(e.message, "board_too_large"));
                CHECK(count_kind(wb, &sb, "content_item") == BB_PLAN_BOARD_MAX + 1);
                free(big);
            }
            ctx.workspace = wa;
            ctx.scope = s1;
            ws_ops(&ctx, &sc, wa);
            bump(&ctx);
            go(sh, &st, "home");
            bbf_store_close(wb);
        }
    }
    printf("W06-P10 done\n");

    /* ---- P15 PH03-W06-I03 (QA02 O-2): the application boundary at EXACTLY 10 000 content + plan heads, through the
     *      PLAN-03 model (bb_plan_apply with the full 10 000-head diagnostic inventory) and the page's own Apply */
    {
        char wsx[37], x1[37], t0[37], last[37], pid[37], ids1[BB_PLAN_APPLY_MAX][37];
        bbf_store *wx;
        bbf_scope sx;
        bb_plan_snapshot a;
        bb_plan_settings set;
        bb_plan_row *rows = NULL;
        int nrows, skp, nc1 = 0;
        int64_t fi = 0;
        long long pr = 0;
        double t;
        CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Boundary Board", wsx, &e), BBF_OK);
        wx = bbf_store_open(&sc, wsx, &e);
        CHECK(wx != NULL);
        if (wx) {
            bb_plan_apply_in in;
            CHECK_EQ_INT(bbf_brand_create(wx, "Boundary Brand", "en", x1, &e), BBF_OK);
            CHECK_EQ_INT(bbf_scope_for(wx, x1, &sx, &e), BBF_OK);
            CHECK_EQ_INT(create_item(wx, &sx, "Board item", t0), BBF_OK);
            CHECK_EQ_INT(clone_items(wx, t0, BB_PLAN_BOARD_MAX - 1), SQLITE_OK);   /* 1 + 9 999 = exactly 10 000 heads */
            CHECK_EQ_INT(count_kind(wx, &sx, "content_item"), BB_PLAN_BOARD_MAX);
            snprintf(last, sizeof last, "%08x-0000-4000-8000-%012x", BB_PLAN_BOARD_MAX - 1, BB_PLAN_BOARD_MAX - 1);   /* the last clone */
            ctx.workspace = wx;
            ctx.scope = sx;
            ws_ops(&ctx, &sc, wx);
            bump(&ctx);
            bb_plan_t_reset();
            go(sh, &st, "home");
            go(sh, &st, "work/plan");
            bb_plan_t_horizon(BB_HZ_WEEK, "2026-12-09", NULL);
            bb_plan_t_days(MASK);
            tk_frames(sh, 3);
            CHECK(!bb_plan_t_board_too_large() && bb_plan_t_digest()[0]);                       /* at the bound: not too large */
            CHECK(!(state_of(sh, bb_t(sh, "pb.apply")) & CUI_A11Y_DISABLED));
            /* the model: one snapshot of 10 000 heads, every live board head sent as a diagnostic expected head */
            CHECK_EQ_INT(bb_plan_snapshot_load(bb_content_svc(), &a, &e), BBF_OK);
            CHECK(a.heads == BB_PLAN_BOARD_MAX && a.nboard == BB_PLAN_BOARD_MAX && !strcmp(a.digest, bb_plan_t_digest()));
            memset(&set, 0, sizeof set);
            set.horizon = BB_HZ_WEEK; set.start = day("2026-12-09"); set.end = set.start + 6; set.days_mask = MASK;
            bbf_strlcpy(set.format, "reel", sizeof set.format);
            nrows = bb_plan_build_rows(&set, &a.head, a.board, a.nboard, p12_title, NULL, &rows, &skp);
            CHECK(nrows == 4);
            CHECK_EQ_INT(other_title(wx, &sx, last, "Changed by another writer"), BBF_OK);       /* head 10 000 of the inventory moves */
            CHECK_EQ_INT(count_kind(wx, &sx, "content_item"), BB_PLAN_BOARD_MAX);               /* still exactly 10 000 heads */
            memset(&in, 0, sizeof in);
            in.rows = rows; in.nrows = nrows; in.format = "reel"; in.head = &a.head; in.board = a.board; in.nboard = a.nboard;
            in.board_digest = a.digest;
            {
                char *doc = bb_plan_build_doc(NULL, &set, "Asia/Tehran", "Boundary plan", &e);
                in.doc = doc;
                memset(&e, 0, sizeof e);
                t = (bbf_now() * 1000.0);
                CHECK(bb_plan_apply(bb_content_svc(), &in, ids1, &nc1, &fi, pid, &pr, &e) == BBF_E_CONFLICT && stg_has(e.message, "stale_base") &&
                      stg_has(e.message, last));                                                /* the per-row diagnostic names head 10 000 */
                printf("EVIDENCE W06-P15 O-2 inventory %d board heads + %d rows -> %s (%.0f ms)\n", a.nboard, nrows, e.message, (bbf_now() * 1000.0) - t);
                CHECK(count_kind(wx, &sx, "content_item") == BB_PLAN_BOARD_MAX && count_kind(wx, &sx, "plan") == 0 && nc1 == 0);
                bbf_free(doc);
            }
            bbf_free(rows);
            bb_plan_snapshot_free(&a);
            /* the page re-reads and applies at exactly 10 000 heads (the full inventory again, now current) */
            bump(&ctx);
            go(sh, &st, "home");
            go(sh, &st, "work/plan");
            bb_plan_t_horizon(BB_HZ_WEEK, "2026-12-09", NULL);
            bb_plan_t_days(MASK);
            tk_frames(sh, 3);
            CHECK(!bb_plan_t_board_too_large());
            t = (bbf_now() * 1000.0);
            CHECK_EQ_INT(bb_plan_t_apply(sh), BBF_OK);
            printf("EVIDENCE W06-P15 O-2 Apply at exactly %d heads: ok (%.0f ms)\n", BB_PLAN_BOARD_MAX, (bbf_now() * 1000.0) - t);
            CHECK(count_kind(wx, &sx, "content_item") == BB_PLAN_BOARD_MAX + 4 && count_kind(wx, &sx, "plan") == 1);
            /* D-B3 permanence: the brand is now past the bound; deleting records does not bring it back (tombstones count) */
            tk_frames(sh, 3);
            CHECK(bb_plan_t_board_too_large() && (state_of(sh, bb_t(sh, "pb.apply")) & CUI_A11Y_DISABLED));
            {
                char sh2[65];
                long long rv = head(wx, &sx, "content_item", t0, sh2, NULL, NULL);
                CHECK(rv > 0 && bbf_entity_delete(wx, &sx, "content_item", t0, rv, sh2, NULL, &e) == BBF_OK);
            }
            bump(&ctx);
            go(sh, &st, "home");
            go(sh, &st, "work/plan");
            tk_frames(sh, 3);
            CHECK(bb_plan_t_board_too_large());
            CHECK(bb_plan_t_apply(sh) == BBF_E_STATE && !strcmp(bb_plan_t_refusal(), "board_too_large"));
            printf("EVIDENCE W06-P15 D-B3 after Apply: %d live content items + 1 tombstone + 1 plan -> board_too_large stays (tombstones are never purged from entity_head)\n",
                   count_kind(wx, &sx, "content_item"));
            ctx.workspace = wa;
            ctx.scope = s1;
            ws_ops(&ctx, &sc, wa);
            bump(&ctx);
            go(sh, &st, "home");
            bbf_store_close(wx);
        }
    }
    printf("W06-P15 done\n");

    /* ---- P12 duplicate first Apply from one preview (model, two sessions); a separate plan from a fresh preview */
    {
        char wsk[37], k1[37], pid[37], pid2[37], ids1[BB_PLAN_APPLY_MAX][37];
        bbf_store *wk;
        bbf_scope sk;
        bb_plan_snapshot a, b;
        bb_plan_settings set;
        bb_plan_row *rows = NULL;
        int nrows, skp, nc1 = 0;
        int64_t fi = 0;
        long long pr = 0;
        char dg[65];
        int64_t hd = 0;
        CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Two Sessions", wsk, &e), BBF_OK);
        wk = bbf_store_open(&sc, wsk, &e);
        CHECK(wk != NULL);
        if (wk) {
            bb_plan_apply_in in;
            CHECK_EQ_INT(bbf_brand_create(wk, "Kinds", "fa", k1, &e), BBF_OK);
            CHECK_EQ_INT(bbf_scope_for(wk, k1, &sk, &e), BBF_OK);
            ctx.workspace = wk;
            ctx.scope = sk;
            ws_ops(&ctx, &sc, wk);
            bump(&ctx);
            go(sh, &st, "home");
            go(sh, &st, "work/plan");
            CHECK(bbf_board_digest(wk, &sk, dg, &hd, &e) == BBF_OK && !strcmp(dg, bb_plan_t_digest()) && hd == 0);   /* page snapshot == storage */
            memset(&set, 0, sizeof set);
            set.horizon = BB_HZ_WEEK; set.start = day("2026-12-09"); set.end = set.start + 6; set.days_mask = MASK;
            bbf_strlcpy(set.format, "reel", sizeof set.format);
            CHECK_EQ_INT(bb_plan_snapshot_load(bb_content_svc(), &a, &e), BBF_OK);   /* session A */
            CHECK_EQ_INT(bb_plan_snapshot_load(bb_content_svc(), &b, &e), BBF_OK);   /* session B, same state */
            CHECK(!strcmp(a.digest, b.digest) && !a.head.present);
            nrows = bb_plan_build_rows(&set, &a.head, a.board, a.nboard, p12_title, NULL, &rows, &skp);
            CHECK(nrows == 4);
            memset(&in, 0, sizeof in);
            in.rows = rows; in.nrows = nrows; in.format = "reel"; in.head = &a.head; in.board = a.board; in.nboard = a.nboard;
            {
                char *doc = bb_plan_build_doc(NULL, &set, "Asia/Tehran", "Plan A", &e);
                in.doc = doc;
                in.board_digest = a.digest;
                CHECK_EQ_INT(bb_plan_apply(bb_content_svc(), &in, ids1, &nc1, &fi, pid, &pr, &e), BBF_OK);
                in.head = &b.head; in.board = b.board; in.nboard = b.nboard; in.board_digest = b.digest;   /* session B: the same preview */
                memset(&e, 0, sizeof e);
                CHECK(bb_plan_apply(bb_content_svc(), &in, ids1, &nc1, &fi, pid2, &pr, &e) == BBF_E_CONFLICT && stg_has(e.message, "stale_base"));
                CHECK(count_kind(wk, &sk, "plan") == 1 && count_kind(wk, &sk, "content_item") == 4);
                printf("EVIDENCE W06-P12 duplicate first apply (2 sessions, 1 preview): second %s; plans 1 items 4\n", e.message);
                bb_plan_snapshot_free(&b);
                CHECK_EQ_INT(bb_plan_snapshot_load(bb_content_svc(), &b, &e), BBF_OK);   /* a FRESH preview */
                in.head = NULL; in.board = b.board; in.nboard = b.nboard; in.board_digest = b.digest;
                CHECK_EQ_INT(bb_plan_apply(bb_content_svc(), &in, ids1, &nc1, &fi, pid2, &pr, &e), BBF_OK);   /* a separate plan */
                CHECK(count_kind(wk, &sk, "plan") == 2 && strcmp(pid, pid2));
                bbf_free(doc);
            }
            bbf_free(rows);
            bb_plan_snapshot_free(&a);
            bb_plan_snapshot_free(&b);
        }
        printf("W06-P12 done\n");

        /* ---- P13 S-W06-1 blocked_dates.kind */
        if (wk) {
            char p1[37], k2[37], *d0, *d1;
            CHECK_EQ_INT(bbf_brand_create(wk, "Kinds only", "en", k2, &e), BBF_OK);   /* its own brand: its only plan */
            CHECK_EQ_INT(bbf_scope_for(wk, k2, &sk, &e), BBF_OK);
            ctx.scope = sk;
            bump(&ctx);
            CHECK_EQ_INT(plan_with_kinds(wk, &sk, "[{\"start_date\":\"2026-12-10\",\"end_date\":\"2026-12-10\",\"kind\":\"festival_week\",\"note\":\"N\"}]", p1), BBF_OK);
            CHECK(bb_blk_kind_stored_ok("festival_week") && bb_blk_kind_of("festival_week") < 0);
            CHECK(!bb_blk_kind_stored_ok("Bad Kind!") && !bb_blk_kind_stored_ok("") && !bb_blk_kind_stored_ok(NULL) && !bb_blk_kind_stored_ok("9x"));
            CHECK(bb_plan_blocked_validate(day("2026-12-10"), day("2026-12-10"), -1, NULL) == BB_PV_KIND);       /* new input: six kinds only */
            CHECK(bb_plan_blocked_validate(day("2026-12-10"), day("2026-12-10"), BB_BLK_COUNT, NULL) == BB_PV_KIND);
            bb_plan_t_reset();
            go(sh, &st, "home");
            go(sh, &st, "work/plan");
            tk_frames(sh, 3);
            CHECK(tree_has(sh, "festival_week"));                                                                 /* shown as stored */
            bb_plan_t_days((1u << 0) | (1u << 2) | (1u << 4));                                                    /* a settings change */
            CHECK_EQ_INT(bb_plan_t_save(sh), BBF_OK);
            d0 = plan_data_of(wk, &sk, p1);
            CHECK(d0 && strstr(d0, "\"kind\":\"festival_week\""));                                                /* written back verbatim */
            printf("EVIDENCE W06-P13 unknown stored kind kept: %s\n", d0 ? strstr(d0, "\"blocked_dates\"") : "(null)");
            bbf_free(d0);
            CHECK_EQ_INT(plan_set_kinds(wk, &sk, p1, "[{\"start_date\":\"2026-12-11\",\"end_date\":\"2026-12-11\",\"kind\":\"Bad Kind!\"}]"), BBF_OK);
            bb_plan_t_reset();
            go(sh, &st, "home");
            go(sh, &st, "work/plan");
            tk_frames(sh, 3);
            d0 = plan_data_of(wk, &sk, p1);
            bb_plan_t_days((1u << 1));
            CHECK(bb_plan_t_save(sh) == BBF_E_FORMAT && !strcmp(bb_plan_t_refusal(), "blocked_kind_unreadable"));
            tk_frames(sh, 2);
            CHECK(tree_has(sh, bb_t(sh, "pb.why.blocked_kind_unreadable")));
            {
                int before = count_kind(wk, &sk, "content_item");
                CHECK(bb_plan_t_apply(sh) == BBF_E_FORMAT && !strcmp(bb_plan_t_refusal(), "blocked_kind_unreadable"));
                CHECK(count_kind(wk, &sk, "content_item") == before);
            }
            d1 = plan_data_of(wk, &sk, p1);
            CHECK(d0 && d1 && !strcmp(d0, d1));                                                                   /* never rewritten */
            set_look(&st, 1, 0);
            tk_frames(sh, 3);
            CHECK(bb_text_has_rtl(bb_t(sh, "pb.why.blocked_kind_unreadable")) && tree_has(sh, bb_t(sh, "pb.why.blocked_kind_unreadable")));
            printf("EVIDENCE W06-P13 FA: %s\n", bb_plan_t_message());
            set_look(&st, 0, 0);
            bbf_free(d0);
            bbf_free(d1);
            ctx.workspace = wa;
            ctx.scope = s1;
            ws_ops(&ctx, &sc, wa);
            bump(&ctx);
            go(sh, &st, "home");
            bbf_store_close(wk);
        }
    }
    printf("W06-P13 done\n");

    /* ---- P08 linked workspace */
    CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Shared Studio", wsl, &e), BBF_OK);
    wl = bbf_store_open(&sc, wsl, &e);
    CHECK(wl != NULL);
    if (!wl) return CHECK_DONE("test_ui_plan_w06");
    CHECK_EQ_INT(bbf_brand_create(wl, "Shared Brand", "en", l1, &e), BBF_OK);
    CHECK_EQ_INT(bbf_scope_for(wl, l1, &sl, &e), BBF_OK);
    CHECK_EQ_INT(bbf_sync_link(wl, ACC, TEN, DEV, &e), BBF_OK);
    CHECK_EQ_INT(cap_rec(wl, "1.2.0", &e), BBF_OK);   /* I03: a 1.2.0 server (/capabilities) */
    ctx.workspace = wl;
    ctx.scope = sl;
    ws_ops(&ctx, &sc, wl);
    bump(&ctx);
    go(sh, &st, "home");
    go(sh, &st, "work/plan");
    bb_plan_t_horizon(BB_HZ_WEEK, "2026-12-09", NULL);
    bb_plan_t_days(MASK);
    tk_frames(sh, 3);
    CHECK(!bb_plan_t_writable());
    CHECK(tree_has(sh, bb_t(sh, "cnt.auth.awaiting_membership")));
    CHECK(state_of(sh, bb_t(sh, "pb.apply")) & CUI_A11Y_DISABLED);
    CHECK(bb_plan_t_apply(sh) == BBF_E_FORBIDDEN && !strcmp(bb_plan_t_refusal(), "permission_unknown"));   /* storage refuses */
    CHECK(count_kind(wl, &sl, "content_item") == 0 && count_kind(wl, &sl, "plan") == 0);
    snap(sh, "PLAN-03_linked-awaiting_en-dark_1600x1000");
    CHECK_EQ_INT(bb_store_set_authority(wl, "editor", 1, ACC, 0, &e), BBF_OK);   /* the composition root's verified /me */
    go(sh, &st, "home");
    go(sh, &st, "work/plan");
    bb_plan_t_horizon(BB_HZ_WEEK, "2026-12-09", NULL);
    bb_plan_t_days(MASK);
    tk_frames(sh, 3);
    CHECK(bb_plan_t_writable());
    CHECK_EQ_INT(bb_plan_t_apply(sh), BBF_OK);
    CHECK(count_kind(wl, &sl, "content_item") == 4 && count_kind(wl, &sl, "plan") == 1);
    tk_frames(sh, 3);
    CHECK(tree_has(sh, bb_t(sh, "pb.appr.linked")));
    CHECK(state_of(sh, bb_t(sh, "pb.approve")) & CUI_A11Y_DISABLED);
    CHECK_EQ_INT(bb_store_set_authority(wl, "admin", 1, ACC, 0, &e), BBF_OK);   /* a role that may approve: still unavailable */
    go(sh, &st, "home");
    go(sh, &st, "work/plan");
    CHECK(tree_has(sh, bb_t(sh, "pb.appr.linked")));
    CHECK(state_of(sh, bb_t(sh, "pb.approve")) & CUI_A11Y_DISABLED);
    CHECK(bb_plan_t_approve(sh) == BBF_E_UNSUPPORTED && !strcmp(bb_plan_t_refusal(), "linked_approval_unavailable"));
    CHECK(count_kind(wl, &sl, "approval") == 0);
    snap(sh, "PLAN-03_linked_en-dark_1600x1000");
    CHECK(bbf_ws_setting_set(wl, BB_STG_EMIT_LEGACY_VERSION_KEY, "1.2.0", &e) == BBF_E_FORBIDDEN);   /* A-D3: no setting sets compatibility */
    bbf_store_close(wl);
    printf("W06-P08 done\n");

    /* ---- P14 PH03-W06-I03 emission gate of the PLAN-03 members (QA02 AC-2) */
    CHECK(!strcmp(BB_PLAN_MEMBERS_SINCE, "1.2.0"));
    {
        int v3[3];
        CHECK(bb_semver_parse("1.2.0", v3) == 0 && v3[0] == 1 && v3[1] == 2 && v3[2] == 0);
        CHECK(bb_semver_parse("1.10.3", v3) == 0 && v3[1] == 10);
        CHECK(bb_semver_parse("1.2", v3) && bb_semver_parse("", v3) && bb_semver_parse(NULL, v3) && bb_semver_parse("1.2.0-rc", v3) &&
              bb_semver_parse("v1.2.0", v3) && bb_semver_parse("1..0", v3));
    }
    {
        char wso[37], o1[37], wsn[37], n1[37], pid[37], *d0, *d1, *ls;
        bbf_store *wo, *wn;
        bbf_scope so, sn;
        long long ops0, ops1;
        /* a) an OLD linked server: refused before any write, with the reason on the page (EN and FA) */
        CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Old Server Studio", wso, &e), BBF_OK);
        wo = bbf_store_open(&sc, wso, &e);
        CHECK(wo != NULL);
        if (wo) {
            CHECK_EQ_INT(bbf_brand_create(wo, "Old Server Brand", "en", o1, &e), BBF_OK);
            CHECK_EQ_INT(bbf_scope_for(wo, o1, &so, &e), BBF_OK);
            CHECK_EQ_INT(bbf_sync_link(wo, ACC, TEN, DEV, &e), BBF_OK);
            CHECK_EQ_INT(bb_store_set_authority(wo, "editor", 1, ACC, 0, &e), BBF_OK);
            ctx.workspace = wo;
            ctx.scope = so;
            ws_ops(&ctx, &sc, wo);
            for (k = 0; k < 2; k++) {   /* k 0: version never recorded (unknown: fail closed); k 1: the server advertises 1.1.0 */
                if (k == 1) CHECK_EQ_INT(cap_rec(wo, "1.1.0", &e), BBF_OK);
                bump(&ctx);
                bb_plan_t_reset();
                go(sh, &st, "home");
                go(sh, &st, "work/plan");
                bb_plan_t_horizon(BB_HZ_WEEK, "2026-12-09", NULL);
                bb_plan_t_days(MASK);
                tk_frames(sh, 3);
                ops0 = ops_count(wo, NULL);
                CHECK(bb_plan_t_writable());
                CHECK(bb_plan_t_compat_rc() == BBF_E_INCOMPATIBLE && !strcmp(bb_plan_t_compat_version(), k ? "1.1.0" : ""));
                CHECK(tree_has(sh, bb_t(sh, "pb.compat.old_server")));                         /* stated before any click */
                CHECK(state_of(sh, bb_t(sh, "pb.apply")) & CUI_A11Y_DISABLED);
                CHECK(state_of(sh, bb_t(sh, "pb.save")) & CUI_A11Y_DISABLED);
                memset(&e, 0, sizeof e);
                CHECK(bb_plan_t_apply(sh) == BBF_E_INCOMPATIBLE && !strcmp(bb_plan_t_refusal(), "plan_schema_unsupported"));
                printf("EVIDENCE W06-P14a apply refused (%s): %s\n", k ? "1.1.0" : "unknown", bb_plan_t_message());
                CHECK(bb_plan_t_save(sh) == BBF_E_INCOMPATIBLE && !strcmp(bb_plan_t_refusal(), "plan_schema_unsupported"));
                tk_frames(sh, 2);
                CHECK(tree_has(sh, bb_t(sh, "pb.why.plan_schema_unsupported")));                /* the refusal's reason */
                CHECK(count_kind(wo, &so, "content_item") == 0 && count_kind(wo, &so, "plan") == 0);
                CHECK(ops_count(wo, NULL) == ops0 && ops_count(wo, "plan") == 0 && ops_count(wo, "content_item") == 0);   /* nothing queued */
                tk_frames(sh, 2);
                bb_plan_t_counts(&nn, &nu, &nc, &ns, &nsk);
                CHECK(nn == 4 && ns == 4);                                                      /* the settings and rows stay */
                printf("EVIDENCE W06-P14a nothing written: content 0 plan 0 ops %lld -> %lld; rows kept new=%d selected=%d\n", ops0, ops_count(wo, NULL), nn, ns);
            }
            set_look(&st, 1, 0);
            tk_frames(sh, 3);
            CHECK(bb_text_has_rtl(bb_t(sh, "pb.why.plan_schema_unsupported")) && tree_has(sh, bb_t(sh, "pb.why.plan_schema_unsupported")));
            CHECK(bb_text_has_rtl(bb_t(sh, "pb.compat.old_server")) && tree_has(sh, bb_t(sh, "pb.compat.old_server")));
            printf("EVIDENCE W06-P14a FA: %s\n", bb_t(sh, "pb.why.plan_schema_unsupported"));
            snap(sh, "PLAN-03_old-server_fa-dark_1600x1000");
            set_look(&st, 0, 0);
            tk_frames(sh, 2);
            snap(sh, "PLAN-03_old-server_en-dark_1600x1000");
            /* b) + c) the same workspace reconnects to a 1.2.0 server: accepted; then to 1.1.0 again: refused; 1.3.0: accepted */
            CHECK_EQ_INT(cap_rec(wo, "1.2.0", &e), BBF_OK);
            bump(&ctx);
            go(sh, &st, "home");
            go(sh, &st, "work/plan");
            bb_plan_t_horizon(BB_HZ_WEEK, "2026-12-09", NULL);
            bb_plan_t_days(MASK);
            tk_frames(sh, 3);
            CHECK(bb_plan_t_compat_rc() == BBF_OK && !(state_of(sh, bb_t(sh, "pb.apply")) & CUI_A11Y_DISABLED));
            CHECK_EQ_INT(bb_plan_t_apply(sh), BBF_OK);
            CHECK(count_kind(wo, &so, "content_item") == 4 && count_kind(wo, &so, "plan") == 1);
            CHECK(the_plan(wo, &so, pid, NULL, NULL) >= 1);
            d0 = plan_data_of(wo, &so, pid);
            CHECK(has_member(d0, "\"horizon_kind\"") && has_member(d0, "\"publishing_days\"") && has_member(d0, "\"item_format\"") && has_member(d0, "\"blocked_dates\""));
            ops1 = ops_count(wo, "plan");
            CHECK(ops1 >= 1 && ops_count(wo, "content_item") >= 4);                            /* queued for the 1.2.0 server */
            printf("EVIDENCE W06-P14b 1.2.0 server: applied, plan ops %lld content ops %lld\n", ops1, ops_count(wo, "content_item"));
            CHECK_EQ_INT(cap_rec(wo, "1.1.0", &e), BBF_OK);   /* reconnect: an older server */
            bump(&ctx);
            go(sh, &st, "home");
            go(sh, &st, "work/plan");
            bb_plan_t_days((1u << 1) | (1u << 4));
            tk_frames(sh, 3);
            ops0 = ops_count(wo, NULL);
            CHECK(bb_plan_t_compat_rc() == BBF_E_INCOMPATIBLE);
            CHECK(bb_plan_t_save(sh) == BBF_E_INCOMPATIBLE && !strcmp(bb_plan_t_refusal(), "plan_schema_unsupported"));
            d1 = plan_data_of(wo, &so, pid);
            CHECK(d0 && d1 && !strcmp(d0, d1) && ops_count(wo, NULL) == ops0);                  /* plan unchanged, nothing queued */
            CHECK(bb_plan_t_dirty());                                                           /* the unsaved settings are kept */
            bbf_free(d1);
            CHECK_EQ_INT(cap_rec(wo, "1.3.0", &e), BBF_OK);   /* reconnect: a newer server */
            bump(&ctx);
            go(sh, &st, "home");
            go(sh, &st, "work/plan");
            tk_frames(sh, 3);
            CHECK(bb_plan_t_compat_rc() == BBF_OK);
            CHECK_EQ_INT(bb_plan_t_save(sh), BBF_OK);
            d1 = plan_data_of(wo, &so, pid);
            CHECK(d0 && d1 && strcmp(d0, d1) && ops_count(wo, NULL) == ops0 + 1);
            printf("EVIDENCE W06-P14c reconnect 1.2.0 -> 1.1.0 refused (plan unchanged, ops %lld) -> 1.3.0 saved (ops %lld)\n", ops0, ops_count(wo, NULL));
            bbf_free(d0);
            bbf_free(d1);
        }
        /* d) + e) a never-linked workspace: no recorded version, the plan persists locally, nothing is queued */
        CHECK_EQ_INT(bbf_store_create_workspace(&sc, "Local First Studio", wsn, &e), BBF_OK);
        wn = bbf_store_open(&sc, wsn, &e);
        CHECK(wn != NULL);
        if (wn) {
            char *dl;
            CHECK_EQ_INT(bbf_brand_create(wn, "Local Brand", "fa", n1, &e), BBF_OK);
            CHECK_EQ_INT(bbf_scope_for(wn, n1, &sn, &e), BBF_OK);
            ctx.workspace = wn;
            ctx.scope = sn;
            ws_ops(&ctx, &sc, wn);
            bump(&ctx);
            bb_plan_t_reset();
            go(sh, &st, "home");
            go(sh, &st, "work/plan");
            bb_plan_t_horizon(BB_HZ_WEEK, "2026-12-09", NULL);
            bb_plan_t_days(MASK);
            tk_frames(sh, 3);
            CHECK(bb_plan_t_compat_rc() == BBF_OK && !strcmp(bb_plan_t_compat_version(), ""));
            CHECK_EQ_INT(bb_plan_t_save(sh), BBF_OK);
            CHECK_EQ_INT(bb_plan_t_apply(sh), BBF_OK);
            CHECK(count_kind(wn, &sn, "plan") == 1 && count_kind(wn, &sn, "content_item") == 4);
            CHECK(ops_count(wn, NULL) == 0);                                                    /* local: nothing queued */
            CHECK(the_plan(wn, &sn, pid, NULL, NULL) >= 1);
            dl = plan_data_of(wn, &sn, pid);
            CHECK(has_member(dl, "\"publishing_days\"") && has_member(dl, "\"blocked_dates\""));
            printf("EVIDENCE W06-P14d local: plan + 4 items persisted, ops 0\n");
            /* e) later linking to an old server (recorded 1.1.0), then to an unknown version: refused, nothing queued */
            for (k = 0; k < 2; k++) {
                CHECK_EQ_INT(cap_rec(wn, k ? "" : "1.1.0", &e), BBF_OK);
                memset(&e, 0, sizeof e);
                CHECK(bbf_sync_link(wn, ACC, TEN, DEV, &e) == BBF_E_INCOMPATIBLE && stg_has(e.message, "plan_schema_unsupported"));
                printf("EVIDENCE W06-P14e link to %s server refused: %s\n", k ? "unknown-version" : "1.1.0", e.message);
                ls = link_state_of(wn);
                CHECK(ls && !strcmp(ls, "local"));
                free(ls);
                CHECK(ops_count(wn, NULL) == 0);
                d1 = plan_data_of(wn, &sn, pid);
                CHECK(dl && d1 && !strcmp(dl, d1));
                bbf_free(d1);
            }
            CHECK(strcmp(bb_t(sh, "pb.compat.link_refused"), "pb.compat.link_refused") != 0);
            set_look(&st, 1, 0);
            CHECK(bb_text_has_rtl(bb_t(sh, "pb.compat.link_refused")));
            set_look(&st, 0, 0);
            bump(&ctx);   /* the page still works locally after the refused link */
            go(sh, &st, "home");
            go(sh, &st, "work/plan");
            tk_frames(sh, 2);
            CHECK(bb_plan_t_compat_rc() == BBF_OK);
            /* ... and linking to a 1.2.0 server succeeds: the plan (with its members) is queued */
            CHECK_EQ_INT(cap_rec(wn, "1.2.0", &e), BBF_OK);
            CHECK_EQ_INT(bbf_sync_link(wn, ACC, TEN, DEV, &e), BBF_OK);
            ls = link_state_of(wn);
            CHECK(ls && !strcmp(ls, "linked"));
            free(ls);
            CHECK(ops_count(wn, "plan") >= 1 && ops_count(wn, "content_item") >= 4);
            printf("EVIDENCE W06-P14e link to 1.2.0 server: linked, plan ops %lld content ops %lld\n", ops_count(wn, "plan"), ops_count(wn, "content_item"));
            bbf_free(dl);
            /* f) AC-3: a stored kind with '.' (reader token_pattern) is accepted as stored and kept */
            CHECK(bb_blk_kind_stored_ok("festival.week") && bb_blk_kind_of("festival.week") < 0 && !bb_blk_kind_stored_ok(".x") &&
                  !bb_blk_kind_stored_ok("x-y"));
        }
        ctx.workspace = NULL;
        bump(&ctx);
        go(sh, &st, "home");
        if (wo) bbf_store_close(wo);
        if (wn) bbf_store_close(wn);
    }
    printf("W06-P14 done\n");

    ctx.workspace = NULL;
    bump(&ctx);
    tk_frames(sh, 2);
    bb_shell_destroy(sh);
    bbf_store_close(wa);
    bb_plan_set_zone_override(NULL);
    printf("ui_plan_w06=checked real_storage=1 fixture=0 server=none\n");
    (void)gear;
    return CHECK_DONE("test_ui_plan_w06");
}
