/* Package privilege classes (pure). Owner: D-PACKAGES after G0 GO (seeded by A-CORE).
 * Provenance: PR #9 spikes/unified_foundation/src/core/bbf_pkg.c bbf_pkg_class_of @ e078bf7 — kind vocabulary
 * identical. Change (PH02-DEC-014): unknown kinds map to BBF_PKG_UNKNOWN (rejected, fail-closed); PR #9 mapped any
 * unknown kind to DATA. "catalog" added explicitly as DATA (PR #9 relied on the default). */
#include "bbf/bbf_pkg.h"
#include <string.h>

int bbf_pkg_class_of(const char *kind) {
    static const struct { const char *kind; int cls; } map[] = {
        { "native_module", BBF_PKG_NATIVE }, { "asr-runtime", BBF_PKG_NATIVE }, { "media-component", BBF_PKG_NATIVE },
        { "director-engine", BBF_PKG_NATIVE }, { "hw-accel", BBF_PKG_NATIVE }, { "runtime", BBF_PKG_NATIVE },
        { "asr-model", BBF_PKG_MODEL }, { "language-pack", BBF_PKG_MODEL }, { "semantic-model", BBF_PKG_MODEL },
        { "segmentation-model", BBF_PKG_MODEL }, { "visual-model", BBF_PKG_MODEL },
        { "3d-asset", BBF_PKG_ASSET }, { "asset-pack", BBF_PKG_ASSET }, { "emoji", BBF_PKG_ASSET },
        { "subtitle-template", BBF_PKG_DATA }, { "font", BBF_PKG_DATA }, { "template-pack", BBF_PKG_DATA },
        { "catalog", BBF_PKG_DATA },
        { "placeholder", BBF_PKG_PLACEHOLDER }
    };
    size_t i;
    if (!kind) return BBF_PKG_UNKNOWN;
    for (i = 0; i < sizeof map / sizeof map[0]; i++)
        if (strcmp(kind, map[i].kind) == 0) return map[i].cls;
    return BBF_PKG_UNKNOWN;
}

const char *bbf_pkg_class_name(int cls) {
    switch (cls) {
    case BBF_PKG_DATA: return "data";
    case BBF_PKG_MODEL: return "model";
    case BBF_PKG_ASSET: return "asset";
    case BBF_PKG_NATIVE: return "native";
    case BBF_PKG_PLACEHOLDER: return "placeholder";
    default: return "unknown";
    }
}
