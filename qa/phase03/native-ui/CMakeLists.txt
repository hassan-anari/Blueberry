# E-QA PH03-E05 (owner: E-QA). Independent native UI acceptance of PR #33, included from tests/acceptance/CMakeLists.txt.
# Headless software-rendered shell (BB_UI_NATIVE); otherwise BLOCKED, never PASS.
if(BB_UI_NATIVE AND TARGET cui::cui)
  bb_add_test(qa_ph03_ui acceptance ${CMAKE_CURRENT_SOURCE_DIR}/qa_ph03_ui.c)
  target_include_directories(qa_ph03_ui PRIVATE ${CMAKE_SOURCE_DIR}/src/ui ${CMAKE_SOURCE_DIR}/tests/ui)
  target_link_libraries(qa_ph03_ui PRIVATE cui::cui)
  set_tests_properties(qa_ph03_ui PROPERTIES LABELS "acceptance;ui" TIMEOUT 300)
else()
  add_test(NAME qa_ph03_ui COMMAND ${CMAKE_COMMAND} -E echo
    "QA-SUMMARY suite=ph03_ui pass=0 fail=0 blocked=1 open=0 unavailable_by_config=0 verdict=BLOCKED (needs BB_UI_NATIVE headless shell)")
  set_tests_properties(qa_ph03_ui PROPERTIES LABELS acceptance SKIP_REGULAR_EXPRESSION "verdict=BLOCKED")
endif()
