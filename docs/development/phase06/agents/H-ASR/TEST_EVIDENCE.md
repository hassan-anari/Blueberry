# H-ASR — test evidence (PH06-H01)

**Authoritative evidence: Windows x64 CI run
[48327097364](https://github.com/hassan-anari/Blueberry/actions/runs/48327097364), workflow `phase06-asr`, source
`5e617c89fdbe01d1513b459e30baa05d6e87235a`, attempt 1, all steps green.** Later commits on the branch change
documentation only (no path under `engines/asr/` or the workflow), so the evidence applies to the reviewed head.

| Artifact (Actions, 30 days, private) | Content | Digest |
|---|---|---|
| `phase06-asr-win64-evidence` (id 16298921246) | every log/report quoted below, selftest outputs, scored runs, per-utterance results, manifests + signatures | sha256:0ea86138d8437162ca59de3377f33e6eba198ade8b24b216fe4c610db97aa230 |
| `phase06-asr-win64-test-artifact` (id 16298196859) | **verified Windows test artifact**: test-signed `module.asr` 1.0.0 package (zip + manifest + sig), `bb_asr.dll`, `bbasr_harness.exe`, `asr_pkg_probe.exe`, SIZES, SHA256SUMS, test-trust, models.lock; **no model weights** (workflow fails if any `.tzf`/`.onnx` is present) | sha256:398fda94d73e058b2e3408068f92d44cfd004af9917e6272195b6bbb0fb4021c |

Test artifact file hashes (from `test_artifact_sha256.txt`):

| File | Bytes | SHA-256 |
|---|---:|---|
| bb_asr.dll | 1 810 432 | `a7b19d482d7a942f59b596c3b6cba42cb9623ead82dd16088dfdbdb2da06e58c` |
| module.asr/module.asr-1.0.0.zip | 817 808 | `0849cb04da3efdd52a45290183c40f700ea5a80569617e3f431e126467a8b550` |
| module.asr/module.asr-1.0.0.manifest.json | 1 618 | `d16e1522665c386fb0f5d62d6815c550296ad4add28bff1717af8396817af287` |
| module.asr/module.asr-1.0.0.manifest.json.sig | 189 | `b6d64847badfc7ffba26db28f9a07affbaddb0cd65690f58d1d428bd8e1c6ca1` |
| bbasr_harness.exe | 83 390 | `5e4e93e1ee29210c27d8e615cc077790b1f31aa45409a38f84305d4c5a3aa5be` |
| asr_pkg_probe.exe | 2 185 216 | `1fb0e2434308a7f3e0b573b2d44345d9e94e44c9e69d79bb7bae99a3e862aba4` |

## 1. Environment

* Runner `windows-2025`: Windows Server 2025 Datacenter 10.0.26100, AMD EPYC 7763, 2 cores / 4 logical, 16 GB. (PR #7 measured on AMD EPYC 9V74, 2 cores / 4 logical — see §6 on speed comparability.)
* rustc / cargo 1.100.1 (same toolchain as PR #7), target x86_64-pc-windows-msvc, `+crt-static`, `--locked`;
  MinGW-w64 UCRT GCC 16.2.0 from `tools/ci/msys2-ucrt64.lock` (C host, probe, Core libraries); cmake 4.5.1.
* tinyasr fetched at `70dc7786290e6481693242ab9f296b6e446576e1` (commit verified). Model files fetched from the pinned
  upstream revisions and verified against `models.lock.json` (sizes + SHA-256).
* Fixtures (rights-cleared, PR #7 `prepare.py` unmodified, pinned + checksum-verified): FLEURS fa_ir test (CC BY 4.0)
  → `fleurs_core` 120 clips / 32 min, `fleurs_long` 8 files / 11.3 min; Common Voice fa test (CC0) → `cv_test400`
  400 clips. Selftest clip: first `fleurs_core` recording (15.78 s).

## 2. Build checks

* `cargo test --release --locked`: 6/6 unit tests (incl. `abi::x64_sizes_match_contract`).
* `bb_asr.dll` imports only `KERNEL32`, `ntdll`, `bcryptprimitives`, `api-ms-win-core-synch-l1-2-0` (no MinGW, MSYS,
  VC runtime DLL); exactly one export `bbf_module_entry`. Harness imports system UCRT API sets only.
* Harness: C11, `-Wall -Wextra`: 1 warning (GCC `-Wformat-truncation` on a 1200-byte output path buffer; harness only,
  paths in CI are short).

## 3. H1–H4: selftest 44/44 + contract validation 13/13

`bbasr_harness selftest --long-min 30 --cycles 5` → **44 PASS, 0 FAIL** (42 original cases + P13/P14 added this
phase for the Media total_frames-hint obligation). Then `tests/check_outputs.py` → **13 PASS, 0 FAIL** over all 31
saved engine results.

| Area | Cases | Key Windows measurements |
|---|---|---|
| Module ABI, descriptor, create/query, describe, free_mem | A01–A05 | descriptor 96 B = C sizeof; table 40 B = `BBF_ASR_V1_MIN_SIZE`; second create `BBF_E_STATE` |
| Request/result handling | A06–A10, V01–V03 | invalid → `BBF_E_ARG` + error result; malformed → `BBF_E_FORMAT`, no result; 31/31 results schema-valid (validator checked against accepted valid/invalid fixtures) |
| Model discovery / corrupt or incomplete models | A11–A19, T08 | not installed `BBF_E_UNAVAILABLE`; other engine / pack ABI 2 / descriptor language `BBF_E_INCOMPATIBLE`; flipped byte + truncated `BBF_E_VERIFY`; missing VAD `BBF_E_UNAVAILABLE`; hash-consistent garbage `BBF_E_FORMAT` (no crash); unknown language `BBF_E_UNSUPPORTED`; all before any PCM read |
| Bounded PCM, partial reads, EOS, errors | A20, A21, P01–P03, P05–P07, P09–P11, P13, P14, T03, T05 | ≤ 480 000 frames per pull; 1..max random and 160-frame reads give identical text **and** timing; IO error propagated, no later reads; silence → no words; 0-frame stream → empty transcript; total_frames hint ±2 s → identical output |
| Timing | P04, T04, T07 | start_us 5 s shifts every word by exactly +5 000 000 µs; 30-min stream: all times in range, monotonic, 1358/1498 (0.907) words of each 16.78 s repetition re-found at their period offset ±120 ms |
| Transcript / Persian text | T01, T02 | ids unique, words ⊂ segments, monotonic, word order; NFC, no control/bidi chars, no Arabic yeh/kaf, one digit script per token; ZWNJ in 17/19 transcripts |
| Cancellation | P07, P08, H01, H02 | read-cancel → `BBF_CANCELLED` no result; between pulls 23 ms; **in-inference cancel latency 35.9 ms**, decode-worker drain 136 ms; **cancel_all latency 16.5 ms** (limit 250 ms) |
| Long-form memory | P12 | 30 min in 30.1 s (RTF 0.0167); working set 60.0 → 65.4 MB, **peak WS 119.1 MB, peak private 125.3 MB** — independent of length |
| Lifecycle | L01–L07, T06 | cold 749 ms / warm 519 ms for 15.78 s; model switching v1.5 → en-fa → v1.6 → v1.5 (one resident model, identity follows request, v1.5 output reproduced exactly); 10 repeats: private Δ −2.5 MB; concurrent calls serialised; held result blocks destroy; unload → image unmapped; 5 cold load/transcribe/unload cycles: threads 1 → 1, handles 64 → 64, private 11.2 → 11.9 → 11.1 MB |

Model load on Windows: SHA-256 verify 27–32 ms, tinyasr load 198–356 ms per pack.

## 4. H5: real package manager (unmodified `src/packages`, test-trust build, storage-bound registry)

`asr_pkg_probe` (links `bb_packages_testtrust`, injected via `CMAKE_PROJECT_INCLUDE`; root CMake untouched):

| Check | Result |
|---|---|
| K01 open + bind storage | PASS (`windows-x64`) |
| K02 engine package before its signer is trusted | `BBF_E_UNTRUSTED` (production trust store empty, fail-closed) |
| K03 test keys added (test-trust build only) | 2 |
| K04–K05 import `module.asr` 1.0.0 (class native), native entry | active; `…\store\module.asr\1.0.0\payload\bb_asr.dll` |
| K06–K08 import the three model packages (class model) | active at 1.5.0 / 2026.12.5 / 1.6.0 |
| K09 `bbf_pkg_verify` of all four | all verified |
| K10 re-import same version | `BBF_OK` (idempotent) |
| K11 registry lists engine + 3 models | PASS |
| K12 tampered model archive (engine installed first) | `BBF_E_VERIFY`, nothing activated |
| engine loaded from the PM store, each model | rc 0 for v1.5 / en-fa / v1.6 |
| K13 remove v1.6 through the package manager | `BBF_OK` |
| K14 engine on removed pack | `BBF_E_UNAVAILABLE` ("not installed") |

Dependency enforcement observed: a model package cannot be installed without `module.asr ≥ 1.0.0`
(`BBF_E_DEPENDENCY`, run 48316027344). Package sizes (`SIZES.json`): module 817 808 B archive / 1 847 689 B installed;
v1.5 32 005 037 / 36 824 784; en-fa 32 026 058 / 32 049 814; v1.6 31 988 140 / 36 824 736.

Offline: with an outbound Windows Firewall block on the host process, v1.5 transcription rc 0 (775 ms for 15.78 s).

## 5. H6: accuracy vs frozen PR #7 evidence (same packs, 4 threads, beam 4, same fixtures, same scorer)

Gate: 0 failed files, same file count, |ΔWER| ≤ 0.01 → **PASS on all 9 rows**.

| Set | Model | Files | WER | PR #7 WER | ΔWER | CER | PR #7 CER | WER raw | number recall |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| fleurs_core | Shenava v1.5 (default) | 120 | 0.0725 | 0.0725 | 0.0000 | 0.0258 | 0.0258 | 0.1521 | 0.883 |
| fleurs_core | tinyasr en-fa (fallback) | 120 | 0.0799 | 0.0799 | 0.0000 | 0.0263 | 0.0263 | 0.1587 | 0.883 |
| fleurs_core | Shenava v1.6 (optional) | 120 | 0.0702 | 0.0702 | 0.0000 | 0.0286 | 0.0286 | 0.1594 | 0.870 |
| cv_test400 | Shenava v1.5 | 400 | 0.2086 | 0.2086 | 0.0000 | 0.0335 | 0.0335 | 0.2761 | 0.909 |
| cv_test400 | tinyasr en-fa | 400 | 0.2125 | 0.2125 | 0.0000 | 0.0340 | 0.0340 | 0.2888 | 0.886 |
| cv_test400 | Shenava v1.6 | 400 | 0.2104 | 0.2104 | 0.0000 | 0.0322 | 0.0322 | 0.2740 | 0.932 |
| fleurs_long | Shenava v1.5 | 8 | 0.0937 | 0.0954 | −0.0018 | 0.0472 | 0.0472 | 0.1592 | 0.871 |
| fleurs_long | tinyasr en-fa | 8 | 0.0972 | 0.0972 | 0.0000 | 0.0460 | 0.0460 | 0.1639 | 0.871 |
| fleurs_long | Shenava v1.6 | 8 | 0.0849 | 0.0841 | +0.0009 | 0.0467 | 0.0467 | 0.1639 | 0.871 |

**Per-utterance recognised text is identical to the frozen PR #7 runs** (`bench/compare_pr7_text.py` against
`docs/phase01r/agent-a/results/runs/*__t4b4.jsonl.gz` @ `03a0212`, `pr7_text_identity.txt`): 400/400 cv_test400 and
120/120 fleurs_core for each of the three models; fleurs_long 6/8 per model — the two differing files are the long
ones the module decodes in bounded 120 s windows cut at VAD pauses (PR #7 decoded each file whole).
Latin-word recall stays low (0.0–0.3 on 3–10 reference words) as in PR #7 — an engine/model limit.

## 6. H6: speed and memory

| Set | Model | Module RTF | Direct tinyasr RTF, same runner | Module / direct | PR #7 RTF | First result s | Peak WS MB (PR #7) | Peak private MB |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| fleurs_core | v1.5 | 0.0302 | 0.0293 | 1.033 | 0.0184 | 0.74 | 116 (110) | 122 |
| fleurs_core | en-fa | 0.0307 | — | — | 0.0186 | 0.91 | 116 (110) | 134 |
| fleurs_core | v1.6 | 0.0292 | 0.0290 | 1.009 | 0.0182 | 0.72 | 115 (110) | 120 |
| cv_test400 | v1.5 | 0.0350 | — | — | 0.0213 | 0.43 | 97 (95) | 103 |
| cv_test400 | en-fa | 0.0393 | — | — | 0.0215 | 0.65 | 103 (104) | 133 |
| cv_test400 | v1.6 | 0.0349 | — | — | 0.0219 | 0.42 | 102 (94) | 106 |
| fleurs_long | v1.5 | 0.0218 | 0.0223 | 0.977 | 0.0137 | 1.27 | 134 (125) | 143 |
| fleurs_long | en-fa | 0.0257 | — | — | 0.0138 | 1.38 | 133 (124) | 143 |
| fleurs_long | v1.6 | 0.0220 | 0.0211 | 1.044 | 0.0136 | 1.22 | 131 (123) | 141 |

* **Module overhead is within ±5 % (0.98–1.04×)** of a direct tinyasr call (the PR #7 plugin path, `bench/rawtinyasr`) on the same
  runner and WAVs. Real-time factor is 0.022–0.039, i.e. 25–45× faster than real time on 4 vCPU.
* Absolute RTF is ~1.6× the PR #7 figures. The same-runner baseline shows the direct tinyasr path is equally slower on
  these runners, so this is the runner, not the module; it appeared on EPYC 7763, Xeon 8370C (run 48322829223) and
  EPYC 9V74 (run 48318875776: fleurs_core v1.5 0.0304) runners alike. Root cause of the CI-VM gap vs PR #7's
  run is not established; RTF is reported, not gated.
* Memory: peak working set +5–9 MB over PR #7 (pull buffer + one window ahead), bounded on 30 min (§3, P12).

## 7. Earlier runs on this branch (diagnostic, superseded)

| Run | SHA | Outcome |
|---|---|---|
| 48313034743 | 8948b69 | tinyasr sparse fetch broken by Git-bash path conversion → `MSYS_NO_PATHCONV` |
| 48313846987 | b6da913 | rustc 1.85 cannot build tinyasr x86 AVX-512 kernels (E0658) → 1.100.1 |
| 48314956649 | 751a847 | export-count check counted the table header → fixed |
| 48316027344 | 66813ca | selftest 44/44, check_outputs 13/13; probe K12 got `BBF_E_DEPENDENCY` (test setup) → engine installed first |
| 48317410261 | fa14a19 | H02 3-min source finished before cancel_all on a fast runner → 30-min cancel sources; L05 waits for exiting worker |
| 48318875776 | 8c1950f | all green (EPYC 9V74); accuracy identical to this run |
| 48322829223 | 34837e5 | all green (Xeon 8370C) incl. same-runner baseline; module/direct 0.91–1.03 |

Linux aarch64 sandbox smoke (non-authoritative): 44/44 selftest and 13/13 check_outputs with the same packs; the
repository's own Core package tests do not run on that platform, so all H5 evidence is Windows-only.

## 8. Not claimed

* Integrated Media→ASR acceptance (isolated pull-source validation only; Media PR #39 D3 delta acceptance pending).
* Product activation (disabled), production signing, publication of any model weight.
