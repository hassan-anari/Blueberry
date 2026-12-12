# BB-CORE-RA01 — ABI extension proposal (NOT implemented; owner admission required)

RA-1 and RA-2 are delivered **without** any change to Native 1.7.0 contracts or the public ABI: `include/bbf/*`,
`contracts/v1/*`, `bbf_status` values, `bbf_jobs.h` v1.2.0, `bbf_host.h` and the module ABI are byte-identical to
baseline `c0de6494`. The admission interface is internal (`src/core/bbf_admission.h`). Two extensions would make the
mechanism expressible through the public contract; both are **proposals only**, listed so nothing is changed silently.

## P-1 `BBF_E_INSUFFICIENT_RESOURCES` (status −25, append-only)

* Today a memory refusal is `BBF_E_BUSY` (domain `admission`, stage key `adm.refused.memory`) and an unreadable OS
  figure is `BBF_E_UNAVAILABLE` (`adm.refused.unknown`). The Job Center distinguishes them by the stage key; a consumer
  reading only the status cannot tell "a resource is in use" from "not enough memory".
* Proposal: append `BBF_E_INSUFFICIENT_RESOURCES = -25` to `bbf_status` (frozen, append-only), `BBF_STATUS_MIN_VALUE`
  −25, `bbf_status_name`, `status.insufficient_resources` EN/FA copy, contract tests.
* Impact: contract minor bump (1.7.x → 1.8.0), every consumer that switches on status must treat the new value.

## P-2 Admission service for modules (`bbf_host_api.services`)

* Today only in-tree product code can reserve; a module cannot declare a heavy step it starts on its own thread.
* Proposal: a size-gated services member `admit(module_ctx, mem_mib, flags, &token)` / `admit_release(token)` mapped
  onto the same tickets, bound to the call-scoped authority of the current generation.
* Impact: native contract change (services table size, handle registry kind), trust/test matrix for modules.

Neither is needed by RA-3 … RA-5: Semantic admission is performed by the product call site (Subtitle Studio / Media)
through the internal interface before the component is asked to load.
