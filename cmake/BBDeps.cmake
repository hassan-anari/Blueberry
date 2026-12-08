# Third-party library targets built from the verified downloads in BBDepsLock.cmake (A1). Owner: A-CORE.
# Consumers link the targets; they never fetch or build these themselves:
#   bb_dep_monocypher -> bbf_core (Ed25519 verify)      bbf_sqlite3 -> C-STORAGE (the single SQLite, PH02-DEC-011;
#                                                        alias bb_dep_sqlite3)
#   bb_dep_cjson      -> C-STORAGE / D-PACKAGES          bb_dep_miniz   -> D-PACKAGES (safe extraction)
# Third-party code is compiled with its own warnings silenced (never with -Werror) and is never modified.
# SQLite compile options: C-STORAGE's reviewed list (CR-C-02), PUBLIC so every includer sees the same configuration.
# License texts of everything linked into blueberry.exe are staged to ${BB_STAGE}/licenses (packaged in the ZIP).
if(NOT BB_FETCH_DEPS)
  return()
endif()

bb_fetch(monocypher ${BB_MONOCYPHER_URL} ${BB_MONOCYPHER_SHA256} _mono)
set(_mono ${_mono}/monocypher-4.0.2/src)
add_library(bb_dep_monocypher STATIC ${_mono}/monocypher.c ${_mono}/optional/monocypher-ed25519.c)
target_include_directories(bb_dep_monocypher SYSTEM PUBLIC ${_mono} ${_mono}/optional)

bb_fetch(sqlite ${BB_SQLITE_URL} ${BB_SQLITE_SHA256} _sq)
set(_sq ${_sq}/sqlite-amalgamation-3540100)
add_library(bbf_sqlite3 STATIC ${_sq}/sqlite3.c)
add_library(bb_dep_sqlite3 ALIAS bbf_sqlite3)
target_include_directories(bbf_sqlite3 SYSTEM PUBLIC ${_sq})
target_compile_definitions(bbf_sqlite3 PUBLIC SQLITE_DQS=0 SQLITE_DEFAULT_FOREIGN_KEYS=1 SQLITE_THREADSAFE=1
  SQLITE_DEFAULT_WAL_SYNCHRONOUS=2 SQLITE_OMIT_LOAD_EXTENSION SQLITE_OMIT_DEPRECATED SQLITE_LIKE_DOESNT_MATCH_BLOBS
  SQLITE_DEFAULT_MEMSTATUS=0 SQLITE_USE_URI=0 SQLITE_MAX_EXPR_DEPTH=1000 SQLITE_ENABLE_API_ARMOR)
if(NOT WIN32)
  target_link_libraries(bbf_sqlite3 PUBLIC ${CMAKE_DL_LIBS} pthread m)
endif()

bb_fetch(cjson ${BB_CJSON_URL} ${BB_CJSON_SHA256} _cj)
set(_cj ${_cj}/cJSON-1.7.18)
add_library(bb_dep_cjson STATIC ${_cj}/cJSON.c)
target_include_directories(bb_dep_cjson SYSTEM PUBLIC ${_cj})
if(NOT WIN32)
  target_link_libraries(bb_dep_cjson PUBLIC m)
endif()

bb_fetch(miniz ${BB_MINIZ_URL} ${BB_MINIZ_SHA256} _mz)
add_library(bb_dep_miniz STATIC ${_mz}/miniz.c)
target_include_directories(bb_dep_miniz SYSTEM PUBLIC ${_mz})
target_compile_definitions(bb_dep_miniz PUBLIC MINIZ_NO_ZLIB_COMPATIBLE_NAMES)

foreach(t bb_dep_monocypher bbf_sqlite3 bb_dep_cjson bb_dep_miniz)
  set_target_properties(${t} PROPERTIES C_STANDARD 99 C_EXTENSIONS ON)
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${t} PRIVATE -w)
  endif()
endforeach()

# license texts (only components that can be linked into shipped binaries; B stages its own: CUI, fonts, icons —
# Hugeicons 4.4.0 MIT per PH02-DEC-021 from UI PR #14; Lucide in the accepted baseline until #14 is integrated)
file(MAKE_DIRECTORY ${BB_STAGE}/licenses)
configure_file(${BB_DEPS_DIR}/monocypher/monocypher-4.0.2/LICENCE.md ${BB_STAGE}/licenses/LICENSE-Monocypher-BSD-2-Clause-or-CC0.txt COPYONLY)
configure_file(${BB_DEPS_DIR}/cjson/cJSON-1.7.18/LICENSE ${BB_STAGE}/licenses/LICENSE-cJSON-MIT.txt COPYONLY)
configure_file(${BB_DEPS_DIR}/miniz/LICENSE ${BB_STAGE}/licenses/LICENSE-miniz-MIT.txt COPYONLY)
file(WRITE ${BB_STAGE}/licenses/LICENSE-SQLite-public-domain.txt
"SQLite 3.54.1 (amalgamation sqlite-amalgamation-3540100, SHA-256 ${BB_SQLITE_SHA256})\n"
"The author disclaims copyright to this source code. SQLite is in the public domain: https://sqlite.org/copyright.html\n")
