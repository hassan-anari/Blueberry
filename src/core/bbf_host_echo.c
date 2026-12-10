/* PH03-CR002-I01 (A-CORE): operation-specific identity and echo checks (see bbf_host_echo.h). */
#include "bbf_host_echo.h"
#include "bbf_jcs.h"
#include "bbf/bbf_core.h"
#include <stdio.h>
#include <string.h>

static int same_str(const bj_val *a, const bj_val *b) { return a && b && a->type == BJ_STR && b->type == BJ_STR && a->n == b->n && !memcmp(a->s, b->s, a->n); }

/* operation-specific identity (CONTRACT_DELTA §12.8), before the engine is called.
 * subtitle@1 compose: transcript_sha256 must equal SHA-256(JCS(transcript)) -> BBF_E_VERIFY (Amendment B: digest
 * mismatch); asr@1 transcribe: model_pin.package_id must equal model_package_id -> BBF_E_ARG (malformed request). */
int bbf_host_req_identity(const char *cap, const char *op, const bj_val *in, char *msg, size_t mcap) {
    if (!strcmp(cap, "subtitle@1") && !strcmp(op, "compose")) {
        char d[65];
        const char *want = bj_str(bj_get(in, "transcript_sha256"));
        int r = bbf_jcs_sha256(bj_get(in, "transcript"), d);
        if (r != BBF_OK) { snprintf(msg, mcap, "transcript cannot be canonicalised (JCS)"); return r == BBF_E_INTERNAL ? r : BBF_E_ARG; }
        if (!want || strcmp(want, d)) { snprintf(msg, mcap, "transcript_sha256 %.16s... differs from SHA-256(JCS(transcript)) %.16s...", want ? want : "?", d); return BBF_E_VERIFY; }
    }
    if (!strcmp(cap, "asr@1") && !strcmp(op, "transcribe")) {
        const bj_val *pin = bj_get(in, "model_pin");
        if (pin && pin->type == BJ_OBJ && !same_str(bj_get(pin, "package_id"), bj_get(in, "model_package_id"))) {
            snprintf(msg, mcap, "model_pin.package_id differs from model_package_id");
            return BBF_E_ARG;
        }
    }
    return BBF_OK;
}

static int jeq(const bj_val *a, const bj_val *b) { return bbf_jcs_equal(a, b); }

/* operation-specific result echoes for BBF_OK results (ACCEPTANCE_MATRIX VAL-03). 1 = consistent. */
int bbf_host_res_echo(const char *cap, const char *op, const bj_val *in, const bj_val *out, char *msg, size_t mcap) {
#define ECHO(cond, what) do { if (!(cond)) { snprintf(msg, mcap, "%s/%s echo mismatch: %s", cap, op, what); return 0; } } while (0)
    if (!out || out->type != BJ_OBJ) return 1;
    if (!strcmp(cap, "asr@1") && !strcmp(op, "transcribe")) {
        const bj_val *pin = bj_get(in, "model_pin"), *eng = bj_get(out, "engine");
        ECHO(same_str(bj_get(out, "transcript_id"), bj_get(in, "transcript_id")), "transcript_id");
        ECHO(jeq(bj_get(out, "content_id"), bj_get(in, "content_id")), "content_id");
        ECHO(jeq(bj_get(out, "source"), bj_get(in, "source")), "source");
        if (pin && pin->type == BJ_OBJ) {
            ECHO(same_str(bj_get(eng, "package_id"), bj_get(pin, "package_id")) && same_str(bj_get(eng, "package_version"), bj_get(pin, "version")),
                 "engine.package_id/package_version differ from model_pin (transcript provenance)");
        } else {
            ECHO(same_str(bj_get(eng, "package_id"), bj_get(in, "model_package_id")), "engine.package_id differs from model_package_id");
        }
    } else if (!strcmp(cap, "subtitle@1") && !strcmp(op, "compose")) {
        const bj_val *t = bj_get(out, "transcript");
        ECHO(same_str(bj_get(out, "document_id"), bj_get(in, "document_id")), "document_id");
        ECHO(same_str(bj_get(out, "content_id"), bj_get(in, "content_id")), "content_id");
        ECHO(same_str(bj_get(t, "transcript_id"), bj_get(bj_get(in, "transcript"), "transcript_id")), "transcript.transcript_id");
        ECHO(same_str(bj_get(t, "sha256"), bj_get(in, "transcript_sha256")), "transcript.sha256 differs from transcript_sha256");
        ECHO(jeq(bj_get(out, "style_ref"), bj_get(in, "style_ref")), "style_ref (template pin)");
    } else if (!strcmp(cap, "director@1") && !strcmp(op, "export_shot_list")) {
        const bj_val *sc = bj_get(in, "scene");
        ECHO(same_str(bj_get(out, "scene_id"), bj_get(sc, "scene_id")), "scene_id");
        ECHO(jeq(bj_get(out, "revision"), bj_get(sc, "revision")), "revision (scene revision)");
    } else if (!strcmp(cap, "render@1") && !strcmp(op, "export")) {
        ECHO(same_str(bj_get(out, "job_id"), bj_get(in, "job_id")), "job_id");
        if (bj_get(out, "output") && bj_get(out, "output")->type == BJ_OBJ)
            ECHO(same_str(bj_get(bj_get(out, "output"), "handle"), bj_get(bj_get(in, "output"), "handle")), "output.handle");
    }
    /* every operation whose input names an OutputRef: the written file is the one the host mapped */
    if (bj_get(in, "output") && bj_get(in, "output")->type == BJ_OBJ && strcmp(cap, "render@1") &&
        bj_get(out, "output") && bj_get(out, "output")->type == BJ_OBJ)
        ECHO(same_str(bj_get(bj_get(out, "output"), "handle"), bj_get(bj_get(in, "output"), "handle")), "output.handle");
#undef ECHO
    return 1;
}

