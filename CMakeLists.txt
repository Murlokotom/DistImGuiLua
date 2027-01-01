cmake_minimum_required(VERSION 3.20)
project(DistImGuiLua VERSION 2.1.0.01 LANGUAGES C CXX)

# DistImGuiLua: sandboxed Lua scripts for distimgui.
#
# Three independent plugin/library modes, matching the other distimgui plugin repositories:
#   STATIC  - static archive linked into the executable;
#   SHARED  - DLL + import library linked to the host shared runtime;
#   IPLUGIN - isolated DLL over the C ABI, host services v6 and UI tunnel v5.

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 99)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

option(STATIC "Build the static library plugin" ON)
option(SHARED "Build the shared library plugin (DLL + import library)" ON)
option(IPLUGIN "Build the isolated plugin DLL (C ABI + UI tunnel)" ON)
option(DISTIMGUILUA_BUILD_TESTS "Build DistImGuiLua tests" ON)
option(DISTIMGUILUA_BUILD_EXAMPLES "Build DistImGuiLua examples" ON)

if(DISTIMGUI_IN_TREE OR TARGET DistImgui::runtime)
    set(DISTIMGUI_IN_TREE TRUE)
else()
    find_package(DistImgui CONFIG QUIET)
    if(NOT TARGET DistImgui::runtime)
        include(FetchContent)
        set(DISTIMGUI_GIT_REPOSITORY "https://github.com/Murlokotom/distimgui.git" CACHE STRING "distimgui repository URL")
        set(DISTIMGUI_GIT_TAG "main" CACHE STRING "distimgui git revision")
        FetchContent_Declare(DistImgui
            GIT_REPOSITORY "${DISTIMGUI_GIT_REPOSITORY}"
            GIT_TAG "${DISTIMGUI_GIT_TAG}")
        FetchContent_MakeAvailable(DistImgui)
        set(DISTIMGUI_IN_TREE TRUE)
        set(DISTIMGUI_INCLUDE_DIR "${distimgui_SOURCE_DIR}/include")
        set(DistImgui_INCLUDE_DIR "${DISTIMGUI_INCLUDE_DIR}")
        if(SEPARATED_SHARED)
            set(DistImgui_PACKING "SEPARATED_SHARED")
        elseif(SINGLE_SHARED)
            set(DistImgui_PACKING "SINGLE_SHARED")
        else()
            set(DistImgui_PACKING "SINGLE_STATIC")
        endif()
        set(DistImgui_IPLUGIN_SUPPORT ${IPLUGIN_SUPPORT})
        set(DistImgui_BACKEND_PLUGIN ${BACKEND_PLUGIN})
        set(DistImgui_FONT_PLUGIN ${FONT_PLUGIN})
        set(DistImgui_INCLUDE_IMPLOT ${INCLUDE_IMPLOT})
        set(DistImgui_INCLUDE_IMPLOT3D ${INCLUDE_IMPLOT3D})
        set(DistImgui_CXX_STANDARD ${DISTIMGUI_CXX_STANDARD})
        set(DistImgui_CXX_COMPILER_ID "${CMAKE_CXX_COMPILER_ID}")
        set(DistImgui_CXX_COMPILER_VERSION "${CMAKE_CXX_COMPILER_VERSION}")
        set(DistImgui_BACKENDS "${BACKEND}")
        set(DistImgui_PREFIX "${CMAKE_INSTALL_PREFIX}")
    else()
        set(DISTIMGUI_IN_TREE FALSE)
    endif()
endif()
if(NOT DistImgui_PACKING)
    message(FATAL_ERROR "DistImGuiLua: the installed DistImgui package is too old (no DistImgui_PACKING)")
endif()
if(NOT DISTIMGUI_INCLUDE_DIR)
    if(DistImgui_INCLUDE_DIR)
        set(DISTIMGUI_INCLUDE_DIR "${DistImgui_INCLUDE_DIR}")
    else()
        get_filename_component(DistImgui_PREFIX "${DistImgui_DIR}/../../.." ABSOLUTE)
        set(DISTIMGUI_INCLUDE_DIR "${DistImgui_PREFIX}/include")
    endif()
endif()
if(NOT EXISTS "${DISTIMGUI_INCLUDE_DIR}/dist/distimgui_module.h")
    message(FATAL_ERROR "DistImGuiLua: distimgui headers not found at ${DISTIMGUI_INCLUDE_DIR}")
endif()
if(NOT DEFINED DISTIMGUILUA_IMGUI_INCLUDE_DIR)
    if(DISTIMGUI_IMGUI_DIR)
        set(DISTIMGUILUA_IMGUI_INCLUDE_DIR "${DISTIMGUI_IMGUI_DIR}" CACHE PATH "Dear ImGui headers matching the host")
    else()
        set(DISTIMGUILUA_IMGUI_INCLUDE_DIR "${DISTIMGUI_INCLUDE_DIR}/third_party/imgui" CACHE PATH "Dear ImGui headers matching the host")
    endif()
endif()
if(NOT EXISTS "${DISTIMGUILUA_IMGUI_INCLUDE_DIR}/imgui.h")
    message(FATAL_ERROR "DistImGuiLua: Dear ImGui headers not found at ${DISTIMGUILUA_IMGUI_INCLUDE_DIR}")
endif()

if(NOT STATIC AND NOT SHARED AND NOT IPLUGIN)
    message(FATAL_ERROR "DistImGuiLua: enable at least one of STATIC, SHARED, IPLUGIN")
endif()
if(STATIC OR SHARED)
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL DistImgui_CXX_COMPILER_ID OR
       NOT CMAKE_CXX_COMPILER_VERSION STREQUAL DistImgui_CXX_COMPILER_VERSION)
        message(FATAL_ERROR
            "DistImGuiLua: STATIC/SHARED require the host compiler ${DistImgui_CXX_COMPILER_ID} "
            "${DistImgui_CXX_COMPILER_VERSION}, got ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
    endif()
endif()
if(SHARED AND DistImgui_PACKING STREQUAL "SINGLE_STATIC")
    message(FATAL_ERROR "DistImGuiLua: SHARED requires a host built with SINGLE_SHARED or SEPARATED_SHARED")
endif()
if(NOT DistImgui_IPLUGIN_SUPPORT)
    message(FATAL_ERROR "DistImGuiLua: host services v6 and the UI tunnel require DistImgui_IPLUGIN_SUPPORT=ON")
endif()

set(DISTIMGUILUA_DIRECT_CXX_STANDARD ${DistImgui_CXX_STANDARD})
if(DISTIMGUILUA_DIRECT_CXX_STANDARD LESS 17)
    set(DISTIMGUILUA_DIRECT_CXX_STANDARD 17)
endif()

include(cmake/VendorLua.cmake)
distimgui_lua_provide_luajit()

function(distimgui_copy_prefix_dlls target)
    if(WIN32 AND DistImgui_PREFIX)
        file(GLOB _distimgui_prefix_dlls "${DistImgui_PREFIX}/bin/*.dll")
        foreach(_dll IN LISTS _distimgui_prefix_dlls)
            add_custom_command(TARGET ${target} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_dll}" "$<TARGET_FILE_DIR:${target}>"
                VERBATIM)
        endforeach()
    endif()
endfunction()

function(distimgui_copy_target_dll target dependency)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:${dependency}>" "$<TARGET_FILE_DIR:${target}>"
        VERBATIM)
endfunction()

add_subdirectory(src)
if(DISTIMGUILUA_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
if(DISTIMGUILUA_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

include(CMakePackageConfigHelpers)
set(DISTIMGUILUA_INSTALL_TARGETS "")
if(STATIC)
    list(APPEND DISTIMGUILUA_INSTALL_TARGETS distimgui_lua_static)
endif()
if(SHARED)
    list(APPEND DISTIMGUILUA_INSTALL_TARGETS distimgui_lua_shared)
endif()
if(IPLUGIN)
    list(APPEND DISTIMGUILUA_INSTALL_TARGETS distimgui_lua_iplugin)
endif()
install(TARGETS ${DISTIMGUILUA_INSTALL_TARGETS}
    EXPORT DistImGuiLuaTargets
    ARCHIVE DESTINATION lib
    RUNTIME DESTINATION bin
    LIBRARY DESTINATION lib)
install(DIRECTORY include/ DESTINATION include PATTERN "engine.hpp" EXCLUDE)
if(STATIC OR SHARED)
    install(FILES include/distimgui_lua/engine.hpp DESTINATION include/distimgui_lua)
endif()
install(EXPORT DistImGuiLuaTargets
    NAMESPACE DistImGuiLua::
    DESTINATION lib/cmake/DistImGuiLua)
configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/DistImGuiLuaConfig.cmake.in"
    "${CMAKE_BINARY_DIR}/DistImGuiLuaConfig.cmake"
    INSTALL_DESTINATION lib/cmake/DistImGuiLua)
write_basic_package_version_file(
    "${CMAKE_BINARY_DIR}/DistImGuiLuaConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
    ARCH_INDEPENDENT)
install(FILES
    "${CMAKE_BINARY_DIR}/DistImGuiLuaConfig.cmake"
    "${CMAKE_BINARY_DIR}/DistImGuiLuaConfigVersion.cmake"
    DESTINATION lib/cmake/DistImGuiLua)
