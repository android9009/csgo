-- console_filter.lua — фильтр консоли CS:GO для скита.
--
-- Запустил скрипт — фильтр уже работает, в меню ничего нажимать не нужно.
--
-- Чистит консоль штатными cvar'ами движка (тот же приём, что в community
-- скриптах под другие читы):
--   con_filter_enable 1       — включить фильтр: в консоль проходят только
--                               строки, содержащие con_filter_text;
--   con_filter_text "<метка>" — сама метка;
--   con_filter_text_out ""    — ничего дополнительно не вырезаем.
-- Игровая шелуха (чат, войс-дата, Unknown command, отладка движка) в консоли
-- больше не висит.
--
-- Метка по умолчанию — "gamesense": под неё попадают строки самого чита
-- (например "[gamesense] [jitter] FIRE/HIT/MISS"), а всё остальное отсекается.
-- Метка правится в MISC → Miscellaneous → Console filter text. Пустая метка =
-- прятать вообще всё.
--
-- ПРОИЗВОДИТЕЛЬНОСТЬ. Никакого опроса по кадрам: ни paint, ни таймеров, ноль
-- работы в простое. Скрипт трогает движок ровно в трёх случаях:
--   1) один раз при загрузке;
--   2) когда сменился тумблер или метка (пользователь что-то поменял);
--   3) на редких событиях, которые могут сбросить фильтр, — ввод команды в
--      консоль (exec cfg), смена карты, загрузка уровня. И там сначала идёт
--      сравнение: если фильтр уже на месте, в движок ничего не пишется.
-- Объекты cvar кэшируются при первом обращении: по имени их больше не ищем.
--
-- Прежние значения con_filter_* запоминаются и возвращаются, когда галочку
-- снимаешь или скрипт выгружается: чужой конфиг не ломается.
--
-- cvar'ы трогаются через объекты cvar (gamesense API) с откатом на
-- client.get_cvar/client.set_cvar; если чего-то нет в сборке — скрипт тихо
-- ничего не делает, но не падает.

local DEFAULT_TOKEN = 'gamesense'

local NAMES = {
    enable = 'con_filter_enable',
    text = 'con_filter_text',
    out = 'con_filter_text_out'
}

-- ---------------------------------------------------------------- cvar'ы -----
-- Кэш объектов: cvar.con_filter_* резолвится один раз за запуск скрипта.
local objects = {}

local function object_of(name)
    local cached = objects[name]
    if cached ~= nil then
        return cached
    end
    if type(cvar) ~= 'table' then
        return nil
    end
    local ok, object = pcall(function()
        return cvar[name]
    end)
    if not ok or object == nil then
        return nil -- не кэшируем: движок может отдать объект позже
    end
    objects[name] = object
    return object
end

local function read_int(name, fallback)
    local object = object_of(name)
    if object ~= nil then
        local ok, value = pcall(object.get_int, object)
        if ok and type(value) == 'number' then
            return math.floor(value)
        end
    end
    if type(client) == 'table' and type(client.get_cvar) == 'function' then
        local ok, value = pcall(client.get_cvar, name)
        local number = ok and tonumber(value) or nil
        if number ~= nil then
            return math.floor(number)
        end
    end
    return fallback
end

local function read_string(name, fallback)
    local object = object_of(name)
    if object ~= nil then
        local ok, value = pcall(object.get_string, object)
        if ok and type(value) == 'string' then
            return value
        end
    end
    if type(client) == 'table' and type(client.get_cvar) == 'function' then
        local ok, value = pcall(client.get_cvar, name)
        if ok and type(value) == 'string' then
            return value
        end
    end
    return fallback
end

local function write_int(name, value)
    local object = object_of(name)
    if object ~= nil then
        local ok = pcall(object.set_int, object, value)
        if ok then
            return true
        end
    end
    if type(client) == 'table' and type(client.set_cvar) == 'function' then
        return (pcall(client.set_cvar, name, value)) == true
    end
    return false
end

local function write_string(name, value)
    local object = object_of(name)
    if object ~= nil then
        local ok = pcall(object.set_string, object, value)
        if ok then
            return true
        end
    end
    if type(client) == 'table' and type(client.set_cvar) == 'function' then
        return (pcall(client.set_cvar, name, value)) == true
    end
    return false
end

-- --------------------------------------------------- сохранение и откат ------
local saved = nil        -- что стояло в con_filter_* до нас
local current_marker = nil -- что мы сейчас держим в con_filter_text

local function remember()
    if saved ~= nil then
        return
    end
    saved = {
        enable = read_int(NAMES.enable, 0),
        text = read_string(NAMES.text, ''),
        out = read_string(NAMES.out, '')
    }
end

local function restore()
    if saved == nil then
        return
    end
    write_int(NAMES.enable, saved.enable)
    write_string(NAMES.text, saved.text)
    write_string(NAMES.out, saved.out)
    saved = nil
    current_marker = nil
end

-- Пустая метка = спрятать всё. Строка уникальная (чтобы случайно не совпасть
-- ни с одной строкой игры) и генерируется один раз за запуск: иначе каждое
-- событие ставило бы новую метку и снова писало в cvar'ы.
local hidden_marker = nil

local function marker_for(token)
    if type(token) == 'string' and token ~= '' then
        return token
    end
    if hidden_marker == nil then
        hidden_marker = ('__console_filter_%d'):format(math.random(1, 1000000))
    end
    return hidden_marker
end

-- Ставит фильтр. Если он уже стоит — в движок не пишет ничего.
local function apply(token)
    local marker = marker_for(token)
    remember()
    if current_marker == marker
        and read_int(NAMES.enable, 0) == 1
        and read_string(NAMES.text, '') == marker
        and read_string(NAMES.out, '') == '' then
        return marker -- уже стоит: ни одной записи в cvar'ы
    end
    write_int(NAMES.enable, 1)
    write_string(NAMES.text, marker)
    write_string(NAMES.out, '')
    current_marker = marker
    return marker
end

-- ------------------------------------------------------------ постоянка ------
local function store_read(key, fallback)
    if type(database) ~= 'table' or type(database.read) ~= 'function' then
        return fallback
    end
    local ok, value = pcall(database.read, key)
    if ok and value ~= nil then
        return value
    end
    return fallback
end

local function store_write(key, value)
    if type(database) ~= 'table' or type(database.write) ~= 'function' then
        return
    end
    pcall(database.write, key, value)
end

-- ------------------------------------------------------------------ меню -----
local has_ui = type(ui) == 'table' and type(ui.new_checkbox) == 'function'
local reference, textbox

if has_ui then
    reference = ui.new_checkbox('MISC', 'Miscellaneous', '\n Console filter')
    textbox = ui.new_textbox('MISC', 'Miscellaneous', 'Console filter text')
end

local enabled = store_read('console_filter.enabled', true)
if type(enabled) ~= 'boolean' then
    enabled = true
end

local token = store_read('console_filter.token', DEFAULT_TOKEN)
if type(token) ~= 'string' then
    token = DEFAULT_TOKEN
end

local function is_on()
    if reference == nil then
        return true
    end
    return ui.get(reference) == true
end

local function token_from_ui()
    if textbox == nil then
        return token
    end
    local value = ui.get(textbox)
    if type(value) == 'string' then
        return value
    end
    return token
end

local function refresh()
    local on = is_on()
    if on then
        apply(token_from_ui())
    else
        restore()
    end
end

if has_ui then
    pcall(ui.set, textbox, token)
    pcall(ui.set, reference, enabled)
    pcall(ui.set_visible, textbox, enabled)
    pcall(ui.set_callback, reference, function()
        store_write('console_filter.enabled', is_on())
        pcall(ui.set_visible, textbox, is_on())
        refresh()
    end)
    pcall(ui.set_callback, textbox, function()
        store_write('console_filter.token', token_from_ui())
        refresh()
    end)
end

-- Первое применение: фильтр включён сразу после запуска скрипта.
refresh()

-- ------------------------------------------------------- редкие события ------
-- Только то, что реально может сбросить con_filter_*: загрузка конфига
-- (post_config_load), команда, набранная в консоли (console_input, туда же
-- попадает exec), загрузка уровня (level_init). Сторожа по кадрам нет вообще.
-- Имена событий — из списка, который сборка знает (src/events/
-- event_name_storage.cpp); чужие имена она не принимает, поэтому всё в pcall.
local reapply_events = { 'post_config_load', 'console_input', 'level_init' }

if type(client) == 'table' and type(client.set_event_callback) == 'function' then
    local function reapply()
        if not is_on() then
            return
        end
        apply(token_from_ui())
    end
    for i = 1, #reapply_events do
        pcall(client.set_event_callback, reapply_events[i], reapply)
    end
    -- Выгрузка скрипта: возвращаем то, что было до нас. В сборках, где события
    -- shutdown нет, вызов тихо отбрасывается — фильтр просто останется включён.
    pcall(client.set_event_callback, 'shutdown', function()
        restore()
    end)
end

-- Строка-подтверждение проходит через тот же фильтр: в ней есть метка.
if type(client) == 'table' and type(client.color_log) == 'function' then
    pcall(client.color_log, 150, 200, 255, '[console filter] включён, метка: '
        .. tostring(current_marker))
end
