--[[
    backtrack_safe.lua — Neverlose

    Задача: чит не должен сам выбирать «глубокую» запись, если она уже вне
    безопасного окна. Из Lua нельзя переписать его выбор записи, но можно
    посчитать это окно и возраст записи САМОМУ — до выстрела — и на этот тик
    поставить глубину бэктрэка такую, по которой сервер реально даст попасть.

    Как считается окно (всё по документированному API):

      окно = sv_maxunlag (0.2 c) − (наша задержка в обе стороны + интерполяция)

    Остаток — это то, сколько тиков назад сервер ещё принимает запись. Всё, что
    глубже, сервер отбросит: отсюда и промахи «backtrack failure» /
    «correction» в логах.

    Возраст записи считается как разница между временем симуляции локального
    игрока (последний полученный тик) и целью, делённая на интервал тика.
    Разница больше окна — на этот тик глубина ставится 0 (стреляем только по
    текущей записи), плюс включается force safe point, если пункт нашёлся.

    Дополнительно:
      * чок/лосс выше порога — окно принудительно режется (на лагающем
        соединении глубокие записи врут чаще, чем помогают);
      * обучение по исходам: промах с «backtrack failure» / «correction»
        запрещает этому игроку глубину больше 0 на N тиков, попадание
        возвращает нормальную глубину;
      * индикатор: текущее окно в тиках, возраст записи по цели, сколько
        целей сейчас зажато в 0.
]]

local TICKRATE_DEFAULT = 64
local MAX_UNLAG = 0.200 -- sv_maxunlag по умолчанию, c
local INTERP_TICKS = 2

local state = {
    tick = 0,
    interval = 1 / TICKRATE_DEFAULT,
    window = 0,
    age = 0,
    clamped = 0,
    sim_fields_ok = true,
}

-- [entity_index] = {block_until, last_state, hits, misses, last_age}
local players = {}

-- ============================================================== утилиты ====

local function clamp(value, low, high)
    if value < low then return low end
    if value > high then return high end
    return value
end

-- entity:get_simulation_time() возвращает таблицу, а имена полей в разных
-- сборках отличаются. Перебираем известные варианты и числовые индексы.
local function sim_time(entity)
    local ok, tbl = pcall(function()
        return entity:get_simulation_time()
    end)
    if not ok or type(tbl) ~= "table" then
        return nil, nil
    end
    local current = tbl.simulation_time or tbl.current or tbl.new or tbl.simtime
        or tbl.current_time or tbl[1]
    local old = tbl.old or tbl.previous or tbl.old_time or tbl[2]
    if type(current) ~= "number" or current <= 0 then
        return nil, nil
    end
    if type(old) ~= "number" then
        old = nil
    end
    return current, old
end

local function server_interval()
    -- Тикрейт берём из cvar, если он читается; иначе 64.
    local ok, value = pcall(function()
        return cvar.sv_maxupdaterate:int()
    end)
    local rate = ok and value or TICKRATE_DEFAULT
    if rate == 128 or rate == 64 then
        return 1 / rate
    end
    -- 66 / 100 / что-то своё: снапим к ближайшему стандартному тикрейту.
    if rate and rate > 90 then
        return 1 / 128
    end
    return 1 / TICKRATE_DEFAULT
end

local function latency_seconds()
    local ok, value = pcall(function()
        return net.latency[1] + net.latency[0]
    end)
    if ok and type(value) == "number" then
        return value
    end
    return 0
end

local function choke_ratio()
    local ok, value = pcall(function()
        return math.max(net.choke[1] or 0, net.choke[0] or 0)
    end)
    if ok and type(value) == "number" then
        return value
    end
    return 0
end

local function loss_ratio()
    local ok, value = pcall(function()
        return math.max(net.loss[1] or 0, net.loss[0] or 0)
    end)
    if ok and type(value) == "number" then
        return value
    end
    return 0
end

-- Сколько тиков назад сервер ещё принимает запись.
local function safe_window(interval)
    local budget = MAX_UNLAG - latency_seconds() - interval * INTERP_TICKS
    local ticks = math.floor(budget / interval + 0.5)
    ticks = clamp(ticks, 0, 16)
    -- На лагающем соединении глубокие записи врут чаще, чем помогают.
    if choke_ratio() > 0.30 or loss_ratio() > 0.10 then
        ticks = math.min(ticks, 1)
    end
    return ticks
end

-- ================================================================ меню =====

local menu = ui.create("backtrack safe")

local master = menu:switch("Включить", true)
local max_depth = menu:slider("Максимальная глубина, тики", 0, 16, 12, 1,
    "Верхняя граница, которую скрипт никогда не превысит, даже если окно шире."
)
local respect_choke = menu:switch("Резать глубину при чоке/лоссе", true)
local learn_misses = menu:switch("Учить по промахам", true)
local block_ticks = menu:slider("Сколько тиков не пускать в глубину после промаха", 8, 128, 48, 1)
local show_indicator = menu:switch("Индикатор", true)

local refs = { backtrack = nil, safe_point = nil }
local saved = {}

local function try_find(paths)
    for _, path in ipairs(paths) do
        local ok, item = pcall(ui.find, path[1], path[2], path[3], path[4])
        if ok and item then
            local ok_get, value = pcall(item.get, item)
            if ok_get then
                return item, value
            end
        end
    end
    return nil
end

local function resolve_menu()
    refs.backtrack = try_find({
        { "aimbot", "ragebot", "accuracy", "backtrack" },
        { "aimbot", "ragebot", "accuracy", "backtrack time" },
        { "aimbot", "ragebot", "main", "backtrack" },
        { "aimbot", "ragebot", "accuracy", "lag record" },
        { "aimbot", "ragebot", "lag record", "backtrack" },
    })
    refs.safe_point = try_find({
        { "aimbot", "ragebot", "accuracy", "force safe point" },
        { "aimbot", "ragebot", "main", "force safe point" },
        { "aimbot", "ragebot", "accuracy", "prefer safe point" },
    })
    for name, item in pairs(refs) do
        if item then
            local ok, value = pcall(item.get, item)
            saved[name] = ok and value or nil
        end
    end
    print(string.format("[backtrack safe] слайдер бэктрэка: %s, force safe point: %s",
        refs.backtrack and "найден" or "нет",
        refs.safe_point and "найден" or "нет"))
end

local function restore_menu()
    for name, item in pairs(refs) do
        if item and saved[name] ~= nil then
            pcall(item.set, item, saved[name])
        end
    end
end

-- ============================================================== события ====

local function target_state(index)
    if not index or index == 0 then
        return nil
    end
    local entry = players[index]
    if not entry then
        entry = { block_until = 0, hits = 0, misses = 0 }
        players[index] = entry
    end
    return entry
end

local function on_aim_fire(shot)
    if not master:get() or not learn_misses:get() or not shot then
        return
    end
    local entry = target_state(shot.target and shot.target:get_index() or nil)
    if not entry then
        return
    end
    entry.last_age = shot.backtrack
    if shot.state == nil then
        entry.hits = entry.hits + 1
        entry.block_until = 0
        return
    end
    entry.misses = entry.misses + 1
    if shot.state == "backtrack failure" or shot.state == "correction" then
        entry.block_until = state.tick + math.floor(block_ticks:get())
        print(string.format("[backtrack safe] цель %d: «%s» на %d тиках — глубина зажата в 0",
            shot.target:get_index(), shot.state, tonumber(shot.backtrack) or 0))
    end
end

local function on_createmove(cmd)
    if not cmd then
        return
    end
    state.tick = tonumber(cmd.tickcount) or (state.tick + 1)
    if not master:get() then
        return
    end
    restore_menu()

    state.interval = server_interval()
    state.window = safe_window(state.interval)
    if not respect_choke:get() then
        state.window = clamp(math.floor(MAX_UNLAG / state.interval + 0.5), 0, 16)
    end

    local depth = math.min(state.window, math.floor(max_depth:get()))

    local threat = entity.get_threat()
    local local_player = entity.get_local_player()
    if threat and threat:is_enemy() and local_player and local_player:is_alive() then
        local enemy_sim = sim_time(threat)
        local local_sim = sim_time(local_player)
        if enemy_sim and local_sim then
            -- Возраст записи цели в тиках относительно нашего последнего тика.
            state.age = math.max(0, math.floor((local_sim - enemy_sim) / state.interval + 0.5))
            if state.age > state.window then
                -- Запись дальше безопасного окна: этот тик — только свежая.
                depth = 0
                if refs.safe_point and refs.safe_point.set then
                    pcall(refs.safe_point.set, refs.safe_point, true)
                end
            end
        elseif state.sim_fields_ok then
            state.sim_fields_ok = false
            print("[backtrack safe] не смог прочитать simulation_time — работаю по окну и обучению")
        end

        local entry = players[threat:get_index()]
        if entry and entry.block_until > state.tick then
            depth = 0
        end
    end

    state.clamped = depth
    if refs.backtrack and refs.backtrack.set then
        pcall(refs.backtrack.set, refs.backtrack, depth)
    end
end

local function on_render()
    if not show_indicator:get() then
        return
    end
    local font = render.load_font("Verdana", 12, "b")
    local x, y = 20, 250
    local color_text = color(235, 235, 235)
    local color_warn = color(255, 160, 120)
    render.text(font, vector(x, y, 0), color_text, "l",
        string.format("backtrack safe: окно %d тиков, глубина %d", state.window, state.clamped))
    render.text(font, vector(x, y + 14, 0), state.age > state.window and color_warn or color_text, "l",
        string.format("возраст записи цели: %d тиков", state.age))
end

local function on_shutdown()
    restore_menu()
end

-- ================================================================ старт ====

local function guard(name, fn)
    return function(...)
        local ok, err = pcall(fn, ...)
        if not ok then
            print_error(string.format("[backtrack safe] %s: %s", name, tostring(err)))
        end
    end
end

resolve_menu()

events.aim_fire:set(guard("aim_fire", on_aim_fire))
events.createmove:set(guard("createmove", on_createmove))
events.render:set(guard("render", on_render))
events.shutdown:set(guard("shutdown", on_shutdown))

print("[backtrack safe] загружен")
