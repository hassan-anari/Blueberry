# Engine and Architecture Comparison — Director 3D
Revision 0.1.0 | 2026-12-06 | Phase 01R-B, Agent B

Measured figures come from Windows CI (`evidence/`, run 47570979367; PERFORMANCE_REPORT.md). Engine capability details: ENGINE_INTEROPERABILITY_REPORT.md.

## 1. Requirements that decide the architecture
1. A **real interactive viewport** (orbit/pan/zoom, select, move camera/actor/light, see the result immediately).
2. A **9:16 shot preview** and **storyboard export** that show *the same* scene and camera.
3. Lightweight native Windows app: small optional module, no mandatory heavy runtime, no GPU requirement (creator laptops; the CI VM has none).
4. Untrusted AI scene specs → strict validation, no generated code execution.
5. Ordinary edits (move/rotate, change a camera) must not regenerate geometry.

## 2. Architectures compared
| | **A. Forma geometry + Jolteon rendering + lightweight viewport** | **B. Shared native GLB viewport + procedural primitives + low-poly library** | **C. Hybrid (chosen)** |
|---|---|---|---|
| What it is | Scene → Forma script → GLB → Jolteon for previews/storyboards; a separate viewport for interaction | One native renderer reading GLB-like meshes, built-in primitives and a fixed low-poly library | B's single renderer + procedural library, **plus** a content-keyed mesh cache (edits only change transforms), GLB as exchange (export + bounded import), Forma/Jolteon/BoneDry as *optional* external tools |
| Interactive viewport | Not provided by Forma/Jolteon (headless CLIs) → a third renderer is needed anyway | Yes | Yes (same renderer) |
| Preview = storyboard = viewport pixels | No: viewport and Jolteon differ in shading (composition agrees within 0.4 %, measured) | Yes | Yes — tested by pixel hash (`storyboard_matches_preview`) |
| Edit latency | Process round trip: Forma 45–69 ms + Jolteon 145–192 ms per 270×480 shot (measured) | in-process | in-process: preview 540×960 30–34 ms median, viewport 1280×720 12–28 ms (measured) |
| Geometry regeneration on edit | Forma re-evaluates the whole scene script | depends on caching | none for moves/rotations; AI revision r1→r2 regenerated 2 meshes, reused 20 (measured) |
| Footprint | ~6.1 MB of optional engines + viewport + glue | ~0.4 MB | `director_3d.dll` 420,860 B; package zip 1.42 MB incl. fonts (measured) |
| Build chain | C + three Rust workspaces | C only | C only for the product; Rust only to build optional tools |
| GPU dependency | None on Windows (Jolteon GPU = Metal only) | None | None |
| Licences in the shipped product | GPL-3.0 (Forma) + MIT ×2 | MIT/OFL only | MIT/OFL only; GPL tool optional and separate |
| Bespoke props / high-quality stills | Strong | Limited to library | Available on demand via the optional tools |
| Verdict | Feasible (end-to-end works on Windows, measured) but heavier, slower, and still needs a viewport | Good core, but without the cache and exchange path it repeats work and is closed | **Smallest viable**: B's core with C's caching and optional tool boundary |

## 3. Engines evaluated (pinned revisions)
| Engine | Role tested | Windows build | Ships in V1? | Why |
|---|---|---|---|---|
| **Forma** `20fd619` (GPL-3.0) | Geometry from Blueberry data → GLB/PNG | ✔ 54 s, 3.3 MB | **Optional tool** | Works well (< 70 ms, watertight, correct scale) but the film-set library is simpler and in-process; useful later for bespoke props |
| **Jolteon** `b8679b9` (MIT) | Shot renders from Blueberry or Forma GLB | ✔ 25 s, 1.15 MB | **Optional tool** | Better-looking stills, composition matches ours; CPU-only on Windows (Metal-only GPU), 145–192 ms per small frame → not interactive |
| **BoneDry** `ce5cff7` (MIT/Apache-2.0) | Rig + walk clip → animated GLB | ✔ 31 s, 1.6 MB | **Deferred** | Works and cgltf parses the skinned GLB; our renderer does not play skinning; V1 uses procedural poses + linear blocking |
| Sibling engines of the same organisation | — | — | — | Not evaluated: no demonstrated requirement left unsolved |

## 4. Small native C libraries
| Library | Use | Decision |
|---|---|---|
| **cgltf** (MIT) `85cd623`, single header, SHA-256 pinned | GLB parse for import, Forma/BoneDry output checks, export self-verification | **Used** — tiny, robust, bounded by our size/triangle limits |
| **stb_image_write** (MIT/PD) `6b5799b`, SHA-256 pinned | PNG export (storyboards, camera PNGs) | **Used** |
| cglm / HandmadeMath | vector/matrix math | **Not used**: the needed subset is ~5 KB (`bb3d_math.h`); no SIMD need at these scene sizes |
| CUI (MIT) `0b8113f` (same pin as Phase 01A / PR #4) | Host UI, Persian/RTL text shaping, image display | **Used** by the host only; the 3D module does not link CUI |
| OpenGL via CUI | viewport acceleration | **Not used** in the spike: CUI does not expose its GL context as an API, the CI VM has no GPU, and storyboard export would need a second path/readback. Kept as an optional backend behind the same `render()` call (ADR-B02) |
| Electron / browser Three.js / Unity / Unreal / Blender | — | Excluded by the assignment |

## 5. Licences, provenance and distribution obligations (facts, not legal advice)
| Component | Licence | How it is used | Obligation if distributed |
|---|---|---|---|
| Blueberry spike code, procedural assets | Blueberry-owned (the repository has no LICENSE file at the base commit) | compiled into `director_3d.dll` / host | owner decides |
| CUI | MIT | statically linked into `director_lab.exe` | include notice — done (`licenses/CUI-LICENSE.txt`, `CUI-THIRD_PARTY.md`) |
| cgltf | MIT | compiled into the DLL/tool | include notice — done (`licenses/cgltf.h.txt`, the header with its licence block) |
| stb_image_write | MIT or public domain | compiled in | none strictly required — **to add** to `licenses/` for completeness (also Lucide ISC and Unicode licence texts referenced by CUI's THIRD_PARTY.md) |
| Vazirmatn, Inter | SIL OFL 1.1 | fonts in `fonts/` | ship licence with fonts — done |
| Forma | **GPL-3.0(-or-later)** | separate executable, process boundary, optional artifact | if `forma.exe` is distributed: GPL-3.0 terms apply to it — provide corresponding source (the pinned commit; recorded in `SOURCE.txt`), licence text, no added restrictions. Whether a process boundary keeps Blueberry outside GPL scope for the owner's distribution model is for the owner/legal to decide; GPL was **not** used as a reason to reject |
| Jolteon | MIT | separate executable, optional | include notice |
| BoneDry | MIT (and Apache-2.0 per Cargo metadata) | separate executable, optional | include notice(s); Apache-2.0 NOTICE handling if that licence is chosen |
| Rust crate dependencies of the engines | various (not audited) | inside the optional executables | **not audited** — required before any engine is distributed (gate G-3D-11) |

## 6. Recommendation
**Option C — hybrid**: Blueberry-owned JSON scene spec → on-demand C99 `director_3d.dll` with procedural low-poly assets, content-keyed mesh cache and
one shared CPU rasteriser for viewport, 9:16 preview and storyboard, displayed through CUI images; GLB via cgltf for exchange; Forma, Jolteon and
BoneDry only as optional external CLIs behind the validated process boundary. Revisit: a GPU backend if owner hardware shows the CPU path is too slow;
Jolteon as an optional still renderer; BoneDry when animated characters become a requirement.
