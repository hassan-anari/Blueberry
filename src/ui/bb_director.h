/* Director Studio model and host binding (PH05-DS-I01; owner: Director Studio task, compiled into B-UI's bb_ui only in the
 * isolated engineering configuration -DBB_ENG_DIRECTOR_STUDIO=ON). Main (UI) thread unless stated otherwise.
 *
 * Everything the Studio shows comes from the real product services:
 *   - the engine is the CANONICAL packaged bb.director DLL loaded by the real native host (bbf_host_load through the
 *     package manager's trust gate); the Studio table is resolved with bbf_host_require("director_view@1") on the UI
 *     thread, and every session call (open / render / pick / edit / commit / close) runs as a host job of
 *     "bb.director" (bbf_host_submit), one at a time, so the host counts it as the module's work;
 *   - the scene's asset packs are leased by the engine through the host's verified asset services (no adapter);
 *   - persistence is the admitted storage contract only: a domain.v1 `document` entity (doc_kind "director_scene",
 *     schema "blueberry.director_scene.v1", body = the scene) attached to a content item, written with
 *     bbf_entity_create / bbf_entity_update against the exact (rev, sha256) base the Studio opened (stale ->
 *     BBF_E_CONFLICT, nothing written), plus verified package pins (bbf_pin_add_verified, holder "content");
 *   - frames: producer-owned BGRA8 premultiplied bbf_video_frame, copied into the viewport texture on the UI thread and
 *     released exactly once there (counters below); picking uses the coordinates of the displayed frame and only while
 *     the displayed frame IS the session's last orbit frame. */
#ifndef BB_DIRECTOR_H
#define BB_DIRECTOR_H
#include "bbf/bbf_core.h"
#include <stdint.h>
#include <stddef.h>

#define BB_DS_MAX_OBJ 48
#define BB_DS_MAX_SHOT 24
#define BB_DS_MAX_PACK 8
#define BB_DS_MAX_SCENES 64
#define BB_DS_LIGHTS 3

/* overall state of the Studio page */
enum {
    BB_DS_NO_HOST = 0,          /* no native host / package manager in this run */
    BB_DS_NOT_INSTALLED,        /* bb.director with director_view@1 is not installed (engineering kit may install it) */
    BB_DS_ENGINE_UNAVAILABLE,   /* installed but the host refused it (load / table / admission): reason in err */
    BB_DS_NO_WORKSPACE,         /* no workspace / brand open */
    BB_DS_NO_SCENE,             /* engine ready, no scene open: the scene list */
    BB_DS_OPENING,              /* a session is being opened (assets leased on a host job) */
    BB_DS_READY,                /* a session is open */
    BB_DS_OPEN_FAILED           /* the last open was refused: open_status / err (NOT_FOUND vs VERIFY distinct) */
};
/* one pinned pack of the open scene, as the package manager reports it now */
enum { BB_PACK_OK = 0, BB_PACK_NOT_INSTALLED, BB_PACK_OTHER_VERSION, BB_PACK_MISMATCH, BB_PACK_UNKNOWN };

typedef struct bb_ds_obj { char id[72], asset[72]; double pos[3], rot[3]; } bb_ds_obj;
typedef struct bb_ds_shot { char id[72]; double pos[3], target[3], fov; int order; } bb_ds_shot;
typedef struct bb_ds_pack { char id[129], version[65], sha256[65], installed_version[65]; int state; } bb_ds_pack;
typedef struct bb_ds_light { double pos[3], intensity, cct; int enabled, edited; } bb_ds_light;
typedef struct bb_ds_scene_row { char id[37], content_id[37], title[160], sha256[65]; long long rev, scene_rev; } bb_ds_scene_row;

typedef struct bb_ds {
    int state;
    int open_status;                 /* bbf status of the last refused open (BBF_E_NOT_FOUND / BBF_E_VERIFY / ...) */
    int last_status;                 /* bbf status of the last operation (render / edit / save ...) */
    char err[400];                   /* engineering detail for the log / evidence (the UI shows localised text) */
    char engine_version[32];
    int busy;                        /* a session job is in flight */
    const char *busy_what;           /* i18n key of what it is doing */
    int install_running, install_status;
    /* scene list of the open workspace */
    bb_ds_scene_row scenes[BB_DS_MAX_SCENES];
    int nscenes, scenes_status;
    /* the open scene (mirror of the session, updated on every accepted edit) */
    char scene_id[37], content_id[37], title[160], title_fa[160];   /* title: en (fa when en is empty); title_fa: fa (FA UI) */
    long long scene_rev;             /* revision inside the scene (engine) */
    long long doc_rev;               /* storage revision of the document entity the session was opened from (0: unsaved) */
    char doc_sha[65];                /* its sha256 (exact base of the next save) */
    bb_ds_obj obj[BB_DS_MAX_OBJ];
    int nobj;
    bb_ds_shot shot[BB_DS_MAX_SHOT];
    int nshot;
    bb_ds_pack pack[BB_DS_MAX_PACK];
    int npack;
    bb_ds_light light[BB_DS_LIGHTS];
    int lights_edited;               /* session-only lighting edits exist (DS-08: never saved, said so) */
    int dirty;                       /* accepted edits not saved */
    int selected;                    /* object index or -1 */
    int selected_shot;               /* shot index or -1 */
    int view_shot;                   /* -1 orbit (perspective), else the shot shown in the viewport */
    float yaw, pitch, dist;          /* orbit */
    /* viewport frame (orbit or shot) and the shot preview, as RGBA copies for the UI texture */
    uint64_t vp_tex, pv_tex;         /* cui_texture (opaque) */
    int vp_w, vp_h, pv_w, pv_h;      /* size of what the textures hold */
    int vp_is_orbit;                 /* the displayed viewport frame is an orbit frame */
    uint64_t vp_seq;                 /* render sequence of the displayed viewport frame */
    uint64_t orbit_seq;              /* sequence of the session's last orbit render (pick target) */
    int want_w, want_h;              /* viewport size the UI asked for (pixels) */
    char pv_shot[72];                /* shot the preview shows */
    /* last save */
    int save_status;
    long long saved_rev;             /* storage revision the last save created */
    int pins_status, pins_added;
    /* counters (tests / evidence) */
    unsigned frames_received, frames_released, renders, picks, edits_ok, edits_refused, opens, closes, saves, conflicts;
    unsigned stale_picks;
    /* PH05-DS-I02 (B1): a frame counts as DISPLAYED only once it is in a texture of a live UI context. A frame that arrives
     * with no UI context is released (exactly once, as every frame) and counted here instead; the viewport keeps no
     * displayed size for it and the frame is requested again as soon as a context is attached. */
    unsigned frames_displayed, frames_undisplayed, ctx_attaches;
    int canvas_px_w, canvas_px_h;    /* drawable viewport canvas in device pixels, as the UI last reported it */
    /* PH05-DS-I02 (GPU consolidation): the user's renderer choice and what the engine REALLY used for the last frame
     * (director_view@1 amendment A1 frame_info; engines without it report nothing and the Studio stays on CPU) */
    int want_gpu;                    /* user asked for the GPU renderer (engineering build, runtime installed) */
    int gpu_runtime_installed;       /* bb.director.gpu.r3d is installed (optional runtime; absent -> CPU, no prompt) */
    int engine_reports_backend;      /* the engine's table carries frame_info (amendment A1) */
    int backend_used;                /* 0 unknown, 1 cpu, 2 gpu: the LAST displayed viewport frame */
    int gpu_status;                  /* bbf status of the GPU path for that frame (0: used or not asked) */
    int gpu_budget_ms;
    char gpu_reason[240];
    unsigned gpu_frames, cpu_frames;
    /* hidden-view session cleanup: the Studio page was not shown -> a clean, stored session is closed (runtime / driver
     * unmapped) and reopened when shown again; an unsaved session is kept and only parked on the CPU */
    unsigned hidden_closes, hidden_parks, hidden_resumes, hidden_unloads;
    /* pin cleanup after a failed save (observable, retried): pins this Studio added and could not release yet */
    int pin_cleanup_pending, pin_cleanup_status;
    unsigned pin_cleanup_failures, pin_cleanup_retries;
    /* PH05-DS-I03 (DM1/DM2): shot cameras are framed for vertical video. The scene contract stores no shot aspect, so the
     * Studio presents every shot at the product's 9:16 (rendered by the engine at that aspect; nothing is cropped). In a
     * shot view the viewport frame is the 9:16 box that fits the canvas (want_w x want_h) and the canvas letterboxes it. */
    uint64_t th_tex[BB_DS_MAX_SHOT];  /* shot strip thumbnails (9:16 renders of each shot; 0 = not rendered yet) */
    int th_w, th_h;
    unsigned thumbs_rendered;
    int pv_want_w, pv_want_h;        /* portrait preview render size (device pixels, 9:16) */
    /* PH05-DS-I03 (DM5): scene-level undo / redo of accepted working-copy edits (objects, shot cameras, session lights).
     * Undo is an ordinary edit of the open session: it never touches a stored revision and is cleared on open / reopen /
     * close; Save stays explicit. */
    int undo_n, redo_n;
    unsigned undos, redos;
    /* PH05-DS-I03 (QA02-F4): after the hidden-view park render the engine's pick reference is not the displayed frame;
     * picking is refused until the first viewport frame after the resume is displayed */
    int pick_guard;
    unsigned picks_refused_guard;
    unsigned pick_refs;              /* CPU pick references rendered for picks on GPU frames */
    /* PH05-DS-I04 (QA03-F4): the DISPLAYED viewport frame is stamped with what it shows - orbit camera, working-copy
     * generation and size. A pick is taken only while that stamp equals the current working copy and viewport
     * (otherwise refused: BBF_E_STATE, nothing selected); the CPU pick reference of a GPU frame renders the stamped
     * camera at the stamped size; a pick result naming an object the working copy no longer has selects nothing. */
    uint64_t scene_gen;              /* working-copy generation: +1 on every accepted edit / undo / redo / open */
    float vp_yaw, vp_pitch, vp_dist; /* orbit camera of the displayed viewport frame */
    uint64_t vp_gen;                 /* working-copy generation the displayed viewport frame was rendered from */
    unsigned picks_refused_stale_frame;   /* refused: camera / scene / size changed after the displayed frame */
    unsigned picks_refused_stale_object;  /* result named an object the working copy does not have */
    /* PH05-DS-I03 (QA02-F3): the Content Domain stage of the scene's content item and the outcome of the last save under
     * the canonical storage policy (approved -> demoted to review in the same write; scheduled / published -> refused,
     * nothing written) */
    char content_stage[24];          /* "" unknown / no content item */
    int save_demoted;                /* the last save demoted approved content to review */
    char save_reason[48];            /* policy reason of a refused save ("publication_active", ...) or "" */
} bb_ds;

const bb_ds *bb_ds_get(void);
/* once per frame on the UI thread: binds the host and the open workspace, completes the finished job, starts the next.
 * ui is the cui_ctx* the textures belong to (NULL: headless model tests; frames are still copied and released). Returns
 * 1 while work is pending (the shell asks for a timed wake). */
int bb_ds_poll(void *ui, void *host /* bbf_host* */, void *jobs /* bbf_jobs* */);
/* user actions (each returns BBF_OK when accepted, or why it is refused; the work runs on the next poll) */
int bb_ds_install_engineering(void);              /* engineering kit only: trust the TEST key and import the packages */
int bb_ds_refresh_scenes(void);
int bb_ds_new_scene(const char *title);           /* creates a content item + an unsaved scene and opens it */
int bb_ds_new_scene_for(const char *content_id, const char *title);   /* BB-PRODUCT-I01: bound to that exact live item */
int bb_ds_open_scene(const char *scene_doc_id);   /* opens the stored head */
int bb_ds_open_scene_of(const char *scene_doc_id, const char *content_id);   /* BB-PRODUCT-I01: only if bound to that item */
void bb_ds_orbit(float dyaw, float dpitch, float dzoom);
void bb_ds_viewport(int w, int h);                /* drawable canvas size in DEVICE pixels (points x pixel ratio) */
void bb_ds_view(int shot_index);                  /* -1 perspective orbit, else show that shot in the viewport */
int bb_ds_pick(float fx, float fy);               /* coordinates in the DISPLAYED frame's pixels */
int bb_ds_select(int obj_index);
int bb_ds_move(int obj_index, const double pos[3], const double rot[3]);
int bb_ds_set_shot(int shot_index, const double pos[3], const double target[3], double fov);
int bb_ds_preview(int shot_index);
int bb_ds_set_light(int index, const double pos[3], double intensity, double cct, int enabled);
int bb_ds_save(void);                             /* manual save (DS-06): verified pins, then the document; all or nothing */
/* fault injection (compiled only with BB_FAULT_INJECTION; BBF_E_UNSUPPORTED otherwise - never in a product build):
 * the next save fails at 1 = the document write (BBF_E_IO), 2 = the first verified pin, 3 = the SECOND pin (partial pin
 * acquisition: one pin already added), and 4 = additionally the release of the pins this attempt added fails once */
int bb_ds_test_fail_next(int what);
/* NEGATIVE CONTROL ONLY (BB_FAULT_INJECTION test builds; BBF_E_UNSUPPORTED otherwise): 1 restores the PH05-DS-I03
 * picking rule (sequence + guard only, reference rendered at the CURRENT camera) so U166/U167 can prove they fail on it */
int bb_ds_test_pick_legacy(int on);
/* fault injection (BB_FAULT_INJECTION test builds only): the next pick result names this object id instead of the engine's
 * answer (an identity the working copy does not have: a deleted / stale object); NULL clears */
int bb_ds_test_pick_result(const char *object_id);
int bb_ds_set_gpu(int on);                        /* renderer choice: 1 GPU (truthful CPU fallback), 0 CPU */
int bb_ds_retry_pin_cleanup(void);
int bb_ds_undo(void);                             /* PH05-DS-I03: undo the last accepted edit of the working copy */
int bb_ds_redo(void);
void bb_ds_preview_size(int w, int h);            /* portrait preview size in device pixels (9:16) */
int bb_ds_shot_box(int canvas_w, int canvas_h, int *w, int *h);   /* the 9:16 box that fits a canvas (0 = too small) */                /* release pins a failed save could not release (also retried on save / close) */
/* once per shell frame (after the page): when the Studio page was not drawn this frame, hidden-view cleanup applies */
int bb_ds_frame_end(void *host, void *jobs);
int bb_ds_reopen(void);                           /* discard the session, open the stored head again */
int bb_ds_close(void);                            /* close the session (back to the scene list) */
/* bounded: closes the session and waits until no Studio job runs (workspace switch, shutdown); BBF_E_BUSY on timeout */
int bb_ds_quiesce(int timeout_ms);
void bb_ds_forget_textures(void);                /* the CUI context that owned them is gone */
int bb_ds_pending(void);                         /* a job runs or a request is queued */
/* tests: run polls until idle (no job, nothing queued) or timeout; returns 1 idle */
int bb_ds_wait_idle(void *ui, int timeout_ms);
/* tests: RGBA copy of the displayed viewport frame (borrowed until the next poll) */
const uint8_t *bb_ds_viewport_rgba(int *w, int *h);
/* i18n key of a status for the user (NOT_FOUND / VERIFY / BUSY / CONFLICT ... each distinct) */
const char *bb_ds_status_key(int status);
#endif
