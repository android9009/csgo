-- FemboyLose :: forced backtrack window (0.200s / +1 tick)
--
-- Original by Quit (sweephvh) for the #nl-decompiles thread, adapted for FemboyLose.
--
-- Neverlose builds the backtrack record window as 0.200000003 - interval_per_tick.
-- NOPing the two subtractions below keeps it at a flat 0.200000003, which is one
-- extra tick of usable backtrack. Same patch is applied natively by the loader in
-- neverlose/backtrack_fix.cpp; this script is for the Lua-only route.
--
-- Install: drop into nl_cloud/luas next to neverlose-server.exe, toggle in the menu.

--[[
414B430F:
	original: F3 0F 5C C8		-- subss xmm1,xmm0
	patched:  90 90 90 90		-- nop nop nop nop nop

414B43B3:
	original: F3 0F 5C 50 20	-- subss xmm2,[eax+20]
	patched:  90 90 90 90 90	-- nop nop nop nop nop
]]

pcall(function()
    if _G.__full_bt_020_restore then
        _G.__full_bt_020_restore()
    end
end)

local ffi = require("ffi")

ffi.cdef[[
    int VirtualProtect(void* lpAddress, size_t dwSize, unsigned long flNewProtect, unsigned long* lpflOldProtect);
    int FlushInstructionCache(void* hProcess, const void* lpBaseAddress, size_t dwSize);
    void* GetCurrentProcess(void);
]]

local PAGE_EXECUTE_READWRITE = 0x40
local old_protect = ffi.new("unsigned long[1]")

local PATCHES = {
    {
        addr = 0x414B430F,
        orig = {0xF3, 0x0F, 0x5C, 0xC8},
        repl = {0x90, 0x90, 0x90, 0x90},
    },
    {
        addr = 0x414B43B3,
        orig = {0xF3, 0x0F, 0x5C, 0x50, 0x20},
        repl = {0x90, 0x90, 0x90, 0x90, 0x90},
    }
}

local state = {
    suppress_callback = false,
}

local function read_bytes(addr, size)
    local ok, result = pcall(function()
        local out = {}
        local p = ffi.cast("uint8_t*", addr)

        for i = 0, size - 1 do
            out[#out + 1] = tonumber(p[i])
        end

        return out
    end)

    if ok then
        return result
    end

    return nil
end

local function same_bytes(a, b)
    if not a or not b or #a ~= #b then
        return false
    end

    for i = 1, #a do
        if a[i] ~= b[i] then
            return false
        end
    end

    return true
end

local function protect(addr, size)
    return ffi.C.VirtualProtect(
        ffi.cast("void*", addr),
        size,
        PAGE_EXECUTE_READWRITE,
        old_protect
    ) ~= 0
end

local function flush(addr, size)
    pcall(function()
        ffi.C.FlushInstructionCache(
            ffi.C.GetCurrentProcess(),
            ffi.cast("const void*", addr),
            size
        )
    end)
end

local function write_bytes(addr, bytes)
    if not bytes or #bytes == 0 then
        return false
    end

    if not protect(addr, #bytes) then
        return false
    end

    local ok = pcall(function()
        local p = ffi.cast("uint8_t*", addr)

        for i = 1, #bytes do
            p[i - 1] = bytes[i]
        end
    end)

    ffi.C.VirtualProtect(
        ffi.cast("void*", addr),
        #bytes,
        old_protect[0],
        old_protect
    )

    flush(addr, #bytes)
    return ok
end

local function patch_state(p)
    local cur = read_bytes(p.addr, #p.orig)

    if not cur then
        return "unreadable"
    end

    if same_bytes(cur, p.orig) then
        return "original"
    end

    if same_bytes(cur, p.repl) then
        return "patched"
    end

    return "unknown"
end

local function get_overall_state()
    local any_original = false
    local any_patched = false

    for _, p in ipairs(PATCHES) do
        local s = patch_state(p)

        if s == "original" then
            any_original = true
        elseif s == "patched" then
            any_patched = true
        else
            return "unknown"
        end
    end

    if any_patched and not any_original then
        return "patched"
    end

    if any_original and not any_patched then
        return "original"
    end

    return "mixed"
end

local function apply_patch()
    for _, p in ipairs(PATCHES) do
        local s = patch_state(p)

        if s == "patched" then
            -- already patched
        elseif s == "original" then
            if not write_bytes(p.addr, p.repl) then
                return false
            end
        else
            return false
        end
    end

    return true
end

local function restore_patch()
    for _, p in ipairs(PATCHES) do
        local s = patch_state(p)

        if s == "original" then
            -- already restored
        elseif s == "patched" then
            if not write_bytes(p.addr, p.orig) then
                return false
            end
        else
            return false
        end
    end

    return true
end

local accent = "\a" .. ui.get_style("Link Active"):to_hex()
local group = ui.create(accent .. "FemboyLose Backtrack" .. "\aDEFAULT", 1)

local enabled = group:switch("Force 0.200s backtrack window")
    :tooltip(
        "NOPs the two 1 tick subtracts before the backtrack record builder.\n\n" ..
        "Original: 0.200000003 - interval_per_tick\n" ..
        "Fixed:    0.200000003"
    )

enabled:set_callback(function(ref)
    if state.suppress_callback then
        return
    end

    if ref:get() then
        local ok = apply_patch()

        if not ok then
            state.suppress_callback = true
            pcall(function()
                ref:set(false)
            end)
            state.suppress_callback = false
        end
    else
        restore_patch()
    end
end, true)

function _G.__fbl_backtrack_restore()
    _G.__full_bt_020_restore()
end

function _G.__full_bt_020_restore()
    pcall(function()
        restore_patch()
    end)
end

events.shutdown(function()
    _G.__full_bt_020_restore()
end)

-- Sync checkbox with current bytes on script load.
do
    local s = get_overall_state()

    state.suppress_callback = true
    pcall(function()
        enabled:set(s == "patched")
    end)
    state.suppress_callback = false
end
