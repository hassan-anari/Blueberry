/* PRV-R02 (PRV-004): local package import planner for the central Package Manager (owner: B-UI, task PRV-R02).
 * A PRE-FLIGHT over a user-selected folder or manifest file: it finds signed package manifests, checks the identity each
 * file name and manifest declare, finds duplicates and conflicts, and orders the packages so that dependencies are
 * imported first. It never installs, trusts or writes anything: every import still goes through the existing verified
 * import service (bbf_pkg_import via bb_pkg_service.import_dir), which re-verifies signature, inventory, archive hash,
 * platform, core API and the dependency closure and stays the only authority. A plan that says READY is a reason to ask
 * the package manager, never a claim that the package is valid.
 *
 * Layout accepted (exactly what bbf_pkg_import reads, and what the engineering acquisition writes):
 *   <dir>/<id>-<version>.manifest.json  + <same>.sig  + the archive named by manifest archive.url (same folder)
 * A folder is searched up to BB_PKGI_DEPTH levels deep (so the acquisition root with media/, asr/, ... can be selected
 * at once); a selected *.manifest.json file plans that package plus the dependencies found next to it.
 * Thread: any (pure file reads); the UI runs it on a job. */
#ifndef BB_PKG_IMPORT_H
#define BB_PKG_IMPORT_H
#include "bbf/bbf_core.h"
#include <stddef.h>

#define BB_PKGI_MAX 48
#define BB_PKGI_MAX_DEPS 8
#define BB_PKGI_DEPTH 4

enum {
    BB_PKGI_READY = 0,       /* will be offered to the import service, in plan order */
    BB_PKGI_PRESENT,         /* this exact id + version is already installed: reused, not imported again */
    BB_PKGI_MISSING_DEP,     /* a dependency is neither installed nor in the selection (detail names it) */
    BB_PKGI_INVALID,         /* manifest unreadable / identity or file name mismatch / malformed dependency */
    BB_PKGI_UNSIGNED,        /* no readable .sig next to the manifest: the import service refuses unsigned packages */
    BB_PKGI_NO_ARCHIVE,      /* the archive the manifest names is not in the folder */
    BB_PKGI_DUPLICATE,       /* the same identity (byte-identical manifest) found twice: the later copy is ignored */
    BB_PKGI_CONFLICT,        /* the same id with different bytes or versions in one selection: refused, choose one */
    BB_PKGI_CYCLE,           /* dependency cycle inside the selection */
    BB_PKGI_UNSELECTED       /* a sibling the selected manifest does not need */
};

typedef struct bb_pkgi_item {
    char id[96], version[48], kind[48], key_id[64];
    char dir[1024];                     /* folder handed to the import service */
    char manifest_sha256[65];
    char dep_id[BB_PKGI_MAX_DEPS][96], dep_range[BB_PKGI_MAX_DEPS][48];
    int ndeps;
    double archive_bytes, disk_bytes;   /* from the manifest (-1 unknown) */
    int status;                         /* BB_PKGI_* */
    char detail[256];                   /* the reason in plain words (English technical detail; the UI localizes status) */
    /* filled by the import run */
    int result;                         /* BBF_* of this item's import; 1 = not attempted */
    char result_msg[256];
} bb_pkgi_item;

typedef struct bb_pkgi_plan {
    int scan_rc;                        /* BBF_OK, BBF_E_NOT_FOUND (no manifest), BBF_E_ARG (path), BBF_E_IO */
    char scan_detail[256];
    char test_trust;                    /* registry reports engineering TEST trust ("trust_mode":"test-fixture") */
    int n;
    bb_pkgi_item items[BB_PKGI_MAX];
    int norder;                         /* READY items in import order (dependencies first) */
    int order[BB_PKGI_MAX];
    int nready, npresent, nrefused;
    double total_archive, total_disk;   /* READY items only */
} bb_pkgi_plan;

/* scan + plan. installed_list_json: the package manager's bbf_pkg_list_json document (NULL: nothing known installed;
 * the import service still decides). Returns plan->scan_rc. */
int bb_pkgi_plan_build(const char *path, const char *installed_list_json, bb_pkgi_plan *plan);

/* the pinned engineering TEST verification key for key_id (public key hex + class allow list), or 0 when the key is
 * not one of the pinned engineering keys. The central import adds such a key only when the registry itself reports
 * engineering TEST trust and the package's .sig names it (exact pin; never an arbitrary TEST key). A production
 * package manager refuses fixture keys anyway (F-04). */
int bb_pkgi_engineering_key(const char *key_id, const char **pub_hex, const char **allow);

const char *bb_pkgi_status_name(int status);   /* "READY", "PRESENT", ... (tests, a11y values) */
#endif
