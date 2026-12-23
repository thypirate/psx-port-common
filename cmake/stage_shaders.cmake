# Stage the shared post-effect presets (this repo's shaders/) for a port. A file of the same name in the port's own
# shaders/ wins, so a game can keep its own tuning of one preset and add presets of its own.
#
# Where the game looks: game.toml's [video] post_shader ("shaders/polish.pfx") and the launcher's preset list
# (every shaders/*.pfx) resolve against the GAME ROOT, which the runtime finds by walking up from the game.toml
# next to the exe to the first folder holding .gitignore, .git or CMakeLists.txt (psxrecomp config_loader.cpp
# find_project_root). In a git checkout and in a build kit that is the folder holding the port's CMakeLists.txt,
# not the build folder. So a port needs the presets in two places:
#
#   <game root>/shaders/   what the game reads when it runs from a checkout or a kit. In a build kit the packaging
#                          script puts the merged set there; in a git checkout this step copies each shared file
#                          the port does not track there (the copies are untracked; the port's .gitignore hides
#                          them). Elsewhere (no .git) it only fills in missing files, so a kit's set stays as is.
#   <exe dir>/shaders/     the shared set with the port's own over it, for packages that ship the build folder as
#                          the game (a folder without those markers is its own game root).
#
# In a CMake build (after the target that makes the executable):
#
#   include("${CMAKE_CURRENT_SOURCE_DIR}/port-common/cmake/stage_shaders.cmake")
#   psx_port_stage_shaders(psx-runtime)            # game root and port shaders: ${CMAKE_CURRENT_SOURCE_DIR}
#
# It adds a step that runs on every build of the target and fills both places.
#
# As a script (packaging scripts, kits, any folder):
#
#   cmake -DPSX_SHADERS_DEST=<dir> [-DPSX_PORT_SHADERS=<port shaders dir>] -P port-common/cmake/stage_shaders.cmake
#       copies the shared set, then the port's folder over it, into <dir>
#   cmake -DPSX_GAME_ROOT=<port root> -P port-common/cmake/stage_shaders.cmake
#       fills <port root>/shaders/ as described above
#
# Files in a destination that no source holds are left alone (a player's own preset stays).

set(_PSX_STAGE_SHADERS_SCRIPT "${CMAKE_CURRENT_LIST_FILE}")
set(_PSX_PORT_COMMON_SHADERS "${CMAKE_CURRENT_LIST_DIR}/../shaders")
get_filename_component(_PSX_PORT_COMMON_SHADERS "${_PSX_PORT_COMMON_SHADERS}" ABSOLUTE)

if(CMAKE_SCRIPT_MODE_FILE AND CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
    cmake_policy(VERSION 3.16)   # script mode only (IN_LIST); an including project keeps its own policies
    if(NOT PSX_SHADERS_DEST AND NOT PSX_GAME_ROOT)
        message(FATAL_ERROR "stage_shaders.cmake: pass -DPSX_SHADERS_DEST=<dir> and/or -DPSX_GAME_ROOT=<port root>")
    endif()
    if(NOT IS_DIRECTORY "${_PSX_PORT_COMMON_SHADERS}")
        message(FATAL_ERROR "stage_shaders.cmake: no ${_PSX_PORT_COMMON_SHADERS} (git submodule update --init)")
    endif()
    if(PSX_GAME_ROOT)
        # A git checkout: the files the port tracks in shaders/ are its own and stay; every other shared file is
        # refreshed. Anywhere else (a build kit): only missing files are added.
        set(_tracked "")
        set(_checkout OFF)
        if(EXISTS "${PSX_GAME_ROOT}/.git")
            find_program(_PSX_GIT git)
            if(_PSX_GIT)
                execute_process(COMMAND "${_PSX_GIT}" -C "${PSX_GAME_ROOT}" ls-files -- shaders
                                OUTPUT_VARIABLE _ls RESULT_VARIABLE _rc ERROR_QUIET)
                if(_rc EQUAL 0)
                    set(_checkout ON)
                    string(REPLACE "\n" ";" _tracked "${_ls}")
                endif()
            endif()
            if(NOT _checkout)
                message(STATUS "stage_shaders.cmake: git not usable in ${PSX_GAME_ROOT}; adding missing presets only")
            endif()
        endif()
        file(MAKE_DIRECTORY "${PSX_GAME_ROOT}/shaders")
        file(GLOB _shared RELATIVE "${_PSX_PORT_COMMON_SHADERS}" "${_PSX_PORT_COMMON_SHADERS}/*")
        foreach(_f IN LISTS _shared)
            set(_dst "${PSX_GAME_ROOT}/shaders/${_f}")
            if("shaders/${_f}" IN_LIST _tracked)
                continue()   # the port's own version
            endif()
            if(_checkout OR NOT EXISTS "${_dst}")
                execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                                "${_PSX_PORT_COMMON_SHADERS}/${_f}" "${_dst}" RESULT_VARIABLE _rc)
                if(NOT _rc EQUAL 0)
                    message(FATAL_ERROR "stage_shaders.cmake: copying ${_f} to ${_dst} failed (${_rc})")
                endif()
            endif()
        endforeach()
    endif()
    if(PSX_SHADERS_DEST)
        set(_dirs "${_PSX_PORT_COMMON_SHADERS}")
        if(PSX_PORT_SHADERS AND IS_DIRECTORY "${PSX_PORT_SHADERS}")
            list(APPEND _dirs "${PSX_PORT_SHADERS}")
        endif()
        foreach(_dir IN LISTS _dirs)
            execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_directory "${_dir}" "${PSX_SHADERS_DEST}"
                            RESULT_VARIABLE _rc)
            if(NOT _rc EQUAL 0)
                message(FATAL_ERROR "stage_shaders.cmake: copying ${_dir} to ${PSX_SHADERS_DEST} failed (${_rc})")
            endif()
        endforeach()
    endif()
    return()
endif()

function(psx_port_stage_shaders target)
    if(NOT IS_DIRECTORY "${_PSX_PORT_COMMON_SHADERS}")
        message(FATAL_ERROR "psx_port_stage_shaders: no ${_PSX_PORT_COMMON_SHADERS} (git submodule update --init)")
    endif()
    # A target of its own that runs on every build (it has no outputs), ordered before the executable: the copies
    # follow a submodule bump or a new port preset even when nothing relinks. The folders are read when it runs.
    add_custom_target(${target}_port_shaders
        COMMAND "${CMAKE_COMMAND}"
            "-DPSX_GAME_ROOT=${CMAKE_CURRENT_SOURCE_DIR}"
            "-DPSX_SHADERS_DEST=$<TARGET_FILE_DIR:${target}>/shaders"
            "-DPSX_PORT_SHADERS=${CMAKE_CURRENT_SOURCE_DIR}/shaders"
            -P "${_PSX_STAGE_SHADERS_SCRIPT}"
        COMMENT "Staging shaders/ (port-common, then the port's own)"
        VERBATIM)
    add_dependencies(${target} ${target}_port_shaders)
endfunction()
