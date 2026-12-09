# Injectable test module (A-CORE). Never staged into an artifact (no install rules, output outside stage/).
add_library(bb_test_module_static STATIC bb_test_module.c)
target_link_libraries(bb_test_module_static PUBLIC bbf_headers)
bb_target_defaults(bb_test_module_static)
# DLL export seam: built and linked as a real shared library; loading through bbf_host is A1 (TB-003/004).
add_library(bb_test_module SHARED bb_test_module.c)
target_link_libraries(bb_test_module PRIVATE bbf_headers)
bb_target_defaults(bb_test_module)
set_target_properties(bb_test_module PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden
  LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test-modules RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test-modules)
