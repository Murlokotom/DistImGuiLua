# DistImGuiLua

Sandboxed Lua scripts for **distimgui**. The module embeds LuaJIT (LuaJIT C API, no wrapper
library), exposes a restricted `imgui` table covering the basic `imgui.h` API (excluding
`ImDrawList`), and restricts filesystem, Lua-module and native-module access through global and
per-script configuration.

## Modes

| Mode | CMake target | Output | How it talks to the host |
|---|---|---|---|
| Static | `DistImGuiLua::plugin_static` | `libdistimgui_lua_static.a` | links distimgui runtime + host services, uses `distimgui_host_ui_tunnel()` |
| Shared | `DistImGuiLua::plugin_shared` | `libdistimgui_lua_shared.dll` + import library | same as static, through the shared runtime |
| Isolated | `DistImGuiLua::plugin_iplugin` | `libdistimgui_lua_iplugin.dll` | C ABI, host services 6..6, UI tunnel v6 |

All modes require a host built with `IPLUGIN_SUPPORT=ON` and a distimgui package that provides the
host services and UI tunnel. The plugin declares host services range 6..6 (current host services
v7 is append-only compatible) and requires UI tunnel v6. Build with CMake against an installed
package:

```bash
cmake -S . -B build -G Ninja \
  -DDistImgui_DIR=/path/to/distimgui/lib/cmake/DistImgui
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix /path/to/prefix
```

LuaJIT and the CMake build helper are downloaded as pinned archives at configure time into
`CACHE_DIR` and checked by SHA-256. Only the LuaJIT backend is implemented.

## Public API

```cpp
int id = 0;
DistImGuiLua::LoadString("demo", script_source);
DistImGuiLua::LoadFile("demo", "scripts/demo.lua"); // path must be inside trusted directories
DistImGuiLua::CompileScript("demo");                // optional: recompile with script config
// once per frame:
DistImGuiLua::ExecScript("demo");
```

In `STATIC`/`SHARED` the public direct facade `include/distimgui_lua/engine.hpp` is also installed;
it declares the `distimgui_lua::` engine functions (`LoadString`, `LoadFile`, `ExecScript`, ...)
that the wrapper calls without tunnel serialization. The same functions remain reachable through
`DistImGuiLua::*`, and `DistImGuiLua::Initialize()` registers the `lua` tunnel table idempotently
for Lua/IPLUGIN-style dispatch (the direct wrappers do not call the tunnel). The `engine.hpp` header
is only installed when `STATIC` or `SHARED` is enabled. Upstream LuaJIT documentation:
[LuaJIT README](https://github.com/LuaJIT/LuaJIT/blob/v2.1/README) and
[docs](https://github.com/LuaJIT/LuaJIT/tree/v2.1/doc).

`LoadString`/`LoadFile` compile immediately with the strictest defaults. Configuration functions
can then extend one script and `CompileScript` recompiles it; if `CompileScript` is not called, the
initially compiled restricted script is executed. `ExecScript` is intended to be called from the
host's ImGui frame and executes the script chunk every call. See [doc/usage.md](doc/usage.md) for
the complete API reference and [doc/sandbox.md](doc/sandbox.md) for the isolation rules.

Optional line debugging is off by default and does not use per-instruction hooks: the host selects
a source line and watched variable names when loading or recompiling (`LoadStringDebug`,
`LoadFileDebug`, `ScriptSetDebug`, `ScriptReloadFileDebug`), values are captured as strings after
that line (scalars and bounded partial tables/arrays, with cycle/depth guards), and
`ScriptGetDebugSnapshot` returns them. Recompiling keeps the script environment and
loaded native modules; see "Script debugging" in [doc/usage.md](doc/usage.md).

## Sandbox defaults

- One shared `lua_State`, separate environment table per script id.
- Global limits: memory (16 MiB), execution time (100 ms per `ExecScript`), maximum source size
  (256 KiB), maximum print output (64 KiB). All limits are global and configurable.
- Trusted file directories and an optional root directory for relative paths; `..`, symlink
  escapes and Lua bytecode (`ESC Lua`) are rejected.
- Whitelisted standard library only: partial `base`, `string` without `dump`, `table`, `math`
  without `random*`, `coroutine`, `os.clock/difftime/time`, optional `utf8`/`bit*`. No `io`,
  `package`, `debug`, `ffi`, `jit`, `load`, `loadstring`, metatable/raw access or `collectgarbage`.
- File access, Lua module loading and native module loading are disabled by default and can be
  enabled globally or for a specific script.
- `print` goes to the host log callback.
- LuaJIT JIT compilation is opt-in (`SetJitEnabled(true)`) because compiled traces bypass the
  count hook used for the 100 ms execution limit; default mode uses the LuaJIT interpreter so
  the time limit is enforced.

## Native modules

`DistImGuiLua::LoadNativeModule(script_id, path)` loads an isolated distimgui C-ABI plugin through
the C++ API (host services module bridge, declared range 6..6). Its manifest functions are injected into the script
as `distimgui.modules[handle]`; calls use the manifest slot kinds. Native module access is disabled
by default and must be enabled globally or per script via `ScriptSetAllowNativeModules` (or
`SetGlobalAllowNativeModules`).

## Layout

```
include/distimgui_lua/lua.hpp   public mode-aware header (wrapper API)
include/distimgui_lua/engine.hpp public direct facade (installed for STATIC/SHARED)
src/                             plugin adapters, Lua engine/sandbox, ImGui bindings
cmake/                           LuaJIT vendoring and package config
tests/                           per-mode smoke/sandbox tests and fixture plugin
examples/simple/                 minimal Runner example (STATIC/SHARED/IPLUGIN)
examples/hard/                   standalone script editor + debugger example (DistImGuiLua + ColorTextEdit)
doc/                             usage, design and sandbox notes
```

## License

MIT; LuaJIT and luajit-cmake are MIT-licensed upstream dependencies downloaded at configure time.

## Releases

Version tags (`v<version>`) trigger the GitHub Actions release workflow. Each release attaches:

- source archives (`-source.zip` and `-source.tar.gz`);
- isolated-module archives for Windows x64 (`.zip`) and Linux x64 (`.tar.gz`) containing the
  `IPLUGIN` library, the public header, `LICENSE` and `README.md`.

The `IPLUGIN` library statically includes the C/C++ runtime, LuaJIT and bundled helper libraries; on
Windows it imports only Windows system DLLs, and on Linux it depends only on the standard system
C/math runtime. `STATIC`/`SHARED` use the host's compiler, shared CRT, ABI and Dear ImGui headers.

## Runner, screenshots and calls without the plugin header

The host can manage the window, visual/font drivers, plugin lifetime and screenshots through
`distimgui::Runner` (`include/sdk/distimgui_runner.hpp`):

```cpp
distimgui::RunnerParams params;       // empty backend: first registered (DX11_WIN32 on Windows, OPENGL3_GLFW on Linux)
params.font_driver = "stb_truetype";   // or "freetype"
params.show_gui = [&] { /* draw the host UI; DistImGuiLua::ExecScript runs scripts */ };
distimgui::Runner runner(params);
runner.Initialize();
runner.LoadPlugin("libdistimgui_lua_iplugin.dll");
runner.Run();
```

Without including the plugin header, the host calls plugin functions by name through the widget
tunnel with `distimgui::client::Call` (`include/sdk/distimgui_client.hpp`). In `STATIC`/`SHARED`
the same interface works after `DistImGuiLua::Initialize()` registers the `lua` tunnel table; in
`IPLUGIN` the loader installs the backend and the JSON manifest can additionally be inspected with
`distimgui::manifest::Document` (`distimgui_manifest.hpp`):

```cpp
distimgui::client::Call call("lua", "LoadString");
call.str("demo").str("print('hello')");
int result = 0;
if (call.exec(&result) != DISTIMGUI_CALL_OK) { /* call.error() */ }
```

## Acknowledgements

- [LuaJIT](https://github.com/LuaJIT/LuaJIT) — the LuaJIT runtime and its
  [documentation](https://github.com/LuaJIT/LuaJIT/tree/v2.1/doc).
- [luajit-cmake](https://github.com/zhaozg/luajit-cmake) — the CMake build helper for LuaJIT.
- [Dear ImGui](https://github.com/ocornut/imgui) — the UI library exposed to Lua scripts.
- [distimgui](https://github.com/Murlokotom/distimgui) — the host runtime, plugin infrastructure
  and helper library this project is built for.
