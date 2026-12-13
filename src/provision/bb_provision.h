/* PRV-R03 (PRV-002/PRV-005) — application-controlled provisioning of EXISTING accepted packages through the EXISTING
 * package manager. Owner: PRV-R03 (acquisition / distribution / setup). Internal to the product; no new package format,
 * no new trust path, no second registry, no network.
 *
 * What it is
 *   One planner + one runner over a SOURCE folder the user (or setup, on the user's explicit install) hands over. Every
 *   package is identified by an exact pin (id, version, manifest SHA-256, archive SHA-256 + size): a substitute with the
 *   same id/version but other bytes is refused before anything is written. The package manager itself still verifies the
 *   signature, archive, every file, the engine manifest and the dependency binding on import (bbf_pkg_import); nothing
 *   here weakens or bypasses that.
 *
 * Essential vs optional (owner decision PRV-005, issue #136 comment 7671181629): the ESSENTIAL set is exactly
 *   runtime.ffmpeg-min 8.1.4-bb.4 + module.media 1.1.1 (basic local video/audio import, inspection, preview). Subtitle
 *   (renderer + templates + fonts), ASR and Director stay OPTIONAL extensions, offered as explicit groups. ASR language
 *   models are never part of any set here (upstream weights, R09).
 *
 * Installed != loaded: planning and running never declare, load or lease a module, never start the host and never
 *   initialise an engine. Status is metadata only (bbf_pkg_active_ex), except an explicit deep verification
 *   (bbf_pkg_verify) the user asks for.
 *
 * Trust: the accepted identities are signed with the engineering TEST keys (production signing deferred, owner decision
 *   on PR #31). The pinned PUBLIC keys are compiled in and added with bbf_pkg_trust_add before import; a production-trust
 *   package manager refuses them (BBF_E_FORBIDDEN) and the runner reports exactly that, installs nothing and never falls
 *   back to anything weaker.
 *
 * Threads: plan / run / status_json are long operations for a job thread (they hash archives and import); the caller
 *   serialises package-manager use (the UI goes through bb_services' pm serialisation, the CLI is single-threaded). */
#ifndef BB_PROVISION_H
#define BB_PROVISION_H
#include "bbf/bbf_pkg.h"
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define BB_PROV_PLAN_SCHEMA "blueberry.provision_plan.v1"
#define BB_PROV_STATUS_SCHEMA "blueberry.provision_status.v1"
#define BB_PROV_REPORT_SCHEMA "blueberry.provision_report.v1"
#define BB_PROV_MARGIN_BYTES (32ll * 1024 * 1024)   /* free-space margin over archives + unpacked payloads */

typedef struct bb_prov_item {
    const char *id, *version;
    const char *group;              /* "media" | "subtitle" | "asr" | "director" (fixtures: anything) */
    int essential;                  /* 1: part of the functional baseline (PRV-005) */
    const char *manifest_sha256;    /* exact identity of <id>-<version>.manifest.json */
    const char *archive_sha256;     /* exact identity of the archive the manifest names */
    int64_t archive_bytes, unpacked_bytes;
    const char *key_id, *key_pub, *key_allow;   /* the signer's PUBLIC key (engineering TEST trust only) */
    const char *layout;             /* sub-folder of the owner acquisition layout (engineering/<layout>) */
    const char *deps;               /* comma list of the set ids this item needs installed first (its signed manifest's
                                     * dependencies, plus the kit order of the Subtitle data packs); "" none. The set is
                                     * ordered so that every dependency precedes its dependants. */
} bb_prov_item;

typedef struct bb_prov_set {
    const char *name;               /* "accepted-int06" for the product */
    const bb_prov_item *items;
    int n;
} bb_prov_set;

/* the product's set: the nine accepted INT06 identities (packaging/distribution/provisioning-set.v1.json; the CI check
 * tools/release/check_provisioning_set.py keeps both equal) */
const bb_prov_set *bb_prov_accepted(void);
/* tests only: replace the set the product functions use (NULL restores the accepted set) */
void bb_prov__set_override(const bb_prov_set *s);
const bb_prov_set *bb_prov_current(void);

/* selection: "essential" | "all" | "group:<g>[,group:<g>...]" | "<id>[,<id>...]" (exact ids of the set). The plan always
 * adds the dependency closure (manifest dependencies), so "module.media" alone also plans runtime.ffmpeg-min. */

/* Builds a plan (owned JSON, bbf_free) for importing `selection` from `source` into the package manager's root
 * (packages_root: the volume for the free-space check). Never writes. Returns BBF_OK when the plan was built (the plan's
 * "ok" says whether it can run; its "refusal" names why not), or an error status when no plan could be built. */
int bb_prov_plan(bbf_pkgmgr *pm, const char *source, const char *selection, const char *packages_root, char **plan_json,
                 char *err, size_t cap);

/* Executes a plan built by bb_prov_plan (re-checks every pin first: a file changed since planning -> BBF_E_CONFLICT,
 * nothing imported). Imports in plan order (dependencies first) through bbf_pkg_import, with progress and cooperative
 * cancel (pr may be NULL). On failure or cancel every version THIS run added is removed again (newest first), so a retry
 * starts from the same state; versions that were already installed are never touched. *report_json (owned, optional)
 * lists each step's outcome. BBF_CANCELLED on cancel. */
int bb_prov_run(bbf_pkgmgr *pm, const char *plan_json, const bbf_progress *pr, char **report_json, char *err, size_t cap);

/* Status of every item of the set (owned JSON): state per item "ready" (the exact pinned version active), "missing",
 * "other_version" (another version active; never replaced silently), "busy" (package manager owned by another thread) or,
 * with deep = 1, "damaged" (bbf_pkg_verify failed; repair = import from a source again). essentials_ready is 1 only when
 * every essential item is ready. Metadata only unless deep. */
char *bb_prov_status_json(bbf_pkgmgr *pm, int deep, char *err, size_t cap);
/* 1 every essential item ready, 0 not, BBF_E_BUSY busy (metadata only; never loads) */
int bb_prov_essentials_ready(bbf_pkgmgr *pm);
/* adds the pinned engineering TEST public keys of every item of the set to pm's (in-memory) trust store, as the product's
 * engineering actions do before an import or a module load (bb_media_run.c, bb_subtitle.c, bb_director.c). BBF_OK, or the
 * first refusal (BBF_E_FORBIDDEN in a production-trust build: nothing engineering-signed can be trusted there). */
int bb_prov_trust_keys(bbf_pkgmgr *pm, char *err, size_t cap);
/* sizes of a selection (from the pins; no I/O): archives and unpacked payloads, closure included */
int bb_prov_selection_bytes(const char *selection, int64_t *archive_bytes, int64_t *unpacked_bytes, int *count);

/* ------------------------------------------------------------------ public anonymous acquisition (owner decision
 * 7674350545: public GitHub Release assets, anonymous HTTPS, no credential of any kind in the client).
 *
 * The PUBLIC INDEX (schema blueberry.package_index.v1, a release asset) is a URL map only: it never establishes trust.
 * An index entry is used only when id, version, manifest_sha256, archive_sha256 and archive_bytes are byte-identical to a
 * compiled pin of the current set; any other entry is ignored ("unpinned"). Each needed item (selection closure minus the
 * exact versions already active) is fetched into staging/<id>-<version>/ through A's transport (bbf_net_get /
 * bbf_net_download: https only, URL policy on every redirect hop, TLS defaults, exact size bound, resumable .part):
 * manifest (hash checked against the pin before anything else is kept), signature, archive (exact size, SHA-256 against
 * the pin, then renamed). bb_prov_plan / bb_prov_run on the staging folder then import through the package manager, which
 * verifies the signature and every file again. Network use needs a grant the caller holds for the user's explicit action
 * (bbf_net_grant_acquire); nothing here runs at startup. Rate limiting (HTTP 403/429 with Retry-After or
 * X-RateLimit-Reset), offline and cancellation are reported as distinct statuses; a retry resumes partial archives. */
/* The product's data roots for in-app jobs (packages store, temp for the download staging). The composition root sets
 * them from the paths it opened (portable flag, --data-root); unset: the default per-user resolution. Copies. */
void bb_prov_set_roots(const char *packages_root, const char *temp_root);
/* fills the roots (set ones, else bbf_paths_resolve(NULL)); BBF_OK or the resolution error */
int bb_prov_roots(char *packages_root, size_t pcap, char *temp_root, size_t tcap);

#define BB_PROV_INDEX_SCHEMA "blueberry.package_index.v1"
#define BB_PROV_INDEX_URL "https://github.com/hassan-anari/Blueberry/releases/download/bb-packages-index-v1/package-index.v1.json"
#define BB_PROV_INDEX_MAX (1024u * 1024u)
/* fetches the index (url NULL = BB_PROV_INDEX_URL) and every needed item of `selection` into staging (created).
 * *report_json (owned): per item "present" | "downloaded" | "unpublished" | "failed" with reason, and "rate_limited" /
 * "offline" details. BBF_OK when every needed item is staged and verified; BBF_E_NOT_FOUND when an item is not published
 * under a pinned identity; BBF_E_NETWORK / BBF_E_OFFLINE / BBF_E_BUSY (rate limited) / BBF_CANCELLED / BBF_E_VERIFY. */
int bb_prov_fetch(bbf_pkgmgr *pm, const char *index_url, const char *selection, const char *staging, const bbf_progress *pr,
                  char **report_json, char *err, size_t cap);
/* validates an index document against the current set: owned JSON {"pinned":[ids...],"unpinned":[...],"ok":bool} */
char *bb_prov_index_check(const char *index_json, size_t len, char *err, size_t cap);

#ifdef __cplusplus
}
#endif
#endif
