// DistImGuiLua smoke/sandbox test, built once per plugin mode.

#include "distimgui_lua/lua.hpp"

#include "imgui.h"

#include "dist/distimgui_renderer_null.h"
#include "host/distimgui_host.h"
#include "host/distimgui_host_services.h"
#include "host/distimgui_plugin.h"
#include "loader/distimgui_loader.h"
#include "renderer/distimgui_renderer_caps.h"
#include "tunnel/distimgui_tunnel.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#if defined(LUA_TEST_IPLUGIN)
#include "sdk/distimgui_client.hpp"
#else
#include "distimgui_lua/engine.hpp"
#endif

namespace
{
int g_failures = 0;
std::string g_log;

#define CHECK(condition, what)                                                   \
    do                                                                           \
    {                                                                            \
        if (!(condition))                                                        \
        {                                                                        \
            std::fprintf(stderr, "FAIL %s (%s:%d)\n", what, __FILE__, __LINE__); \
            g_failures++;                                                        \
        }                                                                        \
    } while (0)

void LogCallback(void*, int level, const char* text)
{
    if (level >= 1 && text != nullptr)
    {
        g_log += text;
        g_log += "\n";
    }
}

void RunScriptFrame(const char* id)
{
    distimgui_null_new_frame();
    ImGui::NewFrame();
    ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(800.0f, 600.0f), ImGuiCond_Always);
    ImGui::Begin("host");
    CHECK(DistImGuiLua::ExecScript(id), "script executes inside a frame");
    if (!DistImGuiLua::LastError().empty())
    {
        std::fprintf(stderr, "script error: %s\n", DistImGuiLua::LastError().c_str());
    }
    ImGui::End();
    ImGui::Render();
    distimgui_null_render_draw_data(ImGui::GetDrawData());
    distimgui_host_services_poll();
}

void WriteFile(const std::filesystem::path& path, const std::string& text)
{
    std::ofstream file(path, std::ios::binary);
    file << text;
}
}  // namespace

int main(int argc, char** argv)
{
#if defined(LUA_TEST_IPLUGIN)
    if (argc < 3)
    {
        std::fprintf(stderr, "usage: lua_smoke_iplugin <plugin> <fixture-plugin>\n");
        return 2;
    }
    const char* plugin_path = argv[1];
    const char* fixture_path = argv[2];
#else
    if (argc < 2)
    {
        std::fprintf(stderr, "usage: lua_smoke_<mode> <fixture-plugin>\n");
        return 2;
    }
    const char* fixture_path = argv[1];
#endif

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(800.0f, 600.0f);
    io.DeltaTime = 1.0f / 60.0f;
    io.Fonts->AddFontDefault();
    io.AddMousePosEvent(-3.402823466e+38F, -3.402823466e+38F);
    distimgui_null_init();
    distimgui_render_caps caps = {};
    CHECK(distimgui_renderer_caps(&caps) == 0, "null renderer caps");
    distimgui_host_services_set_render_caps(&caps);

#if defined(LUA_TEST_IPLUGIN)
    distimgui_plugin_handle* plugin = distimgui_loader_plugin_open(plugin_path);
    CHECK(plugin != nullptr, distimgui_loader_error());
    if (plugin == nullptr)
    {
        return 1;
    }
    const char* reason = nullptr;
    CHECK(distimgui_loader_plugin_init(plugin, distimgui_host_services_instance(), &reason) == DISTIMGUI_PLUGIN_OK,
          reason != nullptr ? reason : "plugin init");
#endif
    CHECK(DistImGuiLua::Available(), "DistImGuiLua is available");
    CHECK(DistImGuiLua::Initialize(), "DistImGuiLua initialize");
#if !defined(LUA_TEST_IPLUGIN)
    CHECK(distimgui_lua::LastError().empty(), "public engine.hpp direct facade links and runs");
    {
        char buffer[256] = {};
        distimgui_arg arg = {};
        arg.kind = DISTIMGUI_ARG_BUF;
        arg.value = buffer;
        arg.capacity = sizeof(buffer);
        int result = 0;
        CHECK(distimgui_tunnel_dispatch("lua", "LastError", &arg, 1u, &result) == DISTIMGUI_CALL_OK,
              "direct Initialize registers the lua tunnel table");
    }
#endif
    DistImGuiLua::SetLogCallback(&LogCallback, nullptr);

    // Temporary trusted tree.
    std::error_code ec;
    const std::filesystem::path temp = std::filesystem::temp_directory_path(ec) / "distimgui_lua_smoke";
    std::filesystem::remove_all(temp, ec);
    const std::filesystem::path trusted = temp / "scripts";
    const std::filesystem::path outside = temp / "outside";
    std::filesystem::create_directories(trusted, ec);
    std::filesystem::create_directories(outside, ec);
    WriteFile(trusted / "ok.lua", "result = 123\n");
    WriteFile(outside / "outside.lua", "result = 999\n");
    WriteFile(trusted / "mymod.lua", "return { value = 42 }\n");
    DistImGuiLua::ClearTrustedPaths();
    DistImGuiLua::SetRootPath(trusted.string().c_str());
    CHECK(DistImGuiLua::AddTrustedPath(trusted.string().c_str()), "trusted path added");

    // 1. String load and print.
    g_log.clear();
    CHECK(DistImGuiLua::LoadString("print", "print('hello', 42)"), "LoadString print");
    CHECK(DistImGuiLua::ExecScript("print"), "ExecScript print");
    CHECK(g_log.find("hello") != std::string::npos && g_log.find("42") != std::string::npos, "print reaches host log");

    // 2. Basic ImGui API and tables.
    const char* ui_script = "imgui.Begin('Lua window')\n"
                            "if imgui.Button('Click') then end\n"
                            "imgui.Text('hello %d', 7)\n"
                            "local changed, value = imgui.SliderFloat('slider', 0.5, 0.0, 1.0)\n"
                            "local cchanged, index = imgui.Combo('combo', 0, {'a', 'b'})\n"
                            "local ichanged, text = imgui.InputText('text', 'abc')\n"
                            "local cbchanged, checked = imgui.Checkbox('check', true)\n"
                            "if imgui.BeginTable('table', 2, imgui.TableFlags_Borders | imgui.TableFlags_RowBg) then\n"
                            "  imgui.TableSetupColumn('A')\n"
                            "  imgui.TableSetupColumn('B')\n"
                            "  imgui.TableHeadersRow()\n"
                            "  imgui.TableNextRow()\n"
                            "  imgui.TableNextColumn()\n"
                            "  imgui.Text('x')\n"
                            "  imgui.TableNextColumn()\n"
                            "  imgui.Text('y')\n"
                            "  imgui.EndTable()\n"
                            "end\n"
                            "imgui.End()\n";
    CHECK(DistImGuiLua::LoadString("ui", ui_script), "LoadString ui");
    RunScriptFrame("ui");
    CHECK(DistImGuiLua::LastError().empty(), "ui script has no errors");

    // 3. Sandbox library restrictions.
    const char* restrictions = "assert(io == nil and os.execute == nil and os.remove == nil and os.rename == nil)\n"
                               "assert(debug == nil and package == nil and ffi == nil and jit == nil)\n"
                               "assert(load == nil and loadstring == nil and setmetatable == nil and getmetatable == nil)\n"
                               "assert(rawget == nil and rawset == nil and rawequal == nil and collectgarbage == nil)\n"
                               "assert(string.dump == nil and math.random == nil and math.randomseed == nil)\n"
                               "assert(type(os.time()) == 'number')\n"
                               "local f, e = loadfile('ok.lua')\n"
                               "assert(f == nil and type(e) == 'string')\n"
                               "local ok = pcall(require, 'mymod')\n"
                               "assert(not ok)\n";
    CHECK(DistImGuiLua::LoadString("restrict", restrictions), "LoadString restrictions");
    CHECK(DistImGuiLua::ExecScript("restrict"), "restrictions execute");
    CHECK(DistImGuiLua::LastError().empty(), "restrictions script has no errors");

    // 4. Trusted path policy.
    CHECK(DistImGuiLua::LoadFile("okfile", "ok.lua"), "LoadFile trusted relative path");
    CHECK(DistImGuiLua::ExecScript("okfile"), "LoadFile script executes");
    CHECK(!DistImGuiLua::LoadFile("bad1", "../outside/outside.lua"), "parent path rejected");
    CHECK(!DistImGuiLua::LoadFile("bad2", (outside / "outside.lua").string().c_str()), "outside absolute path rejected");
    CHECK(!DistImGuiLua::LoadString("bytecode", "\x1bLua fake bytecode"), "bytecode rejected");

    // 5. Per-script file access.
    const char* file_script = "local f = assert(loadfile('ok.lua'))\n"
                              "f()\n"
                              "assert(result == 123)\n";
    CHECK(DistImGuiLua::LoadString("file", file_script), "LoadString file script");
    CHECK(!DistImGuiLua::ExecScript("file"), "file access disabled by default");
    CHECK(DistImGuiLua::ScriptSetAllowFileAccess("file", true), "enable file access for script");
    CHECK(DistImGuiLua::CompileScript("file"), "CompileScript after config");
    CHECK(DistImGuiLua::ExecScript("file"), "file access enabled");

    // 6. Lua module loading.
    const char* module_script = "local m = require('mymod')\n"
                                "assert(m.value == 42)\n";
    CHECK(DistImGuiLua::LoadString("module", module_script), "LoadString module script");
    CHECK(!DistImGuiLua::ExecScript("module"), "Lua modules disabled by default");
    CHECK(DistImGuiLua::ScriptSetAllowLuaModules("module", true), "enable Lua modules for script");
    CHECK(DistImGuiLua::CompileScript("module"), "CompileScript module");
    CHECK(DistImGuiLua::ExecScript("module"), "Lua modules enabled");

    // 7. Time limit.
    DistImGuiLua::SetExecTimeLimitMs(100);
    CHECK(DistImGuiLua::LoadString("spin", "local i = 0; while true do i = i + 1 end"), "LoadString spin");
    const auto start = std::chrono::steady_clock::now();
    CHECK(!DistImGuiLua::ExecScript("spin"), "infinite loop is stopped");
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    CHECK(elapsed < 3000, "infinite loop stops near the time limit");
    CHECK(DistImGuiLua::LastError().find("time limit") != std::string::npos, "time limit error is reported");
    DistImGuiLua::SetExecTimeLimitMs(100);

    // 7b. Memory limit (global allocator for the shared state).
    CHECK(DistImGuiLua::LoadString("mem", "local t = {}; for i = 1, 100000 do t[i] = string.rep('x', 4096) end"), "LoadString memory");
    DistImGuiLua::SetMemoryLimit(1024u * 1024u);
    CHECK(!DistImGuiLua::ExecScript("mem"), "memory limit stops allocation");
    DistImGuiLua::SetMemoryLimit(16u * 1024u * 1024u);
    CHECK(DistImGuiLua::LoadString("after_mem", "assert(true)"), "state survives memory limit");
    CHECK(DistImGuiLua::ExecScript("after_mem"), "state executes after memory limit reset");

    // 7c. Optional LuaJIT compiler mode (off by default because traces bypass count hooks).
    DistImGuiLua::SetJitEnabled(true);
    CHECK(DistImGuiLua::LoadString("jit", "local s = 0; for i = 1, 1000 do s = s + i end; assert(s == 500500)"), "LoadString jit");
    CHECK(DistImGuiLua::ExecScript("jit"), "script executes with JIT enabled");
    DistImGuiLua::SetJitEnabled(false);

    // 8. Native module loading through the C++ API (disabled by default).
    const char* native_script = "local found = false\n"
                                "for _, m in pairs(distimgui.modules) do\n"
                                "  if m.module_id == 'luatest' then\n"
                                "    found = true\n"
                                "    assert(m.Add(20, 22) == 42)\n"
                                "  end\n"
                                "end\n"
                                "assert(found)\n";
    CHECK(DistImGuiLua::LoadString("native", native_script), "LoadString native script");
    CHECK(DistImGuiLua::LoadNativeModule("native", fixture_path) == 0, "native modules disabled by default");
    CHECK(DistImGuiLua::ScriptSetAllowNativeModules("native", true), "enable native modules for script");
    const int native_handle = DistImGuiLua::LoadNativeModule("native", fixture_path);
    CHECK(native_handle > 0, "native module loaded");
    const bool native_ok = DistImGuiLua::ExecScript("native");
    if (!native_ok)
        std::fprintf(stderr, "native script error: %s\n", DistImGuiLua::LastError().c_str());
    CHECK(native_ok, "native module function called from Lua");
    CHECK(DistImGuiLua::LastError().empty(), "native module script has no errors");
    CHECK(DistImGuiLua::UnloadNativeModule("native", native_handle), "native module unloaded");

    // 9. Multiple scripts and unload.
    CHECK(DistImGuiLua::LoadString("second", "second_ran = true"), "second script loads");
    CHECK(DistImGuiLua::ExecScript("second"), "second script executes");
    CHECK(DistImGuiLua::UnloadScript("second"), "second script unloads");
    CHECK(!DistImGuiLua::ExecScript("second"), "unloaded script cannot execute");

    // 10. Debug instrumentation and snapshots.
    const char* debug_source = "local a = 10\n"
                               "local b = 'hi'\n"
                               "debug_saved = 7\n"
                               "local c = nil\n";
    CHECK(DistImGuiLua::LoadStringDebug("debug", debug_source, true, 4, "a,b,c"), "LoadStringDebug");
    CHECK(DistImGuiLua::ExecScript("debug"), "debug script executes");
    DistImGuiLua::ScriptDebugSnapshot snapshot;
    CHECK(DistImGuiLua::ScriptGetDebugSnapshot("debug", &snapshot), "debug snapshot available");
    CHECK(snapshot.valid && snapshot.line == 4 && snapshot.values.size() == 3u, "debug snapshot metadata");
    if (snapshot.values.size() == 3u)
    {
        CHECK(snapshot.values[0].first == "a" && snapshot.values[0].second == "10", "debug captures a");
        CHECK(snapshot.values[1].first == "b" && snapshot.values[1].second == "hi", "debug captures b");
        CHECK(snapshot.values[2].first == "c" && snapshot.values[2].second == "nil", "debug captures c");
    }
    CHECK(DistImGuiLua::ScriptSetDebug("debug", true, 3, "debug_saved"), "ScriptSetDebug preserves environment");
    CHECK(DistImGuiLua::ExecScript("debug"), "debug script executes after recompile");
    CHECK(DistImGuiLua::ScriptGetDebugSnapshot("debug", &snapshot), "debug snapshot after recompile");
    CHECK(snapshot.valid && snapshot.line == 3 && snapshot.values.size() == 1u, "debug snapshot after recompile metadata");
    if (!snapshot.values.empty())
    {
        CHECK(snapshot.values[0].first == "debug_saved" && snapshot.values[0].second == "7", "debug captures recompiled variable");
    }
    CHECK(DistImGuiLua::ExecScript("debug"), "environment state survives debug recompile");
    CHECK(DistImGuiLua::ScriptGetDebugSnapshot("debug", &snapshot) && snapshot.frame >= 3, "debug frame counter advances");
    CHECK(!DistImGuiLua::ScriptSetDebug("debug", true, 4, "1bad-name"), "invalid debug variable rejected");
    CHECK(!DistImGuiLua::ScriptSetDebug("debug", true, 4, "end"), "Lua keyword debug variable rejected");
    CHECK(!DistImGuiLua::ScriptSetDebug("debug", true, 4, "a,b,c,d"), "more than three debug variables rejected");
    CHECK(!DistImGuiLua::ScriptSetDebug("debug", true, 99, "a"), "debug line outside script rejected");
    CHECK(DistImGuiLua::ExecScript("debug"), "failed debug config leaves old chunk running");
    CHECK(DistImGuiLua::ScriptSetDebug("debug", true, 3, "debug_saved,missing_global,missing_local"), "missing watched variables compile");
    CHECK(DistImGuiLua::ExecScript("debug"), "script with missing watched variables executes");
    CHECK(DistImGuiLua::ScriptGetDebugSnapshot("debug", &snapshot), "snapshot with missing variables available");
    CHECK(snapshot.valid && snapshot.values.size() == 3u, "missing variables reported in snapshot");
    if (snapshot.values.size() == 3u)
    {
        CHECK(snapshot.values[0].second == "7", "existing variable captured with missing variables");
        CHECK(snapshot.values[1].second == "nil", "missing global watched variable is nil");
        CHECK(snapshot.values[2].second == "nil", "missing local watched variable is nil");
    }

    WriteFile(trusted / "debugfile.lua", "local value = 1\nendline = value\n");
    CHECK(DistImGuiLua::LoadFileDebug("debugfile", "debugfile.lua", true, 1, "value"), "LoadFileDebug");
    CHECK(DistImGuiLua::ExecScript("debugfile"), "debug file executes");
    CHECK(DistImGuiLua::ScriptGetDebugSnapshot("debugfile", &snapshot) && snapshot.valid && snapshot.values.size() == 1u &&
              snapshot.values[0].second == "1",
          "debug file snapshot");
    WriteFile(trusted / "debugfile.lua", "local value = 2\nendline = value\n");
    CHECK(DistImGuiLua::ScriptReloadFileDebug("debugfile", "debugfile.lua", true, 2, "endline"), "ScriptReloadFileDebug");
    CHECK(DistImGuiLua::ExecScript("debugfile"), "reloaded debug file executes");
    CHECK(DistImGuiLua::ScriptGetDebugSnapshot("debugfile", &snapshot) && snapshot.valid && snapshot.values.size() == 1u &&
              snapshot.values[0].second == "2",
          "reloaded file snapshot");
    CHECK(DistImGuiLua::ScriptSetDebug("debug", false, 0, ""), "disable debug");
    CHECK(DistImGuiLua::ExecScript("debug"), "script runs with debug disabled");
    CHECK(DistImGuiLua::ScriptGetDebugSnapshot("debug", &snapshot) && !snapshot.valid, "snapshot cleared when debug disabled");

    const char* table_source = "local arr = {10, 20, 30}\n"
                               "local map = {name = 'demo', count = 2, items = arr, flag = true}\n"
                               "map['hello world'] = 5\n"
                               "map.self = map\n"
                               "local big = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10}\n"
                               "local deep = {inner = {deep = {x = 1}}}\n"
                               "local f = function() end\n"
                               "local captured = true\n";
    CHECK(DistImGuiLua::LoadStringDebug("debug_tables", table_source, true, 8, "arr,map,big"), "LoadStringDebug tables");
    CHECK(DistImGuiLua::ExecScript("debug_tables"), "table debug script executes");
    CHECK(DistImGuiLua::ScriptGetDebugSnapshot("debug_tables", &snapshot) && snapshot.valid && snapshot.values.size() == 3u,
          "table debug snapshot available");
    if (snapshot.values.size() == 3u)
    {
        CHECK(snapshot.values[0].second == "{10, 20, 30}", "array formatted as Lua sequence");
        CHECK(snapshot.values[1].second == "{count=2, flag=true, [\"hello world\"]=5, items={10, 20, 30}, name=\"demo\", self=<cycle>}",
              "map formatted with sorted keys and cycle marker");
        CHECK(snapshot.values[2].second == "{1, 2, 3, 4, 5, 6, 7, 8, ...}", "large array truncated");
    }
    CHECK(DistImGuiLua::LoadStringDebug("debug_tables2", table_source, true, 8, "deep,f,missing"), "LoadStringDebug nested");
    CHECK(DistImGuiLua::ExecScript("debug_tables2"), "nested debug script executes");
    CHECK(DistImGuiLua::ScriptGetDebugSnapshot("debug_tables2", &snapshot) && snapshot.valid && snapshot.values.size() == 3u,
          "nested debug snapshot available");
    if (snapshot.values.size() == 3u)
    {
        CHECK(snapshot.values[0].second == "{inner={deep={...}}}", "deep nesting truncated with ellipsis");
        CHECK(snapshot.values[1].second == "function", "function value reported by type");
        CHECK(snapshot.values[2].second == "nil", "missing value reported as nil");
    }

    const char* expr_source = "local state = { counter = 7, history = {'a', 'b'}, ['odd key'] = {value = 42}, ['a,b'] = 99 }\n"
                              "local captured = true\n";
    CHECK(DistImGuiLua::LoadStringDebug("debug_expr", expr_source, true, 2, "state.counter, state.history[1], state[\"odd key\"].value"),
          "LoadStringDebug expressions");
    CHECK(DistImGuiLua::ExecScript("debug_expr"), "expression debug script executes");
    CHECK(DistImGuiLua::ScriptGetDebugSnapshot("debug_expr", &snapshot) && snapshot.valid && snapshot.values.size() == 3u,
          "expression debug snapshot available");
    if (snapshot.values.size() == 3u)
    {
        CHECK(snapshot.values[0].first == "state.counter" && snapshot.values[0].second == "7", "dotted field expression");
        CHECK(snapshot.values[1].first == "state.history[1]" && snapshot.values[1].second == "a", "array index expression");
        CHECK(snapshot.values[2].first == "state[\"odd key\"].value" && snapshot.values[2].second == "42", "quoted key field expression");
    }
    CHECK(DistImGuiLua::LoadStringDebug("debug_expr2", expr_source, true, 2, "state.missing,state.missing.deep,state.history[5]"),
          "LoadStringDebug missing expressions");
    CHECK(DistImGuiLua::ExecScript("debug_expr2"), "missing expression debug script executes");
    CHECK(DistImGuiLua::ScriptGetDebugSnapshot("debug_expr2", &snapshot) && snapshot.valid && snapshot.values.size() == 3u,
          "missing expression snapshot available");
    if (snapshot.values.size() == 3u)
    {
        CHECK(snapshot.values[0].second == "nil", "missing table field is nil");
        CHECK(snapshot.values[1].second == "<error>", "missing nested field reports error without failing script");
        CHECK(snapshot.values[2].second == "nil", "missing array index is nil");
    }
    CHECK(DistImGuiLua::LoadStringDebug("debug_expr3", expr_source, true, 2, "state['a,b']"), "LoadStringDebug comma key");
    CHECK(DistImGuiLua::ExecScript("debug_expr3"), "comma key debug script executes");
    CHECK(DistImGuiLua::ScriptGetDebugSnapshot("debug_expr3", &snapshot) && snapshot.valid && snapshot.values.size() == 1u &&
              snapshot.values[0].second == "99",
          "quoted key with comma parsed as one watched expression");
    CHECK(!DistImGuiLua::ScriptSetDebug("debug", true, 4, "state..counter"), "invalid expression rejected");
    CHECK(!DistImGuiLua::ScriptSetDebug("debug", true, 4, "state.counter()"), "call expression rejected");
    CHECK(!DistImGuiLua::ScriptSetDebug("debug", true, 4, "state[1"), "unterminated index rejected");

    CHECK(DistImGuiLua::ClearScripts(), "clear scripts");

#if defined(LUA_TEST_IPLUGIN)
    distimgui_loader_plugin_shutdown(plugin);
    distimgui_loader_plugin_close(plugin);
#endif
    DistImGuiLua::Shutdown();
    std::filesystem::remove_all(temp, ec);
    distimgui_host_services_reset();
    distimgui_null_shutdown();
    ImGui::DestroyContext();
    if (g_failures != 0)
    {
        std::fprintf(stderr, "lua smoke: %d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("lua smoke: ok\n");
    return 0;
}
