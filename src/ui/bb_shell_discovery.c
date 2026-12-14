/* PH04-DISC-I01 Discovery research workspace (owner: B-UI). Layouts: docs/design/layouts/DISC-01-Research-Search.png,
 * DISC-02-Inspiration-Library.png, DISC-03-Reference-Detail-Brief.png (owner-approved 2026-12-07), on the brand's LOCAL
 * research records (bb_discovery.h -> PROPOSED bbf_storage_research.h, workspace schema step 10).
 *
 *  - DISC-01 Research: research sessions of the open brand (create, open, rename, topic, planning target, archive /
 *    reopen), findings organised by topic and content intent (hook, format, story, fact, audience, cta, observation,
 *    other) with their cited sources, the planning handoff (prepare -> preview -> apply to the content item's brief
 *    through the Content Workspace brief write, exact base), and a LOCAL search over saved references.
 *  - DISC-02 Inspiration library: every saved reference of the brand, tag filter, "Add a link manually" (link, title,
 *    author label, what caught your attention, optional metrics you observed, tags, media type, session).
 *  - DISC-03 Reference detail: provenance (who added it, basis "added by you", saved / observed / checked dates, link,
 *    canonical identity), availability and verification as the user's own statements, observed metrics (user-entered or
 *    "not provided", never 0), the findings that cite it, use in a session, note, delete.
 *  - Unavailable with the reason, never simulated (gate G01 BLOCKED: docs/phase01/agent-c DISCOVERY_PROVIDER_MATRIX on
 *    feasibility/phase01-c-intelligence): Topic / Hashtag / Watchlist / Web research search, public Reels search, my
 *    Instagram posts, provider metrics, outlier scores, pattern analysis (Agent), format library, link reachability
 *    checks. No request leaves the device from these pages except "Open source" (the user's own browser, on click).
 *  - Every record shows its brand and workspace; data stays on this device (never synchronised).
 *  - States: unavailable (no workspace / brand), loading (first frame of an entry), error (retry), empty, refusals
 *    (stale base, other brand, authority) as plain sentences; the page re-reads after every write.
 *  - Writes requested by controls run at the frame boundary (after the last row access), as PLAN-02 R01 does. */
#include "bb_shell_discovery.h"
#include "bb_ui_kit.h"
#include "bb_services.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_storage_research.h"
#include <cJSON.h>
#if defined(BB_UI_WIN32)
#include <cui/cui_app.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { RQ_NONE = 0, RQ_SESSION_NEW, RQ_SESSION_SAVE, RQ_SESSION_ARCHIVE, RQ_SESSION_SRC_ADD, RQ_SESSION_SRC_DEL, RQ_FINDING_NEW,
       RQ_FINDING_READY, RQ_FINDING_DEL, RQ_SOURCE_NEW, RQ_SOURCE_AVAIL, RQ_SOURCE_VERIFY, RQ_SOURCE_NOTE, RQ_SOURCE_DEL,
       RQ_HANDOFF_PREPARE, RQ_HANDOFF_APPLY };
typedef struct disc_req { int kind, a; char id[37], id2[37]; } disc_req;

#define NOTE_BUF (2000 * 4 + 8)
typedef struct disc_view {
    uint64_t gen;
    char ws[37], brand[37];
    int loaded, rc, frame, loading_drawn;
    unsigned loads_shown, reqs_run;
    bb_rs_session *ss;
    int nss;
    bb_rs_source *src;      /* every source of the brand, tombstones included (a citation of a deleted one is "removed") */
    int nsrc, nlive;
    bb_rs_finding *fd;
    int nfd;
    bb_cnt_row *items;
    int nitems;
    char brand_name[808], ws_name[808];
    char err[400], msg[600];
    int msg_role;
    char sel[37];           /* selected session */
    /* DISC-01 */
    char query[512];
    bool show_archived, new_open;
    char n_title[808], n_topic[2008];
    char e_for[37];         /* session the edit fields were loaded from */
    long long e_rev;
    char e_title[808], e_topic[2008];
    int e_content;          /* 0 = none, i + 1 = items[i] */
    char f_topic[808], f_text[NOTE_BUF];
    int f_intent, f_src, f_ready;
    int s_add;              /* "add a saved reference" select: 0 none, i + 1 = live source i */
    /* handoff preview (bound to the brief head it was built on) */
    int ho_state;           /* 0 none, 1 preview ready */
    char ho_for[37], ho_content[37], ho_brief[37], ho_sha[65];
    long long ho_rev, ho_sess_rev;
    char *ho_json;
    bb_rs_handoff_report ho_rep;
    /* DISC-02 */
    bool add_open;
    char a_url[2056], a_label[2008], a_author[808], a_note[NOTE_BUF], a_views[40], a_likes[40], a_tags[256];
    int a_media, a_session;
    char dup[37];
    char tag_filter[64];
    /* DISC-03 */
    char r_for[37];
    long long r_rev;
    char r_note[NOTE_BUF];
    int r_session;
    bool del_confirm, details_open;
    disc_req req;
    int initd;
} disc_view;

static disc_view g_v;
static disc_view *V(void) {
    if (!g_v.initd) {
        memset(&g_v, 0, sizeof g_v);
        g_v.a_media = BB_RS_MEDIA_REEL;
        g_v.f_intent = BB_RS_INTENT_HOOK;
        g_v.initd = 1;
    }
    return &g_v;
}

/* ------------------------------------------------------------------ small helpers */
static void join(char *out, size_t cap, const char *a, const char *sep, const char *b) {   /* a + sep + b, cut on a UTF-8 boundary */
    size_t n = 0;
    const char *parts[3];
    int i;
    parts[0] = a ? a : ""; parts[1] = sep ? sep : ""; parts[2] = b ? b : "";
    if (!cap) return;
    for (i = 0; i < 3; i++) {
        size_t l = strlen(parts[i]);
        if (n + l >= cap) {
            l = cap - 1 - n;
            while (l > 0 && ((unsigned char)parts[i][l] & 0xC0) == 0x80) l--;
            memcpy(out + n, parts[i], l);
            n += l;
            break;
        }
        memcpy(out + n, parts[i], l);
        n += l;
    }
    out[n] = 0;
}
/* O-4: with Persian digits the group separator is the Arabic thousands separator U+066C, never a Latin comma (the shared
 * formatter is left unchanged; this view only rewrites its own output) */
static void num(bb_shell *sh, long long v, char *out, size_t cap) {
    char t[64];
    size_t i, o = 0;
    int persian = 0;
    bb_fmt_number(sh->st->locale, sh->st->digits, v, t, sizeof t);
    for (i = 0; t[i]; i++) if ((unsigned char)t[i] == 0xDB && (unsigned char)t[i + 1] >= 0xB0 && (unsigned char)t[i + 1] <= 0xB9) persian = 1;
    if (!persian) { join(out, cap, t, NULL, NULL); return; }
    for (i = 0; t[i] && o + 3 < cap; i++) {
        if (t[i] == ',') { out[o++] = (char)0xD9; out[o++] = (char)0xAC; }
        else out[o++] = t[i];
    }
    if (cap) out[o < cap ? o : cap - 1] = 0;
}
/* O-3: a handle or other Latin text in an RTL line keeps its own order (FA showed "@jangal.gard" as "jangal.gard@").
 * The CUI bidi treats isolates as boundary-neutral, so the run is also bounded by LEFT-TO-RIGHT MARKs (strong L): a
 * leading neutral such as "@" then resolves LTR. The isolate stays for renderers that implement it. */
static void ltr(const char *in, char *out, size_t cap) {
    char t[BB_RS_SHORT_BUF + 16];
    if (!in || !in[0]) { join(out, cap, "\xE2\x80\x94", NULL, NULL); return; }
    join(t, sizeof t, "\xE2\x80\x8E", NULL, NULL);
    {
        char u[BB_RS_SHORT_BUF + 16];
        join(u, sizeof u, t, NULL, in);
        join(t, sizeof t, u, NULL, "\xE2\x80\x8E");
    }
    if (!bb_bidi_isolate_ltr(t, out, cap)) join(out, cap, in, NULL, NULL);
}
static void digits(bb_shell *sh, const char *in, char *out, size_t cap) { bb_digits(sh->st->locale, sh->st->digits, in, out, cap); }
static void today(char out[11]) {   /* local calendar day, YYYY-MM-DD */
    struct tm t;
    unsigned y, m, d;
    bb_localtime(time(NULL), &t);
    y = (unsigned)(t.tm_year + 1900) % 10000u; m = (unsigned)(t.tm_mon + 1) % 100u; d = (unsigned)t.tm_mday % 100u;
    out[0] = (char)('0' + y / 1000); out[1] = (char)('0' + y / 100 % 10); out[2] = (char)('0' + y / 10 % 10); out[3] = (char)('0' + y % 10);
    out[4] = '-'; out[5] = (char)('0' + m / 10); out[6] = (char)('0' + m % 10);
    out[7] = '-'; out[8] = (char)('0' + d / 10); out[9] = (char)('0' + d % 10); out[10] = 0;
}
static void when(bb_shell *sh, const char *iso, char *out, size_t cap) {
    if (!iso || !iso[0]) { join(out, cap, "\xE2\x80\x94", NULL, NULL); return; }
    bb_fmt_when(sh->st->locale, sh->st->digits, iso, out, cap);
}
static void date_disp(bb_shell *sh, const char *ymd, char *out, size_t cap) {   /* stored Gregorian date, locale digits, LTR-isolated */
    char d[64];
    if (!ymd || !ymd[0]) { join(out, cap, "\xE2\x80\x94", NULL, NULL); return; }
    digits(sh, ymd, d, sizeof d);
    if (!bb_bidi_isolate_ltr(d, out, cap)) join(out, cap, d, NULL, NULL);
}

static void drop(disc_view *v) {
    bb_rs_sessions_free(v->ss, v->nss); v->ss = NULL; v->nss = 0;
    bb_rs_sources_free(v->src, v->nsrc); v->src = NULL; v->nsrc = v->nlive = 0;
    bb_rs_findings_free(v->fd, v->nfd); v->fd = NULL; v->nfd = 0;
    bbf_free(v->items); v->items = NULL; v->nitems = 0;
}
static void ho_clear(disc_view *v) {
    bbf_free(v->ho_json);
    v->ho_json = NULL;
    v->ho_state = 0;
    v->ho_for[0] = 0;
    memset(&v->ho_rep, 0, sizeof v->ho_rep);
}
static void scope_check(const bb_content_service *s) {
    disc_view *v = V();
    uint64_t g = bb_services_generation();
    if (v->gen == g && !strcmp(v->ws, s->workspace_id) && !strcmp(v->brand, s->brand_id)) return;
    drop(v);
    ho_clear(v);
    v->loaded = 0;
    v->sel[0] = v->msg[0] = v->err[0] = v->e_for[0] = v->r_for[0] = v->dup[0] = 0;
    v->new_open = v->del_confirm = false;
    v->s_add = v->f_src = v->a_session = v->r_session = v->e_content = 0;
    memset(&v->req, 0, sizeof v->req);   /* a request never crosses a scope change */
    v->gen = g;
    bbf_strlcpy(v->ws, s->workspace_id, sizeof v->ws);
    bbf_strlcpy(v->brand, s->brand_id, sizeof v->brand);
}

static const char *err_key(int code) {
    switch (code) {
    case BBF_E_CONFLICT: return "disc.err.conflict";
    case BBF_E_FORBIDDEN: return "disc.err.forbidden";
    case BBF_E_STATE: return "cnt.err.state";
    case BBF_E_ARG: return "cnt.err.arg";
    case BBF_E_FORMAT: return "cnt.err.format";
    case BBF_E_NOT_FOUND: return "disc.err.missing";
    case BBF_E_DISK_FULL: return "cnt.err.disk_full";
    case BBF_E_UNAVAILABLE: case BBF_E_NOT_IMPLEMENTED: return "cnt.err.unavailable";
    default: return "cnt.err.storage";
    }
}
static void say(bb_shell *sh, const char *key, const bbf_error *e, int role) {
    disc_view *v = V();
    if (e && e->code) {
        bbf_log(BBF_LOG_WARN, "ui", "discovery: %s: %s %s", key, bbf_status_name(e->code), e->message);
        join(v->msg, sizeof v->msg, bb_t(sh, key), " ", bb_t(sh, err_key(e->code)));
    } else join(v->msg, sizeof v->msg, bb_t(sh, key), NULL, NULL);
    v->msg_role = role;
}

/* brand / workspace display names from storage (explicit links of every record) */
static void scope_names(const bb_content_service *s, disc_view *v) {
    bbf_scope sc;
    bbf_error e;
    char *j;
    cJSON *o;
    memset(&sc, 0, sizeof sc);
    bbf_strlcpy(sc.workspace_id, s->workspace_id, sizeof sc.workspace_id);
    bbf_strlcpy(sc.brand_id, s->brand_id, sizeof sc.brand_id);
    v->brand_name[0] = v->ws_name[0] = 0;
    memset(&e, 0, sizeof e);
    if ((j = bbf_entity_get_json((bbf_store *)s->store, &sc, "brand", s->brand_id, &e))) {
        o = cJSON_Parse(j);
        if (o) { const char *n = cJSON_GetStringValue(cJSON_GetObjectItem(cJSON_GetObjectItem(o, "data"), "name")); join(v->brand_name, sizeof v->brand_name, n, NULL, NULL); }
        cJSON_Delete(o);
        bbf_free(j);
    }
    memset(&e, 0, sizeof e);
    if ((j = bbf_entity_get_json((bbf_store *)s->store, &sc, "workspace", s->workspace_id, &e))) {
        o = cJSON_Parse(j);
        if (o) { const char *n = cJSON_GetStringValue(cJSON_GetObjectItem(cJSON_GetObjectItem(o, "data"), "name")); join(v->ws_name, sizeof v->ws_name, n, NULL, NULL); }
        cJSON_Delete(o);
        bbf_free(j);
    }
}

static void load(bb_shell *sh, const bb_content_service *s) {
    disc_view *v = V();
    bbf_error e;
    char *j;
    int n, i;
    drop(v);
    v->err[0] = 0;
    v->rc = BBF_OK;
    memset(&e, 0, sizeof e);
    if (!(j = bb_rs_list_json(s, "research_session", 0, &e))) v->rc = e.code ? e.code : BBF_E_IO;
    else { n = bb_rs_sessions_parse(j, &v->ss); bbf_free(j); if (n < 0) v->rc = BBF_E_FORMAT; else v->nss = n; }
    if (v->rc == BBF_OK) {
        memset(&e, 0, sizeof e);
        if (!(j = bb_rs_list_json(s, "research_source", 1, &e))) v->rc = e.code ? e.code : BBF_E_IO;
        else { n = bb_rs_sources_parse(j, &v->src); bbf_free(j); if (n < 0) v->rc = BBF_E_FORMAT; else v->nsrc = n; }
    }
    if (v->rc == BBF_OK) {
        memset(&e, 0, sizeof e);
        if (!(j = bb_rs_list_json(s, "research_finding", 0, &e))) v->rc = e.code ? e.code : BBF_E_IO;
        else { n = bb_rs_findings_parse(j, &v->fd); bbf_free(j); if (n < 0) v->rc = BBF_E_FORMAT; else v->nfd = n; }
    }
    if (v->rc != BBF_OK) {
        bbf_log(BBF_LOG_WARN, "ui", "discovery list: %s %s", bbf_status_name(v->rc), e.message);
        join(v->err, sizeof v->err, bb_t(sh, "disc.list_failed"), " ", bb_t(sh, v->rc == BBF_E_STATE ? "disc.err.schema" : err_key(v->rc)));
        drop(v);
    }
    for (i = 0; i < v->nsrc; i++) if (!v->src[i].deleted) v->nlive++;
    memset(&e, 0, sizeof e);
    if ((j = bb_content_list_json(s, &e))) {
        n = bb_cnt_rows_all(j, &v->items);
        bbf_free(j);
        v->nitems = n < 0 ? 0 : n;
    }
    scope_names(s, v);
    if (v->sel[0]) {
        int found = 0;
        for (i = 0; i < v->nss; i++) if (!strcmp(v->ss[i].id, v->sel)) found = 1;
        if (!found) v->sel[0] = 0;
    }
    if (!v->sel[0]) for (i = 0; i < v->nss; i++) if (!v->ss[i].archived) { bbf_strlcpy(v->sel, v->ss[i].id, sizeof v->sel); break; }
    if (v->s_add > v->nsrc) v->s_add = 0;
    if (v->f_src > v->nsrc) v->f_src = 0;
    if (v->a_session > v->nss) v->a_session = 0;
    if (v->r_session > v->nss) v->r_session = 0;
    if (v->e_content > v->nitems) v->e_content = 0;
    v->loaded = 1;
}

static int ensure(bb_shell *sh, const bb_content_service *s) {
    disc_view *v = V();
    int entered;
    scope_check(s);
    if (v->frame == sh->frame_count) return v->loaded;
    entered = v->frame + 1 < sh->frame_count;
    if (!v->loaded || entered) {
        if (!v->loading_drawn) {
            v->loaded = 0;
            v->loading_drawn = 1;
            v->loads_shown++;
            v->frame = sh->frame_count;
            return 0;
        }
        v->loading_drawn = 0;
        load(sh, s);
    }
    v->frame = sh->frame_count;
    return v->loaded;
}

static bb_rs_session *session(const char *id) {
    disc_view *v = V();
    int i;
    if (!id || !id[0]) return NULL;
    for (i = 0; i < v->nss; i++) if (!strcmp(v->ss[i].id, id)) return &v->ss[i];
    return NULL;
}
static const bb_rs_source *source(const char *id) {
    disc_view *v = V();
    int i = bb_rs_source_find(v->src, v->nsrc, id);
    return i >= 0 ? &v->src[i] : NULL;
}
static const bb_cnt_row *content_of(const char *id) {
    disc_view *v = V();
    int i;
    if (!id || !id[0]) return NULL;
    for (i = 0; i < v->nitems; i++) if (!strcmp(v->items[i].id, id)) return &v->items[i];
    return NULL;
}
/* the nth LIVE source (select index i -> source), NULL past the end */
static const bb_rs_source *live_source(int nth) {
    disc_view *v = V();
    int i, k = 0;
    for (i = 0; i < v->nsrc; i++) if (!v->src[i].deleted) { if (k == nth) return &v->src[i]; k++; }
    return NULL;
}
static int findings_of(const char *sid) {
    disc_view *v = V();
    int i, n = 0;
    for (i = 0; i < v->nfd; i++) if (!strcmp(v->fd[i].session_id, sid)) n++;
    return n;
}
static int citations_of(const char *src_id) {
    disc_view *v = V();
    int i, j, n = 0;
    for (i = 0; i < v->nfd; i++) for (j = 0; j < v->fd[i].nsrc; j++) if (!strcmp(v->fd[i].src[j], src_id)) n++;
    return n;
}
static void open_ref(bb_shell *sh, const char *id) {
    bbf_error e;
    const char *p = id;
    if (!source(id)) return;
    bb_router_navigate_id(&sh->st->router, "DISC-03", &p, 1, &e);
}

/* ------------------------------------------------------------------ actions (controls and tests share them) */
static int act_session_new(bb_shell *sh, const char *title, const char *topic, char out_id[37]) {
    const bb_content_service *s = bb_content_svc();
    disc_view *v = V();
    bbf_error e;
    char id[37], *d;
    int rc;
    memset(&e, 0, sizeof e);
    if (out_id) out_id[0] = 0;
    if (!s->available) return BBF_E_UNAVAILABLE;
    if (!(d = bb_rs_session_data(NULL, title, topic && topic[0] ? topic : NULL, 0, NULL, NULL, NULL, &e))) {
        say(sh, "disc.session_failed", &e, BB_ROLE_ERROR);
        return e.code ? e.code : BBF_E_ARG;
    }
    rc = bb_rs_create(s, "research_session", d, id, &e);
    bbf_free(d);
    if (rc == BBF_OK) {
        bbf_strlcpy(v->sel, id, sizeof v->sel);
        v->n_title[0] = v->n_topic[0] = 0;
        v->new_open = false;
        if (out_id) bbf_strlcpy(out_id, id, 37);
        say(sh, "disc.session_created", NULL, BB_ROLE_SUCCESS);
    } else say(sh, "disc.session_failed", &e, BB_ROLE_ERROR);
    load(sh, s);
    return rc;
}

static int write_session(bb_shell *sh, const bb_rs_session *x, const char *d, const char *ok_key, bbf_error *e) {
    const bb_content_service *s = bb_content_svc();
    disc_view *v = V();
    int rc = bb_rs_update(s, "research_session", x->id, x->rev, x->sha256, d, NULL, e);
    if (rc == BBF_OK) { say(sh, ok_key, NULL, BB_ROLE_SUCCESS); v->e_for[0] = 0; }
    else if (rc == BBF_E_CONFLICT) { bbf_log(BBF_LOG_WARN, "ui", "discovery: session refused: %s", e->message); say(sh, "disc.stale", NULL, BB_ROLE_ERROR); v->e_for[0] = 0; }
    else say(sh, "disc.save_failed", e, BB_ROLE_ERROR);
    ho_clear(v);   /* a handoff preview never outlives the session revision it was built on */
    load(sh, s);
    return rc;
}

static int act_session_save(bb_shell *sh, const char *title, const char *topic, const char *content_id, int archived) {
    disc_view *v = V();
    bb_rs_session *x = session(v->sel);
    bbf_error e;
    char *d;
    int rc;
    memset(&e, 0, sizeof e);
    if (!x) return BBF_E_NOT_FOUND;
    if (!(d = bb_rs_session_data(x->data_json, title, topic, archived < 0 ? x->archived : archived, content_id, NULL, NULL, &e))) {
        say(sh, "disc.save_failed", &e, BB_ROLE_ERROR);
        return e.code ? e.code : BBF_E_ARG;
    }
    rc = write_session(sh, x, d, archived == 1 ? "disc.archived" : archived == 0 && x->archived ? "disc.reopened" : "disc.saved", &e);
    bbf_free(d);
    return rc;
}

static int act_session_source(bb_shell *sh, const char *src_id, int add) {
    disc_view *v = V();
    bb_rs_session *x = session(v->sel);
    bbf_error e;
    char *d;
    int rc;
    memset(&e, 0, sizeof e);
    if (!x) return BBF_E_NOT_FOUND;
    if (!(d = bb_rs_session_data(x->data_json, NULL, NULL, x->archived, NULL, add ? src_id : NULL, add ? NULL : src_id, &e))) {
        say(sh, "disc.save_failed", &e, BB_ROLE_ERROR);
        return e.code ? e.code : BBF_E_ARG;
    }
    rc = write_session(sh, x, d, add ? "disc.ref_added_session" : "disc.ref_removed_session", &e);
    bbf_free(d);
    return rc;
}

static int act_source_new(bb_shell *sh, const bb_rs_source_in *in, const char *session_id, char out_id[37]) {
    const bb_content_service *s = bb_content_svc();
    disc_view *v = V();
    bbf_error e;
    char id[37], *d, t[11];
    int rc;
    memset(&e, 0, sizeof e);
    if (out_id) out_id[0] = 0;
    v->dup[0] = 0;
    if (!s->available) return BBF_E_UNAVAILABLE;
    today(t);
    if (!(d = bb_rs_source_new(in, t, &e))) { say(sh, "disc.add_failed", &e, BB_ROLE_ERROR); return e.code ? e.code : BBF_E_ARG; }
    rc = bb_rs_create(s, "research_source", d, id, &e);
    bbf_free(d);
    if (rc == BBF_E_CONFLICT && bb_uuid_valid(id)) {   /* source identity: the same link is already saved in this brand */
        bbf_strlcpy(v->dup, id, sizeof v->dup);
        say(sh, "disc.duplicate", NULL, BB_ROLE_WARNING);
        load(sh, s);
        return rc;
    }
    if (rc != BBF_OK) { say(sh, "disc.add_failed", &e, BB_ROLE_ERROR); load(sh, s); return rc; }
    if (out_id) bbf_strlcpy(out_id, id, 37);
    v->a_url[0] = v->a_label[0] = v->a_author[0] = v->a_note[0] = v->a_views[0] = v->a_likes[0] = v->a_tags[0] = 0;
    say(sh, "disc.added", NULL, BB_ROLE_SUCCESS);
    load(sh, s);
    if (session_id && session_id[0] && session(session_id)) {
        char keep[37];
        bbf_strlcpy(keep, v->sel, sizeof keep);
        bbf_strlcpy(v->sel, session_id, sizeof v->sel);
        rc = act_session_source(sh, id, 1);
        bbf_strlcpy(v->sel, keep[0] ? keep : session_id, sizeof v->sel);
        if (rc == BBF_OK) say(sh, "disc.added_to_session", NULL, BB_ROLE_SUCCESS);
    }
    return rc;
}

static int act_source_edit(bb_shell *sh, const char *id, int avail, int verified, const char *note) {
    const bb_content_service *s = bb_content_svc();
    const bb_rs_source *x = source(id);
    disc_view *v = V();
    bbf_error e;
    char *d, t[11];
    int rc;
    memset(&e, 0, sizeof e);
    if (!x || x->deleted) return BBF_E_NOT_FOUND;
    today(t);
    if (!(d = bb_rs_source_edit(x->data_json, avail, verified, note, t, &e))) { say(sh, "disc.save_failed", &e, BB_ROLE_ERROR); return e.code ? e.code : BBF_E_ARG; }
    rc = bb_rs_update(s, "research_source", x->id, x->rev, x->sha256, d, NULL, &e);
    bbf_free(d);
    if (rc == BBF_OK) say(sh, "disc.saved", NULL, BB_ROLE_SUCCESS);
    else if (rc == BBF_E_CONFLICT) say(sh, "disc.stale", NULL, BB_ROLE_ERROR);
    else say(sh, "disc.save_failed", &e, BB_ROLE_ERROR);
    v->r_for[0] = 0;   /* the note field reloads from the head that answered */
    load(sh, s);
    return rc;
}

static int act_source_delete(bb_shell *sh, const char *id) {
    const bb_content_service *s = bb_content_svc();
    const bb_rs_source *x = source(id);
    disc_view *v = V();
    bbf_error e;
    int rc;
    memset(&e, 0, sizeof e);
    v->del_confirm = false;
    if (!x || x->deleted) return BBF_E_NOT_FOUND;
    rc = bb_rs_delete(s, "research_source", x->id, x->rev, x->sha256, &e);
    if (rc == BBF_OK) say(sh, "disc.deleted", NULL, BB_ROLE_SUCCESS);
    else if (rc == BBF_E_CONFLICT) say(sh, "disc.stale", NULL, BB_ROLE_ERROR);
    else say(sh, "disc.delete_failed", &e, BB_ROLE_ERROR);
    load(sh, s);
    return rc;
}

static int act_finding_new(bb_shell *sh, const char *topic, int intent, const char *text, int ready, const char *src_id, char out_id[37]) {
    const bb_content_service *s = bb_content_svc();
    disc_view *v = V();
    bbf_error e;
    char id[37], *d;
    const char *srcs[1];
    int rc;
    memset(&e, 0, sizeof e);
    if (out_id) out_id[0] = 0;
    if (!session(v->sel)) return BBF_E_NOT_FOUND;
    srcs[0] = src_id;
    if (!(d = bb_rs_finding_data(NULL, v->sel, topic, intent, text, ready, srcs, src_id && src_id[0] ? 1 : 0, &e))) {
        say(sh, "disc.finding_failed", &e, BB_ROLE_ERROR);
        return e.code ? e.code : BBF_E_ARG;
    }
    rc = bb_rs_create(s, "research_finding", d, id, &e);
    bbf_free(d);
    if (rc == BBF_OK) {
        v->f_text[0] = 0;
        v->f_src = 0;
        if (out_id) bbf_strlcpy(out_id, id, 37);
        say(sh, "disc.finding_added", NULL, BB_ROLE_SUCCESS);
    } else say(sh, "disc.finding_failed", &e, BB_ROLE_ERROR);
    ho_clear(v);
    load(sh, s);
    return rc;
}

static int act_finding_ready(bb_shell *sh, const char *id, int ready, int del) {
    const bb_content_service *s = bb_content_svc();
    disc_view *v = V();
    bbf_error e;
    char *d;
    int i, rc;
    memset(&e, 0, sizeof e);
    for (i = 0; i < v->nfd; i++) if (!strcmp(v->fd[i].id, id)) break;
    if (i >= v->nfd) return BBF_E_NOT_FOUND;
    if (del) rc = bb_rs_delete(s, "research_finding", v->fd[i].id, v->fd[i].rev, v->fd[i].sha256, &e);
    else {
        if (!(d = bb_rs_finding_data(v->fd[i].data_json, NULL, NULL, -1, NULL, ready, NULL, 0, &e))) { say(sh, "disc.save_failed", &e, BB_ROLE_ERROR); return e.code ? e.code : BBF_E_ARG; }
        rc = bb_rs_update(s, "research_finding", v->fd[i].id, v->fd[i].rev, v->fd[i].sha256, d, NULL, &e);
        bbf_free(d);
    }
    if (rc == BBF_OK) say(sh, del ? "disc.deleted" : ready ? "disc.finding_ready" : "disc.finding_draft", NULL, BB_ROLE_SUCCESS);
    else if (rc == BBF_E_CONFLICT) say(sh, "disc.stale", NULL, BB_ROLE_ERROR);
    else say(sh, "disc.save_failed", &e, BB_ROLE_ERROR);
    ho_clear(v);
    load(sh, s);
    return rc;
}

/* planning handoff: preview on the brief head read now (exact base for the apply) */
static int act_handoff_prepare(bb_shell *sh) {
    const bb_content_service *s = bb_content_svc();
    disc_view *v = V();
    bb_rs_session *x = session(v->sel);
    bbf_error e;
    bb_brief *b;
    char *j;
    int rc = BBF_OK;
    memset(&e, 0, sizeof e);
    ho_clear(v);
    if (!x) return BBF_E_NOT_FOUND;
    if (!x->content_id[0] || !content_of(x->content_id)) { say(sh, "disc.handoff_no_content", NULL, BB_ROLE_WARNING); return BBF_E_STATE; }
    b = (bb_brief *)bbf_alloc(sizeof *b);
    if (!b) return BBF_E_INTERNAL;
    if (!(j = bb_brief_list_json(s, &e))) { say(sh, "disc.handoff_failed", &e, BB_ROLE_ERROR); bbf_free(b); return e.code ? e.code : BBF_E_IO; }
    if (bb_brief_find(j, x->content_id, b) != 0) rc = BBF_E_FORMAT;
    bbf_free(j);
    if (!rc && b->live_count > 1) rc = BBF_E_CONFLICT;   /* two live briefs: the brief page states the conflict; nothing written here */
    if (!rc && b->unfit) rc = BBF_E_STATE;
    if (!rc) {
        v->ho_json = bb_rs_handoff_build(b->present ? b->data_json : NULL, x->content_id, x, v->fd, v->nfd, v->src, v->nsrc, &v->ho_rep, &e);
        if (!v->ho_json) rc = e.code ? e.code : BBF_E_ARG;
    }
    if (rc) {
        if (rc == BBF_E_STATE && v->ho_rep.ready_findings == 0 && !b->unfit) say(sh, "disc.handoff_none_ready", NULL, BB_ROLE_WARNING);
        else if (rc == BBF_E_CONFLICT) say(sh, "disc.handoff_two_briefs", NULL, BB_ROLE_ERROR);
        else if (b->unfit) say(sh, "disc.handoff_unfit", NULL, BB_ROLE_ERROR);
        else say(sh, "disc.handoff_failed", &e, BB_ROLE_ERROR);
        bb_brief_free(b);
        bbf_free(b);
        ho_clear(v);
        return rc;
    }
    v->ho_state = 1;
    bbf_strlcpy(v->ho_for, x->id, sizeof v->ho_for);
    v->ho_sess_rev = x->rev;
    bbf_strlcpy(v->ho_content, x->content_id, sizeof v->ho_content);
    bbf_strlcpy(v->ho_brief, b->present ? b->id : "", sizeof v->ho_brief);
    bbf_strlcpy(v->ho_sha, b->present ? b->sha256 : "", sizeof v->ho_sha);
    v->ho_rev = b->present ? b->rev : 0;
    bb_brief_free(b);
    bbf_free(b);
    v->msg[0] = 0;
    return BBF_OK;
}

static int act_handoff_apply(bb_shell *sh) {
    const bb_content_service *s = bb_content_svc();
    disc_view *v = V();
    bbf_error e;
    long long nrev = 0;
    char nsha[65], op[37];
    int rc;
    memset(&e, 0, sizeof e);
    if (v->ho_state != 1 || !v->ho_json || strcmp(v->ho_for, v->sel)) return BBF_E_STATE;
    rc = bb_brief_save(s, v->ho_content, v->ho_brief[0] ? v->ho_brief : NULL, v->ho_rev, v->ho_sha, v->ho_json, &nrev, nsha, op, &e);
    if (rc == BBF_OK) say(sh, "disc.handoff_done", NULL, BB_ROLE_SUCCESS);
    else if (rc == BBF_E_CONFLICT) say(sh, "disc.handoff_stale", NULL, BB_ROLE_ERROR);
    else say(sh, "disc.handoff_failed", &e, BB_ROLE_ERROR);
    ho_clear(v);
    load(sh, s);
    return rc;
}

/* controls record one request; it runs after the frame's last row access */
static void request(int kind, int a, const char *id, const char *id2) {
    disc_view *v = V();
    memset(&v->req, 0, sizeof v->req);
    v->req.kind = kind;
    v->req.a = a;
    bbf_strlcpy(v->req.id, id ? id : "", sizeof v->req.id);
    bbf_strlcpy(v->req.id2, id2 ? id2 : "", sizeof v->req.id2);
}
static void run_request(bb_shell *sh) {
    disc_view *v = V();
    disc_req r = v->req;
    const bb_rs_source *x;
    memset(&v->req, 0, sizeof v->req);
    switch (r.kind) {
    case RQ_SESSION_NEW: act_session_new(sh, v->n_title, v->n_topic, NULL); break;
    case RQ_SESSION_SAVE: {
        const char *cid = v->e_content > 0 && v->e_content <= v->nitems ? v->items[v->e_content - 1].id : "";
        act_session_save(sh, v->e_title, v->e_topic, cid, -1);
        break;
    }
    case RQ_SESSION_ARCHIVE: act_session_save(sh, NULL, NULL, NULL, r.a); break;
    case RQ_SESSION_SRC_ADD: act_session_source(sh, r.id, 1); v->s_add = 0; break;
    case RQ_SESSION_SRC_DEL: act_session_source(sh, r.id, 0); break;
    case RQ_FINDING_NEW:
        x = v->f_src > 0 ? live_source(v->f_src - 1) : NULL;
        act_finding_new(sh, v->f_topic, v->f_intent, v->f_text, v->f_ready, x ? x->id : NULL, NULL);
        break;
    case RQ_FINDING_READY: act_finding_ready(sh, r.id, r.a, 0); break;
    case RQ_FINDING_DEL: act_finding_ready(sh, r.id, 0, 1); break;
    case RQ_SOURCE_NEW: {
        bb_rs_source_in in;
        const bb_rs_session *ses = v->a_session > 0 && v->a_session <= v->nss ? &v->ss[v->a_session - 1] : NULL;
        char sid[37];
        memset(&in, 0, sizeof in);
        in.url = v->a_url; in.label = v->a_label; in.author = v->a_author; in.note = v->a_note;
        in.views = v->a_views; in.likes = v->a_likes; in.tags = v->a_tags; in.media = v->a_media;
        bbf_strlcpy(sid, ses ? ses->id : "", sizeof sid);
        act_source_new(sh, &in, sid, NULL);
        break;
    }
    case RQ_SOURCE_AVAIL: act_source_edit(sh, r.id, r.a, -1, NULL); break;
    case RQ_SOURCE_VERIFY: act_source_edit(sh, r.id, -1, r.a, NULL); break;
    case RQ_SOURCE_NOTE: act_source_edit(sh, r.id, -1, -1, v->r_note); break;
    case RQ_SOURCE_DEL: act_source_delete(sh, r.id); break;
    case RQ_HANDOFF_PREPARE: act_handoff_prepare(sh); break;
    case RQ_HANDOFF_APPLY: act_handoff_apply(sh); break;
    default: return;
    }
    v->reqs_run++;
}

/* ------------------------------------------------------------------ labels */
static const char *intent_key(int i) {
    static const char *const k[BB_RS_INTENT_COUNT] = { "disc.intent.hook", "disc.intent.format", "disc.intent.story", "disc.intent.fact",
                                                       "disc.intent.audience", "disc.intent.cta", "disc.intent.observation", "disc.intent.other" };
    return k[i >= 0 && i < BB_RS_INTENT_COUNT ? i : BB_RS_INTENT_OTHER];
}
static const char *media_key(int m) {
    static const char *const k[BB_RS_MEDIA_COUNT] = { "disc.media.reel", "disc.media.image", "disc.media.carousel", "disc.media.article",
                                                      "disc.media.video", "disc.media.other", "disc.media.unknown" };
    return k[m >= 0 && m < BB_RS_MEDIA_COUNT ? m : BB_RS_MEDIA_UNKNOWN];
}
static const char *media_icon(int m) {
    switch (m) {
    case BB_RS_MEDIA_REEL: case BB_RS_MEDIA_VIDEO: return CUI_ICON_VIDEO;
    case BB_RS_MEDIA_IMAGE: case BB_RS_MEDIA_CAROUSEL: return CUI_ICON_IMAGE;
    case BB_RS_MEDIA_ARTICLE: return CUI_ICON_FILE_TEXT;
    default: return CUI_ICON_LINK;
    }
}
static const char *avail_key(int a) {
    return a == BB_RS_AVAIL_REACHABLE ? "disc.avail.reachable" : a == BB_RS_AVAIL_UNREACHABLE ? "disc.avail.unreachable" : "disc.avail.not_checked";
}
static const char *metric_key(int m) {
    static const char *const k[BB_RS_METRIC_COUNT] = { "disc.metric.views", "disc.metric.likes", "disc.metric.comments", "disc.metric.saves", "disc.metric.shares" };
    return k[m >= 0 && m < BB_RS_METRIC_COUNT ? m : 0];
}
/* any metric the user entered (views, likes, comments, saves or shares) */
static int any_metric(const bb_rs_source *x) {
    int k;
    for (k = 0; k < BB_RS_METRIC_COUNT; k++) if (x->metric[k] >= 0) return 1;
    return 0;
}
/* "Views 182,400   Likes —" plus every other metric the user entered ("Saves 90"); never 0 for a value the user did
 * not enter. C-3: a source with only comments / saves / shares shows those, not "not provided". */
static void metric_line(bb_shell *sh, const bb_rs_source *x, char *out, size_t cap) {
    char a[64], one[300], acc[1200];
    int k;
    acc[0] = 0;
    for (k = 0; k < BB_RS_METRIC_COUNT; k++) {
        if (k >= 2 && x->metric[k] < 0) continue;   /* views and likes always (— when not entered), the rest when entered */
        if (x->metric[k] >= 0) num(sh, x->metric[k], a, sizeof a);
        else join(a, sizeof a, "\xE2\x80\x94", NULL, NULL);
        join(one, sizeof one, bb_t(sh, metric_key(k)), " ", a);
        if (!acc[0]) join(acc, sizeof acc, one, NULL, NULL);
        else { char t[1200]; join(t, sizeof t, acc, "   ", one); join(acc, sizeof acc, t, NULL, NULL); }
    }
    join(out, cap, acc, NULL, NULL);
}
/* "Brand Kooch Travel · Workspace Kooch Travel Studio · on this device only" */
static void scope_line(bb_shell *sh, char *out, size_t cap) {
    disc_view *v = V();
    char a[900], b[900], ab[1900];
    join(a, sizeof a, bb_t(sh, "disc.scope_brand"), " ", v->brand_name[0] ? v->brand_name : "\xE2\x80\x94");
    join(b, sizeof b, bb_t(sh, "disc.scope_ws"), " ", v->ws_name[0] ? v->ws_name : "\xE2\x80\x94");
    join(ab, sizeof ab, a, " \xC2\xB7 ", b);
    join(out, cap, ab, " \xC2\xB7 ", bb_t(sh, "disc.scope_local"));
}

/* ------------------------------------------------------------------ header */
int bb_discovery_is_screen(int screen) {
    return screen >= 0 && (screen == bb_router_find_id("DISC-01") || screen == bb_router_find_id("DISC-02") || screen == bb_router_find_id("DISC-03"));
}
int bb_discovery_header(bb_shell *sh, int screen, char *title, size_t tcap, char *sub, size_t scap) {
    const bb_content_service *s = bb_content_svc();
    disc_view *v = V();
    if (!bb_discovery_is_screen(screen)) return 0;
    join(title, tcap, bb_t(sh, screen == bb_router_find_id("DISC-02") ? "screen.DISC-02" : "disc.title"), NULL, NULL);
    if (screen == bb_router_find_id("DISC-03")) { sub[0] = 0; return 1; }
    if (s->available) {
        scope_check(s);
        if (v->loaded && v->rc == BBF_OK) {
            char n1[32], n2[32], l[200];
            num(sh, v->nlive, n1, sizeof n1);
            num(sh, v->nss, n2, sizeof n2);
            /* O-1: singular wording for exactly one (FA keeps the singular noun after any numeral) */
            if (screen == bb_router_find_id("DISC-02")) join(l, sizeof l, n1, " ", bb_t(sh, v->nlive == 1 ? "disc.sub_library_one" : "disc.sub_library"));
            else {
                char a[100];
                join(a, sizeof a, n2, " ", bb_t(sh, v->nss == 1 ? "disc.sub_session_one" : "disc.sub_sessions"));
                join(l, sizeof l, a, " \xC2\xB7 ", n1);
                join(a, sizeof a, l, " ", bb_t(sh, v->nlive == 1 ? "disc.sub_ref_one" : "disc.sub_refs"));
                join(l, sizeof l, a, NULL, NULL);
            }
            join(sub, scap, l, " \xC2\xB7 ", bb_t(sh, "disc.sub_local"));
            return 1;
        }
    }
    join(sub, scap, bb_t(sh, "disc.sub"), NULL, NULL);
    return 1;
}

void bb_discovery_header_actions(bb_shell *sh, int screen) {
    cui_ctx *ui = sh->ui;
    const bb_content_service *s = bb_content_svc();
    disc_view *v = V();
    if (!bb_discovery_is_screen(screen) || !s->available) return;
    if (screen == bb_router_find_id("DISC-01")) {
        if (cui_button(ui, bb_t(sh, "disc.import_link"), .variant = CUI_BUTTON_OUTLINE, .icon = CUI_ICON_LINK)) {
            bbf_error e;
            v->add_open = true;
            bb_router_navigate_id(&sh->st->router, "DISC-02", NULL, 0, &e);
        }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.import_link"), "", 0u);
    } else if (screen == bb_router_find_id("DISC-02")) {
        if (cui_button(ui, bb_t(sh, "disc.add_reference"), .variant = CUI_BUTTON_PRIMARY, .icon = CUI_ICON_PLUS, .selected = v->add_open))
            v->add_open = !v->add_open;
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.add_reference"), "", 0u);
    } else {
        const bb_location *loc = bb_router_current(&sh->st->router);
        const bb_rs_source *x = source(loc->nparams > 0 ? loc->val[0] : "");
        bool can = x && !x->deleted && !strncmp(x->url, "https://", 8);   /* https only, as the Agent's link rule */
        if (cui_button(ui, bb_t(sh, "disc.open_source"), .variant = CUI_BUTTON_GHOST, .icon = CUI_ICON_EXTERNAL_LINK, .disabled = !can,
                       .tooltip = bb_t(sh, can ? "disc.open_source_why" : "disc.open_source_https")) && can) {
#if defined(BB_UI_WIN32)
            cui_app_open_url(x->url);   /* the user's own browser, on an explicit click; nothing is fetched by Blueberry */
#endif
        }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.open_source"), bb_t(sh, "disc.open_source_why"), can ? 0u : CUI_A11Y_DISABLED);
    }
    cui_gap(ui, 6);
}

/* ------------------------------------------------------------------ shared pieces */
static void message_line(bb_shell *sh) {
    disc_view *v = V();
    if (!v->msg[0]) return;
    bb_status_line(sh, v->msg_role == BB_ROLE_SUCCESS ? "circle-check" : v->msg_role == BB_ROLE_WARNING ? "circle-alert" : "circle-x",
                   v->msg_role, v->msg);
}

/* G01 notice (DISC-01 banner): the provider gate, what is shown instead, the manual alternative */
static void g01_banner(bb_shell *sh) {
    bb_notice n;
    memset(&n, 0, sizeof n);
    n.kind = BB_NOTICE_LIMITATION;
    n.title = bb_t(sh, "disc.g01_title");
    n.body = bb_t(sh, "disc.g01_body");
    n.action = bb_t(sh, "disc.add_manually");
    n.action_icon = CUI_ICON_LINK;
    if (bb_capability_notice(sh, "disc-g01", &n)) {
        bbf_error e;
        V()->add_open = true;
        bb_router_navigate_id(&sh->st->router, "DISC-02", NULL, 0, &e);
    }
}

/* one reference card (DISC-01 results, DISC-02 library, session references) */
static void ref_card(bb_shell *sh, const bb_rs_source *x, float w, const char *remove_from_session) {
    cui_ctx *ui = sh->ui;
    char l[600], m[400], acc[BB_RS_LABEL_BUF + 64];
    cui_push_id(ui, x->id);
    cui_column(ui, .width = w > 0 ? CUI_PX(w) : CUI_FILL, .gap = 6, .pad = 12, .radius = 12, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER),
               .bg = bb_c(sh, BB_ROLE_SURFACE), .id = "ref-card") {
        cui_row(ui, .gap = 6, .wrap = true, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
            cui_badge(ui, bb_t(sh, media_key(x->media)), .tone = CUI_TONE_NEUTRAL, .icon = media_icon(x->media), .size = CUI_SIZE_SM);
            if (x->deleted) cui_badge(ui, bb_t(sh, "disc.removed"), .tone = CUI_TONE_DANGER, .size = CUI_SIZE_SM);
            else if (x->avail == BB_RS_AVAIL_UNREACHABLE) cui_badge(ui, bb_t(sh, "disc.avail.unreachable"), .tone = CUI_TONE_WARNING, .size = CUI_SIZE_SM, .icon = CUI_ICON_TRIANGLE_ALERT);
            if (x->verified) cui_badge(ui, bb_t(sh, "disc.verified"), .tone = CUI_TONE_SUCCESS, .size = CUI_SIZE_SM, .icon = CUI_ICON_BADGE_CHECK);
        }
        cui_text(ui, x->deleted ? bb_t(sh, "disc.removed_ref") : x->label, .font = sh->f_semibold, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
        {
            char au[BB_RS_SHORT_BUF + 32];
            if (x->author[0]) ltr(x->author, au, sizeof au);
            join(l, sizeof l, x->author[0] ? au : bb_t(sh, "disc.no_author"), " \xC2\xB7 ", bb_t(sh, "disc.added_by_you"));
        }
        cui_text(ui, l, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL, .nowrap = true);
        if (!x->deleted) {
            metric_line(sh, x, m, sizeof m);
            cui_text(ui, m, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL, .nowrap = true);
            if (any_metric(x)) {
                char d[40];
                date_disp(sh, x->observed_on, d, sizeof d);
                join(l, sizeof l, bb_t(sh, "disc.user_entered_on"), " ", d);
                cui_text(ui, l, .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL, .nowrap = true);
            } else cui_text(ui, bb_t(sh, "disc.metrics_not_provided"), .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL, .nowrap = true);
            if (x->note && x->note[0]) cui_text(ui, x->note, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
            if (x->tags[0]) cui_text(ui, x->tags, .size = 12, .color = bb_c(sh, BB_ROLE_ACCENT), .width = CUI_FILL);
        }
        cui_row(ui, .gap = 6, .width = CUI_FILL) {
            if (!x->deleted) {
                join(acc, sizeof acc, bb_t(sh, "disc.open_ref"), " ", x->label);
                if (cui_button(ui, bb_t(sh, "disc.open_ref"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon_right = CUI_ICON_CHEVRON_RIGHT))
                    open_ref(sh, x->id);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, acc, x->id, 0u);
            }
            if (remove_from_session) {
                if (cui_button(ui, bb_t(sh, "disc.remove_from_session"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM))
                    request(RQ_SESSION_SRC_DEL, 0, x->id, remove_from_session);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.remove_from_session"), x->id, 0u);
            }
        }
    }
    cui_pop_id(ui);
}

/* card columns from the width the grid really has: the page body's latest layout less the fixed columns beside the
 * grid (never the grid's own rectangle, which grows with its content); first frame: the window less the shell */
static float body_width(bb_shell *sh, const char *body_id) {
    cui_rect r = cui_get_rect(sh->ui, cui_make_id(sh->ui, body_id));
    if (r.w > 0) return r.w;
    return (float)sh->width - (sh->st->sidebar_collapsed ? 68.0f : 252.0f) - 52.0f - (sh->dock_open ? 341.0f : 0.0f);
}
static void ref_grid(bb_shell *sh, const char *gid, const int *idx, int n, const char *remove_from_session, float avail) {
    cui_ctx *ui = sh->ui;
    int cols = avail >= 1100.0f ? 4 : avail >= 780.0f ? 3 : avail >= 500.0f ? 2 : 1, i;
    float w = (avail - 12.0f * (float)(cols - 1)) / (float)cols - 2.0f;
    if (w < 200.0f) w = 200.0f;
    cui_column(ui, .width = CUI_FILL, .gap = 12, .id = gid) {
        for (i = 0; i < n; i += cols) {
            int k;
            cui_row(ui, .width = CUI_FILL, .gap = 12, .align = CUI_ALIGN_START) {
                for (k = i; k < i + cols && k < n; k++) ref_card(sh, &V()->src[idx[k]], w, remove_from_session);
            }
        }
    }
}

/* the disabled live-source rail of DISC-01 (truthful: each one says why) */
static void sources_rail(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    disc_view *v = V();
    static const char *const off[] = { "disc.src.watchlist", "disc.src.my_posts", "disc.src.web", "disc.src.public_reels" };
    char l[200], n[32];
    size_t i;
    bool on = true;
    cui_text(ui, bb_t(sh, "disc.sources"), .font = sh->f_semibold, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
    num(sh, v->nlive, n, sizeof n);
    join(l, sizeof l, bb_t(sh, "disc.src.saved"), " ", n);
    cui_checkbox(ui, l, &on, .disabled = true, .description = bb_t(sh, "disc.src.saved_why"));
    for (i = 0; i < sizeof off / sizeof off[0]; i++) {
        cui_id rid = cui_row_begin(ui, &(cui_box){ .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .id = off[i] });
        bb_icon(sh, "lock", 14, bb_c(sh, BB_ROLE_TEXT_MUTED));
        cui_text(ui, bb_t(sh, off[i]), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
        cui_badge(ui, bb_t(sh, "disc.unavailable"), .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM);
        cui_box_end(ui);
        /* the row is the control UIA reads: its name, why it is off, disabled */
        bb_a11y(sh, rid, CUI_A11Y_TEXT, bb_t(sh, off[i]), bb_t(sh, "disc.unavailable_g01"), CUI_A11Y_DISABLED);
    }
    cui_text(ui, bb_t(sh, "disc.unavailable_g01"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
}

/* data quality (truthful counts of what the user saved; nothing estimated) */
static void data_quality(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    disc_view *v = V();
    int i, with_views = 0, unreachable = 0, verified = 0;
    char a[32], b[32], l[300];
    for (i = 0; i < v->nsrc; i++) {
        if (v->src[i].deleted) continue;
        if (v->src[i].metric[BB_RS_METRIC_VIEWS] >= 0) with_views++;
        if (v->src[i].avail == BB_RS_AVAIL_UNREACHABLE) unreachable++;
        if (v->src[i].verified) verified++;
    }
    cui_column(ui, .width = CUI_FILL, .gap = 4, .pad = 12, .radius = 10, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .id = "disc-quality") {
        cui_text(ui, bb_t(sh, "disc.quality"), .font = sh->f_semibold, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
        num(sh, v->nlive, a, sizeof a);
        join(l, sizeof l, bb_t(sh, "disc.q.saved"), " ", a);
        cui_text(ui, l, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
        num(sh, v->nlive - with_views, a, sizeof a);
        join(l, sizeof l, bb_t(sh, "disc.q.no_views"), " ", a);
        cui_text(ui, l, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
        num(sh, verified, a, sizeof a);
        num(sh, unreachable, b, sizeof b);
        join(l, sizeof l, bb_t(sh, "disc.q.verified"), " ", a);
        cui_text(ui, l, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
        join(l, sizeof l, bb_t(sh, "disc.q.unreachable"), " ", b);
        cui_text(ui, l, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
        cui_text(ui, bb_t(sh, "disc.q.freshness"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
    }
}

/* ------------------------------------------------------------------ DISC-01 */
#define DISC01_WIDE_BODY 900.0f   /* the rail sits beside the session from this body width (1280 px windows included) */
static float main_width(bb_shell *sh) {   /* the DISC-01 main column: body less the 270 px rail and the gap when wide */
    float b = body_width(sh, "disc-body");
    return b >= DISC01_WIDE_BODY ? b - 270.0f - 16.0f : b;
}
static void session_list(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    disc_view *v = V();
    int i, shown = 0;
    cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER) {
        cui_text(ui, bb_t(sh, "disc.sessions"), .font = sh->f_semibold, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
        if (cui_button(ui, bb_t(sh, "disc.new_session"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_PLUS, .selected = v->new_open))
            v->new_open = !v->new_open;
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.new_session"), "", 0u);
    }
    if (v->new_open) {
        cui_column(ui, .width = CUI_FILL, .gap = 8, .pad = 10, .radius = 10, .border = 1, .border_color = bb_c(sh, BB_ROLE_ACCENT_SOFT), .id = "disc-new-session") {
            cui_input(ui, "disc-n-title", v->n_title, sizeof v->n_title, .label = bb_t(sh, "disc.session_title"), .placeholder = bb_t(sh, "disc.session_title_ph"), .width = CUI_FILL);
            bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "disc.session_title"), v->n_title, 0u);   /* UIA Name of the field (window test DW-C) */
            cui_input(ui, "disc-n-topic", v->n_topic, sizeof v->n_topic, .label = bb_t(sh, "disc.topic"), .placeholder = bb_t(sh, "disc.topic_ph"), .width = CUI_FILL);
            bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "disc.topic"), v->n_topic, 0u);   /* UIA Name of the field (window test DW-C) */
            if (cui_button(ui, bb_t(sh, "disc.create_session"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM, .disabled = !v->n_title[0]))
                request(RQ_SESSION_NEW, 0, NULL, NULL);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.create_session"), "", v->n_title[0] ? 0u : CUI_A11Y_DISABLED);
        }
    }
    for (i = 0; i < v->nss; i++) {
        bb_rs_session *x = &v->ss[i];
        char l[1200], cnt[32];
        bool sel = !strcmp(x->id, v->sel);
        if (x->archived && !v->show_archived && !sel) continue;
        shown++;
        num(sh, findings_of(x->id), cnt, sizeof cnt);
        cui_push_id(ui, x->id);
        cui_row(ui, .width = CUI_FILL, .gap = 6, .align = CUI_ALIGN_CENTER) {
            if (cui_button(ui, x->title, .variant = sel ? CUI_BUTTON_SECONDARY : CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .full_width = true,
                           .icon = x->archived ? CUI_ICON_LOCK : CUI_ICON_NOTEBOOK_PEN, .selected = sel)) {
                bbf_strlcpy(v->sel, x->id, sizeof v->sel);
                v->e_for[0] = 0;
                ho_clear(v);
                v->msg[0] = 0;
            }
            join(l, sizeof l, x->title, " \xC2\xB7 ", x->archived ? bb_t(sh, "disc.archived_badge") : bb_t(sh, "disc.open_badge"));
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, l, x->id, sel ? CUI_A11Y_SELECTED : 0u);
            cui_text(ui, cnt, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
        }
        cui_pop_id(ui);
    }
    if (!shown) cui_text(ui, bb_t(sh, "disc.no_sessions"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
    {
        int arch = 0;
        for (i = 0; i < v->nss; i++) arch += v->ss[i].archived;
        if (arch) cui_checkbox(ui, bb_t(sh, "disc.show_archived"), &v->show_archived, .disabled = false);
    }
}

static void findings_by_topic(bb_shell *sh, const bb_rs_session *x) {
    cui_ctx *ui = sh->ui;
    disc_view *v = V();
    int i, j, k;
    char done[64][37];
    int ndone = 0;
    if (!findings_of(x->id)) {
        cui_text(ui, bb_t(sh, "disc.no_findings"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
        return;
    }
    /* group: topic (first appearance order), inside it by intent order */
    for (i = 0; i < v->nfd; i++) {
        const char *topic = v->fd[i].topic;
        int seen = 0;
        if (strcmp(v->fd[i].session_id, x->id)) continue;
        for (k = 0; k < ndone; k++) if (!strcmp(done[k], v->fd[i].id)) seen = 1;
        if (seen) continue;
        cui_text(ui, topic, .font = sh->f_semibold, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
        for (k = 0; k < BB_RS_INTENT_COUNT; k++) {
            for (j = i; j < v->nfd; j++) {
                const bb_rs_finding *f = &v->fd[j];
                char acc[600];
                int s;
                if (strcmp(f->session_id, x->id) || strcmp(f->topic, topic) || f->intent != k) continue;
                if (ndone < 64) bbf_strlcpy(done[ndone++], f->id, 37);
                cui_push_id(ui, f->id);
                cui_column(ui, .width = CUI_FILL, .gap = 4, .pad = 10, .radius = 8, .border = 1, .border_color = bb_c(sh, BB_ROLE_BORDER), .id = "finding") {
                    cui_row(ui, .gap = 6, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .wrap = true) {
                        cui_badge(ui, bb_t(sh, intent_key(f->intent)), .tone = f->intent == BB_RS_INTENT_OBSERVATION ? CUI_TONE_INFO : CUI_TONE_ACCENT, .size = CUI_SIZE_SM);
                        cui_badge(ui, bb_t(sh, f->ready ? "disc.ready" : "disc.draft"), .tone = f->ready ? CUI_TONE_SUCCESS : CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM);
                    }
                    cui_text(ui, f->text, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
                    for (s = 0; s < f->nsrc; s++) {
                        const bb_rs_source *c = source(f->src[s]);
                        if (!c || c->deleted) bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, bb_t(sh, "disc.cited_removed"));
                        else {
                            char l[BB_RS_LABEL_BUF + 64];
                            join(l, sizeof l, bb_t(sh, "disc.cites"), " ", c->label);
                            bb_status_line(sh, "link", BB_ROLE_TEXT_MUTED, l);
                        }
                    }
                    cui_row(ui, .gap = 6) {
                        if (cui_button(ui, bb_t(sh, f->ready ? "disc.mark_draft" : "disc.mark_ready"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM))
                            request(RQ_FINDING_READY, !f->ready, f->id, NULL);
                        join(acc, sizeof acc, bb_t(sh, f->ready ? "disc.mark_draft" : "disc.mark_ready"), " \xC2\xB7 ", f->topic);
                        bb_a11y(sh, 0, CUI_A11Y_BUTTON, acc, f->id, 0u);
                        if (cui_button(ui, bb_t(sh, "disc.delete"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon = CUI_ICON_TRASH_2))
                            request(RQ_FINDING_DEL, 0, f->id, NULL);
                        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.delete"), f->id, 0u);
                    }
                }
                cui_pop_id(ui);
            }
        }
    }
}

static void handoff_panel(bb_shell *sh, const bb_rs_session *x) {
    cui_ctx *ui = sh->ui;
    disc_view *v = V();
    const bb_cnt_row *c = content_of(x->content_id);
    char l[1200], a[32], b[32];
    bb_panel_begin_id(sh, "disc-handoff", bb_t(sh, "disc.handoff"), "file-text");
    cui_text(ui, bb_t(sh, "disc.handoff_why"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
    if (!c) bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, x->content_id[0] ? "disc.content_missing" : "disc.handoff_no_content"));
    else {
        join(l, sizeof l, bb_t(sh, "disc.handoff_target"), " ", c->title);
        bb_status_line(sh, "link", BB_ROLE_TEXT_MUTED, l);
    }
    if (v->ho_state == 1 && !strcmp(v->ho_for, x->id) && v->ho_sess_rev == x->rev) {
        const bb_rs_handoff_report *r = &v->ho_rep;
        num(sh, r->filled, a, sizeof a);
        num(sh, r->refs_added, b, sizeof b);
        join(l, sizeof l, bb_t(sh, "disc.ho_filled"), " ", a);
        bb_status_line(sh, "circle-check", BB_ROLE_SUCCESS, l);
        join(l, sizeof l, bb_t(sh, "disc.ho_refs"), " ", b);
        bb_status_line(sh, "circle-check", BB_ROLE_SUCCESS, l);
        if (r->kept) { num(sh, r->kept, a, sizeof a); join(l, sizeof l, bb_t(sh, "disc.ho_kept"), " ", a); bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, l); }
        if (r->refs_skipped_http) { num(sh, r->refs_skipped_http, a, sizeof a); join(l, sizeof l, bb_t(sh, "disc.ho_http"), " ", a); bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, l); }
        if (r->refs_skipped_missing) { num(sh, r->refs_skipped_missing, a, sizeof a); join(l, sizeof l, bb_t(sh, "disc.ho_missing"), " ", a); bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, l); }
        if (r->refs_over_limit) { num(sh, r->refs_over_limit, a, sizeof a); join(l, sizeof l, bb_t(sh, "disc.ho_limit"), " ", a); bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, l); }
        bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, v->ho_rev > 0 ? "disc.ho_update" : "disc.ho_create"));
        cui_row(ui, .gap = 8) {
            if (cui_button(ui, bb_t(sh, "disc.apply_brief"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM, .icon = CUI_ICON_CHECK))
                request(RQ_HANDOFF_APPLY, 0, NULL, NULL);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.apply_brief"), "", 0u);
            if (cui_button(ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) ho_clear(v);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "common.cancel"), "", 0u);
        }
    } else {
        bool can = c != NULL;
        if (cui_button(ui, bb_t(sh, "disc.prepare_brief"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_FILE_TEXT, .disabled = !can,
                       .tooltip = can ? NULL : bb_t(sh, "disc.handoff_no_content")))
            request(RQ_HANDOFF_PREPARE, 0, NULL, NULL);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.prepare_brief"), can ? "" : bb_t(sh, "disc.handoff_no_content"), can ? 0u : CUI_A11Y_DISABLED);
    }
    bb_panel_end(sh);
}

static void session_panel(bb_shell *sh, bb_rs_session *x) {
    cui_ctx *ui = sh->ui;
    disc_view *v = V();
    const char *items[1 + 512], *intents[BB_RS_INTENT_COUNT];
    const char **srcs;
    int i, n, nlive = 0;
    char l[1600], when_s[80];
    if (strcmp(v->e_for, x->id) || v->e_rev != x->rev) {   /* edit fields follow the head the user sees */
        bbf_strlcpy(v->e_for, x->id, sizeof v->e_for);
        v->e_rev = x->rev;
        bbf_strlcpy(v->e_title, x->title, sizeof v->e_title);
        bbf_strlcpy(v->e_topic, x->topic, sizeof v->e_topic);
        v->e_content = 0;
        for (i = 0; i < v->nitems && i < 512; i++) if (!strcmp(v->items[i].id, x->content_id)) v->e_content = i + 1;
    }
    bb_panel_begin_id(sh, "disc-session", NULL, NULL);
    cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER) {
        cui_text(ui, x->title, .font = sh->f_semibold, .size = 18, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
        cui_badge(ui, bb_t(sh, x->archived ? "disc.archived_badge" : "disc.open_badge"), .tone = x->archived ? CUI_TONE_NEUTRAL : CUI_TONE_SUCCESS, .size = CUI_SIZE_SM);
        if (cui_button(ui, bb_t(sh, x->archived ? "disc.reopen" : "disc.archive"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM))
            request(RQ_SESSION_ARCHIVE, x->archived ? 0 : 1, x->id, NULL);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, x->archived ? "disc.reopen" : "disc.archive"), x->id, 0u);
    }
    when(sh, x->updated_at, when_s, sizeof when_s);
    join(l, sizeof l, bb_t(sh, "disc.updated"), " ", when_s);
    cui_text(ui, l, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
    scope_line(sh, l, sizeof l);
    bb_status_line(sh, "lock", BB_ROLE_TEXT_MUTED, l);
    cui_row(ui, .width = CUI_FILL, .gap = 10, .wrap = true) {
        cui_input(ui, "disc-e-title", v->e_title, sizeof v->e_title, .label = bb_t(sh, "disc.session_title"), .width = CUI_GROW(1), .disabled = x->archived);
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "disc.session_title"), v->e_title, (x->archived) ? CUI_A11Y_DISABLED : 0u);   /* UIA Name of the field (window test DW-C) */
        cui_input(ui, "disc-e-topic", v->e_topic, sizeof v->e_topic, .label = bb_t(sh, "disc.topic"), .width = CUI_GROW(1), .disabled = x->archived);
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "disc.topic"), v->e_topic, (x->archived) ? CUI_A11Y_DISABLED : 0u);   /* UIA Name of the field (window test DW-C) */
    }
    items[0] = bb_t(sh, "disc.no_content");
    n = v->nitems < 512 ? v->nitems : 512;
    for (i = 0; i < n; i++) items[i + 1] = v->items[i].title;
    cui_row(ui, .width = CUI_FILL, .gap = 10, .align = CUI_ALIGN_END) {
        cui_select(ui, "disc-e-content", items, 1 + n, &v->e_content, .label = bb_t(sh, "disc.content_link"), .width = CUI_GROW(1), .disabled = x->archived,
                   .searchable = n > 8);
        if (cui_button(ui, bb_t(sh, "disc.save"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM, .disabled = x->archived || !v->e_title[0]))
            request(RQ_SESSION_SAVE, 0, x->id, NULL);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.save"), x->id, x->archived ? CUI_A11Y_DISABLED : 0u);
    }
    if (x->content_id[0] && !content_of(x->content_id)) bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, bb_t(sh, "disc.content_missing"));
    bb_panel_end(sh);

    /* findings by topic and content intent */
    bb_panel_begin_id(sh, "disc-findings", bb_t(sh, "disc.findings"), "list-checks");
    findings_by_topic(sh, x);
    if (!x->archived) {
        for (i = 0; i < BB_RS_INTENT_COUNT; i++) intents[i] = bb_t(sh, intent_key(i));
        srcs = (const char **)bbf_alloc((size_t)(v->nsrc + 1) * sizeof *srcs);
        if (srcs) {
            srcs[0] = bb_t(sh, "disc.no_source");
            for (i = 0; i < v->nsrc; i++) if (!v->src[i].deleted) srcs[1 + nlive++] = v->src[i].label;
            cui_column(ui, .width = CUI_FILL, .gap = 8, .pad = 10, .radius = 10, .border = 1, .border_color = bb_c(sh, BB_ROLE_ACCENT_SOFT), .id = "disc-new-finding") {
                cui_text(ui, bb_t(sh, "disc.add_finding"), .font = sh->f_medium, .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT));
                cui_row(ui, .width = CUI_FILL, .gap = 10, .wrap = true) {
                    cui_input(ui, "disc-f-topic", v->f_topic, sizeof v->f_topic, .label = bb_t(sh, "disc.finding_topic"), .placeholder = bb_t(sh, "disc.finding_topic_ph"), .width = CUI_GROW(1));
                    bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "disc.finding_topic"), v->f_topic, 0u);   /* UIA Name of the field (window test DW-C) */
                    cui_select(ui, "disc-f-intent", intents, BB_RS_INTENT_COUNT, &v->f_intent, .label = bb_t(sh, "disc.intent"), .width = CUI_PX(180));
                    cui_select(ui, "disc-f-src", srcs, 1 + nlive, &v->f_src, .label = bb_t(sh, "disc.cite_source"), .width = CUI_GROW(1), .searchable = nlive > 8);
                }
                cui_textarea(ui, "disc-f-text", v->f_text, sizeof v->f_text, .placeholder = bb_t(sh, "disc.finding_text_ph"), .width = CUI_FILL, .height = 70);
                bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "disc.finding_text_ph"), v->f_text, 0u);   /* UIA Name of the field (window test DW-C) */
                cui_row(ui, .gap = 10, .align = CUI_ALIGN_CENTER) {
                    bool ready = v->f_ready != 0;
                    cui_checkbox(ui, bb_t(sh, "disc.ready_for_planning"), &ready, .disabled = false);
                    v->f_ready = ready ? 1 : 0;
                    if (cui_button(ui, bb_t(sh, "disc.add_finding_btn"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM, .icon = CUI_ICON_PLUS,
                                   .disabled = !v->f_topic[0] || !v->f_text[0]))
                        request(RQ_FINDING_NEW, 0, NULL, NULL);
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.add_finding_btn"), "", (!v->f_topic[0] || !v->f_text[0]) ? CUI_A11Y_DISABLED : 0u);
                }
            }
            bbf_free(srcs);
        }
    }
    bb_panel_end(sh);

    /* the session's references */
    bb_panel_begin_id(sh, "disc-session-refs", bb_t(sh, "disc.session_refs"), "link");
    {
        int *idx = (int *)bbf_alloc((size_t)(x->nsrc + 1) * sizeof *idx), k = 0, missing = 0;
        for (i = 0; idx && i < x->nsrc; i++) {
            int j = bb_rs_source_find(v->src, v->nsrc, x->src[i]);
            if (j < 0 || v->src[j].deleted) missing++;
            else idx[k++] = j;
        }
        if (missing) bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, bb_t(sh, "disc.session_ref_removed"));
        if (!k) cui_text(ui, bb_t(sh, "disc.session_no_refs"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
        else ref_grid(sh, "disc-session-grid", idx, k, x->archived ? NULL : x->id, main_width(sh) - 34.0f);
        bbf_free(idx);
    }
    if (!x->archived && v->nlive > 0) {
        srcs = (const char **)bbf_alloc((size_t)(v->nsrc + 1) * sizeof *srcs);
        if (srcs) {
            nlive = 0;
            srcs[0] = bb_t(sh, "disc.pick_saved");
            for (i = 0; i < v->nsrc; i++) if (!v->src[i].deleted) srcs[1 + nlive++] = v->src[i].label;
            cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_END) {
                cui_select(ui, "disc-s-add", srcs, 1 + nlive, &v->s_add, .label = bb_t(sh, "disc.add_saved_ref"), .width = CUI_GROW(1), .searchable = nlive > 8);
                if (cui_button(ui, bb_t(sh, "disc.add"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .disabled = v->s_add <= 0)) {
                    const bb_rs_source *p = live_source(v->s_add - 1);
                    if (p) request(RQ_SESSION_SRC_ADD, 0, p->id, x->id);
                }
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.add_saved_ref"), "", v->s_add <= 0 ? CUI_A11Y_DISABLED : 0u);
            }
            bbf_free(srcs);
        }
    }
    bb_panel_end(sh);
    handoff_panel(sh, x);
}

static int count_results(void) {
    disc_view *v = V();
    int i, n = 0;
    for (i = 0; i < v->nsrc; i++) if (!v->src[i].deleted && bb_rs_source_matches(&v->src[i], v->query)) n++;
    return n;
}

static void view_research(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    disc_view *v = V();
    int wide = body_width(sh, "disc-body") >= DISC01_WIDE_BODY;
    static const char *const modes[] = { "disc.mode.topic", "disc.mode.hashtag", "disc.mode.watchlist", "disc.mode.web" };
    size_t m;
    /* search row: the local library search, the live modes disabled with their reason */
    cui_row(ui, .width = CUI_FILL, .gap = 10, .align = CUI_ALIGN_CENTER, .wrap = true, .id = "disc-search-row") {
        cui_input(ui, "disc-query", v->query, sizeof v->query, .placeholder = bb_t(sh, "disc.search_ph"), .icon = CUI_ICON_SEARCH, .width = CUI_GROW(1),
                  .clearable = true, .hint = bb_t(sh, "disc.search_hint"));
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "disc.search_ph"), v->query, 0u);   /* UIA Name of the field (window test DW-C) */
        cui_row(ui, .gap = 4, .align = CUI_ALIGN_CENTER) {
            for (m = 0; m < sizeof modes / sizeof modes[0]; m++) {
                cui_button(ui, bb_t(sh, modes[m]), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .disabled = true, .tooltip = bb_t(sh, "disc.unavailable_g01"));
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, modes[m]), bb_t(sh, "disc.unavailable_g01"), CUI_A11Y_DISABLED);
            }
        }
    }
    g01_banner(sh);
    message_line(sh);
    cui_box_begin(ui, &(cui_box){ .id = "disc-body", .width = CUI_FILL, .gap = 16, .align = CUI_ALIGN_START, .dir = wide ? CUI_ROW : CUI_COLUMN });
    cui_column(ui, .width = wide ? CUI_PX(270) : CUI_FILL, .gap = 12, .id = "disc-rail") {
        session_list(sh);
        cui_separator(ui);
        sources_rail(sh);
        data_quality(sh);
    }
    cui_column(ui, .width = CUI_FILL, .gap = 12, .id = "disc-main") {
        if (v->query[0]) {
            int *idx = (int *)bbf_alloc((size_t)(v->nsrc + 1) * sizeof *idx), n = 0, i;
            char l[200], c[32];
            for (i = 0; idx && i < v->nsrc; i++) if (!v->src[i].deleted && bb_rs_source_matches(&v->src[i], v->query)) idx[n++] = i;
            num(sh, n, c, sizeof c);
            join(l, sizeof l, c, " ", bb_t(sh, n == 1 ? "disc.results_local_one" : "disc.results_local"));
            cui_text(ui, l, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
            if (!n) cui_empty_state(ui, bb_t(sh, "disc.no_results"), .icon = CUI_ICON_SEARCH, .description = bb_t(sh, "disc.no_results_body"));
            else ref_grid(sh, "disc-results", idx, n, NULL, main_width(sh));
            bbf_free(idx);
        } else {
            bb_rs_session *x = session(v->sel);
            if (x) session_panel(sh, x);
            else if (!v->nss) {
                if (cui_empty_state(ui, bb_t(sh, "disc.empty"), .icon = CUI_ICON_NOTEBOOK_PEN, .description = bb_t(sh, "disc.empty_body"),
                                    .action = bb_t(sh, "disc.new_session")))
                    v->new_open = true;
            } else cui_empty_state(ui, bb_t(sh, "disc.pick_session"), .icon = CUI_ICON_NOTEBOOK_PEN);
        }
    }
    cui_box_end(ui);
}

/* ------------------------------------------------------------------ DISC-02 */
static void add_form(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    disc_view *v = V();
    const char *medias[BB_RS_MEDIA_COUNT], *sess[1 + 256];
    int i, n = 0;
    char key[BBF_RESEARCH_KEY_MAX];
    bbf_error e;
    for (i = 0; i < BB_RS_MEDIA_COUNT; i++) medias[i] = bb_t(sh, media_key(i));
    sess[0] = bb_t(sh, "disc.no_session");
    for (i = 0; i < v->nss && n < 256; i++) sess[1 + n++] = v->ss[i].title;
    bb_panel_begin_id(sh, "disc-add", bb_t(sh, "disc.add_manually_title"), "link");
    cui_input(ui, "disc-a-url", v->a_url, sizeof v->a_url, .label = bb_t(sh, "disc.link"), .placeholder = "https://www.instagram.com/reel/\xE2\x80\xA6",
              .icon = CUI_ICON_LINK, .width = CUI_FILL);
    bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "disc.link"), v->a_url, 0u);   /* UIA Name of the field (window test DW-C) */
    memset(&e, 0, sizeof e);
    if (v->a_url[0] && bbf_research_source_key(v->a_url, key, &e) != BBF_OK)
        bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, bb_t(sh, "disc.link_invalid"));
    else if (v->a_url[0]) {   /* source identity before saving: the same link already in this brand */
        for (i = 0; i < v->nsrc; i++) if (!v->src[i].deleted && !strcmp(v->src[i].key, key)) break;
        if (i < v->nsrc) {
            bb_status_line(sh, "info", BB_ROLE_INFO, bb_t(sh, "disc.duplicate"));
            if (cui_button(ui, bb_t(sh, "disc.open_existing"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) open_ref(sh, v->src[i].id);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.open_existing"), v->src[i].id, 0u);
        }
    }
    cui_input(ui, "disc-a-label", v->a_label, sizeof v->a_label, .label = bb_t(sh, "disc.ref_title"), .placeholder = bb_t(sh, "disc.ref_title_ph"), .width = CUI_FILL);
    bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "disc.ref_title"), v->a_label, 0u);   /* UIA Name of the field (window test DW-C) */
    cui_input(ui, "disc-a-author", v->a_author, sizeof v->a_author, .label = bb_t(sh, "disc.author_label"), .placeholder = "@", .width = CUI_FILL);
    bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "disc.author_label"), v->a_author, 0u);   /* UIA Name of the field (window test DW-C) */
    cui_textarea(ui, "disc-a-note", v->a_note, sizeof v->a_note, .label = bb_t(sh, "disc.caught"), .width = CUI_FILL, .height = 64);
    bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "disc.caught"), v->a_note, 0u);   /* UIA Name of the field (window test DW-C) */
    cui_text(ui, bb_t(sh, "disc.metrics_optional"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
    cui_row(ui, .width = CUI_FILL, .gap = 8) {
        cui_input(ui, "disc-a-views", v->a_views, sizeof v->a_views, .placeholder = bb_t(sh, "disc.metric.views"), .width = CUI_GROW(1));
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "disc.metric.views"), v->a_views, 0u);   /* UIA Name of the field (window test DW-C) */
        cui_input(ui, "disc-a-likes", v->a_likes, sizeof v->a_likes, .placeholder = bb_t(sh, "disc.metric.likes"), .width = CUI_GROW(1));
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "disc.metric.likes"), v->a_likes, 0u);   /* UIA Name of the field (window test DW-C) */
    }
    cui_text(ui, bb_t(sh, "disc.user_entered_note"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
    cui_row(ui, .width = CUI_FILL, .gap = 8) {
        cui_select(ui, "disc-a-media", medias, BB_RS_MEDIA_COUNT, &v->a_media, .label = bb_t(sh, "disc.media_type"), .width = CUI_GROW(1));
        cui_select(ui, "disc-a-session", sess, 1 + n, &v->a_session, .label = bb_t(sh, "disc.to_session"), .width = CUI_GROW(1));
    }
    cui_input(ui, "disc-a-tags", v->a_tags, sizeof v->a_tags, .label = bb_t(sh, "disc.tags"), .placeholder = "#hook #silence", .width = CUI_FILL);
    bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "disc.tags"), v->a_tags, 0u);   /* UIA Name of the field (window test DW-C) */
    if (cui_button(ui, bb_t(sh, "disc.save"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM, .disabled = !v->a_url[0] || !v->a_label[0]))
        request(RQ_SOURCE_NEW, 0, NULL, NULL);
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.save_reference"), "", (!v->a_url[0] || !v->a_label[0]) ? CUI_A11Y_DISABLED : 0u);
    cui_text(ui, bb_t(sh, "disc.nothing_scraped"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
    bb_panel_end(sh);
}

static void view_library(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    disc_view *v = V();
    int wide = sh->width >= 1300, i, n = 0;
    int *idx;
    char tags[24][64];
    int ntags = 0;
    message_line(sh);
    if (v->dup[0] && source(v->dup)) {
        if (cui_button(ui, bb_t(sh, "disc.open_existing"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) open_ref(sh, v->dup);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.open_existing"), v->dup, 0u);
    }
    /* tag set of the brand's live references */
    for (i = 0; i < v->nsrc; i++) {
        const char *p = v->src[i].tags;
        if (v->src[i].deleted) continue;
        while (*p) {
            char t[64];
            size_t k = 0;
            int j, dup = 0;
            while (*p == ' ') p++;
            while (*p && *p != ' ' && k + 1 < sizeof t) t[k++] = *p++;
            t[k] = 0;
            if (!k) continue;
            for (j = 0; j < ntags; j++) if (!strcmp(tags[j], t)) dup = 1;
            if (!dup && ntags < 24) bbf_strlcpy(tags[ntags++], t, sizeof tags[0]);
        }
    }
    idx = (int *)bbf_alloc((size_t)(v->nsrc + 1) * sizeof *idx);
    for (i = 0; idx && i < v->nsrc; i++) {
        if (v->src[i].deleted) continue;
        if (v->tag_filter[0]) {
            const char *f = strstr(v->src[i].tags, v->tag_filter);
            size_t fl = strlen(v->tag_filter);
            if (!f || (f[fl] && f[fl] != ' ')) continue;
        }
        idx[n++] = i;
    }
    cui_box_begin(ui, &(cui_box){ .id = "disc-lib-body", .width = CUI_FILL, .gap = 16, .align = CUI_ALIGN_START, .dir = wide ? CUI_ROW : CUI_COLUMN });
    cui_column(ui, .width = wide ? CUI_PX(230) : CUI_FILL, .gap = 8, .id = "disc-lib-rail") {
        char l[120], c[32];
        num(sh, v->nlive, c, sizeof c);
        join(l, sizeof l, bb_t(sh, "disc.all_refs"), " ", c);
        if (cui_button(ui, l, .variant = v->tag_filter[0] ? CUI_BUTTON_GHOST : CUI_BUTTON_SECONDARY, .size = CUI_SIZE_SM, .full_width = true,
                       .icon = CUI_ICON_BOOKMARK))
            v->tag_filter[0] = 0;
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.all_refs"), c, v->tag_filter[0] ? 0u : CUI_A11Y_SELECTED);
        {
            bb_notice nt;
            memset(&nt, 0, sizeof nt);
            nt.kind = BB_NOTICE_UNAVAILABLE;
            nt.compact = true;
            nt.title = bb_t(sh, "disc.collections_unavailable");
            bb_capability_notice(sh, "disc-collections", &nt);
        }
        if (ntags) {
            cui_text(ui, bb_t(sh, "disc.tags"), .font = sh->f_semibold, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT));
            cui_row(ui, .width = CUI_FILL, .gap = 6, .wrap = true) {
                for (i = 0; i < ntags; i++) {
                    bool on = !strcmp(v->tag_filter, tags[i]);
                    cui_push_id(ui, tags[i]);
                    if (cui_button(ui, tags[i], .variant = on ? CUI_BUTTON_SECONDARY : CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .selected = on))
                        bbf_strlcpy(v->tag_filter, on ? "" : tags[i], sizeof v->tag_filter);
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, tags[i], "", on ? CUI_A11Y_SELECTED : 0u);
                    cui_pop_id(ui);
                }
            }
        }
    }
    cui_column(ui, .width = CUI_FILL, .gap = 12, .id = "disc-lib-main") {
        if (!v->nlive) {
            if (cui_empty_state(ui, bb_t(sh, "disc.lib_empty"), .icon = CUI_ICON_BOOKMARK, .description = bb_t(sh, "disc.lib_empty_body"),
                                .action = bb_t(sh, "disc.add_reference")))
                v->add_open = true;
        } else ref_grid(sh, "disc-lib-grid", idx, n, NULL, wide ? body_width(sh, "disc-lib-body") - 230.0f - 340.0f - 32.0f : body_width(sh, "disc-lib-body"));
    }
    if (wide || v->add_open) {
        cui_column(ui, .width = wide ? CUI_PX(340) : CUI_FILL, .gap = 12, .id = "disc-lib-side") {
            add_form(sh);
            bb_region_unavailable(sh, "disc-formats", bb_t(sh, "disc.format_library"), "layout-dashboard",
                                  &(bb_notice){ .kind = BB_NOTICE_UNAVAILABLE, .title = bb_t(sh, "disc.format_unavailable"),
                                                .body = bb_t(sh, "disc.format_unavailable_body"), .compact = true }, 0.0f);
        }
    }
    cui_box_end(ui);
    bbf_free(idx);
}

/* ------------------------------------------------------------------ DISC-03 */
static void view_reference(bb_shell *sh, const char *id) {
    cui_ctx *ui = sh->ui;
    disc_view *v = V();
    const bb_rs_source *x = source(id);
    int wide = sh->width >= 1300, i, n;
    char l[BB_RS_URL_BUF + 200], a[120];
    bb_crumb cr[2];
    if (!x) {
        bb_panel_begin_id(sh, "disc-ref-missing", bb_t(sh, "disc.ref_missing"), "circle-alert");
        bb_status_line(sh, "circle-alert", BB_ROLE_TEXT_MUTED, bb_t(sh, "disc.ref_missing_body"));
        if (cui_button(ui, bb_t(sh, "disc.back_library"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
            bbf_error e;
            bb_router_navigate_id(&sh->st->router, "DISC-02", NULL, 0, &e);
        }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.back_library"), "", 0u);
        bb_panel_end(sh);
        return;
    }
    cr[0].label = bb_t(sh, "screen.DISC-02"); cr[0].route = "DISC-02"; cr[0].param = NULL;
    cr[1].label = x->deleted ? bb_t(sh, "disc.removed_ref") : x->label; cr[1].route = NULL; cr[1].param = NULL;
    bb_shell_context(sh, cr, 2);
    if (strcmp(v->r_for, x->id) || v->r_rev != x->rev) {
        bbf_strlcpy(v->r_for, x->id, sizeof v->r_for);
        v->r_rev = x->rev;
        bbf_strlcpy(v->r_note, x->note ? x->note : "", sizeof v->r_note);
        v->del_confirm = false;
    }
    message_line(sh);
    if (x->deleted) bb_status_line(sh, "circle-alert", BB_ROLE_WARNING, bb_t(sh, "disc.ref_deleted_body"));
    cui_box_begin(ui, &(cui_box){ .id = "disc-ref-body", .width = CUI_FILL, .gap = 16, .align = CUI_ALIGN_START, .dir = wide ? CUI_ROW : CUI_COLUMN });
    /* provenance */
    cui_column(ui, .width = wide ? CUI_PX(360) : CUI_FILL, .gap = 12, .id = "disc-ref-left") {
        bb_panel_begin_id(sh, "disc-provenance", bb_t(sh, "disc.provenance"), "info");
        cui_text(ui, x->deleted ? bb_t(sh, "disc.removed_ref") : x->label, .font = sh->f_semibold, .size = 15, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
        {
            char au[BB_RS_SHORT_BUF + 32];
            ltr(x->author, au, sizeof au);
            bb_inspector_fact(sh, bb_t(sh, "disc.author"), au);
        }
        bb_inspector_fact(sh, bb_t(sh, "disc.source_basis"), bb_t(sh, "disc.basis_user"));
        bb_inspector_fact(sh, bb_t(sh, "disc.media_type"), bb_t(sh, media_key(x->media)));
        when(sh, x->created_at, a, sizeof a);
        bb_inspector_fact(sh, bb_t(sh, "disc.saved_on"), a);
        date_disp(sh, x->observed_on, a, sizeof a);
        bb_inspector_fact(sh, bb_t(sh, "disc.observed_on"), a);
        bb_inspector_fact(sh, bb_t(sh, "disc.license"), bb_t(sh, "disc.license_ref_only"));
        if (x->tags[0]) bb_inspector_fact(sh, bb_t(sh, "disc.tags"), x->tags);
        cui_row(ui, .width = CUI_FILL, .gap = 8, .align = CUI_ALIGN_CENTER) {   /* a link never wraps: one LTR line, ellipsis */
            cui_text(ui, bb_t(sh, "disc.link"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_PX(110));
            cui_text(ui, x->url[0] ? x->url : "\xE2\x80\x94", .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .nowrap = true, .width = CUI_FILL,
                     .direction = CUI_DIRECTION_LTR);
        }
        scope_line(sh, l, sizeof l);
        bb_status_line(sh, "lock", BB_ROLE_TEXT_MUTED, l);
        if (bb_details_begin(sh, "disc-ref-details", &v->details_open)) {
            bb_details_row(sh, bb_t(sh, "disc.link"), x->url);
            bb_details_row(sh, bb_t(sh, "disc.identity"), x->key);
            bb_details_row(sh, bb_t(sh, "disc.record_id"), x->id);
            bb_details_end(sh);
        }
        bb_panel_end(sh);
        /* availability and verification: the user's own statements, never a check Blueberry ran */
        bb_panel_begin_id(sh, "disc-availability", bb_t(sh, "disc.availability"), "link");
        cui_row(ui, .gap = 6, .wrap = true) {
            cui_badge(ui, bb_t(sh, avail_key(x->avail)), .tone = x->avail == BB_RS_AVAIL_UNREACHABLE ? CUI_TONE_WARNING : x->avail == BB_RS_AVAIL_REACHABLE ? CUI_TONE_SUCCESS : CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM);
            cui_badge(ui, bb_t(sh, x->verified ? "disc.verified" : "disc.unverified"), .tone = x->verified ? CUI_TONE_SUCCESS : CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM);
        }
        if (x->checked_on[0]) { date_disp(sh, x->checked_on, a, sizeof a); join(l, sizeof l, bb_t(sh, "disc.checked_on"), " ", a); cui_text(ui, l, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED)); }
        cui_text(ui, bb_t(sh, "disc.availability_why"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
        if (!x->deleted) {
            cui_row(ui, .gap = 6, .wrap = true, .width = CUI_FILL) {
                if (cui_button(ui, bb_t(sh, "disc.mark_reachable"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .selected = x->avail == BB_RS_AVAIL_REACHABLE))
                    request(RQ_SOURCE_AVAIL, BB_RS_AVAIL_REACHABLE, x->id, NULL);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.mark_reachable"), x->id, 0u);
                if (cui_button(ui, bb_t(sh, "disc.mark_unreachable"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .selected = x->avail == BB_RS_AVAIL_UNREACHABLE))
                    request(RQ_SOURCE_AVAIL, BB_RS_AVAIL_UNREACHABLE, x->id, NULL);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.mark_unreachable"), x->id, 0u);
                if (cui_button(ui, bb_t(sh, x->verified ? "disc.mark_unverified" : "disc.mark_verified"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM))
                    request(RQ_SOURCE_VERIFY, x->verified ? 0 : 1, x->id, NULL);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, x->verified ? "disc.mark_unverified" : "disc.mark_verified"), x->id, 0u);
            }
        }
        bb_panel_end(sh);
    }
    /* metrics, analysis, findings */
    cui_column(ui, .width = CUI_FILL, .gap = 12, .id = "disc-ref-mid") {
        bb_panel_begin_id(sh, "disc-metrics", bb_t(sh, "disc.observed_metrics"), "layout-dashboard");
        cui_row(ui, .width = CUI_FILL, .gap = 18, .wrap = true) {
            for (i = 0; i < BB_RS_METRIC_COUNT; i++) {
                cui_column(ui, .gap = 2, .min_width = 90) {
                    cui_text(ui, bb_t(sh, metric_key(i)), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY));
                    if (x->metric[i] >= 0) { num(sh, x->metric[i], a, sizeof a); cui_text(ui, a, .font = sh->f_semibold, .size = 24, .color = bb_c(sh, BB_ROLE_TEXT)); }
                    else {
                        cui_text(ui, "\xE2\x80\x94", .font = sh->f_semibold, .size = 24, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
                        cui_text(ui, bb_t(sh, "disc.not_provided"), .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
                    }
                }
            }
        }
        cui_text(ui, bb_t(sh, any_metric(x) ? "disc.metrics_user_basis" : "disc.metrics_not_provided"), .size = 12,
                 .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
        bb_capability_notice(sh, "disc-outlier", &(bb_notice){ .kind = BB_NOTICE_UNAVAILABLE, .compact = true, .title = bb_t(sh, "disc.outlier_unavailable") });
        bb_panel_end(sh);
        bb_region_unavailable(sh, "disc-analysis", bb_t(sh, "disc.pattern_analysis"), "sparkles",
                              &(bb_notice){ .kind = BB_NOTICE_UNAVAILABLE, .title = bb_t(sh, "disc.analysis_unavailable"),
                                            .body = bb_t(sh, "disc.analysis_unavailable_body") }, 0.0f);
        bb_panel_begin_id(sh, "disc-ref-findings", bb_t(sh, "disc.cited_by"), "list-checks");
        for (i = 0, n = 0; i < v->nfd; i++) {
            int j;
            for (j = 0; j < v->fd[i].nsrc; j++) if (!strcmp(v->fd[i].src[j], x->id)) break;
            if (j >= v->fd[i].nsrc) continue;
            n++;
            cui_push_id(ui, v->fd[i].id);
            cui_row(ui, .gap = 6, .width = CUI_FILL, .align = CUI_ALIGN_START) {
                const bb_rs_session *s = session(v->fd[i].session_id);
                cui_badge(ui, bb_t(sh, intent_key(v->fd[i].intent)), .tone = CUI_TONE_ACCENT, .size = CUI_SIZE_SM);
                join(l, sizeof l, v->fd[i].text, " \xC2\xB7 ", s ? s->title : "");
                cui_text(ui, l, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT), .width = CUI_FILL);
            }
            cui_pop_id(ui);
        }
        if (!n) cui_text(ui, bb_t(sh, "disc.not_cited"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
        bb_panel_end(sh);
    }
    /* use: session, note, delete */
    cui_column(ui, .width = wide ? CUI_PX(330) : CUI_FILL, .gap = 12, .id = "disc-ref-right") {
        bb_panel_begin_id(sh, "disc-ref-use", bb_t(sh, "disc.use_in_research"), "notebook-pen");
        if (!x->deleted) {
            const char *sess[1 + 256];
            int k = 0;
            sess[0] = bb_t(sh, "disc.pick_session_opt");
            for (i = 0; i < v->nss && k < 256; i++) sess[1 + k++] = v->ss[i].title;
            cui_select(ui, "disc-r-session", sess, 1 + k, &v->r_session, .label = bb_t(sh, "disc.to_session"), .width = CUI_FILL);
            if (cui_button(ui, bb_t(sh, "disc.add_to_session"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .disabled = v->r_session <= 0)) {
                if (v->r_session > 0 && v->r_session <= v->nss) {
                    bbf_strlcpy(v->sel, v->ss[v->r_session - 1].id, sizeof v->sel);
                    request(RQ_SESSION_SRC_ADD, 0, x->id, v->sel);
                }
            }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.add_to_session"), "", v->r_session <= 0 ? CUI_A11Y_DISABLED : 0u);
            cui_textarea(ui, "disc-r-note", v->r_note, sizeof v->r_note, .label = bb_t(sh, "disc.your_note"), .width = CUI_FILL, .height = 90);
            bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "disc.your_note"), v->r_note, 0u);   /* UIA Name of the field (window test DW-C) */
            if (cui_button(ui, bb_t(sh, "disc.save_note"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM, .disabled = !strcmp(v->r_note, x->note ? x->note : "")))
                request(RQ_SOURCE_NOTE, 0, x->id, NULL);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.save_note"), "", 0u);
            num(sh, citations_of(x->id), a, sizeof a);
            if (!v->del_confirm) {
                if (cui_button(ui, bb_t(sh, "disc.delete_ref"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon = CUI_ICON_TRASH_2)) v->del_confirm = true;
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.delete_ref"), "", 0u);
            } else {
                join(l, sizeof l, bb_t(sh, "disc.delete_confirm"), " ", a);
                bb_status_line(sh, "triangle-alert", BB_ROLE_WARNING, l);
                cui_row(ui, .gap = 8) {
                    if (cui_button(ui, bb_t(sh, "disc.delete"), .variant = CUI_BUTTON_DANGER, .size = CUI_SIZE_SM)) request(RQ_SOURCE_DEL, 0, x->id, NULL);
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "disc.delete"), x->id, 0u);
                    if (cui_button(ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) v->del_confirm = false;
                    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "common.cancel"), "", 0u);
                }
            }
        } else cui_text(ui, bb_t(sh, "disc.ref_deleted_body"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
        bb_panel_end(sh);
    }
    cui_box_end(ui);
}

/* ------------------------------------------------------------------ entry */
void bb_view_discovery(bb_shell *sh, int screen) {
    cui_ctx *ui = sh->ui;
    const bb_content_service *s = bb_content_svc();
    disc_view *v = V();
    if (!s->available) {
        bb_panel_begin_id(sh, "disc-unavailable", bb_t(sh, "cnt.unavailable_title"), "database");
        bb_status_line(sh, "circle-alert", BB_ROLE_TEXT_MUTED, bb_t(sh, s->reason_key ? s->reason_key : "cnt.no_workspace"));
        if (cui_button(ui, bb_t(sh, "cnt.choose_workspace"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
            bbf_error e;
            bb_router_navigate_id(&sh->st->router, "AUTH-03", NULL, 0, &e);
        }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "cnt.choose_workspace"), "", 0u);
        bb_panel_end(sh);
        if (screen == bb_router_find_id("DISC-01")) g01_banner(sh);   /* the provider gate is true with or without a workspace */
        return;
    }
    if (!ensure(sh, s)) {
        bb_thinking(sh, bb_t(sh, "disc.loading"));
        bb_skeleton_card(sh, 6, 0);
        return;
    }
    if (s->fixture) cui_badge(ui, s->fixture, .tone = CUI_TONE_WARNING, .icon = CUI_ICON_INFO);
    if (v->rc != BBF_OK) {
        bb_panel_begin_id(sh, "disc-error", bb_t(sh, "disc.list_failed"), "circle-x");
        bb_status_line(sh, "circle-x", BB_ROLE_ERROR, v->err);
        if (cui_button(ui, bb_t(sh, "common.retry"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) load(sh, s);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "common.retry"), "", 0u);
        bb_panel_end(sh);
        return;
    }
    if (screen == bb_router_find_id("DISC-01")) view_research(sh);
    else if (screen == bb_router_find_id("DISC-02")) view_library(sh);
    else {
        const bb_location *loc = bb_router_current(&sh->st->router);
        char id[37];
        bbf_strlcpy(id, loc->nparams > 0 ? loc->val[0] : "", sizeof id);
        view_reference(sh, id);
    }
    run_request(sh);   /* lifetime boundary: no row pointer of this frame is used after this point */
}

/* ------------------------------------------------------------------ tests */
void bb_disc_t_reset(void) { disc_view *v = V(); drop(v); ho_clear(v); g_v.initd = 0; V(); }
int bb_disc_t_counts(int *ns, int *nr, int *nf) {
    disc_view *v = V();
    if (ns) *ns = v->loaded ? v->nss : -1;
    if (nr) *nr = v->loaded ? v->nlive : -1;
    if (nf) *nf = v->loaded ? v->nfd : -1;
    return v->loaded ? 0 : -1;
}
int bb_disc_t_select_session(const char *id) {
    disc_view *v = V();
    if (!session(id)) return -1;
    bbf_strlcpy(v->sel, id, sizeof v->sel);
    v->e_for[0] = 0;
    ho_clear(v);
    return 0;
}
const char *bb_disc_t_selected_session(void) { return V()->sel; }
int bb_disc_t_create_session(bb_shell *sh, const char *t, const char *topic, char out_id[37]) { return act_session_new(sh, t, topic, out_id); }
int bb_disc_t_save_session(bb_shell *sh, const char *t, const char *topic, const char *cid, int archived) { return act_session_save(sh, t, topic, cid, archived); }
int bb_disc_t_session_source(bb_shell *sh, const char *src, int add) { return act_session_source(sh, src, add); }
int bb_disc_t_add_source(bb_shell *sh, const bb_rs_source_in *in, const char *sid, char out_id[37]) { return act_source_new(sh, in, sid, out_id); }
const char *bb_disc_t_duplicate_of(void) { return V()->dup; }
int bb_disc_t_edit_source(bb_shell *sh, const char *id, int avail, int verified, const char *note) { return act_source_edit(sh, id, avail, verified, note); }
int bb_disc_t_delete_source(bb_shell *sh, const char *id) { return act_source_delete(sh, id); }
int bb_disc_t_add_finding(bb_shell *sh, const char *topic, int intent, const char *text, int ready, const char *src, char out_id[37]) {
    return act_finding_new(sh, topic, intent, text, ready, src, out_id);
}
int bb_disc_t_finding_ready(bb_shell *sh, const char *id, int ready) { return act_finding_ready(sh, id, ready, 0); }
int bb_disc_t_prepare_handoff(bb_shell *sh, bb_rs_handoff_report *rep) {
    int rc = act_handoff_prepare(sh);
    if (rep) *rep = V()->ho_rep;
    return rc;
}
int bb_disc_t_apply_handoff(bb_shell *sh) { return act_handoff_apply(sh); }
void bb_disc_t_query(const char *q) { bbf_strlcpy(V()->query, q ? q : "", sizeof V()->query); }
int bb_disc_t_results(void) { return count_results(); }
const char *bb_disc_t_message(void) { return V()->msg; }
int bb_disc_t_loading(void) { return (int)V()->loads_shown; }
unsigned bb_disc_t_requests_run(void) { return V()->reqs_run; }
void bb_disc_t_open_add(int open) { V()->add_open = open != 0; }
