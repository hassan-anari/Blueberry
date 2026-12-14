# A-CORE contract tests (contract v1.1.0).
bb_add_test(test_status contract test_status.c)
bb_add_test(test_abi contract test_abi.c)
target_link_libraries(test_abi PRIVATE bb_test_module_static)
bb_add_test(test_stubs contract test_stubs.c)
# configuration awareness: owners' directories set these when their real implementation is compiled
# (C: BB_STORAGE_REAL; B: BB_UI_NATIVE; D: BB_PACKAGES_REAL)
target_compile_definitions(test_stubs PRIVATE BB_REAL_STORAGE=$<BOOL:${BB_STORAGE_REAL}>
  BB_REAL_PACKAGES=$<BOOL:${BB_PACKAGES_REAL}> BB_REAL_UI=$<BOOL:${BB_UI_NATIVE}>)

# Header self-containment: each public header compiles alone, C99 -pedantic, as the first include of a TU.
file(GLOB BB_PUBLIC_HEADERS RELATIVE ${CMAKE_SOURCE_DIR}/include/bbf ${CMAKE_SOURCE_DIR}/include/bbf/*.h)
set(_tus "")
foreach(h ${BB_PUBLIC_HEADERS})
  string(REPLACE ".h" "" stem ${h})
  set(tu ${CMAKE_CURRENT_BINARY_DIR}/selfcontained_${stem}.c)
  file(WRITE ${tu} "#include \"bbf/${h}\"\n#include \"bbf/${h}\" /* include guard */\ntypedef int bb_selfcontained_${stem};\n")
  list(APPEND _tus ${tu})
endforeach()
add_library(test_headers_selfcontained OBJECT ${_tus})
target_link_libraries(test_headers_selfcontained PRIVATE bbf_headers)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(test_headers_selfcontained PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
# Also compile every header as C++ when a C++ compiler is available (extern "C" guards).
include(CheckLanguage)
check_language(CXX)
if(CMAKE_CXX_COMPILER)
  enable_language(CXX)
  set(cxx_tu ${CMAKE_CURRENT_BINARY_DIR}/headers_cxx.cpp)
  set(body "")
  foreach(h ${BB_PUBLIC_HEADERS})
    string(APPEND body "#include \"bbf/${h}\"\n")
  endforeach()
  file(WRITE ${cxx_tu} "${body}int bb_headers_cxx_ok = 1;\n")
  add_library(test_headers_cxx OBJECT ${cxx_tu})
  target_link_libraries(test_headers_cxx PRIVATE bbf_headers)
  set_target_properties(test_headers_cxx PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON)
endif()
bb_add_test(test_abi_layout contract test_abi_layout.c)

# native 1.6.0 admission candidate (BB-PRODUCT-ADMISSION02): contracts/v1/native mirrors the admitted Content Domain
# headers byte for byte (NATIVE_ADMISSION.md §10 step 2); director_view@1 is checked by tests/interop (DV-ABI).
# native 1.7.0 (BB-PRODUCT-INT05, DA-8 / A-C2): + bbf_content_batch.h and bbf_storage_research.h.
foreach(_m bbf_storage_revision.h bbf_content_policy.h bbf_content_batch.h bbf_storage_research.h)
  add_test(NAME test_native_mirror_${_m} COMMAND ${CMAKE_COMMAND} -E compare_files
           ${CMAKE_SOURCE_DIR}/include/bbf/${_m} ${CMAKE_SOURCE_DIR}/contracts/v1/native/${_m})
  set_tests_properties(test_native_mirror_${_m} PROPERTIES LABELS "contract" TIMEOUT 30)
endforeach()
