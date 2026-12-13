# Blueberry Phase 02/03 — root build. Owner: A-CORE (target registration, options, toolchain policy).
# G0-BOOTSTRAP skeleton: compiles with no third-party code (PH02-DEC-003). Windows x64 MinGW-w64 UCRT is the product
# target; other hosts build the same sources only for cheap local contract checks (never a Windows PASS).
cmake_minimum_required(VERSION 3.24)
project(blueberry VERSION 0.2.0 LANGUAGES C)

option(BB_BUILD_TESTS "Build CTest suites" ON)
option(BB_WERROR "Treat warnings as errors" ON)
option(BB_FETCH_DEPS "Download + verify pinned third-party sources (cmake/BBDepsLock.cmake) and build them (cmake/BBDeps.cmake)" OFF)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(_bb_assert_default ON)
else()
  set(_bb_assert_default OFF)
endif()
option(BB_ASSERTS "Compile internal assertions incl. thread-affinity checks (F-03)" ${_bb_assert_default})
option(BB_FAULT_INJECTION "Compile fault-injection hooks (tests only, never in an artifact)" OFF)
set(BB_SOURCE_SHA "unknown" CACHE STRING "git SHA of the source tree, injected by CI")
# PH09-REL-I01: distribution identity. BB_RELEASE_VERSION is the installed product/distribution version (the
# versions/<v>/ directory, update-manifest.v1 "version"), independent of BBF_CORE_VERSION (D02 independent SemVer).
# BB_BUILD_ID is a deterministic build-recipe identity (cmake/BBReleaseIdentity.cmake); never a timestamp or run id.
set(BB_RELEASE_VERSION "${PROJECT_VERSION}" CACHE STRING "distribution version (strict SemVer, no build metadata)")
option(BB_REPRODUCIBLE "Deterministic Windows release binaries (path maps, no PE timestamp)" ON)

include(cmake/BBToolchainPolicy.cmake)
include(cmake/BBReleaseIdentity.cmake)   # PH09-REL-I01: release version + reproducible flags
set(BB_STAGE ${CMAKE_BINARY_DIR}/stage/Blueberry)
file(MAKE_DIRECTORY ${BB_STAGE}/licenses)
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md ${BB_STAGE}/licenses/THIRD_PARTY_NOTICES.md COPYONLY)
include(cmake/BBDepsLock.cmake)
include(cmake/BBDeps.cmake)

# ---------------------------------------------------------------- A-CORE: public headers (shared ABI/API)
add_library(bbf_headers INTERFACE)
target_include_directories(bbf_headers INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)

# ---------------------------------------------------------------- A-CORE: platform seam
add_library(bbf_platform STATIC src/platform/bbf_platform.c src/platform/bbf_threads.c src/platform/bbf_fs.c
  src/platform/bbf_proc.c src/platform/bbf_file.c src/platform/bbf_sqlite_peek.c src/platform/bbf_net.c src/platform/bbf_net_winhttp.c
  src/platform/bbf_net_posix.c src/platform/bbf_activation.c)
target_link_libraries(bbf_platform PUBLIC bbf_headers)
if(WIN32)
  target_link_libraries(bbf_platform PUBLIC psapi bcrypt winhttp)
else()
  target_link_libraries(bbf_platform PUBLIC ${CMAKE_DL_LIBS} pthread)
endif()
bb_target_defaults(bbf_platform)

# ---------------------------------------------------------------- A-CORE: core services
# native contract 1.5.0 (PH03-CR-002 I01): host interop (services, runtime loader, engine-call validation) with the
# contracts/v1 schemas embedded byte-for-byte; the strict JSON reader moved here from bbf_api (which links bbf_core)
include(cmake/BBEmbedSchemas.cmake)
bb_embed_schemas(${CMAKE_BINARY_DIR}/generated/bbf_schemas_gen.c)
add_library(bbf_core STATIC
  src/core/bbf_status.c src/core/bbf_memory.c src/core/bbf_version.c src/core/bbf_negotiate.c
  src/core/bbf_core_misc.c src/core/bbf_crypto.c src/core/bbf_jobs.c src/core/bbf_host.c
  src/core/bbf_assert.c src/core/bbf_log.c src/core/bbf_host_interop.c src/core/bbf_jschema.c src/core/bbf_jcs.c src/core/bbf_host_echo.c src/core/bbf_admission.c src/net/bbf_json.c
  ${CMAKE_BINARY_DIR}/generated/bbf_schemas_gen.c)
target_link_libraries(bbf_core PUBLIC bbf_headers bbf_platform)
if(TARGET bb_dep_monocypher)
  target_link_libraries(bbf_core PRIVATE bb_dep_monocypher)
  target_compile_definitions(bbf_core PRIVATE BBF_HAVE_MONOCYPHER=1)
endif()
# bbf_platform uses core utilities (bbf_err, bbf_strlcpy, allocator) and core uses the platform: a deliberate static
# cycle. Declaring both edges makes CMake repeat the pair on the link line (GNU ld is order-sensitive; lld is not).
target_link_libraries(bbf_platform PUBLIC bbf_core)
set_property(TARGET bbf_core PROPERTY LINK_INTERFACE_MULTIPLICITY 3)
target_compile_definitions(bbf_core PRIVATE BBF_SOURCE_SHA="${BB_SOURCE_SHA}")
bb_target_defaults(bbf_core)

# ---------------------------------------------------------------- A-CORE: desktop API client (PH03-CR-001)
# bbf_api: second logical client over the same single-hop backend as bbf_net (one HTTP stack); no third-party code,
# so every configuration (stubs included) builds and tests it.
add_library(bbf_api STATIC src/net/bbf_api.c src/net/bbf_api_sse.c src/net/bbf_api_reconcile.c src/net/bbf_api_cred.c)
target_link_libraries(bbf_api PUBLIC bbf_core bbf_platform)
if(WIN32)
  target_link_libraries(bbf_api PUBLIC advapi32)
endif()
bb_target_defaults(bbf_api)
# IR-L-03 (PH04-AB-M1): the strict JSON reader src/net/bbf_json.h (compiled into bbf_api) is a documented INTERNAL
# library header for in-tree consumers (Agent UI/bridge). Not installed, not public ABI; its owner stays A-CORE.
add_library(bbf_json_internal INTERFACE)
target_include_directories(bbf_json_internal INTERFACE ${CMAKE_SOURCE_DIR}/src/net)
target_link_libraries(bbf_json_internal INTERFACE bbf_api)

# ---------------------------------------------------------------- owner workstreams (each directory owned by its role)
add_subdirectory(src/ui)         # B-UI      -> bb_ui
add_subdirectory(src/storage)    # C-STORAGE -> bb_storage
add_subdirectory(src/packages)   # D-PACKAGES-> bb_packages
add_subdirectory(src/prep)       # PRV-R09   -> bb_prep (model preparation over the package manager)
# PH06-SS-I01: isolated Subtitle Studio engineering configuration (default OFF: the shared baseline is unchanged)
option(BB_ENG_SUBTITLE_STUDIO "Subtitle Studio engineering build: TEST trust for the canonical bb.subtitle 1.1.0 kit (never a release)" OFF)
# PH05-DS-I01: isolated Director Studio engineering configuration (default OFF: the shared baseline is unchanged)
option(BB_ENG_DIRECTOR_STUDIO "Director Studio engineering build: director_view@1 admission candidate + TEST trust (never a release)" OFF)

# PH09-REL-INT02: declared before the build identity so the recipe and the trust mode see it (used further below)
option(BB_ENG_MEDIA_WORKFLOW "Media workflow engineering build: TEST trust for the issued Media/ASR identities (never a release)" OFF)
include(cmake/BBBuildIdentity.cmake)   # PH09-REL-I02: BB_BUILD_ID over the complete recipe (all switches known here)

# configuration record (CI smoke and test_stubs are configuration-aware; PH02-CR-001). 1 = owner's real implementation
# compiled in this build. Owners set: B BB_UI_NATIVE, C BB_STORAGE_REAL, D BB_PACKAGES_REAL.
foreach(_v BB_UI_NATIVE BB_STORAGE_REAL BB_PACKAGES_REAL BB_FETCH_DEPS BB_ASSERTS BB_FAULT_INJECTION)
  if(${_v})
    set(_${_v} 1)
  else()
    set(_${_v} 0)
  endif()
endforeach()
file(WRITE ${BB_STAGE}/BUILD_CONFIG.txt
  "ui_native=${_BB_UI_NATIVE}\nreal_storage=${_BB_STORAGE_REAL}\nreal_packages=${_BB_PACKAGES_REAL}\n"
  "fetch_deps=${_BB_FETCH_DEPS}\nasserts=${_BB_ASSERTS}\nfault_injection=${_BB_FAULT_INJECTION}\n"
  "build_type=${CMAKE_BUILD_TYPE}\nsource=${BB_SOURCE_SHA}\nrelease_version=${BB_RELEASE_VERSION}\nbuild_id=${BB_BUILD_ID}\n"
  "contract=${BB_CONTRACT_VERSION}\nchannel=${BB_DIST_CHANNEL}\ntrust=${BB_TRUST_MODE}\n")
if(BB_ENG_SUBTITLE_STUDIO)
  include(${CMAKE_SOURCE_DIR}/cmake/BBEngSubtitleStudio.cmake)   # PH06-SS-I01 (after BUILD_CONFIG.txt is written)
endif()
if(BB_ENG_DIRECTOR_STUDIO)
  include(${CMAKE_SOURCE_DIR}/engines/director/studio/eng_config.cmake)   # PH05-DS-I01 (after BUILD_CONFIG.txt is written)
endif()

# ---------------------------------------------------------------- A-CORE: composition root + entrypoint
add_library(bbf_app STATIC src/app/bbf_app.c src/app/bbf_pkg_gate.c src/app/bbf_app_recovery.c src/app/bbf_app_online.c)
target_link_libraries(bbf_app PUBLIC bbf_core bbf_api bb_ui bb_storage bb_packages)
# PH04-AB-M1 R4: the composition publishes the Agent host (src/ui/agent/bb_agent_host.h, internal)
target_link_libraries(bbf_app PUBLIC bb_agent)
bb_target_defaults(bbf_app)
# PRV-R09-D02 A: the composition publishes its bound data root to model preparation (composition-internal, no ABI)
if(TARGET bb_prep)
  target_link_libraries(bbf_app PUBLIC bb_prep)
  target_compile_definitions(bbf_app PRIVATE BB_HAVE_PREP=1)
endif()
# PH03-INT02 R2 (F-INT-02): controlled server-origin configuration. Empty by default: a stock build names no server and
# never touches the network until the user enters one (AUTH-01 Server) and acts. A staging/production build sets this
# only under the owner-approved policy in docs/development/phase03/integration/int02/SERVER_ORIGIN_POLICY.md; it is a
# default the user's own setting (api.origin) overrides, and it enables no network access by itself.
set(BB_API_ORIGIN_DEFAULT "" CACHE STRING "Build-time default Blueberry server origin (https://host[:port]); empty = none")
if(BB_API_ORIGIN_DEFAULT AND NOT BB_API_ORIGIN_DEFAULT MATCHES "^https://[A-Za-z0-9.-]+(:[0-9]+)?$")
  message(FATAL_ERROR "BB_API_ORIGIN_DEFAULT must be an exact https origin without path (got '${BB_API_ORIGIN_DEFAULT}')")
endif()
target_compile_definitions(bbf_app PRIVATE BB_API_ORIGIN_DEFAULT="${BB_API_ORIGIN_DEFAULT}")
file(APPEND ${BB_STAGE}/BUILD_CONFIG.txt "api_origin_default=${BB_API_ORIGIN_DEFAULT}\n")   # empty = no server
# PH06-MA-I01: isolated Media workflow engineering configuration (default OFF: nothing below is read)
if(BB_ENG_MEDIA_WORKFLOW)
  include(cmake/BBEngMediaWorkflow.cmake)
endif()

# PRV-R03 (PRV-002/005): provisioning of the existing accepted packages (local verified files and the public anonymous
# HTTPS index) through the existing package manager; blueberry --provision ... and the Packages "Essential media" card.
if(TARGET bb_dep_cjson)
  add_subdirectory(src/provision)
  if(BB_UI_NATIVE)   # the Packages card (src/ui/bb_shell_provision.c) is drawn by R02's SET-02 screen
    target_sources(bb_ui PRIVATE ${CMAKE_SOURCE_DIR}/src/ui/bb_shell_provision.c)
    target_compile_definitions(bb_ui PRIVATE BB_HAVE_PROVISION=1)
    target_link_libraries(bb_ui PUBLIC bb_provision)
    if(WIN32)
      target_link_libraries(bb_ui PRIVATE shell32 ole32)
    endif()
  endif()
  if(TARGET bbf_app)
    target_compile_definitions(bbf_app PRIVATE BB_HAVE_PROVISION=1)
    target_link_libraries(bbf_app PUBLIC bb_provision)
  endif()
endif()

add_executable(blueberry src/app/main.c)
target_link_libraries(blueberry PRIVATE bbf_app)
if(TARGET bb_provision)
  target_link_libraries(blueberry PRIVATE bb_provision)
  target_compile_definitions(blueberry PRIVATE BB_HAVE_PROVISION=1)
endif()
target_compile_definitions(blueberry PRIVATE BB_RELEASE_VERSION="${BB_RELEASE_VERSION}" BB_BUILD_ID="${BB_BUILD_ID}"
  BB_DIST_CHANNEL="${BB_DIST_CHANNEL}" BB_TRUST_MODE="${BB_TRUST_MODE}")
bb_target_defaults(blueberry)
set_target_properties(blueberry PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${BB_STAGE})

# CR-002 D-08: versioned-activation launcher (Core only; never links UI, storage, packages or update code)
add_executable(blueberry-launcher src/app/launcher_main.c)
target_link_libraries(blueberry-launcher PRIVATE bbf_core bbf_platform)
bb_target_defaults(blueberry-launcher)
set_target_properties(blueberry-launcher PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${BB_STAGE})

# PH09-REL-I01: per-user installer / uninstaller / recovery tool. Like the launcher it links only Core + platform (no UI,
# storage, package or update code); it reuses Core's versioned activation (bbf_activation.h), SHA-256 and strict JSON.
add_executable(blueberry-setup src/setup/setup_main.c src/setup/setup_fs.c src/setup/setup_manifest.c src/setup/setup_reg.c
  src/setup/setup_verify.c)
target_include_directories(blueberry-setup PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/net ${CMAKE_CURRENT_SOURCE_DIR}/src/setup)
target_link_libraries(blueberry-setup PRIVATE bbf_core bbf_platform)
if(WIN32)
  target_link_libraries(blueberry-setup PRIVATE advapi32)
endif()
target_compile_definitions(blueberry-setup PRIVATE BB_RELEASE_VERSION="${BB_RELEASE_VERSION}" BB_BUILD_ID="${BB_BUILD_ID}"
  BB_DIST_CHANNEL="${BB_DIST_CHANNEL}" BB_TRUST_MODE="${BB_TRUST_MODE}")
bb_target_defaults(blueberry-setup)
set_target_properties(blueberry-setup PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/setup)

# ---------------------------------------------------------------- tests
if(BB_BUILD_TESTS)
  enable_testing()
  include(cmake/BBTests.cmake)
  add_subdirectory(tests/contract)          # A
  add_subdirectory(tests/core)              # A
  add_subdirectory(tests/net)               # A (PH03-CR-001)
  add_subdirectory(tests/e2e)               # A (PH03-INT01 desktop-to-backend E2E)
  add_subdirectory(tests/fixtures/test_module)  # A (never staged)
  add_subdirectory(tests/fixtures/test_child)   # A (never staged; CR-002 activation tests)
  add_subdirectory(tests/fixtures/interop)      # A (never staged; CR-002 I01 runtimes + test engine)
  add_subdirectory(tests/interop)               # A (CR-002 I01 ABI execution + validator parity)
  add_subdirectory(tests/ui)                # B
  add_subdirectory(tests/storage)           # C
  add_subdirectory(tests/packages)          # D
  add_subdirectory(tests/prep)              # PRV-R09
  add_subdirectory(tests/release)           # PH09-REL-I01 (test-trust tool; not a CTest case)
  if(TARGET bb_provision AND TARGET bb_packages_testtrust)
    add_subdirectory(tests/provision)       # PRV-R03 provisioning service (fixture packages, test trust)
  endif()
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/acceptance/CMakeLists.txt)
    add_subdirectory(tests/acceptance)      # E (added by E on phase02/qa)
  endif()
  # PH03-A03: validation copy of the independent E03 suites (known-defect markers as strict checks; see its README)
  include(${CMAKE_CURRENT_SOURCE_DIR}/tests/qa_validation/e03/qa_targets.cmake)
endif()
