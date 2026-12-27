// Lua bindings for the basic Dear ImGui API (imgui.h, excluding ImDrawList).
//
// The binding layer talks to the host through distimgui_ui_tunnel in every mode: STATIC/SHARED
// use the host's distimgui_host_ui_tunnel() implementation, IPLUGIN uses host->ui. The two paths
// therefore expose identical geometry and behavior.

#include "lua_imgui.h"

#include "imgui.h"

extern "C"
{
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace
{
const distimgui_ui_tunnel* g_ui = nullptr;

const distimgui_ui_tunnel* Ui(lua_State* L)
{
    if (g_ui == nullptr || g_ui->version < DISTIMGUI_UI_TUNNEL_VERSION)
    {
        luaL_error(L, "imgui API is unavailable");
    }
    return g_ui;
}

int BoolArg(lua_State* L, int index, int default_value = 0)
{
    if (lua_isnoneornil(L, index))
    {
        return default_value;
    }
    return lua_toboolean(L, index) ? 1 : 0;
}

int IntArg(lua_State* L, int index, int default_value = 0)
{
    if (lua_isnoneornil(L, index))
    {
        return default_value;
    }
    return static_cast<int>(luaL_checknumber(L, index));
}

float FloatArg(lua_State* L, int index, float default_value = 0.0f)
{
    if (lua_isnoneornil(L, index))
    {
        return default_value;
    }
    return static_cast<float>(luaL_checknumber(L, index));
}

const char* StringArg(lua_State* L, int index, const char* default_value = "")
{
    if (lua_isnoneornil(L, index))
    {
        return default_value;
    }
    return luaL_checkstring(L, index);
}

std::size_t TableLength(lua_State* L, int index)
{
#if LUA_VERSION_NUM >= 502
    return lua_rawlen(L, index);
#else
    return lua_objlen(L, index);
#endif
}

int ReadVec2(lua_State* L, int index, float* x, float* y)
{
    if (lua_istable(L, index))
    {
        lua_getfield(L, index, "x");
        *x = static_cast<float>(lua_tonumber(L, -1));
        lua_pop(L, 1);
        lua_getfield(L, index, "y");
        *y = static_cast<float>(lua_tonumber(L, -1));
        lua_pop(L, 1);
        if (*x == 0.0f && *y == 0.0f)
        {
            lua_rawgeti(L, index, 1);
            *x = static_cast<float>(lua_tonumber(L, -1));
            lua_pop(L, 1);
            lua_rawgeti(L, index, 2);
            *y = static_cast<float>(lua_tonumber(L, -1));
            lua_pop(L, 1);
        }
        return 1;
    }
    *x = static_cast<float>(luaL_checknumber(L, index));
    *y = static_cast<float>(luaL_checknumber(L, index + 1));
    return 2;
}

int ReadColor(lua_State* L, int index, float* r, float* g, float* b, float* a)
{
    if (lua_istable(L, index))
    {
        lua_getfield(L, index, "r");
        *r = static_cast<float>(lua_tonumber(L, -1));
        lua_pop(L, 1);
        lua_getfield(L, index, "g");
        *g = static_cast<float>(lua_tonumber(L, -1));
        lua_pop(L, 1);
        lua_getfield(L, index, "b");
        *b = static_cast<float>(lua_tonumber(L, -1));
        lua_pop(L, 1);
        lua_getfield(L, index, "a");
        *a = lua_isnil(L, -1) ? 1.0f : static_cast<float>(lua_tonumber(L, -1));
        lua_pop(L, 1);
        return 1;
    }
    *r = static_cast<float>(luaL_checknumber(L, index));
    *g = static_cast<float>(luaL_checknumber(L, index + 1));
    *b = static_cast<float>(luaL_checknumber(L, index + 2));
    if (lua_isnoneornil(L, index + 3))
    {
        *a = 1.0f;
        return 3;
    }
    *a = static_cast<float>(luaL_checknumber(L, index + 3));
    return 4;
}

int LuaText(lua_State* L)
{
    const distimgui_ui_tunnel* ui = Ui(L);
    const char* text = luaL_checkstring(L, 1);
    if (lua_gettop(L) > 1)
    {
        lua_getglobal(L, "string");
        if (lua_istable(L, -1))
        {
            lua_getfield(L, -1, "format");
            lua_remove(L, -2);
            if (lua_isfunction(L, -1))
            {
                lua_insert(L, 1);
                lua_call(L, lua_gettop(L) - 1, 1);
                text = lua_tostring(L, -1);
                if (text == nullptr)
                {
                    text = "";
                }
                ui->text_unformatted(nullptr, text, nullptr);
                return 0;
            }
            lua_pop(L, 1);
        }
        else
        {
            lua_pop(L, 1);
        }
    }
    ui->text_unformatted(nullptr, text, nullptr);
    return 0;
}

int LuaTextUnformatted(lua_State* L)
{
    const distimgui_ui_tunnel* ui = Ui(L);
    size_t length = 0;
    const char* text = luaL_checklstring(L, 1, &length);
    ui->text_unformatted(nullptr, text, text + length);
    return 0;
}

int LuaTextDisabled(lua_State* L)
{
    Ui(L)->text_disabled(nullptr, luaL_checkstring(L, 1));
    return 0;
}

int LuaTextWrapped(lua_State* L)
{
    Ui(L)->text_wrapped(nullptr, luaL_checkstring(L, 1));
    return 0;
}

int LuaTextLink(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->text_link(nullptr, luaL_checkstring(L, 1)) != 0);
    return 1;
}

int LuaSeparatorText(lua_State* L)
{
    Ui(L)->separator_text(nullptr, luaL_checkstring(L, 1));
    return 0;
}

int LuaBegin(lua_State* L)
{
    const char* name = luaL_checkstring(L, 1);
    int flags = IntArg(L, 2, 0);
    lua_pushboolean(L, Ui(L)->begin_window(nullptr, name, flags) != 0);
    return 1;
}

int LuaEnd(lua_State* L)
{
    Ui(L)->end_window(nullptr);
    return 0;
}

int LuaBeginChild(lua_State* L)
{
    const char* title = luaL_checkstring(L, 1);
    float width = FloatArg(L, 2, 0.0f);
    float height = FloatArg(L, 3, 0.0f);
    int child_flags = IntArg(L, 4, 0);
    int window_flags = IntArg(L, 5, 0);
    lua_pushboolean(L, Ui(L)->begin_child(nullptr, title, width, height, child_flags, window_flags) != 0);
    return 1;
}

int LuaEndChild(lua_State* L)
{
    Ui(L)->end_child(nullptr);
    return 0;
}

int LuaBeginPopup(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->begin_popup(nullptr, luaL_checkstring(L, 1), IntArg(L, 2, 0)) != 0);
    return 1;
}

int LuaEndPopup(lua_State* L)
{
    Ui(L)->end_popup(nullptr);
    return 0;
}

int LuaBeginPopupModal(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->begin_popup_modal(nullptr, luaL_checkstring(L, 1), nullptr, IntArg(L, 2, 0)) != 0);
    return 1;
}

int LuaOpenPopup(lua_State* L)
{
    Ui(L)->open_popup(nullptr, luaL_checkstring(L, 1), IntArg(L, 2, 0));
    return 0;
}

int LuaCloseCurrentPopup(lua_State* L)
{
    Ui(L)->close_current_popup(nullptr);
    return 0;
}

int LuaIsPopupOpen(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_popup_open(nullptr, luaL_checkstring(L, 1), IntArg(L, 2, 0)) != 0);
    return 1;
}

int LuaBeginTooltip(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->begin_tooltip(nullptr) != 0);
    return 1;
}

int LuaEndTooltip(lua_State* L)
{
    Ui(L)->end_tooltip(nullptr);
    return 0;
}

int LuaSetTooltip(lua_State* L)
{
    Ui(L)->set_tooltip(nullptr, luaL_checkstring(L, 1));
    return 0;
}

int LuaBeginMainMenuBar(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->begin_main_menu_bar(nullptr) != 0);
    return 1;
}

int LuaEndMainMenuBar(lua_State* L)
{
    Ui(L)->end_main_menu_bar(nullptr);
    return 0;
}

int LuaBeginMenuBar(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->begin_menu_bar(nullptr) != 0);
    return 1;
}

int LuaEndMenuBar(lua_State* L)
{
    Ui(L)->end_menu_bar(nullptr);
    return 0;
}

int LuaBeginMenu(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->begin_menu(nullptr, luaL_checkstring(L, 1)) != 0);
    return 1;
}

int LuaEndMenu(lua_State* L)
{
    Ui(L)->end_menu(nullptr);
    return 0;
}

int LuaMenuItem(lua_State* L)
{
    const char* label = luaL_checkstring(L, 1);
    const char* shortcut = lua_isnoneornil(L, 2) ? nullptr : luaL_checkstring(L, 2);
    int selected = BoolArg(L, 3, 0);
    int enabled = lua_isnoneornil(L, 4) ? 1 : BoolArg(L, 4, 1);
    int bits = Ui(L)->menu_item(nullptr, label, shortcut, selected, enabled);
    lua_pushboolean(L, (bits & 1) != 0);
    lua_pushboolean(L, (bits & 2) != 0);
    return 2;
}

int LuaBeginDisabled(lua_State* L)
{
    Ui(L)->begin_disabled(nullptr, BoolArg(L, 1, 1));
    return 0;
}

int LuaEndDisabled(lua_State* L)
{
    Ui(L)->end_disabled(nullptr);
    return 0;
}

int LuaButton(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->button(nullptr, luaL_checkstring(L, 1), FloatArg(L, 2, 0.0f), FloatArg(L, 3, 0.0f)) != 0);
    return 1;
}

int LuaSmallButton(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->small_button(nullptr, luaL_checkstring(L, 1)) != 0);
    return 1;
}

int LuaInvisibleButton(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->invisible_button(nullptr, luaL_checkstring(L, 1), FloatArg(L, 2, 0.0f), FloatArg(L, 3, 0.0f), IntArg(L, 4, 0)) != 0);
    return 1;
}

int LuaArrowButton(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->arrow_button(nullptr, luaL_checkstring(L, 1), IntArg(L, 2, 0)) != 0);
    return 1;
}

int LuaBullet(lua_State* L)
{
    Ui(L)->bullet(nullptr);
    return 0;
}

int LuaCheckbox(lua_State* L)
{
    const char* label = luaL_checkstring(L, 1);
    int value = BoolArg(L, 2, 0);
    distimgui_int_result r = Ui(L)->checkbox(nullptr, label, value);
    lua_pushboolean(L, r.changed != 0);
    lua_pushboolean(L, r.value != 0);
    return 2;
}

int LuaRadioButton(lua_State* L)
{
    const char* label = luaL_checkstring(L, 1);
    int active = BoolArg(L, 2, 0);
    int clicked = Ui(L)->radio_button(nullptr, label, active);
    lua_pushboolean(L, clicked != 0);
    lua_pushboolean(L, clicked != 0 ? 1 : active);
    return 2;
}

int LuaProgressBar(lua_State* L)
{
    Ui(L)->progress_bar(
        nullptr, FloatArg(L, 1, 0.0f), FloatArg(L, 2, -1.0f), FloatArg(L, 3, 0.0f), lua_isnoneornil(L, 4) ? nullptr : luaL_checkstring(L, 4));
    return 0;
}

int LuaInputText(lua_State* L)
{
    const distimgui_ui_tunnel* ui = Ui(L);
    const char* label = luaL_checkstring(L, 1);
    const char* value = StringArg(L, 2, "");
    int flags = IntArg(L, 3, 0);
    int changed = ui->input_text(nullptr, label, value, flags);
    uint32_t length = 0;
    const char* result = ui->input_text_result(nullptr, &length);
    lua_pushboolean(L, changed != 0);
    lua_pushlstring(L, result != nullptr ? result : "", length);
    return 2;
}

int LuaInputTextWithHint(lua_State* L)
{
    const distimgui_ui_tunnel* ui = Ui(L);
    const char* label = luaL_checkstring(L, 1);
    const char* hint = luaL_checkstring(L, 2);
    const char* value = StringArg(L, 3, "");
    int flags = IntArg(L, 4, 0);
    int changed = ui->input_text_with_hint(nullptr, label, hint, value, flags);
    uint32_t length = 0;
    const char* result = ui->input_text_result(nullptr, &length);
    lua_pushboolean(L, changed != 0);
    lua_pushlstring(L, result != nullptr ? result : "", length);
    return 2;
}

int LuaInputTextMultiline(lua_State* L)
{
    const distimgui_ui_tunnel* ui = Ui(L);
    const char* label = luaL_checkstring(L, 1);
    const char* value = StringArg(L, 2, "");
    float width = FloatArg(L, 3, 0.0f);
    float height = FloatArg(L, 4, 0.0f);
    int flags = IntArg(L, 5, 0);
    int changed = ui->input_text_multiline(nullptr, label, value, width, height, flags);
    uint32_t length = 0;
    const char* result = ui->input_text_result(nullptr, &length);
    lua_pushboolean(L, changed != 0);
    lua_pushlstring(L, result != nullptr ? result : "", length);
    return 2;
}

int LuaInputFloat(lua_State* L)
{
    distimgui_float_result r = Ui(L)->input_float(nullptr,
                                                  luaL_checkstring(L, 1),
                                                  FloatArg(L, 2, 0.0f),
                                                  FloatArg(L, 3, 0.0f),
                                                  FloatArg(L, 4, 0.0f),
                                                  lua_isnoneornil(L, 5) ? nullptr : luaL_checkstring(L, 5),
                                                  IntArg(L, 6, 0));
    lua_pushboolean(L, r.changed != 0);
    lua_pushnumber(L, r.value);
    return 2;
}

int LuaInputInt(lua_State* L)
{
    distimgui_int_result r = Ui(L)->input_int(nullptr, luaL_checkstring(L, 1), IntArg(L, 2, 0), IntArg(L, 3, 1), IntArg(L, 4, 10), IntArg(L, 5, 0));
    lua_pushboolean(L, r.changed != 0);
    lua_pushinteger(L, r.value);
    return 2;
}

int LuaInputFloatN(lua_State* L)
{
    const char* label = luaL_checkstring(L, 1);
    int components = IntArg(L, 2, 2);
    float values[4] = {FloatArg(L, 3, 0.0f), FloatArg(L, 4, 0.0f), FloatArg(L, 5, 0.0f), FloatArg(L, 6, 0.0f)};
    distimgui_float4_result r = Ui(L)->input_float_n(nullptr,
                                                     label,
                                                     components,
                                                     values[0],
                                                     values[1],
                                                     values[2],
                                                     values[3],
                                                     FloatArg(L, 7, 0.0f),
                                                     FloatArg(L, 8, 0.0f),
                                                     lua_isnoneornil(L, 9) ? nullptr : luaL_checkstring(L, 9),
                                                     IntArg(L, 10, 0));
    lua_pushboolean(L, r.changed != 0);
    for (int i = 0; i < components && i < 4; i++)
    {
        lua_pushnumber(L, r.value[i]);
    }
    return 1 + (components < 4 ? components : 4);
}

int LuaDragFloatN(lua_State* L)
{
    const char* label = luaL_checkstring(L, 1);
    int components = IntArg(L, 2, 1);
    float values[4] = {FloatArg(L, 3, 0.0f), FloatArg(L, 4, 0.0f), FloatArg(L, 5, 0.0f), FloatArg(L, 6, 0.0f)};
    distimgui_float4_result r = Ui(L)->drag_float_n(nullptr,
                                                    label,
                                                    components,
                                                    values[0],
                                                    values[1],
                                                    values[2],
                                                    values[3],
                                                    FloatArg(L, 7, 1.0f),
                                                    FloatArg(L, 8, 0.0f),
                                                    FloatArg(L, 9, 0.0f),
                                                    lua_isnoneornil(L, 10) ? nullptr : luaL_checkstring(L, 10),
                                                    IntArg(L, 11, 0));
    lua_pushboolean(L, r.changed != 0);
    for (int i = 0; i < components && i < 4; i++)
    {
        lua_pushnumber(L, r.value[i]);
    }
    return 1 + (components < 4 ? components : 4);
}

int LuaDragFloat(lua_State* L)
{
    distimgui_float4_result r = Ui(L)->drag_float_n(nullptr,
                                                    luaL_checkstring(L, 1),
                                                    1,
                                                    FloatArg(L, 2, 0.0f),
                                                    0.0f,
                                                    0.0f,
                                                    0.0f,
                                                    FloatArg(L, 3, 1.0f),
                                                    FloatArg(L, 4, 0.0f),
                                                    FloatArg(L, 5, 0.0f),
                                                    lua_isnoneornil(L, 6) ? nullptr : luaL_checkstring(L, 6),
                                                    IntArg(L, 7, 0));
    lua_pushboolean(L, r.changed != 0);
    lua_pushnumber(L, r.value[0]);
    return 2;
}

int LuaDragInt(lua_State* L)
{
    distimgui_int_result r = Ui(L)->drag_int(nullptr,
                                             luaL_checkstring(L, 1),
                                             IntArg(L, 2, 0),
                                             FloatArg(L, 3, 1.0f),
                                             IntArg(L, 4, 0),
                                             IntArg(L, 5, 0),
                                             lua_isnoneornil(L, 6) ? nullptr : luaL_checkstring(L, 6),
                                             IntArg(L, 7, 0));
    lua_pushboolean(L, r.changed != 0);
    lua_pushinteger(L, r.value);
    return 2;
}

int LuaSliderFloat(lua_State* L)
{
    distimgui_float_result r = Ui(L)->slider_float(nullptr,
                                                   luaL_checkstring(L, 1),
                                                   FloatArg(L, 2, 0.0f),
                                                   FloatArg(L, 3, 0.0f),
                                                   FloatArg(L, 4, 1.0f),
                                                   lua_isnoneornil(L, 5) ? nullptr : luaL_checkstring(L, 5),
                                                   IntArg(L, 6, 0));
    lua_pushboolean(L, r.changed != 0);
    lua_pushnumber(L, r.value);
    return 2;
}

int LuaSliderInt(lua_State* L)
{
    distimgui_int_result r = Ui(L)->slider_int(nullptr,
                                               luaL_checkstring(L, 1),
                                               IntArg(L, 2, 0),
                                               IntArg(L, 3, 0),
                                               IntArg(L, 4, 100),
                                               lua_isnoneornil(L, 5) ? nullptr : luaL_checkstring(L, 5),
                                               IntArg(L, 6, 0));
    lua_pushboolean(L, r.changed != 0);
    lua_pushinteger(L, r.value);
    return 2;
}

int LuaSliderFloatN(lua_State* L)
{
    const char* label = luaL_checkstring(L, 1);
    int components = IntArg(L, 2, 2);
    float values[4] = {FloatArg(L, 3, 0.0f), FloatArg(L, 4, 0.0f), FloatArg(L, 5, 0.0f), FloatArg(L, 6, 0.0f)};
    distimgui_float4_result r = Ui(L)->slider_float_n(nullptr,
                                                      label,
                                                      components,
                                                      values[0],
                                                      values[1],
                                                      values[2],
                                                      values[3],
                                                      FloatArg(L, 7, 0.0f),
                                                      FloatArg(L, 8, 1.0f),
                                                      lua_isnoneornil(L, 9) ? nullptr : luaL_checkstring(L, 9),
                                                      IntArg(L, 10, 0));
    lua_pushboolean(L, r.changed != 0);
    for (int i = 0; i < components && i < 4; i++)
    {
        lua_pushnumber(L, r.value[i]);
    }
    return 1 + (components < 4 ? components : 4);
}

int LuaCombo(lua_State* L)
{
    const distimgui_ui_tunnel* ui = Ui(L);
    const char* label = luaL_checkstring(L, 1);
    int current = IntArg(L, 2, 0);
    if (!lua_istable(L, 3))
    {
        luaL_error(L, "Combo: items must be a table of strings");
    }
    int count = static_cast<int>(TableLength(L, 3));
    if (current < 0 || current >= count)
    {
        current = 0;
    }
    const char* preview = "";
    std::string preview_storage;
    if (count > 0)
    {
        lua_rawgeti(L, 3, current + 1);
        preview_storage = lua_tostring(L, -1) != nullptr ? lua_tostring(L, -1) : "";
        lua_pop(L, 1);
        preview = preview_storage.c_str();
    }
    int flags = IntArg(L, 4, 0);
    bool changed = false;
    int selected = current;
    if (ui->begin_combo(nullptr, label, preview, flags))
    {
        for (int i = 0; i < count; i++)
        {
            lua_rawgeti(L, 3, i + 1);
            const char* item = lua_tostring(L, -1) != nullptr ? lua_tostring(L, -1) : "";
            bool is_selected = (i == current);
            if (ui->selectable(nullptr, item, is_selected ? 1 : 0, 0, 0.0f, 0.0f) && i != current)
            {
                selected = i;
                changed = true;
            }
            lua_pop(L, 1);
        }
        ui->end_combo(nullptr);
    }
    lua_pushboolean(L, changed);
    lua_pushinteger(L, selected);
    return 2;
}

int LuaBeginCombo(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->begin_combo(nullptr, luaL_checkstring(L, 1), StringArg(L, 2, ""), IntArg(L, 3, 0)) != 0);
    return 1;
}

int LuaEndCombo(lua_State* L)
{
    Ui(L)->end_combo(nullptr);
    return 0;
}

int LuaSelectable(lua_State* L)
{
    const char* label = luaL_checkstring(L, 1);
    int selected = BoolArg(L, 2, 0);
    int flags = IntArg(L, 3, 0);
    float width = FloatArg(L, 4, 0.0f);
    float height = FloatArg(L, 5, 0.0f);
    int clicked = Ui(L)->selectable(nullptr, label, selected, flags, width, height);
    lua_pushboolean(L, clicked != 0);
    lua_pushboolean(L, clicked != 0 ? 1 : selected);
    return 2;
}

int LuaCollapsingHeader(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->collapsing_header(nullptr, luaL_checkstring(L, 1), IntArg(L, 2, 0)) != 0);
    return 1;
}

int LuaTreeNode(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->tree_node_ex(nullptr, luaL_checkstring(L, 1), IntArg(L, 2, 0)) != 0);
    return 1;
}

int LuaTreePop(lua_State* L)
{
    Ui(L)->tree_pop(nullptr);
    return 0;
}

int LuaSetNextItemOpen(lua_State* L)
{
    Ui(L)->set_next_item_open(nullptr, BoolArg(L, 1, 0), IntArg(L, 2, 0));
    return 0;
}

int LuaSetNextItemAllowOverlap(lua_State* L)
{
    Ui(L)->set_next_item_allow_overlap(nullptr);
    return 0;
}

int LuaSetNextItemWidth(lua_State* L)
{
    Ui(L)->set_next_item_width(nullptr, FloatArg(L, 1, 0.0f));
    return 0;
}

int LuaPushItemWidth(lua_State* L)
{
    Ui(L)->push_item_width(nullptr, FloatArg(L, 1, 0.0f));
    return 0;
}

int LuaPopItemWidth(lua_State* L)
{
    Ui(L)->pop_item_width(nullptr);
    return 0;
}

int LuaCalcItemWidth(lua_State* L)
{
    lua_pushnumber(L, Ui(L)->calc_item_width(nullptr));
    return 1;
}

int LuaPushTextWrapPos(lua_State* L)
{
    Ui(L)->push_text_wrap_pos(nullptr, FloatArg(L, 1, 0.0f));
    return 0;
}

int LuaPopTextWrapPos(lua_State* L)
{
    Ui(L)->pop_text_wrap_pos(nullptr);
    return 0;
}

int LuaBeginListBox(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->begin_list_box(nullptr, luaL_checkstring(L, 1), FloatArg(L, 2, 0.0f), FloatArg(L, 3, 0.0f)) != 0);
    return 1;
}

int LuaEndListBox(lua_State* L)
{
    Ui(L)->end_list_box(nullptr);
    return 0;
}

int LuaColorEdit4(lua_State* L)
{
    float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;
    const int consumed = ReadColor(L, 2, &r, &g, &b, &a);
    distimgui_color_rgba col = {r, g, b, a};
    distimgui_color_rgba out = Ui(L)->color_edit4(nullptr, luaL_checkstring(L, 1), col, IntArg(L, 2 + consumed, 0));
    bool changed = out.r != r || out.g != g || out.b != b || out.a != a;
    lua_pushboolean(L, changed);
    lua_pushnumber(L, out.r);
    lua_pushnumber(L, out.g);
    lua_pushnumber(L, out.b);
    lua_pushnumber(L, out.a);
    return 5;
}

int LuaColorEdit3(lua_State* L)
{
    float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;
    const int consumed = ReadColor(L, 2, &r, &g, &b, &a);
    distimgui_color_rgba col = {r, g, b, a};
    distimgui_color_rgba out = Ui(L)->color_edit3(nullptr, luaL_checkstring(L, 1), col, IntArg(L, 2 + consumed, 0));
    bool changed = out.r != r || out.g != g || out.b != b;
    lua_pushboolean(L, changed);
    lua_pushnumber(L, out.r);
    lua_pushnumber(L, out.g);
    lua_pushnumber(L, out.b);
    return 4;
}

int LuaColorPicker4(lua_State* L)
{
    float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;
    const int consumed = ReadColor(L, 2, &r, &g, &b, &a);
    distimgui_color_rgba col = {r, g, b, a};
    distimgui_color_rgba out = Ui(L)->color_picker4(nullptr, luaL_checkstring(L, 1), col, IntArg(L, 2 + consumed, 0), col, 0);
    lua_pushboolean(L, out.r != r || out.g != g || out.b != b || out.a != a);
    lua_pushnumber(L, out.r);
    lua_pushnumber(L, out.g);
    lua_pushnumber(L, out.b);
    lua_pushnumber(L, out.a);
    return 5;
}

int LuaBeginTable(lua_State* L)
{
    const char* str_id = luaL_checkstring(L, 1);
    int columns = IntArg(L, 2, 1);
    int flags = IntArg(L, 3, 0);
    float outer_w = FloatArg(L, 4, 0.0f);
    float outer_h = FloatArg(L, 5, 0.0f);
    float inner_width = FloatArg(L, 6, 0.0f);
    lua_pushboolean(L, Ui(L)->begin_table(nullptr, str_id, columns, flags, outer_w, outer_h, inner_width) != 0);
    return 1;
}

int LuaEndTable(lua_State* L)
{
    Ui(L)->end_table(nullptr);
    return 0;
}

int LuaTableNextRow(lua_State* L)
{
    Ui(L)->table_next_row(nullptr, IntArg(L, 1, 0), FloatArg(L, 2, 0.0f));
    return 0;
}

int LuaTableNextColumn(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->table_next_column(nullptr) != 0);
    return 1;
}

int LuaTableSetColumnIndex(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->table_set_column_index(nullptr, IntArg(L, 1, 0)) != 0);
    return 1;
}

int LuaTableGetColumnName(lua_State* L)
{
    const char* name = Ui(L)->table_get_column_name(nullptr, IntArg(L, 1, -1));
    lua_pushstring(L, name != nullptr ? name : "");
    return 1;
}

int LuaTableSetupColumn(lua_State* L)
{
    Ui(L)->table_setup_column(nullptr, luaL_checkstring(L, 1), IntArg(L, 2, 0), FloatArg(L, 3, 0.0f), static_cast<uint32_t>(IntArg(L, 4, 0)));
    return 0;
}

int LuaTableSetupScrollFreeze(lua_State* L)
{
    Ui(L)->table_setup_scroll_freeze(nullptr, IntArg(L, 1, 0), IntArg(L, 2, 0));
    return 0;
}

int LuaTableHeadersRow(lua_State* L)
{
    Ui(L)->table_headers_row(nullptr);
    return 0;
}

int LuaTableHeader(lua_State* L)
{
    Ui(L)->table_header(nullptr, luaL_checkstring(L, 1));
    return 0;
}

int LuaTableGetColumnCount(lua_State* L)
{
    lua_pushinteger(L, Ui(L)->table_get_column_count(nullptr));
    return 1;
}

int LuaTableGetColumnIndex(lua_State* L)
{
    lua_pushinteger(L, Ui(L)->table_get_column_index(nullptr));
    return 1;
}

int LuaTableGetRowIndex(lua_State* L)
{
    lua_pushinteger(L, Ui(L)->table_get_row_index(nullptr));
    return 1;
}

int LuaTableGetColumnFlags(lua_State* L)
{
    lua_pushinteger(L, Ui(L)->table_get_column_flags(nullptr, IntArg(L, 1, -1)));
    return 1;
}

int LuaTableSetColumnEnabled(lua_State* L)
{
    Ui(L)->table_set_column_enabled(nullptr, IntArg(L, 1, 0), BoolArg(L, 2, 1));
    return 0;
}

int LuaTableSetBgColor(lua_State* L)
{
    Ui(L)->table_set_bg_color(nullptr, IntArg(L, 1, 0), static_cast<uint32_t>(IntArg(L, 2, 0)), IntArg(L, 3, -1));
    return 0;
}

int LuaTableAngledHeadersRow(lua_State* L)
{
    Ui(L)->table_angled_headers_row(nullptr);
    return 0;
}

int LuaPushID(lua_State* L)
{
    if (lua_isstring(L, 1) && !lua_isnumber(L, 1))
    {
        Ui(L)->push_id_str(nullptr, luaL_checkstring(L, 1));
    }
    else
    {
        Ui(L)->push_id(nullptr, IntArg(L, 1, 0));
    }
    return 0;
}

int LuaPopID(lua_State* L)
{
    Ui(L)->pop_id(nullptr);
    return 0;
}

int LuaPushStyleColor(lua_State* L)
{
    int idx = IntArg(L, 1, 0);
    if (lua_gettop(L) == 2 && lua_isnumber(L, 2))
    {
        Ui(L)->push_style_color_u32(nullptr, idx, static_cast<uint32_t>(luaL_checknumber(L, 2)));
    }
    else
    {
        float r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;
        ReadColor(L, 2, &r, &g, &b, &a);
        Ui(L)->push_style_color_vec4(nullptr, idx, r, g, b, a);
    }
    return 0;
}

int LuaPopStyleColor(lua_State* L)
{
    Ui(L)->pop_style_color(nullptr, IntArg(L, 1, 1));
    return 0;
}

int LuaPushStyleVar(lua_State* L)
{
    int idx = IntArg(L, 1, 0);
    if (lua_istable(L, 2) || (lua_gettop(L) >= 3 && lua_isnumber(L, 2) && lua_isnumber(L, 3)))
    {
        float x = 0.0f, y = 0.0f;
        ReadVec2(L, 2, &x, &y);
        Ui(L)->push_style_var_vec2(nullptr, idx, x, y);
    }
    else
    {
        Ui(L)->push_style_var_float(nullptr, idx, FloatArg(L, 2, 0.0f));
    }
    return 0;
}

int LuaPushStyleVarX(lua_State* L)
{
    Ui(L)->push_style_var_x(nullptr, IntArg(L, 1, 0), FloatArg(L, 2, 0.0f));
    return 0;
}

int LuaPushStyleVarY(lua_State* L)
{
    Ui(L)->push_style_var_y(nullptr, IntArg(L, 1, 0), FloatArg(L, 2, 0.0f));
    return 0;
}

int LuaPopStyleVar(lua_State* L)
{
    Ui(L)->pop_style_var(nullptr, IntArg(L, 1, 1));
    return 0;
}

int LuaSameLine(lua_State* L)
{
    Ui(L)->same_line(nullptr, FloatArg(L, 1, 0.0f), FloatArg(L, 2, -1.0f));
    return 0;
}

int LuaNewLine(lua_State* L)
{
    Ui(L)->new_line(nullptr);
    return 0;
}

int LuaSpacing(lua_State* L)
{
    Ui(L)->spacing(nullptr);
    return 0;
}

int LuaSeparator(lua_State* L)
{
    Ui(L)->separator(nullptr);
    return 0;
}

int LuaDummy(lua_State* L)
{
    float x = 0.0f, y = 0.0f;
    ReadVec2(L, 1, &x, &y);
    Ui(L)->dummy(nullptr, x, y);
    return 0;
}

int LuaIndent(lua_State* L)
{
    Ui(L)->indent(nullptr, FloatArg(L, 1, 0.0f));
    return 0;
}

int LuaUnindent(lua_State* L)
{
    Ui(L)->unindent(nullptr, FloatArg(L, 1, 0.0f));
    return 0;
}

int LuaBeginGroup(lua_State* L)
{
    Ui(L)->begin_group(nullptr);
    return 0;
}

int LuaEndGroup(lua_State* L)
{
    Ui(L)->end_group(nullptr);
    return 0;
}

int LuaAlignTextToFramePadding(lua_State* L)
{
    Ui(L)->align_text_to_frame_padding(nullptr);
    return 0;
}

int LuaSetCursorPos(lua_State* L)
{
    float x = 0.0f, y = 0.0f;
    ReadVec2(L, 1, &x, &y);
    Ui(L)->set_cursor_pos(nullptr, x, y);
    return 0;
}

int LuaSetCursorPosX(lua_State* L)
{
    Ui(L)->set_cursor_pos_x(nullptr, FloatArg(L, 1, 0.0f));
    return 0;
}

int LuaSetCursorPosY(lua_State* L)
{
    Ui(L)->set_cursor_pos_y(nullptr, FloatArg(L, 1, 0.0f));
    return 0;
}

int LuaSetCursorScreenPos(lua_State* L)
{
    float x = 0.0f, y = 0.0f;
    ReadVec2(L, 1, &x, &y);
    Ui(L)->set_cursor_screen_pos(nullptr, x, y);
    return 0;
}

int LuaSetNextWindowPos(lua_State* L)
{
    float x = 0.0f, y = 0.0f;
    int used = ReadVec2(L, 1, &x, &y);
    int cond = IntArg(L, 1 + used, 0);
    float px = FloatArg(L, 2 + used, 0.0f);
    float py = FloatArg(L, 3 + used, 0.0f);
    Ui(L)->set_next_window_pos(nullptr, x, y, cond, px, py);
    return 0;
}

int LuaSetNextWindowSize(lua_State* L)
{
    float x = 0.0f, y = 0.0f;
    int used = ReadVec2(L, 1, &x, &y);
    Ui(L)->set_next_window_size(nullptr, x, y, IntArg(L, 1 + used, 0));
    return 0;
}

int LuaSetNextWindowContentSize(lua_State* L)
{
    float x = 0.0f, y = 0.0f;
    ReadVec2(L, 1, &x, &y);
    Ui(L)->set_next_window_content_size(nullptr, x, y);
    return 0;
}

int LuaSetNextWindowFocus(lua_State* L)
{
    Ui(L)->set_next_window_focus(nullptr);
    return 0;
}

int LuaSetNextWindowBgAlpha(lua_State* L)
{
    Ui(L)->set_next_window_bg_alpha(nullptr, FloatArg(L, 1, 0.0f));
    return 0;
}

int LuaSetNextWindowCollapsed(lua_State* L)
{
    Ui(L)->set_next_window_collapsed(nullptr, BoolArg(L, 1, 0), IntArg(L, 2, 0));
    return 0;
}

int LuaSetScrollX(lua_State* L)
{
    Ui(L)->set_scroll_x(nullptr, FloatArg(L, 1, 0.0f));
    return 0;
}

int LuaSetScrollY(lua_State* L)
{
    Ui(L)->set_scroll_y(nullptr, FloatArg(L, 1, 0.0f));
    return 0;
}

int LuaSetScrollHereY(lua_State* L)
{
    Ui(L)->set_scroll_here_y(nullptr, FloatArg(L, 1, 0.5f));
    return 0;
}

int LuaSetScrollHereX(lua_State* L)
{
    (void)L;
    luaL_error(L, "SetScrollHereX is not available through the UI tunnel");
    return 0;
}

int LuaSetScrollFromPosX(lua_State* L)
{
    Ui(L)->set_scroll_from_pos_x(nullptr, FloatArg(L, 1, 0.0f), FloatArg(L, 2, 0.5f));
    return 0;
}

int LuaSetScrollFromPosY(lua_State* L)
{
    Ui(L)->set_scroll_from_pos_y(nullptr, FloatArg(L, 1, 0.0f), FloatArg(L, 2, 0.5f));
    return 0;
}

int LuaSetNextWindowScroll(lua_State* L)
{
    float x = 0.0f, y = 0.0f;
    ReadVec2(L, 1, &x, &y);
    Ui(L)->set_next_window_scroll(nullptr, x, y);
    return 0;
}

int LuaIsItemEdited(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_item_edited(nullptr) != 0);
    return 1;
}

int LuaIsItemActivated(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_item_activated(nullptr) != 0);
    return 1;
}

int LuaIsItemDeactivatedAfterEdit(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_item_deactivated_after_edit(nullptr) != 0);
    return 1;
}

int LuaGetKeyPressedAmount(lua_State* L)
{
    lua_pushinteger(L, Ui(L)->get_key_pressed_amount(nullptr, IntArg(L, 1, 0), FloatArg(L, 2, 1.0f), FloatArg(L, 3, 0.05f)));
    return 1;
}

int LuaPlotLines(lua_State* L)
{
    const char* label = luaL_checkstring(L, 1);
    if (!lua_istable(L, 2))
    {
        luaL_error(L, "PlotLines: values must be a table");
    }
    const int count = static_cast<int>(TableLength(L, 2));
    std::vector<float> values;
    values.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; i++)
    {
        lua_rawgeti(L, 2, i + 1);
        values.push_back(static_cast<float>(lua_tonumber(L, -1)));
        lua_pop(L, 1);
    }
    Ui(L)->plot_lines(nullptr,
                      label,
                      values.empty() ? nullptr : values.data(),
                      count,
                      IntArg(L, 3, 0),
                      lua_isnoneornil(L, 4) ? nullptr : luaL_checkstring(L, 4),
                      FloatArg(L, 5, 0.0f),
                      FloatArg(L, 6, 1.0f),
                      FloatArg(L, 7, -1.0f),
                      FloatArg(L, 8, 0.0f));
    return 0;
}

int LuaPlotHistogram(lua_State* L)
{
    const char* label = luaL_checkstring(L, 1);
    if (!lua_istable(L, 2))
    {
        luaL_error(L, "PlotHistogram: values must be a table");
    }
    const int count = static_cast<int>(TableLength(L, 2));
    std::vector<float> values;
    values.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; i++)
    {
        lua_rawgeti(L, 2, i + 1);
        values.push_back(static_cast<float>(lua_tonumber(L, -1)));
        lua_pop(L, 1);
    }
    Ui(L)->plot_histogram(nullptr,
                          label,
                          values.empty() ? nullptr : values.data(),
                          count,
                          IntArg(L, 3, 0),
                          lua_isnoneornil(L, 4) ? nullptr : luaL_checkstring(L, 4),
                          FloatArg(L, 5, 0.0f),
                          FloatArg(L, 6, 1.0f),
                          FloatArg(L, 7, -1.0f),
                          FloatArg(L, 8, 0.0f));
    return 0;
}

int LuaGetCursorPos(lua_State* L)
{
    float x = 0.0f, y = 0.0f;
    Ui(L)->get_cursor_pos(nullptr, &x, &y);
    lua_pushnumber(L, x);
    lua_pushnumber(L, y);
    return 2;
}

int LuaGetCursorPosX(lua_State* L)
{
    lua_pushnumber(L, Ui(L)->get_cursor_pos_x(nullptr));
    return 1;
}

int LuaGetCursorPosY(lua_State* L)
{
    lua_pushnumber(L, Ui(L)->get_cursor_pos_y(nullptr));
    return 1;
}

int LuaGetCursorScreenPos(lua_State* L)
{
    float x = 0.0f, y = 0.0f;
    Ui(L)->get_cursor_screen_pos(nullptr, &x, &y);
    lua_pushnumber(L, x);
    lua_pushnumber(L, y);
    return 2;
}

int LuaGetContentRegionAvail(lua_State* L)
{
    float x = 0.0f, y = 0.0f;
    Ui(L)->get_content_region_avail(nullptr, &x, &y);
    lua_pushnumber(L, x);
    lua_pushnumber(L, y);
    return 2;
}

int LuaGetWindowPos(lua_State* L)
{
    float x = 0.0f, y = 0.0f;
    Ui(L)->get_window_pos(nullptr, &x, &y);
    lua_pushnumber(L, x);
    lua_pushnumber(L, y);
    return 2;
}

int LuaGetWindowSize(lua_State* L)
{
    float x = 0.0f, y = 0.0f;
    Ui(L)->get_window_size(nullptr, &x, &y);
    lua_pushnumber(L, x);
    lua_pushnumber(L, y);
    return 2;
}

int LuaGetWindowWidth(lua_State* L)
{
    lua_pushnumber(L, Ui(L)->get_window_width(nullptr));
    return 1;
}

int LuaGetWindowHeight(lua_State* L)
{
    lua_pushnumber(L, Ui(L)->get_window_height(nullptr));
    return 1;
}

int LuaGetScrollX(lua_State* L)
{
    lua_pushnumber(L, Ui(L)->get_scroll_x(nullptr));
    return 1;
}

int LuaGetScrollY(lua_State* L)
{
    lua_pushnumber(L, Ui(L)->get_scroll_y(nullptr));
    return 1;
}

int LuaGetScrollMaxY(lua_State* L)
{
    lua_pushnumber(L, Ui(L)->get_scroll_max_y(nullptr));
    return 1;
}

int LuaGetFrameHeight(lua_State* L)
{
    lua_pushnumber(L, Ui(L)->get_frame_height(nullptr));
    return 1;
}

int LuaGetFrameHeightWithSpacing(lua_State* L)
{
    lua_pushnumber(L, Ui(L)->get_frame_height_with_spacing(nullptr));
    return 1;
}

int LuaGetTextLineHeight(lua_State* L)
{
    lua_pushnumber(L, Ui(L)->get_text_line_height(nullptr));
    return 1;
}

int LuaGetTextLineHeightWithSpacing(lua_State* L)
{
    lua_pushnumber(L, Ui(L)->get_text_line_height_with_spacing(nullptr));
    return 1;
}

int LuaGetFontSize(lua_State* L)
{
    lua_pushnumber(L, Ui(L)->get_font_size(nullptr));
    return 1;
}

int LuaGetTime(lua_State* L)
{
    lua_pushnumber(L, Ui(L)->get_time(nullptr));
    return 1;
}

int LuaGetFrameCount(lua_State* L)
{
    lua_pushinteger(L, Ui(L)->get_frame_count(nullptr));
    return 1;
}

int LuaCalcTextSize(lua_State* L)
{
    size_t length = 0;
    const char* text = luaL_checklstring(L, 1, &length);
    float width = 0.0f, height = 0.0f;
    Ui(L)->calc_text_size(nullptr, text, text + length, 0, FloatArg(L, 2, 0.0f), &width, &height);
    lua_pushnumber(L, width);
    lua_pushnumber(L, height);
    return 2;
}

int LuaGetColorU32(lua_State* L)
{
    int idx = IntArg(L, 1, 0);
    float alpha = FloatArg(L, 2, 1.0f);
    lua_pushinteger(L, static_cast<lua_Integer>(Ui(L)->get_color_u32_idx(nullptr, idx, alpha)));
    return 1;
}

int LuaGetStyleColorVec4(lua_State* L)
{
    distimgui_color_rgba c = Ui(L)->get_style_color_vec4(nullptr, IntArg(L, 1, 0));
    lua_pushnumber(L, c.r);
    lua_pushnumber(L, c.g);
    lua_pushnumber(L, c.b);
    lua_pushnumber(L, c.a);
    return 4;
}

int LuaIsItemHovered(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_item_hovered(nullptr, IntArg(L, 1, 0)) != 0);
    return 1;
}

int LuaIsItemActive(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_item_active(nullptr) != 0);
    return 1;
}

int LuaIsItemClicked(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_item_clicked(nullptr, IntArg(L, 1, 0)) != 0);
    return 1;
}

int LuaIsItemVisible(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_item_visible(nullptr) != 0);
    return 1;
}

int LuaIsItemDeactivated(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_item_deactivated(nullptr) != 0);
    return 1;
}

int LuaIsItemFocused(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_item_focused(nullptr) != 0);
    return 1;
}

int LuaIsAnyItemActive(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_any_item_active(nullptr) != 0);
    return 1;
}

int LuaIsAnyItemHovered(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_any_item_hovered(nullptr) != 0);
    return 1;
}

int LuaIsWindowAppearing(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_window_appearing(nullptr) != 0);
    return 1;
}

int LuaIsWindowFocused(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_window_focused(nullptr, IntArg(L, 1, 0)) != 0);
    return 1;
}

int LuaIsWindowHovered(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_window_hovered(nullptr, IntArg(L, 1, 0)) != 0);
    return 1;
}

int LuaIsMouseDown(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_mouse_down(nullptr, IntArg(L, 1, 0)) != 0);
    return 1;
}

int LuaIsMouseClicked(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_mouse_clicked(nullptr, IntArg(L, 1, 0), BoolArg(L, 2, 0)) != 0);
    return 1;
}

int LuaIsMouseDoubleClicked(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_mouse_double_clicked(nullptr, IntArg(L, 1, 0)) != 0);
    return 1;
}

int LuaIsMouseReleased(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_mouse_released(nullptr, IntArg(L, 1, 0)) != 0);
    return 1;
}

int LuaIsMouseDragging(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_mouse_dragging(nullptr, IntArg(L, 1, 0), FloatArg(L, 2, -1.0f)) != 0);
    return 1;
}

int LuaIsMouseHoveringRect(lua_State* L)
{
    float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
    if (lua_istable(L, 1) && lua_istable(L, 2))
    {
        ReadVec2(L, 1, &x0, &y0);
        ReadVec2(L, 2, &x1, &y1);
        lua_pushboolean(L, Ui(L)->is_mouse_hovering_rect(nullptr, x0, y0, x1, y1, BoolArg(L, 3, 1)) != 0);
    }
    else
    {
        x0 = FloatArg(L, 1, 0.0f);
        y0 = FloatArg(L, 2, 0.0f);
        x1 = FloatArg(L, 3, 0.0f);
        y1 = FloatArg(L, 4, 0.0f);
        lua_pushboolean(L, Ui(L)->is_mouse_hovering_rect(nullptr, x0, y0, x1, y1, BoolArg(L, 5, 1)) != 0);
    }
    return 1;
}

int LuaGetMousePos(lua_State* L)
{
    float x = 0.0f, y = 0.0f;
    Ui(L)->get_mouse_pos(nullptr, &x, &y);
    lua_pushnumber(L, x);
    lua_pushnumber(L, y);
    return 2;
}

int LuaGetMouseDragDelta(lua_State* L)
{
    float x = 0.0f, y = 0.0f;
    Ui(L)->get_mouse_drag_delta(nullptr, IntArg(L, 1, 0), FloatArg(L, 2, -1.0f), &x, &y);
    lua_pushnumber(L, x);
    lua_pushnumber(L, y);
    return 2;
}

int LuaResetMouseDragDelta(lua_State* L)
{
    Ui(L)->reset_mouse_drag_delta(nullptr, IntArg(L, 1, 0));
    return 0;
}

int LuaIsKeyDown(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_key_down(nullptr, IntArg(L, 1, 0)) != 0);
    return 1;
}

int LuaIsKeyPressed(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_key_pressed(nullptr, IntArg(L, 1, 0), BoolArg(L, 2, 0)) != 0);
    return 1;
}

int LuaIsKeyChordPressed(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->is_key_chord_pressed(nullptr, IntArg(L, 1, 0)) != 0);
    return 1;
}

int LuaShortcut(lua_State* L)
{
    lua_pushboolean(L, Ui(L)->shortcut(nullptr, IntArg(L, 1, 0), IntArg(L, 2, 0)) != 0);
    return 1;
}

int LuaGetItemRectMin(lua_State* L)
{
    float x = 0.0f, y = 0.0f;
    Ui(L)->get_item_rect_min(nullptr, &x, &y);
    lua_pushnumber(L, x);
    lua_pushnumber(L, y);
    return 2;
}

int LuaGetItemRectMax(lua_State* L)
{
    float x = 0.0f, y = 0.0f;
    Ui(L)->get_item_rect_max(nullptr, &x, &y);
    lua_pushnumber(L, x);
    lua_pushnumber(L, y);
    return 2;
}

int LuaGetItemRectSize(lua_State* L)
{
    float x = 0.0f, y = 0.0f;
    Ui(L)->get_item_rect_size(nullptr, &x, &y);
    lua_pushnumber(L, x);
    lua_pushnumber(L, y);
    return 2;
}

int LuaGetItemID(lua_State* L)
{
    lua_pushinteger(L, static_cast<lua_Integer>(Ui(L)->get_item_id(nullptr)));
    return 1;
}

int LuaGetID(lua_State* L)
{
    lua_pushinteger(L, static_cast<lua_Integer>(Ui(L)->get_id(nullptr, luaL_checkstring(L, 1))));
    return 1;
}

int LuaSetFocusID(lua_State* L)
{
    Ui(L)->set_focus_id(nullptr, static_cast<uint32_t>(IntArg(L, 1, 0)));
    return 0;
}

int LuaSetKeyboardFocusHere(lua_State* L)
{
    Ui(L)->set_keyboard_focus_here(nullptr, IntArg(L, 1, 0));
    return 0;
}

int LuaSetWindowFocus(lua_State* L)
{
    Ui(L)->set_window_focus(nullptr, lua_isnoneornil(L, 1) ? nullptr : luaL_checkstring(L, 1));
    return 0;
}

int LuaSetMouseCursor(lua_State* L)
{
    Ui(L)->set_mouse_cursor(nullptr, IntArg(L, 1, 0));
    return 0;
}

int LuaSetItemDefaultFocus(lua_State* L)
{
    Ui(L)->set_item_default_focus(nullptr);
    return 0;
}

int LuaGetStyleColorName(lua_State* L)
{
    const char* name = Ui(L)->get_style_color_name(nullptr, IntArg(L, 1, 0));
    lua_pushstring(L, name != nullptr ? name : "");
    return 1;
}

void AddConstants(lua_State* L)
{
#define DISTLUA_CONST(name)                                    \
    lua_pushinteger(L, static_cast<lua_Integer>(ImGui##name)); \
    lua_setfield(L, -2, #name);                                \
    lua_pushinteger(L, static_cast<lua_Integer>(ImGui##name)); \
    lua_setfield(L, -2, "ImGui" #name)
    DISTLUA_CONST(WindowFlags_None);
    DISTLUA_CONST(WindowFlags_NoTitleBar);
    DISTLUA_CONST(WindowFlags_NoResize);
    DISTLUA_CONST(WindowFlags_NoMove);
    DISTLUA_CONST(WindowFlags_NoCollapse);
    DISTLUA_CONST(WindowFlags_AlwaysAutoResize);
    DISTLUA_CONST(WindowFlags_NoSavedSettings);
    DISTLUA_CONST(WindowFlags_MenuBar);
    DISTLUA_CONST(WindowFlags_HorizontalScrollbar);
    DISTLUA_CONST(WindowFlags_NoScrollbar);
    DISTLUA_CONST(WindowFlags_NoScrollWithMouse);
    DISTLUA_CONST(WindowFlags_AlwaysVerticalScrollbar);
    DISTLUA_CONST(WindowFlags_NoInputs);
    DISTLUA_CONST(WindowFlags_NoNav);
    DISTLUA_CONST(WindowFlags_NoBackground);
    DISTLUA_CONST(WindowFlags_NoBringToFrontOnFocus);
    DISTLUA_CONST(ChildFlags_None);
    DISTLUA_CONST(ChildFlags_Borders);
    DISTLUA_CONST(ChildFlags_AlwaysUseWindowPadding);
    DISTLUA_CONST(ChildFlags_ResizeX);
    DISTLUA_CONST(ChildFlags_ResizeY);
    DISTLUA_CONST(Cond_None);
    DISTLUA_CONST(Cond_Always);
    DISTLUA_CONST(Cond_Once);
    DISTLUA_CONST(Cond_FirstUseEver);
    DISTLUA_CONST(Cond_Appearing);
    DISTLUA_CONST(SliderFlags_None);
    DISTLUA_CONST(SliderFlags_AlwaysClamp);
    DISTLUA_CONST(SliderFlags_Logarithmic);
    DISTLUA_CONST(SliderFlags_NoRoundToFormat);
    DISTLUA_CONST(SliderFlags_NoInput);
    DISTLUA_CONST(InputTextFlags_None);
    DISTLUA_CONST(InputTextFlags_CharsDecimal);
    DISTLUA_CONST(InputTextFlags_CharsHexadecimal);
    DISTLUA_CONST(InputTextFlags_CharsUppercase);
    DISTLUA_CONST(InputTextFlags_CharsNoBlank);
    DISTLUA_CONST(InputTextFlags_AutoSelectAll);
    DISTLUA_CONST(InputTextFlags_EnterReturnsTrue);
    DISTLUA_CONST(InputTextFlags_ReadOnly);
    DISTLUA_CONST(InputTextFlags_Password);
    DISTLUA_CONST(InputTextFlags_AlwaysOverwrite);
    DISTLUA_CONST(InputTextFlags_NoUndoRedo);
    DISTLUA_CONST(InputTextFlags_ElideLeft);
    DISTLUA_CONST(ComboFlags_None);
    DISTLUA_CONST(ComboFlags_PopupAlignLeft);
    DISTLUA_CONST(ComboFlags_HeightSmall);
    DISTLUA_CONST(ComboFlags_HeightRegular);
    DISTLUA_CONST(ComboFlags_HeightLarge);
    DISTLUA_CONST(ComboFlags_HeightLargest);
    DISTLUA_CONST(ComboFlags_NoArrowButton);
    DISTLUA_CONST(ComboFlags_NoPreview);
    DISTLUA_CONST(SelectableFlags_None);
    DISTLUA_CONST(SelectableFlags_NoAutoClosePopups);
    DISTLUA_CONST(SelectableFlags_SpanAllColumns);
    DISTLUA_CONST(SelectableFlags_AllowDoubleClick);
    DISTLUA_CONST(SelectableFlags_Disabled);
    DISTLUA_CONST(SelectableFlags_AllowOverlap);
    DISTLUA_CONST(TreeNodeFlags_None);
    DISTLUA_CONST(TreeNodeFlags_Selected);
    DISTLUA_CONST(TreeNodeFlags_Framed);
    DISTLUA_CONST(TreeNodeFlags_AllowOverlap);
    DISTLUA_CONST(TreeNodeFlags_DefaultOpen);
    DISTLUA_CONST(TreeNodeFlags_OpenOnArrow);
    DISTLUA_CONST(TreeNodeFlags_OpenOnDoubleClick);
    DISTLUA_CONST(TreeNodeFlags_Leaf);
    DISTLUA_CONST(TreeNodeFlags_NoTreePushOnOpen);
    DISTLUA_CONST(TreeNodeFlags_NavLeftJumpsBackHere);
    DISTLUA_CONST(TableFlags_None);
    DISTLUA_CONST(TableFlags_Resizable);
    DISTLUA_CONST(TableFlags_Reorderable);
    DISTLUA_CONST(TableFlags_Hideable);
    DISTLUA_CONST(TableFlags_Sortable);
    DISTLUA_CONST(TableFlags_NoSavedSettings);
    DISTLUA_CONST(TableFlags_ContextMenuInBody);
    DISTLUA_CONST(TableFlags_RowBg);
    DISTLUA_CONST(TableFlags_Borders);
    DISTLUA_CONST(TableFlags_BordersInnerH);
    DISTLUA_CONST(TableFlags_BordersOuterH);
    DISTLUA_CONST(TableFlags_BordersInnerV);
    DISTLUA_CONST(TableFlags_BordersOuterV);
    DISTLUA_CONST(TableFlags_BordersH);
    DISTLUA_CONST(TableFlags_BordersV);
    DISTLUA_CONST(TableFlags_BordersInner);
    DISTLUA_CONST(TableFlags_BordersOuter);
    DISTLUA_CONST(TableFlags_NoBordersInBody);
    DISTLUA_CONST(TableFlags_NoBordersInBodyUntilResize);
    DISTLUA_CONST(TableFlags_SizingFixedFit);
    DISTLUA_CONST(TableFlags_SizingFixedSame);
    DISTLUA_CONST(TableFlags_SizingStretchProp);
    DISTLUA_CONST(TableFlags_SizingStretchSame);
    DISTLUA_CONST(TableFlags_NoHostExtendX);
    DISTLUA_CONST(TableFlags_NoHostExtendY);
    DISTLUA_CONST(TableFlags_NoKeepColumnsVisible);
    DISTLUA_CONST(TableFlags_PreciseWidths);
    DISTLUA_CONST(TableFlags_NoClip);
    DISTLUA_CONST(TableFlags_PadOuterX);
    DISTLUA_CONST(TableFlags_NoPadOuterX);
    DISTLUA_CONST(TableFlags_NoPadInnerX);
    DISTLUA_CONST(TableFlags_ScrollX);
    DISTLUA_CONST(TableFlags_ScrollY);
    DISTLUA_CONST(TableFlags_SortMulti);
    DISTLUA_CONST(TableFlags_SortTristate);
    DISTLUA_CONST(TableColumnFlags_None);
    DISTLUA_CONST(TableColumnFlags_Disabled);
    DISTLUA_CONST(TableColumnFlags_WidthStretch);
    DISTLUA_CONST(TableColumnFlags_WidthFixed);
    DISTLUA_CONST(TableColumnFlags_DefaultSort);
    DISTLUA_CONST(TableColumnFlags_NoSort);
    DISTLUA_CONST(TableColumnFlags_NoSortAscending);
    DISTLUA_CONST(TableColumnFlags_NoSortDescending);
    DISTLUA_CONST(TableColumnFlags_NoHeaderLabel);
    DISTLUA_CONST(TableColumnFlags_NoHeaderWidth);
    DISTLUA_CONST(TableColumnFlags_PreferSortAscending);
    DISTLUA_CONST(TableColumnFlags_PreferSortDescending);
    DISTLUA_CONST(TableColumnFlags_IndentEnable);
    DISTLUA_CONST(TableColumnFlags_IndentDisable);
    DISTLUA_CONST(TableRowFlags_None);
    DISTLUA_CONST(TableRowFlags_Headers);
    DISTLUA_CONST(ColorEditFlags_None);
    DISTLUA_CONST(ColorEditFlags_NoAlpha);
    DISTLUA_CONST(ColorEditFlags_NoPicker);
    DISTLUA_CONST(ColorEditFlags_NoOptions);
    DISTLUA_CONST(ColorEditFlags_NoSmallPreview);
    DISTLUA_CONST(ColorEditFlags_NoInputs);
    DISTLUA_CONST(ColorEditFlags_NoLabel);
    DISTLUA_CONST(ColorEditFlags_NoSidePreview);
    DISTLUA_CONST(ColorEditFlags_NoDragDrop);
    DISTLUA_CONST(ColorEditFlags_AlphaBar);
    DISTLUA_CONST(ColorEditFlags_AlphaPreview);
    DISTLUA_CONST(ColorEditFlags_AlphaPreviewHalf);
    DISTLUA_CONST(ColorEditFlags_HDR);
    DISTLUA_CONST(ColorEditFlags_DisplayRGB);
    DISTLUA_CONST(ColorEditFlags_DisplayHSV);
    DISTLUA_CONST(ColorEditFlags_DisplayHex);
    DISTLUA_CONST(ColorEditFlags_Uint8);
    DISTLUA_CONST(ColorEditFlags_Float);
    DISTLUA_CONST(StyleVar_Alpha);
    DISTLUA_CONST(StyleVar_DisabledAlpha);
    DISTLUA_CONST(StyleVar_WindowPadding);
    DISTLUA_CONST(StyleVar_WindowRounding);
    DISTLUA_CONST(StyleVar_WindowBorderSize);
    DISTLUA_CONST(StyleVar_WindowMinSize);
    DISTLUA_CONST(StyleVar_WindowTitleAlign);
    DISTLUA_CONST(StyleVar_ChildRounding);
    DISTLUA_CONST(StyleVar_ChildBorderSize);
    DISTLUA_CONST(StyleVar_PopupRounding);
    DISTLUA_CONST(StyleVar_PopupBorderSize);
    DISTLUA_CONST(StyleVar_FramePadding);
    DISTLUA_CONST(StyleVar_FrameRounding);
    DISTLUA_CONST(StyleVar_FrameBorderSize);
    DISTLUA_CONST(StyleVar_ItemSpacing);
    DISTLUA_CONST(StyleVar_ItemInnerSpacing);
    DISTLUA_CONST(StyleVar_IndentSpacing);
    DISTLUA_CONST(StyleVar_ScrollbarSize);
    DISTLUA_CONST(StyleVar_ScrollbarRounding);
    DISTLUA_CONST(StyleVar_GrabMinSize);
    DISTLUA_CONST(StyleVar_GrabRounding);
    DISTLUA_CONST(StyleVar_TabRounding);
    DISTLUA_CONST(StyleVar_ButtonTextAlign);
    DISTLUA_CONST(StyleVar_SelectableTextAlign);
    DISTLUA_CONST(StyleVar_SeparatorTextBorderSize);
    DISTLUA_CONST(StyleVar_SeparatorTextAlign);
    DISTLUA_CONST(StyleVar_SeparatorTextPadding);
    DISTLUA_CONST(Col_Text);
    DISTLUA_CONST(Col_TextDisabled);
    DISTLUA_CONST(Col_WindowBg);
    DISTLUA_CONST(Col_ChildBg);
    DISTLUA_CONST(Col_PopupBg);
    DISTLUA_CONST(Col_Border);
    DISTLUA_CONST(Col_BorderShadow);
    DISTLUA_CONST(Col_FrameBg);
    DISTLUA_CONST(Col_FrameBgHovered);
    DISTLUA_CONST(Col_FrameBgActive);
    DISTLUA_CONST(Col_TitleBg);
    DISTLUA_CONST(Col_TitleBgActive);
    DISTLUA_CONST(Col_TitleBgCollapsed);
    DISTLUA_CONST(Col_MenuBarBg);
    DISTLUA_CONST(Col_ScrollbarBg);
    DISTLUA_CONST(Col_ScrollbarGrab);
    DISTLUA_CONST(Col_ScrollbarGrabHovered);
    DISTLUA_CONST(Col_ScrollbarGrabActive);
    DISTLUA_CONST(Col_CheckMark);
    DISTLUA_CONST(Col_SliderGrab);
    DISTLUA_CONST(Col_SliderGrabActive);
    DISTLUA_CONST(Col_Button);
    DISTLUA_CONST(Col_ButtonHovered);
    DISTLUA_CONST(Col_ButtonActive);
    DISTLUA_CONST(Col_Header);
    DISTLUA_CONST(Col_HeaderHovered);
    DISTLUA_CONST(Col_HeaderActive);
    DISTLUA_CONST(Col_Separator);
    DISTLUA_CONST(Col_SeparatorHovered);
    DISTLUA_CONST(Col_SeparatorActive);
    DISTLUA_CONST(Col_ResizeGrip);
    DISTLUA_CONST(Col_ResizeGripHovered);
    DISTLUA_CONST(Col_ResizeGripActive);
    DISTLUA_CONST(Col_Tab);
    DISTLUA_CONST(Col_TabHovered);
    DISTLUA_CONST(Col_TabSelected);
    DISTLUA_CONST(Col_TextSelectedBg);
    DISTLUA_CONST(Col_DragDropTarget);
    DISTLUA_CONST(Col_NavCursor);
    DISTLUA_CONST(Col_ModalWindowDimBg);
    DISTLUA_CONST(MouseButton_Left);
    DISTLUA_CONST(MouseButton_Right);
    DISTLUA_CONST(MouseButton_Middle);
    DISTLUA_CONST(Key_Tab);
    DISTLUA_CONST(Key_LeftArrow);
    DISTLUA_CONST(Key_RightArrow);
    DISTLUA_CONST(Key_UpArrow);
    DISTLUA_CONST(Key_DownArrow);
    DISTLUA_CONST(Key_PageUp);
    DISTLUA_CONST(Key_PageDown);
    DISTLUA_CONST(Key_Home);
    DISTLUA_CONST(Key_End);
    DISTLUA_CONST(Key_Insert);
    DISTLUA_CONST(Key_Delete);
    DISTLUA_CONST(Key_Backspace);
    DISTLUA_CONST(Key_Space);
    DISTLUA_CONST(Key_Enter);
    DISTLUA_CONST(Key_Escape);
    DISTLUA_CONST(Key_A);
    DISTLUA_CONST(Key_C);
    DISTLUA_CONST(Key_V);
    DISTLUA_CONST(Key_X);
    DISTLUA_CONST(Key_Y);
    DISTLUA_CONST(Key_Z);
    DISTLUA_CONST(Key_F1);
    DISTLUA_CONST(Key_F2);
    DISTLUA_CONST(Key_F3);
    DISTLUA_CONST(Key_F4);
    DISTLUA_CONST(Key_F5);
    DISTLUA_CONST(Key_F6);
    DISTLUA_CONST(Key_F7);
    DISTLUA_CONST(Key_F8);
    DISTLUA_CONST(Key_F9);
    DISTLUA_CONST(Key_F10);
    DISTLUA_CONST(Key_F11);
    DISTLUA_CONST(Key_F12);
    DISTLUA_CONST(Key_LeftCtrl);
    DISTLUA_CONST(Key_LeftShift);
    DISTLUA_CONST(Key_LeftAlt);
    DISTLUA_CONST(Key_RightCtrl);
    DISTLUA_CONST(Key_RightShift);
    DISTLUA_CONST(Key_RightAlt);
    DISTLUA_CONST(Mod_Ctrl);
    DISTLUA_CONST(Mod_Shift);
    DISTLUA_CONST(Mod_Alt);
    DISTLUA_CONST(Mod_Super);
#undef DISTLUA_CONST
}

void AddFunction(lua_State* L, const char* name, lua_CFunction fn)
{
    lua_pushcfunction(L, fn);
    lua_setfield(L, -2, name);
}
}  // namespace

namespace distimgui_lua
{
bool ImguiApiReady(const distimgui_ui_tunnel* ui)
{
    return ui != nullptr && ui->version >= DISTIMGUI_UI_TUNNEL_VERSION && ui->slider_float != nullptr && ui->table_setup_column != nullptr;
}

void RegisterImguiLibrary(lua_State* L, int env_index, const distimgui_ui_tunnel* ui)
{
    g_ui = ui;
    lua_newtable(L);
    int table = lua_gettop(L);

    AddFunction(L, "Begin", &LuaBegin);
    AddFunction(L, "End", &LuaEnd);
    AddFunction(L, "BeginChild", &LuaBeginChild);
    AddFunction(L, "EndChild", &LuaEndChild);
    AddFunction(L, "BeginPopup", &LuaBeginPopup);
    AddFunction(L, "EndPopup", &LuaEndPopup);
    AddFunction(L, "BeginPopupModal", &LuaBeginPopupModal);
    AddFunction(L, "OpenPopup", &LuaOpenPopup);
    AddFunction(L, "CloseCurrentPopup", &LuaCloseCurrentPopup);
    AddFunction(L, "IsPopupOpen", &LuaIsPopupOpen);
    AddFunction(L, "BeginTooltip", &LuaBeginTooltip);
    AddFunction(L, "EndTooltip", &LuaEndTooltip);
    AddFunction(L, "SetTooltip", &LuaSetTooltip);
    AddFunction(L, "BeginMainMenuBar", &LuaBeginMainMenuBar);
    AddFunction(L, "EndMainMenuBar", &LuaEndMainMenuBar);
    AddFunction(L, "BeginMenuBar", &LuaBeginMenuBar);
    AddFunction(L, "EndMenuBar", &LuaEndMenuBar);
    AddFunction(L, "BeginMenu", &LuaBeginMenu);
    AddFunction(L, "EndMenu", &LuaEndMenu);
    AddFunction(L, "MenuItem", &LuaMenuItem);
    AddFunction(L, "BeginDisabled", &LuaBeginDisabled);
    AddFunction(L, "EndDisabled", &LuaEndDisabled);
    AddFunction(L, "Text", &LuaText);
    AddFunction(L, "TextUnformatted", &LuaTextUnformatted);
    AddFunction(L, "TextDisabled", &LuaTextDisabled);
    AddFunction(L, "TextWrapped", &LuaTextWrapped);
    AddFunction(L, "TextLink", &LuaTextLink);
    AddFunction(L, "SeparatorText", &LuaSeparatorText);
    AddFunction(L, "Button", &LuaButton);
    AddFunction(L, "SmallButton", &LuaSmallButton);
    AddFunction(L, "InvisibleButton", &LuaInvisibleButton);
    AddFunction(L, "ArrowButton", &LuaArrowButton);
    AddFunction(L, "Bullet", &LuaBullet);
    AddFunction(L, "Checkbox", &LuaCheckbox);
    AddFunction(L, "RadioButton", &LuaRadioButton);
    AddFunction(L, "ProgressBar", &LuaProgressBar);
    AddFunction(L, "InputText", &LuaInputText);
    AddFunction(L, "InputTextWithHint", &LuaInputTextWithHint);
    AddFunction(L, "InputTextMultiline", &LuaInputTextMultiline);
    AddFunction(L, "InputFloat", &LuaInputFloat);
    AddFunction(L, "InputInt", &LuaInputInt);
    AddFunction(L, "InputFloatN", &LuaInputFloatN);
    AddFunction(L, "DragFloatN", &LuaDragFloatN);
    AddFunction(L, "DragFloat", &LuaDragFloat);
    AddFunction(L, "DragInt", &LuaDragInt);
    AddFunction(L, "SliderFloat", &LuaSliderFloat);
    AddFunction(L, "SliderInt", &LuaSliderInt);
    AddFunction(L, "SliderFloatN", &LuaSliderFloatN);
    AddFunction(L, "Combo", &LuaCombo);
    AddFunction(L, "BeginCombo", &LuaBeginCombo);
    AddFunction(L, "EndCombo", &LuaEndCombo);
    AddFunction(L, "Selectable", &LuaSelectable);
    AddFunction(L, "CollapsingHeader", &LuaCollapsingHeader);
    AddFunction(L, "TreeNode", &LuaTreeNode);
    AddFunction(L, "TreeNodeEx", &LuaTreeNode);
    AddFunction(L, "TreePop", &LuaTreePop);
    AddFunction(L, "SetNextItemOpen", &LuaSetNextItemOpen);
    AddFunction(L, "SetNextItemAllowOverlap", &LuaSetNextItemAllowOverlap);
    AddFunction(L, "SetNextItemWidth", &LuaSetNextItemWidth);
    AddFunction(L, "PushItemWidth", &LuaPushItemWidth);
    AddFunction(L, "PopItemWidth", &LuaPopItemWidth);
    AddFunction(L, "CalcItemWidth", &LuaCalcItemWidth);
    AddFunction(L, "PushTextWrapPos", &LuaPushTextWrapPos);
    AddFunction(L, "PopTextWrapPos", &LuaPopTextWrapPos);
    AddFunction(L, "BeginListBox", &LuaBeginListBox);
    AddFunction(L, "EndListBox", &LuaEndListBox);
    AddFunction(L, "ColorEdit3", &LuaColorEdit3);
    AddFunction(L, "ColorEdit4", &LuaColorEdit4);
    AddFunction(L, "ColorPicker4", &LuaColorPicker4);
    AddFunction(L, "BeginTable", &LuaBeginTable);
    AddFunction(L, "EndTable", &LuaEndTable);
    AddFunction(L, "TableNextRow", &LuaTableNextRow);
    AddFunction(L, "TableNextColumn", &LuaTableNextColumn);
    AddFunction(L, "TableSetColumnIndex", &LuaTableSetColumnIndex);
    AddFunction(L, "TableGetColumnName", &LuaTableGetColumnName);
    AddFunction(L, "TableSetupColumn", &LuaTableSetupColumn);
    AddFunction(L, "TableSetupScrollFreeze", &LuaTableSetupScrollFreeze);
    AddFunction(L, "TableHeadersRow", &LuaTableHeadersRow);
    AddFunction(L, "TableHeader", &LuaTableHeader);
    AddFunction(L, "TableGetColumnCount", &LuaTableGetColumnCount);
    AddFunction(L, "TableGetColumnIndex", &LuaTableGetColumnIndex);
    AddFunction(L, "TableGetRowIndex", &LuaTableGetRowIndex);
    AddFunction(L, "TableGetColumnFlags", &LuaTableGetColumnFlags);
    AddFunction(L, "TableSetColumnEnabled", &LuaTableSetColumnEnabled);
    AddFunction(L, "TableSetBgColor", &LuaTableSetBgColor);
    AddFunction(L, "TableAngledHeadersRow", &LuaTableAngledHeadersRow);
    AddFunction(L, "PushID", &LuaPushID);
    AddFunction(L, "PopID", &LuaPopID);
    AddFunction(L, "PushStyleColor", &LuaPushStyleColor);
    AddFunction(L, "PopStyleColor", &LuaPopStyleColor);
    AddFunction(L, "PushStyleVar", &LuaPushStyleVar);
    AddFunction(L, "PushStyleVarX", &LuaPushStyleVarX);
    AddFunction(L, "PushStyleVarY", &LuaPushStyleVarY);
    AddFunction(L, "PopStyleVar", &LuaPopStyleVar);
    AddFunction(L, "SameLine", &LuaSameLine);
    AddFunction(L, "NewLine", &LuaNewLine);
    AddFunction(L, "Spacing", &LuaSpacing);
    AddFunction(L, "Separator", &LuaSeparator);
    AddFunction(L, "Dummy", &LuaDummy);
    AddFunction(L, "Indent", &LuaIndent);
    AddFunction(L, "Unindent", &LuaUnindent);
    AddFunction(L, "BeginGroup", &LuaBeginGroup);
    AddFunction(L, "EndGroup", &LuaEndGroup);
    AddFunction(L, "AlignTextToFramePadding", &LuaAlignTextToFramePadding);
    AddFunction(L, "SetCursorPos", &LuaSetCursorPos);
    AddFunction(L, "SetCursorPosX", &LuaSetCursorPosX);
    AddFunction(L, "SetCursorPosY", &LuaSetCursorPosY);
    AddFunction(L, "SetCursorScreenPos", &LuaSetCursorScreenPos);
    AddFunction(L, "SetNextWindowPos", &LuaSetNextWindowPos);
    AddFunction(L, "SetNextWindowSize", &LuaSetNextWindowSize);
    AddFunction(L, "SetNextWindowContentSize", &LuaSetNextWindowContentSize);
    AddFunction(L, "SetNextWindowFocus", &LuaSetNextWindowFocus);
    AddFunction(L, "SetNextWindowBgAlpha", &LuaSetNextWindowBgAlpha);
    AddFunction(L, "SetNextWindowCollapsed", &LuaSetNextWindowCollapsed);
    AddFunction(L, "SetScrollX", &LuaSetScrollX);
    AddFunction(L, "SetScrollY", &LuaSetScrollY);
    AddFunction(L, "SetScrollHereY", &LuaSetScrollHereY);
    AddFunction(L, "SetScrollHereX", &LuaSetScrollHereX);
    AddFunction(L, "SetScrollFromPosX", &LuaSetScrollFromPosX);
    AddFunction(L, "SetScrollFromPosY", &LuaSetScrollFromPosY);
    AddFunction(L, "SetNextWindowScroll", &LuaSetNextWindowScroll);
    AddFunction(L, "GetCursorPos", &LuaGetCursorPos);
    AddFunction(L, "GetCursorPosX", &LuaGetCursorPosX);
    AddFunction(L, "GetCursorPosY", &LuaGetCursorPosY);
    AddFunction(L, "GetCursorScreenPos", &LuaGetCursorScreenPos);
    AddFunction(L, "GetContentRegionAvail", &LuaGetContentRegionAvail);
    AddFunction(L, "GetWindowPos", &LuaGetWindowPos);
    AddFunction(L, "GetWindowSize", &LuaGetWindowSize);
    AddFunction(L, "GetWindowWidth", &LuaGetWindowWidth);
    AddFunction(L, "GetWindowHeight", &LuaGetWindowHeight);
    AddFunction(L, "GetScrollX", &LuaGetScrollX);
    AddFunction(L, "GetScrollY", &LuaGetScrollY);
    AddFunction(L, "GetScrollMaxY", &LuaGetScrollMaxY);
    AddFunction(L, "GetFrameHeight", &LuaGetFrameHeight);
    AddFunction(L, "GetFrameHeightWithSpacing", &LuaGetFrameHeightWithSpacing);
    AddFunction(L, "GetTextLineHeight", &LuaGetTextLineHeight);
    AddFunction(L, "GetTextLineHeightWithSpacing", &LuaGetTextLineHeightWithSpacing);
    AddFunction(L, "GetFontSize", &LuaGetFontSize);
    AddFunction(L, "GetTime", &LuaGetTime);
    AddFunction(L, "GetFrameCount", &LuaGetFrameCount);
    AddFunction(L, "CalcTextSize", &LuaCalcTextSize);
    AddFunction(L, "GetColorU32", &LuaGetColorU32);
    AddFunction(L, "GetStyleColorVec4", &LuaGetStyleColorVec4);
    AddFunction(L, "IsItemHovered", &LuaIsItemHovered);
    AddFunction(L, "IsItemActive", &LuaIsItemActive);
    AddFunction(L, "IsItemClicked", &LuaIsItemClicked);
    AddFunction(L, "IsItemVisible", &LuaIsItemVisible);
    AddFunction(L, "IsItemDeactivated", &LuaIsItemDeactivated);
    AddFunction(L, "IsItemEdited", &LuaIsItemEdited);
    AddFunction(L, "IsItemActivated", &LuaIsItemActivated);
    AddFunction(L, "IsItemDeactivatedAfterEdit", &LuaIsItemDeactivatedAfterEdit);
    AddFunction(L, "IsItemFocused", &LuaIsItemFocused);
    AddFunction(L, "IsAnyItemActive", &LuaIsAnyItemActive);
    AddFunction(L, "IsAnyItemHovered", &LuaIsAnyItemHovered);
    AddFunction(L, "IsWindowAppearing", &LuaIsWindowAppearing);
    AddFunction(L, "IsWindowFocused", &LuaIsWindowFocused);
    AddFunction(L, "IsWindowHovered", &LuaIsWindowHovered);
    AddFunction(L, "IsMouseDown", &LuaIsMouseDown);
    AddFunction(L, "IsMouseClicked", &LuaIsMouseClicked);
    AddFunction(L, "IsMouseDoubleClicked", &LuaIsMouseDoubleClicked);
    AddFunction(L, "IsMouseReleased", &LuaIsMouseReleased);
    AddFunction(L, "IsMouseDragging", &LuaIsMouseDragging);
    AddFunction(L, "IsMouseHoveringRect", &LuaIsMouseHoveringRect);
    AddFunction(L, "GetMousePos", &LuaGetMousePos);
    AddFunction(L, "GetMouseDragDelta", &LuaGetMouseDragDelta);
    AddFunction(L, "ResetMouseDragDelta", &LuaResetMouseDragDelta);
    AddFunction(L, "IsKeyDown", &LuaIsKeyDown);
    AddFunction(L, "IsKeyPressed", &LuaIsKeyPressed);
    AddFunction(L, "IsKeyChordPressed", &LuaIsKeyChordPressed);
    AddFunction(L, "Shortcut", &LuaShortcut);
    AddFunction(L, "GetKeyPressedAmount", &LuaGetKeyPressedAmount);
    AddFunction(L, "GetItemRectMin", &LuaGetItemRectMin);
    AddFunction(L, "GetItemRectMax", &LuaGetItemRectMax);
    AddFunction(L, "GetItemRectSize", &LuaGetItemRectSize);
    AddFunction(L, "GetItemID", &LuaGetItemID);
    AddFunction(L, "GetID", &LuaGetID);
    AddFunction(L, "SetFocusID", &LuaSetFocusID);
    AddFunction(L, "SetKeyboardFocusHere", &LuaSetKeyboardFocusHere);
    AddFunction(L, "SetWindowFocus", &LuaSetWindowFocus);
    AddFunction(L, "SetMouseCursor", &LuaSetMouseCursor);
    AddFunction(L, "SetItemDefaultFocus", &LuaSetItemDefaultFocus);
    AddFunction(L, "GetStyleColorName", &LuaGetStyleColorName);
    AddFunction(L, "PlotLines", &LuaPlotLines);
    AddFunction(L, "PlotHistogram", &LuaPlotHistogram);
    AddConstants(L);
    lua_setfield(L, env_index, "imgui");
}
}  // namespace distimgui_lua
