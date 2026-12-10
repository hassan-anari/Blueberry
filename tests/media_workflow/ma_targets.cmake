# PH06-MA-I01 test targets (included by cmake/BBEngMediaWorkflow.cmake when BB_BUILD_TESTS=ON).
bb_add_test(ma_core_test media_workflow ${CMAKE_SOURCE_DIR}/tests/media_workflow/ma_core_test.c)
target_include_directories(ma_core_test PRIVATE ${CMAKE_SOURCE_DIR}/src/ui)
target_link_libraries(ma_core_test PRIVATE bb_dep_cjson)
target_compile_definitions(ma_core_test PRIVATE MA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
set_tests_properties(ma_core_test PROPERTIES TIMEOUT 120)
