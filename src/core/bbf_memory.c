/* Core allocator and string helpers. Owner: A-CORE. New in Phase 02 (PR #9 used malloc/free directly). */
#include "bbf/bbf_core.h"
#include <stdlib.h>
#include <string.h>

static void *def_alloc(void *user, size_t n) { (void)user; return malloc(n ? n : 1); }
static void def_free(void *user, void *p) { (void)user; free(p); }
static const bbf_allocator DEFAULT_ALLOC = { BBF_ALLOCATOR_ABI, (uint32_t)sizeof(bbf_allocator), NULL, def_alloc, def_free };

const bbf_allocator *bbf_default_allocator(void) { return &DEFAULT_ALLOC; }
void *bbf_alloc(size_t n) { return DEFAULT_ALLOC.alloc(DEFAULT_ALLOC.user, n); }
void bbf_free(void *p) { if (p) DEFAULT_ALLOC.free(DEFAULT_ALLOC.user, p); }

char *bbf_strdup(const char *s) {
    size_t n;
    char *o;
    if (!s) return NULL;
    n = strlen(s);
    o = (char *)bbf_alloc(n + 1);
    if (o) memcpy(o, s, n + 1);
    return o;
}

size_t bbf_strlcpy(char *dst, const char *src, size_t cap) {
    size_t n = src ? strlen(src) : 0;
    if (cap) {
        size_t c = n < cap - 1 ? n : cap - 1;
        if (c) memcpy(dst, src, c);
        dst[c] = 0;
    }
    return n;
}
