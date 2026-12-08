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
#endif
