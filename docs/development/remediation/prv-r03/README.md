# PRV-R03 — Essential media provisioning and native acquisition

Scope: #136 PRV-002/003/005; owner scope 7674142840; public distribution decision 7674350545. Base phase03/integration
90a37f58. Draft PR #142 -> phase03/integration. Owner of: acquisition transport, public catalog/index, distribution,
setup provisioning, engineering acquisition tooling. Not owner of: Packages screen/lifecycle (R02), Media/Subtitle
entrypoints (R04), model preparation (R09).

## Design
- `src/provision/bb_provision.{h,c}` — the ONE provisioning service over the existing package manager (public contract
  only). Exact pins (`provisioning-set.v1.json` = compiled `k_items`). Plan: selection + dependency closure (pinned
  `requires`, cross-checked against each signed manifest), table order, sources (flat, `<layout>`, `engineering/<layout>`,
  `<id>`, `packages/<id>`, `<id>-<ver>`), substitute/unsigned/missing refusal, disk preflight. Run: re-check pins, add
  the pinned engineering TEST public keys (production trust refuses: reported, nothing imported), `bbf_pkg_import` in
  order with progress/cancel, rollback of this run's additions on failure. Status: metadata only, deep verify on request.
- Public anonymous route: `bb_prov_fetch` — index `bb-packages-index-v1/package-index.v1.json` (URL map; entries used
  only when byte-identical to a pin), A's transport (https, per-hop policy, exact size, resumable), manifest hash before
  keeping, archive SHA-256/size, then the same plan/run. Needs a network grant held for the user's action; rate limit
  (403/429) -> BUSY with Retry-After/reset recorded, 404 -> NOT_FOUND ("not available yet"), offline -> NETWORK.
- Entry points: SET-02 card (`src/ui/bb_shell_provision.c`, hosted by R02's screen), `blueberry --provision ...`
  (`bb_provision_cli.c`), `blueberry-setup install --essentials|--download-essentials`, `blueberry-setup provision`.
- Installed != loaded: nothing here declares, loads or leases a module except `--provision check-media`, an explicit
  readiness probe.

## Essential vs optional (PRV-005) and size tradeoff
Essential = runtime.ffmpeg-min 8.1.4-bb.4 + module.media 1.1.1: 7,965,354 B download, 19,916,655 B installed. Not
bundled in the installer bytes (public CI artifacts may not carry them; FFmpeg distribution decision D-R03-1); the
installer gate now reports essential (provisioned) vs optional (on demand) and fails if any package file is bundled.
Bundling essentials after D-R03-1 would add ~8 MB to the setup ZIP (currently < 8 MB gate) — recommended route instead:
provision at install (`--download-essentials`) / first use.
Optional: Subtitle 3,546,184 B / 7,162,441 B; ASR engine 849,195 B / 1,921,986 B (+ models, R09); Director
3,209,445 B / 4,486,377 B.

## Decisions (owner)
- D-R03-1 FFmpeg codec patent posture for public binaries (h264, hevc, aac decoders) — blocks public essential Media.
- D-R03-2 bb.subtitle static FriBidi (LGPL-2.1 §6).
- D-R03-3 module.asr GPL-3.0 corresponding source + static MSVC CRT.
- Production signing remains deferred: engineering TEST keys, exact pins.

## Interfaces (R02/R04/R09)
`bb_provision.h` (plan/run/fetch/status/selection_bytes), `bb_shell_provision.h` (`bb_prov_card`,
`bb_prov_ui_request(sh, "essential"|"group:x"|ids)`, `bb_prov_ui_essentials_state()`, `bb_prov_ui_busy()`,
`bb_prov_ui_quiesce()`); hooks in R02's `bb_shell_packages.c`: card call, quiesce, `bb_ops_refresh_list()`. R09 adds
model items/pins to the same set and index; no second transport.
