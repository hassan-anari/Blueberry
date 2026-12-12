# Owner: C-STORAGE. Target name `bb_storage` and its link interface are registered by the root CMakeLists.txt (A).
#
# SQLite: exactly one SQLite in the build, A's `bbf_sqlite3` (alias `bb_dep_sqlite3`, cmake/BBDeps.cmake, built only with
# BB_FETCH_DEPS=ON from the locked 3.54.1 amalgamation; PH02-DEC-011, CR-C-02). Storage never fetches, builds or
# configures SQLite itself; option changes go through a PH02-CR to A. Configurations:
#   real  (target bbf_sqlite3 exists): bb_storage = the SQLite WAL store + bbf_storage_ext.h + bbf_pkgreg.h (v1.3.0)
#   stubs (no SQLite target):          bb_storage = seed, extension and package-registry stubs; every call
#                                      BBF_E_NOT_IMPLEMENTED (bbf_pkgreg_fenced < 0: callers treat it as fenced)
# Test hooks (raw sqlite3*, VFS override, target-schema override) are compiled ONLY into the OBJECT library
# bb_storage_testhooks (BB_STG_TEST_HOOKS) that tests/storage links; the bb_storage archive has none (CR-001 §3).
# Only this directory opens SQLite databases (PH02-DEC-011). Nothing here downloads at build or run time.

set(BB_STG_SOURCES
  bb_stg_fs.c bb_stg_db.c bb_stg_migrate.c bb_stg_workspace.c bb_stg_content.c bb_stg_outbox.c
  bb_stg_assets.c bb_stg_pins.c bb_stg_settings.c bb_stg_backup.c bb_stg_pkgreg.c
  bb_stg_json.c bb_stg_entity.c bb_stg_sync.c bbf_storage_sync.c bb_stg_revision.c bb_stg_policy.c bb_stg_anl.c
  bbf_storage_revision.c   # N-1..N-6 public form (PH03-W02-I01), native 1.6.0 admission candidate
  bbf_content_policy.c     # N-7..N-13 public form (PH03-W04-I01 wrappers, set_authority storage-private), native 1.6.0 candidate
  bb_stg_batch.c bbf_content_batch.c   # PH03-W06-I01 engineering candidate N-14..N-16 (include/bbf/bbf_content_batch.h), not admitted
  bb_stg_emit.c bb_stg_emit_classes.c   # BB-SYNC-I01 canonical private emission boundary (bb_stg_emit.h), storage-private
  bb_stg_research.c        # PH04-DISC-I01: local research records, PROPOSED bbf_storage_research.h (schema step 10)
  bb_stg_research_key.c)   # PH04-DISC-I02: pure source key, compiled in BOTH configurations (DA-5)

# BB-SYNC-I02 (QA01-C1): bb_emit_class gained the appended optional member hold_cond. Rows written with the six earlier
# fields (the d57530f8 sentinel, PH08-ANL #123's adopted rows) leave it NULL by C zero-initialisation and keep their exact
# meaning; this one registry file accepts them under -Wall -Wextra -Werror. No other source is exempted.
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  set_source_files_properties(bb_stg_emit_classes.c PROPERTIES COMPILE_OPTIONS "-Wno-missing-field-initializers")
endif()

set(BB_STG_SQLITE_TARGET "")
if(TARGET bbf_sqlite3)
  set(BB_STG_SQLITE_TARGET bbf_sqlite3)
endif()

function(bb_storage_configure tgt)
  target_include_directories(${tgt} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(${tgt} PUBLIC bbf_core PRIVATE ${BB_STG_SQLITE_TARGET})
  target_compile_definitions(${tgt} PRIVATE BB_STG_REAL=1)
  if(WIN32)
    target_link_libraries(${tgt} PRIVATE bcrypt)
  endif()
  bb_target_defaults(${tgt})
endfunction()

if(BB_STG_SQLITE_TARGET)
  add_library(bb_storage STATIC ${BB_STG_SOURCES})
  bb_storage_configure(bb_storage)
  add_library(bb_storage_testhooks OBJECT ${BB_STG_SOURCES})
  bb_storage_configure(bb_storage_testhooks)
  target_compile_definitions(bb_storage_testhooks PUBLIC BB_STG_TEST_HOOKS=1)
  set(BB_STORAGE_REAL ON PARENT_SCOPE)
  set(BB_STORAGE_SQLITE_TARGET ${BB_STG_SQLITE_TARGET} PARENT_SCOPE)
  message(STATUS "bb_storage: real SQLite WAL store (${BB_STG_SQLITE_TARGET}), contract v1.3.0 (storage ext + bbf_pkgreg + installed-version membership)")
else()
  add_library(bb_storage STATIC bbf_storage_seed_stub.c bbf_storage_ext_stub.c bbf_storage_sync_stub.c bbf_pkgreg_stub.c
    bbf_storage_revision_stub.c bbf_content_policy_stub.c bb_stg_pub_stub.c   # N-1..N-13 stubs (native 1.6.0 candidate, stub parity) + PH07-PUB-INT01 private publication helper stubs
    bbf_content_batch_stub.c    # PH03-W06-I01 N-14..N-16 candidate stubs
    bb_stg_emit_stub.c          # BB-SYNC-I01: no store, no evidence (unknown, fail closed)
    bbf_storage_research_stub.c   # PH04-DISC-I01 proposal stubs
    bb_stg_research_key.c)        # PH04-DISC-I02: the real pure source key, identical to the SQLite build (DA-5)
  target_link_libraries(bb_storage PUBLIC bbf_core)
  bb_target_defaults(bb_storage)
  set(BB_STORAGE_REAL OFF PARENT_SCOPE)
  message(STATUS "bb_storage: stub configuration (no bbf_sqlite3: BB_FETCH_DEPS=OFF); every call BBF_E_NOT_IMPLEMENTED")
endif()
