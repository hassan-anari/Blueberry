# Blueberry Media Engine (module "media", capability media@1) — standalone build. Owner: G-MEDIA (engines/media).
# Not part of the root build on purpose: the lightweight core never links FFmpeg. Target: Windows x64, MinGW-w64 UCRT64
# GCC (CI); other hosts only for cheap local checks.
#
#   cmake -S engines/media -B build-media -G Ninja -DCMAKE_BUILD_TYPE=Release -DBB_FFMPEG_DIR=<minimal FFmpeg prefix>
#
# Inputs used directly (never copied or modified): include/bbf/*.h (module ABI 1, core API 1) and
# contracts/v1/native/bbf_interop_v1.h (media@1). Outputs:
#   bb_media.dll           the module (imports only the six runtime.ffmpeg-min DLLs and Windows system DLLs)
#   bbmedia_harness.exe    engineering host + regression suite (never part of the module package)
cmake_minimum_required(VERSION 3.24)
project(bb_media_engine VERSION 1.0.0 LANGUAGES C)

set(BBM_REPO_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../.. CACHE PATH "repository root")
set(BB_FFMPEG_DIR "" CACHE PATH "install prefix of the minimal FFmpeg build (include/, lib/, bin/)")
set(BBM_SOURCE_SHA "unknown" CACHE STRING "git SHA of the source tree (CI)")
if(NOT BB_FFMPEG_DIR)
  message(FATAL_ERROR "BB_FFMPEG_DIR is required (build it with engines/media/ffmpeg/build_ffmpeg.sh)")
endif()

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(_bbm_libs)
foreach(_l avformat avcodec avutil swresample swscale)
  find_library(BBM_LIB_${_l} NAMES ${_l} lib${_l}.dll.a PATHS ${BB_FFMPEG_DIR}/lib NO_DEFAULT_PATH REQUIRED)
  list(APPEND _bbm_libs ${BBM_LIB_${_l}})
endforeach()

set(_bbm_warn -Wall -Wextra -Werror -Wno-unused-parameter -Wshadow -Wstrict-prototypes -Wmissing-prototypes)

add_library(bb_media SHARED
  src/bbm_module.c src/bbm_ff.c src/bbm_probe.c src/bbm_reader.c)
set_target_properties(bb_media PROPERTIES PREFIX "" OUTPUT_NAME bb_media C_VISIBILITY_PRESET hidden)
target_include_directories(bb_media PRIVATE src ${BBM_REPO_ROOT}/include ${BBM_REPO_ROOT}/contracts/v1/native ${BB_FFMPEG_DIR}/include)
target_compile_options(bb_media PRIVATE ${_bbm_warn})
target_compile_definitions(bb_media PRIVATE BBM_SOURCE_SHA="${BBM_SOURCE_SHA}")
target_link_libraries(bb_media PRIVATE ${_bbm_libs})
if(WIN32)
  # no MinGW runtime DLLs: libgcc static; the module exports exactly bbf_module_entry (BBF_MODULE_EXPORT)
  target_link_options(bb_media PRIVATE -static-libgcc -Wl,--no-undefined -Wl,--dynamicbase -Wl,--nxcompat -Wl,--high-entropy-va)
else()
  target_link_libraries(bb_media PRIVATE m)
endif()

add_executable(bbmedia_harness harness/bbm_harness.c harness/bbm_host.c harness/bbm_tests.c)
target_include_directories(bbmedia_harness PRIVATE harness ${BBM_REPO_ROOT}/include ${BBM_REPO_ROOT}/contracts/v1/native)
target_compile_options(bbmedia_harness PRIVATE -Wall -Wextra -Werror -Wno-format-truncation)   # test paths: truncation is checked by the file ops
if(WIN32)
  target_link_libraries(bbmedia_harness PRIVATE psapi shell32)
  target_link_options(bbmedia_harness PRIVATE -static-libgcc -static)
else()
  target_link_libraries(bbmedia_harness PRIVATE ${CMAKE_DL_LIBS} pthread m)
endif()

# engineering layout: <build>/stage/{runtime.ffmpeg-min/bin, module.media, harness}
set(BBM_STAGE ${CMAKE_BINARY_DIR}/stage)
add_custom_command(TARGET bb_media POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory ${BBM_STAGE}/module.media
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:bb_media> ${BBM_STAGE}/module.media/)
add_custom_command(TARGET bbmedia_harness POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E make_directory ${BBM_STAGE}/harness
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:bbmedia_harness> ${BBM_STAGE}/harness/)
