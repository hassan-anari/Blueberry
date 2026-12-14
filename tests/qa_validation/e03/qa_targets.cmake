# VALIDATION COPY (A-CORE, PH03-A03) of the PH03-E03 independent suites from PR #41 @ f1b69b9 - see README.md.
# Original header: PH03-E03 independent N-12 / N-13 suites (QA-owned). Built like D's suites: test-trust package library (fixture keys),
# D's fixture code and A's gate adapter compiled in unchanged, the REAL host (bbf_core) and the module DLL variants.
if(NOT TARGET bb_packages_testtrust OR NOT TARGET bb_test_module)
  message(STATUS "qa-native-activation validation copy: test-trust package library not available (BB_FETCH_DEPS=OFF): suites not built")
  return()
endif()
set(_qa_dir ${CMAKE_CURRENT_LIST_DIR})
set(_pkgt ${CMAKE_SOURCE_DIR}/tests/packages)
function(qa_val_test name)
  list(TRANSFORM ARGN PREPEND ${_qa_dir}/)
  add_executable(${name} ${ARGN} ${_pkgt}/pkg_fixture.c ${CMAKE_SOURCE_DIR}/src/app/bbf_pkg_gate.c)
  target_link_libraries(${name} PRIVATE bb_packages_testtrust bbf_core bb_dep_cjson bb_dep_miniz bb_dep_monocypher)
  target_compile_definitions(${name} PRIVATE ${BB_PKG_TEST_DEFS}
    BB_N13_FIXTURES="${CMAKE_SOURCE_DIR}/tests/fixtures/packages/n13"
    BB_TEST_MODULE_PATH="$<TARGET_FILE:bb_test_module>" BB_TEST_MODULE_FILE="$<TARGET_FILE_NAME:bb_test_module>"
    BB_TEST_MODULE_SMALL="$<TARGET_FILE:bb_test_module_small>" BB_TEST_MODULE_SWAP="$<TARGET_FILE:bb_test_module_swap>")
  target_include_directories(${name} PRIVATE ${CMAKE_SOURCE_DIR}/tests/contract ${CMAKE_SOURCE_DIR}/src/packages ${_pkgt})
  if(TARGET bbf_sqlite3)
    target_link_libraries(${name} PRIVATE bbf_sqlite3)
    target_compile_definitions(${name} PRIVATE BB_N13_SQLITE=1)
  endif()
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${name} PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation $<$<BOOL:${BB_WERROR}>:-Werror>)
  endif()
  if(WIN32)
    target_link_libraries(${name} PRIVATE ws2_32)
  endif()
  add_dependencies(${name} bb_test_module bb_test_module_small bb_test_module_swap)
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES LABELS "qa_native_validation;packages" TIMEOUT 300)
endfunction()
qa_val_test(qa_e03_n12_validation qa_e03_n12.c qa_e03_common.c)
qa_val_test(qa_e03_n13_validation qa_e03_n13.c qa_e03_common.c)
