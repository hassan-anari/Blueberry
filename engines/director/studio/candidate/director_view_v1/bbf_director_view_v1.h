/* director_view@1 — ADMISSION CANDIDATE (PH05-DS-I01). NOT part of the admitted native contract 1.5.0.
 *
 * Exactly the deferred declarations of docs/development/phase03/contracts/cr002-design/CONTRACT_DELTA.md §9 (Director
 * IR-07), unchanged, as a separately reviewable header. Nothing in include/bbf or contracts/v1 includes it. It is read by:
 *   - the engine (engines/director/src/engine/dir_view.h carries the identical, #ifndef-guarded declaration);
 *   - the isolated engineering configuration of the product (CMake -DBB_ENG_DIRECTOR_STUDIO=ON: Director Studio in
 *     src/ui and the package manager's candidate capability row, src/packages/pkg_engine.c ENG_CANDIDATES).
 * On admission by the contract owner this block moves verbatim into include/bbf/bbf_interop.h and
 * contracts/v1/native/bbf_interop_v1.h, "director_view@1" joins the approved capability table and the
 * ENG_CANDIDATES row is deleted (see ADMISSION.md in this directory).
 *
 * Semantics (normative for the candidate):
 *   - struct table, table_abi 1, table_min_size = 8 + 7 function pointers (x64: 64); no operations, no features;
 *   - provided only by a module that also provides director@1 and runs with native contract 1.5.0 host services;
 *   - open() leases the scene's pinned asset packs through the host's verified asset services: pinned version missing
 *     -> BBF_E_NOT_FOUND, pinned identity mismatch / tampered bytes -> BBF_E_VERIFY, host without services ->
 *     BBF_E_UNAVAILABLE, invalid scene -> BBF_E_FORMAT; it runs on a host job (never the UI thread);
 *   - one session is used by one thread at a time; an open session and every undelivered frame count as the module's
 *     active work (unload / remove of a leased pack -> BBF_E_BUSY); destroy() closes sessions left open;
 *   - render(): BBF_PIX_BGRA8_PREMUL only (else BBF_E_UNSUPPORTED); 16..8192 px; the frame is producer-owned and is
 *     released exactly once by the consumer (retain is a no-op: single delivery);
 *   - pick(x, y) refers to the LAST ORBIT frame this session rendered, in that frame's pixel coordinates;
 *   - edit() is validated and session-local; commit({"scene_id","revision"}) is an exact-base check (stale ->
 *     BBF_E_CONFLICT) and returns the new canonical scene (revision + 1, parent = base, provenance "user"); the HOST
 *     persists it. set_light is session-only until the IR-02 owner decision (DS-08): commit() does not carry lights. */
#ifndef BBF_DIRECTOR_VIEW_V1_H
#define BBF_DIRECTOR_VIEW_V1_H
#include "bbf/bbf_interop.h"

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
    /* PH05-DS-I02 AMENDMENT CANDIDATE (ADMISSION_AMENDMENT_A1.md, not admitted): optional tail entry, present when
     * size >= BBF_DIRECTOR_VIEW_V1_INFO_SIZE. JSON (free_mem) describing the LAST successful render() of the session:
     * {"backend":"cpu"|"gpu","requested":"cpu"|"gpu","status":<bbf status of the GPU path, 0 when used or not asked>,
     *  "reason":"<engineering text>","budget_ms":<per-command GPU budget>} */
    int  (*frame_info)(bbf_director_session *s, char **out_json);
} bbf_director_view_v1;
#endif
#define BBF_DIRECTOR_VIEW_V1_MIN_SIZE ((uint32_t)(8u + 7u * sizeof(void (*)(void))))
#define BBF_DIRECTOR_VIEW_V1_INFO_SIZE ((uint32_t)(8u + 8u * sizeof(void (*)(void))))   /* amendment A1 (frame_info) */
#endif
