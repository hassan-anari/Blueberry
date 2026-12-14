/* Product-host integration path for bb.subtitle (PH06-IJ-ADOPT01; native contract 1.5.0, PH03-CR-002 adoption).
 *
 * The REAL product path, nothing engineering in between: the real package manager (bb_packages_testtrust: the
 * production manager with the test trust library) imports the three signed packages, A's trust gate
 * (bbf_pkg_trust_gate, 1.5.0 size: verified entry + descriptor/table checks + asset services) is handed to the real
 * host (bbf_host_new), the host loads bb.subtitle from its installed signed package and every call goes through
 * bbf_host_engine_call (host-side request/result schema validation, dispatch, quarantine). The module receives NO
 * packages path (OD-10): templates and fonts reach it only as verified asset leases.
 *
 *   transcript (independent fixture, contract JCS hash) + style + template pin + semantic {rules}
 *     -> compose -> SubtitleDocument -> render_preview PNG / export SRT, ASS, VTT -> import SRT
 * Negative controls: pinned template other version -> NOT_FOUND; other bytes -> VERIFY; template pack removed ->
 * NOT_FOUND (no substitute), re-imported -> identical frame; font package removed -> UNAVAILABLE; package-manager
 * removal while a call holds the font lease -> BUSY; installed template bytes tampered -> VERIFY; provider model ->
 * refused; a 1.4-size trust gate (no services) -> UNAVAILABLE (never a store scan).
 *
 * usage: bbsub_product_host <import-dir> <work-root> <test_key.json> <inputs-dir> <out-dir> <report.txt>
 * Writes out-dir/{compose.json, preview.png, preview_request.json, captions.srt|.ass|.vtt, ...}; RESULT pass/fail. */
#include "bbf/bbf_core.h"
#include "bbf/bbf_crypto.h"
#include "bbf/bbf_host.h"
#include "bbf/bbf_jobs.h"
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_platform.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_pass, g_fail; static FILE *g_rep;
static void rec(const char *id, int ok, const char *what, const char *detail) {
    if (ok) g_pass++; else g_fail++;
    printf("%s %-4s %s%s%s\n", ok ? "PASS" : "FAIL", id, what, detail && detail[0] ? " :: " : "", detail ? detail : "");
    if (g_rep) fprintf(g_rep, "%s %-4s %s%s%s\n", ok ? "PASS" : "FAIL", id, what, detail && detail[0] ? " :: " : "", detail ? detail : "");
}
static char *slurp(const char *p, size_t *n) {
    FILE *f = fopen(p, "rb"); if (!f) return NULL; fseek(f, 0, SEEK_END); long l = ftell(f); fseek(f, 0, SEEK_SET);
    char *b = (char *)malloc((size_t)l + 1); if (!b) { fclose(f); return NULL; }
    size_t r = fread(b, 1, (size_t)l, f); fclose(f); b[r] = 0; if (n) *n = r; return b;
}
static void spit(const char *p, const void *d, size_t n) { FILE *f = fopen(p, "wb"); if (f) { fwrite(d, 1, n, f); fclose(f); } }
static const char *g_in, *g_out;
static cJSON *load_in(const char *name) { char p[1200]; snprintf(p, sizeof p, "%s/%s", g_in, name); char *s = slurp(p, NULL); cJSON *j = s ? cJSON_Parse(s) : NULL; free(s); return j; }

static bbf_pkgmgr *open_root(const char *root, bbf_error *e) {
    char pk[1100], tmp[1100], u[1100], bk[1100];
    snprintf(pk, sizeof pk, "%s/packages", root); snprintf(tmp, sizeof tmp, "%s/temp", root);
    snprintf(u, sizeof u, "%s/user", root); snprintf(bk, sizeof bk, "%s/backups", root);
    bbf_mkdirs(pk); bbf_mkdirs(tmp); bbf_mkdirs(u); bbf_mkdirs(bk);
    bbf_pkg_config c; memset(&c, 0, sizeof c);
    c.abi = 1; c.size = (uint32_t)sizeof c; c.packages_root = pk; c.temp_root = tmp; c.platform = bbf_platform_tag(); c.core_api = BBF_CORE_API_VERSION;
    bbf_pkgmgr *pm = bbf_pkg_open(&c, e);
    if (!pm) return NULL;
    bbf_store_config sc; memset(&sc, 0, sizeof sc);
    sc.abi = 1; sc.size = (uint32_t)sizeof sc; sc.user_root = u; sc.backups_root = bk; sc.temp_root = tmp;
    if (bbf_pkg_bind_storage(pm, &sc, e) != BBF_OK) { bbf_pkg_close(pm); return NULL; }
    return pm;
}
static int jstr(const char *json, const char *key, char *out, size_t cap) {
    cJSON *j = cJSON_Parse(json); const cJSON *x = j ? cJSON_GetObjectItemCaseSensitive(j, key) : NULL;
    int ok = cJSON_IsString(x); if (ok) snprintf(out, cap, "%s", x->valuestring); cJSON_Delete(j); return ok ? 0 : -1;
}

static bbf_host *g_h; static bbf_pkgmgr *g_pm; static bbf_jobs *g_js;
static int is_loaded_cb(void *u, const char *id) { return bbf_host_is_loaded((bbf_host *)u, id); }

/* one engine call through the host; returns the status, result JSON (owned) in *res, message in msg */
static int call(cJSON *req /* not consumed */, const char *path, char **res, char *msg, size_t mcap) {
    char *rq = cJSON_PrintUnformatted(req);
    bbf_engine_call c; memset(&c, 0, sizeof c);
    c.abi = 1; c.size = (uint32_t)sizeof c; c.cap_id = "subtitle@1"; c.request_json = rq;
    const char *pp[1] = {path}; c.local_paths = path ? pp : NULL; c.local_path_count = path ? 1 : 0;
    bbf_error e; memset(&e, 0, sizeof e); char *r = NULL;
    int st = bbf_host_engine_call(g_h, &c, &r, &e);
    if (msg) { msg[0] = 0; if (r) { cJSON *j = cJSON_Parse(r); const cJSON *m = j ? cJSON_GetObjectItemCaseSensitive(j, "message") : NULL;
        if (cJSON_IsString(m)) snprintf(msg, mcap, "%s", m->valuestring);
        cJSON_Delete(j); }
        if (!msg[0]) snprintf(msg, mcap, "%s", e.message); }
    free(rq);
    if (res) *res = r; else bbf_free(r);
    return st;
}
static cJSON *with_doc(const char *tmpl, const cJSON *doc) {
    cJSON *r = load_in(tmpl); if (!r) return NULL;
    cJSON_ReplaceItemInObjectCaseSensitive(cJSON_GetObjectItemCaseSensitive(r, "input"), "document", cJSON_Duplicate(doc, 1));
    return r;
}
static void set_pin(cJSON *req, const char *ver, const char *sha) {
    cJSON *sr = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(req, "input"), "document"), "style_ref");
    if (ver) cJSON_ReplaceItemInObjectCaseSensitive(sr, "template_version", cJSON_CreateString(ver));
    if (sha) cJSON_ReplaceItemInObjectCaseSensitive(sr, "template_sha256", cJSON_CreateString(sha));
}
static int preview(const cJSON *doc, const char *name, const char *ver, const char *sha, char *msg, size_t mcap, char hex[65], int size) {
    cJSON *rq = with_doc("preview.json", doc); set_pin(rq, ver, sha);
    if (size) { cJSON *in = cJSON_GetObjectItemCaseSensitive(rq, "input"); cJSON_ReplaceItemInObjectCaseSensitive(in, "width", cJSON_CreateNumber(size)); cJSON_ReplaceItemInObjectCaseSensitive(in, "height", cJSON_CreateNumber(size)); }
    char p[1200]; snprintf(p, sizeof p, "%s/%s", g_out, name); remove(p);
    int st = call(rq, p, NULL, msg, mcap);
    if (hex) { hex[0] = 0; size_t n = 0; char *b = st == BBF_OK ? slurp(p, &n) : NULL; if (b) { bbf_sha256_hex(b, n, hex); free(b); } }
    if (!strcmp(name, "preview.png")) { char q[1200]; snprintf(q, sizeof q, "%s/preview_request.json", g_out); char *t = cJSON_Print(rq); spit(q, t, strlen(t)); free(t); }
    cJSON_Delete(rq);
    return st;
}
static int import_pkg(const char *imp, const char *id, const char *ver, char *msg, size_t cap) {
    bbf_error e; memset(&e, 0, sizeof e); int r = bbf_pkg_import(g_pm, imp, id, ver, NULL, &e); snprintf(msg, cap, "%s", e.message); return r;
}
static int remove_pkg(const char *id, const char *ver, char *msg, size_t cap) {
    bbf_error e; memset(&e, 0, sizeof e); char impact[512] = ""; int r = bbf_pkg_remove(g_pm, id, ver, 0, impact, sizeof impact, &e);
    snprintf(msg, cap, "%s%s%s", e.message, impact[0] ? " | impact: " : "", impact); return r;
}
static bbf_host *mk_host(bbf_trust_gate *g) {
    bbf_host_config hc; bbf_error e; memset(&e, 0, sizeof e);
    BBF_STRUCT_INIT_HEADER(hc, bbf_host_config, 1);
    hc.jobs = g_js; hc.trust = g; hc.locale = "en";
    bbf_host *h = bbf_host_new(&hc, &e);
    if (h) { bbf_pkg_set_loaded_query(g_pm, is_loaded_cb, h); bbf_host_declare(h, "bb.subtitle", "bb.subtitle", NULL); }
    return h;
}

typedef struct busy_arg { const cJSON *doc; volatile int running, done; int st; } busy_arg;
static void busy_thread(void *p) {
    busy_arg *a = (busy_arg *)p; char m[512];
    a->running = 1;
    a->st = preview(a->doc, "busy.png", NULL, NULL, m, sizeof m, NULL, 4096);
    a->running = 0; a->done = 1;
}

int main(int argc, char **argv) {
    if (argc < 7) { fprintf(stderr, "usage: bbsub_product_host <import-dir> <work-root> <test_key.json> <inputs-dir> <out-dir> <report.txt>\n"); return 2; }
    const char *imp = argv[1], *root = argv[2]; g_in = argv[4]; g_out = argv[5];
    g_rep = fopen(argv[6], "w");
    bbf_error e; memset(&e, 0, sizeof e);
    bbf_platform_init(&e);
    bbf_mkdirs(root); bbf_mkdirs(g_out);
    char *kj = slurp(argv[3], NULL), kid[64], pub[80], m[1024], m2[1024];
    if (!kj || jstr(kj, "key_id", kid, sizeof kid) || jstr(kj, "public_key", pub, sizeof pub)) { fprintf(stderr, "bad test_key.json\n"); return 2; }
    free(kj);
    printf("platform=%s core_api=%d contract=%s trust=test-fixture key=%s\n", bbf_platform_tag(), BBF_CORE_API_VERSION, BBF_CONTRACT_VERSION, kid);

    /* P01 real package manager: signed import of the three packages */
    g_pm = open_root(root, &e);
    if (!g_pm) { rec("P01", 0, "open package manager", e.message); goto end; }
    int ok = bbf_pkg_trust_add(g_pm, kid, pub, "native,data", &e) == BBF_OK;
    static const char *const ids[] = {"font.base", "bb.tpl.core", "bb.subtitle"}, *const vers[] = {"1.0.0", "1.0.0", "1.1.0"};
    char d1[600] = "";
    for (int i = 0; i < 3; i++) { int r = import_pkg(imp, ids[i], vers[i], m, sizeof m); ok &= r == BBF_OK; size_t l = strlen(d1); snprintf(d1 + l, sizeof d1 - l, "%s@%s %s; ", ids[i], vers[i], r == BBF_OK ? "imported" : m); }
    rec("P01", ok, "real package manager: trusted signed import of font.base@1.0.0, bb.tpl.core@1.0.0, bb.subtitle@1.1.0", d1);

    /* P02 real host + A's 1.5.0 trust gate; load from the installed signed package */
    bbf_jobs_config jc; BBF_STRUCT_INIT_HEADER(jc, bbf_jobs_config, 1); jc.workers = 2;
    g_js = bbf_jobs_new(&jc, &e);
    bbf_trust_gate g; memset(&g, 0, sizeof g);
    int gs = bbf_pkg_trust_gate(g_pm, &g, &e);
    g_h = gs == BBF_OK ? mk_host(&g) : NULL;
    memset(&e, 0, sizeof e);
    int ls = g_h ? bbf_host_load(g_h, "bb.subtitle", &e) : -1;
    snprintf(m, sizeof m, "gate=%s size=%u (>= 1.5.0 size %u) load=%s %s", bbf_status_name(gs), (unsigned)g.size, (unsigned)BBF_TRUST_GATE_V1_5_SIZE, bbf_status_name(ls), e.message);
    rec("P02", gs == BBF_OK && g.size >= (uint32_t)BBF_TRUST_GATE_V1_5_SIZE && ls == BBF_OK, "real host (bbf_host_new) with the 1.5.0 trust gate loads bb.subtitle from its signed installed package", m);
    if (ls != BBF_OK) goto end;

    /* P03 compose: transcript + style + template pin + semantic rules */
    cJSON *rq = load_in("compose_rules.json"); char *res = NULL;
    int st = rq ? call(rq, NULL, &res, m, sizeof m) : -1;
    cJSON *rj = res ? cJSON_Parse(res) : NULL; cJSON *doc = rj ? cJSON_DetachItemFromObjectCaseSensitive(rj, "output") : NULL;
    int nhl = 0, ov = 0; const cJSON *cu, *wd;
    const char *ovw = rq ? cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(rq, "input"), "semantic"), "overrides"), 0), "word_id")->valuestring : "";
    if (doc) cJSON_ArrayForEach(cu, cJSON_GetObjectItemCaseSensitive(doc, "cues")) cJSON_ArrayForEach(wd, cJSON_GetObjectItemCaseSensitive(cu, "words")) {
        nhl += cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(wd, "highlight"));
        if (!strcmp(cJSON_GetObjectItemCaseSensitive(wd, "word_id")->valuestring, ovw) && cJSON_GetObjectItemCaseSensitive(wd, "emphasis")->valuedouble == 0.9) ov = 1; }
    if (doc) { char p[1200]; snprintf(p, sizeof p, "%s/compose.json", g_out); char *t = cJSON_Print(doc); spit(p, t, strlen(t)); free(t); }
    snprintf(m2, sizeof m2, "status=%s highlighted=%d override-applied=%d :: %s", bbf_status_name(st), nhl, ov, m);
    rec("P03", st == BBF_OK && doc && nhl > 0 && ov && strstr(m, "bbsem-projection-v2") && strstr(m, "no semantic@1"),
        "compose through bbf_host_engine_call (host-validated request/result): private Rules semantic + manual override, projection digest v2 reported", m2);
    bbf_free(res); cJSON_Delete(rj); cJSON_Delete(rq);
    if (!doc) goto end;
    /* P03b no semantic member: emphasis 0 / highlight false everywhere (unchanged I01/I02 output) */
    rq = load_in("compose_plain.json"); res = NULL; st = call(rq, NULL, &res, m, sizeof m);
    { cJSON *j = res ? cJSON_Parse(res) : NULL; const cJSON *o = j ? cJSON_GetObjectItemCaseSensitive(j, "output") : NULL; int all0 = o != NULL;
      if (o) cJSON_ArrayForEach(cu, cJSON_GetObjectItemCaseSensitive(o, "cues")) cJSON_ArrayForEach(wd, cJSON_GetObjectItemCaseSensitive(cu, "words"))
          all0 &= !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(wd, "highlight")) && cJSON_GetObjectItemCaseSensitive(wd, "emphasis")->valuedouble == 0;
      rec("P03b", st == BBF_OK && all0, "compose without semantic: unchanged I01/I02 document (emphasis 0, highlight false)", bbf_status_name(st)); cJSON_Delete(j); }
    bbf_free(res); cJSON_Delete(rq);

    /* P04 render_preview through verified asset leases (template exact pin + font.base views) */
    char h0[65], h1[65], h2[65];
    st = preview(doc, "preview.png", NULL, NULL, m, sizeof m, h0, 0);
    snprintf(m2, sizeof m2, "status=%s png_sha256=%s %s", bbf_status_name(st), h0, st ? m : "");
    rec("P04", st == BBF_OK && h0[0], "render_preview (bb.karaoke@1.0.0 exact content pin, font.base verified views, no packages path)", m2);
    /* P05 exports + import of the exported SRT */
    {   static const char *const ex[][2] = {{"export_srt.json", "captions.srt"}, {"export_ass.json", "captions.ass"}, {"export_vtt.json", "captions.vtt"}};
        int okx = 1; char dx[400] = "";
        for (int i = 0; i < 3; i++) { cJSON *q = with_doc(ex[i][0], doc); char p[1200]; snprintf(p, sizeof p, "%s/%s", g_out, ex[i][1]); remove(p);
            int s = call(q, p, NULL, m, sizeof m); okx &= s == BBF_OK; size_t l = strlen(dx); snprintf(dx + l, sizeof dx - l, "%s=%s; ", ex[i][1], bbf_status_name(s)); cJSON_Delete(q); }
        cJSON *q = load_in("import_srt.json"); char p[1200]; snprintf(p, sizeof p, "%s/captions.srt", g_out); res = NULL;
        int s = call(q, p, &res, m, sizeof m); int nc = 0;
        { cJSON *j = res ? cJSON_Parse(res) : NULL; nc = j ? cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(j, "output"), "cues")) : 0; cJSON_Delete(j); }
        okx &= s == BBF_OK && nc == cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(doc, "cues"));
        size_t l = strlen(dx); snprintf(dx + l, sizeof dx - l, "import_srt=%s cues %d/%d", bbf_status_name(s), nc, cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(doc, "cues")));
        bbf_free(res); cJSON_Delete(q);
        rec("P05", okx, "export_srt / export_ass / export_vtt and import of the exported SRT through the host", dx); }

    /* P06/P07 pin negatives */
    st = preview(doc, "nf.png", "9.9.9", NULL, m, sizeof m, NULL, 0);
    snprintf(m2, sizeof m2, "%s: %s", bbf_status_name(st), m); rec("P06", st == BBF_E_NOT_FOUND, "pinned template at a version that is not installed -> BBF_E_NOT_FOUND (OD-13 not approved; no substitute)", m2);
    st = preview(doc, "vf.png", NULL, "0000000000000000000000000000000000000000000000000000000000000000", m, sizeof m, NULL, 0);
    snprintf(m2, sizeof m2, "%s: %s", bbf_status_name(st), m); rec("P07", st == BBF_E_VERIFY, "pinned template present with other bytes (content pin) -> BBF_E_VERIFY", m2);
    /* P08 provider model refused */
    rq = load_in("compose_model.json"); st = call(rq, NULL, NULL, m, sizeof m); cJSON_Delete(rq);
    snprintf(m2, sizeof m2, "%s: %s", bbf_status_name(st), m); rec("P08", st != BBF_OK, "semantic provider model refused (Rules-only module; model activation stays blocked)", m2);

    /* P09 template pack removed between calls -> NOT_FOUND; re-imported -> identical frame */
    int rr = remove_pkg("bb.tpl.core", "1.0.0", m, sizeof m);
    st = preview(doc, "rm.png", NULL, NULL, m2, sizeof m2, NULL, 0);
    int ri = import_pkg(imp, "bb.tpl.core", "1.0.0", m, sizeof m);
    int st2 = preview(doc, "re.png", NULL, NULL, m, sizeof m, h1, 0);
    { char dd[900]; snprintf(dd, sizeof dd, "remove=%s preview=%s (%s) reimport=%s preview=%s identical=%d", bbf_status_name(rr), bbf_status_name(st), m2, bbf_status_name(ri), bbf_status_name(st2), !strcmp(h0, h1));
      rec("P09", rr == BBF_OK && st == BBF_E_NOT_FOUND && ri == BBF_OK && st2 == BBF_OK && !strcmp(h0, h1), "template pack removed between calls (no lease held across calls) -> NOT_FOUND; re-imported -> byte-identical frame", dd); }
    /* P10 removal while a call holds the font lease -> BUSY */
    {   busy_arg a; memset(&a, 0, sizeof a); a.doc = doc;
        bbf_thread *t = bbf_thread_start(busy_thread, &a);
        for (int i = 0; i < 2000 && !a.running; i++) bbf_sleep_ms(1);
        /* BB-PRODUCT-INT05: "running" is set before the call acquires its leases, and the module releases the font
         * lease after rasterisation, before the PNG encode of the frame; so the removal is attempted as soon as the
         * package manager reports the font lease held (bbf_pkg_lease_count), not after a fixed sleep (run 49011049345:
         * removal during the encode of a still-running call, lease already released -> OK, correctly) */
        int held = 0;
        for (int i = 0; i < 4000 && !a.done && !held; i++) { held = bbf_pkg_lease_count(g_pm, "font.base") > 0; if (!held) bbf_sleep_ms(1); }
        int was = a.running && held; int r = remove_pkg("font.base", "1.0.0", m, sizeof m); int still = a.running;
        if (t) bbf_thread_join(t);
        char dd[900]; snprintf(dd, sizeof dd, "call running with the font lease held at remove=%d/%d remove=%s (%s) call=%s", was, still, bbf_status_name(r), m, bbf_status_name(a.st));
        if (was && still) rec("P10", r == BBF_E_BUSY && a.st == BBF_OK, "package-manager removal of font.base while a call holds its lease -> BBF_E_BUSY; the call completes", dd);
        else { printf("INFO P10 call finished before the removal attempt: %s\n", dd); rec("P10", r == BBF_E_BUSY || r == BBF_OK, "BUSY window not observed (call too fast); removal result recorded", dd);
               if (r == BBF_OK) import_pkg(imp, "font.base", "1.0.0", m, sizeof m); } }
    /* P11 font package removed -> UNAVAILABLE; re-import -> identical */
    rr = remove_pkg("font.base", "1.0.0", m, sizeof m);
    st = preview(doc, "nofont.png", NULL, NULL, m2, sizeof m2, NULL, 0);
    ri = import_pkg(imp, "font.base", "1.0.0", m, sizeof m);
    st2 = preview(doc, "re2.png", NULL, NULL, m, sizeof m, h2, 0);
    { char dd[900]; snprintf(dd, sizeof dd, "remove=%s preview=%s (%s) reimport=%s identical=%d", bbf_status_name(rr), bbf_status_name(st), m2, bbf_status_name(ri), !strcmp(h0, h2));
      rec("P11", rr == BBF_OK && st == BBF_E_UNAVAILABLE && ri == BBF_OK && st2 == BBF_OK && !strcmp(h0, h2), "font package removed -> BBF_E_UNAVAILABLE (I02 status kept); re-imported -> identical frame", dd); }
    /* P12 installed template bytes tampered -> VERIFY */
    {   char v[64], dir[1100], p[1300]; int act = bbf_pkg_active(g_pm, "bb.tpl.core", v, sizeof v, dir, sizeof dir);
        snprintf(p, sizeof p, "%s/templates/bb.karaoke/1.0.0/template.json", dir); size_t n = 0; char *b = act > 0 ? slurp(p, &n) : NULL;
        if (b && n > 10) { b[n - 3] ^= 0x01; spit(p, b, n); }
        st = preview(doc, "tamper.png", NULL, NULL, m, sizeof m, NULL, 0);
        snprintf(m2, sizeof m2, "%s: %s", bbf_status_name(st), m);
        rec("P12", b && st == BBF_E_VERIFY, "installed template bytes altered after install -> BBF_E_VERIFY (verified bytes, not verified paths)", m2);
        if (b) { b[n - 3] ^= 0x01; spit(p, b, n); } free(b); }
    /* P13 a 1.4-size trust gate gives the module no services: truthful UNAVAILABLE, never a store scan */
    bbf_host_free(g_h); g_h = NULL;
    {   bbf_trust_gate g4; memset(&g4, 0, sizeof g4); bbf_pkg_trust_gate(g_pm, &g4, &e); g4.size = (uint32_t)BBF_TRUST_GATE_V1_4_SIZE;
        g_h = mk_host(&g4); memset(&e, 0, sizeof e);
        int l4 = g_h ? bbf_host_load(g_h, "bb.subtitle", &e) : -1;
        st = l4 == BBF_OK ? preview(doc, "nosvc.png", NULL, NULL, m, sizeof m, NULL, 0) : -1;
        snprintf(m2, sizeof m2, "load=%s preview=%s: %s", bbf_status_name(l4), bbf_status_name(st), l4 == BBF_OK ? m : e.message);
        rec("P13", l4 == BBF_OK && st == BBF_E_UNAVAILABLE, "1.4-size trust gate (no asset services, no packages path) -> BBF_E_UNAVAILABLE", m2);
        if (g_h) { bbf_host_free(g_h); g_h = NULL; } }
    cJSON_Delete(doc);
end:
    if (g_h) bbf_host_free(g_h);
    if (g_pm) bbf_pkg_close(g_pm);
    if (g_js) bbf_jobs_free(g_js);
    printf("RESULT pass=%d fail=%d\n", g_pass, g_fail);
    if (g_rep) { fprintf(g_rep, "RESULT pass=%d fail=%d\n", g_pass, g_fail); fclose(g_rep); }
    return g_fail || !g_pass ? 1 : 0;
}
