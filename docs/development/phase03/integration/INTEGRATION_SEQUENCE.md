# PH03-INT01 — integration sequence

Branch `phase03/integration-candidate`, created from exactly `823c40a62c5a132a29c6cbaee1296cb4587d6d27`.
Draft PR #55 → `phase03/integration`. Nothing merged into `phase03/integration` or `main`; no force-push.
Order follows `INTEGRATION_PLAN.md` §4 (A grants/transport → C storage → B UI → D N-12 → A activation) with the
server last (independent tree). Every step is `git merge --no-ff` of the exact accepted SHA (history preserved).

| # | Commit | Step | Result |
|---|---|---|---|
| 1 | `9947edd14b19dc056c2d4ef30e7833ce17974cd5` | merge Core #36 `a8984d8` | clean |
| 2 | `5d131fb2014b8198ec06f194edb2d9086e3540d3` | merge Storage #34 `aa6727f` | clean |
| 3 | `921b3c875d27f0fa503321cfbb074408edb54475` | merge Native UI #33 `bf29a61` | clean; Core already present, so only the 17 UI commits enter (no duplicate Core change) |
| 4 | `2472761d4709285e0edd57b55a2d869796c78f33` | merge Packages #35 `02a57d4` | clean |
| 5 | `21ea71cf605bfec9df24e16c0b87954fbcdcc6dd` | merge Native activation #38 `0b2b314` | clean; `CMakeLists.txt` + `bbf_app.c` auto-merged (disjoint hunks: bbf_api target / `tests/net` + N-7 `bbf_net_revoke_all` first in shutdown) |
| 6 | `b617f0954381b15cefaaccde260cc607605b056f` | merge Backend #32 `0bf324d` | clean |
| 7 | `33d235a8304f2c892e3d93d41e80bc7b477962ca` | INT2: coordinated native contract 1.4.0 | see CONTRACT_1_4_ADOPTION.md |

## Storage / activation invariants verified on the assembled tree
- `src/storage/bb_stg_pkgreg.c` byte-identical to PR #38 (`git diff 0b2b314 HEAD -- src/storage/bb_stg_pkgreg.c` empty).
- PR #34 storage changes intact (storage subtree identical to reference tree `869f848`).
- `bbf_pkgreg_open`: lock → `pre_open_gate(…, allow_setup=1, &init)` → only then `bb_stg_db_open`; `bb_stg_fence_probe`
  and `bb_stg_member_probe`: lock → `pre_open_gate(…, 0, …)` → only then a new connection. No connection before the checks.
- A04 init lock (`pkgreg_init`, byte 1 of `packages.lock`, released after migrate/import) and observer opens unchanged.
