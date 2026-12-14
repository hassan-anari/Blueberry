# B-UI: native UI, design system and application shell. Owner: B-UI (docs/development/phase02/OWNERSHIP.md).
# Target `bb_ui` (linked by A's composition root) = portable core + the native shell when BB_UI_NATIVE=ON.
#
# Portable core (always): generated design tokens/routes/catalogs/identity, theme resolver, router, i18n, calendar.
#   No third-party code; builds with BB_FETCH_DEPS=OFF.
# Native shell (BB_UI_NATIVE=ON, requires BB_FETCH_DEPS=ON): CUI at the lock pin BB_CUI_COMMIT with the vendored
#   Blueberry patches 0001-0006 applied strictly, in order (PF-04), Inter 4.1 + Vazirmatn 33.003 from the lock.
#   On Windows it builds the Win32 window backend; on other hosts only the headless software-rendered shell
#   (tests and visual comparison, never a Windows result).

option(BB_UI_NATIVE "Build the CUI native shell (needs BB_FETCH_DEPS=ON)" ${BB_FETCH_DEPS})
if(BB_UI_NATIVE AND NOT BB_FETCH_DEPS)
  message(FATAL_ERROR "BB_UI_NATIVE=ON needs BB_FETCH_DEPS=ON (CUI and fonts come from the pinned lock)")
endif()

find_package(Python3 COMPONENTS Interpreter REQUIRED)

# ---------------------------------------------------------------- build-time generation from the frozen design contract
set(BB_UI_GEN_DIR ${CMAKE_CURRENT_BINARY_DIR}/gen)
set(BB_UI_GEN_INPUTS
  ${CMAKE_SOURCE_DIR}/docs/design/DESIGN_TOKENS.json
  ${CMAKE_SOURCE_DIR}/docs/design/navigation/NAVIGATION_ROUTING.json
  ${CMAKE_SOURCE_DIR}/assets/i18n/en.json
  ${CMAKE_SOURCE_DIR}/assets/i18n/fa.json
  ${CMAKE_SOURCE_DIR}/assets/ui/identity.json)
add_custom_command(
  OUTPUT ${BB_UI_GEN_DIR}/bb_ui_gen.c ${BB_UI_GEN_DIR}/bb_ui_gen.h
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/bb_ui_gen.py ${CMAKE_SOURCE_DIR} ${BB_UI_GEN_DIR}
  DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tools/bb_ui_gen.py ${BB_UI_GEN_INPUTS}
  COMMENT "B-UI: generating tokens, routes, catalogs and identity from the design contract"
  VERBATIM)

add_library(bb_ui_core STATIC
  ${BB_UI_GEN_DIR}/bb_ui_gen.c bb_theme.c bb_i18n.c bb_router.c bb_ui_state.c bb_path_guard.c bb_icon_dir.c bb_motion.c
  bb_present.c bb_startup.c bb_date_input.c)
target_include_directories(bb_ui_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${BB_UI_GEN_DIR})
target_link_libraries(bb_ui_core PUBLIC bbf_core)
if(NOT WIN32)
  target_link_libraries(bb_ui_core PUBLIC m)
endif()
bb_target_defaults(bb_ui_core)

# L-AGENT-UI (Phase 04, PH04-L01): portable Agent client model (contract JSON, run stream procedure, JCS digests,
# downloads, consent). No third-party code: builds in every configuration (stubs included). Requests go through a
# bb_agent_transport of the bbf_api shape (product: bbf_api once the composition binds it, IR-L-01).
# PH04-AB-M1: + the desktop half of the Agent Capability Bridge (catalogue, local actions, ledger, guidance).
# IR-L-03 resolved: the strict JSON reader is consumed through the documented internal target bbf_json_internal.
add_custom_command(
  OUTPUT ${BB_UI_GEN_DIR}/bb_help_core.c
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/bb_help_embed.py ${CMAKE_SOURCE_DIR}/assets/help/core.v1.json ${BB_UI_GEN_DIR}/bb_help_core.c
  DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tools/bb_help_embed.py ${CMAKE_SOURCE_DIR}/assets/help/core.v1.json
  COMMENT "PH04-AB-M1: embedding the help index"
  VERBATIM)
add_library(bb_agent STATIC ${BB_UI_GEN_DIR}/bb_help_core.c agent/bb_agent.c agent/bb_agent_model.c agent/bb_agent_jcs.c agent/bb_bridge.c agent/bb_bridge_ws.c agent/bb_bridge_ctl.c agent/bb_agent_host.c agent/bb_agent_recovery.c agent/bb_agent_recsess.c)
target_include_directories(bb_agent PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/agent)
# the ledger adapter uses the existing workspace store (bbf_ws_setting_*, bbf_tx_*): bb_storage (stub or real)
target_link_libraries(bb_agent PUBLIC bbf_api bbf_json_internal bb_storage bbf_core bbf_platform)
if(NOT WIN32)
  target_link_libraries(bb_agent PUBLIC m)
endif()
bb_target_defaults(bb_agent)

if(NOT BB_UI_NATIVE)
  add_library(bb_ui STATIC bbf_ui.c bb_shell_stub.c)
  target_link_libraries(bb_ui PUBLIC bb_ui_core bbf_core)
  bb_target_defaults(bb_ui)
  return()
endif()

# ---------------------------------------------------------------- CUI (pinned) + strict Blueberry patches (PF-04)
set(BB_CUI_PATCH_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/cui)
set(BB_CUI_PATCHES
  ${BB_CUI_PATCH_DIR}/0001-textarea-rtl-shaping.patch            # BB-CUI-001
  ${BB_CUI_PATCH_DIR}/0002-image-update-no-redraw-in-frame.patch  # BB-CUI-002
  ${BB_CUI_PATCH_DIR}/0003-a11y-tree-uia-provider.patch           # BB-CUI-003
  ${BB_CUI_PATCH_DIR}/0004-ime-inline-composition-reconversion.patch  # BB-CUI-004
  ${BB_CUI_PATCH_DIR}/0005-secure-system-dll-loading.patch        # BB-CUI-SEC-01
  ${BB_CUI_PATCH_DIR}/0006-tooltip-direction-wrap.patch           # BB-CUI-006 (UI-POLISH-04)
  ${BB_CUI_PATCH_DIR}/0007-composer-send-disabled.patch           # BB-CUI-007 (PH04-L02 QA-L-04 / L-O6)
  ${BB_CUI_PATCH_DIR}/0008-markdown-bidi-line-layout.patch)       # BB-CUI-008 (PH04-AB-INT01-R01 C-02, QA03-F02; R02 C-03, QA04-F01)
set(BB_CUI_PATCH_SHA256
  7a15afbedd93d46eaf3e626c96c26e25ffbb36c6650c047bd11c3c11e395d06e
  53a8d5891410a51ea45e93be0efe58f2beaf82daa09186251601cf2183a97477
  6b5aa398b11bd1b2459bbbb64b9d5143b81fedcb356080c60fb9d008cda33fa9
  350721dfe92c34931d419b28f2af1acd48b86d83158af1a4144ae064b533e9cb
  bb983740c1da708995dd36a5deb9aa2f515bc13165339a691f88d12f4a5d1adf
  71a0ffdc3fc6602d765a123b85c62ee9471fce8ccfc2ace87148528b3dcdc408
  3e195879acea7599d17b92beb92da4dbe446fd8ffa91b28985d8d4df06302bd2
  b9e13360ba0a52f9e2d4e9331957bb46bcf5fce63c389c828a616420f095e75d)
foreach(p h IN ZIP_LISTS BB_CUI_PATCHES BB_CUI_PATCH_SHA256)
  file(SHA256 ${p} got)
  if(NOT got STREQUAL h)
    message(FATAL_ERROR "CUI patch ${p} sha256 ${got} != vendored ${h}")
  endif()
endforeach()
find_package(Git REQUIRED)
include(FetchContent)
set(FETCHCONTENT_UPDATES_DISCONNECTED ON)
set(CUI_TEXT_SHAPING ON CACHE BOOL "" FORCE)
set(CUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(CUI_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(CUI_STB_IMAGE ON CACHE BOOL "" FORCE)
# one icon set and one font stack: CUI's embedded Inter/Geist/Lucide 1.x are not compiled in; Blueberry sets every
# font role itself (Inter 4.1 + Vazirmatn, Hugeicons Stroke Rounded icon font from assets/ui/icons)
set(CUI_DEFAULT_FONTS OFF CACHE BOOL "" FORCE)
if(WIN32)
  set(CUI_WITH_APP ON CACHE BOOL "" FORCE)
  set(CUI_PLATFORM "win32" CACHE STRING "" FORCE)
else()
  set(CUI_WITH_APP OFF CACHE BOOL "" FORCE)   # headless only off Windows (no X11 dependency in Phase 02)
endif()
# strict: --check first, no --ignore-whitespace, no fuzz; a patch that does not apply exactly fails the configure.
# In order, one at a time: a later patch may build on an earlier one (0004 extends files 0003 adds).
set(_bb_cui_patch_cmd)
foreach(p IN LISTS BB_CUI_PATCHES)
  if(_bb_cui_patch_cmd)
    list(APPEND _bb_cui_patch_cmd COMMAND)
  endif()
  list(APPEND _bb_cui_patch_cmd ${GIT_EXECUTABLE} apply --check ${p} COMMAND ${GIT_EXECUTABLE} apply ${p})
endforeach()
FetchContent_Declare(cui
  GIT_REPOSITORY ${BB_CUI_REPO}
  GIT_TAG ${BB_CUI_COMMIT}
  GIT_SHALLOW FALSE
  PATCH_COMMAND ${_bb_cui_patch_cmd}
  UPDATE_DISCONNECTED ON)
FetchContent_MakeAvailable(cui)
execute_process(COMMAND ${GIT_EXECUTABLE} -C ${cui_SOURCE_DIR} rev-parse HEAD OUTPUT_VARIABLE BB_CUI_HEAD OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT BB_CUI_HEAD STREQUAL BB_CUI_COMMIT)
  message(FATAL_ERROR "CUI checkout ${BB_CUI_HEAD} is not the lock pin ${BB_CUI_COMMIT}")
endif()
# third-party code: never -Werror on it
if(TARGET cui)
  set_target_properties(cui PROPERTIES C_STANDARD 99)
endif()

# ---------------------------------------------------------------- fonts (lock pins) embedded as resources
# ---------------------------------------------------------------- icons: Hugeicons Stroke Rounded (free, MIT), owner
# decision 2026-12-08 superseding Lucide 0.468.0. The subset font is generated offline from the pinned npm package
# (tools/bb_hugeicons_font.py, pins in assets/ui/icons/HUGEICONS.lock) and committed; this step verifies it (SHA-256,
# every CUI_ICON_* code point, every icon name the shell uses) and writes the glyph table. Nothing is downloaded.
set(BB_UI_ICON_DIR ${CMAKE_SOURCE_DIR}/assets/ui/icons)
file(GLOB BB_UI_SHELL_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/*.c)
add_custom_command(
  OUTPUT ${BB_UI_GEN_DIR}/bb_icon_glyphs.gen.c
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/bb_iconfont_check.py ${BB_UI_ICON_DIR}
          ${cui_SOURCE_DIR}/include/cui/cui_icons.h ${CMAKE_CURRENT_SOURCE_DIR} ${BB_UI_GEN_DIR}/bb_ui_gen.c
          ${BB_UI_GEN_DIR}/bb_icon_glyphs.gen.c
  DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tools/bb_iconfont_check.py ${BB_UI_ICON_DIR}/HUGEICONS.lock
          ${BB_UI_ICON_DIR}/Blueberry-Hugeicons-SR.ttf ${BB_UI_ICON_DIR}/hugeicons-map.tsv
          ${BB_UI_ICON_DIR}/LICENSE-Hugeicons-MIT.txt ${BB_UI_GEN_DIR}/bb_ui_gen.c ${BB_UI_SHELL_SOURCES}
  COMMENT "B-UI: verifying the Hugeicons 4.4.0 icon font (MIT) and generating the glyph table"
  VERBATIM)
bb_fetch(inter ${BB_INTER_URL} ${BB_INTER_SHA256} BB_INTER_DIR)
bb_fetch(vazirmatn ${BB_VAZIRMATN_URL} ${BB_VAZIRMATN_SHA256} BB_VAZIRMATN_DIR)
set(BB_INTER_TTF_DIR ${BB_INTER_DIR}/extras/ttf)
set(BB_UI_FONT_FILES
  ${BB_INTER_TTF_DIR}/Inter-Regular.ttf ${BB_INTER_TTF_DIR}/Inter-Medium.ttf ${BB_INTER_TTF_DIR}/Inter-SemiBold.ttf
  ${BB_VAZIRMATN_DIR}/fonts/ttf/Vazirmatn-Regular.ttf ${BB_VAZIRMATN_DIR}/fonts/ttf/Vazirmatn-Medium.ttf
  ${BB_VAZIRMATN_DIR}/fonts/ttf/Vazirmatn-SemiBold.ttf ${BB_UI_ICON_DIR}/Blueberry-Hugeicons-SR.ttf)
add_custom_command(
  OUTPUT ${BB_UI_GEN_DIR}/bb_fonts.gen.c
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/bb_embed.py ${BB_UI_GEN_DIR}/bb_fonts.gen.c ${BB_UI_FONT_FILES}
  DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tools/bb_embed.py ${BB_UI_FONT_FILES}
  COMMENT "B-UI: embedding Inter 4.1 / Vazirmatn 33.003 (SIL OFL 1.1) and the Hugeicons icon font (MIT)"
  VERBATIM)
file(MAKE_DIRECTORY ${BB_STAGE}/licenses)
configure_file(${BB_UI_ICON_DIR}/LICENSE-Hugeicons-MIT.txt ${BB_STAGE}/licenses/LICENSE-Hugeicons-MIT.txt COPYONLY)
configure_file(${BB_INTER_DIR}/LICENSE.txt ${BB_STAGE}/licenses/LICENSE-Inter-OFL-1.1.txt COPYONLY)
configure_file(${BB_VAZIRMATN_DIR}/OFL.txt ${BB_STAGE}/licenses/LICENSE-Vazirmatn-OFL-1.1.txt COPYONLY)
configure_file(${cui_SOURCE_DIR}/LICENSE ${BB_STAGE}/licenses/LICENSE-CUI-MIT.txt COPYONLY)
# CUI's own third-party parts compiled into blueberry.exe: Unicode 17.0.0 data tables (bidi, joining, emoji names) and
# stb_truetype / stb_image / stb_image_write / stb_rect_pack (public domain or MIT). CUI's embedded fonts are OFF.
configure_file(${cui_SOURCE_DIR}/third_party/LICENSE-Unicode.txt ${BB_STAGE}/licenses/LICENSE-Unicode-V3.txt COPYONLY)
configure_file(${cui_SOURCE_DIR}/THIRD_PARTY.md ${BB_STAGE}/licenses/CUI-THIRD_PARTY.md COPYONLY)
file(READ ${cui_SOURCE_DIR}/third_party/stb_truetype.h _bb_stb)
string(FIND "${_bb_stb}" "This software is available under 2 licenses" _bb_at)
if(_bb_at LESS 0)
  message(FATAL_ERROR "stb_truetype.h license block not found")
endif()
string(SUBSTRING "${_bb_stb}" ${_bb_at} -1 _bb_stb_lic)
file(WRITE ${BB_STAGE}/licenses/LICENSE-stb-PublicDomain-or-MIT.txt
  "stb_truetype, stb_image, stb_image_write, stb_rect_pack (Sean Barrett), as vendored in CUI ${BB_CUI_COMMIT}\n\n${_bb_stb_lic}")
# the icon manifest (semantic id -> Hugeicons component, code points, source module and glyph SHA-256) and the pin
configure_file(${BB_UI_ICON_DIR}/hugeicons-glyphs.tsv ${BB_STAGE}/licenses/Hugeicons-4.4.0-icon-map.tsv COPYONLY)
configure_file(${BB_UI_ICON_DIR}/HUGEICONS.lock ${BB_STAGE}/licenses/HUGEICONS.lock.txt COPYONLY)

add_library(bb_ui STATIC bbf_ui.c bb_shell.c bb_shell_views.c bb_shell_settings.c bb_shell_showcase.c bb_shell_jobs.c bb_shell_paths.c bb_shell_skeleton.c bb_ui_kit.c bb_shell_packages.c bb_pkg_import.c bb_shell_chrome.c bb_shell_workspace.c bb_shell_startup.c bb_workspace.c bb_services.c bb_shell_content.c bb_content.c bb_content_policy.c bb_shell_calendar.c bb_calendar.c bb_shell_plan.c bb_plan.c bb_brand.c bb_shell_brand.c bb_shell_date.c bb_shell_discovery.c bb_discovery.c bb_shell_analytics.c bb_analytics.c bb_shell_publish.c bb_publish.c bb_overview.c bb_uia_selftest_win32.c
  bb_shell_agent.c bb_shell_nav.c
  ${BB_UI_GEN_DIR}/bb_fonts.gen.c ${BB_UI_GEN_DIR}/bb_icon_glyphs.gen.c)
# cJSON (accepted shared dependency, already linked and licensed for C/D) reads the services' JSON documents
target_link_libraries(bb_ui PUBLIC bb_ui_core bbf_core bb_agent PRIVATE cui::cui bb_dep_cjson)
target_compile_definitions(bb_ui PRIVATE BB_UI_NATIVE=1 $<$<BOOL:${WIN32}>:BB_UI_WIN32=1>)
bb_target_defaults(bb_ui)
