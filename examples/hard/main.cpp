// hard: interactive application for editing and debugging a Lua script through isolated
// distimgui plugins. DistImGuiLua (IPLUGIN) executes/debugs hard.lua every frame, while
// DistImGuiColorTextEdit (IPLUGIN) edits the script in the debugger window. The host only
// configures distimgui::Runner, loads the two plugins, calls DistImGuiLua's public API and draws
// the debugger UI; the counter window itself is drawn by hard.lua.
//
// Run with --smoke for a hidden automated pass that also exercises debug capture and reload.

#include "distimgui_colortextedit/colortextedit.hpp"
#include "distimgui_lua/lua.hpp"

#include "imgui.h"
#include "imgui_internal.h"

#include "dist/distimgui_config.h"
#include "sdk/distimgui_runner.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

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
const char* const kDllExtension =
#if defined(_WIN32)
    ".dll";
#else
    ".so";
#endif

constexpr int kWatchedVariableCount = 3;
constexpr std::size_t kWatchedVariableSize = 64;
const char* const kDefaultWatched[kWatchedVariableCount] = {"state.counter", "state.history", "state"};
const char* const kDebugLineMarker = "-- @debug-line";

struct DebugState
{
    bool window_open = true;
    int editor = 0;
    std::string path;
    std::array<std::array<char, kWatchedVariableSize>, kWatchedVariableCount> watched = {};
    int line = 1;
    bool enabled = true;
    bool applied_enabled = false;
    int applied_line = 0;
    std::string applied_watched;
    std::string status;
    std::string marker_key;
    DistImGuiLua::ScriptDebugSnapshot snapshot;
};

struct App
{
    bool smoke = false;
    bool show_demo = false;
    int frames = 0;
    int screenshot_index = 0;
    bool lua_plugin_loaded = false;
    bool ct_plugin_loaded = false;
    bool script_loaded = false;
    std::string lua_error;
    std::string plugin_error;
    std::string screenshot_status;
    bool smoke_snapshot_ok = false;
    bool smoke_editor_text_ok = false;
    bool smoke_reload_ok = false;
    bool smoke_disable_ok = false;
    bool smoke_reenable_ok = false;
    bool smoke_reenable_snapshot_ok = false;
    bool smoke_error_recovery_ok = false;
    bool smoke_missing_var_ok = false;
    std::string smoke_saved_watch1;
    distimgui::Runner runner;
    std::filesystem::path exe_dir;
    DebugState debug;
};

std::filesystem::path ExecutableDir(const char* argv0)
{
#if defined(_WIN32)
    char buffer[MAX_PATH] = {};
    const DWORD length = GetModuleFileNameA(nullptr, buffer, static_cast<DWORD>(sizeof(buffer)));
    if (length > 0 && length < sizeof(buffer))
    {
        return std::filesystem::path(std::string(buffer, length)).parent_path();
    }
#elif defined(__linux__)
    char buffer[4096] = {};
    const ssize_t length = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
    if (length > 0)
    {
        buffer[length] = '\0';
        return std::filesystem::path(std::string(buffer, static_cast<std::size_t>(length))).parent_path();
    }
#endif
    std::error_code ec;
    const std::filesystem::path path = std::filesystem::weakly_canonical(std::filesystem::absolute(argv0), ec);
    if (!ec)
    {
        return path.parent_path();
    }
    return std::filesystem::current_path();
}

std::string PluginPath(const App& app, const char* dll_stem)
{
    const std::filesystem::path name = std::string(dll_stem) + kDllExtension;
    std::error_code ec;
    const std::filesystem::path beside_exe = app.exe_dir / name;
    if (std::filesystem::exists(beside_exe, ec))
    {
        return beside_exe.string();
    }
    // CMake installs shared libraries to lib/ on Unix (the executable lives in bin/).
    const std::filesystem::path in_lib = app.exe_dir.parent_path() / "lib" / name;
    if (std::filesystem::exists(in_lib, ec))
    {
        return in_lib.string();
    }
    return beside_exe.string();
}

bool ReadTextFile(const std::string& path, std::string& out)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        return false;
    }
    out.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    return true;
}

bool WriteTextFile(const std::string& path, const std::string& text)
{
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file)
    {
        return false;
    }
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    return static_cast<bool>(file);
}

int FindLineContaining(const std::string& text, const std::string& needle)
{
    int line = 1;
    std::size_t begin = 0;
    while (begin <= text.size())
    {
        std::size_t end = text.find('\n', begin);
        if (end == std::string::npos)
        {
            end = text.size();
        }
        if (text.substr(begin, end - begin).find(needle) != std::string::npos)
        {
            return line;
        }
        begin = end + 1u;
        line++;
    }
    return 0;
}

std::string JoinWatchedVariables(const DebugState& debug)
{
    std::string out;
    for (const auto& field : debug.watched)
    {
        std::string name(field.data());
        const std::size_t begin = name.find_first_not_of(" \t\r\n");
        if (begin == std::string::npos)
        {
            continue;
        }
        const std::size_t end = name.find_last_not_of(" \t\r\n");
        name = name.substr(begin, end - begin + 1u);
        if (!out.empty())
        {
            out.push_back(',');
        }
        out += name;
    }
    return out;
}

void LuaLog(void*, int level, const char* text)
{
    if (level >= 1 && text != nullptr)
    {
        std::fprintf(stderr, "[lua] %s\n", text);
    }
}

bool LoadPluginsAndScript(App& app)
{
    app.lua_error.clear();
    app.plugin_error.clear();

    const std::string lua_plugin = PluginPath(app, "libdistimgui_lua_iplugin");
    if (!app.runner.LoadPlugin(lua_plugin, &app.plugin_error))
    {
        app.plugin_error = "cannot load DistImGuiLua plugin '" + lua_plugin + "': " + app.plugin_error;
        return false;
    }
    app.lua_plugin_loaded = true;
    if (!DistImGuiLua::Initialize())
    {
        app.lua_error = "DistImGuiLua::Initialize failed";
        return false;
    }
    DistImGuiLua::SetLogCallback(&LuaLog, nullptr);
    DistImGuiLua::ClearTrustedPaths();
    DistImGuiLua::SetRootPath(app.exe_dir.string().c_str());
    if (!DistImGuiLua::AddTrustedPath(app.exe_dir.string().c_str()))
    {
        app.lua_error = "cannot add the hard directory as a trusted path";
        return false;
    }

    const std::string ct_plugin = PluginPath(app, "libdistimgui_colortextedit_iplugin");
    if (!app.runner.LoadPlugin(ct_plugin, &app.plugin_error))
    {
        app.plugin_error = "cannot load DistImGuiColorTextEdit plugin '" + ct_plugin + "': " + app.plugin_error;
        return false;
    }
    app.ct_plugin_loaded = true;
    if (!ImGuiColorTextEdit::Initialize())
    {
        app.plugin_error = "DistImGuiColorTextEdit::Initialize failed";
        return false;
    }

    app.debug.path = (app.exe_dir / "hard.lua").string();
    for (int i = 0; i < kWatchedVariableCount; ++i)
    {
        std::strncpy(app.debug.watched[static_cast<std::size_t>(i)].data(), kDefaultWatched[i], kWatchedVariableSize - 1u);
        app.debug.watched[static_cast<std::size_t>(i)][kWatchedVariableSize - 1u] = '\0';
    }

    std::string source;
    if (!ReadTextFile(app.debug.path, source))
    {
        app.lua_error = "cannot read " + app.debug.path;
        return false;
    }
    const int debug_line = FindLineContaining(source, kDebugLineMarker);
    if (debug_line > 0)
    {
        app.debug.line = debug_line;
    }

    bool loaded = false;
    const std::string watched = JoinWatchedVariables(app.debug);
    if (debug_line > 0 && DistImGuiLua::LoadFileDebug("hard", "hard.lua", true, debug_line, watched.c_str()))
    {
        loaded = true;
        app.debug.enabled = true;
        app.debug.applied_enabled = true;
        app.debug.applied_line = debug_line;
        app.debug.applied_watched = watched;
        app.debug.status = "loaded with debug capture at the @debug-line marker";
    }
    else
    {
        const std::string debug_error = DistImGuiLua::LastError();
        if (!DistImGuiLua::LoadFile("hard", "hard.lua"))
        {
            app.lua_error = DistImGuiLua::LastError();
            return false;
        }
        loaded = true;
        app.debug.enabled = false;
        app.debug.applied_enabled = false;
        app.debug.applied_line = 0;
        app.debug.applied_watched.clear();
        app.debug.status = "loaded without debug capture";
        if (!debug_error.empty())
        {
            app.debug.status += " (debug load: " + debug_error + ")";
        }
    }
    if (!loaded)
    {
        app.lua_error = "cannot load hard.lua";
        return false;
    }
    app.script_loaded = true;
    return true;
}

bool SaveDebugScript(App& app, std::string* error)
{
    if (app.debug.editor == 0)
    {
        if (error != nullptr)
        {
            *error = "script editor is not available";
        }
        return false;
    }
    const std::string text = ImGuiColorTextEdit::GetText(app.debug.editor);
    if (!WriteTextFile(app.debug.path, text))
    {
        if (error != nullptr)
        {
            *error = "cannot write " + app.debug.path;
        }
        return false;
    }
    return true;
}

void RefreshDebugMarker(App& app)
{
    if (app.debug.editor == 0)
    {
        return;
    }
    const int line_count = ImGuiColorTextEdit::GetLineCount(app.debug.editor);
    const int line = app.debug.line;
    std::string key = std::to_string(line) + ":" + std::to_string(app.debug.enabled ? 1 : 0) + ":" +
                      std::to_string(app.debug.applied_enabled ? 1 : 0) + ":" + std::to_string(app.debug.applied_line) + ":" +
                      std::to_string(line_count);
    if (key == app.debug.marker_key)
    {
        return;
    }
    app.debug.marker_key = key;
    ImGuiColorTextEdit::ClearMarkers(app.debug.editor);
    if (line >= 1 && line <= line_count)
    {
        const bool active = app.debug.enabled && app.debug.applied_enabled && app.debug.applied_line == line;
        const ImU32 background = active ? IM_COL32(255, 196, 64, 90) : IM_COL32(160, 160, 160, 45);
        ImGuiColorTextEdit::AddMarker(app.debug.editor,
                                      line - 1,
                                      background,
                                      background,
                                      active ? "Active debug capture line" : "Debug capture line (not applied)",
                                      active ? "Values are captured after this line" : "Press Apply & reload to activate");
    }
}

void EnsureDebugEditor(App& app)
{
    if (!ImGuiColorTextEdit::Available())
    {
        app.debug.editor = 0;
        app.debug.marker_key.clear();
        return;
    }
    if (!app.debug.window_open || app.debug.editor != 0)
    {
        return;
    }
    std::string text;
    if (!ReadTextFile(app.debug.path, text))
    {
        return;
    }
    app.debug.editor = ImGuiColorTextEdit::CreateEditor();
    if (app.debug.editor == 0)
    {
        return;
    }
    ImGuiColorTextEdit::SetText(app.debug.editor, text.c_str());
    ImGuiColorTextEdit::SetLanguage(app.debug.editor, "Lua");
    ImGuiColorTextEdit::SetDarkPalette(app.debug.editor);
    ImGuiColorTextEdit::SetShowLineNumbersEnabled(app.debug.editor, 1);
    ImGuiColorTextEdit::SetShowMiniMapEnabled(app.debug.editor, 1);
    ImGuiColorTextEdit::SetTabSize(app.debug.editor, 4);
    ImGuiColorTextEdit::SetReadOnlyEnabled(app.debug.editor, 0);
    app.debug.marker_key.clear();
}

void ToggleDebugCapture(App& app)
{
    if (app.debug.applied_enabled)
    {
        if (DistImGuiLua::ScriptSetDebug("hard", false, 0, ""))
        {
            app.debug.enabled = false;
            app.debug.applied_enabled = false;
            app.debug.applied_line = 0;
            app.debug.applied_watched.clear();
            app.debug.status = "debug instrumentation disabled (Lua environment preserved)";
            app.debug.marker_key.clear();
        }
        else
        {
            app.debug.status = "disable failed: " + DistImGuiLua::LastError();
        }
        return;
    }
    const std::string watched = JoinWatchedVariables(app.debug);
    if (DistImGuiLua::ScriptSetDebug("hard", true, app.debug.line, watched.c_str()))
    {
        app.debug.enabled = true;
        app.debug.applied_enabled = true;
        app.debug.applied_line = app.debug.line;
        app.debug.applied_watched = watched;
        app.debug.status = "debug instrumentation enabled (Lua environment preserved)";
        app.debug.marker_key.clear();
    }
    else
    {
        app.debug.status = "enable failed: " + DistImGuiLua::LastError();
    }
}

void DrawDebugger(App& app)
{
    EnsureDebugEditor(app);
    if (!app.debug.window_open)
    {
        return;
    }
    ImGui::SetNextWindowPos(ImVec2(20.0f, 560.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(960.0f, 420.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("hard script debugger", &app.debug.window_open))
    {
        ImGui::End();
        return;
    }

    const bool editor_ready = app.debug.editor != 0 && ImGuiColorTextEdit::Available();
    if (!editor_ready)
    {
        ImGui::TextDisabled("DistImGuiColorTextEdit plugin is not available; the script editor is disabled.");
    }

    ImGui::TextUnformatted("hard.lua");
    ImGui::SameLine();
    if (ImGui::Checkbox("Enable debug capture", &app.debug.enabled))
    {
        if (!app.debug.enabled)
        {
            app.debug.applied_enabled = false;
        }
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(120.0f);
    ImGui::InputInt("Line", &app.debug.line);
    if (app.debug.line < 1)
    {
        app.debug.line = 1;
    }

    ImGui::TextUnformatted("Watched expressions (up to 3, e.g. state.counter or state.history[1]):");
    for (int i = 0; i < kWatchedVariableCount; ++i)
    {
        if (i > 0)
        {
            ImGui::SameLine();
        }
        char id[32];
        char hint[32];
        std::snprintf(id, sizeof(id), "##hard_watch_%d", i);
        std::snprintf(hint, sizeof(hint), "expression %d", i + 1);
        ImGui::SetNextItemWidth(190.0f);
        ImGui::InputTextWithHint(
            id, hint, app.debug.watched[static_cast<std::size_t>(i)].data(), app.debug.watched[static_cast<std::size_t>(i)].size());
    }

    if (ImGui::Button("Use cursor line") && editor_ready)
    {
        int cursor_line = 0;
        int cursor_index = 0;
        ImGuiColorTextEdit::GetCursorPosition(app.debug.editor, &cursor_line, &cursor_index);
        app.debug.line = cursor_line + 1;
        app.debug.status = "debug line set to cursor line " + std::to_string(app.debug.line);
    }
    ImGui::SameLine();
    if (ImGui::Button("Find @debug-line") && editor_ready)
    {
        const int line = FindLineContaining(ImGuiColorTextEdit::GetText(app.debug.editor), kDebugLineMarker);
        if (line > 0)
        {
            app.debug.line = line;
            app.debug.status = "debug line set to @debug-line marker on line " + std::to_string(line);
        }
        else
        {
            app.debug.status = "no -- @debug-line marker found in the editor";
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Save") && editor_ready)
    {
        std::string error;
        app.debug.status = SaveDebugScript(app, &error) ? "saved " + app.debug.path : error;
    }
    ImGui::SameLine();
    if (ImGui::Button("Apply & reload") && editor_ready)
    {
        std::string error;
        const std::string watched = JoinWatchedVariables(app.debug);
        if (!SaveDebugScript(app, &error))
        {
            app.debug.status = error;
        }
        else if (DistImGuiLua::ScriptReloadFileDebug("hard", app.debug.path.c_str(), app.debug.enabled, app.debug.line, watched.c_str()))
        {
            app.debug.applied_enabled = app.debug.enabled;
            app.debug.applied_line = app.debug.enabled ? app.debug.line : 0;
            app.debug.applied_watched = app.debug.enabled ? watched : "";
            app.debug.status = "applied and reloaded (Lua environment preserved)";
            app.debug.marker_key.clear();
        }
        else
        {
            app.debug.status = "apply failed: " + DistImGuiLua::LastError();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(app.debug.applied_enabled ? "Disable debug" : "Enable debug"))
    {
        ToggleDebugCapture(app);
    }
    ImGui::SameLine();
    if (ImGui::Button("Reload file") && editor_ready)
    {
        std::string text;
        if (ReadTextFile(app.debug.path, text))
        {
            ImGuiColorTextEdit::SetText(app.debug.editor, text.c_str());
            app.debug.status = "editor reloaded from " + app.debug.path;
            app.debug.marker_key.clear();
        }
        else
        {
            app.debug.status = "cannot read " + app.debug.path;
        }
    }

    if (!app.debug.status.empty())
    {
        ImGui::TextWrapped("%s", app.debug.status.c_str());
    }
    if (app.debug.applied_enabled)
    {
        ImGui::Text("applied: line %d, watched [%s]", app.debug.applied_line, app.debug.applied_watched.c_str());
    }
    else
    {
        ImGui::TextDisabled("applied: debug off");
    }
    ImGui::Separator();

    if (DistImGuiLua::ScriptGetDebugSnapshot("hard", &app.debug.snapshot))
    {
        const DistImGuiLua::ScriptDebugSnapshot& snap = app.debug.snapshot;
        if (snap.valid)
        {
            ImGui::Text("snapshot: line %d | frame %d | hits %d", snap.line, snap.frame, snap.hit_count);
        }
        else if (app.debug.applied_enabled)
        {
            ImGui::TextDisabled("snapshot: waiting for debug capture");
        }
        else
        {
            ImGui::TextDisabled("snapshot: debug capture is off");
        }
        if (!snap.error.empty())
        {
            ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", snap.error.c_str());
        }
        if (!snap.values.empty())
        {
            if (ImGui::BeginTable("debug_values", 2, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
            {
                ImGui::TableSetupColumn("variable", ImGuiTableColumnFlags_WidthFixed, 180.0f);
                ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableHeadersRow();
                for (const auto& entry : snap.values)
                {
                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    ImGui::TextUnformatted(entry.first.c_str());
                    ImGui::TableSetColumnIndex(1);
                    ImGui::TextWrapped("%s", entry.second.c_str());
                }
                ImGui::EndTable();
            }
        }
    }
    ImGui::Separator();

    if (editor_ready)
    {
        RefreshDebugMarker(app);
        const float footer = ImGui::GetFrameHeightWithSpacing() + 4.0f;
        ImGuiColorTextEdit::ShowEditor(app.debug.editor, "hard_lua_source", ImVec2(0.0f, -footer));
        ImGui::Text("lines: %d | changes: %d | debug line: %d",
                    ImGuiColorTextEdit::GetLineCount(app.debug.editor),
                    ImGuiColorTextEdit::GetChangeCount(app.debug.editor),
                    app.debug.line);
    }
    else
    {
        ImGui::TextDisabled("Editor unavailable until the ColorTextEdit plugin is loaded.");
    }
    ImGui::End();
}

// A Lua error can longjmp out of the script between ImGui::Begin() and ImGui::End() (or between
// other balanced calls), leaving the host's Dear ImGui stacks unbalanced. Recover those stacks
// without triggering Dear ImGui's recoverable-error asserts/tooltips so the next frame is clean.
void RecoverHostUiAfterScriptError()
{
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (ctx == nullptr)
    {
        return;
    }
    ImGuiIO& io = ImGui::GetIO();
    const bool saved_assert = io.ConfigErrorRecoveryEnableAssert;
    const bool saved_debug_log = io.ConfigErrorRecoveryEnableDebugLog;
    const bool saved_tooltip = io.ConfigErrorRecoveryEnableTooltip;
    io.ConfigErrorRecoveryEnableAssert = false;
    io.ConfigErrorRecoveryEnableDebugLog = false;
    io.ConfigErrorRecoveryEnableTooltip = false;
    ImGui::ErrorRecoveryTryToRecoverState(&ctx->StackSizesInNewFrame);
    io.ConfigErrorRecoveryEnableAssert = saved_assert;
    io.ConfigErrorRecoveryEnableDebugLog = saved_debug_log;
    io.ConfigErrorRecoveryEnableTooltip = saved_tooltip;
}

void DrawLuaScript(App& app)
{
    if (!app.script_loaded)
    {
        return;
    }
    if (!DistImGuiLua::ExecScript("hard"))
    {
        app.lua_error = DistImGuiLua::LastError();
        RecoverHostUiAfterScriptError();
    }
    else
    {
        app.lua_error.clear();
    }
}

void SmokeMidFrame(App& app)
{
    if (!app.smoke || app.frames != 10 || !app.script_loaded)
    {
        return;
    }
    // Deliberately fail between imgui.Begin() and imgui.End() to verify that the host recovers
    // the ImGui stacks and keeps running (Debug builds would otherwise assert "Missing End()").
    const char* error_script = "imgui.Begin('smoke_error')\nerror('intentional smoke error')\nimgui.End()\n";
    if (!DistImGuiLua::LoadString("smoke_error", error_script))
    {
        return;
    }
    if (!DistImGuiLua::ExecScript("smoke_error"))
    {
        const std::string error = DistImGuiLua::LastError();
        RecoverHostUiAfterScriptError();
        app.smoke_error_recovery_ok = error.find("intentional smoke error") != std::string::npos;
    }
    DistImGuiLua::UnloadScript("smoke_error");
}

void DrawMainWindow(App& app)
{
    ImGui::SetNextWindowPos(ImVec2(20.0f, 20.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(360.0f, 500.0f), ImGuiCond_FirstUseEver);
    ImGui::Begin("hard");

    ImGui::Text("packing: %s", DISTIMGUI_PACKING_NAME);
    ImGui::Text("ABI: %.16s...", DISTIMGUI_ABI_HASH);
    ImGui::TextUnformatted("script: hard.lua via DistImGuiLua (IPLUGIN)");
    ImGui::TextUnformatted("editor: DistImGuiColorTextEdit (IPLUGIN)");

    ImGui::SeparatorText("Plugins");
    if (app.lua_plugin_loaded)
    {
        ImGui::TextColored(ImVec4(0.45f, 0.95f, 0.45f, 1.0f), "DistImGuiLua: loaded");
    }
    else
    {
        ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "DistImGuiLua: not loaded");
    }
    if (app.ct_plugin_loaded)
    {
        ImGui::TextColored(ImVec4(0.45f, 0.95f, 0.45f, 1.0f), "DistImGuiColorTextEdit: loaded");
    }
    else
    {
        ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "DistImGuiColorTextEdit: not loaded");
    }
    if (!app.plugin_error.empty())
    {
        ImGui::TextWrapped("Plugin: %s", app.plugin_error.c_str());
    }
    if (!app.lua_error.empty())
    {
        ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "Lua: %s", app.lua_error.c_str());
    }

    ImGui::SeparatorText("Visual driver");
    const char* current_backend = app.runner.CurrentBackend();
    if (ImGui::BeginCombo("Driver", current_backend != nullptr && current_backend[0] != '\0' ? current_backend : "(none)"))
    {
        for (int i = 0; i < app.runner.BackendCount(); i++)
        {
            const char* name = app.runner.BackendName(i);
            const bool selected = std::strcmp(name, current_backend != nullptr ? current_backend : "") == 0;
            if (ImGui::Selectable(name, selected) && !selected)
            {
                app.runner.RequestBackend(name);
            }
            if (selected)
            {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::Text("registered backends: %d", app.runner.BackendCount());

    ImGui::SeparatorText("Font driver");
    const char* current_font = app.runner.CurrentFontDriver();
    if (ImGui::BeginCombo("Rasterizer", current_font != nullptr && current_font[0] != '\0' ? current_font : "(none)"))
    {
        for (int i = 0; i < app.runner.FontDriverCount(); i++)
        {
            const char* name = app.runner.FontDriverName(i);
            const bool selected = std::strcmp(name, current_font != nullptr ? current_font : "") == 0;
            if (ImGui::Selectable(name, selected) && !selected)
            {
                app.runner.RequestFontDriver(name);
            }
            if (selected)
            {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }

    if (!app.runner.Error().empty())
    {
        ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f), "%s", app.runner.Error().c_str());
    }

    ImGui::SeparatorText("Debugger");
    if (ImGui::Button("Open script debugger"))
    {
        app.debug.window_open = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Screenshot"))
    {
        const std::string path = (app.exe_dir / ("hard_screenshot_" + std::to_string(++app.screenshot_index) + ".bmp")).string();
        if (app.runner.RequestScreenshot(path))
        {
            app.screenshot_status = "screenshot -> " + path;
        }
        else
        {
            app.screenshot_status = "screenshot failed: " + app.runner.Error();
        }
    }
    if (!app.screenshot_status.empty())
    {
        ImGui::TextWrapped("%s", app.screenshot_status.c_str());
    }
    bool fullscreen = app.runner.IsFullscreen();
    if (ImGui::Checkbox("Fullscreen (F11)", &fullscreen))
    {
        app.runner.RequestFullscreen(fullscreen);
    }
    if (ImGui::IsKeyPressed(ImGuiKey_F11, false))
    {
        app.runner.ToggleFullscreen();
    }
    ImGui::Checkbox("Show Dear ImGui demo", &app.show_demo);
    ImGui::End();

    if (app.show_demo)
    {
        ImGui::ShowDemoWindow(&app.show_demo);
    }
}

void DrawUi(App& app)
{
    DrawMainWindow(app);
    DrawDebugger(app);
    DrawLuaScript(app);
    SmokeMidFrame(app);
}

bool SnapshotHasValue(const DistImGuiLua::ScriptDebugSnapshot& snap, const char* name, const char* expected)
{
    for (const auto& entry : snap.values)
    {
        if (entry.first == name)
        {
            return expected == nullptr || entry.second == expected;
        }
    }
    return false;
}

void SmokeStep(App& app, int frame)
{
    if (frame == 4 && app.debug.editor != 0 && ImGuiColorTextEdit::Available())
    {
        const std::string text = ImGuiColorTextEdit::GetText(app.debug.editor);
        app.smoke_editor_text_ok = text.find(kDebugLineMarker) != std::string::npos && text.find("Lua counter demo") != std::string::npos;
    }
    if (frame == 8)
    {
        DistImGuiLua::ScriptDebugSnapshot snap;
        if (DistImGuiLua::ScriptGetDebugSnapshot("hard", &snap) && snap.valid && snap.values.size() == 3u &&
            SnapshotHasValue(snap, "state.counter", "0") && SnapshotHasValue(snap, "state.history", "{}") &&
            SnapshotHasValue(snap, "state", "{clicks=0, counter=0, history={}, last_action=\"ready\", step=1}"))
        {
            app.smoke_snapshot_ok = true;
        }
    }
    if (frame == 12)
    {
        const std::string watched = JoinWatchedVariables(app.debug);
        if (DistImGuiLua::ScriptReloadFileDebug("hard", app.debug.path.c_str(), true, app.debug.line, watched.c_str()))
        {
            app.debug.enabled = true;
            app.debug.applied_enabled = true;
            app.debug.applied_line = app.debug.line;
            app.debug.applied_watched = watched;
            app.debug.marker_key.clear();
            app.smoke_reload_ok = true;
        }
    }
    if (frame == 16)
    {
        DistImGuiLua::ScriptDebugSnapshot snap;
        app.smoke_reload_ok =
            app.smoke_reload_ok && DistImGuiLua::ScriptGetDebugSnapshot("hard", &snap) && snap.valid && SnapshotHasValue(snap, "state.counter", "0");
    }
    if (frame == 17)
    {
        app.smoke_saved_watch1 = app.debug.watched[1].data();
        std::strncpy(app.debug.watched[1].data(), "missing_watched_var", kWatchedVariableSize - 1u);
        app.debug.watched[1][kWatchedVariableSize - 1u] = '\0';
        const std::string watched = JoinWatchedVariables(app.debug);
        if (DistImGuiLua::ScriptSetDebug("hard", true, app.debug.line, watched.c_str()))
        {
            app.debug.applied_watched = watched;
        }
    }
    if (frame == 18)
    {
        DistImGuiLua::ScriptDebugSnapshot snap;
        app.smoke_missing_var_ok = DistImGuiLua::ScriptGetDebugSnapshot("hard", &snap) && snap.valid &&
                                   SnapshotHasValue(snap, "missing_watched_var", "nil") && SnapshotHasValue(snap, "state.counter", "0");
        std::strncpy(app.debug.watched[1].data(), app.smoke_saved_watch1.c_str(), kWatchedVariableSize - 1u);
        app.debug.watched[1][kWatchedVariableSize - 1u] = '\0';
        const std::string watched = JoinWatchedVariables(app.debug);
        if (DistImGuiLua::ScriptSetDebug("hard", true, app.debug.line, watched.c_str()))
        {
            app.debug.applied_watched = watched;
        }
    }
    if (frame == 20)
    {
        ToggleDebugCapture(app);
        app.smoke_disable_ok = !app.debug.applied_enabled;
    }
    if (frame == 23)
    {
        DistImGuiLua::ScriptDebugSnapshot snap;
        app.smoke_disable_ok = app.smoke_disable_ok && DistImGuiLua::ScriptGetDebugSnapshot("hard", &snap) && !snap.valid;
    }
    if (frame == 25)
    {
        ToggleDebugCapture(app);
        app.smoke_reenable_ok = app.debug.applied_enabled;
    }
    if (frame == 29)
    {
        DistImGuiLua::ScriptDebugSnapshot snap;
        app.smoke_reenable_snapshot_ok = app.smoke_reenable_ok && DistImGuiLua::ScriptGetDebugSnapshot("hard", &snap) && snap.valid &&
                                         SnapshotHasValue(snap, "state.counter", nullptr);
    }
}

int FindBackendIndex(const App& app, const char* name)
{
    for (int i = 0; i < app.runner.BackendCount(); i++)
    {
        const char* candidate = app.runner.BackendName(i);
        if (candidate != nullptr && std::strcmp(candidate, name) == 0)
        {
            return i;
        }
    }
    return -1;
}
}  // namespace

int main(int argc, char** argv)
{
    App app;
    std::string backend_override;
    for (int i = 1; i < argc; i++)
    {
        if (std::strcmp(argv[i], "--smoke") == 0)
        {
            app.smoke = true;
        }
        else if (std::strcmp(argv[i], "--backend") == 0 && i + 1 < argc)
        {
            backend_override = argv[++i];
        }
        else if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0)
        {
            std::printf("usage: hard [--smoke] [--backend OPENGL3_GLFW|DX11_WIN32]\n");
            return 0;
        }
    }
    app.exe_dir = ExecutableDir(argc > 0 ? argv[0] : nullptr);

    distimgui::RunnerParams& params = app.runner.Params();
    params.window.title = "distimgui hard - Lua script editing and debugging";
    params.window.width = 1600;
    params.window.height = 1000;
    params.window.visible = !app.smoke;
    params.font_driver = "stb_truetype";
#if defined(_WIN32)
    const char* const default_backend = "DX11_WIN32";
#else
    const char* const default_backend = "OPENGL3_GLFW";
#endif
    params.backend = backend_override.empty() ? default_backend : backend_override;
    if (FindBackendIndex(app, params.backend.c_str()) < 0)
    {
        std::fprintf(stderr, "hard: backend '%s' is not registered\n", params.backend.c_str());
        return 3;
    }

    if (!app.runner.Initialize())
    {
        std::fprintf(stderr, "hard: %s\n", app.runner.Error().c_str());
        return 3;
    }

    if (!LoadPluginsAndScript(app))
    {
        std::fprintf(stderr,
                     "hard: %s%s%s\n",
                     app.plugin_error.c_str(),
                     !app.plugin_error.empty() && !app.lua_error.empty() ? ": " : "",
                     app.lua_error.c_str());
        app.runner.Shutdown();
        return 3;
    }

    int exit_code = 0;
    if (app.smoke)
    {
        const int total_frames = 40;
        for (int frame = 0; frame < total_frames; frame++)
        {
            if (!app.runner.BeginFrame())
            {
                exit_code = 5;
                break;
            }
            DrawUi(app);
            app.runner.EndFrame();
            SmokeStep(app, frame);
            if (!app.runner.Error().empty())
            {
                std::fprintf(stderr, "hard: smoke error at frame %d: %s\n", frame, app.runner.Error().c_str());
                exit_code = 6;
                break;
            }
            if (!app.lua_error.empty())
            {
                std::fprintf(stderr, "hard: smoke Lua error at frame %d: %s\n", frame, app.lua_error.c_str());
                exit_code = 9;
                break;
            }
            app.frames++;
        }
        if (!app.smoke_snapshot_ok)
        {
            std::fprintf(stderr, "hard: smoke: initial debug snapshot missing or wrong\n");
            exit_code = 10;
        }
        if (!app.smoke_editor_text_ok)
        {
            std::fprintf(stderr, "hard: smoke: ColorTextEdit did not load hard.lua\n");
            exit_code = 15;
        }
        if (!app.smoke_reload_ok)
        {
            std::fprintf(stderr, "hard: smoke: debug reload failed\n");
            exit_code = 11;
        }
        if (!app.smoke_disable_ok)
        {
            std::fprintf(stderr, "hard: smoke: disabling debug failed\n");
            exit_code = 12;
        }
        if (!app.smoke_reenable_snapshot_ok)
        {
            std::fprintf(stderr, "hard: smoke: re-enabling debug failed\n");
            exit_code = 13;
        }
        if (!app.smoke_error_recovery_ok)
        {
            std::fprintf(stderr, "hard: smoke: ImGui recovery after a Lua error failed\n");
            exit_code = 16;
        }
        if (!app.smoke_missing_var_ok)
        {
            std::fprintf(stderr, "hard: smoke: missing watched variable did not capture as nil\n");
            exit_code = 17;
        }
        if (app.debug.editor == 0)
        {
            std::fprintf(stderr, "hard: smoke: ColorTextEdit editor was not created\n");
            exit_code = 14;
        }
        if (app.frames < total_frames || !app.runner.Error().empty())
        {
            std::fprintf(stderr, "hard: smoke failed: frames=%d error=%s\n", app.frames, app.runner.Error().c_str());
            exit_code = 7;
        }
        if (exit_code == 0)
        {
            std::printf("hard smoke: ok (%d frames, backend %s, font %s, plugins Lua+ColorTextEdit, debug snapshot)\n",
                        app.frames,
                        app.runner.CurrentBackend(),
                        app.runner.CurrentFontDriver());
        }
    }
    else
    {
        while (app.runner.BeginFrame())
        {
            DrawUi(app);
            app.runner.EndFrame();
            app.frames++;
        }
    }

    if (app.debug.editor != 0 && ImGuiColorTextEdit::Available())
    {
        ImGuiColorTextEdit::DestroyEditor(app.debug.editor);
        app.debug.editor = 0;
    }
    if (app.ct_plugin_loaded)
    {
        ImGuiColorTextEdit::Shutdown();
    }
    if (app.lua_plugin_loaded)
    {
        if (app.script_loaded)
        {
            DistImGuiLua::ClearScripts();
        }
        DistImGuiLua::Shutdown();
    }
    app.runner.Shutdown();
    return exit_code;
}
