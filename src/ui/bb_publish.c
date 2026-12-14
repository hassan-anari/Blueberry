/* PH07-PUB-I01 Publishing model (see bb_publish.h). Calls only admitted native storage functions on the store and scope
 * of the live REQ-9 context: bbf_entity_* / bbf_autosave_* (bbf_storage_sync.h) and the asset registry
 * (bbf_storage_ext.h v1.1.0). Parses owned documents with cJSON (unknown keys ignored and preserved on write). */
#include "bb_publish.h"
#include "bb_services.h"
#include "bbf/bbf_platform.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_ext.h"
#include "bbf/bbf_storage_sync.h"
#include "../storage/bb_storage_pub.h"   /* PH07-PUB-INT01 private publication attach (not a public API) */
#include <cJSON.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const k_fmt[BB_PUB_FMT_COUNT] = { "reel", "image", "carousel", "story" };
static const char *const k_av[BB_PUB_AV_COUNT] = { "unchecked", "verified", "missing", "mismatch", "stale", "no_local",
                                                    "fingerprint", "refused", "error" };

static void cpy(char *d, size_t cap, const char *s) { if (cap) bbf_strlcpy(d, s ? s : "", cap); }
static const char *jstr(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}
static long long jll(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? (long long)v->valuedouble : 0;
}
static int sha_ok(const char *x) {
    size_t i;
    if (!x || strlen(x) != 64) return 0;
    for (i = 0; i < 64; i++) if (!((x[i] >= '0' && x[i] <= '9') || (x[i] >= 'a' && x[i] <= 'f'))) return 0;
    return 1;
}

const char *bb_pub_format_name(int f) { return f >= 0 && f < BB_PUB_FMT_COUNT ? k_fmt[f] : ""; }
int bb_pub_format_of(const char *n) {
    int i;
    for (i = 0; n && i < BB_PUB_FMT_COUNT; i++) if (!strcmp(n, k_fmt[i])) return i;
    return BB_PUB_FMT_UNKNOWN;
}
int bb_pub_format_for_content(const char *cf) {
    if (cf && !strcmp(cf, "image")) return BB_PUB_FMT_IMAGE;
    if (cf && !strcmp(cf, "carousel")) return BB_PUB_FMT_CAROUSEL;
    return BB_PUB_FMT_REEL;
}
const char *bb_pub_av_key(int av) {
    static char buf[4][40];
    static int k;
    k = (k + 1) & 3;
    snprintf(buf[k], sizeof buf[k], "pub.av.%s", av >= 0 && av < BB_PUB_AV_COUNT ? k_av[av] : "error");
    return buf[k];
}

static int ext_is(const char *name, const char *ext) {
    size_t n = name ? strlen(name) : 0, e = strlen(ext), i;
    if (n <= e) return 0;
    for (i = 0; i < e; i++) {
        char c = name[n - e + i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (c != ext[i]) return 0;
    }
    return 1;
}
int bb_pub_media_of_name(const char *name) {
    if (ext_is(name, ".mp4") || ext_is(name, ".mov") || ext_is(name, ".m4v")) return BB_PUB_MEDIA_VIDEO;
    if (ext_is(name, ".jpg") || ext_is(name, ".jpeg") || ext_is(name, ".png")) return BB_PUB_MEDIA_IMAGE;
    return BB_PUB_MEDIA_OTHER;
}

/* ------------------------------------------------------------------ assets */
static int asset_from(const cJSON *e, bb_pub_asset *a) {
    const cJSON *d = cJSON_GetObjectItemCaseSensitive(e, "data");
    memset(a, 0, sizeof *a);
    if (!jstr(e, "id") || !cJSON_IsObject(d) || !jstr(e, "sha256")) return -1;
    cpy(a->id, sizeof a->id, jstr(e, "id"));
    a->rev = jll(e, "rev");
    cpy(a->sha256, sizeof a->sha256, jstr(e, "sha256"));
    cpy(a->file_sha256, sizeof a->file_sha256, jstr(d, "sha256"));
    cpy(a->kind, sizeof a->kind, jstr(d, "kind"));
    cpy(a->name, sizeof a->name, jstr(d, "display_name"));
    cpy(a->mime, sizeof a->mime, jstr(d, "mime"));
    a->size = jll(d, "size");
    a->deleted = jstr(e, "deleted_at") != NULL;
    if (!strcmp(a->kind, "video")) a->media = BB_PUB_MEDIA_VIDEO;
    else if (!strcmp(a->kind, "image")) a->media = BB_PUB_MEDIA_IMAGE;
    else a->media = BB_PUB_MEDIA_OTHER;
    a->av = BB_PUB_AV_UNCHECKED;
    return 0;
}
int bb_pub_assets_of(const char *json, const char *content_id, bb_pub_asset *out, int cap, int *total) {
    cJSON *a = json ? cJSON_Parse(json) : NULL, *e;
    int n = 0, t = 0;
    if (total) *total = 0;
    if (!a || !cJSON_IsArray(a)) { cJSON_Delete(a); return -1; }
    cJSON_ArrayForEach(e, a) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(e, "data");
        const char *cid = cJSON_IsObject(d) ? jstr(d, "content_id") : NULL;
        if (!cid || !content_id || strcmp(cid, content_id) || jstr(e, "deleted_at")) continue;
        t++;
        if (n < cap && asset_from(e, &out[n]) == 0) n++;
    }
    cJSON_Delete(a);
    if (total) *total = t;
    return n;
}

/* ------------------------------------------------------------------ hashtags and text */
static int is_tag_cp_bad(unsigned cp) {
    return cp <= 0x20 || cp == 0x7F || cp == '#' || cp == ',' || cp == 0xA0 || cp == 0x2028 || cp == 0x2029 || cp == 0x3000 ||
           (cp >= 0x2000 && cp <= 0x200B) || cp == 0x202F || cp == 0x205F || cp == 0xFEFF;
}
/* decode one UTF-8 code point (input already validated); returns its length */
static int dec(const unsigned char *p, unsigned *cp) {
    if (p[0] < 0x80) { *cp = p[0]; return 1; }
    if ((p[0] & 0xE0) == 0xC0) { *cp = ((p[0] & 0x1Fu) << 6) | (p[1] & 0x3Fu); return 2; }
    if ((p[0] & 0xF0) == 0xE0) { *cp = ((p[0] & 0x0Fu) << 12) | ((p[1] & 0x3Fu) << 6) | (p[2] & 0x3Fu); return 3; }
    *cp = ((p[0] & 0x07u) << 18) | ((p[1] & 0x3Fu) << 12) | ((p[2] & 0x3Fu) << 6) | (p[3] & 0x3Fu);
    return 4;
}
static int tag_check(const char *t) {
    const unsigned char *p = (const unsigned char *)t;
    long cps = bb_utf8_cps(t);
    if (cps < 0) return BB_PUB_V_TAG_INVALID;
    if (cps == 0) return BB_PUB_V_TAG_INVALID;
    if (cps > BB_PUB_TAG_MAX_CP) return BB_PUB_V_TAG_TOO_LONG;
    while (*p) {
        unsigned cp;
        p += dec(p, &cp);
        if (is_tag_cp_bad(cp)) return BB_PUB_V_TAG_INVALID;
    }
    return BB_PUB_V_OK;
}
int bb_pub_tags_split(const char *tags, char out[][BB_PUB_TAG_MAX_CP * 4 + 2], int cap) {
    const char *p = tags ? tags : "";
    int n = 0;
    while (*p) {
        const char *q = strchr(p, ',');
        size_t len = q ? (size_t)(q - p) : strlen(p);
        char one[BB_PUB_TAG_MAX_CP * 4 + 64];
        size_t a = 0, b = len;
        int v;
        while (a < b && (p[a] == ' ' || p[a] == '\t')) a++;
        while (b > a && (p[b - 1] == ' ' || p[b - 1] == '\t')) b--;
        if (a < b && p[a] == '#') a++;
        if (b > a) {
            if (b - a >= sizeof one) return -BB_PUB_V_TAG_TOO_LONG;
            memcpy(one, p + a, b - a);
            one[b - a] = 0;
            if ((v = tag_check(one)) != BB_PUB_V_OK) return -v;
            if (out && n < cap) bbf_strlcpy(out[n], one, sizeof out[0]);
            n++;
        }
        if (!q) break;
        p = q + 1;
    }
    return n;
}
int bb_pub_caption_hashtags(const char *c) {
    const unsigned char *p = (const unsigned char *)(c ? c : "");
    int n = 0, prev_space = 1;
    if (bb_utf8_cps(c ? c : "") < 0) return 0;
    while (*p) {
        unsigned cp;
        int l = dec(p, &cp);
        if (cp == '#' && prev_space) {
            unsigned nx = 0;
            if (p[1]) dec(p + 1, &nx);
            if (p[1] && !is_tag_cp_bad(nx)) n++;
        }
        prev_space = cp <= 0x20 || cp == 0xA0 || cp == 0x3000;
        p += l;
    }
    return n;
}
char *bb_pub_publish_text(const bb_pub_fields *f) {
    char tags[BB_PUB_HASHTAG_MAX + 8][BB_PUB_TAG_MAX_CP * 4 + 2];
    int n = f ? bb_pub_tags_split(f->tags, tags, BB_PUB_HASHTAG_MAX + 8) : 0, i;
    size_t cap = (f ? strlen(f->caption) : 0) + 8 + (size_t)(n > 0 ? n : 0) * (BB_PUB_TAG_MAX_CP * 4 + 4);
    char *o = (char *)bbf_alloc(cap), *w;
    if (!o) return NULL;
    w = o;
    *w = 0;
    if (f) {
        size_t l = strlen(f->caption);
        memcpy(w, f->caption, l);
        w += l;
        if (n > 0) {
            if (l) { memcpy(w, "\n\n", 2); w += 2; }
            for (i = 0; i < n && i < BB_PUB_HASHTAG_MAX + 8; i++) w += sprintf(w, "%s#%s", i ? " " : "", tags[i]);
        }
        *w = 0;
    }
    return o;
}

/* ------------------------------------------------------------------ drafts */
int bb_pub_fields_equal(const bb_pub_fields *a, const bb_pub_fields *b) {
    int i;
    if (a->format != b->format || strcmp(a->caption, b->caption) || strcmp(a->tags, b->tags) || a->nmedia != b->nmedia) return 0;
    for (i = 0; i < a->nmedia; i++)
        if (strcmp(a->media[i].asset_id, b->media[i].asset_id) || a->media[i].asset_rev != b->media[i].asset_rev ||
            strcmp(a->media[i].asset_sha256, b->media[i].asset_sha256) || strcmp(a->media[i].file_sha256, b->media[i].file_sha256))
            return 0;
    return 1;
}

static int is_pub_doc(const cJSON *d) {
    const char *k = jstr(d, "doc_kind"), *s = jstr(d, "schema");
    const cJSON *b = cJSON_GetObjectItemCaseSensitive(d, "body");
    const char *pl = cJSON_IsObject(b) ? jstr(b, "platform") : NULL;
    return k && s && pl && !strcmp(k, BB_PUB_DOC_KIND) && !strcmp(s, BB_PUB_SCHEMA) && !strcmp(pl, BB_PUB_PLATFORM);
}

static int fields_from(const cJSON *d, bb_pub_fields *f) {
    const cJSON *b = cJSON_GetObjectItemCaseSensitive(d, "body"), *tags, *media, *m;
    const char *fmt, *cap;
    int unfit = 0, n = 0;
    size_t o = 0;
    memset(f, 0, sizeof *f);
    f->format = BB_PUB_FMT_REEL;
    if (!cJSON_IsObject(d) || !is_pub_doc(d)) return -1;
    fmt = jstr(b, "format");
    if (fmt && bb_pub_format_of(fmt) != BB_PUB_FMT_UNKNOWN) f->format = bb_pub_format_of(fmt);
    else unfit = 1;
    cap = jstr(b, "caption");
    if (cap) {
        long cps = bb_utf8_cps(cap);
        if (cps < 0 || cps > BB_PUB_CAPTION_MAX_CP || strlen(cap) >= sizeof f->caption) unfit = 1;
        else cpy(f->caption, sizeof f->caption, cap);
    } else if (cJSON_GetObjectItemCaseSensitive(b, "caption") && !cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(b, "caption"))) unfit = 1;
    tags = cJSON_GetObjectItemCaseSensitive(b, "hashtags");
    if (cJSON_IsArray(tags)) {
        cJSON_ArrayForEach(m, tags) {
            size_t l;
            if (!cJSON_IsString(m) || tag_check(m->valuestring) != BB_PUB_V_OK) { unfit = 1; continue; }
            l = strlen(m->valuestring);
            if (o + l + 2 >= sizeof f->tags) { unfit = 1; break; }
            if (o) f->tags[o++] = ',';
            memcpy(f->tags + o, m->valuestring, l);
            o += l;
            f->tags[o] = 0;
        }
    } else if (tags && !cJSON_IsNull(tags)) unfit = 1;
    media = cJSON_GetObjectItemCaseSensitive(b, "media");
    if (cJSON_IsArray(media)) {
        cJSON_ArrayForEach(m, media) {
            const char *id = jstr(m, "asset_id"), *as = jstr(m, "asset_sha256"), *fs = jstr(m, "file_sha256");
            if (n >= BB_PUB_MEDIA_MAX || !id || !bb_uuid_valid(id) || !sha_ok(as) || !sha_ok(fs) || jll(m, "asset_rev") < 1) { unfit = 1; continue; }
            cpy(f->media[n].asset_id, 37, id);
            f->media[n].asset_rev = jll(m, "asset_rev");
            cpy(f->media[n].asset_sha256, 65, as);
            cpy(f->media[n].file_sha256, 65, fs);
            n++;
        }
    } else if (media && !cJSON_IsNull(media)) unfit = 1;
    f->nmedia = n;
    return unfit ? 1 : 0;
}

int bb_pub_fields_parse(const char *data_json, bb_pub_fields *out) {
    cJSON *d = data_json ? cJSON_Parse(data_json) : NULL;
    int rc = d ? fields_from(d, out) : -1;
    cJSON_Delete(d);
    return rc;
}

void bb_pub_draft_free(bb_pub_draft *d) {
    if (d && d->data_json) { bbf_free(d->data_json); d->data_json = NULL; }
}

int bb_pub_draft_find(const char *json, const char *content_id, bb_pub_draft *out) {
    cJSON *a = json ? cJSON_Parse(json) : NULL, *e;
    memset(out, 0, sizeof *out);
    out->f.format = BB_PUB_FMT_REEL;
    if (!a || !cJSON_IsArray(a)) { cJSON_Delete(a); return -1; }
    cJSON_ArrayForEach(e, a) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(e, "data"), *l = cJSON_GetObjectItemCaseSensitive(e, "local");
        char *txt;
        int rc;
        if (!cJSON_IsObject(d) || jstr(e, "deleted_at") || !is_pub_doc(d)) continue;
        if (!jstr(d, "content_id") || !content_id || strcmp(jstr(d, "content_id"), content_id)) continue;
        out->live_count++;
        if (out->present) continue;   /* the first (oldest) live draft is shown; > 1 is reported, editing refused */
        out->present = 1;
        cpy(out->id, sizeof out->id, jstr(e, "id"));
        out->rev = jll(e, "rev");
        cpy(out->sha256, sizeof out->sha256, jstr(e, "sha256"));
        cpy(out->updated_at, sizeof out->updated_at, jstr(e, "updated_at"));
        if (cJSON_IsObject(l)) out->pending_ops = (int)jll(l, "pending_ops");
        rc = fields_from(d, &out->f);
        out->unfit = rc != 0;
        txt = cJSON_PrintUnformatted(d);
        if (txt) { out->data_json = bbf_strdup(txt); cJSON_free(txt); }
    }
    cJSON_Delete(a);
    return 0;
}

char *bb_pub_draft_build(const char *base, const char *content_id, const bb_pub_fields *f, int *why, bbf_error *err) {
    cJSON *d, *b, *tags, *media;
    char split[BB_PUB_HASHTAG_MAX + 8][BB_PUB_TAG_MAX_CP * 4 + 2];
    char *txt, *out;
    long cps;
    int n, i;
    if (why) *why = BB_PUB_V_OK;
#define REFUSE(code, st, msg) do { if (why) *why = (code); bbf_err(err, (st), "ui", msg); return NULL; } while (0)
    if (!f || !bb_uuid_valid(content_id)) REFUSE(BB_PUB_V_FORMAT, BBF_E_ARG, "invalid content id");
    if (f->format < 0 || f->format >= BB_PUB_FMT_COUNT) REFUSE(BB_PUB_V_FORMAT, BBF_E_ARG, "unknown format");
    cps = bb_utf8_cps(f->caption);
    if (cps < 0) REFUSE(BB_PUB_V_CAPTION_INVALID, BBF_E_FORMAT, "caption is not valid UTF-8 text");
    if (cps > BB_PUB_CAPTION_MAX_CP || strlen(f->caption) + 1 >= sizeof f->caption) REFUSE(BB_PUB_V_CAPTION_TOO_LONG, BBF_E_ARG, "caption over 2200 characters");
    n = bb_pub_tags_split(f->tags, split, BB_PUB_HASHTAG_MAX + 8);
    if (n < 0) REFUSE(-n, -n == BB_PUB_V_TAG_TOO_LONG ? BBF_E_ARG : BBF_E_FORMAT, "invalid hashtag");
    if (n > BB_PUB_HASHTAG_MAX) REFUSE(BB_PUB_V_TOO_MANY_TAGS, BBF_E_ARG, "more than 30 hashtags");
    if (f->nmedia < 0 || f->nmedia > BB_PUB_MEDIA_MAX) REFUSE(BB_PUB_V_MEDIA, BBF_E_ARG, "media count");
    for (i = 0; i < f->nmedia; i++)
        if (!bb_uuid_valid(f->media[i].asset_id) || f->media[i].asset_rev < 1 || !sha_ok(f->media[i].asset_sha256) || !sha_ok(f->media[i].file_sha256))
            REFUSE(BB_PUB_V_MEDIA, BBF_E_ARG, "media reference is not exact");
#undef REFUSE
    d = base ? cJSON_Parse(base) : cJSON_CreateObject();
    if (!d || !cJSON_IsObject(d)) { cJSON_Delete(d); bbf_err(err, BBF_E_FORMAT, "ui", "draft data is not an object"); return NULL; }
    if (!base) {   /* create: the immutable identity members (merge.v1 immutable_fields of document) */
        cJSON_AddStringToObject(d, "content_id", content_id);
        cJSON_AddStringToObject(d, "doc_kind", BB_PUB_DOC_KIND);
        cJSON_AddStringToObject(d, "schema", BB_PUB_SCHEMA);
        cJSON_AddNullToObject(d, "title");
    } else if (!is_pub_doc(d) || !jstr(d, "content_id") || strcmp(jstr(d, "content_id"), content_id)) {
        cJSON_Delete(d);
        bbf_err(err, BBF_E_STATE, "ui", "base document is not this content's publication draft");
        return NULL;
    }
    b = cJSON_GetObjectItemCaseSensitive(d, "body");
    if (!cJSON_IsObject(b)) {
        cJSON_DeleteItemFromObjectCaseSensitive(d, "body");
        b = cJSON_AddObjectToObject(d, "body");
    }
#define SETS(obj, k, v) do { cJSON_DeleteItemFromObjectCaseSensitive((obj), (k)); cJSON_AddStringToObject((obj), (k), (v)); } while (0)
    SETS(b, "platform", BB_PUB_PLATFORM);
    SETS(b, "format", bb_pub_format_name(f->format));
    SETS(b, "caption", f->caption);
#undef SETS
    cJSON_DeleteItemFromObjectCaseSensitive(b, "hashtags");
    tags = cJSON_AddArrayToObject(b, "hashtags");
    for (i = 0; i < n; i++) cJSON_AddItemToArray(tags, cJSON_CreateString(split[i]));
    cJSON_DeleteItemFromObjectCaseSensitive(b, "media");
    media = cJSON_AddArrayToObject(b, "media");
    for (i = 0; i < f->nmedia; i++) {
        cJSON *m = cJSON_CreateObject();
        cJSON_AddStringToObject(m, "asset_id", f->media[i].asset_id);
        cJSON_AddNumberToObject(m, "asset_rev", (double)f->media[i].asset_rev);
        cJSON_AddStringToObject(m, "asset_sha256", f->media[i].asset_sha256);
        cJSON_AddStringToObject(m, "file_sha256", f->media[i].file_sha256);
        cJSON_AddItemToArray(media, m);
    }
    txt = cJSON_PrintUnformatted(d);
    cJSON_Delete(d);
    if (!txt) { bbf_err(err, BBF_E_INTERNAL, "ui", "draft serialisation"); return NULL; }
    out = bbf_strdup(txt);
    cJSON_free(txt);
    return out;
}

/* ------------------------------------------------------------------ readiness */
static void chk(bb_pub_check *c, int id, int state, const char *what, const char *st, long long n1, long long n2) {
    c->id = id;
    c->state = state;
    snprintf(c->key, sizeof c->key, "pub.r.%s.%s", what, st);
    c->n1 = n1;
    c->n2 = n2;
}
int bb_pub_readiness(const bb_pub_inputs *in, bb_pub_check out[BB_PUB_CHK_COUNT]) {
    const bb_pub_fields *f = in->f;
    int i, nvid = 0, nimg = 0, nother = 0, missing = 0, unver = 0, bad = 0, changed = 0, ready = 1, tags, ctags, total_tags;
    long cps = 0;
    memset(out, 0, sizeof(bb_pub_check) * BB_PUB_CHK_COUNT);
    /* identity */
    if (!in->content_ok) chk(&out[0], BB_PUB_CHK_IDENTITY, BB_PUB_R_FAIL, "identity", "fail", 0, 0);
    else if (in->content_deleted) chk(&out[0], BB_PUB_CHK_IDENTITY, BB_PUB_R_FAIL, "identity", "deleted", in->content_rev, 0);
    else if (in->opened_rev > 0 && in->opened_rev != in->content_rev)
        chk(&out[0], BB_PUB_CHK_IDENTITY, BB_PUB_R_WARN, "identity", "moved", in->opened_rev, in->content_rev);
    else chk(&out[0], BB_PUB_CHK_IDENTITY, BB_PUB_R_PASS, "identity", "pass", in->content_rev, 0);
    /* format */
    if (f->format == BB_PUB_FMT_STORY) chk(&out[1], BB_PUB_CHK_FORMAT, BB_PUB_R_BLOCKED, "format", "story", 0, 0);
    else chk(&out[1], BB_PUB_CHK_FORMAT, BB_PUB_R_PASS, "format", bb_pub_format_name(f->format), 0, 0);
    /* media count / kinds */
    for (i = 0; i < f->nmedia; i++) {
        const bb_pub_asset *a = in->media[i];
        if (!a) { missing++; continue; }
        if (a->media == BB_PUB_MEDIA_VIDEO) nvid++;
        else if (a->media == BB_PUB_MEDIA_IMAGE) nimg++;
        else nother++;
        if (a->rev != f->media[i].asset_rev || strcmp(a->sha256, f->media[i].asset_sha256) || strcmp(a->file_sha256, f->media[i].file_sha256)) changed++;
        else if (a->av != BB_PUB_AV_VERIFIED) { if (a->av == BB_PUB_AV_UNCHECKED) unver++; else bad++; }
    }
    if (f->nmedia == 0) chk(&out[2], BB_PUB_CHK_MEDIA, BB_PUB_R_FAIL, "media", "none", 0, 0);
    else if (missing) chk(&out[2], BB_PUB_CHK_MEDIA, BB_PUB_R_FAIL, "media", "gone", missing, 0);
    else if (nother) chk(&out[2], BB_PUB_CHK_MEDIA, BB_PUB_R_FAIL, "media", "unsupported", nother, 0);
    else if (f->format == BB_PUB_FMT_REEL && !(f->nmedia == 1 && nvid == 1)) chk(&out[2], BB_PUB_CHK_MEDIA, BB_PUB_R_FAIL, "media", "reel", f->nmedia, 0);
    else if (f->format == BB_PUB_FMT_IMAGE && !(f->nmedia == 1 && nimg == 1)) chk(&out[2], BB_PUB_CHK_MEDIA, BB_PUB_R_FAIL, "media", "image", f->nmedia, 0);
    else if (f->format == BB_PUB_FMT_CAROUSEL && (f->nmedia < BB_PUB_CAROUSEL_MIN || f->nmedia > BB_PUB_CAROUSEL_MAX))
        chk(&out[2], BB_PUB_CHK_MEDIA, BB_PUB_R_FAIL, "media", "carousel", f->nmedia, 0);
    else if (f->format == BB_PUB_FMT_STORY && f->nmedia != 1) chk(&out[2], BB_PUB_CHK_MEDIA, BB_PUB_R_FAIL, "media", "story", f->nmedia, 0);
    else chk(&out[2], BB_PUB_CHK_MEDIA, BB_PUB_R_PASS, "media", "pass", f->nmedia, 0);
    /* verification */
    if (f->nmedia == 0 || missing) chk(&out[3], BB_PUB_CHK_VERIFIED, BB_PUB_R_FAIL, "verified", "none", 0, 0);
    else if (changed) chk(&out[3], BB_PUB_CHK_VERIFIED, BB_PUB_R_FAIL, "verified", "changed", changed, 0);
    else if (bad) chk(&out[3], BB_PUB_CHK_VERIFIED, BB_PUB_R_FAIL, "verified", "fail", bad, 0);
    else if (unver) chk(&out[3], BB_PUB_CHK_VERIFIED, BB_PUB_R_FAIL, "verified", "unchecked", unver, 0);
    else chk(&out[3], BB_PUB_CHK_VERIFIED, BB_PUB_R_PASS, "verified", "pass", f->nmedia, 0);
    /* caption + hashtags (published text) */
    tags = bb_pub_tags_split(f->tags, NULL, 0);
    ctags = bb_pub_caption_hashtags(f->caption);
    total_tags = (tags > 0 ? tags : 0) + ctags;
    {
        char *t = bb_pub_publish_text(f);
        cps = t ? bb_utf8_cps(t) : -1;
        bbf_free(t);
    }
    if (cps < 0 || tags < 0) chk(&out[4], BB_PUB_CHK_CAPTION, BB_PUB_R_FAIL, "caption", "invalid", 0, 0);
    else if (cps > BB_PUB_CAPTION_MAX_CP) chk(&out[4], BB_PUB_CHK_CAPTION, BB_PUB_R_FAIL, "caption", "long", cps, BB_PUB_CAPTION_MAX_CP);
    else if (total_tags > BB_PUB_HASHTAG_MAX) chk(&out[4], BB_PUB_CHK_CAPTION, BB_PUB_R_FAIL, "caption", "tags", total_tags, BB_PUB_HASHTAG_MAX);
    else if (cps == 0) chk(&out[4], BB_PUB_CHK_CAPTION, BB_PUB_R_WARN, "caption", "empty", 0, BB_PUB_CAPTION_MAX_CP);
    else chk(&out[4], BB_PUB_CHK_CAPTION, BB_PUB_R_PASS, "caption", "pass", cps, total_tags);
    /* draft persistence */
    if (in->unfit) chk(&out[5], BB_PUB_CHK_DRAFT, BB_PUB_R_FAIL, "draft", "unfit", in->draft_rev, 0);
    else if (in->draft_stale) chk(&out[5], BB_PUB_CHK_DRAFT, BB_PUB_R_FAIL, "draft", "stale", in->draft_rev, 0);
    else if (in->draft_failed) chk(&out[5], BB_PUB_CHK_DRAFT, BB_PUB_R_FAIL, "draft", "refused", in->draft_rev, 0);
    else if (!in->draft_present) chk(&out[5], BB_PUB_CHK_DRAFT, BB_PUB_R_FAIL, "draft", "none", 0, 0);
    else if (in->dirty) chk(&out[5], BB_PUB_CHK_DRAFT, BB_PUB_R_WARN, "draft", "dirty", in->draft_rev, 0);
    else chk(&out[5], BB_PUB_CHK_DRAFT, BB_PUB_R_PASS, "draft", "pass", in->draft_rev, 0);
    /* approval: informational for the manual path (stage policy decides it; the composer never approves) */
    if (in->content_stage && !strcmp(in->content_stage, "approved")) chk(&out[6], BB_PUB_CHK_APPROVAL, BB_PUB_R_PASS, "approval", "pass", in->content_rev, 0);
    else chk(&out[6], BB_PUB_CHK_APPROVAL, BB_PUB_R_WARN, "approval", "needed", in->content_rev, 0);
    /* live provider rows: never simulated */
    chk(&out[7], BB_PUB_CHK_ACCOUNT, BB_PUB_R_BLOCKED, "account", "blocked", 0, 0);
    chk(&out[8], BB_PUB_CHK_LIVE, BB_PUB_R_BLOCKED, "live", "blocked", 0, 0);
    for (i = 0; i <= BB_PUB_CHK_DRAFT; i++)
        if (out[i].state == BB_PUB_R_FAIL || out[i].state == BB_PUB_R_BLOCKED) ready = 0;
    if (out[BB_PUB_CHK_DRAFT].state == BB_PUB_R_WARN) ready = 0;   /* the manual text comes from a saved draft */
    return ready;
}

/* ------------------------------------------------------------------ QA-M1 duplicates and PUB-F01 paragraphs */
static int scope_of(const bb_content_service *s, bbf_scope *sc, bbf_error *err);
static int content_live(bbf_store *st, const bbf_scope *sc, const char *content_id, bbf_error *err);
static int is_pub_doc(const cJSON *d);
static void excerpt_of(const char *t, char *out, size_t cap) {
    size_t k = 0, n = t ? strlen(t) : 0;
    if (!cap) return;
    if (n > cap - 4) {
        k = cap - 4;
        while (k > 0 && ((unsigned char)t[k] & 0xC0) == 0x80) k--;   /* never cut a code point */
        memcpy(out, t, k);
        memcpy(out + k, "\xE2\x80\xA6", 4);
    } else cpy(out, cap, t);
    for (k = 0; out[k]; k++) if (out[k] == '\n' || out[k] == '\r') out[k] = ' ';
}
int bb_pub_drafts_of(const char *json, const char *content_id, bb_pub_draft_ref *out, int cap) {
    cJSON *a = json ? cJSON_Parse(json) : NULL, *e;
    int n = 0;
    if (!a || !cJSON_IsArray(a)) { cJSON_Delete(a); return -1; }
    cJSON_ArrayForEach(e, a) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(e, "data");
        bb_pub_fields f;
        if (!cJSON_IsObject(d) || jstr(e, "deleted_at") || !is_pub_doc(d)) continue;
        if (!jstr(d, "content_id") || !content_id || strcmp(jstr(d, "content_id"), content_id)) continue;
        if (n < cap && out) {
            bb_pub_draft_ref *r = &out[n];
            memset(r, 0, sizeof *r);
            cpy(r->id, sizeof r->id, jstr(e, "id"));
            r->rev = jll(e, "rev");
            cpy(r->sha256, sizeof r->sha256, jstr(e, "sha256"));
            cpy(r->updated_at, sizeof r->updated_at, jstr(e, "updated_at"));
            memset(&f, 0, sizeof f);
            if (fields_from(d, &f) >= 0) { excerpt_of(f.caption, r->excerpt, sizeof r->excerpt); r->nmedia = f.nmedia; r->format = f.format; }
            else r->format = BB_PUB_FMT_UNKNOWN;
        }
        n++;
    }
    cJSON_Delete(a);
    return n;
}
int bb_pub_draft_resolve(const bb_content_service *s, const char *content_id, const char *keep_id, const bb_pub_draft_ref *seen,
                         int nseen, bbf_error *err) {
    bbf_scope sc;
    bbf_store *st;
    bb_pub_draft_ref *now = NULL;
    char *j, op[37];
    const char *blk;
    int rc, n, i, k, kept = 0;
    if ((rc = scope_of(s, &sc, err))) return rc;
    st = (bbf_store *)s->store;
    if ((blk = bb_pub_write_block(s)) != NULL) return bbf_err(err, BBF_E_FORBIDDEN, "ui", "publication drafts: %s", blk);
    /* PH07-PUB-INT01: no cap on the choices; every live draft the user saw takes part (the list is never truncated) */
    if (!bb_uuid_valid(content_id) || !bb_uuid_valid(keep_id) || !seen || nseen < 2)
        return bbf_err(err, BBF_E_ARG, "ui", "resolution needs the content, the kept draft and the drafts the user saw");
    for (i = 0; i < nseen; i++) if (!strcmp(seen[i].id, keep_id)) kept = 1;
    if (!kept) return bbf_err(err, BBF_E_ARG, "ui", "the kept draft is not one of those shown");
    if ((rc = bbf_tx_begin(st, err)) != BBF_OK) return rc;
    /* re-read inside the transaction: exactly the drafts the user saw, each at the revision shown */
    if (!(j = bbf_entity_list_json(st, &sc, "document", 0, err))) rc = err && err->code ? err->code : BBF_E_IO;
    else {
        n = bb_pub_drafts_of(j, content_id, NULL, 0);
        if (n != nseen) rc = bbf_err(err, BBF_E_CONFLICT, "ui", "the drafts changed since they were shown");
        else if (!(now = (bb_pub_draft_ref *)bbf_alloc(sizeof *now * (size_t)n))) rc = bbf_err(err, BBF_E_INTERNAL, "ui", "out of memory");
        else if (bb_pub_drafts_of(j, content_id, now, n) != n) rc = bbf_err(err, BBF_E_CONFLICT, "ui", "the drafts changed since they were shown");
        bbf_free(j);
        for (i = 0; !rc && i < n; i++) {
            int same = 0;
            for (k = 0; k < nseen; k++)
                if (!strcmp(now[i].id, seen[k].id) && now[i].rev == seen[k].rev && !strcmp(now[i].sha256, seen[k].sha256)) same = 1;
            if (!same) rc = bbf_err(err, BBF_E_CONFLICT, "ui", "the drafts changed since they were shown");
        }
    }
    bbf_free(now);
    for (i = 0; !rc && i < nseen; i++) {
        if (!strcmp(seen[i].id, keep_id)) continue;
        rc = bbf_entity_delete(st, &sc, "document", seen[i].id, (int64_t)seen[i].rev, seen[i].sha256, op, err);
    }
    if (rc) { bbf_tx_rollback(st); return rc; }
    return bbf_tx_commit(st, err);
}

int bb_pub_paragraphs(const char *text, bb_pub_para *out, int cap) {
    int n = 0, off = 0, i;
    if (!text || cap < 1) return 0;
    for (i = 0;; i++) {
        if (text[i] == '\n' || text[i] == 0) {
            if (n < cap) { out[n].off = off; out[n].len = i - off; n++; }
            if (!text[i] || n >= cap) break;
            off = i + 1;
        }
    }
    return n;
}

int bb_pub_hashtag_units(const char *p, int len, bb_pub_para *out, int cap) {
    int i = 0, n = 0;
    if (!p || len <= 0 || cap < 1) return 0;
    while (i < len) {
        int st;
        while (i < len && (p[i] == ' ' || p[i] == '\t')) i++;
        if (i >= len) break;
        if (p[i] != '#') return 0;                       /* any other word: not a hashtag paragraph */
        st = i;
        while (i < len && p[i] != ' ' && p[i] != '\t') i++;
        if (i - st < 2) return 0;                        /* a lone '#' is text */
        if (n >= cap) return 0;                          /* more units than the caller can lay out: one paragraph */
        out[n].off = st;
        out[n].len = i - st;
        n++;
    }
    return n;
}

/* ------------------------------------------------------------------ service */
static int content_live(bbf_store *st, const bbf_scope *sc, const char *content_id, bbf_error *err);
static int scope_of(const bb_content_service *s, bbf_scope *sc, bbf_error *err) {
    memset(sc, 0, sizeof *sc);
    if (!s || !s->available || !s->store) return bbf_err(err, BBF_E_UNAVAILABLE, "ui", "no open workspace");
    cpy(sc->workspace_id, sizeof sc->workspace_id, s->workspace_id);
    cpy(sc->brand_id, sizeof sc->brand_id, s->brand_id);
    return BBF_OK;
}
const char *bb_pub_write_block(const bb_content_service *s) {
    char ls[24];
    int uns = 0, con = 0;
    bbf_error e;
    memset(&e, 0, sizeof e);
    if (!s || !s->available) return "pub.ro.no_workspace";
    if (bb_content_sync_state(s, ls, &uns, &con, &e) != BBF_OK) return "pub.ro.unknown";
    if (!strcmp(ls, "local")) return NULL;
    if (!strcmp(ls, "linked")) return "pub.ro.linked";
    return "pub.ro.unknown";   /* paused, unlinking, unknown: fail closed */
}
int bb_pub_recovery_scan(const bb_content_service *s, int max_rows, int *out_examined, bbf_error *err) {
    bbf_scope sc;
    int rc;
    if (out_examined) *out_examined = 0;
    if ((rc = scope_of(s, &sc, err))) return rc;
    return bb_stg_pub_recovery_scan((bbf_store *)s->store, &sc, max_rows, out_examined, err);
}
char *bb_pub_recovery_json(const bb_content_service *s, bbf_error *err) {
    bbf_scope sc;
    if (scope_of(s, &sc, err)) return NULL;
    return bb_stg_pub_recovery_json((bbf_store *)s->store, &sc, err);
}
int bb_pub_unresolved_of(const bb_content_service *s, const char *content_id, bb_pub_unresolved *out, int cap, bbf_error *err) {
    bbf_scope sc;
    char *j;
    cJSON *a, *e;
    int n = 0;
    if (scope_of(s, &sc, err)) return -1;
    if (!(j = bb_stg_pub_unresolved_json((bbf_store *)s->store, &sc, err))) return -1;
    a = cJSON_Parse(j);
    bbf_free(j);
    if (!cJSON_IsArray(a)) { cJSON_Delete(a); bbf_err(err, BBF_E_FORMAT, "ui", "unresolved list"); return -1; }
    cJSON_ArrayForEach(e, a) {
        const char *cid = jstr(e, "content_id"), *id = jstr(e, "asset_id");
        if (!id || (content_id && (!cid || strcmp(cid, content_id)))) continue;
        if (out && n < cap) {
            cpy(out[n].asset_id, sizeof out[n].asset_id, id);
            cpy(out[n].name, sizeof out[n].name, jstr(e, "display_name") ? jstr(e, "display_name") : id);
        }
        n++;
    }
    cJSON_Delete(a);
    return n;
}
int bb_pub_asset_resolve(const bb_content_service *s, const char *asset_id, int choice, bbf_error *err) {
    bbf_scope sc;
    int rc;
    if ((rc = scope_of(s, &sc, err))) return rc;
    return bb_stg_pub_resolve_asset((bbf_store *)s->store, &sc, asset_id,
                                    choice == BB_PUB_RESOLVE_LOCAL ? BB_STG_PUB_RESOLVE_LOCAL : choice == BB_PUB_RESOLVE_SHARED ? BB_STG_PUB_RESOLVE_SHARED : 0, err);
}
char *bb_pub_doc_list_json(const bb_content_service *s, bbf_error *err) {
    bbf_scope sc;
    if (scope_of(s, &sc, err)) return NULL;
    return bbf_entity_list_json((bbf_store *)s->store, &sc, "document", 0, err);
}
char *bb_pub_asset_list_json(const bb_content_service *s, bbf_error *err) {
    bbf_scope sc;
    if (scope_of(s, &sc, err)) return NULL;
    return bbf_entity_list_json((bbf_store *)s->store, &sc, "asset", 0, err);
}
int bb_pub_draft_save(const bb_content_service *s, const char *draft_id, long long base_rev, const char *base_sha256,
                      const char *data_json, char out_id[37], long long *new_rev, char new_sha[65], bbf_error *err) {
    bbf_scope sc;
    bbf_rev_ref ref;
    char op[37], nid[37];
    const char *blk;
    int rc;
    if (out_id) out_id[0] = 0;
    if (new_rev) *new_rev = 0;
    if (new_sha) new_sha[0] = 0;
    if ((rc = scope_of(s, &sc, err))) return rc;
    if ((blk = bb_pub_write_block(s)) != NULL) return bbf_err(err, BBF_E_FORBIDDEN, "ui", "publication drafts: %s", blk);
    if (!data_json) return bbf_err(err, BBF_E_ARG, "ui", "no data");
    {   /* the draft's content item: live and in scope (storage repeats this inside the write, bb_stg_policy) */
        cJSON *d = cJSON_Parse(data_json);
        char cid[37];
        cpy(cid, sizeof cid, cJSON_IsObject(d) ? jstr(d, "content_id") : NULL);
        cJSON_Delete(d);
        if ((rc = content_live((bbf_store *)s->store, &sc, cid, err)) != BBF_OK) return rc;
    }
    BBF_STRUCT_INIT_HEADER(ref, bbf_rev_ref, 1);
    nid[0] = 0;
    if (base_rev <= 0) rc = bbf_entity_create((bbf_store *)s->store, &sc, "document", NULL, data_json, nid, &ref, op, err);
    else {
        if (!bb_uuid_valid(draft_id) || !sha_ok(base_sha256)) return bbf_err(err, BBF_E_ARG, "ui", "no exact base revision");
        rc = bbf_entity_update((bbf_store *)s->store, &sc, "document", draft_id, (int64_t)base_rev, base_sha256, data_json, &ref, op, err);
        cpy(nid, sizeof nid, draft_id);
    }
    if (rc == BBF_OK) {
        if (out_id) cpy(out_id, 37, nid);
        if (new_rev) *new_rev = (long long)ref.rev;
        if (new_sha) cpy(new_sha, 65, ref.sha256);
    }
    return rc;
}
int bb_pub_autosave(const bb_content_service *s, const char *draft_id, long long base_rev, const char *base_sha256,
                    const char *data_json, bbf_error *err) {
    bbf_scope sc;
    const char *blk;
    int rc;
    if ((rc = scope_of(s, &sc, err))) return rc;
    if ((blk = bb_pub_write_block(s)) != NULL) return bbf_err(err, BBF_E_FORBIDDEN, "ui", "publication drafts: %s", blk);
    if (!bb_uuid_valid(draft_id) || base_rev < 1 || !sha_ok(base_sha256)) return bbf_err(err, BBF_E_ARG, "ui", "autosave needs a saved draft");
    return bbf_autosave_save((bbf_store *)s->store, &sc, "document", draft_id, (int64_t)base_rev, base_sha256, data_json, err);
}
void bb_pub_autosave_free(bb_pub_autosave_rec *r) {
    if (r && r->data_json) { bbf_free(r->data_json); r->data_json = NULL; }
}
int bb_pub_autosave_find(const bb_content_service *s, const char *draft_id, bb_pub_autosave_rec *out, bbf_error *err) {
    bbf_scope sc;
    char *j;
    cJSON *a, *e;
    int rc;
    memset(out, 0, sizeof *out);
    if ((rc = scope_of(s, &sc, err))) return rc;
    if (!bb_uuid_valid(draft_id)) return BBF_OK;
    if (!(j = bbf_autosave_list_json((bbf_store *)s->store, &sc, err))) return err && err->code ? err->code : BBF_E_IO;
    a = cJSON_Parse(j);
    bbf_free(j);
    if (!cJSON_IsArray(a)) { cJSON_Delete(a); return bbf_err(err, BBF_E_FORMAT, "ui", "autosave list"); }
    cJSON_ArrayForEach(e, a) {
        const cJSON *d = cJSON_GetObjectItemCaseSensitive(e, "data"), *st = cJSON_GetObjectItemCaseSensitive(e, "stale");
        char *t;
        if (!jstr(e, "kind") || strcmp(jstr(e, "kind"), "document") || !jstr(e, "id") || strcmp(jstr(e, "id"), draft_id)) continue;
        out->present = 1;
        out->stale = cJSON_IsTrue(st);
        out->base_rev = jll(e, "base_rev");
        cpy(out->base_sha256, sizeof out->base_sha256, jstr(e, "base_sha256"));
        out->updated_ms = jll(e, "updated_ms");
        if (cJSON_IsObject(d) && (t = cJSON_PrintUnformatted(d)) != NULL) { out->data_json = bbf_strdup(t); cJSON_free(t); }
        break;
    }
    cJSON_Delete(a);
    return BBF_OK;
}
int bb_pub_autosave_discard(const bb_content_service *s, const char *draft_id, bbf_error *err) {
    bbf_scope sc;
    int rc;
    if ((rc = scope_of(s, &sc, err))) return rc;
    if (!bb_uuid_valid(draft_id)) return bbf_err(err, BBF_E_ARG, "ui", "invalid draft id");
    return bbf_autosave_discard((bbf_store *)s->store, &sc, "document", draft_id, err);
}

int bb_pub_asset_verify(const bb_content_service *s, bb_pub_asset *a, int deep, bbf_error *err) {
    bbf_scope sc;
    char st[16], *j;
    cJSON *o;
    int rc;
    if (!a) return bbf_err(err, BBF_E_ARG, "ui", "no asset");
    a->path[0] = 0;
    if ((rc = scope_of(s, &sc, err))) { a->av = BB_PUB_AV_ERROR; return rc; }
    if (!(j = bbf_asset_get_json((bbf_store *)s->store, &sc, a->id, err))) {
        a->av = err && err->code == BBF_E_NOT_FOUND ? BB_PUB_AV_NO_LOCAL : BB_PUB_AV_ERROR;
        return a->av == BB_PUB_AV_NO_LOCAL ? BBF_OK : (err && err->code ? err->code : BBF_E_IO);
    }
    o = cJSON_Parse(j);
    bbf_free(j);
    if (!cJSON_IsObject(o)) { cJSON_Delete(o); a->av = BB_PUB_AV_ERROR; return bbf_err(err, BBF_E_FORMAT, "ui", "asset record"); }
    cpy(a->path, sizeof a->path, jstr(o, "path"));
    if (!jstr(o, "content_id") || strcmp(jstr(o, "content_id"), "") == 0) { /* registry row of no content: not this content's */ }
    {
        const char *rsha = jstr(o, "sha256");
        if (!rsha || strcmp(rsha, a->file_sha256)) { cJSON_Delete(o); a->av = BB_PUB_AV_FINGERPRINT; return BBF_OK; }
    }
    cJSON_Delete(o);
    st[0] = 0;
    rc = bbf_asset_check((bbf_store *)s->store, &sc, a->id, deep ? 1 : 0, st, err);
    if (rc == BBF_E_FORBIDDEN) { a->av = BB_PUB_AV_REFUSED; return BBF_OK; }
    if (rc != BBF_OK) { a->av = BB_PUB_AV_ERROR; return rc; }
    if (!strcmp(st, BBF_ASSET_OK)) a->av = deep ? BB_PUB_AV_VERIFIED : BB_PUB_AV_UNCHECKED;
    else if (!strcmp(st, BBF_ASSET_MISSING)) a->av = BB_PUB_AV_MISSING;
    else if (!strcmp(st, BBF_ASSET_MISMATCH)) a->av = BB_PUB_AV_MISMATCH;
    else if (!strcmp(st, BBF_ASSET_STALE)) a->av = BB_PUB_AV_STALE;
    else a->av = BB_PUB_AV_ERROR;
    return BBF_OK;
}

static const char *base_name(const char *p) {
    const char *b = p, *q;
    for (q = p; q && *q; q++) if (*q == '/' || *q == '\\') b = q + 1;
    return b;
}
/* ---- QA-B2 fault injection (BBF_FAULT_INJECTION test builds only; compiled out of every artifact). INT01: the attach is
 * one storage operation, so its injection points live in storage (bb_stg_pub_test_fail_at); this forwards to them */
void bb_pub_test_fail_at(const char *point) { bb_stg_pub_test_fail_at(point); }

/* the content item a publication record binds: live, in this scope; else the refusal (nothing is written) */
static int content_live(bbf_store *st, const bbf_scope *sc, const char *content_id, bbf_error *err) {
    char *j;
    cJSON *o;
    int rc = BBF_OK;
    if (!bb_uuid_valid(content_id)) return bbf_err(err, BBF_E_ARG, "ui", "invalid content identity");
    if (!(j = bbf_entity_get_json(st, sc, "content_item", content_id, err))) return err && err->code ? err->code : BBF_E_NOT_FOUND;
    o = cJSON_Parse(j);
    bbf_free(j);
    if (!cJSON_IsObject(o) || !jstr(o, "id") || strcmp(jstr(o, "id"), content_id)) rc = bbf_err(err, BBF_E_FORMAT, "ui", "content identity");
    else if (jstr(o, "deleted_at")) rc = bbf_err(err, BBF_E_STATE, "ui", "publication_content_deleted: the content item is deleted");
    cJSON_Delete(o);
    return rc;
}

int bb_pub_attach_export(const bb_content_service *s, const char *content_id, const char *kind, const char *path,
                         char out_id[37], int *out_existing, bbf_error *err) {
    bbf_scope sc;
    bbf_store *st;
    const char *blk, *mime;
    int rc, existing = 0;
    if (out_id) out_id[0] = 0;
    if (out_existing) *out_existing = 0;
    if ((rc = scope_of(s, &sc, err))) return rc;
    st = (bbf_store *)s->store;
    if ((blk = bb_pub_write_block(s)) != NULL) return bbf_err(err, BBF_E_FORBIDDEN, "ui", "attach export: %s", blk);
    if (!bb_uuid_valid(content_id) || !kind || (strcmp(kind, "video") && strcmp(kind, "image")) || !path || !*path)
        return bbf_err(err, BBF_E_ARG, "ui", "attach export: content, kind (video|image) and a local path are required");
    if (bb_utf8_cps(base_name(path)) < 1 || bb_utf8_cps(base_name(path)) > 255) return bbf_err(err, BBF_E_ARG, "ui", "file name");
    /* 0. the content item: live, of this brand (deleted / other scope / unknown are refused before anything is read) */
    if ((rc = content_live(st, &sc, content_id, err))) return rc;
    mime = ext_is(path, ".mp4") || ext_is(path, ".m4v") ? "video/mp4" : ext_is(path, ".mov") ? "video/quicktime" :
           ext_is(path, ".png") ? "image/png" : (ext_is(path, ".jpg") || ext_is(path, ".jpeg")) ? "image/jpeg" : NULL;
    /* PH07-PUB-INT01: the dedicated, idempotent publication attach is ONE storage operation (bb_storage_pub.h): the file
     * is fingerprinted outside the workspace write lock, then registry row + ownership marker + asset entity with the
     * same id (AssetData: fingerprint only, never the path) are written in one short transaction after the file identity
     * is re-verified; all or nothing, also on a crash. bbf_asset_register keeps its admitted v1.1.0 semantics. */
    rc = bb_stg_pub_attach(st, &sc, content_id, kind, path, base_name(path), mime, out_id, &existing, err);
    if (rc) { if (out_id) out_id[0] = 0; return rc; }
    if (out_existing) *out_existing = existing;
    return BBF_OK;
}
