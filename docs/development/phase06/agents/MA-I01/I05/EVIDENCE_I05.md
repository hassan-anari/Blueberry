# PH06-MA-I04-R01 / I05 — Q2-B1 closure: MEDIA-02 timeline usable after scrolling at 1280×720 (EVIDENCE)

**Result: Q2-B1 CLOSED. MEDIA-PRESENTATION-ACCEPTED** under the existing independent verdict
FINAL-MEDIA-PRESENTATION-DELTA-VERDICT (PH06-MA-QA02,
[PR #117 comment 7618573747](https://github.com/hassan-anari/Blueberry/pull/117#issuecomment-7618573747)): "When it is closed
with evidence, the delta is accepted with no further review." No new general QA cycle; no baseline promotion; not merged.

| | SHA |
|---|---|
| Continued from | executable `b8978b95e8117ac652549df2486470b474e4cfb6`, records `4781b174` |
| **Final executable (tested)** | `1158758efe65cfa5f7576d03620973a9f0ec230a` |
| Intermediate (superseded) | `a82f2761` (run 48776818120: product reveal working, harness layer marking wrong, keyboard FAIL — see below) |
| Negative control (separate branch, never merged) | `ph06-ma-i05-negative-control` `6b3e587c` = the final tree with the focus reveal disabled |

## Windows verification on the final candidate (targeted: phase06-ma-i01, real `blueberry.exe`, Win32 backend)

Run [48781930110](https://github.com/hassan-anari/Blueberry/actions/runs/48781930110) on `1158758e` — **SUCCESS**
(Windows job 149974462110, Linux 149972310509, MA-06 kit 149972310965). Shared gates by `pull_request` on `1158758e`:
contracts-v1 48781899801 SUCCESS, server-ci 48781899811 SUCCESS.

| Check | Result |
|---|---|
| Captures | 83 (71 of I04 + 4 MA-DETS + 4 MA-DETE + 4 MA-KEYS1), 0 pairing errors |
| **(a) scrolled 1280×720 MEDIA-02 + B3** | **PASS** — MA-DETS EN/FA × light/dark: the page scrolled 119–123 px so ruler, playhead and waveform lie wholly inside the content viewport (253/0, 74, 1027×646). Handle/line 15.14:1 (dark) / 15.25:1 (light), waveform bars 5.07/3.69:1 (dark) and 5.49/3.54:1 (light). B3 now REQUIRES all four 1280×720 configurations (plus the 1600 ones). MA-DETE (end of page: Probe, Identity, Used in, Proxy, jobs) EN/FA × light/dark measured as text |
| **(b) keyboard traversal at 1280×720 (K9)** | **PASS** — MEDIA-02 at 1280×720 in all four configurations: 34 Tab + 34 Shift+Tab stops, K1–K8 ok, every page stop (9: aspect ×3, fit ×2, Previous/Next frame, timeline slider, Copy fingerprint) wholly inside the content viewport and the window when focused, ring visible. Tab reveals the slider (page offset 80 px) and Copy fingerprint (444 px); Shift+Tab returns to the preview controls (13 px). MEDIA-02 at 1600 (EN-dark, FA-light) K9 ok |
| Contrast | 0 below the minimum across 83 captures, zero exemptions, lowest enabled text 4.55:1; 5469 text + 321 non-text measurements |
| Occlusion (coverage-based) | 159 page nodes wholly under the drawer (+12 px halo) not measured; **170 partially covered nodes measured on their visible remainder and gated: 0 failures**; 0 slivers < 3 px |
| Page viewport | 572 nodes scrolled out of the content viewport (not measured), 844 measured on their visible part |
| B1 / B4 | PASS (14 OV-03 captures, 4 coverage cells) / PASS (6 checks) — unchanged |
| K1–K8 | MEDIA-01 49/49, MEDIA-02 34/34 (1600) and 34/34 ×4 (1280), OV-03 60/60 — PASS |
| ctest | Windows 145/145 (ma_present_test passed); Linux 142/142 + 145/145 |
| Functional preserved | ma_core_test 243/0, ma_func 41/0, check_issued 6 packages 0 refused, MA-06 ma_ss_handoff 25/0 (4 recorded consumer findings, unchanged); no package rebuild |

Artifacts of run 48781930110: evidence `ph06-ma-i01-evidence-win64` 16523835396 (zip SHA-256
`0997d0abf16b3d9c4538f2d9561cbdbdece9ae82eed104071011fc06847b3767`), deliverable `ph06-ma-i01-blueberry-engineering-win64`
16523460552 (`6280d2c1fbb99718ea7f92dac7722930ba621c2102dc391c2661d0f65c000db9`), Linux evidence 16521423552, MA-06 kit evidence
16522041953.

## Negative control — the traversal fails without the reveal (so the reveal was added because (b) failed)

Run [48781934693](https://github.com/hassan-anari/Blueberry/actions/runs/48781934693) on `ph06-ma-i05-negative-control`
`6b3e587c` (same harness and shots; `bb_media_content_after()` returns before the reveal): **K9 FAIL in all four 1280×720
configurations** — the focused timeline slider stays at y 696–792 and Copy fingerprint at y 1126–1156 in a viewport that ends
at y 720 (required stops missing: `ma.wave.position`, `ma.identity.copy`). MEDIA-02 at 1600 passes K9 in both trees.
Evidence artifact 16524376204 (zip SHA-256 `c3522a3c74802f9ca21a9e352dc82371a8566e24fe8c64477a6adb7d882457af`).
The new harness on the accepted `b8978b95` evidence (16513809766): B3 FAIL (no 1280 coverage), K9 FAIL (no page stop
recorded), 0 contrast failures with coverage-based occlusion (170 partial nodes measured).

## What changed (presentation / accessibility / tests only)

Product — `src/ui/bb_shell_media.c`, one call in `src/ui/bb_shell.c` `content()` under `#ifdef BB_ENG_MEDIA_WORKFLOW`
(default-OFF builds unchanged): `bb_media_content_after()` — when a control of the MEDIA-02 page receives **keyboard** focus
(focus ring showing), the page's `content` scroll moves the least that shows it plus 8 px (its 2 px ring) inside the content
viewport; a control taller than the viewport gets its top at the top. No movement on pointer focus, other pages, an open
dialog or OV-03 drawer, controls outside the page (sidebar, header), or a control already in view. Ids `ma-detail` and
`ma-timeline` added to two existing boxes. No colour, size, text, layout, functional, ASR, engine, persistence or contract
change; Play stays disabled with "No sound output in this build".

Self-test (BB_MA_SELFTEST only): MA-DETS / MA-DETE / MA-KEYS1 shots; every shot starts at the page top; a keyboard stop is
recorded after its rectangle is stable for 3 frames; `cv` layer (page node = centre inside `ma-detail`; CUI accessibility
parents are annotated elements, not layout boxes — the cause of the `a82f2761` failure); `content_view`, `sidebar_view`,
`content_offset` geometry; keyboard rows carry the content viewport and page offset; summary carries the window size.

Harness: `ma_contrast.py` — coverage-based occlusion (QA02 determination), viewport clipping, 1280×720 B3 coverage gate;
`ma_keyboard.py` — K9, `cv` stops keyed by name + tree index for K4/K6, all four 1280 configurations required. No threshold
lowered, no exemption introduced. Workflow: ≥ 83 media screenshots.

## Findings (owner disposition; not blockers of the media delta)

- **I05-F1 (shell-owned, B-UI):** at 1280×720 the shell sidebar items "Packages" (y 711–751) and "Settings" (y 753–793) are
  outside the window when focused (EN and FA): the shared `sidebar-nav` scroll does not follow keyboard focus either. Reported
  by K9's shell section, not gated; not changed here (shared shell, all modules, Phase 03 owner).
- **I05-F2 (harness):** in the negative-control run one OV-03 progress bar (`MA-KEYJ1_en-dark_1280x720_OV-03`, job 1) measured
  1.33:1 — the bar was (nearly) full, so the harness read the fill against its own anti-aliased edge (no track visible). Same
  code path in both trees (MEDIA-01 + drawer; the reveal is MEDIA-02 only); the final candidate's run passed it. A full bar,
  like an empty one, should be reported as "not measurable" — recommended harness hardening.
- QA02 non-blocking notes unchanged: Cancel ordinals renumber, no visible scrollbar in the job list, bb_shell_jobs.c B-UI review
  (I04-F2), I04-F3 shared headers, I04-F5 phase03 suites not dispatched.

Carried (outside #117): P1 confidence null ≠ low, P2 timing quality / clamps, P3 part-set provenance (#115).
