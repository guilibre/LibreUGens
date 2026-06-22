cmake_minimum_required(VERSION 4.1)

project(LibreUGens)

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# No target uses C++ modules; the scan runs clang-scan-deps in-process,
# bypassing the Nix cc-wrapper's libstdc++ -isystem injection and failing
# to find <cassert> and friends.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

include(cmake/compiler-flags.cmake)

set(SC_EXTENSIONS_DIR
    "$ENV{HOME}/.local/share/SuperCollider/Extensions"
    CACHE PATH
    "SuperCollider user extensions directory"
)

set(SC_SRC_PATH "" CACHE PATH
    "SuperCollider header root containing plugin_interface/ and common/")

if(NOT SC_SRC_PATH AND DEFINED ENV{SC_SRC_PATH})
    set(SC_SRC_PATH "$ENV{SC_SRC_PATH}")
endif()

if(NOT SC_SRC_PATH)
    find_path(_sc_header_root plugin_interface/SC_PlugIn.hpp
        PATHS
            /usr/local/include/SuperCollider
            /usr/include/SuperCollider
            /opt/homebrew/include/SuperCollider
            /opt/local/include/SuperCollider
        NO_DEFAULT_PATH
    )
    if(_sc_header_root)
        set(SC_SRC_PATH "${_sc_header_root}" CACHE PATH
            "SuperCollider header root containing plugin_interface/ and common/" FORCE)
    endif()
endif()

if(NOT SC_SRC_PATH
   OR NOT EXISTS "${SC_SRC_PATH}/plugin_interface/SC_PlugIn.hpp"
   OR NOT EXISTS "${SC_SRC_PATH}/common/SC_Types.h")
    message(FATAL_ERROR
        "SC_SRC_PATH must point to the SuperCollider header root containing "
        "plugin_interface/ and common/ (for example /usr/local/include/SuperCollider). "
        "Pass -DSC_SRC_PATH=<path> to cmake.")
endif()

include_directories(
    "${SC_SRC_PATH}/plugin_interface"
    "${SC_SRC_PATH}/common"
    helpers
)

macro(add_sc_plugin NAME)
    set(_src ${CMAKE_CURRENT_SOURCE_DIR}/${NAME})
    set(_extra_sources)
    foreach(_f ${ARGN})
        list(APPEND _extra_sources ${_src}/${_f})
    endforeach()
    add_library(${NAME} MODULE ${_src}/${NAME}.cpp ${_extra_sources})
    set_target_properties(${NAME} PROPERTIES PREFIX "" SUFFIX ".scx")
    install(TARGETS ${NAME} LIBRARY DESTINATION ${SC_EXTENSIONS_DIR}/${PROJECT_NAME})
    install(FILES ${_src}/${NAME}.sc DESTINATION ${SC_EXTENSIONS_DIR}/${PROJECT_NAME}/Classes)
    install(FILES ${_src}/${NAME}.schelp DESTINATION ${SC_EXTENSIONS_DIR}/${PROJECT_NAME}/HelpSource/Classes)
endmacro()

add_sc_plugin(LibreCrash)
add_sc_plugin(LibreFM)
add_sc_plugin(LibreGranular)
add_sc_plugin(LibrePluck)
add_sc_plugin(LibrePolyphony pitch_tracker.cpp key_detector.cpp harmony.cpp register_tracker.cpp voice_role.cpp progression.cpp)
add_sc_plugin(LibreRingMod)
