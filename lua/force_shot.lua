--[[
    Force Shot for Neverlose (CS:GO)

    Drop this file into your Neverlose Lua folder and load it. It is a plain
    script: nothing from the cheat has to be patched and no other library is
    needed.

    What it does

    While the force key is held and the local player is alive, the ragebot's
    Hit Chance is overridden down to the value set below (0 by default). The
    ragebot then fires as soon as it has a valid target instead of waiting for
    the hit chance roll to pass. With "Wait for accuracy" enabled the Auto Stop
    -> Force Accuracy switch is overridden to true at the same time, so the shot
    still leaves at the weapon's maximum accuracy.

    Nothing is written into the config: every change goes through
    MenuItem:override(), which is dropped again on release, on death and when
    the script unloads.
]]

local script_group = ui.create("Force Shot")

-- the item itself only creates the bind, its state is read back through
-- ui.get_binds() below, which also honours the hold / toggle mode the user set
local force_key = script_group:hotkey("Force shot", 0)
local forced_chance = script_group:slider("Forced hit chance", 0, 100, 0)
local wait_accuracy = script_group:switch("Wait for accuracy", true)
local damage_enabled = script_group:switch("Override min. damage", false)
local forced_damage = script_group:slider("Min. damage", 0, 100, 60)

-- The ragebot keeps one "Selection" group per weapon mode. The 4-argument
-- ui.find resolves the one of the mode currently in use, the 5-argument form
-- reaches a specific mode, so both are collected and every resolved item is
-- overridden together: switching weapons mid-hold keeps working.
local weapon_modes = {
	"Auto",
	"Scout",
	"AWP",
	"Heavy Pistols",
	"Pistols",
	"Other",
}

local chance_items = {}
local seen_ids = {}

local function remember(item)
	if item == nil then
		return
	end

	local ok, id = pcall(function()
		return item:id()
	end)

	if not ok or id == nil or seen_ids[id] then
		return
	end

	seen_ids[id] = true
	chance_items[#chance_items + 1] = item
end

local function resolve(...)
	local ok, item = pcall(ui.find, ...)
	if ok and item ~= nil then
		return item
	end
	return nil
end

-- Resolution is repeated before every apply: ui.find() answers with the group
-- of the weapon mode that is currently in use, so a weapon switch during a hold
-- can surface an item that was not there a moment ago.
local accuracy_item = nil
local damage_item = nil

local function refresh()
	remember(resolve("Aimbot", "Ragebot", "Selection", "Hit Chance"))

	for index = 1, #weapon_modes do
		remember(resolve("Aimbot", "Ragebot", weapon_modes[index], "Selection", "Hit Chance"))
	end

	accuracy_item = accuracy_item or resolve("Aimbot", "Ragebot", "Accuracy", "Auto Stop", "Force Accuracy")
	damage_item = damage_item or resolve("Aimbot", "Ragebot", "Selection", "Min. Damage")
end

refresh()

local active = false
local applied_items = 0


local function undo()
	for index = 1, #chance_items do
		pcall(function()
			chance_items[index]:override(nil)
		end)
	end

	if accuracy_item ~= nil then
		pcall(function()
			accuracy_item:override(nil)
		end)
	end

	if damage_item ~= nil then
		pcall(function()
			damage_item:override(nil)
		end)
	end

	active = false
	applied_items = 0
end

local function apply()
	for index = 1, #chance_items do
		pcall(function()
			chance_items[index]:override(forced_chance:get())
		end)
	end

	if wait_accuracy:get() and accuracy_item ~= nil then
		pcall(function()
			accuracy_item:override(true)
		end)
	end

	if damage_enabled:get() and damage_item ~= nil then
		pcall(function()
			damage_item:override(forced_damage:get())
		end)
	end

	active = true
	applied_items = #chance_items
end

-- The bind is read back through ui.get_binds() because that is the documented
-- shape (name + active), while MenuItem:get() on a hotkey differs between
-- builds.
local function bind_held()
	local ok, binds = pcall(ui.get_binds)
	if not ok or binds == nil then
		return false
	end

	for _, entry in pairs(binds) do
		if type(entry) == "table" and entry.name == "Force shot" then
			return entry.active == true
		end
	end

	return false
end

local function can_force()
	if not globals.is_in_game then
		return false
	end

	local ok, player = pcall(entity.get_local_player)
	if not ok or player == nil then
		return false
	end

	local ok_alive, alive = pcall(function()
		return player:is_alive()
	end)

	return ok_alive and alive == true
end

events.createmove:set(function(cmd)
	local held = bind_held() and can_force()

	if not held then
		if active then
			undo()
		end
		return
	end

	refresh()

	if not active or #chance_items ~= applied_items then
		apply()
	end
end)

events.shutdown:set(function()
	undo()
end)

if #chance_items == 0 then
	print_error("[force shot] the ragebot Hit Chance item was not found, the script will not do anything")
else
	print(("[force shot] loaded, %d Hit Chance item(s) hooked, bind the key in Scripts -> Force Shot"):format(#chance_items))
end
