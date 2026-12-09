# CR-002 I01 engineering fixtures (A-CORE): test-only runtime libraries and a test engine module exercising the 1.5.0
# host services. Never staged, never installed, never signed with anything but the test-trust fixture keys.
set(_rt_dir ${CMAKE_BINARY_DIR}/test-runtimes)
add_library(bbtestrt_a SHARED bbtestrt_a.c)
set_target_properties(bbtestrt_a PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden LIBRARY_OUTPUT_DIRECTORY ${_rt_dir}
  RUNTIME_OUTPUT_DIRECTORY ${_rt_dir})
add_library(bbtestrt_b SHARED bbtestrt_b.c)
target_link_libraries(bbtestrt_b PRIVATE bbtestrt_a)
set_target_properties(bbtestrt_b PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden LIBRARY_OUTPUT_DIRECTORY ${_rt_dir}
  RUNTIME_OUTPUT_DIRECTORY ${_rt_dir} SKIP_BUILD_RPATH ON)   # no RUNPATH: A must come from the host's preload
# same file name as A, other bytes (dependency-conflict fixture)
add_library(bbtestrt_a_conflict SHARED bbtestrt_a.c)
target_compile_definitions(bbtestrt_a_conflict PRIVATE BBTESTRT_VALUE=99)
set_target_properties(bbtestrt_a_conflict PROPERTIES PREFIX "" OUTPUT_NAME bbtestrt_a C_VISIBILITY_PRESET hidden
  LIBRARY_OUTPUT_DIRECTORY ${_rt_dir}/conflict RUNTIME_OUTPUT_DIRECTORY ${_rt_dir}/conflict)
if(MINGW)
  # no import library side effects in the staged tree; MinGW links B against A's import library
  set_target_properties(bbtestrt_a bbtestrt_b PROPERTIES ARCHIVE_OUTPUT_DIRECTORY ${_rt_dir}/lib)
  set_target_properties(bbtestrt_a_conflict PROPERTIES ARCHIVE_OUTPUT_DIRECTORY ${_rt_dir}/conflict/lib)
endif()
add_library(bb_test_interop SHARED bb_test_interop.c)
target_link_libraries(bb_test_interop PRIVATE bbf_headers)
bb_target_defaults(bb_test_interop)
set_target_properties(bb_test_interop PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden
  LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test-modules/interop RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test-modules/interop)
# the same engine under a second id: depends on a load-time runtime package (bound "=1.0.0")
add_library(bb_test_interop2 SHARED bb_test_interop.c)
target_link_libraries(bb_test_interop2 PRIVATE bbf_headers)
target_compile_definitions(bb_test_interop2 PRIVATE BB_INTEROP_ID="bb.test.interop2")
bb_target_defaults(bb_test_interop2)
set_target_properties(bb_test_interop2 PROPERTIES PREFIX "" C_VISIBILITY_PRESET hidden
  LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test-modules/interop2 RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/test-modules/interop2)
# Sanitizer builds (phase03-cr002-linux): the runtime fixtures must keep the import closure a runtime package may declare.
# An instrumented .so imports libasan/libubsan, which the package manager correctly refuses as an undeclared system
# import (TMP-07), so the fixtures are built uninstrumented; the host, pm, test engine and suites stay instrumented.
if(CMAKE_C_FLAGS MATCHES "-fsanitize=")
  foreach(_rt bbtestrt_a bbtestrt_b bbtestrt_a_conflict)
    target_compile_options(${_rt} PRIVATE -fno-sanitize=all)
    target_link_options(${_rt} PRIVATE -fno-sanitize=all)
  endforeach()
endif()
