# PH09-REL-I01 (release engineering). test_rel_inapp_update: a TEST-TRUST executable (like tests/packages suites:
# bb_packages_testtrust, fixed-seed "test-*" keys) that drives the existing core update manager against controlled
# release fixtures generated from REAL built bundles. It needs those bundles as arguments, so it is NOT a CTest case;
# .github/workflows/phase09-release.yml builds and runs it. Never staged, never shipped (F-04).
if(NOT TARGET bb_packages_testtrust)
  return()
endif()
add_executable(test_rel_inapp_update test_rel_inapp_update.c ${CMAKE_SOURCE_DIR}/tests/packages/pkg_fixture.c
  ${CMAKE_SOURCE_DIR}/src/app/bbf_pkg_gate.c)
target_link_libraries(test_rel_inapp_update PRIVATE bb_packages_testtrust bbf_core bb_dep_cjson bb_dep_miniz bb_dep_monocypher)
target_compile_definitions(test_rel_inapp_update PRIVATE ${BB_PKG_TEST_DEFS})
target_include_directories(test_rel_inapp_update PRIVATE ${CMAKE_SOURCE_DIR}/tests/contract ${CMAKE_SOURCE_DIR}/src/packages
  ${CMAKE_SOURCE_DIR}/src/update ${CMAKE_SOURCE_DIR}/tests/packages)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(test_rel_inapp_update PRIVATE -Wall -Wextra -Wno-unused-parameter $<$<BOOL:${BB_WERROR}>:-Werror>)
endif()
if(WIN32)
  target_link_libraries(test_rel_inapp_update PRIVATE ws2_32)
endif()

# PH09-REL-INT01: optional packages through the existing package manager on an INSTALLED test-trust core (reused
# accepted Director kit); arguments are the scenario's data root and the kit, so not a CTest case. Never staged/shipped.
# BB-PRODUCT-INT06: + the product's optional Semantic installer (sem mode: U10 install/removal on the installed core)
add_executable(test_rel_unified_pkg test_rel_unified_pkg.c ${CMAKE_SOURCE_DIR}/src/app/bbf_pkg_gate.c
  ${CMAKE_SOURCE_DIR}/engines/semantic/activation/bbsem_install.c ${CMAKE_SOURCE_DIR}/engines/semantic/activation/bbsem_act.c)
target_link_libraries(test_rel_unified_pkg PRIVATE bb_packages_testtrust bbf_core bb_dep_cjson)
target_include_directories(test_rel_unified_pkg PRIVATE ${CMAKE_SOURCE_DIR}/src/packages ${CMAKE_SOURCE_DIR}/engines/semantic/activation)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(test_rel_unified_pkg PRIVATE -Wall -Wextra -Wno-unused-parameter $<$<BOOL:${BB_WERROR}>:-Werror>)
endif()
if(WIN32)
  target_link_libraries(test_rel_unified_pkg PRIVATE shell32)
endif()
