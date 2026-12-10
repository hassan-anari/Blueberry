if(NOT TARGET bb_packages_testtrust)
  message(FATAL_ERROR "dir_host needs BB_FETCH_DEPS=ON and BB_BUILD_TESTS=ON (real package manager, test trust)")
endif()
# the Director engine compiled from engines/director as a static library for the in-process Studio path and the legacy
# reference (the product path loads the CANONICAL packaged bb_director.dll through the real host instead)
set(_D "${CMAKE_SOURCE_DIR}/engines/director")
include("${_D}/cmake/DirectorDeps.cmake")
add_library(dir_host_engine STATIC
  ${_D}/src/core/bb3d_json.c ${_D}/src/core/bb3d_sys.c ${_D}/src/core/bb3d_scene.c ${_D}/src/core/bb3d_mesh.c ${_D}/src/core/bb3d_assets.c
  ${_D}/src/core/bb3d_render.c ${_D}/src/core/bb3d_glb.c ${_D}/src/core/bb3d_proc.c ${_D}/src/core/bb3d_material.c
  ${_D}/src/engine/dir_buf.c ${_D}/src/engine/dir_scene.c ${_D}/src/engine/dir_catalog.c ${_D}/src/engine/dir_assets.c ${_D}/src/engine/dir_render.c
  ${_D}/src/engine/dir_gpu.c ${_D}/src/engine/dir_engine.c ${_D}/src/engine/dir_view.c)
set_target_properties(dir_host_engine PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(dir_host_engine PUBLIC ${_D}/src/core ${_D}/src/engine ${_D}/gpu ${D3_THIRD_PARTY_INCLUDE} ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/contracts/v1/native)
target_compile_definitions(dir_host_engine PRIVATE DIR_BUILD_INFO="dir_host static" DIR_ENGINE_VERSION="0.6.0")
# the engine's private JSON reader (bb3d_json.c) shares function names with the Core's src/net/bbf_json.c; in this one
# test executable the engine copy is renamed (inside a DLL they never meet: only bbf_module_entry is exported)
target_compile_definitions(dir_host_engine PUBLIC bj_at=dirhost_bj_at bj_child=dirhost_bj_child bj_default_limits=dirhost_bj_default_limits bj_free=dirhost_bj_free bj_get=dirhost_bj_get bj_parse=dirhost_bj_parse bj_root=dirhost_bj_root bjw_arr_begin=dirhost_bjw_arr_begin bjw_arr_end=dirhost_bjw_arr_end bjw_bool=dirhost_bjw_bool bjw_free=dirhost_bjw_free bjw_init=dirhost_bjw_init bjw_int=dirhost_bjw_int bjw_num=dirhost_bjw_num bjw_obj_begin=dirhost_bjw_obj_begin bjw_obj_end=dirhost_bjw_obj_end bjw_raw=dirhost_bjw_raw bjw_str=dirhost_bjw_str bjw_vec3=dirhost_bjw_vec3)
if(NOT WIN32)
  target_compile_definitions(dir_host_engine PUBLIC _POSIX_C_SOURCE=200809L)
  target_link_libraries(dir_host_engine PUBLIC m ${CMAKE_DL_LIBS} pthread)
else()
  target_link_libraries(dir_host_engine PUBLIC psapi -Wl,-Bstatic pthread -Wl,-Bdynamic)
endif()
add_executable(dir_host EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/dir_host.c" "${_D}/tests/dir_testlib.c" "${CMAKE_SOURCE_DIR}/src/app/bbf_pkg_gate.c")
set_target_properties(dir_host PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
target_include_directories(dir_host PRIVATE "${_D}/tests" "${CMAKE_SOURCE_DIR}/src/packages")
target_link_libraries(dir_host PRIVATE dir_host_engine bb_packages_testtrust bbf_core bb_dep_cjson)
if(WIN32)
  target_link_libraries(dir_host PRIVATE shell32)
endif()
