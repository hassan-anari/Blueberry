# BB-PRODUCT-INT06 — Finite disposition register (engineering wave closure)

Rules applied: a PR is closed only when its head is an ancestor of the promoted phase03/integration (evidence preserved
in history) or its scope is demonstrably incorporated; QA branches are never merged; nothing is deleted (branches,
artifacts, caches, releases) without explicit owner authorization. Ancestry checked against `b01b984e` on 2026-12-13.

## 1. Pull requests

| PR | Head | Ancestry | Disposition |
|---|---|---|---|
| #133 RA01/RA02 | `2da5fa44` | ancestor (merge `c97f064a`) | **CLOSED — incorporated** (not merged via GitHub; branch kept) |
| #134 Semantic ACT01–ACT03 → main | `dbee952f` | ancestor (merge `1007f7d0`) | **CLOSED — incorporated into phase03/integration; NOT merged into main** (branch kept) |
| #124 Release foundation / unified installer | `bd73990a` | ancestor (merge `46a9ad47`) | **CLOSED — incorporated** (branch kept) |
| #38 Native package host integration | `0b2b314e` | ancestor | **CLOSED — incorporated** (history preserved) |
| #31 Phase 03 integration umbrella → main | phase03/integration | — | OPEN (draft) — umbrella; main merge not authorized |
| #111 Director QA02–QA04 | `9d13c8b0` | 6 unique commits (QA evidence) | OPEN — RETAINED-EVIDENCE, never merge (stale QA branch) |
| #106 UX01 product review | `ecf568ea` | 5 unique (review evidence) | OPEN — RETAINED-EVIDENCE, never merge |
| #94 Director GPU QA01 | `421f9a2a` | 2 unique | OPEN — RETAINED-EVIDENCE, never merge |
| #78 Content domain design | `5e724151` | 4 unique (design docs) | OPEN — owner review item; not incorporated |
| #59 Agent capability bridge docs → main | `17dbb79e` | 3 unique (docs) | OPEN — owner decision (docs to main not authorized) |
| #58 Semantic QA01 | `0fc56e0b` | 33 unique (QA evidence) | OPEN — RETAINED-EVIDENCE, never merge |
| #47 / #43 / #41 / #40 / #37 Phase 03 QA | various | unique QA evidence | OPEN — RETAINED-EVIDENCE, never merge |
| #9 / #8 / #7 / #6 / #4 / #3 / #2 feasibility → main | various | unique feasibility evidence | OPEN — historical feasibility evidence; close only on owner instruction |

Owner action (optional): authorize closing the RETAINED-EVIDENCE QA and feasibility PRs as "superseded, evidence kept
in branch" — their branches stay; nothing is lost by closing. Not done here because their content is not incorporated.

## 2. Debug / probe branches (kept; deletion needs owner authorization)
`bb-product-i01-probe`, `ci/act02-b1-ssdebug-repro`, `ci/ph06-j-model-int01-harness`, `ci/ph09-pkg-i02-harness`
(still the push trigger of ph09-pkg-release-access — keep), `integration/ph04-agent-int02-negctl-ip8`,
`ph06-ms-int03-ssint1-probe`, `phase03/int02-win-e2e-probe`, `ux/ux03-negctl`. Recommended: delete all except
`ci/ph09-pkg-i02-harness` after owner approval. Integration branches `integration/*` (15 + this one) are records of
promoted or superseded candidates: keep.

## 3. Restricted package identities and custody
- All restricted drafts preserved, none published: 19 pre-existing + **`pkg/bb.subtitle/v1.2.0-eng.1` (480009153)**.
  `staging/semantic-fp32-recovery-r1-run48957649165` (479392646) remains a staging draft (owner decision whether to keep).
- No restricted bytes in Actions artifacts: restricted-boundary jobs of act01 49054587312, phase09-release 49054636995
  and the post-matrix custody audit (ph09-pkg-release-access) — see INT06_FINAL_INTEGRATION.md §E.
- One-shot issuance workflow `int06-subtitle-eng-issue.yml` retired (deleted in `b01b984e`); its evidence artifact
  16650128884 is text only.
- Open owner custody items carried from I04 (unchanged): 4 BLOCKED-CONSUMER Director artifacts (delete after this
  promotion if desired), artifact 16429669848 (bb.director 0.7.0 / 0.7.0-gpueng.1, expires 2027-01-09 20:25 +0330),
  the 158 mixed artifacts, ASR weight caches and the Semantic FP32 cache workflows, Director source renewal by
  2027-02-25 (ph09-pkg-preserve).
- The INT06 installer artifact 16651401583 expires 2026-12-27 05:44 +0330 (regenerable by phase09-release dispatch).
