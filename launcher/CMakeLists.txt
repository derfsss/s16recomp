# SPDX-License-Identifier: GPL-3.0-only
#
# The s16recomp launcher: every game's ROM set, found in the player's folder or dropped on the window, and Play. Each
# game is a program of its own beside it (named by its set: shinobi5, goldnaxe3d...), with games/<set>/ beside them.
# The launcher itself is the one the recomp ports share (../recomp-common/launcher, as cps2recomp has it; changed here
# only where a file says "Modified for s16recomp"). What is this project's is src/description.cpp, and the table of games tools/gamecfg.py writes from games/.
#   cmake -S launcher -B build/launcher -DGAMES="shinobi5;goldnaxe3d"   (GAMES: all of games/ if not given)
cmake_minimum_required(VERSION 3.20)
project(s16recomp_launcher CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)
if(NOT GAMES)
    execute_process(COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../tools/gamecfg.py --list
        OUTPUT_VARIABLE GAMES OUTPUT_STRIP_TRAILING_WHITESPACE)
    string(REPLACE "\n" ";" GAMES "${GAMES}")
endif()

set(LAUNCHER_GAME_NAME "s16recomp")
set(LAUNCHER_GAME_EXE s16recomp)
set(LAUNCHER_APP_ID io.github.derfsss.s16recomp)
set(LAUNCHER_HOME_ENV S16RECOMP_HOME)
set(LAUNCHER_DISCLAIMER "Not affiliated with Sega or the games' other makers.")
set(LAUNCHER_PORT_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/description.cpp)
set(LAUNCHER_COLLECTION ON)
file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/../VERSION LAUNCHER_VERSION LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/../VERSION)
# (no LAUNCHER_UPDATE_REPO: the launcher does not look for new versions)
include(../recomp-common/launcher/launcher.cmake)

set(GAMES_HEADER "${CMAKE_CURRENT_BINARY_DIR}/collection/games.h")
execute_process(COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/../tools/gamecfg.py --collection ${GAMES_HEADER} ${GAMES}
    RESULT_VARIABLE written)
if(NOT written EQUAL 0)
    message(FATAL_ERROR "the table of games was not written")
endif()
foreach(game ${GAMES})
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/../games/${game}/game.cfg ${CMAKE_CURRENT_SOURCE_DIR}/../games/${game}/roms.txt)
endforeach()
target_include_directories(launcher PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/collection")
# (the table's fingerprint marks the saved ROM checks: a new table, with other games or versions, checks the sets again)
file(SHA1 ${GAMES_HEADER} GAMES_STAMP)
string(SUBSTRING ${GAMES_STAMP} 0 12 GAMES_STAMP)
target_compile_definitions(launcher PRIVATE LAUNCHER_GAMES_STAMP="${GAMES_STAMP}")

find_package(ZLIB REQUIRED)
set(RECOMP_ARCHIVE_RAR OFF CACHE BOOL "" FORCE)
include(../recomp-common/archive.cmake)
target_link_libraries(launcher PRIVATE ZLIB::ZLIB recomp_archive)
