# PH06-MA-I01 — Media workflow ISOLATED ENGINEERING CONFIGURATION (-DBB_ENG_MEDIA_WORKFLOW=ON; default OFF).
#
# Included by the root CMakeLists.txt after src/ui, src/storage and src/packages only when the option is ON. With the
# option OFF (every existing workflow) nothing here is read and no Media workflow code is compiled.
#
# With the option ON (engineering builds only, labelled in BUILD_CONFIG.txt and on the Media pages):
#   - bb_packages: BBF_PKG_TEST_TRUST (accepts the engineering test keys of pins.json; the F-04 production refusal is lifted
#     in THIS build only). media@1 / asr@1 are approved 1.5.0 capabilities: NO capability row, contract, schema,
#     migration or engine change is made. Such a blueberry.exe is an engineering artifact, never a release candidate.
#   - bb_ui / bb_ui_core: BB_ENG_MEDIA_WORKFLOW (MEDIA-01/02, OV-06, OV-10 and the media rows of OV-03), compiled from
#     src/ui/bb_media*.c, plus the accepted host-side Media->PCM adapter and reader binding of integrations/media_asr
#     (unchanged sources, compiled as host code: not a module, no new ABI).
#   - tests (BB_BUILD_TESTS): ma_core_test (real storage), ma_func (real package manager + host + engines; Windows CI).
if(NOT TARGET bb_packages OR NOT TARGET bb_ui OR NOT TARGET bb_ui_core)
  message(FATAL_ERROR "BB_ENG_MEDIA_WORKFLOW needs bb_packages, bb_ui and bb_ui_core")
endif()
if(NOT BB_UI_NATIVE)
  message(FATAL_ERROR "BB_ENG_MEDIA_WORKFLOW needs the native shell (BB_FETCH_DEPS=ON)")
endif()
set(BB_MA_SOURCES
  ${CMAKE_SOURCE_DIR}/src/ui/bb_media_core.c
  ${CMAKE_SOURCE_DIR}/src/ui/bb_media_run.c
  ${CMAKE_SOURCE_DIR}/src/ui/bb_media_tref.c
  ${CMAKE_SOURCE_DIR}/src/ui/bb_shell_media.c
  ${CMAKE_SOURCE_DIR}/integrations/media_asr/src/bb_media_pcm.c
  ${CMAKE_SOURCE_DIR}/integrations/media_asr/host/bb_mt_reader.c)
set(BB_MA_INCLUDES ${CMAKE_SOURCE_DIR}/src/ui ${CMAKE_SOURCE_DIR}/integrations/media_asr/include
  ${CMAKE_SOURCE_DIR}/integrations/media_asr/host ${CMAKE_SOURCE_DIR}/contracts/v1/native
  ${CMAKE_SOURCE_DIR}/src/core)
target_compile_definitions(bb_packages PUBLIC BBF_PKG_TEST_TRUST=1)
target_compile_definitions(bb_ui_core PUBLIC BB_ENG_MEDIA_WORKFLOW=1)
target_compile_definitions(bb_ui PUBLIC BB_ENG_MEDIA_WORKFLOW=1)
target_sources(bb_ui PRIVATE ${BB_MA_SOURCES})
target_include_directories(bb_ui PRIVATE ${BB_MA_INCLUDES})
file(APPEND ${BB_STAGE}/BUILD_CONFIG.txt "engineering_media_workflow=1 (PH06-MA-I01: TEST trust for the issued runtime.ffmpeg-min 8.1.4-bb.4 / module.media 1.1.1 / module.asr 1.1.0; not a release)\n")
message(STATUS "PH06-MA-I01: Media workflow engineering configuration ON (TEST trust) - not a release build")
if(BB_BUILD_TESTS)
  cmake_language(DEFER DIRECTORY ${CMAKE_SOURCE_DIR} CALL include ${CMAKE_SOURCE_DIR}/tests/media_workflow/ma_targets.cmake)
endif()
# the accepted integration sources are compiled unchanged; their one -Wformat=2 diagnostic (a caller-supplied format in
# bb_media_pcm.c's diagnostic helper) is not an error of this configuration
set_source_files_properties(${CMAKE_SOURCE_DIR}/integrations/media_asr/src/bb_media_pcm.c
  ${CMAKE_SOURCE_DIR}/integrations/media_asr/host/bb_mt_reader.c TARGET_DIRECTORY bb_ui PROPERTIES COMPILE_OPTIONS "-Wno-format-nonliteral")
# Display and record text here is copied into fixed, bounded buffers ON PURPOSE (a long filename or engine message is
# truncated, never overflows); GCC's -Wformat-truncation reports every such bounded snprintf, so it is not an error for
# these sources. Every other warning of the shared policy (-Wall -Wextra -Wpedantic -Wformat=2 -Werror) still applies.
set_source_files_properties(${CMAKE_SOURCE_DIR}/src/ui/bb_media_core.c ${CMAKE_SOURCE_DIR}/src/ui/bb_media_run.c ${CMAKE_SOURCE_DIR}/src/ui/bb_media_tref.c
  ${CMAKE_SOURCE_DIR}/src/ui/bb_shell_media.c TARGET_DIRECTORY bb_ui PROPERTIES COMPILE_OPTIONS "$<$<C_COMPILER_ID:GNU>:-Wno-format-truncation>")
