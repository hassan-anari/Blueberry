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
# PH03 CR-D2 host-integration variants (A-CORE): same source, different entry behaviour; never staged
foreach(_v small:1 extra:2 swap:3)
  string(REPLACE ":" ";" _p ${_v})
  list(GET _p 0 _name)
  list(GET _p 1 _num)
  add_library(bb_test_module_${_name} SHARED bb_test_module.c)
  target_link_libraries(bb_test_module_${_name} PRIVATE bbf_headers)
  target_compile_definitions(bb_test_module_${_name} PRIVATE BB_TEST_MODULE_ENTRY=${_num})
  bb_target_defaults(bb_test_module_${_name})
  set_target_properties(bb_test_module_${_name} PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test-modules RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test-modules)
endforeach()
