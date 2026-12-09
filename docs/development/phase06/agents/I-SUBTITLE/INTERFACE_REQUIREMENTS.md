# I-SUBTITLE — interface requirements (proposals, NOT contract changes)

Status: **proposals for owner/contract review.** Nothing here changes a frozen contract. The engine implements the
frozen contract v1 exactly as written (`contracts/v1/schemas/native/{subtitle,transcript,operations,engine}.v1.json`,
`contracts/v1/native/bbf_interop_v1.h`, `include/bbf/bbf_module.h`) and documents below where the contract is silent or
where an engine-side interpretation had to be chosen. Each item names the current behaviour, why it is only an
interpretation, and the proposed contract addition. Approval is required before any of them becomes contract.

| ID | Subject | Current engine behaviour (as implemented) | Proposal |
|---|---|---|---|
| IR-01 | Semantic annotations | `compose` emits `emphasis = 0`, `highlight = false` on every CueWord; no price / question / keyword classes exist in `SubtitleComposeInput` or `Transcript`. Templates needing `semantic.price`, `semantic.question`, `semantic.force_highlight`, `price_style`, `question_background` are **refused** with a capability error, never emulated. | Optional `annotations` input to `compose` (word id → class + strength, with provider id/version), produced by a separate, optional semantic engine (PR #8 rules / ShenavaSanj), so compose stays rules-only and offline by default. |
| IR-02 | Absent vs `null` Style members | For `outline`, `shadow`, `background`, `highlight`: **absent** = the template (or built-in default) decides; **`null`** = explicitly none (overrides the template); **value** = override (`bbs_preview.c scene_from_doc`, `bbsc_scene.c`). The schema allows both absent and `null` but does not define a difference. | Contract text: "absent = inherit from the template/default, null = disabled, value = override", and the same rule for `Cue.style_override` once it has keys. |
| IR-03 | Asset identity | `compose` requires `input.media.asset_id`/`asset_sha256` to equal `transcript.source.asset_id`/`asset_sha256` (else `BBF_E_ARG`); the SubtitleDocument copies media identity verbatim; render/export never re-read media. Transcript identity is `{transcript_id, sha256 = SHA-256(JCS(transcript))}`, recomputed and verified by the engine. | Contract text stating the equality rule and that `asset_sha256` is the SHA-256 of the exact media bytes the transcript was produced from (not a re-encode); define behaviour for a `range_us` sub-clip. |
| IR-04 | Package-root resolution | The module ABI only exposes `host->path(BBF_ROOT_PACKAGES)`. The engine resolves data packages itself in the package manager's installed layout `store/<id>/<version>/payload/` (fallback `store/<id>/<version>/`): fonts `font.base@1.0.0/fonts/`, templates `store/<tpl_id>/<ver>/template.json` or `store/bb.tpl.core/<v>/templates/<tpl_id>/<ver>/template.json`. A template is used only when SHA-256(template.json) == `StyleRef.template_sha256`. The `payload/` level was found by the real-import test (`tests/pkg_import`) in this session and corrected in `bbs_resources.c`. | A host resolver in the module ABI (e.g. `host->package_dir(id, version_constraint)` returning the **active, verified** version's payload directory), so engines never depend on the store layout, never pick an unverified/fenced version, and font package versions are not compiled in (`BBS_FONT_PACKAGE_VERSION`). |
| IR-05 | `Cue.style_override` | Accepted only as `null` or an object of ≤ 16 members (schema); any non-null override is refused by export (`BBF_E_UNSUPPORTED`) and by render_preview; it is never silently ignored. | Define the override key set (subset of Style) or remove the member in v2. |
| IR-06 | Fonts per Style | `Style.font_family` + `weight` must resolve to `<Family>-<Weight>.ttf` in the font package (else `BBSC_E_FONT`, mapped to `BBF_E_NOT_FOUND`); fallback chain Vazirmatn → Inter at the same weight; Noto Emoji monochrome for emoji. | Font identity by package id + PostScript name + SHA-256 instead of file-name convention. |

## Out of scope / explicitly not done
- No contract file was edited. `contracts/` is byte-identical to the accepted baseline (`git diff 001b5419 -- contracts/`
  is empty on this branch).
- No product activation: the module is not registered with the application shell; packages are signed only with a
  `test-*` fixture key (production trust store stays empty, PH02-DEC-009).
