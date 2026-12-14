# Native 1.6.0 candidate guard (BB-PRODUCT-ADMISSION02 A, NATIVE_ADMISSION.md O-1): N-12 set_authority is NOT public.
# The only writer is the composition root through the storage-private bb_store_set_authority (src/storage/bb_stg_policy.h).
# Fails when any public header declares, or any storage source defines, a bbf_store_set_authority symbol.
# cmake -DROOT=<repo> -P check_public_authority_writer.cmake
file(GLOB _hdrs "${ROOT}/include/bbf/*.h" "${ROOT}/contracts/v1/native/*.h")
file(GLOB _srcs "${ROOT}/src/storage/*.c" "${ROOT}/src/storage/*.h")
set(_bad "")
foreach(_f IN LISTS _hdrs _srcs)
  file(READ "${_f}" _t)
  string(REGEX MATCH "[^_a-zA-Z]bbf_store_set_authority[ \t]*\\(" _m "${_t}")
  if(_m)
    list(APPEND _bad "${_f}")
  endif()
endforeach()
if(_bad)
  message(FATAL_ERROR "public N-12 writer bbf_store_set_authority present in: ${_bad}")
endif()
file(READ "${ROOT}/src/storage/bb_stg_policy.h" _p)
string(FIND "${_p}" "int bb_store_set_authority(" _i)
if(_i LESS 0)
  message(FATAL_ERROR "storage-private writer bb_store_set_authority missing from src/storage/bb_stg_policy.h")
endif()
message(STATUS "authority_writer=private (no public bbf_store_set_authority; bb_store_set_authority storage-private)")
