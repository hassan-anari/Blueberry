# Pinned third-party inputs (Phase 01A). Changing any value here is a dependency change:
# update docs/phase01/agent-a/DEPENDENCY_LICENSE_INVENTORY.md in the same commit.

# CUI master on 2026-12-03 (after v1.5.0); patched by patches/cui/0001-textarea-rtl-shaping.patch (BB-CUI-001)
# and patches/cui/0002-image-update-no-redraw-in-frame.patch (BB-CUI-002, Phase 01R-C)
set(BB_CUI_COMMIT 0b8113f89134d5fc6771d4e97c1be76959261a81)
# whisper.cpp v1.9.6
set(BB_WHISPER_COMMIT 96ec4d9823e9d0211944172da35f9f29134af990)

# FFmpeg n8.1.4, BtbN FFmpeg-Builds autobuild-2026-12-03-12-48 (LGPL, shared). Downloaded by CI, not by CMake.
set(BB_FFMPEG_WIN64_URL "https://github.com/BtbN/FFmpeg-Builds/releases/download/autobuild-2026-12-03-12-48/ffmpeg-n8.1.4-win64-lgpl-shared-8.1.zip")
set(BB_FFMPEG_WIN64_SHA256 9b5b520180e6b356a4b8d56ec350fb48d6bb648caaedc5a156dfdbba8a0b5f1f)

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

# SQLite 3.54.1 amalgamation (public domain). Official SHA3-256 92281c86e2957f9b9305890f9ac04204caa7b677cc868dc326d942689df28e30
bb_fetch_zip(sqlite "https://sqlite.org/2026/sqlite-amalgamation-3540100.zip"
  0a9c8e34352dad46006aa82836d5383bff9dc6bc9ce5a60553c05aa30e6ad1f9 _sq)
set(BB_SQLITE_DIR ${_sq}/sqlite-amalgamation-3540100)

# Fonts (SIL OFL 1.1), bundled locally — no system or remote fonts at run time.
bb_fetch_zip(vazirmatn "https://github.com/rastikerdar/vazirmatn/releases/download/v33.003/vazirmatn-v33.003.zip"
  0a9afd41967e6f57096a56a181a23f81a2b999b62f1f2a4e4b26736580854fdb _vz)
bb_fetch_zip(inter "https://github.com/rsms/inter/releases/download/v4.1/Inter-4.1.zip"
  9883fdd4a49d4fb66bd8177ba6625ef9a64aa45899767dde3d36aa425756b11e _in)
set(BB_FONT_DIR ${CMAKE_BINARY_DIR}/fonts)
file(MAKE_DIRECTORY ${BB_FONT_DIR})
foreach(w Regular Medium SemiBold Bold)
  file(COPY ${_vz}/fonts/ttf/Vazirmatn-${w}.ttf DESTINATION ${BB_FONT_DIR})
  file(COPY ${_in}/extras/ttf/Inter-${w}.ttf DESTINATION ${BB_FONT_DIR})
endforeach()
file(COPY ${_vz}/OFL.txt DESTINATION ${BB_FONT_DIR})
file(RENAME ${BB_FONT_DIR}/OFL.txt ${BB_FONT_DIR}/LICENSE-Vazirmatn-OFL.txt)
file(COPY ${_in}/LICENSE.txt DESTINATION ${BB_FONT_DIR})
file(RENAME ${BB_FONT_DIR}/LICENSE.txt ${BB_FONT_DIR}/LICENSE-Inter-OFL.txt)
