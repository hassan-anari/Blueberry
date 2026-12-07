# tests/acceptance — E-QA independent acceptance suite (owner E-QA). Picked up by the root build when present.
# Exit codes: 0 PASS, 1 FAIL, 79 BLOCKED (service not implemented) -> CTest reports "Skipped", never "Passed".
find_package(Threads REQUIRED)
set(_qa_suites qa_abi qa_crypto qa_net_policy qa_platform qa_jobs qa_host qa_storage qa_settings qa_packages qa_ui qa_app)
foreach(s ${_qa_suites})
  bb_add_test(${s} acceptance ${CMAKE_CURRENT_SOURCE_DIR}/${s}.c)
  target_include_directories(${s} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(${s} PRIVATE Threads::Threads)
  target_compile_definitions(${s} PRIVATE QA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
  if(NOT BB_FAULT_INJECTION)
    target_compile_definitions(${s} PRIVATE QA_NO_FAULT_INJECTION=1)
  endif()
  set_tests_properties(${s} PROPERTIES SKIP_RETURN_CODE 79 TIMEOUT 120)
endforeach()
