cmake_minimum_required(VERSION 3.20)
project(RiverCityRansomRecomp C CXX)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

set(NESRECOMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/nesrecomp" CACHE PATH "NESRecomp engine checkout")
set(NESRECOMP_ROM "" CACHE FILEPATH "ROM image to recompile (not distributed)")
set(NESRECOMP_HOST_COMPILER "" CACHE FILEPATH "Prebuilt host NESRecomp compiler (required for cross builds)")
if(NOT EXISTS "${NESRECOMP_ROM}")
    message(FATAL_ERROR "Set NESRECOMP_ROM to your River City Ransom (USA) ROM image")
endif()
set(seeds "")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/cyc_seeds.txt")
    set(seeds SEED_FILE "${CMAKE_CURRENT_SOURCE_DIR}/cyc_seeds.txt")
endif()
include("${NESRECOMP_ROOT}/runner/cyc/project.cmake")
nesrecomp_add_cycle_game(RiverCityRansom
    ROM "${NESRECOMP_ROM}"
    GAME_CONFIG "${CMAKE_CURRENT_SOURCE_DIR}/game.toml"
    RECOMPILER "${NESRECOMP_HOST_COMPILER}"
    ${seeds}
    PLAYERS 2 MODS WIDESCREEN SLOWDOWN_LINES 262
    HOST_EXTRAS src/rcr_extras.c src/rcr_scene.c src/rcr_crt.c src/rcr_game.c src/rcr_rules.c src/rcr_track.c
        src/rcr_hud.c src/rcr_ach.c src/rcr_gallery.cpp src/hd/hd_place.c src/hd/hd_gl.c)
# Everybody builds his own copy. Two of them may play together when this matches:
# a hash of everything here that decides what the game does. src/hd only draws, and
# LIST_DIRECTORIES keeps it out: a player with HD-2D may meet one without.
include("${CMAKE_CURRENT_SOURCE_DIR}/pins.cmake")
file(GLOB identity LIST_DIRECTORIES false RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS src/* patches/*.patch mods/preloaded/packages/*/*/manifest.toml)
list(APPEND identity CMakeLists.txt pins.cmake game.toml cyc_seeds.txt)
list(SORT identity)
set(all "")
foreach(file IN LISTS identity)
    file(READ "${CMAKE_CURRENT_SOURCE_DIR}/${file}" text)
    string(REPLACE "\r" "" text "${text}")
    string(SHA256 text "${text}")
    string(APPEND all "${file} ${text}\n")
endforeach()
string(SHA256 identity "${all}")
target_compile_definitions(RiverCityRansom PRIVATE "NESRECOMP_NET_BUILD_ID=\"rcrness ${RCR_VERSION} ${identity}\"")
message(STATUS "Netplay identity: ${identity}")
option(RCR_NETPLAY "Two players over the network, with rollback" ON)
if(RCR_NETPLAY)
    nesrecomp_enable_recomp_net(RiverCityRansom)
endif()
option(RCR_TESTS "Also build tools/crt_test and tools/hd_test, which draw with this computer's OpenGL" OFF)
if(RCR_TESTS)
    add_executable(crt_test tools/crt_test.c src/rcr_crt.c)
    target_include_directories(crt_test PRIVATE src "${NESRECOMP_ROOT}/runner/include")
    target_compile_definitions(crt_test PRIVATE CYC_WITH_SDL SDL_MAIN_HANDLED)
    target_link_libraries(crt_test PRIVATE SDL2::SDL2)
    add_executable(hd_test tools/hd_test.c src/hd/hd_gl.c src/hd/hd_place.c)
    target_include_directories(hd_test PRIVATE src src/hd "${NESRECOMP_ROOT}/runner/include")
    target_compile_definitions(hd_test PRIVATE CYC_WITH_SDL SDL_MAIN_HANDLED)
    target_link_libraries(hd_test PRIVATE SDL2::SDL2)
    if(UNIX)
        target_link_libraries(crt_test PRIVATE m)
        target_link_libraries(hd_test PRIVATE m)
    endif()
endif()
add_custom_command(TARGET RiverCityRansom POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/mods/preloaded/packages"
        "$<TARGET_FILE_DIR:RiverCityRansom>/mods/packages"
    VERBATIM)
target_compile_definitions(RiverCityRansom PRIVATE
    NESRECOMP_NO_MINIDUMP NESRECOMP_NO_MOD_TRANSFER RECOMP_UI_NO_COVER_TOOL IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS)
if(WIN32)
    # The launcher's dialogs without the bundled library's cmd and PowerShell code.
    get_target_property(rcr_sources RiverCityRansom SOURCES)
    list(FILTER rcr_sources EXCLUDE REGEX "tinyfiledialogs\\.c$")
    set_target_properties(RiverCityRansom PROPERTIES SOURCES "${rcr_sources}")
    target_sources(RiverCityRansom PRIVATE src/rcr_dialogs.c)
    enable_language(RC)
    target_sources(RiverCityRansom PRIVATE res/app.rc)
    if(MINGW)
        # One file to carry: no console window, and no compiler runtime DLLs.
        target_link_options(RiverCityRansom PRIVATE -mwindows -static)
    endif()
endif()
