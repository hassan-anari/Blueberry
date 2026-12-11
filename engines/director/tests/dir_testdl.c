#include "dir_testdl.h"
#include "director_3d_gpu.h"
#include "../src/core/bb3d_sys.h"
#include <stdio.h>
#include <stdlib.h>
#if defined(_WIN32)
#include <windows.h>
void *dir_test_dl_open(const char *path) {
    wchar_t *wp = bb3d_utf8_to_wide(path); HMODULE h;
    if (!wp) return NULL;
    h = LoadLibraryExW(wp, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    free(wp); return (void *)h;
}
void *dir_test_dl_sym(void *lib, const char *sym) { return lib ? (void *)GetProcAddress((HMODULE)lib, sym) : NULL; }
void dir_test_dl_close(void *lib) { if (lib) FreeLibrary((HMODULE)lib); }
#else
#include <dlfcn.h>
void *dir_test_dl_open(const char *path) { return path ? dlopen(path, RTLD_NOW | RTLD_LOCAL) : NULL; }
void *dir_test_dl_sym(void *lib, const char *sym) { return lib ? dlsym(lib, sym) : NULL; }
void dir_test_dl_close(void *lib) { if (lib) dlclose(lib); }
#endif
static void rel_lib(void *u) { dir_test_dl_close(u); }
dir_gpu *dir_test_gpu_open_path(const char *dll, const char *const *pack_dirs, int n, int w, int h, int timeout_ms, char *why, size_t wc) {
    void *lib; bb3d_gpu_get_backend_fn get; const bb3d_gpu_backend *be;
    if (!dll || bb3d_file_size(dll) < 0) return dir_gpu_open_backend(NULL, NULL, NULL, pack_dirs, n, w, h, timeout_ms, why, wc);
    if (!(lib = dir_test_dl_open(dll))) { snprintf(why, wc, "GPU backend could not be loaded (missing runtime or incompatible binary)"); return NULL; }
    if (!(get = (bb3d_gpu_get_backend_fn)dir_test_dl_sym(lib, BB3D_GPU_GET_BACKEND_SYMBOL))) { snprintf(why, wc, "GPU backend has no %s symbol", BB3D_GPU_GET_BACKEND_SYMBOL); dir_test_dl_close(lib); return NULL; }
    if (!(be = get())) { snprintf(why, wc, "GPU backend returned no table"); dir_test_dl_close(lib); return NULL; }
    return dir_gpu_open_backend(be, rel_lib, lib, pack_dirs, n, w, h, timeout_ms, why, wc);
}
