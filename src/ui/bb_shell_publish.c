/* PH07-PUB-I01 local Publishing workspace (SOC-02 `publish`) and Post Composer (SOC-03 `publish/:id`).
 * Owner: Phase 07 publishing slice (B-UI conventions, BB-UX02 shared kit). Model: bb_publish.h.
 *
 *  - SOC-03 opens on the EXACT canonical content identity (`publish/<content uuid>`). The opener's displayed revision
 *    (bb_publish_request) is compared with the head; a difference is stated, never hidden. Every entry re-reads storage.
 *  - Media are the content's `asset` entities; selecting one re-hashes its local file through the registry record with
 *    the same id. Missing / changed / unregistered files are stated and block the manual fallback.
 *  - Caption + hashtags are edited in place and validated in code points (2,200 published characters, 30 hashtags);
 *    nothing is cut. The Instagram format preview is approximate and says so.
 *  - Save draft writes ONE `document` revision bound to the exact base (rev + sha256). A stale base, a draft created
 *    elsewhere meanwhile, the stage policy (approved content returns to review; scheduled / published refused) and the
 *    authority policy (storage) refuse with a plain reason; the edit is kept and nothing is retried or overwritten.
 *    Approved content asks before a save that returns it to review.
 *  - Unsaved edits of a saved draft are autosaved in storage and offered for recovery after a restart.
 *  - Readiness is computed from what storage and the file system answered; account, upload, schedule, first comment and
 *    Stories rows are BLOCKED with their gate. The manual fallback copies the exact text and opens the verified file's
 *    folder; it never records a publication.
 *  - Drafts are written only in never-linked local workspaces (PUB-CR-01 proposal); linked workspaces are read-only
 *    here with that reason. */
#include "bb_shell_priv.h"
#include "bb_ui_kit.h"
#include "bb_publish.h"
#include "bb_services.h"
#if defined(BB_UI_WIN32)
#include <cui/cui_app.h>
#endif
#include <stdio.h>
#include <string.h>

#define BB_PUB_UNRES_MAX 8   /* INT02: unresolved legacy exports listed per content (more are counted; resolve, then reload) */
#define PUB_AUTOSAVE_S 1.5   /* seconds of quiet after a change before the unsaved edit is autosaved */

typedef struct pub_view {
    uint64_t gen;
    char ws[37], brand[37];
    /* ---- SOC-03 composer */
    char id[37];
    int loaded, frame, rc;
    char err[400];
    bb_cnt_row item;
    long long want_rev;
    char want_id[37];
    bb_pub_asset assets[BB_PUB_ASSETS_MAX];
    int nassets, assets_total, assets_rc;
    bb_pub_draft draft;
    int draft_rc;
    bb_pub_draft_ref *dups;          /* QA-M1: the live drafts when there is more than one (INT01: all of them, owned) */
    int ndups;
    int rec_rc, rec_examined;        /* INT01 C: last bounded recovery scan of this workspace/brand */
    bb_pub_unresolved unres[BB_PUB_UNRES_MAX];   /* INT02: attached exports whose ownership waits for the user's choice */
    int nunres, unres_total, unres_rc;
    bb_hist_row hist[BB_HIST_MAX];
    int nhist, hist_total, hist_rc;
    /* editor: ed is what the user sees; base_f the draft head it started from (edit_rev 0: no draft yet) */
    bb_pub_fields ed, base_f;
    char edit_id[37], edit_sha[65];
    long long edit_rev;
    int stale;                       /* the draft head moved away from the edit's base */
    int save_rc;
    char msg[400];
    unsigned saves, refusals, copies, opens, attaches, autosaves, recovered;
    int confirm_approved;            /* a save of approved content waits for the user's confirmation */
    /* autosave */
    bb_pub_autosave_rec as;
    int as_rc, as_offer;             /* as_offer: a recovered autosave is offered (restore / discard) */
    bb_pub_fields as_last;           /* what was last autosaved */
    double changed_at;
    int as_pending;
    /* preview */
    cui_texture tex;
    char tex_for[37];
    int tex_failed;
    char tags_buf[BB_PUB_TAGS_BUF];  /* cui_tag_input buffer (comma separated) mirrored into ed.tags */
    /* ---- SOC-02 list */
    int l_loaded, l_frame, l_rc;
    struct pub_row { char content_id[37], title[256], draft_id[37], updated_at[32]; long long rev; int format, nmedia, unfit; char excerpt[200]; } *rows;
    int nrows;
} pub_view;

static pub_view g_pv;
static int g_pv_init;
static bb_shell *g_sh;
static pub_view *PV(void) {
    if (!g_pv_init) { memset(&g_pv, 0, sizeof g_pv); g_pv_init = 1; }
    return &g_pv;
}

static void drop_texture(pub_view *v) {
    if (v->tex && g_sh && g_sh->ui) cui_image_destroy(g_sh->ui, v->tex);
    v->tex = 0;
    v->tex_for[0] = 0;
    v->tex_failed = 0;
}

static void scope_check(const bb_content_service *s) {
    pub_view *v = PV();
    uint64_t g = bb_services_generation();
    if (v->gen == g && !strcmp(v->ws, s->workspace_id) && !strcmp(v->brand, s->brand_id)) return;
    bb_pub_draft_free(&v->draft);
    bb_pub_autosave_free(&v->as);
    drop_texture(v);
    bbf_free(v->rows);
    v->rows = NULL;
    v->nrows = 0;
    v->loaded = v->l_loaded = 0;
    v->id[0] = 0;
    v->msg[0] = 0;
    v->confirm_approved = 0;
    v->gen = g;
    bbf_strlcpy(v->ws, s->workspace_id, sizeof v->ws);
    bbf_strlcpy(v->brand, s->brand_id, sizeof v->brand);
    /* PH07-PUB-INT01 C: bounded recovery disposition of pre-I02 registry rows, once per opened workspace/brand (stat only,
     * at most BB_PUB_RECOVERY_BATCH rows, never deletes a row or a file). Only in a local workspace (the write gate). */
    if (s->available && bb_pub_write_block(s) == NULL) {
        bbf_error e;
        memset(&e, 0, sizeof e);
        v->rec_rc = bb_pub_recovery_scan(s, BB_PUB_RECOVERY_BATCH, &v->rec_examined, &e);
    }
}

/* plain-language status for the user; the status name and storage message go to the log */
static const char *err_key(int code, const char *message) {
    if (code == BBF_E_FORBIDDEN && message && strstr(message, "permission_unknown")) return "pub.err.authority_unknown";
    if (code == BBF_E_STATE && message && strstr(message, "publication_active")) return "pub.err.publication_active";
    if (code == BBF_E_STATE && message && strstr(message, "published_content_protected")) return "pub.err.published";
    /* PH07-PUB-I02: the storage publication boundary (bb_stg_policy.h) in plain words */
    if (message && strstr(message, "publication_local_only")) return "pub.ro.linked";
    if (message && strstr(message, "publication_local_dependency")) return "pub.err.local_dependency";
    if (message && strstr(message, "publication_draft_exists")) return "pub.created_elsewhere";
    if (message && strstr(message, "publication_content_deleted")) return "pub.ro.deleted";
    if (message && (strstr(message, "publication_content_missing") || strstr(message, "publication_content_scope"))) return "pub.err.not_found";
    if (message && strstr(message, "publication_asset_binding")) return "pub.err.binding";
    /* PH07-PUB-INT02 legacy ownership */
    if (message && (strstr(message, "publication_asset_possibly_sent") || strstr(message, "publication_asset_resolved"))) return "pub.unres.refused";
    switch (code) {
    case BBF_E_CONFLICT: return "pub.err.stale";
    case BBF_E_STATE: return "pub.err.state";
    case BBF_E_FORMAT: case BBF_E_ARG: return "pub.err.invalid";
    case BBF_E_FORBIDDEN: return "pub.err.forbidden";
    case BBF_E_NOT_FOUND: return "pub.err.not_found";
    case BBF_E_DISK_FULL: return "pub.err.disk_full";
    case BBF_E_UNAVAILABLE: case BBF_E_NOT_IMPLEMENTED: return "pub.err.unavailable";
    default: return "pub.err.storage";
    }
}
static void say(bb_shell *sh, const char *lead_key, const bbf_error *e, char *out, size_t cap) {
    if (e && e->code) {
        bbf_log(BBF_LOG_WARN, "ui", "publishing: %s: %s %s", lead_key, bbf_status_name(e->code), e->message);
        snprintf(out, cap, "%s %s", bb_t(sh, lead_key), bb_t(sh, err_key(e->code, e->message)));
    } else snprintf(out, cap, "%s", bb_t(sh, lead_key));
}
/* "{1}" / "{2}" placeholders with localized digits */
static void fill(bb_shell *sh, const char *tmpl, long long n1, long long n2, char *out, size_t cap) {
    size_t o = 0;
    const char *p = tmpl ? tmpl : "";
    while (*p && o + 1 < cap) {
        if (p[0] == '{' && (p[1] == '1' || p[1] == '2') && p[2] == '}') {
            char num[48];
            bb_fmt_number(sh->st->locale, sh->st->digits, p[1] == '1' ? n1 : n2, num, sizeof num);
            o += (size_t)snprintf(out + o, cap - o, "%s", num);
            if (o >= cap) { o = cap - 1; break; }
            p += 3;
        } else out[o++] = *p++;
    }
    out[o] = 0;
}

/* ============================================================== loading */
static bb_pub_asset *asset_by_id(pub_view *v, const char *id) {
    int i;
    for (i = 0; i < v->nassets; i++) if (!strcmp(v->assets[i].id, id)) return &v->assets[i];
    return NULL;
}

static void verify_selected(const bb_content_service *s, pub_view *v) {
    int i;
    for (i = 0; i < v->ed.nmedia; i++) {
        bb_pub_asset *a = asset_by_id(v, v->ed.media[i].asset_id);
        bbf_error e;
        memset(&e, 0, sizeof e);
        if (a) bb_pub_asset_verify(s, a, 1, &e);
    }
}

static void tags_to_buf(pub_view *v) { bbf_strlcpy(v->tags_buf, v->ed.tags, sizeof v->tags_buf); }

static void load(bb_shell *sh, const bb_content_service *s, const char *id, int keep_edit) {
    pub_view *v = PV();
    bbf_error e;
    char *j;
    int same = v->loaded && !strcmp(v->id, id);
    memset(&e, 0, sizeof e);
    bb_pub_draft_free(&v->draft);
    bb_pub_autosave_free(&v->as);
    memset(&v->item, 0, sizeof v->item);
    v->err[0] = 0;
    v->nassets = v->assets_total = v->nhist = v->hist_total = 0;
    v->assets_rc = v->draft_rc = v->hist_rc = v->as_rc = BBF_OK;
    bbf_strlcpy(v->id, id, sizeof v->id);
    v->loaded = 1;
    if (!same) { drop_texture(v); keep_edit = 0; v->confirm_approved = 0; }
    if (!(j = bb_content_get_json(s, id, &e))) {
        v->rc = e.code ? e.code : BBF_E_IO;
        say(sh, "pub.get_failed", &e, v->err, sizeof v->err);
        return;
    }
    v->rc = bb_cnt_parse(j, &v->item) == 0 ? BBF_OK : BBF_E_FORMAT;
    bbf_free(j);
    if (v->rc) { say(sh, "pub.get_failed", NULL, v->err, sizeof v->err); return; }
    /* assets of this content */
    memset(&e, 0, sizeof e);
    if (!(j = bb_pub_asset_list_json(s, &e))) v->assets_rc = e.code ? e.code : BBF_E_IO;
    else {
        int n = bb_pub_assets_of(j, id, v->assets, BB_PUB_ASSETS_MAX, &v->assets_total);
        bbf_free(j);
        v->assets_rc = n < 0 ? BBF_E_FORMAT : BBF_OK;
        v->nassets = n < 0 ? 0 : n;
    }
    /* INT02: exports a draft uses whose ownership storage cannot establish (listed for the user's explicit choice) */
    memset(&e, 0, sizeof e);
    v->unres_total = bb_pub_unresolved_of(s, id, v->unres, BB_PUB_UNRES_MAX, &e);
    v->unres_rc = v->unres_total < 0 ? (e.code ? e.code : BBF_E_IO) : BBF_OK;
    v->nunres = v->unres_total < 0 ? 0 : v->unres_total < BB_PUB_UNRES_MAX ? v->unres_total : BB_PUB_UNRES_MAX;
    if (v->unres_total < 0) v->unres_total = 0;
    /* the draft */
    memset(&e, 0, sizeof e);
    if (!(j = bb_pub_doc_list_json(s, &e))) v->draft_rc = e.code ? e.code : BBF_E_IO;
    else {
        v->draft_rc = bb_pub_draft_find(j, id, &v->draft) == 0 ? BBF_OK : BBF_E_FORMAT;
        v->ndups = 0;
        bbf_free(v->dups);
        v->dups = NULL;
        if (v->draft.live_count > 1) {   /* QA-M1: listed for the user's choice, never resolved silently; INT01: never truncated */
            int n = bb_pub_drafts_of(j, id, NULL, 0);
            if (n > 0 && (v->dups = (bb_pub_draft_ref *)bbf_alloc(sizeof *v->dups * (size_t)n)) != NULL)
                v->ndups = bb_pub_drafts_of(j, id, v->dups, n) == n ? n : 0;
        }
        bbf_free(j);
    }
    if (v->draft.present) {
        memset(&e, 0, sizeof e);
        if (!(j = bb_content_history_json(s, "document", v->draft.id, &e))) v->hist_rc = e.code ? e.code : BBF_E_IO;
        else {
            int n = bb_hist_rows_total(j, v->hist, BB_HIST_MAX, &v->hist_total);
            bbf_free(j);
            v->hist_rc = n < 0 ? BBF_E_FORMAT : BBF_OK;
            v->nhist = n < 0 ? 0 : n;
        }
        memset(&e, 0, sizeof e);
        v->as_rc = bb_pub_autosave_find(s, v->draft.id, &v->as, &e);
    }
    /* the editor: a kept edit stays bound to its own base; otherwise it starts from the head */
    if (keep_edit && !bb_pub_fields_equal(&v->ed, &v->base_f)) {
        v->stale = v->edit_rev > 0 ? (!v->draft.present || v->draft.rev != v->edit_rev || strcmp(v->draft.sha256, v->edit_sha))
                                   : v->draft.present;
    } else {
        if (v->draft.present) {
            v->ed = v->draft.f;
            bbf_strlcpy(v->edit_id, v->draft.id, sizeof v->edit_id);
            bbf_strlcpy(v->edit_sha, v->draft.sha256, sizeof v->edit_sha);
            v->edit_rev = v->draft.rev;
        } else {
            memset(&v->ed, 0, sizeof v->ed);
            v->ed.format = bb_pub_format_for_content(v->item.format);
            v->edit_id[0] = v->edit_sha[0] = 0;
            v->edit_rev = 0;
        }
        v->base_f = v->ed;
        v->as_last = v->ed;
        v->stale = 0;
        v->as_pending = 0;
        tags_to_buf(v);
        /* a recovered autosave (e.g. after a restart) is offered, never applied silently */
        v->as_offer = v->as.present && v->as.data_json != NULL;
    }
    verify_selected(s, v);
}

static int dirty(pub_view *v) { return !bb_pub_fields_equal(&v->ed, &v->base_f); }
static int locked(pub_view *v, const bb_content_service *s) {
    return bb_pub_write_block(s) != NULL || v->item.deleted || v->draft.live_count > 1 || v->draft.unfit || v->draft_rc != BBF_OK;
}
static const char *lock_reason(pub_view *v, const bb_content_service *s) {
    const char *b = bb_pub_write_block(s);
    if (b) return b;
    if (v->item.deleted) return "pub.ro.deleted";
    if (v->draft.live_count > 1) return "pub.ro.multiple";
    if (v->draft.unfit) return "pub.ro.unfit";
    if (v->draft_rc != BBF_OK) return "pub.ro.read_failed";
    return NULL;
}

/* ============================================================== actions */
static void refuse(bb_shell *sh, int rc, const char *key) {
    pub_view *v = PV();
    v->save_rc = rc;
    v->refusals++;
    snprintf(v->msg, sizeof v->msg, "%s", bb_t(sh, key));
}

static int save_draft(bb_shell *sh, const bb_content_service *s, int confirmed) {
    pub_view *v = PV();
    bbf_error e;
    char *data, nid[37], nsha[65];
    long long nrev;
    int why = BB_PUB_V_OK, rc;
    const char *lk = lock_reason(v, s);
    memset(&e, 0, sizeof e);
    v->msg[0] = 0;
    if (lk) {   /* authority / link / state gate: nothing is written */
        bbf_log(BBF_LOG_INFO, "ui", "publishing: save refused before storage: %s", lk);
        refuse(sh, BBF_E_FORBIDDEN, lk);
        return v->save_rc;
    }
    if (!strcmp(v->item.stage, "approved") && !confirmed) {   /* OD-CD-04: say it before the save returns it to review */
        v->confirm_approved = 1;
        return BBF_E_BUSY;
    }
    v->confirm_approved = 0;
    data = bb_pub_draft_build(v->edit_rev > 0 ? v->draft.data_json : NULL, v->id, &v->ed, &why, &e);
    if (!data) {
        char k[48];
        snprintf(k, sizeof k, "pub.v.%d", why);
        v->save_rc = e.code ? e.code : BBF_E_ARG;
        snprintf(v->msg, sizeof v->msg, "%s", bb_t(sh, k));
        return v->save_rc;
    }
    if (v->edit_rev > 0 && (!v->draft.present || v->draft.rev != v->edit_rev || strcmp(v->draft.sha256, v->edit_sha))) {
        /* the head the edit started from is no longer the one shown: storage would refuse it (exact base) */
        v->stale = 1;
    }
    if (v->edit_rev == 0) {
        /* a first draft is created only while the content STILL has none (re-read immediately before the create) */
        bb_pub_draft fresh;
        char *j;
        int found = 0;
        memset(&e, 0, sizeof e);
        if (!(j = bb_pub_doc_list_json(s, &e))) {
            bbf_free(data);
            v->save_rc = e.code ? e.code : BBF_E_IO;
            say(sh, "pub.save_failed", &e, v->msg, sizeof v->msg);
            return v->save_rc;
        }
        if (bb_pub_draft_find(j, v->id, &fresh) == 0) found = fresh.live_count;
        bb_pub_draft_free(&fresh);
        bbf_free(j);
        if (found > 0) {
            bbf_free(data);
            v->stale = 1;
            refuse(sh, BBF_E_CONFLICT, "pub.created_elsewhere");
            return v->save_rc;
        }
    }
    memset(&e, 0, sizeof e);
    rc = bb_pub_draft_save(s, v->edit_id, v->edit_rev, v->edit_sha, data, nid, &nrev, nsha, &e);
    bbf_free(data);
    v->save_rc = rc;
    if (rc == BBF_OK) {
        bbf_error e2;
        memset(&e2, 0, sizeof e2);
        if (v->edit_rev > 0) bb_pub_autosave_discard(s, nid, &e2);   /* the saved revision supersedes the autosave */
        v->saves++;
        v->l_loaded = 0;
        load(sh, s, v->id, 0);
        fill(sh, bb_t(sh, "pub.saved"), nrev, 0, v->msg, sizeof v->msg);
        v->save_rc = BBF_OK;
    } else if (rc == BBF_E_CONFLICT) {
        v->stale = 1;
        v->refusals++;
        say(sh, "pub.save_refused", &e, v->msg, sizeof v->msg);
    } else {
        v->refusals++;
        say(sh, "pub.save_refused", &e, v->msg, sizeof v->msg);
    }
    return rc;
}

/* QA-M1: the user keeps one of several live drafts; the others are deleted at their exact revisions, in one transaction */
static int keep_draft(bb_shell *sh, const bb_content_service *s, int idx) {
    pub_view *v = PV();
    bbf_error e;
    int rc;
    memset(&e, 0, sizeof e);
    if (idx < 0 || idx >= v->ndups || v->ndups < 2 || v->draft.live_count != v->ndups) { refuse(sh, BBF_E_ARG, "pub.dup.too_many"); return v->save_rc; }
    rc = bb_pub_draft_resolve(s, v->id, v->dups[idx].id, v->dups, v->ndups, &e);
    if (rc != BBF_OK) {
        if (rc == BBF_E_CONFLICT) refuse(sh, rc, "pub.dup.refused");
        else { v->save_rc = rc; v->refusals++; say(sh, "pub.save_refused", &e, v->msg, sizeof v->msg); }
        load(sh, s, v->id, 0);
        return rc;
    }
    v->l_loaded = 0;
    load(sh, s, v->id, 0);
    snprintf(v->msg, sizeof v->msg, "%s", bb_t(sh, "pub.dup.resolved"));
    v->save_rc = BBF_OK;
    return BBF_OK;
}

/* PH07-PUB-INT02: the user's explicit choice for an export whose ownership storage cannot establish (nothing deleted) */
static int resolve_export(bb_shell *sh, const bb_content_service *s, int idx, int choice) {
    pub_view *v = PV();
    bbf_error e;
    int rc;
    memset(&e, 0, sizeof e);
    if (idx < 0 || idx >= v->nunres) return BBF_E_ARG;
    rc = bb_pub_asset_resolve(s, v->unres[idx].asset_id, choice, &e);
    if (rc != BBF_OK) {
        v->save_rc = rc;
        v->refusals++;
        say(sh, "pub.unres.refused", &e, v->msg, sizeof v->msg);
    } else {
        snprintf(v->msg, sizeof v->msg, "%s", bb_t(sh, choice == BB_PUB_RESOLVE_LOCAL ? "pub.unres.done_local" : "pub.unres.done_shared"));
        v->save_rc = BBF_OK;
    }
    v->l_loaded = 0;
    load(sh, s, v->id, 1);
    return rc;
}

static void autosave_tick(bb_shell *sh, const bb_content_service *s) {
    pub_view *v = PV();
    bbf_error e;
    char *data;
    int why;
    if (v->edit_rev <= 0 || v->stale || v->as_offer || locked(v, s)) return;
    if (bb_pub_fields_equal(&v->ed, &v->as_last)) { v->as_pending = 0; return; }
    if (!v->as_pending) { v->as_pending = 1; v->changed_at = sh->clock; }
    if (sh->clock - v->changed_at < PUB_AUTOSAVE_S) { if (sh->pending_wake <= 0.0f || sh->pending_wake > 0.5f) sh->pending_wake = 0.5f; return; }
    memset(&e, 0, sizeof e);
    data = bb_pub_draft_build(v->draft.data_json, v->id, &v->ed, &why, &e);
    if (!data) { v->as_last = v->ed; v->as_pending = 0; return; }   /* invalid text is not autosaved; the field says why */
    memset(&e, 0, sizeof e);
    v->as_rc = bb_pub_autosave(s, v->edit_id, v->edit_rev, v->edit_sha, data, &e);
    bbf_free(data);
    if (v->as_rc == BBF_OK) v->autosaves++;
    else bbf_log(BBF_LOG_WARN, "ui", "publishing: autosave: %s %s", bbf_status_name(e.code), e.message);
    v->as_last = v->ed;
    v->as_pending = 0;
}

static void restore_autosave(pub_view *v) {
    bb_pub_fields f;
    if (!v->as.present || !v->as.data_json || v->as.stale) return;
    if (bb_pub_fields_parse(v->as.data_json, &f) < 0) return;
    v->ed = f;
    v->as_last = f;   /* identical to what storage already holds */
    v->as_offer = 0;
    v->recovered++;
    tags_to_buf(v);
}

static void discard_autosave(bb_shell *sh, const bb_content_service *s) {
    pub_view *v = PV();
    bbf_error e;
    memset(&e, 0, sizeof e);
    if (bb_pub_autosave_discard(s, v->draft.id, &e) != BBF_OK) say(sh, "pub.autosave_discard_failed", &e, v->msg, sizeof v->msg);
    v->as_offer = 0;
    bb_pub_autosave_free(&v->as);
    v->as.present = 0;
}

static void select_asset(const bb_content_service *s, pub_view *v, bb_pub_asset *a) {
    int i, at = -1;
    bbf_error e;
    for (i = 0; i < v->ed.nmedia; i++) if (!strcmp(v->ed.media[i].asset_id, a->id)) at = i;
    if (at >= 0) {   /* toggle off */
        memmove(&v->ed.media[at], &v->ed.media[at + 1], sizeof v->ed.media[0] * (size_t)(v->ed.nmedia - at - 1));
        v->ed.nmedia--;
        return;
    }
    if (v->ed.format != BB_PUB_FMT_CAROUSEL) v->ed.nmedia = 0;   /* single-media formats replace the selection */
    if (v->ed.nmedia >= BB_PUB_MEDIA_MAX) return;
    bbf_strlcpy(v->ed.media[v->ed.nmedia].asset_id, a->id, 37);
    v->ed.media[v->ed.nmedia].asset_rev = a->rev;
    bbf_strlcpy(v->ed.media[v->ed.nmedia].asset_sha256, a->sha256, 65);
    bbf_strlcpy(v->ed.media[v->ed.nmedia].file_sha256, a->file_sha256, 65);
    v->ed.nmedia++;
    memset(&e, 0, sizeof e);
    bb_pub_asset_verify(s, a, 1, &e);
}

static void readiness(pub_view *v, bb_pub_check out[BB_PUB_CHK_COUNT], int *ready) {
    bb_pub_inputs in;
    int i;
    memset(&in, 0, sizeof in);
    in.content_ok = v->rc == BBF_OK;
    in.content_rev = v->item.rev;
    in.opened_rev = (v->want_rev > 0 && !strcmp(v->want_id, v->id)) ? v->want_rev : 0;
    in.content_stage = v->item.stage;
    in.content_deleted = v->item.deleted;
    in.f = &v->ed;
    for (i = 0; i < v->ed.nmedia; i++) in.media[i] = asset_by_id(v, v->ed.media[i].asset_id);
    in.draft_present = v->draft.present;
    in.dirty = dirty(v);
    in.draft_failed = v->draft_rc != BBF_OK;
    in.draft_stale = v->stale;
    in.unfit = v->draft.unfit || v->draft.live_count > 1;
    in.draft_rev = v->draft.rev;
    *ready = bb_pub_readiness(&in, out);
}

/* the verified file of the first media item (manual fallback), NULL when none */
static const bb_pub_asset *first_verified(pub_view *v) {
    bb_pub_asset *a = v->ed.nmedia > 0 ? asset_by_id(v, v->ed.media[0].asset_id) : NULL;
    return a && a->av == BB_PUB_AV_VERIFIED && a->path[0] ? a : NULL;
}

static int manual_copy(bb_shell *sh) {
    pub_view *v = PV();
    bb_pub_check c[BB_PUB_CHK_COUNT];
    int ready;
    char *t;
    readiness(v, c, &ready);
    if (!ready) return BBF_E_STATE;
    t = bb_pub_publish_text(&v->base_f);   /* the SAVED draft's text (ready implies no unsaved changes) */
    if (!t) return BBF_E_INTERNAL;
    cui_set_clipboard_text(sh->ui, t);
    bbf_free(t);
    v->copies++;
    snprintf(v->msg, sizeof v->msg, "%s", bb_t(sh, "pub.copied"));
    v->save_rc = BBF_OK;
    return BBF_OK;
}

static int manual_open_folder(bb_shell *sh) {
    pub_view *v = PV();
    const bb_pub_asset *a = first_verified(v);
    char dir[1100];
    size_t i, cut = 0;
    if (!a) return BBF_E_STATE;
    bbf_strlcpy(dir, a->path, sizeof dir);
    for (i = 0; dir[i]; i++) if (dir[i] == '/' || dir[i] == '\\') cut = i;
    if (cut > 0) dir[cut] = 0;
    v->opens++;
#if defined(BB_UI_WIN32)
    if (sh->app) cui_app_open_url(dir);   /* the system file manager; the file itself is never moved or changed */
#endif
    return BBF_OK;
}

static void attach_file(bb_shell *sh, const bb_content_service *s, const char *path) {
    pub_view *v = PV();
    bbf_error e;
    char id[37];
    int media = bb_pub_media_of_name(path), rc, existing = 0;
    memset(&e, 0, sizeof e);
    if (media == BB_PUB_MEDIA_OTHER) { refuse(sh, BBF_E_ARG, "pub.attach_unsupported"); return; }
    rc = bb_pub_attach_export(s, v->id, media == BB_PUB_MEDIA_VIDEO ? "video" : "image", path, id, &existing, &e);
    if (rc != BBF_OK) { v->save_rc = rc; v->refusals++; say(sh, "pub.attach_failed", &e, v->msg, sizeof v->msg); return; }
    if (!existing) v->attaches++;
    load(sh, s, v->id, 1);
    {
        bb_pub_asset *a = asset_by_id(v, id);
        if (a) select_asset(s, v, a);
    }
    snprintf(v->msg, sizeof v->msg, "%s", bb_t(sh, existing ? "pub.attached_existing" : "pub.attached"));
    v->save_rc = BBF_OK;
}

/* ============================================================== drawing */
static int state_role(int st) {
    switch (st) {
    case BB_PUB_R_PASS: return BB_ROLE_SUCCESS;
    case BB_PUB_R_WARN: return BB_ROLE_WARNING;
    case BB_PUB_R_FAIL: return BB_ROLE_ERROR;
    case BB_PUB_R_BLOCKED: return BB_ROLE_TEXT_MUTED;
    default: return BB_ROLE_INFO;
    }
}
static const char *state_icon(int st) {
    switch (st) {
    case BB_PUB_R_PASS: return "circle-check";
    case BB_PUB_R_WARN: return "triangle-alert";
    case BB_PUB_R_FAIL: return "circle-x";
    case BB_PUB_R_BLOCKED: return "lock";
    default: return "info";
    }
}

static void unavailable(bb_shell *sh, const bb_content_service *s) {
    bb_notice n = { .kind = BB_NOTICE_UNAVAILABLE, .title = bb_t(sh, "pub.no_workspace_title"),
                    .body = bb_t(sh, s->reason_key ? s->reason_key : "cnt.no_workspace"), .action = bb_t(sh, "cnt.choose_workspace"),
                    .action_icon = CUI_ICON_FOLDER_OPEN, .status = BBF_OK };
    if (bb_capability_notice(sh, "pub-unavailable", &n)) {
        bbf_error e;
        bb_router_navigate_id(&sh->st->router, "AUTH-03", NULL, 0, &e);
    }
}

static float page_width(bb_shell *sh) {
    float w = (float)sh->width - (252.0f - 184.0f * sh->mo_side.value) - 1.0f - 52.0f;
    if (sh->dock_open || sh->mo_dock.value > 0.0f) w -= 341.0f * sh->mo_dock.value;
    return w > 320.0f ? w : 320.0f;
}

static void format_picker(bb_shell *sh, pub_view *v, bool ro) {
    cui_ctx *ui = sh->ui;
    int f;
    cui_row(ui, .gap = 4, .width = CUI_FILL, .pad = 4, .radius = 10, .bg = bb_c(sh, BB_ROLE_ELEVATED), .id = "pub-formats") {
        for (f = 0; f < BB_PUB_FMT_COUNT; f++) {
            char k[32];
            bool sel = v->ed.format == f, story = f == BB_PUB_FMT_STORY;
            snprintf(k, sizeof k, "pub.fmt.%s", bb_pub_format_name(f));
            cui_push_id_int(ui, f);
            if (cui_button(ui, bb_t(sh, k), .variant = sel ? CUI_BUTTON_SECONDARY : CUI_BUTTON_GHOST, .size = CUI_SIZE_SM,
                           .disabled = ro || story, .tooltip = story ? bb_t(sh, "pub.story_gated") : NULL) && !story && !ro) {
                v->ed.format = f;
                if (f != BB_PUB_FMT_CAROUSEL && v->ed.nmedia > 1) v->ed.nmedia = 1;   /* single-media formats keep the first */
            }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, k), story ? bb_t(sh, "pub.story_gated") : "",
                    (sel ? CUI_A11Y_SELECTED : 0u) | ((ro || story) ? CUI_A11Y_DISABLED : 0u));
            cui_pop_id(ui);
        }
    }
}

static void ensure_texture(bb_shell *sh, pub_view *v) {
    const bb_pub_asset *a = first_verified(v);
    if (!a || a->media != BB_PUB_MEDIA_IMAGE) { if (v->tex) drop_texture(v); return; }
    if (!strcmp(v->tex_for, a->id) && (v->tex || v->tex_failed)) return;
    drop_texture(v);
    bbf_strlcpy(v->tex_for, a->id, sizeof v->tex_for);
    {
        int w = 0, h = 0;
        v->tex = cui_image_load(sh->ui, a->path, &w, &h);
        v->tex_failed = v->tex == 0;
    }
}

/* PUB-F01: the published text as paragraphs (split at line breaks, bytes unchanged), each its own cui_text with
 * CUI_DIRECTION_AUTO, i.e. CUI's first-strong rule (UAX #9 P2/P3) applied PER PARAGRAPH: a Persian line is RTL, the next
 * English line LTR, whatever the UI locale. An empty paragraph keeps its blank line.
 * PH07-PUB-INT01 D: a hashtag paragraph is NOT one UAX #9 paragraph and is never forced LTR. Each tag is an isolated
 * directional unit: its own text run (a separate CUI bidi paragraph, so a neighbouring tag cannot reorder it or move its
 * '#'), placed in a wrapping row whose direction is the paragraph's own first-strong direction (CUI mirrors a row's
 * horizontal layout). "#<fa> #travel #kooch" therefore reads right to left with every tag intact; an English-first line
 * reads left to right. The logical text, the saved draft and the clipboard text (bb_pub_publish_text) are not touched:
 * the units are exact byte slices of the paragraph. */
static void preview_text(bb_shell *sh, const char *id, const char *text, float size, cui_color color) {
    cui_ctx *ui = sh->ui;
    bb_pub_para pp[40], tu[BB_PUB_HASHTAG_MAX + 8];
    int n = bb_pub_paragraphs(text, pp, 40), i, k;
    cui_column(ui, .width = CUI_FILL, .gap = 0, .id = id) {
        for (i = 0; i < n; i++) {
            char line[420];
            int len = pp[i].len < (int)sizeof line - 1 ? pp[i].len : (int)sizeof line - 1, nt;
            memcpy(line, text + pp[i].off, (size_t)len);
            line[len] = 0;
            if (!len) { cui_box(ui, .width = CUI_FILL, .height = CUI_PX(size * 0.6f)) {} continue; }
            nt = bb_pub_hashtag_units(line, len, tu, (int)(sizeof tu / sizeof tu[0]));
            if (nt > 0) {
                int d = bb_text_auto_dir(line);
                char rid[64];
                snprintf(rid, sizeof rid, "%s-tags-%d", id, i);
                cui_row(ui, .width = CUI_FILL, .wrap = true, .gap = size * 0.3f, .id = rid,
                        .direction = d == 1 ? CUI_DIRECTION_RTL : d == 0 ? CUI_DIRECTION_LTR : CUI_DIRECTION_INHERIT) {
                    for (k = 0; k < nt; k++) {
                        char tag[420];
                        memcpy(tag, line + tu[k].off, (size_t)tu[k].len);
                        tag[tu[k].len] = 0;
                        cui_text(ui, tag, .size = size, .color = color, .direction = CUI_DIRECTION_AUTO);
                    }
                }
                continue;
            }
            cui_text(ui, line, .size = size, .color = color, .direction = CUI_DIRECTION_AUTO, .width = CUI_FILL);
        }
    }
}

static void preview(bb_shell *sh, pub_view *v, float colw) {
    cui_ctx *ui = sh->ui;
    float fw = colw - 80.0f, fh;
    int portrait = v->ed.format == BB_PUB_FMT_REEL || v->ed.format == BB_PUB_FMT_STORY;
    const bb_pub_asset *a0 = v->ed.nmedia > 0 ? asset_by_id(v, v->ed.media[0].asset_id) : NULL;
    char *text = bb_pub_publish_text(&v->ed), excerpt[400], line[200];
    if (fw > 300.0f) fw = 300.0f;
    if (fw < 160.0f) fw = 160.0f;
    fh = portrait ? fw * 16.0f / 9.0f : fw * 5.0f / 4.0f;
    if (fh > 520.0f) { fw = fw * 520.0f / fh; fh = 520.0f; }
    ensure_texture(sh, v);
    {   /* excerpt of the published text (Instagram folds after ~125 characters) */
        size_t k = 0, n = text ? strlen(text) : 0;
        long c = 0;
        while (k < n && c < 125) { if (((unsigned char)text[k] & 0xC0) != 0x80) c++; k++; }
        while (k < n && ((unsigned char)text[k] & 0xC0) == 0x80) k++;
        if (k > sizeof excerpt - 8) { k = sizeof excerpt - 8; while (k > 0 && ((unsigned char)text[k] & 0xC0) == 0x80) k--; }
        memcpy(excerpt, text ? text : "", k);
        excerpt[k] = 0;
        if (k < n) strcat(excerpt, "\xE2\x80\xA6");
        /* PUB-F01: line breaks are kept; preview_text() lays out each paragraph with its own first-strong direction */
    }
    bbf_free(text);
    cui_column(ui, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .gap = 8, .pad_y = 8, .id = "pub-preview") {
        cui_box(ui, .dir = CUI_STACK, .width = CUI_PX(fw + 12.0f), .height = CUI_PX(fh + 12.0f), .radius = 22, .pad = 6,
                .bg = bb_c(sh, BB_ROLE_BORDER), .id = "pub-phone") {
            cui_box(ui, .dir = CUI_STACK, .width = CUI_PX(fw), .height = CUI_PX(fh), .radius = 16, .clip = true, .bg = bb_c(sh, BB_ROLE_ELEVATED)) {
                if (v->tex) cui_image(ui, v->tex, .width = CUI_PX(fw), .height = CUI_PX(fh), .radius = 16);
                else
                    cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER, .gap = 6, .pad = 12) {
                        cui_icon(ui, a0 && a0->media == BB_PUB_MEDIA_IMAGE ? CUI_ICON_IMAGE : CUI_ICON_VIDEO, 30, bb_c(sh, BB_ROLE_TEXT_MUTED));
                        cui_text(ui, a0 ? a0->name : bb_t(sh, "pub.preview_no_media"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY),
                                 .direction = CUI_DIRECTION_AUTO, .align = CUI_TEXT_CENTER, .width = CUI_PX(fw - 24.0f));
                        if (a0 && a0->media == BB_PUB_MEDIA_VIDEO)
                            cui_text(ui, bb_t(sh, "pub.preview_video_frame"), .size = 11.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED),
                                     .align = CUI_TEXT_CENTER, .width = CUI_PX(fw - 24.0f));
                    }
                /* overlays: format mark, carousel position, reel caption band */
                cui_column(ui, .width = CUI_FILL, .height = CUI_FILL, .pad = 10, .justify = CUI_JUSTIFY_BETWEEN) {
                    cui_row(ui, .width = CUI_FILL) {
                        char k[32];
                        snprintf(k, sizeof k, "pub.fmt.%s", bb_pub_format_name(v->ed.format));
                        cui_badge(ui, bb_t(sh, k), .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM,
                                  .icon = v->ed.format == BB_PUB_FMT_CAROUSEL ? CUI_ICON_LAYERS : v->ed.format == BB_PUB_FMT_IMAGE ? CUI_ICON_IMAGE : CUI_ICON_VIDEO);
                        cui_spacer(ui);
                        if (v->ed.format == BB_PUB_FMT_CAROUSEL && v->ed.nmedia > 0) {
                            fill(sh, "1/{1}", v->ed.nmedia, 0, line, sizeof line);
                            cui_badge(ui, line, .tone = CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM);
                        }
                    }
                    if (portrait && excerpt[0])
                        cui_box(ui, .width = CUI_FILL, .pad = 8, .radius = 8, .bg = bb_c(sh, BB_ROLE_BACKGROUND), .opacity = 0.82f) {
                            preview_text(sh, "pub-preview-band", excerpt, 12.0f, bb_c(sh, BB_ROLE_TEXT));
                        }
                }
            }
        }
        if (v->ed.format == BB_PUB_FMT_CAROUSEL && v->ed.nmedia > 1)
            cui_row(ui, .gap = 4, .id = "pub-dots") {
                int i;
                for (i = 0; i < v->ed.nmedia; i++) cui_box(ui, .width = CUI_PX(6), .height = CUI_PX(6), .radius = 3,
                                                           .bg = bb_c(sh, i == 0 ? BB_ROLE_ACCENT : BB_ROLE_BORDER)) {}
            }
        if (!portrait)   /* feed formats: caption under the media, as Instagram shows it */
            cui_column(ui, .width = CUI_PX(fw + 12.0f), .gap = 2) {
                cui_text(ui, bb_t(sh, "pub.preview_account"), .font = sh->f_semibold, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT));
                if (excerpt[0]) preview_text(sh, "pub-preview-feed", excerpt, 12.5f, bb_c(sh, BB_ROLE_TEXT_SECONDARY));
                else cui_text(ui, bb_t(sh, "pub.preview_no_caption"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY),
                              .direction = CUI_DIRECTION_AUTO, .width = CUI_FILL);
            }
        bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "pub.preview_approx"));
    }
    /* a group (PUB-F01): assistive technology reads the caption paragraphs, each with its own direction */
    bb_a11y(sh, cui_make_id(ui, "pub-preview"), CUI_A11Y_GROUP, bb_t(sh, "pub.preview"), bb_pub_format_name(v->ed.format), 0u);
}

static void media_panel(bb_shell *sh, const bb_content_service *s, pub_view *v, bool ro, float colw) {
    cui_ctx *ui = sh->ui;
    int i;
    char line[300];
    bb_panel_begin_id(sh, "pub-media", bb_t(sh, "pub.media"), "image");
    if (v->assets_rc != BBF_OK) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, "pub.assets_failed"));
    else if (!v->nassets) bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "pub.assets_none"));
    else {
        bb_thumb_grid_begin(sh, "pub-media-grid", 104.0f);
        for (i = 0; i < v->nassets; i++) {
            bb_pub_asset *a = &v->assets[i];
            bb_thumb t;
            int k, sel = 0;
            char id[48], sub[120];
            for (k = 0; k < v->ed.nmedia; k++) if (!strcmp(v->ed.media[k].asset_id, a->id)) sel = k + 1;
            memset(&t, 0, sizeof t);
            t.kind = a->media == BB_PUB_MEDIA_VIDEO ? BB_THUMB_VIDEO : a->media == BB_PUB_MEDIA_IMAGE ? BB_THUMB_IMAGE : BB_THUMB_DOCUMENT;
            t.aspect = a->media == BB_PUB_MEDIA_VIDEO ? BB_ASPECT_9_16 : BB_ASPECT_4_5;
            t.title = a->name;
            bb_fmt_bytes(sh->st->locale, sh->st->digits, (unsigned long long)(a->size > 0 ? a->size : 0), sub, sizeof sub);
            t.subtitle = sub;
            t.duration_ms = -1;
            t.badge = a->av == BB_PUB_AV_UNCHECKED ? NULL : bb_t(sh, bb_pub_av_key(a->av));
            t.badge_tone = a->av == BB_PUB_AV_VERIFIED ? BB_TONE_SUCCESS : BB_TONE_ERROR;
            t.selected = sel != 0;
            t.width = 104.0f;
            t.title_fit = true;   /* PUB-F02: a long file name stays inside its tile; the accessible name is the full name */
            snprintf(id, sizeof id, "pub-asset-%d", i);
            if (bb_thumb_tile(sh, id, &t) && !ro) select_asset(s, v, a);
        }
        bb_thumb_grid_end(sh);
        if (v->assets_total > v->nassets) {
            fill(sh, bb_t(sh, "pub.assets_more"), v->assets_total - v->nassets, 0, line, sizeof line);
            cui_text(ui, line, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
        }
    }
    for (i = 0; i < v->ed.nmedia; i++) {   /* why a selected item cannot be used, in words */
        const bb_pub_asset *a = asset_by_id(v, v->ed.media[i].asset_id);
        if (!a) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, "pub.media_gone"));
        else if (a->av != BB_PUB_AV_VERIFIED && a->av != BB_PUB_AV_UNCHECKED) {
            char sid[40];
            snprintf(line, sizeof line, "%.200s: %s", a->name, bb_t(sh, bb_pub_av_key(a->av)));
            snprintf(sid, sizeof sid, "pub-media-why-%d", i);
            cui_box(ui, .id = sid, .width = CUI_FILL) { bb_status_line(sh, "circle-x", BB_ROLE_ERROR, line); }
            bb_a11y(sh, cui_make_id(ui, sid), CUI_A11Y_TEXT, line, bb_pub_av_key(a->av), 0u);
        }
    }
    cui_row(ui, .gap = 8, .wrap = true) {
        if (cui_button(ui, bb_t(sh, "pub.attach"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_UPLOAD,
                       .disabled = ro || !sh->app, .tooltip = ro ? bb_t(sh, "pub.ro_tooltip") : !sh->app ? bb_t(sh, "pub.attach_window_only") : NULL)) {
#if defined(BB_UI_WIN32)
            cui_file_dialog_opts fo;
            char path[1024];
            memset(&fo, 0, sizeof fo);
            fo.kind = CUI_FILE_OPEN;
            fo.title = bb_t(sh, "pub.attach");
            fo.filter_name = bb_t(sh, "pub.attach_filter");
            fo.filter = "mp4;mov;m4v;jpg;jpeg;png";
            path[0] = 0;
            if (cui_app_file_dialog(sh->app, &fo, path, sizeof path) && path[0]) attach_file(sh, s, path);
#endif
        }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "pub.attach"), ro ? bb_t(sh, "pub.ro_tooltip") : "", (ro || !sh->app) ? CUI_A11Y_DISABLED : 0u);
        if (cui_button(ui, bb_t(sh, "pub.verify_again"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon = CUI_ICON_SHIELD,
                       .disabled = v->ed.nmedia == 0))
            verify_selected(s, v);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "pub.verify_again"), "", v->ed.nmedia == 0 ? CUI_A11Y_DISABLED : 0u);
    }
    (void)colw;
    bb_panel_end(sh);
}

static void caption_panel(bb_shell *sh, pub_view *v, bool ro) {
    cui_ctx *ui = sh->ui;
    char line[300], n1[32], n2[32], *t;
    long cps;
    int tags = bb_pub_tags_split(v->tags_buf, NULL, 0), ctags = bb_pub_caption_hashtags(v->ed.caption), total;
    const char *cap_err = NULL, *tag_err = NULL;
    bb_panel_begin_id(sh, "pub-caption", bb_t(sh, "pub.caption"), "message-square");
    {
        long c = bb_utf8_cps(v->ed.caption);
        if (c < 0) cap_err = bb_t(sh, "pub.v.1");
        else if (c > BB_PUB_CAPTION_MAX_CP) cap_err = bb_t(sh, "pub.v.2");
    }
    cui_textarea(ui, "pub-caption-text", v->ed.caption, sizeof v->ed.caption, .label = bb_t(sh, "pub.caption_label"), .width = CUI_FILL,
                 .height = 150, .read_only = ro, .placeholder = bb_t(sh, "pub.caption_placeholder"), .error = cap_err);
    bb_a11y(sh, 0, CUI_A11Y_TEXTAREA, bb_t(sh, "pub.caption_label"), v->ed.caption, ro ? CUI_A11Y_DISABLED : 0u);
    if (tags < 0) tag_err = bb_t(sh, -tags == BB_PUB_V_TAG_TOO_LONG ? "pub.v.4" : "pub.v.3");
    if (ro) cui_text(ui, v->tags_buf[0] ? v->tags_buf : "\xE2\x80\x94", .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .direction = CUI_DIRECTION_AUTO);
    else {
        cui_tag_input(ui, "pub-tags", v->tags_buf, sizeof v->tags_buf, .label = bb_t(sh, "pub.hashtags"), .placeholder = bb_t(sh, "pub.hashtag_placeholder"),
                      .max_tags = BB_PUB_HASHTAG_MAX, .width = CUI_FILL);
        bb_a11y(sh, 0, CUI_A11Y_EDIT, bb_t(sh, "pub.hashtags"), v->tags_buf, 0u);
    }
    bbf_strlcpy(v->ed.tags, v->tags_buf, sizeof v->ed.tags);
    if (tag_err) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, tag_err);
    t = bb_pub_publish_text(&v->ed);
    cps = t ? bb_utf8_cps(t) : 0;
    bbf_free(t);
    total = (tags > 0 ? tags : 0) + ctags;
    bb_fmt_number(sh->st->locale, sh->st->digits, cps < 0 ? 0 : cps, n1, sizeof n1);
    bb_fmt_number(sh->st->locale, sh->st->digits, total, n2, sizeof n2);
    {
        char lim1[32], lim2[32];
        bb_fmt_number(sh->st->locale, sh->st->digits, BB_PUB_CAPTION_MAX_CP, lim1, sizeof lim1);
        bb_fmt_number(sh->st->locale, sh->st->digits, BB_PUB_HASHTAG_MAX, lim2, sizeof lim2);
        snprintf(line, sizeof line, "%s / %s %s \xC2\xB7 %s / %s %s", n1, lim1, bb_t(sh, "pub.characters"), n2, lim2, bb_t(sh, "pub.hashtags_unit"));
    }
    cui_box(ui, .id = "pub-counter") {
        cui_text(ui, line, .size = 12.5f, .color = bb_c(sh, (cps > BB_PUB_CAPTION_MAX_CP || total > BB_PUB_HASHTAG_MAX) ? BB_ROLE_ERROR : BB_ROLE_TEXT_MUTED));
    }
    bb_a11y(sh, cui_make_id(ui, "pub-counter"), CUI_A11Y_TEXT, bb_t(sh, "pub.counter"), line, 0u);
    bb_panel_end(sh);
}

static void gated_row(bb_shell *sh, const char *id, const char *title_key, const char *why_key) {
    cui_ctx *ui = sh->ui;
    cui_column(ui, .width = CUI_FILL, .gap = 4, .id = id) {
        bb_status_line(sh, "lock", BB_ROLE_TEXT_SECONDARY, bb_t(sh, title_key));
        cui_text(ui, bb_t(sh, why_key), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
    }
    bb_a11y(sh, cui_make_id(ui, id), CUI_A11Y_TEXT, bb_t(sh, title_key), bb_t(sh, why_key), CUI_A11Y_DISABLED);
}
static void gated_panels(bb_shell *sh) {
    bb_panel_begin_id(sh, "pub-first-comment", bb_t(sh, "pub.first_comment"), "message-square");
    gated_row(sh, "pub-fc-gate", "pub.first_comment_off", "pub.first_comment_why");
    bb_panel_end(sh);
    bb_panel_begin_id(sh, "pub-account-time", bb_t(sh, "pub.account_time"), "calendar");
    gated_row(sh, "pub-acct-gate", "pub.account_off", "pub.account_why");
    bb_panel_end(sh);
}

static void readiness_panel(bb_shell *sh, const bb_pub_check *c) {
    cui_ctx *ui = sh->ui;
    int i;
    bb_panel_begin_id(sh, "pub-readiness", bb_t(sh, "pub.readiness"), "list-checks");
    for (i = 0; i < BB_PUB_CHK_COUNT; i++) {
        char line[400], rid[32], nm[480];
        fill(sh, bb_t(sh, c[i].key), c[i].n1, c[i].n2, line, sizeof line);
        snprintf(rid, sizeof rid, "pub-r-%d", i);
        cui_box(ui, .id = rid, .width = CUI_FILL) { bb_status_line(sh, state_icon(c[i].state), state_role(c[i].state), line); }
        {
            char sk[32];
            snprintf(sk, sizeof sk, "pub.rs.%d", c[i].state);
            snprintf(nm, sizeof nm, "%s: %s", bb_t(sh, sk), line);
        }
        bb_a11y(sh, cui_make_id(ui, rid), CUI_A11Y_TEXT, nm, c[i].key, 0u);
    }
    bb_panel_end(sh);
}

static void approval_panel(bb_shell *sh, pub_view *v) {
    char line[300], k[64];
    bb_panel_begin_id(sh, "pub-approval", bb_t(sh, "pub.approval"), "badge-check");
    snprintf(k, sizeof k, "cnt.stage.%.40s", v->item.stage);
    fill(sh, bb_t(sh, "pub.approval_stage"), v->item.rev, 0, line, sizeof line);
    {
        char full[400];
        snprintf(full, sizeof full, "%s %s", line, bb_stage_of(v->item.stage) != BB_STAGE_UNKNOWN ? bb_t(sh, k) : v->item.stage);
        int ok = bb_stage_of(v->item.stage) == BB_STAGE_APPROVED;
        bb_status_line(sh, ok ? "circle-check" : "info", ok ? BB_ROLE_SUCCESS : BB_ROLE_TEXT_SECONDARY, full);
    }
    bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "pub.approval_rule"));
    {
        bool dis = true;
        cui_button(sh->ui, bb_t(sh, "pub.request_approval"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_BADGE_CHECK,
                   .disabled = dis, .tooltip = bb_t(sh, "pub.request_approval_why"));
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "pub.request_approval"), bb_t(sh, "pub.request_approval_why"), CUI_A11Y_DISABLED);
    }
    bb_panel_end(sh);
}

static void manual_panel(bb_shell *sh, pub_view *v, int ready) {
    cui_ctx *ui = sh->ui;
    const bb_pub_asset *a = first_verified(v);
    bb_panel_begin_id(sh, "pub-manual", bb_t(sh, "pub.manual"), "send");
    cui_text(ui, bb_t(sh, "pub.manual_body"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
    cui_text(ui, bb_t(sh, "pub.manual_steps"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
    cui_row(ui, .gap = 8, .wrap = true) {
        if (cui_button(ui, bb_t(sh, "pub.copy_caption"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_COPY,
                       .disabled = !ready, .tooltip = ready ? NULL : bb_t(sh, "pub.manual_not_ready")))
            manual_copy(sh);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "pub.copy_caption"), ready ? "" : bb_t(sh, "pub.manual_not_ready"), ready ? 0u : CUI_A11Y_DISABLED);
        if (cui_button(ui, bb_t(sh, "pub.open_folder"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .icon = CUI_ICON_FOLDER_OPEN,
                       .disabled = !ready || !a, .tooltip = (ready && a) ? NULL : bb_t(sh, "pub.manual_not_ready")))
            manual_open_folder(sh);
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "pub.open_folder"), "", (ready && a) ? 0u : CUI_A11Y_DISABLED);
    }
    bb_status_line(sh, "info", BB_ROLE_TEXT_MUTED, bb_t(sh, "pub.manual_no_record"));
    bb_panel_end(sh);
}

static void history_panel(bb_shell *sh, pub_view *v) {
    cui_ctx *ui = sh->ui;
    int i;
    bb_panel_begin_id(sh, "pub-history", bb_t(sh, "pub.history"), "history");
    if (!v->draft.present) cui_text(ui, bb_t(sh, "pub.history_none"), .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
    else if (v->hist_rc != BBF_OK) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, "cnt.history_failed"));
    else {
        for (i = v->nhist - 1; i >= 0; i--) {
            char a[64], w[48], line[200], rid[32], val[120];
            snprintf(rid, sizeof rid, "pub-h-%lld", v->hist[i].rev);
            bb_fmt_when(sh->st->locale, sh->st->digits, v->hist[i].created_at, w, sizeof w);
            snprintf(a, sizeof a, "d%lld", v->hist[i].rev);
            snprintf(line, sizeof line, "%s %s", bb_t(sh, i == 0 && v->hist[i].rev == 1 ? "pub.h_created" : "pub.h_saved"), a);
            cui_row(ui, .gap = 8, .width = CUI_FILL, .id = rid) {
                cui_box(ui, .width = CUI_PX(6), .height = CUI_PX(6), .radius = 3, .bg = bb_c(sh, v->hist[i].on_head ? BB_ROLE_ACCENT : BB_ROLE_BORDER)) {}
                cui_text(ui, line, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT));
                cui_spacer(ui);
                cui_text(ui, w, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .direction = CUI_DIRECTION_LTR);
            }
            snprintf(val, sizeof val, "d%lld \xC2\xB7 %.12s", v->hist[i].rev, v->hist[i].sha256);
            bb_a11y(sh, cui_make_id(ui, rid), CUI_A11Y_TEXT, line, val, 0u);
        }
        if (v->hist_total > v->nhist) {
            char l[96];
            snprintf(l, sizeof l, "%d %s", v->hist_total - v->nhist, bb_t(sh, "cnt.history_older"));
            cui_text(ui, l, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
        }
    }
    cui_gap(ui, 6);
    cui_button(ui, bb_t(sh, "pub.schedule"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_CALENDAR, .disabled = true,
               .tooltip = bb_t(sh, "pub.schedule_why"), .width = CUI_FILL);
    bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "pub.schedule"), bb_t(sh, "pub.schedule_why"), CUI_A11Y_DISABLED);
    cui_text(ui, bb_t(sh, "pub.schedule_why"), .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED), .width = CUI_FILL);
    bb_panel_end(sh);
}

static void banners(bb_shell *sh, const bb_content_service *s, pub_view *v) {
    cui_ctx *ui = sh->ui;
    char line[400];
    const char *lk = lock_reason(v, s);
    if (lk) bb_status_line(sh, "lock", BB_ROLE_TEXT_MUTED, bb_t(sh, lk));
    if (v->draft.live_count > 1) {   /* QA-M1: explicit in-product resolution; nothing is chosen for the user */
        int i, can = v->ndups == v->draft.live_count && bb_pub_write_block(s) == NULL;
        bb_panel_begin_id(sh, "pub-dups", NULL, "layers");
        fill(sh, bb_t(sh, "pub.dup.title"), v->draft.live_count, 0, line, sizeof line);
        cui_text(ui, line, .font = sh->f_semibold, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT));
        cui_text(ui, bb_t(sh, v->ndups == v->draft.live_count ? "pub.dup.body" : "pub.dup.too_many"), .size = 12.5f,
                 .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        for (i = 0; i < v->ndups; i++) {
            char rid[32], meta[200];
            snprintf(rid, sizeof rid, "pub-dup-%d", i);
            fill(sh, bb_t(sh, "pub.dup.row"), v->dups[i].rev, v->dups[i].nmedia, meta, sizeof meta);
            /* INT01: the localized date (as in the SOC-02 list), never the raw ISO stamp: "2026-12-11T17:16:58" splits into
             * directional runs inside an RTL row and reads "11T17:16:58-12-2026" in Persian */
            if (v->dups[i].updated_at[0]) {
                char w[48];
                size_t o = strlen(meta);
                bb_fmt_when(sh->st->locale, sh->st->digits, v->dups[i].updated_at, w, sizeof w);
                snprintf(meta + o, sizeof meta - o, " \xC2\xB7 %s", w);
            }
            cui_row(ui, .width = CUI_FILL, .gap = 10, .align = CUI_ALIGN_CENTER, .id = rid) {
                cui_column(ui, .width = CUI_FILL, .gap = 2) {
                    cui_text(ui, v->dups[i].excerpt[0] ? v->dups[i].excerpt : bb_t(sh, "pub.dup.no_caption"), .size = 13,
                             .color = bb_c(sh, BB_ROLE_TEXT), .direction = CUI_DIRECTION_AUTO, .width = CUI_FILL);
                    cui_text(ui, meta, .size = 12, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
                }
                /* INT01: one id scope per row, so every "Keep this draft" button is its own control (same label) */
                cui_push_id_int(ui, i);
                if (cui_button(ui, bb_t(sh, "pub.dup.keep"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .disabled = !can,
                               .tooltip = !can ? bb_t(sh, bb_pub_write_block(s) ? bb_pub_write_block(s) : "pub.dup.too_many") : NULL))
                    keep_draft(sh, s, i);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "pub.dup.keep"), v->dups[i].excerpt, can ? 0u : CUI_A11Y_DISABLED);
                cui_pop_id(ui);
            }
        }
        bb_panel_end(sh);
    }
    if (v->nunres > 0) {   /* INT02: explicit resolution of legacy exports; nothing is adopted or sent for the user */
        int i;
        bb_panel_begin_id(sh, "pub-unres", NULL, "shield");
        cui_text(ui, bb_t(sh, "pub.unres.title"), .font = sh->f_semibold, .size = 14, .color = bb_c(sh, BB_ROLE_TEXT));
        cui_text(ui, bb_t(sh, "pub.unres.body"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
        for (i = 0; i < v->nunres; i++) {
            char rid[32], nm[120];
            snprintf(rid, sizeof rid, "pub-unres-%d", i);
            cui_row(ui, .width = CUI_FILL, .gap = 10, .align = CUI_ALIGN_CENTER, .id = rid) {
                cui_push_id_int(ui, i);
                bb_fit_text(ui, sh->f_regular, 13, v->unres[i].name, 260, nm, sizeof nm);
                cui_text(ui, nm, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT), .direction = CUI_DIRECTION_AUTO, .width = CUI_FILL);
                if (cui_button(ui, bb_t(sh, "pub.unres.local"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM))
                    resolve_export(sh, s, i, BB_PUB_RESOLVE_LOCAL);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "pub.unres.local"), v->unres[i].name, 0u);
                if (cui_button(ui, bb_t(sh, "pub.unres.shared"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM))
                    resolve_export(sh, s, i, BB_PUB_RESOLVE_SHARED);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "pub.unres.shared"), v->unres[i].name, 0u);
                cui_pop_id(ui);
            }
        }
        bb_panel_end(sh);
    }
    if (v->want_rev > 0 && !strcmp(v->want_id, v->id) && v->want_rev != v->item.rev) {
        fill(sh, bb_t(sh, "pub.rev_moved"), v->want_rev, v->item.rev, line, sizeof line);
        bb_status_line(sh, "triangle-alert", BB_ROLE_WARNING, line);
    }
    if (v->stale) {
        bb_status_line(sh, "triangle-alert", BB_ROLE_ERROR, bb_t(sh, "pub.stale"));
        if (cui_button(ui, bb_t(sh, "pub.discard_reload"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .icon = CUI_ICON_ROTATE_CCW)) {
            v->msg[0] = 0;
            load(sh, s, v->id, 0);
        }
        bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "pub.discard_reload"), "", 0u);
    }
    if (v->as_offer && v->as.present) {
        char w[64];
        long long secs = v->as.updated_ms / 1000;
        bb_fmt_datetime(sh->st->locale, sh->st->digits, sh->st->calendar_jalali, secs, (long long)time(NULL), bb_local_offset_min(secs), 0, w, sizeof w);
        snprintf(line, sizeof line, "%s %s", bb_t(sh, v->as.stale ? "pub.recovered_stale" : "pub.recovered"), w);
        cui_box(ui, .id = "pub-recovered", .width = CUI_FILL) { bb_status_line(sh, "rotate-ccw", BB_ROLE_INFO, line); }
        bb_a11y(sh, cui_make_id(ui, "pub-recovered"), CUI_A11Y_TEXT, line, "", 0u);
        cui_row(ui, .gap = 8) {
            if (cui_button(ui, bb_t(sh, "pub.restore"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM, .disabled = v->as.stale || lk != NULL,
                           .tooltip = v->as.stale ? bb_t(sh, "pub.restore_stale_why") : NULL))
                restore_autosave(v);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "pub.restore"), "", (v->as.stale || lk) ? CUI_A11Y_DISABLED : 0u);
            if (cui_button(ui, bb_t(sh, "pub.discard_recovered"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM, .disabled = lk != NULL))
                discard_autosave(sh, s);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "pub.discard_recovered"), "", lk ? CUI_A11Y_DISABLED : 0u);
        }
    }
    if (v->confirm_approved) {
        cui_box(ui, .id = "pub-confirm", .width = CUI_FILL) { bb_status_line(sh, "triangle-alert", BB_ROLE_WARNING, bb_t(sh, "pub.confirm_approved")); }
        bb_a11y(sh, cui_make_id(ui, "pub-confirm"), CUI_A11Y_TEXT, bb_t(sh, "pub.confirm_approved"), "", 0u);
        cui_row(ui, .gap = 8) {
            if (cui_button(ui, bb_t(sh, "pub.confirm_save"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM)) save_draft(sh, s, 1);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "pub.confirm_save"), "", 0u);
            if (cui_button(ui, bb_t(sh, "common.cancel"), .variant = CUI_BUTTON_GHOST, .size = CUI_SIZE_SM)) v->confirm_approved = 0;
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "common.cancel"), "", 0u);
        }
    }
    if (v->msg[0]) {
        cui_box(ui, .id = "pub-msg", .width = CUI_FILL) {
            bb_status_line(sh, v->save_rc == BBF_OK ? "circle-check" : "circle-x", v->save_rc == BBF_OK ? BB_ROLE_SUCCESS : BB_ROLE_ERROR, v->msg);
        }
        bb_a11y(sh, cui_make_id(ui, "pub-msg"), CUI_A11Y_TEXT, v->msg, "", 0u);
    }
}

void bb_publish_request(bb_shell *sh, const char *id, long long rev) {
    pub_view *v = PV();
    char path[96];
    bbf_error e;
    bbf_strlcpy(v->want_id, id ? id : "", sizeof v->want_id);
    v->want_rev = rev;
    if (!bb_uuid_valid(id)) return;
    snprintf(path, sizeof path, "publish/%.36s", id);
    bb_router_navigate_path(&sh->st->router, path, &e);
}

void bb_view_composer(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    const bb_content_service *s = bb_content_svc();
    const bb_location *loc = bb_router_current(&sh->st->router);
    pub_view *v = PV();
    const char *id = loc->nparams > 0 ? loc->val[0] : "";
    bb_pub_check checks[BB_PUB_CHK_COUNT];
    int ready, narrow, i;
    float pw, left_w, right_w;
    bool ro;
    g_sh = sh;
    if (!s->available) { unavailable(sh, s); return; }
    scope_check(s);
    if (s->fixture) cui_badge(ui, s->fixture, .tone = CUI_TONE_WARNING, .icon = CUI_ICON_INFO);
    if (loc->missing_context || !bb_uuid_valid(id)) {
        bb_notice n = { .kind = BB_NOTICE_PROBLEM, .title = bb_t(sh, "pub.bad_id_title"), .body = bb_t(sh, "pub.bad_id"),
                        .action = bb_t(sh, "pub.to_list"), .action_icon = CUI_ICON_SEND, .status = BBF_OK };
        if (bb_capability_notice(sh, "pub-bad-id", &n)) {
            bbf_error e;
            bb_router_navigate_id(&sh->st->router, "SOC-02", NULL, 0, &e);
        }
        return;
    }
    if (!v->loaded || strcmp(v->id, id) || v->frame + 1 < sh->frame_count) load(sh, s, id, 1);
    v->frame = sh->frame_count;
    if (v->rc != BBF_OK) {
        const char *key = v->rc == BBF_E_NOT_FOUND ? "pub.not_found" : v->rc == BBF_E_FORBIDDEN ? "pub.wrong_scope" : NULL;
        bb_panel_begin_id(sh, "pub-missing", bb_t(sh, "pub.unavailable_item"), "circle-alert");
        bb_status_line(sh, "circle-x", BB_ROLE_ERROR, key ? bb_t(sh, key) : v->err);
        cui_row(ui, .gap = 8) {
            if (cui_button(ui, bb_t(sh, "common.retry"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) load(sh, s, id, 0);
            if (cui_button(ui, bb_t(sh, "pub.to_list"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
                bbf_error e;
                bb_router_navigate_id(&sh->st->router, "SOC-02", NULL, 0, &e);
            }
        }
        bb_panel_end(sh);
        return;
    }
    ro = locked(v, s) != 0;
    autosave_tick(sh, s);
    readiness(v, checks, &ready);
    pw = page_width(sh);
    narrow = (float)sh->width < 1300.0f;
    left_w = narrow ? 300.0f : 360.0f;
    right_w = narrow ? pw - left_w - 16.0f : 340.0f;
    cui_column(ui, .width = CUI_FILL, .max_width = pw, .gap = 12, .id = "pub-page") {
        /* identity line (accessible value: exact canonical id + rev + digest); the page action sits beside it */
        cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER, .wrap = true) {
            cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER, .wrap = true, .id = "pub-identity") {
                char line[300], k[64];
                snprintf(k, sizeof k, "cnt.stage.%.40s", v->item.stage);
                cui_badge(ui, bb_stage_of(v->item.stage) != BB_STAGE_UNKNOWN ? bb_t(sh, k) : v->item.stage, .tone = CUI_TONE_INFO, .size = CUI_SIZE_SM, .dot = true);
                fill(sh, bb_t(sh, "pub.identity_line"), v->item.rev, v->draft.present ? v->draft.rev : 0, line, sizeof line);
                cui_text(ui, v->draft.present ? line : bb_t(sh, "pub.identity_no_draft"), .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
                if (dirty(v)) cui_badge(ui, bb_t(sh, "pub.unsaved"), .tone = CUI_TONE_WARNING, .size = CUI_SIZE_SM);
            }
            {
                char val[200];
                snprintf(val, sizeof val, "%.36s \xC2\xB7 r%lld \xC2\xB7 %.12s \xC2\xB7 d%lld", v->item.id, v->item.rev, v->item.sha256, v->draft.present ? v->draft.rev : 0);
                bb_a11y(sh, cui_make_id(ui, "pub-identity"), CUI_A11Y_TEXT, bb_t(sh, "pub.identity"), val, 0u);
            }
            if (narrow) {   /* below 1300 px readiness collapses into a header badge */
                char line[120];
                int pass = 0;
                for (i = 0; i < BB_PUB_CHK_COUNT; i++) if (checks[i].state == BB_PUB_R_PASS) pass++;
                fill(sh, bb_t(sh, "pub.readiness_badge"), pass, BB_PUB_CHK_COUNT, line, sizeof line);
                cui_box(ui, .id = "pub-ready-badge") { cui_badge(ui, line, .tone = ready ? CUI_TONE_SUCCESS : CUI_TONE_WARNING, .size = CUI_SIZE_SM); }
                bb_a11y(sh, cui_make_id(ui, "pub-ready-badge"), CUI_A11Y_STATUS, bb_t(sh, "pub.readiness"), line, 0u);
            }
            cui_spacer(ui);
            if (cui_button(ui, bb_t(sh, "pub.save_draft"), .variant = CUI_BUTTON_PRIMARY, .size = CUI_SIZE_SM, .icon = CUI_ICON_SAVE,
                           .shortcut = "Ctrl S", .disabled = ro, .tooltip = ro ? bb_t(sh, lock_reason(v, s)) : NULL))
                save_draft(sh, s, 0);
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "pub.save_draft"), ro ? bb_t(sh, lock_reason(v, s)) : "", ro ? CUI_A11Y_DISABLED : 0u);
            if (!ro && cui_shortcut(ui, CUI_MOD_PRIMARY, CUI_KEY_S)) save_draft(sh, s, 0);
        }
        banners(sh, s, v);
        cui_box(ui, .dir = CUI_ROW, .width = CUI_FILL, .gap = 16, .align = CUI_ALIGN_START, .id = "pub-body") {
            cui_column(ui, .width = CUI_PX(left_w), .gap = 12) {
                bb_panel_begin_id(sh, "pub-format", NULL, NULL);
                format_picker(sh, v, ro);
                preview(sh, v, left_w);
                bb_panel_end(sh);
                media_panel(sh, s, v, ro, left_w);
            }
            cui_column(ui, .width = CUI_FILL, .gap = 12) {
                caption_panel(sh, v, ro);
                if (narrow) {
                    readiness_panel(sh, checks);
                    manual_panel(sh, v, ready);
                }
                gated_panels(sh);
                if (narrow) {
                    approval_panel(sh, v);
                    history_panel(sh, v);
                }
            }
            if (!narrow)
                cui_column(ui, .width = CUI_PX(right_w), .gap = 12) {
                    readiness_panel(sh, checks);
                    approval_panel(sh, v);
                    manual_panel(sh, v, ready);
                    history_panel(sh, v);
                }
        }
    }
}

/* page header: "Publishing / <title>" (D-1 pattern of PLAN-04) */
int bb_publish_header(bb_shell *sh, int screen, char *title, size_t tcap) {
    pub_view *v = PV();
    if (screen != bb_router_find_id("SOC-03") || !v->loaded || v->rc != BBF_OK) return 0;
    {
        char shown[200];
        size_t n = strlen(v->item.title), k = 0;
        long c = 0;
        while (k < n && c < 60) { if (((unsigned char)v->item.title[k] & 0xC0) != 0x80) c++; k++; }
        while (k < n && ((unsigned char)v->item.title[k] & 0xC0) == 0x80) k++;
        if (k > sizeof shown - 4) k = sizeof shown - 4;
        memcpy(shown, v->item.title, k);
        shown[k] = 0;
        if (k < n) strcat(shown, "\xE2\x80\xA6");
        snprintf(title, tcap, "%s / %s", bb_t(sh, "nav.publish"), shown);   /* design: "Publishing / <title>" */
    }
    return 1;
}

/* ============================================================== SOC-02 local Publishing workspace */
static void list_load(bb_shell *sh, const bb_content_service *s) {
    pub_view *v = PV();
    bbf_error e;
    char *dj, *cj;
    bb_cnt_row *crows = NULL;
    int nc = 0;
    (void)sh;
    memset(&e, 0, sizeof e);
    bbf_free(v->rows);
    v->rows = NULL;
    v->nrows = 0;
    v->l_loaded = 1;
    if (!(dj = bb_pub_doc_list_json(s, &e))) { v->l_rc = e.code ? e.code : BBF_E_IO; return; }
    memset(&e, 0, sizeof e);
    if (!(cj = bb_content_list_json(s, &e))) { bbf_free(dj); v->l_rc = e.code ? e.code : BBF_E_IO; return; }
    nc = bb_cnt_rows_all(cj, &crows);
    bbf_free(cj);
    v->l_rc = nc < 0 ? BBF_E_FORMAT : BBF_OK;
    if (nc > 0) {
        int i;
        v->rows = (struct pub_row *)bbf_alloc(sizeof *v->rows * (size_t)nc);
        for (i = 0; v->rows && i < nc; i++) {
            bb_pub_draft d;
            if (crows[i].deleted) continue;
            if (bb_pub_draft_find(dj, crows[i].id, &d) == 0 && d.present) {
                struct pub_row *r = &v->rows[v->nrows++];
                char *t = bb_pub_publish_text(&d.f);
                size_t k = 0, n = t ? strlen(t) : 0;
                long c = 0;
                memset(r, 0, sizeof *r);
                bbf_strlcpy(r->content_id, crows[i].id, sizeof r->content_id);
                bbf_strlcpy(r->title, crows[i].title, sizeof r->title);
                bbf_strlcpy(r->draft_id, d.id, sizeof r->draft_id);
                bbf_strlcpy(r->updated_at, d.updated_at, sizeof r->updated_at);
                r->rev = d.rev;
                r->format = d.f.format;
                r->nmedia = d.f.nmedia;
                r->unfit = d.unfit || d.live_count > 1;
                while (k < n && c < 90) { if (((unsigned char)t[k] & 0xC0) != 0x80) c++; k++; }
                while (k < n && ((unsigned char)t[k] & 0xC0) == 0x80) k++;
                if (k > sizeof r->excerpt - 4) k = sizeof r->excerpt - 4;
                if (t) memcpy(r->excerpt, t, k);
                r->excerpt[k] = 0;
                if (k < n) strcat(r->excerpt, "\xE2\x80\xA6");
                for (k = 0; r->excerpt[k]; k++) if (r->excerpt[k] == '\n') r->excerpt[k] = ' ';
                bbf_free(t);
            }
            bb_pub_draft_free(&d);
        }
    }
    bbf_free(crows);
    bbf_free(dj);
}

void bb_view_publishing(bb_shell *sh) {
    cui_ctx *ui = sh->ui;
    const bb_content_service *s = bb_content_svc();
    pub_view *v = PV();
    int i;
    g_sh = sh;
    if (!s->available) { unavailable(sh, s); return; }
    scope_check(s);
    if (!v->l_loaded || v->l_frame + 1 < sh->frame_count) list_load(sh, s);
    v->l_frame = sh->frame_count;
    cui_column(ui, .width = CUI_FILL, .max_width = page_width(sh), .gap = 12, .id = "pub-list-page") {
        gated_row(sh, "pub-list-limit", "pub.list_limit_title", "pub.list_limit");
        bb_panel_begin_id(sh, "pub-drafts", bb_t(sh, "pub.drafts"), "send");
        if (v->l_rc != BBF_OK) bb_status_line(sh, "circle-x", BB_ROLE_ERROR, bb_t(sh, "pub.list_failed"));
        else if (!v->nrows) {
            cui_text(ui, bb_t(sh, "pub.list_empty"), .size = 13.5f, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .width = CUI_FILL);
            if (cui_button(ui, bb_t(sh, "pub.to_board"), .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM)) {
                bbf_error e;
                bb_router_navigate_id(&sh->st->router, "PLAN-01", NULL, 0, &e);
            }
            bb_a11y(sh, 0, CUI_A11Y_BUTTON, bb_t(sh, "pub.to_board"), "", 0u);
        } else
            for (i = 0; i < v->nrows; i++) {
                struct pub_row *r = &v->rows[i];
                char rid[32], meta[300], k[32], w[48], nm[600];
                snprintf(rid, sizeof rid, "pub-row-%d", i);
                snprintf(k, sizeof k, "pub.fmt.%s", bb_pub_format_name(r->format));
                bb_fmt_when(sh->st->locale, sh->st->digits, r->updated_at, w, sizeof w);
                {
                    char m[200];
                    fill(sh, bb_t(sh, "pub.row_meta"), r->rev, r->nmedia, m, sizeof m);
                    snprintf(meta, sizeof meta, "%s \xC2\xB7 %s \xC2\xB7 %s", bb_t(sh, k), m, w);
                }
                if (cui_card_begin(ui, &(cui_card_opts){ .id = rid, .width = CUI_FILL, .pad = 12, .gap = 4, .hoverable = true })) {
                    char path[96];
                    bbf_error e;
                    snprintf(path, sizeof path, "publish/%.36s", r->content_id);
                    v->want_rev = 0;
                    bb_router_navigate_path(&sh->st->router, path, &e);
                }
                cui_row(ui, .gap = 8, .width = CUI_FILL, .align = CUI_ALIGN_CENTER) {
                    cui_text(ui, r->title, .font = sh->f_medium, .size = 14.5f, .color = bb_c(sh, BB_ROLE_TEXT), .direction = CUI_DIRECTION_AUTO);
                    cui_spacer(ui);
                    cui_badge(ui, bb_t(sh, r->unfit ? "pub.row_unfit" : "pub.row_local"), .tone = r->unfit ? CUI_TONE_WARNING : CUI_TONE_NEUTRAL, .size = CUI_SIZE_SM);
                }
                cui_text(ui, meta, .size = 12.5f, .color = bb_c(sh, BB_ROLE_TEXT_MUTED));
                if (r->excerpt[0]) cui_text(ui, r->excerpt, .size = 13, .color = bb_c(sh, BB_ROLE_TEXT_SECONDARY), .direction = CUI_DIRECTION_AUTO, .width = CUI_FILL);
                cui_card_end(ui);
                snprintf(nm, sizeof nm, "%s \xC2\xB7 %s", r->title, meta);
                bb_a11y(sh, 0, CUI_A11Y_BUTTON, nm, r->content_id, 0u);
            }
        bb_panel_end(sh);
    }
}

/* tests and hooks */
void bb_publish_reset_view(void) {
    pub_view *v = PV();
    bb_pub_draft_free(&v->draft);
    bb_pub_autosave_free(&v->as);
    bbf_free(v->rows);
    bbf_free(v->dups);
    v->dups = NULL;
    v->ndups = 0;
    v->tex = 0;   /* textures belong to the shell that drew them; a test destroys its shell itself */
    g_pv_init = 0;
}
int bb_publish_save_now(bb_shell *sh, int confirmed) { return save_draft(sh, bb_content_svc(), confirmed); }
void bb_publish_set_caption(const char *text) { bbf_strlcpy(PV()->ed.caption, text ? text : "", sizeof PV()->ed.caption); }
void bb_publish_set_tags(const char *tags) {
    bbf_strlcpy(PV()->tags_buf, tags ? tags : "", sizeof PV()->tags_buf);
    bbf_strlcpy(PV()->ed.tags, PV()->tags_buf, sizeof PV()->ed.tags);
}
void bb_publish_set_format(int fmt) { if (fmt >= 0 && fmt < BB_PUB_FMT_COUNT) PV()->ed.format = fmt; }
int bb_publish_select(const char *asset_id) {
    pub_view *v = PV();
    bb_pub_asset *a = asset_by_id(v, asset_id);
    if (!a) return BBF_E_NOT_FOUND;
    select_asset(bb_content_svc(), v, a);
    return BBF_OK;
}
void bb_publish_attach_path(bb_shell *sh, const char *path) { attach_file(sh, bb_content_svc(), path); }
void bb_publish_verify_now(void) { verify_selected(bb_content_svc(), PV()); }
int bb_publish_manual_copy(bb_shell *sh) { return manual_copy(sh); }
int bb_publish_manual_open(bb_shell *sh) { return manual_open_folder(sh); }
int bb_publish_ready(void) { bb_pub_check c[BB_PUB_CHK_COUNT]; int r; readiness(PV(), c, &r); return r; }
int bb_publish_check_state(int chk) { bb_pub_check c[BB_PUB_CHK_COUNT]; int r; readiness(PV(), c, &r); return chk >= 0 && chk < BB_PUB_CHK_COUNT ? c[chk].state : -1; }
const char *bb_publish_message(void) { return PV()->msg; }
int bb_publish_dirty(void) { return dirty(PV()); }
int bb_publish_stale(void) { return PV()->stale; }
int bb_publish_confirm_pending(void) { return PV()->confirm_approved; }
int bb_publish_recovery_offered(void) { return PV()->as_offer; }
void bb_publish_restore_now(void) { restore_autosave(PV()); }
unsigned bb_publish_count(int which) {
    pub_view *v = PV();
    switch (which) {
    case 0: return v->saves;
    case 1: return v->refusals;
    case 2: return v->copies;
    case 3: return v->opens;
    case 4: return v->attaches;
    case 5: return v->autosaves;
    case 6: return v->recovered;
    default: return 0;
    }
}
int bb_publish_dup_count(void) { return PV()->ndups; }
int bb_publish_unresolved_count(void) { return PV()->unres_total; }
int bb_publish_resolve_export(bb_shell *sh, int idx, int choice) { return resolve_export(sh, bb_content_svc(), idx, choice); }
int bb_publish_recovery_examined(void) { return PV()->rec_rc == BBF_OK ? PV()->rec_examined : -1; }
int bb_publish_keep_draft(bb_shell *sh, int idx) { return keep_draft(sh, bb_content_svc(), idx); }
int bb_publish_asset_state(const char *asset_id) { bb_pub_asset *a = asset_by_id(PV(), asset_id); return a ? a->av : -1; }
const char *bb_publish_draft_id(void) { return PV()->draft.present ? PV()->draft.id : ""; }
long long bb_publish_draft_rev(void) { return PV()->draft.present ? PV()->draft.rev : 0; }
int bb_publish_list_rows(void) { return PV()->nrows; }
