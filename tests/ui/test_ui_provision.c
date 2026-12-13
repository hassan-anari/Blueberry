/* PRV-R03-D01 — the REAL in-app provisioning controls, driven through CUI input and the accessibility tree (the same
 * path the Win32 backend feeds), on the shipped shell (bb_ui, headless) bound to a real package manager (engineering
 * TEST trust configuration), job system and host. Fixture data packages stand in for the accepted set through the
 * provisioning test seam (bb_prov__set_override): the pins, plan, download, import and registry paths are the product's.
 *   P01 Overview offers essential media at first use (nothing installed, nothing started by itself)
 *   P02 "Install essential media" from the Overview runs the public download job: the public index has no such fixture
 *       identity (or no network in this run) -> a truthful error, nothing installed, the offer stays
 *   P03 "Install from a folder" opens Packages with the folder field
 *   P04 folder typed + "Install essential media" -> job -> registry has the exact identity, card says Ready
 *   P05 "Install everything in the folder" -> dependency closure installed (fx.tpl requires fx.font)
 *   P06 "Verify" -> deep verification of every installed file
 *   P07 the Overview no longer offers essential media
 *   P08 a tampered folder is refused with the reason shown; nothing changes
 * usage: test_ui_provision ROOT ; writes ROOT/ui_provision.json and evidence PNGs when BB_UI_EVIDENCE is defined */
#include "bb_ui_testkit.h"
#include "bb_services.h"
#include "bb_provision.h"
#include "bb_shell_provision.h"
#include "pkg_fixture.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_pkg.h"
#include <stdarg.h>
#include <stdlib.h>

static int g_pass, g_fail;
static void rep(const char *id, int ok, const char *fmt, ...) BBF_PRINTF(3, 4);
static void rep(const char *id, int ok, const char *fmt, ...) {
    char d[1200]; va_list ap;
    va_start(ap, fmt); vsnprintf(d, sizeof d, fmt, ap); va_end(ap);
    printf("CASE %s %s %s\n", id, ok ? "PASS" : "FAIL", d);
    if (ok) g_pass++; else g_fail++;
}

static fx_key g_k;
static char g_msha[2][65], g_asha[2][65], g_pub[65];
static bb_prov_item g_items[2];
static bb_prov_set g_set = { "fixture-ui", g_items, 2 };

static void build(const char *dir) {
    static const char fa[] = "font-bytes-A", tb[] = "{\"template\":\"B\"}";
    fx_entry ea[1] = { { "fonts/a.ttf", fa, sizeof fa - 1 } }, eb[1] = { { "templates/b.json", tb, sizeof tb - 1 } };
    char p[1200]; uint64_t n;
    bbf_mkdirs(dir);
    fx_package(dir, &g_k, "fx.font", "1.0.0", "font", "", ea, 1, g_msha[0]);
    fx_package(dir, &g_k, "fx.tpl", "1.0.0", "template-pack", "\"dependencies\":[{\"id\":\"fx.font\",\"version\":\"^1.0.0\"}],", eb, 1, g_msha[1]);
    snprintf(p, sizeof p, "%s/fx.font-1.0.0.zip", dir); bbf_sha256_file(p, g_asha[0], &n); g_items[0].archive_bytes = (int64_t)n;
    snprintf(p, sizeof p, "%s/fx.tpl-1.0.0.zip", dir); bbf_sha256_file(p, g_asha[1], &n); g_items[1].archive_bytes = (int64_t)n;
    snprintf(g_pub, sizeof g_pub, "%s", g_k.pub);
    g_items[0].id = "fx.font"; g_items[0].version = "1.0.0"; g_items[0].group = "media"; g_items[0].essential = 1;
    g_items[0].manifest_sha256 = g_msha[0]; g_items[0].archive_sha256 = g_asha[0]; g_items[0].unpacked_bytes = 12;
    g_items[0].key_id = g_k.id; g_items[0].key_pub = g_pub; g_items[0].key_allow = "data"; g_items[0].layout = "fontdir"; g_items[0].deps = "";
    g_items[1].id = "fx.tpl"; g_items[1].version = "1.0.0"; g_items[1].group = "subtitle"; g_items[1].essential = 0;
    g_items[1].manifest_sha256 = g_msha[1]; g_items[1].archive_sha256 = g_asha[1]; g_items[1].unpacked_bytes = 16;
    g_items[1].key_id = g_k.id; g_items[1].key_pub = g_pub; g_items[1].key_allow = "data"; g_items[1].layout = "tpldir"; g_items[1].deps = "fx.font";
    bb_prov__set_override(&g_set);
}

static bb_shell *g_sh;
static int active(bbf_pkgmgr *pm, const char *id) { char v[64] = ""; return bbf_pkg_active(pm, id, v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.0.0"); }
static int has(const char *name) { return tk_find(g_sh, name, NULL) >= 0; }
static const char *value_of(const char *name) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh)); int i = tk_find(g_sh, name, NULL);
    return i >= 0 && t->nodes[i].value ? t->nodes[i].value : "";
}
static int has_sub(const char *needle) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh)); int i;
    for (i = 0; t && i < t->count; i++) if (t->nodes[i].name && t->nodes[i].rect.w > 0 && strstr(t->nodes[i].name, needle)) return 1;
    return 0;
}
static int has_prefix(const char *name) { return tk_find_ex(g_sh, name, 0, 1, NULL) >= 0; }
static void wait_job(int max_ms) {
    double t0 = bbf_now();
    tk_frames(g_sh, 2);
    while (bb_prov_ui_busy() && (bbf_now() - t0) * 1000.0 < max_ms) { bbf_sleep_ms(20); tk_frames(g_sh, 1); }
    tk_frames(g_sh, 4);
}
static void dump(const char *tag) {   /* evidence on failure: the visible texts of the card */
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh)); int i;
    for (i = 0; t && i < t->count; i++) if (t->nodes[i].name && t->nodes[i].rect.w > 0 && (strstr(t->nodes[i].name, "refused") || strstr(t->nodes[i].name, "/") || strstr(t->nodes[i].name, "BBF_") || strstr(t->nodes[i].name, "not")))
        printf("  [%s] %s | %s\n", tag, t->nodes[i].name, t->nodes[i].value ? t->nodes[i].value : "");
}
static void go(const char *id) { bbf_error e; memset(&e, 0, sizeof e); bb_router_navigate_id(&g_sh->st->router, id, NULL, 0, &e); tk_frames(g_sh, 6); }
static void snap(const char *name) {
#ifdef BB_UI_EVIDENCE
    char p[1200]; bbf_mkdirs(BB_UI_EVIDENCE); snprintf(p, sizeof p, "%s/PRV_R03_%s.png", BB_UI_EVIDENCE, name); bb_shell_write_png(g_sh, p);
#else
    (void)name;
#endif
}
/* the edit control (role EDIT) named label: a label text run with the same words comes first in the tree */
static int find_edit(const char *label, cui_rect *r) {
    const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh)); int i;
    for (i = 0; t && i < t->count; i++)
        if (t->nodes[i].role == CUI_A11Y_EDIT && t->nodes[i].name && !strcmp(t->nodes[i].name, label) && t->nodes[i].rect.w > 0) { *r = t->nodes[i].rect; return i; }
    return -1;
}
static void type_into(const char *label, const char *text) {
    cui_rect r = { 0, 0, 0, 0 };
    int i = find_edit(label, &r);
    if (i < 0) { fprintf(stderr, "field not found: %s\n", label); return; }
    tk_click_at(g_sh, r.x + r.w / 2, r.y + r.h / 2);
    cui_input_text(tk_ui(g_sh), text);
    tk_frames(g_sh, 3);
    tk_key(g_sh, CUI_KEY_TAB, 0);   /* leave the field the way a user does before pressing a button */
    {   const cui_a11y_tree *t = cui_a11y_tree_get(tk_ui(g_sh));
        i = find_edit(label, &r);
        printf("  field %s = \"%s\"\n", label, i >= 0 && t->nodes[i].value ? t->nodes[i].value : "?"); }
}

int main(int argc, char **argv) {
    char root[900], src[1000], bad[1000], pk[1000], tp[1000];
    bbf_error e; bbf_paths p; bbf_store_config sc; bbf_pkg_config pc; bbf_jobs_config jc; bbf_trust_gate gate; bbf_host_config hc;
    bbf_ui_services svc; bbf_ui_context ctx; bbf_jobs *jobs; bbf_host *host; bbf_pkgmgr *pm; bb_ui_state st;
    setvbuf(stdout, NULL, _IONBF, 0);
    bbf_platform_init(NULL);
    if (argc > 1) snprintf(root, sizeof root, "%s", argv[1]); else fx_root(root, sizeof root, "ui-prov");
    bbf_rmtree(root); bbf_mkdirs(root);
    fx_key_make(&g_k, "test-r03-ui", 41);
    snprintf(src, sizeof src, "%s/acquired", root);
    build(src);
    memset(&e, 0, sizeof e);
    if (bbf_paths_init(&p, root, &e) != BBF_OK) { printf("paths: %s\n", e.message); return 1; }
    BBF_STRUCT_INIT_HEADER(sc, bbf_store_config, 1);
    sc.user_root = bbf_root(&p, BBF_ROOT_USER); sc.backups_root = bbf_root(&p, BBF_ROOT_BACKUPS); sc.temp_root = bbf_root(&p, BBF_ROOT_TEMP);
    BBF_STRUCT_INIT_HEADER(pc, bbf_pkg_config, 1);
    pc.packages_root = bbf_root(&p, BBF_ROOT_PACKAGES); pc.temp_root = bbf_root(&p, BBF_ROOT_TEMP); pc.platform = bbf_platform_tag(); pc.core_api = BBF_CORE_API_VERSION;
    pm = bbf_pkg_open(&pc, &e);
    if (!pm || bbf_pkg_bind_storage(pm, &sc, &e) != BBF_OK) { printf("pm: %s\n", e.message); return 1; }
    snprintf(pk, sizeof pk, "%s", pc.packages_root); snprintf(tp, sizeof tp, "%s", pc.temp_root);
    bb_prov_set_roots(pk, tp);
    BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1); jc.workers = 2;
    jobs = bbf_jobs_new(&jc, &e);
    bbf_pkg_trust_gate(pm, &gate, &e);
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1); hc.jobs = jobs; hc.trust = &gate; hc.locale = "en";
    host = bbf_host_new(&hc, &e);
    BBF_STRUCT_INIT_HEADER(ctx, bbf_ui_context, 1);
    ctx.generation = 1; ctx.pkgmgr = pm;
    BBF_STRUCT_INIT_HEADER(svc, bbf_ui_services, 1);
    svc.host = host; svc.jobs = jobs; svc.context = &ctx;
    bb_ui_state_init(&st, &svc, BBF_LOCALE_EN);
    st.reduce_motion = 1; st.reduce_motion_follow_os = 0;
    g_sh = bb_shell_create_headless(&st, 1600, 1000, 1.0f, &e);
    if (!g_sh) { printf("shell: %s\n", e.message); return 1; }
    cui_a11y_enable(tk_ui(g_sh), true);
    bb_services_bind(&ctx);

    go("HOME-01");
    snap("P01_home_offer");
    rep("P01.overview_offers_essential_media", has("Set up essential media") && has("Install essential media") && !active(pm, "fx.font") && !bb_prov_ui_busy(),
        "offer shown, nothing installed or running");
    tk_click(g_sh, "Install essential media");
    wait_job(60000);
    snap("P02_home_public_unavailable");
    rep("P02.public_download_truthful_failure", !active(pm, "fx.font") && (has_prefix("Essential media is not available for download yet") || has("Installation did not finish")) &&
        has("Set up essential media"), "fixture identity is not in the public index (or no network here): reported, nothing installed");
    tk_click(g_sh, "Install from a folder");
    tk_frames(g_sh, 8);
    rep("P03.folder_route_opens_packages", has("Folder with Blueberry packages") && has("Essential media (video and audio)"), "SET-02 with the folder field");
    {   /* P08: a tampered copy is refused before anything is written, with the reason shown */
        char zp[1200];
        snprintf(bad, sizeof bad, "%s/tampered", root);
        build(bad);                                   /* pins = these bytes ... */
        snprintf(zp, sizeof zp, "%s/fx.font-1.0.0.zip", bad);
        fx_write_str(zp, "tampered bytes");           /* ... then the archive changes after pinning */
        type_into("Folder with Blueberry packages", bad);
        tk_click(g_sh, "Install essential media");
        wait_job(60000);
        snap("P08_tampered_refused");
        rep("P08.tampered_refused_with_reason", has("Installation did not finish") && has_sub("substitute refused") && !active(pm, "fx.font"), "refusal with its reason shown; nothing installed");
        build(src);                                   /* back to the good folder's pins */
        {   /* clear the field the way a user does: caret to the end, Backspace over the text */
            cui_rect r = { 0, 0, 0, 0 }; size_t k, n = strlen(bad) + 4;
            find_edit("Folder with Blueberry packages", &r);
            tk_click_at(g_sh, r.x + r.w / 2, r.y + r.h / 2);
            tk_key(g_sh, CUI_KEY_END, 0);
            for (k = 0; k < n; k++) { cui_input_key(tk_ui(g_sh), CUI_KEY_BACKSPACE, true, 0); cui_input_key(tk_ui(g_sh), CUI_KEY_BACKSPACE, false, 0); bb_shell_frame(g_sh, 1.0 / 60); }
            tk_frames(g_sh, 2);
        }
    }
    type_into("Folder with Blueberry packages", src);
    tk_click(g_sh, "Install essential media");
    wait_job(60000);
    snap("P04_packages_ready");
    if (!active(pm, "fx.font")) dump("P04");
    rep("P04.local_folder_install", active(pm, "fx.font") && !active(pm, "fx.tpl") && has("Installed and verified") && !strcmp(value_of("Essential media (video and audio)"), "ready"),
        "fx.font active %d, tpl %d, message %d, state \"%s\"", active(pm, "fx.font"), active(pm, "fx.tpl"), has("Installed and verified"), value_of("Essential media (video and audio)"));
    tk_click(g_sh, "Install everything in the folder");
    wait_job(60000);
    rep("P05.dependency_closure_install", active(pm, "fx.font") && active(pm, "fx.tpl"), "fx.tpl (requires fx.font) installed");
    tk_click(g_sh, "Verify");
    wait_job(60000);
    rep("P06.deep_verify", has("All essential files verified"), "every installed file re-checked");
    go("HOME-01");
    snap("P07_home_ready");
    rep("P07.offer_gone_when_ready", !has("Set up essential media"), "no prompt once ready");
    bb_prov_ui_quiesce(5000);
    bb_shell_destroy(g_sh);
    bbf_host_free(host);
    bbf_jobs_free(jobs);
    bbf_pkg_close(pm);
    printf("SUMMARY test_ui_provision pass=%d fail=%d\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
