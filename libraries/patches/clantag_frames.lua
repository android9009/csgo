-- FemboyLose :: custom clantag frames
--
-- Original by Quit (sweephvh) for the #nl-decompiles thread, adapted for FemboyLose.
--
-- Rewrites the Neverlose clantag animation frames (vector at 0x42506C04 .. 0x42506C08,
-- 0x18-byte NLString entries) with a custom tag, and restores the original 26 frames
-- when disabled or on shutdown.
--
-- Install: drop into nl_cloud/luas next to neverlose-server.exe, toggle in the menu.

pcall(function()
    if _G.__custom_nl_clantag_restore then
        _G.__custom_nl_clantag_restore()
    end
end)

local ffi = require("ffi")

ffi.cdef[[
    int VirtualProtect(void* lpAddress, size_t dwSize, unsigned long flNewProtect, unsigned long* lpflOldProtect);
]]

local PAGE_EXECUTE_READWRITE = 0x40
local old_protect = ffi.new("unsigned long[1]")

local FRAME_BEGIN_PTR = 0x42506C04
local FRAME_END_PTR   = 0x42506C08

local ORIGINAL_FRAMES = {
    "", "", "|", "|\\", "|\\|",
    "n", "n3", "ne", "ne\\", "ne\\/",
    "nev", "nev3", "neve", "neve|", "neve|2",
    "never", "never|", "never|_", "neverl", "neverl0",
    "neverlo", "neverlo5", "neverlos", "neverlos3",
    "neverlose", "neverlose "
}

local state = {
    last_begin = 0,
    last_tag = "",
    last_enabled = false,
    last_apply_time = 0,
    suppress = false,
}

local function is_ptr(p)
    return p ~= nil and p >= 0x10000 and p <= 0xFFFFFFFF
end

local function read_u32(addr)
    local ok, v = pcall(function()
        return tonumber(ffi.cast("uint32_t*", addr)[0])
    end)

    if ok then
        return v
    end

    return 0
end

local function protect(addr, size)
    return ffi.C.VirtualProtect(
        ffi.cast("void*", addr),
        size,
        PAGE_EXECUTE_READWRITE,
        old_protect
    ) ~= 0
end

local function unprotect(addr, size)
    pcall(function()
        ffi.C.VirtualProtect(
            ffi.cast("void*", addr),
            size,
            old_protect[0],
            old_protect
        )
    end)
end

local function write_small_string(obj, text)
    text = tostring(text or "")

    if #text > 15 then
        text = text:sub(1, 15)
    end

    if not is_ptr(obj) then
        return false
    end

    if not protect(obj, 0x18) then
        return false
    end

    local ok = pcall(function()
        local bytes = ffi.cast("uint8_t*", obj)
        local len_ptr = ffi.cast("uint32_t*", obj + 0x10)
        local cap_ptr = ffi.cast("uint32_t*", obj + 0x14)

        for i = 0, 15 do
            bytes[i] = 0
        end

        for i = 1, #text do
            bytes[i - 1] = text:byte(i)
        end

        len_ptr[0] = #text
        cap_ptr[0] = 15
    end)

    unprotect(obj, 0x18)

    return ok
end

local function get_frame_vector()
    local beginp = read_u32(FRAME_BEGIN_PTR)
    local endp = read_u32(FRAME_END_PTR)

    if not is_ptr(beginp) or not is_ptr(endp) then
        return 0, 0, 0
    end

    local bytes = endp - beginp
    local count = math.floor(bytes / 0x18)

    if count <= 0 or count > 128 then
        return 0, 0, 0
    end

    return beginp, endp, count
end

local function make_frames(tag, count)
    local frames = {}

    tag = tostring(tag or "")
    tag = tag:gsub("\0", "")

    if #tag > 15 then
        tag = tag:sub(1, 15)
    end

    frames[#frames + 1] = ""
    frames[#frames + 1] = ""

    for i = 1, #tag do
        frames[#frames + 1] = tag:sub(1, i)
    end

    frames[#frames + 1] = tag
    frames[#frames + 1] = (tag .. " "):sub(1, 15)

    for i = #tag - 1, 1, -1 do
        frames[#frames + 1] = tag:sub(1, i)
    end

    while #frames < count do
        frames[#frames + 1] = tag
    end

    while #frames > count do
        table.remove(frames)
    end

    return frames
end

local function write_frames(frames)
    local beginp, _, count = get_frame_vector()

    if beginp == 0 or count == 0 then
        return false
    end

    for i = 0, count - 1 do
        write_small_string(beginp + i * 0x18, frames[i + 1] or "")
    end

    state.last_begin = beginp
    return true
end

local function apply_custom(tag)
    local _, _, count = get_frame_vector()

    if count == 0 then
        return false
    end

    local frames = make_frames(tag, count)
    return write_frames(frames)
end

local function restore_original()
    write_frames(ORIGINAL_FRAMES)
end

local accent = "\a" .. ui.get_style("Link Active"):to_hex()
local group = ui.create(accent .. "FemboyLose Clantag" .. "\aDEFAULT", 1)

local enabled = group:switch("Enable Custom Clantag")
    :tooltip("replaces the built in neverlose clantag")

local tag_input = group:input("Clantag", "  femboy.tw  ")
    :tooltip("max 15 characters")

local function get_tag()
    local ok, value = pcall(function()
        return tag_input:get()
    end)

    if ok then
        return tostring(value or "")
    end

    return "  femboy.tw  "
end

local function update_now()
    if state.suppress then
        return
    end

    if enabled:get() then
        local tag = get_tag()

        if tag == "" then
            tag = " "
        end

        apply_custom(tag)

        state.last_tag = tag
        state.last_enabled = true
    else
        if state.last_enabled then
            restore_original()
        end

        state.last_enabled = false
    end
end

enabled:set_callback(function()
    update_now()
end, true)

tag_input:set_callback(function()
    if enabled:get() then
        update_now()
    end
end, true)

events.render(function()
    local enabled_now = enabled:get()

    if not enabled_now then
        if state.last_enabled then
            restore_original()
            state.last_enabled = false
        end

        return
    end

    local beginp = read_u32(FRAME_BEGIN_PTR)
    local tag = get_tag()

    if tag == "" then
        tag = " "
    end

    local realtime = globals.realtime or 0
    local should_reapply =
        beginp ~= 0 and (
            beginp ~= state.last_begin or
            tag ~= state.last_tag or
            realtime - state.last_apply_time > 1.0
        )

    if should_reapply then
        if apply_custom(tag) then
            state.last_tag = tag
            state.last_apply_time = realtime
            state.last_enabled = true
        end
    end
end)

function _G.__fbl_clantag_restore()
    _G.__custom_nl_clantag_restore()
end

function _G.__custom_nl_clantag_restore()
    pcall(function()
        restore_original()
    end)
end

events.shutdown(function()
    _G.__custom_nl_clantag_restore()
end)