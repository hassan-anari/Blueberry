# PH05-DS-I01 — Director Studio ISOLATED ENGINEERING CONFIGURATION (-DBB_ENG_DIRECTOR_STUDIO=ON; default OFF).
#
# Included by the root CMakeLists.txt after src/ui, src/storage and src/packages only when the option is ON. It never
# changes the shared baseline: with the option OFF (every existing workflow) nothing here is read, the production
# package manager keeps exactly the admitted 1.5.0 capability table, DIR-03 stays the honest placeholder and no
# Studio code is compiled.
#
# With the option ON (engineering builds only, labelled in BUILD_CONFIG.txt and on the Studio page):
#   - bb_packages: BBF_ENG_DIRECTOR_VIEW (the director_view@1 admission candidate row, pkg_engine.c ENG_CANDIDATES) and
#     BBF_PKG_TEST_TRUST (accepts the engineering kit's "test-director-ci" TEST key; F-04 production refusal is lifted
#     in THIS build only). Such a blueberry.exe is an engineering artifact, never a release candidate.
#   - bb_ui / bb_ui_core: BB_ENG_DIRECTOR_STUDIO (DIR-03 available; the Studio sources below compiled in; the sidebar's
#     Director Studio entry opens DIR-03).
if(NOT TARGET bb_packages OR NOT TARGET bb_ui OR NOT TARGET bb_ui_core)
  message(FATAL_ERROR "BB_ENG_DIRECTOR_STUDIO needs bb_packages, bb_ui and bb_ui_core")
endif()
if(NOT BB_UI_NATIVE)
  message(FATAL_ERROR "BB_ENG_DIRECTOR_STUDIO needs the native shell (BB_FETCH_DEPS=ON)")
endif()
target_compile_definitions(bb_packages PUBLIC BBF_ENG_DIRECTOR_VIEW=1 BBF_PKG_TEST_TRUST=1)
if(TARGET bb_packages_testtrust)
  target_compile_definitions(bb_packages_testtrust PUBLIC BBF_ENG_DIRECTOR_VIEW=1)
endif()
target_compile_definitions(bb_ui_core PUBLIC BB_ENG_DIRECTOR_STUDIO=1)
target_compile_definitions(bb_ui PUBLIC BB_ENG_DIRECTOR_STUDIO=1)
target_sources(bb_ui PRIVATE ${CMAKE_SOURCE_DIR}/src/ui/bb_director.c ${CMAKE_SOURCE_DIR}/src/ui/bb_shell_director.c)
target_include_directories(bb_ui PUBLIC ${CMAKE_SOURCE_DIR}/engines/director/studio/candidate/director_view_v1)
file(APPEND ${BB_STAGE}/BUILD_CONFIG.txt "engineering_director_studio=1 (PH05-DS-I01: director_view@1 candidate admitted in THIS build only; TEST trust; not a release)\n")
message(STATUS "PH05-DS-I01: Director Studio engineering configuration ON (director_view@1 candidate, TEST trust) - not a release build")
