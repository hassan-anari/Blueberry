# PH09-REL-I01/I02 build identity. Owner: PH09 release engineering.
# BB_BUILD_ID = "b" + first 16 hex of SHA-256 over the COMPLETE build recipe. PH09-REL-I02: every switch that changes
# what the binaries do is part of it, so distinct build configurations always get distinct identities (the I01 recipe
# omitted the test/trust/UI/storage/package/Director switches: a test-trust build and the shipped build of one source
# shared an id). Two builds of the same recipe still get the same id (rebuild comparison); the CI run id is
# provenance evidence, never compiled in.
#   BB_TRUST_MODE  engineering-unsigned    production package trust (roots EMPTY, PH02-DEC-009), unsigned bundle
#                  engineering-test-trust  a test-trust library is compiled into the product (any of BB_ENG_DIRECTOR_STUDIO,
#                                          BB_ENG_MEDIA_WORKFLOW, BB_ENG_SUBTITLE_STUDIO; PH09-REL-INT02):
#                                          an engineering-unified test-trust build, never production, never stable
#   BB_DIST_CHANNEL engineering (the only channel any Phase 09 build produces or accepts)
set(BB_DIST_CHANNEL "engineering")
if(BB_ENG_DIRECTOR_STUDIO OR BB_ENG_MEDIA_WORKFLOW OR BB_ENG_SUBTITLE_STUDIO)
  set(BB_TRUST_MODE "engineering-test-trust")
else()
  set(BB_TRUST_MODE "engineering-unsigned")
endif()
file(SHA256 ${CMAKE_CURRENT_SOURCE_DIR}/cmake/BBDepsLock.cmake _bb_deps_lock_sha)
set(_bb_tc_lock ${CMAKE_CURRENT_SOURCE_DIR}/tools/ci/msys2-ucrt64.lock)
if(EXISTS ${_bb_tc_lock})
  file(SHA256 ${_bb_tc_lock} _bb_tc_lock_sha)
else()
  set(_bb_tc_lock_sha none)
endif()
file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/include/bbf/bbf_contract.h _bb_contract_line REGEX "^#define BBF_CONTRACT_VERSION \"")
string(REGEX REPLACE ".*\"([^\"]+)\".*" "\\1" BB_CONTRACT_VERSION "${_bb_contract_line}")
set(_bb_recipe "source=${BB_SOURCE_SHA};release=${BB_RELEASE_VERSION};contract=${BB_CONTRACT_VERSION};type=${CMAKE_BUILD_TYPE}")
foreach(_v BB_FETCH_DEPS BB_ASSERTS BB_FAULT_INJECTION BB_REPRODUCIBLE BB_BUILD_TESTS BB_WERROR BB_UI_NATIVE BB_STORAGE_REAL
           BB_PACKAGES_REAL BB_ENG_DIRECTOR_STUDIO BB_ENG_MEDIA_WORKFLOW BB_ENG_SUBTITLE_STUDIO BB_API_ORIGIN_DEFAULT CMAKE_EXE_LINKER_FLAGS CMAKE_C_FLAGS)
  string(APPEND _bb_recipe ";${_v}=${${_v}}")
endforeach()
string(APPEND _bb_recipe ";trust=${BB_TRUST_MODE};channel=${BB_DIST_CHANNEL};deps=${_bb_deps_lock_sha};toolchain=${_bb_tc_lock_sha};c=${CMAKE_C_COMPILER_ID}-${CMAKE_C_COMPILER_VERSION};target=${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}")
string(SHA256 _bb_recipe_sha "${_bb_recipe}")
string(SUBSTRING "${_bb_recipe_sha}" 0 16 _bb_id16)
set(BB_BUILD_ID "b${_bb_id16}")
set(BB_BUILD_RECIPE "${_bb_recipe}")
message(STATUS "PH09 release identity: version=${BB_RELEASE_VERSION} contract=${BB_CONTRACT_VERSION} trust=${BB_TRUST_MODE} build_id=${BB_BUILD_ID}")
