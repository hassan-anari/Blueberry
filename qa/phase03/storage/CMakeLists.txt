# E-QA PH03-E04 (owner: E-QA). Independent storage acceptance of PR #34, included from tests/acceptance/CMakeLists.txt.
# Real SQLite only: in the stub configuration the suite reports BLOCKED (never PASS).
if(BB_STORAGE_REAL AND TARGET bb_storage_testhooks)
  bb_add_test(qa_ph03_storage acceptance ${CMAKE_CURRENT_SOURCE_DIR}/qa_ph03_storage.c ${CMAKE_SOURCE_DIR}/tests/storage/stg_test_util.c)
  target_include_directories(qa_ph03_storage PRIVATE ${CMAKE_SOURCE_DIR}/src/storage ${CMAKE_SOURCE_DIR}/tests/storage)
  target_compile_definitions(qa_ph03_storage PRIVATE QA_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
  target_link_libraries(qa_ph03_storage PRIVATE bb_storage_testhooks ${BB_STORAGE_SQLITE_TARGET})
  if(WIN32)
    target_link_libraries(qa_ph03_storage PRIVATE shell32)
  else()
    find_package(Threads REQUIRED)
    target_link_libraries(qa_ph03_storage PRIVATE Threads::Threads)
  endif()
  set_tests_properties(qa_ph03_storage PROPERTIES LABELS "acceptance;storage" TIMEOUT 300)
else()
  add_test(NAME qa_ph03_storage COMMAND ${CMAKE_COMMAND} -E echo
    "QA-SUMMARY suite=ph03_storage pass=0 fail=0 blocked=1 open=0 unavailable_by_config=0 verdict=BLOCKED (needs real SQLite storage)")
  set_tests_properties(qa_ph03_storage PROPERTIES LABELS acceptance SKIP_REGULAR_EXPRESSION "verdict=BLOCKED")
endif()
