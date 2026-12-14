# G-MEDIA: adds the package-import acceptance test to the ROOT build without editing any shared CMake file.
# Usage (CI only): cmake -S . -B build-pkg -DBB_FETCH_DEPS=ON -DCMAKE_PROJECT_INCLUDE=<this file> ...
#                  cmake --build build-pkg --target g_media_pkg_import
# Runs after project(); the target is declared at the end of the root directory, when bb_packages_testtrust exists.
function(_g_media_pkg_import_target)
  if(NOT TARGET bb_packages_testtrust)
    message(WARNING "G-MEDIA: bb_packages_testtrust not available (BB_FETCH_DEPS=OFF?): g_media_pkg_import not built")
    return()
  endif()
  set(_e ${CMAKE_SOURCE_DIR}/engines/media)
  add_executable(g_media_pkg_import EXCLUDE_FROM_ALL
    ${_e}/tests/pkg_import/g_media_pkg_import.c ${_e}/harness/bbm_host.c
    ${CMAKE_SOURCE_DIR}/tests/packages/pkg_fixture.c ${CMAKE_SOURCE_DIR}/src/app/bbf_pkg_gate.c)
  target_link_libraries(g_media_pkg_import PRIVATE bb_packages_testtrust bbf_core bb_dep_cjson bb_dep_miniz bb_dep_monocypher)
  target_compile_definitions(g_media_pkg_import PRIVATE ${BB_PKG_TEST_DEFS})
  target_include_directories(g_media_pkg_import PRIVATE ${CMAKE_SOURCE_DIR}/tests/contract ${CMAKE_SOURCE_DIR}/src/packages
    ${CMAKE_SOURCE_DIR}/src/update ${CMAKE_SOURCE_DIR}/tests/packages ${_e}/harness ${CMAKE_SOURCE_DIR}/contracts/v1/native)
  if(WIN32)
    target_link_libraries(g_media_pkg_import PRIVATE ws2_32 psapi)
  endif()
endfunction()
# CMAKE_PROJECT_INCLUDE runs after EVERY project() call (fetched dependencies have their own): defer only once.
get_property(_g_media_deferred GLOBAL PROPERTY G_MEDIA_PKG_IMPORT_DEFERRED)
if(NOT _g_media_deferred)
  set_property(GLOBAL PROPERTY G_MEDIA_PKG_IMPORT_DEFERRED ON)
  cmake_language(DEFER DIRECTORY ${CMAKE_SOURCE_DIR} CALL _g_media_pkg_import_target)
endif()
