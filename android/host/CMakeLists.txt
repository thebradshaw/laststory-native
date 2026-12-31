cmake_minimum_required(VERSION 3.20)
project(tls_rvz_inputs LANGUAGES C CXX)

# Stage the pinned codecs with python3 android/rvz_codecs.py before configuring.
find_package(ZLIB REQUIRED)
include(../codecs.cmake)
add_library(rvz_inputs_reader STATIC ../native/rvz.cpp)
target_compile_features(rvz_inputs_reader PUBLIC cxx_std_20)
target_compile_definitions(rvz_inputs_reader PRIVATE TLS_RVZ_INPUTS_ONLY=1)
target_link_libraries(rvz_inputs_reader PUBLIC rvz_codecs ZLIB::ZLIB)

add_executable(rvz-inputs rvz_inputs.cpp)
target_link_libraries(rvz-inputs PRIVATE rvz_inputs_reader)

include(CTest)
if(BUILD_TESTING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_executable(rvz-test ../tests/rvz.cpp ../native/rvz.cpp)
    target_compile_features(rvz-test PRIVATE cxx_std_20)
    target_link_libraries(rvz-test PRIVATE rvz_codecs ZLIB::ZLIB)
    # Only the synthetic test driver accepts a CRC supplied by the caller.
    add_executable(rvz-inputs-test ../tests/rvz.cpp)
    target_link_libraries(rvz-inputs-test PRIVATE rvz_inputs_reader)
    add_test(NAME rvz-import COMMAND ${CMAKE_COMMAND} -E env
        TLS_RVZ_TEST=$<TARGET_FILE:rvz-test>
        TLS_RVZ_INPUTS=$<TARGET_FILE:rvz-inputs>
        TLS_RVZ_INPUTS_TEST=$<TARGET_FILE:rvz-inputs-test>
        ${Python3_EXECUTABLE} ${CMAKE_CURRENT_LIST_DIR}/../tests/test_rvz.py -v)
endif()
