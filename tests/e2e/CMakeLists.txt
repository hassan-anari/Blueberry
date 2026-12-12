# A-CORE PH03-INT01 desktop-to-backend E2E (label "e2e"). Skips (exit 0, marker e2e=skipped) unless the phase03-e2e
# workflow provides BB_E2E_ORIGIN (the real backend on loopback) and BB_E2E_HARNESS (tests/e2e/harness.py).
bb_add_test(test_e2e_backend e2e test_e2e_backend.c)
target_include_directories(test_e2e_backend PRIVATE ${CMAKE_SOURCE_DIR}/src/app)
target_link_libraries(test_e2e_backend PRIVATE bbf_app bb_agent bb_ui_core)
set_tests_properties(test_e2e_backend PROPERTIES TIMEOUT 900)
# BB-SYNC-I01 (ADMISSION04 A-D1..A-D3): the canonical emission boundary through the real connection paths against REAL
# servers of two source trees (this branch 1.2.0, promoted baseline 1.1.0; tests/e2e/sync_emit_servers.py): downgrade,
# upgrade, restart, failed negotiation, workspace switching, a second origin, another tenant. Skips without the env.
bb_add_test(test_e2e_sync_emit e2e test_e2e_sync_emit.c)
target_include_directories(test_e2e_sync_emit PRIVATE ${CMAKE_SOURCE_DIR}/src/app)
target_link_libraries(test_e2e_sync_emit PRIVATE bbf_app)
set_tests_properties(test_e2e_sync_emit PROPERTIES TIMEOUT 900)
# PH03-INT02 R2/R5: the same flows driven through the REAL product shell (headless, real CUI input + accessible names)
# bound to the real composition's live context. Skips like test_e2e_backend without BB_E2E_ORIGIN / BB_E2E_HARNESS.
if(BB_UI_NATIVE)
  bb_add_test(test_e2e_ui e2e test_e2e_ui.c)
  target_include_directories(test_e2e_ui PRIVATE ${CMAKE_SOURCE_DIR}/src/app ${CMAKE_SOURCE_DIR}/src/ui ${CMAKE_SOURCE_DIR}/tests/ui
                             ${CMAKE_BINARY_DIR}/src/ui/gen)
  target_link_libraries(test_e2e_ui PRIVATE bbf_app cui::cui)
  set_tests_properties(test_e2e_ui PROPERTIES TIMEOUT 900)
  # PH04-AB-INT01: the connected Agent UI (real shell, real composition, real backend + MockProvider) with PNG captures.
  # Skips like test_e2e_ui without BB_E2E_ORIGIN / BB_E2E_HARNESS.
  bb_add_test(test_e2e_agent_ui e2e test_e2e_agent_ui.c)
  target_include_directories(test_e2e_agent_ui PRIVATE ${CMAKE_SOURCE_DIR}/src/app ${CMAKE_SOURCE_DIR}/src/ui ${CMAKE_SOURCE_DIR}/tests/ui
                             ${CMAKE_BINARY_DIR}/src/ui/gen)
  target_link_libraries(test_e2e_agent_ui PRIVATE bbf_app bb_agent cui::cui)
  set_tests_properties(test_e2e_agent_ui PROPERTIES TIMEOUT 900)
endif()
# PH03-INT03 Foundation regression for the shared link-body lifetime defect (M1 report, PR #67). No network; label core.
bb_add_test(test_online_link_lifetime core test_online_link_lifetime.c)
target_include_directories(test_online_link_lifetime PRIVATE ${CMAKE_SOURCE_DIR}/src/app)
