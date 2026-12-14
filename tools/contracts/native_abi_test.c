/* Contract v1 native ABI/schema compatibility fixture (header-only; no core library is linked).
 * Compiles the proposed Phase 03/05/06 declarations against the accepted Phase 02 headers with -std=c99 -pedantic
 * -Werror, asserts layout rules at compile time and prints the C-side enum/name tables as JSON so that
 * tools/contracts/validate.py can compare them with the JSON Schemas. Build: see .github/workflows/contracts-v1.yml. */
#include <stdio.h>
#include <string.h>
#include "bbf/bbf_contract.h"
#include "bbf/bbf_core.h"
#include "bbf/bbf_storage.h"
#include "bbf/bbf_storage_sync.h"
#include "bbf/bbf_ui.h"
#include "../../contracts/v1/native/bbf_api_client_v1.h"
#include "../../contracts/v1/native/bbf_interop_v1.h"
#include "../../contracts/v1/native/bbf_director_view_v1.h"   /* native 1.6.0 candidate fixture */
#include "../../contracts/v1/native/bbf_content_batch.h"     /* native 1.7.0 (OD-1): PLAN-03 N-14..N-16 + board, admitted mirror */
#include "../../contracts/v1/native/bbf_storage_research.h"  /* native 1.7.0 (OD-3, DA-8): research API, no new struct */

#define CT_ASSERT(name, cond) typedef char ct_assert_##name[(cond) ? 1 : -1]

/* every versioned struct starts with {uint32 abi, uint32 size} (bbf_contract.h) */
#define HDR(T) CT_ASSERT(T##_abi, offsetof(T, abi) == 0); CT_ASSERT(T##_size, offsetof(T, size) == 4)
HDR(bbf_api_config); HDR(bbf_api_request); HDR(bbf_api_response); HDR(bbf_api_event);
HDR(bbf_audio_format); HDR(bbf_audio_buffer); HDR(bbf_video_frame); HDR(bbf_media_v1); HDR(bbf_engine_v1);
HDR(bbf_pcm_source_v1); HDR(bbf_asr_v1);
/* 1.4.0 owner decisions OD-1/OD-4/OD-6/OD-8/OD-9: new size-gated structs, appended context members */
HDR(bbf_rev_ref); HDR(bbf_pull_stats); HDR(bbf_ui_workspace_ops); HDR(bbf_ui_account_ops); HDR(bbf_ui_recovery_ops);
CT_ASSERT(rev_ref_sha, sizeof(((bbf_rev_ref *)0)->sha256) == 65 && offsetof(bbf_rev_ref, rev) == 8);
CT_ASSERT(ui_ctx_v1_prefix, BBF_UI_CONTEXT_V1_SIZE == offsetof(bbf_ui_context, workspace_ops) &&
                            offsetof(bbf_ui_context, first_idle) < BBF_UI_CONTEXT_V1_SIZE);
CT_ASSERT(ui_ctx_appended, offsetof(bbf_ui_context, account_ops) > offsetof(bbf_ui_context, workspace_ops) &&
                           offsetof(bbf_ui_context, recovery_ops) > offsetof(bbf_ui_context, account_ops));
/* fixed-width ABI types */
CT_ASSERT(rational_size, sizeof(bbf_rational) == 8);
CT_ASSERT(time_size, sizeof(bbf_time) == 16);
CT_ASSERT(time_pts_first, offsetof(bbf_time, pts) == 0);
CT_ASSERT(enum_int32, sizeof(bbf_pixel_format) == 4 && sizeof(bbf_sample_format) == 4);
/* identifiers: canonical UUID char[37] everywhere (bbf_scope, outbox op) */
CT_ASSERT(scope_uuid, sizeof(((bbf_scope *)0)->workspace_id) == 37 && sizeof(((bbf_scope *)0)->brand_id) == 37);
/* contract 1.5.0 (PH03-INT03 coordinated additive revision over 1.4.0: PH03-CR-002 interop + OD-10); ABI numbers unchanged */
CT_ASSERT(module_abi, BBF_MODULE_ABI == 1);
CT_ASSERT(core_api, BBF_CORE_API_VERSION == 1);
/* native 1.6.0 admission candidate (BB-PRODUCT-ADMISSION02): 1.5.0 + N-1..N-13 + director_view@1/A1; ABI numbers unchanged */
CT_ASSERT(contract_major, BBF_CONTRACT_VERSION_MAJOR == 1 && BBF_CONTRACT_VERSION_MINOR == 7);   /* native 1.7.0 (BB-PRODUCT-INT05) */
CT_ASSERT(dview_min, BBF_DIRECTOR_VIEW_V1_MIN_SIZE == offsetof(bbf_director_view_v1, free_mem) + sizeof(void (*)(void)));
CT_ASSERT(dview_a1, BBF_DIRECTOR_VIEW_V1_INFO_SIZE == offsetof(bbf_director_view_v1, frame_info) + sizeof(void (*)(void)) && BBF_DIRECTOR_VIEW_V1_INFO_SIZE == sizeof(bbf_director_view_v1));
HDR(bbf_director_view_v1);
/* minimum table sizes are inside the struct */
CT_ASSERT(media_min, BBF_MEDIA_V1_MIN_SIZE <= sizeof(bbf_media_v1));
CT_ASSERT(engine_min, BBF_ENGINE_V1_MIN_SIZE <= sizeof(bbf_engine_v1));
CT_ASSERT(asr_min, BBF_ASR_V1_MIN_SIZE <= sizeof(bbf_asr_v1));
/* asr@1 keeps bbf_engine_v1's prefix layout */
CT_ASSERT(asr_prefix_describe, offsetof(bbf_asr_v1, describe) == offsetof(bbf_engine_v1, describe));
CT_ASSERT(asr_prefix_run, offsetof(bbf_asr_v1, run) == offsetof(bbf_engine_v1, run));
CT_ASSERT(asr_prefix_free, offsetof(bbf_asr_v1, free_mem) == offsetof(bbf_engine_v1, free_mem));
CT_ASSERT(asr_after_prefix, offsetof(bbf_asr_v1, transcribe) >= sizeof(bbf_engine_v1));
CT_ASSERT(pcm_rate, BBF_ASR_PCM_SAMPLE_RATE == 16000 && BBF_ASR_PCM_CHANNELS == 1);
/* response text fields can hold the wire values */
CT_ASSERT(trace_id, sizeof(((bbf_api_response *)0)->trace_id) == 33);
CT_ASSERT(sha_hex, sizeof(((bbf_api_response *)0)->sha256) == 65);

/* BB-SYNC-I01 (ADMISSION04 A-C1/A-C2): the exact PLAN-03 candidate layout, identical on LP64 (Linux x64) and LLP64
 * (Windows x64; this file is also compiled by x86_64-w64-mingw32-gcc in contracts-v1). Only fixed-width or
 * pointer-sized members: no platform-width `long`. Admitted in native 1.7.0 (OD-1): a layout change fails here. The runtime
 * counterpart (MSVC, clang, sanitizers) is test_storage_batch BA-ABI. Applies to 64-bit targets (the only ones built). */
#if defined(__SIZEOF_POINTER__) ? (__SIZEOF_POINTER__ == 8) : (defined(_WIN64) || defined(__x86_64__) || defined(__aarch64__))
CT_ASSERT(p03_expect_size, sizeof(bbf_batch_expect) == 32);
CT_ASSERT(p03_expect_off, offsetof(bbf_batch_expect, kind) == 0 && offsetof(bbf_batch_expect, id) == 8 && offsetof(bbf_batch_expect, rev) == 16 &&
                          offsetof(bbf_batch_expect, sha256) == 24);
HDR(bbf_content_batch); HDR(bbf_content_batch_result);
CT_ASSERT(p03_batch_size, sizeof(bbf_content_batch) == 96);
CT_ASSERT(p03_batch_off, offsetof(bbf_content_batch, n) == 8 && offsetof(bbf_content_batch, data_json) == 16 &&
                         offsetof(bbf_content_batch, slot_dates) == 24 && offsetof(bbf_content_batch, to_stage) == 32 &&
                         offsetof(bbf_content_batch, nexpect) == 40 && offsetof(bbf_content_batch, expect) == 48 &&
                         offsetof(bbf_content_batch, plan_id) == 56 && offsetof(bbf_content_batch, plan_base) == 64 &&
                         offsetof(bbf_content_batch, plan_data_json) == 72 && offsetof(bbf_content_batch, plan_approval_id) == 80 &&
                         offsetof(bbf_content_batch, board_digest) == 88);
CT_ASSERT(p03_result_size, sizeof(bbf_content_batch_result) == 152);
CT_ASSERT(p03_result_off, offsetof(bbf_content_batch_result, created) == 8 && offsetof(bbf_content_batch_result, failed_index) == 16 &&
                          sizeof(((bbf_content_batch_result *)0)->failed_index) == 8 && offsetof(bbf_content_batch_result, plan_id) == 24 &&
                          sizeof(((bbf_content_batch_result *)0)->plan_id) == 37 && offsetof(bbf_content_batch_result, plan_ref) == 64);
CT_ASSERT(p03_rev_ref_size, sizeof(bbf_rev_ref) == 88);   /* admitted, unchanged */
CT_ASSERT(p03_consts, BBF_CONTENT_BATCH_MAX == 200 && BBF_BOARD_MAX == 10000 && BBF_BATCH_EXPECT_MAX == 10500);
#endif

static void list(const char *key, const char *const *v, int n, int first, int comma) {
    int i;
    printf("  \"%s\": [", key);
    for (i = first; i < n; i++) printf("%s\"%s\"", i > first ? ", " : "", v[i]);
    printf("]%s\n", comma ? "," : "");
}

void native_abi_1_5_print(void);
void native_abi_1_6_minor_print(void);   /* tools/contracts/native_abi_1_5.c */   /* tools/contracts/native_abi_1_5.c (real headers, 1.5.0 layout guard G-2) */

int main(void) {
    static const char *const pix[] = BBF_PIXEL_FORMAT_NAMES;
    static const char *const smp[] = BBF_SAMPLE_FORMAT_NAMES;
    static const char *const outbox[] = { BBF_OP_PENDING, BBF_OP_IN_FLIGHT, BBF_OP_SUCCEEDED, BBF_OP_RETRY, BBF_OP_FAILED,
                                          BBF_OP_UNKNOWN, BBF_OP_CONFLICT, BBF_OP_BLOCKED };
    static const char *const caps[] = { BBF_CAP_MEDIA_V1, BBF_CAP_ASR_V1, BBF_CAP_SUBTITLE_V1, BBF_CAP_RENDER_V1, BBF_CAP_DIRECTOR_V1,
                                        BBF_CAP_DIRECTOR_VIEW_V1 /* native 1.6.0 candidate */ };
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
    native_abi_1_5_print();
    printf("  \"uuid_buffer\": %u,\n", (unsigned)sizeof(((bbf_scope *)0)->workspace_id));
    printf("  \"pointer_bits\": %u,\n", (unsigned)(sizeof(void *) * 8));
    printf("  \"sizeof\": {\"bbf_time\": %u, \"bbf_video_frame\": %u, \"bbf_audio_buffer\": %u, \"bbf_api_request\": %u},\n",
           (unsigned)sizeof(bbf_time), (unsigned)sizeof(bbf_video_frame), (unsigned)sizeof(bbf_audio_buffer), (unsigned)sizeof(bbf_api_request));
    list("pixel_formats", pix, BBF_PIXEL_FORMAT_COUNT, 1, 1);
    list("sample_formats", smp, BBF_SAMPLE_FORMAT_COUNT, 1, 1);
    list("outbox_states", outbox, 8, 0, 1);
    list("capabilities", caps, 6, 0, 1);
    list("asr_ops", asr_ops, (int)(sizeof asr_ops / sizeof asr_ops[0]), 0, 1);
    list("subtitle_ops", sub_ops, (int)(sizeof sub_ops / sizeof sub_ops[0]), 0, 1);
    list("render_ops", ren_ops, (int)(sizeof ren_ops / sizeof ren_ops[0]), 0, 1);
    list("director_ops", dir_ops, (int)(sizeof dir_ops / sizeof dir_ops[0]), 0, 1);
    printf("  \"min_sizes\": {\"media@1\": %u, \"asr@1\": %u, \"subtitle@1\": %u, \"render@1\": %u, \"director@1\": %u, \"director_view@1\": %u},\n",
           (unsigned)BBF_MEDIA_V1_MIN_SIZE, (unsigned)BBF_ASR_V1_MIN_SIZE, (unsigned)BBF_ENGINE_V1_MIN_SIZE,
           (unsigned)BBF_ENGINE_V1_MIN_SIZE, (unsigned)BBF_ENGINE_V1_MIN_SIZE, (unsigned)BBF_DIRECTOR_VIEW_V1_MIN_SIZE);
    native_abi_1_6_minor_print();   /* real headers: media@1 72 (1.5.0), director_view@1 A1 72 (1.6.0 candidate) */
    printf("  \"asr_pcm\": {\"sample_rate\": %d, \"channels\": %d, \"sample_format\": \"%s\", \"max_pull_frames\": %u}\n",
           BBF_ASR_PCM_SAMPLE_RATE, BBF_ASR_PCM_CHANNELS, smp[BBF_SAMPLE_F32], (unsigned)BBF_ASR_PCM_MAX_PULL_FRAMES);
    printf("}\n");
    return 0;
}
