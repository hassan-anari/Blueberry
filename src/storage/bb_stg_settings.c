/* C-STORAGE app-scope settings persistence (bbf_settings.h): <user_root>/settings.json, versioned schema, atomic writes.
 *
 * Document: {"schema":1,"appearance":{"mode":"system|dark|light","locale":"fa|en","dark":{palette},"light":{palette}},
 *            "values":{"<key>":"<utf-8 string>",...}}
 * Rules (THEME_AND_BRANDING, SET-01): defaults are Mode System (resolver falls back to Dark), locale fa (Persian
 * operational default, FEATURE_INVENTORY BB-SUB-002), Dark/Light palettes independent, default values from
 * docs/design/DESIGN_TOKENS.json themes.{dark,light}. A missing, corrupt, unknown-version or partially invalid file never
 * crashes and is never rewritten on read. get_appearance reports *fell_back (v1.1.0 r3, F-19): 0 stored values,
 * 1 first-run defaults (no file / no appearance saved), 2 corrupt-file recovery (unreadable, invalid, newer schema, or
 * an invalid saved field) with safe defaults for the bad fields. The user's
 * file is replaced only by an explicit set_*; before replacing a corrupt or newer-schema file a copy is preserved beside
 * it (settings.json.corrupt-<ms> / settings.json.schema<N>-<ms>). Appearance never touches app id, data paths, package
 * ids, trust keys or update source (none of those live here). Contrast validation is B's resolver (bbf_settings.h).
 * Workspace-scope settings live in the workspace database (bbf_ws_setting_*).
 * ui.* keys (B REQ-5 schema, INTEGRATION_ENABLEMENT.md): app scope, values <= 256 bytes of printable UTF-8. Storage
 * validates syntax only: the known keys accept exactly their listed values (set refuses anything else with BBF_E_ARG;
 * get returns the caller's default for a stored value that is not valid, e.g. a hand-edited file); unknown ui.* keys
 * are stored and preserved as given. Storage never interprets them (B resolves defaults such as ui.calendar by locale
 * and ui.route against the frozen registry).
 * Provenance: PR #9 bbf_app.h small atomic user/settings.json @ e078bf7, generalised to a versioned schema. JSON is
 * parsed with SQLite JSON1 on a private in-memory connection (no second JSON parser in storage). */
#include "bb_stg_internal.h"
#include "bbf/bbf_settings.h"
#include <string.h>

#define SETTINGS_FILE "settings.json"
#define SETTINGS_MAX_BYTES (256 * 1024)

struct bbf_settings {
    char path[BB_STG_PATH_MAX];
    sqlite3 *mem;          /* JSON evaluation only; never touches disk */
    char *doc;             /* last valid document text, or NULL */
    int doc_state;         /* 0 missing, 1 valid, 2 corrupt, 3 newer schema */
    int doc_schema;
};

static const char *const ROLE[7] = { "background", "surface", "elevated", "border", "accent", "text_primary", "text_secondary" };
/* DESIGN_TOKENS.json themes.dark / themes.light: background, surface, elevated, border, accent, text, textSecondary */
static const char *const DEF_DARK[7] = { "#141413", "#1B1B19", "#232320", "#34332F", "#C9C3A3", "#F2F0EA", "#B7B3A8" };
static const char *const DEF_LIGHT[7] = { "#F3F2EF", "#FAFAF8", "#E9E8E4", "#DAD9D4", "#292824", "#222220", "#64635D" };

static char *role_field(bbf_palette *p, int i) {
    switch (i) {
    case 0: return p->background; case 1: return p->surface; case 2: return p->elevated; case 3: return p->border;
    case 4: return p->accent; case 5: return p->text_primary; default: return p->text_secondary;
    }
}
static const char *role_cfield(const bbf_palette *p, int i) { return role_field((bbf_palette *)(void *)p, i); }

static int hex_ok(const char *c) {
    int i;
    if (!c || c[0] != '#' || strlen(c) != 7) return 0;
    for (i = 1; i < 7; i++) if (!((c[i] >= '0' && c[i] <= '9') || (c[i] >= 'a' && c[i] <= 'f') || (c[i] >= 'A' && c[i] <= 'F'))) return 0;
    return 1;
}
static int key_ok(const char *k) {
    size_t i, n = k ? strlen(k) : 0;
    if (n < 1 || n > 128) return 0;
    for (i = 0; i < n; i++) if (!((k[i] >= 'a' && k[i] <= 'z') || (k[i] >= '0' && k[i] <= '9') || k[i] == '.' || k[i] == '_' || k[i] == '-')) return 0;
    return 1;
}

/* ui.* (B REQ-5): returns 1 when value is acceptable for key. Non-ui keys: always 1 (generic 4096-byte rule). */
static int utf8_printable(const char *v) {
    const unsigned char *p = (const unsigned char *)v;
    while (*p) {
        if (*p < 0x20 || *p == 0x7f) return 0;
        if (*p < 0x80) { p++; continue; }
        {
            int n = (*p & 0xe0) == 0xc0 ? 1 : (*p & 0xf0) == 0xe0 ? 2 : (*p & 0xf8) == 0xf0 ? 3 : -1, i;
            if (n < 0 || (n == 1 && *p < 0xc2) || *p > 0xf4) return 0;
            for (i = 1; i <= n; i++) if ((p[i] & 0xc0) != 0x80) return 0;
            p += n + 1;
        }
    }
    return 1;
}
static int one_of(const char *v, const char *const *set) {
    for (; *set; set++) if (!strcmp(v, *set)) return 1;
    return 0;
}
static int ui_value_ok(const char *key, const char *v) {
    static const char *const DIGITS[] = { "follow", "latin", "persian", NULL };
    static const char *const CAL[] = { "jalali", "gregorian", NULL };
    static const char *const BIT[] = { "0", "1", NULL };
    if (strncmp(key, "ui.", 3) != 0) return 1;
    if (!v || strlen(v) > 256 || !utf8_printable(v)) return 0;
    if (!strcmp(key, "ui.digits")) return one_of(v, DIGITS);
    if (!strcmp(key, "ui.calendar")) return one_of(v, CAL);
    if (!strcmp(key, "ui.reduce_motion") || !strcmp(key, "ui.sidebar_collapsed")) return one_of(v, BIT);
    if (!strcmp(key, "ui.route")) {
        /* "" (no route) or bb-route/1|<fa|en>|<path>, path starting with '/' and holding no further '|' */
        const char *p;
        if (!v[0]) return 1;
        if (strncmp(v, "bb-route/1|", 11) != 0) return 0;
        p = v + 11;
        if (strncmp(p, "fa|", 3) != 0 && strncmp(p, "en|", 3) != 0) return 0;
        p += 3;
        return p[0] == '/' && strchr(p, '|') == NULL;
    }
    return 1;   /* unknown ui.* key: stored and preserved as given (forward compatibility) */
}

static void default_palette(bbf_palette *p, int dark) {
    int i;
    BBF_STRUCT_INIT_HEADER(*p, bbf_palette, 1);
    bbf_strlcpy(p->preset, "default", sizeof p->preset);
    for (i = 0; i < 7; i++) bbf_strlcpy(role_field(p, i), dark ? DEF_DARK[i] : DEF_LIGHT[i], 8);
}

static char *jget(bbf_settings *s, const char *path) {
    return s->doc ? bb_stg_query_json(s->mem, "SELECT json_extract(?1, ?2)", "ss", s->doc, path) : NULL;
}
static int jget_exists(bbf_settings *s, const char *path) {
    char *t = s->doc ? bb_stg_query_json(s->mem, "SELECT json_type(?1, ?2)", "ss", s->doc, path) : NULL;
    int r = t != NULL;
    bbf_free(t);
    return r;
}
static int jtype_is(bbf_settings *s, const char *path, const char *type) {
    char *t = s->doc ? bb_stg_query_json(s->mem, "SELECT json_type(?1, ?2)", "ss", s->doc, path) : NULL;
    int r = t && !strcmp(t, type);
    bbf_free(t);
    return r;
}

static void load(bbf_settings *s) {
    char *data = NULL;
    size_t n = 0;
    int rc;
    bbf_free(s->doc);
    s->doc = NULL;
    s->doc_state = 0;
    s->doc_schema = 0;
    rc = bb_stg_read_file(s->path, &data, &n, SETTINGS_MAX_BYTES);
    if (rc == BBF_E_NOT_FOUND) return;
    if (rc) { bbf_free(data); s->doc_state = 2; return; }
    {
        int ok = 0;
        sqlite3_stmt *st = bb_stg_prep(s->mem, "SELECT json_valid(?1) AND json_type(?1)='object' AND json_type(?1,'$.schema')='integer',"
                                               " json_extract(?1,'$.schema')", "s", data);
        if (st && sqlite3_step(st) == SQLITE_ROW) { ok = sqlite3_column_int(st, 0); s->doc_schema = sqlite3_column_int(st, 1); }
        sqlite3_finalize(st);
        if (!ok) { bbf_free(data); s->doc_state = 2; return; }
    }
    if (s->doc_schema != BBF_SETTINGS_SCHEMA) { bbf_free(data); s->doc_state = s->doc_schema > BBF_SETTINGS_SCHEMA ? 3 : 2; return; }
    s->doc = data;
    s->doc_state = 1;
}

/* F-34: bbf_write_file_atomic writes "settings.json.<pid>-<n>.tmp" (contract v1.2.0). Remove only certain orphans
 * (bb_stg_tmp_orphan: the writing process is gone, or a legacy "settings.json.tmp" older than the legacy age); a
 * temp of a live writer (another process or thread saving right now) is never touched, so its rename still lands. */
typedef struct orphan_ctx { const char *dir; int n; } orphan_ctx;
static void orphan_one(const char *name, int is_dir, void *u) {
    orphan_ctx *c = (orphan_ctx *)u;
    char p[BB_STG_PATH_MAX];
    if (is_dir || !bb_stg_tmp_orphan(c->dir, name, SETTINGS_FILE)) return;
    if (bb_stg_join(p, sizeof p, c->dir, name) == BBF_OK && bb_stg_remove(p) == BBF_OK) c->n++;
}
static int sweep_orphans(const char *user_root) {
    orphan_ctx c;
    c.dir = user_root;
    c.n = 0;
    if (bb_stg_exists(user_root) == 2) bb_stg_list_dir(user_root, orphan_one, &c);
    return c.n;
}

bbf_settings *bbf_settings_open(const char *user_root, bbf_error *err) {
    bbf_settings *s;
    if (!user_root || !user_root[0]) { bbf_err(err, BBF_E_ARG, "settings", "user_root is required"); return NULL; }
    if (sqlite3_initialize() != SQLITE_OK) { bbf_err(err, BBF_E_DB, "settings", "SQLite initialisation failed"); return NULL; }
    s = (bbf_settings *)bbf_alloc(sizeof *s);
    if (!s) { bbf_err(err, BBF_E_INTERNAL, "settings", "out of memory"); return NULL; }
    memset(s, 0, sizeof *s);
    if (bb_stg_join(s->path, sizeof s->path, user_root, SETTINGS_FILE)) { bbf_err(err, BBF_E_ARG, "settings", "path too long"); bbf_free(s); return NULL; }
    if (sqlite3_open_v2(":memory:", &s->mem, SQLITE_OPEN_READWRITE | SQLITE_OPEN_MEMORY | SQLITE_OPEN_NOMUTEX, NULL) != SQLITE_OK) {
        sqlite3_close(s->mem);
        bbf_err(err, BBF_E_DB, "settings", "cannot create JSON evaluator");
        bbf_free(s);
        return NULL;
    }
    sweep_orphans(user_root);   /* F-34: interrupted saves; the previous settings.json is intact */
    load(s);
    return s;
}

void bbf_settings_close(bbf_settings *s) {
    if (!s) return;
    sqlite3_close(s->mem);
    bbf_free(s->doc);
    bbf_free(s);
}

static int read_palette(bbf_settings *s, const char *which, bbf_palette *p, int dark) {
    char path[64];
    int i, fb = 0;
    char *v;
    default_palette(p, dark);
    snprintf(path, sizeof path, "$.appearance.%s", which);
    if (!jtype_is(s, path, "object")) return 1;
    snprintf(path, sizeof path, "$.appearance.%s.preset", which);
    v = jget(s, path);
    if (v && (!strcmp(v, "default") || !strcmp(v, "custom"))) bbf_strlcpy(p->preset, v, sizeof p->preset);
    else fb = 1;
    bbf_free(v);
    for (i = 0; i < 7; i++) {
        snprintf(path, sizeof path, "$.appearance.%s.%s", which, ROLE[i]);
        v = jget(s, path);
        if (hex_ok(v)) bbf_strlcpy(role_field(p, i), v, 8);
        else fb = 1;
        bbf_free(v);
    }
    if (!strcmp(p->preset, "default")) {   /* "default" always means the shipped values */
        for (i = 0; i < 7; i++) if (strcmp(role_field(p, i), dark ? DEF_DARK[i] : DEF_LIGHT[i]) != 0) {
            default_palette(p, dark);
            fb = 1;
            break;
        }
    }
    return fb;
}

int bbf_settings_get_appearance(bbf_settings *s, bbf_appearance *out, int *fell_back, bbf_error *err) {
    int fb = 0;
    char *v;
    if (!s) return bbf_err(err, BBF_E_ARG, "settings", "NULL handle");
    if (!out || out->abi != 1 || out->size < sizeof(bbf_appearance)) return bbf_err(err, BBF_E_ARG, "settings", "invalid bbf_appearance");
    BBF_STRUCT_INIT_HEADER(*out, bbf_appearance, 1);
    out->mode = BBF_THEME_SYSTEM;
    out->locale = BBF_LOCALE_FA;
    default_palette(&out->dark, 1);
    default_palette(&out->light, 0);
    if (s->doc_state != 1) {
        fb = s->doc_state == 0 ? 1 : 2;   /* missing file: first run (1); unreadable/invalid/newer: recovery (2) */
    } else if (!jtype_is(s, "$.appearance", "object")) {
        fb = jtype_is(s, "$.appearance", "null") || !jget_exists(s, "$.appearance") ? 1 : 2;   /* nothing saved yet: 1 */
    } else {
        v = jget(s, "$.appearance.mode");
        if (v && !strcmp(v, "system")) out->mode = BBF_THEME_SYSTEM;
        else if (v && !strcmp(v, "dark")) out->mode = BBF_THEME_DARK;
        else if (v && !strcmp(v, "light")) out->mode = BBF_THEME_LIGHT;
        else fb = 2;
        bbf_free(v);
        v = jget(s, "$.appearance.locale");
        if (v && !strcmp(v, "fa")) out->locale = BBF_LOCALE_FA;
        else if (v && !strcmp(v, "en")) out->locale = BBF_LOCALE_EN;
        else fb = 2;
        bbf_free(v);
        if (read_palette(s, "dark", &out->dark, 1)) fb = 2;
        if (read_palette(s, "light", &out->light, 0)) fb = 2;
    }
    if (fell_back) *fell_back = fb;
    return BBF_OK;
}

static void put_palette(bb_stg_buf *b, const bbf_palette *p) {
    int i;
    bb_stg_buf_add(b, "{\"preset\":");
    bb_stg_buf_json_str(b, p->preset);
    for (i = 0; i < 7; i++) {
        bb_stg_buf_fmt(b, ",\"%s\":", ROLE[i]);
        bb_stg_buf_json_str(b, role_cfield(p, i));
    }
    bb_stg_buf_add(b, "}");
}

/* preserve an unreadable or newer user file before the first explicit save replaces it */
static int preserve_unreadable(bbf_settings *s) {
    char keep[BB_STG_PATH_MAX + 48];
    if (s->doc_state != 2 && s->doc_state != 3) return BBF_OK;
    if (s->doc_state == 2) snprintf(keep, sizeof keep, "%s.corrupt-%lld", s->path, (long long)bbf_unix_ms());
    else snprintf(keep, sizeof keep, "%s.schema%d-%lld", s->path, s->doc_schema, (long long)bbf_unix_ms());
    return bb_stg_copy_file(s->path, keep);
}

/* writes a full document: appearance (given or current) + values (current with one change) */
static int save(bbf_settings *s, const bbf_appearance *ap, const char *set_key, const char *set_val, bbf_error *err) {
    bb_stg_buf b;
    bbf_appearance cur;
    const bbf_appearance *a = ap;
    int rc, fb = 0, has_app;
    char *doc;
    memset(&b, 0, sizeof b);
    has_app = ap != NULL || (s->doc_state == 1 && jtype_is(s, "$.appearance", "object"));
    if (!ap && has_app) {
        BBF_STRUCT_INIT_HEADER(cur, bbf_appearance, 1);
        bbf_settings_get_appearance(s, &cur, &fb, NULL);
        a = &cur;
    }
    bb_stg_buf_fmt(&b, "{\"schema\":%d", BBF_SETTINGS_SCHEMA);
    if (has_app) {
        bb_stg_buf_fmt(&b, ",\"appearance\":{\"mode\":\"%s\",\"locale\":\"%s\",\"dark\":",
                       a->mode == BBF_THEME_DARK ? "dark" : a->mode == BBF_THEME_LIGHT ? "light" : "system",
                       a->locale == BBF_LOCALE_EN ? "en" : "fa");
        put_palette(&b, &a->dark);
        bb_stg_buf_add(&b, ",\"light\":");
        put_palette(&b, &a->light);
        bb_stg_buf_add(&b, "}");
    }
    bb_stg_buf_add(&b, ",\"values\":{");
    {
        int n = 0;
        if (s->doc_state == 1 && jtype_is(s, "$.values", "object")) {
            sqlite3_stmt *st = bb_stg_prep(s->mem, "SELECT key, value FROM json_each(?1, '$.values') WHERE type='text' ORDER BY key", "s", s->doc);
            while (st && sqlite3_step(st) == SQLITE_ROW) {
                const char *k = bb_stg_col(st, 0);
                if (!key_ok(k) || (set_key && !strcmp(k, set_key))) continue;
                if (n++) bb_stg_buf_add(&b, ",");
                bb_stg_buf_json_str(&b, k);
                bb_stg_buf_add(&b, ":");
                bb_stg_buf_json_str(&b, bb_stg_col(st, 1));
            }
            sqlite3_finalize(st);
        }
        if (set_key) {
            if (n++) bb_stg_buf_add(&b, ",");
            bb_stg_buf_json_str(&b, set_key);
            bb_stg_buf_add(&b, ":");
            bb_stg_buf_json_str(&b, set_val);
        }
    }
    bb_stg_buf_add(&b, "}}\n");
    doc = bb_stg_buf_take(&b);
    if (!doc) return bbf_err(err, BBF_E_INTERNAL, "settings", "out of memory");
    rc = preserve_unreadable(s);
    if (rc) { bbf_free(doc); return bbf_err(err, rc, "settings", "cannot preserve the unreadable settings file; not overwriting it"); }
    rc = bb_stg_write_file_atomic(s->path, doc, strlen(doc));
    bbf_free(doc);
    if (rc) return bbf_err(err, rc, "settings", rc == BBF_E_DISK_FULL ? "disk full: settings not saved (previous file intact)"
                                                                       : "settings not saved (previous file intact)");
    load(s);
    return BBF_OK;
}

static int validate_palette(const bbf_palette *p) {
    int i;
    if (strcmp(p->preset, "default") != 0 && strcmp(p->preset, "custom") != 0) return 0;
    for (i = 0; i < 7; i++) if (!hex_ok(role_cfield(p, i))) return 0;
    return 1;
}

int bbf_settings_set_appearance(bbf_settings *s, const bbf_appearance *in, bbf_error *err) {
    if (!s) return bbf_err(err, BBF_E_ARG, "settings", "NULL handle");
    if (!in || in->abi != 1 || in->size < sizeof(bbf_appearance)) return bbf_err(err, BBF_E_ARG, "settings", "invalid bbf_appearance");
    if (in->mode < BBF_THEME_SYSTEM || in->mode > BBF_THEME_LIGHT || (in->locale != BBF_LOCALE_EN && in->locale != BBF_LOCALE_FA))
        return bbf_err(err, BBF_E_ARG, "settings", "invalid mode or locale");
    if (!validate_palette(&in->dark) || !validate_palette(&in->light))
        return bbf_err(err, BBF_E_ARG, "settings", "palette colours must be #RRGGBB and preset default|custom");
    return save(s, in, NULL, NULL, err);
}

char *bbf_settings_get(bbf_settings *s, const char *key, const char *def) {
    char path[160], *v;
    if (!s || !key_ok(key) || s->doc_state != 1) return bbf_strdup(def);
    snprintf(path, sizeof path, "$.values.\"%s\"", key);
    if (!jtype_is(s, path, "text")) return bbf_strdup(def);
    v = jget(s, path);
    if (v && !ui_value_ok(key, v)) { bbf_free(v); return bbf_strdup(def); }   /* invalid stored ui.* value */
    return v ? v : bbf_strdup(def);
}

int bbf_settings_set(bbf_settings *s, const char *key, const char *value, bbf_error *err) {
    if (!s) return bbf_err(err, BBF_E_ARG, "settings", "NULL handle");
    if (!key_ok(key)) return bbf_err(err, BBF_E_ARG, "settings", "keys are 1-128 chars of a-z0-9._-");
    if (!value || strlen(value) > 4096) return bbf_err(err, BBF_E_ARG, "settings", "value missing or longer than 4096 bytes");
    if (!ui_value_ok(key, value)) return bbf_err(err, BBF_E_ARG, "settings", "invalid value for %s (ui.* schema, <= 256 bytes)", key);
    return save(s, NULL, key, value, err);
}
