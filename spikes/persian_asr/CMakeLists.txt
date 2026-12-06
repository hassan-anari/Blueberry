# Blueberry Phase 01R-A - Persian ASR engine selection spike (C99 host, engine plugins, CUI lab).
# Not the product build. Every third-party input is pinned (and hash-checked where downloaded by CMake).
# Rust engine plugins (engines/tinyasr, engines/tract_ctc) are built with cargo by the workflow / scripts and copied
# into the stage folder; CMake builds the C99 host, the C plugins (vosk, whisper.cpp) and the lab.
cmake_minimum_required(VERSION 3.24)
project(blueberry_phase01r_a C CXX)

option(BB_WITH_LAB "Build the CUI ASR lab" ON)
option(BB_WITH_WHISPER "Build the whisper.cpp comparison plugin" ON)
option(BB_WITH_VOSK "Build the Vosk plugin (libvosk itself is a downloadable engine-runtime pack)" ON)
set(BB_RUST_PLUGIN_DIR "" CACHE PATH "Folder with the cargo-built Rust plugins to stage")
set(BB_FONT_SRC "" CACHE PATH "Optional: folder with Inter/Vazirmatn ttf files (else downloaded, SHA-256 checked)")
set(BB_DEPS_DIR "${CMAKE_BINARY_DIR}/_deps_dl" CACHE PATH "Download cache")

include(FetchContent)
set(FETCHCONTENT_UPDATES_DISCONNECTED ON)
set(BB_C99 C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# ---------------------------------------------------------------- pins
# CUI master 2026-12-03 + BB-CUI-001 (patch copied unchanged from PR #4 @ 1718d50, patches/cui/)
set(BB_CUI_COMMIT 0b8113f89134d5fc6771d4e97c1be76959261a81)
set(BB_WHISPER_COMMIT 96ec4d9823e9d0211944172da35f9f29134af990) # whisper.cpp v1.9.6 (Phase 01A baseline)
set(BB_CJSON_TAG v1.7.18)                                       # cJSON, MIT

FetchContent_Declare(cjson GIT_REPOSITORY https://github.com/DaveGamble/cJSON.git GIT_TAG ${BB_CJSON_TAG}
  GIT_SHALLOW ON SOURCE_SUBDIR _none_ UPDATE_DISCONNECTED ON)
FetchContent_MakeAvailable(cjson)
add_library(bb_cjson STATIC ${cjson_SOURCE_DIR}/cJSON.c)
target_include_directories(bb_cjson PUBLIC ${cjson_SOURCE_DIR})
set_target_properties(bb_cjson PROPERTIES ${BB_C99})

# ---------------------------------------------------------------- core (provider-independent)
add_library(bb_asr_core STATIC
  src/bb_asr_core.c src/bb_pack.c src/bb_platform.c src/bb_sha256.c src/bb_audio.c src/bb_text.c src/bb_export.c)
target_include_directories(bb_asr_core PUBLIC include src)
target_link_libraries(bb_asr_core PUBLIC bb_cjson)
set_target_properties(bb_asr_core PROPERTIES ${BB_C99})
if(WIN32)
  target_link_libraries(bb_asr_core PUBLIC psapi)
else()
  target_link_libraries(bb_asr_core PUBLIC dl pthread m)
endif()

add_executable(bbasr tools/bbasr.c)
target_link_libraries(bbasr PRIVATE bb_asr_core)
set_target_properties(bbasr PROPERTIES ${BB_C99})

add_executable(bb_asr_tests tests/bb_asr_tests.c)
target_link_libraries(bb_asr_tests PRIVATE bb_asr_core)
set_target_properties(bb_asr_tests PROPERTIES ${BB_C99})

# test-only plugin: deterministic fake engine to exercise discovery, caps, lifecycle, cancel and errors
add_library(bb_engine_fake SHARED tests/bb_engine_fake.c)
set_target_properties(bb_engine_fake PROPERTIES ${BB_C99} PREFIX "" C_VISIBILITY_PRESET hidden)
target_include_directories(bb_engine_fake PRIVATE include)
if(NOT WIN32)
  target_link_libraries(bb_engine_fake PRIVATE m)
endif()

# ---------------------------------------------------------------- C plugins
if(BB_WITH_VOSK)
  add_library(bb_engine_vosk SHARED engines/vosk/bb_engine_vosk.c src/bb_platform.c)
  set_target_properties(bb_engine_vosk PROPERTIES ${BB_C99} PREFIX "" C_VISIBILITY_PRESET hidden)
  target_include_directories(bb_engine_vosk PRIVATE include src)
  if(WIN32)
    target_link_libraries(bb_engine_vosk PRIVATE psapi)
  else()
    target_link_libraries(bb_engine_vosk PRIVATE dl pthread)
  endif()
endif()

if(BB_WITH_WHISPER)
  set(WHISPER_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(WHISPER_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(WHISPER_BUILD_SERVER OFF CACHE BOOL "" FORCE)
  set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
  set(GGML_NATIVE OFF CACHE BOOL "" FORCE)
  set(GGML_BACKEND_DL OFF CACHE BOOL "" FORCE)
  set(GGML_OPENMP OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(whisper GIT_REPOSITORY https://github.com/ggml-org/whisper.cpp.git GIT_TAG ${BB_WHISPER_COMMIT} UPDATE_DISCONNECTED ON)
  FetchContent_MakeAvailable(whisper)
  add_library(bb_engine_whisper SHARED engines/whisper/bb_engine_whisper.c)
  set_target_properties(bb_engine_whisper PROPERTIES C_STANDARD 11 PREFIX "" C_VISIBILITY_PRESET hidden LINKER_LANGUAGE CXX)
  target_link_libraries(bb_engine_whisper PRIVATE whisper)
endif()

# ---------------------------------------------------------------- CUI lab
if(BB_WITH_LAB)
  set(CUI_TEXT_SHAPING ON CACHE BOOL "" FORCE)
  set(CUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(CUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(cui GIT_REPOSITORY https://github.com/yappologistic/CUI.git GIT_TAG ${BB_CUI_COMMIT}
    PATCH_COMMAND git apply --ignore-whitespace --whitespace=nowarn ${CMAKE_CURRENT_SOURCE_DIR}/patches/cui/0001-textarea-rtl-shaping.patch
    UPDATE_DISCONNECTED ON)
  FetchContent_MakeAvailable(cui)
  add_library(bb_design STATIC src/ui/bb_design.c)
  set_target_properties(bb_design PROPERTIES ${BB_C99})
  target_link_libraries(bb_design PUBLIC cui::cui)
  add_executable(bb_asr_lab apps/bb_asr_lab.c)
  set_target_properties(bb_asr_lab PROPERTIES ${BB_C99})
  target_link_libraries(bb_asr_lab PRIVATE bb_design bb_asr_core cui::cui)
  cui_app_target(bb_asr_lab)
endif()

# ---------------------------------------------------------------- fonts (SIL OFL 1.1), bundled for the lab UI
function(bb_fetch_zip name url sha out_var)
  set(zip ${BB_DEPS_DIR}/${name}.zip)
  set(dir ${BB_DEPS_DIR}/${name})
  if(NOT EXISTS ${dir}/.ok)
    file(DOWNLOAD ${url} ${zip} EXPECTED_HASH SHA256=${sha} TLS_VERIFY ON STATUS st)
    list(GET st 0 code)
    if(NOT code EQUAL 0)
      message(FATAL_ERROR "download failed: ${url} ${st}")
    endif()
    file(ARCHIVE_EXTRACT INPUT ${zip} DESTINATION ${dir})
    file(WRITE ${dir}/.ok "${sha}")
  endif()
  set(${out_var} ${dir} PARENT_SCOPE)
endfunction()
set(BB_FONT_DIR ${CMAKE_BINARY_DIR}/fonts)
file(MAKE_DIRECTORY ${BB_FONT_DIR})
if(BB_FONT_SRC)
  file(GLOB _f ${BB_FONT_SRC}/*.ttf)
  file(COPY ${_f} DESTINATION ${BB_FONT_DIR})
else()
  bb_fetch_zip(vazirmatn "https://github.com/rastikerdar/vazirmatn/releases/download/v33.003/vazirmatn-v33.003.zip"
    0a9afd41967e6f57096a56a181a23f81a2b999b62f1f2a4e4b26736580854fdb _vz)
  bb_fetch_zip(inter "https://github.com/rsms/inter/releases/download/v4.1/Inter-4.1.zip"
    9883fdd4a49d4fb66bd8177ba6625ef9a64aa45899767dde3d36aa425756b11e _in)
  foreach(w Regular Medium SemiBold Bold)
    file(COPY ${_vz}/fonts/ttf/Vazirmatn-${w}.ttf DESTINATION ${BB_FONT_DIR})
    file(COPY ${_in}/extras/ttf/Inter-${w}.ttf DESTINATION ${BB_FONT_DIR})
  endforeach()
  file(COPY ${_vz}/OFL.txt DESTINATION ${BB_DEPS_DIR}/lic_vz)
  file(COPY ${_in}/LICENSE.txt DESTINATION ${BB_DEPS_DIR}/lic_in)
endif()

# ---------------------------------------------------------------- portable stage folder
set(BB_STAGE ${CMAKE_BINARY_DIR}/stage/BlueberryASRLab)
add_custom_target(stage ALL
  COMMAND ${CMAKE_COMMAND} -E make_directory ${BB_STAGE}/engines ${BB_STAGE}/packs ${BB_STAGE}/fonts ${BB_STAGE}/licenses
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${BB_FONT_DIR} ${BB_STAGE}/fonts
  COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/packs/catalog.json ${BB_STAGE}/catalog.json
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:bbasr> $<TARGET_FILE:bb_asr_tests> ${BB_STAGE}/
  COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/package ${BB_STAGE}
  VERBATIM)
add_dependencies(stage bbasr bb_asr_tests bb_engine_fake)
add_custom_command(TARGET stage POST_BUILD COMMAND ${CMAKE_COMMAND} -E make_directory ${BB_STAGE}/tests
  COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:bb_engine_fake> ${BB_STAGE}/tests/)
if(BB_WITH_VOSK)
  add_dependencies(stage bb_engine_vosk)
  add_custom_command(TARGET stage POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:bb_engine_vosk> ${BB_STAGE}/engines/)
endif()
if(BB_WITH_WHISPER)
  add_dependencies(stage bb_engine_whisper)
  add_custom_command(TARGET stage POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:bb_engine_whisper> ${BB_STAGE}/engines/
    COMMAND ${CMAKE_COMMAND} -E copy ${whisper_SOURCE_DIR}/LICENSE ${BB_STAGE}/licenses/LICENSE-whisper.cpp-MIT.txt)
endif()
if(BB_WITH_LAB)
  add_dependencies(stage bb_asr_lab)
  add_custom_command(TARGET stage POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:bb_asr_lab> ${BB_STAGE}/
    COMMAND ${CMAKE_COMMAND} -E copy ${cui_SOURCE_DIR}/LICENSE ${BB_STAGE}/licenses/LICENSE-CUI-MIT.txt)
endif()
if(BB_RUST_PLUGIN_DIR)
  add_custom_command(TARGET stage POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_directory ${BB_RUST_PLUGIN_DIR} ${BB_STAGE}/engines)
endif()
