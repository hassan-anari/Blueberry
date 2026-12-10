# Blueberry Phase 05 — native Director engine (PH05-M01). Optional engine; not part of the Core build and not enabled
# in the product. C99. Third-party inputs are pinned and SHA-256 verified (cmake/DirectorDeps.cmake).
#   bb3d_core        static: transferred PR #6 CPU renderer, materials, GLB + canonical scene, catalogue, engine
#   bb_director      the module DLL (exports bbf_module_entry only; director@1 through bbf_engine_v1)
#   dir_tests        contract / scene / catalogue / render / lifecycle / cancellation regressions (also loads the DLL)
#   dir_interact     interaction acceptance harness (picking, edits, redraw, viewport + vertical preview, reload, idle)
#   dir_gpu_harness  CPU<->GPU switching, fallback, bounded recovery, target lifecycle (optional backend loaded at runtime)
#   bb3d_gpu_r3d     optional GPU backend DLL (R3D v0.11.0 + raylib, -DDIR_BUILD_R3D=ON -DD3_R3D_DIR=<checkout>)
cmake_minimum_required(VERSION 3.24)
project(blueberry_director C)

option(DIR_BUILD_R3D "Build the optional R3D/raylib GPU backend (needs D3_R3D_DIR = pinned R3D v0.11.0 checkout)" OFF)
option(DIR_BUILD_TESTS "Build the Director test harnesses" ON)
set(D3_R3D_DIR "" CACHE PATH "R3D source checkout (with external/raylib submodule)")
set(DIR_BUILD_INFO "local" CACHE STRING "build identifier embedded in the module")
set(DIR_ENGINE_VERSION "0.6.0" CACHE STRING "bb.director module version (SemVer)")
# PH05-DS-I01 (engineering admission candidate, contracts/proposals/director_view_v1): declare director_view@1 in the
# descriptor, query() and the signed manifest. OFF reproduces 0.6.0 exactly; ON is only valid with a version > 0.6.0.
option(DIR_ADVERTISE_VIEW "Advertise director_view@1 (engineering admission candidate; needs DIR_ENGINE_VERSION > 0.6.0)" OFF)
if(DIR_ADVERTISE_VIEW AND DIR_ENGINE_VERSION VERSION_LESS_EQUAL "0.6.0")
  message(FATAL_ERROR "DIR_ADVERTISE_VIEW needs a new immutable identity (> 0.6.0); 0.6.0 is the accepted artifact and is never re-emitted")
endif()

get_filename_component(BB_REPO ${CMAKE_CURRENT_SOURCE_DIR}/../.. ABSOLUTE)
include(cmake/DirectorDeps.cmake)

set(DIR_GPU_RUNTIME_VERSION "0.7.0" CACHE STRING "PH05-M-GPU01: exact bb.director.gpu.r3d runtime version bound in the signed engine manifest")
# PH05-DS-I02: DIR_ADVERTISE_VIEW is the ONE director_view@1 switch (PH05-M-GPU01's DIR_ENGINEERING_VIEW is removed).
# Engine-side test hooks (GPU F4 diagnosis switches read from BB_DIR_GPU_DIAG) exist only with DIR_TEST_HOOKS=ON, which
# the canonical producer never sets.
option(DIR_TEST_HOOKS "Engine test/diagnosis hooks (never in a produced package)" OFF)
set(DIR_C99 C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  set(DIR_WARN -Wall -Wextra -Wno-misleading-indentation -Wno-format-truncation -Wno-unused-function -Wno-unused-parameter)
endif()

set(DIR_CORE_SOURCES
  src/core/bb3d_json.c src/core/bb3d_sys.c src/core/bb3d_scene.c src/core/bb3d_mesh.c src/core/bb3d_assets.c
  src/core/bb3d_render.c src/core/bb3d_glb.c src/core/bb3d_proc.c src/core/bb3d_material.c
  src/engine/dir_buf.c src/engine/dir_scene.c src/engine/dir_catalog.c src/engine/dir_assets.c src/engine/dir_render.c src/engine/dir_gpu.c src/engine/dir_gpu_rt.c)
add_library(bb3d_core STATIC ${DIR_CORE_SOURCES})
set_target_properties(bb3d_core PROPERTIES ${DIR_C99} POSITION_INDEPENDENT_CODE ON)
target_include_directories(bb3d_core PUBLIC src/core src/engine gpu ${D3_THIRD_PARTY_INCLUDE} ${BB_REPO}/include ${BB_REPO}/contracts/v1/native)
target_compile_options(bb3d_core PRIVATE ${DIR_WARN})
set(DIR_GPU_RUNTIME_MANIFEST_SHA256 "" CACHE STRING "PH05-DS-I02: exact runtime manifest SHA-256 the engine accepts (canonical producer: the accepted runtime package manifest f6de234c...82db); empty = version only (test identities)")
target_compile_definitions(bb3d_core PUBLIC DIR_GPU_RUNTIME_VERSION="${DIR_GPU_RUNTIME_VERSION}" DIR_GPU_RUNTIME_MANIFEST_SHA256="${DIR_GPU_RUNTIME_MANIFEST_SHA256}")
if(NOT WIN32)
  target_compile_definitions(bb3d_core PUBLIC _POSIX_C_SOURCE=200809L)
  target_link_libraries(bb3d_core PUBLIC m ${CMAKE_DL_LIBS} pthread)
else()
  # winpthreads linked statically (no libwinpthread-1.dll in the runtime closure); GPU host + harness threads only
  target_link_libraries(bb3d_core PUBLIC psapi -Wl,-Bstatic pthread -Wl,-Bdynamic)
endif()

# engine object compiled twice: into the DLL (exported entry) and into a static lib for in-process harnesses
add_library(bb_director SHARED src/engine/dir_engine.c src/engine/dir_view.c src/engine/dir_dllmain.c)
set_target_properties(bb_director PROPERTIES ${DIR_C99} C_VISIBILITY_PRESET hidden PREFIX "")
target_compile_definitions(bb_director PRIVATE BBF_BUILDING_MODULE DIR_BUILD_INFO="${DIR_BUILD_INFO}" DIR_ENGINE_VERSION="${DIR_ENGINE_VERSION}" $<$<BOOL:${DIR_ADVERTISE_VIEW}>:DIR_ADVERTISE_VIEW>)
target_compile_options(bb_director PRIVATE ${DIR_WARN})
target_link_libraries(bb_director PRIVATE bb3d_core)
if(DIR_TEST_HOOKS)
  target_compile_definitions(bb_director PRIVATE DIR_TEST_HOOKS=1)
endif()
add_library(bb_director_static STATIC src/engine/dir_engine.c src/engine/dir_view.c)
set_target_properties(bb_director_static PROPERTIES ${DIR_C99})
target_compile_definitions(bb_director_static PRIVATE DIR_BUILD_INFO="${DIR_BUILD_INFO}" DIR_ENGINE_VERSION="${DIR_ENGINE_VERSION}" $<$<BOOL:${DIR_ADVERTISE_VIEW}>:DIR_ADVERTISE_VIEW>)
target_compile_options(bb_director_static PRIVATE ${DIR_WARN})
target_link_libraries(bb_director_static PUBLIC bb3d_core)

# packaging helper (not staged): writes the describe() manifest that package.py signs as engine.manifest.json
add_executable(dir_describe tools/dir_describe.c)
set_target_properties(dir_describe PROPERTIES ${DIR_C99})
target_link_libraries(dir_describe PRIVATE bb_director_static)

if(DIR_BUILD_TESTS)
  foreach(t dir_tests dir_interact dir_gpu_harness dir_pkg_smoke dir_gpu_mem)
    add_executable(${t} tests/${t}.c tests/dir_testlib.c tests/dir_testdl.c)
    set_target_properties(${t} PROPERTIES ${DIR_C99})
    target_compile_options(${t} PRIVATE ${DIR_WARN})
    target_link_libraries(${t} PRIVATE bb_director_static)
    if(WIN32)
      target_link_libraries(${t} PRIVATE shell32)   # CommandLineToArgvW: UTF-8 argv for non-ASCII path tests (F1)
    endif()
  endforeach()
  # test doubles for the GPU backend boundary (never staged into a package)
  add_library(bb3d_gpu_incompatible SHARED gpu/gpu_backend_incompatible.c)
  set_target_properties(bb3d_gpu_incompatible PROPERTIES ${DIR_C99} PREFIX "" C_VISIBILITY_PRESET hidden)
  add_library(bb3d_gpu_fake SHARED tests/gpu_backend_fake.c)
  set_target_properties(bb3d_gpu_fake PROPERTIES ${DIR_C99} PREFIX "" C_VISIBILITY_PRESET hidden)
  target_link_libraries(bb3d_gpu_fake PRIVATE bb3d_core)
endif()

if(DIR_BUILD_R3D)
  add_subdirectory(gpu/r3d)
endif()
