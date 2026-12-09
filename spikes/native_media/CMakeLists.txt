# Blueberry Phase 01A — native desktop / media / ASR feasibility spike.
# Not the product build (Phase 02). Every third-party input is pinned and hash-checked.
cmake_minimum_required(VERSION 3.24)
project(blueberry_phase01a C CXX)

option(BB_BUILD_LAB "Build the interactive CUI lab app (needs the CUI app layer)" ON)
option(BB_WITH_WHISPER "Build the bbasr tool with whisper.cpp" ON)
set(BB_FFMPEG_DIR "" CACHE PATH "Prebuilt FFmpeg (LGPL shared) with include/ lib/ bin/")
set(BB_DEPS_DIR "${CMAKE_BINARY_DIR}/_deps_dl" CACHE PATH "Download cache")

include(FetchContent)
if(MINGW AND CMAKE_BUILD_TYPE STREQUAL "Release")
  # Phase 01R-C: dead-code elimination + symbol stripping for the shipped executables
  add_compile_options(-ffunction-sections -fdata-sections)
  add_link_options(-Wl,--gc-sections -s)
endif()
set(FETCHCONTENT_UPDATES_DISCONNECTED ON)
include(cmake/BBDeps.cmake)

# ---------------------------------------------------------------- CUI (pinned + BB-CUI-001 patch)
set(CUI_TEXT_SHAPING ON CACHE BOOL "" FORCE)
set(CUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
if(NOT BB_BUILD_LAB)
  set(CUI_WITH_APP OFF CACHE BOOL "" FORCE)
endif()
FetchContent_Declare(cui
  GIT_REPOSITORY https://github.com/yappologistic/CUI.git
  GIT_TAG ${BB_CUI_COMMIT}
  PATCH_COMMAND git apply --ignore-whitespace --whitespace=nowarn ${CMAKE_CURRENT_SOURCE_DIR}/patches/cui/0001-textarea-rtl-shaping.patch ${CMAKE_CURRENT_SOURCE_DIR}/patches/cui/0002-image-update-no-redraw-in-frame.patch
  UPDATE_DISCONNECTED ON)
FetchContent_MakeAvailable(cui)

# ---------------------------------------------------------------- FFmpeg (prebuilt, dynamic, LGPL)
if(NOT BB_FFMPEG_DIR)
  message(FATAL_ERROR "Set BB_FFMPEG_DIR to an extracted BtbN FFmpeg *-lgpl-shared-8.1 build (see cmake/BBDeps.cmake for the pinned file)")
endif()
add_library(bb_ffmpeg INTERFACE)
target_include_directories(bb_ffmpeg INTERFACE ${BB_FFMPEG_DIR}/include)
target_link_directories(bb_ffmpeg INTERFACE ${BB_FFMPEG_DIR}/lib)
target_link_libraries(bb_ffmpeg INTERFACE avformat avcodec avfilter avutil swresample swscale)

# ---------------------------------------------------------------- our C99 code
set(BB_C99 C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
add_library(bb_sqlite STATIC ${BB_SQLITE_DIR}/sqlite3.c)
target_include_directories(bb_sqlite PUBLIC ${BB_SQLITE_DIR})
target_compile_definitions(bb_sqlite PRIVATE SQLITE_THREADSAFE=1 SQLITE_DEFAULT_WAL_SYNCHRONOUS=2)

add_library(bb_core STATIC
  src/media/bb_media.c src/subs/bb_subs.c src/store/bb_store.c src/asr/bb_text_norm.c)
set_target_properties(bb_core PROPERTIES ${BB_C99})
target_link_libraries(bb_core PUBLIC bb_ffmpeg bb_sqlite)
if(NOT WIN32)
  target_link_libraries(bb_core PUBLIC m pthread)
endif()

add_executable(bbmedia tools/bbmedia.c)
set_target_properties(bbmedia PROPERTIES ${BB_C99})
target_link_libraries(bbmedia PRIVATE bb_core)
if(WIN32)
  target_link_libraries(bbmedia PRIVATE psapi)
endif()

add_library(bb_design STATIC src/ui/bb_design.c)
set_target_properties(bb_design PROPERTIES ${BB_C99})
target_link_libraries(bb_design PUBLIC cui::cui)

add_executable(ui_text_probe tests/ui_text_probe.c)
set_target_properties(ui_text_probe PROPERTIES ${BB_C99})
target_link_libraries(ui_text_probe PRIVATE bb_design cui::cui)

if(BB_BUILD_LAB)
  add_executable(bb_lab apps/bb_lab.c)
  set_target_properties(bb_lab PROPERTIES ${BB_C99})
  target_link_libraries(bb_lab PRIVATE bb_design bb_core cui::cui)
  if(WIN32)
    target_link_libraries(bb_lab PRIVATE psapi)
  endif()
  cui_app_target(bb_lab)
endif()

# ---------------------------------------------------------------- whisper.cpp (C++ behind its C header)
if(BB_WITH_WHISPER)
  set(WHISPER_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(WHISPER_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(WHISPER_BUILD_SERVER OFF CACHE BOOL "" FORCE)
  set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
  set(GGML_NATIVE OFF CACHE BOOL "" FORCE)        # portable x64 binary (AVX2 + runtime dispatch where ggml supports it)
  set(GGML_BACKEND_DL OFF CACHE BOOL "" FORCE)
  set(GGML_OPENMP OFF CACHE BOOL "" FORCE)      # no libgomp-1.dll; CI MSYS2 has no OpenMP anyway (explicit = reproducible)
  FetchContent_Declare(whisper
    GIT_REPOSITORY https://github.com/ggml-org/whisper.cpp.git
    GIT_TAG ${BB_WHISPER_COMMIT}
    UPDATE_DISCONNECTED ON)
  FetchContent_MakeAvailable(whisper)
  add_executable(bbasr tools/bbasr.c src/asr/bb_text_norm.c)
  set_target_properties(bbasr PROPERTIES ${BB_C99} LINKER_LANGUAGE CXX)
  target_link_libraries(bbasr PRIVATE whisper)
  if(WIN32)
    target_link_libraries(bbasr PRIVATE psapi)
  endif()
  if(MINGW)
    # No libstdc++-6.dll / libwinpthread-1.dll / libgcc_s next to the ASR component: fully static link.
    # NOTE: a trailing -Wl,-Bdynamic anywhere in the link flags re-enables dynamic lookup for everything after it and
    # (because gcc does not wrap -lstdc++ when -static is given) silently turns libstdc++/winpthread back into DLL
    # imports - that is why CMAKE_EXE_LINKER_FLAGS must not carry -Wl,-Bdynamic (Phase 01R-C run 47571322613).
    target_link_options(bbasr PRIVATE -static)
  endif()
endif()

# ---------------------------------------------------------------- staging (runtime / QA / ASR component folders)
set(BB_STAGE ${CMAKE_BINARY_DIR}/stage)
add_custom_target(stage ALL
  COMMAND ${CMAKE_COMMAND} -DSTAGE=${BB_STAGE} -DFONTS=${BB_FONT_DIR} -DFFMPEG=${BB_FFMPEG_DIR} -DSRC=${CMAKE_CURRENT_SOURCE_DIR}
          -DCUI_SRC=${cui_SOURCE_DIR} -DWHISPER_SRC=${whisper_SOURCE_DIR} -DSQLITE=${BB_SQLITE_DIR}
          -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/BBStage.cmake
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:bbmedia> $<TARGET_FILE:ui_text_probe> ${BB_STAGE}/qa/BlueberryLab/
  VERBATIM)
if(BB_BUILD_LAB)
  add_custom_command(TARGET stage POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:bb_lab> ${BB_STAGE}/runtime/BlueberryLab/)
  add_dependencies(stage bb_lab)
endif()
if(BB_WITH_WHISPER)
  add_custom_command(TARGET stage POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:bbasr> ${BB_STAGE}/asr/BlueberryLab/)
  add_dependencies(stage bbasr)
endif()
add_dependencies(stage bbmedia ui_text_probe)
