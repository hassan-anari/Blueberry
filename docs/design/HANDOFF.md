# Handoff

New docs-only design branch docs/product-layout, frozen parent 349a0fdf213e6e9535d27131a058e67c04b7a68e. Scope: screen inventory + navigation proposal only. No UI mockups, design tokens, code, dependencies, workflows or changes to freeze. Verification before publishing: 267 feature IDs mapped, no unknown IDs, 46 desktop / 11 shared / 4 external. Verify remote SHA and PR metadata after push. Draft targeting PR #5 branch because freeze is not on main. Never merge without owner approval; retarget only when appropriate after parent approval. Next: review route grouping and approve design direction; make representative screens before scaling. Maintain incremental checkpoints per AGENTS.md.

## Owner direction checkpoint — 2026-12-07

Prior verified design head 4f6491a685d889b63bc790f57613b14f2a3766a6. Owner approved warm minimalist direction, Dark/Light/System, optional user-initiated package downloads and GitHub Releases in-app updates. Added visual spec/tokens and distribution contract; updated navigation, existing routes and indexes. No new feature IDs or screen counts. Root agent instructions link normative supplement; frozen Phase 00 and original freeze inventory unchanged. No production code, build, release or workflow changes. Current task ends at docs; next representative screen visual design. Verify remote head and coverage, record actual SHA in PR #10 body. Preserve stacked base PR #5 unmerged.

## Revised pilot checkpoint

Prior verified head 0ef34721965d267d9e2240756bf05c81dfb2e703. Owner approved revised low-accent pilot direction, requested configurable Dark/Light palette and product name/identity. Updated VISUAL_DIRECTION and tokens, added THEME_AND_BRANDING, updated existing SET-01/SYS-01 mapping, index/navigation and AGENTS. No new IDs, no new screens, no code, no release. Generated mockup images remain in conversation; no binary reference files added. Remaining 43 desktop archetypes, shared/external designs, Light/FA validation and detailed specs pending. Verify remote head; no merge.

## Approved image archive checkpoint

Prior verified head c0a5f9699f1faad075e8cb2b8ec36cf28f549dfa. Owner requested the accepted revised layouts in GitHub. Added three original PNGs under docs/design/layouts, verified original Git blob hashes and image identity, linked index and screen JSON. No runtime resources, implementation, CI build, release or merge. 3/46 approved visual-direction references; 43 remaining. Previous conversation-only reference status superseded. Next: continue next approved design series. 

## Layout system checkpoint 1 — 2026-12-07 (design source scaffold + Batch 02 draft)

Prior verified head f3a83136cc0c4796d10ad69dfcf4e3ffc9089753. Added editable design prototype (`prototype/`: shared tokens→CSS, identity config, component library, shell, Batch 02 screens, render script) and first draft PNGs under `layouts/drafts/`. Drafts are proposals, NOT owner-approved. Approved references untouched. Next: Batch 03 Planning.

## Checkpoint 2 — Batch 03 Planning drafts
Prior verified head 3c6cc8688492e4b1a59248154bdd725b5c7e5d55. Added PLAN-01..05 drafts (PLAN-01/02 with EN/FA × Dark/Light validation variants; FA calendar uses Jalali month grid, Saturday week start). Next: Batch 04 Discovery & AI.

## Checkpoint 3 — Batch 04 Discovery & AI drafts
Added DISC-01..03 and AGENT-01 drafts. Discovery shows Instagram public search as unavailable (gate G01) with manual import; unknown metrics shown as “—”. Next: Batch 05 Director & Media.

## Checkpoint 4 — Batch 05 Director & Media drafts
Added DIR-01, DIR-02, DIR-04, DIR-05, MEDIA-01, MEDIA-02 (DIR-04 and MEDIA-02 with 4 validation variants). Director continuity: same breadcrumb/tab structure as approved DIR-03; setup diagrams are approximate top-down views of editable scene data, coordinates/time axes stay LTR in RTL. Next: Batch 06 Subtitle & Publishing.

## Checkpoint 5 — Batch 06 Subtitle & Publishing drafts
Added SUB-01, SUB-03, SUB-04, SOC-01, SOC-02, SOC-03. Instagram only; YouTube/TikTok disabled; timed deletion shown as unsupported with manual reminder; UNKNOWN publication outcome reconciled before retry. Next: Batch 07 Automation & Analytics.

## Checkpoint 6 — Batch 07 Automation, Inbox & Analytics drafts
Added AUTO-01..05, INBOX-01, ANL-01..03 (AUTO-02 with 4 validation variants; flow canvas stays LTR in RTL). Unavailable capabilities (follow check, ice-breakers unverified, retention, watch time) shown honestly; analytics never renders missing data as zero. Next: Batch 08 Settings.

## Checkpoint 7 — Batch 08 Settings drafts (43/43 desktop drafts)
Added SET-01..05 (SET-01 with 4 validation variants incl. independent Dark/Light palette editor with contrast warning and live preview). All 43 remaining desktop archetypes now have draft PNGs. Next: shared overlays OV-01..11, external WEB/OPS surfaces, galleries, traceability, component and interaction specs.

## Checkpoint 8 — Shared overlays + external surfaces drafts
Added OV-01..11 (drafts/shared/, OV-04 and OV-05 with 4 validation variants) and WEB-01, WEB-02, OPS-01, OPS-02 (drafts/external/), kept separate from the 46-desktop count. Next: component library sheet, galleries, traceability register, component & screen specifications, validation report.

## Layout system handoff — 2026-12-07 (current)

Branch `docs/product-layout`, Draft PR #10 (open, unmerged, stacked on PR #5). Docs/design-only; no production code, workflows, releases or freeze changes. `SCREEN_INVENTORY.json`, `FEATURE_INVENTORY.json` and the three approved PNGs are unchanged.

**Completed (draft proposals, not owner-approved)**
- Desktop (43): AUTH-01..04, BRAND-01..04, PLAN-01..05, DISC-01..03, AGENT-01, DIR-01, DIR-02, DIR-04, DIR-05, MEDIA-01, MEDIA-02, SUB-01, SUB-03, SUB-04, SOC-01..03, AUTO-01..05, INBOX-01, ANL-01..03, SET-01..05.
- Shared overlays (11): OV-01..OV-11. External (4): WEB-01, WEB-02, OPS-01, OPS-02.
- Validation variants (EN Light, FA Dark, FA Light): AUTH-04, PLAN-01, PLAN-02, DIR-04, MEDIA-02, AUTO-02, SET-01, OV-04, OV-05.
- Component library state sheets (Dark, Light). Galleries, screen specs, component specs, traceability (246/251 V1 requirements have a visual; remaining 5 are cross-cutting SYS-only), validation report, owner decisions.
- Owner-approved references unchanged: HOME-01, DIR-03, SUB-02.

**Outstanding**: owner review/approval; FA/Light review of non-validation screens (partial Persian strings); interactive/native CUI validation; collapsed-sidebar and min-size PNG states are specified but not rendered.

**Reproduce**
```sh
cd docs/design/prototype
node build.mjs                       # Node >= 18, no npm deps; writes out/ (git-ignored)
pip install playwright==1.48.0 && python3 -m playwright install chromium
python3 scripts/render.py            # PNGs into ../layouts/drafts/
node scripts/gen_docs.mjs            # galleries, SCREEN_SPECIFICATIONS, TRACEABILITY
```
Next action: owner reviews `layouts/drafts/README.md` and `specifications/OWNER_DECISIONS.md`.

## Checkpoint 10 — owner review reconciliation, corrections and QA (2026-12-07/08)

Prior verified head 5b59797f22ae0556ffb1362d8235f1b29aa5b206 (owner-reviewed baseline). Owner approved 42 desktop layouts, 11 overlay families, 2 component libraries; the second-agent system is canonical; HOME-01/DIR-03/SUB-02 pilots must be redesigned, SOC-03 rejected; WEB/OPS visually acceptable, deferred.
- Added `APPROVAL_REGISTER.json` (source of truth) and generated `specifications/APPROVAL_REGISTER.md`. Approved PNGs moved to `layouts/` byte-identical; pilots moved to `layouts/history/pilot-2026-12-07/`; rejected SOC-03 to `layouts/history/rejected/`; WEB/OPS to `layouts/deferred/external/`.
- Rebuilt HOME-01, DIR-03 and SUB-02 in the canonical system, and repaired SOC-03 (root cause: `.thumb` inline in a block parent; see `specifications/SOC03_ROOT_CAUSE.md`). Each in EN/FA × Dark/Light, plus 1280 × 800 collapsed-sidebar renders in `layouts/drafts/`.
- Regression QA (`prototype/scripts/qa_geometry.py`, 252 pages): baseline had 12 pages with issues, now 0. Shared fixes changed 8 approved screens' renders. Approved files are unchanged; the corrected renders are in `layouts/drafts/regression-fixes/` for targeted re-review.
- Added `navigation/NAVIGATION_ROUTING.md/.json` (design contract; 46/46 sidebar states match the prototype).
- Updated `SCREEN_INVENTORY.json/.md` status fields, specs, traceability (246/267 visual; V1 246/251), validation and owner decisions.
- No CI workflows exist in the repo; validation is local scripts.
- No production code, dependencies, release or merge. **Gate:** owner re-review of the four corrected layouts and the targeted fixes; the design is not frozen until then.

## Closure recovery — checkpoint C1 (2026-12-08): promotion

Recovery task (owner final approval, 2026-12-08). Starting remote head `7951d224c60dd881fac8fc494a982c06d414992e` (verified on GitHub; no newer commits on `docs/product-layout`; PR #5 head `349a0fd`, main `0496472`). The previous agent's unpushed closure work was lost and is **reconstructed** here from 7951d22, not recovered.

Done in C1 (no source changes yet):
- Re-render of the baseline source in this environment (Chromium 130.0.6723.31, Playwright 1.48.0, Node 22, linux arm64) reproduces all 110 baseline images (only PLAN-03 118 px and MEDIA-02 EN Light 23 px above the 24-level threshold — the same known AA noise).
- Promoted HOME-01/DIR-03/SUB-02/SOC-03 (EN Dark, EN Light, FA Dark, FA Light, min-size EN/FA) from `layouts/drafts/` to canonical paths (`layouts/`, `layouts/variants/<v>/`, new `layouts/min-size/<v>/`), byte-identical (git mv).
- Promoted the 13 regression-fix renders (8 surfaces + 5 variants) over their canonical files, byte-identical; superseded bytes remain at 7951d22.
- APPROVAL_REGISTER.json: all 59 surfaces owner_approved (4 deferred); counts 46/11/2/4 = 63. SCREEN_INVENTORY.json/.md statuses and paths updated. render.py (`--canonical`) and gen_docs.mjs now use the canonical layout; drafts/README.md is a closed old→new path map.

Pending: targeted fixes (contrast tokens, icons, toast vs Agent Dock, Overview calendar week, `--cv-*` tokens), canonical re-render, contrast/asset/traceability validators, docs reconciliation, full validation, merges.

## Closure checkpoints C2–C6 (2026-12-08) — final design closure

Remote checkpoints on `docs/product-layout` (each verified with `git ls-remote` after push): C1 `8492f03` promotion · C2 `4415842` source fixes · C3 `ab3030e` canonical re-render · C4 `4f70d91` validators · C5 `13b7aa7` canvas contrast scope + docs · C6 this commit (final reports/handoff; its SHA is the PR #10 head recorded in the PR body and final report).

Reconstructed (not recovered) closure changes:
- Register and inventory: 59 owner-approved + 4 deferred = 63 base references; all four corrected layouts and eight regression corrections promoted; drafts gallery closed with an old → new path map.
- Targeted fixes (source, then re-render): `textMuted` dark `#8F8B80` / light `#686660`; `--cv-*` canvas roles moved to `DESIGN_TOKENS.json.canvas`; chrome on canvases uses dark roles in Light (`.canvas`, `.cv-scope`; DIR-05, MEDIA-02); DIR-05 past line `#636159`; icon manifest `sort-desc` → `arrow-down-wide-narrow`, `form-input` → `rectangle-ellipsis` (never used by a screen) and the build fails on missing icons; toast zone clear of the open Agent Dock; Overview week = calendar week (FA Sat, EN Mon); queued Story states “not verified · manual publish fallback”; fixture label text.
- Validators: `qa_contrast.py`, `qa_routes.py`, `qa_requirements.py`, `qa_links.py`, `qa_sync.py`, toast check in `qa_geometry.py`, `validate_all.sh`.

Final validation (exact commands in prototype/README.md; results in specifications/qa/closure-2026-12-08/): geometry 252 pages 0 issues · contrast 254 pages 0 failing runs · routing 720 checks 0 failures · links/assets 0 unresolved · requirements 2,378 checks 0 failures · render sync 110/110. Report: specifications/VISUAL_QA_REPORT.md.

Toolchain: Chromium 130.0.6723.31, Playwright 1.48.0, Python 3.12.16, Node 22.23.5, Pillow 13.0.0 (linux arm64).

No CI workflows exist in the repository and `main` has no required checks; validation is the local script suite above. No production code, dependencies, releases or provider calls. Feasibility PRs #2, #3, #4, #6, #7, #8, #9 untouched.

Next action after this checkpoint: merge PR #5 (normal merge), retarget PR #10 to `main`, verify its diff is design-only, merge PR #10 (normal merge), verify `main`. Then stop — Phase 02 is a separate task.
