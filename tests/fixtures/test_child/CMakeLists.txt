# Test child process for activation/launcher tests (A-CORE, CR-002 D-08). Never staged (output outside stage/).
add_executable(bb_test_child bb_test_child.c)
bb_target_defaults(bb_test_child)
set_target_properties(bb_test_child PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test-modules)
