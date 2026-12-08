# Owner: D-PACKAGES.
#   test_pkg_production : links the PRODUCTION bb_packages through bbf_app (bb_add_test), like the shipped binary.
#   everything else     : links bb_packages_testtrust (fixture keys) + Monocypher/miniz for test-time signing and
#                         archive building. These executables never link bbf_app, so the production library and the
#                         test-trust library are never in one binary.
if(NOT TARGET bb_packages_testtrust)
  # BB_FETCH_DEPS=OFF: only the fail-closed stub exists; prove it links (production path through bbf_app) and refuses
  bb_add_test(test_pkg_stub packages stub_pkg_contract.c)   # not matched by the test_pkg_* glob of real builds
  return()
endif()
bb_add_test(test_pkg_production packages test_pkg_production.c)
target_include_directories(test_pkg_production PRIVATE ${CMAKE_SOURCE_DIR}/src/packages)
target_link_libraries(test_pkg_production PRIVATE bb_dep_cjson)

# F-04: production artifacts contain no fixture-trust code (string scan of the archive and the staged executable)
add_test(NAME test_pkg_f04_artifacts COMMAND ${CMAKE_COMMAND} -DPROD_LIB=$<TARGET_FILE:bb_packages>
  -DTEST_LIB=$<TARGET_FILE:bb_packages_testtrust> -DEXE=$<TARGET_FILE:blueberry>
  -P ${CMAKE_CURRENT_SOURCE_DIR}/check_production_artifacts.cmake)
set_tests_properties(test_pkg_f04_artifacts PROPERTIES LABELS "packages" TIMEOUT 60)

function(bb_pkg_test name)
  # the public trust-gate adapter is A's source (src/app/bbf_pkg_gate.c), compiled in unchanged: linking bbf_app would
  # pull the PRODUCTION package library into a test-trust binary (never both in one binary).
  add_executable(${name} ${ARGN} pkg_fixture.c ${CMAKE_SOURCE_DIR}/src/app/bbf_pkg_gate.c)
  target_link_libraries(${name} PRIVATE bb_packages_testtrust bbf_core bb_dep_cjson bb_dep_miniz bb_dep_monocypher)
  target_include_directories(${name} PRIVATE ${CMAKE_SOURCE_DIR}/tests/contract ${CMAKE_SOURCE_DIR}/src/packages
                             ${CMAKE_SOURCE_DIR}/src/update ${CMAKE_CURRENT_SOURCE_DIR})
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${name} PRIVATE -Wall -Wextra -Wno-unused-parameter $<$<BOOL:${BB_WERROR}>:-Werror>)
  endif()
  if(BB_FAULT_INJECTION)
    target_compile_definitions(${name} PRIVATE BBF_FAULT_INJECTION=1)
  endif()
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES LABELS "packages" TIMEOUT 120)
endfunction()
file(GLOB _pkg_tests ${CMAKE_CURRENT_SOURCE_DIR}/test_pkg_*.c ${CMAKE_CURRENT_SOURCE_DIR}/test_upd_*.c)
foreach(_t ${_pkg_tests})
  get_filename_component(_n ${_t} NAME_WE)
  if(NOT _n STREQUAL "test_pkg_production")
    bb_pkg_test(${_n} ${_t})
  endif()
endforeach()
# PKGREG adapter against the TEST-ONLY bbf_pkgreg fixture (FIXTURE evidence; real registry acceptance needs C's
# implementation). Same helper, different library: bb_packages_testtrust_pkgreg + pkgreg_fixture.c.
add_executable(test_reg_pkgreg test_reg_pkgreg.c pkg_fixture.c pkgreg_fixture.c ${CMAKE_SOURCE_DIR}/src/app/bbf_pkg_gate.c)
target_link_libraries(test_reg_pkgreg PRIVATE bb_packages_testtrust_pkgreg bbf_core bb_dep_cjson bb_dep_miniz bb_dep_monocypher)
target_include_directories(test_reg_pkgreg PRIVATE ${CMAKE_SOURCE_DIR}/tests/contract ${CMAKE_SOURCE_DIR}/src/packages
                           ${CMAKE_SOURCE_DIR}/src/update ${CMAKE_CURRENT_SOURCE_DIR})
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(test_reg_pkgreg PRIVATE -Wall -Wextra -Wno-unused-parameter $<$<BOOL:${BB_WERROR}>:-Werror>)
endif()
add_test(NAME test_reg_pkgreg COMMAND test_reg_pkgreg)
set_tests_properties(test_reg_pkgreg PROPERTIES LABELS "packages" TIMEOUT 120)
if(WIN32 AND TARGET test_pkg_net)
  target_link_libraries(test_pkg_net PRIVATE ws2_32)
endif()
