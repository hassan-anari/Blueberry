/* Internal platform helpers shared by src/core and src/platform (not public ABI). Owner: A-CORE. */
#ifndef BBF_PLATFORM_INTERNAL_H
#define BBF_PLATFORM_INTERNAL_H
#include <stdint.h>
int bbf_platform_main_recorded(void);   /* 1 after bbf_platform_init */
int64_t bbf__fault_clock_offset(void);  /* 0 unless BBF_FAULT_INJECTION set BBF_FAULT_CLOCK_OFFSET */
#include <stdio.h>
FILE *bbf__fopen_utf8(const char *path, const char *mode);   /* _wfopen on Windows */
/* F-14: bounds-checked REPARSE_DATA_BUFFER parser (portable so it is unit-tested on every host). */
#include <stddef.h>
#define BBF__REPARSE_TAG_SYMLINK     0xA000000CUL
#define BBF__REPARSE_TAG_MOUNT_POINT 0xA0000003UL
enum { BBF__REPARSE_OK = 0, BBF__REPARSE_MALFORMED = -1, BBF__REPARSE_UNSUPPORTED = -2, BBF__REPARSE_NOMEM = -3 };
int bbf__reparse_parse(const unsigned char *buf, size_t len, uint32_t *tag, uint32_t *flags, uint16_t **target,
                       size_t *target_len);
/* F-21: fail-closed classification of a reparse target (see bbf_fs.c) */
enum { BBF__NT_FORBIDDEN = 0, BBF__NT_DRIVE = 1, BBF__NT_VOLUME = 2, BBF__NT_RELATIVE = 3 };
int bbf__nt_target_classify(const uint16_t *t, size_t n, int relative, size_t *path_off);
size_t bbf__nt_volume_token(const uint16_t *t, size_t n);
#if defined(_WIN32)
#include <wchar.h>
/* CR-C-05: UTF-8 -> UTF-16 for Win32 file APIs; long drive paths normalised then "\\?\"-prefixed; UNC/device/NT
 * forms verbatim. NULL for invalid UTF-8. Owned (free()). */
wchar_t *bbf__wpath(const char *utf8);
#endif
/* reads a file in chunks (shared read, sharing violation -> BBF_E_BUSY) */
int bbf__read_chunks(const char *path, int (*fn)(void *user, const void *data, size_t n), void *user);
/* PH03 A03/A04: read-only observer open of a file other SQLite connections use: Windows FILE_SHARE_READ|WRITE (never
 * DELETE; see bbf_file.c for why). POSIX: same as BBF_FILE_READ. bbf__path_size: size by path without any handle
 * (1 = exists, 0 = absent, < 0 = refused/unreadable). */
struct bbf_file;
struct bbf_error;
int bbf__file_open_observer(const char *path, struct bbf_file **out, struct bbf_error *err);
int bbf__path_size(const char *path, uint64_t *size);
/* BB-CORE-RA01 (RA-1): OS physical memory in MiB for the shared heavy-job admission (src/core/bbf_admission.c).
 * The same OS facts as the Semantic component's bbsem_system_memory_mib (engines/semantic/src/bbsem_model.c, which is
 * unchanged and stays the component's own last-line check): Windows GlobalMemoryStatusEx ullTotalPhys/ullAvailPhys,
 * Linux /proc/meminfo MemTotal/MemAvailable. One cheap query per call, made only on demand (a heavy admission or a
 * diagnostic read); nothing samples it in the background. 0 = OK, -1 = unavailable (callers fail closed). */
int bbf__system_memory_mib(int64_t *total_mib, int64_t *available_mib);
#endif
