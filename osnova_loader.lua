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

local pending = {}

local function now()
    local ok, value = pcall(function() return common.Time() end)
    if ok and type(value) == "number" then return value end
    return os.clock()
end

local function verify_pending()
    local t = now()
    for flag, request in pairs(pending) do
        if STATE[request.flag] == true then
            STATE[request.busy_flag] = false
            pending[flag] = nil
            log("loaded " .. request.filename)
        elseif t - request.started >= 10 then
            STATE[request.busy_flag] = false
            pending[flag] = nil
            log("timed out waiting for " .. request.filename .. " to initialize; check Aimware's Lua error output and script path")
        end
    end
end

callbacks.Register("Draw", "osnova_loader_verify", verify_pending)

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

    if type(fn) == "function" then
        ok, err = pcall(fn, filename)
    elseif client and type(client.Command) == "function" then
        -- Use the game-console route documented by Aimware's Lua API.
        ok, err = pcall(client.Command, "lua.load " .. filename, true)
    elseif gui and type(gui.Command) == "function" then
        -- Fallback for builds that expose the menu command but not client.Command.
        ok, err = pcall(gui.Command, "lua.load " .. filename)
    else
        ok, err = false, "no supported Lua script-loading route is available"
    end

    if not ok then
        STATE[busy_flag] = false
        log("failed to request " .. filename .. ": " .. tostring(err))
        return false
    end

    -- lua.load may execute after this callback returns. Keep the request
    -- pending and let the Draw verifier check the script's startup marker.
    if STATE[flag] == true then
        STATE[busy_flag] = false
        pending[flag] = nil
        log("loaded " .. filename)
        return true
    end

    STATE[busy_flag] = true
    pending[flag] = {
        filename = filename,
        flag = flag,
        busy_flag = busy_flag,
        started = now(),
    }
    log("queued " .. filename .. "; waiting for its startup marker")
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
    elseif client and type(client.Command) == "function" then
        ok, err = pcall(client.Command, "lua.unload " .. filename, true)
    elseif gui and type(gui.Command) == "function" then
        ok, err = pcall(gui.Command, "lua.unload " .. filename)
    else
        ok, err = false, "no supported Lua script-unloading route is available"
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
