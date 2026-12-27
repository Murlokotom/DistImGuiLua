// Minimal interactive DistImGuiLua demo: runs a Lua script inside a Runner frame.
// Build in STATIC/SHARED/IPLUGIN modes; the IPLUGIN executable takes the plugin DLL path as argv[1].

#include "distimgui_lua/lua.hpp"

#include "imgui.h"

#include "sdk/distimgui_runner.hpp"

#if defined(DISTIMGUILUA_IPLUGIN)
#include "loader/distimgui_loader.h"
#endif

#include <cstdio>
#include <string>

#if defined(DISTIMGUILUA_IPLUGIN)
#include "host/distimgui_host_services.h"
#endif

namespace
{
const char* kScript = "imgui.Begin('Lua demo')\n"
                      "imgui.Text('Hello from %s', _VERSION)\n"
                      "local changed, value = imgui.SliderFloat('value', 0.5, 0.0, 1.0)\n"
                      "if changed then print('value', value) end\n"
                      "if imgui.Button('Quit') then end\n"
                      "imgui.End()\n";
}

int main(int argc, char** argv)
{
#if defined(DISTIMGUILUA_IPLUGIN)
    if (argc < 2)
    {
        std::fprintf(stderr, "usage: lua_demo_iplugin <libdistimgui_lua_iplugin> \n");
        return 2;
    }
#endif
    distimgui::RunnerParams params;
    params.window.title = "DistImGuiLua demo";
    params.window.width = 960;
    params.window.height = 640;
    params.backend = "OPENGL3_GLFW";
    params.show_gui = []()
    {
        ImGui::Begin("Lua host");
        ImGui::TextUnformatted("The UI below is drawn by a Lua script.");
        ImGui::End();
    };
    distimgui::Runner runner(params);
    if (!runner.Initialize())
    {
        std::fprintf(stderr, "lua demo: %s\n", runner.Error().c_str());
        return 3;
    }
#if defined(DISTIMGUILUA_IPLUGIN)
    std::string error;
    if (!runner.LoadPlugin(argv[1], &error))
    {
        std::fprintf(stderr, "lua demo: %s\n", error.c_str());
        return 3;
    }
#endif
    if (!DistImGuiLua::Initialize() || !DistImGuiLua::LoadString("demo", kScript))
    {
        std::fprintf(stderr, "lua demo: %s\n", DistImGuiLua::LastError().c_str());
        return 3;
    }
    while (runner.BeginFrame())
    {
        runner.Params().show_gui();
        DistImGuiLua::ExecScript("demo");
        runner.EndFrame();
    }
#if defined(DISTIMGUILUA_IPLUGIN)
    runner.UnloadAllPlugins();
#endif
    DistImGuiLua::Shutdown();
    runner.Shutdown();
    return 0;
}
