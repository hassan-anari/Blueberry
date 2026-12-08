/* Internal platform helpers shared by src/core and src/platform (not public ABI). Owner: A-CORE. */
#ifndef BBF_PLATFORM_INTERNAL_H
#define BBF_PLATFORM_INTERNAL_H
#include <stdint.h>
int bbf_platform_main_recorded(void);   /* 1 after bbf_platform_init */
int64_t bbf__fault_clock_offset(void);  /* 0 unless BBF_FAULT_INJECTION set BBF_FAULT_CLOCK_OFFSET */
#include <stdio.h>
FILE *bbf__fopen_utf8(const char *path, const char *mode);   /* _wfopen on Windows */
#endif
