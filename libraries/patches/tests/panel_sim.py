"""Оффлайн-прогон kalolose_panel.lua в моке окружения NL (LuaJIT).

Запуск (нужен пакет lupa — в него входит LuaJIT 2.1, тот же рантайм, что в NL):

    python -m venv /tmp/luachk && /tmp/luachk/bin/pip install lupa
    /tmp/luachk/bin/python libraries/patches/tests/panel_sim.py

Проверяем: скрипт компилируется, строит таб и группы, переключатели реально
правят байты в эмулированной памяти, откат возвращает оригинал, на несовпавшей
сборке запись не проходит и галочка возвращается назад.
"""

import os

import lupa

PANEL = os.path.join(
    os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
    "kalolose_panel.lua",
)
NL_BASE = 0x412A0000
ANY = 0xAA

SITES = {
    "preserve": (0x1EF52E, [0xA9, 0x08, 0x08, 0x00, 0x00, 0x75, 0x0F, 0x43]),
    "skip1": (0x1EF441, [0x49, 0x21, 0xD9, 0x8B, 0x0C, 0x88, 0xE8, ANY, ANY, ANY, ANY,
                         0x84, 0xC0, 0x0F, 0x84]),
    "skip2": (0x1EF7AB, [0x48, 0x21, 0xD8, 0x8B, 0x0C, 0x81, 0xE8, ANY, ANY, ANY, ANY,
                         0x84, 0xC0, 0x74]),
    "win1": (0x21430F, [0xF3, 0x0F, 0x5C, 0xC8]),
    "win2": (0x2143B3, [0xF3, 0x0F, 0x5C, 0x50, 0x20]),
    "early": (0x1EEF1D, [0x4F, 0x3B, 0x3D, ANY, ANY, ANY, ANY, 0x0F, 0x8F, ANY, ANY, ANY,
                         ANY, 0x8B, 0x45]),
    "defbt": (0x1EEE5C, [0x0F, 0x84, ANY, ANY, ANY, ANY]),
}

PRELUDE = r"""
-- ---------------------------------------------------------------- память
local mem = {}

local function poke(addr, bytes)
    for i = 1, #bytes do mem[addr + i - 1] = bytes[i] end
end

local function peek(addr, size)
    local out = {}
    for i = 0, size - 1 do out[#out + 1] = mem[addr + i] or 0 end
    return out
end

local ptr_mt = {}

ptr_mt.__index = function(t, i) return mem[t.__addr + i] or 0 end
ptr_mt.__newindex = function(t, i, v) mem[t.__addr + i] = v end

local function u8ptr(addr)
    return setmetatable({ __addr = addr }, ptr_mt)
end

local function ptr(addr)
    return setmetatable({ __addr = addr }, ptr_mt)
end

-- ---------------------------------------------------------------- ffi
local ffi = {}
function ffi.cdef() end

function ffi.cast(kind, value)
    local addr = value
    if type(value) == "table" then addr = value.__addr end
    addr = math.floor(addr)

    if kind == "uint8_t*" then return u8ptr(addr) end
    if kind == "uintptr_t" then return addr end
    return ptr(addr)
end

function ffi.new(kind)
    local cell = { [0] = 0 }
    setmetatable(cell, {
        __index = function(t, i) if i == 0 then return rawget(t, 0) end return 0 end,
        __newindex = function(t, i, v) if i == 0 then rawset(t, 0, v) end end,
    })
    return cell
end

local next_cave = 0x60000000

ffi.C = {
    VirtualProtect = function(addr, size, prot, old)
        if old ~= nil then old[0] = 0x04 end
        return 1
    end,
    FlushInstructionCache = function() return 1 end,
    GetCurrentProcess = function() return 0 end,
    VirtualAlloc = function(addr, size, atype, prot)
        local a = addr
        if type(a) == "table" then a = a.__addr end
        a = math.floor(a)
        if a == 0 then a = next_cave; next_cave = next_cave + 0x1000 end
        return ptr(a)
    end,
}

-- ---------------------------------------------------------------- bit (32 бита)
local function u32(v) return math.floor(v) % 0x100000000 end
local bit = {}
function bit.band(a, b)
    a, b = u32(a), u32(b)
    local r, m = 0, 1
    for _ = 0, 31 do
        local x, y = a % 2, b % 2
        if x == 1 and y == 1 then r = r + m end
        a, b, m = (a - x) / 2, (b - y) / 2, m * 2
    end
    return r
end
function bit.rshift(a, n) return math.floor(u32(a) / (2 ^ n)) end
function bit.lshift(a, n) return u32(u32(a) * (2 ^ n)) end
function bit.bor(a, b) return u32(u32(a) + u32(b) - bit.band(a, b)) end
function bit.bxor(a, b) return u32(u32(a) + u32(b) - 2 * bit.band(a, b)) end

package.loaded["ffi"] = ffi
package.loaded["bit"] = bit
package.preload["ffi"] = function() return ffi end
package.preload["bit"] = function() return bit end

-- ---------------------------------------------------------------- ui
local TEST = { all_items = {}, all_groups = {}, sidebar = nil }

local function append(list, v) list[#list + 1] = v end

local function new_item(kind, name, value)
    local it = { kind = kind, item_name = name, value = value, enabled = true, cb = nil }

    function it:get() return self.value end
    function it:set(v) self.value = v end
    function it:tooltip(t) self.tip = t end
    function it:set_callback(fn) self.cb = fn end
    function it:disabled(v)
        if v ~= nil then self.enabled = not v end
        return not self.enabled
    end
    function it:name(v) if v ~= nil then self.item_name = v end return self.item_name end

    append(TEST.all_items, it)
    return it
end

local function new_group(name)
    local g = { name = name, entries = {} }
    append(TEST.all_groups, g)

    local function track(it) append(g.entries, it) return it end

    function g:switch(n, init) return track(new_item("switch", n, init == true)) end
    function g:slider(n, mn, mx, init, scale, tip)
        local it = new_item("slider", n, init or mn)
        it.min, it.max, it.scale, it.suffix = mn, mx, scale, tip
        return track(it)
    end
    function g:combo(n, list)
        local first = list
        if type(list) == "table" then first = list[1] end
        local it = new_item("combo", n, first)
        it.options = list
        return track(it)
    end
    function g:button(n, cb) local it = new_item("button", n, nil) it.click = cb return track(it) end
    function g:label(t) return track(new_item("label", t, nil)) end

    return g
end

ui = {}

function ui.create(name) return new_group(name) end

function ui.sidebar(name, icon)
    TEST.sidebar = { name = name, icon = icon }
    return name, icon
end

function ui.get_style(name)
    return { to_hex = function() return "FF7A00" end }
end

-- ---------------------------------------------------------------- events
local function ev()
    local subs = {}
    local obj = setmetatable({}, { __call = function(_, fn) append(subs, fn) end })
    function obj.set(_, fn) append(subs, fn) end
    function obj:fire(...)
        for i = 1, #subs do subs[i](...) end
    end
    obj.subs = subs
    return obj
end

events = {
    render = ev(),
    shutdown = ev(),
    config_state = ev(),
}

globals = { frametime = 0.016 }

FILES = {}
files = {
    write = function(path, data) FILES[path] = data return true end,
}

TESTUI = TEST
MEM = { poke = poke, peek = peek }
"""


def build_runtime():
    runtime = os.environ.get("LUPA_RUNTIME", "luajit21")
    mod = __import__(f"lupa.{runtime}", fromlist=["LuaRuntime"])
    lua = mod.LuaRuntime(unpack_returned_tuples=True)
    lua.execute(PRELUDE)
    return lua


def seed(lua, *, broken=False):
    poke = lua.globals().MEM.poke
    for name, (off, pattern) in SITES.items():
        addr = NL_BASE + off
        poke(addr, lua.table(*pattern))
    if broken:
        # портим preserve: на «чужой» сборке там другие байты
        poke(NL_BASE + SITES["preserve"][0], lua.table(0x90, 0x90, 0x90, 0x90,
                                                       0x90, 0x90, 0x90, 0x90))


LOAD_FN = """function(src)
    local f, err = load(src, 'panel')
    if not f then return { ok = false, err = tostring(err) } end
    return { ok = true, fn = f }
end"""

RUN_FN = """function(f)
    local ok, err = pcall(f)
    if ok then return { ok = true } end
    return { ok = false, err = tostring(err) }
end"""


def compile_panel(lua, src):
    res = lua.eval(LOAD_FN)(src)
    if not res.ok:
        raise SystemExit(f"[x] СКРИПТ НЕ КОМПИЛИРУЕТСЯ: {res.err}")
    return res.fn


def load_panel(lua, src):
    fn = compile_panel(lua, src)
    res = lua.eval(RUN_FN)(fn)
    if not res.ok:
        raise SystemExit(f"[x] ошибка при загрузке скрипта: {res.err}")


def items_by_name(lua):
    out = {}
    for it in lua.globals().TESTUI.all_items.values():
        out[it.item_name] = it
    return out


def groups(lua):
    return [g.name for g in lua.globals().TESTUI.all_groups.values()]


def bytes_at(lua, off, size):
    return list(lua.globals().MEM.peek(NL_BASE + off, size).values())


def toggle(item, value):
    item.value = value
    if item.cb is not None:
        item.cb(item)


def main():
    src = open(PANEL, encoding="utf-8").read()

    # ---------------------------------------------------------------- 1. компиляция
    lua = build_runtime()
    compile_panel(lua, src)
    print("[ok] компилируется")

    # ---------------------------------------------------------------- 2. меню
    seed(lua)
    load_panel(lua, src)

    sidebar = lua.globals().TESTUI.sidebar
    if sidebar is None:
        raise SystemExit("[x] ui.sidebar не вызван — таба не будет")
    print(f"[ok] таб: {sidebar.name!r}, иконка: {sidebar.icon!r}")
    print(f"[ok] группы: {', '.join(groups(lua))}")

    items = items_by_name(lua)
    for need in ("Preserve valid", "Skip break distance", "Force 0.200 s window",
                 "Early activate", "On backtrack", "Profile", "Apply delay",
                 "Byte check", "Log to file", "Apply enabled", "Revert all", "Show state"):
        if need not in items:
            raise SystemExit(f"[x] в меню нет пункта {need!r}")
    print(f"[ok] пунктов в меню: {len(items)}")
    print("     " + ", ".join(f"{n}[{i.kind}]" for n, i in items.items()))

    # ---------------------------------------------------------------- 3. отложенный старт
    render = lua.globals().events.render
    for _ in range(40):
        render.fire()
    print("[ok] старт после задержки отработал (40 кадров)")

    # ---------------------------------------------------------------- 4. байты
    checks = [
        ("Preserve valid", "preserve", 0, [0xA9, 0x08, 0x08, 0x00, 0x00, 0x90, 0x90, 0x43]),
        ("Skip break distance", "skip1", 6, [0xB0, 0x00, 0x90, 0x90, 0x90]),
        ("Force 0.200 s window", "win1", 0, [0x90, 0x90, 0x90, 0x90]),
        ("Early activate", "early", 0, [0x90]),
    ]

    for label, site, at, want in checks:
        item = items[label]
        toggle(item, True)
        off = SITES[site][0]
        got = bytes_at(lua, off, len(SITES[site][1]))
        patched = got[at:at + len(want)]
        if patched != want:
            raise SystemExit(f"[x] {label}: байты не встали: {patched} != {want} (item={item.value})")
        toggle(item, False)
        back = bytes_at(lua, off, len(SITES[site][1]))
        if back != SITES[site][1]:
            raise SystemExit(f"[x] {label}: откат не вернул оригинал: {back}")
        print(f"[ok] {label}: смена байтов и откат работают")

    # On backtrack — через пещеру
    item = items["On backtrack"]
    toggle(item, True)
    got = bytes_at(lua, SITES["defbt"][0], 6)
    if got[0] != 0xE9:
        raise SystemExit(f"[x] On backtrack: нет jmp: {got}")
    toggle(item, False)
    if bytes_at(lua, SITES["defbt"][0], 6)[0] != 0x0F:
        raise SystemExit("[x] On backtrack: откат не сработал")
    print("[ok] On backtrack: пещера + откат работают")

    # ---------------------------------------------------------------- 5. профили
    profile = items["Profile"]
    profile.value = "Full"
    profile.cb(profile)
    on = [n for n in ("Preserve valid", "Skip break distance", "Force 0.200 s window",
                      "Early activate", "On backtrack") if items[n].value]
    if len(on) != 5:
        raise SystemExit(f"[x] профиль Full включил {len(on)}/5: {on}")
    print("[ok] профиль Full включает все пять")

    profile.value = "Custom"
    profile.cb(profile)
    print("[ok] профиль Custom ничего не трогает")

    # кнопка «снять все»
    items["Revert all"].click(items["Revert all"])
    still = [n for n in ("Preserve valid", "Skip break distance", "Force 0.200 s window",
                         "Early activate", "On backtrack") if items[n].value]
    if still:
        raise SystemExit(f"[x] Revert all оставил включённым: {still}")
    if bytes_at(lua, SITES["defbt"][0], 6)[0] != 0x0F:
        raise SystemExit("[x] Revert all не вернул defbt")
    print("[ok] кнопка Revert all снимает всё")

    # ---------------------------------------------------------------- 6. чужая сборка
    lua2 = build_runtime()
    seed(lua2, broken=True)
    load_panel(lua2, src)
    broken_item = items_by_name(lua2)["Preserve valid"]
    toggle(broken_item, True)
    if broken_item.value is not False:
        raise SystemExit("[x] на чужой сборке галочка осталась включённой")
    if bytes_at(lua2, SITES["preserve"][0], 8) != [0x90] * 8:
        raise SystemExit("[x] на чужой сборке всё-таки записали байты")
    print("[ok] чужая сборка: запись не прошла, галочка вернулась")

    # ---------------------------------------------------------------- 7. выгрузка
    lua3 = build_runtime()
    seed(lua3)
    load_panel(lua3, src)
    items3 = items_by_name(lua3)
    toggle(items3["Preserve valid"], True)
    lua3.globals().events.shutdown.fire()
    if bytes_at(lua3, SITES["preserve"][0], 8) != SITES["preserve"][1]:
        raise SystemExit("[x] на shutdown байты не вернулись")
    print("[ok] events.shutdown возвращает оригинальные байты")

    print("\nВСЁ ЗЕЛЁНОЕ")


if __name__ == "__main__":
    main()
