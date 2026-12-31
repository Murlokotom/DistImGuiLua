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
| Isolated | `DistImGuiLua::plugin_iplugin` | `libdistimgui_lua_iplugin.dll` | C ABI, host services v6, UI tunnel v5 |

All modes require a host built with `IPLUGIN_SUPPORT=ON` and a distimgui package that provides host
services v6 and UI tunnel v5. Build with CMake against an installed package:

```bash
cmake -S . -B build -G Ninja \
  -DDistImgui_DIR=/path/to/distimgui/lib/cmake/DistImgui
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix /path/to/prefix
```

LuaJIT and the CMake build helper are downloaded as pinned archives at configure time into
`CACHE_DIR` and checked by SHA-256. A future Lua 5.4 backend fits behind the same engine boundary;
only LuaJIT is implemented today.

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
is only installed when `STATIC` or `SHARED` is enabled.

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
the C++ API (host services v6 module bridge). Its manifest functions are injected into the script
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

The plugin libraries statically include the C/C++ runtime and bundled helper libraries; on Windows
they import only Windows system DLLs, and on Linux they depend only on the standard system C/math
runtime.
