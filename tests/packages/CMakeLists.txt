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

# Every D suite is built twice (F-38, CR-003 D-4):
#   <name>            against bb_packages_testtrust: the tree's own backend (interim-json in D's tree; pkgreg over C's REAL
#                     storage in a combined C+D tree, where it is the real-registry evidence);
#   <name>_pkgreg_fx  against bb_packages_testtrust_pkgreg + the TEST-ONLY fixture tests/packages/pkgreg_fixture.c
#                     (bbf_pkgreg v1.3.0 + storage-extension emulation): FIXTURE evidence for the pkgreg/membership logic
#                     while C's v1.3.0 implementation is absent. Never production, never a second SQLite.
function(bb_pkg_test name lib defs)
  # the public trust-gate adapter is A's source (src/app/bbf_pkg_gate.c), compiled in unchanged: linking bbf_app would
  # pull the PRODUCTION package library into a test-trust binary (never both in one binary).
  add_executable(${name} ${ARGN} pkg_fixture.c ${CMAKE_SOURCE_DIR}/src/app/bbf_pkg_gate.c)
  target_link_libraries(${name} PRIVATE ${lib} bbf_core bb_dep_cjson bb_dep_miniz bb_dep_monocypher)
  target_compile_definitions(${name} PRIVATE ${defs})
  target_include_directories(${name} PRIVATE ${CMAKE_SOURCE_DIR}/tests/contract ${CMAKE_SOURCE_DIR}/src/packages
                             ${CMAKE_SOURCE_DIR}/src/update ${CMAKE_CURRENT_SOURCE_DIR})
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${name} PRIVATE -Wall -Wextra -Wno-unused-parameter $<$<BOOL:${BB_WERROR}>:-Werror>)
  endif()
  if(BB_FAULT_INJECTION)
    target_compile_definitions(${name} PRIVATE BBF_FAULT_INJECTION=1)
  endif()
  if(WIN32)
    target_link_libraries(${name} PRIVATE ws2_32)
  endif()
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES LABELS "packages" TIMEOUT 180)
endfunction()
set(_fx_defs BBF_PKG_REGISTRY_PKGREG=1 BBF_PKG_MEMBERSHIP=1 BBF_PKG_HAVE_STORAGE_EXT=1 BBF_PKG_HAVE_PIN_VERIFIED=1 BBF_PKG_TEST_REG_FIXTURE=1)
file(GLOB _pkg_tests ${CMAKE_CURRENT_SOURCE_DIR}/test_pkg_*.c ${CMAKE_CURRENT_SOURCE_DIR}/test_upd_*.c)
foreach(_t ${_pkg_tests})
  get_filename_component(_n ${_t} NAME_WE)
  if(_n STREQUAL "test_pkg_production")
    continue()
  endif()
  # test_pkg_cr003 needs the v1.3.0 storage symbols: fixture always; the tree's backend only when C implements them
  if(NOT _n STREQUAL "test_pkg_cr003" OR "BBF_PKG_MEMBERSHIP=1" IN_LIST BB_PKG_TEST_DEFS)
    bb_pkg_test(${_n} bb_packages_testtrust "${BB_PKG_TEST_DEFS}" ${_t})
  endif()
  bb_pkg_test(${_n}_pkgreg_fx bb_packages_testtrust_pkgreg "${_fx_defs}" ${_t} pkgreg_fixture.c)
endforeach()
# N-13 (Phase 03): historical registry fixtures are built at test time from exact prior schema text
# (tests/fixtures/packages/n13); SQLite is used ONLY by the test to write those fixtures (A's single bbf_sqlite3).
foreach(_n13 test_pkg_n13 test_pkg_n13_pkgreg_fx test_pkg_host_cr test_pkg_host_cr_pkgreg_fx test_pkg_setaside_crash test_pkg_setaside_crash_pkgreg_fx)
  if(TARGET ${_n13})
    target_compile_definitions(${_n13} PRIVATE BB_N13_FIXTURES="${CMAKE_SOURCE_DIR}/tests/fixtures/packages/n13")
    if(TARGET bbf_sqlite3)
      target_link_libraries(${_n13} PRIVATE bbf_sqlite3)
      target_compile_definitions(${_n13} PRIVATE BB_N13_SQLITE=1)
    endif()
  endif()
endforeach()
# N-12 (Phase 03): contract cross-check reads contracts/v1; host lifecycle uses A's existing test module (never staged)
foreach(_n12 test_pkg_native test_pkg_native_pkgreg_fx)
  if(TARGET ${_n12})
    target_compile_definitions(${_n12} PRIVATE BB_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
      BB_TEST_MODULE_PATH="$<TARGET_FILE:bb_test_module>" BB_TEST_MODULE_FILE="$<TARGET_FILE_NAME:bb_test_module>")
    add_dependencies(${_n12} bb_test_module)
  endif()
endforeach()
# G-3 (PH03-INT03): deterministic owner close-wait check = byte copy of the QA probe qa/phase03/cr002-interop/probes/
# qa_owner_close_wait.c at PR #75 head 9817c34 (unchanged; CW-1..3 hold the owner 300 ms after close starts; FAILs
# deterministically on the pre-fix bounded wait). Picked up by the test_pkg_*.c glob above in both registry backends.
# DEC-011 adapter suite (fixture backend only)
bb_pkg_test(test_reg_pkgreg bb_packages_testtrust_pkgreg "${_fx_defs}" test_reg_pkgreg.c pkgreg_fixture.c)
# PH03 host integration (A-CORE): CR-D1/D2/D3 through the real host, the real gate and real module DLL variants
foreach(_hc test_pkg_host_cr test_pkg_host_cr_pkgreg_fx)
  if(TARGET ${_hc})
    target_compile_definitions(${_hc} PRIVATE
      BB_TEST_MODULE_PATH="$<TARGET_FILE:bb_test_module>" BB_TEST_MODULE_FILE="$<TARGET_FILE_NAME:bb_test_module>"
      BB_TEST_MODULE_SMALL="$<TARGET_FILE:bb_test_module_small>" BB_TEST_MODULE_SMALL_FILE="$<TARGET_FILE_NAME:bb_test_module_small>"
      BB_TEST_MODULE_EXTRA="$<TARGET_FILE:bb_test_module_extra>" BB_TEST_MODULE_EXTRA_FILE="$<TARGET_FILE_NAME:bb_test_module_extra>"
      BB_TEST_MODULE_SWAP="$<TARGET_FILE:bb_test_module_swap>" BB_TEST_MODULE_SWAP_FILE="$<TARGET_FILE_NAME:bb_test_module_swap>")
    add_dependencies(${_hc} bb_test_module bb_test_module_small bb_test_module_extra bb_test_module_swap)
  endif()
endforeach()
# PH03-CR-002 I01: runtime/asset leases + host services through the real gate and host (test-only fixtures)
foreach(_c2 test_pkg_cr002_interop test_pkg_cr002_interop_pkgreg_fx)
  if(TARGET ${_c2})
    if(WIN32)
      set(_sfx ".dll")
    else()
      set(_sfx ".so")
    endif()
    target_compile_definitions(${_c2} PRIVATE BB_SOURCE_DIR="${CMAKE_SOURCE_DIR}" BB_DLL_SUFFIX="${_sfx}"
      BB_RT_A="$<TARGET_FILE:bbtestrt_a>" BB_RT_B="$<TARGET_FILE:bbtestrt_b>" BB_RT_A_CONFLICT="$<TARGET_FILE:bbtestrt_a_conflict>"
      BB_INTEROP_MOD="$<TARGET_FILE:bb_test_interop>" BB_INTEROP2_MOD="$<TARGET_FILE:bb_test_interop2>")
    add_dependencies(${_c2} bbtestrt_a bbtestrt_b bbtestrt_a_conflict bb_test_interop bb_test_interop2)
    set_tests_properties(${_c2} PROPERTIES LABELS "packages;interop" TIMEOUT 600)   # LC-05: 100 cycles (final I01)
  endif()
endforeach()
# PH03-CR-002 I01 (final): mechanism completion suite (CAN-02/06, VAL-06, TMP-03/06, LC-03/06/07, REC-01/02/03/05, close)
foreach(_c3 test_pkg_cr002_mech test_pkg_cr002_mech_pkgreg_fx)
  if(TARGET ${_c3})
    if(WIN32)
      set(_sfx ".dll")
    else()
      set(_sfx ".so")
    endif()
    target_include_directories(${_c3} PRIVATE ${CMAKE_SOURCE_DIR}/src/core)
    target_compile_definitions(${_c3} PRIVATE BB_SOURCE_DIR="${CMAKE_SOURCE_DIR}" BB_DLL_SUFFIX="${_sfx}"
      BB_RT_A="$<TARGET_FILE:bbtestrt_a>" BB_RT_B="$<TARGET_FILE:bbtestrt_b>" BB_RT_A_CONFLICT="$<TARGET_FILE:bbtestrt_a_conflict>"
      BB_RT_T="$<TARGET_FILE:bbtestrt_t>" BB_INTEROP_MOD="$<TARGET_FILE:bb_test_interop>" BB_INTEROP2_MOD="$<TARGET_FILE:bb_test_interop2>"
      BB_MEDIA_MOD="$<TARGET_FILE:bb_test_media>" BB_MEDIA64_MOD="$<TARGET_FILE:bb_test_media64>" BB_MEDIA72X_MOD="$<TARGET_FILE:bb_test_media72x>"
      BB_ENG_ALL_MOD="$<TARGET_FILE:bb_test_eng_all>" BB_ENG_NONE_MOD="$<TARGET_FILE:bb_test_eng_none>" BB_ENG_RULES_MOD="$<TARGET_FILE:bb_test_eng_rules>"
      BB_CR002_PROD_DIR="${CMAKE_BINARY_DIR}/cr002-prod-store")
    add_dependencies(${_c3} bbtestrt_a bbtestrt_b bbtestrt_a_conflict bbtestrt_t bb_test_interop bb_test_interop2
      bb_test_media bb_test_media64 bb_test_media72x bb_test_eng_all bb_test_eng_none bb_test_eng_rules)
    set_tests_properties(${_c3} PROPERTIES LABELS "packages;interop" TIMEOUT 600)
  endif()
endforeach()
# TMP-10: the PRODUCTION library refuses every lease from a store of test-signed packages (store written by
# test_pkg_cr002_mech, the tree-backend variant; never both libraries in one binary)
if(TARGET test_pkg_cr002_mech)
  bb_add_test(test_pkg_production_cr002 packages prod_cr002_leases.c)
  target_include_directories(test_pkg_production_cr002 PRIVATE ${CMAKE_SOURCE_DIR}/src/packages)
  target_link_libraries(test_pkg_production_cr002 PRIVATE bb_dep_cjson)
  target_compile_definitions(test_pkg_production_cr002 PRIVATE BB_CR002_PROD_DIR="${CMAKE_BINARY_DIR}/cr002-prod-store")
  set_tests_properties(test_pkg_cr002_mech PROPERTIES FIXTURES_SETUP cr002_prod_store)
  set_tests_properties(test_pkg_production_cr002 PROPERTIES FIXTURES_REQUIRED cr002_prod_store LABELS "packages;interop")
endif()
# PH03-CR-002 I01, ACCEPTANCE_MATRIX TMP-09: engine modules import no library-loading/search-path API (static check of
# the binaries' own import tables, tools/ci/check_engine_imports.py); the self-test proves the checker sees a real import
# (the suite executable maps modules through bbf_platform and therefore imports LoadLibraryExW / dlopen).
find_program(BB_PYTHON NAMES python3 python)
if(BB_PYTHON AND TARGET bb_test_interop AND TARGET test_pkg_cr002_interop)
  add_test(NAME test_engine_imports COMMAND ${BB_PYTHON} ${CMAKE_SOURCE_DIR}/tools/ci/check_engine_imports.py
    $<TARGET_FILE:bb_test_interop> $<TARGET_FILE:bb_test_interop2>)
  add_test(NAME test_engine_imports_selftest COMMAND ${BB_PYTHON} ${CMAKE_SOURCE_DIR}/tools/ci/check_engine_imports.py
    --expect-flagged $<TARGET_FILE:test_pkg_cr002_interop>)
  set_tests_properties(test_engine_imports test_engine_imports_selftest PROPERTIES LABELS "packages;interop" TIMEOUT 60)
endif()
