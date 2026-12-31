# The launcher decodes user-provided deltas. No shell, external patch
# executables, encoder, or game code is involved in this target.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  cmake_minimum_required(VERSION 3.20)
  project(undub_test C)
  add_library(rvzimport SHARED delta.c)
  target_include_directories(rvzimport PRIVATE "$ENV{JAVA_HOME}/include" "$ENV{JAVA_HOME}/include/linux")
else()
  target_sources(rvzimport PRIVATE delta.c)
endif()

set(src "${CMAKE_CURRENT_SOURCE_DIR}/../../build/android/rvz-codecs/undub")
add_library(undub_codecs STATIC "${src}/xd3/xdelta3.c" "${src}/xz/xz_dec_stream.c"
    "${src}/xz/xz_dec_lzma2.c" "${src}/xz/xz_crc32.c")
set_target_properties(undub_codecs PROPERTIES C_VISIBILITY_PRESET hidden POSITION_INDEPENDENT_CODE ON)
target_include_directories(undub_codecs PUBLIC "${src}/xd3" "${src}/xz" PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
# The Android edition and Linux build host are both LP64.
target_compile_definitions(undub_codecs PUBLIC SIZEOF_SIZE_T=8 SIZEOF_UNSIGNED_INT=4
    SIZEOF_UNSIGNED_LONG_LONG=8 SIZEOF_UNSIGNED_LONG=8 XD3_ENCODER=0 XD3_MAIN=0
    SECONDARY_DJW=1 SECONDARY_FGK=0 SECONDARY_LZMA=1)
target_link_libraries(rvzimport PRIVATE undub_codecs)
