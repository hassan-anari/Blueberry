# Blueberry Phase 01R-B — 3D Director / cinematic previsualization feasibility spike.
# Not the product build. C99 everywhere; every third-party input is pinned and hash-checked (cmake/D3Deps.cmake).
cmake_minimum_required(VERSION 3.24)
project(blueberry_director3d C)

option(D3_BUILD_LAB "Build the interactive CUI Director Lab" ON)
option(D3_BUILD_R3D "Build the optional R3D (raylib) GPU renderer evaluation; needs D3_R3D_DIR = R3D v0.11.0 checkout" OFF)
set(D3_R3D_DIR "" CACHE PATH "R3D source checkout (with external/raylib submodule)")
set(D3_BUILD_INFO "local" CACHE STRING "build identifier embedded in the module")

include(FetchContent)
set(FETCHCONTENT_UPDATES_DISCONNECTED ON)
include(cmake/D3Deps.cmake)

set(D3_C99 C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  set(D3_WARN -Wall -Wextra -Wno-misleading-indentation -Wno-format-truncation -Wno-unused-function)
elseif(MSVC)
  set(D3_WARN /W3 /wd4996)
endif()

# ---------------------------------------------------------------- 3D core (scene spec, assets, CPU renderer, GLB, storyboard, adapters)
set(D3_CORE_SOURCES
  src/core/bb3d_json.c src/core/bb3d_sys.c src/core/bb3d_scene.c src/core/bb3d_mesh.c src/core/bb3d_assets.c
  src/core/bb3d_render.c src/core/bb3d_glb.c src/core/bb3d_story.c src/core/bb3d_revise.c src/core/bb3d_proc.c src/core/bb3d_adapters.c src/core/bb3d_material.c)
add_library(bb3d_core STATIC ${D3_CORE_SOURCES})
set_target_properties(bb3d_core PROPERTIES ${D3_C99} POSITION_INDEPENDENT_CODE ON)
target_include_directories(bb3d_core PUBLIC src/core ${D3_THIRD_PARTY_INCLUDE})
target_compile_options(bb3d_core PRIVATE ${D3_WARN})
if(NOT WIN32)
  target_compile_definitions(bb3d_core PUBLIC _POSIX_C_SOURCE=200809L)
  target_link_libraries(bb3d_core PUBLIC m)
else()
  target_link_libraries(bb3d_core PUBLIC psapi)
endif()

# ---------------------------------------------------------------- the optional, on-demand module: director_3d.dll
add_library(director_3d SHARED src/module/director_3d_module.c)
set_target_properties(director_3d PROPERTIES ${D3_C99} C_VISIBILITY_PRESET hidden PREFIX "")
if(NOT WIN32)
  set_target_properties(director_3d PROPERTIES PREFIX "lib")
endif()
target_compile_definitions(director_3d PRIVATE BB3D_BUILD_INFO="${D3_BUILD_INFO}")
target_compile_options(director_3d PRIVATE ${D3_WARN})
target_link_libraries(director_3d PRIVATE bb3d_core)

# ---------------------------------------------------------------- headless CLI (tests, measurements, exports, engine adapters)
add_executable(d3dtool tools/d3dtool.c)
set_target_properties(d3dtool PROPERTIES ${D3_C99})
target_compile_options(d3dtool PRIVATE ${D3_WARN})
target_link_libraries(d3dtool PRIVATE bb3d_core ${CMAKE_DL_LIBS})

# ---------------------------------------------------------------- GPU backend host driver (loads the optional backend at runtime; links only the CPU core)
add_executable(d3dgpu tools/d3dgpu.c)
set_target_properties(d3dgpu PROPERTIES ${D3_C99})
target_compile_options(d3dgpu PRIVATE ${D3_WARN})
target_link_libraries(d3dgpu PRIVATE bb3d_core ${CMAKE_DL_LIBS})

# ---------------------------------------------------------------- test double: incompatible GPU backend (CI fallback gate only; not staged)
add_library(bb3d_gpu_incompatible SHARED tests/gpu_backend_incompatible.c)
set_target_properties(bb3d_gpu_incompatible PROPERTIES ${D3_C99} PREFIX "" C_VISIBILITY_PRESET hidden)

# ---------------------------------------------------------------- Director Lab (CUI host; does NOT link the 3D core)
if(D3_BUILD_LAB)
  set(CUI_TEXT_SHAPING ON CACHE BOOL "" FORCE)
  set(CUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(CUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(cui GIT_REPOSITORY https://github.com/yappologistic/CUI.git GIT_TAG ${D3_CUI_COMMIT} UPDATE_DISCONNECTED ON)
  FetchContent_MakeAvailable(cui)
  add_executable(director_lab apps/director_lab.c)
  set_target_properties(director_lab PROPERTIES ${D3_C99})
  target_compile_options(director_lab PRIVATE ${D3_WARN})
  target_include_directories(director_lab PRIVATE src/core)
  target_link_libraries(director_lab PRIVATE cui::cui ${CMAKE_DL_LIBS})
  if(WIN32)
    target_link_libraries(director_lab PRIVATE psapi)
  endif()
  cui_app_target(director_lab)
endif()

# ---------------------------------------------------------------- optional GPU backend evaluation (never linked into Core / director_3d.dll)
if(D3_BUILD_R3D)
  add_subdirectory(gpu/r3d)
endif()
# optional GPU backend packaging: built into <build>/gpu_stage/ (artifact B), NOT into the base Lab folder, so the base
# Lab artifact always runs without it; the owner copies bb3d_gpu_r3d.dll next to director_lab.exe to install it.

# ---------------------------------------------------------------- portable staging folder
set(D3_STAGE ${CMAKE_BINARY_DIR}/stage/BlueberryDirectorLab)
add_custom_target(stage ALL
  COMMAND ${CMAKE_COMMAND} -E make_directory ${D3_STAGE}/scenes ${D3_STAGE}/fixtures ${D3_STAGE}/licenses ${D3_STAGE}/exports ${D3_STAGE}/locations ${D3_STAGE}/schemas ${D3_STAGE}/refs
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/scenes ${D3_STAGE}/scenes
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/fixtures ${D3_STAGE}/fixtures
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/package ${D3_STAGE}
  # photo-derived location layers + JSON Schema + public-domain multi-photo refs (owner photos are NEVER staged: refs/README explains)
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/locations ${D3_STAGE}/locations
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/schemas ${D3_STAGE}/schemas
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/refs ${D3_STAGE}/refs
  # optional material pack (base install); further packs are installed after the build (packs/INSTALLED)
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/packs/bb.materials.core ${D3_STAGE}/packs/bb.materials.core
  COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/package/packs_INSTALLED.txt ${D3_STAGE}/packs/INSTALLED
  COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/../../docs/phase01r/agent-b/PHOTO_TO_SCENE_AI_PROMPT.md ${D3_STAGE}/PHOTO_TO_SCENE_AI_PROMPT.md
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:d3dtool> $<TARGET_FILE:d3dgpu> $<TARGET_FILE:director_3d> ${D3_STAGE}/
  COMMAND ${CMAKE_COMMAND} -E copy ${D3_THIRD_PARTY_INCLUDE}/cgltf.h ${D3_STAGE}/licenses/cgltf.h.txt
  VERBATIM)
add_dependencies(stage d3dtool d3dgpu director_3d)
if(D3_BUILD_LAB)
  add_custom_command(TARGET stage POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:director_lab> ${D3_STAGE}/
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${D3_FONT_DIR} ${D3_STAGE}/fonts
    COMMAND ${CMAKE_COMMAND} -E copy ${cui_SOURCE_DIR}/LICENSE ${D3_STAGE}/licenses/CUI-LICENSE.txt
    COMMAND ${CMAKE_COMMAND} -E copy ${cui_SOURCE_DIR}/THIRD_PARTY.md ${D3_STAGE}/licenses/CUI-THIRD_PARTY.md
    VERBATIM)
  add_dependencies(stage director_lab)
endif()
