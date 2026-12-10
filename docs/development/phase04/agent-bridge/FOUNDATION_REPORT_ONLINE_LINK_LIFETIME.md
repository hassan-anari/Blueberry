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
- Under a hardened allocator (Windows full page heap, ASan, MALLOC_PERTURB_ with no thread cache) it is an access
  violation, or a link body whose `data` differs from what was listed. `sha256` is a decoded string owned by the parsed
  document and stays correct; whether the server rejects a data/sha mismatch on this route was **not verified** in
  this pass (owner to confirm).
- Not on the Agent / M1 path; not the cause of QA-M1-F01 (see M1_R01_REMEDIATION.md §R2).

## Reproduction

1. Same-class detection already ran for the M1 ledger (`bb_br_ledger_get`, fixed in M1): ASan
   `heap-use-after-free ... bj_int` in run 48523881301 (Linux lifetime job), full page heap
   `0xC0000005` 20/20 on Windows in the same run.
2. For this line: workflow `phase04-m1-r01`, job `linux-e2e`, step "Foundation witness - E2E under ASan
   (NON-GATING)" builds `test_e2e_backend` with `-fsanitize=address` against the real backend and runs it with
   `ASAN_OPTIONS=detect_leaks=0:halt_on_error=1`. Its output (`e2e-asan.log`, `e2e-asan-outcome.txt` in the
   `m1r01-evidence-linux-e2e` artifact of the final run) is the evidence; the run id is in M1_EVIDENCE.md.
3. Locally: any ASan build of `test_e2e_backend` reaching the "link workspace" step.

Static scan of the same pattern (parse → free the text → read a span) over `src/**`: only this site reads a raw span
after the free. `bbf_app_online.c:741` and `:903` free the text first but read only decoded strings / types (safe as
written, fragile). `src/app/bbf_app.c:826` frees only on its error path.

## Suggested correction (owner's decision)

Release `ents` after the body is built (after `snprintf(body, ...)` / before `bj_free(d)`), exactly as M1 did for
`bb_br_ledger_get`; optionally the same order at `:741` / `:903` for robustness. One-line move, no behaviour change.
Gate: must be resolved or explicitly accepted on the INT02 combined head (listed in HANDOFF.md remaining gates).
