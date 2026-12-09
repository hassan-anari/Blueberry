# A-CORE PH03-INT01 desktop-to-backend E2E (label "e2e"). Skips (exit 0, marker e2e=skipped) unless the phase03-e2e
# workflow provides BB_E2E_ORIGIN (the real backend on loopback) and BB_E2E_HARNESS (tests/e2e/harness.py).
bb_add_test(test_e2e_backend e2e test_e2e_backend.c)
target_include_directories(test_e2e_backend PRIVATE ${CMAKE_SOURCE_DIR}/src/app)
target_link_libraries(test_e2e_backend PRIVATE bbf_app bb_agent bb_ui_core)
set_tests_properties(test_e2e_backend PROPERTIES TIMEOUT 900)
