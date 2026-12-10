# Owner: D-PACKAGES. Target name `bb_packages` and its link interface are registered by the root CMakeLists.txt (A).
#
# Two builds of the same sources:
#   bb_packages            PRODUCTION library linked into `blueberry` (via bbf_app). Trust roots compiled in and
#                          EMPTY (PH02-DEC-009); bbf_pkg_trust_add refuses runtime insertion (F-04); fixture keys are
#                          rejected by the verifier. No test code is compiled in.
#   bb_packages_testtrust  TEST-ONLY library (BBF_PKG_TEST_TRUST=1) linked exclusively by tests/packages executables;
#                          accepts "test-*" fixture keys generated at test time. Never staged, never in an artifact.
# src/update/ (D-owned) is compiled into the same targets: the root build registers no separate update target and D
# does not edit A's root CMakeLists.txt.
set(BB_PKG_SOURCES
  bbf_pkg_class.c pkg_manifest.c pkg_trust.c pkg_archive.c pkg_registry.c pkg_mgr.c pkg_catalog.c
  pkg_resolve.c pkg_install.c pkg_ops.c pkg_refs_store.c pkg_net.c pkg_verify.c pkg_diagnose.c pkg_owner.c pkg_engine.c
  pkg_runtime.c pkg_lease.c)
file(GLOB BB_UPDATE_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/../update/*.c)

# D-03: consume C's storage extension only once C's sources implement it (CR-001 forbids earlier calls)
set(_bb_pkg_storage_ext 0)
if(BB_STORAGE_REAL)
  file(GLOB _stg ${CMAKE_CURRENT_SOURCE_DIR}/../storage/*.c)
  foreach(_f ${_stg})
    file(STRINGS ${_f} _hit REGEX "^[ \t]*int[ \t]+bbf_store_package_referenced[ \t]*\\(")
    if(_hit)
      set(_bb_pkg_storage_ext 1)
    endif()
  endforeach()
endif()
message(STATUS "D-PACKAGES: storage extension reference provider: ${_bb_pkg_storage_ext}")
# PH02-DEC-011: the registry backend is bbf_pkgreg (packages.db) as soon as C's storage implements it; until then the
# build is a documented pre-DEC-011 configuration (interim JSON registry). Chosen here, never at run time.
set(_bb_pkg_pkgreg 0)
if(BB_STORAGE_REAL)
  foreach(_f ${_stg})
    file(STRINGS ${_f} _hit REGEX "^[ \t]*int[ \t]+bbf_pkgreg_commit[ \t]*\\(")
    if(_hit)
      set(_bb_pkg_pkgreg 1)
    endif()
  endforeach()
endif()
# v1.3.0 (PH02-CR-003): installed-version membership and verified pins, consumed only once C implements them.
set(_bb_pkg_membership 0)
set(_bb_pkg_pin_verified 0)
if(BB_STORAGE_REAL)
  foreach(_f ${_stg})
    file(STRINGS ${_f} _hit REGEX "^[ \t]*int[ \t]+bbf_pkgreg_commit_ex[ \t]*\\(")
    if(_hit)
      set(_bb_pkg_membership 1)
    endif()
    file(STRINGS ${_f} _hit REGEX "^[ \t]*int[ \t]+bbf_pin_add_verified[ \t]*\\(")
    if(_hit)
      set(_bb_pkg_pin_verified 1)
    endif()
  endforeach()
endif()
message(STATUS "D-PACKAGES: installed-version membership (bbf_pkgreg_commit_ex): ${_bb_pkg_membership}; verified pins (bbf_pin_add_verified): ${_bb_pkg_pin_verified}")
if(_bb_pkg_pkgreg AND _bb_pkg_membership)
  message(STATUS "D-PACKAGES: registry backend = pkgreg (packages.db via bbf_pkgreg, v1.3.0 membership)")
elseif(_bb_pkg_pkgreg)
  message(STATUS "D-PACKAGES: registry backend = pkgreg-v1.2 (packages.db via bbf_pkgreg; storage lacks v1.3.0 membership: INTERIM, CR-003 adoption BLOCKED on C)")
else()
  message(STATUS "D-PACKAGES: registry backend = interim-json (no storage implementation of bbf_pkgreg in this tree)")
endif()

function(bb_pkg_library name pkgreg)
  add_library(${name} STATIC ${BB_PKG_SOURCES} ${BB_UPDATE_SOURCES})
  target_compile_definitions(${name} PRIVATE BBF_PKG_REGISTRY_PKGREG=${pkgreg})
  if(ARGV2 STREQUAL "fixture")
    # TEST-ONLY fixture configuration: every v1.3.0 storage symbol comes from tests/packages/pkgreg_fixture.c
    target_compile_definitions(${name} PRIVATE BBF_PKG_MEMBERSHIP=1 BBF_PKG_HAVE_PIN_VERIFIED=1 BBF_PKG_HAVE_STORAGE_EXT=1)
    target_link_libraries(${name} PUBLIC bbf_core)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../update)
    target_link_libraries(${name} PRIVATE bb_dep_cjson bb_dep_miniz)
    target_compile_definitions(${name} PRIVATE BBF_PKG_HAVE_DEPS=1)
    bb_target_defaults(${name})
    return()
  endif()
  target_compile_definitions(${name} PRIVATE BBF_PKG_MEMBERSHIP=${_bb_pkg_membership} BBF_PKG_HAVE_PIN_VERIFIED=${_bb_pkg_pin_verified})
  target_link_libraries(${name} PUBLIC bbf_core)
  target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../update)
  if(TARGET bb_dep_cjson AND TARGET bb_dep_miniz)
    target_link_libraries(${name} PRIVATE bb_dep_cjson bb_dep_miniz)
    target_compile_definitions(${name} PRIVATE BBF_PKG_HAVE_DEPS=1)
  endif()
  target_compile_definitions(${name} PRIVATE BBF_PKG_HAVE_STORAGE_EXT=${_bb_pkg_storage_ext})
  if(_bb_pkg_storage_ext)
    target_link_libraries(${name} PRIVATE bb_storage)
  endif()
  bb_target_defaults(${name})
endfunction()

if(NOT TARGET bb_dep_cjson OR NOT TARGET bb_dep_miniz)
  # BB_FETCH_DEPS=OFF (G0-style cheap build): no cJSON/miniz -> the package manager cannot exist; keep the contract
  # linkable with a fail-closed stub that reports BBF_E_NOT_IMPLEMENTED for everything except the pure class map.
  add_library(bb_packages STATIC bbf_pkg_class.c pkg_nodeps_stub.c)
  target_link_libraries(bb_packages PUBLIC bbf_core)
  bb_target_defaults(bb_packages)
  set(BB_PACKAGES_REAL OFF PARENT_SCOPE)   # configuration record: stub (PH02-CR-001, D-06)
  return()
endif()

bb_pkg_library(bb_packages ${_bb_pkg_pkgreg})
# the same configuration record for tests/packages (tests include pkg_internal.h and must agree on the build-time macros)
set(BB_PKG_TEST_DEFS BBF_PKG_REGISTRY_PKGREG=${_bb_pkg_pkgreg} BBF_PKG_MEMBERSHIP=${_bb_pkg_membership}
    BBF_PKG_HAVE_STORAGE_EXT=${_bb_pkg_storage_ext} BBF_PKG_HAVE_PIN_VERIFIED=${_bb_pkg_pin_verified} CACHE INTERNAL "")
# configuration record (PH02-CR-001, D-06): the real package manager is compiled into this build; read by the root
# BUILD_CONFIG.txt (real_packages=1) and the configuration-aware tests/contract/test_stubs.c.
set(BB_PACKAGES_REAL ON PARENT_SCOPE)
if(BB_BUILD_TESTS)
  bb_pkg_library(bb_packages_testtrust ${_bb_pkg_pkgreg})
  target_compile_definitions(bb_packages_testtrust PUBLIC BBF_PKG_TEST_TRUST=1)
  # TEST-ONLY: the same sources in the PKGREG configuration, linked by tests/packages against an explicit FIXTURE
  # implementation of bbf_pkgreg (tests/packages/pkgreg_fixture.c). Proves D's adapter semantics before C's real
  # implementation exists; never real-registry integration evidence.
  bb_pkg_library(bb_packages_testtrust_pkgreg 1 fixture)
  target_compile_definitions(bb_packages_testtrust_pkgreg PUBLIC BBF_PKG_TEST_TRUST=1)
endif()
