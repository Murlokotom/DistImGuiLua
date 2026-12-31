set(DISTIMGUILUA_SOURCES
    plugin.cpp
    lua_engine.cpp
    lua_imgui.cpp)

function(distimgui_lua_configure_target target mode)
    target_include_directories(${target} PUBLIC
        "$<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>"
        "$<INSTALL_INTERFACE:include>")
    target_include_directories(${target} PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${DISTIMGUI_INCLUDE_DIR}"
        "${DISTIMGUILUA_IMGUI_INCLUDE_DIR}")
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    target_link_libraries(${target} PUBLIC DistImgui::imgui_config)
    target_link_libraries(${target} PRIVATE luajit::lib luajit::header)
    set_target_properties(${target} PROPERTIES
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
        POSITION_INDEPENDENT_CODE ON)
    if(mode STREQUAL "shared")
        set_target_properties(${target} PROPERTIES
            CXX_VISIBILITY_PRESET default
            VISIBILITY_INLINES_HIDDEN OFF)
    endif()
endfunction()

if(STATIC)
    add_library(distimgui_lua_static STATIC ${DISTIMGUILUA_SOURCES})
    distimgui_lua_configure_target(distimgui_lua_static static)
    target_compile_definitions(distimgui_lua_static PRIVATE DISTIMGUILUA_STATIC=1 DISTIMGUILUA_DIRECT=1)
    target_compile_definitions(distimgui_lua_static INTERFACE DISTIMGUILUA_STATIC=1)
    target_link_libraries(distimgui_lua_static PUBLIC
        DistImgui::runtime
        DistImgui::dist_imgui_host_services
        DistImgui::dist_imgui_loader
        DistImgui::dist_imgui_widget_tunnel
        DistImgui::dist_imgui_abi)
    set_target_properties(distimgui_lua_static PROPERTIES
        CXX_STANDARD ${DISTIMGUILUA_DIRECT_CXX_STANDARD}
        CXX_STANDARD_REQUIRED ON
        OUTPUT_NAME distimgui_lua_static
        EXPORT_NAME plugin_static)
endif()

if(SHARED)
    add_library(distimgui_lua_shared SHARED ${DISTIMGUILUA_SOURCES})
    distimgui_lua_configure_target(distimgui_lua_shared shared)
    target_compile_definitions(distimgui_lua_shared PRIVATE DISTIMGUILUA_SHARED=1 DISTIMGUILUA_DIRECT=1)
    target_compile_definitions(distimgui_lua_shared INTERFACE DISTIMGUILUA_SHARED=1)
    target_link_libraries(distimgui_lua_shared PUBLIC
        DistImgui::runtime
        DistImgui::dist_imgui_host_services
        DistImgui::dist_imgui_loader
        DistImgui::dist_imgui_widget_tunnel
        DistImgui::dist_imgui_abi)
    if(WIN32)
        target_link_options(distimgui_lua_shared PRIVATE -Wl,--export-all-symbols -Wl,--enable-runtime-pseudo-reloc)
    else()
        target_link_options(distimgui_lua_shared PRIVATE -Wl,-z,defs)
    endif()
    set_target_properties(distimgui_lua_shared PROPERTIES
        CXX_STANDARD ${DISTIMGUILUA_DIRECT_CXX_STANDARD}
        CXX_STANDARD_REQUIRED ON
        OUTPUT_NAME distimgui_lua_shared
        EXPORT_NAME plugin_shared)
endif()

if(IPLUGIN)
    add_library(distimgui_lua_iplugin SHARED ${DISTIMGUILUA_SOURCES})
    distimgui_lua_configure_target(distimgui_lua_iplugin iplugin)
    target_compile_definitions(distimgui_lua_iplugin PRIVATE DISTIMGUILUA_IPLUGIN=1)
    target_compile_definitions(distimgui_lua_iplugin INTERFACE DISTIMGUILUA_IPLUGIN=1)
    if(WIN32)
        target_link_options(distimgui_lua_iplugin PRIVATE
            -static -Wl,--no-undefined -Wl,--exclude-libs,ALL -Wl,--enable-runtime-pseudo-reloc)
    else()
        target_link_options(distimgui_lua_iplugin PRIVATE
            -static-libgcc -static-libstdc++ -Wl,-z,defs -Wl,--exclude-libs,ALL)
    endif()
    set_target_properties(distimgui_lua_iplugin PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON
        OUTPUT_NAME distimgui_lua_iplugin
        EXPORT_NAME plugin_iplugin)
endif()
