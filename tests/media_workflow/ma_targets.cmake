# PH06-MA-I01 test targets (included by cmake/BBEngMediaWorkflow.cmake when BB_BUILD_TESTS=ON).
bb_add_test(ma_core_test media_workflow ${CMAKE_SOURCE_DIR}/tests/media_workflow/ma_core_test.c)
target_include_directories(ma_core_test PRIVATE ${CMAKE_SOURCE_DIR}/src/ui ${CMAKE_SOURCE_DIR}/src/core)
target_link_libraries(ma_core_test PRIVATE bb_dep_cjson)
target_compile_definitions(ma_core_test PRIVATE MA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
set_tests_properties(ma_core_test PROPERTIES TIMEOUT 120)
# ma_func: functional suite over the real package manager / gate / host / storage and the product's own bb_media code
# (linked through bbf_app -> bb_ui). Needs the issued Windows x64 packages and fixtures: run by the CI workflow only.
add_executable(ma_func ${CMAKE_SOURCE_DIR}/tests/media_workflow/ma_func.c ${CMAKE_SOURCE_DIR}/tests/packages/pkg_fixture.c)
target_link_libraries(ma_func PRIVATE bbf_app bb_dep_cjson bb_dep_miniz bb_dep_monocypher)
target_compile_definitions(ma_func PRIVATE ${BB_PKG_TEST_DEFS})
target_include_directories(ma_func PRIVATE ${CMAKE_SOURCE_DIR}/src/ui ${CMAKE_SOURCE_DIR}/tests/contract ${CMAKE_SOURCE_DIR}/tests/packages
  ${CMAKE_SOURCE_DIR}/src/packages ${CMAKE_SOURCE_DIR}/src/update ${CMAKE_SOURCE_DIR}/src/core ${CMAKE_SOURCE_DIR}/contracts/v1/native)
if(WIN32)
  target_link_libraries(ma_func PRIVATE ws2_32 psapi)
endif()
target_compile_options(ma_core_test PRIVATE $<$<C_COMPILER_ID:GNU>:-Wno-format-truncation>)
target_compile_options(ma_func PRIVATE $<$<C_COMPILER_ID:GNU>:-Wno-format-truncation>)
# PH06-MA-I02 MA-06: producer -> consumer handoff test, built ONLY in the combined engineering configuration
# (BB_ENG_SUBTITLE_STUDIO=ON from PR #93 + BB_ENG_MEDIA_WORKFLOW=ON), which exists only in the CI merge job.
if(BB_ENG_SUBTITLE_STUDIO AND TARGET bbf_app)
  add_executable(ma_ss_handoff EXCLUDE_FROM_ALL ${CMAKE_SOURCE_DIR}/tests/media_workflow/ma_ss_handoff.c ${CMAKE_SOURCE_DIR}/src/app/bbf_pkg_gate.c)
  set_target_properties(ma_ss_handoff PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
  target_include_directories(ma_ss_handoff PRIVATE ${CMAKE_SOURCE_DIR}/src/ui ${CMAKE_SOURCE_DIR}/tests/ui ${CMAKE_SOURCE_DIR}/tests/contract)
  target_link_libraries(ma_ss_handoff PRIVATE bbf_app bb_ui bb_storage bb_packages bbf_core cui::cui bb_dep_cjson)
  if(WIN32)
    target_compile_definitions(ma_ss_handoff PRIVATE BB_UI_WIN32=1)
    target_link_libraries(ma_ss_handoff PRIVATE shell32)
  endif()
  target_compile_options(ma_ss_handoff PRIVATE $<$<C_COMPILER_ID:GNU>:-Wno-format-truncation>)
endif()
# PH06-MA-I03 (shared transcript contract candidate, PR #115): Media-owned conformance suite over
# contracts/v1/fixtures/transcript (+ the producer checkpoint for the combined MA-06 D1 test) and the atomic part-set
# matrix on the real storage. Both link the storage objects WITH test hooks (raw SQL for the tampered-row fixture and the
# snapshots, the fault VFS, the legacy stage fixture writer, the linked-authority writer), exactly like tests/storage.
if(TARGET bb_storage_testhooks)
  foreach(_ma ma_conformance ma_tx_test)
    bb_add_test(${_ma} media_workflow ${CMAKE_SOURCE_DIR}/tests/media_workflow/${_ma}.c ${CMAKE_SOURCE_DIR}/tests/storage/stg_test_util.c)
    target_include_directories(${_ma} PRIVATE ${CMAKE_SOURCE_DIR}/src/ui ${CMAKE_SOURCE_DIR}/src/core ${CMAKE_SOURCE_DIR}/src/storage ${CMAKE_SOURCE_DIR}/tests/storage)
    target_link_libraries(${_ma} PRIVATE bb_storage_testhooks ${BB_STORAGE_SQLITE_TARGET} bb_dep_cjson)
    target_compile_definitions(${_ma} PRIVATE MA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    target_compile_options(${_ma} PRIVATE $<$<C_COMPILER_ID:GNU>:-Wno-format-truncation>)
    if(WIN32)
      target_link_libraries(${_ma} PRIVATE shell32)
    else()
      find_package(Threads REQUIRED)
      target_link_libraries(${_ma} PRIVATE Threads::Threads)
    endif()
    set_tests_properties(${_ma} PROPERTIES TIMEOUT 300)
  endforeach()
endif()
# PH06-MA-I04: headless regression of the OV-03 drawer presentation (B1 containment + scrolling, keyboard reveal, unique
# Cancel names, named progress) at 1280x720 and 1600x1000, EN and FA, on A's real job service. Not a Windows GUI result.
if(TARGET bb_ui)
  bb_add_test(ma_present_test media_workflow ${CMAKE_SOURCE_DIR}/tests/media_workflow/ma_present_test.c)
  target_include_directories(ma_present_test PRIVATE ${CMAKE_SOURCE_DIR}/src/ui ${CMAKE_SOURCE_DIR}/tests/ui)
  target_link_libraries(ma_present_test PRIVATE cui::cui)
  target_compile_definitions(ma_present_test PRIVATE BB_UI_EVIDENCE="${CMAKE_BINARY_DIR}/ui-evidence")
  set_tests_properties(ma_present_test PROPERTIES TIMEOUT 300)
endif()
