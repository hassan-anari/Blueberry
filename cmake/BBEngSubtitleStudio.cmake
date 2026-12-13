# PH06-SS-I01 — Subtitle Studio ISOLATED ENGINEERING CONFIGURATION (-DBB_ENG_SUBTITLE_STUDIO=ON; default OFF).
#
# Included by the root CMakeLists.txt after src/ui, src/storage and src/packages only when the option is ON. With the
# option OFF (every existing workflow) nothing here is read: SUB-01/02/04 stay the honest placeholders, no Studio code
# is compiled and the production package manager keeps its production trust (F-04).
#
# With the option ON (engineering builds only, labelled in BUILD_CONFIG.txt and on the Studio page):
#   - bb_packages: BBF_PKG_TEST_TRUST (accepts the canonical kit's "test-bb-subtitle-ci" TEST key; the F-04 production
#     refusal is lifted in THIS build only). subtitle@1 is already an approved 1.5.0 capability: NO capability row,
#     contract or engine change is made. Such a blueberry.exe is an engineering artifact, never a release candidate.
#   - bb_ui / bb_ui_core: BB_ENG_SUBTITLE_STUDIO (SUB-01/02/04 available; Studio sources compiled in).
#   - tests (BB_BUILD_TESTS + BB_FETCH_DEPS): ss_studio_ui, the functional suite on the shipped shell.
if(NOT TARGET bb_packages OR NOT TARGET bb_ui OR NOT TARGET bb_ui_core)
  message(FATAL_ERROR "BB_ENG_SUBTITLE_STUDIO needs bb_packages, bb_ui and bb_ui_core")
endif()
if(NOT BB_UI_NATIVE)
  message(FATAL_ERROR "BB_ENG_SUBTITLE_STUDIO needs the native shell (BB_FETCH_DEPS=ON)")
endif()
target_compile_definitions(bb_packages PUBLIC BBF_PKG_TEST_TRUST=1)
target_compile_definitions(bb_ui_core PUBLIC BB_ENG_SUBTITLE_STUDIO=1)
target_compile_definitions(bb_ui PUBLIC BB_ENG_SUBTITLE_STUDIO=1)
target_sources(bb_ui PRIVATE ${CMAKE_SOURCE_DIR}/src/ui/bb_subtitle.c ${CMAKE_SOURCE_DIR}/src/ui/bb_ss_path.c ${CMAKE_SOURCE_DIR}/src/ui/bb_ss_tref.c ${CMAKE_SOURCE_DIR}/src/ui/bb_shell_subtitle.c)
# PH06-SEM-ACT01/ACT03: the optional Semantic FP32 module UI in the Studio's own "Optional" card, with the host-side
# activation controller, installer and Resource Admission adapter (engines/semantic/activation). Option A: an FP32
# request is the Studio's compose with provider "model", admitted (RA01/RA02) and submitted as a host job of bb.subtitle;
# the host's signed-feature gate admits it only for an engine declaring semantic_model. No new contract.
target_sources(bb_ui PRIVATE ${CMAKE_SOURCE_DIR}/src/ui/bb_semantic_opt.c ${CMAKE_SOURCE_DIR}/engines/semantic/activation/bbsem_act.c
  ${CMAKE_SOURCE_DIR}/engines/semantic/activation/bbsem_install.c ${CMAKE_SOURCE_DIR}/engines/semantic/activation/bbsem_ra_adapter.c)
target_include_directories(bb_ui PRIVATE ${CMAKE_SOURCE_DIR}/engines/semantic/activation ${CMAKE_SOURCE_DIR}/src/core)
file(APPEND ${BB_STAGE}/BUILD_CONFIG.txt "engineering_subtitle_studio=1 (PH06-SS-I01: TEST trust for the canonical bb.subtitle 1.1.0 kit; not a release)\n")
message(STATUS "PH06-SS-I01: Subtitle Studio engineering configuration ON (TEST trust) - not a release build")
if(BB_BUILD_TESTS)
  cmake_language(DEFER DIRECTORY ${CMAKE_SOURCE_DIR} CALL include ${CMAKE_SOURCE_DIR}/tests/subtitle_studio/ss_targets.cmake)
endif()
