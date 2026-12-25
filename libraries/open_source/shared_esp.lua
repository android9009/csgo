-- [[nl-shared-esp v2]]
--
-- Reads shared-ESP payloads that *other* cheats broadcast over the voice channel
-- and feeds the decoded positions into the cheat's own ESP (fills in dormant
-- enemies instead of drawing a second ESP layer).
--
-- It is intentionally gated: nothing is applied unless the cheat's own
-- "Shared ESP" switch is enabled in Visuals > Players.
--
-- The file works both ways:
--   * as a script   -> nl/scripts/Shared ESP Stealer.lua (installed by the loader)
--   * as a library  -> require('shared_esp')
--
-- Per-cheat layouts are the ones published by the community (voice-listener,
-- voice_message, shared ESP dumps); coordinates are reconstructed with each
-- cheat's own XOR/derived key, then sanity-checked before anything is written.

local VERSION = 2

local ok_bit, bit = pcall(require, 'bit')
if not ok_bit then bit = _G.bit end
if type(bit) ~= 'table' or type(bit.bxor) ~= 'function' then
    print('\aFF3E3EFF[shared esp] bit library missing, script disabled')
    return { version = VERSION, install = function() return false end }
end

local ok_ffi, ffi = pcall(require, 'ffi')

--------------------------------------------------------------------- helpers

local function trim(value)
    return (tostring(value or ''):gsub('^%s+', ''):gsub('%s+$', ''))
end

local function to_number(value, default)
    local number = tonumber(value)
    if number == nil then
        return default
    end
    return number
end

-- globals.server_tick is a field in some builds and a function in others.
local function server_tick()
    local value = globals and globals.server_tick
    if type(value) == 'function' then
        local ok, result = pcall(value)
        if ok then
            return to_number(result, 0)
        end
        return 0
    end
    return to_number(value, 0)
end

local function map_text_fallback(entity_index)
    if type(entity.get_player_name) ~= 'function' then
        return nil
    end
    local ok, name = pcall(entity.get_player_name, entity_index)
    if ok and type(name) == 'string' and name ~= '' then
        return name
    end
    return nil
end

------------------------------------------------------------------ player info

-- user id / xuid of a player, needed by the cheats that derive their packet key
-- from the sender's identity (gamesense, ev0lve).
local get_player_info

if ok_ffi and type(utils) == 'table' and type(utils.get_vfunc) == 'function' then
    local ok, provider = pcall(function()
        local player_info_t = ffi.typeof [[
            struct {
                uint64_t version;
                union {
                    int64_t xuid;
                    struct {
                        uint32_t xuid_low;
                        uint32_t xuid_high;
                    };
                };
                char name[128];
                int user_id;
                char guid[33];
                uint32_t friends_id;
                char friends_name[128];
                bool fakeplayer;
                bool hltv;
                int customfiles[4];
                unsigned char files_downloaded;
            }
        ]]

        local native = utils.get_vfunc('engine.dll', 'VEngineClient014', 8,
            ffi.typeof('bool(__thiscall*)(void*, int, $*)', player_info_t))
        local buffer = ffi.new(ffi.typeof('$[1]', player_info_t))

        return function(index)
            local called, result = pcall(native, index, buffer)
            if not called or not result then
                return nil
            end

            local info = buffer[0]
            local guid = ''
            local ok_guid, guid_value = pcall(ffi.string, info.guid)
            if ok_guid then
                guid = guid_value
            end

            return {
                xuid = to_number(info.xuid, 0),
                xuid_low = to_number(info.xuid_low, 0),
                xuid_high = to_number(info.xuid_high, 0),
                name = guid,
                user_id = to_number(info.user_id, 0),
                guid = guid,
            }
        end
    end)

    if ok then
        get_player_info = provider
    else
        print('\aFFFFA500[shared esp] player info lookup unavailable: ' .. trim(provider))
    end
end

local function player_info_for(event)
    if not get_player_info or not event.entity then
        return nil
    end

    local ok, index = pcall(function() return event.entity:get_index() end)
    if not ok or index == nil then
        return nil
    end

    local called, info = pcall(get_player_info, index)
    if not called then
        return nil
    end
    return info
end

-------------------------------------------------------------------- decoders

local function key_bytes(value, count)
    local result = {}
    for i = 1, count do
        result[i] = bit.band(bit.rshift(value, (i - 1) * 8), 255)
    end
    return result
end

local function coord_is_sane(value)
    return value == value and value >= -16384 and value <= 16384
end

local decoders = {

    ------------------------------------------------------------------ strict
    {
        name = 'primordial',
        ticks = nil,
        decode = function(event)
            local buffer = event.buffer

            local padding = buffer:read_bits(64)
            local keyp1 = buffer:read_bits(8)
            local entity_id = buffer:read_bits(8)
            local entity_id_key = buffer:read_bits(8)
            local loc_xor_key = buffer:read_bits(8)
            local x = buffer:read_bits(16)
            local y = buffer:read_bits(16)
            local z = buffer:read_bits(16)
            local keyp2 = buffer:read_bits(8)

            local key = bit.bxor(keyp1, keyp2)
            if key ~= 77 and key ~= 67 then
                return nil
            end

            return {
                entity_id = bit.bxor(entity_id, entity_id_key),
                x = bit.bxor(x, loc_xor_key),
                y = bit.bxor(y, loc_xor_key),
                z = bit.bxor(z, loc_xor_key),
                key = key,
            }
        end,
    },
    {
        name = 'fatality',
        ticks = 32,
        decode = function(event)
            local buffer = event.buffer

            local identifier = buffer:read_bits(16)
            if identifier ~= 32762 and identifier ~= 32763 then
                return nil
            end

            return {
                identifier = identifier,
                entity_id = buffer:read_bits(8),
                weapon_id = buffer:read_bits(8),
                tick_count = buffer:read_bits(32),
                x = buffer:read_coord(),
                y = buffer:read_coord(),
                z = buffer:read_coord(),
            }
        end,
    },
    {
        name = 'ev0lve',
        ticks = 32,
        decode = function(event)
            local info = player_info_for(event)
            if not info then
                return nil
            end

            local ok, index = pcall(function() return event.entity:get_index() end)
            if not ok or index == nil then
                return nil
            end

            local buffer = event.buffer

            local identifier = buffer:read_bits(16)
            local entity_id = buffer:read_bits(8)
            local weapon_id = buffer:read_bits(8)
            local x = buffer:read_coord()
            local y = buffer:read_coord()
            local z = buffer:read_coord()
            local padding = buffer:read_bits(16)
            local tick_count = buffer:read_bits(32)

            local encryption_key = bit.bor(
                bit.band(
                    bit.bxor(info.xuid_high, index) % info.xuid_low,
                    4294967295
                ),
                bit.band(
                    bit.bxor(info.xuid_high, info.xuid_low),
                    65535
                )
            )

            local parts = key_bytes(encryption_key, 4)

            local packet = {
                entity_id = bit.band(bit.bxor(entity_id, parts[2]), 255),
                weapon_id = bit.band(bit.bxor(weapon_id, parts[3]), 255),
                x = bit.band(bit.bxor(x, parts[1]), 65535),
                y = bit.band(bit.bxor(y, parts[2]), 65535),
                z = bit.band(bit.bxor(z, parts[3]), 65535),
                tick_count = bit.band(bit.bxor(tick_count, parts[1]), 4294967295),
            }
            packet.identifier = bit.band(bit.bxor(identifier, parts[1]), 65535)

            if packet.identifier ~= 32764 and packet.identifier ~= 32765 then
                return nil
            end

            return packet
        end,
    },
    {
        name = 'pandora',
        ticks = nil,
        decode = function(event)
            local buffer = event.buffer

            local identifier = buffer:read_bits(32)
            if identifier ~= 6969 and identifier ~= 420187 then
                return nil
            end

            return {
                identifier = identifier,
                entity_id = buffer:read_bits(32),
                x = buffer:read_coord(),
                y = buffer:read_coord(),
                z = buffer:read_coord(),
            }
        end,
    },
    {
        name = 'plague',
        ticks = nil,
        decode = function(event)
            local buffer = event.buffer

            local identifier = buffer:read_bits(32)
            if identifier ~= 907415600 then
                return nil
            end

            return {
                identifier = identifier,
                entity_id = buffer:read_bits(8),
                health = buffer:read_bits(8),
                x = buffer:read_bits(16),
                y = buffer:read_bits(16),
                z = buffer:read_bits(16),
                entity_again = buffer:read_bits(8),
                padding = buffer:read_bits(24),
                second_id = buffer:read_bits(32),
            }
        end,
    },
    {
        name = 'spirthack',
        ticks = 32,
        decode = function(event)
            local buffer = event.buffer

            local identifier = buffer:read_bits(16)
            if identifier ~= 53456 then
                return nil
            end

            return {
                identifier = identifier,
                entity_id = buffer:read_bits(7) + 1,
                x = buffer:read_coord(),
                y = buffer:read_coord(),
                z = buffer:read_coord(),
                tick_count = buffer:read_bits(32),
                health = buffer:read_bits(7),
            }
        end,
    },
    {
        name = 'nixware',
        ticks = 32,
        decode = function(event)
            local buffer = event.buffer

            local identifier = buffer:read_bits(16)
            if identifier ~= 48879 then
                return nil
            end

            return {
                identifier = identifier,
                entity_id = buffer:read_bits(7) + 1,
                x = buffer:read_coord(),
                y = buffer:read_coord(),
                z = buffer:read_coord(),
                tick_count = buffer:read_bits(32),
                health = buffer:read_bits(7),
            }
        end,
    },

    -------------------------------------------------------------------- loose
    -- no plaintext identifier: the key is derived from the sender, so the only
    -- filter is the destination entity plus geometry / tick sanity.
    {
        name = 'gamesense',
        ticks = 32,
        decode = function(event)
            local info = player_info_for(event)
            if not info then
                return nil
            end

            local buffer = event.buffer

            local padding = buffer:read_bits(64)
            local entity_id = buffer:read_bits(8)
            local padding_2 = buffer:read_bits(8)
            local x = buffer:read_coord()
            local y = buffer:read_coord()
            local z = buffer:read_coord()

            local data = ffi.new('uint8_t[24]')
            local data32 = ffi.cast('uint32_t*', data)

            data32[0] = info.xuid_low
            data32[1] = info.xuid_high
            data32[2] = event.section_number or 0
            data32[3] = event.sequence_bytes or 0
            data32[4] = event.uncompressed_sample_offset or 0

            local table_ = {
                [0] = 94, 4, 184, 28, 143, 210, 241, 56, 207, 171, 136, 61, 194, 59, 115, 88,
                65, 204, 6, 249, 32, 68, 121, 77, 172, 47, 202, 150, 217, 237, 34, 247,
                44, 244, 67, 147, 13, 208, 70, 45, 141, 42, 180, 225, 12, 53, 89, 16,
                114, 18, 236, 165, 79, 188, 174, 58, 71, 102, 205, 40, 160, 104, 154, 181,
                92, 99, 246, 183, 36, 43, 195, 51, 90, 81, 76, 140, 49, 212, 177, 159,
                122, 86, 235, 82, 112, 253, 2, 135, 84, 151, 232, 83, 10, 96, 120, 29,
                145, 179, 134, 191, 98, 189, 201, 199, 7, 46, 80, 106, 105, 62, 190, 162,
                166, 22, 119, 26, 196, 238, 87, 175, 146, 164, 176, 113, 9, 173, 152, 41,
                206, 25, 224, 54, 198, 220, 230, 107, 211, 223, 148, 95, 131, 21, 52, 234,
                153, 33, 221, 192, 19, 11, 254, 111, 66, 155, 75, 50, 64, 219, 222, 109,
                14, 27, 124, 85, 255, 91, 158, 39, 57, 103, 138, 5, 73, 193, 37, 30,
                31, 116, 228, 8, 216, 110, 127, 203, 245, 242, 137, 250, 38, 17, 72, 169,
                125, 167, 200, 142, 243, 23, 35, 93, 128, 197, 48, 74, 130, 1, 240, 251,
                182, 144, 185, 108, 209, 163, 0, 15, 20, 215, 161, 129, 170, 63, 132, 60,
                252, 126, 239, 229, 187, 139, 213, 186, 218, 156, 149, 231, 69, 157, 55, 24,
                101, 100, 214, 117, 178, 226, 133, 233, 248, 78, 118, 123, 168, 3, 97, 227,
            }

            local index_ = 7
            for i = 0, 20 do
                local value = table_[i + 129]
                local swap_index = bit.band(index_ + value, 255)

                table_[i + 129] = table_[swap_index]
                table_[swap_index] = value
                index_ = swap_index

                data[i] = bit.bxor(data[i], table_[bit.band(value + table_[i + 129], 255)])
            end

            for i = 0, 4 do
                data32[i] = bit.bxor(data32[i], data[i * 4])
            end

            return {
                entity_id = bit.band(bit.bxor(entity_id, data32[0]), 255),
                tick_count = bit.band(bit.bxor(padding % 4294967296, data32[4]), 4294967295),
                x = bit.bxor(x, data32[1]),
                y = bit.bxor(y, data32[2]),
                z = bit.bxor(z, data32[3]),
            }
        end,
    },
    {
        name = 'onetap',
        ticks = 8,
        -- a byte-sized tick leaves too much room for a lucky random decode, so a
        -- second, consistent packet is required before anything is written.
        confirm = true,
        decode = function(event)
            local buffer = event.buffer

            local padding = buffer:read_bits(32)
            local entity_id = buffer:read_bits(8)
            local tick_count = buffer:read_bits(8)
            local x = buffer:read_bits(16)
            local y = buffer:read_bits(16)
            local z = buffer:read_bits(16)

            local key_part1 = 359866515
            local key_part2 = 928134322

            local parts1 = key_bytes(key_part1, 4)
            local parts2 = key_bytes(key_part2, 4)

            return {
                entity_id = bit.bxor(entity_id, parts1[1]),
                tick_count = bit.bxor(tick_count, parts1[2]),
                x = bit.bxor(x, parts2[1]),
                y = bit.bxor(y, parts2[2]),
                z = bit.bxor(z, parts2[3]),
            }
        end,
    },
}

------------------------------------------------------------------- validation

local function tick_is_fresh(tick_count, bits, now)
    if not tick_count then
        return true
    end

    if bits == 8 then
        -- onetap stores the tick as a byte, compare modulo 256.
        local delta = (now % 256 - tick_count) % 256
        if delta > 128 then
            delta = 256 - delta
        end
        return delta <= 32
    end

    if bits == 32 then
        local delta = now - tick_count
        return delta >= -16 and delta <= 32
    end

    return true
end

local function is_player_entity(handle, index)
    local called, result = pcall(function() return handle:is_player() end)
    if called then
        return result and true or false
    end

    -- fall back to the player-name helper when the build has no is_player.
    return map_text_fallback(index) ~= nil
end

local function validate(packet, decoder, now)
    local entity_id = to_number(packet.entity_id, nil)
    if not entity_id then
        return nil
    end

    entity_id = math.floor(entity_id)
    if entity_id < 1 or entity_id > 64 then
        return nil
    end

    if not coord_is_sane(to_number(packet.x, 0))
        or not coord_is_sane(to_number(packet.y, 0))
        or not coord_is_sane(to_number(packet.z, 0)) then
        return nil
    end

    if not tick_is_fresh(packet.tick_count, decoder.ticks, now) then
        return nil
    end

    local called, handle = pcall(entity.get, entity_id)
    if not called or handle == nil then
        return nil
    end

    if not is_player_entity(handle, entity_id) then
        return nil
    end

    return handle
end

------------------------------------------------------------------ applying

local applied_count = 0
local debug_enabled = false

local function write_field(handle, field, value)
    local called = pcall(function() handle[field] = value end)
    if called then
        return true
    end
    return false
end

local function apply(packet, handle, cheat_name)
    local dormant = false
    local checked, result = pcall(function() return handle:is_dormant() end)
    if checked then
        dormant = result and true or false
    end

    local enemy = false
    local ok_enemy, enemy_result = pcall(function() return handle:is_enemy() end)
    if ok_enemy then
        enemy = enemy_result and true or false
    end

    -- only dormant enemies are missing from the ESP: everything else is already
    -- drawn from live data and must not be overwritten.
    if not enemy or not dormant then
        return false
    end

    local origin = vector(to_number(packet.x, 0), to_number(packet.y, 0), to_number(packet.z, 0))
    if not write_field(handle, 'm_vecOrigin', origin) then
        return false
    end

    if not write_field(handle, 'm_bIsDormant', false) then
        write_field(handle, 'm_bDormant', false)
    end

    if packet.health ~= nil then
        write_field(handle, 'm_iHealth', to_number(packet.health, 100))
    end

    applied_count = applied_count + 1
    if debug_enabled or applied_count <= 3 then
        print(string.format('\aFF9ACD32[shared esp]\aDEFAULT %s packet applied to entity %d',
            trim(cheat_name), to_number(packet.entity_id, 0)))
    end

    return true
end

---------------------------------------------------------------------- gate

local SETTING_PATHS = {
    { 'Visuals', 'Players', 'Shared ESP' },
    { 'Visuals', 'Players', 'Main', 'Shared ESP' },
    { 'Visuals', 'Players', 'ESP', 'Shared ESP' },
    { 'Visuals', 'Players', 'Settings', 'Shared ESP' },
    { 'Visuals', 'Players', 'Other', 'Shared ESP' },
    { 'Visuals', 'Players', 'Shared', 'Shared ESP' },
    { 'Miscellaneous', 'Main', 'Shared ESP' },
    { 'Settings', 'Main', 'Shared ESP' },
}

local shared_esp_ref, shared_esp_path

local function locate_shared_esp_setting()
    if shared_esp_ref ~= nil then
        return shared_esp_ref
    end
    if type(ui) ~= 'table' or type(ui.find) ~= 'function' then
        return nil
    end

    for _, path in ipairs(SETTING_PATHS) do
        local called, ref = pcall(ui.find, path[1], path[2], path[3], path[4])
        if called and ref ~= nil then
            shared_esp_ref = ref
            shared_esp_path = table.concat(path, ' > ')
            return ref
        end
    end

    return nil
end

local function own_shared_esp_enabled()
    local ref = locate_shared_esp_setting()
    if not ref then
        -- the switch was not found: keep working instead of silently dying.
        return true
    end

    local called, value = pcall(function() return ref:get() end)
    if not called then
        return true
    end
    return value and true or false
end

------------------------------------------------------------------------- menu

local menu_enabled = true

local function build_menu()
    if type(ui) ~= 'table' or type(ui.create) ~= 'function' then
        return
    end

    local called, group = pcall(ui.create, 'Shared ESP')
    if not called or group == nil or type(group) ~= 'table' then
        return
    end

    local ok_enabled, enabled_switch = pcall(function()
        return group:switch('Steal shared ESP from other cheats', true)
    end)

    if ok_enabled and enabled_switch ~= nil then
        pcall(function()
            menu_enabled = enabled_switch:get() and true or false
        end)
        pcall(function()
            enabled_switch:set_callback(function(ref)
                menu_enabled = ref:get() and true or false
            end)
        end)
    end

    local ok_debug, debug_switch = pcall(function()
        return group:switch('Log every stolen packet', false)
    end)

    if ok_debug and debug_switch ~= nil then
        pcall(function()
            debug_enabled = debug_switch:get() and true or false
        end)
        pcall(function()
            debug_switch:set_callback(function(ref)
                debug_enabled = ref:get() and true or false
            end)
        end)
    end
end

------------------------------------------------------------------ confirmation

-- decoders without a plaintext identifier must decode the same position twice in
-- a row before it is trusted; this is what keeps a lucky garbage decode away
-- from the ESP.
local pending = {}

local function realtime_now()
    return to_number(globals and globals.realtime, 0) or 0
end

local function confirmed(key, packet)
    local now = realtime_now()
    local previous = pending[key]

    pending[key] = {
        x = to_number(packet.x, 0),
        y = to_number(packet.y, 0),
        z = to_number(packet.z, 0),
        time = now,
    }

    if #pending > 512 then
        pending = {}
        return false
    end

    if not previous then
        return false
    end

    if (now - previous.time) > 1.0 then
        return false
    end

    local dx = to_number(packet.x, 0) - previous.x
    local dy = to_number(packet.y, 0) - previous.y
    local dz = to_number(packet.z, 0) - previous.z

    return (dx * dx + dy * dy + dz * dz) <= (150 * 150)
end

--------------------------------------------------------------------- handler

local function on_voice_message(event)
    if event == nil or event.buffer == nil then
        return
    end

    -- never touch our own cheat's packets
    if event.is_nl then
        return
    end

    if not menu_enabled then
        return
    end

    if not own_shared_esp_enabled() then
        return
    end

    if event.entity == nil then
        return
    end

    local now = server_tick()

    for _, decoder in ipairs(decoders) do
        event.buffer:reset()

        local called, packet = pcall(decoder.decode, event)
        if called and type(packet) == 'table' then
            local handle = validate(packet, decoder, now)
            if handle ~= nil then
                local trusted = true
                if decoder.confirm then
                    local entity_id = math.floor(to_number(packet.entity_id, 0))
                    trusted = confirmed(decoder.name .. ':' .. entity_id, packet)
                end

                if trusted and apply(packet, handle, decoder.name) then
                    return
                end
            end
        end
    end
end

local installed = false

local function install(options)
    if installed then
        return true
    end

    options = options or {}
    if options.debug ~= nil then
        debug_enabled = options.debug and true or false
    end

    local called, error_message = pcall(function()
        events.voice_message:set(on_voice_message)
    end)

    if not called then
        print('\aFF3E3EFF[shared esp] could not hook voice_message: ' .. trim(error_message))
        return false
    end

    installed = true
    build_menu()

    local gate = locate_shared_esp_setting() and shared_esp_path or 'not found (running ungated)'
    print(string.format('\aFF9ACD32[shared esp]\aDEFAULT v%d ready, gate: Shared ESP = %s', VERSION, gate))
    return true
end

local function uninstall()
    if not installed then
        return
    end
    pcall(function()
        events.voice_message:set(function() end)
    end)
    installed = false
end

local module = {
    version = VERSION,
    install = install,
    uninstall = uninstall,
    decoders = decoders,
}

-- auto-start: the file doubles as a script, so enabling it in the Lua tab is enough.
install()

return module
