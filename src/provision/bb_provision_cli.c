/* PRV-R03 — headless provisioning entry of blueberry.exe (blueberry --provision ...). Owner: PRV-R03.
 * The SAME planner/runner the in-app Packages actions use (bb_provision.c) over the SAME package manager and data root the
 * product opens; used by setup's explicit essential provisioning, by repair, and by CI acceptance. Not a second package
 * system and not a developer tool: it needs no Git, gh, Python, PowerShell or token.
 *
 *   blueberry --provision status [--deep]
 *   blueberry --provision plan    --source DIR [--select SEL]
 *   blueberry --provision install --source DIR [--select SEL]          local verified files (offline)
 *   blueberry --provision download [--index URL] [--select SEL]        public anonymous HTTPS (explicit action)
 *   blueberry --provision check-media FILE                             loads module.media on request, probes FILE
 *   common: [--data-root DIR]   SEL default "essential"
 * Output: one JSON document on stdout. Exit: 0 ok, 2 usage, 4 error, 5 refused (plan not runnable / trust), 6 not
 * published / network, 8 cancelled. */
#include "bb_provision.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_caps.h"
#include "bbf/bbf_interop.h"
#include "bbf/bbf_net.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <string.h>

int bb_provision_main(int argc, char **argv);

static int is_loaded_cb(void *u, const char *id) { return bbf_host_is_loaded((bbf_host *)u, id); }

static void out_err(const char *cmd, int rc, const char *msg) {
    printf("{\"schema\":\"blueberry.provision_cli.v1\",\"command\":\"%s\",\"result\":\"%s\",\"reason\":\"", cmd, bbf_status_name(rc));
    for (; msg && *msg; msg++) { if (*msg == '"' || *msg == '\\') putchar('\\'); if ((unsigned char)*msg >= 0x20) putchar(*msg); }
    printf("\"}\n");
}
static int exit_for(int rc) {
    switch (rc) {
    case BBF_OK: return 0;
    case BBF_CANCELLED: return 8;
    case BBF_E_STATE: case BBF_E_FORBIDDEN: case BBF_E_UNTRUSTED: case BBF_E_VERIFY: case BBF_E_CONFLICT: case BBF_E_DISK_FULL: return 5;
    case BBF_E_NOT_FOUND: case BBF_E_NETWORK: case BBF_E_OFFLINE: case BBF_E_BUSY: case BBF_E_INTERRUPTED: return 6;
    default: return 4;
    }
}

static int check_media(bbf_pkgmgr *pm, const char *file) {
    bbf_trust_gate g; bbf_jobs_config jc; bbf_host_config hc; bbf_jobs *js = NULL; bbf_host *h = NULL; bbf_error e;
    bbf_module_inst *mi = NULL; const bbf_media_v1 *m = NULL; char *info = NULL, perr[400] = "", terr[300];
    int rc;
    memset(&e, 0, sizeof e);
    if ((rc = bb_prov_trust_keys(pm, terr, sizeof terr)) != BBF_OK) { out_err("check-media", rc, terr); return exit_for(rc); }
    memset(&jc, 0, sizeof jc); jc.abi = 1; jc.size = (uint32_t)sizeof jc; jc.workers = 1;
    if (!(js = bbf_jobs_new(&jc, &e)) || bbf_pkg_trust_gate(pm, &g, &e) != BBF_OK) { out_err("check-media", e.code ? e.code : BBF_E_INTERNAL, e.message); if (js) bbf_jobs_free(js); return 4; }
    memset(&hc, 0, sizeof hc); hc.abi = 1; hc.size = (uint32_t)sizeof hc; hc.jobs = js; hc.trust = &g; hc.locale = "en";
    if (!(h = bbf_host_new(&hc, &e))) { out_err("check-media", e.code ? e.code : BBF_E_INTERNAL, e.message); bbf_jobs_free(js); return 4; }
    bbf_pkg_set_loaded_query(pm, is_loaded_cb, h);
    bbf_host_declare(h, "module.media", "module.media", NULL);
    m = (const bbf_media_v1 *)bbf_host_require(h, BBF_CAP_MEDIA_V1, &mi, &e);
    if (!m) rc = e.code ? e.code : BBF_E_UNAVAILABLE;
    else rc = m->probe(mi, file, &info, perr, sizeof perr);
    if (rc == BBF_OK && info) printf("{\"schema\":\"blueberry.provision_cli.v1\",\"command\":\"check-media\",\"result\":\"BBF_OK\",\"media_info\":%s}\n", info);
    else out_err("check-media", rc, m ? perr : e.message);
    if (info && m) m->free_mem(info);
    bbf_pkg_set_loaded_query(pm, NULL, NULL);
    bbf_host_free(h);
    bbf_jobs_free(js);
    return exit_for(rc);
}

static void pr_report(void *u, double f, const char *stage) { (void)u; fprintf(stderr, "progress %5.1f%% %s\n", f * 100.0, stage ? stage : ""); }

int bb_provision_main(int argc, char **argv) {
    const char *cmd, *data_root = NULL, *source = NULL, *sel = "essential", *index = NULL, *file = NULL;
    int i, deep = 0, rc;
    bbf_paths paths; bbf_pkg_config c; bbf_store_config sc; bbf_pkgmgr *pm = NULL; bbf_error e;
    char err[700] = "", *plan = NULL, *rep = NULL, *st = NULL;
    bbf_progress pr;
    if (argc < 1) goto usage;
    cmd = argv[0];
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--data-root") && i + 1 < argc) data_root = argv[++i];
        else if (!strcmp(argv[i], "--source") && i + 1 < argc) source = argv[++i];
        else if (!strcmp(argv[i], "--select") && i + 1 < argc) sel = argv[++i];
        else if (!strcmp(argv[i], "--index") && i + 1 < argc) index = argv[++i];
        else if (!strcmp(argv[i], "--deep")) deep = 1;
        else if (!strcmp(cmd, "check-media") && !file) file = argv[i];
        else goto usage;
    }
    if (strcmp(cmd, "status") && strcmp(cmd, "plan") && strcmp(cmd, "install") && strcmp(cmd, "download") && strcmp(cmd, "check-media")) goto usage;
    if ((!strcmp(cmd, "plan") || !strcmp(cmd, "install")) && !source) goto usage;
    if (!strcmp(cmd, "check-media") && !file) goto usage;
    memset(&e, 0, sizeof e);
    bbf_platform_init(NULL);
    if (bbf_paths_init(&paths, data_root, &e) != BBF_OK) { out_err(cmd, e.code, e.message); return 4; }
    memset(&c, 0, sizeof c); c.abi = 1; c.size = (uint32_t)sizeof c;
    c.packages_root = bbf_root(&paths, BBF_ROOT_PACKAGES); c.temp_root = bbf_root(&paths, BBF_ROOT_TEMP);
    c.platform = bbf_platform_tag(); c.core_api = BBF_CORE_API_VERSION;
    if (!(pm = bbf_pkg_open(&c, &e))) { out_err(cmd, e.code, e.message); return e.code == BBF_E_BUSY ? 6 : 4; }
    memset(&sc, 0, sizeof sc); sc.abi = 1; sc.size = (uint32_t)sizeof sc;
    sc.user_root = bbf_root(&paths, BBF_ROOT_USER); sc.backups_root = bbf_root(&paths, BBF_ROOT_BACKUPS); sc.temp_root = c.temp_root;
    if (bbf_pkg_bind_storage(pm, &sc, &e) != BBF_OK) { out_err(cmd, e.code, e.message); bbf_pkg_close(pm); return 4; }
    memset(&pr, 0, sizeof pr); pr.report = pr_report;
    if (!strcmp(cmd, "status")) {
        if (deep) bb_prov_trust_keys(pm, NULL, 0);   /* deep verification re-checks signatures under the engineering keys */
        st = bb_prov_status_json(pm, deep, err, sizeof err);
        if (st) printf("%s\n", st); else out_err(cmd, BBF_E_INTERNAL, err);
        rc = st ? BBF_OK : BBF_E_INTERNAL;
    } else if (!strcmp(cmd, "check-media")) {
        int x = check_media(pm, file);
        bbf_pkg_close(pm);
        return x;
    } else {
        char staging[1100];
        uint64_t grant = 0;
        rc = BBF_OK;
        if (!strcmp(cmd, "download")) {
            bbf_path_join(staging, sizeof staging, c.temp_root, "provision-download");
            if ((rc = bbf_net_grant_acquire("user: download Blueberry packages", &grant)) == BBF_OK) {
                rc = bb_prov_fetch(pm, index, sel, staging, &pr, &rep, err, sizeof err);
                bbf_net_grant_release(grant);
            } else snprintf(err, sizeof err, "network grant refused");
            if (rep) fprintf(stderr, "%s\n", rep);
            bbf_free(rep); rep = NULL;
            source = staging;
        }
        if (rc == BBF_OK) rc = bb_prov_plan(pm, source, sel, c.packages_root, &plan, err, sizeof err);
        if (rc == BBF_OK && strcmp(cmd, "plan")) rc = bb_prov_run(pm, plan, &pr, &rep, err, sizeof err);
        if (!strcmp(cmd, "plan") && plan) printf("%s\n", plan);
        else if (rep) printf("{\"schema\":\"blueberry.provision_cli.v1\",\"command\":\"%s\",\"result\":\"%s\",\"plan\":%s,\"report\":%s}\n", cmd, bbf_status_name(rc), plan ? plan : "null", rep);
        else out_err(cmd, rc, err);
        if (!strcmp(cmd, "plan") && rc == BBF_OK && !strstr(plan, "\"ok\":true")) rc = BBF_E_STATE;
    }
    bbf_free(plan); bbf_free(rep); bbf_free(st);
    bbf_pkg_close(pm);
    return exit_for(rc);
usage:
    fprintf(stderr, "usage: blueberry --provision status [--deep] | plan --source DIR [--select SEL] | install --source DIR [--select SEL]\n"
                    "       | download [--index URL] [--select SEL] | check-media FILE    (common: --data-root DIR; SEL: essential | all |\n"
                    "         group:media|subtitle|asr|director | <id>[,<id>...])\n");
    return 2;
}
