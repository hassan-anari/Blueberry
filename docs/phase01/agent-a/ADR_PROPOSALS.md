# Phase 01A — Architecture Decision Record proposals (agent A)
Revision 0.1.0 | 2026-12-04 | Status of every ADR: **PROPOSED** (owner approval required before Phase 02).
Evidence references point to GATE_REGISTER.md rows and BENCHMARK_REPORT.md sections.

---
## ADR-A01 — Keep CUI, pinned by commit, with a small Blueberry patch queue
**Context.** G07 required empirical validation, not rejection on documented limits. At `0b8113f8` CUI shapes and
reorders Persian in static text and single-line fields, but its multi-line text area drew Persian unshaped and in
logical order (FAIL; Local-Linux probe screenshots before the patch).
**Decision.** Keep CUI (C99, MIT). Pin an exact commit (`cmake/BBDeps.cmake`). Carry fixes as reviewed patches in
`spikes/native_media/patches/cui/` applied by FetchContent; offer each upstream. First patch **BB-CUI-001**
(+105 / −2 lines in `cui_textedit.c`): each wrapped text-area line reuses CUI's own single-line caret-cell model
(shaping, bidi levels, grapheme stepping, selection spans, hit testing, IME rect), per-paragraph base direction
(first strong letter, else the area's direction). No new dependency: CUI's internal OpenType shaper (GSUB/GPOS) and
Unicode 17 bidi tables suffice for Persian; HarfBuzz/FriBidi/FreeType were therefore **not** added to the UI.
**Consequences.** + no framework switch, tiny binary, one text engine in the UI. − we own a fork delta until
upstream merges; CUI's shaper is an "experimental OpenType subset" (complex Arabic-script fonts beyond Vazirmatn/Inter
must be re-validated); no screen-reader support (ADR-A08). Upgrade rule: bump the commit only with the full UI probe and
screenshot set green.
**Rejected alternatives.** HarfBuzz+FriBidi text adapter inside the UI (not needed for Persian per evidence; keep as a
fallback if a font fails); switching UI framework (out of mandate).

## ADR-A02 — Typography and iconography tokens
**Decision.** `bb_design` is the only place fonts/icons are chosen. UI roles map to Inter 4.1 faces (400/500/600/700) with the
same-weight Vazirmatn 33.003 face as first fallback, so glyph selection is per script and independent of UI language;
fonts load only from the app's `fonts/` folder. Persian line height 1.6. Icons: Lucide via CUI, referenced by semantic
tokens (`bb_icon("media.play")`). Subtitle fonts live in a separate catalogue/folder with user import.
**Open items.** Persian digits in CUI components (calendar day numbers, chart axes are Latin digits; CUI has no digit-shaping
option) → small CUI patch or formatter hook in Phase 02; Solar Hijri calendar is a Phase 03 component (CUI month view
is Gregorian only; Persian month names supplied via `cui_set_strings`).

## ADR-A03 — Media engine boundary: FFmpeg libav* behind a C99 `bb_media` API, non-destructive by construction
**Decision.** One C API (`bb_media.h`): probe → decode/seek → audio → render/export, all in integer microseconds from
rational time bases; originals only opened read-only; outputs written to `*.part` in the destination folder, verified by
decoding, then atomically renamed (`MoveFileExW(…REPLACE_EXISTING|WRITE_THROUGH)`); every job takes a `bb_job`
(cancel, progress, error, test-only byte quota). Accurate seek = keyframe seek + decode-forward, with automatic
back-off for open-GOP streams (HEVC CRA/RASL; found by the seek test). A render manifest records source SHA-256,
graph, encoder, sizes and output SHA-256 (MEDIA-016).
**Consequences.** Reusable for the V2 editor (timebase, graph, job and manifest are editor-agnostic); the V1 surface
stays one source + bounded trim + one overlay track.

## ADR-A04 — FFmpeg distribution: our own minimal LGPL-2.1 build, dynamically linked
**Decision.** Phase 01 used BtbN `n8.1.4 win64-lgpl-shared` (LGPLv3 because of `--enable-version3`, many unneeded
external libs). Phase 02 builds FFmpeg from pinned source with a reproducible script: `--disable-everything`
+ required demuxers/decoders/parsers/filters, libass+HarfBuzz+FriBidi+FreeType, Media Foundation, AMF, NVENC,
oneVPL (QSV), no network protocols, no `--enable-version3`, no GPL, no non-free. Shipped as DLLs with source offer.
See DEPENDENCY_LICENSE_INVENTORY §2–3.

## ADR-A05 — Encoder policy: hardware first, OS-licensed software fallback, explicit profile
**Decision.** Runtime probe (`bb_hwcaps_probe`) opens each encoder and encodes 8 test frames; order NVENC → AMF →
QSV → Media Foundation (`h264_mf`) → software fallback. The chosen encoder is recorded in the manifest and shown to the user
(MEDIA-013). A GPU failure mid-export fails the job cleanly; the user re-renders with the fallback (no silent switch
mid-file). OpenH264-from-source is not shipped as the fallback (patent coverage, inventory §3).
**Evidence status.** On CI only the software path ran (no GPU) → hardware paths NOT RUN pending owner hardware.

## ADR-A06 — One subtitle compositor for preview and export: libass via the FFmpeg `ass` filter
**Decision.** Subtitles are authored as a model (words with µs times → cues → style) and serialised to ASS; preview and
export both render through the **same filter-graph description** (`graph_spec`), preview at reduced size
(540×960) and export at output size. Animated styles are expressed with ASS override tags (`\t`, `\move`, `\fad`,
colour/scale), which libass renders deterministically at any timestamp (seek = export state). `Encoding -1` is mandatory
so libass picks each event's base direction (otherwise Persian word order is reversed — measured).
**Evidence.** Golden frames (preview graph vs decoded export) ≥ 40 dB PSNR for 4 styles; persistent preview pipeline is
pixel-identical to one-shot rendering; word-order test passes for Persian, mixed, numbers, English.
**Custom GPU/CPU renderer — evaluated, not chosen for V1.** Would need its own HarfBuzz/FriBidi layout (a second,
incompatible layout implementation, which ARCHITECTURE §6 warns against) plus export parity work. Revisit only for
effects libass cannot express (per-glyph physics, 3D, shaders); the model→renderer boundary in `bb_subs.h` keeps that
option open. Limits recorded: ASS export loses nothing for these 4 styles; SRT carries text+timing only (SUB-022 note).

## ADR-A07 — Local ASR: whisper.cpp in a separate process, models as verified downloads
**Decision.** `bbasr.exe` links whisper.cpp (C API only) and runs as a child process of the app (a crash or OOM in
inference cannot take down the editor; cancellation = terminate). Models are not bundled; SHA-256-verified download
with resume (MODELS.md). Default model chosen from BENCHMARK_REPORT §ASR by WER/CER *and* RTF/RAM on reference profile A;
a larger model is offered on profile B. GPU backends (Vulkan/CUDA) are a build variant to evaluate on owner hardware
(NOT RUN). Optional audio-only cloud fallback (SUB-006) stays opt-in and is never required.
**Open.** Representative Persian corpus (owner protocol) decides the default; FLEURS-only results do not.

## ADR-A08 — Accessibility stance for V1
CUI has no accessibility tree (no UI Automation provider → no screen reader). Keyboard reach and focus visibility are
partially available. Options for owner decision: (a) accept for the pilot with documented gap (BB-CORE-013 "document
screen-reader gaps and release decision"); (b) fund a UIA provider for CUI (estimate in Phase 02 planning). Recommendation:
(a) for Phase 02–06 with (b) scheduled before public release.

## ADR-A09 — Local project store: SQLite WAL, append-only revisions with content hashes
**Decision.** SQLite (pinned amalgamation) in WAL mode, `synchronous=FULL`, one transaction per revision; revisions
append-only with SHA-256 of the body; on open run `integrity_check` **and** hash verification before any write;
a damaged database is refused and left byte-identical for recovery from backup (never "repaired" by overwrite);
online backup API for snapshots. Evidence: 12 forced kills mid-commit with zero lost acknowledged commits; payload corruption
that `integrity_check` alone misses is caught by the hash check.
**Not covered here (Phase 02/G12 owners):** power-loss (needs hardware test), sync/outbox, migrations.

## ADR-A10 — Build/toolchain
MinGW-w64 UCRT GCC (MSYS2) with `C_STANDARD 99`, `C_EXTENSIONS OFF` for Blueberry targets; static libgcc/libstdc++/
winpthread so the artifact needs no runtime installer; CMake FetchContent pins (commit SHAs, SHA-256 for archives);
CI on `windows-2025`. Note: `whisper.h`/`ggml` headers trigger C11-typedef warnings under `-std=c99` (warnings only;
they are only included by `bbasr.c`). MSVC remains possible (CUI and whisper support it) if code signing / PDB tooling
prefers it in Phase 09.
