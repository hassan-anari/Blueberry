/* PH05-M-GPU01 — verified runtime acquisition of the optional GPU backend. See dir_gpu_rt.h. */
#include "dir_gpu_rt.h"
#include "dir_assets.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const bbf_host_services_v1 *svc; bbf_runtime_lease *lease; } rt_hold;
static volatile int g_rt_live;
int dir_gpu_runtime_leases_live(void) { return g_rt_live; }

static void rt_release(void *user) {   /* dir_gpu calls this once, after the last backend call */
    rt_hold *h = (rt_hold *)user;
    if (!h) return;
    if (h->lease) h->svc->runtime_release(h->lease);
    free(h);
    __sync_sub_and_fetch(&g_rt_live, 1);
}

dir_gpu *dir_gpu_open_runtime(const dir_asset_src *src, const char *const *pack_dirs, int n_pack_dirs, int w, int h,
                              int timeout_ms, int *status, char *why, size_t wc) {
    bbf_runtime_info info; bbf_error e; rt_hold *hold; bb3d_gpu_get_backend_fn get; const bb3d_gpu_backend *be; dir_gpu *g; int st;
    if (status) *status = BBF_E_UNAVAILABLE;
    if (why && wc) why[0] = 0;
    if (!src || !dir_asset_src_usable(src) || !src->svc->runtime_acquire || !src->svc->runtime_symbol || !src->svc->runtime_release) {
        snprintf(why, wc, "host offers no runtime services (native contract 1.5.0 host required): CPU renderer");
        return NULL;
    }
    if (!(hold = (rt_hold *)calloc(1, sizeof *hold))) { if (status) *status = BBF_E_INTERNAL; snprintf(why, wc, "out of memory"); return NULL; }
    hold->svc = src->svc;
    memset(&info, 0, sizeof info); info.abi = 1; info.size = (uint32_t)sizeof info;
    memset(&e, 0, sizeof e);
    st = src->svc->runtime_acquire(src->module_ctx, DIR_GPU_RUNTIME_ID, &hold->lease, &info, &e);
    if (st != BBF_OK || !hold->lease) {
        if (status) *status = st != BBF_OK ? st : BBF_E_INTERNAL;
        snprintf(why, wc, "GPU runtime %s refused (%d: %.200s): CPU renderer", DIR_GPU_RUNTIME_ID, st, e.message);
        free(hold); return NULL;
    }
    __sync_add_and_fetch(&g_rt_live, 1);
    /* identity: the host reports what it leased; the engine accepts only its bound version and the bb3d_gpu@2 interface */
    if (!info.version || strcmp(info.version, DIR_GPU_RUNTIME_VERSION) || !info.interface_abi || strcmp(info.interface_abi, DIR_GPU_INTERFACE_ABI)) {
        if (status) *status = BBF_E_INCOMPATIBLE;
        snprintf(why, wc, "GPU runtime %s@%s interface %s is not %s@%s %s: CPU renderer", DIR_GPU_RUNTIME_ID, info.version ? info.version : "?",
                 info.interface_abi ? info.interface_abi : "(none)", DIR_GPU_RUNTIME_ID, DIR_GPU_RUNTIME_VERSION, DIR_GPU_INTERFACE_ABI);
        rt_release(hold); return NULL;
    }
    get = (bb3d_gpu_get_backend_fn)src->svc->runtime_symbol(hold->lease, DIR_GPU_RUNTIME_LIBRARY, BB3D_GPU_GET_BACKEND_SYMBOL);
    if (!get || !(be = get())) {
        if (status) *status = BBF_E_INCOMPATIBLE;
        snprintf(why, wc, "GPU runtime exposes no %s!%s: CPU renderer", DIR_GPU_RUNTIME_LIBRARY, BB3D_GPU_GET_BACKEND_SYMBOL);
        rt_release(hold); return NULL;
    }
    if (be->api_version != BB3D_GPU_API_VERSION) {
        if (status) *status = BBF_E_INCOMPATIBLE;
        snprintf(why, wc, "GPU backend api_version %u is not %d: CPU renderer", be->api_version, BB3D_GPU_API_VERSION);
        rt_release(hold); return NULL;
    }
    g = dir_gpu_open_backend(be, rt_release, hold, pack_dirs, n_pack_dirs, w, h, timeout_ms, why, wc);   /* owns `hold` now */
    if (status) *status = g ? BBF_OK : BBF_E_UNAVAILABLE;
    return g;
}
