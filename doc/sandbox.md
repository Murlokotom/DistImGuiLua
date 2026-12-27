# Sandbox model

DistImGuiLua is designed to run untrusted scripts safely while allowing the host to grant more
capability per script.

## Filesystem

- Host calls (`LoadFile`) and script calls (`loadfile`, `dofile`, `require`) share the same path
  policy: a configured root directory for relative paths, and a list of canonical trusted
  directories. Any path containing a `..` component is rejected before resolution.
- Paths are canonicalized (`weakly_canonical`) and checked component-wise against every trusted
  directory; symlinks pointing outside the trusted tree are therefore rejected.
- Bytecode (`ESC Lua` signature) is rejected both for host files and for Lua `loadfile`/`dofile`.
- File access is disabled by default for scripts; enable globally with
  `SetGlobalAllowFileAccess(true)` or for one script with `ScriptSetAllowFileAccess(id, true)`.
  `require` for Lua modules has its own switch (`SetGlobalAllowLuaModules` /
  `ScriptSetAllowLuaModules`) and searches only `trusted_dir/<module path>.lua`.

## Standard libraries

Only a whitelist is copied into each script environment: safe `base` functions, a custom `print`,
safe `loadfile`/`dofile`/`require`, `string` minus `dump`, `table`, `math` minus
`random`/`randomseed`, `coroutine`, `os.clock`/`difftime`/`time`, and optional `utf8`/`bit*`.
Metatable/raw access, environment functions, `load`/`loadstring`, `collectgarbage`, `io`,
`package`, `debug`, `ffi` and `jit` are absent. The tables are copied element-wise so a script
cannot mutate the shared library tables.

## Resource limits

- **Memory** is enforced by a custom Lua allocator with a global limit for the shared state
  (default 16 MiB). Exceeding it makes Lua raise a memory error, returned through `LastError`.
- **Time** is enforced per `ExecScript` by a `LUA_MASKCOUNT` hook and a monotonic deadline (default
  100 ms). Because LuaJIT traces bypass count hooks, the JIT compiler is disabled by default;
  `SetJitEnabled(true)` is an explicit opt-in for trusted scripts.
- **Source size** is limited before compile (default 256 KiB) and **print output** is truncated per
  message and capped per execution (default 64 KiB).

All limits are global settings shared by every script, as requested for a single shared state.

## Native modules

Native module loading is a host-controlled C++ API (`LoadNativeModule`). It is disabled by default;
the host enables it globally (`SetGlobalAllowNativeModules`) or per script
(`ScriptSetAllowNativeModules`). Loaded plugins are executed on the host's services table and
widget tunnel; unloading invalidates existing Lua module tables.
