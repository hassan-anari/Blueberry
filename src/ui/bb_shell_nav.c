/* BB-PRODUCT-I01: exact content context across Planning, Director Studio, Media and Subtitle Studio (bb_nav.h). */
#include "bb_nav.h"
#include "bb_content.h"
#include "bb_services.h"
#include "bb_ui_kit.h"
#include "cJSON.h"
#include <stdio.h>
#include <string.h>

static struct { bb_nav_item item; uint64_t gen; double at; int valid; } g_cache;

const char *bb_nav_state_key(int state) {
    switch (state) {
    case BB_NAV_INVALID: return "nav.ctx.invalid";
    case BB_NAV_NO_SERVICE: return "nav.ctx.no_service";
    case BB_NAV_NOT_FOUND: return "nav.ctx.not_found";
    case BB_NAV_OTHER_SCOPE: return "nav.ctx.other_scope";
    case BB_NAV_DELETED: return "nav.ctx.deleted";
    case BB_NAV_ERROR: return "nav.ctx.error";
    default: return "";
    }
}

int bb_nav_resolve(const char *id, int force, bb_nav_item *out) {
    const bb_content_service *s;
    bbf_error e;
    bb_cnt_row row;
    char *j;
    uint64_t gen = bb_services_generation();
    double now = bbf_now();
    bb_nav_item it;
    memset(&it, 0, sizeof it);
    if (!id || !id[0]) { it.state = BB_NAV_NONE; goto done; }
    bbf_strlcpy(it.id, id, sizeof it.id);
    if (!bb_router_uuid_ok(id)) { it.state = BB_NAV_INVALID; goto done; }
    if (!force && g_cache.valid && g_cache.gen == gen && !strcmp(g_cache.item.id, id) && now - g_cache.at < 1.0) {
        if (out) *out = g_cache.item;
        return g_cache.item.state;
    }
    s = bb_content_svc();
    if (!s || !s->available) { it.state = BB_NAV_NO_SERVICE; goto store; }
    memset(&e, 0, sizeof e);
    j = bb_content_get_json(s, id, &e);   /* the Content Domain's scoped read: exactly this id, nothing else */
    if (!j) {
        it.state = e.code == BBF_E_NOT_FOUND ? BB_NAV_NOT_FOUND : e.code == BBF_E_FORBIDDEN ? BB_NAV_OTHER_SCOPE
                 : e.code == BBF_E_UNAVAILABLE || e.code == BBF_E_STATE ? BB_NAV_NO_SERVICE : BB_NAV_ERROR;
        goto store;
    }
    memset(&row, 0, sizeof row);
    if (bb_cnt_parse(j, &row) != 0) {
        /* a tombstone head carries no data: it is still exactly this item, deleted */
        cJSON *o = cJSON_Parse(j);
        const char *oid = o ? cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(o, "id")) : NULL;
        it.state = oid && !strcmp(oid, id) && cJSON_IsString(cJSON_GetObjectItemCaseSensitive(o, "deleted_at")) ? BB_NAV_DELETED : BB_NAV_ERROR;
        cJSON_Delete(o);
    } else if (strcmp(row.id, id)) it.state = BB_NAV_ERROR;   /* an answer about another id is no answer */
    else {
        it.state = row.deleted ? BB_NAV_DELETED : BB_NAV_LIVE;
        bbf_strlcpy(it.title, row.title, sizeof it.title);
        bbf_strlcpy(it.stage, row.stage, sizeof it.stage);
        it.rev = row.rev;
    }
    bbf_free(j);
store:
    g_cache.item = it; g_cache.gen = gen; g_cache.at = now; g_cache.valid = 1;
done:
    if (out) *out = it;
    return it.state;
}

const char *bb_nav_origin(const bb_location *loc) {
    if (!loc) return "";
    if (loc->cnt[0]) return loc->cnt;
    if (!strcmp(bb_router_id(loc->index), "DIR-03") && loc->nparams > 0 && bb_router_uuid_ok(loc->val[0])) return loc->val[0];
    return "";
}

int bb_nav_go(bb_shell *sh, const char *route_id, const char *const *params, int nparams) {
    bbf_error e;
    const bb_location *loc = bb_router_current(&sh->st->router);
    char cnt[37];
    memset(&e, 0, sizeof e);
    bbf_strlcpy(cnt, loc->cnt, sizeof cnt);   /* copied: navigation replaces the current entry */
    return bb_router_navigate_ctx(&sh->st->router, route_id, params, nparams, cnt, &e);
}

int bb_nav_to_content(bb_shell *sh, const char *id) {
    bbf_error e;
    const char *p[1];
    char cid[37];
    memset(&e, 0, sizeof e);
    if (!bb_router_uuid_ok(id)) return BBF_E_ARG;
    bbf_strlcpy(cid, id, sizeof cid);
    p[0] = cid;
    return bb_router_navigate_id(&sh->st->router, "PLAN-04", p, 1, &e);
}

int bb_nav_module_available(bb_shell *sh, const char *route_id) {
    int i = bb_router_find_id(route_id);
    return i >= 0 && sh->st->router.state[i] == BBF_ROUTE_AVAILABLE;
}

int bb_nav_context_bar(bb_shell *sh, const char *id) {
    cui_ctx *ui = sh->ui;
    bb_nav_item it;
    char line[700], cid[37];
    int st;
    if (!id || !id[0]) return BB_NAV_NONE;
    bbf_strlcpy(cid, id, sizeof cid);
    st = bb_nav_resolve(cid, 0, &it);
    cui_box(ui, .id = "nav-ctx", .width = CUI_FILL, .pad_x = 14, .pad_y = 8, .radius = 10, .bg = bb_c(sh, BB_ROLE_SURFACE), .border = 1,
            .border_color = bb_c(sh, st == BB_NAV_LIVE ? BB_ROLE_BORDER : BB_ROLE_WARNING)) {
        cui_row(ui, .gap = 10, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .wrap = true) {
            if (st == BB_NAV_LIVE) {
                snprintf(line, sizeof line, "%s %s", bb_t(sh, "nav.ctx.for"), it.title[0] ? it.title : bb_t(sh, "nav.ctx.untitled"));
                cui_icon(ui, CUI_ICON_FILE_TEXT, 16.0f, bb_c(sh, BB_ROLE_TEXT_SECONDARY));
                cui_text(ui, line, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .direction = CUI_DIRECTION_AUTO);
                bb_a11y(sh, 0, CUI_A11Y_TEXT, line, cid, 0u);
            } else {
                cui_icon(ui, CUI_ICON_CIRCLE_ALERT, 16.0f, bb_c(sh, BB_ROLE_WARNING));
                cui_text(ui, bb_t(sh, bb_nav_state_key(st)), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_GROW(1));
                bb_a11y(sh, 0, CUI_A11Y_TEXT, bb_t(sh, bb_nav_state_key(st)), cid, 0u);
            }
            cui_spacer(ui);
            if (st == BB_NAV_LIVE || st == BB_NAV_DELETED) {
                /* the exact item: its detail page states a deletion itself (nothing else is opened in its place) */
                if (cui_button(ui, bb_t(sh, "nav.ctx.back"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = bb_dir_icon(sh, BB_SEM_NAV_BACK)))
                    bb_nav_to_content(sh, cid);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "nav.ctx.back"), cid, 0u);
            } else {
                if (cui_button(ui, bb_t(sh, "cnt.to_board"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
                    bbf_error e;
                    bb_router_navigate_id(&sh->st->router, "PLAN-01", NULL, 0, &e);
                }
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.to_board"), "", 0u);
            }
        }
    }
    cui_gap(ui, 10);
    return st;
}
