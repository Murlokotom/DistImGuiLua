// DistImGuiLua plugin entry points and widget-tunnel adapters.

#include "host/distimgui_plugin.h"
#include "host/distimgui_ui_tunnel.h"
#include "lua_engine.h"
#include "tunnel/distimgui_tunnel.h"

#if defined(DISTIMGUILUA_DIRECT)
#include "host/distimgui_host_services.h"
#else
#include "host/distimgui_host.h"
#include "sdk/distimgui_sdk.hpp"
#endif

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace
{
#if !defined(DISTIMGUILUA_DIRECT)
const distimgui_host_services* g_host = nullptr;
#endif

int32_t CheckArgCount(uint32_t count, uint32_t expected)
{
    if (count < expected)
    {
        return DISTIMGUI_CALL_TOO_FEW_ARGS;
    }
    if (count > expected)
    {
        return DISTIMGUI_CALL_TOO_MANY_ARGS;
    }
    return DISTIMGUI_CALL_OK;
}

bool ArgString(const distimgui_arg& arg, const char** out)
{
    if (arg.kind != DISTIMGUI_ARG_STR || arg.value == nullptr)
    {
        return false;
    }
    *out = static_cast<const char*>(arg.value);
    return true;
}

bool ArgInt(const distimgui_arg& arg, int* out)
{
    if ((arg.kind != DISTIMGUI_ARG_INT && arg.kind != DISTIMGUI_ARG_BOOL) || arg.value == nullptr)
    {
        return false;
    }
    *out = *static_cast<int*>(arg.value);
    return true;
}

bool ArgDouble(const distimgui_arg& arg, double* out)
{
    if (arg.kind != DISTIMGUI_ARG_DOUBLE || arg.value == nullptr)
    {
        return false;
    }
    *out = *static_cast<double*>(arg.value);
    return true;
}

void SetResult(int32_t* result, int value)
{
    if (result != nullptr)
    {
        *result = value;
    }
}

int32_t WriteString(const std::string& text, distimgui_arg* arg, int32_t* result)
{
    if (arg == nullptr || arg->kind != DISTIMGUI_ARG_BUF || arg->value == nullptr)
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    char* buffer = static_cast<char*>(arg->value);
    const uint32_t capacity = arg->capacity;
    if (capacity > 0u)
    {
        const std::size_t copy = text.size() < capacity - 1u ? text.size() : capacity - 1u;
        if (copy != 0u)
        {
            std::memcpy(buffer, text.data(), copy);
        }
        buffer[copy] = '\0';
    }
    SetResult(result, static_cast<int32_t>(text.size()));
    return DISTIMGUI_CALL_OK;
}

#define ADAPTER_ARGS distimgui_arg *args, uint32_t count, int32_t *result

int32_t AdaptLoadString(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 2u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    const char* id = nullptr;
    const char* source = nullptr;
    if (!ArgString(args[0], &id) || !ArgString(args[1], &source))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    SetResult(result, distimgui_lua::LoadString(id, source) ? 1 : 0);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptLoadFile(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 2u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    const char* id = nullptr;
    const char* path = nullptr;
    if (!ArgString(args[0], &id) || !ArgString(args[1], &path))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    SetResult(result, distimgui_lua::LoadFile(id, path) ? 1 : 0);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptLoadStringDebug(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 5u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    const char* id = nullptr;
    const char* source = nullptr;
    int enabled = 0;
    int line = 0;
    const char* variables = nullptr;
    if (!ArgString(args[0], &id) || !ArgString(args[1], &source) || !ArgInt(args[2], &enabled) || !ArgInt(args[3], &line) ||
        !ArgString(args[4], &variables))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    SetResult(result, distimgui_lua::LoadStringDebug(id, source, enabled != 0, line, variables) ? 1 : 0);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptLoadFileDebug(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 5u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    const char* id = nullptr;
    const char* path = nullptr;
    int enabled = 0;
    int line = 0;
    const char* variables = nullptr;
    if (!ArgString(args[0], &id) || !ArgString(args[1], &path) || !ArgInt(args[2], &enabled) || !ArgInt(args[3], &line) ||
        !ArgString(args[4], &variables))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    SetResult(result, distimgui_lua::LoadFileDebug(id, path, enabled != 0, line, variables) ? 1 : 0);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptScriptSetDebug(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 4u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    const char* id = nullptr;
    int enabled = 0;
    int line = 0;
    const char* variables = nullptr;
    if (!ArgString(args[0], &id) || !ArgInt(args[1], &enabled) || !ArgInt(args[2], &line) || !ArgString(args[3], &variables))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    SetResult(result, distimgui_lua::ScriptSetDebug(id, enabled != 0, line, variables) ? 1 : 0);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptScriptReloadFileDebug(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 5u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    const char* id = nullptr;
    const char* path = nullptr;
    int enabled = 0;
    int line = 0;
    const char* variables = nullptr;
    if (!ArgString(args[0], &id) || !ArgString(args[1], &path) || !ArgInt(args[2], &enabled) || !ArgInt(args[3], &line) ||
        !ArgString(args[4], &variables))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    SetResult(result, distimgui_lua::ScriptReloadFileDebug(id, path, enabled != 0, line, variables) ? 1 : 0);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptScriptGetDebugSnapshot(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 2u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    const char* id = nullptr;
    if (!ArgString(args[0], &id))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    std::string snapshot;
    if (!distimgui_lua::ScriptGetDebugSnapshotText(id, snapshot))
    {
        SetResult(result, 0);
        return DISTIMGUI_CALL_OK;
    }
    return WriteString(snapshot, &args[1], result);
}

int32_t AdaptCompileScript(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 1u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    const char* id = nullptr;
    if (!ArgString(args[0], &id))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    SetResult(result, distimgui_lua::CompileScript(id) ? 1 : 0);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptExecScript(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 1u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    const char* id = nullptr;
    if (!ArgString(args[0], &id))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    SetResult(result, distimgui_lua::ExecScript(id) ? 1 : 0);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptUnloadScript(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 1u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    const char* id = nullptr;
    if (!ArgString(args[0], &id))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    SetResult(result, distimgui_lua::UnloadScript(id) ? 1 : 0);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptClearScripts(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 0u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    distimgui_lua::ClearScripts();
    SetResult(result, 1);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptSetLogCallback(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 1u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    if (args[0].kind != DISTIMGUI_ARG_PTR || args[0].value == nullptr)
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    struct CallbackArg
    {
        void (*callback)(void* user, int level, const char* text);
        void* user;
    };
    const CallbackArg* arg = static_cast<const CallbackArg*>(args[0].value);
    distimgui_lua::SetLogCallback(arg->callback, arg->user);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptClearTrustedPaths(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 0u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    distimgui_lua::ClearTrustedPaths();
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptAddTrustedPath(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 1u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    const char* path = nullptr;
    if (!ArgString(args[0], &path))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    SetResult(result, distimgui_lua::AddTrustedPath(path) ? 1 : 0);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptSetRootPath(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 1u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    const char* path = nullptr;
    if (!ArgString(args[0], &path))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    distimgui_lua::SetRootPath(path);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptSetMemoryLimit(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 1u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    double value = 0.0;
    if (!ArgDouble(args[0], &value))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    distimgui_lua::SetMemoryLimit(static_cast<std::size_t>(value));
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptSetExecTimeLimitMs(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 1u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    int value = 0;
    if (!ArgInt(args[0], &value))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    distimgui_lua::SetExecTimeLimitMs(value);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptSetMaxScriptSize(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 1u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    double value = 0.0;
    if (!ArgDouble(args[0], &value))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    distimgui_lua::SetMaxScriptSize(static_cast<std::size_t>(value));
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptSetMaxOutputSize(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 1u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    double value = 0.0;
    if (!ArgDouble(args[0], &value))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    distimgui_lua::SetMaxOutputSize(static_cast<std::size_t>(value));
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptSetJitEnabled(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 1u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    int value = 0;
    if (!ArgInt(args[0], &value))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    distimgui_lua::SetJitEnabled(value != 0);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptSetGlobalAllowFileAccess(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 1u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    int value = 0;
    if (!ArgInt(args[0], &value))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    distimgui_lua::SetGlobalAllowFileAccess(value != 0);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptSetGlobalAllowLuaModules(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 1u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    int value = 0;
    if (!ArgInt(args[0], &value))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    distimgui_lua::SetGlobalAllowLuaModules(value != 0);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptSetGlobalAllowNativeModules(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 1u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    int value = 0;
    if (!ArgInt(args[0], &value))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    distimgui_lua::SetGlobalAllowNativeModules(value != 0);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptScriptSetAllowFileAccess(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 2u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    const char* id = nullptr;
    int value = 0;
    if (!ArgString(args[0], &id) || !ArgInt(args[1], &value))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    SetResult(result, distimgui_lua::ScriptSetAllowFileAccess(id, value != 0) ? 1 : 0);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptScriptSetAllowLuaModules(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 2u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    const char* id = nullptr;
    int value = 0;
    if (!ArgString(args[0], &id) || !ArgInt(args[1], &value))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    SetResult(result, distimgui_lua::ScriptSetAllowLuaModules(id, value != 0) ? 1 : 0);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptScriptSetAllowNativeModules(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 2u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    const char* id = nullptr;
    int value = 0;
    if (!ArgString(args[0], &id) || !ArgInt(args[1], &value))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    SetResult(result, distimgui_lua::ScriptSetAllowNativeModules(id, value != 0) ? 1 : 0);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptLoadNativeModule(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 2u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    const char* id = nullptr;
    const char* path = nullptr;
    if (!ArgString(args[0], &id) || !ArgString(args[1], &path))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    SetResult(result, distimgui_lua::LoadNativeModule(id, path));
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptUnloadNativeModule(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 2u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    const char* id = nullptr;
    int handle = 0;
    if (!ArgString(args[0], &id) || !ArgInt(args[1], &handle))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    SetResult(result, distimgui_lua::UnloadNativeModule(id, handle) ? 1 : 0);
    return DISTIMGUI_CALL_OK;
}

int32_t AdaptLastError(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 1u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    return WriteString(distimgui_lua::LastError(), &args[0], result);
}

int32_t AdaptLastErrorForScript(ADAPTER_ARGS)
{
    if (const int32_t code = CheckArgCount(count, 2u); code != DISTIMGUI_CALL_OK)
    {
        return code;
    }
    const char* id = nullptr;
    if (!ArgString(args[0], &id))
    {
        return DISTIMGUI_CALL_KIND_MISMATCH;
    }
    return WriteString(distimgui_lua::LastErrorForScript(id), &args[1], result);
}

const uint32_t kKindsStrStr[] = {DISTIMGUI_ARG_STR, DISTIMGUI_ARG_STR};
const uint32_t kKindsStrStrIntIntStr[] = {DISTIMGUI_ARG_STR, DISTIMGUI_ARG_STR, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_STR};
const uint32_t kKindsStrIntIntStr[] = {DISTIMGUI_ARG_STR, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_INT, DISTIMGUI_ARG_STR};
const uint32_t kKindsStr[] = {DISTIMGUI_ARG_STR};
const uint32_t kKindsNone[] = {DISTIMGUI_ARG_INT};
const uint32_t kKindsPtr[] = {DISTIMGUI_ARG_PTR};
const uint32_t kKindsDouble[] = {DISTIMGUI_ARG_DOUBLE};
const uint32_t kKindsInt[] = {DISTIMGUI_ARG_INT};
const uint32_t kKindsBool[] = {DISTIMGUI_ARG_BOOL};
const uint32_t kKindsStrBool[] = {DISTIMGUI_ARG_STR, DISTIMGUI_ARG_BOOL};
const uint32_t kKindsStrInt[] = {DISTIMGUI_ARG_STR, DISTIMGUI_ARG_INT};
const uint32_t kKindsBuf[] = {DISTIMGUI_ARG_BUF};
const uint32_t kKindsStrBuf[] = {DISTIMGUI_ARG_STR, DISTIMGUI_ARG_BUF};

const distimgui_tunnel_entry kEntries[] = {
    {"LoadString", 2u, 2u, 1u, kKindsStrStr, &AdaptLoadString},
    {"LoadFile", 2u, 2u, 1u, kKindsStrStr, &AdaptLoadFile},
    {"LoadStringDebug", 5u, 5u, 1u, kKindsStrStrIntIntStr, &AdaptLoadStringDebug},
    {"LoadFileDebug", 5u, 5u, 1u, kKindsStrStrIntIntStr, &AdaptLoadFileDebug},
    {"ScriptSetDebug", 4u, 4u, 1u, kKindsStrIntIntStr, &AdaptScriptSetDebug},
    {"ScriptReloadFileDebug", 5u, 5u, 1u, kKindsStrStrIntIntStr, &AdaptScriptReloadFileDebug},
    {"ScriptGetDebugSnapshot", 2u, 2u, 1u, kKindsStrBuf, &AdaptScriptGetDebugSnapshot},
    {"CompileScript", 1u, 1u, 1u, kKindsStr, &AdaptCompileScript},
    {"ExecScript", 1u, 1u, 1u, kKindsStr, &AdaptExecScript},
    {"UnloadScript", 1u, 1u, 1u, kKindsStr, &AdaptUnloadScript},
    {"ClearScripts", 0u, 0u, 1u, kKindsNone, &AdaptClearScripts},
    {"SetLogCallback", 1u, 1u, 0u, kKindsPtr, &AdaptSetLogCallback},
    {"ClearTrustedPaths", 0u, 0u, 0u, kKindsNone, &AdaptClearTrustedPaths},
    {"AddTrustedPath", 1u, 1u, 1u, kKindsStr, &AdaptAddTrustedPath},
    {"SetRootPath", 1u, 1u, 0u, kKindsStr, &AdaptSetRootPath},
    {"SetMemoryLimit", 1u, 1u, 0u, kKindsDouble, &AdaptSetMemoryLimit},
    {"SetExecTimeLimitMs", 1u, 1u, 0u, kKindsInt, &AdaptSetExecTimeLimitMs},
    {"SetMaxScriptSize", 1u, 1u, 0u, kKindsDouble, &AdaptSetMaxScriptSize},
    {"SetMaxOutputSize", 1u, 1u, 0u, kKindsDouble, &AdaptSetMaxOutputSize},
    {"SetJitEnabled", 1u, 1u, 0u, kKindsBool, &AdaptSetJitEnabled},
    {"SetGlobalAllowFileAccess", 1u, 1u, 0u, kKindsBool, &AdaptSetGlobalAllowFileAccess},
    {"SetGlobalAllowLuaModules", 1u, 1u, 0u, kKindsBool, &AdaptSetGlobalAllowLuaModules},
    {"SetGlobalAllowNativeModules", 1u, 1u, 0u, kKindsBool, &AdaptSetGlobalAllowNativeModules},
    {"ScriptSetAllowFileAccess", 2u, 2u, 1u, kKindsStrBool, &AdaptScriptSetAllowFileAccess},
    {"ScriptSetAllowLuaModules", 2u, 2u, 1u, kKindsStrBool, &AdaptScriptSetAllowLuaModules},
    {"ScriptSetAllowNativeModules", 2u, 2u, 1u, kKindsStrBool, &AdaptScriptSetAllowNativeModules},
    {"LoadNativeModule", 2u, 2u, 1u, kKindsStrStr, &AdaptLoadNativeModule},
    {"UnloadNativeModule", 2u, 2u, 1u, kKindsStrInt, &AdaptUnloadNativeModule},
    {"LastError", 1u, 1u, 1u, kKindsBuf, &AdaptLastError},
    {"LastErrorForScript", 2u, 2u, 1u, kKindsStrBuf, &AdaptLastErrorForScript},
};

#if !defined(DISTIMGUILUA_DIRECT)
const char* PluginManifest()
{
    static const std::string manifest = []()
    {
#if defined(__clang__)
        const char* compiler = "clang " __clang_version__;
#elif defined(__GNUC__)
        const char* compiler = "gcc " __VERSION__;
#else
        const char* compiler = "unknown";
#endif
        distimgui::sdk::Manifest m("lua", "DistImGuiLua sandboxed Lua", "2.1.0.01", compiler);
        m.services(6, 6)
            .capability("widgets", "false")
            .widget("lua", "LoadString", "str,str", 2, 2, "bool", "Load and compile a script from a string")
            .widget("lua", "LoadFile", "str,str", 2, 2, "bool", "Load and compile a script from a trusted file")
            .widget("lua", "LoadStringDebug", "str,str,int,int,str", 5, 5, "bool", "Load a script with optional debug line instrumentation")
            .widget("lua", "LoadFileDebug", "str,str,int,int,str", 5, 5, "bool", "Load a trusted file with optional debug line instrumentation")
            .widget("lua",
                    "ScriptSetDebug",
                    "str,int,int,str",
                    4,
                    4,
                    "bool",
                    "Recompile a script with debug instrumentation while keeping its environment")
            .widget("lua",
                    "ScriptReloadFileDebug",
                    "str,str,int,int,str",
                    5,
                    5,
                    "bool",
                    "Reload a trusted file and recompile with debug instrumentation while keeping its environment")
            .widget("lua", "ScriptGetDebugSnapshot", "str,buf", 2, 2, "int", "Read the latest debug variable snapshot for a script")
            .widget("lua", "CompileScript", "str", 1, 1, "bool", "Recompile a loaded script with its current configuration")
            .widget("lua", "ExecScript", "str", 1, 1, "bool", "Execute a script (typically once per frame)")
            .widget("lua", "UnloadScript", "str", 1, 1, "bool", "Unload a script")
            .widget("lua", "ClearScripts", "", 0, 0, "bool", "Unload all scripts")
            .widget("lua", "SetLogCallback", "ptr", 1, 1, "void", "Set host log callback for print")
            .widget("lua", "ClearTrustedPaths", "", 0, 0, "void", "Clear trusted file directories")
            .widget("lua", "AddTrustedPath", "str", 1, 1, "bool", "Add a trusted file directory")
            .widget("lua", "SetRootPath", "str", 1, 1, "void", "Set the base directory for relative paths")
            .widget("lua", "SetMemoryLimit", "double", 1, 1, "void", "Set the Lua state memory limit")
            .widget("lua", "SetExecTimeLimitMs", "int", 1, 1, "void", "Set the per-execution time limit in milliseconds")
            .widget("lua", "SetMaxScriptSize", "double", 1, 1, "void", "Set the maximum script source size")
            .widget("lua", "SetMaxOutputSize", "double", 1, 1, "void", "Set the maximum print output size")
            .widget("lua", "SetJitEnabled", "bool", 1, 1, "void", "Opt-in LuaJIT compiler mode (bypasses count hooks)")
            .widget("lua", "SetGlobalAllowFileAccess", "bool", 1, 1, "void", "Default file access permission for scripts")
            .widget("lua", "SetGlobalAllowLuaModules", "bool", 1, 1, "void", "Default Lua module loading permission")
            .widget("lua", "SetGlobalAllowNativeModules", "bool", 1, 1, "void", "Default native module permission")
            .widget("lua", "ScriptSetAllowFileAccess", "str,bool", 2, 2, "bool", "Per-script file access permission")
            .widget("lua", "ScriptSetAllowLuaModules", "str,bool", 2, 2, "bool", "Per-script Lua module permission")
            .widget("lua", "ScriptSetAllowNativeModules", "str,bool", 2, 2, "bool", "Per-script native module permission")
            .widget("lua", "LoadNativeModule", "str,str", 2, 2, "int", "Load a distimgui C-ABI plugin for a script")
            .widget("lua", "UnloadNativeModule", "str,int", 2, 2, "bool", "Unload a native module")
            .widget("lua", "LastError", "buf", 1, 1, "int", "Last global error")
            .widget("lua", "LastErrorForScript", "str,buf", 2, 2, "int", "Last error for a script");
        return m.json();
    }();
    return manifest.c_str();
}

int32_t PluginInit(const distimgui_host_services* host, void** out_state, const char** out_reason)
{
    if (out_state != nullptr)
    {
        *out_state = nullptr;
    }
    if (host == nullptr || host->version < 6u || host->struct_size < sizeof(distimgui_host_services) || host->ui == nullptr ||
        host->ui->version < DISTIMGUI_UI_TUNNEL_VERSION || host->ui->slider_float == nullptr || host->ui->table_setup_column == nullptr)
    {
        if (out_reason != nullptr)
        {
            *out_reason = "DistImGuiLua requires host services v6 with UI tunnel v6";
        }
        return DISTIMGUI_PLUGIN_UNSUPPORTED;
    }
    if (host->tunnel_register == nullptr ||
        host->tunnel_register(host->user, "lua", kEntries, static_cast<uint32_t>(sizeof(kEntries) / sizeof(kEntries[0]))) != 0)
    {
        if (out_reason != nullptr)
        {
            *out_reason = "tunnel registration failed";
        }
        return DISTIMGUI_PLUGIN_ERROR;
    }
    g_host = host;
    distimgui_lua::SetHost(host);
    return DISTIMGUI_PLUGIN_OK;
}

void PluginShutdown(void* /*state*/)
{
    distimgui_lua::ClearScripts();
    distimgui_lua::SetHost(nullptr);
    g_host = nullptr;
}

#if defined(_WIN32)
#define DISTIMGUI_LUA_PLUGIN_API __declspec(dllexport)
#else
#define DISTIMGUI_LUA_PLUGIN_API __attribute__((visibility("default")))
#endif

const distimgui_plugin_export kExport = {
    sizeof(distimgui_plugin_export),
    DISTIMGUI_PLUGIN_ISOLATION_C_ABI,
    6u,
    6u,
    "lua",
    "DistImGuiLua sandboxed Lua",
    "2.1.0.01",
#if defined(__clang__)
    "clang " __clang_version__,
#elif defined(__GNUC__)
    "gcc " __VERSION__,
#else
    "unknown",
#endif
    &PluginInit,
    &PluginShutdown,
    nullptr,
    &PluginManifest,
};

extern "C" DISTIMGUI_LUA_PLUGIN_API const distimgui_plugin_export* distimgui_plugin_export_v1(void)
{
    return &kExport;
}
#else
#if defined(_WIN32)
#define DISTIMGUI_LUA_INVOKE_API __declspec(dllexport)
#else
#define DISTIMGUI_LUA_INVOKE_API __attribute__((visibility("default")))
#endif

extern "C" DISTIMGUI_LUA_INVOKE_API int distimgui_lua_invoke(const char* function, distimgui_arg* args, std::uint32_t count, std::int32_t* result)
{
    if (function == nullptr)
    {
        return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
    }
    for (const distimgui_tunnel_entry& entry : kEntries)
    {
        if (entry.name != nullptr && std::strcmp(entry.name, function) == 0)
        {
            return entry.adapter(args, count, result);
        }
    }
    return DISTIMGUI_CALL_UNKNOWN_FUNCTION;
}

extern "C" DISTIMGUI_LUA_INVOKE_API int distimgui_lua_register_tunnel()
{
    const distimgui_host_services* host = distimgui_host_services_instance();
    if (host == nullptr || host->tunnel_register == nullptr)
    {
        return 1;
    }
    return host->tunnel_register(host->user, "lua", kEntries, static_cast<std::uint32_t>(sizeof(kEntries) / sizeof(kEntries[0]))) == 0 ? 0 : 1;
}
#endif
}  // namespace
