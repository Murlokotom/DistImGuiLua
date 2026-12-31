# Simple example

Minimal interactive DistImGuiLua application: runs a short Lua script inside a `distimgui::Runner`
frame. The script draws a window with a float slider and a button; the host draws a small status
window.

Built in STATIC, SHARED and IPLUGIN modes by `examples/CMakeLists.txt` (targets
`lua_example_simple_static`, `lua_example_simple_shared`, `lua_example_simple_iplugin`). The
IPLUGIN executable loads `libdistimgui_lua_iplugin` beside the executable, or the path given as
`argv[1]`.

The harder example, including the Lua script editor and debugger, lives in `examples/hard`.
