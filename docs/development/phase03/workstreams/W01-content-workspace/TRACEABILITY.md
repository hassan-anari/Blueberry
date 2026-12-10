# PH03-W01 — Traceability (requirement → code → test → evidence)

| Spec / requirement | Matrix row | Code | Test | Evidence |
|---|---|---|---|---|
| PLAN-01 list by stage (BB-WORK-002) | B1–B4 | `bb_shell_content.c` `bb_view_board`, `bb_content.c` `bb_content_list_json` / `bb_cnt_rows` / `bb_stage_column` | W01-T02, T03 | `W01_PLAN-01_empty_*`, `W01_PLAN-01_populated_*` |
| PLAN-01 offline / sync pending | B7 | `sync_line`, `bb_content_sync_state`, card `pending_ops` badge | W01-T10 | `W01_PLAN-01_sync-pending_*` |
| PLAN-01 open on exact id (BB-WORK-001) | B8 | `card` → `open_content` (`work/content/<uuid>`) | W01-T05 | a11y value = UUID |
| PLAN-01 quick add / new content | B9, B10 | `do_create` → `bb_content_create` → `bbf_entity_create(content_item)` | W01-T03 | |
| PLAN-01 filters | B11, B12, B16 | `row_visible` | W01-T12 | |
| PLAN-01 transitions / stage settings / pillar·assignee·due (BB-WORK-003, BB-ACC-006) | B13–B15, B17 | disabled controls + `cnt.transitions_why` | W01-T11 | REQ-W01-01/02/03 |
| PLAN-01 minimum size | B18 | `cui_scroll(.horizontal)`, columns 210–226 px | W01-T13 | `W01_PLAN-01_*_1280x720` |
| PLAN-04 canonical id page (BB-WORK-001) | D1, D2 | `bb_view_content`, `detail_load`, `bb_uuid_valid` | W01-T05, T06 | `W01_PLAN-04_wrong-scope_*` |
| PLAN-04 exact revision identity | D3, D4 | identity line, `bb_content_request` | W01-T05 | |
| PLAN-04 brief (BB-PLAN-003) | D5, D6 | `brief_panel`, `bb_brief_find`, `bb_brief_build`, `bb_brief_save` | W01-T07 | `W01_PLAN-04_brief_*` |
| PLAN-04 stale refusal (BB-WORK-007) | D7 | `save_brief` (base_rev + base_sha256; BBF_E_CONFLICT/STATE) | W01-T08 | `W01_PLAN-04_stale-refused_*` |
| PLAN-04 history (BB-WORK-005) | D8 | `hist_list`, `bb_hist_rows` | W01-T07, T09 | |
| PLAN-04 compare/restore | D9 | disabled + `cnt.compare_why` | W01-T11 | REQ-W01-04 |
| PLAN-04 offline persistence / pending | D10 | item/brief `pending_ops`, `synced_rev` | W01-T09, T10 | `W01_PLAN-04_synced_*` |
| PLAN-04 module actions (Director, Subtitles, Publish), approval, V2 | D12, D13, D17 | `disabled_action` | W01-T11 | P03-D-26 |
| PLAN-04 checklist, files, export | D14–D16 | info + disabled actions | W01-T11 | |
| PLAN-04 activity column → stacked below 1300 px | D19 | `narrow` layout | W01-T13 | `W01_PLAN-04_*_1280x720` |
| Router availability | N1 | `bb_router.c` `k_available` + PLAN-01, PLAN-04 | `test_ui_router` (avail 13) | |
| Agent preparation | N3, N4 | `AGENT_BINDING.md`, `agent_anchors.json` | — (data only) | |
| Windows native window | — | `bb_shell.c` self-test shots PLAN-01 ×3, PLAN-04 ×1 | CI smoke (BB_UI_SELFTEST) | `evidence/ui-selftest` in the CI artifact |
