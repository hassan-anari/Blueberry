/* E-QA combined real-registry acceptance: D's package manager (test-trust library, PKGREG backend chosen at build
 * time) over C's REAL SQLite-backed bbf_pkgreg, installed-version membership and workspace pins. D11-1..9, legacy
 * import, CR-C-06, F-39 (three-valued verification), S19 newer-schema refusal, unscoped bbf_pkg_pin vs removal.
 * Owner: E-QA. Contract: v1.3.0 r2 (bbf_pkgreg.h, bbf_pkg.h, bbf_storage.h, bbf_storage_ext.h).
 * 2026-12-09 (v1.3.0 update): REQ D-09/D-10 now use the PUBLIC entries (bbf_pkg_bind_storage, bbf_pkg_reconcile_pins,
 * bbf_pkg_registry_restore, bbf_pkgreg_backup); workspace holders pin through bbf_pin_add_verified (CR-C-06). The only
 * remaining D-internal calls are test-only fault hooks (bbf_pkg__test_after_fence, bbf_pkg__test_fail_delete), which
 * have no public equivalent by design. Legacy bbf_pin_add is exercised only as a documented compatibility observation.
 * The RR-01 legacy fixture is a VALID fixture-signed package (bb.old) plus a malformed-manifest negative control
 * (bb.bad, manifest "{}") that must be DEFINITIVELY INVALID.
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

static char g_root[600], g_pk[700], g_tmp[700], g_user[700], g_bk[700], g_stmp[700], g_repo[700], g_scr[700], g_scrt[700];
static bbf_store_config g_scfg;
static qk g_kd;
static const qfile F1[] = { { "fonts/readme.txt", "E-QA registry v1\n" }, { "fonts/a.txt", "glyphs" } };

static int has(const char *s, const char *n) { return s && n && strstr(s, n) != NULL; }
static void slashes(char *p) { for (; *p; p++) if (*p == '\\') *p = '/'; }
static void pm_cfg(bbf_pkg_config *c, const char *root, const char *tmp) {
    memset(c, 0, sizeof *c);
    c->abi = 1; c->size = (uint32_t)sizeof *c; c->packages_root = root; c->temp_root = tmp; c->platform = bbf_platform_tag();
    c->core_api = BBF_CORE_API_VERSION;
}
/* open WITHOUT any trust key (F-39: trust not ready at open) */
static bbf_pkgmgr *open_pm_raw(bbf_error *e) {
    bbf_pkg_config c;
    pm_cfg(&c, g_pk, g_tmp);
    return bbf_pkg_open(&c, e);
}
static bbf_pkgmgr *open_pm(bbf_error *e) {
    bbf_pkgmgr *pm = open_pm_raw(e);
    if (pm) bbf_pkg_trust_add(pm, g_kd.id, g_kd.pub, "data", e);
    return pm;
}
static int reg_restore(const char *backup, bbf_error *e) {
    bbf_pkg_config c;
    pm_cfg(&c, g_pk, g_tmp);
    return bbf_pkg_registry_restore(&c, backup, e);
}
/* fresh membership read through a separate real-storage handle: 1 member, 0 not, < 0 status (BBF_E_STATE = INVALID set) */
static int member(const char *id, const char *ver) {
    bbf_error e;
    bbf_pkgreg *r = bbf_pkgreg_open(g_pk, NULL, &e);
    int m;
    if (!r) return e.code ? e.code : BBF_E_INTERNAL;
    m = bbf_pkgreg_installed(r, id, ver);
    bbf_pkgreg_close(r);
    return m;
}
static int copy_file(const char *from, const char *to) {
    size_t n = 0;
    char *d = qa_read(from, &n);
    int ok = d && wbytes(to, d, n);
    free(d);
    return ok;
}
/* a VALID installed store entry built by D itself (bbf_pkg_import in a scratch root, fixture-signed), copied into
 * <g_pk>/store/<id>/<ver>: what an older build that installed the package left on disk */
static int store_valid_pkg(const char *id, const char *ver) {
    static const char *rel[] = { "manifest.json", "manifest.sig", "payload/fonts/readme.txt", "payload/fonts/a.txt" };
    bbf_pkg_config c;
    bbf_error e;
    bbf_pkgmgr *sp;
    char d[900], a[900], b[900];
    int st, i, ok = 1;
    pm_cfg(&c, g_scr, g_scrt);
    sp = bbf_pkg_open(&c, &e);
    if (!sp) return 0;
    bbf_pkg_trust_add(sp, g_kd.id, g_kd.pub, "data", &e);
    if (!qa_fmt_checked(d, sizeof d, "%s/%s-%s", g_repo, id, ver)) { bbf_pkg_close(sp); return 0; }
    if (bbf_exists(d) != 1 && !build_pkg(d, &g_kd, id, ver, "font", F1, 2, 0)) { bbf_pkg_close(sp); return 0; }
    st = bbf_pkg_import(sp, d, id, ver, NULL, &e);
    bbf_pkg_close(sp);
    if (st != BBF_OK) return 0;
    for (i = 0; i < 4 && ok; i++) {
        qa_fmt_checked(a, sizeof a, "%s/store/%s/%s/%s", g_scr, id, ver, rel[i]);
        qa_fmt_checked(b, sizeof b, "%s/store/%s/%s/%s", g_pk, id, ver, rel[i]);
        { char dir[900]; char *sl; snprintf(dir, sizeof dir, "%s", b); sl = strrchr(dir, '/'); if (sl) { *sl = 0; bbf_mkdirs(dir); } }
        ok = copy_file(a, b);
    }
    return ok;
}
static int wal_nonempty(const char *p) {
    size_t n = 0;
    char *d = bbf_exists(p) == 1 ? qa_read(p, &n) : NULL;
    free(d);
    return n > 0;
}
static int list_state(bbf_pkgmgr *pm, const char *id, const char *ver, const char *state) {
    bbf_error e;
    char *j = bbf_pkg_list_json(pm, &e);
    cJSON *root = j ? cJSON_Parse(j) : NULL, *x;
    int r = 0;
    cJSON_ArrayForEach(x, cJSON_GetObjectItemCaseSensitive(root, "packages")) {
        const cJSON *i = cJSON_GetObjectItemCaseSensitive(x, "id"), *v = cJSON_GetObjectItemCaseSensitive(x, "version"),
                    *st = cJSON_GetObjectItemCaseSensitive(x, "state");
        if (cJSON_IsString(i) && cJSON_IsString(v) && cJSON_IsString(st) && !strcmp(i->valuestring, id) && !strcmp(v->valuestring, ver))
            r = !strcmp(st->valuestring, state);
    }
    cJSON_Delete(root);
    bbf_free(j);
    return r;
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
/* CR-C-06: every holder pins an installed package through the verified path */
static int pin_pkg(ws *w, const char *id, const char *ver, char out[37]) {
    bbf_error e;
    char tmp[37];
    return bbf_pin_add_verified(w->s, &w->sc, "workspace", w->id, id, ver, out ? out : tmp, &e);
}
static int pin(ws *w, const char *ver, char out[37]) { return pin_pkg(w, "qa.font", ver, out); }
/* legacy v1.2.0 entry: documented compatibility observation only */
static int pin_legacy(ws *w, const char *ver, char out[37]) {
    bbf_error e;
    char tmp[37];
    return bbf_pin_add(w->s, &w->sc, "workspace", w->id, "qa.font", ver, out ? out : tmp, &e);
}
/* public REQ D-10 reconciliation over one workspace's pin list; *report owned */
static int reconcile(bbf_pkgmgr *pm, ws *w, char **report) {
    bbf_error e;
    char *pins = bbf_pin_list_json(w->s, &w->sc, &e);
    int rc = pins ? bbf_pkg_reconcile_pins(pm, pins, report, &e) : BBF_E_INTERNAL;
    bbf_free(pins);
    return rc;
}
/* the stale entry of pin_id in a reconcile report: its reason, or "" when the pin is not stale */
static const char *stale_reason(const char *report, const char *pin_id, char *buf, size_t cap) {
    const char *p = report && pin_id && pin_id[0] ? strstr(report, pin_id) : NULL, *r, *end;
    buf[0] = 0;
    if (!p) return buf;
    end = strchr(p, '}');
    r = strstr(p, "\"reason\":\"");
    if (r && end && r < end) {
        size_t n;
        r += 10;
        n = strcspn(r, "\"");
        if (n >= cap) n = cap - 1;
        memcpy(buf, r, n); buf[n] = 0;
    }
    return buf;
}
/* unreleased + released_reason of one pin in the list */
static int pin_row(ws *w, const char *pin_id, int *unreleased, char *reason, size_t cap) {
    bbf_error e;
    char *j = bbf_pin_list_json(w->s, &w->sc, &e);
    const char *p = j && pin_id && pin_id[0] ? strstr(j, pin_id) : NULL, *a, *b;
    int found = 0;
    if (reason) reason[0] = 0;
    if (p) {
        char obj[1024];
        size_t len;
        a = p; while (a > j && *a != '{') a--;
        b = strchr(p, '}');
        if (b) {
            len = (size_t)(b - a + 1) < sizeof obj ? (size_t)(b - a + 1) : sizeof obj - 1;
            memcpy(obj, a, len); obj[len] = 0;
            found = 1;
            if (unreleased) *unreleased = has(obj, "\"released_ms\":null");
            if (reason) { const char *r = strstr(obj, "\"released_reason\":\""); if (r) { size_t n; r += 19; n = strcspn(r, "\""); if (n >= cap) n = cap - 1; memcpy(reason, r, n); reason[n] = 0; } }
        }
    }
    bbf_free(j);
    return found;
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
/* RR-18: an unscoped bbf_pkg_pin from another handle between R1 and R2 */
static bbf_pkgmgr *g_hook_pm;
static int g_hook_pkpin = -999;
static void after_fence_pkg(void *user, const char *id, const char *ver) {
    bbf_error e;
    (void)user;
    if (g_hook_pm) g_hook_pkpin = bbf_pkg_pin(g_hook_pm, "qa-race", id, ver, &e);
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
    snprintf(g_scr, sizeof g_scr, "%s/scratch-packages", g_root); snprintf(g_scrt, sizeof g_scrt, "%s/scratch-temp", g_root);
    qa_mkdir(g_pk); qa_mkdir(g_tmp); qa_mkdir(g_user); qa_mkdir(g_bk); qa_mkdir(g_stmp); qa_mkdir(g_repo); qa_mkdir(g_scr); qa_mkdir(g_scrt);
    memset(&g_scfg, 0, sizeof g_scfg);
    g_scfg.abi = 1; g_scfg.size = (uint32_t)sizeof g_scfg; g_scfg.user_root = g_user; g_scfg.backups_root = g_bk; g_scfg.temp_root = g_stmp;
    key_make(&g_kd, "test-e-qa-reg", 0x61);
    memset(&w1, 0, sizeof w1); memset(&w2, 0, sizeof w2);

    /* ---- RR-01 legacy import + legacy journal recovery against REAL storage */
    {
        char leftover[900], jj[2400];
        char *man0 = NULL; size_t mn0 = 0;
        int fx;
        snprintf(p, sizeof p, "%s/registry.json", g_pk);
        {   /* bb.old 2.0.0: VALID fixture-signed installation (adoption must succeed once trust is available);
             * bb.bad 1.0.0: malformed manifest "{}" (negative control: DEFINITIVELY INVALID, independent of trust) */
            const char *lit = "{\"schema\":1,\"catalog_serial\":5,\"packages\":{\"bb.old\":{\"active\":\"2.0.0\",\"previous\":\"1.0.0\",\"floor\":\"2.0.0\","
                              "\"versions\":{\"2.0.0\":{\"state\":\"installed\"}}},"
                              "\"bb.bad\":{\"active\":\"1.0.0\",\"previous\":null,\"floor\":\"1.0.0\",\"versions\":{\"1.0.0\":{\"state\":\"installed\"}}}},"
                              "\"pins\":[],\"revoked_keys\":[]}";
            wbytes(p, lit, strlen(lit));
        }
        fx = store_valid_pkg("bb.old", "2.0.0");
        qa_expect("RR-01-FX", fx, "fixture: bb.old@2.0.0 installed by D in a scratch root (fixture-signed) and placed as the legacy store entry");
        snprintf(p, sizeof p, "%s/store/bb.old/2.0.0/manifest.json", g_pk);
        man0 = qa_read(p, &mn0);
        snprintf(p, sizeof p, "%s/store/bb.bad/1.0.0", g_pk); bbf_mkdirs(p);
        snprintf(p, sizeof p, "%s/store/bb.bad/1.0.0/manifest.json", g_pk); wbytes(p, "{}", 2);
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
        pm = open_pm_raw(&e);   /* F-39: NO trust key at open */
        if (!pm) { qa_gate("RR-01c", e.code ? e.code : BBF_E_INTERNAL, "bbf_pkg_open over real packages.db (trust not ready)", "RR-02..RR-19"); return qa_end(); }
        s = reg_json(0, NULL);
        {
            char *lj = NULL, *man1 = NULL; size_t ln = 0, mn1 = 0;
            int act0, mo0, mb0, bad_broken, bad_act;
            snprintf(p, sizeof p, "%s/journal.json", g_pk);
            bbf_read_file(p, &lj, &ln);
            snprintf(p, sizeof p, "%s/packages.db", g_pk);
            v[0] = 0;
            act0 = bbf_pkg_active(pm, "bb.old", v, sizeof v, NULL, 0);
            mo0 = member("bb.old", "2.0.0"); mb0 = member("bb.bad", "1.0.0");
            qa_expect("RR-01c", has(bbf_pkg_recovery_report(pm), "legacy journal recovered") && bbf_exists(leftover) != 1 && lj && !strcmp(lj, "[]") &&
                      bbf_exists(p) == 1 && has(s, "bb.old") && has(s, "registry_format"),
                      "legacy journal recovered, interrupted install rolled back, registry.json imported into packages.db");
            {
                char mp[900];
                snprintf(mp, sizeof mp, "%s/store/bb.old/2.0.0/manifest.json", g_pk);
                man1 = qa_read(mp, &mn1);
            }
            qa_expect("RR-01d", act0 != 1 && list_state(pm, "bb.old", "2.0.0", "verification_pending") && !list_state(pm, "bb.old", "2.0.0", "broken") &&
                      mo0 == BBF_E_STATE && man0 && man1 && mn0 == mn1 && !memcmp(man0, man1, mn0) && store_dir_exists("bb.old", "2.0.0"),
                      "F-39 at adoption: intact bb.old@2.0.0 with no trust key -> INDETERMINATE: not active (%d), verification_pending, never broken, files untouched, membership INVALID (%s)",
                      act0, bbf_status_name(mo0));
            bad_act = bbf_pkg_active(pm, "bb.bad", v, sizeof v, NULL, 0);
            bad_broken = list_state(pm, "bb.bad", "1.0.0", "broken");
            qa_expect("RR-01e", bad_act != 1 && bad_broken && !list_state(pm, "bb.bad", "1.0.0", "verification_pending"),
                      "negative control: malformed manifest bb.bad@1.0.0 is DEFINITIVELY INVALID even without trust: broken, not active (%d), never pending (membership %s)",
                      bad_act, bbf_status_name(mb0));
            st = bbf_pkg_trust_add(pm, g_kd.id, g_kd.pub, "data", &e);
            v[0] = 0;
            act0 = bbf_pkg_active(pm, "bb.old", v, sizeof v, NULL, 0);
            mo0 = member("bb.old", "2.0.0"); mb0 = member("bb.bad", "1.0.0");
            qa_expect("RR-01f", st == BBF_OK && act0 == 1 && !strcmp(v, "2.0.0") && mo0 == 1 && mb0 == 0 && list_state(pm, "bb.bad", "1.0.0", "broken"),
                      "F-39: after bbf_pkg_trust_add verification completes: bb.old active %s, member %d; membership VALID, bb.bad not a member (%d)", v, mo0, mb0);
            bbf_free(lj); free(man1);
        }
        free(man0);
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
        v[0] = 0;
        st = pm && bbf_pkg_active(pm, "bb.old", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "2.0.0") && member("bb.old", "2.0.0") == 1;
        memset(&inf, 0, sizeof inf); inf.abi = 1; inf.size = (uint32_t)sizeof inf;
        bbf_pkg_close(pm);
        r = bbf_pkgreg_open(g_pk, &inf, &e);
        qa_expect("RR-02", st && r && inf.legacy_imported == 0 && has(inf.report, "diverg"), "D11-8: a later registry.json is never re-imported; divergence reported (%s)", inf.report);
        bbf_pkgreg_close(r);
    }
    pm = open_pm(&e);
    if (!pm) { qa_gate("RR-03", e.code ? e.code : BBF_E_INTERNAL, "reopen", "RR-03..RR-19"); return qa_end(); }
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
        qa_expect("RR-03", a == BBF_OK && b == BBF_OK && c == BBF_OK && r1 > r0 && before && after && n1 == n2 && !memcmp(before, after, n1) && clean_reg() &&
                  member("qa.font", "1.0.0") == 1 && member("qa.font", "1.1.0") == 1 && member("qa.keep", "1.0.0") == 1,
                  "imports commit to packages.db (rev %lld -> %lld); registry.json never written; journal and fences empty (%s %s %s)",
                  (long long)r0, (long long)r1, bbf_status_name(a), bbf_status_name(b), bbf_status_name(c));
        bbf_free(before); bbf_free(after);
    }
    snprintf(p, sizeof p, "%s/registry-backup.db", g_root);
    {
        bbf_pkgreg *r = bbf_pkgreg_open(g_pk, NULL, &e);
        st = r ? bbf_pkgreg_backup(r, p, &e) : (e.code ? e.code : BBF_E_INTERNAL);
        bbf_pkgreg_close(r);
    }
    qa_expect("RR-03b", st == BBF_OK, "public bbf_pkgreg_backup of packages.db (%s)", bbf_status_name(st));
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
        bbf_store_config other = g_scfg;
        int b2 = bbf_pkg_bind_storage(pm, &g_scfg, &e), b3 = bbf_pkg_bind_storage(pm, &g_scfg, &e), b4;
        other.user_root = g_bk;
        b4 = bbf_pkg_bind_storage(pm, &other, &e);
        qa_expect("RR-05b", st == BBF_OK && b2 == BBF_OK && b3 == BBF_OK && b4 == BBF_E_STATE,
                  "REQ D-09 public: bbf_pkgreg_bind_storage %s, bbf_pkg_bind_storage %s, identical rebind %s, different roots %s",
                  bbf_status_name(st), bbf_status_name(b2), bbf_status_name(b3), bbf_status_name(b4));
    }
    /* ---- RR-06 referenced version (D11-1, R2 > 0) */
    st = ws_open(&w1, 1);
    if (st != BBF_OK) { qa_gate("RR-06", st, "workspace", "RR-06..RR-19"); bbf_pkg_close(pm); return qa_end(); }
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
    /* ---- RR-09 CR-C-06: pin of a version removed BEFORE the call (fence already retired) */
    {
        char pid[37], lid[37], why[64], rsn[64];
        char *rep = NULL;
        int a, l, rc, unrel = -1, found;
        memset(pid, 'x', sizeof pid);
        a = pin(&w1, "1.0.0", pid);
        found = pin_row(&w1, pid, &unrel, rsn, sizeof rsn);
        qa_expect("CR-C-06", a == BBF_E_STATE && pid[0] == 0 && member("qa.font", "1.0.0") == 0 && !found,
                  "bbf_pin_add_verified of a fully removed version refused (%s), out id cleared, no unreleased pin", bbf_status_name(a));
        /* documented compatibility behaviour: the legacy v1.2.0 entry keeps its fence-only guarantee */
        lid[0] = 0;
        l = pin_legacy(&w1, "1.0.0", lid);
        rc = reconcile(pm, &w1, &rep);
        stale_reason(rep, lid, why, sizeof why);
        printf("   observation CR-C-06-legacy: bbf_pin_add of the removed version -> %s (v1.2.0 compatibility; verified path refuses)\n", bbf_status_name(l));
        qa_expect("RR-09", rc == BBF_OK && (l != BBF_OK || !strcmp(why, "not_installed")),
                  "D11-9 public bbf_pkg_reconcile_pins: a legacy pin to the removed version is reported not_installed (%s; %s)", why, rep ? rep : "-");
        if (l == BBF_OK) {
            pin_row(&w1, lid, &unrel, rsn, sizeof rsn);
            qa_expect("RR-09b", unrel == 1, "reconciliation is pure classification: the stale pin is still unreleased until the holder decides");
            bbf_pin_release(w1.s, &w1.sc, lid, &e);
        }
        bbf_free(rep);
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
        rs = reg_restore(p, &e);
        qa_expect("RR-12", rs == BBF_E_STATE && fenced("qa.font", "2.5.0") == 1, "D11-7: packages.db restore refused while a removal is open (%s)", bbf_status_name(rs));
        pm = open_pm(&e);
        if (pm) bbf_pkg_bind_storage(pm, &g_scfg, &e);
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
        {
            char *rep = NULL, why[64];
            int rc = reconcile(pm, &w1, &rep);
            stale_reason(rep, pid, why, sizeof why);
            qa_expect("RR-16b", rc == BBF_OK && why[0] == 0 && rep && !has(rep, "\"ok\":0"),
                      "public reconciliation: the restored pin of installed qa.font@3.3.0 is ok, not stale (%s)", rep ? rep : "-");
            bbf_free(rep);
        }
    }
    /* ---- RR-17 packages.db restore: exclusive, incarnation, three-valued post-restore verification (F-39, CR3-02) */
    {
        bbf_pkgreg *held;
        int busy, rs, kp, ka, mk, vp, lp, unrel = -1;
        char tamper[900], keep_pin[37], why[64], rsn[64], *rep = NULL;
        char *kman0 = NULL, *kman1 = NULL; size_t kn0 = 0, kn1 = 0;
        kp = pin_pkg(&w1, "qa.keep", "1.0.0", keep_pin);   /* a verified holder of an intact package, before the restore */
        bbf_pkg_close(pm);
        held = bbf_pkgreg_open(g_pk, NULL, &e);
        snprintf(p, sizeof p, "%s/registry-backup.db", g_root);
        busy = reg_restore(p, &e);
        bbf_pkgreg_close(held);
        qa_expect("RR-17a", held && busy != BBF_OK, "public bbf_pkg_registry_restore refused while another registry handle is open (%s)", bbf_status_name(busy));
        snprintf(tamper, sizeof tamper, "%s/store/qa.font/1.1.0/payload/fonts/a.txt", g_pk);
        if (bbf_exists(tamper) != 1) printf("   note RR-17: tamper target %s not found; layout differs\n", tamper);
        wbytes(tamper, "evil", 4);
        snprintf(tamper, sizeof tamper, "%s/store/qa.keep/1.0.0/payload/fonts/a.txt", g_pk);
        kman0 = qa_read(tamper, &kn0);
        rs = reg_restore(p, &e);
        pm = open_pm_raw(&e);   /* trust NOT ready when the verify-required marker is processed */
        if (!pm) { qa_gate("RR-17b", e.code ? e.code : BBF_E_INTERNAL, "bbf_pkg_open after restore without trust (CR3-02: the handle must be returned)", "RR-17b..RR-19"); ws_close(&w1); return qa_end(); }
        bbf_pkg_bind_storage(pm, &g_scfg, &e);
        v[0] = 0;
        qa_expect("RR-17b", rs == BBF_OK && kp == BBF_OK && !(bbf_pkg_active(pm, "qa.font", v, sizeof v, NULL, 0) == 1 && !strcmp(v, "1.1.0")) &&
                  list_state(pm, "qa.font", "1.1.0", "broken") && member("qa.font", "1.1.0") != 1,
                  "restored registry: tampered qa.font@1.1.0 DEFINITIVELY INVALID without trust: never active, broken (%s)", bbf_pkg_recovery_report(pm));
        kman1 = qa_read(tamper, &kn1);
        ka = bbf_pkg_active(pm, "qa.keep", v, sizeof v, NULL, 0);
        mk = member("qa.keep", "1.0.0");
        qa_expect("RR-17c", ka != 1 && list_state(pm, "qa.keep", "1.0.0", "verification_pending") && !list_state(pm, "qa.keep", "1.0.0", "broken") &&
                  mk == BBF_E_STATE && kman0 && kman1 && kn0 == kn1 && !memcmp(kman0, kman1, kn0),
                  "F-39: intact qa.keep@1.0.0 with no trust key -> INDETERMINATE: not active (%d), verification_pending, never broken, files untouched, set INVALID (%s)",
                  ka, bbf_status_name(mk));
        /* verification_pending is NOT a stale pin, and nothing new can be pinned while pending */
        rs = reconcile(pm, &w1, &rep);
        stale_reason(rep, keep_pin, why, sizeof why);
        pin_row(&w1, keep_pin, &unrel, rsn, sizeof rsn);
        qa_expect("RR-17d", rs == BBF_OK && !strcmp(why, "verification_pending") && unrel == 1,
                  "reconciliation reports the existing qa.keep pin as verification_pending (not not_installed/broken) and releases nothing (%s; unreleased %d)",
                  why[0] ? why : "ok", unrel);
        bbf_free(rep); rep = NULL;
        {
            char np[37];
            np[0] = 'x';
            vp = pin_pkg(&w1, "qa.keep", "1.0.0", np);
            lp = bbf_pkg_pin(pm, "qa-project", "qa.keep", "1.0.0", &e);
            qa_expect("RR-17e", vp == BBF_E_STATE && np[0] == 0 && lp != BBF_OK,
                      "while pending: bbf_pin_add_verified refused (%s), unscoped bbf_pkg_pin refused (%s)", bbf_status_name(vp), bbf_status_name(lp));
        }
        st = bbf_pkg_trust_add(pm, g_kd.id, g_kd.pub, "data", &e);
        v[0] = 0;
        ka = bbf_pkg_active(pm, "qa.keep", v, sizeof v, NULL, 0);
        mk = member("qa.keep", "1.0.0");
        rs = reconcile(pm, &w1, &rep);
        stale_reason(rep, keep_pin, why, sizeof why);
        qa_expect("RR-17f", st == BBF_OK && ka == 1 && !strcmp(v, "1.0.0") && mk == 1 && member("qa.font", "1.1.0") == 0 && member("qa.font", "1.0.0") == 0 &&
                  has(bbf_pkg_recovery_report(pm), "post-restore verification done") && rs == BBF_OK && why[0] == 0,
                  "after bbf_pkg_trust_add verification completes: qa.keep active and a member, set VALID, broken versions not members, existing pin ok (%s)",
                  bbf_pkg_recovery_report(pm));
        {
            char np[37];
            vp = pin_pkg(&w1, "qa.keep", "1.0.0", np);
            qa_expect("RR-17g", vp == BBF_OK, "after verification a verified pin of qa.keep@1.0.0 succeeds (%s)", bbf_status_name(vp));
            if (vp == BBF_OK) bbf_pin_release(w1.s, &w1.sc, np, &e);
        }
        if (kp == BBF_OK) bbf_pin_release(w1.s, &w1.sc, keep_pin, &e);
        bbf_free(rep); free(kman0); free(kman1);
    }
    /* ---- RR-18 unscoped bbf_pkg_pin (registry-local pins) vs removal from ANOTHER package-manager handle */
    {
        bbf_pkgmgr *pm2 = open_pm(&e);
        int a, b, r2, r3, ip;
        char *doc;
        if (pm2) bbf_pkg_bind_storage(pm2, &g_scfg, &e);
        a = import(pm, "qa.font", "4.0.0"); b = a == BBF_OK ? import(pm, "qa.font", "4.1.0") : a;   /* 4.0.0 not active */
        bbf_pkg_close(pm2); pm2 = open_pm(&e);   /* pm2 sees the installs */
        if (pm2) bbf_pkg_bind_storage(pm2, &g_scfg, &e);
        g_hook_pm = pm; g_hook_pkpin = -999;
        if (pm2) bbf_pkg__test_after_fence(pm2, after_fence_pkg, NULL);
        r2 = pm2 ? bbf_pkg_remove(pm2, "qa.font", "4.0.0", 0, NULL, 0, &e) : BBF_E_INTERNAL;
        if (pm2) bbf_pkg__test_after_fence(pm2, NULL, NULL);
        g_hook_pm = NULL;
        doc = reg_json(0, NULL);
        qa_expect("RR-18a", a == BBF_OK && b == BBF_OK && g_hook_pkpin != BBF_OK && g_hook_pkpin != -999 && r2 == BBF_OK &&
                  !store_dir_exists("qa.font", "4.0.0") && member("qa.font", "4.0.0") == 0 && !has(doc, "qa-race") && clean_reg(),
                  "bbf_pkg_pin from a stale handle between R1 (fence + membership removal) and R2: refused (%s), removal completes (%s), no registry-local pin left",
                  bbf_status_name(g_hook_pkpin), bbf_status_name(r2));
        bbf_free(doc);
        /* the opposite order: a registry-local pin committed first keeps the version (removal from the other handle refused) */
        bbf_pkg_close(pm); pm = open_pm(&e);   /* pm2's removal advanced the revision (RR-04: a caller reopens) */
        if (pm) bbf_pkg_bind_storage(pm, &g_scfg, &e);
        if (!pm) { ws_close(&w1); return qa_end(); }
        ip = import(pm, "qa.font", "4.2.0");
        if (ip == BBF_OK) ip = import(pm, "qa.font", "4.3.0");   /* 4.2.0 not active */
        bbf_pkg_close(pm2); pm2 = open_pm(&e);
        if (pm2) bbf_pkg_bind_storage(pm2, &g_scfg, &e);
        a = bbf_pkg_pin(pm, "qa-race", "qa.font", "4.2.0", &e);
        r3 = pm2 ? bbf_pkg_remove(pm2, "qa.font", "4.2.0", 0, NULL, 0, &e) : BBF_E_INTERNAL;
        printf("   observation RR-18b: removal from the handle opened before the pin -> %s\n", bbf_status_name(r3));
        bbf_pkg_close(pm2); pm2 = open_pm(&e);   /* a fresh handle that sees the pin: it must still refuse */
        if (pm2) bbf_pkg_bind_storage(pm2, &g_scfg, &e);
        r3 = pm2 ? bbf_pkg_remove(pm2, "qa.font", "4.2.0", 0, NULL, 0, &e) : BBF_E_INTERNAL;
        qa_expect("RR-18b", ip == BBF_OK && a == BBF_OK && r3 != BBF_OK && r3 != BBF_E_CONFLICT && store_dir_exists("qa.font", "4.2.0") && member("qa.font", "4.2.0") == 1 && clean_reg(),
                  "a committed bbf_pkg_pin keeps the version: removal from another handle refused (%s: %s), files and membership kept (import %s, pin %s, member %d)",
                  bbf_status_name(r3), e.message, bbf_status_name(ip), bbf_status_name(a), member("qa.font", "4.2.0"));
        /* a pin after an external membership/document event fails on CAS or the fresh membership read, never on stale state */
        bbf_pkg_close(pm2);
        bbf_pkg_close(pm); pm = open_pm(&e);
        if (pm) bbf_pkg_bind_storage(pm, &g_scfg, &e);
        pm2 = open_pm(&e);
        if (pm2) bbf_pkg_bind_storage(pm2, &g_scfg, &e);
        r2 = pm2 ? bbf_pkg_remove(pm2, "qa.font", "4.1.0", 0, NULL, 0, &e) : BBF_E_INTERNAL;   /* 4.1.0 is previous, unpinned */
        a = pm ? bbf_pkg_pin(pm, "qa-race2", "qa.font", "4.1.0", &e) : BBF_E_INTERNAL;           /* pm's document predates the removal */
        doc = reg_json(0, NULL);
        qa_expect("RR-18c", (r2 != BBF_OK || (a != BBF_OK && !has(doc, "qa-race2") && member("qa.font", "4.1.0") == 0)),
                  "pin from a handle whose document predates another handle's removal: removal %s, pin %s, no pin to a non-member", bbf_status_name(r2), bbf_status_name(a));
        bbf_free(doc);
        bbf_pkg_close(pm2);
        if (!pm) { ws_close(&w1); return qa_end(); }
    }
    /* ---- RR-19 (S19 / CR3-01 / CR3-04) a packages.db with a NEWER schema is refused byte-for-byte; the run is quarantined */
    {
        char db[900], wal[900], *b0 = NULL, *b1 = NULL;
        size_t n0 = 0, n1 = 0;
        int ro, po, pv, rj0, rj1, unrel_before = 0, unrel_after = 0;
        char np[37], rjp[900];
        bbf_pkgreg *r;
        bbf_pkgmgr *q;
        bbf_pkg_close(pm); pm = NULL;
        snprintf(db, sizeof db, "%s/packages.db", g_pk);
        snprintf(wal, sizeof wal, "%s/packages.db-wal", g_pk);
        snprintf(rjp, sizeof rjp, "%s/registry.json", g_pk);
        b0 = qa_read(db, &n0);
        if (!b0 || n0 < 100 || wal_nonempty(wal)) {
            qa_fail("RR-19", "setup: packages.db unreadable or WAL not checkpointed after the last close (%lu bytes)", (unsigned long)n0);
        } else {
            unsigned char *u = (unsigned char *)b0;
            char *orig = (char *)malloc(n0);
            memcpy(orig, b0, n0);
            u[60] = 0; u[61] = 0; u[62] = 0; u[63] = 99;          /* SQLite header: user_version = 99 */
            wbytes(db, b0, n0);
            free(b0); b0 = qa_read(db, &n0);
            rj0 = bbf_exists(rjp);
            verified_pins(&w1, "4.2.0", &unrel_before);
            r = bbf_pkgreg_open(g_pk, NULL, &e); ro = r ? BBF_OK : e.code; bbf_pkgreg_close(r);
            q = open_pm(&e); po = q ? BBF_OK : e.code; bbf_pkg_close(q);
            np[0] = 'x';
            pv = pin(&w1, "4.2.0", np);
            verified_pins(&w1, "4.2.0", &unrel_after);
            b1 = qa_read(db, &n1);
            rj1 = bbf_exists(rjp);
            qa_expect("RR-19", ro == BBF_E_INCOMPATIBLE && po != BBF_OK && pv != BBF_OK && np[0] == 0 && unrel_after == unrel_before &&
                      b1 && n1 == n0 && !memcmp(b0, b1, n0) && rj0 == rj1,
                      "newer-schema packages.db: storage %s, package manager open %s (quarantined, no JSON fallback), verified pin %s, file byte-identical",
                      bbf_status_name(ro), bbf_status_name(po), bbf_status_name(pv));
            wbytes(db, orig, n0);
            free(orig);
        }
        free(b0); free(b1);
        pm = open_pm(&e);
        qa_expect("RR-19b", pm != NULL && member("qa.font", "4.2.0") == 1, "the original packages.db opens again unchanged after the refusal");
    }
    bbf_pkg_close(pm);
    ws_close(&w1);
    return qa_end();
}
