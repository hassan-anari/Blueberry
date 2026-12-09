# Toolchain policy. Owner: A-CORE. C99 for all first-party code; warnings strict; MinGW release size flags as PR #9.
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
if(MINGW)
  # UCRT comes from the MSYS2 UCRT64 toolchain (CI records it in evidence/toolchain.txt). Target-version macros
  # (_WIN32_WINNT, WIN32_LEAN_AND_MEAN) are set with #ifndef guards inside src/platform, not on the command line,
  # because some MinGW headers predefine them.
  add_compile_definitions(UNICODE _UNICODE)
  if(CMAKE_BUILD_TYPE STREQUAL "Release")
    add_compile_options(-ffunction-sections -fdata-sections)
    add_link_options(-Wl,--gc-sections -s)
  endif()
endif()

function(bb_target_defaults tgt)
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${tgt} PRIVATE -Wall -Wextra -Wpedantic -Wno-unused-parameter -Wshadow -Wstrict-prototypes
                                          -Wmissing-prototypes -Wformat=2)
    if(BB_WERROR)
      target_compile_options(${tgt} PRIVATE -Werror)
    endif()
  endif()
  if(BB_ASSERTS)
    target_compile_definitions(${tgt} PRIVATE BBF_ASSERTS=1)
  endif()
  if(BB_FAULT_INJECTION)
    target_compile_definitions(${tgt} PRIVATE BBF_FAULT_INJECTION=1)
  endif()
endfunction()
