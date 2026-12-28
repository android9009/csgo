--[[
    nl dumper - standalone script, drops the report into <game>\nl

    Reads, from inside the cheat:

      * the native menu tree, straight out of memory (every setting's hash,
        vtable, flags, icon and - for switches - its value), so nothing has to
        be named in advance;
      * the ragebot paths we already know, with their live values;
      * netvar offsets (dormant, tickbase, shots fired, simulation time,
        weapon last shot time, ...);
      * the cvars the exploits depend on;
      * exploit / double tap charge, tick and choke state, record db shape, and
        which scripts are active.

    Nothing is written into the cheat and no hooks stay behind: it runs once,
    prints everything, writes the report and goes quiet.

    Forge path in the menu tree, if you need to walk it yourself:
      root   = *(0x424F639C)                      sidebar, vtable 0x4206A674
      +0x0C hash      +0x08 flags     +0x5C parent
      +0x88 children begin / +0x8C end (array of node pointers)
      switches keep the value at +0xBC (+0xBD override, +0xBE override flag)
]]

local ffi = (type(ffi) == 'cdata' or type(ffi) == 'table') and ffi or nil
if not ffi then
    local ok, loaded = pcall(require, 'ffi')
    if ok then
        ffi = loaded
    end
end

local SIDEBAR_POINTER = 0x424F639C
local SIDEBAR_VTABLE = 0x4206A674
local SWITCH_VTABLE = 0x4206B564

------------------------------------------------------------------------- helpers

local function log(...)
    local parts = {}
    for index = 1, select('#', ...) do
        parts[#parts + 1] = tostring(select(index, ...))
    end
    local line = table.concat(parts, ' ')
    pcall(print, line)
    return line
end

local function safe(call, ...)
    local ok, value = pcall(call, ...)
    if ok then
        return value
    end
    return nil
end

local function render(value)
    local kind = type(value)
    if kind == 'boolean' then
        return tostring(value), kind
    end
    if kind == 'number' then
        if value == math.floor(value) and math.abs(value) < 1e15 then
            return string.format('%d', value), kind
        end
        return string.format('%.4f', value), kind
    end
    if kind == 'table' then
        local count = 0
        for _ in pairs(value) do
            count = count + 1
        end
        return string.format('<table:%d>', count), kind
    end
    return tostring(value), kind
end

local function try_paths(builder)
    if type(ui) ~= 'table' or type(ui.find) ~= 'function' then
        return nil, 'ui.find missing'
    end
    for _, path in ipairs(builder) do
        local ok, item = pcall(ui.find, unpack(path))
        if ok and item ~= nil then
            return item, path
        end
    end
    return nil, 'not found'
end

local function item_value(item)
    local got = safe(function() return item:get() end)
    if got == nil then
        -- dropdowns and multi-selects sometimes expose only the override
        got = safe(function() return item:get_override() end)
    end
    return got
end

----------------------------------------------------------------------- menu walk

local function u32(address)
    return ffi.cast('uint32_t*', address)[0]
end

local function u8(address)
    return ffi.cast('uint8_t*', address)[0]
end

local function pointer(address)
    return tonumber(ffi.cast('uintptr_t', ffi.cast('void**', address)[0]))
end

local function read_text(address, limit)
    if address == 0 then
        return ''
    end
    local out = {}
    for index = 0, (limit or 15) - 1 do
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
    local first = pointer(node + 0x88)
    local last = pointer(node + 0x8C)
    local capacity = pointer(node + 0x90)
    if first == 0 or last <= first or capacity < last then
        return {}
    end
    local count = math.floor((last - first) / 4)
    if count > 512 then
        return {}
    end
    local list = {}
    for index = 0, count - 1 do
        local child = pointer(first + index * 4)
        if child ~= 0 then
            list[#list + 1] = child
        end
    end
    return list
end

local function root_node()
    if not ffi then
        return 0
    end
    return pointer(SIDEBAR_POINTER)
end

local function dump_menu()
    local out = {}
    if not ffi then
        return { 'menu: no ffi in this build, skipping the tree walk' }
    end

    local root = root_node()
    if root == 0 then
        return { 'menu: sidebar pointer is null, the menu is not built yet' }
    end

    out[#out + 1] = string.format('menu: root=%#010x vtable=%#010x%s',
        root, pointer(root), pointer(root) == SIDEBAR_VTABLE and '' or ' (unexpected vtable)')

    local seen = {}
    local stack = { { node = root, depth = 0 } }
    local visited = 0

    while #stack > 0 and visited < 6000 do
        local item = table.remove(stack)
        local node = item.node
        if not seen[node] then
            seen[node] = true
            visited = visited + 1

            local vtable = pointer(node)
            local line = string.format('%s%#010x hash=%#010x key=%#010x vt=%#010x flags=%#06x icon=%q',
                string.rep('  ', item.depth), node, u32(node + 0x0C), u32(node + 0x10),
                vtable, u32(node + 0x08), read_text(pointer(node + 0xA8), 16))

            if vtable == SWITCH_VTABLE then
                local override_on = u8(node + 0xBE)
                local value = override_on ~= 0 and u8(node + 0xBD) or u8(node + 0xBC)
                line = line .. ' switch=' .. tostring(value ~= 0)
                    .. (override_on ~= 0 and ' (overridden)' or '')
            end

            out[#out + 1] = line

            local kids = children_of(node)
            for index = #kids, 1, -1 do
                stack[#stack + 1] = { node = kids[index], depth = item.depth + 1 }
            end
        end
    end

    out[#out + 1] = string.format('menu: %d node(s)', visited)
    return out
end

--------------------------------------------------------------------- menu items
-- Paths taken from the API docs and the shipped libraries. A MISSING line means
-- this build names the item differently, not that the feature is gone.
local ITEMS = {
    { name = 'Double Tap',       path = { 'Aimbot', 'Ragebot', 'Main', 'Double Tap' } },
    { name = 'Double Tap lag',   path = { 'Aimbot', 'Ragebot', 'Main', 'Double Tap', 'Lag Options' } },
    { name = 'Hide Shots',       path = { 'Aimbot', 'Ragebot', 'Main', 'Hide Shots' } },
    { name = 'Hide Shots opt',   path = { 'Aimbot', 'Ragebot', 'Main', 'Hide Shots', 'Options' } },
    { name = 'Min Damage',       path = { 'Aimbot', 'Ragebot', 'Main', 'Minimum Damage' } },
    { name = 'Min Damage over',  path = { 'Aimbot', 'Ragebot', 'Main', 'Minimum Damage Override' } },
    { name = 'Hit Chance',       path = { 'Aimbot', 'Ragebot', 'Main', 'Hit Chance' } },
    { name = 'Hitscan',          path = { 'Aimbot', 'Ragebot', 'Main', 'Hitscan' } },
    { name = 'Hitscan body',     path = { 'Aimbot', 'Ragebot', 'Main', 'Hitscan', 'Body Aim' } },
    { name = 'Hitscan scale',    path = { 'Aimbot', 'Ragebot', 'Main', 'Hitscan', 'Point Scale' } },
    { name = 'Hit Chance (acc)', path = { 'Aimbot', 'Ragebot', 'Accuracy', 'Hit Chance' } },
    { name = 'Auto Stop',        path = { 'Aimbot', 'Ragebot', 'Accuracy', 'Hit Chance', 'Auto Stop' } },
    { name = 'Max Backtrack',    path = { 'Aimbot', 'Ragebot', 'Accuracy', 'Max Backtrack' } },
    { name = 'Safe Point',       path = { 'Aimbot', 'Ragebot', 'Accuracy', 'Safe Point' } },
    { name = 'Dormant Aim',      path = { 'Aimbot', 'Ragebot', 'Accuracy', 'Dormant Aim' } },
    { name = 'Dormant aim on',   path = { 'Aimbot', 'Ragebot', 'Accuracy', 'Dormant Aim', 'Enabled' } },
    { name = 'Dormant min dmg',  path = { 'Aimbot', 'Ragebot', 'Accuracy', 'Dormant Aim', 'Minimum Damage' } },
    { name = 'Target Selection', path = { 'Aimbot', 'Ragebot', 'Accuracy', 'Target Selection' } },
    { name = 'AA enabled',       path = { 'Aimbot', 'Anti Aim', 'Angles', 'Enabled' } },
    { name = 'AA pitch',         path = { 'Aimbot', 'Anti Aim', 'Angles', 'Pitch' } },
    { name = 'AA yaw',           path = { 'Aimbot', 'Anti Aim', 'Angles', 'Yaw' } },
    { name = 'AA base',          path = { 'Aimbot', 'Anti Aim', 'Angles', 'Yaw', 'Base' } },
    { name = 'Fake Lag',         path = { 'Aimbot', 'Anti Aim', 'Misc', 'Fake Lag' } },
    { name = 'Fake Lag limit',   path = { 'Aimbot', 'Anti Aim', 'Misc', 'Fake Lag', 'Limit' } },
}

local function dump_items()
    local out = {}
    for _, entry in ipairs(ITEMS) do
        local item, path = try_paths({ entry.path })
        if item then
            local value, kind = render(item_value(item))
            out[#out + 1] = string.format('item: %-18s = %-24s (%s)  %s',
                entry.name, value, kind, table.concat(path or entry.path, ' / '))
        else
            out[#out + 1] = string.format('item: %-18s MISSING in this build', entry.name)
        end
    end
    return out
end

------------------------------------------------------------------------- netvars

local NETVARS = {
    { 'DT_BaseEntity', 'm_bDormant' },
    { 'DT_BaseEntity', 'm_vecOrigin' },
    { 'DT_BaseEntity', 'm_iTeamNum' },
    { 'DT_BaseEntity', 'm_fFlags' },
    { 'DT_BaseEntity', 'm_flSimulationTime' },
    { 'DT_BaseEntity', 'm_flOldSimulationTime' },
    { 'DT_BaseEntity', 'm_cellbits' },
    { 'DT_BasePlayer', 'm_iHealth' },
    { 'DT_BasePlayer', 'm_lifeState' },
    { 'DT_BasePlayer', 'm_nTickBase' },
    { 'DT_BasePlayer', 'm_iShotsFired' },
    { 'DT_BasePlayer', 'm_aimPunchAngle' },
    { 'DT_BasePlayer', 'm_angEyeAngles' },
    { 'DT_BasePlayer', 'm_flDuckAmount' },
    { 'DT_CSPlayer', 'm_flThirdpersonRecoil' },
    { 'DT_CSPlayer', 'm_flLowerBodyYawTarget' },
    { 'DT_CSPlayer', 'm_bGunGameImmunity' },
    { 'DT_BaseCombatWeapon', 'm_fLastShotTime' },
    { 'DT_BaseCombatWeapon', 'm_iClip1' },
    { 'DT_BaseAttributableItem', 'm_iItemDefinitionIndex' },
}

local function dump_netvars()
    local out = {}
    if type(utils) ~= 'table' or type(utils.get_netvar_offset) ~= 'function' then
        return { 'netvars: utils.get_netvar_offset missing' }
    end
    for _, entry in ipairs(NETVARS) do
        local offset = safe(utils.get_netvar_offset, entry[1], entry[2])
        if type(offset) == 'number' and offset > 0 then
            out[#out + 1] = string.format('netvar: %-26s %-28s %#06x (%d)',
                entry[1], entry[2], offset, offset)
        else
            out[#out + 1] = string.format('netvar: %-26s %-28s MISSING', entry[1], entry[2])
        end
    end
    return out
end

--------------------------------------------------------------------------- cvars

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

local function cvar_value(object)
    for _, getter in ipairs({ 'int', 'float', 'string' }) do
        local value = safe(function() return object[getter](object) end)
        if value ~= nil then
            return value, getter
        end
    end
    return nil, nil
end

local function dump_cvars()
    local out = {}
    for _, name in ipairs(CVARS) do
        local object = safe(function() return cvar[name] end)
        if object ~= nil then
            local value, getter = cvar_value(object)
            if value ~= nil then
                out[#out + 1] = string.format('cvar: %-34s = %-16s (%s)', name, tostring(value), getter)
            else
                out[#out + 1] = string.format('cvar: %-34s = <%s>', name, type(object))
            end
        else
            out[#out + 1] = string.format('cvar: %-34s MISSING', name)
        end
    end
    return out
end

--------------------------------------------------------------------------- state

local function dump_state()
    local out = {}

    out[#out + 1] = string.format('state: game directory = %s', tostring(safe(common.get_game_directory)))
    out[#out + 1] = string.format('state: config = %s', tostring(safe(common.get_config_name)))

    local scripts = safe(common.get_active_scripts)
    if type(scripts) == 'table' then
        local names = {}
        for key, value in pairs(scripts) do
            names[#names + 1] = tostring(type(key) == 'number' and value or key)
        end
        out[#out + 1] = string.format('state: active scripts (%d): %s', #names, table.concat(names, ', '))
    end

    for _, key in ipairs({ 'tickcount', 'choked_commands', 'commandack', 'commandack_prev',
        'last_outgoing_command', 'server_tick', 'client_tick', 'delta_tick', 'clock_offset',
        'curtime', 'tickinterval', 'max_players' }) do
        local value = safe(function() return globals[key] end)
        if value ~= nil then
            local rendered = render(value)
            out[#out + 1] = string.format('state: globals.%-20s = %s', key, rendered)
        else
            out[#out + 1] = string.format('state: globals.%-20s MISSING', key)
        end
    end

    local charge = safe(function() return rage.exploit:get() end)
    out[#out + 1] = string.format('state: rage.exploit charge = %s', charge ~= nil and string.format('%.3f', charge) or 'unavailable')
    local desync = safe(function() return rage.antiaim:get_max_desync() end)
    out[#out + 1] = string.format('state: max desync = %s', desync ~= nil and tostring(desync) or 'unavailable')

    local local_player = safe(entity.get_local_player)
    if local_player then
        for _, prop in ipairs({ 'm_iHealth', 'm_iTeamNum', 'm_nTickBase', 'm_iShotsFired', 'm_flDuckAmount' }) do
            local value = safe(function() return local_player[prop] end)
            out[#out + 1] = string.format('state: local.%-16s = %s', prop, value ~= nil and tostring(value) or 'unavailable')
        end
        out[#out + 1] = string.format('state: local dormant = %s', tostring(safe(function() return local_player:is_dormant() end)))
    else
        out[#out + 1] = 'state: no local player'
    end

    for _, name in ipairs({ 'records', 'sorted_records' }) do
        local value = safe(function() return db[name] end)
        if type(value) == 'table' then
            local parts = {}
            for key, records in pairs(value) do
                if type(key) == 'number' and type(records) == 'table' then
                    parts[#parts + 1] = string.format('[%d]=%d', key, #records)
                end
            end
            table.sort(parts)
            out[#out + 1] = string.format('state: db.%s %s', name, table.concat(parts, ' '))
        else
            out[#out + 1] = string.format('state: db.%s MISSING', name)
        end
    end

    return out
end

-------------------------------------------------------------------------- output

local function output_paths()
    local directory = safe(common.get_game_directory)
    local stamp = safe(common.get_date, '%Y%m%d_%H%M%S') or 'dump'
    local name = 'nl_dumper_' .. tostring(stamp) .. '.txt'
    local list = {}
    if type(directory) == 'string' and directory ~= '' then
        list[#list + 1] = directory .. '\\nl\\' .. name
        list[#list + 1] = directory .. '\\' .. name
    end
    list[#list + 1] = name
    list[#list + 1] = 'C:\\' .. name
    return list
end

local function write_report(lines)
    local content = table.concat(lines, '\n') .. '\n'
    if type(files) ~= 'table' then
        return nil, 'files API missing'
    end

    local directory = safe(common.get_game_directory)
    if type(directory) == 'string' and type(files.create_folder) == 'function' then
        pcall(files.create_folder, directory .. '\\nl')
    end

    local failures = {}
    for _, path in ipairs(output_paths()) do
        local ok, written = pcall(files.write, path, content)
        if ok and written then
            return path, 'files.write'
        end
        failures[#failures + 1] = path .. (ok and ' (write returned false)' or (' (' .. tostring(written) .. ')'))
    end
    return nil, table.concat(failures, '; ')
end

--------------------------------------------------------------------------- entry

local REPORT
local finished = false

local function build_report()
    if REPORT then
        return REPORT
    end
    local lines = {}

    local function section(title, builder)
        lines[#lines + 1] = '== ' .. title .. ' =='
        local ok, produced = pcall(builder)
        if ok and type(produced) == 'table' then
            for _, line in ipairs(produced) do
                lines[#lines + 1] = line
            end
        else
            lines[#lines + 1] = title .. ': failed - ' .. tostring(produced)
        end
        lines[#lines + 1] = ''
    end

    section('menu tree', dump_menu)
    section('menu items', dump_items)
    section('netvars', dump_netvars)
    section('cvars', dump_cvars)
    section('state', dump_state)

    local path, how = write_report(lines)
    if path then
        lines[#lines + 1] = string.format('written to %s (via %s)', path, how)
    else
        lines[#lines + 1] = 'could not write a file: ' .. tostring(how) .. ' - report is console only'
    end

    REPORT = lines
    return lines
end

local function run()
    if finished then
        return
    end
    finished = true

    local ok, lines = pcall(build_report)
    if not ok then
        log('dumper: report failed: ' .. tostring(lines))
        return
    end
    for _, line in ipairs(lines) do
        log(line)
    end
end

log('dumper: loaded, waiting for the menu')

if rawget(_G, '__nl_dumper_autorun') == false then
    log('dumper: autorun disabled, call _G.nl_dumper.run() yourself')
else
    local attempts = 0
    local hooked = false

    if type(events) == 'table' and events.createmove ~= nil then
        hooked = pcall(function()
            events.createmove:set(function()
                if finished then
                    return
                end
                attempts = attempts + 1
                if root_node() ~= 0 then
                    log('dumper: menu is up, dumping')
                    run()
                elseif attempts == 240 then
                    log('dumper: menu never appeared, dumping what there is')
                    run()
                end
            end)
        end)
    end

    if not hooked then
        log('dumper: createmove is not available, dumping now')
        run()
    end
end

_G.nl_dumper = { run = run, build = build_report }
return _G.nl_dumper
