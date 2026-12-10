/* gh_plat.h — minimal engineering host platform layer for the Media→ASR integration tests (PH06-GH01).
 * Loads native modules under module ABI 1 the way the accepted host design requires (MEDIA_ENGINE.md §6.2/§6.9):
 * SetDefaultDllDirectories at start, the active runtime.ffmpeg-min payload on the DLL search path and its DLLs pinned
 * (mapped) for the process lifetime, engine modules loaded with LoadLibraryExW(DLL_LOAD_DIR | DEFAULT_DIRS) and unloaded
 * only at active_work() == 0. Test host only; not the product host. */
#ifndef GH_PLAT_H
#define GH_PLAT_H
#include <stdint.h>
#include <stddef.h>
#include "bbf/bbf_module.h"
#include "bbf/bbf_interop.h"   /* native contract 1.5.0: frozen interop v1 + minor 1 */

typedef struct gh_module {
    void *dll;
    const bbf_module_desc *desc;
    bbf_module_inst *inst;
    bbf_host_api api;
    const void *table;
    double load_ms, create_ms;
    char path[1024];
} gh_module;

typedef struct gh_mem { int64_t working_set, peak_working_set, private_bytes, peak_private; int64_t handles, threads; } gh_mem;

double gh_now_ms(void);
void gh_sleep_ms(int ms);
void gh_mem_now(gh_mem *m);

/* pin every DLL of a runtime payload directory for the process lifetime (never freed); idempotent per directory */
int gh_runtime_pin(const char *dir, int *pinned, char *err, size_t cap);
/* load + negotiate + create + query `cap`; packages_root is what host->path(BBF_ROOT_PACKAGES) returns */
int gh_module_load(gh_module *m, const char *dll_path, const char *package_dir, const char *packages_root, const char *cap,
                   size_t min_size, char *err, size_t errcap);
/* BBF_E_BUSY while active_work() != 0; else destroy + FreeLibrary. still_mapped: 1 if the image is still mapped after */
int gh_module_unload(gh_module *m, int *still_mapped);
int gh_dll_is_loaded(const char *path);

typedef struct gh_thread gh_thread;
gh_thread *gh_thread_start(void (*fn)(void *), void *arg);
void gh_thread_join(gh_thread *t);

void gh_set_log(void *file);
int gh_log_contains(const char *needle);
#endif
