# PH06-J-MODEL01 svcprobe targets (TEST/CI only, EXCLUDE_FROM_ALL; never staged or installed).
#   bb_sem_svchost       test engine module hosting the private semantic component, TEST pins (fake model fixture)
#   bb_sem_svchost_prod  the same module over the PRODUCT component build (must refuse the model route)
#   bb_sem_svchost_eng   the same module over the ENGINEERING component build (production pins; real ORT runtime package)
#   bbss_fake_svc        the fake bbss plugin as a runtime-package library
#   sem_svc_probe        real package manager (test trust) + real trust gate + real host
if(NOT TARGET bb_packages_testtrust)
  message(FATAL_ERROR "sem_svc_probe needs BB_FETCH_DEPS=ON and BB_BUILD_TESTS=ON (real package manager, test trust)")
endif()
set(_sem ${CMAKE_CURRENT_LIST_DIR}/../..)
set(_sem_src ${_sem}/src/bbsem_core.c ${_sem}/src/bbsem_input.c ${_sem}/src/bbsem_model.c ${_sem}/src/bbsem_plat.c
             ${_sem}/src/bbsem_rules.c ${_sem}/src/bbsem_sha256.c ${_sem}/src/bbsem_text.c ${_sem}/src/bbsem_wordpiece.c)
set(_mods ${CMAKE_BINARY_DIR}/semsvc-modules)
foreach(_v "bb_sem_svchost|bb.test.semhost|bb.test.interop@1|BBSEM_TEST_PINS,BBSEM_ENGINEERING_RUNTIME"
           "bb_sem_svchost_prod|bb.test.semhost.prod|bb.test.interop@1|BBSEM_PRODUCT_VARIANT"
           "bb_sem_svchost_eng|bb.test.semhost.eng|bb.test.interop@1|BBSEM_ENGINEERING_RUNTIME")
  string(REPLACE "|" ";" _p "${_v}")
  list(GET _p 0 _t)
  list(GET _p 1 _id)
  list(GET _p 2 _cap)
  list(GET _p 3 _defs)
  string(REPLACE "," ";" _defs "${_defs}")
  add_library(${_t} SHARED EXCLUDE_FROM_ALL ${CMAKE_CURRENT_LIST_DIR}/bb_sem_svchost.c ${_sem_src})
  target_include_directories(${_t} PRIVATE ${_sem}/include ${_sem}/src ${CMAKE_SOURCE_DIR}/include)
  target_link_libraries(${_t} PRIVATE bbf_headers bb_dep_cjson)
  target_compile_definitions(${_t} PRIVATE BB_SEMHOST_ID="${_id}" BB_SEMHOST_CAP="${_cap}" BBSEM_WITH_BBF_SERVICES ${_defs})
  set_target_properties(${_t} PROPERTIES PREFIX "" C_STANDARD 99 C_VISIBILITY_PRESET hidden
    LIBRARY_OUTPUT_DIRECTORY ${_mods}/${_t} RUNTIME_OUTPUT_DIRECTORY ${_mods}/${_t})
  if(WIN32)
    target_link_libraries(${_t} PRIVATE psapi)
  else()
    target_link_libraries(${_t} PRIVATE dl pthread m)
  endif()
endforeach()
add_library(bbss_fake_svc SHARED EXCLUDE_FROM_ALL ${_sem}/tests/fake_plugin.c)
target_include_directories(bbss_fake_svc PRIVATE ${_sem}/include)
set_target_properties(bbss_fake_svc PROPERTIES PREFIX "" OUTPUT_NAME bbss_fake LIBRARY_OUTPUT_DIRECTORY ${_mods}/rt RUNTIME_OUTPUT_DIRECTORY ${_mods}/rt)
add_executable(sem_svc_probe EXCLUDE_FROM_ALL ${CMAKE_CURRENT_LIST_DIR}/sem_svc_probe.c ${CMAKE_SOURCE_DIR}/tests/packages/pkg_fixture.c
               ${CMAKE_SOURCE_DIR}/src/app/bbf_pkg_gate.c)
target_link_libraries(sem_svc_probe PRIVATE bb_packages_testtrust bbf_core bb_dep_cjson bb_dep_miniz bb_dep_monocypher)
target_compile_definitions(sem_svc_probe PRIVATE ${BB_PKG_TEST_DEFS}
  BB_SEM_FIXTURES="${_sem}/tests/fixtures" BB_SEM_FAKE_PLUGIN="$<TARGET_FILE:bbss_fake_svc>"
  BB_SEMHOST_MOD="$<TARGET_FILE:bb_sem_svchost>" BB_SEMHOST_PROD_MOD="$<TARGET_FILE:bb_sem_svchost_prod>"
  BB_SEMHOST_ENG_MOD="$<TARGET_FILE:bb_sem_svchost_eng>")
target_include_directories(sem_svc_probe PRIVATE ${CMAKE_SOURCE_DIR}/tests/contract ${CMAKE_SOURCE_DIR}/src/packages
  ${CMAKE_SOURCE_DIR}/src/update ${CMAKE_SOURCE_DIR}/tests/packages)
if(WIN32)
  target_link_libraries(sem_svc_probe PRIVATE ws2_32 psapi)
endif()
add_dependencies(sem_svc_probe bb_sem_svchost bb_sem_svchost_prod bb_sem_svchost_eng bbss_fake_svc)
