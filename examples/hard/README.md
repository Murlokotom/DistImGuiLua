# Hard example (DistImGuiLua + DistImGuiColorTextEdit)

Standalone application inside the DistImGuiLua repository for editing and debugging a Lua script
through isolated (`IPLUGIN`) distimgui plugins:

- **DistImGuiLua (IPLUGIN, this repository)** — loads, executes and debugs `hard.lua` every frame;
- **DistImGuiColorTextEdit (IPLUGIN)** — edits `hard.lua` in the debugger window (highlights the
  debug line with an editor marker);
- **distimgui::Runner** — window, backends, fonts, plugin loading and screenshots.

`hard.lua` draws the `Lua counter demo` window: the `Increment` button increases the counter
(using `Step`), `Reset` and the `Step` slider change the state, and the action history is shown in
the window. At the end of the script there are watched expressions and the `-- @debug-line` marker:

```lua
-- Watched expressions for the debugger: dotted and indexed access is supported (for example
-- state.counter, state.history[1], state["last_action"]) as well as the whole state table.
-- Tables/arrays are formatted as bounded Lua-like text. Capture happens after "@debug-line".
-- @debug-line
```

The debugger captures expression values after the chosen line — one snapshot per script execution
— and shows them in the table of the `hard script debugger` window. Plain names and access chains
are supported: `state.counter`, `state.history[1]`, `state["last_action"]`,
`state["odd key"].value` (up to 3 expressions). Scalars are displayed as text (`0`, `"ready"`),
while tables and arrays are rendered as bounded Lua-like text: up to 2 nesting levels, up to 8
entries per table (`...` when truncated), arrays `{10, 20, 30}`, maps
`{counter=5, last_action="ready"}`, cycles `<cycle>`, nested tables beyond the depth limit `{...}`.
A missing field/index yields `nil`, a nested field read error yields `<error>` (the script does not
crash), and invalid expression syntax is rejected with an error message. Click `Increment` in the
Lua window and on the next frame `state.counter` and `state` show the new values while
`state.history` shows the updated array.

## Build, install, run

Requires MinGW-w64 UCRT64 (Windows) or GCC/Clang (Linux), CMake 3.20+, Ninja. The project uses the
enclosing `DistImGuiLua` source tree directly. Distimgui and DistImGuiColorTextEdit are looked up as
installed CMake packages first and otherwise downloaded from GitHub through `FetchContent`.

```powershell
cd examples/hard
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
cmake --install build
..\..\exec\Release\bin\distimgui_lua_example_hard.exe
```

The default install prefix is `<DistImGuiLua>/exec/<Debug|Release>`; `cmake --install` places the
executable, `hard.lua`, all runtime/plugin DLLs and the missing MinGW/GLFW/FreeType runtime
libraries into `bin`, so the application runs without changing `PATH`.

Shared libraries are installed to `lib` and the executable to `bin` (RPATH `$ORIGIN/../lib`).

Hidden automated check (40 frames: loading Lua and ColorTextEdit, drawing the script, debug
snapshot, reload preserving the environment, disabling and re-enabling debugging):

```powershell
..\..\exec\Release\bin\distimgui_lua_example_hard.exe --smoke
```

The default backend is `DX11_WIN32` on Windows and `OPENGL3_GLFW` on Linux; when built with both
backends it can be switched in the main window or with `--backend OPENGL3_GLFW|DX11_WIN32`.

## Debugger window

The `hard script debugger` window is open by default (the `Open script debugger` button in the
main window opens it again):

- `hard.lua` editor based on `DistImGuiColorTextEdit` (tabs, line numbers, minimap, palette);
- `Enable debug capture`, line number `Line` and three watched expression fields
  `Watched expressions` (`expression 1..3`, up to 3; default `state.counter`, `state.history`,
  `state`; empty fields are ignored; you can enter `state.history[1]`, `state["last_action"]` and
  other chains); a missing variable/field is shown as `nil`, a nested access error as `<error>`,
  and an invalid expression is rejected with an error message without crashing the application;
- `Use cursor line` — take the line from the editor cursor position;
- `Find @debug-line` — find the line containing `-- @debug-line` in the editor text;
- `Save` — write the editor text to `hard.lua` next to the exe;
- `Apply & reload` — save the file and recompile the script in the same Lua environment
  (`ScriptReloadFileDebug`): global state `hard_state` and counters are preserved;
- `Disable debug` / `Enable debug` — debug instrumentation toggle button: when debugging is enabled
  it shows `Disable debug` and disables it; when disabled it shows `Enable debug` and enables it
  again without losing the environment;
- `Reload file` — reload the file into the editor;
- snapshot table: line, execution number, hit count and variable values.

At startup `hard.lua` is loaded with capture enabled at the `-- @debug-line` marker, so the
snapshot is visible immediately. If the marker is removed from the script, the application loads
the script without debugging; debugging can be enabled manually by choosing a line and pressing
`Apply & reload`.

A Lua runtime error (for example, `sin(...)` instead of `math.sin(...)`) does not crash the
application: the error text is shown in the main window, and unclosed ImGui windows/stacks are
recovered through Dear ImGui error recovery. Fix the script in the editor and press
`Apply & reload`.

## Files

```
CMakeLists.txt   FetchContent build of DistImgui + enclosing DistImGuiLua + DistImGuiColorTextEdit
main.cpp         host: Runner, plugin loading, main window and debugger window
hard.lua         editable and debuggable Lua script (counter window)
```

## Acknowledgements

- [DistImGuiLua](https://github.com/Murlokotom/DistImGuiLua) — the Lua plugin this example belongs to.
- [DistImGuiColorTextEdit](https://github.com/Murlokotom/DistImGuiColorTextEdit) — the script editor
  plugin used by the debugger window.
- [distimgui](https://github.com/Murlokotom/distimgui) — the host runtime, plugin loader and helper
  library used by this example.
- [LuaJIT](https://github.com/LuaJIT/LuaJIT) — the Lua runtime embedded by DistImGuiLua.
- [Dear ImGui](https://github.com/ocornut/imgui) — the UI library used by the host and plugins.
