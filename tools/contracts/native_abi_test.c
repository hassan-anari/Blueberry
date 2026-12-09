/* Contract v1 native ABI/schema compatibility fixture (header-only; no core library is linked).
 * Compiles the proposed Phase 03/05/06 declarations against the accepted Phase 02 headers with -std=c99 -pedantic
 * -Werror, asserts layout rules at compile time and prints the C-side enum/name tables as JSON so that
 * tools/contracts/validate.py can compare them with the JSON Schemas. Build: see .github/workflows/contracts-v1.yml. */
#include <stdio.h>
#include <string.h>
#include "bbf/bbf_contract.h"
#include "bbf/bbf_core.h"
#include "bbf/bbf_storage.h"
#include "../../contracts/v1/native/bbf_api_client_v1.h"
#include "../../contracts/v1/native/bbf_interop_v1.h"

#define CT_ASSERT(name, cond) typedef char ct_assert_##name[(cond) ? 1 : -1]

/* every versioned struct starts with {uint32 abi, uint32 size} (bbf_contract.h) */
#define HDR(T) CT_ASSERT(T##_abi, offsetof(T, abi) == 0); CT_ASSERT(T##_size, offsetof(T, size) == 4)
HDR(bbf_api_config); HDR(bbf_api_request); HDR(bbf_api_response); HDR(bbf_api_event);
HDR(bbf_audio_format); HDR(bbf_audio_buffer); HDR(bbf_video_frame); HDR(bbf_media_v1); HDR(bbf_engine_v1);
/* fixed-width ABI types */
CT_ASSERT(rational_size, sizeof(bbf_rational) == 8);
CT_ASSERT(time_size, sizeof(bbf_time) == 16);
CT_ASSERT(time_pts_first, offsetof(bbf_time, pts) == 0);
CT_ASSERT(enum_int32, sizeof(bbf_pixel_format) == 4 && sizeof(bbf_sample_format) == 4);
/* identifiers: canonical UUID char[37] everywhere (bbf_scope, outbox op) */
CT_ASSERT(scope_uuid, sizeof(((bbf_scope *)0)->workspace_id) == 37 && sizeof(((bbf_scope *)0)->brand_id) == 37);
/* the accepted Phase 02 contract is unchanged by this checkpoint */
CT_ASSERT(module_abi, BBF_MODULE_ABI == 1);
CT_ASSERT(core_api, BBF_CORE_API_VERSION == 1);
CT_ASSERT(contract_major, BBF_CONTRACT_VERSION_MAJOR == 1 && BBF_CONTRACT_VERSION_MINOR == 3);
/* minimum table sizes are inside the struct */
CT_ASSERT(media_min, BBF_MEDIA_V1_MIN_SIZE <= sizeof(bbf_media_v1));
CT_ASSERT(engine_min, BBF_ENGINE_V1_MIN_SIZE <= sizeof(bbf_engine_v1));
/* response text fields can hold the wire values */
CT_ASSERT(trace_id, sizeof(((bbf_api_response *)0)->trace_id) == 33);
CT_ASSERT(sha_hex, sizeof(((bbf_api_response *)0)->sha256) == 65);

static void list(const char *key, const char *const *v, int n, int first, int comma) {
    int i;
    printf("  \"%s\": [", key);
    for (i = first; i < n; i++) printf("%s\"%s\"", i > first ? ", " : "", v[i]);
    printf("]%s\n", comma ? "," : "");
}

int main(void) {
    static const char *const pix[] = BBF_PIXEL_FORMAT_NAMES;
    static const char *const smp[] = BBF_SAMPLE_FORMAT_NAMES;
    static const char *const outbox[] = { BBF_OP_PENDING, BBF_OP_IN_FLIGHT, BBF_OP_SUCCEEDED, BBF_OP_RETRY, BBF_OP_FAILED,
                                          BBF_OP_UNKNOWN, BBF_OP_CONFLICT, BBF_OP_BLOCKED };
    static const char *const caps[] = { BBF_CAP_MEDIA_V1, BBF_CAP_ASR_V1, BBF_CAP_SUBTITLE_V1, BBF_CAP_RENDER_V1, BBF_CAP_DIRECTOR_V1 };
    static const char *const asr_ops[] = BBF_ASR_OPS, *const sub_ops[] = BBF_SUBTITLE_OPS, *const ren_ops[] = BBF_RENDER_OPS,
                             *const dir_ops[] = BBF_DIRECTOR_OPS;
    bbf_api_request rq;
    bbf_video_frame vf;
    BBF_STRUCT_INIT_HEADER(rq, bbf_api_request, BBF_API_CLIENT_ABI);
    BBF_STRUCT_INIT_HEADER(vf, bbf_video_frame, BBF_INTEROP_ABI);
    if (!BBF_STRUCT_HAS(&rq, bbf_api_request, timeout_ms) || !BBF_STRUCT_HAS(&vf, bbf_video_frame, producer)) return 2;
    if ((int)(sizeof pix / sizeof pix[0]) != BBF_PIXEL_FORMAT_COUNT || (int)(sizeof smp / sizeof smp[0]) != BBF_SAMPLE_FORMAT_COUNT) return 3;
    if (BBF_PIX_P010 != BBF_PIXEL_FORMAT_COUNT - 1 || BBF_SAMPLE_F32P != BBF_SAMPLE_FORMAT_COUNT - 1) return 4;
    printf("{\n");
    printf("  \"contract_version\": \"%s\",\n  \"api_contract\": \"%s\",\n", BBF_CONTRACT_VERSION, BBF_API_CONTRACT_VERSION);
    printf("  \"uuid_buffer\": %u,\n", (unsigned)sizeof(((bbf_scope *)0)->workspace_id));
    printf("  \"pointer_bits\": %u,\n", (unsigned)(sizeof(void *) * 8));
    printf("  \"sizeof\": {\"bbf_time\": %u, \"bbf_video_frame\": %u, \"bbf_audio_buffer\": %u, \"bbf_api_request\": %u},\n",
           (unsigned)sizeof(bbf_time), (unsigned)sizeof(bbf_video_frame), (unsigned)sizeof(bbf_audio_buffer), (unsigned)sizeof(bbf_api_request));
    list("pixel_formats", pix, BBF_PIXEL_FORMAT_COUNT, 1, 1);
    list("sample_formats", smp, BBF_SAMPLE_FORMAT_COUNT, 1, 1);
    list("outbox_states", outbox, 8, 0, 1);
    list("capabilities", caps, 5, 0, 1);
    list("asr_ops", asr_ops, (int)(sizeof asr_ops / sizeof asr_ops[0]), 0, 1);
    list("subtitle_ops", sub_ops, (int)(sizeof sub_ops / sizeof sub_ops[0]), 0, 1);
    list("render_ops", ren_ops, (int)(sizeof ren_ops / sizeof ren_ops[0]), 0, 1);
    list("director_ops", dir_ops, (int)(sizeof dir_ops / sizeof dir_ops[0]), 0, 0);
    printf("}\n");
    return 0;
}
