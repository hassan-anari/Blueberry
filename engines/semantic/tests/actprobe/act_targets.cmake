# PH06-SEM-ACT01 activation probe targets (TEST/CI only, EXCLUDE_FROM_ALL; never staged or installed).
#   bbsem_activation  the host-side activation controller + installer (engines/semantic/activation), static
#   sem_act_probe     unit (in-memory backend) | host (real PM + host + hosting module + fake plugin) | real DIST (Windows)
include(${CMAKE_CURRENT_LIST_DIR}/../svcprobe/svc_targets.cmake)
set(_act ${CMAKE_CURRENT_LIST_DIR}/../../activation)
add_library(bbsem_activation STATIC EXCLUDE_FROM_ALL ${_act}/bbsem_act.c ${_act}/bbsem_install.c ${_act}/bbsem_ra_adapter.c)
target_include_directories(bbsem_activation PUBLIC ${_act} ${CMAKE_SOURCE_DIR}/include PRIVATE ${CMAKE_SOURCE_DIR}/src/core)
target_link_libraries(bbsem_activation PUBLIC bbf_core bb_dep_cjson)
set_target_properties(bbsem_activation PROPERTIES C_STANDARD 99)
add_executable(sem_act_probe EXCLUDE_FROM_ALL ${CMAKE_CURRENT_LIST_DIR}/sem_act_probe.c ${CMAKE_SOURCE_DIR}/tests/packages/pkg_fixture.c
               ${CMAKE_SOURCE_DIR}/src/app/bbf_pkg_gate.c)
target_link_libraries(sem_act_probe PRIVATE bbsem_activation bb_packages_testtrust bbf_core bb_dep_cjson bb_dep_miniz bb_dep_monocypher)
target_compile_definitions(sem_act_probe PRIVATE ${BB_PKG_TEST_DEFS}
  BB_SEM_FIXTURES="${CMAKE_CURRENT_LIST_DIR}/../fixtures" BB_SEM_FAKE_PLUGIN="$<TARGET_FILE:bbss_fake_svc>"
  BB_SEMHOST_MOD="$<TARGET_FILE:bb_sem_svchost>" BB_SEMHOST_PROD_MOD="$<TARGET_FILE:bb_sem_svchost_prod>"
  BB_COMPOSE_FIXTURE="${CMAKE_SOURCE_DIR}/contracts/v1/fixtures/native/op-subtitle-compose-request.json"
  BB_SUB_ENGINE_MANIFEST="${CMAKE_SOURCE_DIR}/engines/subtitle/engine_manifest.json")
target_include_directories(sem_act_probe PRIVATE ${CMAKE_SOURCE_DIR}/src/core ${CMAKE_SOURCE_DIR}/tests/contract ${CMAKE_SOURCE_DIR}/src/packages
  ${CMAKE_SOURCE_DIR}/src/update ${CMAKE_SOURCE_DIR}/tests/packages)
if(WIN32)
  target_link_libraries(sem_act_probe PRIVATE ws2_32 psapi)
endif()
add_dependencies(sem_act_probe bb_sem_svchost bb_sem_svchost_prod bbss_fake_svc)
