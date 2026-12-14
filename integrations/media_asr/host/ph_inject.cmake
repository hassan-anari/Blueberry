# PH06-GH02: adds the product-host Media->PCM->ASR driver (ph_e2e) to the ROOT build without editing any shared CMake
# file (same mechanism as engines/media/tests/pkg_import/inject.cmake). CI only:
#   cmake -S . -B build-ph -DBB_FETCH_DEPS=ON -DBB_BUILD_TESTS=ON -DCMAKE_PROJECT_INCLUDE=<this file> ...
#   cmake --build build-ph --target ph_e2e
# Links the REAL package manager (test-trust library: engineering keys only), the REAL trust gate and the REAL host.
function(_ph06_gh02_targets)
  if(NOT TARGET bb_packages_testtrust)
    message(WARNING "PH06-GH02: bb_packages_testtrust not available (BB_FETCH_DEPS=OFF?): ph_e2e not built")
    return()
  endif()
  set(_i ${CMAKE_SOURCE_DIR}/integrations/media_asr)
  add_executable(ph_e2e EXCLUDE_FROM_ALL
    ${_i}/host/ph_e2e.c ${_i}/host/bb_mt_reader.c ${_i}/src/bb_media_pcm.c
    ${CMAKE_SOURCE_DIR}/tests/packages/pkg_fixture.c ${CMAKE_SOURCE_DIR}/src/app/bbf_pkg_gate.c)
  target_link_libraries(ph_e2e PRIVATE bb_packages_testtrust bbf_core bb_dep_cjson bb_dep_miniz bb_dep_monocypher)
  target_compile_definitions(ph_e2e PRIVATE ${BB_PKG_TEST_DEFS})
  target_include_directories(ph_e2e PRIVATE ${_i}/include ${_i}/host ${CMAKE_SOURCE_DIR}/src/core ${CMAKE_SOURCE_DIR}/tests/contract
    ${CMAKE_SOURCE_DIR}/src/packages ${CMAKE_SOURCE_DIR}/src/update ${CMAKE_SOURCE_DIR}/tests/packages
    ${CMAKE_SOURCE_DIR}/contracts/v1/native)
  if(WIN32)
    target_link_libraries(ph_e2e PRIVATE ws2_32 psapi)
  endif()
endfunction()
get_property(_ph06_gh02_deferred GLOBAL PROPERTY PH06_GH02_DEFERRED)
if(NOT _ph06_gh02_deferred)
  set_property(GLOBAL PROPERTY PH06_GH02_DEFERRED ON)
  cmake_language(DEFER DIRECTORY ${CMAKE_SOURCE_DIR} CALL _ph06_gh02_targets)
endif()
