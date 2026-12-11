/* PH05-M-GPU01 — the Director's only route to the optional GPU backend (F8 / IR-11 closed through CR-002 RUNTIME_TRUST).
 *
 *   runtime_acquire(module_ctx, "bb.director.gpu.r3d")   the HOST: package manager re-verifies the signed runtime package
 *                                                         (exact version bound by bb.director's signed engine manifest),
 *                                                         re-hashes every library through held handles, maps them with
 *                                                         System32-only search and audits what was mapped
 *   info.interface_abi == "bb3d_gpu@2", info.version == DIR_GPU_RUNTIME_VERSION    checked here, never trusted from the DLL
 *   runtime_symbol(lease, "bb3d_gpu_r3d.dll", "bb3d_gpu_get_backend")              the runtime manifest's declared interface
 *   backend->api_version == BB3D_GPU_API_VERSION (2)                                ABI v2 kept unchanged
 *   runtime_release(lease)                               after the last backend call (dir_gpu release callback): clean
 *                                                         close, refused open, or - after a hang - when the abandoned GPU
 *                                                         thread returns; the host unmaps on its main-thread reaper
 *
 * No path, no LoadLibrary, no Mesa: the engine never maps code. Any refusal returns NULL with the host status
 * (UNAVAILABLE not installed / no services, FORBIDDEN not declared, DEPENDENCY wrong bound version, VERIFY tampered,
 * UNSAFE closure/shadowing, CONFLICT ambiguous base name, STATE generation ended, INCOMPATIBLE interface/ABI) and the
 * caller renders on the CPU (truthful fallback). Must be called inside a host call or host job of the module. */
#ifndef DIR_GPU_RT_H
#define DIR_GPU_RT_H
#include "dir_gpu.h"
#include "bbf/bbf_interop.h"

#define DIR_GPU_RUNTIME_ID      "bb.director.gpu.r3d"
#define DIR_GPU_RUNTIME_LIBRARY "bb3d_gpu_r3d.dll"
#define DIR_GPU_INTERFACE_ABI   "bb3d_gpu@2"
/* PH05-DS-I02 (C5): exact runtime identity. The canonical producer binds the accepted runtime manifest SHA-256
 * (bb.director.gpu.r3d 0.7.0: archive 12d4c0a4..e10b, package manifest f6de234c..82db, bb3d_gpu_r3d.dll 5547f840..1722);
 * the host-reported package-manifest digest (bbf_runtime_info.manifest_sha256) must
 * equal it, else BBF_E_VERIFY and CPU. Empty (test-hook identities only) = version binding alone. */
#ifndef DIR_GPU_RUNTIME_MANIFEST_SHA256
#define DIR_GPU_RUNTIME_MANIFEST_SHA256 ""
#endif
#ifndef DIR_GPU_RUNTIME_VERSION
#define DIR_GPU_RUNTIME_VERSION "0.7.0"     /* exact companion version, also signed in the engine manifest */
#endif

struct dir_asset_src;
/* PH05-M-GPU01 F4 correction (a): the verified runtime is held per Studio SESSION, not per GPU toggle. Acquire once
 * (dir_gpu_rt_acquire), open/close GPU renderers from it as often as the user switches (dir_gpu_rt_open: context, GL
 * thread and every GPU resource are still created and destroyed per switch), and release it when the session closes
 * (dir_gpu_rt_release). The lease is reference counted: the session holds one reference, every open renderer one more
 * (an abandoned hung renderer keeps its reference until its call returns), and runtime_release runs at zero, so the
 * backend, opengl32.dll and the driver are unmapped when the session ends - not on every CPU<->GPU switch, whose
 * opengl32.dll load/unload cycle leaked one OS handle per cycle with an ICD driver (diagnosis run 48595036298). */
typedef struct dir_gpu_rt dir_gpu_rt;
dir_gpu_rt *dir_gpu_rt_acquire(const struct dir_asset_src *src, int *status, char *why, size_t whycap);
dir_gpu *dir_gpu_rt_open(dir_gpu_rt *rt, const char *const *pack_dirs, int n_pack_dirs, int w, int h, int timeout_ms, char *why, size_t whycap);
void dir_gpu_rt_release(dir_gpu_rt *rt);
void dir_gpu_rt_retain(dir_gpu_rt *rt);   /* one more reference (PH05-DS-I02: a session borrowing the generation's runtime) */
/* acquire + open + drop the session reference (the renderer then owns the lease alone; unit tests / single use) */
dir_gpu *dir_gpu_open_runtime(const struct dir_asset_src *src, const char *const *pack_dirs, int n_pack_dirs, int w, int h,
                              int timeout_ms, int *status, char *why, size_t whycap);
int dir_gpu_runtime_leases_live(void);   /* runtime leases this engine holds (process-wide) */
#endif
