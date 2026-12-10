# director_view@1 — admission proposal A1: interop minor `frame_info` (ABI-06 conformant)

Status: **PROPOSAL, not admitted** (PH05-DS-I03, supersedes the PH05-DS-I02 draft of this file). Owner decision required
together with the base candidate (ADMISSION.md, CONTRACT_DELTA §9) in the coordinated native-contract change. Nothing
in `include/bbf`, `contracts/v1` or the production `APPROVED` table changes with this document. No exemption is requested.

Answers QA02-F1 (A1 must follow the 1.5.0 interop-minor convention, ABI-06 / CONTRACT_DELTA §12.14) and QA02-F2 (behaviour
before the first successful render).

## 1. Why
QA01 C2: every Studio frame carries the backend that really rendered it and the refusal / fallback status.
`bbf_video_frame` (admitted 1.5.0) has no field for it, and `render()` returns only a status.

## 2. Declaration (the established interop-minor shape, as media@1 64 / 72 + `reader_cancel`)
```c
typedef struct bbf_director_view_v1 {
    uint32_t abi, size;
    /* the 7 entries of the base candidate, unchanged */
    int (*frame_info)(bbf_director_session *s, char **out_json);   /* interop minor 1 */
} bbf_director_view_v1;
#define BBF_DIRECTOR_VIEW_V1_MIN_SIZE  ((uint32_t)(8u + 7u * sizeof(void (*)(void))))   /* base: x64 64 */
#define BBF_DIRECTOR_VIEW_V1_INFO_SIZE ((uint32_t)(8u + 8u * sizeof(void (*)(void))))   /* minor 1: x64 72 */
#define BBF_DIRECTOR_VIEW_V1_FEATURE_FRAME_INFO "frame_info"
```

| Item | Base provider | A1 provider |
|---|---|---|
| table `size` | 64 | 72 |
| signed manifest `table_min_size` | 64 | **72** |
| signed manifest `features` | `[]` | **`["frame_info"]`** |
| `table_abi` | 1 | 1 |

Package-gate row (engineering candidate table, `src/packages/pkg_engine.c`, proposal only):
```c
{ "director_view@1", 1, 7, { "frame_info" }, { NULL }, 0, 8, "frame_info" },
```
With this row the existing generic rules apply unchanged, with no director-specific code:
- install/import (`pkg_engine.c` §4 check): `features` contains `frame_info` **iff** `table_min_size` is 72;
- table verification (ABI-06, §12.14): a table whose `size` reaches the minor member (≥ 72) while the signed manifest
  declares 64 is refused `BBF_E_INCOMPATIBLE`;
- a 64-byte table with a 64 / no-feature manifest stays a valid base provider.

Consumer rule (Studio, already implemented): call `frame_info` only when `size >= BBF_DIRECTOR_VIEW_V1_INFO_SIZE` and the
pointer is non-NULL; otherwise show no GPU choice and render on the CPU.

## 3. Semantics
`frame_info(s, &json)` describes the **last successful `render()`** of the session. Same thread rule as every session
call; the string is released with `free_mem`.
```json
{"backend":"cpu"|"gpu","requested":"cpu"|"gpu","status":0,"reason":"","budget_ms":0}
```
- `backend`: the renderer that produced that frame; `requested`: the `view_json` `"backend"` hint (default `cpu`);
- `status`: bbf status of the GPU path for that frame (0 when used or not asked; e.g. −24 precheck refused, −21 stall,
  −5 pin mismatch); `reason`: engineering text; `budget_ms`: per-command GPU budget, 0 without a GPU renderer.
- **Before the first successful `render()` of the session** (QA02-F2): returns `BBF_E_STATE` and leaves `*out_json`
  NULL. A failed `render()` does not change what `frame_info` reports.
- `view_json` key `"backend"`: `"cpu"` | `"gpu"`; other values `BBF_E_FORMAT`. Any GPU refusal or failure renders the
  frame on the CPU and `frame_info` says so.

## 4. Effect on the accepted 0.8.1 package (no silent replacement)
bb.director **0.8.1** (archive `0554be4d…2d28`) publishes a 72-byte table with `table_min_size` 64 and no feature, and its
`frame_info` returns `{"backend":"cpu","requested":"cpu","status":0,…}` before the first render. Both are conformant with
today's engineering candidate row (`nfn_minor` 0) and **non-conformant with A1 as proposed**. Therefore:
- 0.8.1 stays the accepted engineering package under the current candidate row; it is not rebuilt, re-signed or
  re-declared.
- If A1 is admitted, a **new immutable identity** (proposed bb.director **0.8.2**) is produced once by one designated run
  from the same sources plus exactly: manifest `features ["frame_info"]` + `table_min_size` 72 (descriptor, query, signed
  manifest), and `frame_info` → `BBF_E_STATE` before the first successful render. The GPU runtime 0.7.0 (`12d4c0a4…e10b`)
  is reused unchanged; F4 is unaffected (no runtime / teardown change).
- The candidate row change and 0.8.2 land together; until then neither is made.

## 5. Evidence for the semantics
Engine `engines/director/src/engine/dir_view.c` (`v_frame_info`); Studio `src/ui/bb_director.c` (reads it only after a
successful render in the same job); `dir_host_gpu` G006/G007/G011/G016–G021, P002, K002; `ds_studio_ui` U111–U113.

## 6. Decision requested
1. Admit `director_view@1` with interop minor A1 as above (row, feature, 72) — or reject A1 (then the Studio keeps the GPU
   choice hidden for engines without it).
2. If admitted: authorise the one designated producer run of bb.director 0.8.2.
