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
