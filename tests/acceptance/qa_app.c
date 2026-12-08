/* E-QA composition root (BB-CORE-001/008, D02): headless start/stop, truthful service status, no network or optional
 * download at launch (counting transport), engineering identity, repeated init/shutdown (TB-007 smoke).
 * Contract: bbf_app.h, bbf_platform.h. */
#include "qa.h"
#include "bbf/bbf_app.h"
#include "bbf/bbf_platform.h"

static int net_calls;
static int cnt_dl(void *u, const char *url, const char *dst, int r, volatile int *c, void (*p)(void *, uint64_t, uint64_t), void *pu, bbf_error *err) {
    (void)u; (void)url; (void)dst; (void)r; (void)c; (void)p; (void)pu; (void)err; net_calls++; return BBF_E_NETWORK;
}
static int cnt_get(void *u, const char *url, size_t m, char **d, size_t *l, bbf_error *err) { (void)u; (void)url; (void)m; (void)d; (void)l; (void)err; net_calls++; return BBF_E_NETWORK; }

int main(void) {
    bbf_error e; bbf_app_config c; bbf_app *a; char root[512]; int i; bbf_transport t;
    qa_begin("app");
    if (qa_tmpdir(root, sizeof root, "app") != 0) { qa_fail("APP-00", "temp dir"); return qa_end(); }
    memset(&t, 0, sizeof t); t.abi = 1; t.size = (uint32_t)sizeof t; t.name = "qa-counting"; t.download = cnt_dl; t.get_small = cnt_get;
    bbf_net_set_transport(&t);
    memset(&c, 0, sizeof c); c.abi = 1; c.size = (uint32_t)sizeof c; c.data_root = root; c.headless = 1; c.locale = BBF_LOCALE_EN;
    a = bbf_app_init(&c, &e);
    if (!a) { qa_fail("APP-01", "bbf_app_init headless -> NULL (%s)", bbf_status_name(e.code)); return qa_end(); }
    qa_pass("APP-01", "headless composition root starts with an explicit data root");
    {
        int ok = 1, impl = 0, ni = 0;
        for (i = 0; i < BBF_SVC_COUNT; i++) {
            int s = bbf_app_service_status(a, i);
            printf("   %-9s %s\n", bbf_app_service_name(i) ? bbf_app_service_name(i) : "?", bbf_status_name(s));
            if (!bbf_status_is_valid(s) || s == BBF_CANCELLED) ok = 0;
            if (s == BBF_OK) impl++; else if (s == BBF_E_NOT_IMPLEMENTED || s == BBF_E_UNAVAILABLE) ni++;
        }
        qa_expect("APP-02", ok && bbf_app_service_status(a, BBF_SVC_PLATFORM) == BBF_OK, "every service reports a valid status; platform OK (%d OK, %d not implemented/unavailable)", impl, ni);
        qa_expect("APP-03", bbf_app_service_status(a, BBF_SVC_UI) != BBF_OK, "headless start does not claim a UI");
        qa_expect("APP-04", bbf_app_service_status(a, BBF_SVC_COUNT) != BBF_OK && bbf_app_service_status(a, -1) != BBF_OK, "out-of-range service never OK");
    }
    {
        const char *r = bbf_app_startup_report(a);
        qa_expect("APP-05", r && strstr(r, "ENGINEERING") != NULL, "startup report labels the engineering build");
    }
    {
        int st = bbf_app_run(a, &e);
        qa_expect("APP-06", st != BBF_OK, "run() in headless mode does not pretend to show a window (%s)", bbf_status_name(st));
    }
    bbf_app_shutdown(a);
    qa_expect("APP-07", net_calls == 0, "no network transfer at launch/shutdown (transport calls=%d)", net_calls);
    {
        double c0 = qa_cpu(); int ok = 1;
        for (i = 0; i < 50 && ok; i++) { a = bbf_app_init(&c, &e); if (!a) ok = 0; bbf_app_shutdown(a); }
        qa_expect("APP-08", ok && net_calls == 0, "50 init/shutdown cycles, no network (cpu %.3f s)", qa_cpu() - c0);
    }
    bbf_app_shutdown(NULL);
    bbf_net_set_transport(NULL);
    return qa_end();
}
