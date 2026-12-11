-- Osnova bootstrap loader for Aimware V5.
-- Place this file beside osnova_aa.lua, osnova_gh.lua, and osnova_wb.lua
-- in Aimware's Lua Scripts directory, then enable this file as Autorun.

local STATE = rawget(_G, "__OSNOVA") or {}
_G.__OSNOVA = STATE

STATE.loader_version = "1.0.0"
STATE.loader_stopping = false

local FILES = {
    aa = "osnova_aa.lua",
    gh = "osnova_gh.lua",
    wb = "osnova_wb.lua",
}

local function log(message)
    print("[osnova loader] " .. tostring(message))
end

local function load_script(filename, flag, busy_flag)
    if STATE.loader_stopping then
        log("refusing to load " .. filename .. " during shutdown")
        return false
    end

    if STATE[flag] == true then
        return true
    end
    if STATE[busy_flag] then
        return false
    end

    local fn = rawget(_G, "LoadScript")
    local ok, err

    STATE[busy_flag] = true
    if type(fn) == "function" then
        ok, err = pcall(fn, filename)
    elseif gui and type(gui.Command) == "function" then
        -- Aimware V5 documents lua.load through its command interface; some
        -- builds do not expose the documented global LoadScript function.
        ok, err = pcall(gui.Command, "lua.load " .. filename)
    else
        ok, err = false, "neither LoadScript nor gui.Command is available"
    end
    STATE[busy_flag] = false

    if not ok then
        log("failed to request " .. filename .. ": " .. tostring(err))
        return false
    end

    -- Aimware's documented LoadScript has no return value. Each child script
    -- sets its marker after its callbacks are registered, so verify startup.
    if STATE[flag] ~= true then
        log(filename .. " did not report successful initialization")
        return false
    end

    log("loaded " .. filename)
    return true
end

local function unload_script(filename, flag)
    if STATE[flag] ~= true then
        return true
    end

    local fn = rawget(_G, "UnloadScript")
    local ok, err
    if type(fn) == "function" then
        ok, err = pcall(fn, filename)
    elseif gui and type(gui.Command) == "function" then
        ok, err = pcall(gui.Command, "lua.unload " .. filename)
    else
        ok, err = false, "neither UnloadScript nor gui.Command is available"
    end

    if not ok then
        log("failed to unload " .. filename .. ": " .. tostring(err))
        return false
    end

    -- Child Unload callbacks clear the marker. Do not silently claim it did.
    if STATE[flag] == true then
        log(filename .. " unload was requested, but its marker is still set")
        return false
    end

    log("unloaded " .. filename)
    return true
end

-- osnova_aa.lua already calls these methods when its helper checkboxes change.
STATE.load_gh = function()
    return load_script(FILES.gh, "gh_loaded", "loading_gh")
end
STATE.unload_gh = function()
    return unload_script(FILES.gh, "gh_loaded")
end
STATE.load_wb = function()
    return load_script(FILES.wb, "wb_loaded", "loading_wb")
end
STATE.unload_wb = function()
    return unload_script(FILES.wb, "wb_loaded")
end

local function shutdown_children()
    STATE.loader_stopping = true
    unload_script(FILES.wb, "wb_loaded")
    unload_script(FILES.gh, "gh_loaded")
    unload_script(FILES.aa, "aa_loaded")
end

callbacks.Register("Unload", "osnova_loader_unload", shutdown_children)

-- Bootstrap the AA script after publishing the helper loader API.
if not load_script(FILES.aa, "aa_loaded", "loading_aa") then
    log("AA did not start. Check that the Lua files are beside this loader and that the Aimware API supports LoadScript.")
end
