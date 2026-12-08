# Owner: C-STORAGE. Target name `bb_storage` and its link interface are registered by the root CMakeLists.txt (A).
#
# SQLite: the single SQLite target is A's `bb_dep_sqlite3` (cmake/BBDeps.cmake, built only with BB_FETCH_DEPS=ON from the
# locked 3.54.1 amalgamation; PH02-DEC-011). Storage never fetches or builds SQLite itself. Resolution:
#   1. target `bb_dep_sqlite3` (A1+) -> real store
#   2. target `bbf_sqlite3` (name reserved in the G0 docs) -> real store
#   3. neither -> the G0 seed stub; every storage/settings call returns BBF_E_NOT_IMPLEMENTED (never success).
# Only this directory opens SQLite databases (PH02-DEC-011). Nothing here downloads at build or run time.

set(BB_STG_SOURCES
  bb_stg_fs.c bb_stg_db.c bb_stg_migrate.c bb_stg_workspace.c bb_stg_content.c bb_stg_outbox.c
  bb_stg_assets.c bb_stg_pins.c bb_stg_settings.c bb_stg_backup.c)

set(BB_STG_SQLITE_TARGET "")
if(TARGET bb_dep_sqlite3)
  set(BB_STG_SQLITE_TARGET bb_dep_sqlite3)
elseif(TARGET bbf_sqlite3)
  set(BB_STG_SQLITE_TARGET bbf_sqlite3)
endif()

if(BB_STG_SQLITE_TARGET)
  add_library(bb_storage STATIC ${BB_STG_SOURCES})
  target_include_directories(bb_storage PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(bb_storage PUBLIC bbf_core PRIVATE ${BB_STG_SQLITE_TARGET})
  target_compile_definitions(bb_storage PRIVATE BB_STG_REAL=1)
  if(WIN32)
    target_link_libraries(bb_storage PRIVATE bcrypt)
  endif()
  set(BB_STORAGE_REAL ON PARENT_SCOPE)
  set(BB_STORAGE_SQLITE_TARGET ${BB_STG_SQLITE_TARGET} PARENT_SCOPE)
  message(STATUS "bb_storage: real SQLite WAL store (${BB_STG_SQLITE_TARGET})")
else()
  add_library(bb_storage STATIC bbf_storage_seed_stub.c)
  target_link_libraries(bb_storage PUBLIC bbf_core)
  set(BB_STORAGE_REAL OFF PARENT_SCOPE)
  message(STATUS "bb_storage: NOT_IMPLEMENTED seed (no SQLite: set BB_FETCH_DEPS=ON or provide target bbf_sqlite3)")
endif()
bb_target_defaults(bb_storage)
