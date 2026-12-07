# Owner: D-PACKAGES (seeded by A-CORE at G0; ownership passes to D-PACKAGES at G0 GO — docs/development/phase02/OWNERSHIP.md).
# Target name `bb_packages` and its link interface are registered by the root CMakeLists.txt (A); everything inside this
# directory (sources, private headers, internal libraries) is D-PACKAGES's to change.
add_library(bb_packages STATIC bbf_pkg_seed_stub.c bbf_pkg_class.c)
target_link_libraries(bb_packages PUBLIC bbf_core)
bb_target_defaults(bb_packages)
