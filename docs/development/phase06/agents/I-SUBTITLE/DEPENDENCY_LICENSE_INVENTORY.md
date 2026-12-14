# I-SUBTITLE — dependency and license inventory (PH06-I01)

Status: engineering inventory. **Production redistribution is NOT approved** (FriBidi LGPL decision open, signing
authority undecided PH02-DEC-009). No new mandatory dependency was added: every library below is the accepted PR #4 /
PR #8 pin (F06 text stack) or the accepted core cJSON lock.

## 1. Linked into `bb_subtitle.dll` (statically)

| Component | Version / pin | License | Source of pin | Notes |
|---|---|---|---|---|
| FreeType | 2.14.3, tag `VER-2-14-3`, commit `0a0221a1347e2f1e07c395263540026e9a0aa7c7` | FTL (FreeType License) | `deps/deps.lock` ← PR #4 `spikes/native_media/ffmpeg/deps.lock` @ `0aa0039e` = PR #8 lock @ `62cd866b` | zlib/bzip2/png/brotli/harfbuzz options disabled |
| HarfBuzz | 11.5.1, commit `7497c4147469fd4102a7229222586ad5c743c5a1` | MIT | same | no glib/icu/graphite/gdi/directwrite; C++ (libstdc++ linked statically) |
| GNU FriBidi | 1.0.16, commit `68162babff4f39c4e2dc164a5e825af93bda9983` | **LGPL-2.1-or-later** | same | see §4 |
| zlib | 1.3.1, commit `51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf` | Zlib | same | PNG encoder (deflate) |
| cJSON | 1.7.18, archive SHA-256 `3aa80684…f5ee5` | MIT | `cmake/BBDepsLock.cmake` (accepted core lock), `engines/subtitle/CMakeLists.txt` | |
| MinGW-w64 GCC runtime (libgcc, libstdc++, winpthreads) | GCC 16.2.0-7 (locked toolchain `tools/ci/msys2-ucrt64.lock`) | GPL-3.0 with GCC Runtime Library Exception; winpthreads MIT/BSD | A-CORE lock | static (`-static-libgcc -static`); the DLL imports only Windows system DLLs (CI gate) |

The pins are cloned at the tag and the checked-out commit is compared with the lock (`deps/build_textdeps.sh fetch()`;
a mismatch aborts). `textdeps/share/blueberry/SOURCES.txt` (CI evidence `textdeps_sources.txt`) records what was built.

## 2. Engineering harness only (never in a package)
| Component | Pin | License | Use |
|---|---|---|---|
| libass | 0.17.4, commit `bbb3c7f1570a4a021e52683f3fbdf74fe492ae84` | ISC | parse/render validation of `export_ass` output in `bbsub_harness` |
| D-PACKAGES `bb_packages_testtrust`, Monocypher 4.0.2, miniz, SQLite (root build locks) | `cmake/BBDepsLock.cmake` | project / CC0-BSD / MIT / public domain | `tests/pkg_import` real-import test only |

## 3. Data packages
| Package | Content | License | Pin |
|---|---|---|---|
| `font.base` 1.0.0 | Vazirmatn v33.003 (Regular/Medium/SemiBold/Bold), Inter 4.1 (same weights), Noto Emoji (variable, monochrome) | OFL-1.1 (texts shipped in the package) | `deps/FONTS.lock` (archive + per-file SHA-256) |
| `bb.tpl.core` 1.0.0 | 13 declarative `template.json` (12 × `bb.*` 1.0.0, `community.sticker-tilt` 1.0.1) | LicenseRef-Blueberry-pending | transferred from PR #8 tested source `9cceb5de` |

Build-only tools (not shipped): A-CORE locked UCRT64 toolchain, msys `git`/`make` (pacman, versions recorded in
`evidence/toolchain.txt`), meson 1.9.1 sdist (SHA-256 `4e076606…c74ac`), Python (locked) for packaging scripts.

## 4. FriBidi (LGPL-2.1-or-later) — open decision

**Current engineering build (preserved for acceptance):** FriBidi is linked statically into `bb_subtitle.dll`, exactly
as in the accepted feasibility builds (PR #4, PR #8). This is acceptable for review artifacts; it is **not approved for
production redistribution**, because LGPL-2.1 §6 requires that a recipient can relink the work with a modified
library.

Compliant distribution alternatives (owner decision; none implemented beyond documentation, no architecture change):

| Option | What ships | Pros | Cons / work |
|---|---|---|---|
| A. FriBidi as a separate replaceable DLL | `libfribidi-0.dll` (built from the same pin, shared) next to `bb_subtitle.dll` inside the `bb.subtitle` native package; LGPL text + source offer/URL | standard LGPL route; users can swap the DLL | one more DLL in the closure (DLL-closure gate must allow it by name); package signing covers it; ~150 KB |
| B. Relinkable object files | static build as today **plus** the `bb_subtitle` object files / static archive and link script, so a user can relink against a modified FriBidi (LGPL-2.1 §6a) | keeps one DLL, no runtime change | must ship objects for every release; reproducible link instructions; larger source/compliance burden |
| C. Replace FriBidi | UAX #9 implementation under a permissive license (e.g. SheenBidi, Apache-2.0) behind the same `bbsc` text layer | removes LGPL obligations | new dependency → owner approval, re-validation of all Persian typography and golden frames; not in PH06-I01 scope |
| D. HarfBuzz-only + own bidi | — | — | not recommended (UAX #9 correctness risk) |

In every option the package must carry the LGPL text, a notice, and the exact corresponding source (the pinned commit
above). `packaging/make_packages.py` already ships `THIRD_PARTY_NOTICES.txt`, `SOURCES.txt` and the license texts in the
native package and states that redistribution is not approved.

## 5. License texts in the native package
`licenses/`: `freetype-FTL.txt`, `freetype-LICENSE.txt`, `harfbuzz-COPYING.txt`, `fribidi-COPYING-LGPL-2.1.txt`,
`zlib.txt`, `libass-COPYING.txt` (harness dependency, carried for completeness), `cJSON-LICENSE.txt`; plus
`THIRD_PARTY_NOTICES.txt` and `SOURCES.txt` at the package root. Fonts carry their OFL texts in `font.base`.

## 6. Module own license
`LicenseRef-Blueberry-pending` (engine manifest and package manifests) — the release license is an open owner decision
(ARCHITECTURE_FREEZE: "This freeze does not resolve release license").
