# Foundation defect report — `bbf_app_online.c` workspace-link body read after free

Reported by PH04-AB-M1 (remediation pass PH04-AB-M1-R01) for the **Foundation / Phase 03 integration owner
(A-CORE / PH03-INT)**. Date: 2026-12-10. **Not modified on `phase04/agent-bridge-m1`** — the file is shared Foundation
code outside M1 ownership; this is a hand-over record only.

## Location

| Line | Tree |
|---|---|
| `src/app/bbf_app_online.c:687-698` | `phase04/agent-bridge-m1` (every M1-R01 head, incl. the final executable SHA) |
| `src/app/bbf_app_online.c:718-729` | PR merge tree `1904c59` (= M1 `4c78929` into INT02 `ae1ebf1`): **same code**, so the combined head carries it |
| introduced | `22eb96f` (PH03-INT01, 2026-12-09, "composition online services ... sync engine") |

```c
ents = bbf_entity_list_json(ws, &sc, "workspace", 0, err);
d = bj_parse(ents, strlen(ents), 32, err);
bbf_free(ents);                                   /* <- backing text released */
...
const bj_val *dv = bj_get(it, "data");
size_t n = dv->rawlen + 200;
...
snprintf(body, n, "{\"tenant_id\":\"%s\",\"data\":%.*s,\"sha256\":\"%s\"}", o->tenant_id, (int)dv->rawlen, dv->raw, sha);
                                                  /* <- dv->raw points into the freed `ents` */
```

`bj_val.raw` is a span into the parser's input (`src/net/bbf_json.h:14`, "the value's bytes in the input"); only
`BJ_STR` values are decoded into doc-owned memory. `bb_online_link` therefore builds the
`PUT /workspaces/{id}/link` body from released memory.

## Effect

- Normally invisible: the freed block is not reused between `bbf_free` and `snprintf`, so the bytes are still the
  workspace JSON and every observed link has succeeded (all E2E link steps pass on Linux and Windows).
- Under a hardened allocator (Windows full page heap, ASan, MALLOC_PERTURB_ with no thread cache) it would be an access
  violation, or a link body whose `data` differs from what was listed. `sha256` is a decoded string owned by the parsed
  document and stays correct; whether the server rejects a data/sha mismatch on this route was **not verified** in
  this pass (owner to confirm).
- Not on the Agent / M1 path; not the cause of QA-M1-F01 (see M1_R01_REMEDIATION.md §R2).

## Reproduction status (exact)

- **Established by inspection**: `bj_val.raw` is a span into the parser input (`bbf_json.c` `bj_parse` keeps
  `p.p = buf`; no copy), `ents` is released by `bbf_free` before `snprintf` reads `dv->raw`. The identical mechanism
  was dynamically confirmed in M1's `bb_br_ledger_get` (ASan run 48523881301; Windows page heap + gdb frame
  `bj_int ← bb_br_ledger_get` in run 48527938254) and fixed there.
- **Not dynamically reproduced for this line**: the non-gating step "Foundation witness - E2E under ASan" in run
  48529053815 (exact `c1f6877`, job `linux-e2e`, artifact `m1r01-evidence-linux-e2e`, files `e2e-asan.log`,
  `e2e-asan-outcome.txt`) reached step 8 (`bb_online_link`) and finished `e2e_asan_rc=0`, steps=20 failures=0, no
  ASan report. Most likely reason: the stale read happens inside libc's `snprintf` (`%.*s` with an explicit length),
  which this ASan configuration does not check; the M1 case was found because `bj_int` is instrumented project code.
- Suggested dynamic reproduction for the owner: (a) Windows full page heap (IFEO `GlobalFlag 0x02000000`,
  `PageHeapFlags 0x3`) on `test_e2e_backend.exe` through step 8 — the CRT `snprintf` read of a decommitted page faults;
  or (b) replace the `%.*s` copy with a `memcpy` from `dv->raw` in a scratch build under ASan.

Static scan of the same pattern (parse → free the text → read a span) over `src/**`: only this site reads a raw span
after the free. `bbf_app_online.c:741` and `:903` free the text first but read only decoded strings / types (safe as
written, fragile). `src/app/bbf_app.c:826` frees only on its error path.

## Suggested correction (owner's decision)

Release `ents` after the body is built (after `snprintf(body, ...)` / before `bj_free(d)`), exactly as M1 did for
`bb_br_ledger_get`; optionally the same order at `:741` / `:903` for robustness. One-line move, no behaviour change.
Gate: must be resolved or explicitly accepted on the INT02 combined head (listed in HANDOFF.md remaining gates).
