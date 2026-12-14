# BB-PRODUCT-I02 (QA01-R1): test_ui_product_live, the integrated content workflow on the accepted engines (deferred from
# tests/ui/CMakeLists.txt; integrated configuration only). The shipped shell (bb_ui with Director, Media and Subtitle
# Studio) headless, bound to the real package manager (engineering TEST trust), trust gate, native host, job system and
# workspace storage - the same composition as ma_ss_handoff / ss_studio_ui / ds_studio_ui. Built on demand only.
if(TARGET bbf_app)
  add_executable(test_ui_product_live EXCLUDE_FROM_ALL ${CMAKE_SOURCE_DIR}/tests/ui/test_ui_product_live.c ${CMAKE_SOURCE_DIR}/src/app/bbf_pkg_gate.c)
  set_target_properties(test_ui_product_live PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON)
  target_include_directories(test_ui_product_live PRIVATE ${CMAKE_SOURCE_DIR}/src/ui ${CMAKE_SOURCE_DIR}/tests/ui ${CMAKE_SOURCE_DIR}/tests/contract)
  target_link_libraries(test_ui_product_live PRIVATE bbf_app bb_ui bb_storage bb_packages bbf_core cui::cui bb_dep_cjson)
  if(WIN32)
    target_compile_definitions(test_ui_product_live PRIVATE BB_UI_WIN32=1)
    target_link_libraries(test_ui_product_live PRIVATE shell32)
  endif()
  target_compile_options(test_ui_product_live PRIVATE $<$<C_COMPILER_ID:GNU>:-Wno-format-truncation>)
endif()
