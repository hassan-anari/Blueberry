# Owner: C-STORAGE. Register tests with bb_add_test(<name> storage <sources>) (cmake/BBTests.cmake, A).
# BB_STORAGE_REAL is set by src/storage/CMakeLists.txt: ON when SQLite is available (BB_FETCH_DEPS=ON or A's target),
# OFF for the G0-style stub build, in which case only the honesty seed test runs.
# native 1.6.0 candidate: N-12 writer stays storage-private (every configuration)
add_test(NAME test_storage_authority_writer_private COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_SOURCE_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/check_public_authority_writer.cmake)
set_tests_properties(test_storage_authority_writer_private PROPERTIES LABELS "storage;contract" TIMEOUT 60)
# PH04-DISC-I02 (DA-5): the pure research source key, same vectors in the real AND the stub configuration
bb_add_test(test_storage_research_key storage test_storage_research_key.c)
if(NOT BB_STORAGE_REAL)
  target_compile_definitions(test_storage_research_key PRIVATE BB_RS_STUB=1)
endif()
if(NOT BB_STORAGE_REAL)
  bb_add_test(test_storage_seed storage test_storage_seed.c)
  bb_add_test(test_storage_revision_stub storage test_storage_revision_stub.c)   # PH03-W02-I01 proposal stubs
  bb_add_test(test_storage_policy_stub storage test_storage_policy_stub.c)       # native 1.6.0 candidate N-7..N-13 stubs
  return()
endif()

function(bb_storage_test name)
  bb_add_test(${name} storage ${name}.c stg_test_util.c)
  target_include_directories(${name} PRIVATE ${CMAKE_SOURCE_DIR}/src/storage ${CMAKE_CURRENT_SOURCE_DIR})
  if(BB_FAULT_INJECTION)
    target_compile_definitions(${name} PRIVATE BBF_FAULT_INJECTION=1)   # platform disk-full injection cases run
  endif()
  # storage objects with test hooks, linked as objects so they take precedence over the hook-free bb_storage archive
  target_link_libraries(${name} PRIVATE bb_storage_testhooks ${BB_STORAGE_SQLITE_TARGET})
  if(WIN32)
    target_link_libraries(${name} PRIVATE shell32)   # CommandLineToArgvW: UTF-8 argv for crash-test children (F-20)
  else()
    find_package(Threads REQUIRED)
    target_link_libraries(${name} PRIVATE Threads::Threads)
  endif()
  set_tests_properties(${name} PROPERTIES TIMEOUT 120)
endfunction()

bb_storage_test(test_storage_core)        # fresh DB, reopen, scope isolation, revisions, approvals, refs, FK/immutability
bb_storage_test(test_storage_migrate)     # idempotent/interrupted migrations, unsupported version, rollback, backup/restore
bb_storage_test(test_storage_outbox)      # atomicity, idempotency, exact ack, conflicts, crash/replay (fake remote only)
bb_storage_test(test_storage_assets_pins) # fingerprints, missing/relink/mismatch, immutable pins, GC guard
bb_storage_test(test_storage_settings)    # app settings: defaults, corrupt fallback, independent palettes, disk full
bb_storage_test(test_storage_faults)      # disk full (VFS injection), busy/timeout, cancel, concurrency, WAL recovery
bb_storage_test(test_storage_ext)         # v1.1.0 adoption: JSON key sets, asset path policy, pin identity, cross-process lock
bb_storage_test(test_storage_pkgreg)      # package registry persistence for D (CR-C-05 proposal): migration, CAS, journal, crash
bb_storage_test(test_storage_membership) # v1.3.0 CR-003: installed-version membership, schema 3, bbf_pin_add_verified, S1..S19
bb_storage_test(test_storage_winpaths)    # long Unicode paths, sharing violations, disk full, backup integrity
bb_storage_test(test_storage_measure)     # footprint + open/recovery timing (reports numbers; bounds are generous)
# Phase 03 (PH03-C01): m0005, entities, sync storage, contract fixtures
bb_storage_test(test_storage_m0005)       # upgrade from the released Phase 02 schema, backfill digests, interruption, fail-closed
bb_storage_test(test_storage_contract)    # contracts/v1 fixtures: JCS digests, exact wire PushOps, push/reconcile/changes mapping, policy
target_compile_definitions(test_storage_contract PRIVATE BB_STG_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
                                                         BB_CONTRACTS_DIR="${CMAKE_SOURCE_DIR}/contracts/v1")
bb_storage_test(test_storage_sync)        # entities + outbox atomicity, claim predicate, conflicts/merge, pull/quarantine/cursor, logout, autosave, selection
bb_storage_test(test_storage_m0006)       # PH03-C02: m0006 upgrade, scope, rebase keys, obsolete proof, exact ACK, legacy purge, approval binding
bb_storage_test(test_storage_m0007)       # PH03-INT02 R3: O-OD2 F-1 amendment (m0007 obsolete -> failed), upgrade, interruption, refusals
bb_storage_test(test_storage_m0008)       # PH03-C03: QA02-F1 m0008 unknown exit guard (P-04/P-04b), controls, upgrade 5/6/7 -> 8, rollback, interruption, restore
bb_storage_test(qa_int02_storage_boundary_copy)   # PH03-INT02: targeted copy of the PR #61 E-QA boundary checks (OD1/OD4)
# PH03-W02-I01: Content Domain R-01/R-02 exact revision read, restore, undo, m0009 provenance (+ shared restore vectors)
bb_storage_test(test_storage_revision)
target_compile_definitions(test_storage_revision PRIVATE BB_STG_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
bb_storage_test(test_storage_anl)         # PH08-ANL-I02: Analytics local-only classification, emission checkpoint, record policy
target_compile_definitions(test_storage_anl PRIVATE BB_ANL_EXAMPLES="${CMAKE_SOURCE_DIR}/docs/development/phase08/anl-i02/examples")
bb_storage_test(test_storage_stage)       # PH03-W02-I02: stage policy vectors, atomic approval, local authority, brief uniqueness
target_compile_definitions(test_storage_stage PRIVATE BB_STG_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures" BB_REPO_ROOT="${CMAKE_SOURCE_DIR}")
bb_storage_test(test_storage_i02r01)      # PH03-W02-I02-R01: QA02 B-1..B-3 regressions (QP-01..QP-03), resolution vectors
target_compile_definitions(test_storage_i02r01 PRIVATE BB_STG_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures" BB_REPO_ROOT="${CMAKE_SOURCE_DIR}")
bb_storage_test(test_storage_policy_api)  # native 1.6.0 candidate: N-7..N-13 wrappers == storage-private forms (parity, guards)
bb_storage_test(test_storage_emit)        # BB-SYNC-I01: canonical emission boundary (held ops, gates, classes, dependencies, evidence)
bb_storage_test(test_storage_emit_conc)   # BB-SYNC-I02: adopted QA01 probes QB-1..QB-5, QC-1 (concurrency, fail closed; NC1..NC4)
bb_storage_test(test_storage_emit_hold)   # BB-SYNC-I02: QA01-C1 held-pending ownership class on a real asset, three states (NC-X1)
bb_storage_test(test_storage_batch)       # PH03-W06-I01: N-14..N-16 atomic plan application (k-of-n injection), exact local plan approval
bb_storage_test(test_storage_d1)          # PH03-W02-INT01: owner decision D-1 7-day authority ceiling, local-first boundary, live restore
target_compile_definitions(test_storage_d1 PRIVATE BB_REPO_ROOT="${CMAKE_SOURCE_DIR}")
# PH03-W02-QA01 independent R-01/R-02 regression set (QA PR #83 @ 9a9802f, reused unchanged except the QN-04
# characterisation that PH03-W02-I02 D-02/D-03 intentionally supersedes; see W02-I02 HANDOFF)
bb_storage_test(test_qa_w02_r01r02)
# PH04-DISC-I01: local research records (schema step 10, PROPOSED bbf_storage_research.h): persistence, workspace / brand
# isolation, source identity, exact-base conflicts, missing data, authority, crash + upgrade recovery
bb_storage_test(test_storage_research)
