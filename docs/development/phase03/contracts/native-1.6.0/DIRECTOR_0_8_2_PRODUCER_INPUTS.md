# bb.director 0.8.2 — exact producer inputs (PREPARED; ISSUANCE RUN NOT EXECUTED)

Task: BB-PRODUCT-ADMISSION02 C. The designated 0.8.2 issuance run is **not** executed. It may run only after (1) the
Director delta acceptance of PR #86 (QA02 #111 F3/F4 remediation at `fd131600`) and (2) explicit admission authorization
of native 1.6.0 (director_view@1 + A1) are both recorded on Issue #79.

## 1. Immutable identities preserved (never re-emitted, never altered)

| Identity | Bytes | Status |
|---|---|---|
| bb.director 0.8.1 | zip `0554be4d5e70803d5c246f1a5ecf12be47fd984870c9161649a89c7772ce2d28`, manifest `e96dc1e2c55f0b652fc0cfdde276fe76627ce446958611aa84b1d5fc638367ba`, sig `7b4a9df5718ae1ccea7480a5fed9a96adf7b8ed319663df72493338343e79a73`; run 48646656304, source `1aedea2cfe1d64d7645d33738071a9f616408be0` | engineering identity; non-conformant under admitted A1 (72-byte table, manifest 64, no feature) — refused by the 1.6.0 table check (DV-05); kept as is |
| bb.director.gpu.r3d 0.7.0 | zip `12d4c0a49ff901261af81dd147184a7d7acba899aedb1c57682bf24b51a6e10b`, manifest `f6de234c45c902b5e53f589a6cb65fdbafe2d39c38b3c6069f10503671af82db`, sig `7902e4b8e04aca0c6c73015a00bc1192b1613cbae9712e007204e0fe225b44f8`; F4 run 48598081727 | reused bytes; F4 is NOT re-run |
| asset packs 1.0.1 | `PACK_CANONICAL_SUMS` of `phase05-director-studio.yml` (source `0f17e0b3…`) | reused, checked byte-for-byte |
| 0.6.0 / 0.7.x / 0.8.0 | as recorded in the workflow identity history | unchanged |

## 2. Source of the run

- Base: PR #86 executable source `fd1316002899f9d5e387cbbfa963e08c02d54d14` (DS-I03) as accepted by the Director delta
  acceptance, rebased onto the native 1.6.0 admission head (so the product's `APPROVED` row, not `ENG_CANDIDATES`, admits
  the package).
- Plus exactly the engine delta `director_0_8_2_engine.patch` (this directory; SHA-256
  `8f23caf45219be50eee6a22e443907e255c88856adba4e711c79e17dcb46d5db`), applying cleanly to `fd131600`:

| File | `fd131600` SHA-256 | Change |
|---|---|---|
| `engines/director/src/engine/dir_view.h` | `d5cfeb7883a690750b68f5b57f1f93b2b3055393e076d07681be779fff1c489f` | `DIR_VIEW_INFO_SIZE_STR` "72" (x64) / "40" (32-bit) |
| `engines/director/src/engine/dir_engine.c` | `a2d1d399cfa1b046681726041ab396f022ed24cd6d76c530045baf174b594ecb` | signed manifest + descriptor: `director_view@1` `table_min_size` INFO size, `features ["frame_info"]` |
| `engines/director/src/engine/dir_view.c` | `bb8c944ad94e6a9559ae7feb507d686c2c3f3c55f659f837ca15225587410257` | session `rendered` flag set on a successful `render()`; `frame_info` → `BBF_E_STATE` (`*out_json` NULL) before it |

No other source change: table layout (already 72 bytes with `frame_info`), GPU route, Studio code and tests are as accepted.
The Studio (`src/ui/bb_director.c` on PR #86) calls `frame_info` only after a successful render and only when the table
size covers it; under 1.6.0 the host table check additionally guarantees the signed feature is present.

## 3. Workflow inputs (`.github/workflows/phase05-director-studio.yml` on PR #86)

- `DIR_VERSION: "0.8.2"`, `TEST_VERSION: "0.8.2-test.1"` (test-hook identity, no digest pin, NOT FOR USE).
- `RT_VERSION "0.7.0"`, `RT_RUN_ID "48598081727"`, `RT_MANIFEST_SHA256` and `RT_SUMS` unchanged; `PACK_*` unchanged.
- The 0.8.1 `CANON_*` block moves to the identity history unchanged and keeps being verified byte-for-byte (immutability);
  the designated 0.8.2 run is recorded once as the new `CANON_RUN_ID` / `CANON_SOURCE` / `CANON_SUMS` after it runs. Every
  later run downloads and verifies those bytes; no second production.
- Signing: engineering test-trust keys only, as for 0.8.1. No production signing, no trust-root change, no activation.

## 4. Acceptance after the run (B.2 of BB-PRODUCT-ADMISSION01)

ABI-06b (`test_pkg_native` DV-01..06 on the admission head: 0.8.2 shape accepted, 0.8.1 shape refused), `ds_lifecycle`,
`ds_studio_ui` incl. QA02-F3/F4 cases and `frame_info` before render = `BBF_E_STATE`, `dir_host_gpu` with the reused 0.7.0
runtime, the engine's `dir_tests`. Evidence and the package are separate artifacts (AGENTS.md).

## 5. Pre-run verification done here (local, not issuance)

The patch was applied to a `fd131600` checkout and built on Linux (zig cc, `-DDIR_ADVERTISE_VIEW=ON`, local version
`0.8.2-local.0`, nothing packaged or signed): `dir_describe` emits
`{"id":"director_view@1","table_abi":1,"table_min_size":72,"features":["frame_info"],"operations":[]}`; `dir_tests` 206
pass / 2 fail, identical to the unpatched build of the same configuration (`abi.desc` expects the 0.6.0 id;
`gpu_rt.product_build_does_not_expose_director_view` expects a non-advertising build — both configuration-expected).
