# The port's targets, included by the generated build with
# -DWIIKIT_EXTRA=<this file>: the game's own layer linked into wiiboot.
target_sources(wiiboot PRIVATE ${CMAKE_CURRENT_LIST_DIR}/tls.cpp ${CMAKE_CURRENT_LIST_DIR}/natives.cpp ${CMAKE_CURRENT_LIST_DIR}/icons.cpp ${CMAKE_CURRENT_LIST_DIR}/padfilm.cpp ${CMAKE_CURRENT_LIST_DIR}/notice.cpp ${CMAKE_CURRENT_LIST_DIR}/cheats.cpp ${CMAKE_CURRENT_LIST_DIR}/exitmenu.cpp)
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
