/* Optional GPU backend host (PH05 M4, TB-012). The R3D/raylib backend (bb3d_gpu_r3d.dll, boundary gpu/director_3d_gpu.h
 * v2) is loaded only on request and is never required: every failure path ends on the CPU renderer.
 *
 * Isolation model (does not assume the historical freeze's root cause):
 *   - All backend calls run on ONE dedicated GPU thread that owns the GL context, its own bb3d_world (geometry cache)
 *     and its own material library. The host thread never touches GL and never blocks without a bound.
 *   - Each frame is a command carrying a private copy of the renderer scene; the host waits with a timeout
 *     (default 2000 ms). On timeout the backend is declared HUNG: the host abandons it (the thread is detached and
 *     frees everything it owns if it ever returns), switches to CPU and refuses further GPU use in this process.
 *   - The GPU thread waits on a condition variable between commands (no polling, no idle rendering).
 *   - close() with an in-flight frame (window close during rendering) is bounded the same way.
 * This bounds the user-visible effect of a driver/backend stall to one timeout; it does not claim to remove a stall
 * that only reproduces on owner hardware (that acceptance stays open). */
#ifndef DIR_GPU_H
#define DIR_GPU_H
#include "dir_render.h"
#include "director_3d_gpu.h"

typedef enum { DIR_GPU_OFF = 0, DIR_GPU_READY, DIR_GPU_FAILED, DIR_GPU_HUNG } dir_gpu_state;

typedef struct dir_gpu dir_gpu;
typedef struct {
    double load_ms, precheck_ms, create_ms;
    int frames, timeouts, failures, live_objects_after_destroy, target_recreations[2];
    double last_frame_ms; char renderer[160]; int software;
} dir_gpu_info;

/* PH05-M-GPU01: the engine never maps the backend itself. The caller hands over a backend table it obtained from a
 * verified source (product: dir_gpu_rt.c, host runtime lease `bb.director.gpu.r3d`, interface bb3d_gpu@2; tests: a test
 * double loaded by tests/dir_testdl.c) plus a release callback that keeps the backend's code mapped until it is called:
 * it runs exactly once, after the last backend call - on the closing thread after a clean close, on the abandoned GPU
 * thread when (if) a hung call returns, or immediately on a refused open. NULL backend = not installed.
 * Runs the backend's safe precheck (throw-away context) and create on the GPU thread. NULL + why on any failure
 * (incompatible api_version, precheck refusal, thread failure); the release callback has then been called or handed to
 * an abandoned thread. */
typedef void (*dir_gpu_release_fn)(void *user);
dir_gpu *dir_gpu_open_backend(const bb3d_gpu_backend *be, dir_gpu_release_fn rel, void *rel_user, const char *const *pack_dirs,
                              int n_pack_dirs, int w, int h, int timeout_ms, char *why, size_t whycap);
/* Renders the session's orbit viewport (vertical = 0) or a shot preview through the GPU backend. Returns 0 ok,
 * -1 failure (backend error -> FAILED), -2 timeout (HUNG). The frame is RGBA w x h (shot: long edge = long_px). */
int dir_gpu_render_viewport(dir_gpu *g, dir_session *ss, int w, int h, bb3d_frame *out);
int dir_gpu_render_shot(dir_gpu *g, dir_session *ss, const char *shot_id, int vertical, int long_px, bb3d_frame *out);
dir_gpu_state dir_gpu_get_state(const dir_gpu *g);
int dir_gpu_inflight(const dir_gpu *g);   /* 1 while a frame is inside the backend */
void dir_gpu_get_info(const dir_gpu *g, dir_gpu_info *info);
/* Destroys every GPU object and the context on the GPU thread, joins it (bounded). Returns 0 clean, -2 abandoned. */
int dir_gpu_close(dir_gpu *g, int timeout_ms);
/* PH05-DS-I02 (C4) per-command GPU budget: 2000 ms floor + 1 ms per 1000 device pixels of the request, capped at 8000 ms
 * (1280x720 -> 2921 ms, 1600x1100 -> 3760 ms, 1920x1080 -> 4073 ms). A command that exceeds it abandons the backend
 * (bounded), the frame is rendered on the CPU, GPU stays off for the session and - as before - for the process. */
int dir_gpu_budget_ms(int w, int h);
/* 0, or the bbf status of a process-wide GPU refusal (stall earlier: BBF_E_TIMEOUT; precheck refused the driver:
 * BBF_E_UNSUPPORTED) with its reason; the caller then renders on the CPU without acquiring the runtime */
int dir_gpu_process_refusal(char *why, size_t whycap);
int dir_gpu_threads_alive(void);     /* GPU threads not yet finished (process-wide; 0 after clean closes) */
int dir_gpu_backends_held(void);
#define DIR_GPU_DIAG_REUSE_PRECHECK 1u   /* F4 diagnosis: skip the throw-away probe context after the first successful precheck */
void dir_gpu_diag_set(unsigned flags);     /* backend references not yet released (process-wide; counts abandoned threads too) */
#endif
