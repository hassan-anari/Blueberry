/* B-UI: route registry generated from NAVIGATION_ROUTING.json, navigation, history, restoration. Owner: B-UI. */
#include "bb_ui_core.h"
#include "bbf_check.h"
#include <stdio.h>
#include <string.h>

int main(void) {
    bb_router r;
    bb_location loc;
    bbf_error e;
    bbf_route_info info;
    int i, avail = 0, tabs[16], n;
    char buf[256];
    const char *params[] = { "0b8c6f8e-2d1c-4a7e-9a8f-1c2d3e4f5a6b" };

    CHECK_EQ_INT(BB_SCREEN_COUNT, 46);
    CHECK_EQ_INT(BB_OVERLAY_COUNT, 11);
    CHECK_EQ_INT(BB_SIDEBAR_COUNT, 17);
    bb_router_init(&r, BBF_LOCALE_EN);
    CHECK(!strcmp(bb_router_current(&r)->path, "home"));
    CHECK(!strcmp(bb_router_active_nav(&r), "home"));

    /* every canonical ID is unique, findable and every pattern matches itself back to the same screen */
    for (i = 0; i < BB_ROUTE_TOTAL; i++) {
        CHECK_EQ_INT(bb_router_find_id(bb_router_id(i)), i);
        BBF_STRUCT_INIT_HEADER(info, bbf_route_info, 1);
        CHECK_EQ_INT(bb_router_route_info(&r, i, &info), BBF_OK);
        if (info.state == BBF_ROUTE_AVAILABLE) avail++;
        CHECK(info.state == BBF_ROUTE_AVAILABLE || info.state == BBF_ROUTE_NOT_IMPLEMENTED);
        if (i < BB_SCREEN_COUNT) {
            CHECK_EQ_INT(bb_router_match(bb_router_pattern(i), &loc), BBF_OK);
            CHECK_EQ_INT(loc.index, i);
        }
    }
    /* honest availability: Overview, General & appearance, Packages & resources and Updates & diagnostics (pages that
     * state when their service is unavailable), search, job center, resource install and the internal showcase */
    /* PH04-AB-INT02 (IP-2): the available set is the integrated feature set, listed once and derived here: Foundation
     * pages + Phase 03 AUTH-01..03, PH03-W01 Content (PLAN-01, PLAN-04), PH03-W03-A Calendar (PLAN-02), Phase 04
     * Agent (AGENT-01), PH03-W05 Brand (BRAND-01, AUTH-04), PH04-DISC-I01 Discovery (DISC-01..03), PH08-ANL-I01 Analytics (ANL-01..03), PH03-W06 Plan Builder (PLAN-03). A feature landing or
     * leaving changes this list, never a bare count. */
    {
        static const char *const integrated[] = { "HOME-01", "SET-01", "SET-02", "SET-05", "OV-02", "OV-03", "OV-05",
                                                  "AUTH-01", "AUTH-02", "AUTH-03", "PLAN-01", "PLAN-04", "PLAN-02",
                                                  "AGENT-01", "BRAND-01", "AUTH-04", "DISC-01", "DISC-02", "DISC-03", "ANL-01", "ANL-02", "ANL-03", "SOC-02", "SOC-03", "LIB-01",
                                                  "PLAN-03" /* PH03-W06-I01 Plan Builder */ };
        int k, n_int = (int)(sizeof integrated / sizeof integrated[0]);
        for (k = 0; k < n_int; k++) {
            CHECK(bb_router_find_id(integrated[k]) >= 0);
            if (bb_router_find_id(integrated[k]) >= 0) CHECK_EQ_INT(r.state[bb_router_find_id(integrated[k])], BBF_ROUTE_AVAILABLE);
        }
        {   int n_eng = 0;   /* engineering configurations only: each adds exactly its own routes */
#ifdef BB_ENG_MEDIA_WORKFLOW
            /* PH06-MA-I01: + MEDIA-01, MEDIA-02 */
            CHECK_EQ_INT(r.state[bb_router_find_id("MEDIA-01")], BBF_ROUTE_AVAILABLE);
            CHECK_EQ_INT(r.state[bb_router_find_id("MEDIA-02")], BBF_ROUTE_AVAILABLE);
            n_eng += 2;
#else
            CHECK_EQ_INT(r.state[bb_router_find_id("MEDIA-01")], BBF_ROUTE_NOT_IMPLEMENTED);
#endif
#ifdef BB_ENG_SUBTITLE_STUDIO
            /* PH06-SS-I01: + SUB-01, SUB-02, SUB-04 */
            CHECK_EQ_INT(r.state[bb_router_find_id("SUB-01")], BBF_ROUTE_AVAILABLE);
            CHECK_EQ_INT(r.state[bb_router_find_id("SUB-02")], BBF_ROUTE_AVAILABLE);
            CHECK_EQ_INT(r.state[bb_router_find_id("SUB-04")], BBF_ROUTE_AVAILABLE);
            n_eng += 3;
#endif
#ifdef BB_ENG_DIRECTOR_STUDIO
            /* PH05-DS-I01: + DIR-03 (BB-PRODUCT-I01 integrated configuration: all three modules side by side) */
            CHECK_EQ_INT(r.state[bb_router_find_id("DIR-03")], BBF_ROUTE_AVAILABLE);
            n_eng += 1;
#endif
            CHECK_EQ_INT(avail, n_int + n_eng);   /* = 26 in the product configuration (Discovery, Analytics, Publishing SOC-02/03, PLAN-03): nothing else is AVAILABLE */
        }
    }
    CHECK_EQ_INT(r.state[bb_router_find_id("BRAND-02")], BBF_ROUTE_NOT_IMPLEMENTED);
    CHECK_EQ_INT(r.state[bb_router_find_id("BRAND-04")], BBF_ROUTE_NOT_IMPLEMENTED);
    CHECK_EQ_INT(r.state[bb_router_find_id("PLAN-01")], BBF_ROUTE_AVAILABLE);
    CHECK_EQ_INT(r.state[bb_router_find_id("PLAN-04")], BBF_ROUTE_AVAILABLE);
    CHECK_EQ_INT(r.state[bb_router_find_id("PLAN-02")], BBF_ROUTE_AVAILABLE);   /* PH03-W03-A Calendar */
    CHECK_EQ_INT(r.state[bb_router_find_id("PLAN-03")], BBF_ROUTE_AVAILABLE);   /* PH03-W06-I01 Plan Builder */
    CHECK_EQ_INT(r.state[bb_router_find_id("SET-02")], BBF_ROUTE_AVAILABLE);
    CHECK_EQ_INT(r.state[bb_router_find_id("SET-05")], BBF_ROUTE_AVAILABLE);
    CHECK_EQ_INT(r.state[bb_router_find_id("OV-05")], BBF_ROUTE_AVAILABLE);
    CHECK_EQ_INT(r.state[bb_router_find_id("SET-03")], BBF_ROUTE_NOT_IMPLEMENTED);
    CHECK_EQ_INT(r.state[bb_router_find_id("HOME-01")], BBF_ROUTE_AVAILABLE);
    CHECK_EQ_INT(r.state[bb_router_find_id("SET-01")], BBF_ROUTE_AVAILABLE);
#ifndef BB_ENG_DIRECTOR_STUDIO
    CHECK_EQ_INT(r.state[bb_router_find_id("DIR-03")], BBF_ROUTE_NOT_IMPLEMENTED);
#endif
    CHECK_EQ_INT(r.state[bb_router_find_id("OV-01")], BBF_ROUTE_NOT_IMPLEMENTED);

    /* sidebar targets are registered routes; the V2 editor is disabled and has no route */
    for (i = 0; i < BB_SIDEBAR_COUNT; i++) {
        if (bb_gen_sidebar[i].disabled) { CHECK(!strcmp(bb_gen_sidebar[i].key, "editor") && !*bb_gen_sidebar[i].target); continue; }
        CHECK_EQ_INT(bb_router_match(bb_gen_sidebar[i].target, &loc), BBF_OK);
    }

    /* parameters, context and parent-module active state */
    CHECK_EQ_INT(bb_router_navigate_id(&r, "PLAN-04", params, 1, &e), BBF_OK);
    loc = *bb_router_current(&r);
    CHECK(!strcmp(loc.path, "work/content/0b8c6f8e-2d1c-4a7e-9a8f-1c2d3e4f5a6b"));
    CHECK(loc.nparams == 1 && !strcmp(loc.key[0], "id") && !strcmp(loc.val[0], params[0]) && !loc.missing_context);
    CHECK(!strcmp(bb_router_active_nav(&r), "board"));
    CHECK_EQ_INT(bb_router_navigate_path(&r, "director/c1/scene/s2", &e), BBF_OK);
    CHECK(!strcmp(bb_router_id(bb_router_current(&r)->index), "DIR-03"));
    CHECK(!strcmp(bb_router_current(&r)->val[1], "s2"));
    CHECK(!strcmp(bb_router_active_nav(&r), "director"));
    /* missing context is flagged, never guessed */
    CHECK_EQ_INT(bb_router_navigate_id(&r, "DIR-01", NULL, 0, &e), BBF_OK);
    CHECK(bb_router_current(&r)->missing_context);
    /* invalid paths and parameter injection are rejected */
    CHECK_EQ_INT(bb_router_navigate_path(&r, "nope", &e), BBF_E_NOT_FOUND);
    CHECK_EQ_INT(bb_router_navigate_path(&r, "work/content/../x", &e), BBF_E_NOT_FOUND);
    CHECK_EQ_INT(bb_router_navigate_path(&r, "work/content/a b", &e), BBF_E_NOT_FOUND);
    CHECK_EQ_INT(bb_router_navigate_path(&r, "", &e), BBF_E_NOT_FOUND);
    CHECK_EQ_INT(bb_router_navigate_id(&r, "XX-99", NULL, 0, &e), BBF_E_NOT_FOUND);

    /* back / forward policy: no duplicates, forward branch dropped on new navigation */
    CHECK_EQ_INT(r.count, 4);
    bb_router_navigate_path(&r, bb_router_current(&r)->path, &e);
    CHECK_EQ_INT(r.count, 4);
    CHECK(bb_router_back(&r) && !strcmp(bb_router_id(bb_router_current(&r)->index), "DIR-03"));
    CHECK(bb_router_back(&r) && bb_router_back(&r) && !bb_router_back(&r));
    CHECK(!strcmp(bb_router_current(&r)->path, "home"));
    CHECK(bb_router_forward(&r));
    bb_router_navigate_id(&r, "SET-01", NULL, 0, &e);
    CHECK(!bb_router_forward(&r) && r.count == 3);

    /* overlays open over the current screen and are not history entries */
    CHECK_EQ_INT(bb_router_navigate_id(&r, "OV-03", NULL, 0, &e), BBF_OK);
    CHECK(r.open_overlays == (1u << 2) && r.count == 3);
    bb_router_overlay_close(&r, "OV-03");
    CHECK(r.open_overlays == 0);
    CHECK_EQ_INT(bb_router_overlay_open(&r, "OV-12", &e), BBF_E_NOT_FOUND);

    /* settings module tab rail: SET-01..SET-05 in design order */
    n = bb_router_tabs(bb_router_find_id("SET-01"), tabs, 16);
    CHECK_EQ_INT(n, 5);
    CHECK(n == 5 && !strcmp(bb_router_id(tabs[0]), "SET-01") && !strcmp(bb_router_id(tabs[4]), "SET-05"));
    n = bb_router_tabs(bb_router_find_id("PLAN-04"), tabs, 16);   /* detail screen keeps its module rail */
    CHECK(n >= 3);

    /* bounded history */
    for (i = 0; i < 200; i++) {
        snprintf(buf, sizeof buf, "work/content/c%d", i);
        bb_router_navigate_path(&r, buf, &e);
    }
    CHECK_EQ_INT(r.count, BB_HISTORY_MAX);
    CHECK(!strcmp(bb_router_current(&r)->path, "work/content/c199"));

    /* state restoration keeps the locale and route; corrupt state opens Overview and says so */
    r.locale = BBF_LOCALE_FA;
    bb_router_navigate_path(&r, "subtitles/sp1/export", &e);
    bb_router_save(&r, buf, sizeof buf);
    CHECK(!strcmp(buf, "bb-route/1|fa|/subtitles/sp1/export"));   /* leading '/' (C's ui.route rule) */
    {
        bb_router q;
        bb_router_init(&q, BBF_LOCALE_EN);
        /* REQ-5 review: only an AVAILABLE screen is restored, anything else opens Overview. SUB-04 is the saved route here:
         * NOT_IMPLEMENTED in the product configuration (Overview), AVAILABLE in the Subtitle Studio engineering configuration
         * (restored as saved). PH06-MS-INT02 MS-O1: the expectation follows the screen's state in the configuration under test. */
#ifdef BB_ENG_SUBTITLE_STUDIO
        CHECK_EQ_INT(bb_router_restore(&q, buf, &e), BBF_OK);
        CHECK(q.locale == BBF_LOCALE_FA && !strcmp(bb_router_current(&q)->path, "subtitles/sp1/export"));
        CHECK(!strcmp(bb_router_id(bb_router_current(&q)->index), "SUB-04"));
#else
        CHECK_EQ_INT(bb_router_restore(&q, buf, &e), BBF_E_FORMAT);
        CHECK(!strcmp(bb_router_current(&q)->path, "home"));
#endif
        /* a screen NOT_IMPLEMENTED in every configuration (SET-03) is never restored: Overview instead */
        CHECK_EQ_INT(r.state[bb_router_find_id("SET-03")], BBF_ROUTE_NOT_IMPLEMENTED);
        CHECK_EQ_INT(bb_router_restore(&q, "bb-route/1|fa|/settings/storage", &e), BBF_E_FORMAT);
        CHECK(!strcmp(bb_router_current(&q)->path, "home"));
        CHECK_EQ_INT(bb_router_restore(&q, "bb-route/1|fa|settings/general", &e), BBF_OK);
        CHECK_EQ_INT(bb_router_restore(&q, "bb-route/1|fa|/settings/general", &e), BBF_OK);
        CHECK(q.locale == BBF_LOCALE_FA && !strcmp(bb_router_id(bb_router_current(&q)->index), "SET-01"));
        CHECK_EQ_INT(bb_router_restore(&q, "bb-route/2|fa|home", &e), BBF_E_FORMAT);
        CHECK(!strcmp(bb_router_current(&q)->path, "home"));
        CHECK_EQ_INT(bb_router_restore(&q, "bb-route/1|de|home", &e), BBF_E_FORMAT);
        CHECK_EQ_INT(bb_router_restore(&q, "bb-route/1|en|director/:id/script", &e), BBF_E_FORMAT);
        CHECK_EQ_INT(bb_router_restore(&q, NULL, &e), BBF_E_FORMAT);
    }

    /* contract view: overlays exposed as overlay/<id>, struct header checked */
    BBF_STRUCT_INIT_HEADER(info, bbf_route_info, 1);
    CHECK_EQ_INT(bb_router_route_info(&r, bb_router_find_id("OV-05"), &info), BBF_OK);
    CHECK(!strcmp(info.route, "overlay/OV-05") && !strcmp(info.id, "OV-05"));
    info.size = 4;
    CHECK_EQ_INT(bb_router_route_info(&r, 0, &info), BBF_E_ARG);

    /* search over localised titles */
    n = bb_router_search(BBF_LOCALE_EN, "studio", tabs, 16);
    CHECK(n >= 1);
    n = bb_router_search(BBF_LOCALE_FA, "\xD8\xAA\xD9\x82\xD9\x88\xDB\x8C\xD9\x85", tabs, 16);   /* "تقویم" */
    CHECK(n == 1 && !strcmp(bb_router_id(tabs[0]), "PLAN-02"));
    return CHECK_DONE("test_ui_router");
}
