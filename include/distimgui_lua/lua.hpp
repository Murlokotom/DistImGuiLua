#pragma once

/**
 * DistImGuiLua: sandboxed Lua scripts for distimgui.
 *
 * The public API is intentionally small: scripts are loaded/compiled with the strictest defaults,
 * configured if needed, and executed from the host's Dear ImGui frame. All remaining functions
 * are sandbox configuration helpers.
 *
 * Modes (selected by a compile definition; IPLUGIN is the default):
 *   DISTIMGUILUA_STATIC   - linked static archive;
 *   DISTIMGUILUA_SHARED   - linked shared library DLL;
 *   DISTIMGUILUA_IPLUGIN  - isolated plugin loaded through distimgui's loader and widget tunnel.
 */

#if (defined(DISTIMGUILUA_STATIC) && defined(DISTIMGUILUA_SHARED)) || (defined(DISTIMGUILUA_STATIC) && defined(DISTIMGUILUA_IPLUGIN)) || \
    (defined(DISTIMGUILUA_SHARED) && defined(DISTIMGUILUA_IPLUGIN))
#error "define at most one of DISTIMGUILUA_STATIC, DISTIMGUILUA_SHARED, DISTIMGUILUA_IPLUGIN"
#endif
#if defined(DISTIMGUILUA_STATIC) || defined(DISTIMGUILUA_SHARED)
#define DISTIMGUILUA_DIRECT 1
#endif
#if !defined(DISTIMGUILUA_DIRECT) && !defined(DISTIMGUILUA_IPLUGIN)
#define DISTIMGUILUA_IPLUGIN 1
#endif

#include "imgui.h"

#if defined(DISTIMGUILUA_DIRECT)
#include "tunnel/distimgui_tunnel.h"
#else
#include "sdk/distimgui_client.hpp"
#endif

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#if defined(DISTIMGUILUA_DIRECT)
extern "C" int distimgui_lua_invoke(const char* function, distimgui_arg* args, std::uint32_t count, std::int32_t* result);
#endif

namespace DistImGuiLua
{
inline const char* Module()
{
    return "lua";
}

inline bool Available()
{
#if defined(DISTIMGUILUA_DIRECT)
    return true;
#else
    distimgui_signature signature = {};
    return distimgui_call_describe("lua", "LoadString", &signature) == DISTIMGUI_CALL_OK;
#endif
}

inline bool Initialize()
{
#if defined(DISTIMGUILUA_DIRECT)
    return true;
#else
    return Available();
#endif
}

inline void Shutdown() {}

namespace detail
{
struct LogCallbackArg
{
    void (*callback)(void* user, int level, const char* text);
    void* user;
};

class Call
{
public:
#if defined(DISTIMGUILUA_DIRECT)
    Call(const char* /*module*/, const char* function)
        : function_(function)
    {
    }
    Call& i(int* value)
    {
        return Push(DISTIMGUI_ARG_INT, value, 0u, 0u);
    }
    Call& f(float* value)
    {
        return Push(DISTIMGUI_ARG_FLOAT, value, 0u, 0u);
    }
    Call& d(double* value)
    {
        return Push(DISTIMGUI_ARG_DOUBLE, value, 0u, 0u);
    }
    Call& b(int* value)
    {
        return Push(DISTIMGUI_ARG_BOOL, value, 0u, 0u);
    }
    Call& str(const char* value)
    {
        return Push(DISTIMGUI_ARG_STR, const_cast<char*>(value), 0u, 0u);
    }
    Call& buf(char* value, std::uint32_t capacity)
    {
        return Push(DISTIMGUI_ARG_BUF, value, 0u, capacity);
    }
    Call& ptr(void* value)
    {
        return Push(DISTIMGUI_ARG_PTR, value, 0u, 0u);
    }
    int exec(int* result = nullptr)
    {
        return distimgui_lua_invoke(function_, args_.empty() ? nullptr : args_.data(), static_cast<std::uint32_t>(args_.size()), result);
    }
    const char* error() const
    {
        return "distimgui lua call failed";
    }
    static int describe(const char*, const char*, distimgui_signature*)
    {
        return DISTIMGUI_CALL_OK;
    }

private:
    Call& Push(std::uint32_t kind, void* value, std::uint32_t count, std::uint32_t capacity)
    {
        distimgui_arg arg = {};
        arg.kind = kind;
        arg.count = count;
        arg.value = value;
        arg.capacity = capacity;
        args_.push_back(arg);
        return *this;
    }
    const char* function_;
    std::vector<distimgui_arg> args_;
#else
    Call(const char* module, const char* function)
        : call_(module, function)
    {
    }
    Call& i(int* value)
    {
        call_.i(value);
        return *this;
    }
    Call& f(float* value)
    {
        call_.f(value);
        return *this;
    }
    Call& d(double* value)
    {
        call_.d(value);
        return *this;
    }
    Call& b(int* value)
    {
        call_.b(value);
        return *this;
    }
    Call& str(const char* value)
    {
        call_.str(value);
        return *this;
    }
    Call& buf(char* value, std::uint32_t capacity)
    {
        call_.buf(value, capacity);
        return *this;
    }
    Call& ptr(void* value)
    {
        call_.ptr(value);
        return *this;
    }
    int exec(int* result = nullptr)
    {
        return call_.exec(result);
    }
    const char* error() const
    {
        return call_.error();
    }
    static int describe(const char* module, const char* function, distimgui_signature* out)
    {
        return distimgui::client::Call::describe(module, function, out);
    }

private:
    distimgui::client::Call call_;
#endif
};

inline std::string ReadString(const char* function, const char* const* strings, std::uint32_t string_count)
{
    char stack_buffer[1024] = {};
    int result = 0;
    {
        Call call(Module(), function);
        for (std::uint32_t i = 0; i < string_count; i++)
        {
            call.str(strings[i]);
        }
        call.buf(stack_buffer, static_cast<std::uint32_t>(sizeof(stack_buffer)));
        if (call.exec(&result) != DISTIMGUI_CALL_OK)
        {
            return {};
        }
    }
    if (result < static_cast<int>(sizeof(stack_buffer)))
    {
        return std::string(stack_buffer);
    }
    std::vector<char> heap(static_cast<std::size_t>(result) + 1u, '\0');
    {
        Call call(Module(), function);
        for (std::uint32_t i = 0; i < string_count; i++)
        {
            call.str(strings[i]);
        }
        call.buf(heap.data(), static_cast<std::uint32_t>(heap.size()));
        if (call.exec(&result) != DISTIMGUI_CALL_OK)
        {
            return {};
        }
    }
    return std::string(heap.data());
}
}  // namespace detail

/* --- core script lifecycle --- */

inline bool LoadString(const char* id, const char* source)
{
    detail::Call call(Module(), "LoadString");
    call.str(id).str(source);
    int result = 0;
    return call.exec(&result) == DISTIMGUI_CALL_OK && result != 0;
}

inline bool LoadFile(const char* id, const char* path)
{
    detail::Call call(Module(), "LoadFile");
    call.str(id).str(path);
    int result = 0;
    return call.exec(&result) == DISTIMGUI_CALL_OK && result != 0;
}

inline bool CompileScript(const char* id)
{
    detail::Call call(Module(), "CompileScript");
    call.str(id);
    int result = 0;
    return call.exec(&result) == DISTIMGUI_CALL_OK && result != 0;
}

inline bool ExecScript(const char* id)
{
    detail::Call call(Module(), "ExecScript");
    call.str(id);
    int result = 0;
    return call.exec(&result) == DISTIMGUI_CALL_OK && result != 0;
}

inline bool UnloadScript(const char* id)
{
    detail::Call call(Module(), "UnloadScript");
    call.str(id);
    int result = 0;
    return call.exec(&result) == DISTIMGUI_CALL_OK && result != 0;
}

inline bool ClearScripts()
{
    detail::Call call(Module(), "ClearScripts");
    int result = 0;
    return call.exec(&result) == DISTIMGUI_CALL_OK;
}

/* --- global configuration --- */

using LogCallback = void (*)(void* user, int level, const char* text);

inline void SetLogCallback(LogCallback callback, void* user = nullptr)
{
    detail::LogCallbackArg arg{callback, user};
    detail::Call call(Module(), "SetLogCallback");
    call.ptr(&arg);
    call.exec();
}

inline void ClearTrustedPaths()
{
    detail::Call call(Module(), "ClearTrustedPaths");
    call.exec();
}

inline bool AddTrustedPath(const char* path)
{
    detail::Call call(Module(), "AddTrustedPath");
    call.str(path);
    int result = 0;
    return call.exec(&result) == DISTIMGUI_CALL_OK && result != 0;
}

inline void SetRootPath(const char* path)
{
    detail::Call call(Module(), "SetRootPath");
    call.str(path);
    call.exec();
}

inline void SetMemoryLimit(std::size_t bytes)
{
    double value = static_cast<double>(bytes);
    detail::Call call(Module(), "SetMemoryLimit");
    call.d(&value);
    call.exec();
}

inline void SetExecTimeLimitMs(int milliseconds)
{
    detail::Call call(Module(), "SetExecTimeLimitMs");
    call.i(&milliseconds);
    call.exec();
}

inline void SetMaxScriptSize(std::size_t bytes)
{
    double value = static_cast<double>(bytes);
    detail::Call call(Module(), "SetMaxScriptSize");
    call.d(&value);
    call.exec();
}

inline void SetMaxOutputSize(std::size_t bytes)
{
    double value = static_cast<double>(bytes);
    detail::Call call(Module(), "SetMaxOutputSize");
    call.d(&value);
    call.exec();
}

inline void SetJitEnabled(bool enabled)
{
    int value = enabled ? 1 : 0;
    detail::Call call(Module(), "SetJitEnabled");
    call.b(&value);
    call.exec();
}

inline void SetGlobalAllowFileAccess(bool allow)
{
    int value = allow ? 1 : 0;
    detail::Call call(Module(), "SetGlobalAllowFileAccess");
    call.b(&value);
    call.exec();
}

inline void SetGlobalAllowLuaModules(bool allow)
{
    int value = allow ? 1 : 0;
    detail::Call call(Module(), "SetGlobalAllowLuaModules");
    call.b(&value);
    call.exec();
}

inline void SetGlobalAllowNativeModules(bool allow)
{
    int value = allow ? 1 : 0;
    detail::Call call(Module(), "SetGlobalAllowNativeModules");
    call.b(&value);
    call.exec();
}

/* --- per-script configuration --- */

inline bool ScriptSetAllowFileAccess(const char* id, bool allow)
{
    int value = allow ? 1 : 0;
    detail::Call call(Module(), "ScriptSetAllowFileAccess");
    call.str(id).b(&value);
    int result = 0;
    return call.exec(&result) == DISTIMGUI_CALL_OK && result != 0;
}

inline bool ScriptSetAllowLuaModules(const char* id, bool allow)
{
    int value = allow ? 1 : 0;
    detail::Call call(Module(), "ScriptSetAllowLuaModules");
    call.str(id).b(&value);
    int result = 0;
    return call.exec(&result) == DISTIMGUI_CALL_OK && result != 0;
}

inline bool ScriptSetAllowNativeModules(const char* id, bool allow)
{
    int value = allow ? 1 : 0;
    detail::Call call(Module(), "ScriptSetAllowNativeModules");
    call.str(id).b(&value);
    int result = 0;
    return call.exec(&result) == DISTIMGUI_CALL_OK && result != 0;
}

/* --- native modules (C++ API; scripts access the injected module table) --- */

inline int LoadNativeModule(const char* script_id, const char* path)
{
    detail::Call call(Module(), "LoadNativeModule");
    call.str(script_id).str(path);
    int result = 0;
    if (call.exec(&result) != DISTIMGUI_CALL_OK)
    {
        return 0;
    }
    return result;
}

inline bool UnloadNativeModule(const char* script_id, int module)
{
    detail::Call call(Module(), "UnloadNativeModule");
    call.str(script_id).i(&module);
    int result = 0;
    return call.exec(&result) == DISTIMGUI_CALL_OK && result != 0;
}

/* --- errors --- */

inline std::string LastError()
{
    return detail::ReadString("LastError", nullptr, 0u);
}

inline std::string LastErrorForScript(const char* id)
{
    const char* args[1] = {id != nullptr ? id : ""};
    return detail::ReadString("LastErrorForScript", args, 1u);
}
}  // namespace DistImGuiLua
