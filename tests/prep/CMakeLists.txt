# PRV-R09 model preparation tests. Owner: PRV-R09.
#   test_prep_production  PRODUCTION bb_prep + bb_packages: seams refused, compiled-in recipes exact, nothing substituted
#   test_prep_fixture     bb_prep_testseam + bb_packages_testtrust through tests/prep/run_prep_tests.py (loopback fixture
#                         server, fixture recipes, host Python as the runtime seam). No weights, no external network.
if(NOT TARGET bb_prep OR NOT TARGET bb_prep_testseam)
  return()
endif()
add_executable(test_prep_production test_prep_production.c)
target_link_libraries(test_prep_production PRIVATE bb_prep bb_packages bbf_core bb_dep_cjson)
target_include_directories(test_prep_production PRIVATE ${CMAKE_SOURCE_DIR}/tests/contract)
add_test(NAME test_prep_production COMMAND test_prep_production)
set_tests_properties(test_prep_production PROPERTIES LABELS "prep" TIMEOUT 60)

# D02 A: the REAL composition publishes its bound data root to model preparation (production libraries, bbf_app)
bb_add_test(test_prep_binding packages test_prep_binding.c)
target_include_directories(test_prep_binding PRIVATE ${CMAKE_SOURCE_DIR}/src/app)
target_link_libraries(test_prep_binding PRIVATE bb_prep bb_dep_cjson)
set_tests_properties(test_prep_binding PROPERTIES LABELS "prep" TIMEOUT 120)

add_executable(test_prep_bin test_prep.c ${CMAKE_SOURCE_DIR}/tests/packages/pkg_fixture.c)
target_link_libraries(test_prep_bin PRIVATE bb_prep_testseam bb_packages_testtrust bbf_core bb_dep_cjson bb_dep_miniz bb_dep_monocypher)
target_compile_definitions(test_prep_bin PRIVATE ${BB_PKG_TEST_DEFS})
target_include_directories(test_prep_bin PRIVATE ${CMAKE_SOURCE_DIR}/tests/contract ${CMAKE_SOURCE_DIR}/src/packages
                           ${CMAKE_SOURCE_DIR}/tests/packages)
if(WIN32)
  target_link_libraries(test_prep_bin PRIVATE ws2_32)
endif()
# PRV-INT01 (Issue #136 F, generic phase03-build run 49157480227): the fixture "issued" ASR identity is minted by the
# fixture interpreter, and gen_prep_recipes.py refuses (exact digest, unchanged) any interpreter whose deflate does not
# reproduce the pinned zlib-1.x bytes. FindPython on Windows consults the registry FIRST and so picked the runner's hosted
# CPython 3.15.x (zlib-ng) over the locked MSYS2 UCRT64 interpreter whenever no Python3_EXECUTABLE was passed (only the
# dedicated R09 workflow passed it). The fixture interpreter is now chosen deterministically, in this order:
#   1. BB_PREP_FIXTURE_PYTHON (explicit override);
#   2. on Windows, the interpreter of the locked toolchain prefix beside the C compiler (<prefix>/bin/python.exe: the
#      SHA-256-locked MSYS2 UCRT64 python + zlib of tools/ci/msys2-ucrt64.lock, the path proven by run 49157475254);
#   3. Python3_EXECUTABLE as found WITHOUT the Windows registry (PATH/location order only).
# Nothing is excluded or relaxed: an interpreter that cannot reproduce the pinned identity still fails the test.
set(BB_PREP_FIXTURE_PYTHON "" CACHE FILEPATH "Interpreter that mints the prep fixture identities (empty: deterministic choice)")
set(_bb_prep_py "${BB_PREP_FIXTURE_PYTHON}")
if(NOT _bb_prep_py AND WIN32)
  get_filename_component(_bb_cc_dir "${CMAKE_C_COMPILER}" DIRECTORY)
  foreach(_c python.exe python3.exe)
    if(NOT _bb_prep_py AND EXISTS "${_bb_cc_dir}/${_c}")
      set(_bb_prep_py "${_bb_cc_dir}/${_c}")
    endif()
  endforeach()
endif()
if(NOT _bb_prep_py)
  set(Python3_FIND_REGISTRY NEVER)
  set(Python3_FIND_STRATEGY LOCATION)
  find_package(Python3 COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    set(_bb_prep_py "${Python3_EXECUTABLE}")
  endif()
endif()
if(_bb_prep_py)
  execute_process(COMMAND "${_bb_prep_py}" -c "import sys, zlib; print(sys.version.split()[0], zlib.ZLIB_VERSION, getattr(zlib, 'ZLIB_RUNTIME_VERSION', '?'), 'zlib-ng=' + getattr(zlib, 'ZLIBNG_VERSION', 'no'))"
                  OUTPUT_VARIABLE _bb_prep_py_id OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  message(STATUS "PRV-R09 prep fixture interpreter: ${_bb_prep_py} (${_bb_prep_py_id})")
  add_test(NAME test_prep_fixture COMMAND "${_bb_prep_py}" ${CMAKE_CURRENT_SOURCE_DIR}/run_prep_tests.py
           $<TARGET_FILE:test_prep_bin> ${CMAKE_CURRENT_BINARY_DIR}/fixture-world)
  set_tests_properties(test_prep_fixture PROPERTIES LABELS "prep" TIMEOUT 300)
endif()
