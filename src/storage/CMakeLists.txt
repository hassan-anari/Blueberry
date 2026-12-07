# Owner: C-STORAGE. Target name `bb_storage` and its link interface are registered by the root CMakeLists.txt (A).
#
# SQLite source of truth: cmake/BBDepsLock.cmake (A) pins SQLite 3.54.1 amalgamation by URL + SHA-256.
# PH02-DEC-011 says A builds the single SQLite target. Until A publishes it, this directory resolves SQLite as:
#   1. an existing target `bbf_sqlite3` (A's target; preferred, used as-is when present), else
#   2. BB_FETCH_DEPS=ON: the locked amalgamation via A's bb_fetch() (SHA-256 verified), compiled here as the
#      storage-private static library `bb_stg_sqlite3` (interim; tracked as a request to A, see C-STORAGE handoff), else
#   3. no SQLite: the G0 seed stub is compiled instead and every storage/settings call returns BBF_E_NOT_IMPLEMENTED
#      (never success). This keeps BB_FETCH_DEPS=OFF trees compiling exactly as at G0.
# Only this directory opens SQLite databases (PH02-DEC-011). Nothing here downloads at run time.

set(BB_STG_SOURCES
  bb_stg_fs.c bb_stg_db.c bb_stg_migrate.c bb_stg_workspace.c bb_stg_content.c bb_stg_outbox.c
  bb_stg_assets.c bb_stg_pins.c bb_stg_settings.c bb_stg_backup.c)

set(BB_STG_SQLITE_DEFS
  SQLITE_DQS=0                       # no double-quoted string literals
  SQLITE_DEFAULT_FOREIGN_KEYS=1      # FK enforcement on every connection (also set by PRAGMA at open)
  SQLITE_THREADSAFE=1                # serialized; one handle per thread is still the contract
  SQLITE_DEFAULT_WAL_SYNCHRONOUS=2   # FULL in WAL mode (PRAGMA also sets it)
  SQLITE_OMIT_LOAD_EXTENSION         # no runtime extension loading
  SQLITE_OMIT_DEPRECATED
  SQLITE_LIKE_DOESNT_MATCH_BLOBS
  SQLITE_DEFAULT_MEMSTATUS=0
  SQLITE_USE_URI=0
  SQLITE_MAX_EXPR_DEPTH=1000
  SQLITE_ENABLE_API_ARMOR)

set(BB_STG_SQLITE_TARGET "")
if(TARGET bbf_sqlite3)
  set(BB_STG_SQLITE_TARGET bbf_sqlite3)
elseif(BB_FETCH_DEPS)
  bb_fetch(sqlite ${BB_SQLITE_URL} ${BB_SQLITE_SHA256} BB_STG_SQLITE_DIR)
  set(BB_STG_SQLITE_SRC ${BB_STG_SQLITE_DIR}/sqlite-amalgamation-3540100)
  add_library(bb_stg_sqlite3 STATIC ${BB_STG_SQLITE_SRC}/sqlite3.c)
  target_include_directories(bb_stg_sqlite3 SYSTEM PUBLIC ${BB_STG_SQLITE_SRC})
  target_compile_definitions(bb_stg_sqlite3 PUBLIC ${BB_STG_SQLITE_DEFS})
  set_target_properties(bb_stg_sqlite3 PROPERTIES C_STANDARD 99 C_EXTENSIONS ON)
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(bb_stg_sqlite3 PRIVATE -w)   # third-party amalgamation: warnings are not ours to fix
  endif()
  if(NOT WIN32)
    find_package(Threads REQUIRED)
    target_link_libraries(bb_stg_sqlite3 PUBLIC Threads::Threads ${CMAKE_DL_LIBS} m)
  endif()
  set(BB_STG_SQLITE_TARGET bb_stg_sqlite3)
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
