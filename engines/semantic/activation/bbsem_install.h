/* PH06-SEM-ACT01 — user-initiated installation of the optional Semantic FP32 packages through the EXISTING package
 * manager (bbf_pkg_import / bbf_pkg_remove). Internal to the product host; no new package format, no new trust path.
 *
 * Acquisition is never automatic: the user hands over a local folder holding
 *   runtime   <runtime_id>-<runtime_version>.zip/.manifest.json/.manifest.json.sig   (canonical engineering package
 *             runtime.semantic-ort 1.32.0-bb.2 recovered from restricted draft 479658993; not rebuilt)
 *   model     <model_id>-<model_version>.zip/.manifest.json/.manifest.json.sig       (built LOCALLY from the pinned upstream
 *             revision by engines/semantic/packaging/build_local_model_package.py; weights never in GitHub)
 * Plan (cheap; no model payload read): the runtime manifest file digest must equal the D4 pin; the model manifest must
 * name the model id/version and list the ONNX and vocab files with exactly the content pins; sizes come from the
 * manifests (archive.bytes / archive.unpacked_bytes). Run: free-space preflight, runtime import (skipped when the pinned
 * version is already active), model import, progress + cooperative cancel; on failure or cancel every package this run
 * added is removed again (the package manager's own import is atomic). Signature, archive and every file digest are
 * verified by the package manager itself (trust policy unchanged: TEST keys only in test-trust builds).
 * Removal: refused while the Semantic session is in use (bbsem_act_prepare_remove), then model and runtime are removed
 * through the package manager, which also refuses leased packages. */
#ifndef BBSEM_INSTALL_H
#define BBSEM_INSTALL_H
#include "bbf/bbf_pkg.h"
#include "bbf/bbf_module.h"
#include "bbsem_act.h"
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct bbsem_install_pins {
    const char *runtime_id, *runtime_version, *runtime_manifest_sha256;
    const char *model_id, *model_version, *model_onnx_name, *model_onnx_sha256, *model_vocab_sha256;
    /* BB-PRODUCT-INT06 (optional; NULL = not managed by this installer, the pre-INT06 behaviour):
     *  engine_*   the FP32 engineering engine package (bb.subtitle 1.2.0-eng.1, existing subtitle@1 + semantic_model),
     *             taken from the same folder, refused unless its manifest file digest equals the pin; installed last,
     *             removed first (the package manager then re-activates the retained previous engine, e.g. 1.1.0);
     *  *_key_*    the engineering TEST keys the runtime / model packages are signed with, added to the trust store before
     *             import. Compiled in, never read from the folder. bbf_pkg_trust_add refuses them in production builds
     *             (BBF_E_FORBIDDEN): the installer then reports that refusal truthfully and installs nothing. */
    const char *engine_id, *engine_version, *engine_manifest_sha256;
    const char *runtime_key_id, *runtime_key_pub, *model_key_id, *model_key_pub;
} bbsem_install_pins;

#define BBSEM_INSTALL_MARGIN_BYTES (64ll * 1024 * 1024)

typedef struct bbsem_install_plan {
    int64_t runtime_download, runtime_installed, model_download, model_installed;
    int64_t download_bytes, installed_bytes, required_bytes;   /* required = installed + staged archives + margin */
    char runtime_manifest_sha256[65], model_manifest_sha256[65];
    int64_t engine_download, engine_installed;                 /* 0 when the pins manage no engine */
    char engine_manifest_sha256[65];
} bbsem_install_plan;

int bbsem_install_plan_from(const char *src_dir, const bbsem_install_pins *p, bbsem_install_plan *out, char *err, size_t cap);
/* packages_root: the volume the package manager writes to (free-space preflight) */
int bbsem_install_run(bbf_pkgmgr *pm, const char *packages_root, const char *src_dir, const bbsem_install_pins *p,
                      const bbsem_install_plan *pl, const bbf_progress *pr, char *err, size_t cap);
/* metadata only: 1 every managed package (runtime, model, and the engine when pinned) active at the pinned versions, 0 not,
 * <0 error */
int bbsem_install_status(bbf_pkgmgr *pm, const bbsem_install_pins *p, char *detail, size_t cap);
int bbsem_install_remove(bbf_pkgmgr *pm, bbsem_act *act, const bbsem_install_pins *p, char *err, size_t cap);

#ifdef __cplusplus
}
#endif
#endif
