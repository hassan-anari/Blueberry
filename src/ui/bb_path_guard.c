/* Local-path guidance (owner: B-UI). F-22 (owner disposition 2026-12-08, CR-001 r4): core keeps refusing paths through
 * cloud placeholders (OneDrive Files On-Demand and other unsupported reparse tags) with BBF_E_FORBIDDEN and never
 * hydrates them. The UI turns that refusal into localized guidance with a retry; the core's diagnostic text
 * ("unsupported reparse point (tag 0x...)") is never shown verbatim.
 *
 * Classification never opens, reads or recalls a file: bbf_path_is_local first (the only authority), then, for a
 * FORBIDDEN answer on Windows, GetFileAttributesW on the path and its existing parents. Reading attributes comes from
 * directory metadata and does not trigger hydration. A component is "online-only" when it carries
 * FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS, FILE_ATTRIBUTE_RECALL_ON_OPEN or FILE_ATTRIBUTE_OFFLINE, or when core's
 * diagnostic names a cloud reparse tag (IO_REPARSE_TAG_CLOUD_* = 0x9000x01A). The diagnostic is a secondary signal
 * only: it is not a stable contract (REQ-7 asks A for a reason code). */
#include "bb_ui_core.h"
#include "bbf/bbf_platform.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <windows.h>
#endif

#define BB_ATTR_OFFLINE 0x00001000u
#define BB_ATTR_RECALL_ON_OPEN 0x00040000u
#define BB_ATTR_RECALL_ON_DATA_ACCESS 0x00400000u

int bb_path_attrs_online_only(uint32_t attrs) {
    if (attrs == 0xFFFFFFFFu) return 0;   /* INVALID_FILE_ATTRIBUTES */
    return (attrs & (BB_ATTR_RECALL_ON_DATA_ACCESS | BB_ATTR_RECALL_ON_OPEN | BB_ATTR_OFFLINE)) != 0;
}

int bb_path_diag_cloud_tag(const char *diag) {
    const char *p = diag ? strstr(diag, "tag 0x") : NULL;
    unsigned long tag;
    char *end;
    if (!p) return 0;
    tag = strtoul(p + 6, &end, 16);
    if (end == p + 6) return 0;
    return (tag & 0xFFFF0FFFul) == 0x9000001Aul;   /* IO_REPARSE_TAG_CLOUD .. CLOUD_F */
}

#if defined(_WIN32)
static int any_component_online_only(const char *path) {
    wchar_t w[1024];
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, w, (int)(sizeof w / sizeof w[0]));
    int i;
    if (n <= 0) return 0;
    for (i = 0; i < n; i++) if (w[i] == L'/') w[i] = L'\\';
    for (;;) {
        DWORD a = GetFileAttributesW(w);
        wchar_t *cut;
        if (a != INVALID_FILE_ATTRIBUTES && bb_path_attrs_online_only((uint32_t)a)) return 1;
        cut = wcsrchr(w, L'\\');
        if (!cut || cut == w || (cut == w + 2 && w[1] == L':')) return 0;   /* stop at the drive root */
        *cut = 0;
    }
}
#endif

int bb_path_classify(const char *path, bbf_error *diag) {
    bbf_error e;
    int rc;
    if (!path || !*path) return BB_PATH_INVALID;
    memset(&e, 0, sizeof e);
    rc = bbf_path_is_local(path, &e);
    if (diag) *diag = e;
    if (rc == BBF_OK) return BB_PATH_LOCAL;
    if (rc == BBF_E_ARG) return BB_PATH_INVALID;
    if (rc != BBF_E_FORBIDDEN) return BB_PATH_REFUSED;
    if (bb_path_diag_cloud_tag(e.message)) return BB_PATH_ONLINE_ONLY;
#if defined(_WIN32)
    if (any_component_online_only(path)) return BB_PATH_ONLINE_ONLY;
#endif
    return BB_PATH_REFUSED;
}

const char *bb_path_verdict_key(int verdict) {
    switch (verdict) {
    case BB_PATH_LOCAL: return "path.local";
    case BB_PATH_ONLINE_ONLY: return "path.online_only";
    case BB_PATH_INVALID: return "path.invalid";
    default: return "path.refused";
    }
}
