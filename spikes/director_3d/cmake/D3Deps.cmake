# Pinned third-party inputs for the Phase 01R-B Director 3D spike. Every download is SHA-256 verified.
# Changing a value here is a dependency change: update docs/phase01r/agent-b/ASSET_INVENTORY.md (provenance) in the same commit.

# CUI (MIT) — same pinned commit Phase 01A validated (PR #4); used unpatched (no multi-line Persian editing needed here).
set(D3_CUI_COMMIT 0b8113f89134d5fc6771d4e97c1be76959261a81)

# cgltf (MIT) — glTF 2.0 / GLB parser, single header. master @ 2026-02-02.
set(D3_CGLTF_URL "https://raw.githubusercontent.com/jkuhlmann/cgltf/85cd62382dfea638278962690cf515023f33ed00/cgltf.h")
set(D3_CGLTF_SHA256 efb169dee911696b5d35fc8e3f7ea0c56d679debc529eba9ca6aa6443ba9d5e9)
# stb_image_write (MIT / public domain) — PNG writer, single header. master @ 2026-11-19.
set(D3_STBIW_URL "https://raw.githubusercontent.com/nothings/stb/6b5799bae8a1fe3792691ef4b72ae26434c3e799/stb_image_write.h")
set(D3_STBIW_SHA256 5d89edc8bffd848f3e138b2a1dbec67aadbed591894bde16ade7c83dc233af9b)

# stb_image (MIT / public domain) — JPEG/PNG decoder for optional material-pack textures; same pinned stb commit.
set(D3_STBI_URL "https://raw.githubusercontent.com/nothings/stb/6b5799bae8a1fe3792691ef4b72ae26434c3e799/stb_image.h")
set(D3_STBI_SHA256 dfc2aadda6295f67f677587773f25e5bf8c8ad427ed0db7c518525c91e72e020)

# Fonts (SIL OFL 1.1) — same pinned releases as Phase 01A.
set(D3_VAZIRMATN_URL "https://github.com/rastikerdar/vazirmatn/releases/download/v33.003/vazirmatn-v33.003.zip")
set(D3_VAZIRMATN_SHA256 0a9afd41967e6f57096a56a181a23f81a2b999b62f1f2a4e4b26736580854fdb)
set(D3_INTER_URL "https://github.com/rsms/inter/releases/download/v4.1/Inter-4.1.zip")
set(D3_INTER_SHA256 9883fdd4a49d4fb66bd8177ba6625ef9a64aa45899767dde3d36aa425756b11e)

# External engines evaluated (NOT linked; built separately by CI and called through the process boundary).
#   Forma   https://github.com/wrong-nebula/forma    GPL-3.0-or-later  (pinned in the workflow)
#   Jolteon https://github.com/wrong-nebula/jolteon  MIT
#   BoneDry https://github.com/wrong-nebula/bonedry  MIT (Cargo metadata also lists Apache-2.0)

set(D3_DEPS_DIR "${CMAKE_BINARY_DIR}/_deps_dl" CACHE PATH "download cache")
file(MAKE_DIRECTORY ${D3_DEPS_DIR}/include)

function(d3_fetch_file url sha out)
  if(NOT EXISTS ${out})
    file(DOWNLOAD ${url} ${out}.part EXPECTED_HASH SHA256=${sha} TLS_VERIFY ON STATUS st)
    list(GET st 0 code)
    if(NOT code EQUAL 0)
      message(FATAL_ERROR "download failed: ${url} ${st}")
    endif()
    file(RENAME ${out}.part ${out})
  endif()
endfunction()
function(d3_fetch_zip name url sha out_var)
  set(zip ${D3_DEPS_DIR}/${name}.zip)
  set(dir ${D3_DEPS_DIR}/${name})
  if(NOT EXISTS ${dir}/.ok)
    d3_fetch_file(${url} ${sha} ${zip})
    file(ARCHIVE_EXTRACT INPUT ${zip} DESTINATION ${dir})
    file(WRITE ${dir}/.ok "${sha}")
  endif()
  set(${out_var} ${dir} PARENT_SCOPE)
endfunction()

d3_fetch_file(${D3_CGLTF_URL} ${D3_CGLTF_SHA256} ${D3_DEPS_DIR}/include/cgltf.h)
d3_fetch_file(${D3_STBIW_URL} ${D3_STBIW_SHA256} ${D3_DEPS_DIR}/include/stb_image_write.h)
d3_fetch_file(${D3_STBI_URL} ${D3_STBI_SHA256} ${D3_DEPS_DIR}/include/stb_image.h)
set(D3_THIRD_PARTY_INCLUDE ${D3_DEPS_DIR}/include)

if(D3_BUILD_LAB)
  d3_fetch_zip(vazirmatn ${D3_VAZIRMATN_URL} ${D3_VAZIRMATN_SHA256} _vz)
  d3_fetch_zip(inter ${D3_INTER_URL} ${D3_INTER_SHA256} _in)
  set(D3_FONT_DIR ${CMAKE_BINARY_DIR}/fonts)
  file(MAKE_DIRECTORY ${D3_FONT_DIR})
  foreach(w Regular Medium)
    file(COPY ${_vz}/fonts/ttf/Vazirmatn-${w}.ttf DESTINATION ${D3_FONT_DIR})
    file(COPY ${_in}/extras/ttf/Inter-${w}.ttf DESTINATION ${D3_FONT_DIR})
  endforeach()
  configure_file(${_vz}/OFL.txt ${D3_FONT_DIR}/LICENSE-Vazirmatn-OFL.txt COPYONLY)
  configure_file(${_in}/LICENSE.txt ${D3_FONT_DIR}/LICENSE-Inter-OFL.txt COPYONLY)
endif()
