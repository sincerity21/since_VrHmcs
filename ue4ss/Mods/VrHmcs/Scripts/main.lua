-- VrHmcs thin UE4SS loader (no tick loop, no file polling).
-- Native DLL handles all hooks and reads the UEVR pose from lock-free shared memory.

local function get_mod_dir()
    local info = debug.getinfo(1, "S")
    local src = info and info.source or ""
    if src:sub(1, 1) == "@" then
        src = src:sub(2)
    end
    local script_dir = src:match("^(.*)[/\\][^/\\]+$")
    if not script_dir then
        return "."
    end
    local mod_dir = script_dir:match("^(.*)[/\\][^/\\]+$")
    return mod_dir or script_dir
end

local mod_dir = get_mod_dir()
local dll_path = mod_dir .. "\\VrHmcs.dll"

local init_fn, err = package.loadlib(dll_path, "luaopen_VrHmcs")
if not init_fn then
    print("[VrHmcs] Failed to load native DLL: " .. tostring(err) .. "\n")
    return
end

init_fn()
print("[VrHmcs] Native DLL v1.0.0 initialized from " .. dll_path .. "\n")

local reload_fn = package.loadlib(dll_path, "lua_VrHmcs_Reload")
local status_fn = package.loadlib(dll_path, "lua_VrHmcs_Status")

if RegisterConsoleCommandHandler then
    if reload_fn then
        RegisterConsoleCommandHandler("vrhmcs_reload", function()
            reload_fn()
            print("[VrHmcs] Reloaded VrHmcs.ini (see VrHmcs.log).\n")
            return true
        end)
    end
    if status_fn then
        RegisterConsoleCommandHandler("vrhmcs_status", function()
            status_fn()
            print("[VrHmcs] Wrote status snapshot to VrHmcs.log.\n")
            return true
        end)
    end
end
