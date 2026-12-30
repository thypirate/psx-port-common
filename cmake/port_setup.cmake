# The part of a port's CMakeLists.txt that is the same in every port: the launcher, the setup launcher, the build kit's
# compiled cache, and the config files and player guide next to the exe.
#
#   option(SF1_SETUP_HOST "Build the setup launcher (no game C; first-run generate + rebuild wizard)" OFF)
#   include("${CMAKE_CURRENT_SOURCE_DIR}/port-common/cmake/port_setup.cmake")
#   psx_port_setup(SF1_SETUP_HOST SyphonFilter)               # before the framework's runtime.cmake
#   include("${PSXRECOMP_ROOT}/runtime/runtime.cmake")
#   psxrecomp_add_game_runtime(psx-runtime
#       ${PSX_PORT_SETUP_ARGS}                                # set by psx_port_setup
#       ...)
#   psx_port_stage_configs(psx-runtime)                       # after it
#
# The option() stays in the port's own CMakeLists.txt: kit/check_kit_options.py reads a port's options there.

# psx_port_setup(<setup host option> <setup launcher exe name>)
#
# Launcher: the shared recomp-ui launcher is where players pick the disc, the BIOS and their settings. It is built from
# the recomp-ui checkout at the port's root (submodule: the fork thypirate/recomp-ui), or from
# -DRECOMP_UI_ROOT=<checkout>. Without one the game boots straight in and settings come only from game.toml,
# settings.toml and env vars.
#
# Setup launcher (-D<setup host option>=ON): the runtime without any game or BIOS C, plus the first-run setup wizard
# (the port's codegen_setup.c). The Windows build kit ships it as <setup launcher exe name>.exe at the kit root: on
# first start it asks for the player's disc or discs (and an optional SCPH-1001 dump; OpenBIOS otherwise), generates
# the game C, builds build-release/ with the kit's flavor, and from then on forwards to that exe. It holds none of the
# game's code. Its name is never the game's *_Recompiled name: the release checks refuse that name in a kit, and the
# launcher must not be mistaken for the game it builds into build-release/. PSX_PORT_SETUP_ARGS holds its arguments
# for psxrecomp_add_game_runtime, and is empty in a normal build.
#
# Build kit: the Windows kit ships kit-cache/ccache (scripts/build_kit_cache.sh), every framework object (runtime,
# launcher, shared cores, third-party libraries, OpenBIOS) compiled with the kit's flags, so a player's first build
# compiles little more than the game C. A checkout has none; -DPSXRECOMP_CCACHE_SEED_DIR= turns it off.
function(psx_port_setup setup_host_option setup_exe_name)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/recomp-ui/recomp_ui.cmake" OR
       (RECOMP_UI_ROOT AND EXISTS "${RECOMP_UI_ROOT}/recomp_ui.cmake"))
        set(PSX_RECOMP_UI ON CACHE BOOL "Build the recomp-ui launcher" FORCE)
    else()
        message(WARNING "No recomp-ui checkout (recomp-ui/ or -DRECOMP_UI_ROOT): building WITHOUT the launcher")
        set(PSX_RECOMP_UI OFF CACHE BOOL "No recomp-ui checkout" FORCE)
    endif()

    if(NOT DEFINED ${setup_host_option})
        message(FATAL_ERROR "psx_port_setup: no option ${setup_host_option}; declare it before the call")
    endif()
    set(_args "")
    if(${setup_host_option})
        set(PSXRECOMP_FORCE_SETUP_HOST ON CACHE BOOL "Setup host: link no game C" FORCE)
        set(PSX_SETUP_WIZARD ON CACHE BOOL "Advertise first-run setup wizard + Generate & rebuild in recomp-ui" FORCE)
        set(_args EXE_NAME "${setup_exe_name}"
            ENABLE_SETUP_WIZARD CODEGEN_SETUP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/codegen_setup.c")
    endif()
    set(PSX_PORT_SETUP_ARGS "${_args}" PARENT_SCOPE)

    if(NOT DEFINED PSXRECOMP_CCACHE_SEED_DIR AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/kit-cache/ccache")
        set(PSXRECOMP_CCACHE_SEED_DIR "kit-cache/ccache" CACHE PATH "ccache directory shipped with the build kit")
    endif()
endfunction()

# psx_port_stage_configs(<target>): copies the port's game.toml, and game_options.toml if it has one, next to the exe
# after each build, for direct starts from the build folder. The player guide, packaging/windows/HOW_TO_RUN.txt, goes
# there too: BUILD_FROM_DISC.txt sends players to it, and this step runs for every way to build a kit (the setup
# launcher, --prepare and the player scripts).
function(psx_port_stage_configs target)
    foreach(_file game.toml game_options.toml packaging/windows/HOW_TO_RUN.txt)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_file}")
            get_filename_component(_name "${_file}" NAME)
            add_custom_command(TARGET ${target} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${CMAKE_CURRENT_SOURCE_DIR}/${_file}"
                    "$<TARGET_FILE_DIR:${target}>/${_name}"
                COMMENT "Staging ${_name}"
                VERBATIM)
        endif()
    endforeach()
endfunction()
