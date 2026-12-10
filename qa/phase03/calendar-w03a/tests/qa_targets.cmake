# QA-only (PH03-W03-QA01). Append to tests/ui/CMakeLists.txt in a QA build tree; never part of the product build.
if(TARGET test_ui_calendar)
  add_executable(qa_cal06_probe ${CMAKE_SOURCE_DIR}/qa/phase03/calendar-w03a/tests/qa_cal06_probe.c)
  target_include_directories(qa_cal06_probe PRIVATE $<TARGET_PROPERTY:test_ui_calendar,INCLUDE_DIRECTORIES>)
  target_compile_definitions(qa_cal06_probe PRIVATE BB_TEST_WORK_DIR="${CMAKE_BINARY_DIR}/test-work")
  target_link_libraries(qa_cal06_probe PRIVATE $<TARGET_PROPERTY:test_ui_calendar,LINK_LIBRARIES>)
endif()
