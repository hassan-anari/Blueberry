# PH05-M-QA02 (QA-owned): builds qa_delta_core against bb3d_core REBUILT from the unmodified tested source 757e2da
# (QA_REPO = a checkout of that revision). Declared rebuild for engine-internal APIs only; the DLLs it opens are the exact
# canonical ones. Nothing here is used to accept the engine build.
cmake_minimum_required(VERSION 3.24)
project(qa_director_delta C)
set(DIR_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(DIR_BUILD_R3D OFF CACHE BOOL "" FORCE)
add_subdirectory(${QA_REPO}/engines/director director)
add_executable(qa_delta_core qa_delta_core.c)
set_target_properties(qa_delta_core PROPERTIES C_STANDARD 99)
target_link_libraries(qa_delta_core PRIVATE bb3d_core psapi)
