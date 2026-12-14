/* PH05-M-ADOPT01 — Director Studio CPU rendering + interaction path (IR-07).
 * Implements EXACTLY the deferred declarations of cr002-design CONTRACT_DELTA.md §9 (`director_view@1`, OD-12 (a):
 * "record declarations now, adopt with Director Studio"). The capability is NOT advertised: it is not in the signed engine
 * manifest, not in the module descriptor and query() does not return it, because the package manager's approved
 * capability table has no `director_view@1` until the contract owner adopts it. Until then this table is the
 * engine-side, contract-shaped Studio binding the Director Studio task links (static library) and that the adoption
 * tests exercise against the REAL package manager's verified leases. When the owner adopts §9, the same table is
 * returned by query() and declared in the manifest (one line each); no engine logic changes.
 *
 * Sessions are opened from a module instance in DIR_HOST_SERVICES mode only (verified asset leases; OD-9 applies:
 * a missing/mismatched pinned pack -> BBF_E_NOT_FOUND / BBF_E_VERIFY; no services -> BBF_E_UNAVAILABLE). A session owns
 * its leases until close(); open sessions are counted by the instance's active_work() (the host must not unload a
 * module whose Studio session is open) and destroy() closes any session left open (contract violation, logged).
 * Threads: open() leases assets and therefore runs on a host job / worker thread (never the main thread); one session
 * is used by one thread at a time (the Studio's render job); different sessions are independent.
 *
 * view_json   {"view":"orbit","yaw_deg":35,"pitch_deg":32,"dist_m":0}      (dist 0 = automatic overview)
 *             {"view":"shot","shot_id":"wide","quality":0|1}
 * edit_json   {"op":"move_object","object_id":"sofa","pos":[x,y,z],"rot":[rx,ry,rz]}
 *             {"op":"set_shot_camera","shot_id":"wide","pos":[..],"target":[..],"fov_deg":50}
 *             {"op":"set_light","index":0..2,"pos":[..],"intensity":0..10,"color_temp_k":1800..12000,"enabled":true}
 *                 (lights are session-only until IR-02; commit() does not persist them)
 * pick out    {"object_index":i,"object_id":"sofa"} or {"object_index":-1,"object_id":null}
 * edit out    {"applied":true,"op":"...","dirty":true}
 * commit      base_revision_ref_json = {"scene_id":"<uuid>","revision":N}: must name the session's scene and its current
 *             revision (optimistic concurrency) -> new canonical scene JSON, revision N+1, parent N, provenance "user";
 *             the HOST persists it (F03). Proposal/consent/approval binding of agent output (IR-10) is the host's. */
#ifndef DIR_VIEW_H
#define DIR_VIEW_H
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

/* minimum table size of director_view@1 on this target (abi,size + 7 function pointers), as text for the manifest */
#include <stdint.h>
#if UINTPTR_MAX > 0xFFFFFFFFu
#define DIR_VIEW_MIN_SIZE_STR "64"
#define DIR_VIEW_INFO_SIZE_STR "72"   /* native 1.6.0 interop minor A1: abi,size + 8 function pointers (frame_info) */
#else
#define DIR_VIEW_MIN_SIZE_STR "36"
#define DIR_VIEW_INFO_SIZE_STR "40"
#endif

/* the engine's table (static, valid for the process); NOT returned by query() until the owner adopts §9 */
const bbf_director_view_v1 *dir_view_v1(void);
/* lifecycle accounting used by dir_engine.c */
int dir_view_open_sessions(bbf_module_inst *m);
void dir_view_close_all(bbf_module_inst *m);
void dir_view_release_runtime(bbf_module_inst *m);   /* PH05-DS-I02: the generation-held GPU runtime (destroy) */
int dir_view_live_frames(void);
#endif
