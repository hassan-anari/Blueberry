# Single dependency lock for Phase 02. Owner: A-CORE. Pins copied unchanged from PR #9
# spikes/unified_foundation/cmake/BBFDeps.cmake @ e078bf748b17ebceca0beee26d27562adede5b88 (SHA-256 verified on
# download, TLS verified). Changing a line is a dependency change (PH02-CR + DECISION_LOG). No opportunistic upgrades.
# G0: BB_FETCH_DEPS=OFF, nothing downloaded (PH02-DEC-003). A1: CI builds with BB_FETCH_DEPS=ON; targets in BBDeps.cmake. Engines (FFmpeg, tinyasr, Director, models)
# are NOT core dependencies and are intentionally absent from this lock.

# --- UI (B-UI): CUI master + Blueberry patches BB-CUI-001/002 (patch files from PR #4 @ 0aa0039)
set(BB_CUI_REPO "https://github.com/yappologistic/CUI.git")
set(BB_CUI_COMMIT 0b8113f89134d5fc6771d4e97c1be76959261a81)
set(BB_CUI_PATCH_SOURCE_COMMIT 0aa0039e59cdadd04ce89f8f8b50afe2a0cb2f7a)   # spikes/native_media/patches/cui/000{1,2}-*.patch
# --- data (C-STORAGE consumes; A builds the single target)
set(BB_SQLITE_URL "https://sqlite.org/2026/sqlite-amalgamation-3540100.zip")   # 3.54.1, public domain
set(BB_SQLITE_SHA256 0a9c8e34352dad46006aa82836d5383bff9dc6bc9ce5a60553c05aa30e6ad1f9)
set(BB_CJSON_URL "https://github.com/DaveGamble/cJSON/archive/refs/tags/v1.7.18.tar.gz")   # MIT
set(BB_CJSON_SHA256 3aa806844a03442c00769b83e99970be70fbef03735ff898f4811dd03b9f5ee5)
# --- packages: archive + signatures (D-PACKAGES consumes; A builds Monocypher for bbf_crypto)
set(BB_MINIZ_URL "https://github.com/richgel999/miniz/releases/download/3.0.2/miniz-3.0.2.zip")   # MIT
set(BB_MINIZ_SHA256 ada38db0b703a56d3dd6d57bf84a9c5d664921d870d8fea4db153979fb5332c5)
set(BB_MONOCYPHER_URL "https://monocypher.org/download/monocypher-4.0.2.tar.gz")   # BSD-2-Clause OR CC0-1.0
set(BB_MONOCYPHER_SHA256 38d07179738c0c90677dba3ceb7a7b8496bcfea758ba1a53e803fed30ae0879c)
# --- fonts (B-UI, SIL OFL 1.1)
set(BB_VAZIRMATN_URL "https://github.com/rastikerdar/vazirmatn/releases/download/v33.003/vazirmatn-v33.003.zip")
set(BB_VAZIRMATN_SHA256 0a9afd41967e6f57096a56a181a23f81a2b999b62f1f2a4e4b26736580854fdb)
set(BB_INTER_URL "https://github.com/rsms/inter/releases/download/v4.1/Inter-4.1.zip")
set(BB_INTER_SHA256 9883fdd4a49d4fb66bd8177ba6625ef9a64aa45899767dde3d36aa425756b11e)
# --- icons (B-UI)
# PH02-DEC-021 (owner 2026-12-08) supersedes the Lucide direction of PH02-DEC-005. Exact implementation in UI PR #14 @
# 28ddfd8: Hugeicons Stroke Rounded free, npm @hugeicons/core-free-icons 4.4.0 (MIT), upstream hugeicons/hugeicons
# @4fd1c2d5572f832eb908d401ca95a18013069abf. B's assets/ui/icons/HUGEICONS.lock is authoritative (font, map and license
# SHA-256, configure-time gate); these two values mirror it for reference and are not fetched by the build (the font is
# generated offline and committed by B). PH02-CR-003.
set(BB_HUGEICONS_URL "https://registry.npmjs.org/@hugeicons/core-free-icons/-/core-free-icons-4.4.0.tgz")
set(BB_HUGEICONS_SHA256 c69dae55981a6316bcfe90037dc54dab008367d032344930d1f021a3c691c3d1)
# Historical (accepted baseline 2baa1ed, PH02-DEC-005, ISC): kept until PR #14 is integrated, then removed by A. No
# target in the core tree fetches it.
set(BB_LUCIDE_URL "https://registry.npmjs.org/lucide-static/-/lucide-static-0.468.0.tgz")
set(BB_LUCIDE_SHA256 d87c47325f0b2ac3ad2d6f056889da32b8f1216eafe4ed6534bc02786effe8cc)

set(BB_DEPS_DIR "${CMAKE_BINARY_DIR}/_deps_dl" CACHE PATH "verified download cache")

# bb_fetch(<name> <url> <sha256> <out_dir_var>): download with TLS verification and SHA-256 check, extract once.
function(bb_fetch name url sha out_var)
  if(NOT BB_FETCH_DEPS)
    message(FATAL_ERROR "bb_fetch(${name}) called with BB_FETCH_DEPS=OFF")
  endif()
  set(arc ${BB_DEPS_DIR}/${name}.arc)
  set(dir ${BB_DEPS_DIR}/${name})
  if(NOT EXISTS ${dir}/.ok)
    file(DOWNLOAD ${url} ${arc} EXPECTED_HASH SHA256=${sha} TLS_VERIFY ON STATUS st)
    list(GET st 0 code)
    if(NOT code EQUAL 0)
      message(FATAL_ERROR "download failed: ${url} ${st}")
    endif()
    file(ARCHIVE_EXTRACT INPUT ${arc} DESTINATION ${dir})
    file(WRITE ${dir}/.ok "${sha}")
  endif()
  set(${out_var} ${dir} PARENT_SCOPE)
endfunction()
