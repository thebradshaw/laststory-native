# Pinned source archives staged by rvz_codecs.py. No device system libraries.
set(_rvz "${CMAKE_CURRENT_LIST_DIR}/../build/android/rvz-codecs")
set(_zstd "${_rvz}/zstd-1.5.7/lib")
set(_bz "${_rvz}/bzip2-1.0.8")
add_library(rvz_codecs STATIC
  "${CMAKE_CURRENT_LIST_DIR}/native/rvz_codecs.cpp"
  "${_zstd}/common/debug.c"
  "${_zstd}/common/entropy_common.c"
  "${_zstd}/common/error_private.c"
  "${_zstd}/common/fse_decompress.c"
  "${_zstd}/common/xxhash.c"
  "${_zstd}/common/zstd_common.c"
  "${_zstd}/decompress/huf_decompress.c"
  "${_zstd}/decompress/zstd_ddict.c"
  "${_zstd}/decompress/zstd_decompress.c"
  "${_zstd}/decompress/zstd_decompress_block.c"
  "${_rvz}/C/LzmaDec.c"
  "${_rvz}/C/Lzma2Dec.c"
  # bzlib.c references both decompression and compression. Link-time section
  # garbage collection removes unused entry points on Android.
  "${_bz}/bzlib.c"
  "${_bz}/blocksort.c"
  "${_bz}/compress.c"
  "${_bz}/crctable.c"
  "${_bz}/decompress.c"
  "${_bz}/huffman.c"
  "${_bz}/randtable.c")
target_include_directories(rvz_codecs PUBLIC "${CMAKE_CURRENT_LIST_DIR}/native"
                           PRIVATE "${_zstd}" "${_bz}" "${_rvz}/C")
target_compile_features(rvz_codecs PRIVATE cxx_std_20)
target_compile_definitions(rvz_codecs PRIVATE ZSTD_DISABLE_ASM=1 ZSTDLIB_VISIBLE=)
set_target_properties(rvz_codecs PROPERTIES POSITION_INDEPENDENT_CODE ON
                      C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden)
