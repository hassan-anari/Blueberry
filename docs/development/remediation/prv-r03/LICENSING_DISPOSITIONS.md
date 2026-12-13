# PRV-R03-D01 — distribution dispositions for the held identities

Authority: owner decision #136 comment 7674350545 (public access approved; third-party rights not waived).
Machine-readable: `packaging/distribution/public-eligibility.v1.json` (`blockers`, per-identity `copyright` and
`conditions`), kits `packaging/distribution/source-kits.v1.json`, checks `tools/release/verify_ffmpeg_lgpl.py`,
`.github/workflows/prv-r03-compliance.yml`. This is an engineering compliance analysis, not legal advice; where a
licence condition depends on a decision only the owner (or counsel) can make, it is a blocker below.

## Separating the questions
| Question | Nature | Resolved by |
|---|---|---|
| Copyright licence conditions (LGPL/GPL/MPL source, notices, relinking) | mechanical, verifiable | kits + checks in this PR |
| Terms the first-party code is distributed under | owner decision (D-LIC, PH02-DEC-007, deferred "before any distribution") | B-2 |
| Toolchain-vendor terms (Visual Studio Distributable Code) | owner/legal | B-2 (ii), B-3 |
| Codec patents | third-party rights, risk decision; not a copyright condition | B-1 |

## Identities
**runtime.ffmpeg-min 8.1.4-bb.4 (essential)** — copyright side ESTABLISHED from the issued bytes: embedded configure
line = `CONFIGURE_FLAGS.txt` = `build_ffmpeg.sh@63c67513` (37 flags); no `--enable-gpl/nonfree/version3`; all six DLLs
report "LGPL version 2.1 or later"; SOURCES.txt = deps.lock = kit commits (10); every licence text and the toolchain
runtime notices shipped. Kit (FFmpeg + FriBidi required; zlib, FreeType, HarfBuzz, libass, dav1d, nv-codec-headers,
AMF headers, libvpl, build script) is published in the same release (LGPL-2.1 s4 "equivalent access from the same
place"). DLLs are separate and replaceable. Codecs are unchanged. HOLD on B-1 and B-2(i).

**bb.subtitle 1.1.0 / 1.2.0-eng.1** — FriBidi is linked statically. Least disruptive compliant path: LGPL-2.1 s6(a)
by complete source — the kit holds bb_subtitle.dll's complete source at the producing revision plus FriBidi and the
other static libraries, and `relink.sh` rebuilds the module from the kit alone with a modified FriBidi (CI: unmodified
and marked-change relinks, exports/imports checked, LoadLibrary + bbf_module_entry). No binary change, so no successor;
issued bytes untouched. HOLD on B-2(i). 1.2.0-eng.1 additionally joins the catalog through R09 (explicit-only semantic
group; weights never published).

**module.asr 1.1.0** — GPL-3.0-or-later as a whole (tinyasr); first-party crate declared GPL-3.0-or-later. Corresponding
Source kit: engines/asr@3ed2ee57, tinyasr@70dc7786, `cargo vendor --locked` of every crate. Rust std = System Library.
Static MSVC runtime: GPL-3.0 s1 System Library ("a compiler used to produce the work") vs. Visual Studio Distributable
Code terms (must bind end users to protective terms; must not subject Distributable Code to an Excluded License — GPL is
one) — a genuine tension with GPL-3.0 s10. HOLD on B-3.

**runtime.semantic-ort 1.32.0-bb.2** — ONNX Runtime MIT (notices shipped); Eigen MPL-2.0 under `EIGEN_MPL2_ONLY`
(onnxruntime `cmake/adjust_global_compile_flags.cmake`): Source Code Form in the kit, archive SHA-1 =
onnxruntime `cmake/deps.txt`; other dependencies permissive. bb_onnxruntime_mt.dll links the MSVC runtime statically
→ Distributable Code end-user terms needed. HOLD on B-2(ii). Catalog via R09.

## Blockers (finite)
- **B-1 (D-R03-1)** owner accepts the codec-patent exposure of the software decoders h264, hevc, aac, aac_latm,
  mp3float and the native aac encoder for public engineering distribution — or obtains licences/opinion first. No
  clearance is claimed. (hwaccel and *_mf/nvenc/amf/qsv paths use OS/driver components.)
- **B-2 (D-LIC)** owner adopts first-party distribution terms. Minimal text that satisfies both conditions:
  > Blueberry first-party components are distributed under these terms. You may modify the Blueberry components you
  > received for your own use and reverse engineer them for debugging such modifications; this permission covers any
  > component that links a library under the GNU Lesser General Public License. Components built with Microsoft Visual
  > C++ include Microsoft runtime code; you may not reverse engineer, decompile or disassemble that runtime code except
  > as applicable law permits, nor remove its notices.
  (Or adopt an open licence for the first-party code, e.g. MIT as bb.director already declares, plus the Microsoft
  clause.) Affects module.media + runtime.ffmpeg-min, bb.subtitle 1.1.0/1.2.0-eng.1, runtime.semantic-ort.
- **B-3 (D-R03-3)** module.asr: authorize successor **module.asr 1.1.1** (same source, target
  x86_64-pc-windows-gnu, GCC Runtime Library Exception; ASR acceptance re-run by its owner) — recommended — or record a
  legal acceptance of the MSVC system-library position.

Unblocking is a one-line change of `public-publish-request.v1.json` per identity: the publisher refuses any identity
not `eligible`, builds and attaches its kit, and re-verifies anonymously.
