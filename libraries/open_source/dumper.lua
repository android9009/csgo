-- [[nl-dumper v2]]
--
-- Dumps everything the ragebot work needs to know about this build of the
-- cheat, from inside the cheat:
--
--   * the whole native menu tree (settings, hashes, vtables, values) walked
--     straight out of memory, so it does not depend on knowing any label;
--   * a label for every node, via the cheat's own localizer;
--   * the ragebot paths we already know, with their current values;
--   * netvar offsets (dormant, tickbase, sim time, last shot time, ...);
--   * the cvars the exploits depend on (sv_maxusrcmdprocessticks, sv_maxunlag);
--   * double tap / exploit state and the lag record database shape.
--
-- Runs as a script (printed to the console and written next to the cheat) and
-- can also be pulled in with require('dumper'). When it is required by another
-- script and you do not want the automatic dump, set
--
--     __nl_dumper_autorun = false
--
-- before the require.
--
-- Everything is wrapped: a missing API only produces a line in the report, it
-- never breaks the load.

local M = {}

local ffi = rawget(_G, 'ffi') or pcall(require, 'ffi') and require('ffi') or nil

function M.log(...)
    local parts = {}
    for index = 1, select('#', ...) do
        parts[#parts + 1] = tostring(select(index, ...))
    end
    local line = table.concat(parts, ' ')
    if type(print) == 'function' then
        pcall(print, line)
    end
    return line
end

--------------------------------------------------------------------- menu tree
-- nl_menu layout, verified against this image (neverlose/nl_menu.h):
--   +0x00 vtable      +0x08 flags      +0x0C hash      +0x10 key
--   +0x54 alpha       +0x5C parent     +0x88 children_begin / +0x8C end
--   +0xA8 icon (char[16] + len + cap)  +0xC0 column
-- Typed controls (bool/slider) are not containers: bool keeps its value at
-- +0xBC, with a Lua override at +0xBD enabled by +0xBE.

local SIDEBAR_POINTER = 0x424F639C
local SIDEBAR_VTABLE = 0x4206A674
local BOOL_VTABLE = 0x4206B564
local NODE_SIZE = 0xC8

local function u32(address)
    return ffi.cast('uint32_t*', address)[0]
end

local function u8(address)
    return ffi.cast('uint8_t*', address)[0]
end

local function ptr(address)
    return tonumber(ffi.cast('uintptr_t', ffi.cast('void**', address)[0]))
end

local function read_string(address, limit)
    if address == 0 then
        return ''
    end
    local out = {}
    for index = 0, (limit or 31) - 1 do
        local character = u8(address + index)
        if character == 0 then
            break
        end
        if character < 32 or character > 126 then
            return table.concat(out) .. '?'
        end
        out[#out + 1] = string.char(character)
    end
    return table.concat(out)
end

local function children_of(node)
    local first = ptr(node + 0x88)
    local last = ptr(node + 0x8C)
    local capacity = ptr(node + 0x90)
    if first == 0 or last <= first or capacity < last then
        return {}
    end
    local count = math.floor((last - first) / 4)
    if count > 512 then
        return {}
    end
    local list = {}
    for index = 0, count - 1 do
        local child = ptr(first + index * 4)
        if child ~= 0 then
            list[#list + 1] = child
        end
    end
    return list
end

-- Every localizer shape we can think of, so the dump carries labels even when
-- the API differs from the one we expect.
local function label_of(hash)
    if type(ui) ~= 'table' or type(ui.localize) ~= 'function' then
        return nil
    end
    local attempts = {
        function() return ui.localize(hash) end,
        function() return ui.localize(string.format('0x%08X', hash)) end,
        function() return ui.localize(string.format('%08x', hash)) end,
    }
    for _, attempt in ipairs(attempts) do
        local ok, value = pcall(attempt)
        if ok and type(value) == 'string' and value ~= '' and not value:match('^%s*$') then
            return value
        end
    end
    return nil
end

local function value_of(node)
    local vtable = ptr(node + 0x00)
    if vtable == BOOL_VTABLE then
        local base = u8(node + 0xBC)
        local override = u8(node + 0xBD)
        local override_on = u8(node + 0xBE)
        if override_on ~= 0 then
            return tostring(override ~= 0), 'bool(override)'
        end
        return tostring(base ~= 0), 'bool'
    end
    return nil, nil
end

function M.dump_menu(limit_per_node)
    local out = {}
    local root = ptr(SIDEBAR_POINTER)
    if root == 0 then
        out[#out + 1] = 'menu: sidebar pointer is null (menu not built yet)'
        return out
    end
    local vtable = ptr(root + 0x00)
    out[#out + 1] = string.format('menu: root=%#010x vtable=%#010x%s',
        root, vtable, vtable == SIDEBAR_VTABLE and '' or ' (unexpected vtable)')

    local seen = {}
    local stack = { { node = root, depth = 0, path = '' } }
    local visited = 0

    while #stack > 0 do
        local item = table.remove(stack)
        local node = item.node
        if not seen[node] and visited < (limit_per_node or 4000) then
            seen[node] = true
            visited = visited + 1

            local hash = u32(node + 0x0C)
            local key = u32(node + 0x10)
            local flags = u32(node + 0x08)
            local icon = read_string(ptr(node + 0xA8), 16)
            local node_vtable = ptr(node + 0x00)
            local value, kind = value_of(node)
            local label = label_of(hash)

            local indent = string.rep('  ', item.depth)
            local line = string.format('%s%#010x hash=%#010x key=%#010x vt=%#010x flags=%#06x icon=%q',
                indent, node, hash, key, node_vtable, flags, icon)
            if kind then
                line = line .. ' ' .. kind .. '=' .. value
            end
            if label then
                line = line .. ' label=' .. label
            end
            out[#out + 1] = line

            local kids = children_of(node)
            for index = #kids, 1, -1 do
                stack[#stack + 1] = {
                    node = kids[index],
                    depth = item.depth + 1,
                    path = item.path,
                }
            end
        end
    end

    out[#out + 1] = string.format('menu: %d node(s) walked', visited)
    return out
end

----------------------------------------------------------- known ragebot paths
-- Paths that are already used by the shipped libraries, so a false here means
-- "this build names it differently", not "the setting does not exist".
local RAGEBOT_PATHS = {
    { 'Aimbot', 'Ragebot', 'Main', 'Double Tap' },
    { 'Aimbot', 'Ragebot', 'Main', 'Hide Shots' },
    { 'Aimbot', 'Ragebot', 'Main', 'Double Tap', 'Lag Options' },
    { 'Aimbot', 'Ragebot', 'Main', 'Hide Shots', 'Options' },
    { 'Aimbot', 'Ragebot', 'Main', 'Minimum Damage' },
    { 'Aimbot', 'Ragebot', 'Main', 'Minimum Damage Override' },
    { 'Aimbot', 'Ragebot', 'Main', 'Hit Chance' },
    { 'Aimbot', 'Ragebot', 'Main', 'Hitscan' },
    { 'Aimbot', 'Ragebot', 'Main', 'Hitscan', 'Body Aim' },
    { 'Aimbot', 'Ragebot', 'Main', 'Hitscan', 'Point Scale' },
    { 'Aimbot', 'Ragebot', 'Main', 'Damage Override' },
    { 'Aimbot', 'Ragebot', 'Accuracy', 'Hit Chance' },
    { 'Aimbot', 'Ragebot', 'Accuracy', 'Hit Chance', 'Auto Stop' },
    { 'Aimbot', 'Ragebot', 'Accuracy', 'Max Backtrack' },
    { 'Aimbot', 'Ragebot', 'Accuracy', 'Max Backtrack', 'Enabled' },
    { 'Aimbot', 'Ragebot', 'Accuracy', 'Safe Point' },
    { 'Aimbot', 'Ragebot', 'Accuracy', 'Safe Point', 'Enabled' },
    { 'Aimbot', 'Ragebot', 'Accuracy', 'Dormant Aim' },
    { 'Aimbot', 'Ragebot', 'Accuracy', 'Dormant Aim', 'Enabled' },
    { 'Aimbot', 'Ragebot', 'Accuracy', 'Dormant Aim', 'Hit Chance' },
    { 'Aimbot', 'Ragebot', 'Accuracy', 'Dormant Aim', 'Minimum Damage' },
    { 'Aimbot', 'Ragebot', 'Accuracy', 'Target Selection' },
    { 'Aimbot', 'Anti Aim', 'Angles', 'Enabled' },
}

function M.dump_paths()
    local out = {}
    if type(ui) ~= 'table' or type(ui.find) ~= 'function' then
        out[#out + 1] = 'paths: ui.find is missing'
        return out
    end

    for _, path in ipairs(RAGEBOT_PATHS) do
        local ok, object = pcall(ui.find, unpack(path))
        local joined = table.concat(path, ' / ')
        if ok and object ~= nil then
            local got_ok, got = pcall(function() return object:get() end)
            local kind = type(got)
            local rendered
            if got_ok then
                if kind == 'boolean' then
                    rendered = tostring(got)
                elseif kind == 'number' then
                    rendered = string.format('%.3f', got)
                elseif kind == 'table' then
                    rendered = '{table}'
                else
                    rendered = tostring(got)
                end
            else
                rendered = '<get() failed>'
            end
            out[#out + 1] = string.format('paths: %-52s = %s (%s)', joined, rendered, kind)
        else
            out[#out + 1] = string.format('paths: %-52s MISSING', joined)
        end
    end
    return out
end

----------------------------------------------------------------------- netvars
local NETVAR_PROPS = {
    { 'DT_BaseEntity', 'm_bDormant' },
    { 'DT_BaseEntity', 'm_vecOrigin' },
    { 'DT_BaseEntity', 'm_iTeamNum' },
    { 'DT_BaseEntity', 'm_flSimulationTime' },
    { 'DT_BaseEntity', 'm_flOldSimulationTime' },
    { 'DT_BaseEntity', 'm_fFlags' },
    { 'DT_BasePlayer', 'm_iHealth' },
    { 'DT_BasePlayer', 'm_lifeState' },
    { 'DT_BasePlayer', 'm_nTickBase' },
    { 'DT_BasePlayer', 'm_iShotsFired' },
    { 'DT_BasePlayer', 'm_aimPunchAngle' },
    { 'DT_BasePlayer', 'm_thirdPersonViewAngles' },
    { 'DT_BasePlayer', 'm_angEyeAngles' },
    { 'DT_BasePlayer', 'm_flDuckAmount' },
    { 'DT_BasePlayer', 'm_fl ThirdpersonRecoil' },
    { 'DT_CSPlayer', 'm_flThirdpersonRecoil' },
    { 'DT_CSPlayer', 'm_bGunGameImmunity' },
    { 'DT_CSPlayer', 'm_flLowerBodyYawTarget' },
    { 'DT_BaseCombatWeapon', 'm_fLastShotTime' },
    { 'DT_BaseCombatWeapon', 'm_iClip1' },
    { 'DT_BaseAttributableItem', 'm_iItemDefinitionIndex' },
}

function M.dump_netvars()
    local out = {}
    if type(utils) ~= 'table' or type(utils.get_netvar_offset) ~= 'function' then
        out[#out + 1] = 'netvars: utils.get_netvar_offset is missing'
        return out
    end
    for _, entry in ipairs(NETVAR_PROPS) do
        local ok, offset = pcall(utils.get_netvar_offset, entry[1], entry[2])
        if ok and type(offset) == 'number' and offset > 0 then
            out[#out + 1] = string.format('netvars: %-26s %-28s = %#06x (%d)',
                entry[1], entry[2], offset, offset)
        else
            out[#out + 1] = string.format('netvars: %-26s %-28s MISSING', entry[1], entry[2])
        end
    end
    return out
end

------------------------------------------------------------------------- cvars
local CVARS = {
    'sv_maxusrcmdprocessticks',
    'sv_maxusrcmdprocessticks_holdaim',
    'sv_maxunlag',
    'sv_lagpushticks',
    'sv_maxupdaterate',
    'sv_minupdaterate',
    'sv_client_min_interp_ratio',
    'sv_client_max_interp_ratio',
    'cl_updaterate',
    'cl_interp',
    'cl_interp_ratio',
    'weapon_accuracy_nospread',
    'weapon_recoil_scale',
    'sv_clockcorrection_msecs',
    'mp_damage_scale_ct_body',
    'mp_damage_scale_t_body',
}

function M.dump_cvars()
    local out = {}
    for _, name in ipairs(CVARS) do
        local ok, cvar = pcall(function() return cvar[name] end)
        if ok and cvar ~= nil then
            local got_ok, got = pcall(function() return cvar:get() end)
            if got_ok then
                out[#out + 1] = string.format('cvars: %-34s = %s', name, tostring(got))
            else
                out[#out + 1] = string.format('cvars: %-34s = <%s>', name, type(cvar))
            end
        else
            out[#out + 1] = string.format('cvars: %-34s MISSING', name)
        end
    end
    return out
end

------------------------------------------------------------------------- state
function M.dump_state()
    local out = {}

    out[#out + 1] = string.format('state: game directory = %s', tostring(game_directory()))
    out[#out + 1] = string.format('state: files.write = %s, io.open = %s',
        type(files) == 'table' and type(files.write) or 'nil',
        type(io) == 'table' and type(io.open) or 'nil')

    local ok, exploit = pcall(function() return rage.exploit:get() end)
    out[#out + 1] = string.format('state: rage.exploit = %s', ok and tostring(exploit) or 'unavailable')

    local ok_tick, tickcount = pcall(function() return globals.tickcount() end)
    out[#out + 1] = string.format('state: globals.tickcount = %s', ok_tick and tostring(tickcount) or 'unavailable')

    local ok_choke, choked = pcall(function() return globals.choked_commands() end)
    out[#out + 1] = string.format('state: globals.choked_commands = %s', ok_choke and tostring(choked) or 'unavailable')

    local ok_ti, interval = pcall(function() return globals.tickinterval() end)
    out[#out + 1] = string.format('state: globals.tickinterval = %s', ok_ti and tostring(interval) or 'unavailable')

    local ok_lp, local_player = pcall(function() return entity.get_local_player() end)
    if ok_lp and local_player ~= nil then
        local ok_tb, tickbase = pcall(function() return local_player.m_nTickBase end)
        out[#out + 1] = string.format('state: local m_nTickBase = %s', ok_tb and tostring(tickbase) or 'unavailable')
        local ok_health, health = pcall(function() return local_player.m_iHealth end)
        out[#out + 1] = string.format('state: local m_iHealth = %s', ok_health and tostring(health) or 'unavailable')
    else
        out[#out + 1] = 'state: no local player'
    end

    -- lag record database shape; names differ between builds, so probe both
    for _, name in ipairs({ 'records', 'sorted_records' }) do
        local ok_db, db_value = pcall(function() return db[name] end)
        if ok_db and db_value ~= nil then
            local summary = {}
            if type(db_value) == 'table' then
                local count = 0
                for key, value in pairs(db_value) do
                    if type(key) == 'number' and type(value) == 'table' then
                        count = count + 1
                        summary[#summary + 1] = string.format('[%d]=%d', key, #value)
                    end
                end
                out[#out + 1] = string.format('state: db.%s = %d player(s) %s',
                    name, count, table.concat(summary, ' '))
            else
                out[#out + 1] = string.format('state: db.%s = <%s>', name, type(db_value))
            end
        else
            out[#out + 1] = string.format('state: db.%s MISSING', name)
        end
    end

    return out
end

-------------------------------------------------------------------------- file
local function game_directory()
    local ok, directory = pcall(function() return common.get_game_directory() end)
    if ok and type(directory) == 'string' and directory ~= '' then
        return directory
    end
    local ok_files, from_files = pcall(function() return files.get_game_directory() end)
    if ok_files and type(from_files) == 'string' and from_files ~= '' then
        return from_files
    end
    return nil
end

local function dump_paths(stamp)
    local directory = game_directory()
    local name = 'nl_dumper_' .. stamp .. '.txt'
    local list = {}

    local function add(path)
        if type(path) == 'string' and path ~= '' then
            list[#list + 1] = path
        end
    end

    if directory then
        -- the cheat's own folder is <game>\nl, next to csgo\, neverlose\ or cfg\
        add(directory .. '\\nl\\' .. name)
        add(directory .. '\\..\\nl\\' .. name)
        add((directory:gsub('[\\/]csgo$', '')) .. '\\nl\\' .. name)
        add((directory:gsub('[\\/]csgo$', '')) .. '\\..\\nl\\' .. name)
        add(directory .. '\\neverlose\\' .. name)
        add(directory .. '\\' .. name)
        add(directory .. '\\..\\' .. name)
    end
    add('C:\\neverlose\\' .. name)
    -- a bare name goes through the cheat's own search path (ROOT_PATH)
    add(name)
    add('C:\\' .. name)
    add('C:\\Users\\Public\\' .. name)

    return list
end

-- The sandbox exposes files.read/files.write and often no io at all, so try the
-- cheat's own API first and only then io.open.
local function write_with_files_api(path, content)
    if type(files) ~= 'table' or type(files.write) ~= 'function' then
        return false, 'files.write missing'
    end
    local ok, error_message = pcall(files.write, path, content)
    if not ok then
        return false, tostring(error_message)
    end
    local ok_exists, exists = pcall(function()
        return require('neverlose/file_system').exists(path)
    end)
    if ok_exists and exists == false then
        return false, 'files.write returned but the file is not there'
    end
    return true, 'files.write'
end

local function write_with_io(path, content)
    if type(io) ~= 'table' or type(io.open) ~= 'function' then
        return false, 'io.open missing'
    end
    local ok, handle = pcall(io.open, path, 'w')
    if not ok or not handle then
        return false, 'io.open failed'
    end
    local wrote = pcall(function()
        handle:write(content)
        handle:close()
    end)
    if not wrote then
        return false, 'io write failed'
    end
    return true, 'io.open'
end

local function write_file(lines)
    local stamp = os and os.date and os.date('%Y%m%d_%H%M%S') or 'dump'
    local content = table.concat(lines, '\n') .. '\n'
    local attempts = {}
    for _, path in ipairs(dump_paths(stamp)) do
        if path then
            local ok, how = write_with_files_api(path, content)
            if ok then
                return path, how
            end
            attempts[#attempts + 1] = path .. ' (' .. how .. ')'
            local io_ok, io_how = write_with_io(path, content)
            if io_ok then
                return path, io_how
            end
            attempts[#attempts + 1] = path .. ' (' .. io_how .. ')'
        end
    end
    return nil, table.concat(attempts, '; ')
end

function M.dump()
    local lines = {}
    local function section(name, builder)
        lines[#lines + 1] = '== ' .. name .. ' =='
        local ok, produced = pcall(builder)
        if ok and type(produced) == 'table' then
            for _, line in ipairs(produced) do
                lines[#lines + 1] = line
            end
        else
            lines[#lines + 1] = name .. ': ' .. tostring(produced)
        end
        lines[#lines + 1] = ''
    end

    section('menu tree', function() return M.dump_menu() end)
    section('known ragebot paths', function() return M.dump_paths() end)
    section('netvars', function() return M.dump_netvars() end)
    section('cvars', function() return M.dump_cvars() end)
    section('state', function() return M.dump_state() end)

    local path, how = write_file(lines)
    if path then
        lines[#lines + 1] = string.format('written to %s (via %s)', path, how)
    else
        lines[#lines + 1] = 'file output unavailable, console only: ' .. tostring(how)
    end

    for _, line in ipairs(lines) do
        M.log(line)
    end
    return lines
end

-- Convenience helpers for whatever the dump reveals.
function M.get(path)
    local ok, object = pcall(ui.find, unpack(path))
    if not ok or object == nil then
        return nil
    end
    local got_ok, got = pcall(function() return object:get() end)
    return got_ok and got or nil
end

function M.set(path, value)
    local ok, object = pcall(ui.find, unpack(path))
    if not ok or object == nil then
        return false
    end
    local set_ok = pcall(function() object:set(value) end)
    return set_ok
end

M.RAGEBOT_PATHS = RAGEBOT_PATHS
M.NETVAR_PROPS = NETVAR_PROPS
M.CVARS = CVARS

local started = false

local function menu_ready()
    if not ffi then
        return true
    end
    local ok, root = pcall(function() return ptr(SIDEBAR_POINTER) end)
    return ok and root ~= 0
end

local function run_once(reason)
    if started then
        return
    end
    started = true
    M.log('dumper: running (' .. tostring(reason) .. ')')
    local ok, problem = pcall(M.dump)
    if not ok then
        M.log('dumper: dump failed: ' .. tostring(problem))
    end
end

M.log('dumper: loaded (v2), waiting for the menu tree')

if rawget(_G, '__nl_dumper_autorun') == false then
    M.log('dumper: autorun disabled, call require("dumper").dump() yourself')
else
    local attempts = 0
    local hooked = false

    if type(events) == 'table' and events.createmove ~= nil then
        hooked = pcall(function()
            events.createmove:set(function()
                if started then
                    return
                end
                attempts = attempts + 1
                if menu_ready() then
                    run_once('first command')
                elseif attempts == 180 then
                    M.log('dumper: menu still empty after 180 ticks, dumping anyway')
                    run_once('menu never appeared')
                end
            end)
        end)
    end

    if not hooked then
        M.log('dumper: createmove is not available, dumping right away')
        run_once('no createmove')
    end
end

return M
