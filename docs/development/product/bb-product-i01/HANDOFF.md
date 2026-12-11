# BB-PRODUCT-I01 — Integrated Content Workflow and Navigation Closure (HANDOFF)

Status: **IN PROGRESS** (engineering candidate on a separate Draft PR; nothing promoted, issued, signed or activated).

## Frozen inputs

| Input | Identity |
|---|---|
| Promoted baseline | `phase03/integration` `3c5b00eab3b6940042c1a04f34f2ec0f534a8bbb` (PH05-DS-INT03: Native 1.6.0 + Director, records over gated `0cb21e06`) |
| Accepted Media/Subtitle candidate | PR #125 head `538d4db202f93c8bc3ba7990f64b0f8cc9cbdac3` (branch `ph06-ms-int02-media-subtitle`, already forward-integrated over `3c5b00ea`). **Not modified by this work.** |
| Navigation specification | `docs/design/navigation/NAVIGATION_ROUTING.md` §1 (context preservation: cross-module links carry `cnt`), §2 Director identity, §3 Subtitle identity, §4 rows PLAN-04, DIR-03, MEDIA-01/02, SUB-01/02/04 |
| Open obligation | Issue #79 / W04 O-6: PLAN-04 module entries switch to exact-UUID launch when #86 (Director) / #93 (Subtitle) land |

Branch: `bb-product-i01-integrated-navigation`, started at `538d4db2`. Baseline dependency: this branch contains #125's
commits; it is reviewable only after #125 is promoted through its own record (MS_INT02_STATUS.md §4). Until then the
Draft PR targets `phase03/integration` and its diff includes #125; the I01 delta is the commits after `538d4db2`.

## Plan

1. Router (existing `bb_router.c`): optional `?cnt=<uuid>` originating-content context on a location (spec §1), saved
   and restored with the route, dropped with scoped history on a workspace/brand switch; DIR-03 restorable with an
   exact content id and no scene yet.
2. One shared resolver of an exact content UUID in the current scope (Content Domain `bb_content_get_json`):
   LIVE / DELETED / NOT_FOUND / OTHER_SCOPE / INVALID / NO_SERVICE. Never a fallback to another item.
3. PLAN-04 module entries: Director, Subtitles, Media open on THIS UUID when the module is in the build; otherwise the
   existing truthful "not in this build". Publish stays Phase 07.
4. Director, Media, Subtitle: honour the exact content context (scene list / library / projects for that item; new
   scene and import bind to that item instead of creating a new content item), state deleted / other-scope / missing
   package truthfully, and offer "Back to content" to `work/content/<uuid>`.
5. Integrated engineering configuration `-DBB_ENG_MEDIA_WORKFLOW=ON -DBB_ENG_SUBTITLE_STUDIO=ON -DBB_ENG_DIRECTOR_STUDIO=ON`
   (existing accepted package identities, TEST trust only) + navigation / restart / availability / return-path tests
   and one CI workflow. Engine and Foundation acceptance suites are not repeated.

Out of scope (unchanged gates): long-transcript editing, production activation, signing, issuance, new storage or
update subsystems, provider calls, PLAN-03, W-5 linked approval, Publish (Phase 07).

## Checkpoints

| # | Remote SHA | Content |
|---|---|---|
| 0 | (see PR) | this plan |
