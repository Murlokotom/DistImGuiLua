function(distimgui_lua_example_host target plugin_target is_iplugin)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    distimgui_copy_prefix_dlls(${target})
    target_link_libraries(${target} PRIVATE
        ${plugin_target}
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
            target_link_libraries(${target} PRIVATE DistImgui::imgui_display_${_lower})
        elseif(TARGET DistImgui::backend_${_lower})
            target_link_libraries(${target} PRIVATE DistImgui::backend_${_lower})
        endif()
    endforeach()
    add_dependencies(${target} ${plugin_target})
    if(is_iplugin)
        distimgui_copy_target_dll(${target} ${plugin_target})
    elseif(SHARED)
        distimgui_copy_target_dll(${target} ${plugin_target})
    endif()
endfunction()

if(STATIC)
    add_executable(lua_example_simple_static simple/main.cpp)
    distimgui_lua_example_host(lua_example_simple_static distimgui_lua_static FALSE)
endif()
if(SHARED)
    add_executable(lua_example_simple_shared simple/main.cpp)
    distimgui_lua_example_host(lua_example_simple_shared distimgui_lua_shared FALSE)
endif()
if(IPLUGIN)
    add_executable(lua_example_simple_iplugin simple/main.cpp)
    target_compile_definitions(lua_example_simple_iplugin PRIVATE DISTIMGUILUA_IPLUGIN=1)
    distimgui_lua_example_host(lua_example_simple_iplugin distimgui_lua_iplugin TRUE)
endif()

# examples/hard is a standalone project (it also needs DistImGuiColorTextEdit and a LuaJIT
# debugger host); configure it directly, like distributed_imgui/example/hard.
