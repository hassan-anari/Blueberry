/* Route registry, navigation history and state restoration (owner: B-UI).
 * The registry is generated from the frozen NAVIGATION_ROUTING.json: 46 desktop archetypes (canonical IDs and route
 * patterns), 11 overlay families, the 17-entry sidebar and each screen's parent module / secondary tab.
 * Index layout: 0..45 screens (design order), 46..56 overlays OV-01..OV-11, 57 the internal component showcase.
 * Implementation state is decided here, centrally and honestly: only what this build really implements is AVAILABLE. */
#include "bb_ui_core.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

/* Phase 03: AUTH-01 (account), AUTH-02 (recovery / session) and AUTH-03 (workspace chooser) are real pages that state
 * honestly which services this build has (bb_shell_workspace.c), like Packages and Updates */
static const char *const k_available[] = { "HOME-01", "SET-01", "SET-02", "SET-05", "OV-02", "OV-03", "OV-05",
                                           "AUTH-01", "AUTH-02", "AUTH-03",
                                           /* PH03-W01: Content Board and Content Detail on the canonical content model
                                            * (bb_shell_content.c); unavailable services are stated on the page */
                                           "PLAN-01", "PLAN-04",
                                           /* PH03-W03-A: Calendar on the canonical calendar_entry model (bb_shell_calendar.c) */
                                           "PLAN-02",
                                           /* PH03-W05-I01: Brand profile & strategy and the manual onboarding on the
                                            * admitted brand / brand_profile entities (bb_shell_brand.c) */
                                           "BRAND-01", "AUTH-04",
                                           /* PH04-DISC-I01: local Discovery research workspace (bb_shell_discovery.c); live sources
                                            * are stated unavailable on the page (gate G01) */
                                           "DISC-01", "DISC-02", "DISC-03",
                                           "AGENT-01", /* Phase 04 (L-AGENT-UI): states its own availability (OV-07) */
                                           /* PH08-ANL-I01: local Analytics workspace on manual, user-verified performance
                                            * records (bb_shell_analytics.c); live Insights / AI review stated as gated */
                                           "ANL-01", "ANL-02", "ANL-03",
                                           /* PH07-PUB-I01: local Publishing workspace (local drafts) and Post Composer on
                                            * the canonical content model (bb_shell_publish.c); live provider actions are
                                            * stated as gated on the pages */
                                           "SOC-02", "SOC-03",
                                           /* PH03-W06-I01: Plan Builder on the canonical plan + content_item model (bb_shell_plan.c) */
                                           "PLAN-03" };

int bb_router_route_needs_param(int index) {
    const char *p = bb_router_pattern(index);
    return p && strchr(p, ':') != NULL;
}

const char *bb_router_id(int i) {
    if (i >= 0 && i < BB_SCREEN_COUNT) return bb_gen_screens[i].id;
    if (i >= BB_SCREEN_COUNT && i < BB_ROUTE_LIB_INDEX) return bb_gen_overlays[i - BB_SCREEN_COUNT];
    if (i == BB_ROUTE_LIB_INDEX) return "LIB-01";
    return "";
}

const char *bb_router_pattern(int i) {
    if (i >= 0 && i < BB_SCREEN_COUNT) return bb_gen_screens[i].route;
    if (i == BB_ROUTE_LIB_INDEX) return "dev/components";
    return "";
}

int bb_router_find_id(const char *id) {
    int i;
    if (!id) return -1;
    for (i = 0; i < BB_ROUTE_TOTAL; i++)
        if (!strcmp(bb_router_id(i), id)) return i;
    return -1;
}

void bb_router_init(bb_router *r, int locale) {
    size_t k;
    int i;
    memset(r, 0, sizeof *r);
    r->locale = locale;
    for (i = 0; i < BB_ROUTE_TOTAL; i++) r->state[i] = BBF_ROUTE_NOT_IMPLEMENTED;
    for (k = 0; k < sizeof k_available / sizeof k_available[0]; k++) r->state[bb_router_find_id(k_available[k])] = BBF_ROUTE_AVAILABLE;
    r->state[BB_ROUTE_LIB_INDEX] = BBF_ROUTE_AVAILABLE;
#ifdef BB_ENG_MEDIA_WORKFLOW
    /* PH06-MA-I01 engineering configuration only: MEDIA-01 library, MEDIA-02 asset detail (same page) */
    r->state[bb_router_find_id("MEDIA-01")] = BBF_ROUTE_AVAILABLE;
    r->state[bb_router_find_id("MEDIA-02")] = BBF_ROUTE_AVAILABLE;
#endif
#ifdef BB_ENG_SUBTITLE_STUDIO
    /* PH06-SS-I01 engineering configuration only: SUB-01 projects, SUB-02 studio, SUB-04 export */
    r->state[bb_router_find_id("SUB-01")] = BBF_ROUTE_AVAILABLE;
    r->state[bb_router_find_id("SUB-02")] = BBF_ROUTE_AVAILABLE;
    r->state[bb_router_find_id("SUB-04")] = BBF_ROUTE_AVAILABLE;
#endif
#ifdef BB_ENG_DIRECTOR_STUDIO
    r->state[bb_router_find_id("DIR-03")] = BBF_ROUTE_AVAILABLE;   /* PH05-DS-I01 engineering configuration only */
#endif
    /* start at Overview: local-first, no sign-in gate (no live auth provider in Phase 02) */
    bb_router_match("home", &r->hist[0]);
    r->count = 1;
    r->pos = 0;
}

/* split "a/b/c" into segments (pointers into buf) */
static int split(char *buf, char **seg, int cap) {
    int n = 0;
    char *p = buf;
    if (!*p) return 0;
    while (n < cap) {
        seg[n++] = p;
        p = strchr(p, '/');
        if (!p) break;
        *p++ = 0;
    }
    return p ? -1 : n;
}

int bb_router_uuid_ok(const char *s) {
    int i;
    if (!s || strlen(s) != 36) return 0;
    for (i = 0; i < 36; i++) {
        if (i == 8 || i == 13 || i == 18 || i == 23) { if (s[i] != '-') return 0; }
        else if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) return 0;
    }
    return 1;
}

static int valid_param(const char *v) {
    size_t n = strlen(v);
    if (!n || n >= 64) return 0;
    for (; *v; v++)
        if (!(isalnum((unsigned char)*v) || *v == '-' || *v == '_' || *v == '.')) return 0;
    return 1;
}

int bb_router_match(const char *path, bb_location *out) {
    char pb[160], qb[96], cnt[37] = "";
    char *ps[12], *qs[12], *q;
    int i, np, best = -1, best_lit = -1;
    bb_location best_loc;
    if (!path || strlen(path) >= sizeof pb) return BBF_E_NOT_FOUND;
    bbf_strlcpy(pb, path, sizeof pb);
    /* BB-PRODUCT-I01: the only query this router knows is the originating content item, ?cnt=<canonical uuid>; any
     * other or malformed query matches nothing (never silently dropped) */
    if ((q = strchr(pb, '?')) != NULL) {
        *q++ = 0;
        if (strncmp(q, "cnt=", 4) != 0 || !bb_router_uuid_ok(q + 4)) return BBF_E_NOT_FOUND;
        bbf_strlcpy(cnt, q + 4, sizeof cnt);
    }
    np = split(pb, ps, 12);
    if (np <= 0) return BBF_E_NOT_FOUND;
    for (i = 0; i < BB_ROUTE_TOTAL; i++) {
        const char *pat = bb_router_pattern(i);
        int nq, k, ok = 1, lit = 0;
        bb_location loc;
        if (!*pat) continue;
        bbf_strlcpy(qb, pat, sizeof qb);
        nq = split(qb, qs, 12);
        if (nq != np) continue;
        memset(&loc, 0, sizeof loc);
        for (k = 0; k < nq && ok; k++) {
            if (qs[k][0] == ':') {
                if (loc.nparams >= BB_PARAM_MAX) { ok = 0; break; }
                bbf_strlcpy(loc.key[loc.nparams], qs[k] + 1, sizeof loc.key[0]);
                if (ps[k][0] == ':' && !strcmp(ps[k], qs[k])) {
                    loc.missing_context = 1;        /* unresolved parameter kept literally */
                    loc.val[loc.nparams][0] = 0;
                } else if (valid_param(ps[k])) {
                    bbf_strlcpy(loc.val[loc.nparams], ps[k], sizeof loc.val[0]);
                } else {
                    ok = 0;
                }
                loc.nparams++;
            } else if (strcmp(qs[k], ps[k]) != 0) {
                ok = 0;
            } else {
                lit++;
            }
        }
        if (!ok || lit <= best_lit) continue;   /* most literal segments wins: automation/responses over automation/:rule */
        loc.index = i;
        bbf_strlcpy(loc.path, path, sizeof loc.path);
        bbf_strlcpy(loc.cnt, cnt, sizeof loc.cnt);
        best = i;
        best_lit = lit;
        best_loc = loc;
    }
    if (best < 0) return BBF_E_NOT_FOUND;
    if (out) *out = best_loc;
    return BBF_OK;
}

static void push(bb_router *r, const bb_location *loc) {
    const bb_location *cur = &r->hist[r->pos];
    if (cur->index == loc->index && !strcmp(cur->path, loc->path)) return;   /* no duplicate entries */
    if (r->pos + 1 >= BB_HISTORY_MAX) {          /* bounded: drop the oldest entry */
        memmove(&r->hist[0], &r->hist[1], sizeof r->hist[0] * (BB_HISTORY_MAX - 1));
        r->pos--;
    }
    r->hist[++r->pos] = *loc;
    r->count = r->pos + 1;                       /* navigating after Back drops the forward branch */
    r->open_overlays = 0;                        /* overlays belong to the screen they opened on */
}

int bb_router_navigate_path(bb_router *r, const char *path, bbf_error *err) {
    bb_location loc;
    if (!r || !path) return bbf_err(err, BBF_E_ARG, "ui", "NULL router/path");
    if (bb_router_match(path, &loc) != BBF_OK) return bbf_err(err, BBF_E_NOT_FOUND, "ui", "no route matches '%s'", path);
    push(r, &loc);
    bbf_err_clear(err);
    return BBF_OK;
}

int bb_router_navigate_id(bb_router *r, const char *id, const char *const *params, int nparams, bbf_error *err) {
    char path[160];
    char qb[96];
    char *qs[12];
    int idx, nq, k, used = 0;
    size_t n = 0;
    if (!r || !id) return bbf_err(err, BBF_E_ARG, "ui", "NULL router/id");
    idx = bb_router_find_id(id);
    if (idx < 0) return bbf_err(err, BBF_E_NOT_FOUND, "ui", "unknown route id '%s'", id);
    if (idx >= BB_SCREEN_COUNT && idx < BB_ROUTE_LIB_INDEX) return bb_router_overlay_open(r, id, err);
    bbf_strlcpy(qb, bb_router_pattern(idx), sizeof qb);
    nq = split(qb, qs, 12);
    path[0] = 0;
    for (k = 0; k < nq; k++) {
        const char *s = qs[k];
        if (s[0] == ':' && used < nparams && params && params[used]) s = params[used++];
        else if (s[0] == ':') used++;
        n += (size_t)snprintf(path + n, sizeof path - n, "%s%s", k ? "/" : "", s);
        if (n >= sizeof path) return bbf_err(err, BBF_E_ARG, "ui", "route too long");
    }
    return bb_router_navigate_path(r, path, err);
}

int bb_router_navigate_ctx(bb_router *r, const char *id, const char *const *params, int nparams, const char *cnt, bbf_error *err) {
    char path[160];
    char qb[96];
    char *qs[12];
    int idx, nq, k, used = 0;
    size_t n = 0;
    if (!cnt || !cnt[0]) return bb_router_navigate_id(r, id, params, nparams, err);
    if (!r || !id) return bbf_err(err, BBF_E_ARG, "ui", "NULL router/id");
    if (!bb_router_uuid_ok(cnt)) return bbf_err(err, BBF_E_ARG, "ui", "originating content id is not a canonical UUID");
    idx = bb_router_find_id(id);
    if (idx < 0 || idx >= BB_SCREEN_COUNT) return bbf_err(err, BBF_E_NOT_FOUND, "ui", "no screen route '%s'", id);
    bbf_strlcpy(qb, bb_router_pattern(idx), sizeof qb);
    nq = split(qb, qs, 12);
    path[0] = 0;
    for (k = 0; k < nq; k++) {
        const char *s = qs[k];
        if (s[0] == ':' && used < nparams && params && params[used]) s = params[used++];
        else if (s[0] == ':') used++;
        n += (size_t)snprintf(path + n, sizeof path - n, "%s%s", k ? "/" : "", s);
        if (n >= sizeof path) return bbf_err(err, BBF_E_ARG, "ui", "route too long");
    }
    n += (size_t)snprintf(path + n, sizeof path - n, "?cnt=%s", cnt);
    if (n >= sizeof path) return bbf_err(err, BBF_E_ARG, "ui", "route too long");
    return bb_router_navigate_path(r, path, err);
}

int bb_router_back(bb_router *r) {
    if (!r || r->pos == 0) return 0;
    r->pos--;
    r->open_overlays = 0;
    return 1;
}

/* Phase 03 workspace / brand switch: history entries that carry entity parameters belong to the previous workspace or
 * brand, so Back/Forward can never reach them (no cross-brand leakage through history). Entries without parameters
 * (module roots, settings) stay. The current entry is kept or replaced by keep (already matched by the caller). */
int bb_router_drop_scoped(bb_router *r, const bb_location *keep) {
    int i, n = 0, pos = 0, removed = 0;
    if (!r || !keep) return 0;
    for (i = 0; i < r->count; i++) {
        if (i == r->pos) { r->hist[n] = *keep; pos = n++; continue; }
        if (r->hist[i].nparams > 0 || r->hist[i].cnt[0]) { removed++; continue; }   /* I01: a cnt context is scoped too */
        if (n != i) r->hist[n] = r->hist[i];
        n++;
    }
    r->count = n;
    r->pos = pos;
    r->open_overlays = 0;
    return removed;
}

int bb_router_forward(bb_router *r) {
    if (!r || r->pos + 1 >= r->count) return 0;
    r->pos++;
    r->open_overlays = 0;
    return 1;
}

const bb_location *bb_router_current(const bb_router *r) { return &r->hist[r->pos]; }

const char *bb_router_active_nav(const bb_router *r) {
    int i = r->hist[r->pos].index;
    return i >= 0 && i < BB_SCREEN_COUNT ? bb_gen_screens[i].nav : "";
}

int bb_router_tabs(int index, int *out, int cap) {
    const bb_gen_screen *s;
    int i, n = 0;
    if (index < 0 || index >= BB_SCREEN_COUNT) return 0;
    s = &bb_gen_screens[index];
    if (!*s->tab || s->shell != BB_SHELL_FULL) return 0;
    for (i = 0; i < BB_SCREEN_COUNT && n < cap; i++) {
        const bb_gen_screen *t = &bb_gen_screens[i];
        if (strcmp(t->module, s->module) != 0 || !*t->tab || t->tab_is_detail || t->shell != BB_SHELL_FULL) continue;
        /* Settings and Packages share the Settings module tab rail (SET-01..05) */
        out[n++] = i;
    }
    return n;
}

int bb_router_overlay_open(bb_router *r, const char *ov_id, bbf_error *err) {
    int idx = bb_router_find_id(ov_id);
    if (!r || idx < BB_SCREEN_COUNT || idx >= BB_ROUTE_LIB_INDEX) return bbf_err(err, BBF_E_NOT_FOUND, "ui", "unknown overlay '%s'", ov_id ? ov_id : "");
    r->open_overlays |= 1u << (idx - BB_SCREEN_COUNT);
    bbf_err_clear(err);
    return BBF_OK;
}

void bb_router_overlay_close(bb_router *r, const char *ov_id) {
    int idx = bb_router_find_id(ov_id);
    if (r && idx >= BB_SCREEN_COUNT && idx < BB_ROUTE_LIB_INDEX) r->open_overlays &= ~(1u << (idx - BB_SCREEN_COUNT));
}

int bb_router_route_info(const bb_router *r, int i, bbf_route_info *out) {
    if (!r || !out || out->abi != 1 || out->size < (uint32_t)sizeof *out) return BBF_E_ARG;
    if (i < 0 || i >= BB_ROUTE_TOTAL) return BBF_E_NOT_FOUND;
    bbf_strlcpy(out->id, bb_router_id(i), sizeof out->id);
    if (i >= BB_SCREEN_COUNT && i < BB_ROUTE_LIB_INDEX) snprintf(out->route, sizeof out->route, "overlay/%s", bb_router_id(i));
    else bbf_strlcpy(out->route, bb_router_pattern(i), sizeof out->route);
    bbf_strlcpy(out->required_cap, r->cap[i], sizeof out->required_cap);
    out->state = r->state[i];
    return BBF_OK;
}

/* ui.route value: bb-route/1|<fa|en>|/<path>. The path is written with a leading '/' because C's implementation of the
 * reviewed ui.* schema (PR #15, bb_stg_settings.c ui_value_ok) refuses a path without it; restore accepts both. */
size_t bb_router_save(const bb_router *r, char *buf, size_t cap) {
    const char *path = r->hist[r->pos].path;
    int n = snprintf(buf, cap, "bb-route/1|%s|/%s", r->locale == BBF_LOCALE_FA ? "fa" : "en", path[0] == '/' ? path + 1 : path);
    return n < 0 ? 0 : (size_t)n;
}

/* BB-PRODUCT-I01: Director Studio entered from an exact content item before a scene is chosen is
 * director/<content uuid>/scene/:scene. The content key is present and exact; only the scene is open, and the page
 * lists that item's scenes. That one partial location is restorable; every other unresolved parameter is not. */
static int restorable_partial(const bb_location *l) {
    return !strcmp(bb_router_id(l->index), "DIR-03") && l->nparams == 2 && bb_router_uuid_ok(l->val[0]) && !l->val[1][0];
}

int bb_router_restore(bb_router *r, const char *saved, bbf_error *err) {
    const char *p;
    int loc;
    bb_location l;
    if (!r) return bbf_err(err, BBF_E_ARG, "ui", "NULL router");
    if (!saved || strncmp(saved, "bb-route/1|", 11) != 0) goto bad;
    p = saved + 11;
    if (!strncmp(p, "en|", 3)) loc = BBF_LOCALE_EN;
    else if (!strncmp(p, "fa|", 3)) loc = BBF_LOCALE_FA;
    else goto bad;
    p += 3;
    if (*p == '/') p++;   /* written with a leading '/' since the final UI pass; earlier values had none */
    if (bb_router_match(p, &l) != BBF_OK || l.index == BB_ROUTE_LIB_INDEX) goto bad;
    if (l.missing_context && !restorable_partial(&l)) goto bad;
    bb_router_init(r, loc);
    if (r->state[l.index] != BBF_ROUTE_AVAILABLE) goto bad;   /* only an AVAILABLE screen is restored (REQ-5 review) */
    push(r, &l);
    bbf_err_clear(err);
    return BBF_OK;
bad:
    bb_router_init(r, r->locale);
    return bbf_err(err, BBF_E_FORMAT, "ui", "saved route state not restorable; opened Overview");
}

static void lower_ascii(char *s) {
    for (; *s; s++) *s = (char)tolower((unsigned char)*s);
}

int bb_router_search(int locale, const char *query, int *out, int cap) {
    char q[128], t[256], key[32];
    int i, n = 0;
    if (!query) return 0;
    bbf_strlcpy(q, query, sizeof q);
    lower_ascii(q);
    for (i = 0; i < BB_SCREEN_COUNT && n < cap; i++) {
        snprintf(key, sizeof key, "screen.%s", bb_gen_screens[i].id);
        bbf_strlcpy(t, bb_tr(locale, key), sizeof t);
        lower_ascii(t);
        if (!*q || strstr(t, q)) out[n++] = i;
    }
    return n;
}
