# Shared Syphon Filter engine modules (this repo's sf-engine/): one source per enhancement, used by the Syphon Filter
# 1, 2 and 3 ports. Each module takes a table of per-game values (hook addresses and instruction words, struct
# offsets, register numbers, option and test variable names); the table and its notes stay in the port
# (src/sfN_<module>.c), never here.
#
# In a CMake build (after the target that makes the executable):
#
#   include("${CMAKE_CURRENT_SOURCE_DIR}/port-common/cmake/sf_engine.cmake")
#   psx_port_add_sf_engine(psx-runtime character_geometry widescreen)
#
# Each name adds sf-engine/sf_<name>.c to the target; sf-engine/ goes on its include path, so the port's table file
# includes "sf_<name>.h". The sources call only the PSXRecomp runtime's public headers (mod_plugins.h, cpu_state.h,
# gpu.h, pgxp.h), which the target already has on its include path.

set(_PSX_PORT_SF_ENGINE_DIR "${CMAKE_CURRENT_LIST_DIR}/../sf-engine")
get_filename_component(_PSX_PORT_SF_ENGINE_DIR "${_PSX_PORT_SF_ENGINE_DIR}" ABSOLUTE)

function(psx_port_add_sf_engine target)
    if(NOT TARGET ${target})
        message(FATAL_ERROR "psx_port_add_sf_engine: no target '${target}'")
    endif()
    foreach(_module IN LISTS ARGN)
        set(_src "${_PSX_PORT_SF_ENGINE_DIR}/sf_${_module}.c")
        if(NOT EXISTS "${_src}")
            message(FATAL_ERROR "psx_port_add_sf_engine: no shared module '${_module}' (${_src})")
        endif()
        target_sources(${target} PRIVATE "${_src}")
    endforeach()
    target_include_directories(${target} PRIVATE "${_PSX_PORT_SF_ENGINE_DIR}")
endfunction()
