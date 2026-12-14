# engines/semantic — PH06-J01 Persian subtitle semantic component (J-SEMANTIC). Standalone build, not part of the Core
# build. C99. Targets:
#   bbsem            static library (component-private interface include/bbsem.h) — PRODUCT variant: Rules only at
#                    runtime level; every executable runtime plugin is refused (PH06-J02 R5, D4 not adopted)
#   bbsem_eng        same sources with BBSEM_ENGINEERING_RUNTIME (loads runtime plugins) — engineering/test tools only
#   bbsem_testpins   BBSEM_TEST_PINS + BBSEM_ENGINEERING_RUNTIME (fake fixture model pins) — tests only, never shipped
#   bbsem_cli        engineering/test CLI (bbsem.exe), linked with bbsem_eng
#   bbsem_gate_probe product-variant probe: proves the product library refuses runtime plugins
#   bbsem_admission_probe(_eng) PH06-J-MODEL-INT01: product variant requires explicit resource admission (no 0 bypass)
#   bbsem_tests      component tests (fake provider)
#   bbss_fake        fake provider plugin (tests only)
#   bbss_ort         ONNX Runtime comparison plugin (TB-016 only; needs BBSEM_ORT_INCLUDE)
# The Tract provider plugin is built with cargo (providers/tract). cJSON 1.7.18 is fetched with the SHA-256 pinned in
# cmake/BBDepsLock.cmake (same lock as the Core build).
cmake_minimum_required(VERSION 3.24)
project(blueberry_semantic C)

set(BBSEM_ORT_INCLUDE "" CACHE PATH "onnxruntime include dir (TB-016 comparison plugin; optional)")
set(BBSEM_DEPS_DIR "${CMAKE_BINARY_DIR}/_deps" CACHE PATH "download cache")

include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/BBDepsLock.cmake)
set(_cj_tgz ${BBSEM_DEPS_DIR}/cjson-1.7.18.tar.gz)
if(NOT EXISTS ${_cj_tgz})
  file(DOWNLOAD ${BB_CJSON_URL} ${_cj_tgz} EXPECTED_HASH SHA256=${BB_CJSON_SHA256} TLS_VERIFY ON)
endif()
file(SHA256 ${_cj_tgz} _cj_sha)
if(NOT _cj_sha STREQUAL BB_CJSON_SHA256)
  message(FATAL_ERROR "cJSON archive hash mismatch")
endif()
if(NOT EXISTS ${BBSEM_DEPS_DIR}/cJSON-1.7.18/cJSON.c)
  file(ARCHIVE_EXTRACT INPUT ${_cj_tgz} DESTINATION ${BBSEM_DEPS_DIR})
endif()
set(CJ ${BBSEM_DEPS_DIR}/cJSON-1.7.18)

set(BBSEM_C99 C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  set(BBSEM_WARN -Wall -Wextra -Wno-unused-parameter)
endif()

add_library(bbsem_cjson STATIC ${CJ}/cJSON.c)
target_include_directories(bbsem_cjson SYSTEM PUBLIC ${CJ})
set_target_properties(bbsem_cjson PROPERTIES ${BBSEM_C99})

set(BBSEM_SRC src/bbsem_core.c src/bbsem_input.c src/bbsem_model.c src/bbsem_plat.c src/bbsem_rules.c src/bbsem_sha256.c
              src/bbsem_text.c src/bbsem_wordpiece.c)
function(bbsem_lib name)
  add_library(${name} STATIC ${BBSEM_SRC})
  target_include_directories(${name} PUBLIC include PRIVATE src ${CMAKE_CURRENT_LIST_DIR}/../../include)
  # PH06-J-MODEL01: Foundation 1.5.0 host-services route (header-only use of include/bbf/bbf_interop.h; no link)
  target_compile_definitions(${name} PRIVATE BBSEM_WITH_BBF_SERVICES)
  target_link_libraries(${name} PUBLIC bbsem_cjson)
  target_compile_options(${name} PRIVATE ${BBSEM_WARN})
  set_target_properties(${name} PROPERTIES ${BBSEM_C99})
  if(WIN32)
    target_link_libraries(${name} PUBLIC psapi)
  else()
    target_link_libraries(${name} PUBLIC dl pthread m)
  endif()
endfunction()
bbsem_lib(bbsem)
bbsem_lib(bbsem_eng)
target_compile_definitions(bbsem_eng PRIVATE BBSEM_ENGINEERING_RUNTIME)
bbsem_lib(bbsem_testpins)
target_compile_definitions(bbsem_testpins PRIVATE BBSEM_TEST_PINS BBSEM_ENGINEERING_RUNTIME)

# PH06-J-MODEL02 (#51 x #82 consolidation): the Rules-only variant compiled exactly as bb.subtitle compiles it (PR #51):
# bbsem_model_none.c replaces the model provider, BBSEM_RULES_ONLY removes dynamic loading and process-memory counters,
# no wordpiece, no Foundation services header. ci/rules_only_check.py verifies its objects reference no loader symbols.
add_library(bbsem_rules_only STATIC src/bbsem_core.c src/bbsem_input.c src/bbsem_rules.c src/bbsem_text.c src/bbsem_sha256.c
            src/bbsem_plat.c src/bbsem_model_none.c)
target_include_directories(bbsem_rules_only PUBLIC include PRIVATE src)
target_compile_definitions(bbsem_rules_only PRIVATE BBSEM_RULES_ONLY)
target_link_libraries(bbsem_rules_only PUBLIC bbsem_cjson)
target_compile_options(bbsem_rules_only PRIVATE ${BBSEM_WARN})
set_target_properties(bbsem_rules_only PROPERTIES ${BBSEM_C99})
if(NOT WIN32)
  target_link_libraries(bbsem_rules_only PUBLIC pthread m)
endif()
add_executable(bbsem_tests_rules_only tests/bbsem_tests.c)
set_target_properties(bbsem_tests_rules_only PROPERTIES ${BBSEM_C99})
target_link_libraries(bbsem_tests_rules_only PRIVATE bbsem_rules_only)
target_compile_definitions(bbsem_tests_rules_only PRIVATE BBSEM_TESTS_RULES_ONLY)
target_compile_options(bbsem_tests_rules_only PRIVATE ${BBSEM_WARN})
# Rules parity harness for the Rules-only library: the unchanged CLI; bbsem_wordpiece.c is compiled into the harness only
# (its tokenize command), never into bbsem_rules_only.
add_executable(bbsem_cli_rules_only tools/bbsem_cli.c src/bbsem_wordpiece.c)
set_target_properties(bbsem_cli_rules_only PROPERTIES OUTPUT_NAME bbsem_ro ${BBSEM_C99})
target_include_directories(bbsem_cli_rules_only PRIVATE src)
target_link_libraries(bbsem_cli_rules_only PRIVATE bbsem_rules_only)

add_executable(bbsem_cli tools/bbsem_cli.c)
set_target_properties(bbsem_cli PROPERTIES OUTPUT_NAME bbsem ${BBSEM_C99})
target_link_libraries(bbsem_cli PRIVATE bbsem_eng)

add_executable(bbsem_gate_probe tools/bbsem_gate_probe.c)
set_target_properties(bbsem_gate_probe PROPERTIES ${BBSEM_C99})
target_link_libraries(bbsem_gate_probe PRIVATE bbsem)
target_compile_options(bbsem_gate_probe PRIVATE ${BBSEM_WARN})
target_compile_options(bbsem_cli PRIVATE ${BBSEM_WARN})

# PH06-J-MODEL-INT01: explicit resource admission is mandatory in the product variant (no zero/default bypass)
add_executable(bbsem_admission_probe tools/bbsem_admission_probe.c)
set_target_properties(bbsem_admission_probe PROPERTIES ${BBSEM_C99})
target_link_libraries(bbsem_admission_probe PRIVATE bbsem)
target_compile_options(bbsem_admission_probe PRIVATE ${BBSEM_WARN})
add_executable(bbsem_admission_probe_eng tools/bbsem_admission_probe.c)
set_target_properties(bbsem_admission_probe_eng PROPERTIES ${BBSEM_C99})
target_link_libraries(bbsem_admission_probe_eng PRIVATE bbsem_eng)
target_compile_definitions(bbsem_admission_probe_eng PRIVATE BBSEM_ADMISSION_PROBE_ENG)
target_compile_options(bbsem_admission_probe_eng PRIVATE ${BBSEM_WARN})

add_executable(bbsem_tests tests/bbsem_tests.c)
set_target_properties(bbsem_tests PROPERTIES ${BBSEM_C99})
target_link_libraries(bbsem_tests PRIVATE bbsem_testpins)
target_compile_definitions(bbsem_tests PRIVATE BBSEM_TEST_PINS BBSEM_ENGINEERING_RUNTIME)  # tests compare against the pins of the library they link (bbsem_testpins: both; PH06-SEM-INT06 D4 static-runtime pins)
target_compile_options(bbsem_tests PRIVATE ${BBSEM_WARN})

add_library(bbss_fake SHARED tests/fake_plugin.c)
target_include_directories(bbss_fake PRIVATE include)
set_target_properties(bbss_fake PROPERTIES PREFIX "" ${BBSEM_C99})

if(BBSEM_ORT_INCLUDE)
  add_library(bbss_ort SHARED providers/ort/bbss_ort.c)
  target_include_directories(bbss_ort PRIVATE ${BBSEM_ORT_INCLUDE} include)
  set_target_properties(bbss_ort PROPERTIES PREFIX "" ${BBSEM_C99})
  if(NOT WIN32)
    target_link_libraries(bbss_ort PRIVATE dl)
  endif()
  # PH06-J-MODEL01: bounded ORT memory diagnosis probe (CI/engineering only; never packaged)
  add_executable(ort_mem_probe ci/ort_mem_probe.c)
  target_include_directories(ort_mem_probe PRIVATE ${BBSEM_ORT_INCLUDE})
  set_target_properties(ort_mem_probe PROPERTIES ${BBSEM_C99})
  if(WIN32)
    target_link_libraries(ort_mem_probe PRIVATE psapi)
  else()
    target_link_libraries(ort_mem_probe PRIVATE dl)
  endif()
endif()
