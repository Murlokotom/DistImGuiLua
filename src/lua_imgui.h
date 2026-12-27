#pragma once

#include "host/distimgui_ui_tunnel.h"

struct lua_State;

namespace distimgui_lua
{
void RegisterImguiLibrary(lua_State* L, int env_index, const distimgui_ui_tunnel* ui);
bool ImguiApiReady(const distimgui_ui_tunnel* ui);
}  // namespace distimgui_lua
