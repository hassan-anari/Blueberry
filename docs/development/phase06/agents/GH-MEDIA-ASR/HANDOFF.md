# PH06-GH02 — Media/ASR adoption on the promoted Foundation 1.5.0 product host (continuation of PR #53)

Status: **READY-FOR-MEDIA-ASR-ADOPTION-ACCEPTANCE.** Not for merge; no activation, no production trust, no signing, no
deployment, no shared-baseline merge. Engineering test trust only.

## Final (tested executable source `3ed2ee578afb430edf7382e5d774ff523a6a0c23`)
CI: [phase06-media-asr-adoption run 48585386164](https://github.com/hassan-anari/Blueberry/actions/runs/48585386164), attempt 1, all jobs green. Later commits are docs only.

### Ordered verdicts
1. **Media — GO (engineering, test trust): 28/28 PASS** on Windows x64 over the product host ([results](MEDIA_ADOPTION_RESULTS_48585386164.md)).
2. **ASR + Media→PCM→ASR — GO (engineering, test trust): 17/17 PASS** on Windows x64 over the product host ([results](ASR_ADOPTION_RESULTS_48585386164.md)).
   * Transcripts are identical (text and µs times) to ASR-alone references on every lossless path: WAV, +12.345 s offset, 3/15/300 s gaps, overlap, both subranges, models v1.5, v1.6 and en-fa.
   * Lossy inputs: AAC WER 0.007, Opus 0.096.
   * Pinned-model errors: VERIFY / NOT_FOUND / UNAVAILABLE, with no model substituted.
   * Cancellation: job flag, and per reader (gate BBF_OK, 16 ms to end).
   * Concurrent isolation.
   * Lifecycle: 3 cycles, model lease 1→0 at unload, both DLLs unmapped, no quarantine.
   * Performance on 20 min of audio: RTF 0.01676 via Media against 0.01736 for ASR alone, an overhead of 0.966×; peak working set 126 MiB.
   * Linux: adapter unit tests 21/21 (gcc + clang, ASan + UBSan); `ph_e2e` compiles against the real pm, gate and host.

### Package identities (new, immutable; accepted identities untouched)
| Package | Manifest SHA-256 | Archive SHA-256 | Binary |
|---|---|---|---|
| runtime.ffmpeg-min **8.1.4-bb.4** | `9d9eb3eef6bc64d22f837c86892b0b533f24563734ba0908f5badf251eac816f` (issued at the Media checkpoint, reproduced exactly; build refuses any other bytes) | `6921126d7b7661fc7f3e318ce9a6fd3ff2e453e59c6bd03303cd5e8316893b50` | six DLLs byte-identical to accepted 8.1.4-bb.3 |
| module.media **1.1.1** | `589837560a54d20443ad09f4d2d4350a8ed37907cafd35949ea2bb628e0ccd18` | `3da78ea4d0b25781c249e17da4a8cb03fd9a2bca0fe835fb807753dfff3c5ff4` | `bb_media.dll` `70ae9d21727ee9885c6d40f1d3656391cb81b93e28d8a64e650024f3e5efb4e3` (reproducible: identical in two runs) |
| module.asr **1.1.0** | `6459b72e6aa3d62d704e4f63a85821885382115bc96b131fd6f9931559a7020e` | `a06bbf07dedc8f18f552d22edfd145a6b94d4f546e88efbee9d236129f5e21af` | `bb_asr.dll` `cf5a769887f1b7e5ac2117860ba5c8279c52836cbb4c0b03e421179a9cba7d8b` (Rust 1.100.1 MSVC) |
| bb.asr.fa.shenava-rizeh-v1.5 1.5.0 / -v1.6 1.6.0 / tinyasr-en-fa 2026.12.5 | unchanged | `193216…624e` / `410e79…d641` / `7100e3…8343` (byte-identical to ASR run 48327097364) | not uploaded |

`module.media 1.1.0` (checkpoint run 48573437112, manifest `77be30a3…`) is superseded, not reused: the F-GH02-1 fix changed the module's bytes.

### Artifacts (deliverable separate from evidence)
| Artifact | Digest |
|---|---|
| `ph06-gh02-media-packages-win64` (runtime + module.media packages, `ph_e2e.exe` `9983e2d9…b50a`, driver) | `sha256:2e0fda64609bdfb7e38c71b908bf041d99aeb2dc94e24368a4c62a9ed55ef46b` |
| `ph06-gh02-asr-package-win64` (module.asr package; no model weights) | `sha256:2b04c45b91a0245af2c7dc6604493af20b2acaa86dfa3cb1420f358139b21cc9` |
| `ph06-gh02-media-evidence-win64` | `sha256:ec2864f925071df3f8d41e8df694e9ced31cb001c5a30d4935de98f62c8062ab` |
| `ph06-gh02-asr-evidence-win64` | `sha256:219537f94cfa57fcc38042e68261e4d1e8a74fc4b21acd5a8ec4016a0026b21c` |
| `ph06-gh02-linux-evidence` | `sha256:134596507bc2f1e154b98a9022ae33404aa7db251100bea7dd599b9dc0941c1e` |

### Findings fixed here (file-level hand-offs: [FILE_HANDOFF_MEDIA.md](FILE_HANDOFF_MEDIA.md), [FILE_HANDOFF_ASR.md](FILE_HANDOFF_ASR.md))
* The 1.5.0 package manager has two requirements both accepted engines missed:
  * the signed `engine.manifest.json` file name;
  * engine module id = package id (`module.media`, `module.asr`).
* ASR 1.0.1 cannot find models on a 1.5.0 host, because `path(BBF_ROOT_PACKAGES)` returns NULL to signed modules (OD-10). module.asr 1.1.0 uses the host asset services instead:
  * exact `model_pin`;
  * leased, verified, streamed reads;
  * the lease is released in `destroy()`.
* F-GH02-1: a media `open()` interrupted by a cancel returned BBF_E_FORMAT. It now returns BBF_CANCELLED.

### Remaining release gates (not waived)
* **Independent review**
  * Independent QA of this branch: Media delta, ASR delta, and Gate B re-run.
  * Media and ASR owners adopt or replace the file-level deltas on their own branches.
* **Foundation gates (#80)**
  * R-1 production signing and trust: every package here is test-signed.
  * R-6 version label.
  * R-7 DLL-13.
  * N-12 activation and catalogue entries.
* **Legal and redistribution**
  * FFmpeg LGPL (written offer, source mirror).
  * ASR GPL-3.0-or-later boundary.
  * Model weights (G11): redistribution not authorised.
  * Owner acceptance of the QA-N4 resolution (8.1.4-bb.4 re-issues the run 48328783730 build).
* **Build and CI**
  * `bb_asr.dll` is not byte-reproducible (MSVC link timestamp). Every rebuild needs a new version, or an owner-approved `/Brepro` change.
  * The workflow depends on the `asr-fixtures` artifact of run 48327097364, which has a 2-day retention.
* **Product and hardware**
  * Product host work: Job Center, grants, transcript persistence, UI, install prompts. Optional on-demand install, explicit only, offline after install. Nothing is bundled into the base application.
  * Physical hardware: Media HW decode, owner machines, owner corpus.
  * The quarantine path is exercised only negatively here (0 quarantines over all runs); the mechanism itself is covered by Foundation tests.
* **Known ASR limits:** `confidence` is null; Latin-word recall is low.

### Reproduce
`.github/workflows/phase06-media-asr-adoption.yml` (workflow_dispatch or push).

To run locally on Windows from the deliverable:
1. `ph_e2e install --root R --pins pins.json --dist MEDIA_DIST --dist ASR_DIST --out i.json`
2. `ph_e2e transcribe --root R --pins pins.json --file media.mkv --model bb.asr.fa.shenava-rizeh-v1.5 --model-version 1.5.0 --model-sha <manifest sha> --out t.json`

---

## Media checkpoint (tested executable source `cc34052a5c1b6e07d7f718be12a8f1acde5d6732`)
| Item | Value |
|---|---|
| CI | [phase06-media-asr-adoption run 48573437112](https://github.com/hassan-anari/Blueberry/actions/runs/48573437112) — Linux unit (gcc+clang ASan/UBSan 21/21 each, ph_e2e compile) + Windows x64 adoption **28/28 PASS** ([results](MEDIA_ADOPTION_RESULTS_48573437112.md)) |
| Deliverable artifact | `ph06-gh02-media-packages-win64` 16417892839 `sha256:5464b729306f36ed5a3fdd1c88336e4c551d3680246aa1950f5ca8e78bb7594b` (packages + ph_e2e.exe + driver) |
| Evidence artifact (separate) | `ph06-gh02-media-evidence-win64` 16417992686 `sha256:85ff7887e692275f274aebd05d834f4d1d80befadc7bca79e541a631aa0029fa` |
| runtime.ffmpeg-min **8.1.4-bb.4** (new identity) | manifest `9d9eb3eef6bc64d22f837c86892b0b533f24563734ba0908f5badf251eac816f`, archive `6921126d7b7661fc7f3e318ce9a6fd3ff2e453e59c6bd03303cd5e8316893b50` (7 916 959 B); six DLLs + licences byte-identical to accepted 8.1.4-bb.3 (manifest `50bfd312…c910`); new files: `runtime.manifest.json` (`3b4fa9b6…`), `licenses/NOTICE.txt`; load order avutil, swresample, avcodec, swscale, avfilter, avformat; system imports advapi32, bcrypt, kernel32, ole32, user32; `unload_policy: process` |
| module.media **1.1.0** (new identity) | manifest `77be30a308a097837b9383f0486513596ad5b3fc6b74ddd61e4da997ad7ddd77`, archive `fc05dc1a4626769ad85cd887adb44f07f22e34ba58c499ccc2dcd2b12a292ebd`; `bb_media.dll` `a48265cd898b23816ad5a32373fdeeee1b9e2464b45cacb8eed626d4bf275f77` (MSYS2 GCC 16.2.0; import set identical to 1.0.2; no loader imports); `engine.manifest.json` `ba100ee1…6c51`; depends `runtime.ffmpeg-min =8.1.4-bb.4` |
| Driver | `ph_e2e.exe` `236e6e87dcbe688650965860138acff6ed29722e433482fa348c6b9d2504c483` (real pm test-trust build + gate + host, MSYS2 GCC -static) |
| Media verdict | **GO (engineering, test trust)**: install of new identities; pre-1.5 identities refused (8.1.4-bb.3 downgrade CONFLICT, 1.0.2 CONFLICT); load-time runtime leased and all six libraries mapped from the verified store before the module; PCM identity (WAV, +12.345 s, gaps 3/15/300 s, overlap, subranges, 15 ramp runs, 20 QA DA4/DB1 runs: 0 differing samples); errors; job-flag, per-reader (gate BBF_OK, 3.2 ms to end, sticky) and process-wide cancel; concurrent isolation (B byte-identical); 5 cycles (loads 1–5, module unmapped, runtime process-pinned, WS 11.1–11.7 MiB); unload during job; runtime removal BUSY while leased; tampered store library → lease BBF_E_VERIFY, version broken, module FAILED and unmapped |

Iterations before green (all on this branch, red runs kept): engine manifest file name `engine.manifest.json` and
module id = package id (`module.media`) required by the 1.5.0 package manager; cancel/unload triggers moved from wall
time to delivered PCM; tamper control clears the store's read-only attribute first.

| Frozen input | Revision |
|---|---|
| Foundation 1.5.0 (promoted `phase03/integration`) | `c2572623458c30697067e02d8f22e0acbda2e91a` (merged into this branch, no conflict) |
| Media PR #39 | head `56f7a924`, tested `63c67513` (incorporated unchanged; `engines/media` identical to 63c67513 before the delta below) |
| Media QA #44 | `000e614a` (qa_fixtures.py used unmodified) |
| ASR PR #46 | head `d623737e`, tested `4a96d3b9` (incorporated unchanged) |
| Adapter PR #53 | head `a377b960`, tested `efc9c0a` |
| Combined QA #56 | `285adb8c` |
| CR-002 plan | `docs/development/phase03/contracts/cr002-design/IMPLEMENTATION_PLAN.md` §4.1/§4.2; promotion record #71 / #55, release gates #80 |

## Stage 1 — Media (CR-002 plan 4.1)
* `engines/media` delta (file-level handoff to the Media owner: [FILE_HANDOFF_MEDIA.md](FILE_HANDOFF_MEDIA.md)): media@1 minor 1
  `cancel` (per-reader flag read by the FFmpeg interrupt and every decode-loop check), table size `BBF_MEDIA_V1_1_SIZE`
  (72), module 1.1.0, engine manifest `table_min_size` 72 + `reader_cancel`, no on-demand runtime entry (the runtime is a
  load-time exact dependency).
* New immutable identities (`integrations/media_asr/packaging/reissue_media.py`): `runtime.ffmpeg-min 8.1.4-bb.4` = the
  accepted 8.1.4-bb.3 DLL and licence bytes (verified against `tests/pins.json`) + signed `runtime.manifest.json`
  (dependency-ordered libraries, exact system imports, `unload_policy: process`) + NOTICE; `module.media 1.1.0`
  (`=8.1.4-bb.4`). QA-N4 resolved by re-issuing exactly the run 48328783730 build. 8.1.4-bb.3 / 1.0.2 untouched.
* Product host path (`integrations/media_asr/host/ph_e2e.c`, `bb_mt_reader.{h,c}`): real pm (test-trust build) + real
  trust gate + real host; load-time runtime lease and host-only mapping before the module; per-reader cancel through
  the host's gated `media@1.cancel`, ordered against close by a mutex; jobs owned by `bb.media` (account 1); no
  `LoadLibrary`/`AddDllDirectory` in the driver.
* Acceptance driver `tests/run_adoption.py` (A00–A02, M01–M16, C01–C05, L01–L04) reusing the GH01 fixtures and
  expectations unchanged; workflow `.github/workflows/phase06-media-asr-adoption.yml` (deliverable and evidence are
  separate artifacts). The GH01 workflow now runs on demand only (historical evidence, pre-1.5 host).

## Stage 2 — ASR (CR-002 plan 4.2) — not started
ASR 1.0.1 locates models through `host->path(BBF_ROOT_PACKAGES)`, which native contract 1.5.0 withdraws from signed
engine modules (OD-10). ASR therefore needs asset services (`asset_acquire`/`asset_list`, `consumes: ["asr-model"]`,
exact model pins) and gets a new immutable identity (module.asr 1.1.0); model packages unchanged.

## Next action
Stage 2 (ASR): module.asr 1.1.0 over host asset services, install with the unchanged model packages, product-host Media→PCM→ASR transcript cases.

---

# GH-MEDIA-ASR — Phase 06 Media→ASR native integration (PH06-GH01) — handoff

Status: **READY-FOR-INDEPENDENT-REVIEW** — with the **ASR independent acceptance (PR #46) still pending**; no final
combined Media+ASR acceptance is claimed. Draft PR [#53](https://github.com/hassan-anari/Blueberry/pull/53)
`phase06/media-asr-integration` → `phase03/integration`, branched from the accepted baseline
`001b5419ecad1b202c7d56b09a9263e18f31ed44`. Not for merge. Product activation stays disabled; no shared-contract,
Media, ASR or QA branch change; no package published; no model weight uploaded.

**Tested executable source `efc9c0a75287c8e2e709e2301c72c6a90ed1e26f`, Windows CI run
[48349148746](https://github.com/hassan-anari/Blueberry/actions/runs/48349148746) (attempt 1, all green).** Later commits
are documentation only.

## Frozen inputs

| Input | Revision / artifact |
|---|---|
| Baseline (interop header, schemas) | `001b5419ecad1b202c7d56b09a9263e18f31ed44` (unchanged) |
| Media PR #39 | HEAD `56f7a924`, tested executable `63c67513b0228d5a85bdbc7ff26d5acf16feb55e`, run 48328783730; `G-MEDIA-packages-win64` 16297403212 `sha256:95a705bce381870de08b0a042e450a0077e4e8dd3460a6d13fbaeb06972f9900` |
| Media QA PR #44 | HEAD `000e614a5cfdb188a3322bff369c37c99fe5738d`, run 48338778101 (N1 CLOSED, PCM readiness GO); `qa_fixtures.py` used unmodified |
| ASR PR #46 | HEAD `1d4fff89`, tested executable `5e617c89fdbe01d1513b459e30baa05d6e87235a`, run 48327097364; `phase06-asr-win64-test-artifact` 16298196859 `sha256:398fda94d73e058b2e3408068f92d44cfd004af9917e6272195b6bbb0fb4021c`; `asr-fixtures` 16295073378 |
| Packages used | `runtime.ffmpeg-min 8.1.4-bb.3` (archive `0dd81119…8eb1`, engineering reference for QA-N4), `module.media 1.0.2` (`c73d354a…be8fb`, `bb_media.dll` `e7438148…a9da`), `module.asr 1.0.0` (`0849cb04…b550`, `bb_asr.dll` `a7b19d48…e58c`), models v1.5 / v1.6 / en-fa byte-identical to ASR run 48327097364 |

## Result (run 48349148746)

| Item | Result |
|---|---|
| Adapter unit tests | **21/21** Windows (MSVC `/W4 /WX`) and Linux (gcc + clang, ASan + UBSan, `-Werror`) |
| End-to-end acceptance | **30/30 PASS** (V00, R01, E01–E23b, P01, P02) over 156 single-process runs |
| PCM identity | WAV, +12.345 s MKV, 3/15/300 s gaps, overlap, both subranges, 5 pull sizes, 15 ramp runs: 0 differing samples |
| Media QA DA4 + DB1 | 21/21 runs exact outside ±4 ms of overlap points; ovgap 12 s gap filled by the adapter |
| Transcripts | identical (text and µs times) to ASR-only references on every lossless path; offsets preserved exactly; lossy AAC WER 0.007 / Opus 0.096 vs clean PCM (codec effect) |
| Errors / cancel | no audio → `BBF_E_UNAVAILABLE`; truncated/corrupt → partial or `BBF_E_FORMAT`, no crash; injected `BBF_E_IO` propagated; job cancel 8 ms; adapter-only cancel; `cancel_all` propagation; concurrent jobs isolated |
| Lifecycle | 5 load/transcribe/unload cycles: identical, `active_work` 0, modules unmapped, runtime pinned, flat memory |
| Performance (20 min) | RTF 0.01087 (PCM) / 0.01089 (AAC) vs ASR alone 0.01084 → overhead 1.003× / 1.005×; peak WS 122 / 139 MB |

Details: [TEST_EVIDENCE.md](TEST_EVIDENCE.md). Interface: [ADAPTER_INTERFACE.md](ADAPTER_INTERFACE.md). Future host
requirements (Job Center, grants, activation, persistence, subtitles, dependencies, cancellation ownership, runtime
pinning): [INTEGRATION_REQUIREMENTS.md](INTEGRATION_REQUIREMENTS.md).

## Files (owned paths only)

| Path | Content |
|---|---|
| `integrations/media_asr/include/bb_media_pcm.h`, `src/bb_media_pcm.c` | reusable adapter (GH1/GH2) |
| `integrations/media_asr/host/gh_plat.{c,h}`, `host/gh_e2e.c` | engineering host: runtime pinning, module load/unload, job thread, cancellation, fault injection, PCM taps |
| `integrations/media_asr/tests/unit/mpcm_unit.c` | 21 unit tests with per-sample oracle |
| `integrations/media_asr/tests/gen_fixtures.py` | speech/ramp fixtures + reference WAVs |
| `integrations/media_asr/tests/run_e2e.py` | E2E driver + checker (schemas from `contracts/v1`, unmodified) |
| `integrations/media_asr/tests/verify_inputs.py`, `tests/pins.json` | GH5 pinned-package verification + store layout |
| `.github/workflows/phase06-media-asr.yml` | Linux unit job + Windows E2E job |

## Decisions

* Adapter fills **every** forward gap with lazily generated silence (asr@1 requires one continuous timeline; the
  transcript then keeps absolute media times); a gap longer than `max_gap_us` (default 6 h) ends the stream with
  `BBF_E_FORMAT` as a broken-timeline guard. Overlaps are dropped, never relabelled. Media 1.0.2 already removes
  overlaps and fills gaps ≤ 10 s, so on module.media the adapter only fills > 10 s jumps (E07, E07b, E12 ovgap).
* `start_us` = first delivered sample, floored to µs (≤ 31.25 µs for odd sample indices); `total_frames` is a hint.
* Source errors after partial data: samples first, status on the next call; cancellation is immediate with `got = 0`.
* Single Media and single ASR instance per process (module rules) shared by jobs only through per-job flags; `cancel_all`
  is never a job-cancel path. Per-reader cancel recorded for CR-002 (no new API).
* QA-N4: the run 48328783730 `runtime.ffmpeg-min 8.1.4-bb.3` is the engineering reference; no rebuild, no publication.

## Remaining obligations (not GH blockers)

1. **ASR independent acceptance of PR #46 is pending.** If it finds a material ASR defect, this branch stays as is;
   affected cases: every E/P case transcribes with module.asr 1.0.0 — PCM-level results (unit tests, PCM identity in
   E01–E03/E06–E12, E13, E15, adapter statistics) are independent of ASR; transcript identity/validity (E01–E12, E14,
   E16, E21–E23, P01, P02) and ASR cancellation/error behaviour (E17–E20) would be re-run against the corrected build by
   changing `pins.json` and the ASR run id.
2. Final combined-head acceptance; native contract 1.4.0; CR-002 (per-reader cancel, INTEGRATION_REQUIREMENTS §3).
3. Product host work: Job Center, grants, persistence, package-manager install of the six packages, activation (N-12).
4. Legal/owner: GPL boundary (module.asr), model rights (G11), QA-N4 single runtime publication, physical hardware,
   owner corpus.

## Next action

Independent review of PR #53 at `efc9c0a` (evidence run 48349148746). Re-run after ASR acceptance resolves.
