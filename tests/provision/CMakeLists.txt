# PRV-R03: provisioning service tests. Like the D suites they link the TEST-trust package library and compile the
# service source directly (never bbf_app: the production and test-trust libraries are never in one binary).
add_executable(test_prov test_prov.c ${CMAKE_SOURCE_DIR}/tests/packages/pkg_fixture.c ${CMAKE_SOURCE_DIR}/src/provision/bb_provision.c)
target_link_libraries(test_prov PRIVATE bb_packages_testtrust bbf_core bb_dep_cjson bb_dep_miniz bb_dep_monocypher)
target_compile_definitions(test_prov PRIVATE ${BB_PKG_TEST_DEFS})
target_include_directories(test_prov PRIVATE ${CMAKE_SOURCE_DIR}/src/provision ${CMAKE_SOURCE_DIR}/src/packages ${CMAKE_SOURCE_DIR}/src/update ${CMAKE_SOURCE_DIR}/tests/packages
                           ${CMAKE_SOURCE_DIR}/tests/contract)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(test_prov PRIVATE -Wall -Wextra -Wno-unused-parameter $<$<BOOL:${BB_WERROR}>:-Werror>)
endif()
if(WIN32)
  target_link_libraries(test_prov PRIVATE ws2_32)
endif()
add_test(NAME test_prov COMMAND test_prov local)
set_tests_properties(test_prov PROPERTIES LABELS "provision" TIMEOUT 180)
add_test(NAME test_prov_updater COMMAND test_prov updater)   # D01: package/index releases are never an app update
set_tests_properties(test_prov_updater PROPERTIES LABELS "provision" TIMEOUT 120)
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
  add_test(NAME test_prov_fetch COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run_fetch.py $<TARGET_FILE:test_prov>)
  set_tests_properties(test_prov_fetch PROPERTIES LABELS "provision" TIMEOUT 300)
endif()
