# Golden frames changed by #68 O3 (PH06-IJ-ADOPT01) — before/after evidence

Scope: `engines/subtitle/tests/golden/windows-x64.json`, 18 V01 frames. **13 are unchanged byte for byte.** 5 change, all
because of the O3 correction (bottom-edge ink fit using the measured ink of the drawn bitmaps). The D1 coincidence rule
(SEM4) changes no golden frame (no golden document carries `CueWord.highlight`). No hash was copied from a run without the
checks below; the 13 unchanged entries were not touched.

Safe area of the V01 documents: `Style.safe_area.bottom = 0.15` → the last allowed ink row is `floor(H·0.85) − 1`:
**1631** for 1080×1920 and **917** for 1920×1080. Ink rows measured on the PNGs in this folder (alpha > 0, own decoder),
the engine figure is the cue-level measured exclusive bottom logged during layout (`BBS_DBG_FIT`, local diagnostic build).

| Frame | Before ink rows | After ink rows | Limit | Reason for the change |
|---|---|---|---|---|
| synthetic_edu_fa_1080x1920_bb.word-pop_c0 | 1555..**1637** | 1549..1631 | ≤1631 | visible ink 6 rows below the safe bottom (engine: word bottoms 1637–1640 excl. vs 1632) — O3 defect, now inside |
| synthetic_edu_fa_1920x1080_bb.word-pop_c0 | 860..**921** | 855..916 | ≤917 | visible ink 4 rows below the safe bottom — O3 defect, now inside |
| synthetic_creator_fa_1920x1080_bb.karaoke_c2 | 859..**918** | 858..917 | ≤917 | outline+shadow ink 1 row below the safe bottom — O3 defect, now inside |
| synthetic_creator_fa_1920x1080_bb.phrase-stacking_c1 | 811..**918** | 806..913 | ≤917 | ink 1 row below at this instant; the cue's full ink (later-revealed lines) reaches further — fit is per cue so a cue never jumps while shown |
| synthetic_creator_fa_1080x1920_bb.phrase-stacking_c1 | 1489..1631 | 1483..1625 | ≤1631 | inside at this instant, but the same cue's later-revealed line reaches 1637 (engine: words 2..8 bottom 1638 excl. vs 1632, over 6). Per-cue placement (no jump mid-cue) moves the whole cue up 6 rows |

Every changed frame moves **up** by the measured overshoot only (1–6 rows); width, colours, glyphs, shaping and timing are
unchanged (visual comparison of `*.before.png` / `*.after.png`). The previous checks did not see this because
`check_frames.py` F4 tests a 2 % frame margin, not the document's safe area.

Acceptance of the 5 new hashes follows the README of the golden folder: (1) `check_frames.py` 18/18 on the new frames,
(2) Linux arm64 cross-stack frames byte-identical to the Windows CI frames (V02 on Windows compares against these hashes,
taken from the Linux cross-stack run; a mismatch fails V02), (3) visual review of this folder. Results: TEST_EVIDENCE_ADOPT01.md.
