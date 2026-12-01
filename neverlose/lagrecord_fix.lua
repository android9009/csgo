--[[
    lagrecord_fix.lua — Neverlose

    Что делает (по факту, а не «улучшает резольвер»):

    1. Брик/невалидный бэктрэк. Слушает events.aim_fire и смотрит state:
       "correction", "backtrack failure", "misprediction", "prediction error",
       "unregistered shot". Такой промах означает, что запись, по которой
       считали, серверу не соответствует. Цель помечается дискредитированной
       на N тиков, и на это время скрипт поднимает минимальный хитшанс до 100
       (и, если нашёлся, включает force safe point) — раgebot перестаёт
       стрелять по мусорной записи и ждёт свежую.

    2. Анреги/бэктрэк-фейлы часто лечатся чоком: пока метка свежая, команда
       отправляется с cmd.send_packet = true, то есть без лишних choked
       команд, из-за которых сервер видит другую запись.

    3. Спред. В createmove читаем реальные spread + inaccuracy нашей пушки
       (entity:get_spread / get_inaccuracy) и, если суммарный конус больше
       порога, тормозим себя и не чокаем: block_movement = 2 плюс
       send_packet = true. Выстрел в молоко сам по себе не появится.

    4. Мультипойнты. Прямого доступа к ним в API нет, поэтому скрипт ищет
       слайдер в меню по списку путей и, если нашёл — на время дискредитации
       срезает масштаб мультипойнтов до 0 (одна точка = меньше мусорных
       точек по неверной позе). Если не нашёл — просто не трогает.

    5. Индикатор: хитрейт, топ-причина промахов, средний бэктрэк, число
       дискредитированных целей. По нему видно, лечится ситуация вообще или
       это проблема резольвера чита, до которой из Lua не достать.

    Все обращения к меню — через pcall: незнакомый путь не роняет скрипт, а
    просто оставляет фичу выключенной. Исходные значения пунктов меню
    запоминаются при загрузке и возвращаются на выгрузке.
]]

local TICKRATE = 64

-- ============================================================ состояние ====

local state = {
    tick = 0,
    shots = 0,
    hits = 0,
    by_reason = {},
    backtrack_sum = 0,
    backtrack_count = 0,
}

-- [entity_index] = {discredit_until, unchoke_until, reason, misses, hits}
local targets = {}

-- Найденные пункты меню: nil, если путь не резолвится в этой сборке NL.
local refs = {
    hit_chance = nil,
    safe_point = nil,
    multipoint = nil,
    backtrack = nil,
}
local saved = {} -- исходные значения найденных пунктов

-- ================================================================ меню =====

local menu = ui.create("lagrecord fix")

local master = menu:switch("Включить", true)
local guard_brick = menu:switch("Не стрелять в брик и невалидный бэктрэк", true)
local discredit_ticks = menu:slider("Сколько тиков дискредитировать цель", 8, 128, 48, 1,
    "После промаха по неверной записи цель не получает выстрел в голову это время."
)
local guard_unchoke = menu:switch("Снимать чок после анрега/фейла бэктрэка", true)
local unchoke_ticks = menu:slider("Сколько тиков не чокать", 2, 32, 8, 1)
local guard_spread = menu:switch("Не стрелять в раздутый спред", true)
local spread_limit = menu:slider("Порог спреда, градусы", 0.1, 3.0, 0.7, 0.05,
    "Суммарный spread + inaccuracy в градусах, выше которого скрипт тормозит себя."
)
local trim_multipoint = menu:switch("Срезать мультипойнты по дискредитированной цели", true)
local backtrack_off = menu:switch("Отрубить бэктрэк (стрелять только по свежей записи)", true)
local backtrack_value = menu:slider("Глубина бэктрэка, тики", 0, 16, 0, 1,
    "0 — стрелять только по текущей записи, без игры в старые. Это и есть «отрубить лагрекорд»: " ..
    "мусорных записей в выборке не остаётся, читу нечего промахивать."
)
local show_indicator = menu:switch("Индикатор", true)

-- ====================================================== поиск пунктов ======

local function try_find(paths)
    for _, path in ipairs(paths) do
        local ok, item = pcall(ui.find, path[1], path[2], path[3], path[4])
        if ok and item then
            local ok_get, value = pcall(item.get, item)
            if ok_get then
                return item, value
            end
        end
        -- Пятиаргументный вариант (с sub_tab) тоже пробуем.
        if path[5] then
            local ok2, item2 = pcall(ui.find, path[1], path[2], path[3], path[4], path[5])
            if ok2 and item2 then
                local ok_get2, value2 = pcall(item2.get, item2)
                if ok_get2 then
                    return item2, value2
                end
            end
        end
    end
    return nil
end

local function resolve_menu()
    refs.hit_chance = try_find({
        { "aimbot", "ragebot", "main", "minimum hit chance" },
        { "aimbot", "ragebot", "accuracy", "minimum hit chance" },
        { "aimbot", "ragebot", "main", "hit chance" },
        { "aimbot", "ragebot", "accuracy", "hit chance" },
        { "Aimbot", "Ragebot", "Main", "Minimum hit chance" },
    })
    refs.safe_point = try_find({
        { "aimbot", "ragebot", "accuracy", "force safe point" },
        { "aimbot", "ragebot", "main", "force safe point" },
        { "aimbot", "ragebot", "accuracy", "prefer safe point" },
    })
    refs.multipoint = try_find({
        { "aimbot", "ragebot", "accuracy", "multipoint" },
        { "aimbot", "ragebot", "accuracy", "multipoint scale" },
        { "aimbot", "ragebot", "main", "multipoint" },
    })
    refs.backtrack = try_find({
        { "aimbot", "ragebot", "accuracy", "backtrack" },
        { "aimbot", "ragebot", "accuracy", "backtrack time" },
        { "aimbot", "ragebot", "main", "backtrack" },
        { "aimbot", "ragebot", "accuracy", "lag record" },
        { "aimbot", "ragebot", "lag record", "backtrack" },
    })

    local found = {}
    for name, item in pairs(refs) do
        if item then
            table.insert(found, name)
            local ok, value = pcall(item.get, item)
            saved[name] = ok and value or nil
        end
    end
    print("[lagrecord fix] найдено в меню: " ..
        (#found > 0 and table.concat(found, ", ") or "ничего, работают только гварды чока и спреда"))
end

local function restore_menu()
    for name, item in pairs(refs) do
        if item and saved[name] ~= nil then
            pcall(item.set, item, saved[name])
        end
    end
end

-- ============================================================== утилиты ====

local function track(index)
    if index == nil or index == 0 then
        return nil
    end
    local t = targets[index]
    if not t then
        t = { discredit_until = 0, unchoke_until = 0, misses = 0, hits = 0 }
        targets[index] = t
    end
    return t
end

local BRICK = {
    ["correction"] = true,
    ["backtrack failure"] = true,
    ["misprediction"] = true,
    ["prediction error"] = true,
    ["unregistered shot"] = true,
}

local UNCHOKE = {
    ["unregistered shot"] = true,
    ["backtrack failure"] = true,
}

local function hitrate()
    if state.shots == 0 then
        return 0
    end
    return state.hits / state.shots * 100
end

local function top_reason()
    local best, count = "-", 0
    for reason, n in pairs(state.by_reason) do
        if n > count then
            best, count = reason, n
        end
    end
    return best, count
end

local function discredited_count()
    local n = 0
    for _, t in pairs(targets) do
        if t.discredit_until > state.tick then
            n = n + 1
        end
    end
    return n
end

-- ================================================================ события ==

local function on_aim_fire(shot)
    if not shot or not master:get() then
        return
    end
    state.shots = state.shots + 1

    local t = track(shot.target and shot.target:get_index() or nil)
    local backtrack = tonumber(shot.backtrack) or 0
    state.backtrack_sum = state.backtrack_sum + backtrack
    state.backtrack_count = state.backtrack_count + 1

    if t then
        t.backtrack = backtrack
    end

    if shot.state == nil then
        -- Промаха нет: поза, по которой стреляли, серверу соответствовала.
        state.hits = state.hits + 1
        if t then
            t.hits = t.hits + 1
            t.discredit_until = 0
            t.reason = nil
        end
        return
    end

    state.by_reason[shot.state] = (state.by_reason[shot.state] or 0) + 1
    if not t then
        return
    end

    t.misses = t.misses + 1
    t.reason = shot.state

    if guard_brick:get() and BRICK[shot.state] then
        t.discredit_until = state.tick + math.floor(discredit_ticks:get())
        print(string.format("[lagrecord fix] брик: цель %d, причина «%s», бэктрэк %d тиков — цель дискредитирована",
            shot.target:get_index(), shot.state, backtrack))
    end

    if guard_unchoke:get() and UNCHOKE[shot.state] then
        t.unchoke_until = state.tick + math.floor(unchoke_ticks:get())
    end
end

local function apply_discrimination()
    if refs.hit_chance and refs.hit_chance.set then
        pcall(refs.hit_chance.set, refs.hit_chance, 100)
    end
    if refs.safe_point and refs.safe_point.set then
        pcall(refs.safe_point.set, refs.safe_point, true)
    end
    if trim_multipoint:get() and refs.multipoint and refs.multipoint.set then
        pcall(refs.multipoint.set, refs.multipoint, 0)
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

    -- Каждую команду начинаем с исходных значений: дискредитация ставится
    -- заново только на этот тик и только по актуальной цели.
    restore_menu()

    -- Отрубленный бэктрэк: глубину ведём на заданном значении в каждом тике,
    -- чтобы чит не подмешивал старые записи обратно.
    if backtrack_off:get() and refs.backtrack and refs.backtrack.set then
        pcall(refs.backtrack.set, refs.backtrack, math.floor(backtrack_value:get()))
    end

    local local_player = entity.get_local_player()
    if not local_player or not local_player:is_alive() then
        return
    end

    -- 1. Спред: реальный конус нашей пушки.
    if guard_spread:get() then
        local ok, spread, inaccuracy = pcall(function()
            return local_player:get_spread(), local_player:get_inaccuracy()
        end)
        if ok and spread and inaccuracy then
            local scatter = math.deg(spread + inaccuracy)
            if scatter > spread_limit:get() then
                cmd.block_movement = 2 -- полностью стоим: спред упадёт
                cmd.send_packet = true -- не чокаем лишнего
            end
        end
    end

    local threat = entity.get_threat()
    if not threat or not threat:is_enemy() then
        return
    end
    local t = targets[threat:get_index()]
    if not t then
        return
    end

    -- 2. Чок: пока метка свежая — команды уходят без лишнего чока.
    if guard_unchoke:get() and t.unchoke_until > state.tick then
        cmd.send_packet = true
    end

    -- 3. Брик: по дискредитированной цели стрелять не даём.
    if guard_brick:get() and t.discredit_until > state.tick then
        apply_discrimination()
    end
end

local function on_render()
    if not show_indicator:get() then
        return
    end
    local font = render.load_font("Verdana", 12, "b")
    local color_text = color(235, 235, 235)
    local color_bad = color(255, 120, 120)
    local x, y = 20, 200
    local reason, count = top_reason()
    local avg_backtrack = state.backtrack_count > 0
        and (state.backtrack_sum / state.backtrack_count) or 0

    render.text(font, vector(x, y, 0), color_text, "l",
        string.format("lagrecord fix: %d/%d (%.1f%%)", state.hits, state.shots, hitrate()))
    render.text(font, vector(x, y + 14, 0), color_text, "l",
        string.format("топ промах: %s x%d | бэктрэк %.1f тиков", reason, count, avg_backtrack))
    render.text(font, vector(x, y + 28, 0), discredited_count() > 0 and color_bad or color_text, "l",
        string.format("дискредитировано целей: %d", discredited_count()))
end

local function on_shutdown()
    restore_menu()
    print(string.format("[lagrecord fix] выгружен: %d выстрелов, хитрейт %.1f%%",
        state.shots, hitrate()))
end

-- ================================================================ старт ====

local function guard(name, fn)
    return function(...)
        local ok, err = pcall(fn, ...)
        if not ok then
            print_error(string.format("[lagrecord fix] %s: %s", name, tostring(err)))
        end
    end
end

resolve_menu()

events.aim_fire:set(guard("aim_fire", on_aim_fire))
events.createmove:set(guard("createmove", on_createmove))
events.render:set(guard("render", on_render))
events.shutdown:set(guard("shutdown", on_shutdown))

print("[lagrecord fix] загружен")
