# Optional GPU renderer backend: raylib + R3D, pinned. Built only with -DD3_BUILD_R3D=ON (never part of Core or director_3d.dll).
# R3D v0.11.0 (Zlib) = 86303391c92e32418181a8133848a15ba02f060d, vendored raylib c1ab645ca298a2801097931d1079b10ff7eb9df8 (Zlib).
# Assimp is disabled: geometry comes from Blueberry's own procedural/GLB pipeline.
# Local patch: v0.11.0 does not compile with R3D_SUPPORT_ASSIMP=OFF (src/r3d_model.c misses <stddef.h>/<string.h>):
# patches/r3d_v0.11.0_no_assimp.patch (applied by the workflow before configuring).
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(R3D_RAYLIB_VENDORED ON CACHE BOOL "" FORCE)
set(R3D_SUPPORT_ASSIMP OFF CACHE BOOL "" FORCE)
set(R3D_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(R3D_WARNINGS_AS_ERRORS OFF CACHE BOOL "" FORCE)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SUPPORT_MODULE_RAUDIO OFF CACHE BOOL "" FORCE)     # no audio in a renderer backend
add_subdirectory(${D3_R3D_DIR} ${CMAKE_BINARY_DIR}/r3d EXCLUDE_FROM_ALL)
add_library(bb3d_gpu_r3d SHARED bb3d_gpu_r3d.c bb3d_gpu_precheck.c)
set_target_properties(bb3d_gpu_r3d PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON PREFIX "" C_VISIBILITY_PRESET hidden)
if(NOT WIN32)
  set_target_properties(bb3d_gpu_r3d PROPERTIES PREFIX "lib")
endif()
target_include_directories(bb3d_gpu_r3d PRIVATE ${D3_R3D_DIR}/include ${D3_R3D_DIR}/external/raylib/src)
target_link_libraries(bb3d_gpu_r3d PRIVATE bb3d_core r3d raylib)
if(WIN32)
  target_link_libraries(bb3d_gpu_r3d PRIVATE opengl32 gdi32)
endif()
add_custom_command(TARGET bb3d_gpu_r3d POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/gpu_stage
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:bb3d_gpu_r3d> ${CMAKE_BINARY_DIR}/gpu_stage/
  VERBATIM)
