# PRV-R09 model preparation tests. Owner: PRV-R09.
#   test_prep_production  PRODUCTION bb_prep + bb_packages: seams refused, compiled-in recipes exact, nothing substituted
#   test_prep_fixture     bb_prep_testseam + bb_packages_testtrust through tests/prep/run_prep_tests.py (loopback fixture
#                         server, fixture recipes, host Python as the runtime seam). No weights, no external network.
if(NOT TARGET bb_prep OR NOT TARGET bb_prep_testseam)
  return()
endif()
add_executable(test_prep_production test_prep_production.c)
target_link_libraries(test_prep_production PRIVATE bb_prep bb_packages bbf_core bb_dep_cjson)
target_include_directories(test_prep_production PRIVATE ${CMAKE_SOURCE_DIR}/tests/contract)
add_test(NAME test_prep_production COMMAND test_prep_production)
set_tests_properties(test_prep_production PROPERTIES LABELS "prep" TIMEOUT 60)

# D02 A: the REAL composition publishes its bound data root to model preparation (production libraries, bbf_app)
bb_add_test(test_prep_binding packages test_prep_binding.c)
target_include_directories(test_prep_binding PRIVATE ${CMAKE_SOURCE_DIR}/src/app)
target_link_libraries(test_prep_binding PRIVATE bb_prep bb_dep_cjson)
set_tests_properties(test_prep_binding PROPERTIES LABELS "prep" TIMEOUT 120)

add_executable(test_prep_bin test_prep.c ${CMAKE_SOURCE_DIR}/tests/packages/pkg_fixture.c)
target_link_libraries(test_prep_bin PRIVATE bb_prep_testseam bb_packages_testtrust bbf_core bb_dep_cjson bb_dep_miniz bb_dep_monocypher)
target_compile_definitions(test_prep_bin PRIVATE ${BB_PKG_TEST_DEFS})
target_include_directories(test_prep_bin PRIVATE ${CMAKE_SOURCE_DIR}/tests/contract ${CMAKE_SOURCE_DIR}/src/packages
                           ${CMAKE_SOURCE_DIR}/tests/packages)
if(WIN32)
  target_link_libraries(test_prep_bin PRIVATE ws2_32)
endif()
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
  add_test(NAME test_prep_fixture COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_prep_tests.py
           $<TARGET_FILE:test_prep_bin> ${CMAKE_CURRENT_BINARY_DIR}/fixture-world)
  set_tests_properties(test_prep_fixture PROPERTIES LABELS "prep" TIMEOUT 300)
endif()
