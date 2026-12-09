# L-AGENT-UI tests (owner: L-AGENT-UI). The fixture backend is test/preview code only (never in blueberry.exe).
add_library(bb_agent_fixture STATIC bb_agent_fixture.c)
target_link_libraries(bb_agent_fixture PUBLIC bb_agent bbf_api bbf_core)
target_include_directories(bb_agent_fixture PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# portable: every configuration (stubs included)
bb_add_test(test_agent_core ui test_agent_core.c)
target_link_libraries(test_agent_core PRIVATE bb_agent_fixture bb_agent)
target_compile_definitions(test_agent_core PRIVATE BB_SOURCE_DIR="${CMAKE_SOURCE_DIR}" BB_TEST_WORK_DIR="${CMAKE_BINARY_DIR}/test-work/agent")
set_tests_properties(test_agent_core PROPERTIES TIMEOUT 120)
