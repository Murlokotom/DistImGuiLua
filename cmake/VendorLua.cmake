# Pinned LuaJIT source and CMake build helper. Sources are downloaded at configure time into
# CACHE_DIR/lua and verified by SHA-256, matching the vendoring policy of the other plugins.
# A future Lua 5.4 backend uses the same adapter boundary in src/lua_backend.h.

set(DISTIMGUILUA_LUAJIT_CMAKE_COMMIT "f0f1650127ba9d6c0efdea49b38c21d3902030d0")
set(DISTIMGUILUA_LUAJIT_CMAKE_URL "https://github.com/zhaozg/luajit-cmake/archive/${DISTIMGUILUA_LUAJIT_CMAKE_COMMIT}.zip")
set(DISTIMGUILUA_LUAJIT_CMAKE_SHA256 "f363a103a7a9e877f9bb83e1aed6d20ec12bdb937b196b676673152e70385865")
set(DISTIMGUILUA_LUAJIT_COMMIT "b82d612fe6d4d9901e63cb9fb9d7ddd201b03180")
set(DISTIMGUILUA_LUAJIT_URL "https://github.com/LuaJIT/LuaJIT/archive/${DISTIMGUILUA_LUAJIT_COMMIT}.zip")
set(DISTIMGUILUA_LUAJIT_SHA256 "2b9dd947e6207003aaaa3b37417501fbeff006daac1d1316ebf28cdfe5ce56ef")

set(CACHE_DIR "${CMAKE_BINARY_DIR}/_vendor" CACHE PATH "Download cache for third-party source archives")

function(_distimgui_lua_fetch out_dir cache_name url sha256 extracted_name marker)
    set(_cache "${CACHE_DIR}/${cache_name}")
    set(_zip "${_cache}/${cache_name}.zip")
    set(_src "${_cache}/${extracted_name}")
    file(MAKE_DIRECTORY "${_cache}")
    if(EXISTS "${_src}/${marker}")
        set(${out_dir} "${_src}" PARENT_SCOPE)
        return()
    endif()
    set(_existing "")
    if(EXISTS "${_zip}")
        file(SHA256 "${_zip}" _existing)
    endif()
    if(NOT _existing STREQUAL "${sha256}")
        message(STATUS "DistImGuiLua: downloading ${cache_name}")
        file(DOWNLOAD "${url}" "${_zip}" EXPECTED_HASH "SHA256=${sha256}" STATUS _status TLS_VERIFY ON)
        list(GET _status 0 _code)
        list(GET _status 1 _message)
        if(NOT _code EQUAL 0)
            message(FATAL_ERROR "DistImGuiLua: cannot download ${url}: ${_message}")
        endif()
    endif()
    file(ARCHIVE_EXTRACT INPUT "${_zip}" DESTINATION "${_cache}")
    if(NOT EXISTS "${_src}/${marker}")
        message(FATAL_ERROR "DistImGuiLua: ${cache_name} archive did not contain ${_src}/${marker}")
    endif()
    set(${out_dir} "${_src}" PARENT_SCOPE)
endfunction()

function(distimgui_lua_provide_luajit)
    _distimgui_lua_fetch(_lua_build_src "luajit-cmake" "${DISTIMGUILUA_LUAJIT_CMAKE_URL}"
        "${DISTIMGUILUA_LUAJIT_CMAKE_SHA256}"
        "luajit-cmake-${DISTIMGUILUA_LUAJIT_CMAKE_COMMIT}" "LuaJIT.cmake")
    _distimgui_lua_fetch(_luajit_src "luajit" "${DISTIMGUILUA_LUAJIT_URL}"
        "${DISTIMGUILUA_LUAJIT_SHA256}"
        "LuaJIT-${DISTIMGUILUA_LUAJIT_COMMIT}" "src/luajit_rolling.h")
    set(_lua_build_bin "${CMAKE_BINARY_DIR}/luajit-cmake")
    set(LUAJIT_DIR "${_luajit_src}" CACHE PATH "LuaJIT source directory" FORCE)
    set(LUAJIT_BUILD_EXE OFF CACHE BOOL "Do not build the LuaJIT executable" FORCE)
    set(LUAJIT_SETUP_INCLUDE_DIR OFF CACHE BOOL "Do not pollute parent scope include variables" FORCE)
    set(LUAJIT_ENABLE_LUA52COMPAT ON CACHE BOOL "LuaJIT 5.2 compatibility mode" FORCE)
    add_subdirectory("${_lua_build_src}" "${_lua_build_bin}" EXCLUDE_FROM_ALL)
    if(NOT TARGET luajit::lib)
        message(FATAL_ERROR "DistImGuiLua: luajit-cmake did not define luajit::lib")
    endif()
    # The generated luajit.h lives in the luajit-cmake binary directory; expose build and install
    # include paths without leaking absolute source paths into the installed package.
    set(_luajit_headers_inc "$<BUILD_INTERFACE:${_luajit_src}/src>;$<BUILD_INTERFACE:${_lua_build_bin}>;$<INSTALL_INTERFACE:include/luajit>")
    set_target_properties(libluajit PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${_luajit_headers_inc}")
    set_target_properties(luajit-header PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${_luajit_headers_inc}")
    if(STATIC OR SHARED)
        install(TARGETS libluajit luajit-header
            EXPORT DistImGuiLuaTargets
            ARCHIVE DESTINATION lib
            LIBRARY DESTINATION lib
            RUNTIME DESTINATION bin)
        install(FILES
            "${_luajit_src}/src/lua.h"
            "${_luajit_src}/src/luaconf.h"
            "${_luajit_src}/src/lualib.h"
            "${_luajit_src}/src/lauxlib.h"
            "${_lua_build_bin}/luajit.h"
            DESTINATION include/luajit)
    endif()
    set(DISTIMGUILUA_LUAJIT_BIN_DIR "${_lua_build_bin}" PARENT_SCOPE)
endfunction()
