# PH06-SS-I01 test targets (deferred from cmake/BBEngSubtitleStudio.cmake). The shipped shell (bb_ui with the Studio)
# headless and, on Windows, in a real Win32 window; real package manager (engineering TEST trust), trust gate, native
# host, job system and workspace storage.
if(TARGET bbf_app)
  add_executable(ss_studio_ui EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/ss_studio_ui.c" "${CMAKE_SOURCE_DIR}/src/app/bbf_pkg_gate.c")
  set_target_properties(ss_studio_ui PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
  target_include_directories(ss_studio_ui PRIVATE "${CMAKE_SOURCE_DIR}/src/ui" "${CMAKE_SOURCE_DIR}/tests/ui" "${CMAKE_SOURCE_DIR}/tests/contract")
  target_link_libraries(ss_studio_ui PRIVATE bbf_app bb_ui bb_storage bb_packages bbf_core cui::cui bb_dep_cjson)
  # I02 QF-3: real storage failure boundaries are injected by the TEST through its own SQLite connection (triggers);
  # storage-private stage walk/approval for the stage-policy fixture (as tests/storage do). Nothing in the product.
  target_link_libraries(ss_studio_ui PRIVATE bbf_sqlite3)
  target_include_directories(ss_studio_ui PRIVATE "${CMAKE_SOURCE_DIR}/src/storage")
  if(WIN32)
    target_compile_definitions(ss_studio_ui PRIVATE BB_UI_WIN32=1)
    target_link_libraries(ss_studio_ui PRIVATE shell32)
  endif()
endif()
