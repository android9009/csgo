--[[
    Force Shot — standalone Neverlose (CS:GO) script.

    Works on a stock Neverlose: it uses nothing but the documented Lua API, so
    it does not care which build of the cheat loads it and nothing else has to
    be installed next to it.

    What it does

    One checkbox. While it is ticked, the ragebot's Hit Chance is overridden to
    0 and Auto Stop -> Force Accuracy is overridden to true, so the bot keeps
    stopping until the weapon is at its maximum accuracy and then fires without
    waiting for the hit chance roll. Unticking it (or unloading the script) drops
    every override again — nothing is written into your config.
]]

-- A Lua tab cannot inject rows into the native Ragebot tab, so the checkbox
-- gets its own tab in Scripts. Both documented overloads are tried because the
-- argument order differs between builds.
local function create_group()
	local attempts = {
		{ "Force Shot" },
		{ "Force Shot", "Force Shot" },
	}

	for index = 1, #attempts do
		local ok, group = pcall(ui.create, unpack(attempts[index]))
		if ok and group ~= nil then
			return group, "Scripts -> Force Shot"
		end
	end

	return nil
end

local menu_group, location = create_group()

if menu_group == nil then
	print_error("[force shot] could not create the menu group, the script will not do anything")
	return
end

local enabled = menu_group:switch("Force Shot", false)

-- Every weapon mode owns its own "Selection" group, and some builds answer the
-- 4-argument ui.find with the mode that is currently in use. Both forms are
-- tried and every resolved item is overridden together, so switching weapons
-- while the box is ticked keeps working.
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

-- Item labels are matched as the menu shows them; a few spellings are tried so
-- a localized / renamed build still resolves.
local chance_names = { "Hit Chance", "Hit chance", "HitChance" }
local accuracy_names = { "Force Accuracy", "Force accuracy" }

local accuracy_item = nil

local function refresh()
	for name_index = 1, #chance_names do
		remember(resolve("Aimbot", "Ragebot", "Selection", chance_names[name_index]))

		for index = 1, #weapon_modes do
			remember(resolve("Aimbot", "Ragebot", weapon_modes[index], "Selection", chance_names[name_index]))
		end
	end

	if accuracy_item == nil then
		for name_index = 1, #accuracy_names do
			accuracy_item = resolve("Aimbot", "Ragebot", "Accuracy", "Auto Stop", accuracy_names[name_index])
			if accuracy_item ~= nil then
				break
			end
		end
	end
end

refresh()

local applied = false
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

	applied = false
	applied_items = 0
end

local function apply()
	for index = 1, #chance_items do
		pcall(function()
			chance_items[index]:override(0)
		end)
	end

	if accuracy_item ~= nil then
		pcall(function()
			accuracy_item:override(true)
		end)
	end

	applied = true
	applied_items = #chance_items
end

events.createmove:set(function(cmd)
	if not enabled:get() then
		if applied then
			undo()
		end
		return
	end

	refresh()

	if not applied or #chance_items ~= applied_items then
		apply()
	end
end)

events.shutdown:set(function()
	undo()
end)

if #chance_items == 0 then
	print_error("[force shot] the ragebot Hit Chance item was not found, the script will not do anything")
	print("[force shot] check it yourself with: print(ui.find(\"Aimbot\", \"Ragebot\", \"Selection\", \"Hit Chance\"))")
else
	local ok, current = pcall(function()
		return chance_items[1]:get()
	end)

	print(("[force shot] loaded (%s), %d Hit Chance item(s) hooked, current value: %s")
		:format(location, #chance_items, ok and tostring(current) or "?"))
end
