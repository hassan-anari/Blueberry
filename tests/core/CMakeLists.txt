# A-CORE core unit tests.
bb_add_test(test_version core test_version.c)
bb_add_test(test_crypto core test_crypto.c)
bb_add_test(test_url_policy core test_url_policy.c)
bb_add_test(test_asserts core test_asserts.c)
bb_add_test(test_platform core test_platform.c)
add_dependencies(test_platform bb_test_module)
target_compile_definitions(test_platform PRIVATE BB_TEST_MODULE_PATH="$<TARGET_FILE:bb_test_module>"
  BB_TEST_MODULE_FILE="$<TARGET_FILE_NAME:bb_test_module>" BB_TEST_WORK_DIR="${CMAKE_BINARY_DIR}/test-work")
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/test-work)
bb_add_test(test_jobs core test_jobs.c)
bb_add_test(test_log core test_log.c)
target_compile_definitions(test_log PRIVATE BB_TEST_WORK_DIR="${CMAKE_BINARY_DIR}/test-work")
target_compile_definitions(test_crypto PRIVATE BB_TEST_WORK_DIR="${CMAKE_BINARY_DIR}/test-work")
bb_add_test(test_host core test_host.c)
add_dependencies(test_host bb_test_module)
target_compile_definitions(test_host PRIVATE BB_TEST_MODULE_PATH="$<TARGET_FILE:bb_test_module>"
  BB_TEST_MODULE_FILE="$<TARGET_FILE_NAME:bb_test_module>")
bb_add_test(test_ed25519 core test_ed25519.c)
if(BB_FETCH_DEPS)
  # link smoke for the dependency targets other workstreams consume (C: sqlite3, cJSON; D: miniz)
  bb_add_test(test_deps core test_deps.c)
  target_link_libraries(test_deps PRIVATE bbf_sqlite3 bb_dep_cjson bb_dep_miniz)
  # PH03-A04 (QA-D-2): an observer of an SQLite file set never makes a peer's write fail (negative controls on Windows)
  bb_add_test(test_sqlite_observer core test_sqlite_observer.c)
  target_link_libraries(test_sqlite_observer PRIVATE bbf_sqlite3)
  target_compile_definitions(test_sqlite_observer PRIVATE BB_TEST_WORK_DIR="${CMAKE_BINARY_DIR}/test-work")
endif()
bb_add_test(test_lifecycle_soak heavy test_lifecycle_soak.c)
add_dependencies(test_lifecycle_soak bb_test_module)
target_compile_definitions(test_lifecycle_soak PRIVATE BB_TEST_MODULE_PATH="$<TARGET_FILE:bb_test_module>"
  BB_TEST_MODULE_FILE="$<TARGET_FILE_NAME:bb_test_module>")
set_tests_properties(test_lifecycle_soak PROPERTIES TIMEOUT 600)

# PH02-CR-002: D-02 bounded files, D-01 network policy + backend (loopback fixture server), D-08 activation/launcher,
# D-05 trust gate adapter
bb_add_test(test_file core test_file.c)
target_compile_definitions(test_file PRIVATE BB_TEST_WORK_DIR="${CMAKE_BINARY_DIR}/test-work")
bb_add_test(test_net core test_net.c)
target_compile_definitions(test_net PRIVATE BB_TEST_WORK_DIR="${CMAKE_BINARY_DIR}/test-work")
if(WIN32)
  target_link_libraries(test_net PRIVATE ws2_32)
else()
  target_link_libraries(test_net PRIVATE pthread)
endif()
bb_add_test(test_activation core test_activation.c)
add_dependencies(test_activation bb_test_child blueberry-launcher)
target_compile_definitions(test_activation PRIVATE BB_TEST_WORK_DIR="${CMAKE_BINARY_DIR}/test-work"
  BB_TEST_CHILD_PATH="$<TARGET_FILE:bb_test_child>" BB_TEST_LAUNCHER_PATH="$<TARGET_FILE:blueberry-launcher>")
bb_add_test(test_trust_gate core test_trust_gate.c)
# CR-002 r2: B REQ-6 cancel by id; CR-C-05 long paths + B REQ-7 refusal reasons
bb_add_test(test_jobs_cancel_id core test_jobs_cancel_id.c)
bb_add_test(test_longpath core test_longpath.c)
target_compile_definitions(test_longpath PRIVATE BB_TEST_WORK_DIR="${CMAKE_BINARY_DIR}/test-work")
# Phase 02 final composition: CR-003 r2 §6 order, quarantine, restore ordering, REQ-9 context (one process per mode:
# the registry binding is process-wide)
bb_add_test(test_app_compose core test_app_compose.c)
target_compile_definitions(test_app_compose PRIVATE BB_TEST_WORK_DIR="${CMAKE_BINARY_DIR}/test-work"
  BB_REAL_STORAGE=$<BOOL:${BB_STORAGE_REAL}> BB_REAL_PACKAGES=$<BOOL:${BB_PACKAGES_REAL}>)
add_test(NAME test_app_compose_real COMMAND test_app_compose compose)
add_test(NAME test_app_quarantine COMMAND test_app_compose quarantine)
set_tests_properties(test_app_compose_real test_app_quarantine PROPERTIES LABELS core TIMEOUT 120)
bb_add_test(test_ui_context core test_ui_context.c)
target_compile_definitions(test_ui_context PRIVATE BB_REAL_UI=$<BOOL:${BB_UI_NATIVE}>)
# PH03 CR-D1 (N-13) through the composition root (A-CORE)
bb_add_test(test_app_n13 core test_app_n13.c)
target_compile_definitions(test_app_n13 PRIVATE BB_TEST_WORK_DIR="${CMAKE_BINARY_DIR}/test-work"
  BB_REAL_PACKAGES=$<AND:$<BOOL:${BB_STORAGE_REAL}>,$<BOOL:${BB_PACKAGES_REAL}>>)
# PH03-INT01 INT4: registry recovery controller through the composition root (A-CORE; disposable profiles only)
bb_add_test(test_app_recovery core test_app_recovery.c)
target_include_directories(test_app_recovery PRIVATE ${CMAKE_SOURCE_DIR}/src/app)
target_compile_definitions(test_app_recovery PRIVATE BB_TEST_WORK_DIR="${CMAKE_BINARY_DIR}/test-work"
  BB_REAL_PACKAGES=$<AND:$<BOOL:${BB_STORAGE_REAL}>,$<BOOL:${BB_PACKAGES_REAL}>>)
set_tests_properties(test_app_recovery PROPERTIES TIMEOUT 120)

# BB-CORE-RA01: shared heavy-job resource admission (RA-1) + per-module running slots (RA-2), deterministic (injected
# OS memory probe, gated jobs)
bb_add_test(test_admission core test_admission.c)
