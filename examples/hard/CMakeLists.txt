cmake_minimum_required(VERSION 3.20)
project(distimgui_lua_example_hard LANGUAGES C CXX)

# Hard example: distimgui (SEPARATED_SHARED + backend plugins) plus two isolated widget plugins
# driven by a sandboxed Lua script:
#   DistImgui                - runtime, fonts, backends, host services and plugin loader
#   DistImGuiLua             - this repository; the Lua plugin (IPLUGIN), executes/debugs hard.lua
#   DistImGuiColorTextEdit   - text editor widget plugin (IPLUGIN), edits hard.lua
#
# External projects are looked up as installed CMake packages first; when not installed they are
# fetched from GitHub (standard FetchContent source overrides are still possible).
# The default install prefix is <DistImGuiLua>/exec/<Debug|Release>; after `cmake --install` the bin
# directory contains the executable, hard.lua, every runtime/plugin DLL and the missing
# MinGW/GLFW/FreeType runtime DLLs, so the application runs without modifying PATH.

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 99)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
    if(CMAKE_BUILD_TYPE)
        set(_example_install_type "${CMAKE_BUILD_TYPE}")
    else()
        set(_example_install_type "Debug")
    endif()
    get_filename_component(_example_repo_root "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
    set(CMAKE_INSTALL_PREFIX "${_example_repo_root}/exec/${_example_install_type}" CACHE PATH "Install prefix" FORCE)
endif()
set(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT FALSE)

if(NOT DEFINED CACHE_DIR)
    set(CACHE_DIR "${CMAKE_BINARY_DIR}/_vendor" CACHE PATH "Download cache for third-party source archives")
endif()

# Plugin options used when dependencies are fetched from GitHub.
set(STATIC OFF CACHE BOOL "" FORCE)
set(SHARED OFF CACHE BOOL "" FORCE)
set(IPLUGIN ON CACHE BOOL "" FORCE)
set(DISTIMGUILUA_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(DISTIMGUILUA_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(DISTIMGUICT_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(DISTIMGUICT_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)

include(FetchContent)

set(DISTIMGUI_GIT_REPOSITORY "https://github.com/Murlokotom/distimgui.git" CACHE STRING "distimgui repository URL")
set(DISTIMGUI_GIT_TAG "main" CACHE STRING "distimgui git revision")
find_package(DistImgui CONFIG QUIET)
if(NOT TARGET DistImgui::runtime)
    # Fixed distimgui configuration for the fetched source: separated shared runtime and two
    # backend DLLs (OpenGL3/GLFW + DX11/Win32).
    set(SINGLE_SHARED OFF CACHE BOOL "" FORCE)
    set(SINGLE_STATIC OFF CACHE BOOL "" FORCE)
    set(SEPARATED_SHARED ON CACHE BOOL "" FORCE)
    set(BACKEND "OPENGL3_GLFW;DX11_WIN32" CACHE STRING "" FORCE)
    set(BACKEND_PLUGIN ON CACHE BOOL "" FORCE)
    set(FONT_PLUGIN OFF CACHE BOOL "" FORCE)
    set(IPLUGIN_SUPPORT ON CACHE BOOL "" FORCE)
    set(EXAMPLE OFF CACHE BOOL "" FORCE)
    set(DISTIMGUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(DISTIMGUI_ENABLE_INSTALL ON CACHE BOOL "" FORCE)
    FetchContent_Declare(DistImgui
        GIT_REPOSITORY "${DISTIMGUI_GIT_REPOSITORY}"
        GIT_TAG "${DISTIMGUI_GIT_TAG}")
    FetchContent_MakeAvailable(DistImgui)
    set(_distimgui_root "${distimgui_SOURCE_DIR}")
    if(NOT _distimgui_root)
        message(FATAL_ERROR "distimgui Lua hard example: cannot locate the fetched distimgui source directory")
    endif()
    set(DISTIMGUI_IN_TREE TRUE)
    set(DISTIMGUI_INCLUDE_DIR "${_distimgui_root}/include")
    set(DistImgui_INCLUDE_DIR "${DISTIMGUI_INCLUDE_DIR}")
    set(DISTIMGUILUA_IMGUI_INCLUDE_DIR "${DISTIMGUI_IMGUI_DIR}" CACHE PATH "" FORCE)
    set(DISTIMGUICT_IMGUI_INCLUDE_DIR "${DISTIMGUI_IMGUI_DIR}" CACHE PATH "" FORCE)
    set(DistImgui_PACKING "SEPARATED_SHARED")
    set(DistImgui_IPLUGIN_SUPPORT ON)
    set(DistImgui_BACKEND_PLUGIN ON)
    set(DistImgui_FONT_PLUGIN OFF)
    set(DistImgui_INCLUDE_IMPLOT ON)
    set(DistImgui_INCLUDE_IMPLOT3D ON)
    set(DistImgui_CXX_STANDARD 20)
    set(DistImgui_CXX_COMPILER_ID "${CMAKE_CXX_COMPILER_ID}")
    set(DistImgui_CXX_COMPILER_VERSION "${CMAKE_CXX_COMPILER_VERSION}")
    set(DistImgui_BACKENDS "OPENGL3_GLFW;DX11_WIN32")
    set(DistImgui_PREFIX "${CMAKE_INSTALL_PREFIX}")
else()
    set(_distimgui_root "${DistImgui_PREFIX}")
    set(DISTIMGUI_IN_TREE TRUE)
    set(DISTIMGUI_INCLUDE_DIR "${DistImgui_INCLUDE_DIR}")
    set(DISTIMGUI_IMGUI_DIR "${DISTIMGUI_INCLUDE_DIR}/third_party/imgui")
    set(DISTIMGUILUA_IMGUI_INCLUDE_DIR "${DISTIMGUI_IMGUI_DIR}" CACHE PATH "" FORCE)
    set(DISTIMGUICT_IMGUI_INCLUDE_DIR "${DISTIMGUI_IMGUI_DIR}" CACHE PATH "" FORCE)
endif()

# This example lives inside the DistImGuiLua repository: use the enclosing source tree directly.
set(_distimguilua_root "${CMAKE_CURRENT_SOURCE_DIR}/../..")
get_filename_component(_distimguilua_root "${_distimguilua_root}" ABSOLUTE)
add_subdirectory("${_distimguilua_root}" "${CMAKE_BINARY_DIR}/distimguilua")
set(distimguilua_SOURCE_DIR "${_distimguilua_root}")

set(DISTIMGUICT_GIT_REPOSITORY "https://github.com/Murlokotom/DistImGuiColorTextEdit.git" CACHE STRING "DistImGuiColorTextEdit repository URL")
set(DISTIMGUICT_GIT_TAG "main" CACHE STRING "DistImGuiColorTextEdit git revision")
find_package(DistImGuiColorTextEdit CONFIG QUIET)
if(TARGET DistImGuiColorTextEdit::plugin_iplugin)
    set(_colortextedit_target DistImGuiColorTextEdit::plugin_iplugin)
    set(_colortextedit_include "${DistImGuiColorTextEdit_INCLUDE_DIR}")
elseif(TARGET distimgui_colortextedit_iplugin)
    set(_colortextedit_target distimgui_colortextedit_iplugin)
    set(_colortextedit_include "${DistImGuiColorTextEdit_SOURCE_DIR}/include")
else()
    FetchContent_Declare(DistImGuiColorTextEdit
        GIT_REPOSITORY "${DISTIMGUICT_GIT_REPOSITORY}"
        GIT_TAG "${DISTIMGUICT_GIT_TAG}")
    FetchContent_MakeAvailable(DistImGuiColorTextEdit)
    set(_colortextedit_target distimgui_colortextedit_iplugin)
    set(_colortextedit_include "${DistImGuiColorTextEdit_SOURCE_DIR}/include")
endif()

add_executable(distimgui_lua_example_hard main.cpp)
target_compile_definitions(distimgui_lua_example_hard PRIVATE DISTIMGUILUA_IPLUGIN=1 DISTIMGUICOLORTEXTEDIT_IPLUGIN=1)
target_include_directories(distimgui_lua_example_hard PRIVATE
    "${distimguilua_SOURCE_DIR}/include"
    "${_colortextedit_include}")
target_compile_options(distimgui_lua_example_hard PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(distimgui_lua_example_hard PRIVATE
    DistImgui::runtime
    DistImgui::imgui_fonts_stb
    DistImgui::imgui_fonts_freetype
    DistImgui::dist_imgui_loader
    DistImgui::dist_imgui_host_services
    DistImgui::dist_imgui_widget_tunnel
    DistImgui::dist_imgui_abi)
foreach(_backend IN LISTS DistImgui_BACKENDS)
    string(TOLOWER "${_backend}" _lower)
    if(TARGET DistImgui::imgui_display_${_lower})
        target_link_libraries(distimgui_lua_example_hard PRIVATE DistImgui::imgui_display_${_lower})
    elseif(TARGET DistImgui::backend_${_lower})
        target_link_libraries(distimgui_lua_example_hard PRIVATE DistImgui::backend_${_lower})
    endif()
endforeach()
add_dependencies(distimgui_lua_example_hard
    distimgui_lua_iplugin
    ${_colortextedit_target})

function(_example_copy_if_shared target dependency)
    if(NOT TARGET ${dependency})
        return()
    endif()
    get_target_property(_dep_type ${dependency} TYPE)
    if(_dep_type STREQUAL "SHARED_LIBRARY")
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:${dependency}>" "$<TARGET_FILE_DIR:${target}>"
            VERBATIM)
    endif()
endfunction()
foreach(_dep IN ITEMS
        DistImgui::runtime
        DistImgui::imgui_fonts_stb
        DistImgui::imgui_fonts_freetype
        DistImgui::implot
        DistImgui::implot3d
        distimgui_lua_iplugin
        ${_colortextedit_target})
    _example_copy_if_shared(distimgui_lua_example_hard ${_dep})
endforeach()
foreach(_backend IN LISTS DistImgui_BACKENDS)
    string(TOLOWER "${_backend}" _lower)
    if(TARGET DistImgui::backend_${_lower})
        _example_copy_if_shared(distimgui_lua_example_hard DistImgui::backend_${_lower})
    elseif(TARGET DistImgui::imgui_display_${_lower})
        _example_copy_if_shared(distimgui_lua_example_hard DistImgui::imgui_display_${_lower})
    endif()
endforeach()
add_custom_command(TARGET distimgui_lua_example_hard POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/hard.lua" "$<TARGET_FILE_DIR:distimgui_lua_example_hard>"
    VERBATIM)

if(UNIX)
    set_target_properties(distimgui_lua_example_hard PROPERTIES INSTALL_RPATH "$ORIGIN/../lib")
endif()
install(TARGETS distimgui_lua_example_hard RUNTIME DESTINATION bin)
install(FILES hard.lua DESTINATION bin)
if(_distimgui_root AND EXISTS "${_distimgui_root}/cmake/DistImguiRuntimeDeps.cmake")
    include("${_distimgui_root}/cmake/DistImguiRuntimeDeps.cmake")
    distimgui_install_runtime_dependencies(bin)
endif()
