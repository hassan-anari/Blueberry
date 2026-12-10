# PH06-I-QA01 (QA-owned): build qa_pm_probe against the REAL package manager of the UNCHANGED root build.
#   cmake -S . -B build-qapm -G Ninja -DBB_FETCH_DEPS=ON -DBB_BUILD_TESTS=ON \
#         -DCMAKE_PROJECT_blueberry_INCLUDE=$PWD/qa/phase06/subtitle/host/qa_pm_inject.cmake
#   cmake --build build-qapm --target qa_pm_probe
# CMAKE_PROJECT_<name>_INCLUDE runs right after the root project(); the target is defined in a deferred call after the
# whole root directory has been processed, so no root/A-CORE/D-PACKAGES file is edited.
cmake_language(EVAL CODE "cmake_language(DEFER DIRECTORY [[${CMAKE_SOURCE_DIR}]] CALL include [[${CMAKE_CURRENT_LIST_DIR}/qa_pm_target.cmake]])")
