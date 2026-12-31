#pragma once

#include "host/distimgui_host.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace distimgui_lua
{
void SetHost(const distimgui_host_services* host);

bool LoadString(const char* id, const char* source);
bool LoadFile(const char* id, const char* path);
bool LoadStringDebug(const char* id, const char* source, bool enabled, int line, const char* variables);
bool LoadFileDebug(const char* id, const char* path, bool enabled, int line, const char* variables);
bool CompileScript(const char* id);
bool ExecScript(const char* id);
bool UnloadScript(const char* id);
bool ClearScripts();
bool ScriptSetDebug(const char* id, bool enabled, int line, const char* variables);
bool ScriptReloadFileDebug(const char* id, const char* path, bool enabled, int line, const char* variables);
bool ScriptGetDebugSnapshotText(const char* id, std::string& out);

void SetLogCallback(void (*callback)(void* user, int level, const char* text), void* user);
void ClearTrustedPaths();
bool AddTrustedPath(const char* path);
void SetRootPath(const char* path);
void SetMemoryLimit(std::size_t bytes);
void SetExecTimeLimitMs(int milliseconds);
void SetMaxScriptSize(std::size_t bytes);
void SetMaxOutputSize(std::size_t bytes);
void SetJitEnabled(bool enabled);
void SetGlobalAllowFileAccess(bool allow);
void SetGlobalAllowLuaModules(bool allow);
void SetGlobalAllowNativeModules(bool allow);

bool ScriptSetAllowFileAccess(const char* id, bool allow);
bool ScriptSetAllowLuaModules(const char* id, bool allow);
bool ScriptSetAllowNativeModules(const char* id, bool allow);

int LoadNativeModule(const char* script_id, const char* path);
bool UnloadNativeModule(const char* script_id, int module);

std::string LastError();
std::string LastErrorForScript(const char* id);
}  // namespace distimgui_lua
