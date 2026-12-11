-- Osnova Scoreboard Equipment
-- Shows only weapons reported by ordinary client game events (item_purchase,
-- item_equip, weapon_fire). It does not inspect player inventory/entity memory.

-- This Aimware build's dump shows client.GetPlayerInfo is absent. Fail closed:
-- don't register events or call Panorama until every API this module needs exists.
if type(client) ~= "table" or type(client.GetPlayerInfo) ~= "function"
    or type(client.GetPlayerNameByIndex) ~= "function"
    or type(client.AllowListener) ~= "function"
    or type(globals) ~= "table" or type(globals.MaxClients) ~= "function"
    or type(globals.TickCount) ~= "function"
    or type(panorama) ~= "table" or type(panorama.RunScript) ~= "function"
    or type(callbacks) ~= "table" or type(callbacks.Register) ~= "function" then
    pcall(print, "[osnova Scoreboard] disabled: required Aimware Lua API unavailable")
    return
end

local known = {}
local last_push = -1000
local cached_json = nil
local PUSH_INTERVAL = 10

local function js_quote(value)
    return string.format("%q", tostring(value or ""))
end

local function event_player_name(event)
    local userid = nil
    pcall(function() userid = event:GetInt("userid") end)
    if not userid or userid == 0 then return nil end
    -- This Aimware build does not expose the older GetByUserID helpers.
    -- Resolve the event userid from the supported player-info table instead.
    local max_clients = 64
    pcall(function() max_clients = globals.MaxClients() end)
    for index = 1, max_clients do
        local info = nil
        pcall(function() info = client.GetPlayerInfo(index) end)
        if info and tonumber(info.UserID or info["UserID"]) == userid then
            local name = info.Name or info["Name"]
            if not name or name == "" then
                pcall(function() name = client.GetPlayerNameByIndex(index) end)
            end
            if name and name ~= "" then return name end
        end
    end
    return nil
end

local function weapon_icon_name(raw)
    if type(raw) ~= "string" then return nil end
    local name = raw:lower():gsub("^weapon_", ""):gsub("^item_", "")
    name = name:gsub("[^a-z0-9_]", "")
    if name == "" or name == "knife" or name == "bayonet" or name == "c4" then return nil end
    -- CS2 equipment icon basenames differ from a few event spellings.
    local aliases = {
        usp_silencer = "usp_silencer", m4a1_silencer = "m4a1_silencer",
        smokegrenade = "smokegrenade", hegrenade = "hegrenade",
        incgrenade = "incgrenade", flashbang = "flashbang",
        decoy = "decoy", molotov = "molotov", ssg08 = "ssg08",
        taser = "taser", healthshot = "healthshot",
    }
    return aliases[name] or name
end

local function record(name, raw)
    local icon = weapon_icon_name(raw)
    if not name or not icon then return end
    local list = known[name]
    if not list then list = {}; known[name] = list end
    -- Keep the scoreboard compact and show at most the five most recent known items.
    for i = #list, 1, -1 do
        if list[i] == icon then table.remove(list, i) end
    end
    table.insert(list, 1, icon)
    while #list > 5 do table.remove(list) end
    cached_json = nil
end

local function on_event(event)
    local event_name = ""
    pcall(function() event_name = event:GetName() end)
    if event_name == "round_prestart" then
        known = {}
        cached_json = nil
        return
    end
    if event_name ~= "item_purchase" and event_name ~= "item_equip" and event_name ~= "weapon_fire" then return end
    local name = event_player_name(event)
    local weapon = nil
    pcall(function() weapon = event:GetString("weapon") end)
    if not weapon or weapon == "" then pcall(function() weapon = event:GetString("item") end) end
    record(name, weapon)
end

local PANORAMA_UPDATE = [[
(function(payload) {
    var root = $.GetContextPanel();
    if (!root) return;
    var sb = root.FindChildTraverse('Scoreboard');
    if (!sb && root.id === 'Scoreboard') sb = root;
    if (!sb || !sb.IsValid()) return;

    var entries = payload;
    var rows = sb.FindChildrenWithClassTraverse('sb-row');
    if (!rows) return;
    rows.forEach(function(row) {
        var host = row && row.FindChildTraverse('id-sb-name__nameicons');
        var existing = host && host.FindChildTraverse('osnova-known-equipment');
        if (existing) existing.style.visibility = 'collapse';
    });
    entries.forEach(function(entry) {
        rows.forEach(function(row) {
            if (!row || !row.IsValid()) return;
            var namePanel = row.FindChildTraverse('name');
            var rowName = namePanel && namePanel.text ? namePanel.text : '';
            if (rowName !== entry.name) return;
            var host = row.FindChildTraverse('id-sb-name__nameicons');
            if (!host) return;
            var box = host.FindChildTraverse('osnova-known-equipment');
            if (!box) {
                box = $.CreatePanel('Panel', host, 'osnova-known-equipment');
                box.style.flowChildren = 'right';
                box.style.height = '20px';
                box.style.width = 'fit-children';
                box.style.verticalAlign = 'center';
                box.style.marginLeft = '4px';
                box.__osnSig = '';
            }
            box.style.visibility = 'visible';
            var signature = entry.weapons.join('|');
            if (box.__osnSig === signature) return;
            box.__osnSig = signature;
            box.RemoveAndDeleteChildren();
            entry.weapons.forEach(function(icon) {
                var image = $.CreatePanel('Image', box, 'osnova-' + icon);
                image.SetImage('file://{images}/icons/equipment/' + icon + '.svg');
                image.scaling = 'stretch-aspect-preserve';
                image.style.width = '34px';
                image.style.height = '16px';
                image.style.margin = '0px 2px';
                image.style.verticalAlign = 'center';
            });
        });
    });
})(__OSN_DATA__);
]]

local function serialize()
    if cached_json then return cached_json end
    local entries = {}
    for name, list in pairs(known) do
        local weapons = {}
        for i = 1, #list do weapons[#weapons + 1] = js_quote(list[i]) end
        entries[#entries + 1] = "{name:" .. js_quote(name) .. ",weapons:[" .. table.concat(weapons, ",") .. "]}"
    end
    cached_json = "[" .. table.concat(entries, ",") .. "]"
    return cached_json
end

local function draw_update()
    local tick = globals.TickCount()
    if tick - last_push < PUSH_INTERVAL then return end
    last_push = tick
    local data = serialize()
    local script = PANORAMA_UPDATE:gsub("__OSN_DATA__", function() return data end)
    pcall(function() panorama.RunScript(script) end)
end

pcall(function() client.AllowListener("item_purchase") end)
pcall(function() client.AllowListener("item_equip") end)
pcall(function() client.AllowListener("weapon_fire") end)
pcall(function() client.AllowListener("round_prestart") end)
pcall(function() client.AllowListener("round_start") end)
callbacks.Register("FireGameEvent", "osnova_scoreboard_events", on_event)
callbacks.Register("Draw", "osnova_scoreboard_draw", draw_update)
callbacks.Register("Unload", "osnova_scoreboard_unload", function()
    pcall(function() callbacks.Unregister("FireGameEvent", "osnova_scoreboard_events") end)
    pcall(function() callbacks.Unregister("Draw", "osnova_scoreboard_draw") end)
    pcall(function() callbacks.Unregister("Unload", "osnova_scoreboard_unload") end)
    pcall(function()
        panorama.RunScript([[var r=$.GetContextPanel(); var s=r&&r.FindChildTraverse('Scoreboard'); if(s){ var a=s.FindChildrenWithClassTraverse('sb-row'); a.forEach(function(x){var h=x.FindChildTraverse('id-sb-name__nameicons'); var b=h&&h.FindChildTraverse('osnova-known-equipment'); if(b)b.DeleteAsync(0);}); }]])
    end)
end)

print("[osnova Scoreboard] last-known equipment module loaded")
