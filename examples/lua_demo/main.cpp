// Minimal interactive DistImGuiLua demo: runs a Lua script inside a Runner frame.
// Build in STATIC/SHARED/IPLUGIN modes; the IPLUGIN executable loads the plugin beside the
// executable or the path given as argv[1]. The Runner uses the platform-default backend.

#include "distimgui_lua/lua.hpp"

#include "imgui.h"

#include "sdk/distimgui_runner.hpp"

#include <cstdio>
#include <filesystem>
#include <string>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#ifdef LoadString
#undef LoadString
#endif
#else
#include <unistd.h>
#endif

namespace
{
const char* const kPluginFileName =
#if defined(_WIN32)
    "libdistimgui_lua_iplugin.dll";
#else
    "libdistimgui_lua_iplugin.so";
#endif

std::string ExecutableDir(const char* argv0)
{
#if defined(_WIN32)
    char buffer[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameA(nullptr, buffer, static_cast<DWORD>(sizeof(buffer)));
    if (length > 0 && length < sizeof(buffer))
    {
        return std::filesystem::path(std::string(buffer, length)).parent_path().string();
    }
#elif defined(__linux__)
    char buffer[4096] = {};
    const ssize_t length = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
    if (length > 0)
    {
        buffer[length] = '\0';
        return std::filesystem::path(std::string(buffer, static_cast<std::size_t>(length))).parent_path().string();
    }
#endif
    std::error_code ec;
    const std::filesystem::path path = std::filesystem::weakly_canonical(std::filesystem::absolute(argv0), ec);
    return ec ? std::filesystem::current_path().string() : path.parent_path().string();
}

std::string PluginPath(const char* argv0)
{
    const std::filesystem::path beside_exe = std::filesystem::path(ExecutableDir(argv0)) / kPluginFileName;
    std::error_code ec;
    if (std::filesystem::exists(beside_exe, ec))
    {
        return beside_exe.string();
    }
    return kPluginFileName;
}

const char* kScript = "imgui.Begin('Lua demo')\n"
                      "imgui.Text('Hello from %s', _VERSION)\n"
                      "local changed, value = imgui.SliderFloat('value', 0.5, 0.0, 1.0)\n"
                      "if changed then print('value', value) end\n"
                      "if imgui.Button('Quit') then end\n"
                      "imgui.End()\n";
}  // namespace

int main(int argc, char** argv)
{
#if defined(DISTIMGUILUA_IPLUGIN)
    const std::string plugin_path = argc > 1 ? argv[1] : PluginPath(argc > 0 ? argv[0] : nullptr);
#else
    (void)argc;
    (void)argv;
#endif
    distimgui::RunnerParams params;
    params.window.title = "DistImGuiLua demo";
    params.window.width = 960;
    params.window.height = 640;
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
    if (!runner.LoadPlugin(plugin_path, &error))
    {
        std::fprintf(stderr, "lua demo: cannot load %s: %s\n", plugin_path.c_str(), error.c_str());
        runner.Shutdown();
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
