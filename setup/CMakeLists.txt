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
add_executable(SETUP WIN32 main.cpp work.cpp soundtrack.cpp retro.cpp ../tools/http.cpp fonts.c music.c)
# RetroAchievements' requests and answers: rcheevos (MIT, the rcheevos submodule), its web API and what that uses
set(RC ${CMAKE_CURRENT_SOURCE_DIR}/../rcheevos)
file(GLOB RC_SOURCES ${RC}/src/rapi/*.c ${RC}/src/rcheevos/*.c)
list(APPEND RC_SOURCES ${RC}/src/rc_compat.c ${RC}/src/rc_util.c ${RC}/src/rc_version.c ${RC}/src/rhash/md5.c)
target_sources(SETUP PRIVATE ${RC_SOURCES})
target_include_directories(SETUP PRIVATE ${RC}/include)
set_source_files_properties(${RC_SOURCES} PROPERTIES COMPILE_DEFINITIONS "RC_DISABLE_LUA" COMPILE_OPTIONS "-w")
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
  target_link_libraries(SETUP PRIVATE winhttp)
  enable_language(RC)
  target_sources(SETUP PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../art/icon/launcher.rc)
endif()
