# Blueberry Phase 01R-D - Persian Subtitle Intelligence & Template Factory spike (C99). Not the product build.
#  libbbsi      : caption document, Persian text analysis, semantic providers, template engine, compositor, exports, catalog
#  bbsi         : CLI (analysis, render, template factory, catalog, exports, evaluation, benchmarks, MP4 export)
#  bbsi_tests   : synthetic contract tests
#  bb_subtitle_lab : CUI Subtitle Lab (optional, BBSI_WITH_LAB)
# Third-party: FreeType / FriBidi / HarfBuzz static libs from the PR #4 minimal FFmpeg build prefix (same pins),
# FFmpeg n8.1.4 shared libs (decode/encode/mux) from the same prefix, cJSON v1.7.18, CUI 0b8113f + PR #4 patches.
cmake_minimum_required(VERSION 3.24)
project(blueberry_phase01r_d C)

option(BBSI_WITH_LAB "Build the CUI Subtitle Lab" ON)
option(BBSI_WITH_FFMPEG "Link FFmpeg (video decode/encode) for MP4 export and video preview" ON)
set(BBSI_DEPS_PREFIX "" CACHE PATH "Prefix with lib/pkgconfig for freetype2, fribidi, harfbuzz (+ libav* when BBSI_WITH_FFMPEG)")
set(BBSI_CJSON_DIR "" CACHE PATH "Optional local cJSON source dir (else FetchContent v1.7.18)")

include(FetchContent)
set(FETCHCONTENT_UPDATES_DISCONNECTED ON)
set(BB_C99 C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

if(BBSI_CJSON_DIR)
  set(cjson_SOURCE_DIR ${BBSI_CJSON_DIR})
else()
  FetchContent_Declare(cjson GIT_REPOSITORY https://github.com/DaveGamble/cJSON.git GIT_TAG v1.7.18 GIT_SHALLOW ON SOURCE_SUBDIR _none_ UPDATE_DISCONNECTED ON)
  FetchContent_MakeAvailable(cjson)
endif()
add_library(bb_cjson STATIC ${cjson_SOURCE_DIR}/cJSON.c)
target_include_directories(bb_cjson PUBLIC ${cjson_SOURCE_DIR})
set_target_properties(bb_cjson PROPERTIES ${BB_C99})

find_package(PkgConfig REQUIRED)
if(BBSI_DEPS_PREFIX)
  set(ENV{PKG_CONFIG_PATH} "${BBSI_DEPS_PREFIX}/lib/pkgconfig")
  set(ENV{PKG_CONFIG_LIBDIR} "${BBSI_DEPS_PREFIX}/lib/pkgconfig")
endif()
pkg_check_modules(TXT REQUIRED IMPORTED_TARGET harfbuzz freetype2 fribidi)

add_library(bbsi STATIC src/fa_text.c src/doc.c src/semantic.c src/template.c src/render.c src/export.c src/catalog.c
  src/png.c src/bb_platform.c src/bb_sha256.c)
target_include_directories(bbsi PUBLIC include src)
target_compile_definitions(bbsi PRIVATE FRIBIDI_LIB_STATIC)
# static link: use the --static flag set from pkg-config
target_link_libraries(bbsi PUBLIC bb_cjson ${TXT_STATIC_LDFLAGS})
target_include_directories(bbsi PUBLIC ${TXT_INCLUDE_DIRS})
set_target_properties(bbsi PROPERTIES ${BB_C99})
if(WIN32)
  target_link_libraries(bbsi PUBLIC psapi)
else()
  target_link_libraries(bbsi PUBLIC dl pthread m)
endif()

set(BBSI_VIDEO_SRC)
if(BBSI_WITH_FFMPEG)
  pkg_check_modules(AV REQUIRED IMPORTED_TARGET libavformat libavcodec libswscale libswresample libavutil)
  add_library(bbsi_video STATIC src/video.c src/media_probe.c)
  target_include_directories(bbsi_video PUBLIC include src ${AV_INCLUDE_DIRS})
  target_link_libraries(bbsi_video PUBLIC bbsi PkgConfig::AV)
  target_compile_definitions(bbsi_video PUBLIC BBSI_HAVE_VIDEO=1)
  set_target_properties(bbsi_video PROPERTIES ${BB_C99})
endif()

add_executable(bbsi_cli tools/bbsi.c)
set_target_properties(bbsi_cli PROPERTIES ${BB_C99} OUTPUT_NAME bbsi)
target_link_libraries(bbsi_cli PRIVATE bbsi)
if(BBSI_WITH_FFMPEG)
  target_link_libraries(bbsi_cli PRIVATE bbsi_video)
endif()

add_executable(bbsi_tests tests/bbsi_tests.c)
set_target_properties(bbsi_tests PROPERTIES ${BB_C99})
target_link_libraries(bbsi_tests PRIVATE bbsi)

if(BBSI_WITH_LAB)
  set(CUI_TEXT_SHAPING ON CACHE BOOL "" FORCE)
  set(CUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(CUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  # CUI master 2026-12-03 + BB-CUI-001/002 (patches copied unchanged from PR #4 @ 0aa0039, patches/cui/)
  FetchContent_Declare(cui GIT_REPOSITORY https://github.com/yappologistic/CUI.git GIT_TAG 0b8113f89134d5fc6771d4e97c1be76959261a81
    PATCH_COMMAND git apply --ignore-whitespace --whitespace=nowarn ${CMAKE_CURRENT_SOURCE_DIR}/patches/cui/0001-textarea-rtl-shaping.patch
                                                                    ${CMAKE_CURRENT_SOURCE_DIR}/patches/cui/0002-image-update-no-redraw-in-frame.patch
    UPDATE_DISCONNECTED ON)
  FetchContent_MakeAvailable(cui)
  add_library(bb_design STATIC src/ui/bb_design.c)
  set_target_properties(bb_design PROPERTIES ${BB_C99})
  target_link_libraries(bb_design PUBLIC cui::cui)
  add_executable(bb_subtitle_lab apps/bb_subtitle_lab.c)
  set_target_properties(bb_subtitle_lab PROPERTIES ${BB_C99})
  target_link_libraries(bb_subtitle_lab PRIVATE bb_design bbsi cui::cui)
  if(BBSI_WITH_FFMPEG)
    target_link_libraries(bb_subtitle_lab PRIVATE bbsi_video)
  endif()
  cui_app_target(bb_subtitle_lab)
endif()
