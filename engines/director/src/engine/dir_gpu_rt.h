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
#ifndef DIR_GPU_RUNTIME_VERSION
#define DIR_GPU_RUNTIME_VERSION "0.7.0"     /* exact companion version, also signed in the engine manifest */
#endif

struct dir_asset_src;
dir_gpu *dir_gpu_open_runtime(const struct dir_asset_src *src, const char *const *pack_dirs, int n_pack_dirs, int w, int h,
                              int timeout_ms, int *status, char *why, size_t whycap);
int dir_gpu_runtime_leases_live(void);   /* runtime leases this engine holds (process-wide) */
#endif
