cmake_minimum_required(VERSION 3.20)
project(setup C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
find_package(SDL3 REQUIRED CONFIG)
find_package(Threads REQUIRED)
# Named for what the player sees; WIN32 so that no console window opens with it.
add_executable(SETUP WIN32 main.cpp work.cpp fonts.c music.c)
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
