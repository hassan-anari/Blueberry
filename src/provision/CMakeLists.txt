# PRV-R03: provisioning of existing accepted packages (owner: PRV-R03). Links the configuration's own package library
# (production trust in the core build: engineering-signed packages are refused there, truthfully; TEST trust only in the
# engineering configurations that already switch bb_packages to BBF_PKG_TEST_TRUST).
add_library(bb_provision STATIC bb_provision.c bb_provision_cli.c)
target_include_directories(bb_provision PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(bb_provision PUBLIC bbf_core bb_packages PRIVATE bb_dep_cjson)
bb_target_defaults(bb_provision)
