/* E-QA combined real-registry acceptance (2026-12-08): D's package manager (test-trust library, PKGREG backend chosen
 * at build time) over C's REAL SQLite-backed bbf_pkgreg and workspace pins. D11-1..9, legacy import, CR-C-06.
 * Owner: E-QA. Contract: bbf_pkgreg.h (v1.2.0), bbf_pkg.h, bbf_storage.h, bbf_storage_ext.h.
 * Uses D-internal hooks (pkg_internal.h) ONLY where no public interface exists yet (REQ D-09 reference binding,
 * REQ D-10 reconciliation / registry restore, test-only fault hooks); each such use is labelled INTERNAL in output.
 * Trust keys are test-* fixture keys (test-trust library): the registry and storage are real, the signing is fixture. */
#include "qa.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_pkgreg.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_platform.h"
#include "qa_pkg_sign.h"
#ifndef BBF_PKG_HAVE_STORAGE_EXT
#define BBF_PKG_HAVE_STORAGE_EXT 1
#endif
#include "pkg_internal.h"

static char g_root[600], g_pk[700], g_tmp[700], g_user[700], g_bk[700], g_stmp[700], g_repo[700];
static bbf_store_config g_scfg;
static qk g_kd;
static const qfile F1[] = { { "fonts/readme.txt", "E-QA registry v1\n" }, { "fonts/a.txt", "glyphs" } };

static int has(const char *s, const char *n) { return s && n && strstr(s, n) != NULL; }
static void slashes(char *p) { for (; *p; p++) if (*p == '\\') *p = '/'; }
static bbf_pkgmgr *open_pm(bbf_error *e) {
    bbf_pkg_config c;
    bbf_pkgmgr *pm;
    memset(&c, 0, sizeof c);
    c.abi = 1; c.size = (uint32_t)sizeof c; c.packages_root = g_pk; c.temp_root = g_tmp; c.platform = bbf_platform_tag();
    c.core_api = BBF_CORE_API_VERSION;
    pm = bbf_pkg_open(&c, e);
    if (pm) bbf_pkg_trust_add(pm, g_kd.id, g_kd.pub, "data", e);
    return pm;
}
static char g_last[512];
static int import(bbf_pkgmgr *pm, const char *id, const char *ver) {
    char d[900];
    bbf_error e;
    int st;
    memset(&e, 0, sizeof e);
    if (!qa_fmt_checked(d, sizeof d, "%s/%s-%s", g_repo, id, ver)) return BBF_E_ARG;
    if (bbf_exists(d) != 1 && !build_pkg(d, &g_kd, id, ver, "font", F1, 2, 0)) return BBF_E_INTERNAL;
    st = bbf_pkg_import(pm, d, id, ver, NULL, &e);
    snprintf(g_last, sizeof g_last, "%s", st == BBF_OK ? "" : e.message);
    return st;
}
static int store_dir_exists(const char *id, const char *ver) {
    char p[900];
    return qa_fmt_checked(p, sizeof p, "%s/store/%s/%s", g_pk, id, ver) && bbf_exists(p) == 1;
}
static char *reg_json(int which /* 0 doc, 1 journal, 2 fences */, int64_t *rev) {
    bbf_error e;
    bbf_pkgreg *r = bbf_pkgreg_open(g_pk, NULL, &e);
    char *s = NULL;
    int64_t rv = -1;
    if (!r) return NULL;
    if (which == 0) s = bbf_pkgreg_get(r, &rv, &e);
    else if (which == 1) s = bbf_pkgreg_journal_json(r, &e);
    else s = bbf_pkgreg_fences_json(r, &e);
    if (rev) *rev = rv;
    bbf_pkgreg_close(r);
    return s;
}
static int fenced(const char *id, const char *ver) {
    bbf_error e;
    bbf_pkgreg *r = bbf_pkgreg_open(g_pk, NULL, &e);
    int f;
    if (!r) return -1000;
    f = bbf_pkgreg_fenced(r, id, ver);
    bbf_pkgreg_close(r);
    return f;
}
static int clean_reg(void) {   /* no open journal entries and no fences */
    char *j = reg_json(1, NULL), *f = reg_json(2, NULL);
    int ok = j && f && !strcmp(j, "[]") && !strcmp(f, "[]");
    bbf_free(j); bbf_free(f);
    return ok;
}
/* workspace handle + scope */
typedef struct ws { char id[37]; char brand[37]; bbf_store *s; bbf_scope sc; } ws;
/* one brand per workspace, reused on reopen so every pin of the suite is in one scope */
static int ws_open(ws *w, int create) {
    bbf_error e;
    if (create && bbf_store_create_workspace(&g_scfg, "E-QA فضای کاری", w->id, &e) != BBF_OK) return e.code ? e.code : BBF_E_INTERNAL;
    w->s = bbf_store_open(&g_scfg, w->id, &e);
    if (!w->s) return e.code ? e.code : BBF_E_INTERNAL;
    if (!w->brand[0] && bbf_brand_create(w->s, "E-QA", "fa", w->brand, &e) != BBF_OK) return e.code;
    return bbf_scope_for(w->s, w->brand, &w->sc, &e);
}
static void ws_close(ws *w) { bbf_store_close(w->s); w->s = NULL; }
static int pin(ws *w, const char *ver, char out[37]) {
    bbf_error e;
    char tmp[37];
    return bbf_pin_add(w->s, &w->sc, "workspace", w->id, "qa.font", ver, out ? out : tmp, &e);
}
/* number of UNRELEASED pins of qa.font@ver whose state is "verified" */
static int verified_pins(ws *w, const char *ver, int *total_unreleased) {
    bbf_error e;
    char *j = bbf_pin_list_json(w->s, &w->sc, &e), *p, needle[80];
    int n = 0, t = 0;
    snprintf(needle, sizeof needle, "\"version\":\"%s\"", ver);
    for (p = j ? strstr(j, needle) : NULL; p; p = strstr(p + 1, needle)) {
        const char *a = p, *b = strchr(p, '}');
        char obj[1024];
        size_t len;
        while (a > j && *a != '{') a--;
        if (!b) break;
        len = (size_t)(b - a + 1) < sizeof obj ? (size_t)(b - a + 1) : sizeof obj - 1;
        memcpy(obj, a, len); obj[len] = 0;
        if (!has(obj, "\"package_id\":\"qa.font\"") || !has(obj, "\"released_ms\":null")) continue;
        t++;
        if (has(obj, "\"state\":\"verified\"")) n++;
    }
    bbf_free(j);
    if (total_unreleased) *total_unreleased = t;
    return n;
}

/* RR-15: a pin attempted between the fence commit (R1) and the reference count (R2) */
static ws *g_hook_ws;
static int g_hook_pin = -999;
static void after_fence(void *user, const char *id, const char *ver) {
    (void)user; (void)id;
    if (g_hook_ws) g_hook_pin = pin(g_hook_ws, ver, NULL);
}
typedef struct { const char *ver; volatile int stop; int ok, refused, other; ws w; } racer;
static void race_main(void *p) {
    racer *r = (racer *)p;
    while (!r->stop) {
        int st = pin(&r->w, r->ver, NULL);
        if (st == BBF_OK) r->ok++;
        else if (st == BBF_E_STATE || st == BBF_E_BUSY || st == BBF_E_UNAVAILABLE) r->refused++;
        else r->other++;
        qa_sleep_ms(1);
    }
}

int main(void) {
    bbf_error e;
    bbf_pkgmgr *pm;
    char p[1000], v[64], *s;
    int st, i;
    ws w1, w2;
    qa_begin("registry_real");
    bbf_platform_init(&e);
    if (qa_tmpdir(g_root, sizeof g_root, "regreal") != 0) { qa_fail("RR-00", "temp dir"); return qa_end(); }
    slashes(g_root);
    snprintf(g_pk, sizeof g_pk, "%s/packages", g_root); snprintf(g_tmp, sizeof g_tmp, "%s/temp", g_root);
    snprintf(g_user, sizeof g_user, "%s/user", g_root); snprintf(g_bk, sizeof g_bk, "%s/backups", g_root);
    snprintf(g_stmp, sizeof g_stmp, "%s/stemp", g_root); snprintf(g_repo, sizeof g_repo, "%s/repo", g_root);
    qa_mkdir(g_pk); qa_mkdir(g_tmp); qa_mkdir(g_user); qa_mkdir(g_bk); qa_mkdir(g_stmp); qa_mkdir(g_repo);
    memset(&g_scfg, 0, sizeof g_scfg);
    g_scfg.abi = 1; g_scfg.size = (uint32_t)sizeof g_scfg; g_scfg.user_root = g_user; g_scfg.backups_root = g_bk; g_scfg.temp_root = g_stmp;
    key_make(&g_kd, "test-e-qa-reg", 0x61);
    memset(&w1, 0, sizeof w1); memset(&w2, 0, sizeof w2);

    /* ---- RR-01 legacy import + legacy journal recovery against REAL storage */
    {
        char leftover[900], jj[2400];
        snprintf(p, sizeof p, "%s/registry.json", g_pk);
        {
            const char *lit = "{\"schema\":1,\"catalog_serial\":5,\"packages\":{\"bb.old\":{\"active\":\"2.0.0\",\"previous\":\"1.0.0\",\"floor\":\"2.0.0\","
                              "\"versions\":{\"2.0.0\":{\"state\":\"installed\"}}}},\"pins\":[],\"revoked_keys\":[]}";
            wbytes(p, lit, strlen(lit));
        }
        snprintf(p, sizeof p, "%s/store/bb.old/2.0.0", g_pk); bbf_mkdirs(p);
        snprintf(p, sizeof p, "%s/store/bb.old/2.0.0/manifest.json", g_pk); wbytes(p, "{}", 2);
        snprintf(leftover, sizeof leftover, "%s/store/bb.half/1.0.0", g_pk); bbf_mkdirs(leftover);
        snprintf(p, sizeof p, "%s/journal.json", g_pk);
        wbytes(p, "[{not json", 10);
        pm = open_pm(&e);
        qa_expect("RR-01a", pm == NULL && e.code == BBF_E_FORMAT, "unreadable legacy journal: migration refused, never discarded (%s)", bbf_status_name(e.code));
        bbf_pkg_close(pm);
        snprintf(jj, sizeof jj, "[{\"txid\":\"tx-legacy\",\"op\":\"install\",\"id\":\"bb.half\",\"version\":\"1.0.0\",\"state\":\"moving\",\"stage\":\"\",\"target\":\"%s\"}]", leftover);
        wbytes(p, jj, strlen(jj));
        {
            bbf_pkgreg *r = bbf_pkgreg_open(g_pk, NULL, &e);
            qa_expect("RR-01b", r == NULL && e.code == BBF_E_STATE, "REAL storage refuses to import while the legacy journal is open (%s)", bbf_status_name(e.code));
            bbf_pkgreg_close(r);
        }
        pm = open_pm(&e);
        if (!pm) { qa_gate("RR-01c", e.code ? e.code : BBF_E_INTERNAL, "bbf_pkg_open over real packages.db", "RR-02..RR-17"); return qa_end(); }
        s = reg_json(0, NULL);
        {
            char *lj = NULL; size_t ln = 0;
            snprintf(p, sizeof p, "%s/journal.json", g_pk);
            bbf_read_file(p, &lj, &ln);
            snprintf(p, sizeof p, "%s/packages.db", g_pk);
            qa_expect("RR-01c", has(bbf_pkg_recovery_report(pm), "legacy journal recovered") && bbf_exists(leftover) != 1 && lj && !strcmp(lj, "[]") &&
                      bbf_exists(p) == 1 && has(s, "bb.old") && has(s, "registry_format") && bbf_pkg_active(pm, "bb.old", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "2.0.0"),
                      "legacy journal recovered, interrupted install rolled back, registry.json imported into packages.db (active %s)", v);
            bbf_free(lj);
        }
        bbf_free(s);
        s = bbf_pkg_list_json(pm, &e);
        qa_expect("RR-00", has(s, "\"registry_backend\":\"pkgreg\""), "D selects the REAL pkgreg backend in the combined tree (list_json registry_backend)");
        bbf_free(s);
        bbf_pkg_close(pm);
    }
    /* ---- RR-02 idempotent import; rollback across DEC-011 (an older build writes registry.json later) */
    {
        const char *later = "{\"schema\":1,\"catalog_serial\":9,\"packages\":{},\"pins\":[]}";
        bbf_pkgreg_info inf;
        bbf_pkgreg *r;
        snprintf(p, sizeof p, "%s/registry.json", g_pk);
        wbytes(p, later, strlen(later));
        pm = open_pm(&e);
        st = pm && bbf_pkg_active(pm, "bb.old", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "2.0.0");
        memset(&inf, 0, sizeof inf); inf.abi = 1; inf.size = (uint32_t)sizeof inf;
        bbf_pkg_close(pm);
        r = bbf_pkgreg_open(g_pk, &inf, &e);
        qa_expect("RR-02", st && r && inf.legacy_imported == 0 && has(inf.report, "diverg"), "D11-8: a later registry.json is never re-imported; divergence reported (%s)", inf.report);
        bbf_pkgreg_close(r);
    }
    pm = open_pm(&e);
    if (!pm) { qa_gate("RR-03", e.code ? e.code : BBF_E_INTERNAL, "reopen", "RR-03..RR-17"); return qa_end(); }
    /* ---- RR-03 installs commit through packages.db only */
    {
        char *before = NULL, *after = NULL; size_t n1 = 0, n2 = 0; int64_t r0 = 0, r1 = 0;
        int a, b, c;
        snprintf(p, sizeof p, "%s/registry.json", g_pk);
        bbf_read_file(p, &before, &n1);
        bbf_free(reg_json(0, &r0));
        a = import(pm, "qa.font", "1.0.0"); b = import(pm, "qa.font", "1.1.0"); c = import(pm, "qa.keep", "1.0.0");
        bbf_free(reg_json(0, &r1));
        bbf_read_file(p, &after, &n2);
        qa_expect("RR-03", a == BBF_OK && b == BBF_OK && c == BBF_OK && r1 > r0 && before && after && n1 == n2 && !memcmp(before, after, n1) && clean_reg(),
                  "imports commit to packages.db (rev %lld -> %lld); registry.json never written; journal and fences empty (%s %s %s)",
                  (long long)r0, (long long)r1, bbf_status_name(a), bbf_status_name(b), bbf_status_name(c));
        bbf_free(before); bbf_free(after);
    }
    snprintf(p, sizeof p, "%s/registry-backup.db", g_root);
    st = bbf_pkg__registry_backup(pm, p, &e);
    qa_expect("RR-03b", st == BBF_OK, "INTERNAL bbf_pkg__registry_backup through storage (%s)", bbf_status_name(st));
    /* ---- RR-04 CAS conflict from another writer */
    {
        bbf_pkgreg *r = bbf_pkgreg_open(g_pk, NULL, &e);
        int64_t rev = 0, nr = 0;
        char *doc = r ? bbf_pkgreg_get(r, &rev, &e) : NULL;
        bbf_pkgreg_commit_req q;
        int stale, ext;
        BBF_STRUCT_INIT_HEADER(q, bbf_pkgreg_commit_req, 1);
        q.expected_rev = rev - 1;
        stale = r ? bbf_pkgreg_commit(r, &q, &nr, &e) : BBF_E_INTERNAL;
        q.expected_rev = rev;
        ext = r ? bbf_pkgreg_commit(r, &q, &nr, &e) : BBF_E_INTERNAL;    /* external writer bumps rev under D */
        bbf_free(doc);
        bbf_pkgreg_close(r);
        st = import(pm, "qa.font", "1.2.0");   /* above the installed floor: only the CAS can refuse it */
        s = reg_json(0, NULL);
        qa_expect("RR-04", stale == BBF_E_CONFLICT && ext == BBF_OK && (st == BBF_OK || st == BBF_E_CONFLICT) && (st != BBF_OK || has(s, "1.2.0")),
                  "stale CAS -> CONFLICT; D after an external commit: %s (no lost or partial write)", bbf_status_name(st));
        printf("   observation RR-04: D's next state change after an external packages.db commit -> %s (%s)\n", bbf_status_name(st), g_last);
        if (st != BBF_OK) {
            char *jj = reg_json(1, NULL), *ff = reg_json(2, NULL);
            printf("   observation RR-04: after the refused change: store/qa.font/1.2.0 %s, journal %s, fences %s\n",
                   store_dir_exists("qa.font", "1.2.0") ? "PRESENT" : "absent", jj ? jj : "?", ff ? ff : "?");
            bbf_free(jj); bbf_free(ff);
        }
        bbf_free(s);
        if (st != BBF_OK) {   /* D's in-memory revision is stale: reopen as a caller would */
            bbf_pkg_close(pm); pm = open_pm(&e);
            st = pm ? import(pm, "qa.font", "1.2.0") : BBF_E_INTERNAL;
            qa_expect("RR-04b", st == BBF_OK, "after reopen the change commits (%s: %s; store dir %s)", bbf_status_name(st), g_last,
                      store_dir_exists("qa.font", "1.2.0") ? "PRESENT" : "absent");
        }
    }
    /* ---- RR-05 no public reference binding (REQ D-09): removal fails closed */
    st = bbf_pkg_remove(pm, "qa.font", "1.0.0", 0, NULL, 0, &e);
    qa_expect("RR-05", st == BBF_E_UNAVAILABLE && store_dir_exists("qa.font", "1.0.0") && clean_reg(),
              "without a reference provider removal is refused, nothing deleted, fence reverted (%s)", bbf_status_name(st));
    st = bbf_pkgreg_bind_storage(g_pk, &e);
    {
        int b2 = bbf_pkg__use_store_refs(pm, &g_scfg);
        qa_expect("RR-05b", st == BBF_OK && b2 == BBF_OK, "bbf_pkgreg_bind_storage (public) + INTERNAL bbf_pkg__use_store_refs (REQ D-09 missing) (%s, %s)",
                  bbf_status_name(st), bbf_status_name(b2));
    }
    /* ---- RR-06 referenced version (D11-1, R2 > 0) */
    st = ws_open(&w1, 1);
    if (st != BBF_OK) { qa_gate("RR-06", st, "workspace", "RR-06..RR-17"); bbf_pkg_close(pm); return qa_end(); }
    {
        char pid[37];
        int a = pin(&w1, "1.0.0", pid), r2 = bbf_pkg_remove(pm, "qa.font", "1.0.0", 0, NULL, 0, &e);
        qa_expect("RR-06", a == BBF_OK && r2 == BBF_E_BUSY && store_dir_exists("qa.font", "1.0.0") && clean_reg() && fenced("qa.font", "1.0.0") == 0,
                  "pinned version: removal BUSY, files kept, fence reverted (pin %s, remove %s)", bbf_status_name(a), bbf_status_name(r2));
        bbf_pin_release(w1.s, &w1.sc, pid, &e);
    }
    /* ---- RR-07 inaccessible workspace: fail closed */
    st = ws_open(&w2, 1);
    ws_close(&w2);
    {
        char db[900], aside[900];
        int mv, r2;
        snprintf(db, sizeof db, "%s/workspaces/%s/workspace.db", g_user, w2.id);
        snprintf(aside, sizeof aside, "%s/w2-aside.db", g_root);
        mv = bbf_rename(db, aside);
        r2 = bbf_pkg_remove(pm, "qa.font", "1.0.0", 0, NULL, 0, &e);
        qa_expect("RR-07", st == BBF_OK && mv == BBF_OK && r2 != BBF_OK && store_dir_exists("qa.font", "1.0.0") && clean_reg(),
                  "a recorded workspace whose database is missing: removal fails closed, nothing deleted (%s)", bbf_status_name(r2));
        bbf_rename(aside, db);
    }
    /* ---- RR-08 durable fence-then-count removal */
    st = bbf_pkg_remove(pm, "qa.font", "1.0.0", 0, NULL, 0, &e);
    qa_expect("RR-08", st == BBF_OK && !store_dir_exists("qa.font", "1.0.0") && clean_reg() && fenced("qa.font", "1.0.0") == 0,
              "unreferenced version removed: files gone, fence retired, journal empty (%s)", bbf_status_name(st));
    /* ---- RR-09 CR-C-06: pin of a version removed BEFORE the call */
    {
        char pid[37];
        char *pins, *stale = NULL;
        int n = -1, a = pin(&w1, "1.0.0", pid), rc;
        if (a == BBF_OK) qa_open("CR-C-06", "pin of a fully removed version (fence already retired) -> BBF_OK: residual REPRODUCED with real storage + D (needs bbf_pin_add_observed / installed-set contract)");
        else qa_expect("CR-C-06", a == BBF_E_STATE, "pin of a removed version refused by the registry (%s)", bbf_status_name(a));
        pins = bbf_pin_list_json(w1.s, &w1.sc, &e);
        rc = bbf_pkg__reconcile_pins(pm, pins, &stale, &n, &e);
        qa_expect("RR-09", rc == BBF_OK && (a != BBF_OK || (n >= 1 && has(stale, pid) && has(stale, "not_installed"))),
                  "D11-9: INTERNAL reconciliation lists the stale pin as not_installed (%d stale)", n);
        bbf_free(pins); bbf_free(stale);
        if (a == BBF_OK) bbf_pin_release(w1.s, &w1.sc, pid, &e);
    }
    /* ---- RR-10..13 partial deletion, fenced reinstall/pin refusal, restore refused while open, recovery */
    {
        int r2, re, pi, rs;
        char *j;
        int im = import(pm, "qa.font", "2.5.0"), im2 = import(pm, "qa.font", "2.6.0");   /* 2.5.0 not active */
        bbf_pkg__test_fail_delete(pm, 1);
        r2 = bbf_pkg_remove(pm, "qa.font", "2.5.0", 0, NULL, 0, &e);
        j = reg_json(1, NULL);
        qa_expect("RR-10", im == BBF_OK && im2 == BBF_OK && r2 != BBF_OK && fenced("qa.font", "2.5.0") == 1 && has(j, "removing:committed"),
                  "D11-4: partial delete keeps the fence and removing:committed (import %s, remove %s)", bbf_status_name(im), bbf_status_name(r2));
        bbf_free(j);
        re = import(pm, "qa.font", "2.5.0");
        pi = pin(&w1, "2.5.0", NULL);
        qa_expect("RR-11", re != BBF_OK && pi == BBF_E_STATE, "D11-5: fenced version: reinstall refused (%s), pin refused (%s)", bbf_status_name(re), bbf_status_name(pi));
        bbf_pkg_close(pm);
        snprintf(p, sizeof p, "%s/registry-backup.db", g_root);
        rs = bbf_pkg__registry_restore(g_pk, p, &e);
        qa_expect("RR-12", rs == BBF_E_STATE && fenced("qa.font", "2.5.0") == 1, "D11-7: packages.db restore refused while a removal is open (%s)", bbf_status_name(rs));
        pm = open_pm(&e);
        if (pm) bbf_pkg__use_store_refs(pm, &g_scfg);
        qa_expect("RR-13", pm && !store_dir_exists("qa.font", "2.5.0") && clean_reg(), "recovery at open finishes R4: files gone, fence and journal retired (%s)",
                  pm ? bbf_pkg_recovery_report(pm) : "open failed");
        if (!pm) { ws_close(&w1); return qa_end(); }
    }
    /* ---- RR-14 pin attempted between R1 and R2 */
    st = import(pm, "qa.font", "3.0.0");
    if (st == BBF_OK) st = import(pm, "qa.font", "3.1.0");   /* 3.0.0 not active */
    g_hook_ws = &w1; g_hook_pin = -999;
    bbf_pkg__test_after_fence(pm, after_fence, NULL);
    {
        int r2 = bbf_pkg_remove(pm, "qa.font", "3.0.0", 0, NULL, 0, &e), tot = 0, ver = verified_pins(&w1, "3.0.0", &tot);
        bbf_pkg__test_after_fence(pm, NULL, NULL);
        g_hook_ws = NULL;
        qa_expect("RR-14", st == BBF_OK && ((g_hook_pin == BBF_E_STATE && r2 == BBF_OK) || (g_hook_pin == BBF_OK && r2 == BBF_E_BUSY)) && !(r2 == BBF_OK && ver > 0),
                  "pin between fence and count: refused and removed, or counted and kept (pin %s, remove %s, verified pins left %d)",
                  bbf_status_name(g_hook_pin), bbf_status_name(r2), ver);
    }
    /* ---- RR-15 concurrent pinner (own workspace handle) vs removal */
    {
        racer rc;
        qa_thread_t t;
        int r2 = BBF_E_INTERNAL, ver, tot = 0;
        memset(&rc, 0, sizeof rc);
        rc.ver = "3.2.0";
        st = import(pm, "qa.font", "3.2.0");
        if (st == BBF_OK) st = import(pm, "qa.font", "3.3.0");   /* 3.2.0 not active */
        snprintf(rc.w.id, sizeof rc.w.id, "%s", w1.id);
        snprintf(rc.w.brand, sizeof rc.w.brand, "%s", w1.brand);
        if (st == BBF_OK && ws_open(&rc.w, 0) == BBF_OK) {
            t = qa_thread_start(race_main, &rc);
            qa_sleep_ms(30);
            for (i = 0; i < 40; i++) {
                r2 = bbf_pkg_remove(pm, "qa.font", "3.2.0", 0, NULL, 0, &e);
                if (r2 == BBF_OK) break;
                if (i % 2 == 0) {   /* release what the racer pinned so a removal can win */
                    char *j = bbf_pin_list_json(w1.s, &w1.sc, &e), *q = j;
                    while (q && (q = strstr(q, "\"id\":\"")) != NULL) {
                        char id[37];
                        memcpy(id, q + 6, 36); id[36] = 0; q += 6;
                        bbf_pin_release(w1.s, &w1.sc, id, &e);
                    }
                    bbf_free(j);
                }
            }
            rc.stop = 1;
            qa_thread_join(t);
            ver = verified_pins(&w1, "3.2.0", &tot);
            qa_expect("RR-15", rc.other == 0 && (r2 != BBF_OK || (ver == 0 && !store_dir_exists("qa.font", "3.2.0"))) && clean_reg(),
                      "racing pinner vs removal: removal %s; pins ok %d refused %d other %d; verified unreleased pins to the removed version %d",
                      bbf_status_name(r2), rc.ok, rc.refused, rc.other, ver);
            printf("   note RR-15: unreleased pins listed after the race: %d (non-verified ones are stale by design, D11-9)\n", tot);
            ws_close(&rc.w);
        } else qa_fail("RR-15", "setup (%s)", bbf_status_name(st));
    }
    /* ---- RR-16 workspace restore brings back pins as 'restored' (D11-6) */
    {
        char pid[37], bkp[900];
        int a, b, rs, tot = 0;
        char *j;
        a = pin(&w1, "3.3.0", pid);
        snprintf(bkp, sizeof bkp, "%s/w1-backup.db", g_root);
        b = bbf_store_backup(w1.s, bkp, &e);
        bbf_pin_release(w1.s, &w1.sc, pid, &e);
        ws_close(&w1);
        rs = bbf_store_restore(&g_scfg, w1.id, bkp, &e);
        ws_open(&w1, 0);
        j = bbf_pin_list_json(w1.s, &w1.sc, &e);
        verified_pins(&w1, "3.3.0", &tot);
        qa_expect("RR-16", a == BBF_OK && b == BBF_OK && rs == BBF_OK && tot >= 1 && has(j, "\"state\":\"restored\""),
                  "workspace restore: the pin returns unreleased with state restored, still counted (%s %s %s, %d)", bbf_status_name(a), bbf_status_name(b),
                  bbf_status_name(rs), tot);
        bbf_free(j);
    }
    /* ---- RR-17 packages.db restore: exclusive, incarnation, inventory verification */
    {
        bbf_pkgreg *held;
        int busy, rs;
        char tamper[900], *j;
        bbf_pkg_close(pm);
        held = bbf_pkgreg_open(g_pk, NULL, &e);
        snprintf(p, sizeof p, "%s/registry-backup.db", g_root);
        busy = bbf_pkg__registry_restore(g_pk, p, &e);
        bbf_pkgreg_close(held);
        qa_expect("RR-17a", held && busy != BBF_OK, "restore refused while another registry handle is open (%s)", bbf_status_name(busy));
        snprintf(tamper, sizeof tamper, "%s/store/qa.font/1.1.0/payload/fonts/a.txt", g_pk);
        if (bbf_exists(tamper) != 1) printf("   note RR-17: tamper target %s not found; layout differs\n", tamper);
        wbytes(tamper, "evil", 4);
        rs = bbf_pkg__registry_restore(g_pk, p, &e);
        pm = open_pm(&e);
        j = pm ? bbf_pkg_list_json(pm, &e) : NULL;
        qa_expect("RR-17b", rs == BBF_OK && pm && has(bbf_pkg_recovery_report(pm), "post-restore verification done") &&
                  !(bbf_pkg_active(pm, "qa.font", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.1.0")) && has(j, "broken"),
                  "restored registry: modified 1.1.0 never active, listed broken; removed 1.0.0 missing on disk (%s)", pm ? bbf_pkg_recovery_report(pm) : "open failed");
        {
            int ka = pm ? bbf_pkg_active(pm, "qa.keep", v, sizeof v, NULL, 0) : -1;
            printf("   observation RR-17c: intact qa.keep@1.0.0 after restore -> active %d (%s); trust keys are added after bbf_pkg_open in the test library\n",
                   ka, ka == 1 ? "kept" : "marked broken");
        }
        bbf_free(j);
    }
    bbf_pkg_close(pm);
    ws_close(&w1);
    return qa_end();
}
