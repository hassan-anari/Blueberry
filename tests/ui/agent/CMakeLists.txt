# L-AGENT-UI tests (owner: L-AGENT-UI). The fixture backend is test/preview code only (never in blueberry.exe).
add_library(bb_agent_fixture STATIC bb_agent_fixture.c)
target_link_libraries(bb_agent_fixture PUBLIC bb_agent bbf_api bbf_core)
target_include_directories(bb_agent_fixture PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# portable: every configuration (stubs included)
bb_add_test(test_agent_core ui test_agent_core.c)
target_link_libraries(test_agent_core PRIVATE bb_agent_fixture bb_agent)
target_compile_definitions(test_agent_core PRIVATE BB_SOURCE_DIR="${CMAKE_SOURCE_DIR}" BB_TEST_WORK_DIR="${CMAKE_BINARY_DIR}/test-work/agent")
set_tests_properties(test_agent_core PROPERTIES TIMEOUT 120)
# PH04-AG-DRAFT-PERSIST: durable local recovery (restart, real child-process death, stale revisions, account / workspace
# isolation, corrupted records, authority changes). Portable: runs in every configuration, stubs included.
bb_add_test(test_agent_recovery ui test_agent_recovery.c)
target_link_libraries(test_agent_recovery PRIVATE bb_agent_fixture bb_agent)
target_compile_definitions(test_agent_recovery PRIVATE BB_TEST_WORK_DIR="${CMAKE_BINARY_DIR}/test-work/agent_recovery")
set_tests_properties(test_agent_recovery PROPERTIES TIMEOUT 180)

# PH04-AB-M1 R2/R3: the desktop half of the Agent Capability Bridge (catalogue, digest agreement with the server's
# golden vectors, gate, ledger in the real workspace store, fixture job through the Job Center, B0..B5 interruption by
# a real child exit). Storage parts need the real store and report SKIP in the stubs configuration.
bb_add_test(test_bridge ui test_bridge.c)
target_link_libraries(test_bridge PRIVATE bb_agent bb_ui_core bb_storage bbf_core)
target_compile_definitions(test_bridge PRIVATE BB_SOURCE_DIR="${CMAKE_SOURCE_DIR}" BB_TEST_WORK_DIR="${CMAKE_BINARY_DIR}/test-work/bridge")
set_tests_properties(test_bridge PROPERTIES TIMEOUT 300)

# PH04-AB-M1 R5: the operational controller (block -> ledger -> ack -> confirmation -> router -> outcome -> reported only
# on acceptance; refused / expired / cancelled / uncertain / conflict / restart / account switch) over the real store
bb_add_test(test_bridge_ctl ui test_bridge_ctl.c)
target_link_libraries(test_bridge_ctl PRIVATE bb_agent bb_storage bbf_core)
target_compile_definitions(test_bridge_ctl PRIVATE BB_TEST_WORK_DIR="${CMAKE_BINARY_DIR}/test-work/bridge_ctl")
set_tests_properties(test_bridge_ctl PROPERTIES TIMEOUT 120)

# PH04-AB-M1-R01 (QA-M1-F02): controller / model lifetime in every teardown order (shares test_bridge_ctl.c)
bb_add_test(test_bridge_lifetime ui test_bridge_lifetime.c)
target_link_libraries(test_bridge_lifetime PRIVATE bb_agent bb_storage bbf_core)
target_compile_definitions(test_bridge_lifetime PRIVATE BB_TEST_WORK_DIR="${CMAKE_BINARY_DIR}/test-work/bridge_lifetime")
set_tests_properties(test_bridge_lifetime PROPERTIES TIMEOUT 120)

# native (headless CUI shell): behaviour + visual evidence (EN/FA x Dark/Light x 1600x1000 / 1280x720)
if(BB_UI_NATIVE)
  set(BB_UI_EVIDENCE_AGENT ${CMAKE_BINARY_DIR}/ui-evidence)
  if(EXISTS ${CMAKE_SOURCE_DIR}/evidence)
    set(BB_UI_EVIDENCE_AGENT ${CMAKE_SOURCE_DIR}/evidence/ui)
  endif()
  bb_add_test(test_ui_agent ui test_ui_agent.c)
  target_link_libraries(test_ui_agent PRIVATE bb_agent_fixture cui::cui)
  target_include_directories(test_ui_agent PRIVATE ${CMAKE_SOURCE_DIR}/tests/ui)
  target_compile_definitions(test_ui_agent PRIVATE BB_UI_EVIDENCE="${BB_UI_EVIDENCE_AGENT}" BB_BIN_DIR="${CMAKE_BINARY_DIR}")
  set_tests_properties(test_ui_agent PROPERTIES TIMEOUT 600)
  # PH04-L02: targeted regressions for the eight independent-review findings (PR #70) + their before/after captures
  bb_add_test(test_ui_agent_l02 ui test_ui_agent_l02.c)
  target_link_libraries(test_ui_agent_l02 PRIVATE bb_agent_fixture cui::cui)
  target_include_directories(test_ui_agent_l02 PRIVATE ${CMAKE_SOURCE_DIR}/tests/ui)
  target_compile_definitions(test_ui_agent_l02 PRIVATE BB_UI_EVIDENCE="${BB_UI_EVIDENCE_AGENT}" BB_BIN_DIR="${CMAKE_BINARY_DIR}")
  set_tests_properties(test_ui_agent_l02 PROPERTIES TIMEOUT 900)
  # PH04-L02 F-M1-07: local-action card visuals + accessibility through the shell's real controller, ledger and binding
  bb_add_test(test_ui_local_action ui test_ui_local_action.c)
  target_link_libraries(test_ui_local_action PRIVATE bb_agent_fixture bb_storage cui::cui)
  target_include_directories(test_ui_local_action PRIVATE ${CMAKE_SOURCE_DIR}/tests/ui)
  target_compile_definitions(test_ui_local_action PRIVATE BB_UI_EVIDENCE="${BB_UI_EVIDENCE_AGENT}" BB_TEST_WORK_DIR="${CMAKE_BINARY_DIR}/test-work/local_action")
  set_tests_properties(test_ui_local_action PROPERTIES TIMEOUT 600)
  # PH04-AB-INT01-R01 C-02: bidi layout assertions (CUI BB-CUI-008 probe) + golden renders EN/FA x Dark/Light x 2 sizes
  bb_add_test(test_ui_agent_bidi ui test_ui_agent_bidi.c)
  target_link_libraries(test_ui_agent_bidi PRIVATE bb_agent_fixture cui::cui)
  target_include_directories(test_ui_agent_bidi PRIVATE ${CMAKE_SOURCE_DIR}/tests/ui)
  target_compile_definitions(test_ui_agent_bidi PRIVATE BB_UI_EVIDENCE="${BB_UI_EVIDENCE_AGENT}")
  set_tests_properties(test_ui_agent_bidi PROPERTIES TIMEOUT 600)
  # PH05-DS-INT02: ownership regression (fixture run.status event strings; the view's save_block on destroy). Fails
  # under ASan+LSan (detect_leaks=1) when either release is missing.
  bb_add_test(test_agent_lifetime ui test_agent_lifetime.c)
  target_link_libraries(test_agent_lifetime PRIVATE bb_agent_fixture cui::cui)
  target_include_directories(test_agent_lifetime PRIVATE ${CMAKE_SOURCE_DIR}/tests/ui)
  target_compile_definitions(test_agent_lifetime PRIVATE BB_BIN_DIR="${CMAKE_BINARY_DIR}")
  set_tests_properties(test_agent_lifetime PROPERTIES TIMEOUT 300)
  # PH04-AG-DRAFT-PERSIST: the shell's recovery wiring (typing, periodic write, shutdown, restart, account switch)
  bb_add_test(test_ui_agent_recovery ui test_ui_agent_recovery.c)
  target_link_libraries(test_ui_agent_recovery PRIVATE bb_agent_fixture cui::cui)
  target_include_directories(test_ui_agent_recovery PRIVATE ${CMAKE_SOURCE_DIR}/tests/ui)
  target_compile_definitions(test_ui_agent_recovery PRIVATE BB_TEST_WORK_DIR="${CMAKE_BINARY_DIR}/test-work/ui_agent_recovery")
  set_tests_properties(test_ui_agent_recovery PROPERTIES TIMEOUT 300)
endif()

# owner-review preview (Windows, native shell + labelled fixture). A test artifact: never staged as blueberry.exe.
if(BB_UI_NATIVE AND WIN32)
  add_executable(blueberry-agent-preview agent_preview_main.c)
  target_link_libraries(blueberry-agent-preview PRIVATE bb_agent_fixture bb_ui bbf_app bb_storage cui::cui)
  target_include_directories(blueberry-agent-preview PRIVATE ${CMAKE_SOURCE_DIR}/tests/ui)
  bb_target_defaults(blueberry-agent-preview)
endif()
