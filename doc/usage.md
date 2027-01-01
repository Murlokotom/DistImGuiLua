# Using DistImGuiLua

## Modes

| Mode | Public macro | CMake target |
|---|---|---|
| Static | `DISTIMGUILUA_STATIC` | `DistImGuiLua::plugin_static` |
| Shared | `DISTIMGUILUA_SHARED` | `DistImGuiLua::plugin_shared` |
| Isolated | `DISTIMGUILUA_IPLUGIN` (default) | `DistImGuiLua::plugin_iplugin` |

The host must be built with `DistImgui_IPLUGIN_SUPPORT=ON`. The plugin declares host services range
6..6 (current host services v7 is append-only compatible) and requires UI tunnel v6. Upstream
LuaJIT documentation: [README](https://github.com/LuaJIT/LuaJIT/blob/v2.1/README) and
[docs](https://github.com/LuaJIT/LuaJIT/tree/v2.1/doc).
In IPLUGIN mode initialize with the standard distimgui loader; `DistImGuiLua::Initialize()` then
checks that the `lua` widget module is registered. In `STATIC`/`SHARED` `Initialize()` registers
the `lua` tunnel table idempotently and returns true; the wrapper functions call the linked
`distimgui_lua::` engine directly (no tunnel serialization). `include/distimgui_lua/engine.hpp`
is installed only for `STATIC`/`SHARED` and exposes the same direct `distimgui_lua::` functions for
applications that want to use the engine API directly instead of the `DistImGuiLua::` wrapper.

## Core lifecycle

```cpp
#include "distimgui_lua/lua.hpp"

DistImGuiLua::SetRootPath("C:/app/scripts");
DistImGuiLua::AddTrustedPath("C:/app/scripts");

if (!DistImGuiLua::LoadFile("main", "main.lua"))
    std::fprintf(stderr, "%s\n", DistImGuiLua::LastError().c_str());

// in the host's frame:
while (running)
{
    // ... ImGui::NewFrame() and host UI ...
    if (!DistImGuiLua::ExecScript("main"))
        std::fprintf(stderr, "%s\n", DistImGuiLua::LastError().c_str());
    // ... ImGui::Render() ...
}
```

- `LoadString(id, source)` / `LoadFile(id, path)` create/replace a script and compile it with the
  strictest defaults. `LoadFile` validates the path against trusted directories, rejects `..`,
  symlink escapes and bytecode, and enforces the source-size limit.
- `CompileScript(id)` recompiles the stored source using the script's current configuration.
  Calling it is optional: without it the initially compiled restricted script is executed.
- `ExecScript(id)` executes the compiled chunk. It is intended to be called every frame; scripts
  draw through the `imgui` table and may also perform non-UI work.
- `UnloadScript(id)` releases the environment, chunk, Lua module cache and native modules.
- `ClearScripts()` unloads all scripts.

## Script debugging (line capture and watched variables)

Debugging is an opt-in, line-based instrumentation mode. It does **not** install per-instruction
debug hooks and does not use the Lua debug library; scripts execute at normal speed with debug
disabled. The configuration is known when the script is loaded or recompiled:

```cpp
DistImGuiLua::LoadFileDebug("main", "main.lua", true, 42, "x,count");
// or after LoadFile/LoadString:
DistImGuiLua::ScriptSetDebug("main", true, 42, "x,count");
DistImGuiLua::ScriptReloadFileDebug("main", "main.lua", true, 42, "x,count"); // keeps the environment
DistImGuiLua::ScriptDebugSnapshot snap;
if (DistImGuiLua::ScriptGetDebugSnapshot("main", &snap) && snap.valid)
{
    for (const auto& [name, value] : snap.values)
        std::printf("%s = %s\n", name.c_str(), value.c_str());
}
```

- `LoadStringDebug`/`LoadFileDebug`/`ScriptSetDebug`/`ScriptReloadFileDebug` take `(enabled, line,
  variables)`. `line` is 1-based; `variables` is a comma/semicolon/whitespace separated list of
  watched expressions (at most 3): `name`, `name.field`, `name[index]`, `name["key"]` and chains such
  as `state.counter` or `state["odd key"].value`. Invalid syntax is rejected with an error; missing
  globals, fields or indices capture as `nil`, and an expression that raises a Lua error while being
  read captures as `<error>` without failing the script. Debug is off by default.
- With debugging enabled, compilation instruments the original source by inserting one statement
  immediately after the chosen source line:
  `do __distimgui_debug_capture({["x"]=function() return x end, ...}) end`. Each watched expression
  is evaluated lazily under `lua_pcall`, so a bad field access cannot abort the script. The original
  source stays intact
  in the script record (`source` is never replaced by the instrumented text) and compile/runtime
  errors are mapped back to the original line numbers. The statement is only injected after a line,
  so debug lines inside an unfinished multi-line expression fail to compile and leave the previous
  working chunk active; line 1..line_count is validated.
- The capture function is a C closure per script. It runs at most once per `ExecScript` call (first
  hit), evaluates each watched expression safely, fills the snapshot with string representations of
  the watched values (keyed by the normalized expression text, e.g. `state.counter`), and increments
  `hit_count` on every hit. Scalars use their usual textual form (`nil`, booleans, numbers, raw
  top-level strings); tables are formatted with a bounded recursive serializer: up to 2 levels
  deep, up to 8 entries per table (`...` when truncated), sorted keys, Lua sequence syntax for
  contiguous 1..N arrays (`{10, 20, 30}`), `key=value` maps (`{counter=5, name="demo"}`), quoted
  nested strings (escaped and capped at 80 characters), `<cycle>` for self-references/cycles and
  `{...}` for tables beyond the depth limit. Functions/userdata/threads are shown by type name.
  Each value is normalized and capped at 4 KiB; missing variables capture as `nil`.
- `ScriptDebugSnapshot` is `{ valid, line, frame, hit_count, error, values }`; `line` is the original
  debug line, `frame` is the execution counter of the script (persists across recompiles).
- `ScriptSetDebug` and `ScriptReloadFileDebug` recompile the script in its **existing environment**:
  globals such as `hard_state` in the hard example, Lua module caches, and native modules loaded
  into the script are preserved. `LoadStringDebug`/`LoadFileDebug` create/replace a script like `LoadString`/`LoadFile`.
- Disabling debug (`ScriptSetDebug(id, false, 0, "")`) recompiles the clean source and clears the
  snapshot.
- All functions are also exposed through the `lua` widget tunnel for IPLUGIN hosts
  (`LoadStringDebug`, `LoadFileDebug`, `ScriptSetDebug`, `ScriptReloadFileDebug`,
  `ScriptGetDebugSnapshot` with a `buf` output).

The standalone `examples/hard` project in this repository demonstrates the feature: its debugger
window edits `hard.lua` with `DistImGuiColorTextEdit`, sets the debug line, edits up to three
watched variables, saves or applies the script, highlights the debug line with a ColorTextEdit
marker, and displays the captured values. `Apply & reload` writes the editor text and calls
`ScriptReloadFileDebug` so the Lua environment and loaded native modules survive the reload.

## Global configuration

| Function | Default | Meaning |
|---|---|---|
| `SetLogCallback(cb, user)` | stderr | Receives `print` output (level 1) |
| `ClearTrustedPaths()` / `AddTrustedPath(path)` | empty | Directories allowed for `LoadFile`, `loadfile`, `dofile`, `require` |
| `SetRootPath(path)` | empty | Base directory for relative paths; empty forbids relative paths |
| `SetMemoryLimit(bytes)` | 16 MiB | Allocator limit for the shared Lua state |
| `SetExecTimeLimitMs(ms)` | 100 | Wall-clock limit for one `ExecScript` (0 disables) |
| `SetMaxScriptSize(bytes)` | 256 KiB | Maximum source/file size |
| `SetMaxOutputSize(bytes)` | 64 KiB | Maximum print output per execution |
| `SetGlobalAllowFileAccess(bool)` | false | Default permission for Lua `loadfile`/`dofile` |
| `SetGlobalAllowLuaModules(bool)` | false | Default permission for Lua `require` |
| `SetGlobalAllowNativeModules(bool)` | false | Default permission for native module loading |
| `SetJitEnabled(bool)` | false | Opt-in LuaJIT compiler mode (see below) |

Per-script functions set an override for one script id:
`ScriptSetAllowFileAccess(id, bool)`, `ScriptSetAllowLuaModules(id, bool)`,
`ScriptSetAllowNativeModules(id, bool)`. They return `false` for an unknown script id.

## Sandbox rules

- Available globals: safe `base` subset (`assert`, `error`, `ipairs`, `next`, `pairs`, `pcall`,
  `xpcall`, `select`, `tonumber`, `tostring`, `type`, `_VERSION`), custom `print`, custom
  `loadfile`/`dofile`/`require`, and library tables `string` (without `dump`), `table`, `math`
  (without `random`/`randomseed`), `coroutine`, `os` (`clock`, `difftime`, `time`), plus `utf8`
  and `bit*` when present. `io`, `package`, `debug`, `ffi`, `jit`, `load`, `loadstring`,
  metatable/raw access, `getfenv`/`setfenv` and `collectgarbage` are not exposed.
- `loadfile`/`dofile`/`require` return errors or fail while the script's file/module permission is
  disabled. When enabled, they resolve paths only inside trusted directories, reject `..` and
  bytecode, and cache `require` results per script.
- Native modules are disabled by default. `LoadNativeModule(script_id, path)` requires the script's
  native-module permission and injects the module table at `distimgui.modules[handle]`. Manifest
  widget names become callable functions (`m.Add(20, 22)`); scalar/string/vec arguments are
  converted according to the manifest slot kinds. `UnloadNativeModule` invalidates the Lua table
  entry and closes the plugin.

## LuaJIT and time limits

The engine is built with LuaJIT. By default it runs with the LuaJIT interpreter (`jit` disabled)
because compiled traces bypass the `LUA_MASKCOUNT` hook used to enforce the execution deadline.
`SetJitEnabled(true)` enables the JIT compiler for trusted workloads; with JIT enabled, tight
loops in compiled traces are not interrupted by the count hook, so only enable it when scripts do
not need the hard 100 ms guarantee (or set the time limit to 0).

## ImGui API

The `imgui` table exposes C++ names from `imgui.h` (excluding `ImDrawList`), for example:

```lua
imgui.Begin("Lua window")
if imgui.Button("Click") then
    print("clicked")
end
imgui.Text("hello %d", 7)
local changed, value = imgui.SliderFloat("value", 0.5, 0.0, 1.0)
local changed_cb, checked = imgui.Checkbox("enabled", true)
local changed_it, text = imgui.InputText("name", "abc")
local changed_c, index = imgui.Combo("choice", 0, {"a", "b"})

if imgui.BeginTable("table", 2, imgui.TableFlags_Borders | imgui.TableFlags_RowBg) then
    imgui.TableSetupColumn("Name")
    imgui.TableSetupColumn("Value")
    imgui.TableHeadersRow()
    imgui.TableNextRow()
    imgui.TableNextColumn()
    imgui.Text("one")
    imgui.TableNextColumn()
    imgui.Text("1")
    imgui.EndTable()
end
imgui.End()
```

Functions cover windows/child/popups/tooltips, menus/menu bars, text and buttons, checkboxes,
radio buttons, progress bars, input/drag/slider widgets, combo and list boxes, color edit/picker,
trees, tables (setup, headers, rows, columns, backgrounds, enabled state), layout/style stacks,
IDs, queries, keyboard/mouse state, plotting and style colours. `ImVec2` arguments accept either
a Lua table or positional numbers. Enum constants are exposed with both short and `ImGui`-prefixed
names (`imgui.WindowFlags_NoTitleBar` and `imgui.ImGuiWindowFlags_NoTitleBar`).

## Tests and examples

`tests/smoke` is built in all three modes and covers loading, per-frame ImGui calls including
tables, sandbox library restrictions, path/symlink/bytecode policy, per-script permissions,
memory/time limits, Lua module loading, native module loading through the host services bridge, debug
instrumentation/snapshots (including environment-preserving recompile and error mapping), and
script unload. `examples/simple` is a minimal Runner application using the platform-default
backend (IPLUGIN mode takes the plugin DLL path as its argument).
