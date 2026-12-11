-- Osnova Legitbot Tuning
-- Standalone add-on: adjusts Aimware's built-in Legitbot values only.
-- It does not implement target selection or angle injection; hitbox priorities,
-- trigger settings, and activation key remain controlled by Aimware's own menu.

local parent = gui.Reference("Legitbot", "Aimbot")
if not parent then parent = gui.Reference("Legitbot") end

local box = gui.Groupbox(parent, "Osnova | Humanization", 16, 300, 300, 360)
local enabled = gui.Checkbox(box, "osnova_legit_enable", "Enable adaptive tuning", false)
local dynamic_fov = gui.Checkbox(box, "osnova_legit_dynamic_fov", "Dynamic FOV by movement", true)
local fov = gui.Slider(box, "osnova_legit_fov", "Base maximum FOV", 3.0, 0.2, 20.0, 0.1)
local move_scale = gui.Slider(box, "osnova_legit_move_scale", "FOV reduction while moving (%)", 35, 0, 90, 1)
local humanize = gui.Checkbox(box, "osnova_legit_humanize", "Adaptive humanization", true)
local smooth = gui.Slider(box, "osnova_legit_smooth", "Smoothing", 5.0, 1.0, 30.0, 0.1)
local randomize = gui.Slider(box, "osnova_legit_random", "Randomization", 2.0, 0.0, 10.0, 0.1)
local curve = gui.Slider(box, "osnova_legit_curve", "Curve", 0.5, 0.0, 2.0, 0.01)
local restore = gui.Checkbox(box, "osnova_legit_restore", "Restore values when disabled", true)

local groups = {"shared", "pistol", "hpistol", "smg", "rifle", "shotgun", "scout", "sniper", "asniper", "lmg", "zeus"}
local originals = {}
local function read(path)
    local ok, value = pcall(gui.GetValue, path)
    if ok and type(value) == "number" then return value end
    return nil
end
local function write(path, value)
    if value ~= nil then pcall(gui.SetValue, path, value) end
end
local function capture(group)
    if originals[group] then return end
    local prefix = "lbot.weapon."
    originals[group] = {
        fov = read(prefix .. "target." .. group .. ".maxfov"),
        smooth = read(prefix .. "aim." .. group .. ".smooth"),
        randomize = read(prefix .. "aim." .. group .. ".randomize"),
        curve = read(prefix .. "aim." .. group .. ".curve"),
    }
end
local function restore_all()
    for group, values in pairs(originals) do
        local prefix = "lbot.weapon."
        write(prefix .. "target." .. group .. ".maxfov", values.fov)
        write(prefix .. "aim." .. group .. ".smooth", values.smooth)
        write(prefix .. "aim." .. group .. ".randomize", values.randomize)
        write(prefix .. "aim." .. group .. ".curve", values.curve)
    end
end

-- Aimware weapon-type ids: pistol=1, SMG=2, rifle=3, shotgun=4,
-- sniper=5, machine gun=6. Item definition IDs refine sniper/pistol groups.
local def_group = {
    [1]="hpistol", [64]="hpistol", [40]="scout", [9]="sniper",
    [11]="asniper", [38]="asniper", [31]="zeus",
}
local function active_group(lp)
    local weapon
    pcall(function() weapon = lp:GetPropEntity("m_hActiveWeapon") end)
    if not weapon then return "shared" end
    local def
    pcall(function() def = weapon:GetWeaponID() end)
    if def_group[def] then return def_group[def] end
    local wt
    pcall(function() wt = weapon:GetWeaponType() end)
    local map = {[1]="pistol", [2]="smg", [3]="rifle", [4]="shotgun", [5]="sniper", [6]="lmg"}
    return map[wt] or "shared"
end
local function speed_2d(lp)
    local vel
    pcall(function() vel = lp:GetPropVector("m_vecVelocity") end)
    if not vel or not vel.x then return 0 end
    return math.sqrt(vel.x * vel.x + vel.y * vel.y)
end
local was_enabled = false
local function update()
    local on = enabled:GetValue() and gui.GetValue("lbot.master")
    if not on then
        if was_enabled and restore:GetValue() then restore_all() end
        was_enabled = false
        return
    end
    was_enabled = true
    local lp = entities.GetLocalPlayer()
    if not lp or not lp:IsAlive() then return end
    local group = active_group(lp)
    capture(group)

    local v = speed_2d(lp)
    local movement_factor = math.min(1, v / 250)
    local target_fov = fov:GetValue()
    if dynamic_fov:GetValue() then
        target_fov = target_fov * (1 - movement_factor * move_scale:GetValue() / 100)
    end
    write("lbot.weapon.target." .. group .. ".maxfov", target_fov)

    if humanize:GetValue() then
        -- Faster motion slightly increases smoothing and curve, while randomization
        -- is deliberately bounded by the user's slider rather than accumulating.
        write("lbot.weapon.aim." .. group .. ".smooth", smooth:GetValue() * (1 + movement_factor * 0.35))
        write("lbot.weapon.aim." .. group .. ".randomize", randomize:GetValue())
        write("lbot.weapon.aim." .. group .. ".curve", curve:GetValue())
    end
end
callbacks.Register("Draw", "osnova_legit_update", update)
callbacks.Register("Unload", "osnova_legit_unload", function()
    if restore:GetValue() then restore_all() end
    pcall(function() callbacks.Unregister("Draw", "osnova_legit_update") end)
    pcall(function() callbacks.Unregister("Unload", "osnova_legit_unload") end)
end)

print("[osnova Legit] tuning module loaded")
