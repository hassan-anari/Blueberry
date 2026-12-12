# bb.director 0.8.2 — exact producer inputs (PREPARED; ISSUANCE RUN NOT EXECUTED)

Task: BB-PRODUCT-ADMISSION02 C; producer base updated by BB-PRODUCT-ADMISSION03 (QA04-F1, #115 comment 7614748782).
The designated 0.8.2 issuance run is **not** executed. The owner decision on Issue #79 (comment 7616874958, item 2)
authorizes one designated bb.director 0.8.2 engineering issuance **after** the final coordinated candidate and its
independent contract pins are reconciled, from the accepted Director I04 source `dc6ec514` with the verified producer
patch. Nothing here runs it.

## 1. Immutable identities preserved (never re-emitted, never altered)

| Identity | Bytes | Status |
|---|---|---|
| bb.director 0.8.1 | zip `0554be4d5e70803d5c246f1a5ecf12be47fd984870c9161649a89c7772ce2d28`, manifest `e96dc1e2c55f0b652fc0cfdde276fe76627ce446958611aa84b1d5fc638367ba`, sig `7b4a9df5718ae1ccea7480a5fed9a96adf7b8ed319663df72493338343e79a73`; run 48646656304, source `1aedea2cfe1d64d7645d33738071a9f616408be0` | engineering identity; non-conformant under admitted A1 (72-byte table, manifest 64, no feature) — refused by the 1.6.0 table check (DV-05); kept as is |
| bb.director.gpu.r3d 0.7.0 | zip `12d4c0a49ff901261af81dd147184a7d7acba899aedb1c57682bf24b51a6e10b`, manifest `f6de234c45c902b5e53f589a6cb65fdbafe2d39c38b3c6069f10503671af82db`, sig `7902e4b8e04aca0c6c73015a00bc1192b1613cbae9712e007204e0fe225b44f8`; F4 run 48598081727 | reused bytes; F4 is NOT re-run |
| asset packs 1.0.1 | `PACK_CANONICAL_SUMS` of `phase05-director-studio.yml` (source `0f17e0b3…`) | reused, checked byte-for-byte |
| 0.6.0 / 0.7.x / 0.8.0 | as recorded in the workflow identity history | unchanged |

## 2. Source of the run

- Base: the accepted Director I04 executable `dc6ec514c2644dd23ec7da515b21e207e7875a2f` (PH05-DS-I04, PR #86; records
  `3ed1fea58643b206ee16a29f813ad47cc16649ea`, docs only; accepted by PH05-DS-QA04, #111 `9d13c8b0`), integrated with
  the native 1.6.0 admission head so that the product's `APPROVED` row, not `ENG_CANDIDATES`, admits the package. The
  prepared atomic Director candidate (PH05-DS-INT01, branch `phase05/director-admission-candidate`, executable
  `6d4f42ad9e53bca06e5b36d3470c28591c9fa7b3`) is that integration with this PR's earlier head; it is re-merged with the
  final head of this PR before the run (§6). The previous base `fd131600` (DS-I03) is superseded and not used.
- Plus exactly the engine delta `director_0_8_2_engine.patch` (this directory; SHA-256
  `8f23caf45219be50eee6a22e443907e255c88856adba4e711c79e17dcb46d5db`, **unchanged**), applying cleanly to `dc6ec514`.
  The three engine files are byte-identical at `fd131600` and `dc6ec514`, so the verified patch is preserved verbatim:

| File | `dc6ec514` SHA-256 (= `fd131600`) | After the patch (= `6d4f42ad`) | Change |
|---|---|---|---|
| `engines/director/src/engine/dir_view.h` | `d5cfeb7883a690750b68f5b57f1f93b2b3055393e076d07681be779fff1c489f` | `32801a3cd8a5eb9fce17758b1b2f5277074c5e36e01a4b9d1059da90cb63fd08` | `DIR_VIEW_INFO_SIZE_STR` "72" (x64) / "40" (32-bit) |
| `engines/director/src/engine/dir_engine.c` | `a2d1d399cfa1b046681726041ab396f022ed24cd6d76c530045baf174b594ecb` | `67a5bd21502c1b90c0db4c2b87d373cbaf42fee03c581058aef3a330acea8f32` | signed manifest + descriptor: `director_view@1` `table_min_size` INFO size, `features ["frame_info"]` |
| `engines/director/src/engine/dir_view.c` | `bb8c944ad94e6a9559ae7feb507d686c2c3f3c55f659f837ca15225587410257` | `fb5c46e149fcbd9a09b83a0035acd4e574e66e7424b0fa61e9425d8d135f1cea` | session `rendered` flag set on a successful `render()`; `frame_info` → `BBF_E_STATE` (`*out_json` NULL) before it |

Verification (ADMISSION03): the three files were read from `dc6ec514` (git blobs), hashed (column 2), the patch was
checked and applied with `git apply` (clean, no fuzz), and the results hashed (column 3); they equal the files of the
prepared Director candidate `6d4f42ad`.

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

ADMISSION02 (historical, base `fd131600`, whose three engine files equal `dc6ec514`'s): the patch was applied to a `fd131600` checkout and built on Linux (zig cc, `-DDIR_ADVERTISE_VIEW=ON`, local version
`0.8.2-local.0`, nothing packaged or signed): `dir_describe` emits
`{"id":"director_view@1","table_abi":1,"table_min_size":72,"features":["frame_info"],"operations":[]}`; `dir_tests` 206
pass / 2 fail, identical to the unpatched build of the same configuration (`abi.desc` expects the 0.6.0 id;
`gpu_rt.product_build_does_not_expose_director_view` expects a non-advertising build — both configuration-expected).

## 6. Ordering with this PR (QA04-F2; owner decision item 6)

`cap_find` searches `APPROVED` before `ENG_CANDIDATES`; with this PR's `APPROVED` row present an unswitched 0.8.1
Director is refused. Therefore the 0.8.2 switch (`ENG_CANDIDATES` / `BBF_ENG_DIRECTOR_VIEW` deleted, `DIR_VERSION`
0.8.2, 0.8.1 to the immutable verified history, the isolation job checking admission by the `APPROVED` row) lands in the
same change as, or after, this PR's merge — never #86 at 0.8.1 after it. No intermediate incompatible Director
configuration is promoted. The prepared candidate `6d4f42ad` follows exactly this rule.
