/* Data-package resources of subtitle@1: font and template lookup (I-SUBTITLE, PH06-I01).
 *
 * Fonts and templates are separately versioned DATA packages (F11), never part of the engine package. The module ABI
 * gives a module only host->path(BBF_ROOT_PACKAGES), so lookup uses the package manager's installed layout
 * <packages>/store/<id>/<version>/payload/ (src/packages/pkg_install.c, pkg_mgr.c bbf_pkg_active; corrected in the
 * continuation session after the real-import test showed the payload level) with <packages>/store/<id>/<version>/ as
 * an engineering fallback (INTERFACE_REQUIREMENTS IR-04 proposes a host resolver for active data packages). Below,
 * "<v>/" means that resolved version directory:
 *   fonts      store/font.base/1.0.0/fonts/                               exact pin BBS_FONT_PACKAGE_VERSION
 *   templates  store/<template_id>/<template_version>/template.json       one package per template version, or
 *              store/bb.tpl.core/<v>/templates/<template_id>/<template_version>/template.json (pack)
 * A template is used only when SHA-256(template.json bytes) equals StyleRef.template_sha256 (immutable version pin). */
#include "bbs_internal.h"
#include "bbs_sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* store/<id>/<version>/payload when the package manager installed it, else store/<id>/<version> */
static void version_dir(const char *pkgdir, const char *version, char *out, size_t cap) {
    char v[1100], pl[1100];
    bbs_join(v, sizeof v, pkgdir, version); bbs_join(pl, sizeof pl, v, "payload");
    snprintf(out, cap, "%s", bbs_is_dir(pl) ? pl : v);
}

int bbs_font_dirs(bbf_module_inst *m, char (*dirs)[1100], int cap) {
    int n = 0; char p[1100], q[1100];
    if (m->packages_root[0] && n < cap) {
        char st[1100]; bbs_join(st, sizeof st, m->packages_root, "store");
        bbs_join(p, sizeof p, st, BBS_FONT_PACKAGE);
        version_dir(p, BBS_FONT_PACKAGE_VERSION, q, sizeof q);
        bbs_join(p, sizeof p, q, "fonts");
        if (bbs_is_dir(p)) snprintf(dirs[n++], 1100, "%s", p);
    }
    return n;
}

static int try_template(const char *file, const char *sha, char **json, int *mismatch) {
    if (!bbs_is_file(file)) return 0;
    size_t len = 0; char e[128];
    char *s = bbs_read_all(file, 256 * 1024, &len, e, sizeof e);
    if (!s) return 0;
    char hex[65]; bb_sha256_hex(s, len, hex);
    if (strcmp(hex, sha) || strlen(s) != len) { free(s); *mismatch = 1; return 0; }
    *json = s;
    return 1;
}

int bbs_find_template(bbf_module_inst *m, const char *id, const char *version, const char *sha, char **json, char *dir, size_t dcap,
                      char *err, size_t cap) {
    *json = NULL; int mismatch = 0;
    if (!m->packages_root[0]) return 0;
    char a[1100], b[1100], f[1100], st[1100];
    bbs_join(st, sizeof st, m->packages_root, "store");
    bbs_join(a, sizeof a, st, id); version_dir(a, version, b, sizeof b); bbs_join(f, sizeof f, b, "template.json");
    if (try_template(f, sha, json, &mismatch)) { snprintf(dir, dcap, "%s", b); return 1; }
    bbs_join(a, sizeof a, st, BBS_TEMPLATE_PACK);
    char (*vers)[256] = (char (*)[256])calloc(64, 256);
    if (!vers) return 0;
    int nv = bbs_list_dir(a, vers, 64);
    for (int i = nv - 1; i >= 0; i--) {   /* newest pack version first (lexicographic order of directory names) */
        char p1[1100], p2[1100], p3[1100], p4[1100];
        version_dir(a, vers[i], p1, sizeof p1); bbs_join(p2, sizeof p2, p1, "templates"); bbs_join(p3, sizeof p3, p2, id);
        bbs_join(p4, sizeof p4, p3, version); bbs_join(f, sizeof f, p4, "template.json");
        if (try_template(f, sha, json, &mismatch)) { snprintf(dir, dcap, "%s", p4); free(vers); return 1; }
    }
    free(vers);
    if (mismatch) { bbs_err(err, cap, "template %s@%s is installed but its SHA-256 differs from style_ref.template_sha256", id, version); return -1; }
    return 0;
}
