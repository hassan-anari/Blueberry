# director_view@1 — admission-candidate amendment A1: `frame_info` (backend actually used)

Status: **PROPOSAL, not admitted.** PH05-DS-I02 (Director Studio + GPU consolidation). Owner decision required together
with the base candidate (ADMISSION.md, CONTRACT_DELTA §9) in the coordinated native-contract change. Nothing in
`include/bbf` or `contracts/v1` changes; the production capability table stays the admitted 1.5.0 set.

## Why a declaration change is needed
QA01 condition C2 requires every Studio frame to carry the backend that REALLY rendered it (`cpu`/`gpu`) and the refusal or
fallback status. `bbf_video_frame` (admitted 1.5.0) has no free field for it, and `render()` returns only a status, so the
truthful report cannot be expressed through the existing candidate surface without overloading another entry's meaning.

## Proposed declaration (additive, optional tail entry)
```c
typedef struct bbf_director_view_v1 {
    uint32_t abi, size;
    /* ... the 7 entries of the base candidate, unchanged ... */
    int  (*frame_info)(bbf_director_session *s, char **out_json);   /* A1: optional tail entry */
} bbf_director_view_v1;
#define BBF_DIRECTOR_VIEW_V1_MIN_SIZE  ((uint32_t)(8u + 7u * sizeof(void (*)(void))))   /* unchanged */
#define BBF_DIRECTOR_VIEW_V1_INFO_SIZE ((uint32_t)(8u + 8u * sizeof(void (*)(void))))   /* A1 present */
```
- `table_abi` stays 1, `table_min_size` stays the base value (x64: 64): an engine without A1 remains a valid
  `director_view@1` provider; a consumer uses `frame_info` only when `size >= BBF_DIRECTOR_VIEW_V1_INFO_SIZE` and the
  pointer is non-NULL (the Studio then shows no GPU choice and renders on the CPU).
- Semantics: JSON (released with `free_mem`) describing the LAST successful `render()` of the session, same thread rule
  as every session call:
  `{"backend":"cpu"|"gpu","requested":"cpu"|"gpu","status":<bbf status of the GPU path, 0 when used or not asked>,
  "reason":"<engineering text>","budget_ms":<per-command GPU budget, 0 when no GPU renderer>}`.
- The optional `view_json` key `"backend":"cpu"|"gpu"` (engine-side IR-03 hint, accepted in PR #85) is part of A1:
  unknown values -> `BBF_E_FORMAT`; any GPU refusal or failure renders the frame on the CPU and `frame_info` says so.

## Evidence
Engine `engines/director/src/engine/dir_view.c` (`v_frame_info`); Studio `src/ui/bb_director.c` (chips "Rendered on
GPU" / "GPU unavailable: rendered on CPU" / "GPU stalled"); `dir_host_gpu` G006/G007/G011/G016–G021, P002, K002 assert
the reported backend and status; `ds_studio_ui` U111–U113.

## Decision requested
Admit A1 together with the base candidate, or reject it (then the combined engine is rebuilt without the tail entry under
a new version and the Studio keeps the GPU choice hidden).
