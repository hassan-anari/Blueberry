# PH05-M-QA03: the probe links the REAL package manager in its test-trust build (bb_packages_testtrust), the REAL native host
# (bbf_core) and the REAL trust-gate adapter (src/app/bbf_pkg_gate.c, compiled in unchanged exactly as tests/packages does).
if(NOT TARGET bb_packages_testtrust)
  message(FATAL_ERROR "qa03_probe needs BB_FETCH_DEPS=ON and BB_BUILD_TESTS=ON (real package manager, test trust)")
endif()
add_executable(qa03_probe EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/qa03_probe.c" "${CMAKE_SOURCE_DIR}/src/app/bbf_pkg_gate.c")
set_target_properties(qa03_probe PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS ON)
target_include_directories(qa03_probe PRIVATE "${CMAKE_SOURCE_DIR}/src/packages")
target_link_libraries(qa03_probe PRIVATE bb_packages_testtrust bbf_core bb_dep_cjson)
if(WIN32)
  target_link_libraries(qa03_probe PRIVATE shell32)
endif()
