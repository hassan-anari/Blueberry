/* TEST ONLY (never linked into bb_director): loads GPU backend test doubles / an installed backend file by path for the
 * accepted engineering harnesses (fallback doubles, raw/precheck memory controls). The product route is dir_gpu_rt.c. */
#ifndef DIR_TESTDL_H
#define DIR_TESTDL_H
#include "dir_gpu.h"
void *dir_test_dl_open(const char *path);   /* Windows: LoadLibraryExW(LOAD_WITH_ALTERED_SEARCH_PATH); POSIX: dlopen */
void *dir_test_dl_sym(void *lib, const char *sym);
void dir_test_dl_close(void *lib);
/* the pre-M-GPU01 path route, kept for the harnesses: load, resolve bb3d_gpu_get_backend, open; FreeLibrary on release */
dir_gpu *dir_test_gpu_open_path(const char *dll_path, const char *const *pack_dirs, int n_pack_dirs, int w, int h, int timeout_ms, char *why, size_t whycap);
#endif
