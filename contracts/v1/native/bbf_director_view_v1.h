/* Blueberry director_view@1 - FROZEN CONTRACT FIXTURE of the native 1.6.0 ADMISSION CANDIDATE (BB-PRODUCT-ADMISSION02).
 *
 * The declaration below is byte-identical to the director_view@1 block of include/bbf/bbf_interop.h (section
 * "native 1.6.0: director_view@1"), asserted by tests/interop/test_interop_abi.c (DV-ABI) through abi_fixture.c. It is
 * the CONTRACT_DELTA §9 (IR-07) table of PR #86 plus admission amendment A1 (interop minor frame_info, ABI-06).
 * Normative text: docs/development/phase03/contracts/native-1.6.0/CONTRACT_DELTA_1_6_0.md §4. Struct table, table_abi 1,
 * no operations; table_min_size BBF_DIRECTOR_VIEW_V1_MIN_SIZE (x64 64), or BBF_DIRECTOR_VIEW_V1_INFO_SIZE (x64 72) iff
 * the signed manifest declares feature "frame_info". */
#ifndef BBF_DIRECTOR_VIEW_V1_FIXTURE_H
#define BBF_DIRECTOR_VIEW_V1_FIXTURE_H
#include "bbf_interop_v1.h"
BBF_EXTERN_C_BEGIN

#ifndef BBF_CAP_DIRECTOR_VIEW_V1
#define BBF_CAP_DIRECTOR_VIEW_V1 "director_view@1"
typedef struct bbf_director_session bbf_director_session;
typedef struct bbf_director_view_v1 {
    uint32_t abi, size;
    int  (*open)(bbf_module_inst *m, const char *scene_json, bbf_director_session **out, char *err, size_t errcap);
    int  (*render)(bbf_director_session *s, const char *view_json, int32_t w, int32_t h, int32_t pixel_format /* BGRA8_PREMUL */,
                   const bbf_progress *progress, bbf_video_frame *out);           /* producer-owned frame, release once */
    int  (*pick)(bbf_director_session *s, const char *view_json, int32_t x, int32_t y, char **out_json);
    int  (*edit)(bbf_director_session *s, const char *edit_json, char **out_json);  /* validated, session-local */
    int  (*commit)(bbf_director_session *s, const char *base_revision_ref_json, char **out_scene_json);  /* new revision, host persists */
    void (*close)(bbf_director_session *s);
    void (*free_mem)(void *p);
    int  (*frame_info)(bbf_director_session *s, char **out_json);   /* interop minor A1: only when size >= BBF_DIRECTOR_VIEW_V1_INFO_SIZE */
} bbf_director_view_v1;
#endif
#define BBF_DIRECTOR_VIEW_V1_MIN_SIZE  ((uint32_t)(8u + 7u * sizeof(void (*)(void))))   /* base: x64 64 */
#define BBF_DIRECTOR_VIEW_V1_INFO_SIZE ((uint32_t)(8u + 8u * sizeof(void (*)(void))))   /* minor A1: x64 72 */
#define BBF_DIRECTOR_VIEW_V1_FEATURE_FRAME_INFO "frame_info"

BBF_EXTERN_C_END
#endif
