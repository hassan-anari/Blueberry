# Real package-manager import test for the subtitle@1 engineering packages (I-SUBTITLE, PH06-I01).
#
# Injected into the UNCHANGED root build (A-CORE owned) without editing it:
#   cmake -S . -B build-pkgimport -G Ninja -DCMAKE_BUILD_TYPE=Release -DBB_FETCH_DEPS=ON -DBB_BUILD_TESTS=ON \
#         -DBB_DEPS_DIR=<deps-cache> -DCMAKE_PROJECT_blueberry_INCLUDE=$PWD/engines/subtitle/tests/pkg_import/inject.cmake
#   cmake --build build-pkgimport --target bbsub_pkg_import
# CMAKE_PROJECT_<name>_INCLUDE runs right after the root project(); the target is defined by a deferred call that runs
# after the whole root directory (src/packages, tests/packages, ...) has been processed. (add_subdirectory of the root
# from a separate project is not possible: the root and tests use CMAKE_SOURCE_DIR.)
#
# BB_PKG_TEST_DEFS check (owner requirement): BB_PKG_TEST_DEFS is a CACHE INTERNAL list written by
# src/packages/CMakeLists.txt ONLY when the real package manager is configured (cJSON + miniz present, i.e.
# BB_FETCH_DEPS=ON). tests/packages applies it so sources that include pkg_internal.h agree with the library on
# BBF_PKG_REGISTRY_PKGREG / MEMBERSHIP / HAVE_STORAGE_EXT / HAVE_PIN_VERIFIED. It is NOT the trust injection: the test
# trust is BBF_PKG_TEST_TRUST=1, a PUBLIC definition of bb_packages_testtrust (BB_BUILD_TESTS=ON only). This test uses
# only the public bbf_pkg.h, so the macros cannot change its layout; it still (1) refuses to generate when
# bb_packages_testtrust, BBF_PKG_TEST_TRUST or BB_PKG_TEST_DEFS is missing (stub manager = no real import), (2) applies
# BB_PKG_TEST_DEFS exactly like tests/packages, and (3) records both in pkg_import_config.txt for the evidence.
# (the path is expanded now; arguments of a deferred call are otherwise expanded when it runs)
cmake_language(EVAL CODE "cmake_language(DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]] CALL include [[${CMAKE_CURRENT_LIST_DIR}/pkg_import.cmake]])")
