# Pinned third-party sources for the Director engine. Identities are the accepted PR #6 lock
# (spikes/director_3d/cmake/D3Deps.cmake @ 1f7250bf); every download is SHA-256 verified. Changing a value is a dependency
# change: update docs/development/phase05/agents/M-DIRECTOR/DEPENDENCY_LICENSE_INVENTORY.md in the same commit.
# Build-time only (header-only sources compiled into the engine); nothing is downloaded at runtime.

# cgltf (MIT) — glTF 2.0 / GLB parser, single header.
set(D3_CGLTF_URL "https://raw.githubusercontent.com/jkuhlmann/cgltf/85cd62382dfea638278962690cf515023f33ed00/cgltf.h")
set(D3_CGLTF_SHA256 efb169dee911696b5d35fc8e3f7ea0c56d679debc529eba9ca6aa6443ba9d5e9)
# stb_image_write (MIT / public domain) — PNG writer.
set(D3_STBIW_URL "https://raw.githubusercontent.com/nothings/stb/6b5799bae8a1fe3792691ef4b72ae26434c3e799/stb_image_write.h")
set(D3_STBIW_SHA256 5d89edc8bffd848f3e138b2a1dbec67aadbed591894bde16ade7c83dc233af9b)
# stb_image (MIT / public domain) — JPEG/PNG decoder for optional material-pack textures.
set(D3_STBI_URL "https://raw.githubusercontent.com/nothings/stb/6b5799bae8a1fe3792691ef4b72ae26434c3e799/stb_image.h")
set(D3_STBI_SHA256 dfc2aadda6295f67f677587773f25e5bf8c8ad427ed0db7c518525c91e72e020)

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
  file(SHA256 ${out} got)
  if(NOT got STREQUAL sha)
    message(FATAL_ERROR "hash mismatch for ${out}: ${got}")
  endif()
endfunction()
d3_fetch_file(${D3_CGLTF_URL} ${D3_CGLTF_SHA256} ${D3_DEPS_DIR}/include/cgltf.h)
d3_fetch_file(${D3_STBIW_URL} ${D3_STBIW_SHA256} ${D3_DEPS_DIR}/include/stb_image_write.h)
d3_fetch_file(${D3_STBI_URL} ${D3_STBI_SHA256} ${D3_DEPS_DIR}/include/stb_image.h)
set(D3_THIRD_PARTY_INCLUDE ${D3_DEPS_DIR}/include)
