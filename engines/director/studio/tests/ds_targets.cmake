# PH05-DS-I01 test targets (see ds_inject.cmake). Real package manager (test-trust build), real native host, real trust
# gate adapter; the Director static library only for its PNG encoder (dir_host_engine, as dir_host uses it).
if(NOT TARGET bb_packages_testtrust)
  message(FATAL_ERROR "ds_lifecycle needs BB_FETCH_DEPS=ON and BB_BUILD_TESTS=ON")
endif()
if(NOT TARGET dir_host_engine)
  include(${CMAKE_SOURCE_DIR}/engines/director/tests/host/dir_host_targets.cmake)
endif()
set(_D "${CMAKE_SOURCE_DIR}/engines/director")
add_executable(ds_lifecycle EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/ds_lifecycle.c" "${_D}/tests/dir_testlib.c" "${CMAKE_SOURCE_DIR}/src/app/bbf_pkg_gate.c")
set_target_properties(ds_lifecycle PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
target_include_directories(ds_lifecycle PRIVATE "${_D}/tests" "${CMAKE_SOURCE_DIR}/src/packages" "${CMAKE_SOURCE_DIR}/engines/director/studio/candidate/director_view_v1")
target_link_libraries(ds_lifecycle PRIVATE dir_host_engine bb_packages_testtrust bbf_core bb_dep_cjson)
if(WIN32)
  target_link_libraries(ds_lifecycle PRIVATE shell32)
endif()
# Studio UI suite: the shipped shell (bb_ui with the Studio) headless and, on Windows, in a real Win32 window
if(BB_ENG_DIRECTOR_STUDIO AND TARGET bbf_app)
  add_executable(ds_studio_ui EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/ds_studio_ui.c")
  set_target_properties(ds_studio_ui PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
  target_include_directories(ds_studio_ui PRIVATE "${CMAKE_SOURCE_DIR}/src/ui" "${CMAKE_SOURCE_DIR}/tests/ui" "${CMAKE_SOURCE_DIR}/tests/contract"
                             "${CMAKE_SOURCE_DIR}/engines/director/studio/candidate/director_view_v1")
  # PH05-DS-I03 (QA02-F3): the storage test-hook variant (BB_STG_TEST_HOOKS) puts content items into the server-only
  # stages scheduled / published as tests/storage does; its objects take precedence over the bb_storage archive members
  target_link_libraries(ds_studio_ui PRIVATE bb_storage_testhooks ${BB_STORAGE_SQLITE_TARGET} bbf_app bb_ui bb_storage bb_packages bbf_core cui::cui bb_dep_cjson)
  target_include_directories(ds_studio_ui PRIVATE "${CMAKE_SOURCE_DIR}/src/storage")
  if(WIN32)
    target_compile_definitions(ds_studio_ui PRIVATE BB_UI_WIN32=1)
    target_link_libraries(ds_studio_ui PRIVATE shell32)
  endif()
endif()
