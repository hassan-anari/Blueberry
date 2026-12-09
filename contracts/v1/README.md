# contracts/v1

This directory holds the Blueberry executable contract v1 (Phase 02.5). Start with [SPEC.md](SPEC.md). It is normative wherever the schemas cannot express a rule.

```
openapi/   blueberry-api.v1.yaml          REST /api/v1 + SSE (OpenAPI 3.1)
schemas/   common, domain, sync, auth, events, agent (.v1.json, JSON Schema 2020-12 WRITER schemas; reader profile generated)
schemas/native/  media, transcript, subtitle, render, director, engine, operations (per-operation engine contracts)
policy/    errors, limits (incl. retention), compat, roles, merge, state-machines (.v1.json)
native/    bbf_api_client_v1.h, bbf_interop_v1.h   proposed additive C99 declarations (not in include/)
examples/  valid/, invalid/, index.json
fixtures/  sync/, isolation/, state/, sse/ (frames + recovery.json), compat/, native/ (incl. op-* per operation)
```

Run the validator locally from the repository root:

```
python3 -m venv .venv && .venv/bin/pip install --no-deps --require-hashes --only-binary=:all: -r tools/contracts/requirements.txt
cc -std=c99 -pedantic -Wall -Wextra -Werror -Iinclude tools/contracts/native_abi_test.c -o native_abi_test && ./native_abi_test > abi.json
.venv/bin/python tools/contracts/validate.py --native-abi abi.json --report report.json
```

CI runs `.github/workflows/contracts-v1.yml` on every pull request (no path filter) and on main/integration/phase/contract branches. It compiles and executes the ABI fixture on Linux x64 with gcc and only cross-compiles it for Windows x64 with mingw-w64 (nothing runs on Windows). Every check is synthetic: there are no network calls, no provider calls and no secrets.

Readers validate inbound payloads with the generated reader profile (`Contract().reader()`), never with the writer schemas (SPEC §1). Changes inside v1 must be additive; a member added after 1.0.0 carries `x-since`. Bump the schema's `x-contract.version` and add both a valid example and an invalid example. A breaking change needs `/api/v2` together with owner approval. Accepted Phase 02 headers in `include/bbf` change only through a change request (CR). The headers in this directory describe proposals.
