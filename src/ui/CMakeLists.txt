# Owner: B-UI (seeded by A-CORE at G0; ownership passes to B-UI at G0 GO — docs/development/phase02/OWNERSHIP.md).
# Target name `bb_ui` and its link interface are registered by the root CMakeLists.txt (A); everything inside this
# directory (sources, private headers, internal libraries) is B-UI's to change.
add_library(bb_ui STATIC bbf_ui_seed_stub.c)
target_link_libraries(bb_ui PUBLIC bbf_core)
bb_target_defaults(bb_ui)
