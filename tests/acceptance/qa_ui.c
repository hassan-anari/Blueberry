/* E-QA UI contract (BB-CORE-005): route registry covers exactly the frozen 46 desktop screens + 11 overlay families,
 * route strings match NAVIGATION_ROUTING.json, disabled V2/Future entries are not routable, external surfaces are not
 * in the shell, every route state is a truthful enum value, navigation of unknown routes fails. Also guards the
 * frozen routing JSON against drift. Visual/IME/DPI/UIA checks are manual or G2 native runs (not in this suite). */
#include "qa.h"
#include "bbf/bbf_ui.h"
#include "bbf/bbf_crypto.h"
#include "qa_routes_expected.h"

#ifndef QA_SOURCE_DIR
#define QA_SOURCE_DIR "."
#endif

int main(void) {
    bbf_error e; bbf_ui *ui; bbf_ui_services svc; int i, n;
    qa_begin("ui");
    {
        char p[1024]; size_t len = 0; char *d; char hx[65];
        snprintf(p, sizeof p, "%s/docs/design/navigation/NAVIGATION_ROUTING.json", QA_SOURCE_DIR);
        d = qa_read(p, &len);
        qa_expect("FRZ-01", d && bbf_sha256_hex(d, len, hx) == BBF_OK && strcmp(hx, QA_ROUTING_JSON_SHA256) == 0,
                  "frozen NAVIGATION_ROUTING.json unchanged (sha256 %s)", d ? hx : "unreadable");
        free(d);
        qa_expect("FRZ-02", QA_N_SCREENS == 46 && QA_N_OVERLAYS == 11 && QA_N_EXTERNAL == 4 && QA_N_DISABLED == 2, "frozen counts 46/11/4/2");
    }
    memset(&svc, 0, sizeof svc); svc.abi = 1; svc.size = (uint32_t)sizeof svc;
    qa_expect("UI-00", bbf_ui_route_count(NULL) <= 0 && bbf_ui_navigate(NULL, "HOME-01", &e) != BBF_OK, "NULL ui handle safe");
    ui = bbf_ui_new(&svc, &e);
    if (!ui) { qa_gate("UI-01", e.code == BBF_OK ? BBF_E_INTERNAL : e.code, "bbf_ui_new (headless, no services)", "UI-02..UI-08 route registry"); return qa_end(); }
    qa_pass("UI-01", "UI created headless without host/settings (degrades truthfully)");
    n = bbf_ui_route_count(ui);
    {
        int found_s = 0, found_o = 0, bad_state = 0, unknown = 0, dup = 0, route_mismatch = 0, disabled_ok = 1, external = 0, k;
        bbf_route_info *ri = (bbf_route_info *)calloc((size_t)(n > 0 ? n : 1), sizeof *ri);
        for (i = 0; i < n; i++) { ri[i].abi = 1; ri[i].size = (uint32_t)sizeof ri[i]; bbf_ui_route_get(ui, i, &ri[i]); }
        for (i = 0; i < n; i++) {
            int known = 0;
            if (ri[i].state < BBF_ROUTE_NOT_IMPLEMENTED || ri[i].state > BBF_ROUTE_DISABLED) bad_state++;
            for (k = 0; k < i; k++) if (strcmp(ri[k].id, ri[i].id) == 0) dup++;
            for (k = 0; k < QA_N_SCREENS; k++) if (strcmp(qa_screens[k].id, ri[i].id) == 0) {
                known = 1; found_s++; if (strcmp(qa_screens[k].route, ri[i].route) != 0) { route_mismatch++; printf("   %s route %s != %s\n", ri[i].id, ri[i].route, qa_screens[k].route); } }
            for (k = 0; k < QA_N_OVERLAYS; k++) if (strcmp(qa_overlays[k], ri[i].id) == 0) { known = 1; found_o++; }
            for (k = 0; k < QA_N_DISABLED; k++) if (strcmp(qa_disabled[k], ri[i].id) == 0) { known = 1; if (ri[i].state != BBF_ROUTE_DISABLED) disabled_ok = 0; }
            for (k = 0; k < QA_N_EXTERNAL; k++) if (strcmp(qa_external[k], ri[i].id) == 0) external++;
            if (!known) { unknown++; printf("   unexpected route id %s\n", ri[i].id); }
        }
        qa_expect("UI-02", found_s == QA_N_SCREENS, "all 46 frozen desktop screen IDs registered (%d)", found_s);
        qa_expect("UI-03", found_o == QA_N_OVERLAYS, "all 11 overlay families registered (%d)", found_o);
        qa_expect("UI-04", dup == 0 && unknown == 0, "no duplicate or invented route IDs (dup=%d unknown=%d)", dup, unknown);
        qa_expect("UI-05", route_mismatch == 0, "route strings equal the frozen routing map");
        qa_expect("UI-06", bad_state == 0 && disabled_ok && external == 0, "states are valid enums; V2/Future entries DISABLED; WEB-* not in the shell");
        {
            int st = bbf_ui_navigate(ui, "NOPE-99", &e);
            qa_expect("UI-07", st == BBF_E_NOT_FOUND || st == BBF_E_ARG, "navigate to an unknown route fails (%s)", bbf_status_name(st));
            for (k = 0, st = BBF_OK; k < n; k++) if (ri[k].state == BBF_ROUTE_DISABLED) { st = bbf_ui_navigate(ui, ri[k].id, &e); break; }
            qa_expect("UI-08", k == n || st != BBF_OK, "a DISABLED entry is not navigable (%s)", bbf_status_name(st));
        }
        free(ri);
    }
    bbf_ui_free(ui);
    return qa_end();
}
