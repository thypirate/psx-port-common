# In-game menu looks (this repo's menu/): a port's own drawing of recomp-ui's in-game menu.
#
# In a CMake build (after the target that makes the executable):
#
#   include("${CMAKE_CURRENT_SOURCE_DIR}/port-common/cmake/menu.cmake")
#   psx_port_add_menu_look(psx-runtime syphon_filter michroma)     # look, then the fonts it uses
#   psx_port_add_menu_look(psx-runtime porsche_challenge kanit_mediumitalic kanit_semibolditalic kanit_extrabolditalic)
#   psx_port_add_menu_look(psx-runtime spider_man kronaone selawik_semibold)
#   psx_port_add_menu_look(psx-runtime circuit_breakers oxanium_semibold oxanium_extrabold)
#   psx_port_add_menu_look(psx-runtime duke_nukem michroma)
#   psx_port_add_menu_look(psx-runtime road_rash courierprime_bold yanonekaffeesatz_bold)
#
# and in one of the port's sources, a constructor that passes port_menu_look_<look>() (menu_looks.h) to
# recomp_ui_psx_menu_set_look(), and the look's save states screen and launcher to the two calls named in menu_looks.h. The font is built into the exe, so nothing has to be staged next to it. recomp-ui/ is
# taken from the port's root (its headers and the stb_truetype copy it vendors).

set(_PSX_PORT_MENU_DIR "${CMAKE_CURRENT_LIST_DIR}/../menu")
get_filename_component(_PSX_PORT_MENU_DIR "${_PSX_PORT_MENU_DIR}" ABSOLUTE)

# <binary dir>/port_menu_fonts/<name>.c: the font file as port_menu_font_<name>[] and its size. The name is the file's in
# lower case: "michroma" for Michroma-Regular.ttf, "kanit_mediumitalic" for one of several files of a family.
function(_psx_port_menu_font name out)
    file(GLOB _ttf "${_PSX_PORT_MENU_DIR}/fonts/*.ttf")
    foreach(_file IN LISTS _ttf)
        get_filename_component(_stem "${_file}" NAME_WE)
        string(TOLOWER "${_stem}" _stem)
        string(REGEX REPLACE "-regular$" "" _stem "${_stem}")
        string(REPLACE "-" "_" _stem "${_stem}")
        if(_stem STREQUAL name)
            set(_font "${_file}")
        endif()
    endforeach()
    if(NOT _font)
        message(FATAL_ERROR "psx_port_add_menu_look: no font '${name}' in ${_PSX_PORT_MENU_DIR}/fonts")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_font}")
    file(READ "${_font}" _hex HEX)
    string(LENGTH "${_hex}" _digits)
    math(EXPR _size "${_digits} / 2")
    string(REGEX REPLACE "(..)" "0x\\1," _bytes "${_hex}")
    set(_c "${CMAKE_CURRENT_BINARY_DIR}/port_menu_fonts/${name}.c")
    file(CONFIGURE OUTPUT "${_c}" CONTENT
"/* Generated from port-common/menu/fonts by cmake/menu.cmake. */
extern const unsigned char port_menu_font_@name@[];
extern const unsigned port_menu_font_@name@_size;
const unsigned char port_menu_font_@name@[] = {@_bytes@};
const unsigned port_menu_font_@name@_size = @_size@;
" @ONLY)
    set(${out} "${_c}" PARENT_SCOPE)
endfunction()

function(psx_port_add_menu_look target look)
    if(NOT TARGET ${target})
        message(FATAL_ERROR "psx_port_add_menu_look: no target '${target}'")
    endif()
    set(_src "${_PSX_PORT_MENU_DIR}/look_${look}.cpp")
    if(NOT EXISTS "${_src}")
        message(FATAL_ERROR "psx_port_add_menu_look: no look '${look}' (${_src})")
    endif()
    file(GLOB _parts CONFIGURE_DEPENDS "${_PSX_PORT_MENU_DIR}/look_${look}_*.cpp")
    target_sources(${target} PRIVATE "${_src}" ${_parts} "${_PSX_PORT_MENU_DIR}/menu_canvas.cpp"
        "${_PSX_PORT_MENU_DIR}/menu_look.cpp" "${_PSX_PORT_MENU_DIR}/menu_state.cpp"
        "${_PSX_PORT_MENU_DIR}/menu_states.cpp")
    foreach(_name IN LISTS ARGN)
        _psx_port_menu_font(${_name} _font_c)
        target_sources(${target} PRIVATE "${_font_c}")
    endforeach()
    target_include_directories(${target} PRIVATE "${_PSX_PORT_MENU_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/recomp-ui/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/recomp-ui/src/third_party/imgui")
endfunction()
