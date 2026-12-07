# Owner: C-STORAGE (seeded by A-CORE at G0; ownership passes to C-STORAGE at G0 GO — docs/development/phase02/OWNERSHIP.md).
# Target name `bb_storage` and its link interface are registered by the root CMakeLists.txt (A); everything inside this
# directory (sources, private headers, internal libraries) is C-STORAGE's to change.
add_library(bb_storage STATIC bbf_storage_seed_stub.c)
target_link_libraries(bb_storage PUBLIC bbf_core)
bb_target_defaults(bb_storage)
