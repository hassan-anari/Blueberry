# Assembles the distribution folders (Phase 01R-C, see docs/phase01/agent-a/remediation/MODULAR_RUNTIME_BOUNDARIES.md):
#   ${STAGE}/runtime/BlueberryLab   user runtime: bb_lab.exe + the FFmpeg DLLs it imports + fonts + notices
#   ${STAGE}/qa/BlueberryLab        QA/dev overlay: bbmedia.exe, ui_text_probe.exe, self-test scripts (fixtures added by CI)
#   ${STAGE}/asr/BlueberryLab       optional local ASR component: bbasr.exe, model download script, whisper notice
# Overlays extract into the same BlueberryLab folder; no file exists in more than one component.
# Only the six FFmpeg libraries the code links are copied (never a glob of everything in bin/).
set(RT ${STAGE}/runtime/BlueberryLab)
set(QA ${STAGE}/qa/BlueberryLab)
set(ASR ${STAGE}/asr/BlueberryLab)
file(REMOVE_RECURSE ${STAGE}/runtime ${STAGE}/qa ${STAGE}/asr)
file(MAKE_DIRECTORY ${RT}/fonts ${RT}/subtitle_fonts ${RT}/licenses ${QA} ${ASR}/models ${ASR}/licenses)

# UI fonts: the four weights bb_design.c loads per family.
file(GLOB _fonts ${FONTS}/*.ttf)
file(COPY ${_fonts} DESTINATION ${RT}/fonts)
# Subtitle font library (separate folder, owner typography rule): the subtitle styles use the
# family + bold flag only, so libass needs Regular and Bold of each bundled family; users add their
# own licensed fonts with "Import font" (copied into this folder).
foreach(f Vazirmatn-Regular Vazirmatn-Bold Inter-Regular Inter-Bold)
  file(COPY ${FONTS}/${f}.ttf DESTINATION ${RT}/subtitle_fonts)
endforeach()
file(COPY ${FONTS}/LICENSE-Vazirmatn-OFL.txt ${FONTS}/LICENSE-Inter-OFL.txt DESTINATION ${RT}/licenses)

# FFmpeg: exactly the libraries in target_link_libraries(bb_ffmpeg ...) of CMakeLists.txt
foreach(lib avcodec avformat avfilter avutil swresample swscale)
  file(GLOB _d ${FFMPEG}/bin/${lib}-*.dll ${FFMPEG}/lib/lib${lib}.so.*)
  list(LENGTH _d _n)
  if(_n EQUAL 0)
    message(WARNING "FFmpeg library ${lib} not found in ${FFMPEG}")
  endif()
  if(_d)
    file(COPY ${_d} DESTINATION ${RT})
  endif()
endforeach()
# FFmpeg licence + build record (configure flags, pinned sources) from build_ffmpeg.sh, or the prebuilt zip's licence
if(EXISTS ${FFMPEG}/share/blueberry)
  file(GLOB _lic ${FFMPEG}/share/blueberry/LICENSE-*.txt)
  file(COPY ${_lic} DESTINATION ${RT}/licenses)
  foreach(f CONFIGURE_FLAGS.txt SOURCES.txt)
    if(EXISTS ${FFMPEG}/share/blueberry/${f})
      configure_file(${FFMPEG}/share/blueberry/${f} ${RT}/licenses/FFmpeg-${f} COPYONLY)
    endif()
  endforeach()
elseif(EXISTS ${FFMPEG}/LICENSE.txt)
  configure_file(${FFMPEG}/LICENSE.txt ${RT}/licenses/LICENSE-FFmpeg-LGPL.txt COPYONLY)
endif()
configure_file(${CUI_SRC}/LICENSE ${RT}/licenses/LICENSE-CUI-MIT.txt COPYONLY)
configure_file(${CUI_SRC}/THIRD_PARTY.md ${RT}/licenses/CUI-THIRD_PARTY.md COPYONLY)
foreach(f LICENSE-Inter.txt LICENSE-Geist.txt LICENSE-Lucide.txt)
  configure_file(${CUI_SRC}/assets/fonts/${f} ${RT}/licenses/CUI-${f} COPYONLY)
endforeach()
configure_file(${CUI_SRC}/third_party/LICENSE-Unicode.txt ${RT}/licenses/LICENSE-Unicode.txt COPYONLY)
file(WRITE ${RT}/licenses/SQLite-PUBLIC-DOMAIN.txt "SQLite is in the public domain: https://sqlite.org/copyright.html\n")
configure_file(${SRC}/package/README.txt ${RT}/README.txt COPYONLY)
configure_file(${SRC}/package/run_benchmark.cmd ${RT}/run_benchmark.cmd COPYONLY)
configure_file(${SRC}/package/hw_diagnostics.cmd ${RT}/hw_diagnostics.cmd COPYONLY)

# QA / dev overlay
configure_file(${SRC}/package/run_selftest.cmd ${QA}/run_selftest.cmd COPYONLY)
configure_file(${SRC}/package/README-QA.txt ${QA}/README-QA.txt COPYONLY)

# Optional ASR component
if(WHISPER_SRC AND EXISTS ${WHISPER_SRC}/LICENSE)
  configure_file(${WHISPER_SRC}/LICENSE ${ASR}/licenses/LICENSE-whisper.cpp-MIT.txt COPYONLY)
endif()
configure_file(${SRC}/package/MODELS.md ${ASR}/MODELS.md COPYONLY)
configure_file(${SRC}/package/models.ps1 ${ASR}/models/download_models.ps1 COPYONLY)
