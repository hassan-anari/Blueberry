/* Blueberry bounded streaming file access and link detection (PH02-CR-002 D-02, contract v1.2.0).
 *
 * Interface + implementation owner: A-CORE (src/platform/bbf_file.c). Consumers: D (archive extraction, downloads,
 * update staging), C (asset import), core (bbf_net_download). Conventions: bbf_contract.h.
 *
 * Safety model (every open):
 *   - the path must pass bbf_path_is_local() (no UNC / device / NT namespace / mapped or SUBST-to-UNC drive, no
 *     existing link that resolves to a network share or an unsupported reparse point) -> else BBF_E_FORBIDDEN;
 *   - the final component is never followed: an existing symbolic link, junction or other reparse point (Windows,
 *     FILE_FLAG_OPEN_REPARSE_POINT + attribute check) or symlink (POSIX, O_NOFOLLOW) is refused with BBF_E_FORBIDDEN;
 *   - only regular disk files are opened (directories, devices, pipes, consoles -> BBF_E_FORBIDDEN);
 *   - writers are bounded: the file can never grow beyond max_bytes (existing bytes count when appending); a write that
 *     would exceed it writes nothing and returns BBF_E_UNSAFE. max_bytes 0 is rejected for writers (BBF_E_ARG):
 *     every writer states its bound;
 *   - BBF_FILE_CREATE_NEW never replaces anything (atomic create; an existing file or link -> BBF_E_CONFLICT).
 * Handles are used by one thread at a time ("owner"). Files are opened without inheritance; Windows writers deny
 * other writers and deleters while open.
 */
#ifndef BBF_FILE_H
#define BBF_FILE_H
#include "bbf_core.h"
BBF_EXTERN_C_BEGIN

typedef struct bbf_file bbf_file;

typedef enum bbf_file_mode {
    BBF_FILE_READ = 0,          /* existing regular file, read-only, shared for reading */
    BBF_FILE_CREATE_NEW = 1,    /* new file only (fails with BBF_E_CONFLICT if anything exists at path) */
    BBF_FILE_APPEND = 2,        /* existing regular file (or new), positioned at its end (resumable downloads) */
    BBF_FILE_TRUNCATE = 3       /* existing regular file (or new), emptied first */
} bbf_file_mode;

/* max_bytes: readers ignore it (0 allowed); writers must give the largest size the file may reach. */
BBF_API int bbf_file_open(const char *path, int mode, uint64_t max_bytes, bbf_file **out, bbf_error *err);
/* *got = bytes read; 0 with BBF_OK = end of file */
BBF_API int bbf_file_read(bbf_file *f, void *buf, size_t cap, size_t *got, bbf_error *err);
BBF_API int bbf_file_write(bbf_file *f, const void *buf, size_t n, bbf_error *err);
BBF_API int bbf_file_size(bbf_file *f, uint64_t *size);
/* durably flushes data and metadata (FlushFileBuffers / fsync); BBF_E_DISK_FULL / BBF_E_IO on failure */
BBF_API int bbf_file_flush(bbf_file *f, bbf_error *err);
BBF_API int bbf_file_close(bbf_file *f);                 /* NULL is a no-op returning BBF_OK */

/* 1 when path itself is a symbolic link, junction or any other reparse point (Windows) / a symlink (POSIX), without
 * following it; 0 when it is not; BBF_E_NOT_FOUND when nothing exists; BBF_E_ARG for NULL/empty; other negative status
 * when it cannot be inspected. Predicate for callers that must refuse links (fails closed: treat < 0 as refusal). */
BBF_API int bbf_path_is_link(const char *path);

/* v1.4 additive (PH03 CR-D1): advisory cross-process lock on a lock file (created when missing, never deleted).
 * shared != 0: any number of shared holders; exclusive: one holder and no shared ones. Never waits: a conflicting
 * holder in this or another process -> BBF_E_BUSY. Windows: LockFileEx on a handle opened without following a final
 * reparse point (local volume only); POSIX: flock (per open file description, so it also excludes within a process).
 * Byte 0, length 1: the same lock storage takes on <packages_root>/packages.lock (bb_stg_lock_named), so both agree.
 * The lock ends at bbf_file_unlock or when the process exits. Thread: any. */
typedef struct bbf_file_lock bbf_file_lock;
BBF_API int bbf_file_lock_acquire(const char *lock_path, int shared, bbf_file_lock **out, bbf_error *err);
BBF_API void bbf_file_unlock(bbf_file_lock *l);          /* NULL is a no-op */

BBF_EXTERN_C_END
#endif
