# Third-party notices

Owner: A-CORE. Applies to Phase 02 **engineering builds** (unsigned, NOT A RELEASE). Blueberry's own distribution
license is an open owner decision (PH02-DEC-007). Every component is pinned by URL/commit and SHA-256 in
`cmake/BBDepsLock.cmake`; provenance is in `docs/development/phase02/SOURCE_TRANSFER_MAP.md`.

License texts are staged next to the executable in `licenses/` and packaged in the engineering ZIP. A component is
listed here when a Phase 02 build can link or embed it; the "Linked when" column says which configuration does.

| Component | Version | License | Linked when | License file in `licenses/` |
|---|---|---|---|---|
| Monocypher | 4.0.2 | BSD-2-Clause OR CC0-1.0 | always with `BB_FETCH_DEPS=ON` (core Ed25519 verification) | `LICENSE-Monocypher-BSD-2-Clause-or-CC0.txt` |
| SQLite (amalgamation) | 3.54.1 | Public domain | real storage (C-STORAGE) builds | `LICENSE-SQLite-public-domain.txt` |
| cJSON | 1.7.18 | MIT | storage/packages builds that use it | `LICENSE-cJSON-MIT.txt` |
| miniz | 3.0.2 | MIT | package manager (D-PACKAGES) builds | `LICENSE-miniz-MIT.txt` |
| CUI (yappologistic/CUI) | commit `0b8113f` + BB-CUI-001/002 | MIT | native UI (B-UI) builds | `LICENSE-CUI-MIT.txt` (staged by B) |
| Inter | 4.1 | SIL OFL 1.1 | native UI builds (embedded font) | `LICENSE-Inter-OFL-1.1.txt` (staged by B) |
| Vazirmatn | 33.003 | SIL OFL 1.1 | native UI builds (embedded font) | `LICENSE-Vazirmatn-OFL-1.1.txt` (staged by B) |
| Hugeicons (`@hugeicons/core-free-icons`, Stroke Rounded) | 4.4.0 (upstream `4fd1c2d`) | MIT | native UI builds that contain UI PR #14 (one committed icon font `Blueberry-Hugeicons-SR.ttf`, 198 glyphs; PH02-DEC-021) | `LICENSE-Hugeicons-MIT.txt`, `Hugeicons-4.4.0-icon-map.tsv`, `HUGEICONS.lock.txt` (staged by B) |
| Lucide icons (`lucide-static`) — superseded | 0.468.0 | ISC | accepted baseline only, until UI PR #14 is integrated (PH02-DEC-005, superseded by PH02-DEC-021); then removed | `LICENSE-Lucide-ISC.txt` (staged by B before the migration) |
| MinGW-w64 GCC runtime | GCC 16.2.0 (locked toolchain) | GPL-3.0 with GCC Runtime Library Exception | always (static) | — (exception permits distribution without notice) |
| Windows Universal C Runtime | system component | Microsoft (OS component) | always (system DLL) | — |

Notes
- Fonts are embedded under the SIL Open Font License 1.1; the reserved font names are not used for modified versions.
- Hugeicons (PH02-DEC-021): the free package's MIT license covers the icon artwork; only the Stroke Rounded style of
  the free package is used (Pro styles are a separate, unused product). Pins: tarball SHA-256 `c69dae55…c3d1`, license
  SHA-256 `1658d821…1cde`, font SHA-256 `f2593f18…ac20` (`assets/ui/icons/HUGEICONS.lock`, B). Distribution licence
  compatibility is part of PH02-DEC-007 (open).
- Lucide (PH02-DEC-005, **superseded** by PH02-DEC-021 for the product icon family; historical until PR #14 integrates): 0.468.0 was the visual baseline. The ISC license covers the icon artwork; brand icons that
  depict third-party logos (for example `instagram`, `youtube`) remain subject to their owners' trademark guidelines
  and are used only to identify those services.
- No model weights, engines (FFmpeg, ASR, renderer) or provider SDKs are part of Phase 02 builds.
