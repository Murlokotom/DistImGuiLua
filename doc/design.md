# Design of DistImGuiLua

## Overview

`DistImGuiLua` is a distimgui plugin repository with the same three modes as the other widget
plugins (`STATIC`, `SHARED`, `IPLUGIN`). It embeds LuaJIT through its C API and exposes:

1. a small script-lifecycle API (`LoadString`, `LoadFile`, `CompileScript`, `ExecScript`,
   `UnloadScript`, `ClearScripts`);
2. sandbox configuration (global defaults and per-script permissions);
3. a C++ API for loading native distimgui C-ABI plugins into a script.

The engine is shared: one `lua_State` is created lazily and every script gets its own environment
table, compiled chunk and permission set. This keeps memory overhead low and makes the memory
allocator limit global, while script globals stay isolated.

## Extensions to distimgui

- **Host services v6** (`host/distimgui_host.h`): appends the module host callbacks
  `plugin_open`, `plugin_close`, `plugin_module_id`, `plugin_manifest`, `plugin_call`,
  `plugin_describe`. The host implementation wraps `dist_imgui_loader` and the host widget
  tunnel; older v5 plugins remain compatible because the table is append-only and the plugin
  loader accepts plugins whose declared service range starts at v5.
- **UI tunnel v5** (`host/distimgui_ui_tunnel.h`): appends the basic ImGui operations needed for
  Lua parity: sliders, array inputs, progress/radio, main/context menu bars, tree nodes, table
  setup/column helpers, list boxes, style/layout helpers and plots. Existing v4 widget plugins
  continue to pass because they check `ui->version < DISTIMGUI_UI_TUNNEL_VERSION` with their
  compile-time version.

## ImGui binding

`lua_imgui.cpp` uses `distimgui_ui_tunnel` in every mode. Direct modes obtain the host's tunnel
from `distimgui_host_ui_tunnel()`, IPLUGIN mode uses `host->ui`. The Lua table has C++ function
names (`imgui.Begin`, `imgui.SliderFloat`, `imgui.TableNextColumn`, ...) and exposes common
`ImGui*` enum constants. `ImDrawList` is intentionally not exposed.

Function arguments accept Lua tables or positional numbers for `ImVec2`/color values; in/out
widgets return `(changed, new_value...)`.

## Sandbox

- Custom `lua_Alloc` tracks memory used by the whole state and enforces the configured limit.
- `ExecScript` installs a `LUA_MASKCOUNT` hook checking a wall-clock deadline (default 100 ms).
  LuaJIT's compiled traces can bypass count hooks, so JIT is off by default and can be enabled
  explicitly with `SetJitEnabled(true)`.
- Each script environment receives only whitelisted base functions and library tables; loading
  functions (`loadfile`, `dofile`, `require`) are custom implementations that check permissions
  and canonical paths.
- Paths are validated by lexical `..` rejection, canonicalization and component-wise containment
  in trusted directories; precompiled Lua bytecode is rejected by signature.
- Errors from Lua are returned through `LastError()`/`LastErrorForScript()`; no C++ exception
  crosses the Lua boundary.

## Debug instrumentation

Debugging is opt-in at load/recompile time and never installs instruction-level hooks. When enabled,
`BuildInstrumentedSource` inserts one `do __distimgui_debug_capture({...}) end` statement after the
selected source line, while the script keeps the untouched original source. The capture closure
records bounded string representations of the validated watched expressions (`name`, `name.field`,
`name[index]`; scalars as text, tables
recursively up to depth 2 / 8 entries with cycle and length guards) once per `ExecScript` (counted hits
otherwise) into a snapshot capped at 4 KiB per value; line numbers in load/runtime errors are adjusted back to the
original source. `ScriptSetDebug` and `ScriptReloadFileDebug` swap the compiled chunk in the same
Lua environment, preserving globals and native modules; disabling debug recompiles the clean
source. This keeps normal (debug-off) execution free of debugging overhead.

## Native modules

Native plugins are loaded only through `DistImGuiLua::LoadNativeModule` (C++ API), gated by the
script's native-module permission. The plugin manifest is parsed by the header-only parser from
`distimgui_manifest.hpp`; each manifest widget becomes a Lua function on
`distimgui.modules[handle]`, with Lua values converted to `distimgui_arg` slots. In direct modes
the plugin is opened with `dist_imgui_loader` and called through `distimgui_tunnel_dispatch`; in
IPLUGIN mode the same operations go through host services v6. Unloading marks the module dead so
existing Lua closures fail cleanly, and releases the plugin handle.
