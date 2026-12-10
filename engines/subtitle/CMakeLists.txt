# Blueberry Subtitle Engine (module "bb.subtitle", capability subtitle@1) — standalone build. Owner: I-SUBTITLE (engines/subtitle).
# Not part of the root build: the lightweight core never links FreeType/HarfBuzz/FriBidi. Target: Windows x64, MinGW-w64
# UCRT64 GCC (CI); Linux only for cheap local checks.
#
#   cmake -S engines/subtitle -B build-subtitle -G Ninja -DCMAKE_BUILD_TYPE=Release -DBB_TEXTDEPS_DIR=<prefix>
#
# BB_TEXTDEPS_DIR: prefix built by deps/build_textdeps.sh from the accepted PR #4 pins (zlib 1.3.1, FreeType 2.14.3,
# FriBidi 1.0.16, HarfBuzz 11.5.1, libass 0.17.4; static). Empty = system pkg-config (local development only).
# Inputs used unmodified: include/bbf/*.h (module ABI 1), contracts/v1/native/bbf_interop_v1.h (subtitle@1).
# Outputs:
#   bb_subtitle.dll            the module (exports only bbf_module_entry; imports only Windows system DLLs)
#   bb_subtitle_compositor     static library: the shared compositor (bbsc.h) for subtitle@1 and a future render@1
#   bbsub_harness(.exe)        engineering host + regression suite + timing/preview harness (never in the module package)
cmake_minimum_required(VERSION 3.24)
project(bb_subtitle_engine VERSION 1.1.0 LANGUAGES C)   # 1.1.0: PH06-IJ-ADOPT01 (native 1.5.0 asset services, private Rules semantic_rules, F7-R1, O1); 1.0.2: PH06-I02 F2-R1 (SRT literal "-->"); 1.0.1: PH06-I02 F1-F8 (new immutable engine package version per executable change)

set(BBS_REPO_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../.. CACHE PATH "repository root")
set(BB_TEXTDEPS_DIR "" CACHE PATH "static text stack prefix (deps/build_textdeps.sh)")
set(BBS_SOURCE_SHA "unknown" CACHE STRING "git SHA of the source tree (CI)")
set(BBS_DEPS_CACHE ${CMAKE_BINARY_DIR}/_deps CACHE PATH "download cache for cJSON")
option(BBS_WERROR "treat warnings as errors" ON)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# cJSON 1.7.18 — same archive + SHA-256 as the accepted core lock (cmake/BBDepsLock.cmake)
set(BBS_CJSON_URL "https://github.com/DaveGamble/cJSON/archive/refs/tags/v1.7.18.tar.gz")
set(BBS_CJSON_SHA256 3aa806844a03442c00769b83e99970be70fbef03735ff898f4811dd03b9f5ee5)
if(NOT EXISTS ${BBS_DEPS_CACHE}/cjson/.ok)
  file(DOWNLOAD ${BBS_CJSON_URL} ${BBS_DEPS_CACHE}/cjson.tar.gz EXPECTED_HASH SHA256=${BBS_CJSON_SHA256} TLS_VERIFY ON)
  file(ARCHIVE_EXTRACT INPUT ${BBS_DEPS_CACHE}/cjson.tar.gz DESTINATION ${BBS_DEPS_CACHE}/cjson)
  file(WRITE ${BBS_DEPS_CACHE}/cjson/.ok "${BBS_CJSON_SHA256}")
endif()
set(BBS_CJSON_DIR ${BBS_DEPS_CACHE}/cjson/cJSON-1.7.18)
add_library(bbs_cjson STATIC ${BBS_CJSON_DIR}/cJSON.c)
target_include_directories(bbs_cjson SYSTEM PUBLIC ${BBS_CJSON_DIR})
# cJSON.h marks its API __declspec(dllexport) on Windows unless CJSON_HIDE_SYMBOLS is set; without it every cJSON
# function leaked into the bb_subtitle.dll export table (found by the Windows export gate). PUBLIC: users must agree.
target_compile_definitions(bbs_cjson PUBLIC CJSON_HIDE_SYMBOLS)
set_target_properties(bbs_cjson PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)

find_package(PkgConfig REQUIRED)
if(BB_TEXTDEPS_DIR)
  set(ENV{PKG_CONFIG_PATH} "${BB_TEXTDEPS_DIR}/lib/pkgconfig")
  set(ENV{PKG_CONFIG_LIBDIR} "${BB_TEXTDEPS_DIR}/lib/pkgconfig")
endif()
pkg_check_modules(BBS_TXT REQUIRED harfbuzz freetype2 fribidi zlib)
pkg_check_modules(BBS_ASS REQUIRED libass)

if(BBS_WERROR)
  set(_bbs_werror -Werror)
endif()
set(_bbs_warn -Wall -Wextra ${_bbs_werror} -Wno-unused-parameter -Wshadow -Wstrict-prototypes -Wmissing-prototypes -Wno-format-truncation)

# ---------------------------------------------------------------- shared compositor (bbsc.h)
add_library(bb_subtitle_compositor STATIC
  src/compositor/bbsc_scene.c src/compositor/bbsc_render.c src/compositor/bbsc_template.c src/compositor/bbsc_text.c
  src/compositor/bbsc_png.c src/compositor/bbsc_util.c src/bbs_sha256.c)
target_include_directories(bb_subtitle_compositor PUBLIC src/compositor PRIVATE src ${BBS_TXT_STATIC_INCLUDE_DIRS} ${BBS_TXT_INCLUDE_DIRS})
target_compile_definitions(bb_subtitle_compositor PRIVATE FRIBIDI_LIB_STATIC)
# transferred feasibility code keeps its compact one-line "if (...) a; if (...) b;" style
target_compile_options(bb_subtitle_compositor PRIVATE ${_bbs_warn} -Wno-misleading-indentation)
target_link_libraries(bb_subtitle_compositor PUBLIC bbs_cjson)
set_target_properties(bb_subtitle_compositor PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)

# ---------------------------------------------------------------- private Semantic, Rules-only (PH06-IJ-ADOPT01)
# engines/semantic (PR #52 component, reviewed a308d232) compiled in its Rules-only variant: bbsem_model_none.c replaces
# the model provider, BBSEM_RULES_ONLY removes dynamic loading and process-memory counters (no new DLL import). The
# component sources are used as reviewed; its own warning set applies (not this engine's -Werror set).
set(BBS_SEM_DIR ${BBS_REPO_ROOT}/engines/semantic)
add_library(bbs_semantic_rules STATIC ${BBS_SEM_DIR}/src/bbsem_core.c ${BBS_SEM_DIR}/src/bbsem_input.c ${BBS_SEM_DIR}/src/bbsem_rules.c
  ${BBS_SEM_DIR}/src/bbsem_text.c ${BBS_SEM_DIR}/src/bbsem_sha256.c ${BBS_SEM_DIR}/src/bbsem_plat.c ${BBS_SEM_DIR}/src/bbsem_model_none.c)
target_include_directories(bbs_semantic_rules PUBLIC ${BBS_SEM_DIR}/include PRIVATE ${BBS_SEM_DIR}/src)
target_compile_definitions(bbs_semantic_rules PRIVATE BBSEM_RULES_ONLY)
target_compile_options(bbs_semantic_rules PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_link_libraries(bbs_semantic_rules PUBLIC bbs_cjson)
set_target_properties(bbs_semantic_rules PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
if(NOT WIN32)
  target_link_libraries(bbs_semantic_rules PUBLIC pthread)
endif()

# ---------------------------------------------------------------- module
add_library(bb_subtitle SHARED
  src/bbs_module.c src/bbs_json.c src/bbs_text.c src/bbs_model.c src/bbs_compose.c src/bbs_preview.c src/bbs_interchange.c src/bbs_fs.c
  src/bbs_resources.c src/bbs_assets.c src/bbs_semantic.c)
set_target_properties(bb_subtitle PROPERTIES PREFIX "" OUTPUT_NAME bb_subtitle C_VISIBILITY_PRESET hidden)
target_include_directories(bb_subtitle PRIVATE src ${BBS_REPO_ROOT}/include ${BBS_REPO_ROOT}/contracts/v1/native)
target_compile_options(bb_subtitle PRIVATE ${_bbs_warn})
target_compile_definitions(bb_subtitle PRIVATE BBS_SOURCE_SHA="${BBS_SOURCE_SHA}" BBS_VERSION="${PROJECT_VERSION}")
if(BB_TEXTDEPS_DIR)
  # static text stack (+ libstdc++ for HarfBuzz) linked into the DLL; no MinGW runtime DLLs
  target_link_libraries(bb_subtitle PRIVATE bb_subtitle_compositor bbs_semantic_rules ${BBS_TXT_STATIC_LDFLAGS})
else()
  target_link_libraries(bb_subtitle PRIVATE bb_subtitle_compositor bbs_semantic_rules ${BBS_TXT_LDFLAGS})
endif()
if(WIN32)
  target_link_options(bb_subtitle PRIVATE -static-libgcc -static -Wl,--no-undefined -Wl,--dynamicbase -Wl,--nxcompat -Wl,--high-entropy-va)
else()
  target_link_libraries(bb_subtitle PRIVATE m)
  target_link_options(bb_subtitle PRIVATE -Wl,--no-undefined)
endif()

# ---------------------------------------------------------------- engineering harness (host + tests + timing harness)
add_executable(bbsub_harness harness/bbsub_main.c harness/bbsub_host.c harness/bbsub_tests.c harness/bbsub_timing.c
  src/bbs_json.c src/bbs_text.c)
target_include_directories(bbsub_harness PRIVATE harness src ${BBS_REPO_ROOT}/include ${BBS_REPO_ROOT}/contracts/v1/native ${BBS_ASS_INCLUDE_DIRS})
target_compile_options(bbsub_harness PRIVATE ${_bbs_warn} -Wno-misleading-indentation)
target_compile_definitions(bbsub_harness PRIVATE BBS_SOURCE_SHA="${BBS_SOURCE_SHA}")
# the harness links the compositor statically for direct (in-process) determinism/seek/layout tests and libass for
# ASS export validation; the module under test is loaded dynamically through bbf_module_entry
if(BB_TEXTDEPS_DIR)
  target_link_libraries(bbsub_harness PRIVATE bb_subtitle_compositor bbs_semantic_rules ${BBS_ASS_STATIC_LDFLAGS} ${BBS_TXT_STATIC_LDFLAGS})
else()
  target_link_libraries(bbsub_harness PRIVATE bb_subtitle_compositor bbs_semantic_rules ${BBS_ASS_LDFLAGS} ${BBS_TXT_LDFLAGS})
endif()
if(WIN32)
  target_link_libraries(bbsub_harness PRIVATE psapi)
  target_link_options(bbsub_harness PRIVATE -static-libgcc -static)
else()
  target_link_libraries(bbsub_harness PRIVATE ${CMAKE_DL_LIBS} pthread m)
endif()
