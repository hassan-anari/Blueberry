# PH05-M-QA01 (QA-owned): builds qa_dir_gpu against bb3d_core REBUILT from the unmodified reviewed engine source, and the
# author's fake GPU backend test double (bb3d_gpu_fake). The exact canonical bb3d_gpu_r3d.dll is used at run time.
cmake_minimum_required(VERSION 3.24)
project(qa_director_gpu C)
set(DIR_BUILD_TESTS ON CACHE BOOL "" FORCE)
set(DIR_BUILD_R3D OFF CACHE BOOL "" FORCE)
add_subdirectory(${QA_REPO}/engines/director director)
add_executable(qa_dir_gpu qa_dir_gpu.c)
set_target_properties(qa_dir_gpu PROPERTIES C_STANDARD 99)
target_link_libraries(qa_dir_gpu PRIVATE bb3d_core psapi)
