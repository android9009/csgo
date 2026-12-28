-- [[nl-revolver-defensive-dt v1]]
--
-- Defensive double tap for the R8 revolver.
--
-- The reference implementation (branch arena/ff50fa63-csgo,
-- features/misc/exploits.cpp) runs double tap as a tickbase shift and has a
-- separate "defensive" state on top of it:
--
--     auto defensive_on_peek = (g_cfg.rage.dt_mode == 1 && HACKS->can_peek)
--                            || g_cfg.rage.dt_mode == 2;
--     auto start_defensive = !misc_weapon
--         && HACKS->weapon->item_definition_index() != WEAPON_REVOLVER
--         && defensive_on_peek;
--
-- i.e. defensive mode is armed while peeking (or always), and the revolver is
-- explicitly excluded from it - the same weapon is also excluded from hide
-- shots a few lines below. While defensive is armed the exploit does not
-- recharge: it keeps `tickbase_choke` running from 0 to max_shift + 1 and
-- stores a tickbase shift each tick, which is what gives you the extra ticks
-- without a recharge gap.
--
-- The reason for the exclusion is the revolver's own timing: the R8 waits
-- ~0.25 s between the trigger and the shot (the cock), and that window is
-- computed from the tickbase. A shift in the middle of it moves the window and
-- the gun never fires.
--
-- This script gives the revolver the missing mode from the outside, using the
-- cheat's own exploit API instead of patching the gate:
--     rage.exploit:allow_defensive(bool)  - allow/deny the defensive state
--     rage.exploit:allow_charge(bool)     - allow/deny recharging
--     rage.exploit:get()                  - charge, 1.0 = ready
--     cmd.force_defensive = true          - force defensive for this command
--
-- So: while the revolver is out, double tap is on and the exploit is charged,
-- the defensive state is held and `force_defensive` is set on every command
-- where it can matter. When any of that stops, the defaults are restored, so
-- nothing is left in a half-armed state - including on shutdown.
--
-- If the native side still refuses defensive for the R8 (the gate above, if it
-- also exists in the cheat), cmd.force_defensive is simply ignored: then the
-- next step is a byte patch on that gate. This script is the safe half, and it
-- is also the probe: the console shows whether the state is being armed.

local REVOLVER = 64

-- "ready"  - hold defensive while the revolver can actually shoot
-- "always" - hold it the whole time the revolver is out (reference dt_mode 2)
local MODE = "ready"

-- while holding, deny recharge so the shift is not consumed
local HOLD_CHARGE = true

local LOG = "[rev-dt] "

local state = {
    held   = false,
    ticks  = 0,
    shots  = 0,
}

local function dt_enabled()
    local ok, value = pcall(function()
        return ui.find("Aimbot", "Ragebot", "Main", "Double Tap"):get()
    end)
    return ok and value == true
end

local function charge()
    local ok, value = pcall(function() return rage.exploit:get() end)
    if ok and type(value) == "number" then return value end
    return 0
end

local function allow_defensive(value)
    pcall(function() rage.exploit:allow_defensive(value) end)
end

local function allow_charge(value)
    pcall(function() rage.exploit:allow_charge(value) end)
end

local function held_weapon()
    local ok, player = pcall(entity.get_local_player)
    if not ok or player == nil then return nil, nil end

    local alive = false
    pcall(function() alive = player:is_alive() end)
    if not alive then return nil, player end

    local weapon = nil
    pcall(function() weapon = player:get_player_weapon() end)
    return weapon, player
end

local function weapon_index(weapon)
    if weapon == nil then return nil end
    local ok, index = pcall(function() return weapon.m_iItemDefinitionIndex end)
    if ok and type(index) == "number" then return index end
    return nil
end

local function weapon_ready(weapon)
    local ok, next_attack = pcall(function() return weapon.m_flNextPrimaryAttack end)
    if not ok or type(next_attack) ~= "number" then return false end
    local ok_now, now = pcall(function() return globals.curtime end)
    if not ok_now or type(now) ~= "number" then return false end
    return next_attack <= now
end

local function release(reason)
    if not state.held then return end
    allow_defensive(false)
    allow_charge(true)
    state.held = false
    if reason ~= nil then
        print(LOG .. "released (" .. reason .. ")")
    end
end

local function hold()
    if not state.held then
        allow_defensive(true)
        if HOLD_CHARGE then allow_charge(false) end
        state.held = true
        print(LOG .. "holding defensive for the revolver" ..
              (HOLD_CHARGE and ", recharge denied" or ""))
    end
    state.ticks = state.ticks + 1
end

local function on_createmove(cmd)
    if cmd == nil then return end

    if not dt_enabled() then
        release("double tap off")
        return
    end

    local weapon = held_weapon()
    if weapon == nil then
        release("no weapon")
        return
    end

    if weapon_index(weapon) ~= REVOLVER then
        release("not the revolver")
        return
    end

    if charge() < 1 then
        -- mid recharge: stay out of the way and let it finish
        release("recharging")
        return
    end

    local want = (MODE == "always") or weapon_ready(weapon)
    if not want then
        release("not ready")
        return
    end

    hold()
    cmd.force_defensive = true
end

local ok, err = pcall(function()
    if events.createmove ~= nil and events.createmove.set ~= nil then
        events.createmove:set(on_createmove)
    else
        events.createmove(on_createmove)
    end
end)

if not ok then
    print(LOG .. "hook failed: " .. tostring(err))
end

pcall(function()
    events.shutdown(function() release("shutdown") end, true)
end)

return {
    release = function() release("manual") end,
    state   = function()
        return { held = state.held, ticks = state.ticks, mode = MODE,
                 hold_charge = HOLD_CHARGE }
    end,
    on_createmove = on_createmove,
    hooked = ok,
}
