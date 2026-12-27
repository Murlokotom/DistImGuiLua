find_package(Python3 COMPONENTS Interpreter)

add_library(lua_test_plugin SHARED fixture/lua_test_plugin.cpp)
target_compile_options(lua_test_plugin PRIVATE -Wall -Wextra -Wpedantic)
target_include_directories(lua_test_plugin PRIVATE
    "${DISTIMGUI_INCLUDE_DIR}"
    "${DISTIMGUILUA_IMGUI_INCLUDE_DIR}")
if(WIN32)
    target_link_options(lua_test_plugin PRIVATE -Wl,--no-undefined -Wl,--enable-runtime-pseudo-reloc)
else()
    target_link_options(lua_test_plugin PRIVATE -Wl,-z,defs)
endif()
set_target_properties(lua_test_plugin PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    PREFIX "lib"
    OUTPUT_NAME "lua_test_plugin")

function(distimgui_lua_test_target target plugin_target is_iplugin)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    distimgui_copy_prefix_dlls(${target})
    target_link_libraries(${target} PRIVATE
        ${plugin_target}
        DistImgui::runtime
        DistImgui::imgui_renderer_null
        DistImgui::imgui_fonts_stb
        DistImgui::imgui_fonts_freetype
        DistImgui::dist_imgui_loader
        DistImgui::dist_imgui_host_services
        DistImgui::dist_imgui_widget_tunnel
        DistImgui::dist_imgui_abi)
    add_dependencies(${target} ${plugin_target} lua_test_plugin)
    if(is_iplugin)
        distimgui_copy_target_dll(${target} ${plugin_target})
    elseif(SHARED)
        distimgui_copy_target_dll(${target} ${plugin_target})
    endif()
    distimgui_copy_target_dll(${target} lua_test_plugin)
endfunction()

if(STATIC)
    add_executable(lua_smoke_static smoke/main.cpp)
    distimgui_lua_test_target(lua_smoke_static distimgui_lua_static FALSE)
    add_test(NAME lua_smoke_static COMMAND lua_smoke_static $<TARGET_FILE:lua_test_plugin>)
endif()
if(SHARED)
    add_executable(lua_smoke_shared smoke/main.cpp)
    distimgui_lua_test_target(lua_smoke_shared distimgui_lua_shared FALSE)
    add_test(NAME lua_smoke_shared COMMAND lua_smoke_shared $<TARGET_FILE:lua_test_plugin>)
endif()
if(IPLUGIN)
    add_executable(lua_smoke_iplugin smoke/main.cpp)
    target_compile_definitions(lua_smoke_iplugin PRIVATE LUA_TEST_IPLUGIN=1)
    distimgui_lua_test_target(lua_smoke_iplugin distimgui_lua_iplugin TRUE)
    add_test(NAME lua_smoke_iplugin
        COMMAND lua_smoke_iplugin $<TARGET_FILE:distimgui_lua_iplugin> $<TARGET_FILE:lua_test_plugin>)
endif()
