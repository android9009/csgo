-- [[nl-dormant-aimbot v1]]
--
-- Custom dormant aimbot. The cheat's own "Dormant Aimbot" checkbox is hidden and
-- hard-disabled by the loader (neverlose/dormant_aimbot.cpp); its old keybind is
-- forwarded to the "dormant aimbot" row the loader adds (lower case), and this script reads
-- that state through the embedded backend.
--
-- The algorithm is the community dormant aimbot: keep a per-player network
-- snapshot, extrapolate the last known origin while the player is dormant, then
-- pick the best damage hitbox and shoot through createmove.
--
-- Works as a script (installed by the loader) and as a library:
--   require('dormant_aimbot')

local VERSION = 1

local ok_bit, bit = pcall(require, 'bit')
if not ok_bit then bit = _G.bit end

local CONFIG = {
    dormant_reset_time = 1.0,      -- seconds before the snapshot is trusted as-is
    prediction_strength = 8,       -- ticks of extrapolation while moving fast
    min_speed_for_prediction = 90, -- below this speed the slow prediction applies
    prediction_time_slow = 0.4,    -- seconds of extrapolation for slow targets
    max_dormant_state = 4,         -- highest get_network_state() we still aim at
    max_inaccuracy = 1.9,          -- radians, weapon inaccuracy gate
    min_damage = 1,                -- minimum trace_bullet damage
    scan_head = true,              -- include the head hitbox
    fire_mode = 4,                 -- minimum dormant state for the shot (4 = aggressive)
    endpoint = 'http://127.0.0.1:30031/api/dormant_aimbot',
    state_ttl = 0.25,              -- seconds between state polls
}

local HITBOXES = {
    { id = 0, name = 'head' },
    { id = 6, name = 'chest' },
    { id = 4, name = 'stomach' },
    { id = 8, name = 'right_thigh' },
    { id = 9, name = 'left_thigh' },
    { id = 12, name = 'right_foot' },
    { id = 13, name = 'left_foot' },
    { id = 17, name = 'right_forearm' },
    { id = 19, name = 'left_forearm' },
}

--------------------------------------------------------------------- state

local enabled = false
local state_stamp = -1
local net_data = {}

local function poll_state()
    local now = tonumber(globals.realtime) or 0
    if state_stamp >= 0 and (now - state_stamp) < CONFIG.state_ttl then
        return enabled
    end
    state_stamp = now

    local ok, body = pcall(network.get, CONFIG.endpoint)
    if not ok or type(body) ~= 'string' then
        enabled = false
        return enabled
    end

    local value = body:match('"enabled"%s*:%s*(%a+)')
    enabled = value == 'true'
    return enabled
end

------------------------------------------------------------------ utilities

local function to_number(value, fallback)
    local number = tonumber(value)
    if number == nil then
        return fallback
    end
    return number
end

local function local_player()
    local ok, player = pcall(entity.get_local_player)
    if not ok then
        return nil
    end
    return player
end

local function is_sniper()
    local player = local_player()
    if not player then
        return false
    end

    local ok, weapon = pcall(function() return player:get_player_weapon() end)
    if not ok or not weapon then
        return false
    end

    local ok_info, info = pcall(function() return weapon:get_weapon_info() end)
    if not ok_info or not info then
        return false
    end
    return info.weapon_type == 5
end

local function can_shoot()
    local player = local_player()
    if not player then
        return false
    end

    local simulation_time = to_number(player.m_flSimulationTime, 0)
    local ok, weapon = pcall(function() return player:get_player_weapon() end)
    if not ok or not weapon then
        return false
    end

    local next_attack = math.max(
        to_number(player.m_flNextAttack, 0),
        to_number(weapon.m_flNextPrimaryAttack, 0),
        to_number(weapon.m_flSecondaryAttack, 0)
    )

    return next_attack < simulation_time
end

local function angles_to_forward(angles)
    local pitch = math.rad(angles.x)
    local yaw = math.rad(angles.y)
    return vector(math.cos(yaw) * math.cos(pitch), math.sin(yaw) * math.cos(pitch), -math.sin(pitch))
end

local function extrapolate(player, origin, flags, ticks)
    if not player or not origin or ticks <= 0 then
        return origin
    end

    local tick_interval = globals.tickinterval
    local gravity = cvar.sv_gravity:float() * tick_interval
    local jump_impulse = cvar.sv_jump_impulse:float() * tick_interval

    local velocity = player.m_vecVelocity or vector(0, 0, 0)
    local move = vector(to_number(velocity.x, 0), to_number(velocity.y, 0), to_number(velocity.z, 0))

    local on_ground = bit.band(to_number(flags, 0), 1) == 1
    local acceleration
    if not on_ground then
        acceleration = -gravity
    elseif move.z > 1 then
        acceleration = jump_impulse
    else
        acceleration = 0
    end

    local previous = origin
    local current = origin

    for _ = 1, ticks do
        previous = current
        current = vector(
            current.x + move.x * tick_interval,
            current.y + move.y * tick_interval,
            current.z + (move.z + acceleration) * tick_interval
        )

        if not on_ground then
            move.z = move.z + acceleration
        end

        local ok, trace = pcall(utils.trace_line, previous, current, player, nil, 1)
        if ok and trace and to_number(trace.fraction, 1) < 1 then
            local fraction = to_number(trace.fraction, 0)
            if fraction > 0 then
                return vector(
                    previous.x + (current.x - previous.x) * fraction,
                    previous.y + (current.y - previous.y) * fraction,
                    previous.z + (current.z - previous.z) * fraction
                )
            end
            return previous
        end
    end

    return current
end

------------------------------------------------------------------- network

local function net_update()
    local player = local_player()
    if not player then
        return
    end

    local ok_alive, alive = pcall(function() return player:is_alive() end)
    if not ok_alive or not alive then
        return
    end

    local now = tonumber(globals.realtime) or 0

    local ok_players, players = pcall(entity.get_players, true)
    if not ok_players or not players then
        return
    end

    for _, enemy in ipairs(players) do
        local ok_enemy = pcall(function()
            local is_enemy = enemy:is_enemy()
            local is_alive = enemy:is_alive()
            if not is_enemy or not is_alive then
                return false
            end

            local index = enemy:get_index()
            local origin = enemy:get_origin()
            if not index or not origin then
                return false
            end

            local velocity = enemy.m_vecVelocity or vector(0, 0, 0)
            local speed = velocity:length()
            local state = to_number(enemy:get_network_state(), 0)

            net_data[index] = net_data[index] or { dormant_time = 0, last_update = now }
            local record = net_data[index]

            if state > 0 then
                record.dormant_start = record.dormant_start or now
                record.dormant_time = now - record.dormant_start
            else
                record.dormant_time = 0
                record.dormant_start = nil
            end

            if record.dormant_time > CONFIG.dormant_reset_time then
                record.predicted_origin = origin
                record.is_slow = false
            elseif speed < CONFIG.min_speed_for_prediction then
                record.predicted_origin = extrapolate(enemy, origin,
                    enemy.m_fFlags, math.floor(CONFIG.prediction_time_slow / globals.tickinterval))
                record.is_slow = true
            else
                record.predicted_origin = extrapolate(enemy, origin,
                    enemy.m_fFlags, CONFIG.prediction_strength)
                record.is_slow = false
            end

            record.origin = origin
            record.speed = speed
            record.flags = enemy.m_fFlags
            record.eye_angles = enemy.m_angEyeAngles or vector(0, 0, 0)
            record.alpha = enemy:get_bbox().alpha
            return true
        end)

        if not ok_enemy then
            -- a single bad entity must not stop the pass
        end
    end
end

----------------------------------------------------------------------- aim

local function hitbox_position(enemy, origin, hitbox)
    local position = nil
    local ok = pcall(function()
        if enemy.get_hitbox_position then
            position = enemy:get_hitbox_position(hitbox.id)
        elseif enemy.get_bone_position then
            position = enemy:get_bone_position(hitbox.id)
        end
    end)

    if ok and position then
        return origin + position - enemy:get_origin()
    end

    if hitbox.id == 0 then
        return origin + vector(0, 0, 72)
    elseif hitbox.id == 8 or hitbox.id == 9 then
        return origin + vector(0, 0, 10)
    end
    return origin + vector(0, 0, 36)
end

local function invoke(cmd)
    if not poll_state() then
        return
    end

    local player = local_player()
    if not player then
        return
    end

    local ok_alive, alive = pcall(function() return player:is_alive() end)
    if not ok_alive or not alive or not is_sniper() then
        return
    end

    local ok_weapon, weapon = pcall(function() return player:get_player_weapon() end)
    if not ok_weapon or not weapon then
        return
    end

    local ok_players, players = pcall(entity.get_players, true)
    if not ok_players or not players then
        return
    end

    for _, enemy in ipairs(players) do
        local done = false

        pcall(function()
            if not enemy:is_enemy() or not enemy:is_alive() then
                return
            end

            local state = to_number(enemy:get_network_state(), 0)
            if state == 0 or state > CONFIG.max_dormant_state then
                return
            end
            if CONFIG.fire_mode < state then
                return
            end

            local record = net_data[enemy:get_index()]
            if not record or not record.predicted_origin then
                return
            end

            local origin = enemy:get_origin()
            local velocity = enemy.m_vecVelocity or vector(0, 0, 0)
            local target = record.predicted_origin

            if record.is_slow and (target - origin):length() < 5 then
                if velocity:length() > 5 then
                    target = origin + velocity:normalized() * 10
                else
                    target = origin + angles_to_forward(record.eye_angles) * 10
                end
            end

            local eye = player:get_eye_position()
            local best_damage = 0
            local best_point = nil
            local scoped = player.m_bIsScoped or player.m_bResumeZoom

            for _, hitbox in ipairs(HITBOXES) do
                if hitbox.id ~= 0 or CONFIG.scan_head then
                    local point = hitbox_position(enemy, target, hitbox)
                    local ok_trace, damage, trace = pcall(utils.trace_bullet, player, eye, point, { player, enemy })
                    if ok_trace and trace and trace.contents ~= 1073741825 and scoped
                        and can_shoot() and damage > best_damage then
                        best_damage = damage
                        best_point = point
                    end
                end
            end

            if not best_point then
                return
            end

            local inaccuracy = weapon:get_inaccuracy() * math.pi / 180
            local alpha = enemy:get_bbox().alpha

            if alpha < 0.22 or best_damage < CONFIG.min_damage then
                return
            end

            cmd.block_movement = 2
            if inaccuracy < CONFIG.max_inaccuracy
                and utils.trace_line(eye, best_point, { player, enemy }) then
                cmd.view_angles = (best_point - eye):angles()
                cmd.in_attack = 1
                done = true
            end
        end)

        if done then
            break
        end
    end
end

--------------------------------------------------------------------- hooks

local installed = false

local function install()
    if installed then
        return true
    end

    if type(entity) ~= 'table' or type(events) ~= 'table' then
        print('\aFF3E3EFF[dormant aimbot] unsupported environment')
        return false
    end

    local ok_move = pcall(function()
        events.createmove:set(invoke)
    end)
    local ok_net = pcall(function()
        events.net_update_end:set(net_update)
    end)

    if not ok_move or not ok_net then
        print('\aFF3E3EFF[dormant aimbot] could not hook createmove/net_update_end')
        return false
    end

    installed = true
    return true
end

local function uninstall()
    if not installed then
        return
    end
    pcall(function() events.createmove:set(function() end) end)
    pcall(function() events.net_update_end:set(function() end) end)
    installed = false
end

local module = {
    version = VERSION,
    install = install,
    uninstall = uninstall,
    enabled = function() return poll_state() end,
    config = CONFIG,
}

install()

return module
