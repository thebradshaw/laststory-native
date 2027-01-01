cmake_minimum_required(VERSION 3.20)
project(setup C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
find_package(SDL3 REQUIRED CONFIG)
find_package(Threads REQUIRED)
# WIN32 so that no console window opens with it. The file is "The Last Story Launcher[.exe]", not SETUP: Windows
# treats programs named setup or install as installers, and virus scanners look harder at them (its first page
# still says SETUP).
add_executable(SETUP WIN32 main.cpp work.cpp soundtrack.cpp fonts.c music.c)
set_target_properties(SETUP PROPERTIES OUTPUT_NAME "The Last Story Launcher")
if(CMAKE_BUILD_TYPE STREQUAL Release)
  target_link_options(SETUP PRIVATE -s)    # no debugging data in the file the player gets
endif()
target_include_directories(SETUP SYSTEM PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(SETUP PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -Wno-unused-function>)
set_source_files_properties(fonts.c PROPERTIES COMPILE_OPTIONS "-I${CMAKE_CURRENT_SOURCE_DIR}"
  OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/fonts/CormorantSC-SemiBold.ttf;${CMAKE_CURRENT_SOURCE_DIR}/fonts/Jura-SemiBold.ttf")
set_source_files_properties(music.c PROPERTIES COMPILE_OPTIONS "-I${CMAKE_CURRENT_SOURCE_DIR};-w"
  OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/music/setup.ogg")
if(TARGET SDL3::SDL3-static)
  target_link_libraries(SETUP PRIVATE SDL3::SDL3-static Threads::Threads)    # one file, nothing beside it
else()
  target_link_libraries(SETUP PRIVATE SDL3::SDL3 Threads::Threads)
endif()
if(WIN32)
  enable_language(RC)
  target_sources(SETUP PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../art/icon/launcher.rc)
endif()
