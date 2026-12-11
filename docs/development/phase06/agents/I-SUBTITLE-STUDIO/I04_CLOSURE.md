# PH06-SS-I04 — Final admitted transcript contract adoption (author record)

Continues PR #93 from executable `5981aa85` / records `b7c8739a` (I03, independently accepted with conditions) against the
ADMITTED shared transcript contract: PR #115 executable `e76354bfa2bb93b651224072f1a025902db294aa`, records `9703abf2`,
FINAL-COORDINATED-ADMISSION-DELTA-VERDICT (QA02, #115 comment 7618406446) and OWNER-DECISION Final Transcript Admission
(Issue #79 comment 7618496309). Engineering configuration (`BB_ENG_SUBTITLE_STUDIO=ON`, TEST trust) only. No competing
schema, no Studio redesign, no engine or package rebuild, no contract change, no baseline promotion.

Candidate (exact executable source): **`c711c85f8411a8ba29bded39f216017c6fab715d`** (cp4). Checkpoints (fast-forward, pushed through the git-data
API with identical SHAs): cp1 `b5c42f88` adoption · cp2 `81ac90c3` suite correction (U159 order) · cp3 `f5b59ed9`
forward integration of the promoted `phase03/integration` `d64b27b4` (PH04-AB-INT03; one conflict in `src/ui/bb_shell.c`
top bar, both sides kept) · cp4 `c711c85f` U185b diagnostic step.

## A — Verifier (`src/ui/bb_ss_tref.{c,h}`)

| Contract item | Implementation | Evidence |
|---|---|---|
| Exact precedence (TRANSCRIPT_REF.md §3) | R0a digest_basis, R0b part_count, R0c commitment, R0d cross_content; R1; R2..R10 part-major; R11a/b/c pair by pair; R12a/b per segment then R12c/d per word, part-major; R13a..d; R14. First failing check decides status, reason **and rule id** (`bb_ss_tref_result.rule`) | `ss_tref_conformance` C.* (63 cases incl. 18 `mixed_*`) check status + reason + rule |
| R12d word ownership | a word's `segment_id` must name a segment of its OWN part (`word_segment`); I03 accepted any earlier segment and reported `segment_split` | C.`cross_part_segment_reference`, C.`mixed_word_order_before_word_segment`, C.`mixed_word_segment_before_incomplete`; mutant "set-wide segment lookup" caught (2 FAIL) |
| R13 commitment | `commitment {scope, extent_us, part_count}` structure (R0c) and against the referenced parts: count (R13a), null extent (R13b), start (R13c), end (R13d); `incomplete_set` vs `extent_mismatch` | C.`missing_final_part`, `missing_final_two_parts`, `prefix_count_rewritten`, `extent_exceeded`, `part_count_below_parts`, `null_extent_multipart`, `requested_range_null_extent`, `commitment_*`; mutant "no R13a incomplete" caught (4 FAIL); U176/U176b on real storage |
| R14 stored part set | every stored revision-1 transcript document of (`content_id`, `transcript_id`), **tombstoned included** (`bbf_entity_list_json(document, include_deleted 1)`), must be referenced; else `unreferenced_part` | C.`prefix_recommitted_whole_source`, `prefix_recommitted_as_requested_range`, `stored_copy_of_part`, `mixed_incomplete_before_unreferenced` against each case's `store_view`; mutant "no R14" caught (3 FAIL); U159a, U177/U177b on real storage |
| Reassembly | `source.range_us` = the committed extent (null only for one whole-source part with a null range) | C.* `range_us` + `reassembled`; mutant "range not from extent" caught |
| P1 unknown confidence | null confidence counted `unknown`, never `low`; low = number < the transcript's own `low_confidence_threshold` | C.* `confidence {unknown, low, threshold}`; mutant "null counted low" caught (4 FAIL); U183/U183b |
| P2 timing provenance | `engine.word_timing` reported as stored; never inferred | C.* `provenance.word_timing` + `engine`; U184 |
| P3 complete-set provenance | scope / extent / part_count reported only for a verified set | C.* `provenance.scope/extent_us/part_count`; U181 |

Fixtures re-vendored **verbatim** from `e76354bf` (`tests/subtitle_studio/fixtures/transcript_pr115/`): git blobs
`jcs 65ef312e`, `store e7c5fffd`, `cases 80e3799e`, `projects e8cf01c9`; SHA-256 `cde3d504…`, `7ca14c16…`, `d3ff88d0…`,
`653d41a3…` (equal to the independent QA pins `TRANSCRIPT_1_0`). Both CI jobs check the vendored blobs against
`e76354bf` before running. `ss_tref_conformance`: 7 J + 29 S (computed digests, `tampered` flag) + 63 C + 11 P + 5 E +
1 N (fixture counts 63 / 29) = **116 items**. Code mutants (author check, not shipped): 6 built, 6 caught.

## B — Studio behaviour (`src/ui/bb_subtitle.c`, `bb_shell_subtitle.c`)

* **Whole-source vs requested-range identity.** The producer's commitment is carried verbatim in the project
  (`transcript_ref.commitment`, JCS-identical; U182). The Studio states a commitment only where it is the truth without a
  guess: a document with a null range is one whole-source part `{whole_source, null, 1}` (Media's whole-source output);
  the Studio's own file import of a ranged file covers exactly that range `{requested_range, range, 1}`. A ranged
  document of another producer is refused by the document handoff (`ss.reason.ref_required`, nothing written; U180) and
  opens from that producer's reference through `bb_ss_import_ref` (U181). A requested range is its own transcript_id and
  its own project. The source is shown as "Whole recording" or "Range a – b".
* **Verification before the gate.** Every check runs before the long-transcript gate, so a truncated or incomplete
  reference is refused as incomplete (U176–U179) and only a verified complete multi-part reference is refused as
  `long_gated` (U164). Long-transcript editing stays GATED.
* **Idempotent imports / no duplicate.** Re-import and re-handoff reuse the project's own stored reference (commitment
  included) and reopen it with nothing written (U158, U167, U187, U187b). A foreign copy under the same transcript_id
  makes the existing project fail R14 permanently (storage never deletes; U159a) — the IB-1 copy pattern is refused.
* **Exact timing.** No timestamp is changed or invented: words keep their absolute stored times (U151, U186:
  5.0 s-offset range, user edit +12 345 µs stored and reopened exactly); the source document is byte-unchanged (U153,
  U186). A user timing edit is shown as "Timing edited"; otherwise the timing quality is what `engine.word_timing` says
  (engine / tokens / alignment / "Estimated timing" for `none`).
* **Unknown confidence.** "Confidence unknown" (neutral) for null; "Low confidence" only below the transcript's own
  threshold (I03 used a fixed 0.5).
* Preserved and re-executed: QD-1 template interaction (U200–U205), C-1 stage refusals (U170–U175), C-2 (U206/U207),
  shared UI adoption, atomic persistence and fault injection (U022a–e, U080, U166), legacy records read-only (U168/U169).

## C — Verification on `c711c85f`

| Gate | Run | Result |
|---|---|---|
| phase06-subtitle-studio: kit (preservation artifact 16431312166) | [48778222638](https://github.com/hassan-anari/Blueberry/actions/runs/48778222638) job 149959555169 | success |
| phase06-subtitle-studio: Windows x64 functional + real Win32 | same run, job 149963908082 | fixture blobs = `e76354bf`; `ss_tref_conformance` **116/0**; `ss_studio_ui` **221 CASE lines (165 unique ids), 0 FAIL**, 258 checks / 0 failed; GUI smoke exit 0 |
| phase06-subtitle-studio: Linux x64 ASan + UBSan + LSan | same run, job 149959555576 | fixture blobs = `e76354bf`; `ss_tref_conformance` **116/0**; `ss_studio_ui` **220 CASE lines (163 unique ids), 0 FAIL**, 264 checks; ASan 0 / UBSan 0 / LSan 0 |
| contracts-v1 (push + PR) | 48778222735, 48778234027 | success |
| phase03-build (release, debug-asserts, stubs) | 48778234084 | success |
| phase03-e2e / phase03-win-e2e | 48778234036 / 48778234074 | success |
| server-ci | 48778234083 | success |
| qa-phase03-backend-validation | 48778234081 | success |

Windows has U130–U133 (real window), Linux U173–U175 (linked workspace), as in I03.

Artifacts of run 48778222638: engineering deliverable `blueberry-subtitle-studio-eng-win64-c711c85f8411` (id 16520885503,
`sha256:4e9d3979…0664`, NOT a release, unsigned, TEST trust); evidence Windows 16520146032 (`sha256:a0d90cac…493e`),
visual 16520305940 (`sha256:b5782ad8…256a`), sanitizers 16521270634 (`sha256:b2371758…16cc`), kit 16519489437
(`sha256:503a7747…a269`), kit identity 16518274793 (`sha256:76b64823…b114`).

Run history (nothing hidden): cp1 run 48773109859 failed U159e/U159d on both platforms — the test tried to remove its
own foreign copy with SQL, and storage refuses every DELETE (immutable revisions, tombstoned entities), so the copy is
permanent; the cases were re-ordered (cp2), the impossible assertion removed. cp3 run 48774815763: Windows all PASS;
Linux sanitizers refused the first save of the requested-range project once (U186/U187 FAIL, reason not logged).
cp4 split that save into U185b with its status, reason, stage and pin outcome logged; it passed on both platforms
(no refusal reproduced). Open observation for QA (O-1 below).

## Open items (finite; not claimed)

| # | Item | Owner |
|---|---|---|
| O-1 | One non-reproduced refusal of a first save on Linux ASan (run 48774815763, job 149948024085), with a preview job possibly pending; U185b now logs the reason if it recurs | QA / Studio |
| O-2 | Combined MA-06 D1 run with `STUDIO_HEAD = c711c85f` (MA06_D1_PLAN.md): needs Media's admitted-contract adoption (#118 items 8–10) and Media's forward integration onto `d64b27b4` | Media |
| O-3 | Independent acceptance of `c711c85f` (delta only: verifier, entry points, presentation, suite) | QA |
| O-4 | Persian review of the new strings (`ss.conf_unknown*`, `ss.timing_*`, `ss.m_source`, `ss.m_timing`, `ss.src_*`, `ss.reason.ref_required`, revised `ss.reason.source_incomplete`) | owner |
| O-5 | Long-transcript editing: stays GATED until Media, Subtitle and MA-06 D1 pass on the combined candidate | owner |

## D — MA-06 D1 (combined)

See MA06_D1_PLAN.md (I04): `STUDIO_HEAD = c711c85f8411a8ba29bded39f216017c6fab715d`. The combined run is owned by Media and is not executed here.
