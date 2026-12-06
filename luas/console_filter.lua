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
-- прятать вообще всё (вариант «консоль пустая, логи чита не нужны»).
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
local function object_of(name)
    if type(cvar) ~= 'table' then
        return nil
    end
    local ok, object = pcall(function()
        return cvar[name]
    end)
    if not ok then
        return nil
    end
    return object
end

local function read_int(name, fallback)
    local object = object_of(name)
    if object ~= nil then
        local ok, value = pcall(function()
            return object:get_int()
        end)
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
        local ok, value = pcall(function()
            return object:get_string()
        end)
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
        local ok = pcall(function()
            return object:set_int(value)
        end)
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
        local ok = pcall(function()
            return object:set_string(value)
        end)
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
-- Что стояло в con_filter_* до нас. Запоминаем один раз за запуск.
local saved = nil
-- Что именно мы сейчас поставили в con_filter_text (для сторожа ниже).
local current_token = nil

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
    current_token = nil
end

local function apply(token)
    remember()
    local marker = token
    if type(marker) ~= 'string' or marker == '' then
        -- Пустая метка = спрятать всё. Строка уникальная, чтобы случайно не
        -- совпасть ни с одной строкой игры.
        marker = ('__console_filter_%d'):format(math.random(1, 1000000))
    end
    write_int(NAMES.enable, 1)
    write_string(NAMES.text, marker)
    write_string(NAMES.out, '')
    current_token = marker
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

local function refresh()
    local on = true
    if reference ~= nil then
        on = ui.get(reference) == true
    end
    store_write('console_filter.enabled', on)
    if textbox ~= nil then
        ui.set_visible(textbox, on)
    end
    if on then
        local marker = token
        if textbox ~= nil then
            local value = ui.get(textbox)
            if type(value) == 'string' then
                marker = value
            end
            store_write('console_filter.token', marker)
        end
        apply(marker)
    else
        restore()
    end
end

if has_ui then
    local ok_textbox = pcall(ui.set, textbox, token)
    if not ok_textbox then
        -- Старые сборки у textbox без значения: молча идём дальше.
    end
    pcall(ui.set, reference, enabled)
    pcall(ui.set_callback, reference, refresh)
    pcall(ui.set_callback, textbox, refresh)
    pcall(ui.set_visible, textbox, enabled)
end

-- Первое применение: фильтр включён сразу после запуска скрипта.
refresh()

-- --------------------------------------------------------------- сторож ------
-- Игра может сама сбросить фильтр (загрузка конфига, смена карты, exec cfg),
-- поэтому раз в секунду сверяем значения. Проверка дешёвая: два чтения cvar.
local next_check = 0

if type(client) == 'table' and type(client.set_event_callback) == 'function' then
    client.set_event_callback('paint', function()
        local now = 0
        if type(globals) == 'table' and type(globals.realtime) == 'number' then
            now = globals.realtime
        end
        if now < next_check then
            return
        end
        next_check = now + 1

        if reference ~= nil and ui.get(reference) ~= true then
            return
        end
        if current_token == nil
            or read_int(NAMES.enable, 1) ~= 1
            or read_string(NAMES.text, '') ~= current_token then
            refresh()
        end
    end)

    -- Выгрузка скрипта: возвращаем то, что было до нас.
    pcall(client.set_event_callback, 'shutdown', function()
        restore()
    end)
end

-- Строка-подтверждение проходит через тот же фильтр: в ней есть метка.
if type(client) == 'table' and type(client.color_log) == 'function' then
    pcall(client.color_log, 150, 200, 255, '[console filter] включён, метка: '
        .. tostring(current_token))
end
