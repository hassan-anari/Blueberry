# PH06-MA-I01 test targets (included by cmake/BBEngMediaWorkflow.cmake when BB_BUILD_TESTS=ON).
bb_add_test(ma_core_test media_workflow ${CMAKE_SOURCE_DIR}/tests/media_workflow/ma_core_test.c)
target_include_directories(ma_core_test PRIVATE ${CMAKE_SOURCE_DIR}/src/ui)
target_link_libraries(ma_core_test PRIVATE bb_dep_cjson)
target_compile_definitions(ma_core_test PRIVATE MA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
set_tests_properties(ma_core_test PROPERTIES TIMEOUT 120)
# ma_func: functional suite over the real package manager / gate / host / storage and the product's own bb_media code
# (linked through bbf_app -> bb_ui). Needs the issued Windows x64 packages and fixtures: run by the CI workflow only.
add_executable(ma_func ${CMAKE_SOURCE_DIR}/tests/media_workflow/ma_func.c ${CMAKE_SOURCE_DIR}/tests/packages/pkg_fixture.c)
target_link_libraries(ma_func PRIVATE bbf_app bb_dep_cjson bb_dep_miniz bb_dep_monocypher)
target_compile_definitions(ma_func PRIVATE ${BB_PKG_TEST_DEFS})
target_include_directories(ma_func PRIVATE ${CMAKE_SOURCE_DIR}/src/ui ${CMAKE_SOURCE_DIR}/tests/contract ${CMAKE_SOURCE_DIR}/tests/packages
  ${CMAKE_SOURCE_DIR}/src/packages ${CMAKE_SOURCE_DIR}/src/update ${CMAKE_SOURCE_DIR}/src/core ${CMAKE_SOURCE_DIR}/contracts/v1/native)
if(WIN32)
  target_link_libraries(ma_func PRIVATE ws2_32 psapi)
endif()
target_compile_options(ma_core_test PRIVATE $<$<C_COMPILER_ID:GNU>:-Wno-format-truncation>)
target_compile_options(ma_func PRIVATE $<$<C_COMPILER_ID:GNU>:-Wno-format-truncation>)
