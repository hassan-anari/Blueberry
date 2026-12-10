/* PH03-INT01 INT4: pure part of the registry recovery controller (owner: A-CORE). See bbf_app_recovery.h. */
#include "bbf_app_recovery.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <string.h>

/* value of "key" at or after `from` in compact JSON produced by cJSON (strings without escapes for these members) */
static int jval(const char *from, const char *key, char *out, size_t cap) {
    char pat[64];
    const char *p, *q;
    out[0] = 0;
    if (!from) return 0;
    snprintf(pat, sizeof pat, "\"%s\":", key);
    if (!(p = strstr(from, pat))) return 0;
    p += strlen(pat);
    if (*p == '"') {
        p++;
        if (!(q = strchr(p, '"'))) return 0;
    } else {
        q = p;
        while (*q && *q != ',' && *q != '}') q++;
    }
    if ((size_t)(q - p) >= cap) return 0;
    memcpy(out, p, (size_t)(q - p));
    out[q - p] = 0;
    return 1;
}

void bb_rec_offer_clear(bb_rec_offer *o) {
    if (!o) return;
    bbf_free(o->diagnosis_json);
    memset(o, 0, sizeof *o);
}

int bb_rec_offer_from_json(char *json, bb_rec_offer *out, bbf_error *err) {
    char v[160];
    const char *rec;
    if (!out) { bbf_free(json); return bbf_err(err, BBF_E_ARG, "app", "offer required"); }
    memset(out, 0, sizeof *out);
    if (!json) return bbf_err(err, BBF_E_ARG, "app", "diagnosis required");
    out->diagnosis_json = json;
    if (!strstr(json, "\"blueberry.pkg_diagnosis.v1\"") || !jval(json, "classification", out->classification, sizeof out->classification))
        return bbf_err(err, BBF_E_FORMAT, "app", "not a package diagnosis (nothing offered)");
    jval(json, "blocks_open", v, sizeof v);
    out->blocks_open = !strcmp(v, "true");
    jval(json, "set_aside_allowed", v, sizeof v);
    out->set_aside_allowed = !strcmp(v, "true");
    rec = strstr(json, "\"recovery\":{");
    if (!strcmp(out->classification, "interrupted_recovery")) {
        if (rec) {
            jval(rec, "resume_allowed", v, sizeof v);
            out->resume_allowed = !strcmp(v, "true");
            if (out->resume_allowed && jval(rec, "confirmation", out->confirmation, sizeof out->confirmation) &&
                !strncmp(out->confirmation, "interrupted_recovery:", 21))
                out->kind = BB_REC_RESUME;
            else out->confirmation[0] = 0;
        }
        return BBF_OK;
    }
    if (out->set_aside_allowed) {
        /* the top-level token precedes any nested object: search only before "recovery"/"findings" */
        const char *end = strstr(json, "\"findings\":");
        if (jval(json, "confirmation", out->confirmation, sizeof out->confirmation) &&
            (!end || strstr(json, "\"confirmation\":") < end) &&
            !strncmp(out->confirmation, out->classification, strlen(out->classification)) &&
            out->confirmation[strlen(out->classification)] == ':')
            out->kind = BB_REC_SET_ASIDE;
        else out->confirmation[0] = 0;
    }
    return BBF_OK;
}

bb_rec_next bb_rec_next_step(int status) {
    switch (status) {
    case BBF_OK: return BB_REC_NEXT_DONE;
    case BBF_E_BUSY: return BB_REC_NEXT_RETRY_THEN_REDIAGNOSE;
    case BBF_E_CONFLICT: return BB_REC_NEXT_REDIAGNOSE;
    case BBF_E_STATE: return BB_REC_NEXT_NOT_APPLICABLE;
    case BBF_E_ARG: return BB_REC_NEXT_NEEDS_CONFIRMATION;
    default: return BB_REC_NEXT_FAILED;
    }
}

int bb_rec_check_request(const bb_rec_offer *shown, int action, int user_confirmed, bbf_error *err) {
    if (!shown || user_confirmed != 1 || !shown->confirmation[0])
        return bbf_err(err, BBF_E_ARG, "app", "recovery needs the user's explicit confirmation of a shown diagnosis (nothing changed)");
    if (shown->kind == BB_REC_SET_ASIDE && action == BB_REC_ACT_SET_ASIDE) return BBF_OK;
    if (shown->kind == BB_REC_RESUME && (action == BB_REC_ACT_COMPLETE || action == BB_REC_ACT_ROLLBACK)) return BBF_OK;
    if (shown->kind == BB_REC_NONE) return bbf_err(err, BBF_E_STATE, "app", "no recovery applies to this diagnosis (nothing changed)");
    return bbf_err(err, BBF_E_ARG, "app", "the action does not match the offer the user was shown (nothing changed)");
}
