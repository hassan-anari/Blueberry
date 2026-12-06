# Optional GPU backend evaluation: raylib + R3D, pinned. Built only with -DD3_BUILD_R3D=ON (never part of Core).
# R3D v0.11.0 (Zlib) = 86303391c92e32418181a8133848a15ba02f060d, vendored raylib c1ab645ca298a2801097931d1079b10ff7eb9df8 (Zlib).
# Assimp is disabled: geometry comes from Blueberry's own GLB/procedural pipeline.
# Local patch: v0.11.0 does not compile with R3D_SUPPORT_ASSIMP=OFF (src/r3d_model.c misses <stddef.h>/<string.h>);
# the workflow prepends the two includes (patches/r3d_v0.11.0_no_assimp.patch).
set(R3D_RAYLIB_VENDORED ON CACHE BOOL "" FORCE)
set(R3D_SUPPORT_ASSIMP OFF CACHE BOOL "" FORCE)
set(R3D_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(R3D_WARNINGS_AS_ERRORS OFF CACHE BOOL "" FORCE)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(${D3_R3D_DIR} ${CMAKE_BINARY_DIR}/r3d EXCLUDE_FROM_ALL)
add_executable(bb3d_r3d_probe bb3d_r3d_probe.c)
set_target_properties(bb3d_r3d_probe PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
target_include_directories(bb3d_r3d_probe PRIVATE ${D3_R3D_DIR}/include ${D3_R3D_DIR}/external/raylib/src)
target_link_libraries(bb3d_r3d_probe PRIVATE bb3d_core r3d raylib)
