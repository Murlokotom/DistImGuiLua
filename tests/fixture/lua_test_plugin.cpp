// Test fixture: a minimal isolated distimgui plugin exposing one function in module "luatest".
// It is loaded by DistImGuiLua tests through the host services v6 module bridge.

#include "host/distimgui_plugin.h"
#include "tunnel/distimgui_tunnel.h"

#include <cstdint>
#include <cstring>

namespace
{
int32_t AddAdapter(distimgui_arg* args, uint32_t count, int32_t* result)
{
    if (count < 2u)
    {
        return DISTIMGUI_CALL_TOO_FEW_ARGS;
    }
    if (count > 2u)
    {
        return DISTIMGUI_CALL_TOO_MANY_ARGS;
    }
    if (args[0].kind != DISTIMGUI_ARG_INT || args[1].kind != DISTIMGUI_ARG_INT || args[0].value == nullptr || args[1].value == nullptr)
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    if (result != nullptr)
    {
        *result = *static_cast<int*>(args[0].value) + *static_cast<int*>(args[1].value);
    }
    return DISTIMGUI_CALL_OK;
}

const uint32_t kAddKinds[] = {DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT};
const distimgui_tunnel_entry kEntries[] = {
    {"Add", 2u, 2u, 1u, kAddKinds, &AddAdapter},
};

const char* kManifest = "{\n"
                        "  \"schema\": \"distimgui.plugin/1\",\n"
                        "  \"module_id\": \"luatest\",\n"
                        "  \"display_name\": \"Lua test fixture\",\n"
                        "  \"version\": \"0.1.0\",\n"
                        "  \"compiler\": \"test\",\n"
                        "  \"isolation\": \"c-abi\",\n"
                        "  \"services\": {\"min\": 5, \"max\": 6},\n"
                        "  \"capabilities\": {},\n"
                        "  \"requirements\": {},\n"
                        "  \"widgets\": [\n"
                        "    {\"module\": \"luatest\", \"name\": \"Add\", \"slots\": [\"int\", \"int\"], \"min_args\": 2, \"max_args\": 2, "
                        "\"returns\": \"int\", \"description\": \"Add two integers\"}\n"
                        "  ]\n"
                        "}\n";

int32_t PluginInit(const distimgui_host_services* host, void** out_state, const char** out_reason)
{
    if (out_state != nullptr)
    {
        *out_state = nullptr;
    }
    if (host == nullptr || host->tunnel_register == nullptr || host->tunnel_register(host->user, "luatest", kEntries, 1u) != 0)
    {
        if (out_reason != nullptr)
        {
            *out_reason = "tunnel registration failed";
        }
        return DISTIMGUI_PLUGIN_ERROR;
    }
    return DISTIMGUI_PLUGIN_OK;
}

void PluginShutdown(void*) {}

const char* PluginManifest()
{
    return kManifest;
}

#if defined(_WIN32)
#define LUA_TEST_PLUGIN_API __declspec(dllexport)
#else
#define LUA_TEST_PLUGIN_API __attribute__((visibility("default")))
#endif

const distimgui_plugin_export kExport = {
    sizeof(distimgui_plugin_export),
    DISTIMGUI_PLUGIN_ISOLATION_C_ABI,
    5u,
    6u,
    "luatest",
    "Lua test fixture",
    "0.1.0",
    "test",
    &PluginInit,
    &PluginShutdown,
    nullptr,
    &PluginManifest,
};

extern "C" LUA_TEST_PLUGIN_API const distimgui_plugin_export* distimgui_plugin_export_v1(void)
{
    return &kExport;
}
}  // namespace
