local ffi = require 'ffi'
local vector = require 'vector'

local base64 = require 'gamesense/base64'
local clipboard = require 'gamesense/clipboard'

local c_entity = require 'gamesense/entity'
local csgo_weapons = require 'gamesense/csgo_weapons'
local trace = require 'gamesense/trace'
local localize = require 'gamesense/localize'

local http = require 'gamesense/http'
local websockets = require 'gamesense/websockets'

local inspect = require 'gamesense/inspect'

-- ===========================================================================
-- [kamidere fix] Коннект / загрузка.
-- Кадровые колбэки (paint, pre/post_render, override_view, net_update_*) вне
-- карты ничего не рисуют и не считают, но выполнялись каждый кадр, пока идёт
-- коннект и грузится карта. Теперь, пока локального игрока нет, они вообще не
-- вызываются. Плюс профилировщик: любой колбэк дольше 20 мс пишет строку в
-- консоль, чтобы было видно виновника тормозов.
-- Поставь true, если понадобится снова увидеть, какой колбэк тормозит: любая
-- строка дольше 20 мс напишет в консоль [kamidere perf]. По умолчанию выкл,
-- чтобы не тратить кадры на замеры.
local kamidere_profile = false
local kamidere_perf_limit = 0.020
local kamidere_world_events = {
    paint = true,
    pre_render = true,
    post_render = true,
    override_view = true,
    net_update_start = true,
    net_update_end = true
}
do
    if type(client) == 'table' and type(client.set_event_callback) == 'function' then
        local kamidere_set, kamidere_unset =
            client.set_event_callback, client.unset_event_callback

        local kamidere_wrapped = setmetatable({ }, { __mode = 'k' })

        local function kamidere_wrap(name, callback)
            local ready = kamidere_wrapped[callback]

            if ready ~= nil then
                return ready
            end

            local skip_outside_map = kamidere_world_events[name] == true

            ready = function(...)
                if skip_outside_map and entity.get_local_player() == nil then
                    return
                end

                if not kamidere_profile then
                    return callback(...)
                end

                local started = globals.realtime()
                local a, b, c, d = callback(...)
                local elapsed = globals.realtime() - started

                if elapsed >= kamidere_perf_limit then
                    pcall(client.color_log, 255, 90, 90, string.format(
                        '[kamidere perf] %s: %.1f ms',
                        tostring(name), elapsed * 1000
                    ))
                end

                return a, b, c, d
            end

            kamidere_wrapped[callback] = ready

            return ready
        end

        local ok = pcall(function()
            client.set_event_callback = function(name, callback, ...)
                if type(callback) == 'function' then
                    callback = kamidere_wrap(name, callback)
                end

                return kamidere_set(name, callback, ...)
            end

            if type(kamidere_unset) == 'function' then
                client.unset_event_callback = function(name, callback, ...)
                    if type(callback) == 'function'
                        and kamidere_wrapped[callback] ~= nil then
                        callback = kamidere_wrapped[callback]
                    end

                    return kamidere_unset(name, callback, ...)
                end
            end
        end)

        if not ok then
            client.set_event_callback = kamidere_set
            client.unset_event_callback = kamidere_unset
        end
    end
end

local function DUMMY(...)
    return ...
end

local function contains(list, value)
    for i = 1, #list do
        if list[i] == value then
            return i
        end
    end

    return nil
end

local function round(x)
    return math.floor(x + 0.5)
end

local script = { } do
    script.name = 'Kamibebra'
    script.build = 'Debug'
    script.user = _USER_NAME or 'admin'
end

local color = { } do
    color = ffi.typeof [[
        struct {
            unsigned char r;
            unsigned char g;
            unsigned char b;
            unsigned char a;
        }
    ]]

    local M = { } do
        M.__index = M

        function M:__tostring()
            return string.format(
                '%i, %i, %i, %i',
                self:unpack()
            )
        end

        function M.lerp(a, b, t)
            return color(
                a.r + t * (b.r - a.r),
                a.g + t * (b.g - a.g),
                a.b + t * (b.b - a.b),
                a.a + t * (b.a - a.a)
            )
        end

        function M:unpack()
            return self.r, self.g, self.b, self.a
        end

        function M:clone()
            return color(self:unpack())
        end

        function M:to_hex()
            return string.format(
                '%02x%02x%02x%02x',
                self:unpack()
            )
        end

        function M:hsv(h, s, v)
            local r, g, b

            h = (h % 1.0) * 360
            s = math.max(0, math.min(s, 1))
            v = math.max(0, math.min(v, 1))

            local c = v * s
            local x = c * (1 - math.abs((h / 60) % 2 - 1))
            local m = v - c

            if h < 60 then
                r, g, b = c, x, 0
            elseif h < 120 then
                r, g, b = x, c, 0
            elseif h < 180 then
                r, g, b = 0, c, x
            elseif h < 240 then
                r, g, b = 0, x, c
            elseif h < 300 then
                r, g, b = x, 0, c
            else
                r, g, b = c, 0, x
            end

            self.r = (r + m) * 255
            self.g = (g + m) * 255
            self.b = (b + m) * 255
            self.a = 255

            return self
        end
    end

    ffi.metatype(color, M)
end

local motion do
    motion = { }

    local function linear(t, b, c, d)
        return c * t / d + b
    end

    local function get_deltatime()
        return globals.frametime()
    end

    local function solve(easing_fn, prev, new, clock, duration)
        if clock <= 0 then return new end
        if clock >= duration then return new end

        prev = easing_fn(clock, prev, new - prev, duration)

        if type(prev) == 'number' then
            if math.abs(new - prev) < 0.001 then
                return new
            end

            local remainder = prev % 1.0

            if remainder < 0.001 then
                return math.floor(prev)
            end

            if remainder > 0.999 then
                return math.ceil(prev)
            end
        end

        return prev
    end

    function motion.interp(a, b, t, easing_fn)
        easing_fn = easing_fn or linear

        if type(b) == 'boolean' then
            b = b and 1 or 0
        end

        return solve(easing_fn, a, b, get_deltatime(), t)
    end
end

local utils = { } do
    local GetTimescale = vtable_bind('engine.dll', 'VEngineClient014', 91, 'float(__thiscall*)(void*)')

    function utils.lerp(a, b, t)
        return a + (b - a) * t
    end

    function utils.from_hex(hex)
        hex = string.gsub(hex, '#', '')

        local r = tonumber(string.sub(hex, 1, 2), 16)
        local g = tonumber(string.sub(hex, 3, 4), 16)
        local b = tonumber(string.sub(hex, 5, 6), 16)
        local a = tonumber(string.sub(hex, 7, 8), 16)

        return r, g, b, a or 255
    end

    function utils.to_hex(r, g, b, a)
        return string.format('%02x%02x%02x%02x', r, g, b, a)
    end

    function utils.extrapolate(pos, vel, ticks)
        return pos + vel * (ticks * globals.tickinterval())
    end

    function utils.normalize(x, min, max)
        local d = max - min

        while x < min do
            x = x + d
        end

        while x > max do
            x = x - d
        end

        return x
    end

    function utils.trim(str)
        return str
    end

    function utils.clamp(x, min, max)
        return math.max(min, math.min(x, max))
    end

    function utils.event_callback(event_name, callback, value)
        local fn = value == false
            and client.unset_event_callback
            or client.set_event_callback

        fn(event_name, callback)
    end

    function utils.get_eye_position(ent)
        local origin_x, origin_y, origin_z = entity.get_origin(ent)
        local offset_x, offset_y, offset_z = entity.get_prop(ent, 'm_vecViewOffset')

        if origin_x == nil or offset_x == nil then
            return nil
        end

        local eye_pos_x = origin_x + offset_x
        local eye_pos_y = origin_y + offset_y
        local eye_pos_z = origin_z + offset_z

        return eye_pos_x, eye_pos_y, eye_pos_z
    end

    function utils.get_player_weapons(ent)
        local weapons = { }

        for i = 0, 63 do
            local weapon = entity.get_prop(
                ent, 'm_hMyWeapons', i
            )

            if weapon == nil then
                goto continue
            end

            table.insert(weapons, weapon)
            ::continue::
        end

        return weapons
    end

    function utils.random_int(min, max)
        if min > max then
            min, max = max, min
        end

        return client.random_int(min, max)
    end

    function utils.random_float(min, max)
        if min > max then
            min, max = max, min
        end

        return client.random_float(min, max)
    end

    function utils.get_clock()
        return globals.frametime() / GetTimescale()
    end

    function utils.merge(...)
        local str = ''

        for i = 1, select('#', ...) do
            str = str .. select(i, ...)
        end

        return str
    end

    function utils.normalize_angle(angle)
        while angle > 180 do
            angle = angle - 360
        end

        while angle < -180 do
            angle = angle + 360
        end

        return angle
    end
end

local wrappers = { } do
    function wrappers.linear(t, b, c, d)
        return c * t / d + b
    end

    function wrappers.solve(easing_fn, prev, new, clock, duration)
        if clock <= 0 then
            return new
        end

        if clock >= duration then
            return new
        end

        prev = easing_fn(clock, prev, new - prev, duration)

        if type(prev) == "number" then
            if math.abs(new - prev) < 0.001 then
                return new
            end

            local fmod = prev % 1

            if fmod < 0.001 then
                return math.floor(prev)
            end

            if fmod > 0.999 then
                return math.ceil(prev)
            end
        end

        return prev
    end

    function wrappers.interp(a, b, t, easing_fn)
        easing_fn = easing_fn or wrappers.linear

        if type(b) == "boolean" then
            b = b and 1 or 0
        end

        return wrappers.solve(easing_fn, a, b, utils.get_clock(), t)
    end

    function wrappers.normalize_yaw(yaw)
        return (yaw + 180) % -360 + 180
    end
end

local ilocalize = { } do
    local ConvertAnsiToUnicode = vtable_bind(
        'localize.dll', 'Localize_001', 15, 'int(__thiscall*)(void*, const char *ansi, wchar_t *unicode, int buffer_size)'
    )

    function ilocalize.ansi_to_unicode(ansi, unicode, buffer_size)
        return ConvertAnsiToUnicode(ansi, unicode, buffer_size)
    end
end

local surface = { } do
    local wide = ffi.new 'int[1]'
    local tall = ffi.new 'int[1]'

    local SetColor = vtable_bind('vguimatsurface.dll', 'VGUI_Surface031', 15, 'void(__thiscall*)(void* thisptr, int r, int g, int b, int a)')

    local SetTextFont = vtable_bind('vguimatsurface.dll', 'VGUI_Surface031', 23, 'void(__thiscall*)(void*, unsigned int font_id)')
    local SetTextColor = vtable_bind('vguimatsurface.dll', 'VGUI_Surface031', 25, 'void(__thiscall*)(void*, int r, int g, int b, int a)')
    local SetTextPos = vtable_bind('vguimatsurface.dll', 'VGUI_Surface031', 26, 'void(__thiscall*)(void*, int x, int y)')
    local DrawPrintText = vtable_bind('vguimatsurface.dll', 'VGUI_Surface031', 28, 'void(__thiscall*)(void*, const wchar_t *text, int maxlen, int draw_type)')

    local GetFontTall = vtable_bind('vguimatsurface.dll', 'VGUI_Surface031', 74, 'int(__thiscall*)(void*, unsigned int font)')
    local GetTextSize = vtable_bind('vguimatsurface.dll', 'VGUI_Surface031', 79, 'void(__thiscall*)(void*, unsigned int font, const wchar_t *text, int &wide, int &tall)')

    local DrawFilledRectFade = vtable_bind('vguimatsurface.dll', 'VGUI_Surface031', 123, 'void(__thiscall*)(void*, int x0, int y0, int x1, int y1, unsigned int alpha0, unsigned int alpha1, bool bHorizontal)')

    function surface.text_tall(font)
        return GetFontTall(font)
    end

    function surface.measure_text(font, text)
        local buffer = ffi.new 'wchar_t[2048]'

        ilocalize.ansi_to_unicode(text, buffer, 2048)
        GetTextSize(font, buffer, wide, tall)

        return wide[0], tall[0]
    end

    function surface.text(font, x, y, r, g, b, a, text)
        local len = #text

        if len <= 0 then
            return
        end

        local buffer = ffi.new 'wchar_t[2048]'

        ilocalize.ansi_to_unicode(text, buffer, 2048)

        SetTextFont(font)

        SetTextPos(x, y)
        SetTextColor(r, g, b, a)

        DrawPrintText(buffer, len, 0)
    end

    function surface.fade(x, y, w, h, r0, g0, b0, a0, r1, g1, b1, a1, horizontal)
        SetColor(r0, g0, b0, a0)
        DrawFilledRectFade(x, y, x + w, y + h, 255, 0, horizontal)

        SetColor(r1, g1, b1, a1)
        DrawFilledRectFade(x, y, x + w, y + h, 0, 255, horizontal)
    end
end

local reference = { } do
    reference.ragebot = {
        weapon_type = ui.reference(
            'Rage', 'Weapon type', 'Weapon type'
        ),

        aimbot = {
            enabled = {
                ui.reference('Rage', 'Aimbot', 'Enabled')
            },

            double_tap = {
                ui.reference('Rage', 'Aimbot', 'Double tap')
            },

            target_hitbox = ui.reference(
                'Rage', 'Aimbot', 'Target hitbox'
            ),

            force_body_aim = ui.reference(
                'Rage', 'Aimbot', 'Force body aim'
            ),

            minimum_hit_chance = ui.reference(
                'Rage', 'Aimbot', 'Minimum hit chance'
            ),

            minimum_damage = ui.reference(
                'Rage', 'Aimbot', 'Minimum damage'
            ),

            minimum_damage_override = {
                ui.reference('Rage', 'Aimbot', 'Minimum damage override')
            },

            automatic_scope = ui.reference(
                'Rage', 'Aimbot', 'Automatic scope'
            )
        },

        other = {
            quick_peek_assist = {
                ui.reference('Rage', 'Other', 'Quick peek assist')
            },

            quick_peek_assist_mode = {
                ui.reference('Rage', 'Other', 'Quick peek assist mode')
            },

            quick_peek_assist_distance = ui.reference(
                'Rage', 'Other', 'Quick peek assist distance'
            ),

            duck_peek_assist = ui.reference(
                'Rage', 'Other', 'Duck peek assist'
            )
        }
    }

    reference.antiaim = {
        angles = {
            enabled = ui.reference(
                'AA', 'Anti-aimbot angles', 'Enabled'
            ),

            pitch = {
                ui.reference('AA', 'Anti-aimbot angles', 'Pitch')
            },

            yaw_base = ui.reference(
                'AA', 'Anti-aimbot angles', 'Yaw base'
            ),

            yaw = {
                ui.reference('AA', 'Anti-aimbot angles', 'Yaw')
            },

            yaw_jitter = {
                ui.reference('AA', 'Anti-aimbot angles', 'Yaw jitter')
            },

            body_yaw = {
                ui.reference('AA', 'Anti-aimbot angles', 'Body yaw')
            },

            freestanding_body_yaw = ui.reference(
                'AA', 'Anti-aimbot angles', 'Freestanding body yaw'
            ),

            edge_yaw = ui.reference(
                'AA', 'Anti-aimbot angles', 'Edge yaw'
            ),

            freestanding = {
                ui.reference('AA', 'Anti-aimbot angles', 'Freestanding')
            },

            roll = ui.reference(
                'AA', 'anti-aimbot angles', 'Roll'
            )
        },

        fake_lag = {
            enabled = {
                ui.reference('AA', 'Fake lag', 'Enabled')
            },

            amount = ui.reference(
                'AA', 'Fake lag', 'Amount'
            ),

            variance = ui.reference(
                'AA', 'Fake lag', 'Variance'
            ),

            limit = ui.reference(
                'AA', 'Fake lag', 'Limit'
            ),
        },

        other = {
            slow_motion = {
                ui.reference('AA', 'Other', 'Slow motion')
            },

            on_shot_antiaim = {
                ui.reference('AA', 'Other', 'On shot anti-aim')
            },

            leg_movement = ui.reference(
                'AA', 'Other', 'Leg movement'
            ),

            fake_peek = {
                ui.reference('AA', 'Other', 'Fake peek')
            }
        }
    }

    reference.visuals = {
        effects = {
            remove_scope_overlay = ui.reference(
                'Visuals', 'Effects', 'Remove scope overlay'
            )
        }
    }

    reference.misc = {
        miscellaneous = {
            draw_console_output = ui.reference(
                'Misc', 'Miscellaneous', 'Draw console output'
            ),

            ping_spike = {
                ui.reference('Misc', 'Miscellaneous', 'Ping spike')
            }
        },

        settings = {
            menu_color = ui.reference(
                'Misc', 'Settings', 'Menu color'
            ),

            dpi_scale = ui.reference(
                'Misc', 'Settings', 'DPI scale'
            )
        }
    }

    reference.playerlist = {
        players = ui.reference(
            'Players', 'Players', 'Player list'
        ),

        force_body = ui.reference(
            'Players', 'Adjustments', 'Force body yaw'
        ),

        force_body_value = ui.reference(
            'Players', 'Adjustments', 'Force body yaw value'
        ),

        reset = ui.reference(
            'Players', 'Players', 'Reset all'
        )
    }

    function reference.get_dpi()
        local matched = string.match(
            ui.get(reference.misc.settings.dpi_scale), '(%d+)%%'
        )

        if not matched then
            return 0
        end

        return matched * 0.01
    end

    function reference.get_color(to_hex)
        if to_hex then
            return utils.to_hex(ui.get(reference.misc.settings.menu_color))
        end

        return ui.get(reference.misc.settings.menu_color)
    end

    function reference.get_override_damage()
        return ui.get(reference.ragebot.aimbot.minimum_damage_override[3])
    end

    function reference.get_minimum_damage()
        return ui.get(reference.ragebot.aimbot.minimum_damage)
    end

    function reference.is_freestanding()
        return ui.get(reference.antiaim.angles.freestanding[1])
            and ui.get(reference.antiaim.angles.freestanding[2])
    end

    function reference.is_slow_motion()
        return ui.get(reference.antiaim.other.slow_motion[1])
            and ui.get(reference.antiaim.other.slow_motion[2])
    end

    function reference.is_double_tap_active()
        return ui.get(reference.ragebot.aimbot.double_tap[1])
            and ui.get(reference.ragebot.aimbot.double_tap[2])
    end

    function reference.is_override_minimum_damage()
        return ui.get(reference.ragebot.aimbot.minimum_damage_override[1])
            and ui.get(reference.ragebot.aimbot.minimum_damage_override[2])
    end

    function reference.is_on_shot_antiaim_active()
        return ui.get(reference.antiaim.other.on_shot_antiaim[1])
            and ui.get(reference.antiaim.other.on_shot_antiaim[2])
    end

    function reference.is_duck_peek_assist()
        return ui.get(reference.ragebot.other.duck_peek_assist)
    end

    function reference.is_quick_peek_assist()
        return ui.get(reference.ragebot.other.quick_peek_assist[1])
            and ui.get(reference.ragebot.other.quick_peek_assist[2])
    end
end

local event_system = { } do
    local function find(list, value)
        for i = 1, #list do
            if value == list[i] then
                return i
            end
        end

        return nil
    end

    local EventList = { } do
        EventList.__index = EventList

        function EventList:new()
            return setmetatable({
                list = { },
                count = 0
            }, self)
        end

        function EventList:__len()
            return self.count
        end

        function EventList:set(callback)
            if not find(self.list, callback) then
                self.count = self.count + 1
                table.insert(self.list, callback)
            end

            return self
        end

        function EventList:unset(callback)
            local index = find(self.list, callback)

            if index ~= nil then
                self.count = self.count - 1
                table.remove(self.list, index)
            end

            return self
        end

        function EventList:fire(...)
            local list = self.list

            for i = 1, #list do
                list[i](...)
            end

            return self
        end
    end

    local EventBus = { } do
        local function __index(list, k)
            local value = rawget(list, k)

            if value == nil then
                value = EventList:new()
                rawset(list, k, value)
            end

            return value
        end

        function EventBus:new()
            return setmetatable({ }, {
                __index = __index
            })
        end
    end

    function event_system:new()
        return EventBus:new()
    end
end

local ui_callback = { } do
    local lookup = { }

    function ui_callback.set(item, callback, force_call)
        if lookup[item] == nil then
            local list = { }

            -- wtf is that
            ui.set_callback(item, function()
                for i = 1, #list do
                    list[i](item)
                end
            end)

            lookup[item] = list
        end

        local index = contains(lookup[item])

        if index == nil then
            table.insert(lookup[item], callback)
        end

        if force_call then
            callback(item)
        end

        return item
    end

    function ui_callback.unset(item, callback)
        local list = lookup[item]

        if list == nil then
            return
        end

        local index = contains(list, callback)

        if index ~= nil then
            table.remove(list, index)
        end

        return item
    end
end

local theme_controller = { } do
    local function tohex(r, g, b, a)
        return string.format(
            '%02x%02x%02x%02x',
            r, g, b, a or 255
        )
    end

    local invokers = { }

    local menu_color = ui.reference(
        'Misc', 'Settings', 'Menu color'
    )

    local hex = tohex(ui.get(menu_color))

    local Wrapper = { } do
        Wrapper.__index = Wrapper

        function Wrapper:__call()
            local repl = string.format(
                '\a%s%%1\a%s', hex, 'FFFFFFC8'
            )

            local result = string.gsub(
                self.text, '${(.-)}', repl
            )

            return result
        end

        function Wrapper:new(text)
            return setmetatable({
                text = text
            }, self)
        end
    end

    local function table_pack(...)
        local result = { }

        for i = 1, select('#', ...) do
            result[i] = select(i, ...)
        end

        return result
    end

    local function update_invoker(invoker)
        local args = invoker.args

        invoker.item:set(invoker.callback(
            unpack(args, 1, table.maxn(args))
        ))
    end

    function theme_controller.wrap(text)
        return Wrapper:new(text)
    end

    function theme_controller.update()
        for i = 1, #invokers do
            update_invoker(invokers[i])
        end
    end

    function theme_controller.push(item, callback, ...)
        local invoker = {
            item = item,
            args = table_pack(...),
            callback = callback
        }

        update_invoker(invoker)
        table.insert(invokers, invoker)
    end

    local callbacks do
        local function on_menu_color(item)
            hex = tohex(ui.get(item))
            theme_controller.update()
        end

        ui_callback.set(menu_color, on_menu_color)
    end
end

local ragebot = { } do
    local item_data = { }

    local ref_weapon_type = ui.reference(
        'Rage', 'Weapon type', 'Weapon type'
    )

    local e_hotkey_mode = {
        [0] = 'Always on',
        [1] = 'On hotkey',
        [2] = 'Toggle',
        [3] = 'Off hotkey'
    }

    local function get_value(item)
        local type = ui.type(item)
        local value = { ui.get(item) }

        if type == 'hotkey' then
            local mode = e_hotkey_mode[value[2]]
            local keycode = value[3] or 0

            return { mode, keycode }
        end

        return value
    end

    function ragebot.set(item, ...)
        local weapon_type = ui.get(ref_weapon_type)

        if item_data[item] == nil then
            item_data[item] = { }
        end

        local data = item_data[item]

        if data[weapon_type] == nil then
            data[weapon_type] = {
                type = weapon_type,
                value = get_value(item)
            }
        end

        ui.set(item, ...)
    end

    function ragebot.unset(item)
        local data = item_data[item]

        if data == nil then
            return
        end

        local weapon_type = ui.get(ref_weapon_type)

        for k, v in pairs(data) do
            ui.set(ref_weapon_type, v.type)
            ui.set(item, unpack(v.value))

            data[k] = nil
        end

        ui.set(ref_weapon_type, weapon_type)
        item_data[item] = nil
    end
end

local override = { } do
    local item_data = { }

    local e_hotkey_mode = {
        [0] = 'Always on',
        [1] = 'On hotkey',
        [2] = 'Toggle',
        [3] = 'Off hotkey'
    }

    local function get_value(item)
        local type = ui.type(item)
        local value = { ui.get(item) }

        if type == 'hotkey' then
            local mode = e_hotkey_mode[value[2]]
            local keycode = value[3] or 0

            return { mode, keycode }
        end

        return value
    end

    function override.get(item)
        local value = item_data[item]

        if value == nil then
            return nil
        end

        return unpack(value)
    end

    function override.set(item, ...)
        if item_data[item] == nil then
            item_data[item] = get_value(item)
        end

        ui.set(item, ...)
    end

    function override.unset(item)
        local value = item_data[item]

        if value == nil then
            return
        end

        ui.set(item, unpack(value))
        item_data[item] = nil
    end
end

local logging = { } do
    local SCRIPT_NAME = script.name

    local SOUND_SUCCESS = 'ui\\beepclear.wav'
    local SOUND_FAILURE = 'resource\\warning.wav'

    local play = cvar.play

    local function display_tag(r, g, b)
        local text = string.format(
            '[%s]',
            SCRIPT_NAME
        )

        client.color_log(r, g, b, text, ' \0')
    end

    function logging.log(msg)
        display_tag(240, 240, 240)
        client.color_log(255, 255, 255, msg)
    end

    function logging.success(msg)
        display_tag(reference.get_color())

        client.color_log(255, 255, 255, msg)
        play:invoke_callback(SOUND_SUCCESS)
    end

    function logging.error(msg)
        display_tag(250, 50, 75)

        client.color_log(255, 255, 255, msg)
        play:invoke_callback(SOUND_FAILURE)
    end
end

local localdb = { } do
    local BASE64_KEY = '41IwhiXV5v3eaJfgk6SrW0ROKolCMYEUcGBPmb9xzu2HZLjDFys8dpntTQNqA7+/='

    local PATH = '.'
    local FILE = PATH .. '\\emberlash_db.dat'

    local store = { }

    local function read_file()
        return readfile(FILE)
    end

    local function write_file(str)
        writefile(FILE, str)
    end

    local function encode_data(data)
        local ok, result = pcall(
            json.stringify, data
        )

        if not ok then
            return false, result
        end

        ok, result = pcall(
            base64.encode, result, BASE64_KEY
        )

        if not ok then
            return false, result
        end

        return true, result
    end

    local function decode_data(data)
        local ok, result = pcall(
            base64.decode, data, BASE64_KEY
        )

        if not ok then
            return false, result
        end

        ok, result = pcall(
            json.parse, result
        )

        if not ok then
            return false, result
        end

        return true, result
    end

    local function write_storage(data)
        local ok, result = encode_data(data)

        if not ok then
            logging.error(
                'Unable to encode data'
            )

            return false
        end

        write_file(result)

        return true
    end

    local function parse_storage()
        local content = read_file()

        -- if can't read file, create
        -- new one with empty database
        if content == nil then
            if not write_storage { } then
                logging.log 'Unable to create db'
            end

            return { }
        end

        local ok, result = decode_data(content)

        if not ok then
            logging.error 'Unable to decode db'
            logging.log 'Trying to flush db'

            if not write_storage { } then
                logging.error 'Unable to flush db'
            end

            return { }
        end

        return result
    end

    local M = { } do
        function M:__index(key)
            return store[key]
        end

        function M:__newindex(key, value)
            store[key] = value
            write_storage(store)
        end
    end

    store = parse_storage()
    setmetatable(localdb, M)
end

local config_system = { } do
    local BASE64_KEY = 'bjW9MagJsut5xDz36Hvl74nC8Eoy0GIUVX2NLQepckFfrBYOhRZKAwmSqidP1T+/='

	local HOTKEY_MODE = {
        [0] = 'Always on',
        [1] = 'On hotkey',
        [2] = 'Toggle',
        [3] = 'Off hotkey'
    }

    local item_list = { }
    local item_data = { }

    local function get_item_value(item)
        if item._phase_read_base then return { item._phase_read_base() } end
        if item.type == 'hotkey' then
            local _, mode, key = item:get()

            return { HOTKEY_MODE[mode], key or 0 }
        end

        return { item:get() }
    end

    local function get_key_values(arr)
        local list = { }

        if arr ~= nil then
            for i = 1, #arr do
                list[arr[i]] = i
            end
        end

        return list
    end

    function config_system.push(tab, name, item)
        if item_data[tab] == nil then
            item_data[tab] = { }
        end

        local data = {
            tab = tab,
            name = name,
            item = item
        }

        if item_data[tab][name] ~= nil then
            client.error_log(string.format(
                'config collision: [ %s, %s ]',
                tab, name
            ))
        end

        item_data[tab][name] = item
        table.insert(item_list, data)

        return item
    end

    function config_system.encode(data)
        local ok, result = pcall(
            json.stringify, data
        )

        if not ok then
            return false, result
        end

        ok, result = pcall(
            base64.encode,
            result,
            BASE64_KEY
        )

        if not ok then
            return false, result
        end

        return true, string.format(
            'emberlash_%s_', result
        )
    end

    function config_system.decode(str)
        local data = str:match(
            '%emberlash%_(.-)_'
        )

        if data == nil then
            return false, 'Invalid config'
        end

        local ok, result = pcall(
            base64.decode,
            data,
            BASE64_KEY
        )

        if not ok then
            return false, result
        end

        ok, result = pcall(
            json.parse, result
        )

        if not ok then
            return false, result
        end

        return true, result
    end

    function config_system.import(data, categories)
        if data == nil then
            return false, 'config is empty'
        end

        local keys = get_key_values(categories)

        for k, v in pairs(data) do
            if categories ~= nil and keys[k] == nil then
                goto continue
            end

            local items = item_data[k]

            if items == nil then
                goto continue
            end

            for m, n in pairs(v) do
                local item = items[m]

                if item ~= nil then
                    if k == 'Visuals' and (m == 'hitsound.body_sound' or m == 'hitsound.head_sound')
                        and type(n) == 'table' and type(n[1]) == 'string' then
                        if n[1] == 'Custom' then n = {'Off'}
                        elseif n[1]:sub(1, 9) == 'GitHub - ' then n = {n[1]:sub(10)} end
                        local sound_aliases = { ['1 (1)']='Neverlose', ['Bameware Mouse Click']='Bameware',
                            ['Qbeep']='Beep', ['Bubble']='Blub', ['Lox']='Sparkle', ['Wow']='Sparkle',
                            ['Sound']='Rusths', ['Cod 2']='COD' }
                        if sound_aliases[n[1]] then n = {sound_aliases[n[1]]} end
                    end
                    -- Map removed defensive aliases in old Kamidere configs.
                    if k == 'Builder' and type(m) == 'string' and type(n) == 'table'
                        and type(n[1]) == 'string' then
                        local value = n[1]
                        local is_pitch = m:match(':defensive_pitch$') ~= nil
                        local is_yaw = m:match(':defensive_yaw$') ~= nil
                        local aliases = {
                            ['Custom'] = 'Static', ['Three point'] = '3-Way',
                            ['Five point'] = '5-Way', ['Jitter (DejaVu)'] = 'Jitter sent',
                            ['L&R (DejaVu)'] = 'Left / Right sent',
                            ['Spin (DejaVu)'] = 'Spin sent', ['Skitter (DejaVu)'] = 'Skitter',
                            ['Spin (BlueDuck)'] = 'Defensive spin', ['Jitter (BlueDuck)'] = 'Random switch',
                            ['Flick (BlueDuck)'] = 'Flick 111',
                            ['Automatic (DejaVu)'] = 'Off'
                        }
                        local yaw_aliases = {
                            ['Pitch Exploit'] = 'Side jitter', ['Spin pitch'] = 'Defensive spin',
                            ['Jitter pitch'] = 'Random switch', ['Flick pitch'] = 'Flick 111',
                            ['Fake Up'] = 'Offset 5'
                        }
                        if is_yaw and yaw_aliases[value] then
                            n = {yaw_aliases[value]}
                        elseif value == 'Ping Pattern' and (m:match(':yaw_left_delay_mode$') or m:match(':yaw_right_delay_mode$')) then
                            n = {'Experemental'}
                        elseif value == 'Inherit' and (m:match(':defensive_yaw_modifier$') or m:match(':defensive_body_yaw_def$')) then
                            n = {'Off'}
                        elseif is_pitch and (value == 'Jitter sent' or value == 'Jitter (DejaVu)') then
                            n = {'Switch'}
                        elseif (is_pitch or is_yaw) and aliases[value] then
                            n = {aliases[value]}
                        end
                    end
                    if item._phase_import_base then
                        pcall(item._phase_import_base, unpack(n))
                    else
                        pcall(item.set, item, unpack(n))
                    end
                end
            end

            ::continue::
        end

        return true, nil
    end

    function config_system.export(categories)
        local list = { }

        local keys = get_key_values(categories)

        for k, v in pairs(item_data) do
            if categories ~= nil and keys[k] == nil then
                goto continue
            end

            local values = { }

            for m, n in pairs(v) do
                values[m] = get_item_value(n)
            end

            list[k] = values

            ::continue::
        end

        return list
    end
end

local menu = { } do
    local event_bus = event_system:new()

    local Item = { } do
        Item.__index = Item

        local function pack(ok, ...)
            if not ok then
                return nil
            end

            return ...
        end

        local function get_value_array(ref)
            return { pack(pcall(ui.get, ref)) }
        end

        local function get_key_values(arr)
            local list = { }

            for i = 1, #arr do
                list[arr[i]] = i
            end

            return list
        end

        local function update_item_values(item, initial)
            local value = get_value_array(item.ref)

            item.value = value

            if initial then
                item.default = value
            end

            if item.type == 'multiselect' then
                item.key_values = get_key_values(unpack(value))
            end
        end

        function Item:new(ref)
            return setmetatable({
                ref = ref,
                type = nil,

                list = { },
                value = { },
                default = { },
                key_values = { },

                callbacks = { }
            }, self)
        end

        function Item:init(...)
            local function callback()
                update_item_values(self, false)
                self:fire_events()

                event_bus.item_changed:fire(self)
            end

            self.type = ui.type(self.ref)

            local can_have_callback = (
                self.type ~= 'label' and
                self.type ~= 'unknown'
            )

            if can_have_callback then
                update_item_values(self, true)
                pcall(ui.set_callback, self.ref, callback)
            end

            if self.type == 'multiselect' or self.type == 'list' then
                self.list = select(4, ...)
            end

            if self.type == 'button' then
                local fn = select(4, ...)

                if fn ~= nil then
                    self:set_callback(fn)
                end
            end

            event_bus.item_init:fire(self)
        end

        function Item:get(key)
            local have_update_callback = (
                self.type ~= 'hotkey' and
                self.type ~= 'textbox' and
                self.type ~= 'unknown'
            )

            if not have_update_callback then
                return ui.get(self.ref)
            end

            if key ~= nil then
                return self.key_values[key] ~= nil
            end

            return unpack(self.value)
        end

        function Item:set(...)
            ui.set(self.ref, ...)
            update_item_values(self, false)
        end

        function Item:update(...)
            ui.update(self.ref, ...)
        end

        function Item:reset()
            pcall(ui.set, self.ref, unpack(self.default))
        end

        function Item:set_enabled(value)
            return ui.set_enabled(self.ref, value)
        end

        function Item:set_visible(value)
            return ui.set_visible(self.ref, value)
        end

        function Item:set_callback(callback, force_call)
            local index = contains(self.callbacks, callback)

            if index == nil then
                table.insert(self.callbacks, callback)
            end

            if force_call then
                callback(self)
            end

            return self
        end

        function Item:unset_callback(callback)
            local index = contains(self.callbacks, callback)

            if index ~= nil then
                table.remove(self.callbacks, index)
            end

            return self
        end

        function Item:fire_events()
            local list = self.callbacks

            for i = 1, #list do
                list[i](self)
            end
        end
    end

    function menu.new(fn, ...)
        local argv, argc = { }, select('#', ...)

        for i = 1, argc do
            argv[i] = select(i, ...)
        end

        if fn == ui.new_button and type(argv[4]) ~= 'function' then
            argv[4] = DUMMY
        end

        local ref = fn(unpack(argv, 1, argc))

        local item = Item:new(ref) do
            item:init(...)
        end

        return item
    end

    function menu.get_event_bus()
        return event_bus
    end
end

local menu_logic = { } do
    local item_data = { }
    local item_list = { }

    local logic_events = event_system:new()

    function menu_logic.get_event_bus()
        return logic_events
    end

    function menu_logic.set(item, value)
        if item == nil or item.ref == nil then
            return
        end

        item_data[item.ref] = value
    end

    function menu_logic.force_update()
        for i = 1, #item_list do
            local item = item_list[i]

            if item == nil then
                goto continue
            end

            local ref = item.ref

            if ref == nil then
                goto continue
            end

            local value = item_data[ref]

            if value == nil then
                goto continue
            end

            item:set_visible(value)
            item_data[ref] = false

            ::continue::
        end
    end

    local menu_events = menu.get_event_bus() do
        local function on_item_init(item)
            item_data[item.ref] = false
            item:set_visible(false)

            table.insert(item_list, item)
        end

        local function on_item_changed(...)
            logic_events.update:fire(...)
            menu_logic.force_update()
        end

        menu_events.item_init:set(on_item_init)
        menu_events.item_changed:set(on_item_changed)
    end
end

local text_anims = { } do
    local function u8(str)
        local chars = { }
        local count = 0

        for c in string.gmatch(str, '.[\128-\191]*') do
            count = count + 1
            chars[count] = c
        end

        return chars, count
    end

    function text_anims.gradient(str, time, r1, g1, b1, a1, r2, g2, b2, a2)
        local list = { }

        local strbuf, strlen = u8(str)
        local div = 1 / (strlen - 1)

        local delta_r = r2 - r1
        local delta_g = g2 - g1
        local delta_b = b2 - b1
        local delta_a = a2 - a1

        for i = 1, strlen do
            local char = strbuf[i]

            local t = time do
                t = t % 2

                if t > 1 then
                    t = 2 - t
                end
            end

            local r = r1 + t * delta_r
            local g = g1 + t * delta_g
            local b = b1 + t * delta_b
            local a = a1 + t * delta_a

            local hex = utils.to_hex(r, g, b, a)

            table.insert(list, '\a')
            table.insert(list, hex)
            table.insert(list, char)

            time = time + div
        end

        return table.concat(list)
    end
end

    function text_anims.astolfo(str, time, h, s, v, scale)
        local list = { }

        local strbuf = {}
        for ch in str:gmatch('.[\128-\191]*') do strbuf[#strbuf+1] = ch end
        local strlen = #strbuf
        local div = 1 / math.max(1, strlen - 1)

        local col = color()

        for i = 1, strlen do
            local char = strbuf[i]

            local angle = (time - math.floor(time)) % 1.0

            if angle > 0.5 then
                angle = 1.0 - angle
            end

            col:hsv(h + angle, s, v)

            local hex = col:to_hex()

            table.insert(list, '\a')
            table.insert(list, hex)
            table.insert(list, char)

            time = time + div * scale
        end

        return table.concat(list)
    end

local text_fmt = { } do
    local function decompose(str)
        local result, len = { }, #str

        local i, j = str:find('\a', 1)

        if i == nil then
            table.insert(result, {
                str, nil
            })
        end

        if i ~= nil and i > 1 then
            table.insert(result, {
                str:sub(1, i - 1), nil
            })
        end

        while i ~= nil do
            local hex = nil

            if str:sub(j + 1, j + 7) == 'DEFAULT' then
                j = j + 8
            else
                hex = str:sub(j + 1, j + 8)
                j = j + 9
            end

            local m, n = str:find('\a', j)

            if m == nil then
                if j <= len then
                    table.insert(result, {
                        str:sub(j), hex
                    })
                end

                break
            end

            table.insert(result, {
                str:sub(j, m - 1), hex
            })

            i, j = m, n
        end

        return result
    end

    function text_fmt.color(str)
        local list = decompose(str)
        local len = #list

        return list, len
    end
end

local localplayer = { } do
    local pre_flags = 0
    local post_flags = 0

    localplayer.is_moving = false
    localplayer.is_onground = false
    localplayer.is_crouched = false

    localplayer.body_yaw = 0
    localplayer.sent_packets = 0

    localplayer.duck_amount = 0.0

    localplayer.velocity = vector()
    localplayer.velocity2d_sqr = 0

    localplayer.move_dir = vector()
    localplayer.eye_position = vector()

    -- from @enq
    local function is_peeking(player)
        local should, vulnerable = false, false
        local velocity = vector(entity.get_prop(player, 'm_vecVelocity'))

        local eye = vector(client.eye_position())
        local peye = utils.extrapolate(eye, velocity, 14)

        local enemies = entity.get_players(true)

        for i = 1, #enemies do
            local enemy = enemies[i]

            local esp_data = entity.get_esp_data(enemy)

            if esp_data == nil then
                goto continue
            end

            if bit.band(esp_data.flags, bit.lshift(1, 11)) ~= 0 then
                vulnerable = true
                goto continue
            end

            local head = vector(entity.hitbox_position(enemy, 0))
            local phead = utils.extrapolate(head, velocity, 4)

            local entindex, damage = client.trace_bullet(player, peye.x, peye.y, peye.z, phead.x, phead.y, phead.z)

            if damage ~= nil and damage > 0 then
                should = true
                break
            end

            ::continue::
        end

        return should, vulnerable
    end

    local function get_body_yaw(player)
        local entity_info = c_entity(player)

        if entity_info == nil then
            return
        end

        local anim_state = entity_info:get_anim_state()

        if anim_state == nil then
            return
        end

        local eye_angles_y = anim_state.eye_angles_y
        local goal_feet_yaw = anim_state.goal_feet_yaw

        return utils.normalize(
            eye_angles_y - goal_feet_yaw, -180, 180
        )
    end

    local function on_pre_predict_command(cmd)
        local me = entity.get_local_player()

        if me == nil then
            return
        end

        pre_flags = entity.get_prop(me, 'm_fFlags')
    end

    local function on_predict_command(cmd)
        local me = entity.get_local_player()

        if me == nil then
            return
        end

        post_flags = entity.get_prop(me, 'm_fFlags')
    end

    local function on_setup_command(cmd)
        local me = entity.get_local_player()

        if me == nil then
            return
        end

        local peeking, vulnerable = is_peeking(me)

        local is_onground = bit.band(pre_flags, 1) ~= 0
            and bit.band(post_flags, 1) ~= 0

        local velocity = vector(entity.get_prop(me, 'm_vecVelocity'))
        local duck_amount = entity.get_prop(me, 'm_flDuckAmount')

        local velocity2d_sqr = velocity:length2dsqr()

        localplayer.is_moving = velocity2d_sqr > 5 * 5
        localplayer.is_onground = is_onground

        localplayer.is_peeking = peeking
        localplayer.is_vulnerable = vulnerable

        if cmd.chokedcommands == 0 then
            localplayer.body_yaw = get_body_yaw(me)

            localplayer.sent_packets = (
                localplayer.sent_packets + 1
            )

            localplayer.eye_position = client.eye_position()
            localplayer.is_crouched = duck_amount > 0.5
            localplayer.duck_amount = duck_amount
        end

        localplayer.velocity = velocity
        localplayer.velocity2d_sqr = velocity2d_sqr

        localplayer.move_dir = vector(
            cmd.forwardmove, cmd.sidemove, 0
        )
    end

    client.set_event_callback('pre_predict_command', on_pre_predict_command)
    client.set_event_callback('predict_command', on_predict_command)
    client.set_event_callback('setup_command', on_setup_command)
end

local exploit = { } do
    local BREAK_LAG_COMPENSATION_DISTANCE_SQR = 64 * 64

    local max_tickbase = 0
    local run_command_number = 0

    local data = {
        old_origin = vector(),
        old_simtime = 0.0,

        shift = false,
        breaking_lc = false,

        active = false,
        charged = false,

        defensive = {
            force = false,
            left = 0,
            max = 0,
            active = false,
        },

        lagcompensation = {
            distance = 0.0,
            teleport = false
        }
    }

    local function update_tickbase(me)
        data.shift = globals.tickcount() > entity.get_prop(me, 'm_nTickBase')
    end

    local function update_teleport(old_origin, new_origin)
        local delta = new_origin - old_origin
        local distance = delta:lengthsqr()

        local is_teleport = distance > BREAK_LAG_COMPENSATION_DISTANCE_SQR

        data.breaking_lc = is_teleport

        data.lagcompensation.distance = distance
        data.lagcompensation.teleport = is_teleport
    end

    local function update_lagcompensation(me)
        local old_origin = data.old_origin
        local old_simtime = data.old_simtime

        local origin = vector(entity.get_origin(me))
        local simtime = toticks(entity.get_prop(me, 'm_flSimulationTime'))

        if old_simtime ~= nil then
            local delta = simtime - old_simtime

            if delta < 0 or delta > 0 and delta <= 64 then
                update_teleport(old_origin, origin)
            end
        end

        data.old_origin = origin
        data.old_simtime = simtime
    end

    local function update_defensive_tick(me)
        local tickbase = entity.get_prop(me, 'm_nTickBase')

        if math.abs(tickbase - max_tickbase) > 64 then
            -- nullify highest tickbase if the difference is too big
            max_tickbase = 0
        end

        local defensive_ticks_left = 0

        -- defensive effect can be achieved because the lag compensation is made so that
        -- it doesn't write records if the current simulation time is less than/equals highest acknowledged simulation time
        -- https://gitlab.com/KittenPopo/csgo-2018-source/-/blame/main/game/server/player_lagcompensation.cpp#L723

        if tickbase > max_tickbase then
            max_tickbase = tickbase
        elseif max_tickbase > tickbase then
            defensive_ticks_left = math.min(14, math.max(0, max_tickbase - tickbase - 1))
        end

        if defensive_ticks_left > 0 then
            data.breaking_lc = true
            data.defensive.left = defensive_ticks_left
            data.defensive.active = true

            if data.defensive.max == 0 then
                data.defensive.max = defensive_ticks_left
            end
        else
            data.defensive.left = 0
            data.defensive.max = 0
            data.defensive.active = false
        end
    end

    local function update_charged(me)
        local m_nTickBase = entity.get_prop(me, 'm_nTickBase')
        local shift = math.floor(m_nTickBase - globals.tickcount() - 3 - toticks(client.latency()) * 0.4)

        local fakelag_limit = ui.get(reference.antiaim.fake_lag.limit)
        local wanted = -15 + (fakelag_limit - 1) + 5 -- error margin

        data.charged = shift <= wanted
    end

    local function update_active()
        local doubletap_active = reference.is_double_tap_active()
        local hideshots_active = reference.is_on_shot_antiaim_active()

        data.active = doubletap_active or hideshots_active
    end

    function exploit.get()
        return data
    end

    local function on_predict_command(cmd)
        local me = entity.get_local_player()

        if me == nil then
            return
        end

        if cmd.command_number == run_command_number then
            update_defensive_tick(me)
            run_command_number = nil
        end
    end

    local function on_setup_command(cmd)
        local me = entity.get_local_player()

        if me == nil then
            return
        end

        update_charged(me)
        update_active()
    end

    local function on_run_command(e)
        local me = entity.get_local_player()

        if me == nil then
            return
        end

        update_tickbase(me)

        run_command_number = e.command_number
    end

    local function on_net_update_start()
        local me = entity.get_local_player()

        if me == nil then
            return
        end

        update_lagcompensation(me)
    end

    client.set_event_callback('predict_command', on_predict_command)
    client.set_event_callback('setup_command', on_setup_command)
    client.set_event_callback('run_command', on_run_command)

    client.set_event_callback('net_update_start', on_net_update_start)
end

local conditions = { } do
    local list = { }
    local count = 0

    local function add(state)
        count = count + 1
        list[count] = state
    end

    local function clear_list()
        for i = 1, count do
            list[i] = nil
        end

        count = 0
    end

    local function update_onground()
        if not localplayer.is_onground then
            return
        end

        if localplayer.is_moving then
            add 'Moving'

            if localplayer.is_crouched then
                return
            end

            if reference.is_slow_motion() then
                add 'Slow Walk'
            end

            return
        end

        add 'Standing'
    end

    local function update_crouched()
        if not localplayer.is_crouched then
            return
        end

        add 'Crouching'

        if localplayer.is_moving then
            add 'Crouching & Move'
        end
    end

    local function update_in_air()
        if localplayer.is_onground then
            return
        end

        add 'Air'

        if localplayer.is_crouched then
            add 'Air & Crouched'
        end
    end

    function conditions.get()
        return list
    end

    local function on_setup_command()
        clear_list()

        update_onground()
        update_crouched()
        update_in_air()
    end

    client.set_event_callback(
        'setup_command',
        on_setup_command
    )
end

local phase_manager = {}
local menu_elements = { } do
    local conditions = {
        'Shared',
        'Standing',
        'Moving',
        'Slow Walk',
        'Crouching',
        'Crouching & Move',
        'Air',
        'Air & Crouched',
        'Freestanding',
        'Manual AA',
        'Legit AA',
    }

    local function new_key(str, key)
        if str:find '\n' == nil then
            str = str .. '\n'
        end

        return str .. key
    end

    local function lock_unselection(item, default_value)
        local old_value = item:get()

        if #old_value == 0 then
            if default_value == nil then
                if item.type == 'multiselect' then
                    default_value = item.list
                elseif item.type == 'list' then
                    default_value = { }

                    for i = 1, #item.list do
                        default_value[i] = i
                    end
                end
            end

            old_value = default_value
            item:set(default_value)
        end

        item:set_callback(function()
            local value = item:get()

            if #value > 0 then
                old_value = value
            else
                item:set(old_value)
            end
        end)
    end

    local function lock_clr()
        return utils.to_hex(75, 75, 75, 255)
    end

    local function def_clr()
        return utils.to_hex(200, 200, 200, 255)
    end

    local category_selector = { } do
        menu_elements.category_selector = category_selector

        category_selector.categories_label = menu.new(
            ui.new_label, 'AA', 'Fake lag', new_key('\n Categories Label', 'category_selector')
        )

        category_selector.categories = menu.new(
            ui.new_combobox, 'AA', 'Fake lag', new_key('\n Categories', 'category_selector'), {'Home', 'Other', 'Anti-Aim'}
        )

        local callbacks do
            local ref_menu_color = ui.reference(
                'Misc', 'Settings', 'Menu color'
            )

            local function get_label_categories()
                local name

                local color_a = color(reference.get_color())

                if category_selector.categories:get() == 'Home' then
                    name = string.format(
                        '\a%s%s\a%s • \a%s%s\a%s • \a%s%s \a%s| %s',
                        reference.get_color(true),
                        '',
                        lock_clr(),
                        def_clr(),
                        '',
                        lock_clr(),
                        def_clr(),
                        '',
                        lock_clr(),
                        text_anims.gradient('Kamibebra', 0.15, 75, 75, 75, 255, color_a.r, color_a.g, color_a.b, color_a.a)
                    )
                end

                if category_selector.categories:get() == 'Other' then
                    name = string.format(
                        '\a%s%s\a%s • \a%s%s\a%s • \a%s%s \a%s| %s',
                        def_clr(),
                        '',
                        lock_clr(),
                        reference.get_color(true),
                        '',
                        lock_clr(),
                        def_clr(),
                        '',
                        lock_clr(),
                        text_anims.gradient('Kamibebra', 0.15, 75, 75, 75, 255, color_a.r, color_a.g, color_a.b, color_a.a)
                    )
                end

                if category_selector.categories:get() == 'Anti-Aim' then
                    name = string.format(
                        '\a%s%s\a%s • \a%s%s\a%s • \a%s%s \a%s| %s',
                        def_clr(),
                        '',
                        lock_clr(),
                        def_clr(),
                        '',
                        lock_clr(),
                        reference.get_color(true),
                        '',
                        lock_clr(),
                        text_anims.gradient('Kamibebra', 0.15, 75, 75, 75, 255, color_a.r, color_a.g, color_a.b, color_a.a)
                    )
                end

                category_selector.categories_label:set(name)
            end

            local function on_menu_color(item)
                get_label_categories()
            end

            category_selector.categories:set_callback(
                get_label_categories
            )

            ui_callback.set(
                ref_menu_color,
                on_menu_color
            )

            get_label_categories()
        end
    end

    local home = { } do
        menu_elements.home = home

        local selector = { } do
            home.selector = selector

            selector.separator = menu.new(
                ui.new_label, 'AA', 'Fake lag', new_key('\n Separator', 'home selector')
            )

            selector.tab_label = menu.new(
                ui.new_label, 'AA', 'Fake lag', new_key('\n Tab Label', 'home selector')
            )

            selector.tab = menu.new(
                ui.new_combobox, 'AA', 'Fake lag', new_key('\n Tab', 'home selector'), {'Local', 'Cloud'}
            )

            selector.separator2 = menu.new(
                ui.new_label, 'AA', 'Fake lag', new_key('\n Separator2', 'home selector')
            )

            local callbacks do
                local ref_menu_color = ui.reference(
                    'Misc', 'Settings', 'Menu color'
                )

                local function get_label_tab()
                    local name

                    if selector.tab:get() == 'Local' then
                        name = string.format(
                            'Type \a%s ~  \a%s%s',
                            lock_clr(),
                            reference.get_color(true),
                            ''
                        )
                    end

                    if selector.tab:get() == 'Cloud' then
                        name = string.format(
                            'Type \a%s ~  \a%s%s',
                            lock_clr(),
                            reference.get_color(true),
                            ''
                        )
                    end

                    selector.tab_label:set(name)
                end

                local function on_menu_color(item)
                    get_label_tab()
                end

                selector.tab:set_callback(
                    get_label_tab
                )


                ui_callback.set(
                    ref_menu_color,
                    on_menu_color
                )

                get_label_tab()
            end
        end

        local bred_ebaniy = { } do
            home.bred_ebaniy = bred_ebaniy

            local function discord_server_link()
                local link = 'https://discord.gg/sosal'
                panorama.open().SteamOverlayAPI.OpenExternalBrowserURL(link)
            end

            local function youtube1_link()
                local link = 'https://youtube.com/u/sosal'
                panorama.open().SteamOverlayAPI.OpenExternalBrowserURL(link)
            end

            local function youtube2_link()
                local link = 'https://youtube.com/u/sosal2'
                panorama.open().SteamOverlayAPI.OpenExternalBrowserURL(link)
            end

            local wrapper_slider_label = theme_controller.wrap(new_key(string.format('Socials  \a%s~  ${%s}', lock_clr(), ''), 'config_local'))

            bred_ebaniy.slider_label = menu.new(
                    ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_slider_label()
            )

            theme_controller.push(bred_ebaniy.slider_label, wrapper_slider_label)

            bred_ebaniy.slider = menu.new(
                ui.new_slider, 'AA', 'Anti-aimbot angles', '\n Slider ebat', 0, 2, 1, true, '', 0, {
                    [0] = string.format('\a%s \a%sDiscord', lock_clr(), def_clr()),
                    [1] = string.format('\a%s \a%sMephissa', lock_clr(), def_clr()),
                    [2] = string.format('\a%s \a%sMeow', lock_clr(), def_clr())
                }
            )

            bred_ebaniy.discord_server = menu.new(
                ui.new_button, 'AA', 'Anti-aimbot angles', string.format('Our discord server  \a%s~  \a%s%s', lock_clr(), def_clr(), ''), discord_server_link
            )

            bred_ebaniy.youtube_1 = menu.new(
                ui.new_button, 'AA', 'Anti-aimbot angles', string.format('Youtube  \a%s~  \a%s%s', lock_clr(), def_clr(), ''), youtube1_link
            )

            bred_ebaniy.youtube_2 = menu.new(
                ui.new_button, 'AA', 'Anti-aimbot angles', string.format('Youtube  \a%s~  \a%s%s', lock_clr(), def_clr(), ''), youtube2_link
            )

            bred_ebaniy.separator = menu.new(
                ui.new_label, 'AA', 'Anti-aimbot angles', new_key('\n Separator bred_ebaniy', 'config_local')
            )
        end

        local config_local = { } do
            home.config_local = config_local

            local function name_author_label()
                return string.format(
                        '\a%s%s \a%s~  \a%sAuthor \a%s| \a%s%s',
                        reference.get_color(true),
                        '',
                        lock_clr(),
                        def_clr(),
                        lock_clr(),
                        reference.get_color(true),
                        '1'
                    )
            end

            local function name_data_label()
                return string.format(
                        '\a%s%s \a%s~  \a%sCreated at \a%s| \a%s%s',
                        reference.get_color(true),
                        '',
                        lock_clr(),
                        def_clr(),
                        lock_clr(),
                        reference.get_color(true),
                        '09.07.2025'
                    )
            end

            local welcome = { } do
                config_local.welcome = welcome

                local wrapper_user_label = theme_controller.wrap(new_key(string.format(
                        '\a%s%s \a%s~  \a%sWelcome to our club \a%s| \a%s%s',
                        reference.get_color(true),
                        '',
                        lock_clr(),
                        def_clr(),
                        lock_clr(),
                        reference.get_color(true),
                        script.user
                ), 'config_local'))

                welcome.user = menu.new(
                        ui.new_label, 'AA', 'Fake lag', wrapper_user_label()
                )

                theme_controller.push(welcome.user, wrapper_user_label)

                local wrapper_build_label = theme_controller.wrap(new_key(string.format(
                        '\a%s%s \a%s~  \a%sYour build \a%s| \a%s%s',
                        reference.get_color(true),
                        '',
                        lock_clr(),
                        def_clr(),
                        lock_clr(),
                        reference.get_color(true),
                        script.build
                ), 'config_local'))

                welcome.build = menu.new(
                        ui.new_label, 'AA', 'Fake lag', wrapper_build_label()
                )

                theme_controller.push(welcome.build, wrapper_build_label)

                end


            config_local.list = menu.new(
                ui.new_listbox, 'AA', 'Anti-aimbot angles', new_key('\n List', 'config_local'), {'', ''}
            )

            config_local.separator = menu.new(
                ui.new_label, 'AA', 'Anti-aimbot angles', new_key('\n Separator', 'config_local')
            )

            config_local.author = menu.new(
                ui.new_label, 'AA', 'Anti-aimbot angles', name_author_label()
            )

            config_local.data = menu.new(
                ui.new_label, 'AA', 'Anti-aimbot angles', name_data_label()
            )

            config_local.input = menu.new(
                ui.new_textbox, 'AA', 'Other', new_key('\n Input', 'config_local')
            )

            config_local.load = menu.new(
                ui.new_button, 'AA', 'Other', string.format('Load  \a%s~  \a%s%s', lock_clr(), def_clr(), ''), DUMMY
            )

            config_local.save = menu.new(
                ui.new_button, 'AA', 'Other', string.format('Save  \a%s~  \a%s%s', lock_clr(), def_clr(), ''), DUMMY
            )

            config_local.save_selected = menu.new(
                ui.new_button, 'AA', 'Other', 'Save selected config', DUMMY
            )

            config_local.import = menu.new(
                ui.new_button, 'AA', 'Other', string.format('Import  \a%s~  \a%s%s', lock_clr(), def_clr(), ''), DUMMY
            )

            config_local.export = menu.new(
                ui.new_button, 'AA', 'Other', string.format('Export  \a%s~  \a%s%s', lock_clr(), def_clr(), ''), DUMMY
            )

            config_local.delete = menu.new(
                ui.new_button, 'AA', 'Other', string.format('Delete  \a%s~  \a%s%s', lock_clr(), 'FF173CFF', ''), DUMMY
            )

            local callbacks do
                local ref_menu_color = ui.reference(
                    'Misc', 'Settings', 'Menu color'
                )

                local function on_menu_color(item)
                    config_local.author:set(name_author_label())
                    config_local.data:set(name_data_label())
                end

                ui_callback.set(
                    ref_menu_color,
                    on_menu_color
                )
            end
        end

        local configs_cloud = { } do
            home.configs_cloud = configs_cloud

            --ты думал тут что-то будет ? ??????
        end
    end

    local other = { } do
        menu_elements.other = other

        local selector = { } do
            other.selector = selector

            selector.separator = menu.new(
                ui.new_label, 'AA', 'Fake lag', new_key('\n Separator', 'other selector')
            )

            selector.tab_label = menu.new(
                ui.new_label, 'AA', 'Fake lag', new_key('\n Tab Label', 'other selector')
            )

            selector.tab = menu.new(
                ui.new_combobox, 'AA', 'Fake lag', new_key('\n Tab', 'other selector'), {'Ragebot', 'Visuals', 'Miscellaneous'}
            )

            selector.separator2 = menu.new(
                ui.new_label, 'AA', 'Fake lag', new_key('\n Separator2', 'other selector')
            )

            local callbacks do
                local ref_menu_color = ui.reference(
                    'Misc', 'Settings', 'Menu color'
                )

                local function get_label_tab()
                    local name

                    if selector.tab:get() == 'Ragebot' then
                        name = string.format(
                            'Type \a%s ~  \a%s%s',
                            lock_clr(),
                            reference.get_color(true),
                            ''
                        )
                    end

                    if selector.tab:get() == 'Visuals' then
                        name = string.format(
                            'Type \a%s ~  \a%s%s',
                            lock_clr(),
                            reference.get_color(true),
                            ''
                        )
                    end

                    if selector.tab:get() == 'Miscellaneous' then
                        name = string.format(
                            'Type \a%s ~  \a%s%s',
                            lock_clr(),
                            reference.get_color(true),
                            ''
                        )
                    end

                    selector.tab_label:set(name)
                end

                local function on_menu_color(item)
                    get_label_tab()
                end

                selector.tab:set_callback(
                    get_label_tab
                )

                ui_callback.set(
                    ref_menu_color,
                    on_menu_color
                )

                get_label_tab()
            end
        end

        local rage = { } do
            other.rage = rage

            rage.pitch_correction = config_system.push(
                'Rage', 'pitch_correction.checkbox', menu.new(
                    ui.new_checkbox, 'AA', 'Fake Lag', new_key('Pitch Correction', 'pitch_correction')
                )
            )

            local automatic_peek = { } do
                rage.automatic_peek = automatic_peek

                automatic_peek.checkbox = config_system.push(
                    'Rage', 'automatic_peek.checkbox', menu.new(
                        ui.new_checkbox, 'AA', 'Fake Lag', new_key('Automatic peek', 'automatic_peek')
                    )
                )

                automatic_peek.hotkey = config_system.push(
                    'Rage', 'automatic_peek.hotkey', menu.new(
                        ui.new_hotkey, 'AA', 'Fake Lag', new_key('Hotkey', 'automatic_peek'), true
                    )
                )

                automatic_peek.type = config_system.push(
                    'Rage', 'automatic_peek.range', menu.new(
                        ui.new_combobox, 'AA', 'Fake Lag', new_key('\n Type', 'automatic_peek'), {'Offensive', 'Defensive'}
                    )
                )

                local wrapper_options_label = theme_controller.wrap(new_key(string.format('Options  ${~}'), 'automatic_peek'))

                automatic_peek.options_label = menu.new(
                    ui.new_label, 'AA', 'Fake Lag', wrapper_options_label()
                )

                theme_controller.push(automatic_peek.options_label, wrapper_options_label)

                automatic_peek.options = config_system.push(
                    'Rage', 'automatic_peek.options', menu.new(
                        ui.new_multiselect, 'AA', 'Fake Lag', new_key('\n Options', 'automatic_peek'),  {'Visualize'}
                    )
                )

                automatic_peek.color = config_system.push(
                    'Rage', 'automatic_peek.color', menu.new(
                        ui.new_color_picker, 'AA', 'Fake Lag', new_key('\n Color', 'automatic_peek')
                    )
                )
            end

            local air_auto_stop = { } do
                rage.air_auto_stop = air_auto_stop

                air_auto_stop.checkbox = config_system.push(
                    'Rage', 'air_auto_stop.checkbox', menu.new(
                        ui.new_checkbox, 'AA', 'Anti-aimbot angles', new_key('Air auto stop', 'air_auto_stop')
                    )
                )

                air_auto_stop.addons = config_system.push(
                    'Rage', 'air_auto_stop.addons', menu.new(
                        ui.new_multiselect, 'AA', 'Anti-aimbot angles', new_key('\n Addons', 'air_auto_stop'), {'Only if quick peek assist', 'Work if speed lower than X'}
                    )
                )

                local wrapper_hitchance_label = theme_controller.wrap(new_key('Hitchance ${•}', 'air_auto_stop'))

                air_auto_stop.hitchance_label = menu.new(
                   ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_hitchance_label()
                )

                theme_controller.push(air_auto_stop.hitchance_label, wrapper_hitchance_label)

                air_auto_stop.hitchance = config_system.push(
                    'Rage', 'air_auto_stop.hitchance', menu.new(
                        ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Hitchance', 'air_auto_stop'), 0, 100, 50, true, '%', 1
                    )
                )
                local wrapper_distance_label = theme_controller.wrap(new_key('Distance ${•}', 'air_auto_stop'))

                air_auto_stop.distance_label = menu.new(
                   ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_distance_label()
                )

                theme_controller.push(air_auto_stop.distance_label, wrapper_distance_label)

                air_auto_stop.distance = config_system.push(
                    'Rage', 'air_auto_stop.distance', menu.new(
                        ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Distance', 'air_auto_stop'), 50, 400, 200, true, 'u', 1
                    )
                )

                local wrapper_speed_label = theme_controller.wrap(new_key('Speed ${•}', 'air_auto_stop'))

                air_auto_stop.speed_label = menu.new(
                   ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_speed_label()
                )

                theme_controller.push(air_auto_stop.speed_label, wrapper_speed_label)

                air_auto_stop.speed = config_system.push(
                    'Rage', 'air_auto_stop.speed', menu.new(
                        ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Speed', 'air_auto_stop'), 10, 450, 270, true, 'u'
                    )
                )

                air_auto_stop.separator = menu.new(
                    ui.new_label, 'AA', 'Anti-aimbot angles', new_key('\n Separator', 'air_auto_stop')
                )
            end

            local auto_osaa = { } do
                rage.auto_osaa = auto_osaa

                local weapon_list = {
                    'Auto Snipers',
                    'Desert Eagle',
                    'Revolver R8',
                    'Pistols',
                    'Scout',
                    'AWP'
                }

                local state_list = {
                    [1] = 'Standing',
                    [2] = 'Moving',
                    [3] = 'Slow Walk',
                    [4] = 'Crouching',
                    [5] = 'Crouching & Move',
                    [6] = 'Air',
                    [7] = 'Air & Crouched'
                }

                auto_osaa.checkbox = config_system.push(
                    'Rage', 'auto_osaa.checkbox', menu.new(
                        ui.new_checkbox, 'AA', 'Anti-aimbot angles', new_key('\aB6B665FFAuto On shot anti-aim', 'auto_osaa')
                    )
                )

                auto_osaa.weapon = config_system.push(
                    'Rage', 'auto_osaa.weapon', menu.new(
                        ui.new_multiselect, 'AA', 'Anti-aimbot angles', new_key('\n Weapon', 'auto_osaa'), weapon_list
                    )
                )

                lock_unselection(auto_osaa.weapon)

                local wrapper_state_label = theme_controller.wrap(new_key(string.format('State  ${~}'),'auto_osaa'))

                auto_osaa.state_label = menu.new(
                    ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_state_label()
                )

                theme_controller.push(auto_osaa.state_label, wrapper_state_label)

                auto_osaa.state = config_system.push(
                    'Rage', 'auto_osaa.state', menu.new(
                        ui.new_multiselect, 'AA', 'Anti-aimbot angles', new_key('\n State', 'auto_osaa'), state_list
                    )
                )

                lock_unselection(auto_osaa.state, {
                    'Slow Walk',
                    'Crouching',
                    'Crouching & Move'
                })

                auto_osaa.separator = menu.new(
                    ui.new_label, 'AA', 'Anti-aimbot angles', new_key('\n Separator', 'auto_osaa')
                )
            end

            local auto_discharge = { } do
                rage.auto_discharge = auto_discharge

                auto_discharge.checkbox = config_system.push(
                    'Rage', 'auto_discharge.checkbox', menu.new(
                        ui.new_checkbox, 'AA', 'Anti-aimbot angles', new_key('\aB6B665FFAuto exploit discharge', 'auto_discharge')
                    )
                )

                auto_discharge.hotkey = config_system.push(
                    'Rage', 'auto_discharge.hotkey', menu.new(
                        ui.new_hotkey, 'AA', 'Anti-aimbot angles', new_key('Hotkey', 'auto_discharge'), true
                    )
                )

                auto_discharge.mode = config_system.push(
                    'Rage', 'auto_discharge.mode', menu.new(
                        ui.new_combobox, 'AA', 'Anti-aimbot angles', new_key('\n Mode', 'auto_discharge'), {'Default', 'Air lag'}
                    )
                )

                local wrapper_tick_label = theme_controller.wrap(new_key('Delay ${•}', 'auto_discharge'))

                auto_discharge.tick_label = menu.new(
                   ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_tick_label()
                )

                theme_controller.push(auto_discharge.tick_label, wrapper_tick_label)

                auto_discharge.tick = config_system.push(
                    'Rage', 'auto_discharge.tick', menu.new(
                    ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Tick', 'auto_discharge'), 0, 16, 1, true, 't', 1
                    )
                )

                auto_discharge.separator = menu.new(
                    ui.new_label, 'AA', 'Anti-aimbot angles', new_key('\n Separator', 'auto_discharge')
                )
            end

            rage.unsafe_exploit = config_system.push(
                'Rage', 'unsafe_exploit.checkbox', menu.new(
                    ui.new_checkbox, 'AA', 'Anti-aimbot angles', new_key('\aFF0000FFUnsafe Charge', 'unsafe_exploit')
                )
            )

            rage.disable_hold_tick = config_system.push(
                'Rage', 'disable_hold_tick.checkbox', menu.new(
                    ui.new_checkbox, 'AA', 'Anti-aimbot angles', new_key('Disable Hold Ticks', 'disable_hold_tick')
                )
            )

            local predict_enemies = { } do
                rage.predict_enemies = predict_enemies

                predict_enemies.checkbox = config_system.push(
                    'Rage', 'predict_enemies.checkbox', menu.new(
                        ui.new_checkbox, 'AA', 'Other', new_key('Predict enemies', 'predict_enemies')
                    )
                )

                predict_enemies.hotkey = config_system.push(
                    'Rage', 'predict_enemies.hotkey', menu.new(
                        ui.new_hotkey, 'AA', 'Other', new_key('Hotkey', 'predict_enemies'), true
                    )
                )
            end

            local hitchance = { } do
                rage.hitchance = hitchance


                local option_list = {
                    'In Air',
                    'No Scope',
                    'Hotkey'
                }

                local weapon_list = {
                    'Auto Snipers',
                    'Desert Eagle',
                    'R8 Revolver',
                    'Pistols',
                    'Scout',
                    'AWP'
                }

                hitchance.checkbox = config_system.push(
                    'Rage', 'hitchance.checkbox', menu.new(
                        ui.new_checkbox, 'AA', 'Other', new_key('Hitchance override', 'hitchance')
                    )
                )

                hitchance.weapon = menu.new(
                    ui.new_combobox, 'AA', 'Other', new_key('\n Weapon', 'hitchance'), weapon_list
                )

                for i = 1, #weapon_list do
                    local weapon = weapon_list[i]

                    local should_has_scope = (
                        weapon == 'Auto Snipers' or
                        weapon == 'Scout' or
                        weapon == 'AWP'
                    )

                    local new_option_list = {
                        unpack(option_list)
                    }

                    if not should_has_scope then
                        local index = contains(
                            new_option_list, 'No Scope'
                        )

                        if index ~= nil then
                            table.remove(new_option_list, index)
                        end
                    end

                    local function hash(name)
                        return string.format(
                            'hitchance.%s[%s]',
                            name, weapon
                        )
                    end

                    local items = { }

                    local wrapper_options_label = theme_controller.wrap(new_key(string.format('Options  ${~}'), hash 'options'))

                    items.options_label = menu.new(
                            ui.new_label, 'AA', 'Other', wrapper_options_label()
                    )

                    theme_controller.push(items.options_label, wrapper_options_label)

                    items.options = config_system.push(
                        'Rage', hash 'options', menu.new(
                            ui.new_multiselect, 'AA', 'Other', new_key('\n Options', hash 'options'), new_option_list
                        )
                    )

                    for j = 1, #new_option_list do
                        local option = new_option_list[j]

                        local function hash_option(name)
                            return hash(string.format(
                                '%s[%s]', option, name
                            ))
                        end

                        local option_items = { }

                        local wrapper_value_label = theme_controller.wrap(new_key(string.format('%s ${•}', option), hash_option 'value'))

                        option_items.value_label = menu.new(
                                ui.new_label, 'AA', 'Other', wrapper_value_label()
                        )

                        theme_controller.push(option_items.value_label, wrapper_value_label)


                        option_items.value = config_system.push(
                            'Rage', hash_option 'value', menu.new(
                                ui.new_slider, 'AA', 'Other', new_key(string.format('\n %s', option), hash_option 'value'), 0, 100, 0, true, '%'
                            )
                        )

                        if option == 'No Scope' then
                            local wrapper_distance_label = theme_controller.wrap(new_key('Distance ${•}', hash_option 'distance'))

                            option_items.distance_label = menu.new(
                                ui.new_label, 'AA', 'Other', wrapper_distance_label()
                            )

                            theme_controller.push(option_items.distance_label, wrapper_distance_label)

                            option_items.distance = config_system.push(
                                'Rage', hash_option 'distance', menu.new(
                                    ui.new_slider, 'AA', 'Other', new_key('\n Distance', hash_option 'distance'), 5, 101, 35, true, 'u', 1, {
                                        [101] = 'Inf'
                                    }
                                )
                            )
                        end

                        items[option] = option_items
                    end

                    hitchance[weapon] = items
                end

                hitchance.hotkey = config_system.push(
                    'Rage', 'hitchance.hotkey', menu.new(
                        ui.new_hotkey, 'AA', 'Other', 'Override hitchance', true
                    )
                )

                hitchance.option_list = option_list
            end

            local aimbot_helper = { } do
                rage.aimbot_helper = aimbot_helper

                local weapon_list = {
                    'Auto Snipers',
                    'Scout',
                    'AWP',
                    'R8 Revolver',
                    'Desert Eagle',
                    'Pistols',
                    'Rifle',
                    'Shotgun',
                    'SMG',
                    'Machine gun'
                }

                local trigger_list = {
                    'Enemy HP < X',
                    'X missed shots',
                    'Lethal',
                    'Height advantage',
                    'Enemy higher than you'
                }

                aimbot_helper.checkbox = config_system.push(
                    'Rage', 'aimbot_helper.checkbox', menu.new(
                        ui.new_checkbox, 'AA', 'Anti-aimbot angles', new_key('Aimbot helper', 'aimbot_helper')
                    )
                )

                aimbot_helper.weapons = menu.new(
                    ui.new_combobox, 'AA', 'Anti-aimbot angles', new_key('\n weapon', 'aimbot_helper'), weapon_list
                )

                for i = 1, #weapon_list do
                    local weapon = weapon_list[i]

                    local function hash_weapon(name)
                        return string.format(
                            'aimbot_helper.%s[%s]',
                            name, weapon
                        )
                    end

                    local items = { }

                    local wrapper_options_label = theme_controller.wrap(new_key(string.format('Options  ${~}'), hash_weapon 'options'))

                    items.options_label = menu.new(
                            ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_options_label()
                    )

                    theme_controller.push(items.options_label, wrapper_options_label)

                    items.options = config_system.push(
                        'Rage', hash_weapon 'options', menu.new(
                            ui.new_multiselect, 'AA', 'Anti-aimbot angles', new_key('\n Options', hash_weapon 'options'), {
                                'Force safe point',
                                'Prefer body aim',
                                'Force body aim',
                                'Ping spike'
                            }
                        )
                    )

                    local force_safe_point = { } do
                        local wrapper_triggers_label = theme_controller.wrap(new_key(string.format('Force safe point  ${~}'), hash_weapon 'force_safe_point'))

                        force_safe_point.triggers_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_triggers_label()
                        )

                        theme_controller.push(force_safe_point.triggers_label, wrapper_triggers_label)

                        force_safe_point.triggers = config_system.push(
                            'Rage', hash_weapon 'force_safe_point', menu.new(
                                ui.new_multiselect, 'AA', 'Anti-aimbot angles', new_key('\n Force safe point', hash_weapon 'force_safe_point'), trigger_list
                            )
                        )

                        local wrapper_hp_label = theme_controller.wrap(new_key('Hp ${•}', hash_weapon 'force_safe_point.hp'))

                        force_safe_point.hp_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_hp_label()
                        )

                        theme_controller.push(force_safe_point.hp_label, wrapper_hp_label)

                        force_safe_point.hp = config_system.push(
                            'Rage', hash_weapon 'force_safe_point.hp', menu.new(
                                ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n HP', hash_weapon 'force_safe_point.hp'), 1, 100, 0, true
                            )
                        )

                        local wrapper_missed_shots_label = theme_controller.wrap(new_key('Missed shots ${•}', hash_weapon 'force_safe_point.missed_shots'))

                        force_safe_point.missed_shots_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_missed_shots_label()
                        )

                        theme_controller.push(force_safe_point.missed_shots_label, wrapper_missed_shots_label)

                        force_safe_point.missed_shots = config_system.push(
                            'Rage', hash_weapon 'force_safe_point.missed_shots', menu.new(
                                ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Missed shots', hash_weapon 'force_safe_point.missed_shots'), 1, 10, 0, true
                            )
                        )

                        items.force_safe_point = force_safe_point
                    end

                    local prefer_body_aim = { } do
                        local wrapper_triggers_label = theme_controller.wrap(new_key(string.format('Prefer body aim  ${~}'), hash_weapon 'prefer_body_aim'))

                        prefer_body_aim.triggers_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_triggers_label()
                        )

                        theme_controller.push(prefer_body_aim.triggers_label, wrapper_triggers_label)

                        prefer_body_aim.triggers = config_system.push(
                            'Rage', hash_weapon 'prefer_body_aim', menu.new(
                                ui.new_multiselect, 'AA', 'Anti-aimbot angles', new_key('\n Prefer body aim', hash_weapon 'prefer_body_aim'), trigger_list
                            )
                        )

                        local wrapper_hp_label = theme_controller.wrap(new_key('Hp ${•}', hash_weapon 'prefer_body_aim.hp'))

                        prefer_body_aim.hp_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_hp_label()
                        )

                        theme_controller.push(prefer_body_aim.hp_label, wrapper_hp_label)

                        prefer_body_aim.hp = config_system.push(
                            'Rage', hash_weapon 'prefer_body_aim.hp', menu.new(
                                ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n HP', hash_weapon 'prefer_body_aim.hp'), 1, 100, 0, true
                            )
                        )

                        local wrapper_missed_shots_label = theme_controller.wrap(new_key('Missed shots ${•}', hash_weapon 'prefer_body_aim.missed_shots'))

                        prefer_body_aim.missed_shots_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_missed_shots_label()
                        )

                        theme_controller.push(prefer_body_aim.missed_shots_label, wrapper_missed_shots_label)

                        prefer_body_aim.missed_shots = config_system.push(
                            'Rage', hash_weapon 'prefer_body_aim.missed_shots', menu.new(
                                ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Missed shots', hash_weapon 'prefer_body_aim.missed_shots'), 1, 10, 0, true
                            )
                        )

                        items.prefer_body_aim = prefer_body_aim
                    end

                    local force_body_aim = { } do
                        local wrapper_triggers_label = theme_controller.wrap(new_key(string.format('Force body aim  ${~}'), hash_weapon 'force_body_aim'))

                        force_body_aim.triggers_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_triggers_label()
                        )

                        theme_controller.push(force_body_aim.triggers_label, wrapper_triggers_label)

                        force_body_aim.triggers = config_system.push(
                            'Rage', hash_weapon 'force_body_aim', menu.new(
                                ui.new_multiselect, 'AA', 'Anti-aimbot angles', new_key('\n Force body aim', hash_weapon 'force_body_aim'), trigger_list
                            )
                        )

                        local wrapper_hp_label = theme_controller.wrap(new_key('Hp ${•}', hash_weapon 'force_body_aim.hp'))

                        force_body_aim.hp_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_hp_label()
                        )

                        theme_controller.push(force_body_aim.hp_label, wrapper_hp_label)

                        force_body_aim.hp = config_system.push(
                            'Rage', hash_weapon 'force_body_aim.hp', menu.new(
                                ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n HP', hash_weapon 'force_body_aim.hp'), 1, 100, 0, true
                            )
                        )

                        local wrapper_missed_shots_label = theme_controller.wrap(new_key('Missed shots ${•}', hash_weapon 'force_body_aim.missed_shots'))

                        force_body_aim.missed_shots_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_missed_shots_label()
                        )

                        theme_controller.push(force_body_aim.missed_shots_label, wrapper_missed_shots_label)

                        force_body_aim.missed_shots = config_system.push(
                            'Rage', hash_weapon 'force_body_aim.missed_shots', menu.new(
                                ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Missed shots', hash_weapon 'force_body_aim.missed_shots'), 1, 10, 0, true
                            )
                        )

                        items.force_body_aim = force_body_aim
                    end

                    local ping_spike = { } do
                        local wrapper_value_label = theme_controller.wrap(new_key('Ping spike ${•}', hash_weapon 'ping_spike'))

                        ping_spike.value_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_value_label()
                        )

                        theme_controller.push(ping_spike.value_label, wrapper_value_label)

                        ping_spike.value = config_system.push(
                            'Rage', hash_weapon 'ping_spike', menu.new(
                                ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Ping spike', hash_weapon 'ping_spike'), 1, 200, 0, true, 'ms'
                            )
                        )

                        items.ping_spike = ping_spike
                    end

                    aimbot_helper[weapon] = items
                end
            end

            local callbacks do
                local ref_menu_color = ui.reference(
                    'Misc', 'Settings', 'Menu color'
                )

                local function on_menu_color(item)
                    -- general.script_name:set(get_script_name_label())
                end

                ui_callback.set(
                    ref_menu_color,
                    get_label_tab
                )


                ui_callback.set(
                    ref_menu_color,
                    on_menu_color
                )
            end
        end

        -- Render features from Aesthetic, integrated into Kamidere's own Visuals page.
        -- All visual features are shown on the same Visuals page.
        local visual = { } do
            other.visual = visual
            visual.camera = { }
            visual.world = { }
            visual.hud = { }
            visual.feedback = { }

            local containers = {
                Camera = 'Anti-aimbot angles',
                World = 'Other',
                HUD = 'Fake lag',
                Feedback = 'Other'
            }

            local function item(group, block, field, kind, id, label, ...)
                local fn = ui['new_' .. kind]
                local name = new_key(label, 'kam.visual.' .. id .. '.' .. field)
                local ref = menu.new(fn, 'AA', containers[group], name, ...)
                block[field] = config_system.push('Visuals', id .. '.' .. field, ref)
                return ref
            end

            local function title(group, block, id, text)
                local wrapper = theme_controller.wrap(new_key(text .. '  ${»}', 'kam.visual.' .. id .. '.title'))
                block.title = menu.new(ui.new_label, 'AA', containers[group], wrapper())
                theme_controller.push(block.title, wrapper)
            end

            -- Camera: ratio / third person / the original Kamidere viewmodel,
            -- expanded with Aesthetic's additional options / custom scope / zoom.
            local a = { }; visual.camera.aspect_ratio = a
            title('Camera', a, 'aspect_ratio', 'Aspect ratio')
            item('Camera', a, 'enabled', 'checkbox', 'aspect_ratio', 'Force aspect ratio')
            item('Camera', a, 'value', 'slider', 'aspect_ratio', 'Amount', 60, 250, 178, true, ' ', 0.01,
                {[125] = '5:4', [133] = '4:3', [150] = '3:2', [160] = '16:10', [178] = '16:9', [200] = '2:1'})

            local t = { }; visual.camera.third_person = t
            title('Camera', t, 'third_person', 'Third person')
            item('Camera', t, 'enabled', 'checkbox', 'third_person', 'Third person distance')
            item('Camera', t, 'distance', 'slider', 'third_person', 'Distance', 0, 250, 100)
            item('Camera', t, 'wall_threshold', 'checkbox', 'third_person', 'Disable third person (wall threshold)')

            local v = { }; visual.camera.viewmodel = v
            -- Preserve the six original config keys so previous Kamidere presets still load.
            v.checkbox = config_system.push('Miscellaneous', 'viewmodel.checkbox', menu.new(
                ui.new_checkbox, 'AA', 'Anti-aimbot angles', new_key('Viewmodel', 'viewmodel')))
            v.fov = config_system.push('Miscellaneous', 'viewmodel.fov', menu.new(
                ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('Field of fov', 'viewmodel'), 0, 1000, 680, true, '°', 0.1))
            v.offset_x = config_system.push('Miscellaneous', 'viewmodel.offset_x', menu.new(
                ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('Offset X', 'viewmodel'), -100, 100, 0, true, '', 0.1))
            v.offset_y = config_system.push('Miscellaneous', 'viewmodel.offset_y', menu.new(
                ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('Offset Y', 'viewmodel'), -100, 100, 0, true, '', 0.1))
            v.offset_z = config_system.push('Miscellaneous', 'viewmodel.offset_z', menu.new(
                ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('Offset Z', 'viewmodel'), -100, 100, 0, true, '', 0.1))
            v.options = config_system.push('Miscellaneous', 'viewmodel.options', menu.new(
                ui.new_checkbox, 'AA', 'Anti-aimbot angles', new_key('Opposite knife hand', 'viewmodel')))
            item('Camera', v, 'additional', 'multiselect', 'viewmodel', 'Additional options',
                {'Legacy animation', 'Scope down sight', 'Viewmodel in scope', 'Remove sleeves'})

            local s = { }; visual.camera.custom_scope = s
            title('Camera', s, 'custom_scope', 'Custom scope')
            item('Camera', s, 'enabled', 'checkbox', 'custom_scope', 'Custom scope')
            item('Camera', s, 'color', 'color_picker', 'custom_scope', 'Scope color', 255, 255, 255, 200)
            item('Camera', s, 'style', 'combobox', 'custom_scope', 'Style', {'Default', 'New', 'Rotated', 'V1'})
            item('Camera', s, 'exclude', 'multiselect', 'custom_scope', 'Excluded directions', {'Left', 'Right', 'Top', 'Bottom'})
            item('Camera', s, 'position', 'slider', 'custom_scope', 'Length', 0, 500, 105)
            item('Camera', s, 'offset', 'slider', 'custom_scope', 'Offset', 0, 500, 10)
            item('Camera', s, 'start_fade', 'slider', 'custom_scope', 'Fade start', 5, 50, 50, true, '%')
            item('Camera', s, 'animation_speed', 'slider', 'custom_scope', 'Animation speed', 1, 50, 20)
            item('Camera', s, 'v1_size', 'slider', 'custom_scope', 'Length (V1)', 0, 500, 190)
            item('Camera', s, 'v1_gap', 'slider', 'custom_scope', 'Gap (V1)', 0, 500, 15)
            item('Camera', s, 'v1_thickness', 'slider', 'custom_scope', 'Thickness (V1)', 1, 20, 1, true, ' ', 1, {[1] = 'Default'})
            item('Camera', s, 'v1_position', 'combobox', 'custom_scope', 'Position mode (V1)', {'Default', 'Rotate'})
            item('Camera', s, 'animations', 'multiselect', 'custom_scope', 'Animations', {'Alpha', 'Overlay', 'Zoom'})

            local z = { }; visual.camera.second_zoom = z
            title('Camera', z, 'second_zoom', 'Second zoom')
            item('Camera', z, 'enabled', 'checkbox', 'second_zoom', 'Force second zoom')
            item('Camera', z, 'value', 'slider', 'second_zoom', 'Second zoom FOV', 0, 100, 0, true, '%')

            -- World: lighting/environment, physically in AA/Other.
            local w = { }; visual.world.world_modulation = w
            title('World', w, 'world_modulation', 'World modulation')
            item('World', w, 'enabled', 'checkbox', 'world_modulation', 'World modulation')
            item('World', w, 'wall_color', 'checkbox', 'world_modulation', 'Wall color')
            item('World', w, 'wall_color_picker', 'color_picker', 'world_modulation', 'Wall color picker', 255, 0, 0, 128)
            item('World', w, 'bloom', 'slider', 'world_modulation', 'Bloom scale', -1, 500, -1, true, nil, 0.01, {[-1] = 'Off'})
            item('World', w, 'exposure', 'slider', 'world_modulation', 'Auto exposure', -1, 2000, -1, true, nil, 0.001, {[-1] = 'Off'})
            item('World', w, 'model_ambient', 'slider', 'world_modulation', 'Minimum model brightness', 0, 1000, 0, true, nil, 0.01)

            local l = { }; visual.world.light_modulation = l
            title('World', l, 'light_modulation', 'Light modulation')
            item('World', l, 'enabled', 'checkbox', 'light_modulation', 'Light modulation')
            item('World', l, 'offset_x', 'slider', 'light_modulation', 'Light direction X', -180, 180, 2)
            item('World', l, 'offset_y', 'slider', 'light_modulation', 'Light direction Y', -180, 180, 0)
            item('World', l, 'offset_z', 'slider', 'light_modulation', 'Light direction Z', -180, 180, 0)

            -- HUD: themed overlays, separated from in-world camera settings.
            local ind = { }; visual.hud.indicators = ind
            title('HUD', ind, 'indicators', 'Indicators')
            item('HUD', ind, 'enabled', 'checkbox', 'indicators', 'Indicators')
            item('HUD', ind, 'style', 'combobox', 'indicators', 'Style', {'Default', 'Astolfo'})
            item('HUD', ind, 'select', 'multiselect', 'indicators', 'Displayed indicators',
                {'Stars', 'State', 'Double tap', 'Hide shots', 'Body aim'})
            item('HUD', ind, 'offset', 'slider', 'indicators', 'Offset', 5, 60, 25, true, 'px')
            item('HUD', ind, 'accent', 'color_picker', 'indicators', 'Accent color', 255, 255, 255, 255)
            item('HUD', ind, 'secondary', 'color_picker', 'indicators', 'Secondary color', 50, 50, 50, 255)

            -- Screen-space shot tracers towards local bullet impacts.
            local bt = { }; visual.world.bullet_tracer = bt
            title('World', bt, 'bullet_tracer', 'Bullet tracer')
            item('World', bt, 'enabled', 'checkbox', 'bullet_tracer', 'Bullet tracer')
            item('World', bt, 'color', 'color_picker', 'bullet_tracer', 'Tracer color', 115, 185, 255, 230)
            item('World', bt, 'style', 'combobox', 'bullet_tracer', 'Tracer style', {'Glow', 'Line'})
            item('World', bt, 'width', 'slider', 'bullet_tracer', 'Tracer width', 1, 5, 2, true, 'px')
            item('World', bt, 'duration', 'slider', 'bullet_tracer', 'Tracer duration', 2, 50, 15, true, 's', 0.1)
            item('World', bt, 'impact', 'checkbox', 'bullet_tracer', 'Impact glow')

            local logs = { }; visual.hud.event_logs = logs
            item('HUD', logs, 'events', 'multiselect', 'event_logs', 'Event logs', {'Hit', 'Miss', 'Evaded', 'Buy'})

            local net = { }; visual.hud.net_graphic = net
            title('HUD', net, 'net_graphic', 'Net graphic')
            item('HUD', net, 'enabled', 'checkbox', 'net_graphic', 'Net graphic')
            item('HUD', net, 'color', 'color_picker', 'net_graphic', 'Net graphic color', 230, 230, 180, 255)
            item('HUD', net, 'font', 'combobox', 'net_graphic', 'Font', {'Default', 'Small', 'Bold'})
            item('HUD', net, 'display', 'multiselect', 'net_graphic', 'Displayed information', {'Framerate', 'Connection', 'Server response'})
            item('HUD', net, 'offset', 'slider', 'net_graphic', 'Offset', 0, 100, 66, true, '%')
            net.display:set({'Framerate', 'Connection', 'Server response'})

            local con = { }; visual.hud.console_color = con
            title('HUD', con, 'console_color', 'Console color')
            item('HUD', con, 'enabled', 'checkbox', 'console_color', 'Console color')
            item('HUD', con, 'color', 'color_picker', 'console_color', 'Console color picker', 170, 170, 170, 200)

            local dmg = { }; visual.hud.damage_indicator = dmg
            title('HUD', dmg, 'damage_indicator', 'Damage indicator')
            item('HUD', dmg, 'enabled', 'checkbox', 'damage_indicator', 'Damage indicator')
            item('HUD', dmg, 'only_if_active', 'checkbox', 'damage_indicator', 'Only on damage override')
            item('HUD', dmg, 'font', 'combobox', 'damage_indicator', 'Font', {'Default', 'Small', 'Bold'})
            item('HUD', dmg, 'offset', 'slider', 'damage_indicator', 'Offset', 1, 24, 8, true, 'px')
            item('HUD', dmg, 'active_color', 'color_picker', 'damage_indicator', 'Active color', 255, 255, 255, 255)
            item('HUD', dmg, 'inactive_color', 'color_picker', 'damage_indicator', 'Inactive color', 255, 255, 255, 150)

            -- Hit feedback: marker drawing and sound choices live together.
            local dm = { }; visual.feedback.damage_marker = dm
            title('Feedback', dm, 'damage_marker', 'Damage marker')
            item('Feedback', dm, 'enabled', 'checkbox', 'damage_marker', 'Damage marker')
            item('Feedback', dm, 'font', 'combobox', 'damage_marker', 'Font', {'Default', 'Bold'})
            item('Feedback', dm, 'body_color', 'color_picker', 'damage_marker', 'Body color', 255, 255, 255, 255)
            item('Feedback', dm, 'head_color', 'color_picker', 'damage_marker', 'Head color', 150, 185, 5, 255)
            item('Feedback', dm, 'mismatch_color', 'color_picker', 'damage_marker', 'Mismatch color', 255, 0, 0, 255)
            item('Feedback', dm, 'speed', 'slider', 'damage_marker', 'Speed', 0, 128, 58)
            item('Feedback', dm, 'duration', 'slider', 'damage_marker', 'Duration', 1, 8, 4, true, 's')

            local sm = { }; visual.feedback.screen_marker = sm
            title('Feedback', sm, 'screen_marker', 'Screen marker')
            item('Feedback', sm, 'enabled', 'checkbox', 'screen_marker', 'Screen marker')
            item('Feedback', sm, 'color', 'color_picker', 'screen_marker', 'Screen marker color', 255, 255, 255, 200)

            local wk = { }; visual.feedback.world_marker = wk
            title('Feedback', wk, 'world_marker', 'World marker')
            item('Feedback', wk, 'enabled', 'checkbox', 'world_marker', 'World marker')
            item('Feedback', wk, 'horizontal_color', 'color_picker', 'world_marker', 'Horizontal color', 0, 255, 0, 255)
            item('Feedback', wk, 'vertical_color', 'color_picker', 'world_marker', 'Vertical color', 0, 255, 255, 255)
            item('Feedback', wk, 'size', 'slider', 'world_marker', 'Size', 2, 5, 4, true, 'px')
            item('Feedback', wk, 'thickness', 'slider', 'world_marker', 'Thickness', 1, 5, 2, true, 'px')
            item('Feedback', wk, 'duration', 'slider', 'world_marker', 'Duration', 1, 8, 4, true, 's')

            local hs = { }; visual.feedback.hitsound = hs
            title('Feedback', hs, 'hitsound', 'Hitsound')
            item('Feedback', hs, 'enabled', 'checkbox', 'hitsound', 'Hitsound')
            item('Feedback', hs, 'body_sound', 'combobox', 'hitsound', 'Body hit sound',
                {'Off', 'Arena switch', 'Wood stop', 'Wood plank', 'Wood strain', 'Wood Stop1', 'Neverlose', 'Skeet', 'Primordial', 'Bameware', 'Rust', 'Rusths', 'COD', 'Quake', 'TF Crit', 'Minecraft', 'Minecraft Bow', 'Roblox', 'Amongus Kill', 'Smw Fireball', 'Smw Jump', 'Smw Kick', 'Smw Lemmy Wendy Correct', 'Smw Stomp', 'Awp Distant', 'Ssg08 Distant', 'Click', 'Stapler', 'Pop', 'Blub', 'Beep', 'Bell', 'Chime', 'Metallic', 'Sparkle', 'Fire', 'Hit3', 'Probitie', 'Combobreak', '8bit', 'Imelge1', 'Imelge2', 'Imelge3', 'Bepis', 'Cock', 'Cute', 'Edward', 'Heart', 'Hentai1', 'Magadan', 'Ns', 'Nyam', 'Phonk', 'Load', 'Wlg', '1', '17', '4Y325U36J43Wk'})
            item('Feedback', hs, 'head_sound', 'combobox', 'hitsound', 'Headshot sound',
                {'Off', 'Arena switch', 'Wood stop', 'Wood plank', 'Wood strain', 'Wood Stop1', 'Neverlose', 'Skeet', 'Primordial', 'Bameware', 'Rust', 'Rusths', 'COD', 'Quake', 'TF Crit', 'Minecraft', 'Minecraft Bow', 'Roblox', 'Amongus Kill', 'Smw Fireball', 'Smw Jump', 'Smw Kick', 'Smw Lemmy Wendy Correct', 'Smw Stomp', 'Awp Distant', 'Ssg08 Distant', 'Click', 'Stapler', 'Pop', 'Blub', 'Beep', 'Bell', 'Chime', 'Metallic', 'Sparkle', 'Fire', 'Hit3', 'Probitie', 'Combobreak', '8bit', 'Imelge1', 'Imelge2', 'Imelge3', 'Bepis', 'Cock', 'Cute', 'Edward', 'Heart', 'Hentai1', 'Magadan', 'Ns', 'Nyam', 'Phonk', 'Load', 'Wlg', '1', '17', '4Y325U36J43Wk'})
            item('Feedback', hs, 'volume', 'slider', 'hitsound', 'Volume', 1, 100, 100, true, '%')
        end

        local miscellaneous = { } do
            other.miscellaneous = miscellaneous


            miscellaneous.console_filter = config_system.push(
                'Miscellaneous', 'console_filter.checkbox', menu.new(
                    ui.new_checkbox, 'AA', 'Fake Lag', new_key('Console filter', 'console_filter')
                )
            )

            miscellaneous.item_crash_fix = config_system.push(
                'Miscellaneous', 'item_crash_fix.checkbox', menu.new(
                    ui.new_checkbox, 'AA', 'Fake Lag', new_key('Item crash fix', 'item_crash_fix')
                )
            )

            miscellaneous.allow_duck_on_fd = config_system.push(
                'Miscellaneous', 'allow_duck_on_fd.checkbox', menu.new(
                    ui.new_checkbox, 'AA', 'Fake Lag', new_key('Allow duck on fd', 'allow_duck_on_fd')
                )
            )

            miscellaneous.clantag = config_system.push(
                'Miscellaneous', 'clantag.checkbox', menu.new(
                    ui.new_checkbox, 'AA', 'Fake Lag', new_key('Clan tag spammer', 'clantag')
                )
            )

            miscellaneous.enemy_chat_viewer = config_system.push(
                'Miscellaneous', 'enemy_chat_viewer.checkbox', menu.new(
                    ui.new_checkbox, 'AA', 'Fake Lag', new_key('Reveal enemy teamchat', 'enemy_chat_viewer')
                )
            )

            miscellaneous.fast_ladder = config_system.push(
                'Miscellaneous', 'fast_ladder.checkbox', menu.new(
                    ui.new_checkbox, 'AA', 'Anti-aimbot angles', new_key('Fast Ladder', 'fast_ladder')
                )
            )
            miscellaneous.fast_ladder_modes = config_system.push(
                'Miscellaneous', 'fast_ladder.modes', menu.new(
                    ui.new_multiselect, 'AA', 'Anti-aimbot angles', new_key('\n Modes', 'fast_ladder'),
                    {'180', 'Ascending', 'Descending'}
                )
            )
            miscellaneous.fast_ladder_modes:set({'180'})

            local drop_nades = { } do
                miscellaneous.drop_nades = drop_nades

                drop_nades.checkbox = config_system.push(
                    'Miscellaneous', 'drop_nades.checkbox', menu.new(
                        ui.new_checkbox, 'AA', 'Anti-aimbot angles', new_key('Drop nades', 'drop_nades')
                    )
                )

                drop_nades.hotkey = config_system.push(
                    'Miscellaneous', 'drop_nades.hotkey', menu.new(
                        ui.new_hotkey, 'AA', 'Anti-aimbot angles', new_key('Hotkey', 'drop_nades'), true
                    )
                )

                local wrapper_grenades_label = theme_controller.wrap(new_key(string.format('Grenades  ${~}'), 'drop_nades'))

                drop_nades.grenades_label = menu.new(
                        ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_grenades_label()
                )

                theme_controller.push(drop_nades.grenades_label, wrapper_grenades_label)

                drop_nades.grenades = config_system.push(
                    'Miscellaneous', 'drop_nades.grenades', menu.new(
                        ui.new_multiselect, 'AA', 'Anti-aimbot angles', new_key('\n Grenades', 'drop_nades'), {
                            'HE Grenade',
                            'Molotov',
                            'Smoke'
                        }
                    )
                )

                drop_nades.separator = menu.new(
                    ui.new_label, 'AA', 'Anti-aimbot angles', new_key('\n Separator', 'drop_nades')
                )
            end

            local edge_quick_stop = { } do
                miscellaneous.edge_quick_stop = edge_quick_stop

                edge_quick_stop.checkbox = config_system.push(
                    'Miscellaneous', 'edge_quick_stop.checkbox', menu.new(
                        ui.new_checkbox, 'AA', 'Anti-aimbot angles', new_key('Edge quick stop', 'edge_quick_stop')
                    )
                )

                edge_quick_stop.hotkey = config_system.push(
                    'Miscellaneous', 'edge_quick_stop.hotkey', menu.new(
                        ui.new_hotkey, 'AA', 'Anti-aimbot angles', new_key('Hotkey', 'edge_quick_stop'), true
                    )
                )
            end

            local trash_talk = { } do
                miscellaneous.trash_talk = trash_talk

                trash_talk.checkbox = config_system.push(
                    'Miscellaneous', 'trash_talk.checkbox', menu.new(
                        ui.new_checkbox, 'AA', 'Anti-aimbot angles', new_key('Trash talk', 'trash_talk')
                    )
                )

                trash_talk.type = config_system.push(
                    'Miscellaneous', 'trash_talk.type', menu.new(
                        ui.new_combobox, 'AA', 'Anti-aimbot angles', new_key('\n Type', 'trash_talk'), {
                            'Kamibebra',
                            'Bait'
                        }
                    )
                )

                local wrapper_events_label = theme_controller.wrap(new_key(string.format('Events  ${~}'), 'trash_talk'))

                trash_talk.events_label = menu.new(
                        ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_events_label()
                )

                theme_controller.push(trash_talk.events_label, wrapper_events_label)

                trash_talk.events = config_system.push(
                    'Miscellaneous', 'trash_talk.events', menu.new(
                        ui.new_multiselect, 'AA', 'Anti-aimbot angles', new_key('\n Events', 'trash_talk'), {
                            'On kill',
                            'On death'
                        }
                    )
                )
            end

            local game_enhancer = { } do
                miscellaneous.game_enhancer = game_enhancer

                game_enhancer.checkbox = config_system.push(
                    'Miscellaneous', 'game_enhancer.checkbox', menu.new(
                        ui.new_checkbox, 'AA', 'Anti-aimbot angles', new_key('Game enhancer', 'game_enhancer')
                    )
                )

                game_enhancer.list = config_system.push(
                    'Miscellaneous', 'game_enhancer.list', menu.new(
                        ui.new_multiselect, 'AA', 'Anti-aimbot angles', new_key('\n List', 'game_enhancer'), {
                            'Fix chams color',
                            'Disable dynamic lighting',
                            'Disable dynamic shadows',
                            'Disable first-person tracers',
                            'Disable ragdolls',
                            'Disable eye gloss',
                            'Disable eye movement',
                            'Disable muzzle flash light',
                            'Enable low CPU audio',
                            'Disable bloom',
                            'Disable particles',
                            'Reduce breakable objects'
                        }
                    )
                )

                game_enhancer.separator = menu.new(
                    ui.new_label, 'AA', 'Anti-aimbot angles', new_key('\n Separator', 'game_enhancer')
                )
            end

            local animations = { } do
                miscellaneous.animations = animations

                animations.checkbox = config_system.push(
                    'Miscellaneous', 'animations.checkbox', menu.new(
                        ui.new_checkbox, 'AA', 'Anti-aimbot angles', new_key('Animations', 'animations')
                    )
                )

                animations.conditions = config_system.push(
                    'Miscellaneous', 'animations.conditions', menu.new(
                        ui.new_combobox, 'AA', 'Anti-aimbot angles', new_key('\n Conditions', 'animations'), {
                            'Moving',
                            'In Air'
                        }
                    )
                )

                local moving = { } do
                    animations.moving = moving

                    local wrapper_type_label = theme_controller.wrap(new_key('Type ${»}', 'moving_type'))

                    moving.type_label = menu.new(
                        ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_type_label()
                    )

                    theme_controller.push(moving.type_label, wrapper_type_label)

                    moving.type = config_system.push(
                        'Miscellaneous', 'animations.moving_type', menu.new(
                            ui.new_combobox, 'AA', 'Anti-aimbot angles', new_key('\n Type', 'moving_type'), {
                                'Off',
                                'Static',
                                'Jitter',
                                'Alternative Jitter',
                                'Allah'
                            }
                        )
                    )

                    local wrapper_min_jitter_label = theme_controller.wrap(new_key('Minimum Jitter Percent ${•}', 'moving_type'))

                    moving.min_jitter_label = menu.new(
                        ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_min_jitter_label()
                    )

                    theme_controller.push(moving.min_jitter_label, wrapper_min_jitter_label)

                    moving.min_jitter = config_system.push(
                        'Rage', 'animations.moving_min_jitter', menu.new(
                            ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Minimum Jitter Percent', 'moving_type'), 0, 100, 0, true, '%'
                        )
                    )

                    local wrapper_max_jitter_label = theme_controller.wrap(new_key('Maximum Jitter Percent ${•}', 'moving_type'))

                    moving.max_jitter_label = menu.new(
                        ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_max_jitter_label()
                    )

                    theme_controller.push(moving.max_jitter_label, wrapper_max_jitter_label)

                    moving.max_jitter = config_system.push(
                        'Rage', 'animations.moving_max_jitter', menu.new(
                            ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Maximum Jitter Percent', 'moving_type'), 0, 100, 100, true, '%'
                        )
                    )

                    local wrapper_options_label = theme_controller.wrap(new_key('Options  ${~}', 'moving_type'))

                    moving.options_label = menu.new(
                        ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_options_label()
                    )

                    theme_controller.push(moving.options_label, wrapper_options_label)

                    moving.options = config_system.push(
                        'Miscellaneous', 'animations.moving_options', menu.new(
                            ui.new_multiselect, 'AA', 'Anti-aimbot angles', new_key('\n Options', 'moving_type'), {
                                'Body Lean',
                            }
                        )
                    )

                    local wrapper_body_lean_label = theme_controller.wrap(new_key('Leaning Percent ${•}', 'moving_type'))

                    moving.body_lean_label = menu.new(
                        ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_body_lean_label()
                    )

                    theme_controller.push(moving.body_lean_label, wrapper_body_lean_label)

                    moving.body_lean = config_system.push(
                        'Rage', 'animations.moving_body_lean', menu.new(
                            ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Leaning Percent', 'moving_type'), 0, 100, 70, true, '%'
                        )
                    )
                end

                local air = { } do
                    animations.air = air

                    local wrapper_type_label = theme_controller.wrap(new_key('Type ${»}', 'air_type'))

                    air.type_label = menu.new(
                        ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_type_label()
                    )

                    theme_controller.push(air.type_label, wrapper_type_label)

                    air.type = config_system.push(
                        'Miscellaneous', 'animations.air_type', menu.new(
                            ui.new_combobox, 'AA', 'Anti-aimbot angles', new_key('\n Type', 'air_type'), {
                                'Off',
                                'Static',
                                'Jitter',
                                'Allah'
                            }
                        )
                    )

                    local wrapper_min_jitter_label = theme_controller.wrap(new_key('Minimum Jitter Percent ${•}', 'air_type'))

                    air.min_jitter_label = menu.new(
                        ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_min_jitter_label()
                    )

                    theme_controller.push(air.min_jitter_label, wrapper_min_jitter_label)

                    air.min_jitter = config_system.push(
                        'Rage', 'animations.air_min_jitter', menu.new(
                            ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Minimum Jitter Percent', 'air_type'), 0, 100, 0, true, '%'
                        )
                    )

                    local wrapper_max_jitter_label = theme_controller.wrap(new_key('Maximum Jitter Percent ${•}', 'air_type'))

                    air.max_jitter_label = menu.new(
                        ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_max_jitter_label()
                    )

                    theme_controller.push(air.max_jitter_label, wrapper_max_jitter_label)

                    air.max_jitter = config_system.push(
                        'Rage', 'animations.air_max_jitter', menu.new(
                            ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Maximum Jitter Percent', 'air_type'), 0, 100, 100, true, '%'
                        )
                    )

                    local wrapper_options_label = theme_controller.wrap(new_key('Options  ${~}', 'air_type'))

                    air.options_label = menu.new(
                        ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_options_label()
                    )

                    theme_controller.push(air.options_label, wrapper_options_label)

                    air.options = config_system.push(
                        'Miscellaneous', 'animations.air_options', menu.new(
                            ui.new_multiselect, 'AA', 'Anti-aimbot angles', new_key('\n Options', 'air_type'), {
                                'Body Lean',
                                'Zero Pitch On Landing'
                            }
                        )
                    )

                    local wrapper_body_lean_label = theme_controller.wrap(new_key('Leaning Percent ${•}', 'air_type'))

                    air.body_lean_label = menu.new(
                        ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_body_lean_label()
                    )

                    theme_controller.push(air.body_lean_label, wrapper_body_lean_label)

                    air.body_lean = config_system.push(
                        'Rage', 'animations.air_body_lean', menu.new(
                            ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Leaning Percent', 'air_type'), 0, 100, 70, true, '%'
                        )
                    )
                end
            end

            local automatic_purchase = { } do
                miscellaneous.automatic_purchase = automatic_purchase

                automatic_purchase.checkbox = config_system.push(
                    'Miscellaneous', 'automatic_purchase.checkbox', menu.new(
                        ui.new_checkbox, 'AA', 'Other', new_key('Automatic purchase', 'automatic_purchase')
                    )
                )

                automatic_purchase.primary = config_system.push(
                    'Miscellaneous', 'automatic_purchase.primary', menu.new(
                        ui.new_combobox, 'AA', 'Other', new_key('\n Primary', 'automatic_purchase'), {
                            'Off',
                            'AWP',
                            'Scout',
                            'G3SG1 / SCAR-20'
                        }
                    )
                )

                local wrapper_alternative_label = theme_controller.wrap(new_key(string.format('Alternative ${»}'), 'automatic_purchase'))

                automatic_purchase.alternative_label = menu.new(
                        ui.new_label, 'AA', 'Other', wrapper_alternative_label()
                )

                theme_controller.push(automatic_purchase.alternative_label, wrapper_alternative_label)

                automatic_purchase.alternative = config_system.push(
                    'Miscellaneous', 'automatic_purchase.alternative', menu.new(
                        ui.new_combobox, 'AA', 'Other', new_key('\n Alternative', 'automatic_purchase'), {
                            'Off',
                            'Scout',
                            'G3SG1 / SCAR-20'
                        }
                    )
                )

                local wrapper_secondary_label = theme_controller.wrap(new_key(string.format('Secondary ${»}'), 'automatic_purchase'))

                automatic_purchase.secondary_label = menu.new(
                        ui.new_label, 'AA', 'Other', wrapper_secondary_label()
                )

                theme_controller.push(automatic_purchase.secondary_label, wrapper_secondary_label)

                automatic_purchase.secondary = config_system.push(
                    'Miscellaneous', 'automatic_purchase.secondary', menu.new(
                        ui.new_combobox, 'AA', 'Other', new_key('\n Secondary', 'automatic_purchase'), {
                            'Off',
                            'P250',
                            'Elites',
                            'Five-seven / Tec-9 / CZ75',
                            'Deagle / R8 Revolver'
                        }
                    )
                )

                local wrapper_equipment_label = theme_controller.wrap(new_key(string.format('Equipment  ${~}'), 'automatic_purchase'))

                automatic_purchase.equipment_label = menu.new(
                        ui.new_label, 'AA', 'Other', wrapper_equipment_label()
                )

                theme_controller.push(automatic_purchase.equipment_label, wrapper_equipment_label)

                automatic_purchase.equipment = config_system.push(
                    'Miscellaneous', 'automatic_purchase.equipment', menu.new(
                        ui.new_multiselect, 'AA', 'Other', new_key('\n Equipment', 'automatic_purchase'), {
                            'Kevlar',
                            'Kevlar + Helmet',
                            'Defuse kit',
                            'HE',
                            'Smoke',
                            'Molotov',
                            'Taser'
                        }
                    )
                )

                local wrapper_options_label = theme_controller.wrap(new_key(string.format('Options  ${~}'), 'automatic_purchase'))

                automatic_purchase.options_label = menu.new(
                        ui.new_label, 'AA', 'Other', wrapper_options_label()
                )

                theme_controller.push(automatic_purchase.options_label, wrapper_options_label)

                automatic_purchase.options = config_system.push(
                    'Miscellaneous', 'automatic_purchase.options', menu.new(
                        ui.new_multiselect, 'AA', 'Other', new_key('\n Options', 'automatic_purchase'), {
                            'Ignore pistol round',
                            'Only $16k',
                        }
                    )
                )
            end
        end
    end

    local antiaim = { } do
        menu_elements.antiaim = antiaim

        local selector = { } do
            antiaim.selector = selector

            selector.separator = menu.new(
                ui.new_label, 'AA', 'Fake lag', new_key('\n Separator', 'antiaim selector')
            )

            selector.tab_label = menu.new(
                ui.new_label, 'AA', 'Fake lag', new_key('\n Tab Label', 'antiaim selector')
            )

            selector.tab = menu.new(
                ui.new_combobox, 'AA', 'Fake lag', new_key('\n Tab', 'antiaim selector'), {'Builder', 'Features'}
            )

            selector.separator2 = menu.new(
                ui.new_label, 'AA', 'Fake lag', new_key('\n Separator2', 'antiaim selector')
            )

            local callbacks do
                local ref_menu_color = ui.reference(
                    'Misc', 'Settings', 'Menu color'
                )

                local function get_label_tab()
                    local name

                    if selector.tab:get() == 'Builder' then
                        name = string.format(
                            'Type \a%s ~  \a%s%s',
                            lock_clr(),
                            reference.get_color(true),
                            ''
                        )
                    end

                    if selector.tab:get() == 'Features' then
                        name = string.format(
                            'Type \a%s ~  \a%s%s',
                            lock_clr(),
                            reference.get_color(true),
                            ''
                        )
                    end

                    selector.tab_label:set(name)
                end

                local function on_menu_color(item)
                    get_label_tab()
                end

                selector.tab:set_callback(
                    get_label_tab
                )

                ui_callback.set(
                    ref_menu_color,
                    on_menu_color
                )

                get_label_tab()
            end
        end

        local builder = { } do
            antiaim.builder = builder

            local current_state = conditions[1]

            -- All Defensive controls stay together in AA > Fake lag. Splitting
            -- a section or piling them onto AA > Other breaks GameSense menu
            -- clicks at roughly 700 controls per group (11 per-state copies).
            local function create_defensive_items(state)
                local items = { }

                local function hash(key)
                    return state .. ':' .. ':defensive_' .. key
                end

                items.force_defensive = config_system.push(
                    'Builder', hash 'force_defensive', menu.new(
                        ui.new_checkbox, 'AA', 'Fake lag', new_key('Force defensive', hash 'force_defensive')
                    )
                )

                items.enabled = config_system.push(
                    'Builder', hash 'enabled', menu.new(
                        ui.new_checkbox, 'AA', 'Fake lag', new_key('Defensive anti-aim', hash 'enabled')
                    )
                )

                items.type = config_system.push(
                    'Builder', hash 'type', menu.new(
                        ui.new_combobox, 'AA', 'Fake lag', new_key('\n Type', hash 'type'), {
                            'Default',
                            'Flick',
                            'Flick Legit'
                        }
                    )
                )

                local wrapper_pitch_label = theme_controller.wrap(new_key('Pitch  ${»}', hash 'pitch'))

                items.pitch_label = menu.new(
                    ui.new_label, 'AA', 'Fake lag', wrapper_pitch_label()
                )

                theme_controller.push(items.pitch_label, wrapper_pitch_label)

                items.pitch = config_system.push(
                    'Builder', hash 'pitch', menu.new(
                        ui.new_combobox, 'AA', 'Fake lag', new_key('\n Pitch', hash 'pitch'), {
                            'Off',
                            'Static',
                            'Up',
                            'Down',
                            'Minimal',
                            'Switch',
                            'Randomize Jitter',
                            'Cross switch',
                            '3-Way',
                            '5-Way',
                            'Random',
                            'Static Random',
                            'Spin',
                            'Sway',
                            'Pendulum',
                            'Edge sweep',
                            'Distortion',
                            'Adaptive',
                        }
                    )
                )

                local wrapper_pitch_offset_label = theme_controller.wrap(new_key('Offset ${•}', hash 'pitch_offset'))

                items.pitch_offset_label = menu.new(
                    ui.new_label, 'AA', 'Fake lag', wrapper_pitch_offset_label()
                )

                theme_controller.push(items.pitch_offset_label, wrapper_pitch_offset_label)


                items.pitch_offset = config_system.push(
                    'Builder', hash 'pitch_offset ', menu.new(
                        ui.new_slider, 'AA', 'Fake lag', new_key('\n', hash 'pitch_offset '), -89, 89, 0, true, '°'
                    )
                )

                local wrapper_pitch_label_1 = theme_controller.wrap(new_key('From ${•}', hash 'pitch'))

                items.pitch_label_1 = menu.new(
                    ui.new_label, 'AA', 'Fake lag', wrapper_pitch_label_1()
                )

                theme_controller.push(items.pitch_label_1, wrapper_pitch_label_1)


                items.pitch_offset_1 = config_system.push(
                    'Builder', hash 'pitch_offset_1', menu.new(
                        ui.new_slider, 'AA', 'Fake lag', new_key('\n', hash 'pitch_offset_1'), -89, 89, 0, true, '°'
                    )
                )

                local wrapper_pitch_label_2 = theme_controller.wrap(new_key('To ${•}', hash 'pitch'))

                items.pitch_label_2 = menu.new(
                    ui.new_label, 'AA', 'Fake lag', wrapper_pitch_label_2()
                )

                theme_controller.push(items.pitch_label_2, wrapper_pitch_label_2)

                items.pitch_offset_2 = config_system.push(
                    'Builder', hash 'pitch_offset_2', menu.new(
                        ui.new_slider, 'AA', 'Fake lag', new_key('\n', hash 'pitch_offset_2'), -89, 89, 0, true, '°'
                    )
                )

                local wrapper_pitch_offset_delay_label = theme_controller.wrap(new_key('Delay ${•}', hash 'pitch_offset_delay'))

                items.pitch_offset_delay_label = menu.new(
                    ui.new_label, 'AA', 'Fake lag', wrapper_pitch_offset_delay_label()
                )

                theme_controller.push(items.pitch_offset_delay_label, wrapper_pitch_offset_delay_label)

                items.pitch_offset_delay = config_system.push(
                    'Builder', hash 'pitch_offset_delay', menu.new(
                        ui.new_slider, 'AA', 'Fake lag', new_key('\n Delay', hash 'pitch_offset_delay'), 1, 10, 1, true, 't', 1, {
                            [1] = 'Off'
                        }
                    )
                )

                local wrapper_pitch_offset_speed_label = theme_controller.wrap(new_key('Speed ${•}', hash 'pitch_offset_speed'))

                items.pitch_offset_speed_label = menu.new(
                    ui.new_label, 'AA', 'Fake lag', wrapper_pitch_offset_speed_label()
                )

                theme_controller.push(items.pitch_offset_speed_label, wrapper_pitch_offset_speed_label)

                items.pitch_offset_speed = config_system.push(
                    'Builder', hash 'pitch_offset_speed', menu.new(
                        ui.new_slider, 'AA', 'Fake lag', new_key('\n Speed', hash 'pitch_offset_speed'), 0, 20, 0, true, nil, 1
                    )
                )

                -- Pitch Sway uses Aesthetic's own speed, not the old Spin
                -- speed: previous Kamidere configs/defaults must stay intact.
                items.pitch_mode_speed = config_system.push(
                    'Builder', hash 'pitch_mode_speed', menu.new(
                        ui.new_slider, 'AA', 'Fake lag', new_key('Pitch motion speed', hash 'pitch_mode_speed'), -100, 100, 20, true
                    )
                )

                items.pitch_randomization = config_system.push(
                    'Builder', hash 'pitch_randomization', menu.new(
                        ui.new_slider, 'AA', 'Fake lag', new_key('Pitch distortion', hash 'pitch_randomization'), 0, 100, 0, true, '%'
                    )
                )

                items.yaw = config_system.push(
                    'Builder', hash 'yaw', menu.new(
                        ui.new_combobox, 'AA', 'Fake lag', new_key('Yaw', hash 'yaw'), {
                            'Off',
                            'Static',
                            'Forward',
                            'Opposite',
                            'Sideways',
                            'Side Based',
                            'Freestanding',
                            'Switch',
                            'Left / Right',
                            'Left / Right sent',
                            'Wide switch',
                            'Cross switch',
                            'Jitter sent',
                            'Skitter',
                            '3-Way',
                            '5-Way',
                            'X-Way',
                            'Random',
                            'Static Random',
                            'Spin',
                            'Spin sent',
                            'Defensive spin',
                            'Fake Spin',
                            'Sway',
                            'Distortion',
                            'Adaptive',
                            'Side jitter',
                            'Random switch',
                            'Flick 111',
                            'Offset 5',
                            'dukbra',
                        }
                    )
                )

                local wrapper_yaw_offset_label = theme_controller.wrap(new_key('Offset ${•}', hash 'yaw_offset'))

                items.yaw_offset_label = menu.new(
                    ui.new_label, 'AA', 'Fake lag', wrapper_yaw_offset_label()
                )

                theme_controller.push(items.yaw_offset_label, wrapper_yaw_offset_label)

                local wrapper_yaw_label_1 = theme_controller.wrap(new_key('From ${•}', hash 'yaw'))

                items.yaw_label_1 = menu.new(
                    ui.new_label, 'AA', 'Fake lag', wrapper_yaw_label_1()
                )

                theme_controller.push(items.yaw_label_1, wrapper_yaw_label_1)

                -- alternate captions for the same two sliders when the yaw
                -- mode is 'Left / Right' (slider 1 = left, slider 2 = right)
                local wrapper_yaw_label_left = theme_controller.wrap(new_key('Left ${•}', hash 'yaw'))

                items.yaw_label_left = menu.new(
                    ui.new_label, 'AA', 'Fake lag', wrapper_yaw_label_left()
                )

                theme_controller.push(items.yaw_label_left, wrapper_yaw_label_left)

                items.yaw_offset_1 = config_system.push(
                    'Builder', hash 'yaw_offset_1', menu.new(
                        ui.new_slider, 'AA', 'Fake lag', new_key('\n', hash 'yaw_offset_1'), -180, 180, 0, true, '°'
                    )
                )

                local wrapper_yaw_label_2 = theme_controller.wrap(new_key('To ${•}', hash 'yaw'))

                items.yaw_label_2 = menu.new(
                    ui.new_label, 'AA', 'Fake lag', wrapper_yaw_label_2()
                )

                theme_controller.push(items.yaw_label_2, wrapper_yaw_label_2)

                local wrapper_yaw_label_right = theme_controller.wrap(new_key('Right ${•}', hash 'yaw'))

                items.yaw_label_right = menu.new(
                    ui.new_label, 'AA', 'Fake lag', wrapper_yaw_label_right()
                )

                theme_controller.push(items.yaw_label_right, wrapper_yaw_label_right)

                items.yaw_offset_2 = config_system.push(
                    'Builder', hash 'yaw_offset_2', menu.new(
                        ui.new_slider, 'AA', 'Fake lag', new_key('\n', hash 'yaw_offset_2'), -180, 180, 0, true, '°'
                    )
                )

                local wrapper_yaw_offset_delay_label = theme_controller.wrap(new_key('Delay ${•}', hash 'yaw_offset_delay'))

                items.yaw_offset_delay_label = menu.new(
                    ui.new_label, 'AA', 'Fake lag', wrapper_yaw_offset_delay_label()
                )

                theme_controller.push(items.yaw_offset_delay_label, wrapper_yaw_offset_delay_label)


                items.yaw_offset_delay = config_system.push(
                    'Builder', hash 'yaw_offset_delay', menu.new(
                        ui.new_slider, 'AA', 'Fake lag', new_key('\n Delay', hash 'yaw_offset_delay'), 1, 10, 1, true, 't', 1, {
                            [1] = 'Off'
                        }
                    )
                )

                items.yaw_offset = config_system.push(
                    'Builder', hash 'yaw_offset', menu.new(
                        ui.new_slider, 'AA', 'Fake lag', new_key('\n', hash 'yaw_offset'), -180, 180, 0, true, '°', 1
                    )
                )

                local wrapper_yaw_random_def_label = theme_controller.wrap(new_key('Randomization ${•}', hash 'yaw_random_def'))

                items.yaw_random_def_label = menu.new(
                    ui.new_label, 'AA', 'Fake lag', wrapper_yaw_random_def_label()
                )

                theme_controller.push(items.yaw_random_def_label, wrapper_yaw_random_def_label)

                items.yaw_random_def = config_system.push(
                    'Builder', hash 'yaw_random_def', menu.new(
                        ui.new_slider, 'AA', 'Fake lag', new_key('\n Randomization', hash 'yaw_random_def'), 0, 30, 0, true, '°'
                    )
                )

                -- Additional Aesthetic defensive X-Way editor: own values per
                -- state; the normal yaw modifier's points are independent.
                items.yaw_mode_speed = config_system.push(
                    'Builder', hash 'yaw_mode_speed', menu.new(
                        ui.new_slider, 'AA', 'Fake lag', new_key('Yaw motion speed', hash 'yaw_mode_speed'), -100, 100, 20, true
                    )
                )

                items.ways_count = config_system.push(
                    'Builder', hash 'ways_count', menu.new(
                        ui.new_slider, 'AA', 'Fake lag', new_key('Defensive ways', hash 'ways_count'), 3, 7, 3, true, 'w'
                    )
                )
                items.ways_custom = config_system.push(
                    'Builder', hash 'ways_custom', menu.new(
                        ui.new_checkbox, 'AA', 'Fake lag', new_key('Custom defensive ways', hash 'ways_custom')
                    )
                )
                for i = 1, 7 do
                    local key = 'way_' .. i
                    items[key] = config_system.push(
                        'Builder', hash(key), menu.new(
                            ui.new_slider, 'AA', 'Fake lag', new_key('Defensive way ' .. i, hash(key)), -180, 180, 0, true, '°'
                        )
                    )
                end
                items.ways_auto_body_yaw = config_system.push(
                    'Builder', hash 'ways_auto_body_yaw', menu.new(
                        ui.new_checkbox, 'AA', 'Fake lag', new_key('Automatic defensive body yaw', hash 'ways_auto_body_yaw')
                    )
                )

                local wrapper_modifier_label = theme_controller.wrap(new_key('Defensive modifier ${»}', hash 'yaw_modifier'))
                items.yaw_modifier_label = menu.new(
                    ui.new_label, 'AA', 'Fake lag', wrapper_modifier_label()
                )
                theme_controller.push(items.yaw_modifier_label, wrapper_modifier_label)

                items.yaw_modifier = config_system.push(
                    'Builder', hash 'yaw_modifier', menu.new(
                        ui.new_combobox, 'AA', 'Fake lag', new_key('\n Yaw modifier', hash 'yaw_modifier'), {
                            'Off', 'Offset', 'Center', 'Random',
                            'Skitter', 'Spin', 'Distortion', 'Multi-way'
                        }
                    )
                )
                items.modifier_amount = config_system.push(
                    'Builder', hash 'modifier_amount', menu.new(
                        ui.new_slider, 'AA', 'Fake lag', new_key('Modifier amount', hash 'modifier_amount'), -180, 180, 30, true, '°'
                    )
                )
                items.modifier_speed = config_system.push(
                    'Builder', hash 'modifier_speed', menu.new(
                        ui.new_slider, 'AA', 'Fake lag', new_key('Modifier speed', hash 'modifier_speed'), 1, 100, 20, true
                    )
                )
                items.modifier_randomization = config_system.push(
                    'Builder', hash 'modifier_randomization', menu.new(
                        ui.new_slider, 'AA', 'Fake lag', new_key('Modifier randomization', hash 'modifier_randomization'), 0, 100, 0, true, '%'
                    )
                )
                items.modifier_ways = config_system.push(
                    'Builder', hash 'modifier_ways', menu.new(
                        ui.new_slider, 'AA', 'Fake lag', new_key('Modifier ways', hash 'modifier_ways'), 3, 8, 3, true, 'w'
                    )
                )

                local wrapper_body_yaw_def_label = theme_controller.wrap(new_key('Body yaw ${»}', hash 'body_yaw_def'))

                items.body_yaw_def_label = menu.new(
                    ui.new_label, 'AA', 'Fake lag', wrapper_body_yaw_def_label()
                )

                theme_controller.push(items.body_yaw_def_label, wrapper_body_yaw_def_label)

                items.body_yaw_def = config_system.push(
                    'Builder', hash 'body_yaw_def', menu.new(
                        ui.new_combobox, 'AA', 'Fake lag', new_key('\n Body yaw', hash 'body_yaw_def'), {
                            'Off',
                            'Static',
                            'Jitter',
                            'Opposite'
                        }
                    )
                )

                local wrapper_body_yaw_offset_def_label = theme_controller.wrap(new_key('Offset ${•}', hash 'body_yaw_offset_def'))

                items.body_yaw_offset_def_label = menu.new(
                    ui.new_label, 'AA', 'Fake lag', wrapper_body_yaw_offset_def_label()
                )

                theme_controller.push(items.body_yaw_offset_def_label, wrapper_body_yaw_offset_def_label)

                items.body_yaw_offset_def = config_system.push(
                    'Builder', hash 'body_yaw_offset_def', menu.new(
                        ui.new_slider, 'AA', 'Fake lag', new_key('\n Offset', hash 'body_yaw_offset_def'), -180, 180, 90, true, '°'
                    )
                )

                local wrapper_yaw_offset_flick_label = theme_controller.wrap(new_key('Yaw offset ${•}', hash 'flick_yaw_offset'))

                items.yaw_offset_flick_label = menu.new(
                    ui.new_label, 'AA', 'Fake lag', wrapper_yaw_offset_flick_label()
                )

                theme_controller.push(items.yaw_offset_flick_label, wrapper_yaw_offset_flick_label)

                items.yaw_offset_flick = config_system.push(
                    'Builder', hash 'flick_yaw_offset', menu.new(
                        ui.new_slider, 'AA', 'Fake lag', new_key('\n Yaw offset', hash 'flick_yaw_offset'), 0, 180, 90, true, '°', 1
                    )
                )

                local wrapper_yaw_offset_flick_legit_label = theme_controller.wrap(new_key('Yaw offset ${•}', hash 'flick_legit_yaw_offset'))

                items.yaw_offset_flick_legit_label = menu.new(
                    ui.new_label, 'AA', 'Fake lag', wrapper_yaw_offset_flick_legit_label()
                )

                theme_controller.push(items.yaw_offset_flick_legit_label, wrapper_yaw_offset_flick_legit_label)

                items.yaw_offset_flick_legit = config_system.push(
                    'Builder', hash 'flick_legit_yaw_offset', menu.new(
                        ui.new_slider, 'AA', 'Fake lag', new_key('\n Yaw offset', hash 'flick_legit_yaw_offset'), 0, 60, 30, true, '°', 1
                    )
                )

                return items
            end

            local function create_builder_items(state, std_key)
                local items = { }

                local is_shared = state == 'Shared'
                local is_legit_aa = state == 'Legit AA'

                local is_freestanding = state == 'Freestanding'
                local is_manual_aa = state == 'Manual AA'

                local function hash(key)
                    return state .. ':' .. key
                end

                if std_key ~= nil then
                    function hash(key)
                        return state .. ':' .. key .. ':' .. std_key
                    end
                end

                if is_shared then
                    local wrapper_yaw_base_label = theme_controller.wrap(new_key('Yaw base ${»}', hash 'yaw_base'))

                    items.yaw_base_label = menu.new(
                        ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_yaw_base_label()
                    )

                    theme_controller.push(items.yaw_base_label, wrapper_yaw_base_label)
                end

                if not is_shared then
                    local enabled_name = string.format(
                        'Override %s', state
                    )

                    items.enabled = config_system.push(
                        'Builder', hash 'enabled', menu.new(
                            ui.new_checkbox, 'AA', 'Anti-aimbot angles', new_key(
                                enabled_name, hash 'enabled'
                            )
                        )
                    )
                end

                if is_legit_aa then
                    items.bomb_e_fix = config_system.push(
                        'Builder', hash 'bomb_e_fix', menu.new(
                            ui.new_checkbox, 'AA', 'Anti-aimbot angles', new_key(
                                'Bomb E fix', hash 'bomb_e_fix'
                            )
                        )
                    )
                end

                if not is_freestanding then
                    items.yaw_base = config_system.push(
                        'Builder', hash 'yaw_base', menu.new(
                            ui.new_combobox, 'AA', 'Anti-aimbot angles', new_key('\n Yaw Base', hash 'yaw_base'), {
                                'At targets',
                                'Local view'
                            }
                        )
                    )

                    local wrapper_yaw_type_label = theme_controller.wrap(new_key('Yaw ${»}', hash 'yaw_type'))

                    items.yaw_type_label = menu.new(
                        ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_yaw_type_label()
                    )

                    theme_controller.push(items.yaw_type_label, wrapper_yaw_type_label)

                    items.yaw_type = config_system.push(
                        'Builder', hash 'yaw_type', menu.new(
                            ui.new_combobox, 'AA', 'Anti-aimbot angles', new_key('\n Yaw', hash 'yaw_type'), {
                                '180',
                                'Left / Right',
                                'Double L/R'
                            }
                        )
                    )

                    local yaw_180 do
                        local wrapper_yaw_180_offset_label = theme_controller.wrap(new_key('Offset ${•}', hash 'yaw_180_offset'))

                        items.yaw_180_offset_label = menu.new(
                            ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_yaw_180_offset_label()
                        )

                        theme_controller.push(items.yaw_180_offset_label, wrapper_yaw_180_offset_label)

                        items.yaw_180_offset = config_system.push(
                            'Builder', hash 'yaw_180_offset', menu.new(
                                ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Offset', hash 'yaw_180_offset'), -180, 180, 0, true, '°'
                            )
                        )

                        local wrapper_yaw_random_label = theme_controller.wrap(new_key('Randomization ${•}', hash 'yaw_random'))

                        items.yaw_random_label = menu.new(
                            ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_yaw_random_label()
                        )

                        theme_controller.push(items.yaw_random_label, wrapper_yaw_random_label)

                        items.yaw_random = config_system.push(
                            'Builder', hash 'yaw_random', menu.new(
                                ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Randomization', hash 'yaw_random'), 0, 30, 0, true, '°'
                            )
                        )
                    end

                    local yaw_lr do
                        local yaw_side do
                            local wrapper_yaw_side_label = theme_controller.wrap(new_key('Side ${»}', hash 'yaw_side'))

                            items.yaw_side_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_yaw_side_label()
                            )

                            theme_controller.push(items.yaw_side_label, wrapper_yaw_side_label)

                            items.yaw_side = config_system.push(
                                'Builder', hash 'yaw_side', menu.new(
                                    ui.new_combobox, 'AA', 'Anti-aimbot angles', new_key('\n Side', hash 'yaw_side'), {
                                        'Left',
                                        'Right',
                                    }
                                )
                            )
                        end

                        local left_yaw do
                            local wrapper_yaw_left_offset_label = theme_controller.wrap(new_key('Offset ${•}', hash 'yaw_left_offset'))

                            items.yaw_left_offset_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_yaw_left_offset_label()
                            )

                            theme_controller.push(items.yaw_left_offset_label, wrapper_yaw_left_offset_label)

                            items.yaw_left_offset = config_system.push(
                                'Builder', hash 'yaw_left_offset', menu.new(
                                    ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Offset', hash 'yaw_left_offset'), -180, 180, 0, true, '°'
                                )
                            )

                            -- 'Double L/R' only: the side's second angle. The
                            -- flip picks one of the four angles at random
                            -- instead of alternating left / right.
                            local wrapper_yaw_left_offset_2_label = theme_controller.wrap(new_key('Offset 2 ${•}', hash 'yaw_left_offset_2'))

                            items.yaw_left_offset_2_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_yaw_left_offset_2_label()
                            )

                            theme_controller.push(items.yaw_left_offset_2_label, wrapper_yaw_left_offset_2_label)

                            items.yaw_left_offset_2 = config_system.push(
                                'Builder', hash 'yaw_left_offset_2', menu.new(
                                    ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Offset 2', hash 'yaw_left_offset_2'), -180, 180, 0, true, '°'
                                )
                            )

                            local wrapper_yaw_left_random_label = theme_controller.wrap(new_key('Randomization ${•}', hash 'yaw_left_random'))

                            items.yaw_left_random_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_yaw_left_random_label()
                            )

                            theme_controller.push(items.yaw_left_random_label, wrapper_yaw_left_random_label)

                            items.yaw_left_random = config_system.push(
                                'Builder', hash 'yaw_left_random', menu.new(
                                    ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Randomization', hash 'yaw_left_random'), 0, 30, 0, true, '°'
                                )
                            )

                            -- the mode selector has to be created before the
                            -- controls it switches between: the panel renders
                            -- in creation order, so anything made after the
                            -- Delay steps lands underneath them
                            local wrapper_yaw_left_dmode_label = theme_controller.wrap(new_key('Delay mode ${»}', hash 'yaw_left_delay_mode'))

                            items.yaw_left_delay_mode_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_yaw_left_dmode_label()
                            )

                            theme_controller.push(items.yaw_left_delay_mode_label, wrapper_yaw_left_dmode_label)

                            items.yaw_left_delay_mode = config_system.push(
                                'Builder', hash 'yaw_left_delay_mode', menu.new(
                                    ui.new_combobox, 'AA', 'Anti-aimbot angles', new_key('\n Delay mode', hash 'yaw_left_delay_mode'), {
                                        'Steps',
                                        'Min / Max',
                                        'Fluctuate',
                                        'Experemental'
                                    }
                                )
                            )

                            items.yaw_left_delay = { }

                            for i = 1, 3 do
                                local hash_label = hash(string.format('yaw_left_label_%s', i))
                                local hash_delay = hash(string.format('yaw_left_delay_%s', i))

                                local wrapper_label = theme_controller.wrap(new_key('Delay ${•}', hash_label))

                                local min_delay = 1
                                local max_delay = 10

                                if i ~= 1 then
                                    min_delay = 0
                                end

                                local item_label = menu.new(
                                    ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_label()
                                )

                                local item_delay = config_system.push(
                                    'Builder', hash_delay, menu.new(
                                        ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Delay', hash_delay), min_delay, max_delay, min_delay, true, 't', 1, {
                                            [min_delay] = 'Off'
                                        }
                                    )
                                )

                                theme_controller.push(item_label, wrapper_label)

                                items.yaw_left_delay[i] = {
                                    label = item_label,
                                    delay = item_delay
                                }
                            end

                            local wrapper_yaw_left_dmin_label = theme_controller.wrap(new_key('Minimum Delay ${•}', hash 'yaw_left_delay_min'))

                            items.yaw_left_delay_min_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_yaw_left_dmin_label()
                            )

                            theme_controller.push(items.yaw_left_delay_min_label, wrapper_yaw_left_dmin_label)

                            items.yaw_left_delay_min = config_system.push(
                                'Builder', hash 'yaw_left_delay_min', menu.new(
                                    ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Minimum Delay', hash 'yaw_left_delay_min'), 0, 10, 0, true, 't', 1, {
                                        [0] = 'Off'
                                    }
                                )
                            )

                            local wrapper_yaw_left_dmax_label = theme_controller.wrap(new_key('Maximum Delay ${•}', hash 'yaw_left_delay_max'))

                            items.yaw_left_delay_max_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_yaw_left_dmax_label()
                            )

                            theme_controller.push(items.yaw_left_delay_max_label, wrapper_yaw_left_dmax_label)

                            items.yaw_left_delay_max = config_system.push(
                                'Builder', hash 'yaw_left_delay_max', menu.new(
                                    ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Maximum Delay', hash 'yaw_left_delay_max'), 0, 10, 0, true, 't', 1, {
                                        [0] = 'Off'
                                    }
                                )
                            )

                            items.yaw_left_delay_variability = config_system.push(
                                'Builder', hash 'yaw_left_delay_variability', menu.new(
                                    ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('Delay variability', hash 'yaw_left_delay_variability'), 0, 100, 0, true, '%'
                                )
                            )
                        end

                        local right_yaw do
                            local wrapper_yaw_right_offset_label = theme_controller.wrap(new_key('Offset ${•}', hash 'yaw_right_offset'))

                            items.yaw_right_offset_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_yaw_right_offset_label()
                            )

                            theme_controller.push(items.yaw_right_offset_label, wrapper_yaw_right_offset_label)

                            items.yaw_right_offset = config_system.push(
                                'Builder', hash 'yaw_right_offset', menu.new(
                                    ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Offset', hash 'yaw_right_offset'), -180, 180, 0, true, '°'
                                )
                            )

                            local wrapper_yaw_right_offset_2_label = theme_controller.wrap(new_key('Offset 2 ${•}', hash 'yaw_right_offset_2'))

                            items.yaw_right_offset_2_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_yaw_right_offset_2_label()
                            )

                            theme_controller.push(items.yaw_right_offset_2_label, wrapper_yaw_right_offset_2_label)

                            items.yaw_right_offset_2 = config_system.push(
                                'Builder', hash 'yaw_right_offset_2', menu.new(
                                    ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Offset 2', hash 'yaw_right_offset_2'), -180, 180, 0, true, '°'
                                )
                            )

                            local wrapper_yaw_right_random_label = theme_controller.wrap(new_key('Randomization ${•}', hash 'yaw_right_random'))

                            items.yaw_right_random_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_yaw_right_random_label()
                            )

                            theme_controller.push(items.yaw_right_random_label, wrapper_yaw_right_random_label)

                            items.yaw_right_random = config_system.push(
                                'Builder', hash 'yaw_right_random', menu.new(
                                    ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Randomization', hash 'yaw_right_random'), 0, 30, 0, true, '°'
                                )
                            )

                            local wrapper_yaw_right_dmode_label = theme_controller.wrap(new_key('Delay mode ${»}', hash 'yaw_right_delay_mode'))

                            items.yaw_right_delay_mode_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_yaw_right_dmode_label()
                            )

                            theme_controller.push(items.yaw_right_delay_mode_label, wrapper_yaw_right_dmode_label)

                            items.yaw_right_delay_mode = config_system.push(
                                'Builder', hash 'yaw_right_delay_mode', menu.new(
                                    ui.new_combobox, 'AA', 'Anti-aimbot angles', new_key('\n Delay mode', hash 'yaw_right_delay_mode'), {
                                        'Steps',
                                        'Min / Max',
                                        'Fluctuate',
                                        'Experemental'
                                    }
                                )
                            )

                            items.yaw_right_delay = { }

                            for i = 1, 3 do
                                local hash_label = hash(string.format('yaw_right_label_%s', i))
                                local hash_delay = hash(string.format('yaw_right_delay_%s', i))

                                local wrapper_label = theme_controller.wrap(new_key('Delay ${•}', hash_label))

                                local min_delay = 1
                                local max_delay = 10

                                if i ~= 1 then
                                    min_delay = 0
                                end

                                local item_label = menu.new(
                                    ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_label()
                                )

                                local item_delay = config_system.push(
                                    'Builder', hash_delay, menu.new(
                                        ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Delay', hash_delay), min_delay, max_delay, min_delay, true, 't', 1, {
                                            [min_delay] = 'Off'
                                        }
                                    )
                                )

                                theme_controller.push(item_label, wrapper_label)

                                items.yaw_right_delay[i] = {
                                    label = item_label,
                                    delay = item_delay
                                }
                            end

                            local wrapper_yaw_right_dmin_label = theme_controller.wrap(new_key('Minimum Delay ${•}', hash 'yaw_right_delay_min'))

                            items.yaw_right_delay_min_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_yaw_right_dmin_label()
                            )

                            theme_controller.push(items.yaw_right_delay_min_label, wrapper_yaw_right_dmin_label)

                            items.yaw_right_delay_min = config_system.push(
                                'Builder', hash 'yaw_right_delay_min', menu.new(
                                    ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Minimum Delay', hash 'yaw_right_delay_min'), 0, 10, 0, true, 't', 1, {
                                        [0] = 'Off'
                                    }
                                )
                            )

                            local wrapper_yaw_right_dmax_label = theme_controller.wrap(new_key('Maximum Delay ${•}', hash 'yaw_right_delay_max'))

                            items.yaw_right_delay_max_label = menu.new(
                                ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_yaw_right_dmax_label()
                            )

                            theme_controller.push(items.yaw_right_delay_max_label, wrapper_yaw_right_dmax_label)

                            items.yaw_right_delay_max = config_system.push(
                                'Builder', hash 'yaw_right_delay_max', menu.new(
                                    ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Maximum Delay', hash 'yaw_right_delay_max'), 0, 10, 0, true, 't', 1, {
                                        [0] = 'Off'
                                    }
                                )
                            )

                            items.yaw_right_delay_variability = config_system.push(
                                'Builder', hash 'yaw_right_delay_variability', menu.new(
                                    ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('Delay variability', hash 'yaw_right_delay_variability'), 0, 100, 0, true, '%'
                                )
                            )
                        end
                    end

                    items.separator = menu.new(
                        ui.new_label, 'AA', 'Anti-aimbot angles', new_key('\n Separator', hash 'yaw')
                    )

                    -- The whole Yaw jitter section lives in AA > Other, not in
                    -- Anti-aimbot angles. Every Builder control is created 11
                    -- times (once per AA condition), and past roughly 700
                    -- elements a gamesense groupbox stops passing clicks to
                    -- whatever was created last - which is the Feature block
                    -- (Freestanding, Edge Yaw, Safe Head, manual yaw keys).
                    -- This moves ~300 elements out as ONE self-contained
                    -- section with its own 'Yaw jitter' header, so nothing is
                    -- orphaned from its siblings. Do not relocate individual
                    -- controls out of a group to save room - move whole
                    -- sections or cut element count instead.
                    local yaw_jitter do
                        local jitter_option do
                            local wrapper_yaw_jitter_label = theme_controller.wrap(new_key('Yaw jitter ${»}', hash 'yaw_jitter'))

                            items.yaw_jitter_label = menu.new(
                                ui.new_label, 'AA', 'Other', wrapper_yaw_jitter_label()
                            )

                            theme_controller.push(items.yaw_jitter_label, wrapper_yaw_jitter_label)

                            items.yaw_jitter = config_system.push(
                                'Builder', hash 'yaw_jitter', menu.new(
                                    ui.new_combobox, 'AA', 'Other', new_key('\n Yaw jitter', hash 'yaw_jitter'), {
                                        'Off',
                                        'Offset',
                                        'Center',
                                        'Random',
                                        'Skitter',
                                        'X-way',
                                        'Sway',
                                        'Sequence',
                                        'Spin',
                                        'Spray'
                                    }
                                )
                            )
                        end

                        local jitter_x_yaw do
                            local wrapper_jitter_x_way_label = theme_controller.wrap(new_key('Mode ${»}', hash 'jitter_x_way'))

                            items.jitter_x_way_label = menu.new(
                                ui.new_label, 'AA', 'Other', wrapper_jitter_x_way_label()
                            )

                            theme_controller.push(items.jitter_x_way_label, wrapper_jitter_x_way_label)

                            items.jitter_x_way = config_system.push(
                                'Builder', hash 'jitter_x_way', menu.new(
                                    ui.new_combobox, 'AA', 'Other', new_key('\n Mode', hash 'jitter_x_way'), {
                                        'Auto',
                                        'Custom',
                                    }
                                )
                            )

                            local wrapper_x_way_ways_label = theme_controller.wrap(new_key('Ways ${•}', hash 'x_way_offset'))

                            items.x_way_ways_label = menu.new(
                                ui.new_label, 'AA', 'Other', wrapper_x_way_ways_label()
                            )

                            theme_controller.push(items.x_way_ways_label, wrapper_x_way_ways_label)

                            items.x_way_ways = config_system.push(
                                'Builder', hash 'x_way_ways', menu.new(
                                    ui.new_slider, 'AA', 'Other', new_key('\n Ways', hash 'x_way_offset'), 3, 5, 3, true, 'w'
                                )
                            )

                            local wrapper_x_way_offset_1_label = theme_controller.wrap(new_key('First Offset ${•}', hash 'x_way_offset'))

                            items.x_way_offset_1_label = menu.new(
                                ui.new_label, 'AA', 'Other', wrapper_x_way_offset_1_label()
                            )

                            theme_controller.push(items.x_way_offset_1_label, wrapper_x_way_offset_1_label)

                            items.x_way_offset_1 = config_system.push(
                                'Builder', hash 'x_way_offset_1', menu.new(
                                    ui.new_slider, 'AA', 'Other', new_key('\n Second Offset', hash 'x_way_offset'), -180, 180, 0, true, '°'
                                )
                            )

                            local wrapper_x_way_offset_2_label = theme_controller.wrap(new_key('Second Offset ${•}', hash 'x_way_offset'))

                            items.x_way_offset_2_label = menu.new(
                                ui.new_label, 'AA', 'Other', wrapper_x_way_offset_2_label()
                            )

                            theme_controller.push(items.x_way_offset_2_label, wrapper_x_way_offset_2_label)

                            items.x_way_offset_2 = config_system.push(
                                'Builder', hash 'x_way_offset_2', menu.new(
                                    ui.new_slider, 'AA', 'Other', new_key('\n First Offset', hash 'x_way_offset'), -180, 180, 0, true, '°'
                                )
                            )

                            local wrapper_x_way_offset_3_label = theme_controller.wrap(new_key('Third Offset ${•}', hash 'x_way_offset'))

                            items.x_way_offset_3_label = menu.new(
                                ui.new_label, 'AA', 'Other', wrapper_x_way_offset_3_label()
                            )

                            theme_controller.push(items.x_way_offset_3_label, wrapper_x_way_offset_3_label)

                            items.x_way_offset_3 = config_system.push(
                                'Builder', hash 'x_way_offset_3', menu.new(
                                    ui.new_slider, 'AA', 'Other', new_key('\n First Offset', hash 'x_way_offset'), -180, 180, 0, true, '°'
                                )
                            )

                            local wrapper_x_way_offset_4_label = theme_controller.wrap(new_key('Fourth offset ${•}', hash 'x_way_offset'))

                            items.x_way_offset_4_label = menu.new(
                                ui.new_label, 'AA', 'Other', wrapper_x_way_offset_4_label()
                            )

                            theme_controller.push(items.x_way_offset_4_label, wrapper_x_way_offset_4_label)

                            items.x_way_offset_4 = config_system.push(
                                'Builder', hash 'x_way_offset_4', menu.new(
                                    ui.new_slider, 'AA', 'Other', new_key('\n Fourth offset', hash 'x_way_offset'), -180, 180, 0, true, '°'
                                )
                            )

                            local wrapper_x_way_offset_5_label = theme_controller.wrap(new_key('Fifth offset ${•}', hash 'x_way_offset'))

                            items.x_way_offset_5_label = menu.new(
                                ui.new_label, 'AA', 'Other', wrapper_x_way_offset_5_label()
                            )

                            theme_controller.push(items.x_way_offset_5_label, wrapper_x_way_offset_5_label)

                            items.x_way_offset_5 = config_system.push(
                                'Builder', hash 'x_way_offset_5', menu.new(
                                    ui.new_slider, 'AA', 'Other', new_key('\n Fifth offset', hash 'x_way_offset'), -180, 180, 0, true, '°'
                                )
                            )

                        end

                        local jitter_offset do
                            local wrapper_jitter_offset_label = theme_controller.wrap(new_key('Offset ${•}', hash 'jitter_offset'))

                            items.jitter_offset_label = menu.new(
                                ui.new_label, 'AA', 'Other', wrapper_jitter_offset_label()
                            )

                            theme_controller.push(items.jitter_offset_label, wrapper_jitter_offset_label)

                            items.jitter_offset = config_system.push(
                                'Builder', hash 'jitter_offset', menu.new(
                                    ui.new_slider, 'AA', 'Other', new_key('\n Offset', hash 'jitter_offset'), -180, 180, 0, true, '°'
                                )
                            )

                        end

                        -- Antarctica's Spray uses its own 0..60 degree
                        -- amount, rather than an invisible clamp on Offset.
                        items.jitter_spray_amount = config_system.push(
                            'Builder', hash 'jitter_spray_amount', menu.new(
                                ui.new_slider, 'AA', 'Other', new_key('Spray amount', hash 'jitter_spray_amount'), 0, 60, 30, true, '°'
                            )
                        )

                        local jitter_random do
                            local wrapper_jitter_random_label = theme_controller.wrap(new_key('Randomization ${•}', hash 'jitter_random'))

                            items.jitter_random_label = menu.new(
                                ui.new_label, 'AA', 'Other', wrapper_jitter_random_label()
                            )

                            theme_controller.push(items.jitter_random_label, wrapper_jitter_random_label)

                            items.jitter_random = config_system.push(
                                'Builder', hash 'jitter_random', menu.new(
                                    ui.new_slider, 'AA', 'Other', new_key('\n Randomization', hash 'jitter_random'), 0, 100, 0, true, '%'
                                )
                            )
                        end

                        local sway_cycle do
                            local wrapper_sway_cycle_label = theme_controller.wrap(new_key('Cycle ${•}', hash 'sway_cycle'))

                            items.sway_cycle_label = menu.new(
                                ui.new_label, 'AA', 'Other', wrapper_sway_cycle_label()
                            )

                            theme_controller.push(items.sway_cycle_label, wrapper_sway_cycle_label)

                            items.sway_cycle = config_system.push(
                                'Builder', hash 'sway_cycle', menu.new(
                                    ui.new_slider, 'AA', 'Other', new_key('\n Cycle', hash 'sway_cycle'), 4, 64, 16, true, 't'
                                )
                            )
                        end

                        local jitter_delay do
                            local wrapper_jitter_delay_min_label = theme_controller.wrap(new_key('Minimum Delay ${•}', hash 'jitter_delay_min'))

                            items.jitter_delay_min_label = menu.new(
                                ui.new_label, 'AA', 'Other', wrapper_jitter_delay_min_label()
                            )

                            theme_controller.push(items.jitter_delay_min_label, wrapper_jitter_delay_min_label)

                            items.jitter_delay_min = config_system.push(
                                'Builder', hash 'jitter_delay_min', menu.new(
                                    ui.new_slider, 'AA', 'Other', new_key('\n Minimum Delay', hash 'jitter_delay_min'), 0, 10, 0, true, 't', 1, {
                                        [0] = 'Off'
                                    }
                                )
                            )

                            local wrapper_jitter_delay_max_label = theme_controller.wrap(new_key('Maximum Delay ${•}', hash 'jitter_delay_max'))

                            items.jitter_delay_max_label = menu.new(
                                ui.new_label, 'AA', 'Other', wrapper_jitter_delay_max_label()
                            )

                            theme_controller.push(items.jitter_delay_max_label, wrapper_jitter_delay_max_label)

                            items.jitter_delay_max = config_system.push(
                                'Builder', hash 'jitter_delay_max', menu.new(
                                    ui.new_slider, 'AA', 'Other', new_key('\n Maximum Delay', hash 'jitter_delay_max'), 0, 10, 0, true, 't', 1, {
                                        [0] = 'Off'
                                    }
                                )
                            )
                        end
                    end

                    items.separator2 = menu.new(
                        ui.new_label, 'AA', 'Other', new_key('\n Separator2', hash 'jitter')
                    )
                end

                local wrapper_body_yaw_label = theme_controller.wrap(new_key('Body yaw  ${»}', hash 'body_yaw'))

                items.body_yaw_label = menu.new(
                    ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_body_yaw_label()
                )

                theme_controller.push(items.body_yaw_label, wrapper_body_yaw_label)

                items.body_yaw = config_system.push(
                    'Builder', hash 'body_yaw', menu.new(
                        ui.new_combobox, 'AA', 'Anti-aimbot angles', new_key('\n Body yaw', hash 'body_yaw'), {
                            'Off',
                            'Opposite',
                            'Static',
                            'Jitter',
                            'Jitter Random'
                        }
                    )
                )

                local wrapper_body_yaw_offset_label = theme_controller.wrap(new_key('Offset ${•}', hash 'body_yaw_offset'))

                items.body_yaw_offset_label = menu.new(
                    ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_body_yaw_offset_label()
                )

                theme_controller.push(items.body_yaw_offset_label, wrapper_body_yaw_offset_label)


                items.body_yaw_offset = config_system.push(
                    'Builder', hash 'body_yaw_offset', menu.new(
                        ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Offset', hash 'body_yaw_offset'), -180, 180, 0, true, '°'
                    )
                )

                items.freestanding_body_yaw = config_system.push(
                    'Builder', hash 'freestanding_body_yaw', menu.new(
                        ui.new_checkbox, 'AA', 'Anti-aimbot angles', new_key(
                            'Freestanding body yaw', hash 'freestanding_body_yaw'
                        )
                    )
                )

                if state ~= 'Fakelag' then
                    local wrapper_delay_from_label = theme_controller.wrap(new_key('Delay ${•}', hash 'delay'))

                    items.delay_from_label = menu.new(
                        ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_delay_from_label()
                    )

                    theme_controller.push(items.delay_from_label, wrapper_delay_from_label)

                    items.delay_from = config_system.push(
                        'Builder', hash 'delay_from', menu.new(
                            ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Delay', hash 'delay'), 1, 11, 1, true, 't', 1, {
                                [1] = 'Off',
                                [11] = 'Random'
                            }
                        )
                    )

                    local wrapper_delay_to_label = theme_controller.wrap(new_key('Delay ${•}', hash 'delay_second'))

                    items.delay_to_label = menu.new(
                        ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_delay_to_label()
                    )

                    theme_controller.push(items.delay_to_label, wrapper_delay_to_label)

                    items.delay_to = config_system.push(
                        'Builder', hash 'delay_to', menu.new(
                            ui.new_slider, 'AA', 'Anti-aimbot angles', new_key('\n Delay', hash 'delay_second'), 0, 10, 0, true, 't', 1, {
                                [0] = 'Off',
                            }
                        )
                    )
                end

                return items
            end

            builder.phase_select = menu.new(ui.new_combobox, 'AA', 'Anti-aimbot angles',
                new_key('Phase', 'builder.phase_select'),
                {'1 phase', '2 phase', '3 phase', '4 phase', '5 phase', '6 phase'})
            builder.phase_active = menu.new(ui.new_checkbox, 'AA', 'Anti-aimbot angles',
                new_key('Enable phase', 'builder.phase_active_editor'))

            local function get_current_state()
                return string.format(
                    'State  \a%s~  ${%s}',
                    lock_clr(),
                    current_state
                )
            end

            local petarda = theme_controller.wrap(new_key(
                get_current_state(),
                'builder'
            ))

            builder.state_label = menu.new(
                ui.new_label, 'AA', 'Anti-aimbot angles', petarda()
            )

            theme_controller.push(builder.state_label, petarda)

            builder.state = menu.new(
                ui.new_combobox, 'AA', 'Anti-aimbot angles', new_key('\n State', 'builder'), conditions
            )

            for i = 1, #conditions do
                local state = conditions[i]

                local items = { }

                items.angles = create_builder_items(
                    state, nil
                )
                items.phase = {}
                items.phase.enabled = config_system.push('Builder', state .. ':phase_enabled', menu.new(
                    ui.new_checkbox, 'AA', 'Fake lag', new_key('Phase enable', state .. ':phase_enabled')))
                items.phase.duration = {}
                for number = 1, 6 do
                    items.phase.duration[number] = config_system.push('Builder', state .. ':phase_duration_' .. number, menu.new(
                        ui.new_slider, 'AA', 'Other', new_key('Phase ' .. number .. ' duration', state .. ':phase_duration_' .. number),
                        0, 24, 1, true, 't'))
                end

                if state ~= 'Fakelag' then
                    items.defensive = create_defensive_items(state)
                end

                builder[state] = items
            end

            -- One physical editor per condition; virtual controls hold the
            -- remaining phases, avoiding thousands of extra native UI items.
            do
                local profiles = {}
                -- Phase snapshots live only for this script session. They are
                -- still included in explicit Kamidere config import/export.
                local saved, saved_active = {}, {}
                local writing, native_loading = false, false
                local native_phase_slots = {}
                for _, state in ipairs(conditions) do
                    local ok, ref = pcall(ui.new_string, 'kamidere.phases.v1.' .. state, '')
                    if ok and ref ~= nil then native_phase_slots[state] = ref end
                end
                local function clone(v)
                    if type(v) ~= 'table' then return v end
                    local out = {}
                    for k,x in pairs(v) do out[k] = clone(x) end
                    return out
                end
                local function save_later() end
                local function chosen_phase()
                    return tonumber((builder.phase_select:get() or '1 phase'):match('^(%d)')) or 1
                end
                local function load_editor(profile, phase)
                    profile.edit = phase
                    writing = true
                    for path, item in pairs(profile.fields) do
                        local value = profile.values[phase][path]
                        if value ~= nil then pcall(item.set, item, clone(value)) end
                    end
                    writing = false
                end
                local function wrap(profile, tree, prefix, phase)
                    local copy = {}
                    for key, node in pairs(tree) do
                        local path = prefix == '' and tostring(key) or prefix .. '.' .. tostring(key)
                        if type(node) == 'table' and node.ref ~= nil then
                            if node.type == 'checkbox' or node.type == 'slider' or node.type == 'combobox' then
                                if path == 'enabled' then
                                    copy[key] = node -- state override stays shared
                                else
                                    local original = node
                                    profile.fields[path] = original
                                    if profile.values[1][path] == nil then profile.values[1][path] = clone(original:get()) end
                                    for i=2,6 do
                                        if profile.values[i][path] == nil then profile.values[i][path] = clone(profile.values[1][path]) end
                                    end
                                    copy[key] = {
                                        type = original.type,
                                        get = function() return clone(profile.values[phase][path]) end
                                    }
                                end
                            else copy[key] = node end
                        elseif type(node) == 'table' then
                            copy[key] = wrap(profile, node, path, phase)
                        else copy[key] = node end
                    end
                    return copy
                end
                for _,state in ipairs(conditions) do
                    local item = builder[state]
                    local stored = type(saved[state]) == 'table' and saved[state] or {}
                    local profile = {values={}, fields={}, views={}, active={}, edit=1, current=1, elapsed=0}
                    local stored_active = type(saved_active[state]) == 'table' and saved_active[state] or {}
                    for i=1,6 do
                        profile.values[i] = type(stored[i]) == 'table' and stored[i] or {}
                        profile.active[i] = type(stored_active[i]) == 'boolean' and stored_active[i] or false
                    end
                    local any_active = false
                    for i=1,6 do if profile.active[i] then any_active = true end end
                    if not any_active then profile.active[1] = true end
                    for i=1,6 do
                        local number = i
                        local virtual = {type='checkbox'}
                        function virtual:get() return profile.active[number] end
                        function virtual:set(value)
                            profile.active[number] = value == true
                            if builder[state] and builder.state:get() == state and chosen_phase() == number then
                                writing = true
                                builder.phase_active:set(profile.active[number])
                                writing = false
                            end
                            save_later()
                        end
                        config_system.push('Builder', state .. ':phase_on_' .. number, virtual)
                    end
                    -- On first use phase 1 is always the existing builder.
                    if not next(profile.values[1]) then profile.values[1] = {} end
                    profiles[state] = profile
                    item.phase._profile = profile
                    for i=1,6 do profile.views[i] = wrap(profile,item.angles,'',i) end
                    for path, control in pairs(profile.fields) do
                        local original = control
                        local key = path
                        original._phase_read_base = function() return clone(profile.values[1][key]) end
                        original._phase_import_base = function(value)
                            profile.values[1][key] = clone(value)
                            if profile.edit == 1 then
                                writing = true; pcall(original.set,original,clone(value)); writing = false
                            end
                            save_later()
                        end
                        original:set_callback(function(item_changed)
                            if writing or native_loading then return end
                            profile.values[profile.edit][key] = clone(item_changed:get())
                            save_later()
                        end)
                        for phase=2,6 do
                            local number = phase
                            local virtual = {type=original.type}
                            function virtual:get() return clone(profile.values[number][key]) end
                            function virtual:set(value)
                                profile.values[number][key] = clone(value)
                                if profile.edit == number then
                                    writing = true; pcall(original.set,original,clone(value)); writing = false
                                end
                                save_later()
                            end
                            config_system.push('Builder', state .. ':phase_' .. number .. ':' .. key, virtual)
                        end
                    end
                    item.phase.enabled:set_callback(function()
                        if native_loading then return end
                        if builder.state:get() == state then
                            load_editor(profile,item.phase.enabled:get() and chosen_phase() or 1)
                        end
                    end)
                    load_editor(profile, 1)
                end
                local function refresh_editor()
                    if native_loading then return end
                    local item = builder[builder.state:get()]
                    if item and item.phase then
                        local profile = item.phase._profile
                        load_editor(profile, item.phase.enabled:get() and chosen_phase() or 1)
                        writing = true
                        builder.phase_active:set(profile.active[chosen_phase()] == true)
                        writing = false
                    end
                end
                builder.phase_active:set_callback(function(control)
                    if writing or native_loading then return end
                    local item = builder[builder.state:get()]
                    if not item or not item.phase then return end
                    local profile, number = item.phase._profile, chosen_phase()
                    local enabled = control:get()
                    if not enabled then
                        local other = false
                        for i=1,6 do if i ~= number and profile.active[i] then other = true end end
                        if not other then
                            writing = true
                            control:set(true)
                            writing = false
                            return
                        end
                    end
                    profile.active[number] = enabled
                    save_later()
                end)
                builder.state:set_callback(refresh_editor)
                builder.phase_select:set_callback(refresh_editor)
                phase_manager.set_command = function(cmd) phase_manager.command = cmd end
                phase_manager.angles = function(items)
                    if not items or not items.phase then return items and items.angles end
                    local phase, profile = items.phase, items.phase._profile
                    if not phase.enabled:get() then
                        profile.current, profile.elapsed = 1,0
                        return profile.views[1]
                    end
                    local function active(index) return profile.active[index] == true end
                    local any_active = false
                    for i=1,6 do if active(i) then any_active=true; break end end
                    if not any_active then profile.active[1]=true; save_later() end
                    local current = profile.current or 1
                    if not active(current) then
                        for i=1,6 do if active(i) then current=i; break end end
                        profile.elapsed = 0
                    end
                    local cmd=phase_manager.command
                    local command_id = cmd and (cmd.command_number or globals.tickcount())
                    if cmd and command_id == profile.last_command and profile.output then
                        return profile.views[profile.output]
                    end
                    profile.output = current
                    if cmd then
                        profile.last_command = command_id
                        if (cmd.chokedcommands or 0) == 0 then
                            profile.elapsed = (profile.elapsed or 0) + 1
                            if profile.elapsed >= math.max(1,phase.duration[current]:get()) then
                                profile.elapsed=0
                                for i=1,6 do
                                    local next_phase=(current+i-1)%6+1
                                    if active(next_phase) then current=next_phase; break end
                                end
                            end
                        end
                    end
                    profile.current=current
                    return profile.views[profile.output]
                end
                -- A hidden native string per condition belongs to the Skeet
                -- config itself, not to a global database or another profile.
                local function read_native_phases(reset_if_absent)
                    for state, profile in pairs(profiles) do
                        local slot = native_phase_slots[state]
                        local raw = slot and ui.get(slot) or ''
                        local ok, data = false, nil
                        if type(raw) == 'string' and raw ~= '' then
                            ok, data = pcall(json.parse, raw)
                        end
                        if ok and type(data) == 'table' and data.version == 1
                            and type(data.values) == 'table' and type(data.active) == 'table' then
                            local any = false
                            for i=1,6 do
                                local values = type(data.values[i]) == 'table' and data.values[i] or {}
                                for path, item in pairs(profile.fields) do
                                    local v = values[path]
                                    if (item.type == 'checkbox' and type(v) == 'boolean')
                                        or (item.type == 'slider' and type(v) == 'number' and v == v and math.abs(v) < 1000000)
                                        or (item.type == 'combobox' and type(v) == 'string') then
                                        profile.values[i][path] = clone(v)
                                    end
                                end
                                profile.active[i] = data.active[i] == true
                                any = any or profile.active[i]
                            end
                            if not any then profile.active[1] = true end
                        elseif reset_if_absent then
                            -- Older native configs have no phase payload. Their
                            -- ordinary native controls become phase 1 and defaults
                            -- for other phases, rather than leaking the prior cfg.
                            for path, item in pairs(profile.fields) do
                                local value = clone(item:get())
                                for i=1,6 do profile.values[i][path] = clone(value) end
                            end
                            for i=1,6 do profile.active[i] = i == 1 end
                        end
                        profile.current, profile.elapsed, profile.last_command, profile.output = 1, 0, nil, nil
                    end
                end
                local native_save_edits = {}
                local function save_native_phases()
                    native_save_edits = {}
                    for state, profile in pairs(profiles) do
                        native_save_edits[state] = profile.edit
                        local slot = native_phase_slots[state]
                        if slot then
                            local ok, data = pcall(json.stringify, {
                                version=1, values=profile.values, active=profile.active
                            })
                            if ok then pcall(ui.set, slot, data) end
                        end
                        -- Native physical controls store phase 1 for old configs.
                        load_editor(profile, 1)
                    end
                end
                client.set_event_callback('pre_config_save', save_native_phases)
                client.set_event_callback('post_config_save', function()
                    for state, profile in pairs(profiles) do
                        load_editor(profile, native_save_edits[state] or 1)
                    end
                    native_save_edits = {}
                    refresh_editor()
                end)
                client.set_event_callback('pre_config_load', function()
                    native_loading = true
                    for _, slot in pairs(native_phase_slots) do pcall(ui.set, slot, '') end
                end)
                client.set_event_callback('post_config_load', function()
                    read_native_phases(true)
                    native_loading = false
                    for state, profile in pairs(profiles) do
                        local item = builder[state]
                        load_editor(profile, item.phase.enabled:get() and chosen_phase() or 1)
                    end
                    refresh_editor()
                end)
                read_native_phases(false)
                refresh_editor()
                -- Leave the native controls on the base builder, not whichever
                -- temporary phase happened to be open when the script unloaded.
                client.set_event_callback('shutdown', function()
                    for _, profile in pairs(profiles) do load_editor(profile, 1) end
                end)
            end

            local callbacks do
                local function get_current_state_clr()
                    return string.format(
                        'State  \a%s~\a%s  %s',
                        lock_clr(),
                        reference.get_color(true),
                        current_state
                    )
                end

                local function on_element_update(items)
                    local value = items:get()

                    current_state = value

                    builder.state_label:set(get_current_state_clr())
                end

                builder.state:set_callback(on_element_update, true)
            end
        end

        local features = { } do
            antiaim.features = features

            local HOTKEY_MODE = {
                [0] = 'Always on',
                [1] = 'On hotkey',
                [2] = 'Toggle',
                [3] = 'Off hotkey'
            }

            local function get_hotkey_value(_, mode, key)
                return HOTKEY_MODE[mode], key or 0
            end

            local avoid_backstab = { } do
                features.avoid_backstab = avoid_backstab

                avoid_backstab.checkbox = config_system.push(
                    'Features', 'avoid_backstab.enabled', menu.new(
                        ui.new_checkbox, 'AA', 'Fake lag', new_key('Avoid backstab', 'avoid_backstab')
                    )
                )

                avoid_backstab.distance = config_system.push(
                    'Features', 'avoid_backstab.distance', menu.new(
                        ui.new_slider, 'AA', 'Fake lag', new_key('\n Distance', 'avoid_backstab'), 150, 320, 240, true, 'u'
                    )
                )

                avoid_backstab.separator = menu.new(
                    ui.new_label, 'AA', 'Fake lag', new_key('\n Separator', 'avoid_backstab')
                )
            end

            features.vanish = config_system.push(
                'Rage', 'warmup_round_end.select', menu.new(
                    ui.new_multiselect, 'AA', 'Fake Lag', new_key('Vanish Mode', 'warmup_round_end'), {"On Warmup", "No Enemies"}
                )
            )

            features.vanish_pitch = config_system.push(
                'Rage', 'warmup_round_end.pitch', menu.new(
                    ui.new_combobox, 'AA', 'Fake Lag', new_key('\n Pitch', 'warmup_round_end'), {'Up', 'Zero', 'Down'}
                )
            )

            features.vanish_speed = config_system.push(
                'Rage', 'warmup_round_end.speed', menu.new(
                    ui.new_slider, 'AA', 'Fake Lag', new_key('\n Spin speed', 'warmup_round_end'), 0, 3000, 300, true, '°/s'
                )
            )

            local manual_yaw = { } do
                features.manual_yaw = manual_yaw

                manual_yaw.checkbox = config_system.push(
                    'Features', 'manual_yaw.checkbox', menu.new(
                        ui.new_checkbox, 'AA', 'Anti-aimbot angles', new_key('Manual Yaw', 'manual_yaw')
                    )
                )

                manual_yaw.options = config_system.push(
                    'Features', 'manual_yaw.options', menu.new(
                        ui.new_multiselect, 'AA', 'Anti-aimbot angles', new_key('\n Options', 'manual_yaw'), {
                            'Disable yaw modifiers',
                            'Freestanding body',
                            'Spam manuals'
                        }
                    )
                )

                local wrapper_forward_label = theme_controller.wrap(new_key('Forward  ${}', 'manual_yaw'))

                manual_yaw.forward_label = menu.new(
                    ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_forward_label()
                )

                theme_controller.push(manual_yaw.forward_label, wrapper_forward_label)

                manual_yaw.forward = config_system.push(
                    'Features', 'manual_yaw.forward', menu.new(
                        ui.new_hotkey, 'AA', 'Anti-aimbot angles', new_key('Forward', 'manual_yaw'), true
                    )
                )

                local wrapper_left_label = theme_controller.wrap(new_key('Left  ${}', 'manual_yaw'))

                manual_yaw.left_label = menu.new(
                    ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_left_label()
                )

                theme_controller.push(manual_yaw.left_label, wrapper_left_label)

                manual_yaw.left = config_system.push(
                    'Features', 'manual_yaw.left', menu.new(
                        ui.new_hotkey, 'AA', 'Anti-aimbot angles', new_key('Left', 'manual_yaw'), true
                    )
                )

                manual_yaw.left:set 'On hotkey'

                local wrapper_right_label = theme_controller.wrap(new_key('Right  ${}', 'manual_yaw'))

                manual_yaw.right_label = menu.new(
                    ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_right_label()
                )

                theme_controller.push(manual_yaw.right_label, wrapper_right_label)

                manual_yaw.right = config_system.push(
                    'Features', 'manual_yaw.right', menu.new(
                        ui.new_hotkey, 'AA', 'Anti-aimbot angles', new_key('Right', 'manual_yaw'), true
                    )
                )

                manual_yaw.right:set 'On hotkey'

                local wrapper_reset_label = theme_controller.wrap(new_key('Reset  ${}', 'manual_yaw'))

                manual_yaw.reset_label = menu.new(
                    ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_reset_label()
                )

                theme_controller.push(manual_yaw.reset_label, wrapper_reset_label)

                manual_yaw.reset = config_system.push(
                    'Features', 'manual_yaw.reset', menu.new(
                        ui.new_hotkey, 'AA', 'Anti-aimbot angles', new_key('Reset', 'manual_yaw'), true
                    )
                )

                manual_yaw.separator = menu.new(
                    ui.new_label, 'AA', 'Anti-aimbot angles', new_key('\n Separator', 'manual_yaw')
                )

                manual_yaw.reset:set 'On hotkey'

                manual_yaw.left:set 'Toggle'
                manual_yaw.right:set 'Toggle'
                manual_yaw.forward:set 'Toggle'
            end

            local freestanding = { } do
                features.freestanding = freestanding

                freestanding.checkbox = config_system.push(
                    'Features', 'freestanding.checkbox', menu.new(
                        ui.new_checkbox, 'AA', 'Anti-aimbot angles', new_key('Freestanding', 'freestanding')
                    )
                )

                freestanding.hotkey = config_system.push(
                    'Features', 'freestanding.hotkey', menu.new(
                        ui.new_hotkey, 'AA', 'Anti-aimbot angles', new_key('Hotkey', 'freestanding'), true
                    )
                )

                freestanding.disablers = config_system.push(
                    'Features', 'freestanding.disablers', menu.new(
                        ui.new_multiselect, 'AA', 'Anti-aimbot angles', new_key('\n Disablers', 'freestanding'), {
                            'Standing',
                            'Moving',
                            'Slow Walk',
                            'Crouching',
                            'Air'
                        }
                    )
                )

                freestanding.separator = menu.new(
                    ui.new_label, 'AA', 'Anti-aimbot angles', new_key('\n Separator', 'freestanding')
                )
            end

            local edge_yaw = { } do
                features.edge_yaw = edge_yaw

                edge_yaw.checkbox = config_system.push(
                    'Features', 'edge_yaw.checkbox', menu.new(
                        ui.new_checkbox, 'AA', 'Anti-aimbot angles', new_key('Edge Yaw', 'edge_yaw')
                    )
                )

                edge_yaw.hotkey = config_system.push(
                    'Features', 'edge_yaw.hotkey', menu.new(
                        ui.new_hotkey, 'AA', 'Anti-aimbot angles', new_key('Hotkey', 'edge_yaw'), true
                    )
                )

                edge_yaw.disablers = config_system.push(
                    'Features', 'edge_yaw.disablers', menu.new(
                        ui.new_multiselect, 'AA', 'Anti-aimbot angles', new_key('\n Disablers', 'edge_yaw'), {
                            'Standing',
                            'Moving',
                            'Slow Walk',
                            'Crouching',
                            'Air'
                        }
                    )
                )

                edge_yaw.separator = menu.new(
                    ui.new_label, 'AA', 'Anti-aimbot angles', new_key('\n Separator', 'edge_yaw')
                )
            end

            local break_lc_triggers = { } do
                features.break_lc_triggers = break_lc_triggers

                break_lc_triggers.checkbox = config_system.push(
                    'Features', 'break_lc_triggers.checkbox', menu.new(
                        ui.new_checkbox, 'AA', 'Anti-aimbot angles', 'Break LC triggers'
                    )
                )

                break_lc_triggers.states = config_system.push(
                    'Features', 'break_lc_triggers.states', menu.new(
                        ui.new_multiselect, 'AA', 'Anti-aimbot angles', new_key('\n States', 'force_break_lc_triggers'), {
                            'Flashed',
                            'Reloading',
                            'Taking damage'
                        }
                    )
                )

                break_lc_triggers.separator = menu.new(
                    ui.new_label, 'AA', 'Anti-aimbot angles', new_key('\n Separator', 'force_break_lc_triggers')
                )

                lock_unselection(break_lc_triggers.states)
            end

            local safe_head = { } do
                features.safe_head = safe_head

                safe_head.checkbox = config_system.push(
                    'Features', 'safe_head.checkbox', menu.new(
                        ui.new_checkbox, 'AA', 'Anti-aimbot angles', new_key('Safe Head', 'safe_head')
                    )
                )

                safe_head.conditions = config_system.push(
                    'Features', 'safe_head.conditions', menu.new(
                        ui.new_multiselect, 'AA', 'Anti-aimbot angles', new_key('\n Conditions', 'safe_head'), {
                            'Standing',
                            'Crouch',
                            'Air crouch',
                            'Air crouch knife',
                            'Air crouch taser',
                            'Distance'
                        }
                    )
                )

                local wrapper_options_label = theme_controller.wrap(new_key('Options  ${~}', 'manual_yaw'))

                safe_head.options_label = menu.new(
                    ui.new_label, 'AA', 'Anti-aimbot angles', wrapper_options_label()
                )

                theme_controller.push(safe_head.options_label, wrapper_options_label)

                safe_head.options = config_system.push(
                    'Features', 'safe_head.options', menu.new(
                        ui.new_multiselect, 'AA', 'Anti-aimbot angles', new_key('\n Options', 'safe_head'), {'E Spam while active'}
                    )
                )
            end

            local fakelag = { } do
                features.fakelag = fakelag

                fakelag.checkbox = config_system.push(
                    'Features', 'fakelag.checkbox', menu.new(
                        ui.new_checkbox, 'AA', 'Other', new_key('Fake lag', 'fakelag')
                    )
                )

                fakelag.hotkey = config_system.push(
                    'Features', 'fakelag.hotkey', menu.new(
                        ui.new_hotkey, 'AA', 'Other', new_key('Hotkey', 'fakelag'), true
                    )
                )

                fakelag.type = config_system.push(
                    'Features', 'fakelag.type', menu.new(
                        ui.new_combobox, 'AA', 'Other', new_key('\n Type', 'fakelag'), {
                            'Dynamic',
                            'Maximum',
                            'Fluctuate'
                        }
                    )
                )

                local wrapper_variance_label = theme_controller.wrap(new_key('Variance ${•}', 'fakelag'))

                    fakelag.variance_label = menu.new(
                        ui.new_label, 'AA', 'Other', wrapper_variance_label()
                    )

                theme_controller.push(fakelag.variance_label, wrapper_variance_label)

                fakelag.variance = config_system.push(
                    'Features', 'fakelag.variance', menu.new(
                        ui.new_slider, 'AA', 'Other', new_key('\n Variance', 'fakelag'), 0, 100, 0, true, '%'
                    )
                )

                local wrapper_limit_label = theme_controller.wrap(new_key('Limit ${•}', 'fakelag'))

                    fakelag.limit_label = menu.new(
                        ui.new_label, 'AA', 'Other', wrapper_limit_label()
                    )

                theme_controller.push(fakelag.limit_label, wrapper_limit_label)

                fakelag.limit = config_system.push(
                    'Features', 'fakelag.limit', menu.new(
                        ui.new_slider, 'AA', 'Other', new_key('\n Limit', 'fakelag'), 1, 15, 1, true, 't'
                    )
                )

                fakelag.separator = menu.new(
                    ui.new_label, 'AA', 'Other', new_key('\n Separator', 'fakelag')
                )

                fakelag.checkbox:set(ui.get(reference.antiaim.fake_lag.enabled[1]))
                fakelag.hotkey:set(get_hotkey_value(ui.get(reference.antiaim.fake_lag.enabled[2])))

                fakelag.type:set(ui.get(reference.antiaim.fake_lag.amount))

                fakelag.variance:set(ui.get(reference.antiaim.fake_lag.variance))
                fakelag.limit:set(ui.get(reference.antiaim.fake_lag.limit))
            end

            local slow_motion = { } do
                features.slow_motion = slow_motion

                slow_motion.checkbox = config_system.push(
                    'Features', 'slow_motion.checkbox', menu.new(
                        ui.new_checkbox, 'AA', 'Other', new_key('Slow Motion', 'slow_motion')
                    )
                )

                slow_motion.hotkey = config_system.push(
                    'Features', 'slow_motion.hotkey', menu.new(
                        ui.new_hotkey, 'AA', 'Other', new_key('Hotkey', 'slow_motion'), true
                    )
                )

                slow_motion.checkbox:set(ui.get(reference.antiaim.other.slow_motion[1]))
                slow_motion.hotkey:set(get_hotkey_value(ui.get(reference.antiaim.other.slow_motion[2])))
            end

            local osaa = { } do
                features.osaa = osaa

                osaa.checkbox = config_system.push(
                    'Features', 'osaa.checkbox', menu.new(
                        ui.new_checkbox, 'AA', 'Other', new_key('\aB6B665FFOn shot anti-aim', 'osaa')
                    )
                )

                osaa.hotkey = config_system.push(
                    'Features', 'osaa.hotkey', menu.new(
                        ui.new_hotkey, 'AA', 'Other', new_key('Hotkey', 'osaa'), true
                    )
                )

                osaa.checkbox:set(ui.get(reference.antiaim.other.on_shot_antiaim[1]))
                osaa.hotkey:set(get_hotkey_value(ui.get(reference.antiaim.other.on_shot_antiaim[2])))
            end

            local fake_peek = { } do
                features.fake_peek = fake_peek

                fake_peek.checkbox = config_system.push(
                    'Features', 'fake_peek.checkbox', menu.new(
                        ui.new_checkbox, 'AA', 'Other', new_key('\aB6B665FFFake peek', 'fake_peek')
                    )
                )

                fake_peek.hotkey = config_system.push(
                    'Features', 'fake_peek.hotkey', menu.new(
                        ui.new_hotkey, 'AA', 'Other', new_key('Hotkey', 'fake_peek'), true
                    )
                )

                fake_peek.checkbox:set(ui.get(reference.antiaim.other.fake_peek[1]))
                fake_peek.hotkey:set(get_hotkey_value(ui.get(reference.antiaim.other.fake_peek[2])))
            end

        end
    end

    local scene do
        local function set_antiaimbot_display(value)
            local items = reference.antiaim.angles

            local pitch_value = ui.get(items.pitch[1])
            local yaw_value = ui.get(items.yaw[1])
            local body_yaw_value = ui.get(items.body_yaw[1])

            local force = not value

            ui.set_visible(items.enabled, value)
            ui.set_visible(items.pitch[1], value)

            if pitch_value == 'Custom' or force then
                ui.set_visible(items.pitch[2], value)
            end

            ui.set_visible(items.yaw_base, value)
            ui.set_visible(items.yaw[1], value)

            if yaw_value ~= 'Off' or force then
                local yaw_jitter_value = ui.get(items.yaw_jitter[1])

                ui.set_visible(items.yaw[2], value)
                ui.set_visible(items.yaw_jitter[1], value)

                if yaw_jitter_value ~= 'Off' or force then
                    ui.set_visible(items.yaw_jitter[2], value)
                end
            end

            ui.set_visible(items.body_yaw[1], value)

            if body_yaw_value ~= 'Off' or force then
                if body_yaw_value ~= 'Opposite' or force then
                    ui.set_visible(items.body_yaw[2], value)
                end

                ui.set_visible(items.freestanding_body_yaw, value)
            end

            ui.set_visible(items.edge_yaw, value)

            ui.set_visible(items.freestanding[1], value)
            ui.set_visible(items.freestanding[2], value)

            ui.set_visible(items.roll, value)
        end

        local function set_fakelag_display(value)
            local items = reference.antiaim.fake_lag

            ui.set_visible(items.enabled[1], value)
            ui.set_visible(items.enabled[2], value)

            ui.set_visible(items.amount, value)
            ui.set_visible(items.limit, value)
            ui.set_visible(items.variance, value)
        end

        local function set_other_display(value)
            local items = reference.antiaim.other

            ui.set_visible(items.slow_motion[1], value)
            ui.set_visible(items.slow_motion[2], value)

            ui.set_visible(items.leg_movement, value)

            ui.set_visible(items.on_shot_antiaim[1], value)
            ui.set_visible(items.on_shot_antiaim[2], value)

            ui.set_visible(items.fake_peek[1], value)
            ui.set_visible(items.fake_peek[2], value)
        end

        local function update_builder_items(items)
            local angles = items.angles
            local defensive = items.defensive

            if angles ~= nil and angles.enabled ~= nil then
                menu_logic.set(angles.enabled, true)
                if not angles.enabled:get() then return end
            end
            local phase_hidden = items.phase and items.phase.enabled:get()
                and not items.phase._profile.active[tonumber((antiaim.builder.phase_select:get() or '1 phase'):match('^(%d)')) or 1]
            if angles ~= nil and not phase_hidden then
                if angles.bomb_e_fix ~= nil then
                    menu_logic.set(angles.bomb_e_fix, true)
                end

                if angles.pitch_type ~= nil then
                    menu_logic.set(angles.pitch_type, true)
                end

                if angles.yaw_type_label ~= nil then
                    menu_logic.set(angles.yaw_base_label, true)
                end

                if angles.yaw_type ~= nil then
                    menu_logic.set(angles.yaw_base, true)
                    menu_logic.set(angles.yaw_type_label, true)
                    menu_logic.set(angles.yaw_type, true)

                    if angles.yaw_type:get() == '180' then
                        menu_logic.set(angles.yaw_180_offset_label, true)
                        menu_logic.set(angles.yaw_180_offset, true)
                        menu_logic.set(angles.yaw_random_label, true)
                        menu_logic.set(angles.yaw_random, true)
                        menu_logic.set(angles.separator, true)
                    end

                    local is_double_lr = angles.yaw_type:get() == 'Double L/R'

                    if angles.yaw_type:get() == 'Left / Right' or is_double_lr then
                        menu_logic.set(angles.separator, true)
                        menu_logic.set(angles.yaw_side_label, true)
                        menu_logic.set(angles.yaw_side, true)

                        if angles.yaw_side:get() == 'Left' then
                            menu_logic.set(angles.yaw_left_offset_label, true)
                            menu_logic.set(angles.yaw_left_offset, true)

                            if is_double_lr then
                                menu_logic.set(angles.yaw_left_offset_2_label, true)
                                menu_logic.set(angles.yaw_left_offset_2, true)
                            end

                            menu_logic.set(angles.yaw_left_random_label, true)
                            menu_logic.set(angles.yaw_left_random, true)

                            menu_logic.set(angles.yaw_left_delay_mode_label, true)
                            menu_logic.set(angles.yaw_left_delay_mode, true)

                            if angles.yaw_left_delay_mode:get() ~= 'Steps' then
                                menu_logic.set(angles.yaw_left_delay_min_label, true)
                                menu_logic.set(angles.yaw_left_delay_min, true)

                                menu_logic.set(angles.yaw_left_delay_max_label, true)
                                menu_logic.set(angles.yaw_left_delay_max, true)
                                if angles.yaw_left_delay_mode:get() == 'Experemental' then
                                    menu_logic.set(angles.yaw_left_delay_variability, true)
                                end
                            else
                                for i = 1, 3 do
                                    local list = angles.yaw_left_delay[i]

                                    if list == nil then
                                        break
                                    end

                                    menu_logic.set(list.label, true)
                                    menu_logic.set(list.delay, true)

                                    local min_value = (i == 1) and 1 or 0

                                    if list.delay:get() <= min_value then
                                        break
                                    end
                                end
                            end
                        end

                        if angles.yaw_side:get() == 'Right' then
                            menu_logic.set(angles.yaw_right_offset_label, true)
                            menu_logic.set(angles.yaw_right_offset, true)

                            if is_double_lr then
                                menu_logic.set(angles.yaw_right_offset_2_label, true)
                                menu_logic.set(angles.yaw_right_offset_2, true)
                            end

                            menu_logic.set(angles.yaw_right_random_label, true)
                            menu_logic.set(angles.yaw_right_random, true)

                            menu_logic.set(angles.yaw_right_delay_mode_label, true)
                            menu_logic.set(angles.yaw_right_delay_mode, true)

                            if angles.yaw_right_delay_mode:get() ~= 'Steps' then
                                menu_logic.set(angles.yaw_right_delay_min_label, true)
                                menu_logic.set(angles.yaw_right_delay_min, true)

                                menu_logic.set(angles.yaw_right_delay_max_label, true)
                                menu_logic.set(angles.yaw_right_delay_max, true)
                                if angles.yaw_right_delay_mode:get() == 'Experemental' then
                                    menu_logic.set(angles.yaw_right_delay_variability, true)
                                end
                            else
                                for i = 1, 3 do
                                    local list = angles.yaw_right_delay[i]

                                    if list == nil then
                                        break
                                    end

                                    menu_logic.set(list.label, true)
                                    menu_logic.set(list.delay, true)

                                    local min_value = (i == 1) and 1 or 0

                                    if list.delay:get() <= min_value then
                                        break
                                    end
                                end
                            end
                        end
                    end
                end

                if angles.yaw_jitter ~= nil then
                    menu_logic.set(angles.yaw_jitter_label, true)
                    menu_logic.set(angles.yaw_jitter, true)

                    local jitter_mode = angles.yaw_jitter:get()
                    if jitter_mode ~= 'Off' then
                        if jitter_mode == 'Spray' then
                            menu_logic.set(angles.jitter_spray_amount, true)
                        else
                            menu_logic.set(angles.jitter_offset_label, true)
                            menu_logic.set(angles.jitter_offset, true)
                        end
                        menu_logic.set(angles.jitter_random_label, true)
                        menu_logic.set(angles.jitter_random, true)

                        if jitter_mode ~= 'Random' and jitter_mode ~= 'Sway'
                            and jitter_mode ~= 'Spin' and jitter_mode ~= 'Spray' then
                            menu_logic.set(angles.jitter_delay_min_label, true)
                            menu_logic.set(angles.jitter_delay_min, true)
                            menu_logic.set(angles.jitter_delay_max_label, true)
                            menu_logic.set(angles.jitter_delay_max, true)
                        end
                        menu_logic.set(angles.separator2, true)
                    end

                    if jitter_mode == 'X-way' then
                        menu_logic.set(angles.jitter_x_way_label, true)
                        menu_logic.set(angles.jitter_x_way, true)
                        menu_logic.set(angles.x_way_ways_label, true)
                        menu_logic.set(angles.x_way_ways, true)

                        if angles.jitter_x_way:get() == 'Custom' then
                            local count = angles.x_way_ways:get()
                            for i = 1, count do
                                menu_logic.set(angles['x_way_offset_' .. i .. '_label'], true)
                                menu_logic.set(angles['x_way_offset_' .. i], true)
                            end
                        end
                    end

                    if jitter_mode == 'Sway' or jitter_mode == 'Spin' then
                        menu_logic.set(angles.sway_cycle_label, true)
                        menu_logic.set(angles.sway_cycle, true)
                    end
                end

                if angles.body_yaw ~= nil then
                    menu_logic.set(angles.body_yaw_label, true)
                    menu_logic.set(angles.body_yaw, true)

                    if angles.body_yaw:get() ~= 'Off' then
                        if angles.body_yaw:get() ~= 'Opposite' then
                            menu_logic.set(angles.body_yaw_offset_label, true)
                            menu_logic.set(angles.body_yaw_offset, true)
                        end

                        local is_jitter = (
                            angles.body_yaw:get() == 'Jitter'
                            or angles.body_yaw:get() == 'Jitter Random'
                        )

                        if is_jitter then
                            menu_logic.set(angles.delay_from_label, true)
                            menu_logic.set(angles.delay_from, true)

                            if angles.delay_from:get() > 1 and angles.delay_from:get() ~= 11 then
                                menu_logic.set(angles.delay_to_label, true)
                                menu_logic.set(angles.delay_to, true)
                            end
                        else
                            menu_logic.set(angles.freestanding_body_yaw, true)
                        end
                    end
                end
            end

            if defensive ~= nil then
                if defensive.force_defensive ~= nil then
                    menu_logic.set(defensive.force_defensive, true)
                end

                menu_logic.set(defensive.enabled, true)

                if defensive.enabled:get() then
                    menu_logic.set(defensive.type, true)

                    -- Flick Legit inherits the state pitch by design (it has
                    -- to LOOK like the normal AA), so pitch controls hide
                    local show_pitch = defensive.type:get() ~= 'Flick Legit'

                    if show_pitch then
                        menu_logic.set(defensive.pitch_label, true)
                        menu_logic.set(defensive.pitch, true)
                    end

                    if show_pitch and defensive.pitch:get() ~= 'Off' then
                        local pitch = defensive.pitch:get()
                        if pitch ~= 'Up' and pitch ~= 'Down' and pitch ~= 'Minimal' then
                            menu_logic.set(defensive.pitch_offset_1, true)
                            if pitch == 'Static' then
                                menu_logic.set(defensive.pitch_offset_label, true)
                            else
                                menu_logic.set(defensive.pitch_label_1, true)
                                menu_logic.set(defensive.pitch_label_2, true)
                                menu_logic.set(defensive.pitch_offset_2, true)
                            end
                        end
                        if pitch == 'Switch' then
                            menu_logic.set(defensive.pitch_offset_delay_label, true)
                            menu_logic.set(defensive.pitch_offset_delay, true)
                        elseif pitch == 'Spin' then
                            menu_logic.set(defensive.pitch_offset_speed_label, true)
                            menu_logic.set(defensive.pitch_offset_speed, true)
                        elseif pitch == 'Sway' or pitch == 'Pendulum'
                            or pitch == 'Edge sweep' or pitch == 'Distortion' then
                            menu_logic.set(defensive.pitch_mode_speed, true)
                        end
                        if pitch == 'Distortion' or pitch == 'Adaptive' then
                            menu_logic.set(defensive.pitch_randomization, true)
                        end
                    end

                    if defensive.type:get() == 'Flick' then
                        menu_logic.set(defensive.yaw_offset_flick, true)
                        menu_logic.set(defensive.yaw_offset_flick_label, true)
                    end

                    if defensive.type:get() == 'Flick Legit' then
                        menu_logic.set(defensive.yaw_offset_flick_legit_label, true)
                        menu_logic.set(defensive.yaw_offset_flick_legit, true)
                    end

                    if defensive.type:get() == 'Default' then
                        menu_logic.set(defensive.yaw, true)
                        local yaw = defensive.yaw:get()
                        if yaw ~= 'Off' then
                            local have_limits = yaw == 'Switch' or yaw == 'Random'
                                or yaw == 'Left / Right' or yaw == 'Sway'
                                or yaw == 'Static Random' or yaw == 'Cross switch'
                                or yaw == 'Adaptive' or yaw == 'Left / Right sent'
                            local has_offset = yaw == 'Static' or yaw == 'Spin'
                                or yaw == 'Side Based' or yaw == 'Opposite'
                                or yaw == '3-Way' or yaw == '5-Way'
                                or yaw == 'Wide switch' or yaw == 'Distortion'
                                or yaw == 'X-Way' or yaw == 'Defensive spin'
                                or yaw == 'Jitter sent' or yaw == 'Spin sent'
                                or yaw == 'Skitter'
                            if has_offset and (yaw ~= 'X-Way' or not defensive.ways_custom:get()) then
                                menu_logic.set(defensive.yaw_offset_label, true)
                                menu_logic.set(defensive.yaw_offset, true)
                            end
                            if have_limits then
                                if yaw == 'Left / Right' or yaw == 'Static Random'
                                    or yaw == 'Left / Right sent' then
                                    menu_logic.set(defensive.yaw_label_left, true)
                                    menu_logic.set(defensive.yaw_label_right, true)
                                else
                                    menu_logic.set(defensive.yaw_label_1, true)
                                    menu_logic.set(defensive.yaw_label_2, true)
                                end
                                menu_logic.set(defensive.yaw_offset_1, true)
                                menu_logic.set(defensive.yaw_offset_2, true)
                                if yaw == 'Switch' or yaw == 'Left / Right' then
                                    menu_logic.set(defensive.yaw_offset_delay_label, true)
                                    menu_logic.set(defensive.yaw_offset_delay, true)
                                end
                            end
                            if yaw == 'X-Way' then
                                menu_logic.set(defensive.ways_count, true)
                                menu_logic.set(defensive.ways_custom, true)
                                if defensive.ways_custom:get() then
                                    for i = 1, defensive.ways_count:get() do
                                        menu_logic.set(defensive['way_' .. i], true)
                                    end
                                end
                                menu_logic.set(defensive.ways_auto_body_yaw, true)
                            end
                            if yaw == 'Sway' or yaw == 'Distortion' then
                                menu_logic.set(defensive.yaw_mode_speed, true)
                            end
                            if yaw ~= 'Spin' and yaw ~= 'Random'
                                and yaw ~= 'Defensive spin' and yaw ~= 'Static Random'
                                and yaw ~= 'Side jitter' and yaw ~= 'Random switch'
                                and yaw ~= 'Flick 111' and yaw ~= 'Offset 5'
                                and yaw ~= 'dukbra'
                                and yaw ~= 'Jitter sent' and yaw ~= 'Left / Right sent'
                                and yaw ~= 'Spin sent' and yaw ~= 'Skitter'
                                and yaw ~= 'Fake Spin' and yaw ~= 'Forward'
                                and yaw ~= 'Sideways' then
                                menu_logic.set(defensive.yaw_random_def_label, true)
                                menu_logic.set(defensive.yaw_random_def, true)
                            end
                        end

                        menu_logic.set(defensive.yaw_modifier_label, true)
                        menu_logic.set(defensive.yaw_modifier, true)
                        local modifier = defensive.yaw_modifier:get()
                        if modifier ~= 'Off' then
                            menu_logic.set(defensive.modifier_amount, true)
                            menu_logic.set(defensive.modifier_randomization, true)
                            if modifier == 'Spin' or modifier == 'Distortion' then
                                menu_logic.set(defensive.modifier_speed, true)
                            end
                            if modifier == 'Multi-way' then
                                menu_logic.set(defensive.modifier_ways, true)
                            end
                        end

                        menu_logic.set(defensive.body_yaw_def_label, true)
                        menu_logic.set(defensive.body_yaw_def, true)
                        local body_mode = defensive.body_yaw_def:get()
                        if body_mode == 'Static' or body_mode == 'Jitter' then
                            menu_logic.set(defensive.body_yaw_offset_def_label, true)
                            menu_logic.set(defensive.body_yaw_offset_def, true)
                        end
                    end
                end
            end
        end

        local function force_update_scene()
            menu_logic.set(category_selector.script_name, true)
            menu_logic.set(category_selector.categories_label, true)
            menu_logic.set(category_selector.categories, true)

            local category = category_selector.categories:get()
            local home_tab = home.selector.tab:get()
            local home_other = other.selector.tab:get()
            local home_antiaim = antiaim.selector.tab:get()

            if category == 'Home' then
                local ref = home.selector
                menu_logic.set(ref.separator, true)
                menu_logic.set(ref.tab_label, true)
                menu_logic.set(ref.tab, true)
                menu_logic.set(ref.separator2, true)

                if home.bred_ebaniy.slider ~= nil then
                    local ref_sl = home.bred_ebaniy.slider:get()

                    if ref_sl == 0 then
                        menu_logic.set(home.bred_ebaniy.discord_server, true)
                    end

                    if ref_sl == 1 then
                        menu_logic.set(home.bred_ebaniy.youtube_1, true)
                    end

                    if ref_sl == 2 then
                        menu_logic.set(home.bred_ebaniy.youtube_2, true)
                    end
                end

                menu_logic.set(home.bred_ebaniy.slider_label, true)
                menu_logic.set(home.bred_ebaniy.slider, true)
                menu_logic.set(home.bred_ebaniy.separator, true)

                local is_local = ref.tab:get() == 'Local' do
                    local ref = home.config_local

                    if is_local then
                        menu_logic.set(ref.welcome.user, true)
                        menu_logic.set(ref.welcome.build, true)
                        menu_logic.set(ref.list, true)
                        menu_logic.set(ref.separator, true)
                        menu_logic.set(ref.input, true)

                        menu_logic.set(ref.load, true)
                        menu_logic.set(ref.save, true)
                        menu_logic.set(ref.save_selected, true)
                        menu_logic.set(ref.delete, true)

                        menu_logic.set(ref.author, true)
                        menu_logic.set(ref.data, true)

                        menu_logic.set(ref.import, true)
                        menu_logic.set(ref.export, true)
                    end
                end
            end

            if category == 'Other' then
                local ref = other.selector

                menu_logic.set(ref.separator, true)
                menu_logic.set(ref.tab_label, true)
                menu_logic.set(ref.tab, true)
                menu_logic.set(ref.separator2, true)

                if home_other == 'Visuals' then
                    local v = menu_elements.other.visual
                    local function show(block, fields)
                        for i = 1, #fields do
                            menu_logic.set(block[fields[i]], true)
                        end
                    end
                    local function feature(block, field, fields)
                        menu_logic.set(block[field], true)
                        if block[field]:get() and fields then show(block, fields) end
                    end

                    feature(v.camera.aspect_ratio, 'enabled', {'value'})
                    feature(v.camera.third_person, 'enabled', {'distance', 'wall_threshold'})
                    feature(v.camera.viewmodel, 'checkbox', {'fov', 'offset_x', 'offset_y', 'offset_z', 'options', 'additional'})
                    local scope = v.camera.custom_scope
                    feature(scope, 'enabled')
                    if scope.enabled:get() then
                        show(scope, {'color', 'style', 'exclude', 'animations'})
                        if scope.style:get() == 'V1' then
                            show(scope, {'v1_size', 'v1_gap', 'v1_thickness', 'v1_position'})
                        else
                            show(scope, {'position', 'offset', 'animation_speed'})
                            if scope.style:get() ~= 'Default' then show(scope, {'start_fade'}) end
                        end
                    end
                    feature(v.camera.second_zoom, 'enabled', {'value'})

                    local world = v.world.world_modulation
                    feature(world, 'enabled', {'wall_color', 'bloom', 'exposure', 'model_ambient'})
                    if world.enabled:get() and world.wall_color:get() then show(world, {'wall_color_picker'}) end
                    feature(v.world.light_modulation, 'enabled', {'offset_x', 'offset_y', 'offset_z'})
                    feature(v.world.bullet_tracer, 'enabled', {'color', 'style', 'width', 'duration', 'impact'})

                    local ind = v.hud.indicators
                    feature(ind, 'enabled', {'style', 'select', 'offset'})
                    if ind.enabled:get() and ind.style:get() == 'Default' then show(ind, {'accent', 'secondary'}) end
                    menu_logic.set(v.hud.event_logs.events, true)
                    feature(v.hud.net_graphic, 'enabled', {'color', 'font', 'display', 'offset'})
                    feature(v.hud.console_color, 'enabled', {'color'})
                    local dmg = v.hud.damage_indicator
                    feature(dmg, 'enabled', {'only_if_active', 'font', 'offset', 'active_color'})
                    if dmg.enabled:get() and not dmg.only_if_active:get() then show(dmg, {'inactive_color'}) end

                    feature(v.feedback.damage_marker, 'enabled', {'font', 'body_color', 'head_color', 'mismatch_color', 'speed', 'duration'})
                    feature(v.feedback.screen_marker, 'enabled', {'color'})
                    feature(v.feedback.world_marker, 'enabled', {'horizontal_color', 'vertical_color', 'size', 'thickness', 'duration'})
                    local hs = v.feedback.hitsound
                    feature(hs, 'enabled', {'body_sound', 'head_sound', 'volume'})
                end

                if home_other == 'Ragebot' then
                    local ref = other.rage

                    menu_logic.set(ref.pitch_correction, true)

                    local is_automatic_peek = ref.automatic_peek.checkbox:get() do
                        local ref = other.rage.automatic_peek
                        menu_logic.set(ref.checkbox, true)

                        if is_automatic_peek then
                            menu_logic.set(ref.type, true)
                            menu_logic.set(ref.options_label, true)
                            menu_logic.set(ref.options, true)

                            if not ref.options:get('Only if Quick peek assist') then
                                menu_logic.set(ref.hotkey, true)
                            end

                            if ref.options:get('Visualize') then
                                menu_logic.set(ref.color, true)
                            end
                        end
                    end

                    local is_air_auto_stop = ref.air_auto_stop.checkbox:get() do
                        local ref = other.rage.air_auto_stop
                        menu_logic.set(ref.checkbox, true)

                        if is_air_auto_stop then
                            menu_logic.set(ref.addons, true)

                            menu_logic.set(ref.hitchance, true)
                            menu_logic.set(ref.hitchance_label, true)

                            menu_logic.set(ref.distance, true)
                            menu_logic.set(ref.distance_label, true)

                            menu_logic.set(ref.separator, true)

                            if ref.addons:get('Work if speed lower than X') then
                                menu_logic.set(ref.speed, true)
                                menu_logic.set(ref.speed_label, true)
                            end
                        end
                    end

                    local is_auto_osaa = ref.auto_osaa.checkbox:get() do
                        local ref = other.rage.auto_osaa
                        menu_logic.set(ref.checkbox, true)

                        if is_auto_osaa then
                            menu_logic.set(ref.weapon, true)
                            menu_logic.set(ref.state_label, true)
                            menu_logic.set(ref.state, true)
                            menu_logic.set(ref.separator, true)
                        end
                    end

                    local is_auto_discharge = ref.auto_discharge.checkbox:get() do
                        local ref = other.rage.auto_discharge
                        menu_logic.set(ref.checkbox, true)

                        if is_auto_discharge then
                            menu_logic.set(ref.mode, true)
                            menu_logic.set(ref.hotkey, true)
                            menu_logic.set(ref.separator, true)

                            if ref.mode:get() == 'Air lag' then
                                menu_logic.set(ref.tick_label, true)
                                menu_logic.set(ref.tick, true)
                            end
                        end
                    end

                    local is_aimbot_helper = ref.aimbot_helper.checkbox:get() do
                        menu_logic.set(ref.aimbot_helper.checkbox, true)

                        if is_aimbot_helper then
                            local weapon = ref.aimbot_helper.weapons:get()
                            menu_logic.set(ref.aimbot_helper.weapons, true)

                            local items = ref.aimbot_helper[weapon]

                            if items ~= nil then
                                menu_logic.set(items.options_label, true)
                                menu_logic.set(items.options, true)

                                if items.options:get 'Force safe point' then
                                    menu_logic.set(items.force_safe_point.triggers_label, true)
                                    menu_logic.set(items.force_safe_point.triggers, true)

                                    if items.force_safe_point.triggers:get 'Enemy HP < X' then
                                        menu_logic.set(items.force_safe_point.hp_label, true)
                                        menu_logic.set(items.force_safe_point.hp, true)
                                    end

                                    if items.force_safe_point.triggers:get 'X missed shots' then
                                        menu_logic.set(items.force_safe_point.missed_shots_label, true)
                                        menu_logic.set(items.force_safe_point.missed_shots, true)
                                    end
                                end

                                if items.options:get 'Prefer body aim' then
                                    menu_logic.set(items.prefer_body_aim.triggers_label, true)
                                    menu_logic.set(items.prefer_body_aim.triggers, true)

                                    if items.prefer_body_aim.triggers:get 'Enemy HP < X' then
                                        menu_logic.set(items.prefer_body_aim.hp_label, true)
                                        menu_logic.set(items.prefer_body_aim.hp, true)
                                    end

                                    if items.prefer_body_aim.triggers:get 'X missed shots' then
                                        menu_logic.set(items.prefer_body_aim.missed_shots_label, true)
                                        menu_logic.set(items.prefer_body_aim.missed_shots, true)
                                    end
                                end

                                if items.options:get 'Force body aim' then
                                    menu_logic.set(items.force_body_aim.triggers_label, true)
                                    menu_logic.set(items.force_body_aim.triggers, true)

                                    if items.force_body_aim.triggers:get 'Enemy HP < X' then
                                        menu_logic.set(items.force_body_aim.hp_label, true)
                                        menu_logic.set(items.force_body_aim.hp, true)
                                    end

                                    if items.force_body_aim.triggers:get 'X missed shots' then
                                        menu_logic.set(items.force_body_aim.missed_shots_label, true)
                                        menu_logic.set(items.force_body_aim.missed_shots, true)
                                    end
                                end

                                if items.options:get 'Ping spike' then
                                    menu_logic.set(items.ping_spike.value_label, true)
                                    menu_logic.set(items.ping_spike.value, true)
                                end
                            end
                        end
                    end

                    local is_predict_enemies = ref.predict_enemies.checkbox:get() do
                        local ref = other.rage.predict_enemies
                        menu_logic.set(ref.checkbox, true)

                        if is_predict_enemies then
                            menu_logic.set(ref.hotkey, true)
                        end
                    end

                    local is_hitchance = ref.hitchance.checkbox:get() do
                        menu_logic.set(ref.hitchance.checkbox, true)

                        if is_hitchance then
                            local weapon = ref.hitchance.weapon:get()
                            menu_logic.set(ref.hitchance.weapon, true)

                            local items = ref.hitchance[weapon]

                            if items ~= nil then
                                local options = items.options:get()
                                menu_logic.set(items.options_label, true)
                                menu_logic.set(items.options, true)


                                for i = 1, #options do
                                    local option = options[i]
                                    local option_items = items[option]

                                    if option_items ~= nil then
                                        menu_logic.set(option_items.value_label, true)
                                        menu_logic.set(option_items.value, true)

                                        if option_items.distance ~= nil then
                                            menu_logic.set(option_items.distance_label, true)
                                            menu_logic.set(option_items.distance, true)
                                        end
                                    end
                                end

                                if items.options:get 'Hotkey' then
                                    menu_logic.set(ref.hitchance.hotkey, true)
                                    menu_logic.set(ref.hitchance.indicator_text, true)
                                end
                            end
                        end
                    end

                    menu_logic.set(ref.unsafe_exploit, true)
                    menu_logic.set(ref.disable_hold_tick, true)
                end

                if home_other == 'Miscellaneous' then
                    local ref = other.miscellaneous

                    menu_logic.set(ref.clantag, true)
                    menu_logic.set(ref.enemy_chat_viewer, true)
                    menu_logic.set(ref.item_crash_fix, true)
                    menu_logic.set(ref.allow_duck_on_fd, true)
                    menu_logic.set(ref.console_filter, true)
                    menu_logic.set(ref.fast_ladder, true)
                    if ref.fast_ladder:get() then
                        menu_logic.set(ref.fast_ladder_modes, true)
                    end

                    local is_trash_talk = ref.trash_talk.checkbox:get() do
                        local ref = other.miscellaneous.trash_talk

                        menu_logic.set(ref.checkbox, true)

                        if is_trash_talk then
                            menu_logic.set(ref.type, true)
                            menu_logic.set(ref.events_label, true)
                            menu_logic.set(ref.events, true)
                        end
                    end

                    local is_game_enhancer = ref.game_enhancer.checkbox:get() do
                        local ref = other.miscellaneous.game_enhancer

                        menu_logic.set(ref.checkbox, true)

                        if is_game_enhancer then
                            menu_logic.set(ref.list, true)
                            menu_logic.set(ref.separator, true)
                        end
                    end

                    local is_animations = ref.animations.checkbox:get() do
                        local ref = other.miscellaneous.animations

                        menu_logic.set(ref.checkbox, true)

                        if is_animations then
                            menu_logic.set(ref.conditions, true)

                            if ref.conditions:get() == 'Moving' then
                                menu_logic.set(ref.moving.type_label, true)
                                menu_logic.set(ref.moving.type, true)
                                menu_logic.set(ref.moving.options_label, true)
                                menu_logic.set(ref.moving.options, true)

                                if ref.moving.options:get('Body Lean') then
                                    menu_logic.set(ref.moving.body_lean_label, true)
                                    menu_logic.set(ref.moving.body_lean, true)
                                end

                                if ref.moving.type:get() == 'Jitter' then
                                    menu_logic.set(ref.moving.min_jitter_label, true)
                                    menu_logic.set(ref.moving.min_jitter, true)
                                    menu_logic.set(ref.moving.max_jitter_label, true)
                                    menu_logic.set(ref.moving.max_jitter, true)
                                end
                            end

                            if ref.conditions:get() == 'In Air' then
                                menu_logic.set(ref.air.type_label, true)
                                menu_logic.set(ref.air.type, true)
                                menu_logic.set(ref.air.options_label, true)
                                menu_logic.set(ref.air.options, true)

                                if ref.air.options:get('Body Lean') then
                                    menu_logic.set(ref.air.body_lean_label, true)
                                    menu_logic.set(ref.air.body_lean, true)
                                end

                                if ref.air.type:get() == 'Jitter' then
                                    menu_logic.set(ref.air.min_jitter_label, true)
                                    menu_logic.set(ref.air.min_jitter, true)
                                    menu_logic.set(ref.air.max_jitter_label, true)
                                    menu_logic.set(ref.air.max_jitter, true)
                                end
                            end
                            -- menu_logic.set(ref.list, true)
                            -- menu_logic.set(ref.separator, true)
                        end
                    end


                    local is_drop_nades = ref.drop_nades.checkbox:get() do
                        local ref = other.miscellaneous.drop_nades

                        menu_logic.set(ref.checkbox, true)

                        if is_drop_nades then
                            menu_logic.set(ref.grenades_label, true)
                            menu_logic.set(ref.hotkey, true)
                            menu_logic.set(ref.grenades, true)
                            menu_logic.set(ref.separator, true)
                        end
                    end

                    local is_edge_quick_stop = ref.edge_quick_stop.checkbox:get() do
                        local ref = other.miscellaneous.edge_quick_stop

                        menu_logic.set(ref.checkbox, true)

                        if is_edge_quick_stop then
                            menu_logic.set(ref.hotkey, true)
                        end
                    end

                    local is_automatic_purchase = ref.automatic_purchase.checkbox:get() do
                        local ref = other.miscellaneous.automatic_purchase

                        menu_logic.set(ref.checkbox, true)

                        if is_automatic_purchase then
                            menu_logic.set(ref.primary, true)
                            menu_logic.set(ref.secondary_label, true)
                            menu_logic.set(ref.secondary, true)
                            menu_logic.set(ref.equipment_label, true)
                            menu_logic.set(ref.equipment, true)
                            menu_logic.set(ref.options_label, true)
                            menu_logic.set(ref.options, true)

                            if ref.primary:get() == 'AWP' then
                                menu_logic.set(ref.alternative_label, true)
                                menu_logic.set(ref.alternative, true)
                            end
                        end
                    end
                end
            end

            if category == 'Anti-Aim' then
                local ref = antiaim.selector

                menu_logic.set(ref.separator, true)
                menu_logic.set(ref.tab_label, true)
                menu_logic.set(ref.tab, true)
                menu_logic.set(ref.separator2, true)

                if home_antiaim == 'Builder' then
                    local builder do
                        local ref = antiaim.builder

                        local state = ref.state:get()
                        local chosen = ref[state]
                        if chosen and chosen.phase then
                            menu_logic.set(chosen.phase.enabled, true)
                            if chosen.phase.enabled:get() then
                                menu_logic.set(ref.phase_select, true)
                                menu_logic.set(ref.phase_active, true)
                                local selected_phase = tonumber((ref.phase_select:get() or '1 phase'):match('^(%d)')) or 1
                                if chosen.phase._profile.active[selected_phase] then
                                    menu_logic.set(chosen.phase.duration[selected_phase], true)
                                end
                            end
                        end
                        menu_logic.set(ref.state_label, true)
                        menu_logic.set(ref.state, true)

                        local items = ref[state]

                        if items == nil then
                            goto continue
                        end

                        update_builder_items(items)

                        ::continue::
                    end
                end

                if home_antiaim == 'Features' then
                    local ref = antiaim.features

                    local is_avoid_backstab = ref.avoid_backstab.checkbox:get() do
                        local ref = antiaim.features.avoid_backstab
                        menu_logic.set(ref.checkbox, true)

                        if is_avoid_backstab then
                            menu_logic.set(ref.distance, true)
                            menu_logic.set(ref.separator, true)
                        end
                    end

                    menu_logic.set(ref.vanish, true)

                    if ref.vanish:get 'On Warmup' or ref.vanish:get 'No Enemies' then
                        menu_logic.set(ref.vanish_pitch, true)
                        menu_logic.set(ref.vanish_speed, true)
                    end

                    local is_break_lc_triggers = ref.break_lc_triggers.checkbox:get() do
                        local ref = antiaim.features.break_lc_triggers
                        menu_logic.set(ref.checkbox, true)

                        if is_break_lc_triggers then
                            menu_logic.set(ref.states, true)
                            menu_logic.set(ref.separator, true)
                        end
                    end

                    local is_safe_head = ref.safe_head.checkbox:get() do
                        local ref = antiaim.features.safe_head
                        menu_logic.set(ref.checkbox, true)

                        if is_safe_head then
                            menu_logic.set(ref.conditions, true)
                            menu_logic.set(ref.options_label, true)
                            menu_logic.set(ref.options, true)
                        end
                    end

                    local is_manual_yaw = ref.manual_yaw.checkbox:get() do
                        local ref = antiaim.features.manual_yaw
                        menu_logic.set(ref.checkbox, true)

                        if is_manual_yaw then
                            menu_logic.set(ref.options, true)
                            menu_logic.set(ref.left_label, true)
                            menu_logic.set(ref.left, true)
                            menu_logic.set(ref.right_label, true)
                            menu_logic.set(ref.right, true)
                            menu_logic.set(ref.forward_label, true)
                            menu_logic.set(ref.forward, true)
                            menu_logic.set(ref.reset_label, true)
                            menu_logic.set(ref.reset, true)

                            menu_logic.set(ref.separator, true)
                        end
                    end

                    local is_freestanding = ref.freestanding.checkbox:get() do
                        local ref = antiaim.features.freestanding
                        menu_logic.set(ref.checkbox, true)

                        if is_freestanding then
                            menu_logic.set(ref.hotkey, true)
                            menu_logic.set(ref.disablers, true)

                            menu_logic.set(ref.separator, true)
                        end
                    end

                    local is_edge_yaw = ref.edge_yaw.checkbox:get() do
                        local ref = antiaim.features.edge_yaw
                        menu_logic.set(ref.checkbox, true)

                        if is_edge_yaw then
                            menu_logic.set(ref.hotkey, true)
                            menu_logic.set(ref.disablers, true)

                            menu_logic.set(ref.separator, true)
                        end
                    end

                    local is_fakelag = ref.fakelag.checkbox:get() do
                        local ref = antiaim.features.fakelag
                        menu_logic.set(ref.checkbox, true)

                        if is_fakelag then
                            menu_logic.set(ref.hotkey, true)
                            menu_logic.set(ref.type, true)
                            menu_logic.set(ref.variance, true)
                            menu_logic.set(ref.variance_label, true)
                            menu_logic.set(ref.limit, true)
                            menu_logic.set(ref.limit_label, true)

                            menu_logic.set(ref.separator, true)
                        end
                    end

                    local is_slow_motion = ref.slow_motion.checkbox:get() do
                        local ref = antiaim.features.slow_motion
                        menu_logic.set(ref.checkbox, true)

                        if is_slow_motion then
                            menu_logic.set(ref.hotkey, true)
                        end
                    end

                    local is_osaa = ref.osaa.checkbox:get() do
                        local ref = antiaim.features.osaa
                        menu_logic.set(ref.checkbox, true)

                        if is_osaa then
                            menu_logic.set(ref.hotkey, true)
                        end
                    end

                    local is_fake_peek = ref.fake_peek.checkbox:get() do
                        local ref = antiaim.features.fake_peek
                        menu_logic.set(ref.checkbox, true)

                        if is_fake_peek then
                            menu_logic.set(ref.hotkey, true)
                        end
                    end
                end
            end
        end

        local function on_shutdown()
            set_antiaimbot_display(true)
            set_fakelag_display(true)
            set_other_display(true)
        end

        local function on_paint_ui()
            set_antiaimbot_display(false)
            set_fakelag_display(false)
            set_other_display(false)
        end

        local logic_events = menu_logic.get_event_bus() do
            logic_events.update:set(force_update_scene)

            force_update_scene()
            menu_logic.force_update()
        end

        client.set_event_callback('shutdown', on_shutdown)
        client.set_event_callback('paint_ui', on_paint_ui)
    end
end

local config = { } do
    local ref = menu_elements.home.config_local

    local DB_NAME = '##EMBERLASH_DB'
    local DB_DEFAULT = { }

    local db_data = (
        localdb['config']
        or database.read(DB_NAME)
        or DB_DEFAULT
    )

    local config_data = { }
    local config_list = { }

    local config_defaults = {
        [1] = {
            name = 'Default',
            data = 'emberlash_133sqtr32==_',
            author = 'Iska',
            date = '01.07.2025'
        }
    }

    local function lock_clr()
        return utils.to_hex(75, 75, 75, 255)
    end

    local function def_clr()
        return utils.to_hex(200, 200, 200, 255)
    end

    local function get_current_date()
        local unix_time = client.unix_time()
        local days_since_epoch = math.floor(unix_time / 86400)
        local year = 1970
        local month = 1
        local day = 1

        local days_in_month = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31}

        local function is_leap_year(y)
            return (y % 4 == 0 and y % 100 ~= 0) or (y % 400 == 0)
        end

        local remaining_days = days_since_epoch

        while remaining_days >= 365 do
            local days_in_year = is_leap_year(year) and 366 or 365

            if remaining_days >= days_in_year then
                remaining_days = remaining_days - days_in_year
                year = year + 1
            else
                break
            end
        end

        while remaining_days > 0 do
            local days_this_month = days_in_month[month]

            if month == 2 and is_leap_year(year) then
                days_this_month = 29
            end

            if remaining_days >= days_this_month then
                remaining_days = remaining_days - days_this_month
                month = month + 1
                if month > 12 then
                    month = 1
                    year = year + 1
                end
            else
                day = remaining_days + 1
                break
            end
        end

        return string.format("%02d.%02d.%04d", day, month, year)
    end

    local function get_current_author()
        return script.user
    end

    local function update_config_info_ui(config_info)
        local author_label = string.format(
            '\a%s%s \a%s~  \a%sAuthor \a%s| \a%s%s',
            reference.get_color(true),
            '',
            lock_clr(),
            def_clr(),
            lock_clr(),
            reference.get_color(true),
            config_info.author or 'Unknown'
        )

        local date_label = string.format(
            '\a%s%s \a%s~  \a%sCreated at \a%s| \a%s%s',
            reference.get_color(true),
            '',
            lock_clr(),
            def_clr(),
            lock_clr(),
            reference.get_color(true),
            config_info.date or 'Unknown'
        )

        ref.author:set(author_label)
        ref.data:set(date_label)
    end

    local function clear_config_info_ui()
        local empty_author = string.format(
            '\a%s%s \a%s~  \a%sAuthor \a%s| \a%s%s',
            reference.get_color(true),
            '',
            lock_clr(),
            def_clr(),
            lock_clr(),
            reference.get_color(true),
            'None'
        )

        local empty_date = string.format(
            '\a%s%s \a%s~  \a%sCreated at \a%s| \a%s%s',
            reference.get_color(true),
            '',
            lock_clr(),
            def_clr(),
            lock_clr(),
            reference.get_color(true),
            'None'
        )

        ref.author:set(empty_author)
        ref.data:set(empty_date)
    end

    for i = 1, #db_data do
        config_data[i] = db_data[i]

        if config_data[i].author == nil then
            config_data[i].author = "Unknown"
        end

        if config_data[i].date == nil then
            config_data[i].date = "Unknown"
        end
    end

    for i = #config_defaults, 1, -1 do
        local list = config_defaults[i]

        if list.data == nil then
            goto continue
        end

        local ok, result = config_system.decode(list.data)

        if not ok then
            -- config is not valid, delete it
            table.remove(config_defaults, i)
            goto continue
        end

        list.data = result

        ::continue::
    end

    local function create_config(name, data, is_default, author, date)
        local list = { }

        list.name = name
        list.data = data
        list.default = is_default
        list.author = author or "Unknown"
        list.date = date or "Unknown"

        return list
    end

    local function find_config(name)
        for i = 1, #config_list do
            local data = config_list[i]

            if data.name == name then
                return data, i
            end
        end

        return nil, -1
    end

    local function save_config_data()
        localdb['config'] = config_data
    end

    local function update_config_list()
        for i = 1, #config_list do
            config_list[i] = nil
        end

        for i = 1, #config_defaults do
            local list = config_defaults[i]

            local cell = create_config(
                list.name,
                list.data,
                true,
                list.author,
                list.date
            )

            table.insert(config_list, cell)
        end

        for i = 1, #config_data do
            local list = config_data[i]

            local cell = create_config(
                list.name,
                list.data,
                false,
                list.author,
                list.date
            )

            cell.data_index = i

            table.insert(config_list, cell)
        end
    end

    local function get_render_list()
        local result = { }

        for i = 1, #config_list do
            local list = config_list[i]

            local name = list.name

            if list.default then
                name = string.format('%s*', name)
            end

            table.insert(result, name)
        end

        return result
    end

    local function load_config(name, categories)
        local list, idx = find_config(name)

        if list == nil or idx == -1 then
            return
        end

        local ok, result = config_system.import(
            list.data, categories
        )

        if not ok then
            logging.error(string.format(
                'failed to import %s config: %s', name, result
            ))
            return
        end

        logging.success(string.format(
            'loaded %s config', name
        ))

        update_config_info_ui(list)
    end

    local function save_config(name)
        --windows.save_settings()

        local cfg_data = config_system.export()
        local current_author = get_current_author()
        local current_date = get_current_date()

        local list, idx = find_config(name)

        if list == nil or idx == -1 then
            table.insert(config_data, {
                name = name,
                data = cfg_data,
                author = current_author,
                date = current_date
            })

            save_config_data()
            update_config_list()

            ref.list:update(get_render_list())

            logging.success(string.format(
                'created %s config', name
            ))

            return
        end

        if list.default then
            logging.error(string.format(
                'you can\'t edit %s config', name
            ))
            return
        end

        list.data = cfg_data
        list.date = current_date

        if list.data_index ~= nil then
            local data_cell = config_data[list.data_index]

            if data_cell ~= nil then
                data_cell.data = cfg_data
                data_cell.date = current_date
            end
        end

        save_config_data()
        update_config_list()

        logging.success(string.format(
            'saved %s config', name
        ))
    end

    local function delete_config(name)
        local list, idx = find_config(name)

        if list == nil or idx == -1 then
            return
        end

        if list.default then
            logging.error(string.format(
                'you can\'t delete %s config', name
            ))
            return
        end

        local data_index = list.data_index

        if data_index == nil then
            return
        end

        table.remove(config_data, data_index)

        save_config_data()
        update_config_list()

        ref.list:update(get_render_list())

        local next_input = ''

        local index = math.min(
            ref.list:get() + 1,
            #config_list
        )

        local data = config_list[index]

        if data ~= nil then
            next_input = data.name
        end

        ref.input:set(next_input)

        logging.success(string.format(
            'deleted %s config', name
        ))

        clear_config_info_ui()
    end

    local callbacks do
        local function on_list(item)
            local index = item:get()

            if index == nil then
                return
            end

            local list = config_list[index + 1]

            if list == nil then
                clear_config_info_ui()
                return
            end

            ref.input:set(list.name)

            update_config_info_ui(list)
        end

        local function on_load()
            local name = utils.trim(
                ref.input:get()
            )

            if name == '' then
                return
            end

            load_config(name)
        end

        local function on_save()
            local name = utils.trim(
                ref.input:get()
            )

            if name == '' then
                return
            end

            save_config(name)
        end

        local function on_save_selected()
            local index = ref.list:get()
            local selected = index ~= nil and config_list[index + 1] or nil
            if selected == nil then
                logging.error('select a config first')
                return
            end
            save_config(selected.name)
            local updated = find_config(selected.name)
            if updated then update_config_info_ui(updated) end
        end

        local function on_delete()
            local name = utils.trim(
                ref.input:get()
            )

            if name == '' then
                return
            end

            delete_config(name)
        end

        local function on_export()
            --windows.save_settings()

            local ok, result = config_system.encode(
                config_system.export()
            )

            if not ok then
                return
            end

            clipboard.set(result)

            logging.success(
                'exported config with metadata'
            )
        end

        local function on_import()
            local str = clipboard.get()

            if str == nil then
                return
            end

            local ok, result = config_system.decode(str)

            if not ok then
                return
            end

            config_system.import(result)

            --windows.load_settings()

            logging.success(
                'imported config'
            )
        end

        ref.list:set_callback(on_list)

        ref.load:set_callback(on_load)
        ref.save:set_callback(on_save)
        ref.save_selected:set_callback(on_save_selected)
        ref.delete:set_callback(on_delete)

        ref.export:set_callback(on_export)
        ref.import:set_callback(on_import)
    end

    update_config_list()

    ref.list:update(get_render_list())

    clear_config_info_ui()
end

local rage do
    local air_auto_stop = { } do
        local ref = menu_elements.other.rage.air_auto_stop

        local delay_ticks = 13
        local last_air_tick = 0

        local speed_limit = ref.speed:get()

        local function can_shoot(me, gun)
            if not me or not gun then
                return false
            end

            local next_attack = entity.get_prop(me, 'm_flNextAttack') or 0
            local next_primary = entity.get_prop(gun, 'm_flNextPrimaryAttack') or 0
            local curtime = globals.curtime()
            local clip = entity.get_prop(gun, 'm_iClip1') or 0

            return (math.max(next_attack, next_primary) <= curtime) and clip > 0
        end

        local function is_enemy_visible(local_player, enemy)
            local local_player_origin = {entity.get_origin(local_player)}
            local enemy_origin = {entity.get_origin(enemy)}

            if local_player_origin[1] == nil or enemy_origin[1] == nil then
                return false
            end

            local trace_fraction = client.trace_bullet(
                local_player,
                local_player_origin[1],
                local_player_origin[2],
                local_player_origin[3] + 16,
                enemy_origin[1],
                enemy_origin[2],
                enemy_origin[3] + 16
            )

            return trace_fraction
        end

        local function estimate_hitchance(me, gun)
            local weapon_class = entity.get_classname(gun)

            if weapon_class ~= 'CWeaponSSG08' then
                return 0
            end

            local scoped = entity.get_prop(me, 'm_bIsScoped') == 1
            local duck = entity.get_prop(me, 'm_flDuckAmount') or 0
            local velocity = vector(entity.get_prop(me, 'm_vecVelocity'))
            local speed = velocity:length2d()
            local dist = 0
            local threat = client.current_threat()

            if threat then
                local my_pos = vector(entity.get_origin(me))
                local enemy_pos = vector(entity.get_origin(threat))
                dist = my_pos:dist(enemy_pos)
            end

            local base_spread = 0.002
            if not scoped then
                base_spread = 0.08
            end

            if duck == 1 then
                base_spread = base_spread * 0.7
            end

            if speed > 5 then
                base_spread = base_spread + (speed / 300) * 0.08
            end

            if dist > 1000 then
                base_spread = base_spread + (dist - 1000) / 4000
            end

            local hc = 100 - (base_spread * 1000)

            if hc > 100 then
                hc = 100
            end

            if hc < 0 then
                hc = 0
            end

            return hc
        end

        local function angle_math(x, y)
            local angle_x_sin = math.sin(math.rad(x))
            local angle_x_cos = math.cos(math.rad(x))
            local angle_y_sin = math.sin(math.rad(y))
            local angle_y_cos = math.cos(math.rad(y))
            return angle_x_cos * angle_y_cos, angle_x_cos * angle_y_sin, -angle_x_sin
        end

        local function on_setup_command(e)
            local me = entity.get_local_player()
            if not me or not entity.is_alive(me) then
                last_air_tick = 0
                return
            end

            local gun = entity.get_player_weapon(me)

            local tick = globals.tickcount()
            if not is_on_ground then
                if last_air_tick == 0 then
                    last_air_tick = tick
                end
            else
                last_air_tick = 0
                return
            end

            if tick - last_air_tick < delay_ticks then
                return
            end

            if not can_shoot(me, gun) then
                return
            end

            local can_work = false

            if ref.addons:get 'Only if quick peek assist' then
                can_work = reference.is_quick_peek_assist()
            else
                can_work = true
            end

            local local_team = entity.get_prop(me, 'm_iTeamNum')
            local enemies = entity.get_players(true)

            for i = 1, #enemies do
                local enemy = enemies[i]

                if entity.get_prop(enemy, 'm_iTeamNum') ~= local_team and entity.is_alive(enemy) then
                    if is_enemy_visible(me, enemy) then
                        local hc = estimate_hitchance(me, gun)

                        local my_origin = vector(
                            entity.get_origin(me)
                        )

                        local threat_origin = vector(
                            entity.get_origin(enemy)
                        )

                        local delta = threat_origin - my_origin

                        local distancesqr = delta:length2dsqr()

                        local height = -delta.z

                        if is_dormant then
                            return
                        end

                        if distancesqr > ref.distance:get() * 1000 then
                            return
                        end

                        if hc < ref.hitchance:get() then
                            return
                        end

                        if not can_work then
                            return
                        end

                        if ref.addons:get 'Only if quick peek assist' then
                            if reference.is_quick_peek_assist() and distancesqr < 70000 and height <= 190 then
                                e.quick_stop = true
                            end
                        end

                        local velocity = vector(entity.get_prop(me, 'm_vecVelocity'))
                        local speed = velocity:length2d()

                        if ref.addons:get 'Work if speed lower than X' and (speed < speed_limit) then
                            return
                        end

                        local velocity_angles = vector(velocity:angles())
                        local camera_angles = vector(client.camera_angles())

                        velocity_angles.y = camera_angles.y - velocity_angles.y
                        local calc_x, calc_y = angle_math(velocity_angles.x, velocity_angles.y)

                        local sidespeed = -cvar.cl_sidespeed:get_float()
                        local final_x = sidespeed * calc_x
                        local final_y = sidespeed * calc_y

                        e.in_speed = -1
                        e.forwardmove = final_x
                        e.sidemove = final_y
                        break
                    end
                end
            end
        end

        local callbacks do
            local function update_event_callbacks(item)
                local value = item:get()

                if not value then
                    return
                end

                utils.event_callback(
                    'setup_command',
                    on_setup_command,
                    value
                )
            end

            ref.checkbox:set_callback(
                update_event_callbacks, true
            )
        end
    end

    local auto_on_shot_antiaim = { } do
        local ref = menu_elements.other.rage.auto_osaa
        local ref_duck_peek_assist = ui.reference(
            'Rage', 'Other', 'Duck peek assist'
        )

        local ref_quick_peek_assist = {
            ui.reference('Rage', 'Other', 'Quick peek assist')
        }

        local ref_double_tap = {
            ui.reference('Rage', 'Aimbot', 'Double tap')
        }

        local ref_on_shot_antiaim = {
            ui.reference('AA', 'Other', 'On shot anti-aim')
        }

        local function get_state()
            if not localplayer.is_onground then
                if localplayer.is_crouched then
                    return 'Air & Crouched'
                end

                return 'Air'
            end

            if localplayer.is_crouched then
                if localplayer.is_moving then
                    return 'Crouching & Move'
                end

                return 'Crouching'
            end

            if localplayer.is_moving then
                if reference.is_slow_motion() then
                    return 'Slow Walk'
                end

                return 'Moving'
            end

            return 'Standing'
        end

        local function get_weapon_type(weapon)
            local weapon_info = csgo_weapons(weapon)

            if weapon_info == nil then
                return nil
            end

            local weapon_type = weapon_info.type
            local weapon_index = weapon_info.idx

            if weapon_type == 'smg' then
                return 'SMG'
            end

            if weapon_type == 'rifle' then
                return 'Rifles'
            end

            if weapon_type == 'pistol' then
                if weapon_index == 1 then
                    return 'Desert Eagle'
                end

                if weapon_index == 64 then
                    return 'R8 Revolver'
                end

                return 'Pistols'
            end

            if weapon_type == 'sniperrifle' then
                if weapon_index == 40 then
                    return 'Scout'
                end

                if weapon_index == 9 then
                    return 'AWP'
                end

                return 'Auto Snipers'
            end

            return nil
        end

        local function update_values()
            ragebot.set(ref_double_tap[1], false)

            override.set(ref_on_shot_antiaim[1], true)
            override.set(ref_on_shot_antiaim[2], 'Always on')
        end

        local function should_update()
            if ui.get(ref_duck_peek_assist) then
                return false
            end

            local is_quick_peek_assist = (
                ui.get(ref_quick_peek_assist[1]) and
                ui.get(ref_quick_peek_assist[2])
            )

            if is_quick_peek_assist then
                return false
            end

            if not (ui.get(ref_double_tap[1]) and ui.get(ref_double_tap[2])) then
                return false
            end

            local me = entity.get_local_player()

            if me == nil or not entity.is_alive(me) then
                return false
            end

            local weapon = entity.get_player_weapon(me)

            if weapon == nil then
                return false
            end

            local weapon_type = get_weapon_type(weapon)

            if weapon_type == nil or not ref.weapon:get(weapon_type) then
                return false
            end

            local state = get_state()

            if not ref.state:get(state) then
                return false
            end

            return true
        end

        function auto_on_shot_antiaim:update(cmd)
            if not ref.checkbox:get() or not should_update() then
                return false
            end

            update_values()
            return true
        end
    end

    local auto_discharge = { } do
        local ref = menu_elements.other.rage.auto_discharge
        local ref_enabled = { ui.reference('Rage', 'Aimbot', 'Enabled') }
        local ref_double_tap = { ui.reference('Rage', 'Aimbot', 'Double tap') }
        local next_discharge = nil
        local last_mode = nil

        -- Aesthetic checks whether the current threat can damage our head.
        -- Unlike disabling DT, discharge_pending explicitly requests a shift.
        local function danger_present(me)
            if localplayer.is_vulnerable then return true end
            local threat = client.current_threat()
            if threat == nil or not entity.is_alive(threat) or entity.is_dormant(threat) then
                return false
            end
            local ex, ey, ez = utils.get_eye_position(threat)
            local hx, hy, hz = entity.hitbox_position(me, 0)
            if not ex or not ey or not ez or not hx or not hy or not hz then return false end
            local ok, hit, damage = pcall(client.trace_bullet, threat, ex, ey, ez, hx, hy, hz)
            return ok and hit == me and damage ~= nil and damage > 0
        end

        function auto_discharge:update(cmd)
            local me = entity.get_local_player()
            if not ref.checkbox:get() or not ref.hotkey:get() or not me or not entity.is_alive(me)
                or not ui.get(ref_double_tap[1]) or not ui.get(ref_double_tap[2]) then
                next_discharge, last_mode = nil, nil
                return
            end

            local mode = ref.mode:get()
            local now = globals.tickcount()
            if mode ~= last_mode then next_discharge, last_mode = nil, mode end
            if mode == 'Default' and not danger_present(me) then
                next_discharge = nil
                return
            end
            if mode == 'Air lag' then
                -- Keep the original mode's aimbot override, restored each command.
                ragebot.set(ref_enabled[1], false)
            end
            local interval = mode == 'Air lag' and (ref.tick:get() + 3) or 16
            if next_discharge == nil or now >= next_discharge then
                cmd.discharge_pending = true
                next_discharge = now + interval
            end
        end
    end

    local unsafe_exploit_recharge = { } do
        -- Original Unsafe Charge patch; only UI binding and shutdown restore
        -- are adapted to Kamidere. Requires the exact matching 32-bit build.
        local ref = menu_elements.other.rage.unsafe_exploit
        local ptr = ffi.cast('char*', 0x433AC04B)
        local ogbytes = ffi.new('char[?]', 0x1D)
        local buffer = ffi.new('char[?]', 0x1D)
        ffi.copy(ogbytes, ptr, 0x1D)
        ffi.copy(buffer, ogbytes, 0x1D)
        ffi.fill(buffer, 0x18, 0x90)
        buffer[0x18] = 0xE9

        local applied = false
        local function set_patch(enabled)
            if enabled == applied then return end
            ffi.copy(ptr, enabled and buffer or ogbytes, 0x1D)
            applied = enabled
        end

        ref:set_callback(function(item)
            set_patch(item:get())
        end, true)
        client.set_event_callback('shutdown', function()
            set_patch(false)
        end)
    end

    local predict_enemies = { } do
        local ref = menu_elements.other.rage.predict_enemies
        local cl_interpolate = cvar.cl_interpolate
        local cl_interp_ratio = cvar.cl_interp_ratio
        local function restore_value()
            cl_interpolate:set_int(tonumber(cl_interpolate:get_string()) or 0)
            cl_interp_ratio:set_int(tonumber(cl_interp_ratio:get_string()) or 0)
        end
        local function on_shutdown()
            restore_value()
        end
        local function on_paint_ui()
            if not ref.hotkey:get() then return end
            cl_interp_ratio:set_int(2)
            cl_interpolate:set_int(1)
        end
        local function on_pre_render()
            if not ref.hotkey:get() then return end
            cl_interpolate:set_int(0)
            cl_interp_ratio:set_int(1)
        end
        local callbacks do
            local function update_event_callbacks(item)
                local value = item:get()
                if not value then restore_value() end
                restore_value()
                utils.event_callback('shutdown', on_shutdown, value)
                utils.event_callback('pre_render', on_pre_render, value)
                utils.event_callback('paint_ui', on_paint_ui, value)
            end
            ref.checkbox:set_callback(update_event_callbacks, true)
        end
    end

    local disable_hold_tick = { } do
        local ref = menu_elements.other.rage.disable_hold_tick

        local ref_fakelag_enabled = {
            ui.reference('AA', 'Fake lag', 'Enabled')
        }

        local ref_fakelag_amount = ui.reference(
            'AA', 'Fake lag', 'Amount'
        )

        local function get_state()
            local is_fakelag =
                not reference.is_double_tap_active() and
                not reference.is_on_shot_antiaim_active()

            local is_breaklc = exploit.get().breaking_lc

            if is_breaklc then
                return 'Break LC'
            end

            if not localplayer.is_onground then
                if localplayer.is_crouched then
                    return 'Air & Crouched'
                end

                return 'Air'
            end

            if localplayer.is_crouched then
                if localplayer.is_moving then
                    return 'Crouching & Move'
                end

                return 'Crouching'
            end

            if localplayer.is_moving then
                return 'Moving'
            end

            if is_fakelag then
                return 'Fake Lag'
            end

            return 'Standing'
        end

        local function restore_values()
            override.unset(ref_fakelag_enabled[1])
            override.unset(ref_fakelag_enabled[2])
            override.unset(ref_fakelag_amount)
        end

        local function update_values()
            local me = entity.get_local_player()

            if me == nil then
                return
            end

            if not entity.is_alive(me) then
                return
            end

            local state = get_state()

            override.set(ref_fakelag_enabled[1], true)
            override.set(ref_fakelag_enabled[2], 'Always on')

            if state == nil then
                override.set(ref_fakelag_amount, 'Fluctuate')
            end

            local is_max_fakelag =
                state == 'Break LC' or
                state == 'Air' or
                state == 'Air & Crouched'

            if is_max_fakelag then
                override.set(ref_fakelag_amount, 'Maximum')
            end

            local is_dynamic_fakelag =
                state == 'Standing' or
                state == 'Moving' or
                state == 'Crouching' or
                state == 'Crouching & Move'

            if is_dynamic_fakelag then
                override.set(ref_fakelag_amount, 'Dynamic')
            end
        end

        local function on_shutdown()
            restore_values()
        end

        local function on_setup_command()
            update_values()
        end

        local callbacks do
            local function update_event_callbacks(item)
                local value = item:get()

                if not value then
                    restore_values()
                end

                utils.event_callback(
                    'shutdown',
                    on_shutdown,
                    value
                )

                utils.event_callback(
                    'setup_command',
                    on_setup_command,
                    value
                )
            end

            ref:set_callback(
                update_event_callbacks, true
            )
        end
    end

    local hitchance_override = { } do
        local ref = menu_elements.other.rage.hitchance

        local UNITS_TO_FOOT = 0.0254 * 3.28084

        local ref_hit_chance = ui.reference(
            'Rage', 'Aimbot', 'Minimum hit chance'
        )

        local data_table = {
            updated_hotkey = false,
            updated_this_tick = false
        }

        local function get_distance(player, target)
            if player == nil or target == nil then
                return nil
            end

            local player_origin = vector(entity.get_origin(player))
            local target_origin = vector(entity.get_origin(target))

            return (target_origin - player_origin):length()
        end

        local function get_value(me, weapon_type, items)
            local threat = client.current_threat()

            if items.options:get 'Hotkey' and ref.hotkey:get() then
                data_table.updated_hotkey = true
                return items['Hotkey'].value:get()
            end

            if items.options:get 'No Scope' then
                local goal_distance = items['No Scope'].distance:get()
                local hitchance_value = items['No Scope'].value:get()

                if goal_distance == 101 then
                    return hitchance_value
                end

                local distance = get_distance(me, threat)

                if distance ~= nil and (distance * UNITS_TO_FOOT) <= goal_distance then
                    return hitchance_value
                end
            end

            if items.options:get 'In Air' and not localplayer.is_onground then
                return items['In Air'].value:get()
            end
        end

        local function get_weapon_type(weapon)
            local weapon_info = csgo_weapons(weapon)

            if weapon_info == nil then
                return nil
            end

            local weapon_type = weapon_info.type
            local weapon_index = weapon_info.idx

            if weapon_type == 'pistol' then
                if weapon_index == 1 then
                    return 'Desert Eagle'
                end

                if weapon_index == 64 then
                    return 'R8 Revolver'
                end

                return 'Pistols'
            end

            if weapon_type == 'sniperrifle' then
                if weapon_index == 40 then
                    return 'Scout'
                end

                if weapon_index == 9 then
                    return 'AWP'
                end

                return 'Auto Snipers'
            end

            return nil
        end

        local function update_hitchance()
            local me = entity.get_local_player()

            if me == nil then
                return
            end

            local weapon = entity.get_player_weapon(me)

            if weapon == nil then
                return
            end

            local weapon_type = get_weapon_type(weapon)

            if weapon_type == nil then
                return
            end

            local items = ref[weapon_type]

            if items == nil then
                return
            end

            local value = get_value(
                me, weapon_type, items
            )

            if value == nil then
                return
            end

            ragebot.set(ref_hit_chance, value)
            data_table.updated_this_tick = true
        end

        local function on_shutdown()
            ragebot.unset(ref_hit_chance)
        end

        local function on_run_command()
            data_table.updated_hotkey = false
            data_table.updated_this_tick = false

            update_hitchance()
        end

        local function on_finish_command()
            ragebot.unset(ref_hit_chance)
        end

        local function on_paint()
            local me = entity.get_local_player()

            if me == nil or not entity.is_alive(me) then
                return
            end

            local should_render = (
                data_table.updated_hotkey and
                data_table.updated_this_tick
            )

            if not should_render then
                return
            end

            local text = 'HC'

            if text == 'Off' then
                return
            end

            renderer.indicator(255, 255, 255, 200, text)
        end

        local function on_pre_config_save()
            ragebot.unset(ref_hit_chance)
        end

        local callbacks do
            local function on_enabled(item)
                local value = item:get()

                if not value then
                    ragebot.unset(ref_hit_chance)
                end

                utils.event_callback(
                    'shutdown',
                    on_shutdown,
                    value
                )

                utils.event_callback(
                    'run_command',
                    on_run_command,
                    value
                )

                utils.event_callback(
                    'finish_command',
                    on_finish_command,
                    value
                )

                utils.event_callback(
                    'paint',
                    on_paint,
                    value
                )

                utils.event_callback(
                    'pre_config_save',
                    on_pre_config_save,
                    value
                )
            end

            ref.checkbox:set_callback(
                on_enabled, true
            )
        end
    end

    local aimbot_helper = { } do
        local ref = menu_elements.other.rage.aimbot_helper

        local ref_ping_spike = {
            ui.reference('Misc', 'Miscellaneous', 'Ping spike')
        }

        local player_data = { }

        local manipulation do
            manipulation = { }

            local item_data = { }

            function manipulation.set(entindex, item_name, ...)
                if item_data[entindex] == nil then
                    item_data[entindex] = { }
                end

                if item_data[entindex][item_name] == nil then
                    item_data[entindex][item_name] = {
                        plist.get(entindex, item_name)
                    }
                end

                plist.set(entindex, item_name, ...)
            end

            function manipulation.unset(entindex, item_name)
                local entity_data = item_data[entindex]

                if entity_data == nil then
                    return
                end

                local item_values = entity_data[item_name]

                if item_values == nil then
                    return
                end

                plist.set(entindex, item_name, unpack(item_values))

                entity_data[item_name] = nil
            end

            function manipulation.override(entindex, item_name, ...)
                if ... ~= nil then
                    manipulation.set(entindex, item_name, ...)
                else
                    manipulation.unset(entindex, item_name)
                end
            end
        end

        local function is_triggered(items, context)
            if items == nil then
                return false
            end

            if items.triggers:get 'Enemy HP < X' then
                if context.health < items.hp:get() then
                    return true
                end
            end

            if items.triggers:get 'X missed shots' then
                if context.misses > items.missed_shots:get() then
                    return true
                end
            end

            if items.triggers:get 'Lethal' then
                if context.health <= 30 then
                    return true
                end
            end

            if items.triggers:get 'Height advantage' then
                if context.height > 70 then
                    return true
                end
            end

            if items.triggers:get 'Enemy higher than you' then
                if context.height < -70 then
                    return true
                end
            end

            return false
        end

        local function delete_player_data(player)
            player_data[player] = nil
        end

        local function clear_player_data()
            for k in pairs(player_data) do
                delete_player_data(k)
            end
        end

        local function create_player_data()
            local data = {
                misses = 0
            }

            return data
        end

        local function get_player_data(player, create_if_absent)
            if create_if_absent and player_data[player] == nil then
                player_data[player] = create_player_data()
            end

            return player_data[player]
        end

        local function get_weapon_type(weapon)
            local weapon_info = csgo_weapons(weapon)

            if weapon_info == nil then
                return nil
            end

            local weapon_type = weapon_info.type
            local weapon_index = weapon_info.idx

            if weapon_type == 'sniperrifle' then
                if weapon_index == 40 then
                    return 'Scout'
                end

                if weapon_index == 9 then
                    return 'AWP'
                end

                return 'Auto Snipers'
            end

            if weapon_type == 'pistol' then
                if weapon_index == 1 then
                    return 'Desert Eagle'
                end

                if weapon_index == 64 then
                    return 'R8 Revolver'
                end

                return 'Pistols'
            end

            if weapon_type == 'shotgun' then
                return 'Shotgun'
            end

            if weapon_type == 'smg' then
                return 'SMG'
            end

            if weapon_type == 'machinegun' then
                return 'Machine gun'
            end

            return nil
        end

        local function get_height_advantage(player, target)
            local player_origin = vector(entity.get_origin(player))
            local target_origin = vector(entity.get_origin(target))

            return math.ceil(player_origin.z - target_origin.z)
        end

        local function get_player_context(me, enemy)
            local context = { }

            local data = get_player_data(enemy)

            context.health = entity.get_prop(enemy, 'm_iHealth')
            context.misses = data ~= nil and data.misses or 0
            context.height = get_height_advantage(me, enemy)

            return context
        end

        local function get_body_aim_value(items, context)
            local should_prefer = (
                items.options:get 'Prefer body aim'
                and is_triggered(items.prefer_body_aim, context)
            )

            local should_force = (
                items.options:get 'Force safe point'
                and is_triggered(items.force_body_aim, context)
            )

            if should_force then
                return 'Force'
            end

            if should_prefer then
                return 'On'
            end

            return nil
        end

        local function get_safe_point_value(items, context)
            local should_force = (
                items.options:get 'Force safe point'
                and is_triggered(items.force_safe_point, context)
            )

            if should_force then
                return 'On'
            end

            return nil
        end

        local function reset_aimbot_helper()
            local enemies = entity.get_players(true)

            for i = 1, #enemies do
                local enemy = enemies[i]

                manipulation.unset(enemy, 'Override safe point')
                manipulation.unset(enemy, 'Override prefer body aim')
            end

            override.unset(ref_ping_spike[3])
        end

        local function update_aimbot_helper()
            local me = entity.get_local_player()

            if me == nil then
                return false
            end

            local weapon = entity.get_player_weapon(me)

            if weapon == nil then
                return false
            end

            local weapon_type = get_weapon_type(weapon)

            if weapon_type == nil then
                return false
            end

            local items = ref[weapon_type]

            if items == nil then
                return false
            end

            local enemies = entity.get_players(true)

            for i = 1, #enemies do
                local enemy = enemies[i]

                local context = get_player_context(me, enemy)

                local safe_point = get_safe_point_value(items, context)
                local body_aim = get_body_aim_value(items, context)

                manipulation.override(enemy, 'Override safe point', safe_point)
                manipulation.override(enemy, 'Override prefer body aim', body_aim)
            end

            if items.options:get 'Ping spike' then
                override.set(ref_ping_spike[3], items.ping_spike.value:get())
            else
                override.unset(ref_ping_spike[3])
            end

            return true
        end

        local function on_shutdown()
            reset_aimbot_helper()
        end

        local function on_aim_miss(e)
            if e.reason == 'prediction error' then
                return
            end

            local target = e.target

            if target == nil then
                return
            end

            local info = get_player_data(target, true) do
                info.misses = info.misses + 1
            end
        end

        local function on_player_spawn(e)
            local userid = client.userid_to_entindex(e.userid)

            if userid == nil then
                return
            end

            delete_player_data(userid)
        end

        local next_player_list_update = nil

        local function on_setup_command(cmd)
            if not update_aimbot_helper() then
                reset_aimbot_helper()
            end

            -- [kamidere fix] client.update_player_list() перестраивает
            -- нативный список игроков (вектор опций, строки, config_loaded
            -- у десятка контролов), а вызывался на КАЖДУЮ команду — то есть
            -- десятки раз в секунду. Именно из-за этого игра тошнила и вход
            -- на сервер растягивался. Теперь список обновляется только при
            -- открытом меню и не чаще двух раз в секунду.
            local now = globals.realtime()

            if ui.is_menu_open() and (next_player_list_update == nil
                or now >= next_player_list_update) then
                next_player_list_update = now + 0.5

                client.update_player_list()
            end
        end

        local callbacks do
            local function on_enabled(item)
                local value = item:get()

                if not value then
                    clear_player_data()
                    reset_aimbot_helper()
                end

                utils.event_callback('shutdown', on_shutdown, value)
                utils.event_callback('aim_miss', on_aim_miss, value)
                utils.event_callback('player_spawn', on_player_spawn, value)
                utils.event_callback('setup_command', on_setup_command, value)
            end

            ref.checkbox:set_callback(
                on_enabled, true
            )
        end
    end

    local peek_bot = { } do
        local ref = menu_elements.other.rage.automatic_peek

        local hitgroups_to_hitboxes = {
            ['Head'] = {0},
            ['Chest'] = {4, 5, 6},
            ['Stomach'] = {2, 3},
            ['Arms'] = {13, 14, 15, 16, 17, 18},
            ['Legs'] = {7, 8, 9, 10},
            ['Feet'] = {11, 12}
        }

        local allowed_hitboxes = {0, 5, 2, 15, 17, 9, 10}
        local active_hitboxes = {}

        local amount = 4
        local step_distance = 22

        local targeting = false
        local returning = false
        local should_return = false
        local teleport = false
        local disable_exploit = false

        local cache = {
            positions = {},
            middle_pos = vector(),
            last_returning_time = 0,
            active_point_index = 0,
            current_target = nil
        }

        local hotkeys = {
            main = false,
            force_baim = false
        }

        local visual = {
            active = false,

            values = {
                global_alpha = 0,
                pos = { },
                alpha = { }
            }
        }

        local max_step = 18

        local scope_weapons = {
            'CWeaponSSG08',
            'CWeaponAWP',
            'CWeaponG3SG1',
            'CWeaponSCAR20'
        }

        local function extend_vector(pos, length, angle)
            local rad = angle * math.pi / 180
            return vector(
                pos.x + (math.cos(rad) * length),
                pos.y + (math.sin(rad) * length),
                pos.z
            )
        end

        local function extrapolate_position(ent, origin, ticks, inverted)
            local tickinterval = globals.tickinterval()

            local sv_gravity = cvar.sv_gravity:get_float() * tickinterval
            local sv_jump_impulse = cvar.sv_jump_impulse:get_float() * tickinterval

            local p_origin, prev_origin = origin, origin

            local velocity = vector(
                entity.get_prop(ent, 'm_vecVelocity')
            )

            local gravity = velocity.z > 0 and -sv_gravity or sv_jump_impulse

            for i = 1, ticks do
                prev_origin = p_origin
                p_origin = vector(
                    p_origin.x + (inverted and -(velocity.x * tickinterval) or (velocity.x * tickinterval)),
                    p_origin.y + (inverted and -(velocity.y * tickinterval) or (velocity.y * tickinterval)),
                    p_origin.z + (inverted and -((velocity.z + gravity) * tickinterval) or (velocity.z + gravity) * tickinterval)
                )

                local fraction = client.trace_line(-1,
                    prev_origin.x, prev_origin.y, prev_origin.x,
                    p_origin.x, p_origin.y, p_origin.x
                )

                if fraction <= .99 then
                    return prev_origin
                end
            end

            return p_origin
        end

        local function set_movement(cmd, destination, local_player)
            local move_yaw = vector(vector(entity.get_origin(local_player)):to(destination):angles()).y

            cmd.in_forward = 1
            cmd.in_back = 0
            cmd.in_moveleft = 0
            cmd.in_moveright = 0
            cmd.in_speed = 0
            cmd.forwardmove = 800
            cmd.sidemove = 0
            cmd.move_yaw = move_yaw
        end

        local function update_hitboxes(element, force_baim)
            local new_hitboxes = {}
            local target_hitboxes = ui.get(element)

            local force_baim_disabled_hitgroups = {'Head', 'Arms', 'Legs', 'Feet'}

            for i = 1, #target_hitboxes do
                if force_baim and contains(force_baim_disabled_hitgroups, target_hitboxes[i]) then
                    goto continue
                end

                local hitgroup = hitgroups_to_hitboxes[target_hitboxes[i]]

                for j = 1, #hitgroup do
                    local hitbox = hitgroup[j]

                    if contains(allowed_hitboxes, hitbox) then
                        table.insert(new_hitboxes, hitbox)
                    end
                end

                ::continue::
            end

            active_hitboxes = new_hitboxes
        end

        local function skip_func(entindex, contents_mask)
            if entity.get_classname(entindex) == 'CCSPlayer' and entity.is_enemy(entindex) then
                return false
            end

            return true
        end

        local function handle_point(position, prev_position, angle, step_distance, index, view_offset, vec_mins, vec_maxs, max_step)
            local start_pos = prev_position and
                (prev_position - view_offset) or
                position

            local pos = extend_vector(
                start_pos,
                index == 0 and 0 or step_distance,
                angle
            )

            local trace_up = trace.hull(
                start_pos, start_pos + vector(0, 0, max_step), vec_mins, vec_maxs, {skip = skip_func, mask = 0x201400B}
            ).end_pos

            local trace_horizontal = trace.hull(
                vector(start_pos.x, start_pos.y, trace_up.z),
                vector(pos.x, pos.y, trace_up.z),
                vec_mins, vec_maxs, {skip = skip_func, mask = 0x201400B}
            ).end_pos

            if pos:dist2d(trace_horizontal) >= step_distance * .97 then
                return false
            end

            local trace_down = trace.hull(
                trace_horizontal,
                vector(trace_horizontal.x, trace_horizontal.y, position.z - 240),
                vec_mins, vec_maxs, {skip = skip_func, mask = 0x201400B}
            ).end_pos

            return trace_down + view_offset
        end

        local function setup_points(local_player, position, angle, amount, step_distance)
            local view_offset = vector(
                entity.get_prop(local_player, 'm_vecViewOffset')
            )

            local vec_mins = vector(
                entity.get_prop(local_player, 'm_vecMins')
            )

            local vec_maxs = vector(
                entity.get_prop(local_player, 'm_vecMaxs')
            )

            cache.positions[0] = handle_point(
                position, nil, 0,
                step_distance, 0, view_offset,
                vec_mins, vec_maxs, max_step
            )

            for i = 1, amount do
                local angle = i % 2 == 0 and angle - 90 or angle + 90

                local prev_point = cache.positions[i <= 2 and 0 or i - 2]

                if not prev_point then
                    goto continue
                end

                local point = handle_point(
                    position, prev_point, angle,
                    step_distance, i, view_offset,
                    vec_mins, vec_maxs, max_step
                )

                if not point or (prev_point and math.abs(prev_point.z - point.z) > max_step) then
                    for k = i, amount, 2 do
                        cache.positions[k] = false
                    end

                    goto continue
                end

                cache.positions[i] = point

                ::continue::
            end

            return cache.positions
        end

        local function weapon_can_fire(player, weapon)
            local lp_NextAttack = entity.get_prop(player, 'm_flNextAttack')
            local wpn_NextPrimaryAttack = entity.get_prop(weapon, 'm_flNextPrimaryAttack')

            if math.max(0, lp_NextAttack or 0, wpn_NextPrimaryAttack or 0) > globals.curtime() or entity.get_prop(weapon, 'm_iClip1') <= 0 then
                return false
            end

            return true
        end

        local function can_target(local_player, target)
            if not target then
                return false
            end

            local lp_wpn = entity.get_player_weapon(local_player)

            if not weapon_can_fire(local_player, lp_wpn) then
                return false
            end

            local check_scope =
                not ui.get(reference.ragebot.aimbot.automatic_scope)
                and contains(scope_weapons, entity.get_classname(lp_wpn))
                and entity.get_prop(local_player, 'm_bIsScoped') ~= 1

            if check_scope then
                return false
            end

            if exploit.get().active and not exploit.get().charged then
                return false
            end

            if entity.get_prop(local_player, 'm_flVelocityModifier') ~= 1 then
                return false
            end

            local esp_data = entity.get_esp_data(target) or {alpha = 0}

            if esp_data.alpha < .75 then
                return false
            end

            return true
        end

        local function trace_enemy(positions, local_player, target, hitboxes)
            if target == nil then
                return nil, 0
            end

            local target_health = entity.get_prop(target, 'm_iHealth')
            local minimum_damage = reference.get_override_damage() and reference.is_override_minimum_damage()
            and reference.get_override_damage() or reference.get_minimum_damage()

            for i = 1, #positions do
                local pos = positions[i]

                if not pos then
                    goto continue
                end

                for j = 1, #hitboxes do
                    local hitbox = hitboxes[j]
                    local hitbox_pos = vector(
                        entity.hitbox_position(target, hitbox)
                    )

                    local entindex, damage = client.trace_bullet(
                        local_player,
                        pos.x, pos.y, pos.z,
                        hitbox_pos.x, hitbox_pos.y, hitbox_pos.z,
                        hitbox == 0 --bad fix
                    )

                    --bad fix
                    if hitbox == 0 then
                        damage = damage * 4
                    end

                    if damage >= math.min(minimum_damage, target_health) and damage > 0 then
                        return pos, i
                    end
                end

                ::continue::
            end

            return nil, 0
        end

        local function on_shutdown()
            ragebot.unset(reference.ragebot.aimbot.double_tap[1])
            override.unset(reference.antiaim.other.on_shot_antiaim[1])

            override.unset(reference.ragebot.other.quick_peek_assist[1])
            override.unset(reference.ragebot.other.quick_peek_assist[2])
            override.unset(reference.ragebot.other.quick_peek_assist_mode[1])
        end

        function peek_bot:update(cmd)
            local main_key = ref.checkbox:get() and ref.hotkey:get()

            if main_key and not hotkeys.main then
                local local_player = entity.get_local_player()
                local lp_origin = vector(entity.get_origin(local_player))
                cache.middle_pos = extrapolate_position(local_player, lp_origin, 13, true)
                hotkeys.main = true
            elseif not main_key and hotkeys.main then
                override.unset(reference.ragebot.other.quick_peek_assist[1])
                override.unset(reference.ragebot.other.quick_peek_assist[2])
                override.unset(reference.ragebot.other.quick_peek_assist_mode[1])

                -- override.unset(reference.ragebot.aimbot.double_tap[1])
                -- override.unset(reference.antiaim.other.on_shot_antiaim[1])

                hotkeys.main = false
            end

            local force_baim = ui.get(reference.ragebot.aimbot.force_body_aim)

            if force_baim and not hotkeys.force_baim then
                update_hitboxes(reference.ragebot.aimbot.target_hitbox, true)
                hotkeys.force_baim = true
            elseif not force_baim and hotkeys.force_baim then
                update_hitboxes(reference.ragebot.aimbot.target_hitbox)
                hotkeys.force_baim = false
            end

            if not main_key then
                targeting = false
                returning = false
                should_return = false
                teleport = false
                disable_exploit = false
                visual.active = false
                return
            end

            override.set(reference.ragebot.other.quick_peek_assist[1], true)
            override.set(reference.ragebot.other.quick_peek_assist[2], 'Always on')

            local move_mode = ref.type:get()

            local local_player = entity.get_local_player()
            local lp_velocity = vector(entity.get_prop(local_player, 'm_vecVelocity')):length2d()
            local tickcount = globals.tickcount()

            local local_override = bit.band(entity.get_prop(local_player, 'm_fFlags'), 1) ~= 1
            or (cmd.in_forward == 1 or cmd.in_moveleft == 1 or cmd.in_moveright == 1 or cmd.in_back == 1 or cmd.in_jump == 1)

            local lp_origin = vector(entity.get_origin(local_player))
            local middle_pos = cache.middle_pos
            local dist_to_middle = middle_pos:dist2d(lp_origin)

            if (move_mode == 'Offensive' and not targeting and not returning)
            or (dist_to_middle > .15 and lp_velocity < 1.011 and lp_velocity ~= 0) then
                cache.middle_pos = lp_origin
            end

            local target = client.current_threat()
            cache.current_target = target

            local target_origin = target and vector(entity.get_origin(target)) or vector()
            local angle = target and vector(middle_pos:to(target_origin):angles()).y or vector(client.camera_angles()).y

            local positions = setup_points(local_player, middle_pos, angle, amount, step_distance)

            visual.active = true

            local active_point_pos, active_point_index = nil, 0

            if not local_override and not returning and can_target(local_player, target) then
                active_point_pos, active_point_index = trace_enemy(
                    positions, local_player, target, active_hitboxes
                )
            end

            targeting = active_point_pos ~= nil
            cache.active_point_index = active_point_index

            if targeting then
                set_movement(cmd, active_point_pos, local_player)
                returning = false
                should_return = true
                teleport = false
                disable_exploit = false
            elseif local_override then
                returning = false
                should_return = false
                teleport = false
                disable_exploit = false
            elseif should_return or move_mode == 'Defensive' then
                returning = true
                should_return = false
                teleport = true
            end

            if not returning then
                cache.last_returning_time = tickcount
            end

            if returning then
                if dist_to_middle < .15 then
                    returning = false
                    teleport = false
                    disable_exploit = false
                elseif teleport then
                    if ui.get(reference.ragebot.aimbot.double_tap[1]) and ui.get(reference.ragebot.aimbot.double_tap[2])
                    and weapon_can_fire(local_player, entity.get_player_weapon(local_player)) then
                        if tickcount - cache.last_returning_time == 1 then
                            cmd.force_defensive = true
                        elseif tickcount - cache.last_returning_time >= 7 then
                            ragebot.set(reference.ragebot.aimbot.double_tap[1], false)
                            override.set(reference.antiaim.other.on_shot_antiaim[1], false)

                            teleport = false
                            disable_exploit = true
                        end
                    elseif not (ui.get(reference.ragebot.aimbot.double_tap[1]) and ui.get(reference.ragebot.aimbot.double_tap[2]))
                    and ui.get(reference.antiaim.other.on_shot_antiaim[1]) and ui.get(reference.antiaim.other.on_shot_antiaim[2]) then
                        if not exploit.get().defensive.active then
                            override.set(reference.antiaim.other.on_shot_antiaim[1], false)

                            teleport = false
                            disable_exploit = true
                        end
                    end
                end
            end

            if not teleport then
                ragebot.unset(reference.ragebot.aimbot.double_tap[1])
                override.unset(reference.antiaim.other.on_shot_antiaim[1])
            end

            if returning then
                override.set(reference.ragebot.other.quick_peek_assist_mode[1], returning and {'Retreat on shot', 'Retreat on key release'} or nil)
            else
                override.unset(reference.ragebot.other.quick_peek_assist_mode[1])
            end

            if disable_exploit then
                ragebot.set(reference.ragebot.aimbot.double_tap[1], false)
                override.set(reference.antiaim.other.on_shot_antiaim[1], false)
            else
                ragebot.unset(reference.ragebot.aimbot.double_tap[1])
                override.unset(reference.antiaim.other.on_shot_antiaim[1])
            end
        end

        local function on_paint()
            local local_player = entity.get_local_player()

            if not entity.is_alive(local_player) then
                return
            end

            local clr = color(ref.color:get())
            local data = cache.positions
            local color_ref = {clr.r, clr.g, clr.b, 255}
            local active = visual.active and ref.options:get 'Visualize'
            local values = visual.values
            local active_point = cache.active_point_index

            values.global_alpha = motion.interp(
                values.global_alpha, active, .045
            )

            local g_alpha = values.global_alpha

            if g_alpha <= 0 then
                return
            end

            for i = 0, #data do
                local pos = data[i]

                if pos == nil then
                    goto continue
                end

                if not values.alpha[i] then
                    values.alpha[i] = 0
                end

                if not values.pos[i] then
                    values.pos[i] = vector()
                end

                values.alpha[i] = motion.interp(
                    values.alpha[i], pos and active, 0.045
                )

                local alpha = values.alpha[i]

                if alpha <= 0 then
                    goto continue
                end

                if pos then
                    local t = alpha > .15 and .02 or 0

                    values.pos[i].x = motion.interp(values.pos[i].x, pos.x, t)
                    values.pos[i].y = motion.interp(values.pos[i].y, pos.y, t)
                    values.pos[i].z = motion.interp(values.pos[i].z, pos.z - 26 + 5 * alpha + (active_point == i and 2 or 0), t)
                end

                local pos_screen = vector(renderer.world_to_screen(values.pos[i]:unpack()))

                if pos_screen.x ~= 0 then
                    local clr = active_point == i and color_ref or {clr.r, clr.g, clr.b, 100}
                    renderer.circle(pos_screen.x, pos_screen.y, clr[1], clr[2], clr[3], clr[4] * alpha, 3, 0, 1)
                end

                local prev_index = i <= 2 and 0 or i - 2
                local line_from = vector(renderer.world_to_screen(values.pos[prev_index]:unpack()))
                local line_to = vector(renderer.world_to_screen(values.pos[i]:unpack()))

                if line_from.x ~= 0 and line_to.x ~= 0 then
                    renderer.line(line_from.x, line_from.y, line_to.x, line_to.y, clr.r, clr.g, clr.b, 100 * alpha)
                end

                ::continue::
            end
        end

        local callbacks do
            local function update_event_callbacks(item)
                local value = item:get()

                if not value then
                    on_shutdown()
                end

                utils.event_callback('shutdown', on_shutdown)

                utils.event_callback('paint', on_paint, value)
                update_hitboxes(reference.ragebot.aimbot.target_hitbox)
            end

            ref.checkbox:set_callback(
                update_event_callbacks, true
            )
        end
    end

    local other_clone = { } do
        local ref = menu_elements.antiaim.features

        local HOTKEY_MODE = {
            [0] = 'Always on',
            [1] = 'On hotkey',
            [2] = 'Toggle',
            [3] = 'Off hotkey'
        }

        local function get_hotkey_value(_, mode, key)
            return HOTKEY_MODE[mode], key or 0
        end

        function other_clone:shutdown()
            override.unset(reference.antiaim.other.slow_motion[1])
            override.unset(reference.antiaim.other.slow_motion[2])

            override.unset(reference.antiaim.other.on_shot_antiaim[1])
            override.unset(reference.antiaim.other.on_shot_antiaim[2])

            override.unset(reference.antiaim.other.fake_peek[1])
            override.unset(reference.antiaim.other.fake_peek[2])
        end

        function other_clone:update()
            override.set(reference.antiaim.other.slow_motion[1], ref.slow_motion.checkbox:get())
            override.set(reference.antiaim.other.slow_motion[2], get_hotkey_value(ref.slow_motion.hotkey:get()))

            override.set(reference.antiaim.other.on_shot_antiaim[1], ref.osaa.checkbox:get())
            override.set(reference.antiaim.other.on_shot_antiaim[2], get_hotkey_value(ref.osaa.hotkey:get()))

            override.set(reference.antiaim.other.fake_peek[1], ref.fake_peek.checkbox:get())
            override.set(reference.antiaim.other.fake_peek[2], get_hotkey_value(ref.fake_peek.hotkey:get()))
        end
    end

    local function on_shutdown()
        other_clone:shutdown()

        ragebot.unset(reference.ragebot.aimbot.enabled[1])
        ragebot.unset(reference.ragebot.aimbot.double_tap[1])
    end

    local function on_setup_command(cmd)
        other_clone:shutdown()
        other_clone:update()

        ragebot.unset(reference.ragebot.aimbot.enabled[1])
        ragebot.unset(reference.ragebot.aimbot.double_tap[1])

        -- Peek bot also touches DT/OSAA. Apply automatic on-shot afterwards
        -- so it takes priority when its conditions are met.
        peek_bot:update(cmd)
        if not auto_on_shot_antiaim:update(cmd) then
            auto_discharge:update(cmd)
        end
    end

    local function on_pre_config_save()
        other_clone:shutdown()
    end

    utils.event_callback('shutdown', on_shutdown)
    utils.event_callback('setup_command', on_setup_command)
    utils.event_callback('pre_config_save', on_pre_config_save)
end

local misc do
    local drop_nades = { } do
        local ref = menu_elements.other.miscellaneous.drop_nades

        local queue = { }

        local throwing = false
        local old_state = nil

        local function clear_queue()
            for i = 1, #queue do
                queue[i] = nil
            end
        end

        local function is_allowed_class(item_class)
            if item_class == 'weapon_hegrenade' then
                return ref.grenades:get 'HE Grenade'
            end

            if item_class == 'weapon_smokegrenade' then
                return ref.grenades:get 'Smoke'
            end

            if item_class == 'weapon_incgrenade' or item_class == 'weapon_molotov' then
                return ref.grenades:get 'Molotov'
            end

            return false
        end

        local function is_weapon_allowed(weapon)
            local info = csgo_weapons(weapon)

            if info.weapon_type_int ~= 9 then
                return false
            end

            if not is_allowed_class(info.item_class) then
                return false
            end

            return true
        end

        local function update_queue(ent)
            local weapons = utils.get_player_weapons(ent)

            for i = 1, #weapons do
                local weapon = weapons[i]

                if not is_weapon_allowed(weapon) then
                    goto continue
                end

                table.insert(queue, weapon)
                ::continue::
            end
        end

        local function on_setup_command(cmd)
            local me = entity.get_local_player()

            if me == nil then
                return
            end

            local weapon = entity.get_player_weapon(me)

            if weapon == nil then
                return
            end

            local state = ref.hotkey:get()

            if old_state ~= state then
                old_state = state

                if state and not throwing then
                    clear_queue()
                    update_queue(me)

                    throwing = next(queue) ~= nil
                end
            end

            local latency = client.latency() + totime(4)

            for i = 1, #queue do
                local grenade = queue[i]

                if grenade == nil then
                    goto continue
                end

                local weapon_info = csgo_weapons(grenade)

                if weapon_info == nil then
                    goto continue
                end

                local last = i == #queue

                client.delay_call(latency * i, function()
                    client.exec(string.format(
                        'use %s; drop', weapon_info.item_class
                    ))

                    if last then
                        client.delay_call(0.1, function()
                            throwing = false
                        end)
                    end
                end)

                ::continue::
            end

            clear_queue()

            if throwing then
                local pitch, yaw = client.camera_angles()

                local offset = 0.0001

                if pitch > 0 then
                    offset = -offset
                end

                cmd.yaw = yaw
                cmd.pitch = pitch + offset

                cmd.no_choke = true
                cmd.allow_send_packet = true
            end
        end

        local callbacks do
            local function update_event_callbacks(item)
                local value = item:get()

                if not value then
                    clear_queue()
                end

                utils.event_callback(
                    'setup_command',
                    on_setup_command,
                    value
                )
            end

            ref.checkbox:set_callback(
                update_event_callbacks, true
            )
        end
    end

    local edge_quick_stop = { } do
        local ref = menu_elements.other.miscellaneous.edge_quick_stop

        local max_distance = 70
        local step_distance = 2
        local safe_step_height = 40
        local drop_depth = 40
        local outer_distance = 80
        local coyote_allowance = 20
        local blocked_directions = { }

        local function check_direction_dual(player, yaw, offset)
            local ox, oy, oz = entity.get_prop(player, "m_vecOrigin")
            local rad = math.rad(yaw + offset)
            local dx, dy = math.cos(rad), math.sin(rad)

            local safe_dist = 0
            local edge_point = nil
            local outer_safe = false

            for dist = step_distance, max_distance, step_distance do
                local fx = ox + dx * dist
                local fy = oy + dy * dist
                local fz = oz + 5

                local frac_down = select(
                    1, client.trace_line(player, fx, fy, fz, fx, fy, fz - drop_depth)
                )

                if frac_down == 1.0 or (frac_down * drop_depth) > safe_step_height then
                    edge_point = {fx, fy, fz}
                    break
                end

                safe_dist = dist
            end

            local ox2 = ox + dx * outer_distance
            local oy2 = oy + dy * outer_distance
            local oz2 = oz + 5

            local frac_outer = select(
                1, client.trace_line(player, ox2, oy2, oz2, ox2, oy2, oz2 - drop_depth)
            )

            outer_safe = not (frac_outer == 1.0 or (frac_outer * drop_depth) > safe_step_height)

            return safe_dist, edge_point, outer_safe
        end

        local function on_setup_command(cmd)
            if not ref.checkbox:get() then
                return
            end

            if not ref.hotkey:get() then
                return
            end

            local lp = entity.get_local_player()
            if not lp or not entity.is_alive(lp) then
                return
            end

            local flags = entity.get_prop(lp, "m_fFlags") or 0
            if bit.band(flags, 1) == 0 then
                return
            end

            local _, yaw = client.camera_angles()
            if not yaw then
                return
            end

            blocked_directions = {
                forward = 0, back = 0, left = 0, right = 0
            }

            local dirs = {
                forward = 0, back = 180, left = 90, right = -90
            }

            for name, ang in pairs(dirs) do
                local safe_dist, _, outer_safe = check_direction_dual(lp, yaw, ang)
                if safe_dist < max_distance then
                    if outer_safe then
                        blocked_directions[name] = safe_dist + coyote_allowance
                    else
                        blocked_directions[name] = safe_dist
                    end
                else
                    blocked_directions[name] = nil
                end
            end

            if cmd.forwardmove ~= 0 then
                local sign = cmd.forwardmove > 0 and 1 or -1
                local key = sign == 1 and "forward" or "back"
                local safe = blocked_directions[key]
                if safe and safe < max_distance then
                    cmd.forwardmove = cmd.forwardmove * (safe / max_distance)
                end
            end

            if cmd.sidemove ~= 0 then
                local sign = cmd.sidemove > 0 and 1 or -1
                local key = sign == 1 and "right" or "left"
                local safe = blocked_directions[key]
                if safe and safe < max_distance then
                    cmd.sidemove = cmd.sidemove * (safe / max_distance)
                end
            end
        end

        local callbacks do
            local function update_event_callbacks(item)
                local value = item:get()

                utils.event_callback(
                    'setup_command',
                    on_setup_command,
                    value
                )
            end

            ref.checkbox:set_callback(
                update_event_callbacks, true
            )
        end
    end

    local item_crash_fix = { } do
        local ref = menu_elements.other.miscellaneous

        local CS_UM_SendPlayerItemFound = 63

        local DispatchUserMessage_t = ffi.typeof [[
            bool(__thiscall*)(void*, int msg_type, int nFlags, int size, const void* msg)
        ]]

        local VClient018 = client.create_interface('client.dll', 'VClient018')

        local pointer = ffi.cast('uintptr_t**', VClient018)
        local vtable = ffi.cast('uintptr_t*', pointer[0])

        -- [kamidere fix] Раньше цикл шёл по втэйблу без ограничения: если
        -- нулевого слова после таблицы нет, он читал чужую память до первого
        -- нуля (долгая загрузка) или падал. Ограничиваем размер.
        local size = 0

        while size < 1024 and vtable[size] ~= 0x0 do
            size = size + 1
        end

        local hookable = size >= 39

        local hooked_vtable = ffi.new('uintptr_t[?]', size)

        for i = 0, size - 1 do
            hooked_vtable[i] = vtable[i]
        end

        local oDispatch = ffi.cast(DispatchUserMessage_t, vtable[38])

        local function hkDispatch(thisptr, msg_type, nFlags, size, msg)
            if msg_type == CS_UM_SendPlayerItemFound then
                return false
            end

            return oDispatch(thisptr, msg_type, nFlags, size, msg)
        end

        local hook_ptr = ffi.cast('uintptr_t', ffi.cast(DispatchUserMessage_t, hkDispatch))

        local function set_hook()
            if not hookable then
                return
            end

            pointer[0] = hooked_vtable
            hooked_vtable[38] = hook_ptr
        end

        local function unset_hook()
            if not hookable then
                return
            end

            hooked_vtable[38] = vtable[38]
            pointer[0] = vtable
        end

        -- [kamidere fix] Перехват ставится только когда мы уже в игре.
        -- Пока идёт коннект, каждый user message от сервера уходил бы через
        -- Lua, и вход на сервер растягивался.
        local wanted, applied = false, false

        local function refresh_hook()
            if not hookable then
                return
            end

            local enabled = wanted and entity.get_local_player() ~= nil

            if enabled == applied then
                return
            end

            if enabled then
                set_hook()
            else
                unset_hook()
            end

            applied = enabled
        end

        local callbacks do
            local function update_event_callbacks(item)
                wanted = item:get()

                refresh_hook()

                utils.event_callback('shutdown', unset_hook, wanted)
            end

            ref.item_crash_fix:set_callback(
                update_event_callbacks, true
            )

            client.set_event_callback('setup_command', refresh_hook)
            client.set_event_callback('level_init', refresh_hook)
            client.set_event_callback('cs_game_disconnected', function()
                wanted, applied = false, false

                unset_hook()
            end)
        end
    end

    local allow_duck_on_fd = { } do
        local ref = menu_elements.other.miscellaneous

        local ref_duck_peek_assist = ui.reference(
            'Rage', 'Other', 'Duck peek assist'
        )

        local should_override = false

        local function on_shutdown()
            override.unset(ref_duck_peek_assist)
        end

        local function on_setup_command(cmd)
            local me = entity.get_local_player()

            if me == nil then
                return
            end

            local duck_amount = entity.get_prop(
                me, 'm_flDuckAmount'
            )

            local should_unoverride = (
                ui.is_menu_open() or
                cmd.in_duck == 0 or
                not localplayer.is_onground
            )

            if should_unoverride then
                should_override = false
            elseif duck_amount > 0.75 then
                should_override = true
            end

            if should_override then
                override.set(ref_duck_peek_assist, 'On hotkey', 0)
            else
                override.unset(ref_duck_peek_assist)
            end
        end

        local callbacks do
            local function update_event_callbacks(item)
                local value = item:get()

                if not value then
                    override.unset(ref_duck_peek_assist)
                end

                utils.event_callback(
                    'shutdown',
                    on_shutdown,
                    value
                )

                utils.event_callback(
                    'setup_command',
                    on_setup_command,
                    value
                )
            end

            ref.allow_duck_on_fd:set_callback(
                update_event_callbacks, true
            )
        end
    end

    local reveal_enemy_team_chat = { } do
        local ref = menu_elements.other.miscellaneous

        local game_state_api = panorama.open().GameStateAPI

        local cl_mute_enemy_team = cvar.cl_mute_enemy_team
        local cl_mute_all_but_friends_and_party = cvar.cl_mute_all_but_friends_and_party

        local chat_data = { }

        local function on_player_say(e)
            local entindex = client.userid_to_entindex(e.userid)

            if not entity.is_enemy(entindex) then
                return
            end

            local xuid = game_state_api.GetPlayerXuidStringFromEntIndex(entindex)

            if game_state_api.IsSelectedPlayerMuted(xuid) then
                return
            end

            if cl_mute_enemy_team:get_int() == 1 then
                return
            end

            if cl_mute_all_but_friends_and_party:get_int() == 1 then
                return
            end

        end

        local function on_player_chat(e)
            if not entity.is_enemy(e.entity) then
                return
            end

            chat_data[e.entity] = globals.realtime()
        end

        local callbacks do
            local function update_event_callbacks(item)
                local value = item:get()

                utils.event_callback(
                    'player_say',
                    on_player_say,
                    value
                )

                utils.event_callback(
                    'player_chat',
                    on_player_chat,
                    value
                )
            end

            ref.enemy_chat_viewer:set_callback(
                update_event_callbacks, true
            )
        end
    end

    local automatic_purchase = { } do
        local ref = menu_elements.other.miscellaneous.automatic_purchase

        local mp_afterroundmoney = cvar.mp_afterroundmoney

        local primary_items = {
            ['AWP'] = 'awp',
            ['Scout'] = 'ssg08',
            ['G3SG1 / SCAR-20'] = 'scar20'
        }

        local secondary_items = {
            ['P250'] = 'p250',
            ['Elites'] = 'elite',
            ['Five-seven / Tec-9 / CZ75'] = 'fn57',
            ['Deagle / Revolver'] = 'deagle'
        }

        local equipment_items = {
            ['Kevlar'] = 'vest',
            ['Kevlar + Helmet'] = 'vesthelm',
            ['Defuse kit'] = 'defuser',
            ['HE'] = 'hegrenade',
            ['Smoke'] = 'smokegrenade',
            ['Molotov'] = 'molotov',
            ['Taser'] = 'taser'
        }

        local function should_buy()
            local me = entity.get_local_player()

            if me == nil then
                return
            end

            local account = entity.get_prop(
                me, 'm_iAccount'
            )

            if ref.options:get 'Ignore pistol round' then
                if account <= 1000 then
                    return false
                end
            end

            if ref.options:get 'Only $16k' then
                local after_round_money = mp_afterroundmoney:get_int()

                return account >= 16000
                    or after_round_money >= 16000
            end

            return true
        end

        local function should_buy_reserved()
            local me = entity.get_local_player()

            if me == nil then
                return false
            end

            local weapons = utils.get_player_weapons(me)

            for i = 1, #weapons do
                local weapon = weapons[i]

                local weapon_info = csgo_weapons(weapon)

                if weapon_info == nil then
                    goto continue
                end

                local weapon_idx = weapon_info.idx

                if weapon_idx == 9 then
                    return false
                end

                ::continue::
            end

            return true
        end

        local function buy_primary(list)
            local item = primary_items[
                ref.primary:get()
            ]

            if item == nil then
                return
            end

            if item == 'awp' then
                local function on_awp()
                    if not should_buy_reserved() then
                        return
                    end

                    local reserv = primary_items[
                        ref.alternative:get()
                    ]

                    if reserv == nil then
                        return
                    end

                    client.exec('buy ' .. reserv)
                end

                local duration = client.latency() + 0.15

                client.delay_call(duration, on_awp)
            end

            table.insert(list, item)
        end

        local function buy_secondary(list)
            local item = secondary_items[
                ref.secondary:get()
            ]

            if item ~= nil then
                table.insert(list, item)
            end
        end

        local function buy_equipment(list)
            local values = ref.equipment:get()

            for i = 1, #values do
                local value = equipment_items[
                    values[i]
                ]

                if value ~= nil then
                    table.insert(list, value)
                end
            end
        end

        local function process_buy()
            if not should_buy() then
                return
            end

            local list = { }

            buy_primary(list)
            buy_secondary(list)
            buy_equipment(list)

            local command = ''

            for i = 1, #list do
                local item = list[i]

                command = command .. string.format(
                    'buy %s;', item
                )
            end

            if command ~= '' then
                client.exec(command)
            end
        end

        local function on_round_prestart()
            client.delay_call(client.latency() + totime(8), process_buy)
        end

        local callbacks do
            local function update_event_callbacks(item)
                local value = item:get()

                utils.event_callback(
                    'round_prestart',
                    on_round_prestart,
                    value
                )
            end

            ref.checkbox:set_callback(
                update_event_callbacks, true
            )
        end
    end

    local trash_talk = { } do
        local ref = menu_elements.other.miscellaneous.trash_talk

        local phrases = {
            bait = {
                {'1', 1.0}
            },

            kill = {
                {'ʙʏ ʙᴜʏɪɴɢ ᴇᴍʙᴇʀʟᴀsʜ, ʏᴏᴜ\'ʀᴇ ʙᴜʏɪɴɢ ᴀ ᴛɪᴄᴋᴇᴛ ᴛᴏ ʜᴇʟʟ.', 0.2},
                {'𝙀𝙢𝙗𝙚𝙧𝙡𝙖𝙨𝙝 𝙥𝙧𝙚𝙢𝙞𝙪𝙢 𝙥𝙧𝙚𝙙𝙞𝙘𝙩𝙞𝙤𝙣 𝙩𝙚𝙘𝙝𝙣𝙤𝙡𝙤𝙜𝙞𝙚𝙨 ◣◢ 👑', 0.2},
                {'The Flame will never die, for I am EMBERLASH', 0.2},
                {'☾ 𝕘𝕖𝕥 𝕗𝕦𝕔𝕜𝕖𝕕 𝕓𝕪 𝕕𝕖𝕧𝕚𝕝 #𝕖𝕞𝕓𝕖𝕣𝕝𝕒𝕤𝕙 ~ 𝕟𝕖𝕥𝕨𝕠𝕣k ☾', 0.2, '1', 1.0},
                {'♥️ Очередная душа в мою копилку (◣_◢) ♥️', 0.2},
                {'теперь сам Дьявол объявил на тебя охоту #𝕖𝕞𝕓𝕖𝕣𝕝𝕒𝕤𝕙 ☾', 0.2},
                {'опять слезы? умоляй моих дьяволов выдать тебе emberlash', 0.2},
                {'1', 1.0},
                {'𝕖𝕞𝕓𝕖𝕣𝕝𝕒𝕤𝕙 𝕚𝕤 𝕥𝕙𝕖 𝕓𝕖𝕤𝕥 𝔸𝔸 𝔸𝔸 𝔸𝔸 𝔸𝔸 𝔸𝔸 𝔸𝔸 𝔸', 0.2},
                {'♆ Сливы Дьяволиц -> .𝕘𝕘/𝔼𝕞𝕓𝕖𝕣𝕝𝕒𝕤𝕙 ♆', 0.2},
                {'#𝙚𝙢𝙗𝙚𝙧𝙡𝙖𝙨𝙝 𝙘𝙤𝙙𝙚 𝙬𝙖𝙨 𝙬𝙧𝙞𝙩𝙩𝙚𝙣 𝙗𝙮 𝐵𝓁𝑜𝑜𝒹 𝑜𝒻 𝐿𝓊𝒸𝒾𝒻𝑒𝓇 ٩(×̯×)۶', 0.2},
                {'14fl peek but i still predict #mephissa predict', 0.2},
                {'1', 1.0},
                {'твоя сила – лишь иллюзия перед властью Emberlash.', 0.2},
                {'это не битва, это исповедь, emberlash выслушает все твои грехи.', 0.2},
                {'Это не борьба за выживание, это жертва Emberlash.', 0.2},
                {'1', 1.0},
                {'emberlash станет эпитафией на твоём надгробии.', 0.2},
                {'Estk came to my door last night and said emberlash best ◣◢ I say ok king 👑', 0.2},
                {'𝕘𝕠𝕕 𝕘𝕒𝕧𝕖 𝕞𝕖 𝕡𝕠𝕨𝕖𝕣 𝕠𝕗 𝕣𝕖𝕫𝕠𝕝𝕧𝕖𝕣 𝔼𝕄𝔹𝔼ℝ𝕃𝔸𝕊ℍ', 0.2},
                {'っ◔◡◔)っ ♥ enjoy die to emberlash and spectate me ♥', 0.2},
                {'1', 1.0},
                {'𝕟𝕠 𝕤𝕜𝕚𝕝𝕝 𝕟𝕖𝕖𝕕 𝕛𝕦𝕤𝕥 𝕖𝕞𝕓𝕖𝕣𝕝𝕒𝕤𝕙', 0.2},
                {'𝕚 𝕒𝕞 𝕚𝕥”𝕤 𝕕𝕠𝕟𝕥 𝕝𝕠𝕤𝕖  ◣◢ #emberlash', 0.2},
                {'god may forgive you but emberlash resolver wont (◣_◢)', 0.2},
                {'1', 1.0},
                {'𝕓𝕪 𝕤𝕚𝕘𝕟𝕚𝕟𝕘 𝕒 𝕔𝕠𝕟𝕥𝕒𝕔𝕥 𝕨𝕚𝕥𝕙 𝕥𝕙𝕖 𝕕𝕖𝕧𝕚𝕝 𝕪𝕠𝕦 𝕒𝕣𝕖 𝕕𝕠𝕠𝕞𝕖𝕕 𝕥𝕠 𝕕𝕚𝕖 #emberlash', 0.2},
                {'ＹＯＵ ＷＩＳＨ ＹＯＵ ＨＡＤ E M B E R L A S H Ｕ ＨＲＳＮ', 0.2},
                {'winning not possibility, sry #emberlash', 0.2},
                {'1', 1.0},
                {'𝙙𝙖𝙮 666 𝗲𝗺𝗯𝗲𝗿𝗹𝗮𝘀𝗵 𝙨𝙩𝙞𝙡𝙡 𝙣𝙤 𝙧𝙞𝙫𝙖𝙡𝙨', 0.2},
                {'once this game started 𝔂𝓸𝓾 𝓵𝓸𝓼𝓮𝓭 𝓪𝓵𝓻𝓮𝓭𝔂 #emberlash', 0.2},
                {'ＹＯＵ ＨＡＤ ＦＵＮ ＬＡＵＧＨＩＮＧ ＵＮＴＩＬ ＮＯＷ #emberlash', 0.2},
                {'1', 1.0},
                {'EMBERLASH SEASON ON TRƱE #WITCHHOUSE AND #EVIL RADIO vibe 2025™', 0.2},
                {'rock star lifestyle #EMBERLASH', 0.2},
                {'i love emberlash', 0.2, 'do you love it?', 1},
                {'1', 1.0},
                {'zｚＺ', 0.2, 'playing with emberlash is so boooring', 0.5},
                {'im cursed', 0.2, 'satan is watching us', 0.6},
                {'family-friendly lua -> .gg/emberlash', 0.2},
                {'1', 1.0},
                {'1', 0.5, 'теперь думай кто это написал)))', 0.8},
                {'мы летим низко', 0.2, 'в бошке храню все emberlash', 0.5},
                {'снова палю в экран', 0.5, 'снова вижу этот дискорд', 0.5, '.gg/emberlash', 0.5},
                {'1', 0.4, 'иди ты нахуй дебилина', 0.5},
                {'1', 0.4, 'ФХАФЫХАЫХФАХ', 0.5, 'бомж ты куда', 0.6},
                {'моя сила emberlash', 0.2, 'что не брикаю лцшечку', 0.5},
                {'это происходит в действительности?', 0.2, '1', 0.7},
                {'я смотрю', 0.2, 'у тебя тренировка по удачному спаму пуль, продолжай', 0.5},
                {'если бы твой скилл зависел от интеллекта', 0.2, 'ты бы и в меню не зашёл', 0.5},
                {'ты не победил', 0.2, 'я просто протестировал баг на перерождение', 0.7},
                {'1', 1.0},
                {'где тебя научили стрелять', 0.2, 'в тире для первоклассников?', 0.6},
                {'z бы тебя похвалил', 0.2, 'но ты выиграл не скиллом', 0.5, 'а везением', 0.8},
                {'ты - как бесплатный emberlash', 0.2, 'который никто не скачивает', 0.6},
                {'1', 1.0},
                {'если твои успехи в игре перевести в реальные достижения', 0.6, 'ты бы был миллионером… в минусах', 0.75},
                {'мой труп был в 100 раз полезнее команды', 0.4, 'чем ты живой', 0.5},
                {'это было настолько случайно, что даже твои родители не так удивились, когда ты родился', 0.5},
                {'1', 1.0},
                {'eсли бы IQ был оружием', 0.3, 'ты бы ходил с деревянной палкой', 0.5},
                {'ты ошибка природы', 0.3, 'и даже код игры это понимает', 0.6},
                {'каково жить с осознанием', 0.3, 'что даже удача тебя презирает?', 0.6},
                {'1', 1.0},
                {'если бы победы давали смысл жизни', 0.3, 'ты бы уже повесился', 0.4},
                {'интеллект у тиа бл такой же плоский, как шахматная доска в аду', 0.4},
                {'ты как шут', 0.2, 'пытающийся быть серьезным в компании демонов', 0.5},
                {'1', 1.0},
                {'ты меня убил', 0.2, 'как сочник', 0.4, 'который заигрался и случайно открыл портал в ад', 0.6}
            },

            death = {
                {'ну он же реально', 3, 'подрывает себя', 2.5, 'и я не могу попасть', 1.8},
                {'ты че ваще ебанутый?', 1, 'я твою мать ебал', 2, 'ебаный тупой ублюдок', 3},
                {'в этом раунде эмберлашик не прокерил', 0.5, 'значит прокерит в следующем', 1.0},
                {'опять говно убивает', 1.8, 'я просто не могу уже', 1.5},
                {'ну как ты мои антиаимы тапаешь в эмберлаше??', 0.5, 'че ебу дал?', 1.0},
                {'я не могу в тебя попасть', 0.5, 'сделаешь мне такие же пресетики?', 1.5, 'на emberlash.gs', 0.5},
                {'НУ ЧТО ТЫ ЗА ДОЛБОЕБ', 0.2, 'БЛЯДИНА ЕБАНА Я ТЬЯВОЮ МАТЬ ЕБАЛ', 1.8},
                {'сын шлюхи ебаной я просто не знаю как тебя ещё назвать', 0.9, 'за твои действия пидарас', 1.5},
                {'какой же ты ХУЕСОС', 1.8, 'НУ Я МИССАЮ ЕМУ В РУКУ А ОН ДУМАЕТ', 0.8, 'ЧТО ЭТО ЛЦ', 1.4}
            }
        }

        local phrase_count = {
            bait = 0,
            kill = 0,
            death = 0
        }

        local function say_phrases(phrase_table)
            local current_delay = 0

            for i = 1, #phrase_table, 2 do
                local message = phrase_table[i]
                local delay = phrase_table[i + 1] or 3

                current_delay = current_delay + delay
                client.delay_call(current_delay, function()
                    client.exec(('say %s'):format(message))
                end)
            end
        end

        local function on_player_death(e)
            local player, victim, attacker =
                entity.get_local_player(),
                client.userid_to_entindex(e.userid),
                client.userid_to_entindex(e.attacker)
            if not player or not victim or not attacker then
                return
            end

            if attacker == player and victim ~= player then
                phrase_count.bait = (phrase_count.bait % #phrases.bait) + 1
                phrase_count.kill = (phrase_count.kill % #phrases.kill) + 1
            elseif victim == player and attacker ~= player then
                phrase_count.death = (phrase_count.death % #phrases.death) + 1
            end

            local selected_phrases = {
                bait = phrases.bait[phrase_count.bait],
                kill = phrases.kill[phrase_count.kill],
                death = phrases.death[phrase_count.death]
            }

            local phase = nil

            if ref.type:get() == 'Kamibebra' then
                phase = selected_phrases.kill or selected_phrases.death
            end

            if ref.type:get() == 'Bait' then
                phase = selected_phrases.bait
            end

            if phase == nil then
                return
            end

            local is_kill =
                ref.events:get 'On kill' and
                attacker == player and
                victim ~= player

            local is_death =
                ref.events:get 'On death' and
                victim == player and
                attacker ~= player

            if is_kill or is_death then
                say_phrases(phase)
            end
        end

        local callbacks do
            local function update_event_callbacks(item)
                local value = item:get()

                utils.event_callback(
                    'player_death',
                    on_player_death,
                    value
                )
            end

            ref.checkbox:set_callback(
                update_event_callbacks, true
            )
        end
    end

    local console_filter = { } do
        local ref = menu_elements.other.miscellaneous

        local con_filter_enable = cvar.con_filter_enable
        local con_filter_text = cvar.con_filter_text

        local function restore_values()
            con_filter_enable:set_int(tonumber(con_filter_enable:get_string()))
            con_filter_text:set_string('')
        end
        local function update_values()
            con_filter_enable:set_raw_int(1)
            con_filter_text:set_string('[gamesense]')
        end
        local function update_loop()
            if not ref.console_filter:get() then return end
            update_values()
            client.delay_call(1, update_loop)
        end
        local callbacks do
            local function update_event_callbacks(item)
                local value = item:get()
                if not value then restore_values() end
                update_loop()
            end
            ref.console_filter:set_callback(update_event_callbacks, true)
        end
    end

    local clan_tag_spammer = { } do
        local ref = menu_elements.other.miscellaneous

        local old_text = nil

        local sequence = {
            '               ',
            '@              ',
            '#k             ',
            '|ka            ',
            '*kam           ',
            '@kami          ',
            '#kamib         ',
            '|kamibe        ',
            '*kamibeb       ',
            '@kamibebr      ',
            '#kamibebra     ',
            ' kamibebra    ',
            '  kamibebra   ',
            '   kamibebra  ',
            '    kamibebra ',
            '     kamibebra',
            '     kamibebr%',
            '      kamibeb$',
            '       kamibe&',
            '        kamib*',
            '         kami#',
            '          kam@',
            '           ka|',
            '            k%',
            '             $',
            '              '
        }

        local function set_clan_tag(text)
            if old_text ~= text then
                old_text = text

                client.set_clan_tag(text)
            end
        end

        local function unset_clan_tag()
            client.set_clan_tag('')

            client.delay_call(
                0.3, client.set_clan_tag, ''
            )
        end

        local function on_shutdown()
            unset_clan_tag()
        end

        local function on_net_update_start()
            local time = math.floor(
                globals.curtime() * 3.0
            )

            local index = time % #sequence
            local text = sequence[index + 1]

            set_clan_tag(text)
        end

        local callbacks do
            local function update_event_callbacks(item)
                local value = item:get()

                if not value then
                    unset_clan_tag()
                end

                utils.event_callback(
                    'shutdown',
                    on_shutdown,
                    value
                )

                utils.event_callback(
                    'net_update_start',
                    on_net_update_start,
                    value
                )
            end

            ref.clantag:set_callback(
                update_event_callbacks, true
            )
        end
    end

    local game_enhancer = { } do
        -- Direct adaptation of the submitted Emberlash implementation.
        local ref = menu_elements.other.miscellaneous.game_enhancer
        local fps_cvars = {
            ['Fix chams color'] = {'mat_autoexposure_max_multiplier', 0.2, 1},
            ['Disable dynamic Lighting'] = {'r_dynamiclighting', 0, 1},
            ['Disable dynamic Shadows'] = {'r_dynamic', 0, 1},
            ['Disable first-person tracers'] = {'r_drawtracers_firstperson', 0, 1},
            ['Disable ragdolls'] = {'cl_disable_ragdolls', 1, 0},
            ['Disable eye gloss'] = {'r_eyegloss', 0, 1},
            ['Disable eye movement'] = {'r_eyemove', 0, 1},
            ['Disable muzzle flash light'] = {'muzzleflash_light', 0, 1},
            ['Enable low CPU audio'] = {'dsp_slow_cpu', 1, 0},
            ['Disable bloom'] = {'mat_disable_bloom', 1, 0},
            ['Disable particles'] = {'r_drawparticles', 0, 1},
            ['Reduce breakable objects'] = {'func_break_max_pieces', 0, 15}
        }
        local function table_contains(tbl, value)
            for _, item in ipairs(tbl) do
                if item == value then return true end
            end
            return false
        end
        local function on_setup_command()
            if not ref.checkbox:get() then
                for _, data in pairs(fps_cvars) do
                    local cvar_name, boost_value, default_value = unpack(data)
                    cvar[cvar_name]:set_int(default_value)
                end
                return
            end
            local selected_boosts = ref.list:get()
            for name, data in pairs(fps_cvars) do
                local cvar_name, boost_value, default_value = unpack(data)
                cvar[cvar_name]:set_int(table_contains(selected_boosts, name) and boost_value or default_value)
            end
        end
        client.set_event_callback('setup_command', on_setup_command)
    end

    local animations = { } do
        local ref = menu_elements.other.miscellaneous.animations

        local ANIMATION_LAYER_MOVEMENT_MOVE = 6
        local ANIMATION_LAYER_LEAN = 12

        local function update_moving_legs(player, entity_info)
            local mode = ref.moving.type:get()

            if mode == 'Off' then
                return
            end

            if mode == 'Static' then
                entity.set_prop(player, 'm_flPoseParameter', 1, 0)
                override.set(reference.antiaim.other.leg_movement, 'Always slide')

                return
            end

            if mode == 'Jitter' then
                local value = utils.random_float(
                    ref.moving.min_jitter:get() * 0.01,
                    ref.moving.max_jitter:get() * 0.01
                )

                entity.set_prop(player, 'm_flPoseParameter', value, 7)
                override.set(reference.antiaim.other.leg_movement, 'Never slide')

                return
            end

            if mode == 'Alternative Jitter' then
                override.set(reference.antiaim.other.leg_movement, globals.commandack() % 3 == 0 and 'Off' or 'Always slide')
                entity.set_prop(player, 'm_flPoseParameter', 1, globals.tickcount() % 4 > 1 and 0.5 or 1)

                if not localplayer.is_moving then
                    entity.set_prop(player, 'm_flPoseParameter', utils.random_float(0.4, 0.8), 7)
                end

                return
            end

            if mode == 'Allah' then
                entity.set_prop(player, 'm_flPoseParameter', 1, 7)
                override.set(reference.antiaim.other.leg_movement, 'Never slide')

                return
            end
        end

        local function update_moving_body_lean(entity_info)
            if not ref.moving.options:get 'Body Lean' then
                return
            end

            local layer = entity_info:get_anim_overlay(ANIMATION_LAYER_LEAN)

            if layer == nil then
                return
            end

            layer.weight = ref.moving.body_lean:get() * 0.01
        end

        local function update_in_air_legs(player, entity_info)
            local mode = ref.air.type:get()

            if mode == 'Off' then
                return
            end

            if mode == 'Static' then
                entity.set_prop(player, 'm_flPoseParameter', 1, 6)

                return
            end

            if mode == 'Jitter' then
                local value = utils.random_float(
                    ref.air.min_jitter:get() * 0.01,
                    ref.air.max_jitter:get() * 0.01
                )

                entity.set_prop(player, 'm_flPoseParameter', value, 6)

                return
            end

            if mode == 'Allah' then
                local layer = entity_info:get_anim_overlay(ANIMATION_LAYER_MOVEMENT_MOVE)

                if layer == nil then
                    return
                end

                layer.weight = 1
                layer.cycle = globals.realtime() / 2 % 1

                entity.set_prop(player, 'm_flPoseParameter', 1, 6)

                return
            end
        end

        local function update_in_air_body_lean(entity_info)
            if not ref.air.options:get 'Body Lean' then
                return
            end

            local layer = entity_info:get_anim_overlay(ANIMATION_LAYER_LEAN)

            if layer == nil then
                return
            end

            layer.weight = ref.air.body_lean:get() * 0.01
        end

        local function update_pitch_on_land(player, entity_info)
            if not ref.moving.options:get 'Zero Pitch On Landing' then
                return
            end

            local animstate = entity_info:get_anim_state()

            if animstate == nil or not animstate.hit_in_ground_animation then
                return
            end

            entity.set_prop(player, 'm_flPoseParameter', 0.5, 12)
        end

        local function on_shutdown()
            override.unset(reference.antiaim.other.leg_movement)
        end

        local function on_pre_render()
            local me = entity.get_local_player()

            if me == nil then
                return
            end

            local entity_info = c_entity(me)

            if entity_info == nil then
                return
            end

            override.unset(reference.antiaim.other.leg_movement)

            if localplayer.is_onground then
                update_moving_legs(me, entity_info)
                update_moving_body_lean(entity_info)

                update_pitch_on_land(me, entity_info)
            end

            if not localplayer.is_onground then
                update_in_air_legs(me, entity_info)
                update_in_air_body_lean(entity_info)
            end
        end

        local callbacks do
            local function on_enabled(item)
                local value = item:get()

                if not value then
                    override.unset(reference.antiaim.other.leg_movement)
                end

                utils.event_callback('shutdown', on_shutdown, value)
                utils.event_callback('pre_render', on_pre_render, value)
            end

            ref.checkbox:set_callback(
                on_enabled, true
            )
        end
    end
end

local visual_manual_yaw
local antiaim do
    local buffer = { } do
        local ref = reference.antiaim.angles

        local function override_value(item, ...)
            if ... == nil then
                return
            end

            override.set(item, ...)
        end

        local Buffer = { } do
            Buffer.__index = Buffer

            function Buffer:clear()
                for k in pairs(self) do
                    self[k] = nil
                end
            end

            function Buffer:copy(target)
                for k, v in pairs(target) do
                    self[k] = v
                end
            end

            function Buffer:unset()
                override.unset(ref.roll)

                override.unset(ref.freestanding[2])
                override.unset(ref.freestanding[1])

                override.unset(ref.edge_yaw)

                override.unset(ref.freestanding_body_yaw)

                override.unset(ref.body_yaw[2])
                override.unset(ref.body_yaw[1])

                override.unset(ref.yaw[2])
                override.unset(ref.yaw[1])

                override.unset(ref.yaw_jitter[2])
                override.unset(ref.yaw_jitter[1])

                override.unset(ref.yaw_base)

                override.unset(ref.pitch[2])
                override.unset(ref.pitch[1])

                override.unset(ref.enabled)
            end

            function Buffer:set()
                if self.pitch_offset ~= nil then
                    self.pitch_offset = utils.clamp(
                        self.pitch_offset, -89, 89
                    )
                end

                if self.yaw_offset ~= nil then
                    self.yaw_offset = utils.normalize(
                        self.yaw_offset, -180, 180
                    )
                end

                if self.jitter_offset ~= nil then
                    self.jitter_offset = utils.normalize(
                        self.jitter_offset, -180, 180
                    )
                end

                if self.body_yaw_offset ~= nil then
                    self.body_yaw_offset = utils.clamp(
                        self.body_yaw_offset, -180, 180
                    )
                end

                override_value(ref.enabled, self.enabled)

                override_value(ref.pitch[1], self.pitch)
                override_value(ref.pitch[2], self.pitch_offset)

                override_value(ref.yaw_base, self.yaw_base)

                override_value(ref.yaw[1], self.yaw)
                override_value(ref.yaw[2], self.yaw_offset)

                override_value(ref.yaw_jitter[1], self.yaw_jitter)
                override_value(ref.yaw_jitter[2], self.jitter_offset)

                override_value(ref.body_yaw[1], self.body_yaw)
                override_value(ref.body_yaw[2], self.body_yaw_offset)

                override_value(ref.freestanding_body_yaw, self.freestanding_body_yaw)

                override_value(ref.edge_yaw, self.edge_yaw)

                if self.freestanding == true then
                    override_value(ref.freestanding[1], true)
                    override_value(ref.freestanding[2], 'Always on')
                elseif self.freestanding == false then
                    override_value(ref.freestanding[1], false)
                    override_value(ref.freestanding[2], 'On hotkey')
                end

                override_value(ref.roll, self.roll)
            end
        end

        setmetatable(buffer, Buffer)
    end

    local buffer_mods = { } do
        local inverts = 0
        local yaw_inverts = 0

        local inverted = false
        local yaw_inverted = false

        local delay_ticks = 0
        local yaw_delay_ticks = 0

        -- Randomized hold lengths have to be latched for the whole hold.
        -- update_yaw / update_jitter run on every command, so drawing a fresh
        -- value there moves the threshold underneath the tick counter and the
        -- hold collapses to the shortest draw instead of lasting min..max.
        local yaw_delay_random = { }
        local jitter_delay_random = nil
        local spray_by_profile = setmetatable({ }, { __mode = 'k' })

        -- Double L/R: which of the side's two angles is currently held.
        -- yaw_inverted still carries the side, so body yaw and the jitter
        -- phase keep working unchanged.
        local yaw_double_second = false

        local skitter = {
            -1, 1, 0,
            -1, 1, 0,
            -1, 0, 1,
            -1, 0, 1
        }

        -- 'Sequence': prime-length (11) multiplier cycle with uneven
        -- magnitudes - never lines up with 2/3/4-tick pattern matchers,
        -- and the varying deltas fail jitter-consistency checks that
        -- expect two alternating extremes
        local sequence_steps = {
            -1, 0.6, -0.2, 1, -0.75, 0.35, -1, 0.85, -0.5, 1, 0.1
        }

        function buffer_mods:get_yaw_inverted()
            return yaw_inverted
        end

        function buffer_mods:get_yaw_inverts()
            return yaw_inverts
        end

        -- both getters re-roll only when nothing is latched or the latched
        -- value no longer fits the sliders, so moving min/max takes effect
        -- immediately without re-rolling every tick
        function buffer_mods:get_yaw_delay_random(side, low, high)
            local value = yaw_delay_random[side]

            if value == nil or value < low or value > high then
                value = utils.random_int(low, high)
                yaw_delay_random[side] = value
            end

            return value
        end

        function buffer_mods:get_jitter_delay_random(low, high)
            local value = jitter_delay_random

            if value == nil or value < low or value > high then
                value = utils.random_int(low, high)
                jitter_delay_random = value
            end

            return value
        end

        function buffer_mods:update_inverter()
            local delay = nil

            if exploit.get().shift then
                delay = math.max(
                    1, buffer.delay or 1
                )
            end

            -- jitter delay (min/max): active with or without an exploit
            -- shift; the randomized threshold comes from update_jitter
            if buffer.jitter_delay ~= nil then
                delay = math.max(delay or 1, buffer.jitter_delay)
            end

            if delay ~= nil then
                delay_ticks = delay_ticks + 1

                if delay_ticks < delay then
                    return
                end
            end

            local should_invert = true

            if buffer.body_yaw == 'Jitter Random' then
                should_invert = utils.random_int(0, 1) == 0
            end

            inverts = inverts + 1

            if should_invert then
                inverted = not inverted
            end

            delay_ticks = 0
            jitter_delay_random = nil
        end

        function buffer_mods:update_yaw_delay()
            -- L/R delays now gate the flip with or without an exploit shift
            -- (they previously only worked while DT / hideshots was shifting)
            local delay = nil

            if exploit.get().shift then
                delay = 1
            end

            local yaw_left_delay = nil
            local yaw_right_delay = nil

            if buffer.yaw_left_delay ~= nil or buffer.yaw_right_delay ~= nil then
                yaw_left_delay = buffer.yaw_left_delay or 1
                yaw_right_delay = buffer.yaw_right_delay or 1
            end

            -- update_yaw_offset shows the LEFT angle while yaw_inverted is
            -- false, so that is the side whose delay has to gate this hold
            if not yaw_inverted and yaw_left_delay ~= nil then
                delay = yaw_left_delay
            end

            if yaw_inverted and yaw_right_delay ~= nil then
                delay = yaw_right_delay
            end

            if delay ~= nil then
                yaw_delay_ticks = yaw_delay_ticks + 1

                if yaw_delay_ticks < delay then
                    return
                end
            end

            yaw_inverts = yaw_inverts + 1

            if buffer.yaw_double == true then
                -- Double L/R: jump to one of the other three angles at
                -- random rather than alternating. The current one is
                -- excluded because re-picking it would just freeze the yaw
                -- for another hold instead of moving it.
                local current = (yaw_inverted and 2 or 0)
                    + (yaw_double_second and 1 or 0)

                local index = (current + utils.random_int(1, 3)) % 4

                yaw_inverted = index >= 2
                yaw_double_second = (index % 2) == 1
            else
                yaw_inverted = not yaw_inverted
                yaw_double_second = false
            end

            yaw_delay_ticks = 0

            yaw_delay_random.left = nil
            yaw_delay_random.right = nil
        end

        function buffer_mods:update_yaw_offset()
            if buffer.yaw_left ~= nil and buffer.yaw_right ~= nil then
                local yaw = buffer.yaw_offset or 0

                -- Double L/R drives the side from the random pick, so it owns
                -- the yaw whether or not any hold delay is configured
                local is_held = buffer.yaw_left_delay ~= nil
                    or buffer.yaw_right_delay ~= nil
                    or buffer.yaw_double == true

                if is_held then
                    local body_yaw_offset = math.abs(buffer.body_yaw_offset)

                    if not yaw_inverted then
                        local side_yaw = buffer.yaw_left

                        if yaw_double_second and buffer.yaw_left_2 ~= nil then
                            side_yaw = buffer.yaw_left_2
                        end

                        yaw = yaw + side_yaw
                    end

                    if yaw_inverted then
                        local side_yaw = buffer.yaw_right

                        if yaw_double_second and buffer.yaw_right_2 ~= nil then
                            side_yaw = buffer.yaw_right_2
                        end

                        yaw = yaw + side_yaw
                    end

                    if not yaw_inverted then
                        body_yaw_offset = -body_yaw_offset
                    end

                    buffer.body_yaw = 'Static'
                    buffer.body_yaw_offset = body_yaw_offset
                else
                    if buffer.body_yaw_offset < 0 then
                        yaw = yaw + buffer.yaw_left
                    end

                    if buffer.body_yaw_offset > 0 then
                        yaw = yaw + buffer.yaw_right
                    end
                    -- A neutral inherited body yaw has no sign. The new
                    -- defensive Side Based mode still needs an actual side.
                    if buffer.body_yaw_offset == 0 and buffer.defensive_side_based then
                        yaw = yaw + (inverted and buffer.yaw_right or buffer.yaw_left)
                    end
                end

                buffer.yaw_offset = yaw
            end

            if buffer.yaw_offset ~= nil then
                buffer.yaw_offset = wrappers.normalize_yaw(buffer.yaw_offset)
            end
        end

        function buffer_mods:update_yaw_jitter()
            local jitter_inverts = inverts
            local jitter_inverted = inverted

            if buffer.yaw_left_delay ~= nil
            or buffer.yaw_right_delay ~= nil
            or buffer.yaw_double == true then
                jitter_inverts = yaw_inverts
                jitter_inverted = yaw_inverted
            end

            -- DejaVu sets these as native GameSense yaw-jitter modes. The
            -- ordinary Builder still uses Kamidere's numeric post-processing.
            if buffer.dejavu_native_jitter and
                (buffer.yaw_jitter == 'Center' or buffer.yaw_jitter == 'Skitter') then
                return
            end

            if buffer.yaw_jitter == 'Offset' then
                local yaw = buffer.yaw_offset or 0
                local offset = buffer.jitter_offset

                buffer.yaw_jitter = 'Off'
                buffer.jitter_offset = 0

                buffer.yaw_offset = yaw + (jitter_inverted and offset or 0)

                return
            end

            if buffer.yaw_jitter == 'Center' then
                local yaw = buffer.yaw_offset or 0
                local offset = buffer.jitter_offset

                if not jitter_inverted then
                    offset = -offset
                end

                buffer.yaw_jitter = 'Off'
                buffer.jitter_offset = 0

                buffer.yaw_offset = yaw + offset / 2

                return
            end

            if buffer.yaw_jitter == 'Skitter' then
                local index = jitter_inverts % #skitter
                local multiplier = skitter[index + 1]

                local yaw = buffer.yaw_offset or 0
                local offset = buffer.jitter_offset

                buffer.yaw_jitter = 'Off'
                buffer.jitter_offset = 0

                buffer.yaw_offset = yaw + (offset * multiplier)

                return
            end

            if buffer.yaw_jitter == 'Sway' then
                -- smooth sinusoidal drift across [-offset, +offset]: the
                -- per-tick delta changes continuously, so detectors keyed on
                -- consistent alternation (FLIP/SPLIT-style) see no pattern,
                -- and yaw-history averaging tracks a position the body has
                -- already left. Cycle = full left-right-left period in ticks.
                local cycle = math.max(4, buffer.sway_cycle or 16)
                local ticks = localplayer.sent_packets or globals.tickcount()
                local phase = (ticks % cycle) / cycle

                local yaw = buffer.yaw_offset or 0
                local offset = buffer.jitter_offset

                buffer.yaw_jitter = 'Off'
                buffer.jitter_offset = 0

                buffer.yaw_offset = yaw + offset * math.sin(phase * math.pi * 2)

                return
            end

            if buffer.yaw_jitter == 'Sequence' then
                local index = jitter_inverts % #sequence_steps
                local multiplier = sequence_steps[index + 1]

                local yaw = buffer.yaw_offset or 0
                local offset = buffer.jitter_offset

                buffer.yaw_jitter = 'Off'
                buffer.jitter_offset = 0

                buffer.yaw_offset = yaw + (offset * multiplier)

                return
            end

            if buffer.yaw_jitter == 'Spray' then
                -- Antarctica's saw-tooth accumulation: +/-amount/4 each
                -- command, reset on the NEXT command after crossing 60 deg.
                local owner = buffer.modifier_owner
                local spray = owner and spray_by_profile[owner] or 0
                if spray > 60 or spray < -60 then
                    spray = 0
                end
                local slide = utils.clamp(buffer.jitter_offset or 0, -60, 60)
                spray = spray + (jitter_inverted and -slide or slide) / 4
                if owner then spray_by_profile[owner] = spray end
                buffer.yaw_offset = (buffer.yaw_offset or 0) + spray
                buffer.yaw_jitter = 'Off'
                buffer.jitter_offset = 0
                return
            end

            if buffer.yaw_jitter == 'Spin' then
                local cycle = math.max(4, buffer.sway_cycle or 16)
                local phase = ((localplayer.sent_packets or globals.tickcount()) % cycle) / cycle
                buffer.yaw_offset = (buffer.yaw_offset or 0)
                    + utils.lerp(-buffer.jitter_offset, buffer.jitter_offset, phase)
                buffer.yaw_jitter = 'Off'
                buffer.jitter_offset = 0
                return
            end

            if buffer.yaw_jitter == 'X-way' then
                local ctx = buffer.way

                if ctx ~= nil then
                    local yaw = buffer.yaw_offset or 0
                    local offset = buffer.jitter_offset

                    local index = jitter_inverts % ctx.count
                    local is_custom = ctx.offsets ~= nil

                    if is_custom then
                        buffer.yaw_offset = yaw + ctx.offsets[index + 1]
                    end

                    if not is_custom then
                        buffer.yaw_offset = yaw + utils.lerp(
                            -offset, offset, index / (ctx.count - 1)
                        )
                    end
                end

                buffer.yaw_jitter = 'Off'
                buffer.jitter_offset = 0

                return
            end
        end

        function buffer_mods:update_defensive_modifier()
            local m = buffer.def_modifier
            if m == nil then return end
            local offset = m.amount or 0
            local magnitude = math.abs(offset)
            local phase = localplayer.sent_packets or globals.tickcount()
            local is_inverted = inverted
            if buffer.yaw_left_delay ~= nil or buffer.yaw_right_delay ~= nil then
                is_inverted = yaw_inverted
            end
            local delta = 0
            if m.mode == 'Offset' then
                delta = is_inverted and offset or 0
            elseif m.mode == 'Center' then
                delta = (is_inverted and 1 or -1) * offset / 2
            elseif m.mode == 'Random' then
                delta = utils.random_int(-magnitude, magnitude)
            elseif m.mode == 'Skitter' then
                delta = offset * skitter[inverts % #skitter + 1]
            elseif m.mode == 'Spin' then
                delta = offset * (2 * ((globals.curtime() * m.speed * .1) % 1) - 1)
            elseif m.mode == 'Distortion' then
                local t = globals.curtime() * m.speed * .1 * math.pi * 2
                delta = offset * (math.sin(t) + .35 * math.sin(3 * t)) / 1.35
            elseif m.mode == 'Multi-way' then
                local ways = math.max(3, m.ways)
                delta = utils.lerp(-offset, offset, (phase % ways) / (ways - 1))
            end
            if m.randomization > 0 then
                local width = magnitude * m.randomization * .01
                delta = delta + utils.random_int(-width, width)
            end
            buffer.yaw_offset = (buffer.yaw_offset or 0) + delta
        end

        function buffer_mods:update_body_yaw()
            if buffer.body_yaw == 'Jitter' then
                local offset = buffer.body_yaw_offset

                if offset == 0 then
                    offset = 1
                end

                if not inverted then
                    offset = -offset
                end

                buffer.body_yaw = 'Static'
                buffer.body_yaw_offset = offset
            end

            if buffer.body_yaw == 'Jitter Random' then
                local offset = buffer.body_yaw_offset

                if offset == 0 then
                    offset = 1
                end

                buffer.body_yaw = 'Static'
                buffer.body_yaw_offset = inverted and offset or -offset
            end
        end
    end

    local defensive = { } do
        local function is_exploit_active()
            if reference.is_double_tap_active() then
                return true
            end

            if reference.is_on_shot_antiaim_active() then
                return true
            end

            return false
        end

        -- Per-state DejaVu animation memory. It is separate from the normal
        -- Builder and has no effect outside active defensive windows.
        local dejavu_cycles = setmetatable({ }, { __mode = 'k' })

        local function dejavu_state(items)
            local state = dejavu_cycles[items]
            if state == nil then
                state = { phase = false, spin = 0, pitch = 0, pitch_up = false }
                dejavu_cycles[items] = state
            end
            return state
        end

        local function dejavu_command(cmd)
            return cmd.command_number or globals.tickcount()
        end

        local function dejavu_jitter(items, cmd)
            local state = dejavu_state(items)
            local command = dejavu_command(cmd)
            if cmd.chokedcommands == 0 and state.phase_cmd ~= command then
                state.phase = not state.phase
                state.phase_cmd = command
            end
            return state.phase
        end

        local default = { } do
            local static_rolls = setmetatable({ }, { __mode = 'k' })

            -- Aesthetic's Static Random is latched for one defensive window,
            -- not rerolled every tick at left==max. Per-profile state and
            -- bounds checking also handle mid-window config changes.
            local function static_random(items, axis, from, to, defensive_data)
                local pair = static_rolls[items]
                if pair == nil then
                    pair = { }
                    static_rolls[items] = pair
                end
                local entry = pair[axis]
                local left = defensive_data.left or 0
                local max_left = defensive_data.max or left
                local tick = globals.tickcount()
                if entry == nil or entry.from ~= from or entry.to ~= to
                    or entry.max_left ~= max_left or left > entry.left
                    or tick - entry.tick > 1 then
                    entry = { value = utils.random_int(from, to) }
                    pair[axis] = entry
                end
                entry.from, entry.to = from, to
                entry.left, entry.max_left, entry.tick = left, max_left, tick
                return entry.value
            end

            local function defensive_progress(data)
                local max_left = data.max or 0
                if max_left <= 0 then return 0 end
                return utils.clamp(1 - data.left / max_left, 0, 1)
            end

            local function tick_stage(count)
                return (localplayer.sent_packets or globals.tickcount()) % count
            end

            function default:update_pitch(buffer, items, defensive_data, cmd)
                local value = items.pitch:get()
                if value == 'Off' then return end
                -- The original DejaVu uses native pitch for these options.
                if value == 'Up' or value == 'Down' or value == 'Minimal' then
                    buffer.pitch = value
                    return
                end
                local from = items.pitch_offset_1:get()
                local to = items.pitch_offset_2:get()
                local offset

                if value == 'Static' then
                    offset = from
                elseif value == 'Switch' then
                    local delay = math.max(1, items.pitch_offset_delay:get())
                    offset = tick_stage(delay * 2) < delay and from or to
                elseif value == 'Spin' then
                    -- Preserve Kamidere's existing triangle sweep and slider.
                    local speed = items.pitch_offset_speed:get()
                    if speed <= 0 then speed = 1 end
                    local cycle = (globals.curtime() * speed * 40) % 356
                    if cycle > 178 then cycle = 356 - cycle end
                    offset = cycle - 89
                elseif value == 'Random' then
                    offset = utils.random_int(from, to)
                elseif value == 'Sway' then
                    -- Exact Aesthetic timing and interpolation.
                    local time = globals.curtime() * items.pitch_mode_speed:get() * .1
                    offset = utils.lerp(from, to, time % 1)
                elseif value == 'Static Random' then
                    offset = static_random(items, 'pitch', from, to, defensive_data)
                elseif value == 'Cross switch' then
                    local sequence = { from, to, -from, -to }
                    offset = sequence[tick_stage(4) + 1]
                elseif value == '3-Way' or value == '5-Way' then
                    local count = value == '3-Way' and 3 or 5
                    offset = utils.lerp(from, to, tick_stage(count) / (count - 1))
                elseif value == 'Pendulum' then
                    local t = globals.curtime() * items.pitch_mode_speed:get() * .1
                    offset = utils.lerp(from, to, (1 + math.sin(t * math.pi * 2)) / 2)
                elseif value == 'Edge sweep' then
                    local t = globals.curtime() * items.pitch_mode_speed:get() * .1
                    offset = utils.lerp(from, to, 1 - math.abs((t % 2) - 1))
                elseif value == 'Distortion' then
                    local t = globals.curtime() * items.pitch_mode_speed:get() * .1 * math.pi * 2
                    local mix = (math.sin(t) + .35 * math.sin(3 * t)) / 1.35
                    offset = utils.lerp(from, to, (mix + 1) / 2)
                elseif value == 'Adaptive' then
                    offset = utils.lerp(from, to, defensive_progress(defensive_data))
                elseif value == 'Randomize Jitter' then
                    offset = utils.random_int(0, 1) == 1 and from or to
                end
                if offset == nil then return end
                if (value == 'Distortion' or value == 'Adaptive')
                    and items.pitch_randomization:get() > 0 then
                    local width = math.abs(to - from) * items.pitch_randomization:get() * .005
                    offset = offset + utils.random_int(-width, width)
                end
                buffer.pitch = 'Custom'
                buffer.pitch_offset = utils.clamp(offset, -89, 89)
            end

            function default:update_yaw(buffer, items, defensive_data, cmd)
                local value = items.yaw:get()
                local yaw_offset = items.yaw_offset:get()
                local from, to = items.yaw_offset_1:get(), items.yaw_offset_2:get()
                local yaw_random = items.yaw_random_def:get()
                local function randomize(offset)
                    if yaw_random > 0 then
                        offset = offset + utils.random_int(-yaw_random, yaw_random)
                    end
                    return offset
                end
                if value == 'Off' then return end
                if value == 'Skitter' then
                    -- DejaVu changes native jitter but keeps the inherited
                    -- base yaw from the current state profile.
                    buffer.yaw_jitter = 'Skitter'
                    buffer.jitter_offset = yaw_offset
                    buffer.body_yaw = 'Static'
                    buffer.dejavu_native_jitter = true
                    return
                end
                buffer.yaw_left, buffer.yaw_right = 0, 0
                buffer.yaw_offset = 0
                buffer.yaw_jitter, buffer.jitter_offset = 'Off', 0

                -- Existing Kamidere modes are unchanged, including their
                -- original degrees-based Randomization slider.
                if value == 'Static' then
                    buffer.yaw = '180'
                    buffer.yaw_offset = randomize(yaw_offset)
                    return
                elseif value == 'Switch' then
                    local delay = math.max(1, items.yaw_offset_delay:get())
                    local offset = tick_stage(delay * 2) < delay and from or to
                    buffer.yaw = '180'
                    buffer.yaw_offset = randomize(offset)
                    return
                elseif value == 'Left / Right' then
                    local delay = math.max(1, items.yaw_offset_delay:get())
                    local stage = math.floor((localplayer.sent_packets or 0) / delay)
                    buffer.yaw = '180'
                    buffer.yaw_offset = randomize(stage % 2 == 0 and from or to)
                    return
                elseif value == 'Spin' then
                    buffer.yaw = '180'
                    buffer.yaw_offset = globals.curtime() * (yaw_offset * 12) % 360
                    return
                elseif value == 'Random' then
                    buffer.yaw = '180'
                    buffer.yaw_offset = utils.random_int(from, to)
                    return
                end

                buffer.yaw = '180'
                if value == 'Side Based' then
                    buffer.yaw_offset = 0
                    buffer.defensive_side_based = true
                    buffer.yaw_left = randomize(-yaw_offset)
                    buffer.yaw_right = randomize(yaw_offset)
                elseif value == 'Opposite' then
                    buffer.yaw_offset = randomize(-180 + yaw_offset)
                elseif value == 'Sway' then
                    local time = globals.curtime() * items.yaw_mode_speed:get() * .1
                    buffer.yaw_offset = randomize(utils.lerp(from, to, time % 1))
                elseif value == 'Static Random' then
                    buffer.yaw_offset = static_random(items, 'yaw', from, to, defensive_data)
                elseif value == 'X-Way' then
                    local ways = items.ways_count:get()
                    local stage = tick_stage(ways)
                    if items.ways_custom:get() then
                        buffer.yaw_offset = items['way_' .. stage + 1]:get()
                    else
                        buffer.yaw_offset = utils.lerp(-yaw_offset, yaw_offset, stage / (ways - 1))
                    end
                    buffer.yaw_offset = randomize(buffer.yaw_offset)
                elseif value == 'Cross switch' then
                    local sequence = { from, to, -from, -to }
                    buffer.yaw_offset = randomize(sequence[tick_stage(4) + 1])
                elseif value == '3-Way' then
                    buffer.yaw_offset = randomize(yaw_offset * (tick_stage(3) - 1))
                elseif value == '5-Way' then
                    buffer.yaw_offset = randomize(yaw_offset * (tick_stage(5) - 2) / 2)
                elseif value == 'Wide switch' then
                    buffer.yaw_offset = randomize(tick_stage(2) == 0 and -yaw_offset or yaw_offset)
                elseif value == 'Distortion' then
                    local t = globals.curtime() * items.yaw_mode_speed:get() * .1 * math.pi * 2
                    buffer.yaw_offset = randomize(yaw_offset * (math.sin(t) + .35 * math.sin(3 * t)) / 1.35)
                elseif value == 'Freestanding' then
                    buffer.yaw_base = 'At targets'
                    buffer.freestanding = true
                    buffer.yaw_offset = randomize(0)
                elseif value == 'Adaptive' then
                    buffer.yaw_offset = randomize(utils.lerp(from, to, defensive_progress(defensive_data)))
                elseif value == 'Side jitter' then
                    -- BlueDuck uses its desync side; use Kamidere's own
                    -- inverter instead of guessing from command parity.
                    local side = buffer_mods:get_yaw_inverted()
                    buffer.yaw_offset = side and 120 or -120 + utils.random_int(-20, 20)
                elseif value == 'Defensive spin' then
                    local magnitude = math.abs(yaw_offset)
                    buffer.yaw_offset = magnitude + (defensive_data.left or 0) * (360 - magnitude * 2) / 14
                elseif value == 'Random switch' or value == 'dukbra' then
                    local stage = globals.tickcount() % 3
                    buffer.yaw_offset = stage == 1 and 180 or utils.random_int(-90, 90)
                elseif value == 'Flick 111' then
                    buffer.yaw_offset = globals.tickcount() % 6 > 3 and 111 or -111
                elseif value == 'Offset 5' then
                    buffer.yaw_offset = 5
                elseif value == 'Jitter sent' then
                    buffer.yaw_offset = dejavu_jitter(items, cmd) and yaw_offset or -yaw_offset
                    buffer.body_yaw = 'Static'
                elseif value == 'Left / Right sent' then
                    buffer.yaw_offset = dejavu_jitter(items, cmd) and from or to
                elseif value == 'Spin sent' then
                    local state = dejavu_state(items)
                    local command = dejavu_command(cmd)
                    if state.spin_cmd ~= command then
                        state.spin = state.spin + yaw_offset
                        if state.spin > 180 then state.spin = -180 end
                        if state.spin < -180 then state.spin = 180 end
                        state.spin_cmd = command
                    end
                    buffer.yaw_offset = state.spin
                    buffer.body_yaw = 'Static'
                elseif value == 'Fake Spin' then
                    buffer.yaw = 'Spin'
                    buffer.yaw_offset = 27
                elseif value == 'Forward' then
                    buffer.yaw_offset = -180
                elseif value == 'Sideways' then
                    buffer.yaw_offset = 0
                    buffer.yaw_jitter = 'Center'
                    buffer.jitter_offset = -150
                    buffer.dejavu_native_jitter = true
                end
            end

            function default:update_body_yaw(buffer, items)
                local value = items.body_yaw_def:get()
                if value == 'Off' then
                    buffer.body_yaw, buffer.body_yaw_offset = 'Static', 0
                elseif value == 'Opposite' then
                    buffer.body_yaw, buffer.body_yaw_offset = 'Opposite', 0
                else
                    buffer.body_yaw = value
                    buffer.body_yaw_offset = items.body_yaw_offset_def:get()
                end
            end

            function default:update_modifier(buffer, items)
                local mode = items.yaw_modifier:get()
                buffer.yaw_jitter, buffer.jitter_offset = 'Off', 0
                if mode == 'Off' then return end
                -- Native Gamesense does not have these extended modes. The
                -- numeric result is applied in buffer_mods, after normal AA.
                buffer.def_modifier = {
                    mode = mode,
                    amount = items.modifier_amount:get(),
                    speed = items.modifier_speed:get(),
                    randomization = items.modifier_randomization:get(),
                    ways = items.modifier_ways:get()
                }
            end

            function default:update(cmd, buffer, items, defensive_data)
                self:update_pitch(buffer, items, defensive_data, cmd)
                self:update_yaw(buffer, items, defensive_data, cmd)
                self:update_body_yaw(buffer, items)
                self:update_modifier(buffer, items)
                -- Aesthetic X-Way optional automatic body side is derived
                -- from the selected way, even if normal body yaw is inherited.
                if items.yaw:get() == 'X-Way' and items.ways_auto_body_yaw:get() then
                    local offset = buffer.yaw_offset or 0
                    buffer.body_yaw = 'Static'
                    buffer.body_yaw_offset = offset < 0 and -1 or (offset > 0 and 1 or 0)
                end
            end
        end

        local flick = { }
        local flick_legit = { }

        do
            local freestand_side = 1

            local function get_angles(player, target)
                local player_origin = vector(entity.get_origin(player))
                local target_origin = vector(entity.get_origin(target))

                return vector((target_origin - player_origin):angles())
            end

            local function update_freestand(cmd)
                local me = entity.get_local_player()

                if me == nil then
                    return
                end

                local threat = client.current_threat()

                if threat == nil then
                    return
                end

                local angles = get_angles(me, threat)

                -- threat can despawn/go dormant between current_threat()
                -- and the hitbox read - vector(nil) would error
                local sx, sy, sz = entity.hitbox_position(threat, 3)

                if sx == nil then
                    return
                end

                local eye_pos = vector(utils.get_eye_position(me))
                local stomach = vector(sx, sy, sz)

                local forward_left = vector():init_from_angles(0, angles.y + 90)
                local forward_right = vector():init_from_angles(0, angles.y - 90)

                local point_left = eye_pos + forward_left * 31
                local point_right = eye_pos + forward_right * 31

                local ent_left, damage_left = client.trace_bullet(
                    me, point_left.x, point_left.y, point_left.z,
                    stomach.x, stomach.y, stomach.z, false
                )

                local ent_right, damage_right = client.trace_bullet(
                    me, point_right.x, point_right.y, point_right.z,
                    stomach.x, stomach.y, stomach.z, false
                )

                if ent_left ~= threat then
                    damage_left = 0
                end

                if ent_right ~= threat then
                    damage_right = 0
                end

                local should_update = (
                    (damage_left > 0 or damage_right > 0)
                    and damage_left ~= damage_right
                )

                if should_update then
                    freestand_side = (damage_left > damage_right) and -1 or 1
                end
            end

            function flick:update_yaw(buffer, items)
                buffer.yaw_base = 'At targets'

                buffer.yaw = '180'
                buffer.yaw_offset = items.yaw_offset_flick:get() * freestand_side

                buffer.yaw_left = 0
                buffer.yaw_right = 0

                buffer.yaw_jitter = 'Off'
                buffer.jitter_offset = 0
            end

            function flick:update_body_yaw(buffer, items)
                buffer.body_yaw = 'Static'
                buffer.body_yaw_offset = freestand_side

                buffer.freestanding_body_yaw = false
            end

            function flick:update(cmd, buffer, items, defensive_data)
                update_freestand(cmd)

                default:update_pitch(buffer, items, defensive_data, cmd)

                self:update_yaw(buffer, items)
                self:update_body_yaw(buffer, items)

                buffer.edge_yaw = false

                buffer.roll = 0
            end

            function flick_legit:update(cmd, buffer, items)
                -- 'Flick Legit': the same freestand intelligence as Flick,
                -- dressed as a normal desync stand. Pitch is INHERITED from
                -- the state AA (no -89 chaos an observer would clock), the
                -- eye yaw stays near the target with a small cover-signed
                -- offset, and a saturated OPPOSITE body yaw keeps the normal
                -- desync silhouette. The unhittable part still comes from the
                -- defensive tickbase break plus the head sitting toward
                -- cover -- not from angles that read as "defensive spin".
                update_freestand(cmd)

                local offset = items.yaw_offset_flick_legit:get()

                buffer.yaw_base = 'At targets'

                buffer.yaw = '180'
                buffer.yaw_offset = offset * freestand_side
                    + utils.random_int(-6, 6)

                buffer.yaw_left = 0
                buffer.yaw_right = 0

                buffer.yaw_jitter = 'Off'
                buffer.jitter_offset = 0

                buffer.body_yaw = 'Static'
                buffer.body_yaw_offset = -freestand_side * 180

                buffer.edge_yaw = false

                buffer.roll = 0
            end
        end

        function defensive:apply(cmd, items)
            if items.force_defensive ~= nil and items.force_defensive:get() then
                cmd.force_defensive = true
            end

            local is_duck_peek_active = reference.is_duck_peek_assist()

            if not is_exploit_active() or is_duck_peek_active then
                return false
            end

            local exploit_data = exploit.get()
            local defensive_data = exploit_data.defensive

            if defensive_data.left <= 0 then
                return
            end

            if not items.enabled:get() then
                return false
            end

            local buffer_ctx = { }

            if items.type:get() == 'Default' then
                default:update(cmd, buffer_ctx, items, defensive_data)
            end

            if items.type:get() == 'Flick' then
                flick:update(cmd, buffer_ctx, items, defensive_data)
            end

            if items.type:get() == 'Flick Legit' then
                flick_legit:update(cmd, buffer_ctx, items)
            end

            buffer.defensive = buffer_ctx

            return true
        end
    end

    local builder = { } do
        local ref = menu_elements.antiaim.builder

        local RANDOM_YAW_DELAY_VALUE = 11

        local function update_yaw_base(items)
            if items.yaw_base == nil then
               return
            end

            local yaw_base = items.yaw_base:get()

            buffer.yaw_base = yaw_base
        end

        local extra_delay_state = setmetatable({}, {__mode = 'k'})
        local function get_extra_delay(items, side, mode, low, high, variability, flip)
            local profile = extra_delay_state[items]
            if not profile then profile = {}; extra_delay_state[items] = profile end
            local state = profile[side]
            if not state then state = {counter=0}; profile[side] = state end
            local active = (side == 'right') == buffer_mods:get_yaw_inverted()
            local changed = state.mode ~= mode or state.low ~= low or state.high ~= high
                or state.variability ~= variability
            if changed then
                state.mode, state.low, state.high, state.variability = mode,low,high,variability
                state.flip, state.value = nil,nil
            end
            -- The other side is not currently holding, so leave its phase alone.
            if not active then return state.value or low end
            if state.value ~= nil and state.flip == flip then return state.value end
            local value
            if mode == 'Fluctuate' then
                local midpoint, amplitude = (low+high)*.5, (high-low)*.5
                value = math.floor(midpoint + amplitude*math.sin(globals.curtime()*2) + .5)
            else
                -- Emberlash Logical: min, min, max; processed enemy ping parity
                -- adds one tick, with optional variability. Approximate the
                -- original using the current GameSense threat's scoreboard ping.
                value = state.counter % 3 == 2 and high or low
                state.counter = state.counter + 1
                local enemy = client.current_threat()
                local resource = entity.get_player_resource()
                local ping = enemy and resource and entity.get_prop(resource, 'm_iPing', enemy) or 0
                ping = math.floor(tonumber(ping) or 0)
                if ping % 2 == 1 then value = value + 1 end
                local deviation = math.floor(variability*.02+.5)
                if deviation > 0 then value = value + utils.random_int(-deviation,deviation) end
            end
            state.value = math.max(1, math.min(10, value))
            state.flip = flip
            return state.value
        end

        local function update_yaw(items)
            if items.yaw_type == nil then
                return
            end

            buffer.yaw_type = items.yaw_type:get()

            if buffer.yaw_type == '180' then
                buffer.yaw = '180'

                local yaw = items.yaw_180_offset:get()
                local random = items.yaw_random:get()

                if random > 0 then
                    yaw = yaw + utils.random_int(-random, random)
                end

                buffer.yaw_offset = yaw
            end

            if buffer.yaw_type == 'Left / Right' or buffer.yaw_type == 'Double L/R' then
                buffer.yaw = '180'

                local yaw_left = items.yaw_left_offset:get()
                local yaw_right = items.yaw_right_offset:get()

                local random_left = items.yaw_left_random:get()
                local random_right = items.yaw_right_random:get()

                -- local delay_left = items.yaw_left_delay:get()
                -- local delay_right = items.yaw_right_delay:get()

                -- local delay_second_left = items.yaw_left_delay_second:get()
                -- local delay_second_right = items.yaw_right_delay_second:get()

                if random_left > 0 then
                    yaw_left = yaw_left + utils.random_int(-random_left, random_left)
                end

                if random_right > 0 then
                    yaw_right = yaw_right + utils.random_int(-random_right, random_right)
                end

                buffer.yaw_left = yaw_left
                buffer.yaw_right = yaw_right

                -- Double L/R publishes a second angle per side. The pick
                -- itself lives in buffer_mods, next to the flip that drives
                -- it; here we only hand it the four candidates.
                if buffer.yaw_type == 'Double L/R'
                and items.yaw_left_offset_2 ~= nil then
                    local yaw_left_2 = items.yaw_left_offset_2:get()
                    local yaw_right_2 = items.yaw_right_offset_2:get()

                    if random_left > 0 then
                        yaw_left_2 = yaw_left_2 + utils.random_int(-random_left, random_left)
                    end

                    if random_right > 0 then
                        yaw_right_2 = yaw_right_2 + utils.random_int(-random_right, random_right)
                    end

                    buffer.yaw_left_2 = yaw_left_2
                    buffer.yaw_right_2 = yaw_right_2

                    buffer.yaw_double = true
                end

                local left_delays = 0
                local right_delays = 0

                for i = 1, 3 do
                    local list = items.yaw_left_delay[i]

                    if list == nil then
                        break
                    end

                    local delay = list.delay:get()
                    local min_delay = i == 1 and 1 or 0

                    if delay <= min_delay then
                        break
                    end

                    left_delays = left_delays + 1
                end

                for i = 1, 3 do
                    local list = items.yaw_right_delay[i]

                    if list == nil then
                        break
                    end

                    local delay = list.delay:get()
                    local min_delay = i == 1 and 1 or 0

                    if delay <= min_delay then
                        break
                    end

                    right_delays = right_delays + 1
                end

                local left_delay = nil
                local right_delay = nil

                local yaw_inverts = buffer_mods:get_yaw_inverts()
                local yaw_stage = math.floor(yaw_inverts / 2)

                local function choose_delay(side, steps_count)
                    local mode = items['yaw_' .. side .. '_delay_mode']:get()
                    if mode == 'Steps' then
                        if steps_count <= 0 then return nil end
                        local list = items['yaw_' .. side .. '_delay']
                        return list[yaw_stage % steps_count + 1].delay:get()
                    end
                    local minimum = items['yaw_' .. side .. '_delay_min']:get()
                    local maximum = items['yaw_' .. side .. '_delay_max']:get()
                    if minimum <= 0 and maximum <= 0 then return nil end
                    local low = math.max(1, minimum)
                    local high = math.max(low, maximum)
                    if mode == 'Min / Max' then
                        return buffer_mods:get_yaw_delay_random(side, low, high)
                    end
                    local variability = mode == 'Experemental'
                        and items['yaw_' .. side .. '_delay_variability']:get() or 0
                    return get_extra_delay(items, side, mode, low, high, variability, yaw_inverts)
                end
                left_delay = choose_delay('left', left_delays)
                right_delay = choose_delay('right', right_delays)

                buffer.yaw_left_delay = left_delay
                buffer.yaw_right_delay = right_delay
            end
        end

        local function update_jitter(items)
            if items.yaw_jitter == nil then
                return
            end

            local yaw_jitter = items.yaw_jitter:get()
            local jitter_offset = items.jitter_offset:get()
            if yaw_jitter == 'Spray' then
                jitter_offset = items.jitter_spray_amount:get()
            end

            if yaw_jitter ~= 'Off' then
                local random = items.jitter_random:get() * 0.01
                local random_offset = jitter_offset * random

                jitter_offset = jitter_offset + utils.random_int(
                    -random_offset, random_offset
                )
            end

            buffer.yaw_jitter = yaw_jitter
            buffer.jitter_offset = jitter_offset
            -- Separate Spray accumulators for independent Builder profiles.
            buffer.modifier_owner = items
            if (yaw_jitter == 'Sway' or yaw_jitter == 'Spin') and items.sway_cycle ~= nil then
                buffer.sway_cycle = items.sway_cycle:get()
            end

            -- jitter delay: hold each jitter phase for min..max sent packets;
            -- randomized per flip so the alternation period itself varies
            if items.jitter_delay_min ~= nil and items.jitter_delay_max ~= nil
            and yaw_jitter ~= 'Random' and yaw_jitter ~= 'Sway'
            and yaw_jitter ~= 'Spin' and yaw_jitter ~= 'Spray' then
                local delay_min = items.jitter_delay_min:get()
                local delay_max = items.jitter_delay_max:get()

                if delay_min > 0 or delay_max > 0 then
                    local low = math.max(1, delay_min)
                    local high = math.max(low, delay_max)

                    buffer.jitter_delay = buffer_mods:get_jitter_delay_random(
                        low, high
                    )
                end
            end

            if yaw_jitter == 'X-way' then
                local way_ctx = { }

                way_ctx.count = items.x_way_ways:get()

                if items.jitter_x_way:get() == 'Custom' then
                    local offsets = { }

                    for i = 1, way_ctx.count do
                        offsets[i] = items['x_way_offset_' .. i]:get()
                    end

                    way_ctx.offsets = offsets
                end

                buffer.way = way_ctx
            end
        end

        local function update_body_yaw(items)
            if items.body_yaw == nil then
                return
            end

            local body_yaw = items.body_yaw:get()
            local body_yaw_offset = items.body_yaw_offset:get()

            local freestanding_body_yaw = false

            if body_yaw ~= 'Jitter' and body_yaw ~= 'Jitter Random' then
                freestanding_body_yaw = items.freestanding_body_yaw:get()
            end

            buffer.body_yaw = body_yaw
            buffer.body_yaw_offset = body_yaw_offset

            buffer.freestanding_body_yaw = freestanding_body_yaw

            if items.delay_from ~= nil and items.delay_to ~= nil then
                local delay_from = items.delay_from:get()
                local delay_to = items.delay_to:get()

                buffer.delay = delay_from

                if delay_from > 1 and delay_to > 0 then
                    buffer.delay = utils.random_int(
                        delay_from, delay_to
                    )
                end
            end
        end

        function builder:get(state)
            local items = ref[state]

            if items == nil then
                return nil
            end

            return items
        end

        function builder:is_active_ex(items)
            local angles = items.angles

            if angles == nil then
                return false
            end

            return angles.enabled == nil
                or angles.enabled:get()
        end

        function builder:is_active(state)
            local items = self:get(state)

            if items == nil then
                return false
            end

            return self:is_active_ex(items)
        end

        function builder:apply_ex(items)
            if items == nil then
                return false
            end

            local angles = phase_manager.angles(items)

            if angles == nil then
                return false
            end

            buffer.enabled = true

            buffer.pitch = 'Default'

            update_yaw_base(angles)
            update_yaw(angles)
            update_jitter(angles)
            update_body_yaw(angles)

            return true
        end

        function builder:apply(state)
            local items = self:get(state)

            if items == nil then
                return false, nil
            end

            if not self:is_active_ex(items) then
                return false, items
            end

            local angles = items.angles

            if angles == nil then
                return false
            end

            self:apply_ex(items)
            return true, items
        end

        function builder:update(cmd)
            local states = conditions.get()
            local state = states[#states]

            if state == nil then
                return false, nil, nil
            end

            local active, items = self:apply(
                state
            )

            if not active or items == nil then
                local _, new_items = self:apply(
                    'Shared'
                )

                if new_items ~= nil then
                    items = new_items
                    state = 'Shared'
                end
            end

            return true, items, state
        end
    end

    local fakelag_clone = { } do
        local ref = menu_elements.antiaim.features.fakelag

        local HOTKEY_MODE = {
            [0] = 'Always on',
            [1] = 'On hotkey',
            [2] = 'Toggle',
            [3] = 'Off hotkey'
        }

        local function get_hotkey_value(_, mode, key)
            return HOTKEY_MODE[mode], key or 0
        end

        function fakelag_clone:update()
            override.set(reference.antiaim.fake_lag.enabled[1], ref.checkbox:get())
            override.set(reference.antiaim.fake_lag.enabled[2], get_hotkey_value(ref.hotkey:get()))

            override.set(reference.antiaim.fake_lag.amount, ref.type:get())

            override.set(reference.antiaim.fake_lag.variance, ref.variance:get())
            override.set(reference.antiaim.fake_lag.limit, ref.limit:get())
        end

        function fakelag_clone:shutdown()
            override.unset(reference.antiaim.fake_lag.enabled[1])
            override.unset(reference.antiaim.fake_lag.enabled[2])

            override.unset(reference.antiaim.fake_lag.amount)

            override.unset(reference.antiaim.fake_lag.variance)
            override.unset(reference.antiaim.fake_lag.limit)
        end
    end

    local safe_head = { } do
        local ref = menu_elements.antiaim.features.safe_head

        local function should_update()
            return ref.checkbox:get()
        end

        local function get_condition(me, threat, cmd)
            local weapon = entity.get_player_weapon(me)
            local weapon_info = weapon and csgo_weapons(weapon)
            if not weapon_info then return nil end
            local flags = entity.get_prop(me, 'm_fFlags')
            if flags == nil then return nil end
            local onground = bit.band(flags, 1) ~= 0
            local duck = entity.get_prop(me, 'm_flDuckAmount') or 0
            local crouched = duck > 0.5 or cmd.in_duck == 1
            local vx, vy = entity.get_prop(me, 'm_vecVelocity')
            local moving = vx ~= nil and vy ~= nil and vx*vx + vy*vy > 25
            local is_taser = weapon_info.idx == 31
            local is_knife = weapon_info.type == 'knife' and not is_taser
            local mx, my, mz = entity.get_origin(me)
            if not mx or not my or not mz then return nil end
            local height, distance2
            if threat then
                local tx, ty, tz = entity.get_origin(threat)
                if tx and ty and tz then
                    height = mz-tz
                    distance2 = (mx-tx)^2 + (my-ty)^2
                end
            end
            -- Select only enabled conditions; a more specific disabled entry
            -- must not hide an enabled general entry.
            if not onground and crouched then
                if is_taser and height and height > -20 and distance2 < 500*500
                    and ref.conditions:get('Air crouch taser') then return 'Air crouch taser' end
                if is_knife and ref.conditions:get('Air crouch knife') then return 'Air crouch knife' end
                if height and height > 160 and ref.conditions:get('Air crouch') then return 'Air crouch' end
                return nil
            end
            if onground and height and distance2 then
                if (not moving or crouched) and height >= 10 and distance2 > 1000*1000
                    and ref.conditions:get('Distance') then return 'Distance' end
                if crouched and height >= 48 and ref.conditions:get('Crouch') then return 'Crouch' end
                if not crouched and not moving and height >= 24 and ref.conditions:get('Standing') then return 'Standing' end
            end
            return nil
        end
        local function find_threat(me)
            local threat = client.current_threat()
            if threat and entity.is_alive(threat) and not entity.is_dormant(threat) then return threat end
            local mx,my,mz=entity.get_origin(me)
            if not mx or not my or not mz then return nil end
            local closest, best = nil, math.huge
            for _, enemy in ipairs(entity.get_players(true) or {}) do
                if entity.is_alive(enemy) and not entity.is_dormant(enemy) then
                    local x,y,z=entity.get_origin(enemy)
                    if x and y and z then
                        local d=(mx-x)^2+(my-y)^2+(mz-z)^2
                        if d < best then closest,best=enemy,d end
                    end
                end
            end
            return closest
        end

        local function update_buffer(condition)
            -- Take ownership over the ordinary builder's side-delay and
            -- freestanding state; otherwise later buffer modifiers change it.
            buffer.enabled = true
            buffer.edge_yaw, buffer.freestanding = false, false
            buffer.yaw_left_delay, buffer.yaw_right_delay = nil, nil
            buffer.yaw_double, buffer.yaw_left_2, buffer.yaw_right_2 = nil, nil, nil
            buffer.def_modifier, buffer.defensive_side_based = nil, nil
            if condition == 'Air crouch knife' then
                buffer.pitch = 'Default'
                buffer.yaw_base = 'At targets'

                buffer.yaw = '180'
                buffer.yaw_offset = 37

                buffer.yaw_left = 0
                buffer.yaw_right = 0

                buffer.yaw_jitter = 'Off'
                buffer.jitter_offset = 0

                buffer.body_yaw = 'Static'
                buffer.body_yaw_offset = 1

                buffer.freestanding_body_yaw = false

                buffer.roll = 0
                buffer.defensive = nil

                return
            end

            buffer.pitch = 'Default'
            buffer.yaw_base = 'At targets'

            buffer.yaw = '180'
            buffer.yaw_offset = 0

            buffer.yaw_left = 0
            buffer.yaw_right = 0

            buffer.yaw_jitter = 'Off'
            buffer.jitter_offset = 0

            buffer.body_yaw = 'Static'
            buffer.body_yaw_offset = 0

            buffer.freestanding_body_yaw = false

            buffer.roll = 0
            buffer.defensive = nil
        end

        local function update_spam(cmd, condition)
            if not ref.options:get 'E Spam while active' then
                return
            end

            local buffer_ctx = { }

            buffer_ctx.pitch = 'Custom'
            buffer_ctx.pitch_offset = 0

            buffer_ctx.yaw = '180'
            buffer_ctx.yaw_offset = 180

            buffer_ctx.yaw_jitter = 'Off'
            buffer_ctx.jitter_offset = 0

            buffer_ctx.body_yaw = 'Static'
            buffer_ctx.body_yaw_offset = 180
            buffer_ctx.freestanding_body_yaw = false

            cmd.force_defensive = true

            buffer.defensive = buffer_ctx
        end

        function safe_head:update(cmd)
            if not should_update() then
                return false
            end

            local me = entity.get_local_player()
            if me == nil or not entity.is_alive(me) then return false end
            local threat = find_threat(me)
            local condition = get_condition(me, threat, cmd)
            if condition == nil then return false end

            update_buffer(condition)
            update_spam(cmd, condition)

            return true
        end
    end

    local edge_yaw = { } do
        local ref = menu_elements.antiaim.features.edge_yaw

        local function get_state()
            if not localplayer.is_onground then
                return 'Air'
            end

            if localplayer.is_crouched then
                return 'Crouching'
            end

            if localplayer.is_moving then
                if reference.is_slow_motion() then
                    return 'Slow Walk'
                end

                return 'Moving'
            end

            return 'Standing'
        end

        local function is_disabled()
            return ref.disablers:get(
                get_state()
            )
        end

        local function is_enabled()
            if not ref.checkbox:get() then
                return false
            end

            if not ref.hotkey:get() then
                return false
            end

            return not is_disabled()
        end

        function edge_yaw:update(cmd)
            if not is_enabled() then
                buffer.edge_yaw = false

                return
            end

            buffer.edge_yaw = true
        end
    end

    local freestanding = { } do
        local ref = menu_elements.antiaim.features.freestanding

        local last_ack_defensive_side = nil
        local freestanding_side = nil

        local function is_value_near(value, target)
            return math.abs(target - value) <= 2.0
        end

        local function get_target_yaw(player)
            local threat = client.current_threat()

            if threat == nil then
                return nil
            end

            local player_origin = vector(
                entity.get_origin(player)
            )

            local threat_origin = vector(
                entity.get_origin(threat)
            )

            local delta = threat_origin - player_origin
            local _, yaw = delta:angles()

            return yaw - 180
        end

        local function get_approximated_side(yaw)
            if is_value_near(yaw, -90) then
                return -90
            end

            if is_value_near(yaw, 90) then
                return 90
            end

            return nil
        end

        local function get_side()
            local me = entity.get_local_player()

            if me == nil then
                return nil
            end

            local entity_data = c_entity(me)

            if entity_data == nil then
                return nil
            end

            local animstate = entity_data:get_anim_state()

            if animstate == nil then
                return nil
            end

            local target_yaw = get_target_yaw(me)

            if target_yaw == nil then
                return nil
            end

            return get_approximated_side(
                utils.normalize(animstate.eye_angles_y - target_yaw, -180, 180)
            )
        end

        local function get_state()
            if not localplayer.is_onground then
                return 'Air'
            end

            if localplayer.is_crouched then
                return 'Crouching'
            end

            if localplayer.is_moving then
                if reference.is_slow_motion() then
                    return 'Slow Walk'
                end

                return 'Moving'
            end

            return 'Standing'
        end

        local function is_disabled()
            return ref.disablers:get(
                get_state()
            )
        end

        local function is_enabled()
            if not ref.checkbox:get() then
                return false
            end

            if not ref.hotkey:get() then
                return false
            end

            return not is_disabled()
        end

        local function update_freestanding_options(cmd)
            local items = builder:get(
                'Freestanding'
            )

            -- respect the 'Override Freestanding' checkbox: the old check
            -- read items.override, a field that doesn't exist (the builder
            -- names it items.angles.enabled), so the checkbox was never
            -- consulted -- is_active_ex is the canonical gate
            if items ~= nil and not builder:is_active_ex(items) then
                items = nil
            end

            if freestanding_side ~= nil then
                buffer.pitch = 'Default'

                if items ~= nil then
                    builder:apply_ex(items)
                end
            end
        end

        function freestanding:update(cmd)
            if not is_enabled() then
                freestanding_side = nil
                return
            end

            if cmd.chokedcommands == 0 then
                freestanding_side = get_side()
            end

            buffer.freestanding = true
            update_freestanding_options(cmd)
        end
    end

    local manual_yaw = { } do
        visual_manual_yaw = manual_yaw
        local ref = menu_elements.antiaim.features.manual_yaw

        local current_dir = nil
        local hotkey_data = { }

        local dir_rotations = {
            ['left'] = -90,
            ['right'] = 90,
            ['forward'] = 180
        }

        local function handle_hotkey(item, dir)
            -- item:set 'On hotkey'

            local state = item:get()

            if hotkey_data[item.ref] == nil then
                hotkey_data[item.ref] = {
                    state = state,
                    last_time = 0
                }
            end

            local data = hotkey_data[item.ref]

            if ref.options:get 'Spam manuals' and dir ~= nil then
                local tick = globals.tickcount()

                if state and data.last_time < (tick - 11) then
                    if current_dir ~= dir then
                        current_dir = dir
                    else
                        current_dir = nil
                    end

                    data.last_time = tick
                end
            else
                if state and not data.state then
                    if current_dir ~= dir then
                        current_dir = dir
                    else
                        current_dir = nil
                    end
                end
            end

            data.state = state
        end

        local function on_paint_ui()
            handle_hotkey(ref.left, 'left')
            handle_hotkey(ref.right, 'right')
            handle_hotkey(ref.forward, 'forward')

            handle_hotkey(ref.reset, nil)
        end

        function manual_yaw:get()
            return current_dir
        end

        function manual_yaw:update(cmd, team)
            local angle = dir_rotations[
                current_dir
            ]

            if angle == nil then
                return false
            end

            buffer.enabled = true

            buffer.edge_yaw = false
            buffer.freestanding = false

            buffer.roll = 0

            buffer.defensive = nil

            if ref.options:get 'Disable yaw modifiers' then
                buffer.yaw_offset = 0

                buffer.yaw_left = 0
                buffer.yaw_right = 0

                buffer.yaw_left_delay = nil
                buffer.yaw_right_delay = nil

                buffer.yaw_jitter = 'Off'
                buffer.jitter_offset = 0
            end

            if ref.options:get 'Freestanding body' then
                buffer.yaw_left_delay = nil
                buffer.yaw_right_delay = nil

                buffer.body_yaw = 'Static'
                buffer.body_yaw_offset = 180
                buffer.freestanding_body_yaw = true
            end

            builder:apply 'Manual AA'

            local yaw = buffer.yaw_offset or 0

            buffer.yaw_base = 'Local view'
            buffer.yaw_offset = yaw + angle

            return true
        end

        local callbacks do
            local function on_enabled(item)
                local value = item:get()

                if not value then
                    current_dir = nil
                end

                utils.event_callback('paint_ui', on_paint_ui, value)
            end

            ref.checkbox:set_callback(
                on_enabled, true
            )
        end
    end

    local avoid_backstab = { } do
        local ref = menu_elements.antiaim.features.avoid_backstab

        local function is_weapon_knife(weapon)
            local weapon_info = csgo_weapons(weapon)

            if weapon_info == nil then
                return false
            end

            -- is weapon taser
            if weapon_info.idx == 31 then
                return false
            end

            if weapon_info.type ~= 'knife' then
                return false
            end

            return true
        end

        local function is_player_weapon_knife(player)
            local weapon = entity.get_player_weapon(player)

            if weapon == nil then
                return false
            end

            return is_weapon_knife(weapon)
        end

        local function get_targets(player)
            local targets = { }

            local player_team = entity.get_prop(player, 'm_iTeamNum')
            local player_resource = entity.get_player_resource()

            for i = 1, globals.maxplayers() do
                local is_connected = entity.get_prop(
                    player_resource, 'm_bConnected', i
                )

                if is_connected ~= 1 then
                    goto continue
                end

                local team = entity.get_prop(
                    player_resource, 'm_iTeam', i
                )

                if player == i or player_team == team then
                    goto continue
                end

                local is_alive = entity.get_prop(
                    player_resource, 'm_bAlive', i
                )

                if is_alive then
                    table.insert(targets, i)
                end

                ::continue::
            end

            return targets
        end

        local function get_backstab_angle(player)
            local best_delta = nil
            local best_target = nil
            local best_distancesqr = math.huge

            local origin = vector(
                entity.get_origin(player)
            )

            local me = entity.get_local_player()

            if me == nil then
                return false
            end

            local enemies = get_targets(me)

            for i = 1, #enemies do
                local enemy = enemies[i]

                if not is_player_weapon_knife(enemy) then
                    goto continue
                end

                local enemy_origin = vector(
                    entity.get_origin(enemy)
                )

                local delta = enemy_origin - origin
                local distancesqr = delta:lengthsqr()

                if distancesqr < best_distancesqr then
                    best_distancesqr = distancesqr

                    best_delta = delta
                    best_target = enemy
                end

                ::continue::
            end

            return best_target, best_distancesqr, best_delta
        end

        function avoid_backstab:update()
            if not ref.checkbox:get() then
                return
            end

            local me = entity.get_local_player()

            if me == nil then
                return false
            end

            local target, distancesqr, delta = get_backstab_angle(me)

            local max_distance = ref.distance:get()
            local max_distance_sqr = max_distance * max_distance

            if target == nil or distancesqr > max_distance_sqr then
                return false
            end

            local angle = vector(
                delta:angles()
            )

            buffer.enabled = true
            buffer.yaw_base = 'Local view'

            buffer.yaw = 'Static'
            buffer.yaw_offset = angle.y

            buffer.freestanding_body_yaw = false

            buffer.edge_yaw = false
            buffer.freestanding = false

            buffer.roll = 0

            return true
        end
    end

    local break_lc_triggers = { } do
        local ref = menu_elements.antiaim.features.break_lc_triggers

        local ACT_CSGO_RELOAD = 967

        local GetClientEntity = vtable_bind(
            'client.dll', 'VClientEntityList003',
            3, 'uint32_t(__thiscall*)(void*, int)'
        )

        local m_flFlashDuration = 0x10470 -- dumped nervar
        local m_flFlashBangTime = m_flFlashDuration - 0x10

        local function get_flashbang_time(player)
            if player == nil then
                return nil
            end

            local address = GetClientEntity(player)

            if address == nil then
                return nil
            end

            return ffi.cast('float*', address + m_flFlashBangTime)[0]
        end

        local function get_reload_time(player)
            if player == nil then
                return nil
            end

            local player_info = c_entity(player)

            if player_info == nil then
                return nil
            end

            local anim_layer = player_info:get_anim_overlay(1)

            if anim_layer == nil or anim_layer.entity == nil then
                return nil
            end

            local activity = player_info:get_sequence_activity(
                anim_layer.sequence
            )

            if activity ~= ACT_CSGO_RELOAD then
                return nil
            end

            if anim_layer.weight == 0 then
                return nil
            end

            return anim_layer.cycle
        end

        local function get_flinch(player)
            if player == nil then
                return nil
            end

            local player_info = c_entity(player)

            if player_info == nil then
                return nil
            end

            local anim_layer = player_info:get_anim_overlay(10)

            if anim_layer == nil then
                return nil
            end

            return anim_layer.weight
        end

        local function is_flashed(player)
            local flash_time = get_flashbang_time(player)

            return flash_time ~= nil
                and flash_time > 0
        end

        local function is_reloading(player)
            return get_reload_time(player) ~= nil
        end

        local function is_taking_damage(player)
            local flinch = get_flinch(player)

            return flinch ~= nil
                and flinch ~= 0
        end

        local function should_update()
            if not ref.checkbox:get() then
                return false
            end

            local me = entity.get_local_player()

            if me == nil then
                return false
            end

            if ref.states:get 'Flashed' and is_flashed(me) then
                return true
            end

            if ref.states:get 'Reloading' and is_reloading(me) then
                return true
            end

            if ref.states:get 'Taking damage' and is_taking_damage(me) then
                return true
            end

            return false
        end

        function break_lc_triggers:update(cmd)
            if not should_update() then
                return
            end

            cmd.force_defensive = 1
        end
    end

   local vanish_mode = { } do
    local ref = menu_elements.antiaim.features.vanish
    local ref_pitch = menu_elements.antiaim.features.vanish_pitch
    local ref_speed = menu_elements.antiaim.features.vanish_speed

    local PITCH_OFFSET = {
        ['Up']   = -89,
        ['Zero'] =   0,
        ['Down'] =  89
    }

    local function are_enemies_dead()
        local me = entity.get_local_player()

        if me == nil then
            return false
        end

        local my_team = entity.get_prop(me, 'm_iTeamNum')
        local player_resource = entity.get_player_resource()

        for i = 1, globals.maxplayers() do
            local is_connected = entity.get_prop(
                player_resource, 'm_bConnected', i
            )

            if is_connected ~= 1 then
                goto continue
            end

            local player_team = entity.get_prop(
                player_resource, 'm_iTeam', i
            )

            if me == i or player_team == my_team then
                goto continue
            end

            local is_alive = entity.get_prop(
                player_resource, 'm_bAlive', i
            )

            if is_alive == 1 then
                return false
            end

            ::continue::
        end

        return true
    end

    local function should_update()
        local game_rules = entity.get_game_rules()

        if game_rules == nil then
            return false
        end

        local warmup_period = entity.get_prop(
            game_rules, 'm_bWarmupPeriod'
        )

        if ref:get 'On Warmup' and warmup_period == 1 then
            return true
        end

        if ref:get 'No Enemies' and are_enemies_dead() then
            return true
        end

        return false
    end

function vanish_mode:update()
    if ref:get() == nil then
        return false
    end

    if not should_update() then
        return false
    end

    buffer.enabled = true

    buffer.pitch = 'Custom'
    buffer.pitch_offset = PITCH_OFFSET[ref_pitch:get()] or -89

    buffer.yaw = '180'
    buffer.yaw_offset = (globals.curtime() * ref_speed:get()) % 360

    -- Clear any yaw side values that might have randomization
    buffer.yaw_left = 0
    buffer.yaw_right = 0
    
    -- Clear any delay values
    buffer.yaw_left_delay = nil
    buffer.yaw_right_delay = nil

    buffer.yaw_double = nil
    buffer.yaw_left_2 = nil
    buffer.yaw_right_2 = nil

    buffer.yaw_jitter = 'Off'
    buffer.jitter_offset = 0

    buffer.body_yaw = 'Static'
    buffer.body_yaw_offset = 1

    buffer.freestanding_body_yaw = false

    buffer.defensive = nil

    buffer.edge_yaw = false
    buffer.freestanding = false

    return true
end
end


    local function update_antiaim(cmd)
        fakelag_clone:update()

        local active, items = builder:update(cmd)

        break_lc_triggers:update(cmd)

        if manual_yaw:update(cmd) then
            return
        end

        if avoid_backstab:update() then
            return
        end

        if active and items ~= nil and items.defensive ~= nil then
            defensive:apply(cmd, items.defensive)
        end

        edge_yaw:update(cmd)
        freestanding:update(cmd)

        if not safe_head:update(cmd) then
            -- SISKI
        end

        vanish_mode:update()
    end

    -- defensive verification HUD: lights up ONLY when the defensive buffer
    -- is genuinely copied onto a command, straight from the apply path --
    -- ground truth, not menu state
    local ui_def_indicator = ui.new_checkbox('LUA', 'B', 'Defensive AA indicator')
    local def_hud = { last = -1000, yaw = 0, pitch = 0, left = 0 }

    local function update_defensive(cmd)
        local list = buffer.defensive

        local is_exploit_active = (
            reference.is_double_tap_active()
            or reference.is_on_shot_antiaim_active()
        )

        if reference.is_duck_peek_assist() then
            is_exploit_active = false
        end

        if not is_exploit_active then
            return false
        end

        local exp_data = exploit.get()
        local defensive = exp_data.defensive

        local is_valid = (
            list ~= nil and
            defensive.left > 0
        )

        if not is_valid then
            return
        end

        buffer:copy(list)

        -- the defensive buffer owns the yaw completely: the state's L/R hold
        -- delays must not gate the defensive flip cadence or force the body
        -- yaw sign in update_yaw_offset (Buffer:copy merges, so nil fields
        -- in the defensive ctx can't clear these - do it explicitly)
        if list.yaw_left ~= nil then
            buffer.yaw_left_delay = nil
            buffer.yaw_right_delay = nil

            buffer.yaw_double = nil
            buffer.yaw_left_2 = nil
            buffer.yaw_right_2 = nil
        end

        def_hud.last = globals.tickcount()
        def_hud.left = defensive.left
        def_hud.yaw = list.yaw_offset or 0
        def_hud.pitch = list.pitch_offset or 0
    end

    local function update_buffer(cmd)
        update_defensive(cmd)

        if cmd.chokedcommands == 0 then
            buffer_mods:update_inverter()
            buffer_mods:update_yaw_delay()
        end

        buffer_mods:update_body_yaw()
        buffer_mods:update_yaw_jitter()
        buffer_mods:update_defensive_modifier()
        buffer_mods:update_yaw_offset()
    end

    local function on_shutdown()
        fakelag_clone:shutdown()
        buffer:unset()
    end

    local function on_pre_config_save()
        fakelag_clone:shutdown()
        buffer:unset()
    end

    local function on_setup_command(cmd)
        phase_manager.set_command(cmd)
        buffer:clear()
        buffer:unset()

        update_antiaim(cmd)
        update_buffer(cmd)

        buffer:set()
    end

    utils.event_callback('shutdown', on_shutdown)
    utils.event_callback('pre_config_save', on_pre_config_save)
    utils.event_callback('setup_command', on_setup_command)

    client.set_event_callback('paint', function()
        if not ui.get(ui_def_indicator) then
            return
        end

        local sw, sh = client.screen_size()

        -- menu-state debug: live native value vs wrapper cache for the two
        -- checkboxes that refuse to tick. live=true cache=false -> broken
        -- callback bridge (resync heals it); live=false after clicking ->
        -- the click never lands (menu geometry)
        if ui.is_menu_open() then
            local fs = menu_elements.antiaim.features.freestanding.checkbox
            local my = menu_elements.antiaim.features.manual_yaw.checkbox

            renderer.text(
                sw / 2, sh - 70, 255, 220, 100, 230, 'cb', 0,
                string.format(
                    'fs live:%s cache:%s   my live:%s cache:%s',
                    tostring(ui.get(fs.ref)), tostring(fs:get()),
                    tostring(ui.get(my.ref)), tostring(my:get())
                )
            )
        end

        local age = globals.tickcount() - def_hud.last
        local active = age <= 2

        if active then
            renderer.text(
                sw / 2, sh - 45, 60, 255, 110, 230, 'cb', 0,
                string.format(
                    'DEFENSIVE  yaw %+.0f  pitch %+.0f  (%d ticks left)',
                    def_hud.yaw, def_hud.pitch, def_hud.left
                )
            )
        else
            renderer.text(
                sw / 2, sh - 45, 140, 140, 140, 160, 'cb', 0,
                'defensive idle'
            )
        end
    end)
end

-- BlueDuck ladder modes, integrated with Kamidere's existing Misc checkbox.
-- Registered after Kamidere's own anti-aim setup_command so its ladder yaw wins.
local fast_ladder_runtime = { } do
    local ref = menu_elements.other.miscellaneous

    local function on_setup_command(cmd)
        local me = entity.get_local_player()
        if me == nil or entity.get_prop(me, 'm_MoveType') ~= 9 then
            return
        end

        local pitch, yaw = client.camera_angles()
        local forward = cmd.forwardmove or 0
        local side = cmd.sidemove or 0
        local modes = ref.fast_ladder_modes
        local rotate180 = modes:get('180') and forward == 0 and side ~= 0
        local ascending = modes:get('Ascending') and forward > 0 and
            pitch ~= nil and pitch < 45
        local descending = modes:get('Descending') and forward < 0
        if not (rotate180 or ascending or descending) then return end

        cmd.yaw = math.floor((cmd.yaw or yaw or 0) + 0.5)
        cmd.roll = 0

        if rotate180 then
            cmd.pitch = 89
            cmd.yaw = cmd.yaw + 180
            if side < 0 then
                cmd.in_moveleft, cmd.in_moveright = 0, 1
            else
                cmd.in_moveleft, cmd.in_moveright = 1, 0
            end
        end

        if ascending then
            cmd.pitch = 89
            cmd.in_moveright, cmd.in_moveleft = 1, 0
            cmd.in_forward, cmd.in_back = 0, 1
            if side == 0 then
                cmd.yaw = cmd.yaw + 90
            elseif side < 0 then
                cmd.yaw = cmd.yaw + 150
            else
                cmd.yaw = cmd.yaw + 30
            end
        end

        if descending then
            cmd.pitch = 89
            cmd.in_moveleft, cmd.in_moveright = 1, 0
            cmd.in_forward, cmd.in_back = 1, 0
            if side == 0 then
                cmd.yaw = cmd.yaw + 90
            elseif side > 0 then
                cmd.yaw = cmd.yaw + 150
            else
                cmd.yaw = cmd.yaw + 30
            end
        end
    end

    ref.fast_ladder:set_callback(function(item)
        utils.event_callback('setup_command', on_setup_command, item:get())
    end, true)
end

-- Aesthetic Render -> Kamidere Visuals. No external Lua dependencies; all changes
-- are scoped to this page and restored when their feature is disabled/unloaded.
local visual_runtime = { } do
    local v = menu_elements.other.visual
    local camera, world, hud, feedback = v.camera, v.world, v.hud, v.feedback
    local min, max, abs, floor, sin, cos = math.min, math.max, math.abs, math.floor, math.sin, math.cos
    local function clamp(value, lo, hi) return max(lo, min(hi, value)) end
    local function approach(value, target, speed)
        local t = clamp((globals.frametime() or 0.016) * speed, 0.01, 1)
        local result = value + (target - value) * t
        if abs(result - target) < 0.005 then return target end
        return result
    end
    local function col(item, factor)
        local r, g, b, a = item:get()
        return r or 255, g or 255, b or 255, clamp(floor((a or 255) * (factor or 1)), 0, 255)
    end
    local function font(name)
        return ({Default = '', Small = '-', Bold = 'b'})[name] or ''
    end
    local function text(x, y, item, flags, value, factor)
        local r, g, b, a = col(item, factor)
        renderer.text(x, y, r, g, b, a, flags or '', 0, tostring(value))
    end
    local function cvar_get(name)
        local cv = cvar[name]
        if cv == nil then return nil end
        local ok, val = pcall(cv.get_float, cv)
        if ok and type(val) == 'number' then return val end
        ok, val = pcall(cv.get_string, cv)
        return ok and tonumber(val) or nil
    end
    local saved_cvars = { }
    local function set_cvar(name, value)
        local cv = cvar[name]
        if cv == nil or type(value) ~= 'number' then return end
        if saved_cvars[name] == nil then
            saved_cvars[name] = cvar_get(name)
            if saved_cvars[name] == nil then return end
        end
        pcall(cv.set_raw_float, cv, value)
    end
    local function restore_cvar(name)
        local original = saved_cvars[name]
        if original == nil then return end
        local cv = cvar[name]
        if cv then pcall(cv.set_raw_float, cv, original) end
        saved_cvars[name] = nil
    end
    local function restore_all_cvars()
        for name in pairs(saved_cvars) do restore_cvar(name) end
    end
    local function cached_prop(cache, ent, name, ...)
        if ent == nil then return end
        local entry = cache[ent]
        if entry == nil then entry = { }; cache[ent] = entry end
        if entry[name] == nil then
            local ok, a, b, c = pcall(entity.get_prop, ent, name)
            if not ok or a == nil then return end
            entry[name] = {a, b, c}
        end
        pcall(entity.set_prop, ent, name, ...)
    end
    local function restore_props(cache)
        for ent, props in pairs(cache) do
            for name, original in pairs(props) do
                pcall(entity.set_prop, ent, name, unpack(original))
            end
            cache[ent] = nil
        end
    end
    local function restore_prop_type(cache, prop)
        for ent, props in pairs(cache) do
            if props[prop] ~= nil then
                pcall(entity.set_prop, ent, prop, unpack(props[prop]))
                props[prop] = nil
            end
        end
    end
    local function safe_ref(tab, group, name, required_type)
        local ok, a, b = pcall(ui.reference, tab, group, name)
        if not ok then return nil end
        for _, ref in pairs({a, b}) do
            local success, kind = pcall(ui.type, ref)
            if success and (required_type == nil or kind == required_type) then return ref end
        end
        return nil
    end
    local function safe_override_set(ref, value)
        if ref then pcall(override.set, ref, value) end
    end
    local function safe_override_unset(ref)
        if ref then pcall(override.unset, ref) end
    end
    local function local_player()
        local me = entity.get_local_player()
        return me ~= nil and entity.is_alive(me) and me or nil
    end

    -- Camera / aspect ratio. Cvar baseline is remembered, not assumed to be 16:9.
    local aspect = camera.aspect_ratio
    local aspect_value
    local function reset_aspect()
        restore_cvar('r_aspectratio')
        aspect_value = nil
    end
    aspect.enabled:set_callback(function(item) if not item:get() then reset_aspect() end end)

    -- Third person distance affects only a native third-person mode already
    -- selected by the player; the checkbox is not turned on automatically.
    local third = camera.third_person
    local third_ref = safe_ref('Visuals', 'Effects', 'Force third person (alive)', 'checkbox')
    local third_value
    local function reset_third()
        restore_cvar('c_mindistance')
        restore_cvar('c_maxdistance')
        safe_override_unset(third_ref)
        third_value = nil
    end
    third.enabled:set_callback(function(item) if not item:get() then reset_third() end end)

    -- Native second-zoom FOV slider; never overwrite its checkbox / hotkey.
    local zoom = camera.second_zoom
    local zoom_ref = safe_ref('Misc', 'Miscellaneous', 'Override zoom FOV', 'slider')
    zoom.enabled:set_callback(function(item)
        if not item:get() then safe_override_unset(zoom_ref) end
    end)

    -- The pre-existing Kamidere viewmodel settings now have a real backend.
    local vm = camera.viewmodel
    local vm_scope = 0
    local scoped_weapons = { }
    local sleeve_materials = { }
    local sleeve_state = false
    local function restore_scope_weapons()
        for index, data in pairs(scoped_weapons) do
            pcall(function() data.info.raw.hide_view_model_zoomed = data.original end)
            scoped_weapons[index] = nil
        end
    end
    local function update_sleeves(enable)
        if sleeve_state == enable then return end
        if enable and materialsystem and materialsystem.find_materials then
            local ok, result = pcall(materialsystem.find_materials, 'sleeve')
            if ok and type(result) == 'table' then
                for i = 1, #result do
                    local material = result[i]
                    local orig = false
                    if material.get_material_var_flag then
                        local success, value = pcall(material.get_material_var_flag, material, 2)
                        if success then orig = value end
                    end
                    sleeve_materials[material] = orig
                    pcall(material.set_material_var_flag, material, 2, true)
                end
            end
        else
            for material, original in pairs(sleeve_materials) do
                pcall(material.set_material_var_flag, material, 2, original)
                sleeve_materials[material] = nil
            end
        end
        sleeve_state = enable
    end
    local function reset_viewmodel()
        restore_scope_weapons()
        update_sleeves(false)
        for _, name in ipairs({'viewmodel_fov','viewmodel_offset_x','viewmodel_offset_y',
            'viewmodel_offset_z','cl_bobup','cl_bobamt_lat','cl_bobamt_vert','cl_righthand'}) do
            restore_cvar(name)
        end
        if cvar.cl_righthand then
            pcall(cvar.cl_righthand.set_raw_int, cvar.cl_righthand, cvar.cl_righthand:get_string() == '1' and 1 or 0)
        end
        vm_scope = 0
    end
    vm.checkbox:set_callback(function(item) if not item:get() then reset_viewmodel() end end)

    local scope = camera.custom_scope
    local scope_ref = safe_ref('Visuals', 'Effects', 'Remove scope overlay', 'checkbox')
    local scope_alpha, scope_grow, scope_rotation, scope_zoom = 0, 0, 0, nil
    local function reset_scope()
        safe_override_unset(scope_ref)
        scope_alpha, scope_grow, scope_rotation, scope_zoom = 0, 0, 0, nil
    end
    scope.enabled:set_callback(function(item) if not item:get() then reset_scope() end end)

    local function paint_ui_camera()
        if aspect.enabled:get() then
            local ratio = (aspect.value:get() or 178) * .01
            aspect_value = approach(aspect_value or cvar_get('r_aspectratio') or ratio, ratio, 12)
            set_cvar('r_aspectratio', aspect_value)
        end
        if third.enabled:get() then
            local me = local_player()
            if not me then
                safe_override_unset(third_ref)
            else
                local target = third.distance:get() or 100
                if third.wall_threshold:get() then
                    local ox, oy, oz = entity.get_origin(me)
                    local _, yaw = client.camera_angles()
                    if ox and yaw then
                        local radians = math.rad(yaw)
                        local ok, fraction = pcall(client.trace_line, me,
                            ox, oy, oz + 64, ox - cos(radians) * target,
                            oy - sin(radians) * target, oz + 64)
                        if ok and fraction and fraction < 1 then
                            target = max(0, fraction * target - 20)
                        end
                    end
                    if target < 15 then safe_override_set(third_ref, false)
                    else safe_override_unset(third_ref) end
                else
                    safe_override_unset(third_ref)
                end
                third_value = approach(third_value or cvar_get('c_mindistance') or target,
                    target, target < 15 and 30 or 12)
                set_cvar('c_mindistance', third_value)
                set_cvar('c_maxdistance', third_value)
            end
        end
        if zoom.enabled:get() and zoom_ref then
            local me = local_player()
            local weapon = me and entity.get_player_weapon(me) or nil
            if weapon and entity.get_prop(weapon, 'm_zoomLevel') == 2 then
                safe_override_set(zoom_ref, zoom.value:get())
            else
                safe_override_unset(zoom_ref)
            end
        end
    end
    local function pre_render_camera()
        if not vm.checkbox:get() then return end
        set_cvar('viewmodel_fov', vm.fov:get() * .1)
        update_sleeves(vm.additional:get('Remove sleeves'))
        local me = local_player()
        if not me then
            restore_scope_weapons()
            restore_cvar('cl_righthand')
            return
        end
        local weapon = entity.get_player_weapon(me)
        local weapon_info = weapon and csgo_weapons(weapon) or nil
        local knife = weapon_info and weapon_info.type == 'knife'
        if vm.options:get() and cvar.cl_righthand then
            local hand = cvar.cl_righthand:get_string() == '1' and 1 or 0
            pcall(cvar.cl_righthand.set_raw_int, cvar.cl_righthand, knife and (1 - hand) or hand)
        elseif cvar.cl_righthand then
            pcall(cvar.cl_righthand.set_raw_int, cvar.cl_righthand, cvar.cl_righthand:get_string() == '1' and 1 or 0)
        end
        if vm.additional:get('Viewmodel in scope') or vm.additional:get('Scope down sight') then
            if weapon_info and weapon_info.raw then
                local index = weapon_info.idx or weapon
                if scoped_weapons[index] == nil then
                    scoped_weapons[index] = {
                        info = weapon_info,
                        original = weapon_info.raw.hide_view_model_zoomed
                    }
                end
                weapon_info.raw.hide_view_model_zoomed = false
            end
        else
            restore_scope_weapons()
        end
        local x, y, z = vm.offset_x:get() * .1, vm.offset_y:get() * .1, vm.offset_z:get() * .1
        if vm.additional:get('Scope down sight') then
            vm_scope = approach(vm_scope, entity.get_prop(me, 'm_bIsScoped') == 1 and 1 or 0, 18)
            x = x + (-4.75 - x) * vm_scope
            y = y + (-5 - y) * vm_scope
            z = z + (-2 - z) * vm_scope
        else
            vm_scope = 0
        end
        if vm.additional:get('Legacy animation') then
            local vx, vy = entity.get_prop(me, 'm_vecVelocity')
            local speed = clamp(math.sqrt((vx or 0)^2 + (vy or 0)^2) / 300, 0, 1)
            set_cvar('cl_bobup', 0); set_cvar('cl_bobamt_lat', 0); set_cvar('cl_bobamt_vert', 0)
            y = y + sin(globals.realtime() * 6) * speed * .8
            z = z + sin(globals.realtime() * 3) * speed * .2
        else
            restore_cvar('cl_bobup'); restore_cvar('cl_bobamt_lat'); restore_cvar('cl_bobamt_vert')
        end
        set_cvar('viewmodel_offset_x', x)
        set_cvar('viewmodel_offset_y', y)
        set_cvar('viewmodel_offset_z', z)
    end

    -- Custom scope styles are drawn directly; no hardcoded client.dll patch.
    local function paint_scope()
        if not scope.enabled:get() then return end
        local me = local_player()
        if not me then safe_override_unset(scope_ref); return end
        local scoped = entity.get_prop(me, 'm_bIsScoped') == 1
        safe_override_set(scope_ref, true)
        local speed = scope.animations:get('Alpha') and 11 or (scope.animation_speed:get() or 20)
        scope_alpha = approach(scope_alpha, scoped and 1 or 0, speed)
        scope_grow = approach(scope_grow, scoped and 1 or 0,
            scope.animations:get('Overlay') and 11 or 100)
        scope_rotation = approach(scope_rotation,
            scope.v1_position:get() == 'Rotate' and 1 or 0, 10)
        if scope_alpha <= .001 then return end
        local sw, sh = client.screen_size()
        local cx, cy = sw / 2, sh / 2
        local r, g, b, a = col(scope.color, scope_alpha)
        local style = scope.style:get()
        if style == 'V1' then
            local length = max(0, scope.v1_size:get() * sh / 1080 * scope_grow)
            local gap = scope.v1_gap:get() * sh / 1080 * scope_grow
            local angle = scope_rotation * math.pi / 4
            local branches = {{'Right',0},{'Left',math.pi},{'Top',-math.pi/2},{'Bottom',math.pi/2}}
            for _, branch in ipairs(branches) do
                if not scope.exclude:get(branch[1]) then
                    local radians = branch[2] + angle
                    local ux, uy = cos(radians), sin(radians)
                    for d = gap, length, .75 do
                        renderer.rectangle(cx + d*ux, cy + d*uy,
                            scope.v1_thickness:get(), scope.v1_thickness:get(), r, g, b, a)
                    end
                end
            end
            return
        end
        local near = floor(scope.offset:get() * sh / 1080)
        local far = max(near + 1, floor(scope.position:get() * sh / 1080 * scope_grow))
        local length = far - near
        local fade_start = style == 'New' and scope.start_fade:get() / 100 or 0
        local function segment(x1, y1, x2, y2, horizontal)
            if style == 'Rotated' then
                local dx, dy = x2-x1, y2-y1
                for i = 1, max(1, floor(length)) do
                    local t = i / max(1,length)
                    renderer.line(x1+dx*(t-1/length), y1+dy*(t-1/length),
                        x1+dx*t, y1+dy*t, r, g, b, floor(a*(1-t)))
                end
            else
                local width = x2-x1
                local height = y2-y1
                if width < 0 then x1, width = x2, -width end
                if height < 0 then y1, height = y2, -height end
                if width < 1 then width = 1 end
                if height < 1 then height = 1 end
                if fade_start > 0 then
                    local half = floor((horizontal and width or height) * fade_start)
                    if horizontal then
                        renderer.gradient(x1,y1,max(1,half),height, r,g,b,0,r,g,b,a,true)
                        renderer.gradient(x1+half,y1,max(1,width-half),height,r,g,b,a,r,g,b,0,true)
                    else
                        renderer.gradient(x1,y1,width,max(1,half),r,g,b,0,r,g,b,a,false)
                        renderer.gradient(x1,y1+half,width,max(1,height-half),r,g,b,a,r,g,b,0,false)
                    end
                else
                    renderer.gradient(x1,y1,width,height,r,g,b, (x2 < cx or y2 < cy) and 0 or a, r,g,b, (x2 < cx or y2 < cy) and a or 0, horizontal)
                end
            end
        end
        if style == 'Rotated' then
            local inv = 1/math.sqrt(2)
            for _, dir in ipairs({{-1,-1},{1,-1},{-1,1},{1,1}}) do
                if not ((dir[1]<0 and scope.exclude:get('Left')) or
                    (dir[1]>0 and scope.exclude:get('Right')) or
                    (dir[2]<0 and scope.exclude:get('Top')) or
                    (dir[2]>0 and scope.exclude:get('Bottom'))) then
                    segment(cx+dir[1]*near*inv,cy+dir[2]*near*inv,
                        cx+dir[1]*far*inv,cy+dir[2]*far*inv,false)
                end
            end
        else
            if not scope.exclude:get('Top') then segment(cx,cy-near,cx,cy-far,false) end
            if not scope.exclude:get('Bottom') then segment(cx,cy+near,cx,cy+far,false) end
            if not scope.exclude:get('Left') then segment(cx-near,cy,cx-far,cy,true) end
            if not scope.exclude:get('Right') then segment(cx+near,cy,cx+far,cy,true) end
        end
    end
    local function override_scope_view(view)
        local me = local_player()
        local weapon = me and entity.get_player_weapon(me) or nil
        if not weapon then return end
        local level = entity.get_prop(weapon, 'm_zoomLevel') or 0
        local fallback_zoom = level == 2 and zoom_ref == nil and zoom.enabled:get()
            and zoom.value:get() or 0
        if not scope.enabled:get() or not scope.animations:get('Zoom') then
            scope_zoom = nil
            if fallback_zoom > 0 then view.fov = (view.fov or 90) - fallback_zoom end
            return
        end
        local target = (view.fov or 90) - fallback_zoom
        scope_zoom = approach(scope_zoom or target, target, 14)
        view.fov = scope_zoom
    end

    -- World / cvars and entity properties. Original values are per controller,
    -- so disabling does not reset map-provided custom tonemapping to zero.
    local world_ref = world.world_modulation
    local world_props = { }
    local ambient_cvars = {'mat_ambient_light_r','mat_ambient_light_g','mat_ambient_light_b'}
    local function restore_world()
        for _, name in ipairs(ambient_cvars) do restore_cvar(name) end
        restore_cvar('r_modelAmbientMin')
        restore_props(world_props)
    end
    world_ref.enabled:set_callback(function(item) if not item:get() then restore_world() end end)
    local light = world.light_modulation
    local light_props = { }
    light.enabled:set_callback(function(item) if not item:get() then restore_props(light_props) end end)
    local function pre_render_world()
        if world_ref.enabled:get() then
            if world_ref.wall_color:get() then
                local r, g, b, a = world_ref.wall_color_picker:get()
                local intensity = a / 128 - 1
                if intensity > 0 then intensity = intensity * (900 ^ intensity - 1) end
                set_cvar('mat_ambient_light_r', intensity > 0 and (r/255)*intensity or (1-r/255)*intensity)
                set_cvar('mat_ambient_light_g', intensity > 0 and (g/255)*intensity or (1-g/255)*intensity)
                set_cvar('mat_ambient_light_b', intensity > 0 and (b/255)*intensity or (1-b/255)*intensity)
            else
                for _, name in ipairs(ambient_cvars) do restore_cvar(name) end
            end
            set_cvar('r_modelAmbientMin', (world_ref.model_ambient:get() or 0) * .01)
            local controllers = entity.get_all('CEnvTonemapController') or { }
            for _, ent in ipairs(controllers) do
                local bloom = world_ref.bloom:get()
                if bloom and bloom >= 0 then
                    cached_prop(world_props, ent, 'm_bUseCustomBloomScale', 1)
                    cached_prop(world_props, ent, 'm_flCustomBloomScale', bloom * .01)
                else
                    restore_prop_type(world_props, 'm_bUseCustomBloomScale')
                    restore_prop_type(world_props, 'm_flCustomBloomScale')
                end
                local exposure = world_ref.exposure:get()
                if exposure and exposure >= 0 then
                    cached_prop(world_props, ent, 'm_bUseCustomAutoExposureMin', 1)
                    cached_prop(world_props, ent, 'm_bUseCustomAutoExposureMax', 1)
                    cached_prop(world_props, ent, 'm_flCustomAutoExposureMin', exposure * .001)
                    cached_prop(world_props, ent, 'm_flCustomAutoExposureMax', exposure * .001)
                else
                    for _, prop in ipairs({'m_bUseCustomAutoExposureMin','m_bUseCustomAutoExposureMax',
                        'm_flCustomAutoExposureMin','m_flCustomAutoExposureMax'}) do
                        restore_prop_type(world_props, prop)
                    end
                end
            end
        end
        if light.enabled:get() then
            for _, ent in ipairs(entity.get_all('CCascadeLight') or {}) do
                cached_prop(light_props, ent, 'm_envLightShadowDirection',
                    light.offset_x:get(), light.offset_y:get(), light.offset_z:get())
            end
        end
    end
    local function post_render_world()
        if next(light_props) then restore_props(light_props) end
    end

    -- HUD + hit feedback handlers continue below.
    local ref = hud.indicators
            local paint_indicators do
                local TITLE_NAME = 'KAMIDERA'

                local stars = {
                    { '-', '✦', 0, 0, 0.1 },
                    { '-', '✦', -3, 5, 1.3 },
                    { '+', '⋆', -9, -16, 0.4 },
                    { '-', '✦', -1, -1, 0.2 },
                    { '+', '⋆', -3, -10, 1.5 },
                    { '+', '⋆', -6, -15, 0.7 },
                }

                local alpha_value = 0.0
                local align_value = 0.0

                local baim_value = 0.0

                local dt_value = 0.0
                local osaa_value = 0.0

                local charge_value = 0.0

                local function is_grenade(weapon)
                    local weapon_info = csgo_weapons(weapon)

                    if weapon_info == nil then
                        return false
                    end

                    return weapon_info.type == 'grenade'
                end

                local function get_state()
                    local manual_yaw = visual_manual_yaw and visual_manual_yaw:get()

                    if manual_yaw ~= nil then
                        local str = manual_yaw:upper()

                        return string.format(
                            'MANUAL %s', str
                        )
                    end

                    if reference.is_freestanding() then
                        return 'FREESTAND'
                    end

                    if not localplayer.is_onground then
                        if localplayer.is_crouched then
                            return 'AIR-CROUCH'
                        end

                        return 'AIR'
                    end

                    if localplayer.is_crouched then
                        if localplayer.is_moving then
                            return 'CROUCH-MOVE'
                        end

                        return 'CROUCH'
                    end

                    if localplayer.is_moving then
                        if reference.is_slow_motion() then
                            return 'SLOWING'
                        end

                        return 'MOVING'
                    end

                    return 'STANDING'
                end

                local function draw_stars(position, r1, g1, b1, a1, r2, g2, b2, a2)
                    local time = -globals.realtime()
                    local x, y = position.x + 4, position.y

                    local sizes, len = { }, #stars
                    local width, height = 0, 0

                    for i = 1, len do
                        local data = stars[i]

                        local measure = vector(
                            renderer.measure_text(data[1], data[2])
                        )

                        if measure == nil then
                            return
                        end

                        width = width + (measure.x + data[3])
                        height = math.max(height, measure.y + data[4])

                        sizes[i] = measure
                    end

                    x = round(x - (width * 0.5) * (1 - align_value))

                    local pct = 0.0
                    local div = 1 / (len - 1)

                    local style = ref.style:get()

                    for i = 1, len do
                        local star = stars[i]
                        local size = sizes[i]

                        local flags = star[1]
                        local text = star[2]

                        local offset_x = star[3]
                        local offset_y = star[4]

                        local phase = star[5]

                        local phase_value = math.sin(time * phase) do
                            phase_value = phase_value * 0.5 + 0.5
                            phase_value = phase_value * 0.5 + 0.3
                        end

                        if style == 'Default' then
                            text = text_anims.gradient(
                                text, (time + pct) * 1.25,
                                r1, g1, b1, a1,
                                r2, g2, b2, a2
                            )
                        end

                        if style == 'Astolfo' then
                            text = text_anims.astolfo(
                                text, (time + pct) * 0.5,
                                0.5, 0.4, 1.0, 0.5
                            )
                        end

                        renderer.text(
                            x + offset_x, y + offset_y,
                            200, 200, 200, a1 * phase_value,
                            flags, nil, text
                        )

                        x = x + size.x + offset_x

                        pct = pct + div
                    end

                    position.y = position.y + height * 0.5
                end

                local function draw_state(position, r, g, b, a, alpha)
                    local text, flags = get_state(), '-'

                    local measure = vector(
                        renderer.measure_text(flags, text)
                    )

                    if measure == nil then
                        return
                    end

                    local x, y = position.x, position.y do
                        x = round(x - (measure.x * 0.5) * (1 - align_value))
                    end

                    renderer.text(x, y, r, g, b, a * alpha, flags, nil, text)

                    position.y = position.y + round(measure.y)
                end

                local function draw_title(position, r1, g1, b1, a1, r2, g2, b2, a2)
                    local text, flags = TITLE_NAME, '-'

                    local measure = vector(
                        renderer.measure_text(flags, text)
                    )

                    if measure == nil then
                        return
                    end

                    local time = -globals.realtime()
                    local style = ref.style:get()

                    if style == 'Default' then
                        text = text_anims.gradient(
                            text, time * 1.25,
                            r1, g1, b1, a1,
                            r2, g2, b2, a2
                        )
                    end

                    if style == 'Astolfo' then
                        text = text_anims.astolfo(
                            text, time * 0.5,
                            0.5, 0.4, 1.0, 0.5
                        )
                    end

                    local x, y = position.x, position.y do
                        x = round(x - (measure.x * 0.5) * (1 - align_value))
                    end

                    renderer.text(x, y, r1, g1, b1, a1, flags, nil, text)

                    position.y = position.y + measure.y
                end

                local function draw_double_tap(position, r, g, b, a, value, alpha)
                    local text, flags = 'DT', '-'

                    local measure = vector(
                        renderer.measure_text(flags, text)
                    )

                    if measure == nil then
                        return
                    end

                    local x, y = position.x, position.y do
                        x = round(x - (measure.x * 0.5) * (1 - align_value))
                    end

                    r = utils.lerp(255, r, charge_value)
                    g = utils.lerp(0, g, charge_value)
                    b = utils.lerp(50, b, charge_value)

                    a = a * value * alpha

                    renderer.text(x, y, r, g, b, a, flags, nil, text)

                    position.y = position.y + round(measure.y * value)
                end

                local function draw_onshot_antiaim(position, r, g, b, a, value, alpha)
                    local text, flags = 'OSAA', '-'

                    local measure = vector(
                        renderer.measure_text(flags, text)
                    )

                    if measure == nil then
                        return
                    end

                    local x, y = position.x, position.y do
                        x = round(x - (measure.x * 0.5) * (1 - align_value))
                    end

                    a = a * value * alpha

                    renderer.text(x, y, r, g, b, a, flags, nil, text)

                    position.y = position.y + round(measure.y * value)
                end

                local function draw_body_aim(position, r, g, b, a, value, alpha)
                    local text, flags = 'BODY', '-'

                    local measure = vector(
                        renderer.measure_text(flags, text)
                    )

                    if measure == nil then
                        return
                    end

                    local x, y = position.x, position.y do
                        x = round(x - (measure.x * 0.5) * (1 - align_value))
                    end

                    a = a * value * alpha

                    renderer.text(x, y, r, g, b, a, flags, nil, text)

                    position.y = position.y + round(measure.y * value)
                end

                local function update_values(me)
                    local is_alive = entity.is_alive(me)
                    local is_scoped = entity.get_prop(me, 'm_bIsScoped') == 1

                    local is_shifting = exploit.get().shift

                    local is_double_tap = reference.is_double_tap_active()
                    local is_onshot_aa = reference.is_on_shot_antiaim_active()

                    local is_force_baim_override = ui.get(
                        reference.ragebot.aimbot.force_body_aim
                    )

                    local alpha_target = 0.0

                    if is_alive then
                        alpha_target = 1.0

                        local weapon = entity.get_player_weapon(me)

                        if is_scoped or (weapon ~= nil and is_grenade(weapon)) then
                            alpha_target = 0.5
                        end
                    end

                    alpha_value = motion.interp(alpha_value, alpha_target, 0.05)
                    align_value = motion.interp(align_value, is_scoped, 0.05)

                    baim_value = motion.interp(baim_value, is_force_baim_override, 0.05)

                    dt_value = motion.interp(dt_value, is_double_tap, 0.05)
                    osaa_value = motion.interp(osaa_value, is_onshot_aa, 0.05)

                    charge_value = motion.interp(charge_value, is_shifting, 0.05)
                end

                local function draw_indicators()
                    local screen = vector(
                        client.screen_size()
                    )

                    if screen == nil then
                        return
                    end

                    local position = screen * 0.5

                    local r1, g1, b1, a1 = ref.accent:get()
                    local r2, g2, b2, a2 = ref.secondary:get()

                    position.x = position.x - 1

                    position.x = position.x + math.floor(0.5 + 10 * align_value)
                    position.y = position.y + ref.offset:get()

                    a1 = a1 * alpha_value
                    a2 = a2 * alpha_value

                    if ref.select:get 'Stars' then
                        draw_stars(position, r1, g1, b1, a1, r2, g2, b2, a2)
                    end

                    draw_title(position, r1, g1, b1, a1, r2, g2, b2, a2)

                    if ref.select:get 'State' then
                        draw_state(position, 250, 250, 250, 125, alpha_value)
                    end

                    if ref.select:get 'Double tap' then
                        draw_double_tap(position, 250, 250, 250, 175, dt_value, alpha_value)
                    end

                    if ref.select:get 'Hide shots' then
                        draw_onshot_antiaim(position, 250, 250, 250, 175, osaa_value, alpha_value)
                    end

                    if ref.select:get 'Body aim' then
                        draw_body_aim(position, 250, 250, 250, 175, baim_value, alpha_value)
                    end

                end

                function paint_indicators()
                    if not ref.enabled:get() then return end
                    local me = entity.get_local_player()

                    if me == nil then
                        return
                    end

                    update_values(me)

                    if alpha_value > 0 then
                        draw_indicators()
                    end
                end
            end

    -- Net graph: keep the original FPS/ping/connection breakdown. The engine
    -- channel thunk is optional, so absent channels never crash offline play.
    local net = hud.net_graphic
    local net_ffi
    local function bind_netchannel_method(index, signature)
        if type(vtable_thunk)=='function' then return vtable_thunk(index,signature) end
        local ctype=ffi.typeof(signature)
        return function(instance,...)
            local methods=ffi.cast('void***',instance)[0]
            return ffi.cast(ctype,methods[index])(instance,...)
        end
    end
    local function network_info()
        if net_ffi == nil then
            local ok, interface = pcall(vtable_bind,'engine.dll','VEngineClient014',78,
                'void*(__thiscall*)(void*)')
            local ok1, latency = pcall(bind_netchannel_method,10,'float(__thiscall*)(void*, int)')
            local ok2, loss = pcall(bind_netchannel_method,11,'float(__thiscall*)(void*, int)')
            local ok3, choke = pcall(bind_netchannel_method,12,'float(__thiscall*)(void*, int)')
            local ok4, server = pcall(bind_netchannel_method,25,
                'void(__thiscall*)(void*, float*, float*, float*)')
            net_ffi = ok and ok1 and ok2 and ok3 and ok4 and
                {interface,latency,loss,choke,server} or false
        end
        if net_ffi == false then return nil end
        local ok, info = pcall(net_ffi[1])
        if not ok or info == nil then return nil end
        local valid, address = pcall(function()
            return tonumber(ffi.cast('uintptr_t', info))
        end)
        if not valid or address == nil or address == 0 then return nil end
        local average = ffi.new('float[1]')
        local deviation = ffi.new('float[1]')
        local start = ffi.new('float[1]')
        local good, ping, loss, choke = pcall(function()
            net_ffi[5](info,average,deviation,start)
            return net_ffi[2](info,0), net_ffi[3](info,1), net_ffi[4](info,1)
        end)
        if not good then return nil end
        return ping,loss,choke,average[0],deviation[0],start[0]
    end
    local function paint_net()
        if not net.enabled:get() or globals.mapname() == nil then return end
        local ping,loss,choke,server,var,framevar = network_info()
        ping = max(0,ping or client.latency() or 0)
        local fps = floor(1/max(globals.absoluteframetime() or globals.frametime(),.001))
        local lines = { }
        if net.display:get('Framerate') then
            lines[#lines+1] = string.format('fps: %4d   var: %.1f ms   ping: %d ms',
                fps, (globalvars and globalvars.absoluteframestarttimestddev or 0)*1000,
                floor(ping*1000))
        end
        if net.display:get('Connection') and loss ~= nil then
            lines[#lines+1] = string.format('loss: %.1f%%   choke: %.1f%%',loss*100,choke*100)
        end
        if net.display:get('Server response') and server ~= nil then
            lines[#lines+1] = string.format('sv: %.1f +/- %.1f ms   var: %.3f ms',
                server*1000,var*1000,framevar*1000)
        end
        if #lines == 0 then return end
        local sw,sh = client.screen_size()
        local line = table.concat(lines,'\n')
        local flags = font(net.font:get())
        if flags == '-' then line = line:upper() end
        local width,height = renderer.measure_text(flags,line)
        local x = 60+(sw-260)*(net.offset:get()/100)
        text(x, sh-59-(height or 12), net.color, flags, line)
    end

    local con = hud.console_color
    local console_visible
    local console_tinted = false
    local console_materials = {'vgui_white','vgui/hud/800corner1','vgui/hud/800corner2',
        'vgui/hud/800corner3','vgui/hud/800corner4'}
    local function tint_console(r,g,b,a)
        if not materialsystem or not materialsystem.find_material then return end
        for _,name in ipairs(console_materials) do
            local ok,mat = pcall(materialsystem.find_material,name)
            if ok and mat then
                pcall(mat.alpha_modulate,mat,a)
                pcall(mat.color_modulate,mat,r,g,b)
            end
        end
        console_tinted = r~=255 or g~=255 or b~=255 or a~=255
    end
    local function restore_console()
        if console_tinted then tint_console(255,255,255,255) end
        console_tinted = false
    end
    con.enabled:set_callback(function(item) if not item:get() then restore_console() end end)
    local function paint_console()
        if not con.enabled:get() then return end
        if console_visible == nil then
            local ok, fn = pcall(vtable_bind,'engine.dll','VEngineClient014',11,
                'bool(__thiscall*)(void*)')
            console_visible = ok and fn or false
        end
        if console_visible == false then return end
        local ok, visible = pcall(console_visible)
        if ok and visible then tint_console(con.color:get())
        else restore_console() end
    end

    local dmg = hud.damage_indicator
    local native_min_damage = reference.ragebot.aimbot.minimum_damage
    local override_check, override_key, override_amount = unpack(
        reference.ragebot.aimbot.minimum_damage_override
    )
    local function read_native(ref)
        if not ref then return nil end
        local ok,value = pcall(ui.get,ref)
        return ok and value or nil
    end
    local function paint_damage()
        if not dmg.enabled:get() or not local_player() then return end
        local active = read_native(override_check)==true and read_native(override_key)==true
        if dmg.only_if_active:get() and not active then return end
        local value = read_native(active and override_amount or native_min_damage)
        if type(value)~='number' then return end
        local string_value = (value==0 and 'AUTO') or (value>100 and '+'..(value-100)) or tostring(value)
        local sw,sh = client.screen_size()
        local flags = font(dmg.font:get())
        local _,height = renderer.measure_text(flags,string_value)
        text(sw/2+dmg.offset:get(),sh/2-dmg.offset:get()-(height or 0),
            active and dmg.active_color or dmg.inactive_color,flags,string_value)
    end

    local dm = feedback.damage_marker
    local sm = feedback.screen_marker
    local wk = feedback.world_marker
    local hs = feedback.hitsound
    local hit_sound_ref = safe_ref('Visuals','Player ESP','Hit marker sound','checkbox')
    hs.enabled:set_callback(function(item)
        if item:get() then safe_override_set(hit_sound_ref,false)
        else safe_override_unset(hit_sound_ref) end
    end)
    local sounds = {
        ['Arena switch']='buttons\\arena_switch_press_02.wav',
        ['Wood stop']='doors\\wood_stop1.wav',
        ['Wood plank']='physics\\wood\\wood_plank_impact_hard4.wav',
        ['Wood strain']='physics\\wood\\wood_strain7.wav'
    }
    -- Download only the selected GitHub WAVs; never execute remote code.
    -- Files are cached in csgo/sound and are shared by head/body selection.
    local github_sounds = {
        ['Neverlose']={'old_neverlose', 'https://raw.githubusercontent.com/ar4yc/Hitsounds/ea5ebb45304f044a28ad4459fba55c80948a4651/neverlose.wav'},
        ['Skeet']={'old_skeet', 'https://raw.githubusercontent.com/ar4yc/Hitsounds/ea5ebb45304f044a28ad4459fba55c80948a4651/skeet.wav'},
        ['Primordial']={'old_primordial', 'https://raw.githubusercontent.com/ar4yc/Hitsounds/ea5ebb45304f044a28ad4459fba55c80948a4651/primordial.wav'},
        ['Minecraft']={'old_minecraft_hit', 'https://raw.githubusercontent.com/ar4yc/Hitsounds/ea5ebb45304f044a28ad4459fba55c80948a4651/minecraft_hit.wav'},
        ['Rust']={'old_rust_headshot', 'https://raw.githubusercontent.com/ar4yc/Hitsounds/ea5ebb45304f044a28ad4459fba55c80948a4651/rust_headshot.wav'},
        ['Quake']={'old_quake', 'https://raw.githubusercontent.com/ar4yc/Hitsounds/ea5ebb45304f044a28ad4459fba55c80948a4651/quake.wav'},
        ['TF Crit']={'old_tf_crit', 'https://raw.githubusercontent.com/ar4yc/Hitsounds/ea5ebb45304f044a28ad4459fba55c80948a4651/tf_crit.wav'},
        ['Click']={'old_satisfying_click', 'https://raw.githubusercontent.com/ar4yc/Hitsounds/ea5ebb45304f044a28ad4459fba55c80948a4651/satisfying_click.wav'},
        ['Pop']={'old_pop1', 'https://raw.githubusercontent.com/ar4yc/Hitsounds/ea5ebb45304f044a28ad4459fba55c80948a4651/pop1.wav'},
        ['8bit']={'old_8bit_hithead', 'https://raw.githubusercontent.com/ar4yc/Hitsounds/ea5ebb45304f044a28ad4459fba55c80948a4651/8bit_hithead.wav'},
        ['COD']={'old_cod', 'https://raw.githubusercontent.com/ar4yc/Hitsounds/ea5ebb45304f044a28ad4459fba55c80948a4651/cod.wav'},
        ['1']={'soda_1', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/1.wav'},
        ['17']={'soda_17', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/17.wav'},
        ['4Y325U36J43Wk']={'soda_4y325u36j43wk', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/4y325u36j43wk.wav'},
        ['Magadan']={'soda_magadan', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/Magadan.wav'},
        ['Amongus Kill']={'soda_amongus_kill', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/amongus_kill.wav'},
        ['Awp Distant']={'soda_awp_distant', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/awp_distant.wav'},
        ['Bameware']={'soda_bameware', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/bameware.wav'},
        ['Beep']={'soda_beep', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/beep.wav'},
        ['Bell']={'soda_bell', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/bell.wav'},
        ['Bepis']={'soda_bepis', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/bepis.wav'},
        ['Blub']={'soda_blub', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/blub.wav'},
        ['Chime']={'soda_chime', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/chime.wav'},
        ['Cock']={'soda_cock', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/cock.wav'},
        ['Combobreak']={'soda_combobreak', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/combobreak.wav'},
        ['Cute']={'soda_cute', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/cute.wav'},
        ['Edward']={'soda_edward', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/edward.wav'},
        ['Fire']={'soda_fire', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/fire.wav'},
        ['Heart']={'soda_heart', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/heart.wav'},
        ['Hentai1']={'soda_hentai1', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/hentai1.wav'},
        ['Hit3']={'soda_hit3', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/hit3.wav'},
        ['Imelge1']={'soda_imelge1', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/imelge1.wav'},
        ['Imelge2']={'soda_imelge2', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/imelge2.wav'},
        ['Imelge3']={'soda_imelge3', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/imelge3.wav'},
        ['Load']={'soda_load', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/load.wav'},
        ['Metallic']={'soda_metallic', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/metallic.wav'},
        ['Minecraft Bow']={'soda_minecraft_bow', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/minecraft%20bow.wav'},
        ['Ns']={'soda_ns', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/ns.wav'},
        ['Nyam']={'soda_nyam', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/nyam.wav'},
        ['Phonk']={'soda_phonk', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/phonk.wav'},
        ['Probitie']={'soda_probitie', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/probitie.wav'},
        ['Roblox']={'soda_roblox', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/roblox.wav'},
        ['Rusths']={'soda_rusths', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/rusths.wav'},
        ['Smw Fireball']={'soda_smw_fireball', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/smw_fireball.wav'},
        ['Smw Jump']={'soda_smw_jump', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/smw_jump.wav'},
        ['Smw Kick']={'soda_smw_kick', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/smw_kick.wav'},
        ['Smw Lemmy Wendy Correct']={'soda_smw_lemmy_wendy_correct', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/smw_lemmy_wendy_correct.wav'},
        ['Smw Stomp']={'soda_smw_stomp', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/smw_stomp.wav'},
        ['Sparkle']={'soda_sparkle', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/sparkle.wav'},
        ['Ssg08 Distant']={'soda_ssg08_distant', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/ssg08_distant.wav'},
        ['Stapler']={'soda_stapler', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/stapler.wav'},
        ['Wlg']={'soda_wlg', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/wlg.wav'},
        ['Wood Stop1']={'soda_wood_stop1', 'https://raw.githubusercontent.com/sodaconsumer-del/CSGO-HVH-LUAS/14ff50402bc1b2026e24523449b384cc5f48bf6b/Other/hitsounds/wood_stop1.wav'},
    }
    local sound_pending, sound_failed = {}, {}
    local http_ok, http = pcall(require, 'gamesense/http')
    local function valid_wav(data)
        return type(data)=='string' and #data>=44 and #data<=2097152
            and data:sub(1,4)=='RIFF' and data:sub(9,12)=='WAVE'
    end
    local function github_sound(chosen)
        local entry = github_sounds[chosen]
        if not entry then return nil end
        local filename, url = entry[1], entry[2]
        local name = 'kamidere_github_' .. filename .. '.wav'
        local path = 'csgo/sound/' .. name
        local ok, data = pcall(readfile, path)
        if ok and valid_wav(data) then return name end
        if sound_pending[filename] or sound_failed[filename] then return nil end
        if not http_ok or not http or type(http.get) ~= 'function' then
            sound_failed[filename] = true
            client.error_log('[kamidere] GitHub hitsounds require gamesense/http')
            return nil
        end
        sound_pending[filename] = true
        local started = pcall(http.get, url, function(success, response)
            sound_pending[filename] = nil
            if not success or not response or response.status ~= 200 or not valid_wav(response.body) then
                sound_failed[filename] = true
                client.error_log('[kamidere] Failed to download hitsound: ' .. filename)
                return
            end
            local written = pcall(writefile, path, response.body)
            local checked, contents = pcall(readfile, path)
            if not written or not checked or not valid_wav(contents) then
                sound_failed[filename] = true
                client.error_log('[kamidere] Cannot save hitsound to ' .. path)
            else
                client.log('[kamidere] Hitsound downloaded: ' .. filename)
            end
        end)
        if not started then
            sound_pending[filename] = nil
            sound_failed[filename] = true
            client.error_log('[kamidere] Cannot start hitsound download: ' .. filename)
        end
        return nil
    end
    local function prepare_github_sounds()
        if not hs.enabled:get() then return end
        github_sound(hs.body_sound:get())
        github_sound(hs.head_sound:get())
    end
    hs.enabled:set_callback(prepare_github_sounds)
    hs.body_sound:set_callback(prepare_github_sounds)
    hs.head_sound:set_callback(prepare_github_sounds)
    prepare_github_sounds()
    local function get_hit_sound(head)
        local chosen = (head and hs.head_sound or hs.body_sound):get()
        if chosen=='Off' then return nil end
        if github_sounds[chosen] then return github_sound(chosen) end
        return sounds[chosen]
    end
    local markers, world_markers, fired, hit_coords = { },{ },{ },{ }
    local screen_time = 0
    local function on_hit_fire(e)
        if not e or type(e.id)~='number' then return end
        if dm.enabled:get() then fired[e.id]={damage=e.damage,time=globals.realtime()} end
        if wk.enabled:get() and e.x and e.y and e.z then
            hit_coords[e.id]={x=e.x,y=e.y,z=e.z,time=globals.realtime()}
        end
    end
    local function on_hit_confirmed(e)
        if not e then return end
        if dm.enabled:get() and #markers>0 and e.id then
            local predicted = fired[e.id]
            if predicted then
                local last = markers[#markers]
                if globals.realtime()-last.start<.25 and
                    type(predicted.damage)=='number' and last.damage<predicted.damage then
                    last.mismatch=true
                end
                fired[e.id]=nil
            end
        end
        if wk.enabled:get() then
            local point = e.id and hit_coords[e.id] or nil
            if point then
                world_markers[#world_markers+1]={x=point.x,y=point.y,z=point.z,
                    start=globals.realtime(),finish=globals.realtime()+wk.duration:get()}
                hit_coords[e.id]=nil
            end
        end
    end
    local function on_hurt(e)
        if not e or e.userid==nil or e.attacker==nil then return end
        local me = entity.get_local_player()
        if not me then return end
        local victim = client.userid_to_entindex(e.userid)
        local attacker = client.userid_to_entindex(e.attacker)
        if not victim or attacker~=me or victim==me then return end
        local head = e.hitgroup==1
        if dm.enabled:get() then
            local x,y,z = utils.get_eye_position(victim)
            if x then markers[#markers+1]={x=x,y=y,z=z,damage=e.dmg_health or 0,
                head=head,start=globals.realtime(),finish=globals.realtime()+dm.duration:get()} end
        end
        if sm.enabled:get() then screen_time=globals.realtime()+.5 end
        if hs.enabled:get() then
            local sound = get_hit_sound(head)
            if sound and cvar.playvol then
                pcall(cvar.playvol.invoke_callback,cvar.playvol,sound,hs.volume:get()/100)
            end
        end
    end
    local function paint_markers()
        local now,dt = globals.realtime(),globals.frametime()
        for i=#markers,1,-1 do
            local m=markers[i]
            if now>=m.finish or not dm.enabled:get() then table.remove(markers,i)
            else
                m.z=m.z+dm.speed:get()*dt
                local x,y=renderer.world_to_screen(m.x,m.y,m.z)
                if x and y then
                    local factor=clamp((m.finish-now)/.7,0,1)
                    local tint=m.mismatch and dm.mismatch_color or (m.head and dm.head_color or dm.body_color)
                    text(x,y,tint,(dm.font:get()=='Bold' and 'bc' or 'c'),m.damage,factor)
                end
            end
        end
        if not sm.enabled:get() then screen_time=0 end
        if screen_time>now and sm.enabled:get() then
            local sw,sh=client.screen_size()
            local cx,cy=sw/2,sh/2
            local r,g,b,a=col(sm.color,clamp((screen_time-now)/.25,0,1))
            for _,dir in ipairs({{-1,-1},{1,-1},{1,1},{-1,1}}) do
                local dx,dy=dir[1],dir[2]
                renderer.line(cx+dx*10,cy+dy*10,cx+dx*5,cy+dy*5,r,g,b,a)
            end
        end
        for i=#world_markers,1,-1 do
            local m=world_markers[i]
            if now>=m.finish or not wk.enabled:get() then table.remove(world_markers,i)
            else
                local x,y=renderer.world_to_screen(m.x,m.y,m.z)
                if x and y then
                    local opacity=clamp((m.finish-now)/.7,0,1)
                    local hr,hg,hb,ha=col(wk.horizontal_color,opacity)
                    local vr,vg,vb,va=col(wk.vertical_color,opacity)
                    local half=wk.thickness:get()*.5
                    local size=wk.size:get()+half
                    renderer.rectangle(x-size,y-half,2*size,2*half,hr,hg,hb,ha)
                    renderer.rectangle(x-half,y-size,2*half,2*size,vr,vg,vb,va)
                end
            end
        end
        -- Old aim-fire entries become irrelevant after their own hit timeout.
        for id,data in pairs(fired) do
            if now-data.time>2 then fired[id]=nil end
        end
        for id,data in pairs(hit_coords) do
            if now-data.time>2 then hit_coords[id]=nil end
        end
    end
    local function reset_markers()
        markers,world_markers,fired,hit_coords={ },{ },{ },{ }
        screen_time=0
    end
    dm.enabled:set_callback(function(item) if not item:get() then markers={ }; fired={ } end end)
    sm.enabled:set_callback(function(item) if not item:get() then screen_time=0 end end)
    wk.enabled:set_callback(function(item) if not item:get() then world_markers={ }; hit_coords={ } end end)

    local function restore_visuals()
        reset_aspect(); reset_third(); reset_viewmodel(); reset_scope()
        restore_world(); restore_props(light_props)
        restore_console(); safe_override_unset(zoom_ref); safe_override_unset(hit_sound_ref)
        restore_all_cvars()
        reset_markers()
    end
    client.set_event_callback('paint_ui',function()
        paint_ui_camera()
        paint_scope()
        paint_indicators()
        paint_damage()
        paint_console()
    end)
    client.set_event_callback('paint',function()
        if scope.enabled:get() and local_player() then safe_override_set(scope_ref, false) end
        paint_net()
        paint_markers()
    end)
    client.set_event_callback('pre_render',function()
        pre_render_camera()
        pre_render_world()
    end)
    client.set_event_callback('post_render',post_render_world)
    client.set_event_callback('override_view',override_scope_view)
    client.set_event_callback('aim_fire',on_hit_fire)
    client.set_event_callback('aim_hit',on_hit_confirmed)
    client.set_event_callback('player_hurt',on_hurt)
    client.set_event_callback('level_init',function()
        world_props={ }; light_props={ }; reset_markers()
        restore_scope_weapons()
        if sleeve_state then
            update_sleeves(false)
            if vm.checkbox:get() and vm.additional:get('Remove sleeves') then
                update_sleeves(true)
            end
        end
    end)
    client.set_event_callback('pre_config_save',function()
        -- Native settings and cvars are excluded from Kamidere's saved configs.
        -- All still-enabled Visuals features resume naturally on the next frame.
        reset_aspect(); reset_third(); reset_viewmodel(); reset_scope()
        restore_world(); restore_props(light_props)
        restore_console(); safe_override_unset(zoom_ref); safe_override_unset(hit_sound_ref)
    end)
    client.set_event_callback('shutdown',restore_visuals)
end


-- Tracers: capture the firing position and draw to the actual local
-- bullet_impact event. Glow is layered 2D rendering, not a native 3D beam.
local visual_bullet_tracer = { } do
    local ref = menu_elements.other.visual.world.bullet_tracer
    local traces, shots = {}, {}
    local function local_shooter(event)
        local me = entity.get_local_player()
        return me and event and event.userid and client.userid_to_entindex(event.userid) == me
    end
    -- weapon_fire is also emitted when grenades and other equipment are used.
    -- Prefer the event's weapon name: the active weapon may already have
    -- changed by the time the event is delivered.
    local bullet_weapons = {
        ak47=true, aug=true, awp=true, bizon=true, cz75a=true, deagle=true,
        elite=true, famas=true, fiveseven=true, g3sg1=true, galilar=true,
        glock=true, hkp2000=true, m249=true, m4a1=true, m4a1_silencer=true,
        mac10=true, mag7=true, mp5sd=true, mp7=true, mp9=true, negev=true,
        nova=true, p250=true, p90=true, revolver=true, sawedoff=true,
        scar20=true, sg556=true, ssg08=true, tec9=true, ump45=true,
        usp_silencer=true, xm1014=true
    }
    local bullet_weapon_types = {
        pistol=true, rifle=true, smg=true, shotgun=true,
        machinegun=true, sniperrifle=true
    }
    local function is_bullet_fire(event)
        local name = event and event.weapon
        if type(name) == 'string' and name ~= '' then
            name = name:lower():gsub('^weapon_', '')
            return bullet_weapons[name] == true
        end
        local me = entity.get_local_player()
        local weapon = me and entity.get_player_weapon(me)
        if not weapon then return false end
        local ok, info = pcall(csgo_weapons, weapon)
        return ok and info ~= nil and bullet_weapon_types[info.type] == true
    end
    local function snapshot()
        local x,y,z=client.eye_position()
        if not x or not y or not z then return nil end
        return {x=x,y=y,z=z,time=globals.realtime()}
    end
    local function remember(shot)
        shots[#shots+1]=shot
        while #shots>24 do table.remove(shots,1) end
    end
    local function create_trace(shot,x,y,z)
        local trace={x=shot.x,y=shot.y,z=shot.z,ex=x,ey=y,ez=z,time=shot.time,
            duration=math.max(.2,ref.duration:get()*.1),distance=-1}
        shot.trace=trace
        traces[#traces+1]=trace
        while #traces>32 do table.remove(traces,1) end
    end
    -- Rage aim_fire arrives at shot time: start with the aimed point, without
    -- waiting for the server. The impact event corrects it afterwards.
    local function on_aim_fire(e)
        if not ref.enabled:get() or not e or type(e.x)~='number'
            or type(e.y)~='number' or type(e.z)~='number' then return end
        local shot=snapshot()
        if not shot then return end
        shot.rage=true
        remember(shot)
        create_trace(shot,e.x,e.y,e.z)
    end
    local function on_fire(e)
        if not ref.enabled:get() or not local_shooter(e) or not is_bullet_fire(e) then return end
        local now=globals.realtime()
        for i=#shots,1,-1 do
            local shot=shots[i]
            if shot.rage and not shot.weapon_event and now-shot.time>=0 and now-shot.time<=.2 then
                shot.weapon_event=true
                return
            end
        end
        local shot=snapshot()
        if not shot then return end
        remember(shot)
        local pitch,yaw=client.camera_angles()
        if not pitch or not yaw then return end
        local p,a=math.rad(pitch),math.rad(yaw)
        local dx,dy,dz=math.cos(p)*math.cos(a),math.cos(p)*math.sin(a),-math.sin(p)
        local distance=8192
        local ex,ey,ez=shot.x+dx*distance,shot.y+dy*distance,shot.z+dz*distance
        local ok,fraction=pcall(client.trace_line,entity.get_local_player(),shot.x,shot.y,shot.z,ex,ey,ez)
        if ok and type(fraction)=='number' then
            fraction=math.max(0,math.min(1,fraction))
            ex,ey,ez=shot.x+dx*distance*fraction,shot.y+dy*distance*fraction,shot.z+dz*distance*fraction
        end
        create_trace(shot,ex,ey,ez)
    end
    local function on_impact(e)
        if not ref.enabled:get() or not local_shooter(e)
            or type(e.x)~='number' or type(e.y)~='number' or type(e.z)~='number' then return end
        local now=globals.realtime()
        local start
        for i=#shots,1,-1 do
            if now-shots[i].time <= .5 and now>=shots[i].time then start=shots[i]; break end
        end
        if not start then
            start=snapshot()
            if not start then return end
            remember(start)
        end
        local dx,dy,dz=e.x-start.x,e.y-start.y,e.z-start.z
        local distance=dx*dx+dy*dy+dz*dz
        if not start.trace then
            create_trace(start,e.x,e.y,e.z)
        end
        if distance>start.trace.distance then
            start.trace.ex,start.trace.ey,start.trace.ez=e.x,e.y,e.z
            start.trace.distance=distance
        end
    end
    local function draw_segment(x1,y1,x2,y2,r,g,b,a,width,glow)
        local dx,dy=x2-x1,y2-y1
        local length=math.sqrt(dx*dx+dy*dy)
        if length<.01 then return end
        local nx,ny=-dy/length,dx/length
        if glow then
            local radius=width+4
            for offset=-radius,radius do
                local dist=math.abs(offset)
                if dist>width/2 then
                    local alpha=math.floor(a*.16*(1-dist/(radius+1)))
                    if alpha>0 then renderer.line(x1+nx*offset,y1+ny*offset,x2+nx*offset,y2+ny*offset,r,g,b,alpha) end
                end
            end
        end
        local half=math.floor((width-1)/2)
        for offset=-half,half do
            renderer.line(x1+nx*offset,y1+ny*offset,x2+nx*offset,y2+ny*offset,r,g,b,a)
        end
        if width%2==0 then
            local offset=half+1
            renderer.line(x1+nx*offset,y1+ny*offset,x2+nx*offset,y2+ny*offset,r,g,b,a)
        end
    end
    local function paint()
        if not ref.enabled:get() then traces,shots={},{}; return end
        local now=globals.realtime()
        local r,g,b,a=ref.color:get()
        local width=ref.width:get()
        local glow=ref.style:get()=='Glow'
        for i=#traces,1,-1 do
            local t=traces[i]
            local life=(now-t.time)/t.duration
            if life>=1 or life<0 then table.remove(traces,i)
            else
                local alpha=math.floor(a*math.min(1,(1-life)*3))
                -- Fixed at the eye position captured at shot time; existing
                -- tracers do not move when the player moves afterwards.
                local sx,sy,sz=t.x,t.y,t.z
                local px,py
                -- Never attach the beginning to the screen centre: the
                -- crosshair moves with the camera and creates a fake extra line.
                -- Draw only between projected points on the fixed world ray.
                for j=0,48 do
                    local f=j/48
                    local x,y=renderer.world_to_screen(sx+(t.ex-sx)*f,sy+(t.ey-sy)*f,sz+(t.ez-sz)*f)
                    if x and y and px and py then draw_segment(px,py,x,y,r,g,b,alpha,width,glow) end
                    px,py=x,y
                end
                if ref.impact:get() then
                    local x,y=renderer.world_to_screen(t.ex,t.ey,t.ez)
                    if x and y then
                        renderer.circle(x,y,r,g,b,math.floor(alpha*.12),7,0,1)
                        renderer.circle(x,y,r,g,b,math.floor(alpha*.25),4,0,1)
                        renderer.circle(x,y,r,g,b,alpha,2,0,1)
                    end
                end
            end
        end
    end
    local function reset() traces,shots={},{} end
    client.set_event_callback('aim_fire',on_aim_fire)
    client.set_event_callback('weapon_fire',on_fire)
    client.set_event_callback('bullet_impact',on_impact)
    client.set_event_callback('paint',paint)
    client.set_event_callback('round_prestart',reset)
    client.set_event_callback('level_init',reset)
    client.set_event_callback('cs_game_disconnected',reset)
    client.set_event_callback('shutdown',reset)
end

-- Event logs: Aesthetic-style shot information and on-screen notifications.
-- Evaded is an approximation: an enemy impact passed near our head with no
-- accompanying damage. The game does not expose the enemy's intended target.
local visual_event_logs = { } do
    local selected = menu_elements.other.visual.hud.event_logs.events
    local queue, shots, near_pending = {}, {}, {}
    local recent_hurt = {}
    local impact_sequence = 0
    local hitgroups = {[0]='generic', [1]='head', [2]='chest', [3]='stomach',
        [4]='left arm', [5]='right arm', [6]='left leg', [7]='right leg', [10]='gear'}
    local function name(player)
        return entity.get_player_name(player) or 'unknown'
    end
    local function console_log(message)
        client.color_log(170, 190, 255, '[kamidera] \0')
        client.color_log(255, 255, 255, message)
    end
    local function push(message, kind, console_message)
        local now = globals.realtime()
        queue[#queue + 1] = {text = message, kind = kind or "hit", start = now, finish = now + 1.75}
        if #queue > 6 then table.remove(queue, 1) end
        if console_message ~= false then console_log(console_message or message) end
    end
    local function on_fire(e)
        if not selected:get('Hit') and not selected:get('Miss') then return end
        if e.id == nil then return end
        local tick = globals.tickcount()
        local ex,ey,ez = client.eye_position()
        impact_sequence = impact_sequence + 1
        shots[e.id] = {hitgroup=e.hitgroup, damage=e.damage, hit_chance=e.hit_chance,
            spread=e.spread, eye_x=ex, eye_y=ey, eye_z=ez,
            aim_x=e.x, aim_y=e.y, aim_z=e.z, sequence=impact_sequence,
            history=type(e.tick)=='number' and math.max(0,tick-e.tick) or 0, time=globals.realtime()}
    end
    local function shot_details(e, shot)
        local hc = tonumber(e.hit_chance) or tonumber(shot.hit_chance)
        local chance = hc and string.format('%.0f%%', hc) or '?%'
        -- The documented GameSense events do not expose spread. If a build
        -- supplies it, use that value; never invent it from hitchance.
        local spread = tonumber(e.spread) or tonumber(shot.estimated_spread) or tonumber(shot.spread)
        local spread_text = spread and string.format('%.2f°', spread) or 'n/a'
        return string.format(' (%s) (spread %s)', chance, spread_text)
    end
    local function finish_shot_log(message, event, shot, id)
        -- The impact may arrive before or after aim_hit/aim_miss.
        shot.pending_log = {message=message, hit_chance=event.hit_chance, spread=event.spread}
        local function finish()
            local pending = shot.pending_log
            if not pending then return end
            shot.pending_log = nil
            console_log(pending.message .. shot_details(pending, shot))
            if id ~= nil and shots[id] == shot then shots[id] = nil end
        end
        shot.finish = finish
        if shot.estimated_spread ~= nil or tonumber(event.spread) ~= nil then finish()
        else client.delay_call(.3, finish) end
    end
    local function on_local_impact(e)
        if not e.userid or type(e.x) ~= 'number' or type(e.y) ~= 'number' or type(e.z) ~= 'number' then return end
        local me = entity.get_local_player()
        if not me or client.userid_to_entindex(e.userid) ~= me then return end
        local now = globals.realtime()
        local candidate
        for _,shot in pairs(shots) do
            if not shot.impact_used and now >= shot.time and now-shot.time <= 1.0
                and type(shot.eye_x)=='number' and type(shot.eye_y)=='number' and type(shot.eye_z)=='number'
                and type(shot.aim_x)=='number' and type(shot.aim_y)=='number' and type(shot.aim_z)=='number'
                and (candidate == nil or shot.sequence < candidate.sequence) then
                candidate = shot
            end
        end
        if not candidate then return end
        local shot = candidate
        shot.impact_used = true
        local ax,ay,az=shot.aim_x-shot.eye_x, shot.aim_y-shot.eye_y, shot.aim_z-shot.eye_z
        local bx,by,bz=e.x-shot.eye_x, e.y-shot.eye_y, e.z-shot.eye_z
        local al=math.sqrt(ax*ax+ay*ay+az*az)
        local bl=math.sqrt(bx*bx+by*by+bz*bz)
        if al < .01 or bl < .01 then return end
        local dot=math.max(-1,math.min(1,(ax*bx+ay*by+az*bz)/(al*bl)))
        shot.estimated_spread=math.deg(math.acos(dot))
        if shot.finish then shot.finish() end
    end
    local function on_hit(e)
        if not selected:get('Hit') or not e.target then shots[e.id or -1] = nil; return end
        local shot = shots[e.id or -1] or {}
        local group = hitgroups[e.hitgroup] or '?'
        if shot.hitgroup ~= nil and shot.hitgroup ~= e.hitgroup then
            group = group .. ' (' .. (hitgroups[shot.hitgroup] or '?') .. ')'
        end
        local damage = tostring(e.damage or 0)
        if shot.damage ~= nil and shot.damage ~= e.damage then damage = damage .. ' (' .. shot.damage .. ')' end
        local details = ''
        if shot.hit_chance ~= nil then details = string.format(' [hc: %d%% | bt: %dt]', shot.hit_chance, shot.history or 0) end
        local message = string.format("Hit %s's %s for %s damage (bt: %dt)", name(e.target), group, damage, shot.history or 0)
        push(message, 'hit', false)
        finish_shot_log(message, e, shot, e.id)
    end
    local function on_miss(e)
        if not selected:get('Miss') or not e.target then shots[e.id or -1] = nil; return end
        local shot = shots[e.id or -1] or {}
        local reason = e.reason or '?'
        if reason == '?' then reason = 'resolver' end
        local details = ''
        if shot.hit_chance ~= nil then details = string.format(' [hc: %d%% | bt: %dt]', shot.hit_chance, shot.history or 0) end
        local message = string.format("Missed %s's %s due to %s (bt: %dt)", name(e.target), hitgroups[shot.hitgroup or e.hitgroup] or '?', reason, shot.history or 0)
        push(message, 'miss', false)
        finish_shot_log(message, e, shot, e.id)
    end
    local function on_buy(e)
        if not selected:get('Buy') or not e.userid or not e.weapon or e.weapon=='weapon_unknown' then return end
        local player=client.userid_to_entindex(e.userid)
        if not player or not entity.is_enemy(player) then return end
        console_log(string.format('%s bought %s', name(player), e.weapon:gsub('^weapon_', '')))
    end
    local function on_hurt(e)
        local me=entity.get_local_player()
        if not me or not e.userid or not e.attacker then return end
        if client.userid_to_entindex(e.userid) ~= me then return end
        local attacker=client.userid_to_entindex(e.attacker)
        if attacker then recent_hurt[attacker] = globals.realtime() end
    end
    local function on_impact(e)
        if not selected:get('Evaded') or not e.userid or not e.x or not e.y or not e.z then return end
        local me=entity.get_local_player()
        local enemy=client.userid_to_entindex(e.userid)
        if not me or not entity.is_alive(me) or not enemy or not entity.is_enemy(enemy) or entity.is_dormant(enemy) then return end
        local ax,ay,az=entity.get_origin(enemy)
        local hx,hy,hz=entity.hitbox_position(me,0)
        if not ax or not hx then return end
        local vx,vy,vz=entity.get_prop(enemy,'m_vecViewOffset')
        ax,ay,az=ax+(vx or 0),ay+(vy or 0),az+(vz or 64)
        local dx,dy,dz=e.x-ax,e.y-ay,e.z-az
        local len=dx*dx+dy*dy+dz*dz
        if len < 1 then return end
        local t=math.max(0,math.min(1,((hx-ax)*dx+(hy-ay)*dy+(hz-az)*dz)/len))
        local x,y,z=hx-(ax+dx*t),hy-(ay+dy*t),hz-(az+dz*t)
        local distance=math.sqrt(x*x+y*y+z*z)
        if distance > 40 or t >= .999 then return end
        local now=globals.realtime()
        if near_pending[enemy] and now-near_pending[enemy] < .3 then return end
        near_pending[enemy]=now
        local enemy_name=name(enemy)
        client.delay_call(.12,function()
            if not selected:get('Evaded') then return end
            local hurt=recent_hurt[enemy]
            if hurt and hurt >= now-.12 then return end
            push(string.format('Evaded shot from %s ~ near head', enemy_name), 'evaded')
        end)
    end
    -- Normalized screen coordinates survive restarts and resolution changes.
    local saved = database.read('kamidera.event_logs.position')
    local pos_x = type(saved) == 'table' and tonumber(saved.x) or .5
    local pos_y = type(saved) == 'table' and tonumber(saved.y) or nil
    pos_x = math.max(0, math.min(1, pos_x or .5))
    pos_y = math.max(0, math.min(1, pos_y or .6))
    local dragging, was_down, drag_x, drag_y = false, false, 0, 0
    local capture_click = false
    local preview_w, preview_h = 440, 120
    local function preview_enabled()
        return ui.is_menu_open() and (selected:get('Hit') or selected:get('Miss') or selected:get('Evaded'))
    end
    -- The native menu is in front: clicks in it must never grab a log
    -- even when a preview is drawn underneath it.
    local function over_skeet_menu(mx, my)
        local ok1, x, y = pcall(ui.menu_position)
        local ok2, width, height = pcall(ui.menu_size)
        return ok1 and ok2 and x and y and width and height
            and mx >= x and mx <= x + width and my >= y and my <= y + height
    end
    local function hover_preview(mx, my, w, h)
        if not mx or not my or over_skeet_menu(mx, my) then return false end
        local cx, y = pos_x*w, pos_y*h
        local cards = {
            {'Hit', "Hit enemy's head for 90 damage (bt: 0)"},
            {'Miss', "Missed enemy's head due to spread (bt: 0)"},
            {'Evaded', 'Evaded shot from enemy'}
        }
        for _, card in ipairs(cards) do
            if selected:get(card[1]) then
                local width = (renderer.measure_text('c', card[2]) or 0) + 10
                -- Bounds match the border actually drawn by ls_window.draw.
                if mx >= math.floor(cx-width/2)-8 and mx <= math.floor(cx-width/2)+width+8
                    and my >= math.floor(y)-19 and my <= math.floor(y)+17 then
                    return true
                end
                y = y + 40
            end
        end
        return false
    end
    -- Capture only a click that STARTED on a visible log, not a click that
    -- started on the menu or elsewhere and was moved over the preview.
    local attack_was_down = false
    local function block_drag_attack(cmd)
        local down = client.key_state(0x01)
        local w,h = client.screen_size()
        local mx,my = ui.mouse_position()
        if down and not attack_was_down and preview_enabled() and w and h
            and hover_preview(mx,my,w,h) then capture_click = true end
        if dragging then capture_click = true end
        if capture_click then cmd.in_attack = 0 end
        if not down and not dragging then capture_click = false end
        attack_was_down = down
    end
    -- Window rendering ported from s0daa/CSGO-HVH-LUAS, Gamesense/lua/luasense.lua.
    local ls_window = {}
	ls_window.alpha = function(color, alpha)
		color[4] = alpha
		return color
	end
	ls_window.colors = {
		main = {12, 12, 12},
		border_edge = {60, 60, 60},
		border_inner = {40, 40, 40},
		gradient = {
			top = {
				left = {55, 177, 218},
				middle = {204, 70, 205},
				right = {204, 227, 53}
			},
			bottom = {
				left = {29, 94, 116},
				middle = {109, 37, 109},
				right = {109, 121, 28}
			},
			pixel_three = {6, 6, 6}
		},
		combine = function(color1, color2, ...)
			local t = {unpack(color1)}
			for i = 1, #color2 do
				table.insert(t, color2[i])
			end
			local args = {...}
			for i = 1, #args do
				table.insert(t, args[i])
			end
			return t
		end
	}
	ls_window.border = function(x, y, width, height, alpha)
		local x = x - 7 - 1
		local y = y - 7 - 5
		local w = width + 14 + 2
		local h = height + 14 + 10
		renderer.rectangle(x, y, w, h, unpack(ls_window.alpha(ls_window.colors.main, alpha)))
		renderer.rectangle(x + 1, y + 1, w - 2, h - 2, unpack(ls_window.alpha(ls_window.colors.border_edge, alpha)))
		renderer.rectangle(x + 2, y + 2, w - 4, h - 4, unpack(ls_window.alpha(ls_window.colors.border_inner, alpha)))
		renderer.rectangle(x + 6, y + 6, w - 12, h - 12, unpack(ls_window.alpha(ls_window.colors.border_edge, alpha)))
	end
	ls_window.gradient = function(x, y, width, alpha)
		local full_width = width
		local width = math.floor(width / 2)
		local top_left = ls_window.alpha(ls_window.colors.gradient.top.left, alpha)
		local top_middle = ls_window.alpha(ls_window.colors.gradient.top.middle, alpha)
		local top_right = ls_window.alpha(ls_window.colors.gradient.top.right, alpha)
		local bottom_left = ls_window.alpha(ls_window.colors.gradient.bottom.left, alpha)
		local bottom_middle = ls_window.alpha(ls_window.colors.gradient.bottom.middle, alpha)
		local bottom_right = ls_window.alpha(ls_window.colors.gradient.bottom.right, alpha)
		top_left = ls_window.colors.combine(top_left, top_middle, true)
		top_right = ls_window.colors.combine(top_middle, top_right, true)
		bottom_left = ls_window.colors.combine(bottom_left, bottom_middle, true)
		bottom_right = ls_window.colors.combine(bottom_middle, bottom_right, true)
		local oddfix = math.ceil(full_width / 2)
		renderer.gradient(x, y - 4, width, 1, unpack(top_left))
		renderer.gradient(x + width, y - 4, oddfix, 1, unpack(top_right))
		renderer.gradient(x, y - 3, width, 1, unpack(bottom_left))
		renderer.gradient(x + width, y - 3, oddfix, 1, unpack(bottom_right))
		renderer.rectangle(x, y - 2, full_width, 1, 6, 6, 6, alpha)
	end
	ls_window.draw = function(x, y, width, height, alpha)
		y = y - 7
		ls_window.border(x, y, width, height, alpha)
		renderer.rectangle(x - 1, y - 5, width + 2, height + 10, unpack(ls_window.alpha(ls_window.colors.main, alpha)))
		ls_window.gradient(x, y, width, alpha)
	end
    local function draw_card(center_x, y, message, kind, alpha, slide)
        local width = (renderer.measure_text('c', message) or 0) + 10
        local opacity = math.max(0, math.min(255, math.floor(alpha * 255 + .5)))
        local x = math.floor(center_x-width/2)
        y = math.floor(y)
        ls_window.draw(x,y,width,12,opacity)
        renderer.text(math.floor(center_x),y,255,255,255,opacity,'c',0,message)
        return 40
    end
    local function paint()
        local now=globals.realtime()
        for id,data in pairs(shots) do if now-data.time>10 then shots[id]=nil end end
        local w,h=client.screen_size()
        if not w or not h or w <= 0 or h <= 0 then return end
        local preview=preview_enabled()
        local center_x, top_y=pos_x*w,pos_y*h
        local mx,my=ui.mouse_position()
        local down=client.key_state(0x01)
        if preview and mx and my then
            if down and not was_down and hover_preview(mx,my,w,h) then
                dragging,drag_x,drag_y=true,mx-center_x,my-top_y
                capture_click=true
            end
            if dragging and down then
                center_x=math.max(preview_w/2,math.min(w-preview_w/2,mx-drag_x))
                top_y=math.max(0,math.min(h-preview_h,my-drag_y))
                -- Snap the centre of the visible stack to the screen axes.
                local count = (selected:get('Hit') and 1 or 0)
                    + (selected:get('Miss') and 1 or 0)
                    + (selected:get('Evaded') and 1 or 0)
                local center_offset = math.max(0, count-1)*20-1
                if math.abs(center_x-w/2) <= 8 then center_x=w/2 end
                if math.abs(top_y+center_offset-h/2) <= 8 then top_y=h/2-center_offset end
                pos_x,pos_y=center_x/w,top_y/h
            end
        end
        if dragging and (not down or not preview) then
            dragging=false
            database.write('kamidera.event_logs.position',{x=pos_x,y=pos_y})
        end
        was_down=down
        if preview and dragging and down then
            local cx,cy=math.floor(w/2),math.floor(h/2)
            renderer.rectangle(cx,0,1,h,0,0,0,255)
            renderer.rectangle(0,cy,w,1,0,0,0,255)
        end
        local y=top_y
        if preview then
            if selected:get('Hit') then y=y+draw_card(center_x,y,"Hit enemy's head for 90 damage (bt: 0)",'hit',1) end
            if selected:get('Miss') then y=y+draw_card(center_x,y,"Missed enemy's head due to spread (bt: 0)",'miss',1) end
            if selected:get('Evaded') then y=y+draw_card(center_x,y,'Evaded shot from enemy','evaded',1) end
            y=y+4
        end
        for i=#queue,1,-1 do
            local entry=queue[i]
            if now>=entry.finish then table.remove(queue,i)
            else
                local blend=math.min(1, math.max(0,(entry.finish-now)/.75))
                local alpha=blend*blend*(3-2*blend)
                y=y+draw_card(center_x,y,entry.text,entry.kind,alpha,14)
            end
        end
    end
    client.set_event_callback('setup_command',block_drag_attack)
    local function reset() queue,shots,near_pending,recent_hurt={},{},{},{} end
    client.set_event_callback('aim_fire',on_fire)
    client.set_event_callback('aim_hit',on_hit)
    client.set_event_callback('aim_miss',on_miss)
    client.set_event_callback('item_purchase',on_buy)
    client.set_event_callback('bullet_impact',on_local_impact)
    client.set_event_callback('bullet_impact',on_impact)
    client.set_event_callback('player_hurt',on_hurt)
    client.set_event_callback('paint_ui',paint)
    client.set_event_callback('level_init',reset)
    client.set_event_callback('cs_game_disconnected',reset)
end


-- Defensive peek fix adapted from new_adaptive_base. Always enabled while
-- Double tap is active; this does not toggle DT, OSAA or force a shot.
do
    local native_scan_cache = {}
do
    local backend, attempted
    local last_tick, last_time, cached
    local function resolve()
        if not ffi or not bit or ffi.sizeof("void*") ~= 4 then return end
        local function sig(pattern)
            local p = client.find_signature("engine.dll", pattern)
            if p ~= nil and p ~= ffi.NULL then return p end
        end
        local jump = sig("\xFF\xE1")
        local proc = sig("\xFF\x15\xCC\xCC\xCC\xCC\xA3\xCC\xCC\xCC\xCC\xEB\x05")
        local mod = sig("\xFF\x15\xCC\xCC\xCC\xCC\x85\xC0\x74\x0B")
        if not jump or not proc or not mod then return end
        local function imported(p) return tonumber(ffi.cast("uint32_t**", ffi.cast("uint8_t*", p) + 2)[0][0]) end
        local gm, gp = imported(mod), imported(proc)
        if not gm or gm == 0 or not gp or gp == 0 then return end
        local cm = ffi.cast("uint32_t(__fastcall*)(uint32_t,uint32_t,const char*)", jump)
        local cp = ffi.cast("uint32_t(__fastcall*)(uint32_t,uint32_t,uint32_t,const char*)", jump)
        local kernel = cm(gm, 0, "kernel32.dll")
        if kernel == 0 then return end
        local query = tonumber(cp(gp, 0, kernel, "VirtualQuery"))
        if not query or query == 0 then return end
        return { address = query, call = ffi.cast("uint32_t(__fastcall*)(uint32_t,uint32_t,const void*,void*,uint32_t)", jump), mbi = ffi.new("uint32_t[7]") }
    end
    local function ptr(v) return type(v) == "number" and v == v and v >= 0x10000 and v < 0x80000000 and v % 4 == 0 end
    local function readable(address, size)
        if not backend or not ptr(address) or size < 1 or size > 0x57D00 or address + size >= 0x80000000 then return false end
        local pos, finish = address, address + size
        while pos < finish do
            local a = backend
            if a.call(a.address, 0, ffi.cast("void*", pos), a.mbi, 28) ~= 28 then return false end
            local base, region, state, protection = tonumber(a.mbi[0]), tonumber(a.mbi[3]), tonumber(a.mbi[4]), tonumber(a.mbi[5])
            if state ~= 0x1000 or bit.band(protection, 0x101) ~= 0 or region <= 0 or base > pos or base + region <= pos then return false end
            local access = bit.band(protection, 255)
            if access ~= 2 and access ~= 4 and access ~= 8 and access ~= 0x20 and access ~= 0x40 and access ~= 0x80 then return false end
            pos = math.min(finish, base + region)
        end
        return true
    end
    local function u32(address) return tonumber(ffi.cast("uint32_t*", address)[0]) end
    local function coordinate(value) return value == value and math.abs(value) < 32768 end
    local function collect()
        if not readable(0x43472A00, 4) or u32(0x43472A00) ~= 0x433C95B7 then return end
        if not readable(0x4348056C, 8) or u32(0x4348056C) ~= 0x057D00B9 then return end
        if not readable(0x434757A0, 8) then return end
        local first, finish = u32(0x434757A0), u32(0x434757A4)
        if not ptr(first) or not ptr(finish) or finish <= first or finish - first > 0x400 or not readable(first, finish - first) then return end
        local rb
        for at = first, finish - 4, 4 do
            local p = u32(at)
            if readable(p, 4) and u32(p) == 0x43472A00 then
                rb = p
                break
            end
        end
        if not rb or not readable(rb, 0x1C4) then return end
        local count, buf = u32(rb + 0x1B8), u32(rb + 0x1C0)
        if count > 80 or (count > 0 and not readable(buf, count * 0x1190)) then return end
        local rows = {}
        for i = 0, count - 1 do
            local word = rb + 0x1AC + math.floor(i / 32) * 4
            local mask = bit.lshift(1, i % 32)
            if bit.band(u32(word), mask) ~= 0 then
                local rec = buf + i * 0x1190
                local flags, idx = u32(rec), u32(rec + 4)
                if idx >= 1 and idx <= 64 and entity.is_enemy(idx) and entity.is_alive(idx) and not entity.is_dormant(idx) then
                    local pending = {}
                    for _, slot in ipairs({ { 0x0C, 1 }, { 0x44, 8 }, { 0x7C, 16 } }) do
                        if bit.band(flags, slot[2]) ~= 0 then
                            local f = ffi.cast("float*", rec + slot[1])
                            local x, y, z = tonumber(f[0]), tonumber(f[1]), tonumber(f[2])
                            if coordinate(x) and coordinate(y) and coordinate(z) and (x ~= 0 or y ~= 0 or z ~= 0) then
                                pending[#pending + 1] = { idx = idx, p = { x, y, z } }
                            end
                        end
                    end
                    if flags == u32(rec) and idx == u32(rec + 4) and bit.band(u32(word), mask) ~= 0 then
                        for _, row in ipairs(pending) do
                            rows[#rows + 1] = row
                        end
                    end
                end
            end
        end
        if count ~= u32(rb + 0x1B8) or buf ~= u32(rb + 0x1C0) or first ~= u32(0x434757A0) or finish ~= u32(0x434757A4) then return end
        return rows
    end
    function native_scan_cache.read()
        -- [kamidere fix] Сканирование чужой памяти имеет смысл только в игре.
        if entity.get_local_player() == nil then
            return
        end

        if not attempted then
            attempted = true
            local ok, value = pcall(resolve)
            if ok then backend = value end
        end
        if not backend then return end
        local tick, now = globals.tickcount(), globals.realtime()
        if tick == last_tick and last_time and now >= last_time and now - last_time < 0.05 then return cached end
        last_tick, last_time, cached = tick, now, nil
        local ok, value = pcall(collect)
        if ok then cached = value end
        return cached
    end
    function native_scan_cache.clear()
        last_tick, last_time, cached = nil, nil, nil
    end
    for _, event in ipairs({ "net_update_end", "round_prestart", "level_init", "cs_game_disconnected", "player_disconnect", "shutdown" }) do
        client.set_event_callback(event, native_scan_cache.clear)
    end
end
    local history, cursor, next_scan, result = {}, 1, 0, false
    local function reset()
        history, cursor, next_scan, result = {}, 1, 0, false
    end
    local function finite(v) return type(v) == 'number' and v == v and math.abs(v) < 1000000 end
    local function point(x, y, z)
        if finite(x) and finite(y) and finite(z) then return {x, y, z} end
    end
    local function identity(index)
        return entity.get_steam64 and entity.get_steam64(index) or entity.get_player_name(index)
    end
    local function active()
        return reference.is_double_tap_active() and not reference.is_duck_peek_assist()
    end
    local function record_history()
        if not active() then
            if next(history) then reset() end
            return
        end
        local me = entity.get_local_player()
        if not me or not entity.is_alive(me) then reset(); return end
        local now = globals.realtime()
        for _, index in ipairs(entity.get_players(true) or {}) do
            if index ~= me and entity.is_alive(index) and not entity.is_dormant(index) then
                local p = point(entity.hitbox_position(index, 0))
                local sim = entity.get_prop(index, 'm_flSimulationTime')
                if p and finite(sim) then
                    local id = identity(index)
                    local h = history[index]
                    if not h or h.id ~= id then
                        h = { id=id, records={} }; history[index] = h
                    end
                    local last = h.records[1]
                    if last and (sim < last.sim or (p[1]-last.p[1])^2 + (p[2]-last.p[2])^2 + (p[3]-last.p[3])^2 > 4096) then
                        h.records, last = {}, nil
                    end
                    h.seen, h.p, h.sim = now, p, sim
                    if not last or last.sim ~= sim then
                        table.insert(h.records, 1, {p=p, sim=sim, at=now})
                        if #h.records > 32 then table.remove(h.records) end
                    end
                end
            end
        end
        for index, h in pairs(history) do
            if now - (h.seen or 0) > 2 or not entity.is_alive(index)
                or not entity.is_enemy(index) or identity(index) ~= h.id then history[index] = nil end
        end
    end
    local function build_candidates(me, now, horizon)
        local candidates, seen = {}, {}
        local function add(index, p, kind)
            if not p or #candidates >= 256 then return end
            local key = index .. ':' .. math.floor(p[1]*2) .. ':' .. math.floor(p[2]*2) .. ':' .. math.floor(p[3]*2)
            if seen[key] then return end
            seen[key] = true
            candidates[#candidates+1] = {idx=index, p=p, kind=kind}
        end
        for _, index in ipairs(entity.get_players(true) or {}) do
            if index ~= me and entity.is_alive(index) and not entity.is_dormant(index) then
                local x,y,z = entity.hitbox_position(index, 0)
                local p = point(x,y,z)
                if p then
                    add(index, p, 'current')
                    local vx,vy,vz = entity.get_prop(index, 'm_vecVelocity')
                    if finite(vx) and finite(vy) and finite(vz) then
                        add(index, point(x+vx*horizon,y+vy*horizon,z+vz*horizon), 'predicted')
                    end
                end
            end
        end
        for index,h in pairs(history) do
            if entity.is_alive(index) and entity.is_enemy(index) and h.id == identity(index) then
                if entity.is_dormant(index) and now-h.seen <= 0.750 then
                    add(index, h.p, 'dormant last seen')
                elseif not entity.is_dormant(index) then
                    local current_sim = entity.get_prop(index, 'm_flSimulationTime')
                    local picked = 0
                    for i=#h.records,1,-1 do
                        local r = h.records[i]
                        local age = current_sim and (current_sim-r.sim) or -1
                        if age > 0 and age <= 0.200 and now-r.at <= 0.300 then
                            add(index, r.p, 'history')
                            picked = picked + 1
                            if picked == 3 then break end
                        end
                    end
                end
            end
        end
        local ok, rows = pcall(native_scan_cache.read)
        if ok and rows then for _, row in ipairs(rows) do add(row.idx, row.p, 'native record') end end
        return candidates
    end
    local function defensive_peek(cmd)
        if not active() then result = false; return end
        local me = entity.get_local_player()
        if not me or not entity.is_alive(me) then reset(); return end
        if not entity.get_player_weapon(me) then result = false; return end
        local ex,ey,ez = client.eye_position()
        local eye = point(ex,ey,ez)
        if not eye then result = false; return end
        local now = globals.realtime()
        if now >= next_scan then
            next_scan, result = now+0.05, false
            -- Adaptive's slider is not present here: use a fixed 8-tick horizon.
            local horizon = globals.tickinterval() * 8
            local q = build_candidates(me, now, horizon)
            local vx,vy,vz = entity.get_prop(me, 'm_vecVelocity')
            local predicted = eye
            if finite(vx) and finite(vy) and finite(vz) then
                predicted = point(ex+vx*horizon,ey+vy*horizon,ez+vz*horizon) or eye
            end
            if #q > 0 then
                local budget, consumed = 24, 0
                local first = (cursor-1) % #q + 1
                for offset=0, math.min(#q-1,11) do
                    local index = (first+offset-1) % #q + 1
                    local candidate = q[index]
                    consumed = consumed + 1
                    for _, origin in ipairs({eye, predicted}) do
                        if budget <= 0 then break end
                        budget = budget-1
                        local ok, hit, damage = pcall(client.trace_bullet, me, origin[1],origin[2],origin[3], candidate.p[1],candidate.p[2],candidate.p[3], candidate.kind ~= 'current')
                        local reachable = ok and type(damage) == 'number' and damage > 0
                        if not reachable and budget > 0 and candidate.kind ~= 'current' then
                            budget = budget-1
                            local good, fraction = pcall(client.trace_line, me, origin[1],origin[2],origin[3],candidate.p[1],candidate.p[2],candidate.p[3])
                            reachable = good and type(fraction) == 'number' and fraction >= 0.97
                        end
                        if reachable then result = true; break end
                    end
                    if result or budget <= 0 then break end
                end
                cursor = (first+consumed-1) % #q+1
            end
        end
        if result then cmd.force_defensive = true end
    end
    client.set_event_callback('net_update_end', record_history)
    client.set_event_callback('setup_command', defensive_peek)
    for _, event in ipairs({'round_prestart','level_init','cs_game_disconnected','shutdown'}) do
        client.set_event_callback(event, reset)
    end
    client.set_event_callback('player_disconnect', function(e)
        local index = client.userid_to_entindex(e.userid)
        if index then history[index] = nil end
        result, next_scan = false, 0
    end)
end
