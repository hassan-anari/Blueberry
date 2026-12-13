# tests/acceptance — E-QA independent acceptance suite (owner E-QA). Picked up by the root build when present.
# Exit codes: 0 PASS, 1 FAIL, 79 BLOCKED/OPEN -> CTest "Skipped", never "Passed".
# Strict mode: once a suite's real implementation source exists in the tree, BLOCKED in that suite is a FAIL, so a
# delivered service can never regress into a silent skip (stub configuration guard).
find_package(Threads REQUIRED)
set(_src ${CMAKE_SOURCE_DIR}/src)
set(_qa_strict_qa_crypto   ${_src}/platform/bbf_threads.c)
set(_qa_strict_qa_platform ${_src}/platform/bbf_threads.c)
set(_qa_strict_qa_jobs     ${_src}/core/bbf_jobs.c)
set(_qa_strict_qa_host     ${_src}/core/bbf_host.c)
set(_qa_strict_qa_dll      ${_src}/core/bbf_host.c)
set(_qa_strict_qa_jobs_list ${_src}/core/bbf_jobs.c)
set(_qa_strict_qa_version  ${_src}/core/bbf_version.c)
set(_qa_strict_qa_cr002    ${_src}/platform/bbf_net.c)
set(_qa_strict_qa_cr003    ${_src}/platform/bbf_net.c)
set(_qa_strict_qa_ph03_core ${_src}/net/bbf_api.c)   # PH03 core/network (PR #36)
set(_qa_strict_qa_ph03_delta ${_src}/net/bbf_api.c)  # PH03-E01-DELTA (R-1)
set(_qa_suites qa_abi qa_crypto qa_net_policy qa_platform qa_jobs qa_jobs_list qa_version qa_host qa_dll qa_storage qa_settings qa_packages
  qa_ui qa_app qa_storage_mp qa_cr002 qa_cr003 qa_ph03_core qa_ph03_delta)
# configuration-aware strictness (PH02-CR-001): owners set these when their real implementation is compiled
set(_qa_cfg_qa_storage BB_STORAGE_REAL)
set(_qa_cfg_qa_settings BB_STORAGE_REAL)
set(_qa_cfg_qa_packages BB_PACKAGES_REAL)
set(_qa_cfg_qa_ui BB_UI_NATIVE)
# qa_storage_mp (two-process restore/downgrade exclusion) runs against the implementation only when the storage sources
# define bbf_store_restore; otherwise it reports BLOCKED "pending implementation acceptance" (never PASS, not strict).
set(_qa_have_storage_ext 0)
if(BB_STORAGE_REAL)
  file(GLOB _qa_stg_sources ${_src}/storage/*.c)
  foreach(_f ${_qa_stg_sources})
    file(STRINGS ${_f} _hit REGEX "^[ \t]*int[ \t]+bbf_store_restore[ \t]*\\(")
    if(_hit)
      set(_qa_have_storage_ext 1)
    endif()
  endforeach()
endif()
message(STATUS "E-QA: storage extension implementation for qa_storage_mp: ${_qa_have_storage_ext}")
foreach(s ${_qa_suites})
  bb_add_test(${s} acceptance ${CMAKE_CURRENT_SOURCE_DIR}/${s}.c)
  target_include_directories(${s} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(${s} PRIVATE Threads::Threads)
  target_compile_definitions(${s} PRIVATE QA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  if(s STREQUAL "qa_storage_mp" AND _qa_have_storage_ext)
    target_compile_definitions(${s} PRIVATE QA_HAVE_STORAGE_EXT=1)
  endif()
  if((s STREQUAL "qa_ph03_core" OR s STREQUAL "qa_ph03_delta") AND WIN32)
    target_link_libraries(${s} PRIVATE ws2_32 advapi32)
  endif()
  if(s STREQUAL "qa_cr003" AND WIN32)
    target_link_libraries(${s} PRIVATE ws2_32)
  endif()
  if(s STREQUAL "qa_cr002" AND EXISTS ${CMAKE_SOURCE_DIR}/include/bbf/bbf_net.h)
    target_compile_definitions(${s} PRIVATE QA_HAVE_CR002=1)
    if(WIN32)
      target_link_libraries(${s} PRIVATE ws2_32)
    endif()
  endif()
  if(NOT BB_FAULT_INJECTION)
    target_compile_definitions(${s} PRIVATE QA_NO_FAULT_INJECTION=1)
  endif()
  if(BB_ASSERTS)
    target_compile_definitions(${s} PRIVATE QA_ASSERTS=1)
  endif()
  if(DEFINED _qa_strict_${s} AND EXISTS ${_qa_strict_${s}})
    target_compile_definitions(${s} PRIVATE QA_STRICT=1)
  elseif(DEFINED _qa_cfg_${s})
    if(${${_qa_cfg_${s}}})
      target_compile_definitions(${s} PRIVATE QA_STRICT=1)
    endif()
  endif()
  set_tests_properties(${s} PROPERTIES SKIP_RETURN_CODE 79 TIMEOUT 180)
endforeach()
# E-REQ-A2-01: Ed25519 coverage keys on the build configuration, not on source presence. Real builds (Monocypher
# compiled in) must execute every vector; the stub configuration must answer exactly NOT_IMPLEMENTED.
if(TARGET bb_dep_monocypher)
  target_compile_definitions(qa_crypto PRIVATE QA_ED25519_REAL=1)
else()
  target_compile_definitions(qa_crypto PRIVATE QA_ED25519_STUB=1)
endif()
# PKG-10/PKG-11 (package acceptance on D's real build): fixture-signed imports need test-side Monocypher + miniz.
if(TARGET bb_dep_monocypher AND TARGET bb_dep_miniz)
  target_link_libraries(qa_packages PRIVATE bb_dep_monocypher bb_dep_miniz)
  target_compile_definitions(qa_packages PRIVATE QA_HAVE_PKG_SIGN=1)
endif()
# qa_packages_signed links D's TEST-ONLY trust library and never bbf_app (the production and test-trust libraries are
# never in one binary). qa_pkg_isolation scans the production artifacts for fixture-trust code (positive control on
# the test library).
if(TARGET bb_packages_testtrust AND TARGET bb_dep_monocypher AND TARGET bb_dep_miniz)
  add_executable(qa_packages_signed ${CMAKE_CURRENT_SOURCE_DIR}/qa_packages_signed.c)
  target_link_libraries(qa_packages_signed PRIVATE bb_packages_testtrust bbf_core bb_dep_monocypher bb_dep_miniz Threads::Threads)
  target_include_directories(qa_packages_signed PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/tests/contract)
  target_compile_definitions(qa_packages_signed PRIVATE QA_SOURCE_DIR="${CMAKE_SOURCE_DIR}" QA_STRICT=1)
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(qa_packages_signed PRIVATE -Wall -Wextra -Wno-unused-parameter $<$<BOOL:${BB_WERROR}>:-Werror>)
  endif()
  add_test(NAME qa_packages_signed COMMAND qa_packages_signed)
  set_tests_properties(qa_packages_signed PROPERTIES LABELS acceptance SKIP_RETURN_CODE 79 TIMEOUT 180)
  if(TARGET blueberry)
    add_test(NAME qa_pkg_isolation COMMAND ${CMAKE_COMMAND} -DPROD_LIB=$<TARGET_FILE:bb_packages>
      -DTEST_LIB=$<TARGET_FILE:bb_packages_testtrust> -DEXE=$<TARGET_FILE:blueberry> -P ${CMAKE_CURRENT_SOURCE_DIR}/qa_pkg_isolation.cmake)
    set_tests_properties(qa_pkg_isolation PROPERTIES LABELS acceptance TIMEOUT 60)
  endif()
endif()
if(TARGET bb_test_module)
  target_compile_definitions(qa_dll PRIVATE QA_TEST_MODULE_PATH="$<TARGET_FILE:bb_test_module>"
    QA_TEST_MODULE_FILE="$<TARGET_FILE_NAME:bb_test_module>")
  add_dependencies(qa_dll bb_test_module)
endif()

# E-QA combined real-registry acceptance (2026-12-08): D's test-trust library in the PKGREG configuration over C's REAL
# bbf_pkgreg + workspace pins. Built only when the tree holds both real implementations; otherwise reported BLOCKED
# (never silently absent, never a pass).
if(TARGET bb_packages_testtrust AND BB_STORAGE_REAL AND EXISTS ${CMAKE_SOURCE_DIR}/src/storage/bb_stg_pkgreg.c
   AND TARGET bb_dep_monocypher AND TARGET bb_dep_miniz AND TARGET bb_dep_cjson)
  add_executable(qa_registry_real ${CMAKE_CURRENT_SOURCE_DIR}/qa_registry_real.c)
  target_link_libraries(qa_registry_real PRIVATE bb_packages_testtrust bb_storage bbf_core bb_dep_monocypher bb_dep_miniz bb_dep_cjson Threads::Threads)
  target_include_directories(qa_registry_real PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/tests/contract ${CMAKE_SOURCE_DIR}/src/packages)
  target_compile_definitions(qa_registry_real PRIVATE QA_SOURCE_DIR="${CMAKE_SOURCE_DIR}" QA_STRICT=1 BBF_PKG_HAVE_STORAGE_EXT=1)
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(qa_registry_real PRIVATE -Wall -Wextra -Wno-unused-parameter $<$<BOOL:${BB_WERROR}>:-Werror>)
  endif()
  add_test(NAME qa_registry_real COMMAND qa_registry_real)
  set_tests_properties(qa_registry_real PROPERTIES LABELS acceptance SKIP_RETURN_CODE 79 TIMEOUT 300)
else()
  add_test(NAME qa_registry_real COMMAND ${CMAKE_COMMAND} -E echo
    "QA-SUMMARY suite=registry_real pass=0 fail=0 blocked=1 open=0 unavailable_by_config=0 verdict=BLOCKED (needs real storage bbf_pkgreg + D test-trust library in one tree)")
  set_tests_properties(qa_registry_real PROPERTIES LABELS acceptance SKIP_REGULAR_EXPRESSION "verdict=BLOCKED")
endif()

# E-QA G3 composition acceptance (2026-12-09, Phase 02 final candidate): bbf_app.h CR-004 / CR-003 r2 §6 through the
# public contract, one process per mode (the registry binding is process-wide). BLOCKED (exit 79) without the real
# C storage + real D packages, never PASS.
bb_add_test(qa_g3 acceptance ${CMAKE_CURRENT_SOURCE_DIR}/qa_g3.c)
set_tests_properties(qa_g3 PROPERTIES SKIP_RETURN_CODE 79)
target_include_directories(qa_g3 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(qa_g3 PRIVATE Threads::Threads)
target_compile_definitions(qa_g3 PRIVATE QA_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  QA_REAL_COMPOSE=$<AND:$<BOOL:${BB_STORAGE_REAL}>,$<BOOL:${BB_PACKAGES_REAL}>>)
set_tests_properties(qa_g3 PROPERTIES TIMEOUT 300)
