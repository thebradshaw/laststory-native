# The port's targets, included by the generated build with
# -DWIIKIT_EXTRA=<this file>: the game's own layer linked into wiiboot.
target_sources(wiiboot PRIVATE ${CMAKE_CURRENT_LIST_DIR}/tls.cpp ${CMAKE_CURRENT_LIST_DIR}/natives.cpp ${CMAKE_CURRENT_LIST_DIR}/icons.cpp ${CMAKE_CURRENT_LIST_DIR}/padfilm.cpp ${CMAKE_CURRENT_LIST_DIR}/notice.cpp ${CMAKE_CURRENT_LIST_DIR}/cheats.cpp ${CMAKE_CURRENT_LIST_DIR}/exitmenu.cpp
  ${CMAKE_CURRENT_LIST_DIR}/achievements.cpp ${CMAKE_CURRENT_LIST_DIR}/local_achievements.cpp
  ${CMAKE_CURRENT_LIST_DIR}/http.cpp)
enable_language(C)                  # (rcheevos is C; the generated project names C++ only)
# RetroAchievements: rcheevos (MIT, the rcheevos submodule), its client and runtime; the disc's hash is made by the
# launcher (tools/rahash), so rhash is left out but for its MD5
file(GLOB RCHEEVOS_SOURCES ${CMAKE_CURRENT_LIST_DIR}/../rcheevos/src/rcheevos/*.c ${CMAKE_CURRENT_LIST_DIR}/../rcheevos/src/rapi/*.c)
list(APPEND RCHEEVOS_SOURCES ${CMAKE_CURRENT_LIST_DIR}/../rcheevos/src/rc_client.c ${CMAKE_CURRENT_LIST_DIR}/../rcheevos/src/rc_compat.c
  ${CMAKE_CURRENT_LIST_DIR}/../rcheevos/src/rc_util.c ${CMAKE_CURRENT_LIST_DIR}/../rcheevos/src/rc_version.c
  ${CMAKE_CURRENT_LIST_DIR}/../rcheevos/src/rhash/md5.c)
target_sources(wiiboot PRIVATE ${RCHEEVOS_SOURCES})
target_include_directories(wiiboot PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../rcheevos/include)
set_source_files_properties(${RCHEEVOS_SOURCES} PROPERTIES COMPILE_DEFINITIONS "RC_DISABLE_LUA" COMPILE_OPTIONS "-w")
if(WIN32)
  target_link_libraries(wiiboot PRIVATE winhttp)
endif()
# (the messages' font is read into notice.cpp by the assembler)
set_source_files_properties(${CMAKE_CURRENT_LIST_DIR}/notice.cpp PROPERTIES
  COMPILE_DEFINITIONS "NOTICE_FONT=\"${CMAKE_CURRENT_LIST_DIR}/../setup/fonts/Jura-SemiBold.ttf\""
  OBJECT_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/../setup/fonts/Jura-SemiBold.ttf")
# (and the exit menu's three, into exitmenu.cpp)
set_source_files_properties(${CMAKE_CURRENT_LIST_DIR}/exitmenu.cpp PROPERTIES
  COMPILE_DEFINITIONS "MENU_FONT_LATIN=\"${CMAKE_CURRENT_LIST_DIR}/../setup/fonts/Questrial-menu.ttf\";MENU_FONT_TITLE=\"${CMAKE_CURRENT_LIST_DIR}/../setup/fonts/CormorantSC-SemiBold.ttf\";MENU_FONT_JP=\"${CMAKE_CURRENT_LIST_DIR}/../setup/fonts/NotoSansJP-Medium-menu.ttf\""
  OBJECT_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/../setup/fonts/Questrial-menu.ttf;${CMAKE_CURRENT_LIST_DIR}/../setup/fonts/CormorantSC-SemiBold.ttf;${CMAKE_CURRENT_LIST_DIR}/../setup/fonts/NotoSansJP-Medium-menu.ttf")
# The runtime and the port's layer fully optimized (build 52). The recompiled game code stays at the
# build's own -O1: -O2 measured no faster for it, and is slower to compile.
foreach(t wiikit_hw wiiboot)
  if(TARGET ${t})
    target_compile_options(${t} PRIVATE -O2)
  endif()
endforeach()
# The program's icon, manifest and details (Properties, Details)
if(WIN32)
  enable_language(RC)
  target_sources(wiiboot PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../art/icon/game.rc)
endif()
