// Sandboxed Lua runtime for DistImGuiLua.
//
// One Lua state is shared by all scripts; every script gets its own environment table, compiled
// chunk, permissions and native-module table. The state has a custom allocator with a global memory
// limit, a count-hook deadline for ExecScript, and a strict whitelist of standard library symbols.

#include "lua_engine.h"

#include "dist/distimgui_module.h"
#include "host/distimgui_host_services.h"
#include "host/distimgui_ui_tunnel.h"
#include "loader/distimgui_loader.h"
#include "lua_imgui.h"
#include "sdk/distimgui_manifest.hpp"
#include "tunnel/distimgui_tunnel.h"

extern "C"
{
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
#if defined(__has_include)
#if __has_include("luajit.h")
#include "luajit.h"
#define DISTIMGUILUA_HAVE_LUAJIT 1
#endif
#endif
}

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace
{
using Clock = std::chrono::steady_clock;
const char* const kBytecodeSignature = "\x1bLua";

int AbsIndex(lua_State* L, int index)
{
    return index > 0 ? index : lua_gettop(L) + index + 1;
}

std::size_t RawLen(lua_State* L, int index)
{
#if LUA_VERSION_NUM >= 502
    return lua_rawlen(L, index);
#else
    return lua_objlen(L, index);
#endif
}

struct AllocState
{
    std::size_t used = 0;
    std::size_t limit = 16u * 1024u * 1024u;
    bool limit_hit = false;
};

void* LuaAlloc(void* ud, void* ptr, std::size_t osize, std::size_t nsize)
{
    AllocState* state = static_cast<AllocState*>(ud);
    if (state == nullptr)
    {
        return nullptr;
    }
    if (ptr == nullptr)
    {
        osize = 0;
    }
    if (nsize == 0)
    {
        if (ptr != nullptr)
        {
            state->used = state->used >= osize ? state->used - osize : 0;
            std::free(ptr);
        }
        return nullptr;
    }
    const std::size_t base = state->used >= osize ? state->used - osize : 0;
    if (nsize > static_cast<std::size_t>(-1) - base)
    {
        state->limit_hit = true;
        return nullptr;
    }
    const std::size_t next = base + nsize;
    if (state->limit != 0 && next > state->limit)
    {
        state->limit_hit = true;
        return nullptr;
    }
    void* result = std::realloc(ptr, nsize);
    if (result != nullptr)
    {
        state->used = next;
    }
    return result;
}

struct NativeWidget;

struct NativeModule
{
    int handle = 0;
    void* host_plugin = nullptr;
    std::string module_id;
    std::string manifest;
    bool loaded = false;
    distimgui::manifest::Document document;
    std::vector<NativeWidget*> widgets;
    ~NativeModule();
};

struct Script;

struct NativeWidget
{
    NativeModule* module = nullptr;
    distimgui::manifest::Widget widget;
    int widget_index = -1;
};

struct Script
{
    std::string id;
    std::string source;
    std::string source_path;
    std::string base_dir;
    int env_ref = LUA_NOREF;
    int chunk_ref = LUA_NOREF;
    bool compiled = false;
    bool has_file_override = false;
    bool allow_file = false;
    bool has_lua_modules_override = false;
    bool allow_lua_modules = false;
    bool has_native_modules_override = false;
    bool allow_native_modules = false;
    bool debug_enabled = false;
    int debug_line = 0;
    std::vector<std::string> debug_variables;
    std::string debug_instrumented_source;
    int debug_injection_line = 0;
    bool debug_snapshot_valid = false;
    int debug_snapshot_line = 0;
    int debug_snapshot_frame = 0;
    int debug_hit_count = 0;
    std::string debug_error;
    std::vector<std::pair<std::string, std::string>> debug_values;
    int debug_exec_count = 0;
    bool debug_captured_this_exec = false;
    std::string last_error;
    std::map<int, NativeModule*> modules;
    int next_module_handle = 1;
    std::map<std::string, int> required_modules;
};

NativeModule::~NativeModule()
{
    for (NativeWidget* widget : widgets)
    {
        delete widget;
    }
    widgets.clear();
}

struct Runtime
{
    AllocState alloc;
    lua_State* L = nullptr;
    std::map<std::string, Script*> scripts;
    std::vector<fs::path> trusted_paths;
    fs::path root_path;
    std::string last_error;
    void (*log_callback)(void* user, int level, const char* text) = nullptr;
    void* log_user = nullptr;
    std::size_t memory_limit = 16u * 1024u * 1024u;
    int exec_time_limit_ms = 100;
    std::size_t max_script_size = 256u * 1024u;
    std::size_t max_output_size = 64u * 1024u;
    bool allow_file_default = false;
    bool allow_lua_modules_default = false;
    bool allow_native_modules_default = false;
    bool jit_enabled = false;
    const distimgui_host_services* host = nullptr;

    // ExecScript deadline and hook state.
    Clock::time_point exec_start;
    int exec_deadline_ms = 0;
    bool exec_timed_out = false;
    bool exec_active = false;

    // Output accounting for the current ExecScript (approximate, truncated per message).
    std::size_t exec_output_bytes = 0;

    Script* Find(const char* id)
    {
        if (id == nullptr)
        {
            return nullptr;
        }
        auto it = scripts.find(id);
        return it != scripts.end() ? it->second : nullptr;
    }

    void SetError(Script* script, const std::string& message)
    {
        last_error = message;
        if (script != nullptr)
        {
            script->last_error = message;
        }
    }

    bool EnsureState()
    {
        if (L != nullptr)
        {
            return true;
        }
        alloc.limit = memory_limit;
        alloc.used = 0;
        alloc.limit_hit = false;
        L = lua_newstate(&LuaAlloc, &alloc);
        if (L == nullptr)
        {
            last_error = "cannot create Lua state";
            return false;
        }
        luaL_openlibs(L);
        ApplyJitMode();
        return true;
    }

    bool EffectiveAllowFile(const Script* script) const
    {
        return script->has_file_override ? script->allow_file : allow_file_default;
    }
    bool EffectiveAllowLuaModules(const Script* script) const
    {
        return script->has_lua_modules_override ? script->allow_lua_modules : allow_lua_modules_default;
    }
    bool EffectiveAllowNativeModules(const Script* script) const
    {
        return script->has_native_modules_override ? script->allow_native_modules : allow_native_modules_default;
    }

    void ApplyJitMode()
    {
#if defined(DISTIMGUILUA_HAVE_LUAJIT)
        if (L != nullptr)
        {
            luaJIT_setmode(L, 0, LUAJIT_MODE_ENGINE | (jit_enabled ? LUAJIT_MODE_ON : LUAJIT_MODE_OFF));
        }
#endif
    }

    void Log(int level, const std::string& text)
    {
        if (log_callback != nullptr)
        {
            log_callback(log_user, level, text.c_str());
            return;
        }
        std::fprintf(stderr, "[distimgui_lua:%d] %s\n", level, text.c_str());
    }
};

Runtime& GetRuntime()
{
    static Runtime runtime;
    return runtime;
}

bool IsInsideRoot(const fs::path& child, const fs::path& root)
{
    const fs::path c = child.lexically_normal();
    const fs::path r = root.lexically_normal();
    auto ci = c.begin();
    auto ri = r.begin();
    for (; ri != r.end(); ++ri, ++ci)
    {
        if (ci == c.end())
        {
            return false;
        }
        std::string cs = ci->string();
        std::string rs = ri->string();
#if defined(_WIN32)
        std::transform(cs.begin(),
                       cs.end(),
                       cs.begin(),
                       [](unsigned char ch)
                       {
                           return static_cast<char>(std::tolower(ch));
                       });
        std::transform(rs.begin(),
                       rs.end(),
                       rs.begin(),
                       [](unsigned char ch)
                       {
                           return static_cast<char>(std::tolower(ch));
                       });
#endif
        if (cs != rs)
        {
            return false;
        }
    }
    return true;
}

bool HasParentComponent(const fs::path& path)
{
    for (const fs::path& part : path)
    {
        if (part == "..")
        {
            return true;
        }
    }
    return false;
}

bool IsBytecode(const std::string& data)
{
    return data.size() >= 4u && std::memcmp(data.data(), kBytecodeSignature, 4u) == 0;
}

bool ReadScriptFile(const fs::path& path, std::size_t max_size, std::string& out, std::string& error)
{
    std::error_code ec;
    if (!fs::exists(path, ec) || ec)
    {
        error = "file does not exist";
        return false;
    }
    if (!fs::is_regular_file(path, ec) || ec)
    {
        error = "path is not a regular file";
        return false;
    }
    const auto size = fs::file_size(path, ec);
    if (ec)
    {
        error = "cannot read file size";
        return false;
    }
    if (max_size != 0 && size > max_size)
    {
        error = "script file exceeds the size limit";
        return false;
    }
    FILE* file = std::fopen(path.string().c_str(), "rb");
    if (file == nullptr)
    {
        error = "cannot open script file";
        return false;
    }
    out.resize(static_cast<std::size_t>(size));
    const std::size_t read = out.empty() ? 0u : std::fread(out.data(), 1u, out.size(), file);
    std::fclose(file);
    if (read != out.size())
    {
        error = "cannot read script file";
        return false;
    }
    if (IsBytecode(out))
    {
        error = "precompiled Lua bytecode is forbidden";
        return false;
    }
    if (out.size() >= 3u && static_cast<unsigned char>(out[0]) == 0xEFu && static_cast<unsigned char>(out[1]) == 0xBBu &&
        static_cast<unsigned char>(out[2]) == 0xBFu)
    {
        out.erase(0u, 3u);
    }
    return true;
}

bool ResolveTrustedFile(Runtime& rt, const char* raw_path, fs::path& out, std::string& error)
{
    if (raw_path == nullptr || raw_path[0] == '\0')
    {
        error = "path is empty";
        return false;
    }
    fs::path input(raw_path);
    if (HasParentComponent(input))
    {
        error = "relative parent components ('..') are forbidden";
        return false;
    }
    if (input.is_relative())
    {
        if (rt.root_path.empty())
        {
            error = "relative paths require a configured script root";
            return false;
        }
        input = rt.root_path / input;
    }
    std::error_code ec;
    fs::path canonical = fs::weakly_canonical(input, ec);
    if (ec || canonical.empty())
    {
        error = "cannot resolve path";
        return false;
    }
    bool allowed = false;
    for (const fs::path& root : rt.trusted_paths)
    {
        if (IsInsideRoot(canonical, root))
        {
            allowed = true;
            break;
        }
    }
    if (!allowed)
    {
        error = "path is outside the trusted directories";
        return false;
    }
    out = canonical;
    return true;
}

/* ------------------------------------------------------------------ Lua environments and helpers */

void SetChunkEnvironment(lua_State* L, int chunk_index, int env_ref)
{
    chunk_index = AbsIndex(L, chunk_index);
    lua_rawgeti(L, LUA_REGISTRYINDEX, env_ref);
#if LUA_VERSION_NUM >= 502
    lua_setupvalue(L, chunk_index, 1);
#else
    lua_setfenv(L, chunk_index);
#endif
}

std::string PopError(lua_State* L)
{
    const char* message = lua_tostring(L, -1);
    std::string result = message != nullptr ? message : "unknown Lua error";
    lua_pop(L, 1);
    return result;
}

Script* ScriptFromUpvalue(lua_State* L)
{
    return static_cast<Script*>(lua_touserdata(L, lua_upvalueindex(1)));
}

int LuaPrint(lua_State* L)
{
    Script* script = ScriptFromUpvalue(L);
    Runtime& rt = GetRuntime();
    const int count = lua_gettop(L);
    std::string line;
    for (int i = 1; i <= count; i++)
    {
        if (i > 1)
        {
            line.push_back('\t');
        }
        if (lua_isstring(L, i) || lua_isnumber(L, i))
        {
            size_t length = 0;
            const char* text = lua_tolstring(L, i, &length);
            line.append(text, length);
        }
        else
        {
            const char* type = luaL_typename(L, i);
            lua_pushfstring(L, "%s: %p", type, lua_topointer(L, i));
            size_t length = 0;
            const char* text = lua_tolstring(L, -1, &length);
            line.append(text, length);
            lua_pop(L, 1);
        }
    }
    const std::size_t limit = rt.max_output_size != 0 ? rt.max_output_size : line.size();
    if (line.size() > limit)
    {
        line.resize(limit);
        line += "...";
    }
    if (rt.exec_active)
    {
        if (rt.max_output_size != 0 && rt.exec_output_bytes >= rt.max_output_size)
        {
            return 0;
        }
        rt.exec_output_bytes += line.size();
    }
    rt.Log(1, script != nullptr ? "[" + script->id + "] " + line : line);
    return 0;
}

bool LoadSourceChunk(lua_State* L, Script* script, const std::string& source, const std::string& chunk_name, int& out_ref, std::string& error)
{
    if (IsBytecode(source))
    {
        error = "precompiled Lua bytecode is forbidden";
        return false;
    }
    if (luaL_loadbuffer(L, source.data(), source.size(), chunk_name.c_str()) != 0)
    {
        error = PopError(L);
        return false;
    }
    SetChunkEnvironment(L, -1, script->env_ref);
    out_ref = luaL_ref(L, LUA_REGISTRYINDEX);
    return true;
}

int LuaRequire(lua_State* L);

std::string TrimDebugToken(const std::string& text)
{
    std::size_t begin = 0;
    while (begin < text.size() && std::isspace(static_cast<unsigned char>(text[begin])) != 0)
    {
        begin++;
    }
    std::size_t end = text.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])) != 0)
    {
        end--;
    }
    return text.substr(begin, end - begin);
}

bool IsDebugIdentifier(const std::string& name)
{
    if (name.empty())
    {
        return false;
    }
    static const char* const kKeywords[] = {"and", "break", "do",  "else", "elseif", "end",    "false",  "for",  "function", "goto",  "if",
                                            "in",  "local", "nil", "not",  "or",     "repeat", "return", "then", "true",     "until", "while"};
    for (const char* keyword : kKeywords)
    {
        if (name == keyword)
        {
            return false;
        }
    }
    const unsigned char first = static_cast<unsigned char>(name[0]);
    if (std::isalpha(first) == 0 && first != '_')
    {
        return false;
    }
    for (std::size_t i = 1; i < name.size(); ++i)
    {
        const unsigned char c = static_cast<unsigned char>(name[i]);
        if (std::isalnum(c) == 0 && c != '_')
        {
            return false;
        }
    }
    return true;
}

std::string EscapeLuaQuotedString(const std::string& text)
{
    std::string out = "\"";
    for (const char ch : text)
    {
        const unsigned char c = static_cast<unsigned char>(ch);
        switch (c)
        {
            case '\\':
                out += "\\\\";
                break;
            case '"':
                out += "\\\"";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                if (c < 0x20u)
                {
                    char escaped[8];
                    std::snprintf(escaped, sizeof(escaped), "\\x%02x", static_cast<unsigned int>(c));
                    out += escaped;
                }
                else
                {
                    out.push_back(ch);
                }
                break;
        }
    }
    out.push_back('"');
    return out;
}

bool ParseDebugExpression(const std::string& input, std::string& normalized)
{
    normalized.clear();
    std::size_t i = 0;
    auto skip_spaces = [&]()
    {
        while (i < input.size() && std::isspace(static_cast<unsigned char>(input[i])) != 0)
        {
            i++;
        }
    };
    auto parse_identifier = [&](std::string& out) -> bool
    {
        if (i >= input.size())
        {
            return false;
        }
        const unsigned char first = static_cast<unsigned char>(input[i]);
        if (std::isalpha(first) == 0 && first != '_')
        {
            return false;
        }
        const std::size_t start = i;
        i++;
        while (i < input.size())
        {
            const unsigned char c = static_cast<unsigned char>(input[i]);
            if (std::isalnum(c) == 0 && c != '_')
            {
                break;
            }
            i++;
        }
        out = input.substr(start, i - start);
        return IsDebugIdentifier(out);
    };

    skip_spaces();
    std::string identifier;
    if (!parse_identifier(identifier))
    {
        return false;
    }
    normalized = identifier;
    while (true)
    {
        skip_spaces();
        if (i >= input.size())
        {
            break;
        }
        const char c = input[i];
        if (c == '.')
        {
            i++;
            skip_spaces();
            if (!parse_identifier(identifier))
            {
                return false;
            }
            normalized.push_back('.');
            normalized += identifier;
        }
        else if (c == '[')
        {
            i++;
            skip_spaces();
            if (i >= input.size())
            {
                return false;
            }
            if (input[i] == '"' || input[i] == '\'')
            {
                const char quote = input[i++];
                std::string content;
                bool closed = false;
                while (i < input.size())
                {
                    const unsigned char ch = static_cast<unsigned char>(input[i++]);
                    if (ch == '\\')
                    {
                        if (i >= input.size())
                        {
                            return false;
                        }
                        const char escape = input[i++];
                        switch (escape)
                        {
                            case '\\':
                                content.push_back('\\');
                                break;
                            case '"':
                                content.push_back('"');
                                break;
                            case '\'':
                                content.push_back('\'');
                                break;
                            case 'n':
                                content.push_back('\n');
                                break;
                            case 'r':
                                content.push_back('\r');
                                break;
                            case 't':
                                content.push_back('\t');
                                break;
                            default:
                                return false;
                        }
                    }
                    else if (ch == static_cast<unsigned char>(quote))
                    {
                        closed = true;
                        break;
                    }
                    else if (ch < 0x20u)
                    {
                        return false;
                    }
                    else
                    {
                        content.push_back(static_cast<char>(ch));
                    }
                }
                if (!closed)
                {
                    return false;
                }
                skip_spaces();
                if (i >= input.size() || input[i] != ']')
                {
                    return false;
                }
                i++;
                normalized.push_back('[');
                normalized += EscapeLuaQuotedString(content);
                normalized.push_back(']');
            }
            else if (input[i] == '-' || std::isdigit(static_cast<unsigned char>(input[i])) != 0)
            {
                const std::size_t start = i;
                if (input[i] == '-')
                {
                    i++;
                }
                if (i >= input.size() || std::isdigit(static_cast<unsigned char>(input[i])) == 0)
                {
                    return false;
                }
                while (i < input.size() && std::isdigit(static_cast<unsigned char>(input[i])) != 0)
                {
                    i++;
                }
                const std::string number = input.substr(start, i - start);
                skip_spaces();
                if (i >= input.size() || input[i] != ']')
                {
                    return false;
                }
                i++;
                normalized.push_back('[');
                normalized += number;
                normalized.push_back(']');
            }
            else
            {
                return false;
            }
        }
        else
        {
            return false;
        }
    }
    return !normalized.empty();
}

bool ParseDebugVariables(const char* variables, std::vector<std::string>& out, std::string& error)
{
    out.clear();
    if (variables == nullptr)
    {
        return true;
    }
    std::string token;
    auto flush = [&]() -> bool
    {
        const std::string name = TrimDebugToken(token);
        token.clear();
        if (name.empty())
        {
            return true;
        }
        std::string normalized;
        if (!ParseDebugExpression(name, normalized))
        {
            error = "invalid debug variable expression '" + name + "' (use name, name.field or name[key])";
            return false;
        }
        for (const std::string& existing : out)
        {
            if (existing == normalized)
            {
                return true;
            }
        }
        if (out.size() >= 3u)
        {
            error = "too many debug variables (maximum 3)";
            return false;
        }
        out.push_back(normalized);
        return true;
    };
    char quote = 0;
    int bracket_depth = 0;
    for (const char* p = variables; *p != '\0'; ++p)
    {
        const unsigned char c = static_cast<unsigned char>(*p);
        if (quote != 0)
        {
            token.push_back(*p);
            if (c == '\\' && p[1] != '\0')
            {
                ++p;
                token.push_back(*p);
            }
            else if (*p == quote)
            {
                quote = 0;
            }
            continue;
        }
        if (c == '"' || c == '\'')
        {
            quote = *p;
            token.push_back(*p);
        }
        else if (c == '[')
        {
            bracket_depth++;
            token.push_back(*p);
        }
        else if (c == ']')
        {
            if (bracket_depth > 0)
            {
                bracket_depth--;
            }
            token.push_back(*p);
        }
        else if (bracket_depth == 0 && (c == ',' || c == ';' || std::isspace(c) != 0))
        {
            if (!flush())
            {
                return false;
            }
        }
        else
        {
            token.push_back(*p);
        }
    }
    return flush();
}

std::string AdjustLuaErrorLine(const std::string& error, int injection_line, int original_line)
{
    if (injection_line <= 0)
    {
        return error;
    }
    std::string out;
    out.reserve(error.size());
    std::size_t i = 0;
    while (i < error.size())
    {
        if (error[i] == ':')
        {
            std::size_t j = i + 1u;
            while (j < error.size() && std::isdigit(static_cast<unsigned char>(error[j])) != 0)
            {
                j++;
            }
            if (j > i + 1u && j < error.size() && error[j] == ':')
            {
                const long value = std::strtol(error.substr(i + 1u, j - i - 1u).c_str(), nullptr, 10);
                long mapped = value;
                if (value == injection_line)
                {
                    mapped = original_line;
                }
                else if (value > injection_line)
                {
                    mapped = value - 1;
                }
                out.push_back(':');
                out += std::to_string(mapped);
                out.push_back(':');
                i = j + 1u;
                continue;
            }
        }
        out.push_back(error[i]);
        i++;
    }
    return out;
}

bool BuildInstrumentedSource(
    const std::string& source, int line, const std::vector<std::string>& variables, std::string& out, int& injection_line, std::string& error)
{
    injection_line = 0;
    if (line < 1)
    {
        error = "debug line must be >= 1";
        return false;
    }
    int total_lines = 1;
    for (char c : source)
    {
        if (c == '\n')
        {
            total_lines++;
        }
    }
    if (line > total_lines)
    {
        error = "debug line " + std::to_string(line) + " is outside the script (1.." + std::to_string(total_lines) + ")";
        return false;
    }
    std::size_t insert_pos = source.size();
    int current = 1;
    bool found_newline = false;
    for (std::size_t i = 0; i < source.size(); ++i)
    {
        if (source[i] == '\n')
        {
            if (current == line)
            {
                insert_pos = i + 1u;
                found_newline = true;
                break;
            }
            current++;
        }
    }
    if (!found_newline && line != total_lines)
    {
        error = "cannot locate debug line " + std::to_string(line);
        return false;
    }
    std::string prefix = source.substr(0, insert_pos);
    std::string suffix = source.substr(insert_pos);
    if (!prefix.empty() && prefix.back() != '\n')
    {
        prefix.push_back('\n');
    }
    std::string debug_statement = "do __distimgui_debug_capture({";
    for (std::size_t i = 0; i < variables.size(); ++i)
    {
        if (i != 0u)
        {
            debug_statement.push_back(',');
        }
        debug_statement += "[";
        debug_statement += EscapeLuaQuotedString(variables[i]);
        debug_statement += "]=function() return ";
        debug_statement += variables[i];
        debug_statement += " end";
    }
    debug_statement += "}) end";
    out = prefix;
    out += debug_statement;
    out.push_back('\n');
    out += suffix;
    injection_line = line + 1;
    return true;
}

std::string SanitizeDebugValue(const std::string& value)
{
    std::string out;
    const std::size_t limit = 4096u;
    out.reserve(std::min<std::size_t>(value.size(), limit));
    for (std::size_t i = 0; i < value.size() && i < limit; ++i)
    {
        const unsigned char c = static_cast<unsigned char>(value[i]);
        if (c == '\n')
        {
            out += "\\n";
        }
        else if (c == '\r')
        {
            out += "\\r";
        }
        else if (c == '\t')
        {
            out += "\\t";
        }
        else if (c < 0x20u)
        {
            out.push_back(' ');
        }
        else
        {
            out.push_back(static_cast<char>(c));
        }
    }
    if (value.size() > limit)
    {
        out += "...";
    }
    return out;
}

const int kDebugMaxDepth = 2;
const std::size_t kDebugMaxTableItems = 8u;
const std::size_t kDebugMaxTableScan = 256u;
const std::size_t kDebugMaxNestedString = 80u;

std::string FormatDebugNumber(lua_Number value)
{
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.14g", static_cast<double>(value));
    return std::string(buffer);
}

std::string FormatDebugString(const char* data, std::size_t length, bool quote)
{
    if (data == nullptr)
    {
        return quote ? "\"\"" : std::string();
    }
    if (!quote)
    {
        return std::string(data, length);
    }
    std::string out;
    out.push_back('"');
    const std::size_t limit = std::min(length, kDebugMaxNestedString);
    for (std::size_t i = 0; i < limit; ++i)
    {
        const unsigned char c = static_cast<unsigned char>(data[i]);
        switch (c)
        {
            case '\\':
                out += "\\\\";
                break;
            case '"':
                out += "\\\"";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                if (c < 0x20u)
                {
                    char escaped[8];
                    std::snprintf(escaped, sizeof(escaped), "\\x%02x", static_cast<unsigned int>(c));
                    out += escaped;
                }
                else
                {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    if (length > limit)
    {
        out += "...";
    }
    out.push_back('"');
    return out;
}

std::string FormatLuaDebugValue(lua_State* L, int index, int depth, std::vector<const void*>& seen, bool top_level);

struct DebugTableEntry
{
    int key_kind = 0;  // 0 number, 1 string, 2 boolean, 3 other
    double number_key = 0.0;
    bool bool_key = false;
    std::string string_key;
    std::string key_text;
    long long array_index = 0;
    bool is_integer_key = false;
    std::string value_text;
};

bool DebugTableEntryLess(const DebugTableEntry& a, const DebugTableEntry& b)
{
    if (a.key_kind != b.key_kind)
    {
        return a.key_kind < b.key_kind;
    }
    if (a.key_kind == 0)
    {
        return a.number_key < b.number_key;
    }
    if (a.key_kind == 1)
    {
        return a.string_key < b.string_key;
    }
    if (a.key_kind == 2)
    {
        return a.bool_key < b.bool_key;
    }
    return a.key_text < b.key_text;
}

std::string FormatLuaDebugTable(lua_State* L, int table_index, int depth, std::vector<const void*>& seen)
{
    std::vector<DebugTableEntry> entries;
    bool scan_truncated = false;
    lua_pushnil(L);
    while (lua_next(L, table_index) != 0)
    {
        if (entries.size() >= kDebugMaxTableScan)
        {
            scan_truncated = true;
            lua_pop(L, 1);  // value
            lua_pop(L, 1);  // key
            break;
        }
        DebugTableEntry entry;
        const int key_type = lua_type(L, -2);
        if (key_type == LUA_TNUMBER)
        {
            entry.key_kind = 0;
            const lua_Number number_key = lua_tonumber(L, -2);
            entry.number_key = static_cast<double>(number_key);
            entry.key_text = "[" + FormatDebugNumber(number_key) + "]";
            if (std::floor(entry.number_key) == entry.number_key && entry.number_key >= 1.0 && entry.number_key <= 1000000.0)
            {
                entry.is_integer_key = true;
                entry.array_index = static_cast<long long>(entry.number_key);
            }
        }
        else if (key_type == LUA_TSTRING)
        {
            entry.key_kind = 1;
            std::size_t length = 0;
            const char* text = lua_tolstring(L, -2, &length);
            entry.string_key.assign(text != nullptr ? text : "", text != nullptr ? length : 0u);
            if (IsDebugIdentifier(entry.string_key))
            {
                entry.key_text = entry.string_key;
            }
            else
            {
                entry.key_text = "[" + FormatDebugString(entry.string_key.data(), entry.string_key.size(), true) + "]";
            }
        }
        else if (key_type == LUA_TBOOLEAN)
        {
            entry.key_kind = 2;
            entry.bool_key = lua_toboolean(L, -2) != 0;
            entry.key_text = entry.bool_key ? "[true]" : "[false]";
        }
        else
        {
            entry.key_kind = 3;
            entry.key_text = std::string("[") + lua_typename(L, key_type) + "]";
        }
        entry.value_text = FormatLuaDebugValue(L, lua_gettop(L), depth + 1, seen, false);
        lua_pop(L, 1);  // value
        entries.push_back(std::move(entry));
    }

    std::sort(entries.begin(), entries.end(), DebugTableEntryLess);
    bool is_array = !entries.empty();
    if (is_array)
    {
        for (std::size_t i = 0; i < entries.size(); ++i)
        {
            if (entries[i].key_kind != 0 || !entries[i].is_integer_key || entries[i].array_index != static_cast<long long>(i + 1u))
            {
                is_array = false;
                break;
            }
        }
    }
    const bool truncated = scan_truncated || entries.size() > kDebugMaxTableItems;
    const std::size_t shown = std::min(entries.size(), kDebugMaxTableItems);
    std::string out = "{";
    for (std::size_t i = 0; i < shown; ++i)
    {
        if (i != 0u)
        {
            out += ", ";
        }
        if (!is_array)
        {
            out += entries[i].key_text;
            out.push_back('=');
        }
        out += entries[i].value_text;
    }
    if (truncated)
    {
        if (shown != 0u)
        {
            out += ", ";
        }
        out += "...";
    }
    out.push_back('}');
    return out;
}

std::string FormatLuaDebugValue(lua_State* L, int index, int depth, std::vector<const void*>& seen, bool top_level)
{
    const int abs_index = AbsIndex(L, index);
    const int type = lua_type(L, abs_index);
    switch (type)
    {
        case LUA_TNIL:
            return "nil";
        case LUA_TBOOLEAN:
            return lua_toboolean(L, abs_index) != 0 ? "true" : "false";
        case LUA_TNUMBER:
            return FormatDebugNumber(lua_tonumber(L, abs_index));
        case LUA_TSTRING:
        {
            std::size_t length = 0;
            const char* data = lua_tolstring(L, abs_index, &length);
            return FormatDebugString(data, length, !top_level);
        }
        case LUA_TTABLE:
        {
            if (depth >= kDebugMaxDepth)
            {
                return "{...}";
            }
            const void* pointer = lua_topointer(L, abs_index);
            for (const void* existing : seen)
            {
                if (existing == pointer)
                {
                    return "<cycle>";
                }
            }
            seen.push_back(pointer);
            std::string text = FormatLuaDebugTable(L, abs_index, depth, seen);
            seen.pop_back();
            return text;
        }
        default:
            return lua_typename(L, type);
    }
}

int LuaDebugCapture(lua_State* L)
{
    Script* script = ScriptFromUpvalue(L);
    if (script == nullptr || !script->debug_enabled)
    {
        return 0;
    }
    if (!lua_istable(L, 1))
    {
        return 0;
    }
    script->debug_hit_count++;
    if (script->debug_captured_this_exec)
    {
        return 0;
    }
    script->debug_captured_this_exec = true;
    script->debug_values.clear();
    for (const std::string& name : script->debug_variables)
    {
        lua_getfield(L, 1, name.c_str());
        std::string value;
        if (lua_isfunction(L, -1))
        {
            if (lua_pcall(L, 0, 1, 0) != 0)
            {
                lua_pop(L, 1);  // error object
                value = "<error>";
            }
            else
            {
                std::vector<const void*> seen;
                value = FormatLuaDebugValue(L, lua_gettop(L), 0, seen, true);
                lua_pop(L, 1);
            }
        }
        else
        {
            std::vector<const void*> seen;
            value = FormatLuaDebugValue(L, lua_gettop(L), 0, seen, true);
            lua_pop(L, 1);
        }
        script->debug_values.emplace_back(name, SanitizeDebugValue(value));
    }
    script->debug_snapshot_valid = true;
    script->debug_snapshot_line = script->debug_line;
    script->debug_snapshot_frame = script->debug_exec_count;
    script->debug_error.clear();
    return 0;
}

bool CompileWithDebug(Runtime& rt,
                      Script* script,
                      const std::string& new_source,
                      bool update_source,
                      bool enabled,
                      int line,
                      const std::vector<std::string>& variables,
                      std::string& error)
{
    std::string instrumented;
    int injection_line = 0;
    if (enabled && !BuildInstrumentedSource(new_source, line, variables, instrumented, injection_line, error))
    {
        return false;
    }
    const std::string& compile_source = enabled ? instrumented : new_source;
    const std::string chunk_name = script->source_path.empty() ? "@" + script->id : "@" + script->source_path;
    int new_ref = LUA_NOREF;
    std::string load_error;
    if (!LoadSourceChunk(rt.L, script, compile_source, chunk_name, new_ref, load_error))
    {
        if (enabled)
        {
            load_error = AdjustLuaErrorLine(load_error, injection_line, line);
        }
        error = load_error;
        return false;
    }
    if (script->chunk_ref != LUA_NOREF)
    {
        luaL_unref(rt.L, LUA_REGISTRYINDEX, script->chunk_ref);
    }
    script->chunk_ref = new_ref;
    script->compiled = true;
    if (update_source)
    {
        script->source = new_source;
    }
    script->debug_enabled = enabled;
    script->debug_line = enabled ? line : 0;
    script->debug_variables = enabled ? variables : std::vector<std::string>();
    script->debug_instrumented_source = enabled ? instrumented : std::string();
    script->debug_injection_line = injection_line;
    script->debug_snapshot_valid = false;
    script->debug_snapshot_line = 0;
    script->debug_snapshot_frame = 0;
    script->debug_hit_count = 0;
    script->debug_error.clear();
    script->debug_values.clear();
    script->debug_captured_this_exec = false;
    script->last_error.clear();
    return true;
}

int LuaLoadFile(lua_State* L)
{
    Script* script = ScriptFromUpvalue(L);
    Runtime& rt = GetRuntime();
    if (script == nullptr || !rt.EffectiveAllowFile(script))
    {
        lua_pushnil(L);
        lua_pushliteral(L, "file access is disabled for this script");
        return 2;
    }
    const char* name = luaL_checkstring(L, 1);
    fs::path path;
    std::string error;
    if (!ResolveTrustedFile(rt, name, path, error))
    {
        lua_pushnil(L);
        lua_pushlstring(L, error.data(), error.size());
        return 2;
    }
    std::string source;
    if (!ReadScriptFile(path, rt.max_script_size, source, error))
    {
        lua_pushnil(L);
        lua_pushlstring(L, error.data(), error.size());
        return 2;
    }
    if (luaL_loadbuffer(L, source.data(), source.size(), path.string().c_str()) != 0)
    {
        return lua_error(L);
    }
    SetChunkEnvironment(L, -1, script->env_ref);
    return 1;
}

int LuaDofile(lua_State* L)
{
    Script* script = ScriptFromUpvalue(L);
    Runtime& rt = GetRuntime();
    if (script == nullptr || !rt.EffectiveAllowFile(script))
    {
        return luaL_error(L, "file access is disabled for this script");
    }
    const char* name = luaL_checkstring(L, 1);
    fs::path path;
    std::string error;
    if (!ResolveTrustedFile(rt, name, path, error))
    {
        return luaL_error(L, "%s", error.c_str());
    }
    std::string source;
    if (!ReadScriptFile(path, rt.max_script_size, source, error))
    {
        return luaL_error(L, "%s", error.c_str());
    }
    if (luaL_loadbuffer(L, source.data(), source.size(), path.string().c_str()) != 0)
    {
        return lua_error(L);
    }
    SetChunkEnvironment(L, -1, script->env_ref);
    lua_call(L, 0, LUA_MULTRET);
    return lua_gettop(L);
}

int LuaRequire(lua_State* L)
{
    Script* script = ScriptFromUpvalue(L);
    Runtime& rt = GetRuntime();
    if (script == nullptr || !rt.EffectiveAllowLuaModules(script))
    {
        return luaL_error(L, "Lua module loading is disabled for this script");
    }
    const char* raw_name = luaL_checkstring(L, 1);
    std::string name(raw_name);
    auto cached = script->required_modules.find(name);
    if (cached != script->required_modules.end())
    {
        lua_rawgeti(L, LUA_REGISTRYINDEX, cached->second);
        return 1;
    }
    std::string relative = name;
    std::replace(relative.begin(), relative.end(), '.', '/');
    relative += ".lua";
    fs::path found;
    bool has_found = false;
    std::string last_problem = "module not found in trusted directories";
    for (const fs::path& root : rt.trusted_paths)
    {
        fs::path candidate = root / relative;
        fs::path resolved;
        std::string error;
        if (ResolveTrustedFile(rt, candidate.string().c_str(), resolved, error))
        {
            found = resolved;
            has_found = true;
            break;
        }
        last_problem = error;
    }
    if (!has_found)
    {
        return luaL_error(L, "module '%s' not found: %s", name.c_str(), last_problem.c_str());
    }
    std::string source;
    std::string error;
    if (!ReadScriptFile(found, rt.max_script_size, source, error))
    {
        return luaL_error(L, "cannot load module '%s': %s", name.c_str(), error.c_str());
    }
    if (luaL_loadbuffer(L, source.data(), source.size(), found.string().c_str()) != 0)
    {
        return lua_error(L);
    }
    SetChunkEnvironment(L, -1, script->env_ref);
    if (lua_pcall(L, 0, 1, 0) != 0)
    {
        return lua_error(L);
    }
    if (lua_isnil(L, -1))
    {
        lua_pop(L, 1);
        lua_pushboolean(L, 1);
    }
    const int ref = luaL_ref(L, LUA_REGISTRYINDEX);
    lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
    script->required_modules[name] = ref;
    return 1;
}

int CreateEnvironment(lua_State* L, Script* script, const distimgui_ui_tunnel* ui)
{
    lua_newtable(L);
    const int env = lua_gettop(L);
    lua_pushvalue(L, env);
    lua_setfield(L, env, "_G");

    const char* const base_functions[] = {"assert", "error", "ipairs", "next", "pairs", "pcall", "select", "tonumber", "tostring", "type", "xpcall"};
    for (const char* name : base_functions)
    {
        lua_getglobal(L, name);
        if (!lua_isnil(L, -1))
        {
            lua_setfield(L, env, name);
        }
        else
        {
            lua_pop(L, 1);
        }
    }
    lua_getglobal(L, "unpack");
    if (lua_isfunction(L, -1))
    {
        lua_setfield(L, env, "unpack");
    }
    else
    {
        lua_pop(L, 1);
    }
    lua_getglobal(L, "_VERSION");
    if (lua_isstring(L, -1))
    {
        lua_setfield(L, env, "_VERSION");
    }
    else
    {
        lua_pop(L, 1);
    }

    auto copy_library = [L, env](const char* lib_name, const char* const* deny, int deny_count)
    {
        lua_getglobal(L, lib_name);
        if (!lua_istable(L, -1))
        {
            lua_pop(L, 1);
            return;
        }
        const int src = lua_gettop(L);
        lua_newtable(L);
        const int dst = lua_gettop(L);
        lua_pushnil(L);
        while (lua_next(L, src) != 0)
        {
            const char* key = lua_tostring(L, -2);
            bool blocked = false;
            if (key != nullptr)
            {
                for (int i = 0; i < deny_count; i++)
                {
                    if (std::strcmp(key, deny[i]) == 0)
                    {
                        blocked = true;
                        break;
                    }
                }
            }
            if (!blocked)
            {
                lua_pushvalue(L, -2);
                lua_pushvalue(L, -2);
                lua_settable(L, dst);
            }
            lua_pop(L, 1);
        }
        lua_setfield(L, env, lib_name);
        lua_pop(L, 1);
    };

    const char* const string_deny[] = {"dump"};
    const char* const math_deny[] = {"random", "randomseed"};
    copy_library("string", string_deny, 1);
    copy_library("math", math_deny, 2);
    copy_library("table", nullptr, 0);
    copy_library("coroutine", nullptr, 0);
    copy_library("utf8", nullptr, 0);
    copy_library("bit32", nullptr, 0);
    copy_library("bit", nullptr, 0);

    // os: only clock/difftime/time.
    lua_getglobal(L, "os");
    if (lua_istable(L, -1))
    {
        const int src = lua_gettop(L);
        lua_newtable(L);
        const int dst = lua_gettop(L);
        const char* const allowed[] = {"clock", "difftime", "time"};
        for (const char* name : allowed)
        {
            lua_getfield(L, src, name);
            if (!lua_isnil(L, -1))
            {
                lua_setfield(L, dst, name);
            }
            else
            {
                lua_pop(L, 1);
            }
        }
        lua_setfield(L, env, "os");
        lua_pop(L, 1);
    }
    else
    {
        lua_pop(L, 1);
    }

    // print / safe file and module loaders.
    lua_pushlightuserdata(L, script);
    lua_pushcclosure(L, &LuaPrint, 1);
    lua_setfield(L, env, "print");
    lua_pushlightuserdata(L, script);
    lua_pushcclosure(L, &LuaLoadFile, 1);
    lua_setfield(L, env, "loadfile");
    lua_pushlightuserdata(L, script);
    lua_pushcclosure(L, &LuaDofile, 1);
    lua_setfield(L, env, "dofile");
    lua_pushlightuserdata(L, script);
    lua_pushcclosure(L, &LuaRequire, 1);
    lua_setfield(L, env, "require");
    lua_pushlightuserdata(L, script);
    lua_pushcclosure(L, &LuaDebugCapture, 1);
    lua_setfield(L, env, "__distimgui_debug_capture");

    // Native module table; scripts access loaded modules via distimgui.modules[handle].
    lua_newtable(L);
    lua_newtable(L);
    lua_setfield(L, -2, "modules");
    lua_setfield(L, env, "distimgui");

    if (ui != nullptr && distimgui_lua::ImguiApiReady(ui))
    {
        distimgui_lua::RegisterImguiLibrary(L, env, ui);
    }
    return env;
}

/* ------------------------------------------------------------------ script lifecycle */

void ReleaseScriptRefs(lua_State* L, Script* script)
{
    if (L == nullptr || script == nullptr)
    {
        return;
    }
    if (script->chunk_ref != LUA_NOREF)
    {
        luaL_unref(L, LUA_REGISTRYINDEX, script->chunk_ref);
        script->chunk_ref = LUA_NOREF;
    }
    for (auto& entry : script->required_modules)
    {
        luaL_unref(L, LUA_REGISTRYINDEX, entry.second);
    }
    script->required_modules.clear();
    if (script->env_ref != LUA_NOREF)
    {
        luaL_unref(L, LUA_REGISTRYINDEX, script->env_ref);
        script->env_ref = LUA_NOREF;
    }
}

const distimgui_host_services* ActiveHost()
{
    Runtime& rt = GetRuntime();
#if defined(DISTIMGUILUA_DIRECT)
    (void)rt;
    return distimgui_host_services_instance();
#else
    return rt.host;
#endif
}

const distimgui_ui_tunnel* ActiveUi()
{
    Runtime& rt = GetRuntime();
#if defined(DISTIMGUILUA_DIRECT)
    (void)rt;
    return distimgui_host_ui_tunnel();
#else
    return rt.host != nullptr ? rt.host->ui : nullptr;
#endif
}

void ExecTimeoutHook(lua_State* L, lua_Debug*)
{
    Runtime& rt = GetRuntime();
    if (!rt.exec_active || rt.exec_deadline_ms <= 0)
    {
        return;
    }
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - rt.exec_start).count();
    if (elapsed >= rt.exec_deadline_ms)
    {
        rt.exec_timed_out = true;
        luaL_error(L, "script execution time limit exceeded (%d ms)", rt.exec_deadline_ms);
    }
}

}  // namespace

namespace distimgui_lua
{
void SetHost(const distimgui_host_services* host)
{
    GetRuntime().host = host;
}

bool LoadStringInternal(const char* id, const char* source, bool enabled, int line, const char* variables, const char* operation)
{
    Runtime& rt = GetRuntime();
    if (id == nullptr || id[0] == '\0' || source == nullptr)
    {
        rt.last_error = std::string(operation) + ": invalid arguments";
        return false;
    }
    const std::string source_text(source);
    if (rt.max_script_size != 0 && source_text.size() > rt.max_script_size)
    {
        rt.last_error = std::string(operation) + ": source exceeds the size limit";
        return false;
    }
    std::vector<std::string> debug_variables;
    std::string debug_parse_error;
    if (enabled && !ParseDebugVariables(variables, debug_variables, debug_parse_error))
    {
        rt.last_error = std::string(operation) + ": " + debug_parse_error;
        return false;
    }
    if (!rt.EnsureState())
    {
        return false;
    }
    auto existing = rt.scripts.find(id);
    if (existing != rt.scripts.end())
    {
        UnloadScript(id);
    }
    Script* script = new Script();
    script->id = id;
    script->source = source_text;
    lua_State* L = rt.L;
    CreateEnvironment(L, script, ActiveUi());
    script->env_ref = luaL_ref(L, LUA_REGISTRYINDEX);
    rt.scripts[id] = script;
    std::string error;
    if (!CompileWithDebug(rt, script, script->source, false, enabled, line, debug_variables, error))
    {
        script->compiled = false;
        rt.SetError(script, std::string(operation) + ": " + error);
        return false;
    }
    return true;
}

bool LoadFileInternal(const char* id, const char* path, bool enabled, int line, const char* variables, const char* operation)
{
    Runtime& rt = GetRuntime();
    if (id == nullptr || id[0] == '\0' || path == nullptr)
    {
        rt.last_error = std::string(operation) + ": invalid arguments";
        return false;
    }
    fs::path resolved;
    std::string error;
    if (!ResolveTrustedFile(rt, path, resolved, error))
    {
        rt.last_error = std::string(operation) + ": " + error;
        return false;
    }
    std::string source;
    if (!ReadScriptFile(resolved, rt.max_script_size, source, error))
    {
        rt.last_error = std::string(operation) + ": " + error;
        return false;
    }
    std::vector<std::string> debug_variables;
    std::string debug_parse_error;
    if (enabled && !ParseDebugVariables(variables, debug_variables, debug_parse_error))
    {
        rt.last_error = std::string(operation) + ": " + debug_parse_error;
        return false;
    }
    if (!rt.EnsureState())
    {
        return false;
    }
    auto existing = rt.scripts.find(id);
    if (existing != rt.scripts.end())
    {
        UnloadScript(id);
    }
    Script* script = new Script();
    script->id = id;
    script->source = source;
    script->source_path = resolved.string();
    script->base_dir = resolved.parent_path().string();
    lua_State* L = rt.L;
    CreateEnvironment(L, script, ActiveUi());
    script->env_ref = luaL_ref(L, LUA_REGISTRYINDEX);
    rt.scripts[id] = script;
    if (!CompileWithDebug(rt, script, script->source, false, enabled, line, debug_variables, error))
    {
        script->compiled = false;
        rt.SetError(script, std::string(operation) + ": " + error);
        return false;
    }
    return true;
}

bool LoadString(const char* id, const char* source)
{
    return LoadStringInternal(id, source, false, 0, nullptr, "LoadString");
}

bool LoadFile(const char* id, const char* path)
{
    return LoadFileInternal(id, path, false, 0, nullptr, "LoadFile");
}

bool LoadStringDebug(const char* id, const char* source, bool enabled, int line, const char* variables)
{
    return LoadStringInternal(id, source, enabled, line, variables, "LoadStringDebug");
}

bool LoadFileDebug(const char* id, const char* path, bool enabled, int line, const char* variables)
{
    return LoadFileInternal(id, path, enabled, line, variables, "LoadFileDebug");
}

bool CompileScript(const char* id)
{
    Runtime& rt = GetRuntime();
    Script* script = rt.Find(id);
    if (script == nullptr)
    {
        rt.last_error = "CompileScript: unknown script id";
        return false;
    }
    if (!rt.EnsureState())
    {
        return false;
    }
    std::string error;
    const std::vector<std::string> variables = script->debug_variables;
    if (!CompileWithDebug(rt, script, script->source, false, script->debug_enabled, script->debug_line, variables, error))
    {
        rt.SetError(script, "CompileScript: " + error);
        return false;
    }
    return true;
}

bool ScriptSetDebug(const char* id, bool enabled, int line, const char* variables)
{
    Runtime& rt = GetRuntime();
    Script* script = rt.Find(id);
    if (script == nullptr)
    {
        rt.last_error = "ScriptSetDebug: unknown script id";
        return false;
    }
    if (!rt.EnsureState())
    {
        return false;
    }
    std::vector<std::string> debug_variables;
    std::string error;
    if (enabled && !ParseDebugVariables(variables, debug_variables, error))
    {
        rt.SetError(script, "ScriptSetDebug: " + error);
        return false;
    }
    if (!CompileWithDebug(rt, script, script->source, false, enabled, line, debug_variables, error))
    {
        rt.SetError(script, "ScriptSetDebug: " + error);
        return false;
    }
    return true;
}

bool ScriptReloadFileDebug(const char* id, const char* path, bool enabled, int line, const char* variables)
{
    Runtime& rt = GetRuntime();
    Script* script = rt.Find(id);
    if (script == nullptr || path == nullptr)
    {
        rt.last_error = "ScriptReloadFileDebug: invalid arguments";
        return false;
    }
    fs::path resolved;
    std::string error;
    if (!ResolveTrustedFile(rt, path, resolved, error))
    {
        rt.SetError(script, "ScriptReloadFileDebug: " + error);
        return false;
    }
    std::string source;
    if (!ReadScriptFile(resolved, rt.max_script_size, source, error))
    {
        rt.SetError(script, "ScriptReloadFileDebug: " + error);
        return false;
    }
    if (!rt.EnsureState())
    {
        return false;
    }
    std::vector<std::string> debug_variables;
    if (enabled && !ParseDebugVariables(variables, debug_variables, error))
    {
        rt.SetError(script, "ScriptReloadFileDebug: " + error);
        return false;
    }
    if (!CompileWithDebug(rt, script, source, true, enabled, line, debug_variables, error))
    {
        rt.SetError(script, "ScriptReloadFileDebug: " + error);
        return false;
    }
    script->source_path = resolved.string();
    script->base_dir = resolved.parent_path().string();
    return true;
}

bool ScriptGetDebugSnapshotText(const char* id, std::string& out)
{
    Runtime& rt = GetRuntime();
    Script* script = rt.Find(id);
    out.clear();
    if (script == nullptr)
    {
        rt.last_error = "ScriptGetDebugSnapshot: unknown script id";
        return false;
    }
    out = "valid=";
    out += script->debug_snapshot_valid ? "1" : "0";
    out += "\nline=";
    out += std::to_string(script->debug_snapshot_line);
    out += "\nframe=";
    out += std::to_string(script->debug_snapshot_frame);
    out += "\nhits=";
    out += std::to_string(script->debug_hit_count);
    out += "\nerror=";
    out += SanitizeDebugValue(script->debug_error);
    out += "\n";
    for (const auto& entry : script->debug_values)
    {
        out += "var\t";
        out += entry.first;
        out += "\t";
        out += entry.second;
        out += "\n";
    }
    return true;
}

bool ExecScript(const char* id)
{
    Runtime& rt = GetRuntime();
    Script* script = rt.Find(id);
    if (script == nullptr)
    {
        rt.last_error = "ExecScript: unknown script id";
        return false;
    }
    if (!rt.EnsureState())
    {
        return false;
    }
    if (!script->compiled)
    {
        if (!CompileScript(id))
        {
            return false;
        }
    }
    if (rt.L == nullptr || script->chunk_ref == LUA_NOREF)
    {
        rt.SetError(script, "ExecScript: script is not compiled");
        return false;
    }
    lua_State* L = rt.L;
    script->debug_exec_count++;
    script->debug_captured_this_exec = false;
    rt.exec_start = Clock::now();
    rt.exec_deadline_ms = rt.exec_time_limit_ms;
    rt.exec_timed_out = false;
    rt.exec_active = true;
    rt.exec_output_bytes = 0;
    rt.ApplyJitMode();
    const bool use_hook = rt.exec_deadline_ms > 0 && !rt.jit_enabled;
    if (use_hook)
    {
        lua_sethook(L, &ExecTimeoutHook, LUA_MASKCOUNT, 10000);
    }
    lua_rawgeti(L, LUA_REGISTRYINDEX, script->chunk_ref);
    const int status = lua_pcall(L, 0, 0, 0);
    if (use_hook)
    {
        lua_sethook(L, nullptr, 0, 0);
    }
    rt.exec_active = false;
    if (status != 0)
    {
        std::string error = PopError(L);
        if (rt.exec_timed_out)
        {
            error = "script execution time limit exceeded (" + std::to_string(rt.exec_deadline_ms) + " ms)";
        }
        else if (script->debug_enabled)
        {
            error = AdjustLuaErrorLine(error, script->debug_injection_line, script->debug_line);
        }
        rt.SetError(script, "ExecScript: " + error);
        return false;
    }
    script->last_error.clear();
    rt.last_error.clear();
    return true;
}

bool UnloadScript(const char* id)
{
    Runtime& rt = GetRuntime();
    if (id == nullptr)
    {
        return false;
    }
    auto it = rt.scripts.find(id);
    if (it == rt.scripts.end())
    {
        return false;
    }
    Script* script = it->second;
    for (auto& entry : script->modules)
    {
        NativeModule* module = entry.second;
        if (module != nullptr)
        {
            if (module->host_plugin != nullptr)
            {
#if defined(DISTIMGUILUA_DIRECT)
                distimgui_plugin_handle* plugin = static_cast<distimgui_plugin_handle*>(module->host_plugin);
                distimgui_loader_plugin_shutdown(plugin);
                distimgui_loader_plugin_close(plugin);
#else
                const distimgui_host_services* host = ActiveHost();
                if (host != nullptr && host->plugin_close != nullptr)
                {
                    host->plugin_close(host->user, module->host_plugin);
                }
#endif
                module->host_plugin = nullptr;
            }
            delete module;
        }
    }
    script->modules.clear();
    ReleaseScriptRefs(rt.L, script);
    delete script;
    rt.scripts.erase(it);
    return true;
}

bool ClearScripts()
{
    Runtime& rt = GetRuntime();
    std::vector<std::string> ids;
    for (const auto& entry : rt.scripts)
    {
        ids.push_back(entry.first);
    }
    for (const std::string& id : ids)
    {
        UnloadScript(id.c_str());
    }
    return true;
}

void SetLogCallback(void (*callback)(void* user, int level, const char* text), void* user)
{
    Runtime& rt = GetRuntime();
    rt.log_callback = callback;
    rt.log_user = user;
}

void ClearTrustedPaths()
{
    GetRuntime().trusted_paths.clear();
}

bool AddTrustedPath(const char* path)
{
    Runtime& rt = GetRuntime();
    if (path == nullptr || path[0] == '\0')
    {
        return false;
    }
    fs::path input(path);
    if (HasParentComponent(input))
    {
        return false;
    }
    if (input.is_relative())
    {
        if (rt.root_path.empty())
        {
            return false;
        }
        input = rt.root_path / input;
    }
    std::error_code ec;
    fs::path canonical = fs::weakly_canonical(input, ec);
    if (ec || canonical.empty() || !fs::is_directory(canonical, ec) || ec)
    {
        return false;
    }
    rt.trusted_paths.push_back(canonical);
    return true;
}

void SetRootPath(const char* path)
{
    Runtime& rt = GetRuntime();
    rt.root_path.clear();
    if (path == nullptr || path[0] == '\0')
    {
        return;
    }
    std::error_code ec;
    fs::path canonical = fs::weakly_canonical(fs::path(path), ec);
    if (!ec && !canonical.empty() && fs::is_directory(canonical, ec) && !ec)
    {
        rt.root_path = canonical;
    }
}

void SetMemoryLimit(std::size_t bytes)
{
    Runtime& rt = GetRuntime();
    rt.memory_limit = bytes;
    rt.alloc.limit = bytes;
}

void SetExecTimeLimitMs(int milliseconds)
{
    GetRuntime().exec_time_limit_ms = milliseconds < 0 ? 0 : milliseconds;
}

void SetMaxScriptSize(std::size_t bytes)
{
    GetRuntime().max_script_size = bytes;
}

void SetMaxOutputSize(std::size_t bytes)
{
    GetRuntime().max_output_size = bytes;
}

void SetGlobalAllowFileAccess(bool allow)
{
    GetRuntime().allow_file_default = allow;
}

void SetGlobalAllowLuaModules(bool allow)
{
    GetRuntime().allow_lua_modules_default = allow;
}

void SetGlobalAllowNativeModules(bool allow)
{
    GetRuntime().allow_native_modules_default = allow;
}

bool ScriptSetAllowFileAccess(const char* id, bool allow)
{
    Runtime& rt = GetRuntime();
    Script* script = rt.Find(id);
    if (script == nullptr)
    {
        return false;
    }
    script->has_file_override = true;
    script->allow_file = allow;
    return true;
}

bool ScriptSetAllowLuaModules(const char* id, bool allow)
{
    Runtime& rt = GetRuntime();
    Script* script = rt.Find(id);
    if (script == nullptr)
    {
        return false;
    }
    script->has_lua_modules_override = true;
    script->allow_lua_modules = allow;
    return true;
}

bool ScriptSetAllowNativeModules(const char* id, bool allow)
{
    Runtime& rt = GetRuntime();
    Script* script = rt.Find(id);
    if (script == nullptr)
    {
        return false;
    }
    script->has_native_modules_override = true;
    script->allow_native_modules = allow;
    return true;
}

/* ------------------------------------------------------------------ native modules */

namespace
{
int SlotKind(const std::string& slot)
{
    if (slot == "int")
        return DISTIMGUI_ARG_INT;
    if (slot == "float")
        return DISTIMGUI_ARG_FLOAT;
    if (slot == "double")
        return DISTIMGUI_ARG_DOUBLE;
    if (slot == "bool")
        return DISTIMGUI_ARG_BOOL;
    if (slot == "str")
        return DISTIMGUI_ARG_STR;
    if (slot == "buf")
        return DISTIMGUI_ARG_BUF;
    if (slot == "vec2")
        return DISTIMGUI_ARG_VEC2;
    if (slot == "vec4")
        return DISTIMGUI_ARG_VEC4;
    if (slot == "ptr")
        return DISTIMGUI_ARG_PTR;
    return -1;
}

void CloseHostPlugin(void* plugin)
{
    if (plugin == nullptr)
    {
        return;
    }
#if defined(DISTIMGUILUA_DIRECT)
    distimgui_plugin_handle* handle = static_cast<distimgui_plugin_handle*>(plugin);
    distimgui_loader_plugin_shutdown(handle);
    distimgui_loader_plugin_close(handle);
#else
    const distimgui_host_services* host = ActiveHost();
    if (host != nullptr && host->plugin_close != nullptr)
    {
        host->plugin_close(host->user, plugin);
    }
#endif
}

int NativeCall(lua_State* L)
{
    NativeWidget* widget = static_cast<NativeWidget*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (widget == nullptr || widget->module == nullptr || !widget->module->loaded)
    {
        return luaL_error(L, "native module is not loaded");
    }
    Runtime& rt = GetRuntime();
    distimgui_arg args[16] = {};
    int int_storage[16] = {};
    float float_storage[16][4] = {};
    double double_storage[16] = {};
    char* string_storage[16] = {};
    char buffer_storage[16][4096] = {};
    int arg_count = 0;
    int lua_index = 1;
    const int top = lua_gettop(L);
    int slot_index = 0;
    for (const std::string& slot : widget->widget.slots)
    {
        if (slot_index >= 16)
        {
            return luaL_error(L, "too many module arguments");
        }
        const int kind = SlotKind(slot);
        if (kind < 0)
        {
            return luaL_error(L, "unsupported module slot kind '%s'", slot.c_str());
        }
        if (kind == DISTIMGUI_ARG_BUF)
        {
            buffer_storage[slot_index][0] = '\0';
            args[arg_count].kind = DISTIMGUI_ARG_BUF;
            args[arg_count].value = buffer_storage[slot_index];
            args[arg_count].capacity = static_cast<uint32_t>(sizeof(buffer_storage[slot_index]));
            arg_count++;
            slot_index++;
            continue;
        }
        if (lua_index > top)
        {
            if (slot_index < widget->widget.min_args)
            {
                return luaL_error(L, "too few arguments for module function '%s'", widget->widget.name.c_str());
            }
            break;
        }
        distimgui_arg& arg = args[arg_count];
        arg.kind = static_cast<uint32_t>(kind);
        switch (kind)
        {
            case DISTIMGUI_ARG_INT:
                int_storage[slot_index] = static_cast<int>(luaL_checknumber(L, lua_index++));
                arg.value = &int_storage[slot_index];
                break;
            case DISTIMGUI_ARG_BOOL:
                int_storage[slot_index] = lua_toboolean(L, lua_index++) ? 1 : 0;
                arg.value = &int_storage[slot_index];
                break;
            case DISTIMGUI_ARG_FLOAT:
                float_storage[slot_index][0] = static_cast<float>(luaL_checknumber(L, lua_index++));
                arg.value = &float_storage[slot_index][0];
                break;
            case DISTIMGUI_ARG_DOUBLE:
                double_storage[slot_index] = static_cast<double>(luaL_checknumber(L, lua_index++));
                arg.value = &double_storage[slot_index];
                break;
            case DISTIMGUI_ARG_STR:
                string_storage[slot_index] = const_cast<char*>(luaL_checkstring(L, lua_index++));
                arg.value = string_storage[slot_index];
                break;
            case DISTIMGUI_ARG_VEC2:
            case DISTIMGUI_ARG_VEC4:
            {
                const int components = kind == DISTIMGUI_ARG_VEC2 ? 2 : 4;
                if (lua_istable(L, lua_index))
                {
                    for (int c = 0; c < components; c++)
                    {
                        lua_rawgeti(L, lua_index, c + 1);
                        float_storage[slot_index][c] = static_cast<float>(lua_tonumber(L, -1));
                        lua_pop(L, 1);
                    }
                    lua_index++;
                }
                else
                {
                    for (int c = 0; c < components; c++)
                    {
                        float_storage[slot_index][c] = static_cast<float>(luaL_checknumber(L, lua_index++));
                    }
                }
                arg.value = float_storage[slot_index];
                arg.count = static_cast<uint32_t>(components);
                break;
            }
            case DISTIMGUI_ARG_PTR:
                arg.value = lua_touserdata(L, lua_index++);
                break;
            default:
                return luaL_error(L, "unsupported module slot kind '%s'", slot.c_str());
        }
        arg_count++;
        slot_index++;
    }
    int result = 0;
    int32_t code = DISTIMGUI_CALL_UNKNOWN_FUNCTION;
#if defined(DISTIMGUILUA_DIRECT)
    code = distimgui_tunnel_dispatch(widget->widget.module.c_str(), widget->widget.name.c_str(), args, static_cast<uint32_t>(arg_count), &result);
#else
    const distimgui_host_services* host = ActiveHost();
    if (host == nullptr || host->plugin_call == nullptr)
    {
        return luaL_error(L, "native module calls are unavailable");
    }
    code = host->plugin_call(host->user,
                             widget->module->host_plugin,
                             widget->widget.module.c_str(),
                             widget->widget.name.c_str(),
                             args,
                             static_cast<uint32_t>(arg_count),
                             &result);
#endif
    if (code != DISTIMGUI_CALL_OK)
    {
        return luaL_error(L, "module function '%s' failed with code %d", widget->widget.name.c_str(), static_cast<int>(code));
    }
    bool pushed_buffer = false;
    for (int i = 0; i < arg_count; i++)
    {
        if (args[i].kind == DISTIMGUI_ARG_BUF)
        {
            const char* text = static_cast<const char*>(args[i].value);
            lua_pushstring(L, text != nullptr ? text : "");
            pushed_buffer = true;
            break;
        }
    }
    if (pushed_buffer)
    {
        return 1;
    }
    if (widget->widget.returns == "bool")
    {
        lua_pushboolean(L, result != 0);
        return 1;
    }
    if (widget->widget.returns == "int" || widget->widget.returns == "float")
    {
        lua_pushnumber(L, static_cast<lua_Number>(result));
        return 1;
    }
    if (widget->widget.returns == "void" || widget->widget.returns.empty())
    {
        return 0;
    }
    lua_pushnumber(L, static_cast<lua_Number>(result));
    return 1;
}

}  // namespace

int LoadNativeModule(const char* script_id, const char* path)
{
    Runtime& rt = GetRuntime();
    Script* script = rt.Find(script_id);
    if (script == nullptr || path == nullptr || path[0] == '\0')
    {
        rt.last_error = "LoadNativeModule: invalid arguments";
        return 0;
    }
    if (!rt.EffectiveAllowNativeModules(script))
    {
        rt.SetError(script, "LoadNativeModule: native modules are disabled for this script");
        return 0;
    }
    void* plugin = nullptr;
    std::string manifest;
    std::string module_id;
#if defined(DISTIMGUILUA_DIRECT)
    distimgui_plugin_handle* handle = distimgui_loader_plugin_open(path);
    if (handle == nullptr)
    {
        rt.SetError(script, std::string("LoadNativeModule: ") + distimgui_loader_error());
        return 0;
    }
    const char* reason = nullptr;
    if (distimgui_loader_plugin_init(handle, distimgui_host_services_instance(), &reason) != DISTIMGUI_PLUGIN_OK)
    {
        rt.SetError(script, std::string("LoadNativeModule: ") + (reason != nullptr ? reason : "plugin init failed"));
        distimgui_loader_plugin_close(handle);
        return 0;
    }
    plugin = handle;
    const distimgui_plugin_info* info = distimgui_loader_plugin_info(handle);
    module_id = info != nullptr && info->module_id != nullptr ? info->module_id : "";
    manifest = distimgui_loader_plugin_manifest(handle);
#else
    const distimgui_host_services* host = ActiveHost();
    if (host == nullptr || host->version < 6u || host->plugin_open == nullptr)
    {
        rt.SetError(script, "LoadNativeModule: host services v6 module host is unavailable");
        return 0;
    }
    const char* reason = nullptr;
    plugin = host->plugin_open(host->user, path, &reason);
    if (plugin == nullptr)
    {
        rt.SetError(script, std::string("LoadNativeModule: ") + (reason != nullptr && reason[0] != '\0' ? reason : "plugin open failed"));
        return 0;
    }
    if (host->plugin_module_id != nullptr)
    {
        const char* id = host->plugin_module_id(host->user, plugin);
        module_id = id != nullptr ? id : "";
    }
    if (host->plugin_manifest != nullptr)
    {
        const char* text = host->plugin_manifest(host->user, plugin);
        manifest = text != nullptr ? text : "";
    }
#endif
    distimgui::manifest::Document document;
    std::string parse_error;
    if (!distimgui::manifest::parse(manifest.c_str(), document, &parse_error))
    {
        CloseHostPlugin(plugin);
        rt.SetError(script, "LoadNativeModule: invalid manifest: " + parse_error);
        return 0;
    }
    if (module_id.empty())
    {
        module_id = document.module_id;
    }
    if (!rt.EnsureState())
    {
        CloseHostPlugin(plugin);
        return 0;
    }
    NativeModule* module = new NativeModule();
    module->handle = script->next_module_handle++;
    module->host_plugin = plugin;
    module->module_id = module_id;
    module->manifest = manifest;
    module->document = document;
    module->loaded = true;
    for (const distimgui::manifest::Widget& widget : document.widgets)
    {
        NativeWidget* item = new NativeWidget();
        item->module = module;
        item->widget = widget;
        module->widgets.push_back(item);
    }
    script->modules[module->handle] = module;

    lua_State* L = rt.L;
    lua_rawgeti(L, LUA_REGISTRYINDEX, script->env_ref);
    lua_getfield(L, -1, "distimgui");
    lua_getfield(L, -1, "modules");
    lua_newtable(L);
    for (NativeWidget* item : module->widgets)
    {
        lua_pushlightuserdata(L, item);
        lua_pushcclosure(L, &NativeCall, 1);
        lua_setfield(L, -2, item->widget.name.c_str());
    }
    lua_pushstring(L, module->module_id.c_str());
    lua_setfield(L, -2, "module_id");
    lua_pushinteger(L, module->handle);
    lua_setfield(L, -2, "handle");
    lua_rawseti(L, -2, module->handle);
    lua_pop(L, 3);
    script->last_error.clear();
    return module->handle;
}

bool UnloadNativeModule(const char* script_id, int module_handle)
{
    Runtime& rt = GetRuntime();
    Script* script = rt.Find(script_id);
    if (script == nullptr)
    {
        return false;
    }
    auto it = script->modules.find(module_handle);
    if (it == script->modules.end() || it->second == nullptr || !it->second->loaded)
    {
        return false;
    }
    NativeModule* module = it->second;
    module->loaded = false;
    if (rt.L != nullptr && script->env_ref != LUA_NOREF)
    {
        lua_rawgeti(rt.L, LUA_REGISTRYINDEX, script->env_ref);
        lua_getfield(rt.L, -1, "distimgui");
        lua_getfield(rt.L, -1, "modules");
        lua_pushnil(rt.L);
        lua_rawseti(rt.L, -2, module_handle);
        lua_pop(rt.L, 3);
    }
    CloseHostPlugin(module->host_plugin);
    module->host_plugin = nullptr;
    return true;
}

void SetJitEnabled(bool enabled)
{
    Runtime& rt = GetRuntime();
    rt.jit_enabled = enabled;
    rt.ApplyJitMode();
}

std::string LastError()
{
    return GetRuntime().last_error;
}

std::string LastErrorForScript(const char* id)
{
    Runtime& rt = GetRuntime();
    Script* script = rt.Find(id);
    return script != nullptr ? script->last_error : rt.last_error;
}
}  // namespace distimgui_lua
