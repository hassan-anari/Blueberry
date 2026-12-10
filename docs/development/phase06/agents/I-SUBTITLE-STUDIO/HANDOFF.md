# PH06-SS-I01 — Subtitle Studio product implementation (HANDOFF)

Branch `phase06/subtitle-studio`, created from the promoted baseline `phase03/integration` @
`8fbe9f6da1a6635c669bf7589eaf3d89b60f6f83`. Draft PR (do not merge). Product implementation of SS-01..SS-09
(`docs/development/phase06/agents/I-SUBTITLE/SUBTITLE_STUDIO_TRACKING.md`, Issue #91) on the integrated Subtitle + private
Rules engine. Not engine development: `engines/subtitle/**`, `engines/semantic/**`, `contracts/**` are not changed.

## Frozen inputs
| Input | Identity |
|---|---|
| Baseline | `8fbe9f6da1a6635c669bf7589eaf3d89b60f6f83` (PRs #51 + #88 integrated, QA PR #57 accepted) |
| Canonical packages | run 48585974197, artifact 16424446582 (zip `d92e3513…22f2`): `bb.subtitle-1.1.0.zip` `ac5dd636…10c9`, manifest `d30b4706…317b`, DLL `05a79857…c3afc3`; `bb.tpl.core` 1.0.0 zip `e34e7d08…3fc4`; `font.base` 1.0.0 zip `6a8db242…fa61`; TEST key `test-bb-subtitle-ci` |
| Design | `docs/design/layouts/SUB-02-Subtitle-Studio.png` (owner approved), SUB-03 / SUB-04 for template and export surfaces, CUI design system |
| Semantic policy | Rules default; optional FP32 model policy Issue #69 comment 7593865922 — model NOT available: not enabled, not advertised, no weights |

## Plan (product slice)
1. `src/ui/bb_subtitle.{c,h}` — Studio model + host binding (main thread state, host jobs for engine calls):
   - real `bbf_host` + package-manager trust gate (verified asset services); `subtitle@1` only (compose with
     `semantic {provider: rules, overrides}`, render_preview, export_srt/ass/vtt, import_srt);
   - template catalog from the installed `bb.tpl.core` through a verified asset lease (exact version + content SHA-256);
   - persistence on the admitted storage contract only: domain.v1 `document` entities attached to a content item —
     `doc_kind "transcript"` (schema `blueberry.transcript.v1`, body = the transcript) and `doc_kind "subtitle_doc"`
     (schema `blueberry.subtitle.v1`, body = the last composed SubtitleDocument), Studio settings (style, pin,
     overrides) in the subtitle document's `style_ref` / `style` and a Studio section kept beside it; exact
     `(rev, sha256)` bases (stale -> CONFLICT, nothing written); no new migration (Content Domain I02 coordination);
   - statuses NOT_FOUND / VERIFY / BUSY / UNAVAILABLE kept distinct; never a substitute template or model.
2. `src/ui/bb_shell_subtitle.c` — SUB-02 page: transcript editor (stable word ids, text + timing, monotonic
   validation, undo/redo), Rules analysis + visible overrides + orphan report, Active Word and Emphasis controls
   (independent; FA accent terminology), template/style panel with pins, preview at the playhead, export panel
   (SRT/ASS/VTT) + SRT import, L1 disclosure in Editor and Export (EN + FA).
3. Engineering configuration `-DBB_ENG_SUBTITLE_STUDIO=ON` (default OFF: shared baseline unchanged), route SUB-02.
4. Tests: `ss_studio_ui` (shipped shell headless + real Win32 captures EN/FA x Light/Dark x 1280x720/1600x1000,
   renderer scale 1.0/1.25/1.5), functional SS-01..SS-09 checks, persistence and refusal scenarios.
5. Workflow `phase06-subtitle-studio.yml`: canonical accepted packages (digest-verified), engineering build, functional
   suite, captures, separate deliverable and evidence artifacts.

## Status: STOPPED BY OWNER (handover), 2026-12-10 22:05 +03:30
Implementation and validation were stopped on owner instruction. Everything below is UNVERIFIED: no Windows CI has run,
no SS item is DONE (SUBTITLE_STUDIO_TRACKING.md unchanged: all OPEN). Incomplete code and failing tests are preserved
as they were; nothing was fixed or re-run after the stop.

## Checkpoints (remote, fast-forward only)
| # | Remote SHA | Content |
|---|---|---|
| 1 | `4b550226495327519deb946a766ed284486f6243` | branch, plan, handoff [skip ci] |
| 2 | `bb6cdac4f105b23b500585f74a0999d5ba4fcab3` | model + host binding, SUB-01/02/04 view, engineering configuration, EN/FA strings, `cmake/BBEngSubtitleStudio.cmake`, `tests/subtitle_studio/ss_targets.cmake` [skip ci] |
| 3 | this handover commit (SHA in PR #93) | functional suite `ss_studio_ui.c`, `make_kit_samples.py`, catalog lease consumer fix, in-progress a11y + tab restructuring (interrupted) [skip ci] |

## Files (this task)
| Path | State |
|---|---|
| `src/ui/bb_subtitle.{c,h}` | Studio model + host binding (compose/render_preview/export/import_srt through `bbf_host_engine_call` on host jobs; catalog via verified asset lease; persistence as `document` entities; undo/redo; overrides/orphans; Active Word / Emphasis; pins). Compiles (Linux). |
| `src/ui/bb_shell_subtitle.c` | SUB-01/02/04 view. Compiles at checkpoint 2; the handover edits (below) were NOT compiled. |
| `src/ui/bb_shell.c`, `bb_shell_priv.h`, `bb_router.c`, `bb_shell_packages.c`, `CMakeLists.txt` | `#ifdef BB_ENG_SUBTITLE_STUDIO` hooks only (route dispatch, routes available, quiesce on destroy / handle replacement, self-test wait); option default OFF |
| `cmake/BBEngSubtitleStudio.cmake` | engineering configuration (TEST trust, Studio sources, deferred test targets) |
| `tests/subtitle_studio/ss_targets.cmake`, `ss_studio_ui.c` | functional suite (~70 cases U000-U140) + Win32 captures; NOT passing (see results) |
| `tests/subtitle_studio/make_kit_samples.py` | kit samples: make_fixtures.py output + `not_a_transcript.json` + `markup_l1.srt` |
| `assets/i18n/en.json`, `fa.json` | 172 `ss.*` keys incl. L1 text (FA pending Persian-speaker review). NOTE: the handover view uses `ss.back_to_studio`, which is NOT yet in the catalogs (missing key) |

## Interrupted work (exact state at the stop)
1. **Catalog lease consumer correction (done, compiled, locally verified):** `bbf_pkg_lease_asset` consumer changed from
   "bb.subtitle-studio" to `SS_MODULE` ("bb.subtitle"); the package manager requires an installed engine consumer. U021
   (13 templates from the verified lease) passed locally after it.
2. **Accessibility correction (applied, NOT compiled / NOT re-run):** every `bb_a11y(sh, 0, CUI_A11Y_TEXT, ...)` placed
   after `cui_alert` / `cui_text` was removed from `bb_shell_subtitle.c`. Cause: `bb_a11y` with id 0 annotates the
   PREVIOUS component; after a non-component (alert/text) it renamed the preceding button (the L1 notice renamed
   "Import sample transcript", so U023 and every later case failed with "control not found").
3. **Tab restructuring (INTERRUPTED, applied by script, NOT compiled / NOT re-run):** the shell already draws the module
   tab rail for SUB-01/02/04 (Projects / Studio / Export), so the Studio's own `cui_tabs` bar duplicated it (visible in
   the local snapshot SS03). Edits made: internal tab bar removed from `header()`; `g_sv.tab` is now derived every frame
   from the route (SUB-01 projects, SUB-02 studio or catalog, SUB-04 export); "Browse templates" sets
   `g_sv.templates_open` (catalog inside SUB-02) with a back button keyed `ss.back_to_studio`; `bb_ss_view_set_tab()`
   now only toggles `templates_open`. NOT done: (a) `ss.back_to_studio` EN/FA strings (the generator's key-parity check
   passes, but `bb_t` will show the key); (b) leftover locals in `header()` (`items`, `k`, `tab`) may now be unused or
   undeclared - first compile will tell; (c) the test still calls `bb_ss_view_set_tab(1/3/0)` expecting tab switches:
   it must instead navigate the router (`bb_router_navigate_id(&g_st.router, "SUB-02"|"SUB-04"|"SUB-01", ...)`; SUB-02
   takes the project id as its parameter); (d) projects-list "Open" navigates SUB-02 with the id (kept).

## Reproduction (Linux arm64 local development; NOT Windows evidence)
```
# toolchain (Debian): gcc g++ cmake ninja-build pkg-config libharfbuzz-dev libfreetype-dev libfribidi-dev zlib1g-dev libass-dev; pip meson
# 1) local engine + TEST packages (dev only; NOT the canonical bytes)
cmake -S engines/subtitle -B /tmp/sub -G Ninja -DCMAKE_BUILD_TYPE=Release -DBBS_WERROR=OFF && ninja -C /tmp/sub bb_subtitle
bash engines/subtitle/deps/fetch_fonts.sh /tmp/lpk/fonts; mkdir -p /tmp/lpk/lic; echo x > /tmp/lpk/lic/README.txt; echo dev > /tmp/lpk/SOURCES.txt
cp /tmp/sub/bb_subtitle.so /tmp/lpk/bb_subtitle.dll
python3 engines/subtitle/packaging/make_packages.py --dll /tmp/lpk/bb_subtitle.dll --fonts /tmp/lpk/fonts --licenses /tmp/lpk/lic \
  --sources /tmp/lpk/SOURCES.txt --out /tmp/lpk/out --platform linux-arm64        # or linux-x64
# 2) kit: test_key.json + packages/ + samples/
mkdir -p /tmp/kit && cp /tmp/lpk/out/test_key.json /tmp/kit/ && cp -r /tmp/lpk/out/import /tmp/kit/packages
python3 -m venv /tmp/cv && /tmp/cv/bin/pip install jsonschema pyyaml rfc3339-validator   # (CI: tools/contracts/requirements.txt, hash-pinned x64)
/tmp/cv/bin/python tests/subtitle_studio/make_kit_samples.py /tmp/kit/samples
# 3) engineering build + suite
cmake -S . -B /tmp/be -G Ninja -DCMAKE_BUILD_TYPE=Debug -DBB_FETCH_DEPS=ON -DBB_BUILD_TESTS=ON -DBB_WERROR=OFF -DBB_ENG_SUBTITLE_STUDIO=ON -DBB_DEPS_DIR=<cache>
ninja -C /tmp/be blueberry ss_studio_ui
/tmp/be/ss_studio_ui "/tmp/ssroot پوشه" /tmp/kit /tmp/ssev      # SS_DEBUG=1 dumps the a11y tree when a control is not found
```
Windows (intended, not yet written): kit from the CANONICAL artifact 16424446582 (`dist/packages/*`,
`evidence/test_key.json`, digest `d92e3513…22f2` verified) + `make_kit_samples.py`; engineering build as above with
MSYS2 UCRT64 (`tools/ci/msys2-ucrt64.lock`), `ss_studio_ui.exe ROOT KIT EVIDENCE` (Win32 captures under EVIDENCE/window).

## Local test results (last run, Linux arm64 headless, checkpoint 2 + catalog fix + test file; BEFORE the a11y/tab edits)
PASS: U000, U000b, U001 (gate size 112), U002, U010, U011, U012, U013, U014 (canonical-layout kit installed by the page
action, engine resolved through the host), U020, U021 (13 templates, bb.tpl.core 1.0.0, verified lease), U022 (non-
transcript refused BBF_E_FORMAT, nothing stored), U034 (vacuous), U041 (vacuous).
FAIL: U023 onward - root cause item 2 above (mislabelled import button), so no project was created and every later case
failed or ran on an empty model. The full suite has never run to completion. Snapshot SS03 (projects page, EN dark
1600x1000) rendered correctly apart from the duplicated tab bar (item 3).

## Outstanding issues (finite)
1. Compile and re-run after items 2-3; fix test navigation (item 3c) and add `ss.back_to_studio` strings.
2. Workflow `phase06-subtitle-studio.yml` not written: canonical artifact download + digest check, kit, engineering
   build, `ss_studio_ui`, real Win32 captures (EN/FA x Light/Dark x 1280x720 / 1600x1000, UIA), smoke, separate
   deliverable and evidence artifacts; shared regressions (phase03-build, phase03-win-e2e, phase03-e2e, server-ci,
   contracts-v1) on the exact head.
3. Unverified assumptions to check on the first real run: transcript `content_id` differing from the project
   `content_id` is accepted by compose; template colour parameter format `#rrggbbaa` (lowercase) accepted; SRT-import
   language detection (Arabic-script bytes) and interpolated word timing (`word_timing: "none"`).
4. Renderer scale 1.25/1.5 is headless renderer scaling only; physical DPI is NOT validated.
5. Owner decisions / dependencies: project persistence as `document` doc_kind `subtitle_doc` with schema
   `blueberry.subtitle_compose_request.v1` (coordinate with Content Domain I02; no migration added); render@1 (burn-in,
   SS-07 "preview equals export render") gated in the UI; no Media/ASR (no video under the preview); FA L1 text needs
   Persian-speaker review; RS-1..RS-8 unchanged; optional semantic model not enabled (#69).
