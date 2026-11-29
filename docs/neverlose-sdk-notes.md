# FemboyLose × Neverlose — SDK, патчи и разбор канала `#nl-decompiles`

> Сводка по присланному дампу Discord-канала `#nl-decompiles` (14.06.2026 – 17.08.2026).
> Авторы материалов: **spiny nuggie**, **Quit (sweephvh)**, **bob**, **yuri**.
> Всё это относится к внутренностям **Neverlose** — то есть к тому, во что инжектится FemboyLose.
> Полный текст переписки — в [Приложении А](#приложение-а-полная-переписка-как-есть).

---

## 0. Карта вложений

| Файл | Что это | Размер |
|---|---|---|
| `neverlosesdk.hpp` | Незаконченный SDK к NL (sweephvh + ChatGPT): резолвер сигнатур, билдер меню, брендинг, чат, клантег, ресайз | 163 КБ, 3816 строк |
| `main.cpp` | Эталонный пример использования SDK | 2 КБ |
| `nl_backtrack_2.cpp` | Декомпил бэктрака NL (псевдокод с глобалами и структурами) | 39 КБ, 1442 строки |
| `backtrasck_40.lua` | Lua-патч: форс окна бэктрака `0.200s` (NOP двух вычитаний тика) | 6 КБ |
| `Новый текстовый документ.txt` | Сам дамп переписки | 8 КБ |

---

## 1. TL;DR — как этим пользоваться

Два независимых сценария, оба под **x86** (NL — 32-битная DLL в `csgo.exe`):

1. **Своя вкладка в меню NL** — `#include "neverlosesdk.hpp"`, собрать DLL, инжектить **после** NL.
   В `DllMain` нельзя строить UI сразу: меню NL ещё не готово → нужен рабочий поток с ретраями.
2. **Пропатчить поведение NL** — Lua-скрипт, который через `ffi` делает `VirtualProtect` + запись байт по адресу.
   Кладётся туда, откуда NL читает скрипты (в FemboyLose это `nl_cloud` рядом с `neverlose-server.exe`).

Порядок запуска всегда один: **игра → инжект NL → инжект своей DLL**.

Главное ограничение: NL живёт по фиксированной базе (сканеры в коде ограничены диапазоном `0x41000000`–`0x43000000`),
поэтому адреса — обычные константы. Но они **привязаны к конкретному билду NL**: после обновления половина
констант поедет, и всё надо пере-резолвить (для этого в SDK и есть `nl::sig`).

---

## 2. `neverlosesdk.hpp` — что внутри

### 2.1 Базовые типы

| Тип | Суть |
|---|---|
| `nl::NLString` | Строка NL, `sizeof == 0x18`: union `char buf[16]` / `char* heap_ptr`, `uint32 length`, `uint32 capacity`. SSO до 15 символов (`capacity <= 15` → данные в буфере). `write_sso()` пишет в буфер, обрезая до 15. |
| `nl::Vec2` / `nl::Vec4` | `{x,y}` и `{x,y,w,h}` во float. |
| `nl::Color` | `r,g,b,a` (uint8). |

### 2.2 `nl::addr` — «карта» NL в виде констант

Точки входа, от которых дальше пляшут резолверы:

```cpp
GLOBAL_CONTEXT_PTR     = 0x4252194C   // указатель на главный контекст меню
SECURITY_COOKIE        = 0x42262700
CTX_MEMBER_1528        = 0x1528       // смещение меню-layout внутри контекста
CTX_UI_STATE           = 0x1E58
CTX_TEXT_CONTAINER     = 0x3D2C

FN_TEXT_LABEL_RENDER   = 0x41CA67C0
FN_UI_ELEMENT_INSERT   = 0x41C60520
FN_UI_ELEMENT_FINALIZE = 0x41CC42C0
FN_UI_TREE_NODE_CREATE = 0x42010242
FN_UI_CURSOR_BEGIN     = 0x41C61BC0
FN_TEXT_WIDTH_MEASURE  = 0x41CB0090

CLANTAG_FRAME_BEGIN    = 0x42506C04
CLANTAG_FRAME_END      = 0x42506C08

CHAT_BACKEND_PTR       = 0x4250064C
CHAT_INPUT_BUFFER      = 0x42507810
CHAT_ENTRY_SIZE        = 0x50         // username +0x00, message +0x18, time +0x30, color +0x48
```

### 2.3 `nl::sig` — сканеры и резолвер (самое важное)

Функции: `scan`, `scan_all`, `scan_data`, `scan_in`, `rd32`, `read_ptr`, `read_ptr_chain`.
Поверх них — `resolve_all()` (находит всё сразу), `resolve_init()` (кэширующий инициализатор,
возвращает `false`, если хоть один адрес не найден) и `resolve_verify(log)` (человекочитаемый отчёт
«нашли/не нашли» по каждому адресу).

Почему так: константы `addr::*` — только подсказки/сиды. Рабочие указатели (контекст меню, контейнер
сайдбара, сайт спейсинга, сайт высоты, poscap-сайт, конструкторы виджетов и vtable'ы) резолвятся
по сигнатурам при первом использовании. Из этого и растёт «ничего не работает после обновления NL» —
`resolve_init()` вернул `false`, все `add_*` вернули `0`.

### 2.4 `nl::mem` — чтение/запись/код-пещеры

`read`, `write`, `read_u32` / `write_u32`, `write_cstr`, `write_string`, `write_float`, `write_call`, `write_jmp`,
`protect` / `unprotect`, `alloc` / `free`, `create_code_cave`, `zero`.
Аллокация — через внутренний аллокатор NL (см. §6), не через `VirtualAlloc`.

### 2.5 `nl::widget_ctor` / `nl::builder_detail`

| Что | Значение |
|---|---|
| `MENU_LAYOUT_OFF` | `0x1528` (то же, что `CTX_MEMBER_1528`) |
| `MENU_WIDTH_OFF` | `0x694` |
| `POSCAP_SITE` / `POSCAP_RET` | сайт перехвата + `0x14` |
| `VTABLE_CAT_MISC`, `VTABLE_TAB_MISC`, `VTABLE_GROUP`, `VTABLE_CHECKBOX` | vtable'ы для подмены типа виджета |
| `g_widget_ctor_fn`, `g_cat_ctor_fn`, `g_cat_buf_size` | конструкторы, полученные резолвером |

Внутри: `gen_hash`, `register_label`, `create_category` / `create_tab` / `create_group`,
`vector_insert`, `apply_spacing`, `find_sidebar`, `install_poscap_hook`, `call_widget_ctor`.
Виджет создаётся так: `nl_alloc(0x100)` → `memset` → вызов конструктора → подмена vtable на нужный тип.

### 2.6 Меню: размеры, позиция, мышь

```
menu_layout()            // uintptr_t layout-узла меню (0, если контекст ещё не поднялся)
get_width/set_width      get_height/set_height
set_min_width/set_max_width/set_min_height/set_max_height   max_height(), auto_height()
pin_menu(active, l, t, r, b) / unpin_menu() / set_pin()
get_x/get_y/set_x/set_y  get_mouse_x/get_mouse_y/get_mouse1/get_mouse2
enable_menu_resize(lock_cb) / disable_menu_resize()
enable_full_window(), window_node(), menu_pos_node()
set_sidebar_spacing(px)
```

### 2.7 Брендинг и контент

| Namespace | Что даёт |
|---|---|
| `nl::branding` | `set_main_logo`, `set_about_logo`, `set_padding`, `restore_default` |
| `nl::about`, `nl::about_text` | текст/иконки на странице About |
| `nl::profile` | подмена значений в профиле (`FN_PROFILE_TILL_VALUE`) |
| `nl::urls` | ссылки в меню |
| `nl::chat` | `set_chat_icon` / `restore_chat_icon`, `show_notification` / `hide_notification`, бэкенд чата, размер записи `0x50` |
| `nl::sidebar_tabs` | работа с табами сайдбара |
| `nl::widgets`, `nl::widgets_live` | `show_widget` / `hide_widget`, `widget_get` / `widget_set`, `widget_hash`, `widget_type_handler` |
| `nl::header_icons` | иконки в заголовке |
| `nl::feature_ids` | известные ID фич NL |

### 2.8 `nl::clantag`

`CLANTAG_FRAME_BEGIN = 0x42506C04`, `CLANTAG_FRAME_END = 0x42506C08` — границы вектора кадров анимации.
API: `get_frames`, `write_frame`, `set_frame_callback`, `restore_default`.
Кадр — это `NLString` (SSO), поэтому писать надо аккуратно: длину и capacity тоже (§4.2).

### 2.9 `nl::icons`

`create_custom_glyph`, `encode_fa_glyph`, `find_glyph`. Иконки — FontAwesome-глифы в UTF-8,
в примере используется `"\xEF\x98\x99"` (💩).

### 2.10 `nl::inject`, `nl::backtrack`

`nl::inject` — точка «мы уже внутри NL». `nl::backtrack` — чтение окна бэктрака (перекликается с §5).

### 2.11 Публичный API билдера меню

```cpp
uintptr_t add_category(const char* label, int position = LAST);
uintptr_t add_tab(uintptr_t category, const char* icon, const char* label, int position = LAST);
uintptr_t add_group(uintptr_t tab, const char* label);
uintptr_t add_checkbox(uintptr_t group, const char* label, bool default_on = false);
```

Все возвращают `0` при неудаче — это **штатный** путь, а не исключение: значит меню ещё не готово
или резолвер не нашёл адреса. Отсюда ретраи в примере.

### 2.12 Фиксы

| Функция | Зачем |
|---|---|
| `install_exit_guard()` / `remove_exit_guard()` | лечит фриз при закрытии игры: подмена `WndProc` + патч команд `quit`/`exit` в `engine.dll` |
| `install_keepalive_fix()` / `remove_keepalive_fix()` | поддержание жизни NL |
| `install_lostentity_fix()` / `remove_lostentity_fix()` | пропавшие сущности |
| `install_postdataupdate_fix()` | **deprecated — не включать** (прямо написано в примере) |
| `builder_shutdown()` | корректно снять всё, что навесил билдер; вызывать в конце `DllMain` detach |

---

## 3. `main.cpp` — эталонный пример

```cpp
#include "neverlosesdk.hpp"
#include <windows.h>

static constexpr const char* kIconPoop = "\xEF\x98\x99";

static uintptr_t g_category = 0;
static uintptr_t g_lock_cb  = 0;

static DWORD WINAPI worker(LPVOID) {
    for (int attempt = 0; attempt < 600 && !g_category; ++attempt) {
        g_category = nl::add_category("Sweephvh");
        if (!g_category) Sleep(10);
    }
    if (!g_category) return 1;

    uintptr_t poop       = nl::add_tab(g_category, kIconPoop, "Poop");
    uintptr_t poop_group = nl::add_group(poop, "Poop stuff");
    g_lock_cb = nl::add_checkbox(poop_group, "Lock Menu Layout", false);

    nl::set_sidebar_spacing(0.0f);
    nl::enable_menu_resize(g_lock_cb);
    nl::install_exit_guard();

    return 0;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        CreateThread(nullptr, 0, worker, nullptr, 0, nullptr);
    } else if (reason == DLL_PROCESS_DETACH) {
        nl::remove_exit_guard();
        nl::remove_postdataupdate_fix();
        nl::disable_menu_resize();
        Sleep(20);
        nl::builder_shutdown();
    }
    return TRUE;
}
```

Разбор — четыре правила, которые тут зашиты:

1. **Ничего не строим в `DLL_PROCESS_ATTACH`.** Только `CreateThread`. Под `loader lock` строить UI NL нельзя.
2. **Ретраи.** `600 × 10 мс` ≈ 6 секунд ожидания, пока NL поднимет меню. `add_category` вернёт `0`, пока это не произошло.
3. **`DllMain` detach — обратный порядок.** Сначала снять guard'ы и ресайз, потом `Sleep(20)` и `builder_shutdown()`.
4. **Чекбокс как «ключ».** `enable_menu_resize(g_lock_cb)` привязывает ресайз к состоянию чекбокса — так пользователь
   сам может включить/выключить поведение, и не нужно лезть в меню руками.

Сборка (из чата):

```bat
cl /LD /EHsc /MT /Ox /W3 /std:c++17 main.cpp /link user32.lib
```

---

## 4. Lua-патчи

Оба скрипта — самодостаточные, с восстановлением состояния: при загрузке проверяют, не пропатчено ли уже,
при выключении/`events.shutdown` возвращают оригинальные байты. Патчинг — `ffi` + `VirtualProtect` →
запись → возврат старой защиты → `FlushInstructionCache`.

### 4.1 `backtrasck_40.lua` — форс окна бэктрака `0.200s`

Основано на декомпиле бэктрака (§5): перед билдером записей из константы `0.200000003` вычитается
`interval_per_tick`. Если заNOPить оба вычитания — окно перестаёт уменьшаться на тик, то есть
фактически **+1 тик** к заявленному окну.

```
414B430F:  F3 0F 5C C8        subss xmm1, xmm0        →  90 90 90 90
414B43B3:  F3 0F 5C 50 20     subss xmm2, [eax+20]    →  90 90 90 90 90
```

> В этом репозитории тот же патч уже вшит в лоадер: `neverlose/backtrack_fix.cpp` (вызов из `fix_dump()`).
> Скрипт ниже — Lua-вариант для тех, кто не хочет трогать лоадер; он видит состояние `patched` и просто
> синхронизирует галочку.

Логика скрипта:

- `patch_state()` — по байтам определяет `original` / `patched` / `unknown`;
- `apply_patch()` / `restore_patch()` — идемпотентны, не пишут, если уже в нужном состоянии;
- элемент меню — `ui.create(...):switch("Force 0.200s backtrack window")` с тултипом (Original / Fixed);
- состояние чекбокса синхронизируется с реальными байтами при загрузке;
- `_G.__full_bt_020_restore()` — глобальный «аварийный» восстановитель, его же дёргает следующий запуск скрипта.

В чате был спор, «placebo или нет»: автор настаивает, что окно реально растёт на тик, аргумент — если бы
NL врал про окно, он не знал бы, по каким тикам стрелять.

### 4.2 Куда класть Lua

NL читает скрипты из своей папки рядом с сервером. В FemboyLose это `nl_cloud` (см. `README.md`:
«All Neverlose configs, scripts, styles, and language files are stored next to `neverlose-server.exe`
in the `nl_cloud` folder») — то есть `nl_cloud/luas` и рядом.

---

## 5. `nl_backtrack_2.cpp` — декомпил бэктрака

Псевдокод (не компилируется, `Read<T>(addr)` = чтение памяти процесса), но с реальными глобалами:

| Глобал | Адрес | Что |
|---|---|---|
| `G_HISTORY_BASE_PTR` | `0x424B004C` | база истории записей |
| `G_GLOBALS_PTR` | `0x4223CA04` | общие глобалы |
| `G_MAX_BACKTRACK_WINDOW` | `0x4205A9FC` | `float 0.200000003` — то самое окно |
| `G_EXTENDED_CFG_BASE_PTR` | `0x424F639C` | конфиг extended-режима |
| `G_CURRENT_TICK_PTR` | `0x424F4B7C` | текущий тик |
| `G_RECORD_AGE_LIMIT_PTR` | `0x4223DC24` | лимит возраста записи |
| `G_EXT_FILTER_STATE_PTR` | `0x424F4B74` | состояние фильтра extended |
| `G_EXT_FILTER_TIME_PTR` | `0x424B040C` | время фильтра |
| `G_FLOAT_001` / `G_FLOAT_HALF` / `G_FLOAT_ONE` | `0x4205AA00` / `0x4205A518` / `0x4205A554` | константы нормализации (`0.001`, `0.5`, `1.0`) |
| `G_VIEW_OR_AIM_ANGLE` | `0x424AFD14` | углы |

Ключевые сущности: `BacktrackRecord` (у него `+0x0C` — `time_or_fraction`, используется в гейте
Extended Backtrack), результаты функций `4149C000` (строит запись из `BacktrackRecord*`),
`41400BF0` (медленная ветка — результат таймингового окна), проверка вида `delta <= window`,
и порядок вызовов, где считается «скорректированное временное окно». Именно комментарии в этой области
и привели к патчу из §4.1.

---

## 6. `NL_MALLOC = 0x41DA7B7C`

Внутренний аллокатор NL. Причина, по которой он нужен: в некоторых секциях NL стоят
анти-тампер-проверки, и если аллоцировать там память своей кучей — **игра фризится**. Аллокация через
родной аллокатор проходит проверки.

```cpp
constexpr uintptr_t NL_MALLOC = 0x41DA7B7C;

typedef void* (__cdecl* nl_malloc_t)(size_t);
nl_malloc_t nl_alloc = (nl_malloc_t)NL_MALLOC;

void* buf = nl_alloc(0x200);
if (!buf) return 0;
memset(buf, 0, 0x200);
```

Тот же приём используется в SDK внутри `add_checkbox` (`nl_alloc(0x100)` под виджет).

---

## 7. Грабли, собранные из чата

1. **Адреса = конкретный билд NL.** Обновился NL — пере-резолв (`resolve_init()` вернёт `false`).
2. **Анти-тампер.** Аллокация «не там» → фриз. Только `nl_alloc` / код-пещеры NL.
3. **Порядок инжекта.** NL первым, своя DLL второй. Иначе `resolve_init()` нечего искать.
4. **Фриз при выходе из игры** — лечится `install_exit_guard()`.
5. **`install_postdataupdate_fix()` — deprecated**, в примере закомментирован намеренно.
6. **`0.2s` в бэктраке** — это `0.200000003 - interval_per_tick`; форс даёт ровно один тик разницы.
7. **Ничего не публиковать как «свой» SDK.** `neverlosesdk.hpp` / `nl_backtrack_2.cpp` — декомпил
   чужого коммерческого продукта (Neverlose). В публичном репозитории держим только свои заметки и свои
   патчи; сами дампы — локально.

---

## 7.1. Где менять брендинг и клантег в коде

Одна точка правки — `neverlose/femboylose_config.h`:

| Константа | Смысл | По умолчанию |
|---|---|---|
| `FBL_MENU_TITLE` | название чита в заголовке меню | `"KALOLOSE"` |
| `FBL_ABOUT_TITLE` | название на странице About | `"KALOLOSE"` |
| `FBL_WATERMARK` | watermark в углу | `"kalolose"` |
| `FBL_CLANTAG` | своя анимация клантега, до 15 символов; `nullptr` = оригинал NL | `nullptr` |

Правила:

- **пустая строка `""` = оставить как в оригинальном Neverlose** (для клантега — `nullptr`);
- значения из конфига — это *defaults*: если в `nl_cloud/settings.json` уже лежат настройки,
  приоритет у них, потому что их меняют через панель **Customizer** прямо в меню и они сохраняются
  на сервере (`branding.cpp`: `fetch_settings_from_server` → `g_settings`);
- клантег применяется модулем `neverlose/clantag_fix.cpp`: он ждёт, пока NL построит вектор кадров
  (`0x42506C04` … `0x42506C08`), пишет `NLString`-кадры и раз в секунду проверяет, не пересобрал ли
  NL вектор заново. При `nullptr` поток не стартует вообще — нулевой оверхед и оригинальная анимация;
- откат — `restore_clantag()` (26 оригинальных кадров) или `shutdown_clantag_fix()` на выгрузке DLL;
- **переименования в игре нет**: `FBL_IN_GAME_EDITOR 0` отключает панель Customizer (её хуки,
  подмену иконки чата и сохранение в `nl_cloud/settings.json`), поэтому серверные настройки больше
  не перебивают константы из конфига. Поставь `1` — вернётся старое поведение с панелью.

---

## 7.2. Свой лагрекорд — `neverlose/lag_record.cpp`

Логика NL в этом дампе битая, копировать её (как делает Viera) смысла нет, поэтому выбран
свой слой: читаем кольца записей, проверяем их собственными правилами и сами решаем,
какая запись безопасна. Экстраполяция не делается вообще — «дотягивать» позицию запрещено,
в unsafe tick стрелять нельзя.

### Что делает модуль

| Слой | Статус | Где |
|---|---|---|
| Своя валидация записей (свежесть, lagcomp, флаги, velocity↔origin, duck, simtime) | работает | `lag_record.cpp: evaluate()` |
| Детерминированный выбор: самая свежая прошедшая запись + гистерезис | работает | `evaluate_entity()` |
| Кастомный фолбек: `none` / `newest` / `native` | работает | `FBL_LAG_RECORD_FALLBACK` |
| `preserve valid records` — NL перестаёт выбрасывать валидные записи | работает, патч | `g_patches[0]` |
| `skip break distance` — убирает лишний фильтр дистанции в `select_lagrecord` | работает, патч ×2 | `g_patches[1..2]` |
| Разбор причин отказа в лог | работает | `neverlose.log` (рядом с DLL) |
| Подмена выбора внутри NL (steering) | работает, пещера | `lag_record_steer_install()` |
| Defensive on backtrack | работает, пещера | `defensive_fix.cpp` |
| Early defensive activation | работает, патч | `defensive_fix.cpp` |
| Таб "Patch" в меню NL (на месте Legitbot) | работает | `patch_tab.cpp`, `menu_builder.cpp` |
| Нативный бэктрек NL (окно/экстраполяция/фейкдак) | работает | `native_bt.cpp` |
| Встроенный HTTP-сервер DLL (вместо Rust-сервера) | работает | `local_server*.cpp` |
| Настройки в файле `kalolose_patch.cfg` | работает | `fbl_settings.cpp` |

### Адреса — только рантайм-скан

`nl.bin` (55 578 624 б = `0x3501000`) зашифрован: энтропия ~7.97, валидного PE нет,
`MZ`/`PE` — случайные совпадения. Поэтому никаких статических оффсетов: модуль сканирует
образ по сигнатурам (wildcard `0xCC`), как это делает Viera:

- таблица колец: `89 86 B0 00 00 00 A1 ?? ?? ?? ?? 89 86 AC 00 00 00` → слот-указатель на `+7`;
- серверный тик: `A1 ?? ?? ?? ?? 2B 47 74` → адрес глобала на `+1`.

Кольцо: `void* unknown; lag_record_t** records; int capacity; int head; int count;`
(`count` на `+0x10`), позиция сущности — `table[0] + index * 0x10940`, индекс 1..64.

### Раскладка `lag_record_t` (зафиксирована `static_assert`)

`origin 0x00`, `velocity 0x0C`, `abs_velocity 0x18`, `simulation_time 0x24`, `mins 0x28`,
`maxs_x 0x34`, `aim_yaw_max 0x3C`, `choked_ticks 0x40`, `desync_weight 0x5C`, `eye_pitch 0x64`,
`abs_yaw 0x68`, `body_yaw 0x6C`, `view_offset 0x70`, `server_tick 0x84`, `lagcomp_simtime 0x94`,
`duck_amount 0x98`, `maxs_z 0xA0`, `lagcomp_valid 0xA4`, `extrap_cleared 0xAC`,
`record_flags 0xB0`, `anim 0xB8`.

Флаги: `VALID 0x001`, `BREAK_LC 0x004`, `TELEPORT 0x008`, `TICK_EXPIRE 0x010`,
`RESOLVED 0x020`, `EXTENDED 0x040`, `EXTRA_LAYERS 0x080`, `NO_ANIM 0x100`,
`ON_GROUND 0x200`, `DORMANT 0x800`.

### Правила отбора (по порядку)

| Отказ | Причина |
|---|---|
| `unreadable` | адрес не в committed-регионе (`VirtualQuery`) |
| `dormant` / `teleport-flag` / `tick-expire` | битые флаги в `record_flags` |
| `lagcomp-invalid` | `lagcomp_valid == 0` |
| `tick-in-future` | `server_tick - record.server_tick < -2` |
| `too-old` | возраст больше `FBL_LAG_RECORD_MAX_TICKS` (12 тиков ≈ 0.19 c при 64 tick) |
| `position-jump` | `origin` уехал больше чем `|velocity| * 3/64 + 24` юнитов (и > 96) |
| `duck-jump` | `|duck - duck_older| > 0.30` — сменились хитбоксы |
| `simtime-order` | `simulation_time` не убывает с возрастом |

Порядок записей в кольце не угадывается: модуль вычитывает все слоты (до 256), берёт до 16
самых свежих и сортирует по `server_tick` сам. Гистерезис: если прошлый выбор жив и отстаёт
от свежего не больше чем на тик — он остаётся (нет дёрганья матриц тик к тику).

### Патчи

Оба патча — байтовые, с сохранением оригинала и откатом на выгрузке:

| Имя | Сигнатура | Что пишем |
|---|---|---|
| `preserve-valid-records` | `A9 08 08 00 00 75 0F 43` | `90 90` вместо `75 0F` (условный переход снят) |
| `skip-break-distance-1` | `49 21 D9 8B 0C 88 E8 ?? ?? ?? ?? 84 C0 0F 84` | `B0 00 90 90 90` вместо `call rel32` |
| `skip-break-distance-2` | `48 21 D8 8B 0C 81 E8 ?? ?? ?? ?? 84 C0 74` | то же |

### Конфиг

```cpp
#define FBL_LAG_RECORD             1
#define FBL_LAG_RECORD_PRESERVE    1
#define FBL_LAG_RECORD_SKIP_BREAK  1
#define FBL_LAG_RECORD_FALLBACK    2   // 0 = none, 1 = newest, 2 = native
#define FBL_LAG_RECORD_MAX_TICKS   12
#define FBL_LAG_RECORD_DEBUG       1
#define FBL_LAG_RECORD_STEER       1   // подмена записи в цикле выбора NL
#define FBL_DEFENSIVE_BT           1   // дефенсив на бэктрак-выстрелах
#define FBL_DEFENSIVE_EARLY        1   // дефенсив на тик раньше
```

### Диагностика

`neverlose.log` (рядом с DLL). Раз в ~3 секунды по каждому игроку с записями:

```
[lag] ent  3  records=6 valid=4 chosen=1
        [0] rec=0x1234ABCD age=  0 flags=0x001 v2d= 248.1 duck=0.00 lc=1 sim=812.344 OK
        [1] rec=0x1234AB00 age=  1 flags=0x001 v2d= 247.9 duck=0.00 lc=1 sim=812.328 OK
        [2] rec=0x1234AA40 age=  2 flags=0x008 v2d= 341.0 duck=0.00 lc=1 sim=812.312 teleport-flag
```

`chosen = -1` при `FALLBACK=native` означает «своей безопасной записи нет, решение остаётся за NL» —
это и есть корректный фолбек: лучше не выстрелить, чем стрелять в мусор.

### Steering: подмена выбора внутри NL (`FBL_LAG_RECORD_STEER`)

Наш движок считает свою запись, но NL до сих пор выбирал по-своему. Теперь выбор перехватывается
в самом цикле подбора: сигнатура

```
F6 81 B0 ?? ?? ?? 08        test byte [ecx+0xB0], 8      (7 байт!)
F3 0F 10 0C 24              movss xmm1, [esp]
0F 85 ?? ?? ?? ??           jne
8B 04 87                    mov eax, [edi+eax*4]        <- ЗДЕСЬ
80 B8 A4 00 00 00 00        cmp byte [eax+0xA4], 0
```

Сайт загрузки (`hit + 18`, а не `+17` — `test` с `disp32`+`imm8` занимает 7 байт, на этом
я и попался) уводится `E9 rel32` в мини-пещеру:

```
pushad
mov  eax,[esp]        ; index
mov  edx,[esp+28]     ; records (edi)
push eax / push edx   ; cdecl: (base, index)
call lag_steer_pick
test eax,eax
jz   orig             ; своя запись не нужна -> оригинальный load
mov  [esp],eax        ; подменяем сохранённый eax -> popad отдаст нашу запись
popad
cmp  byte [eax+0xA4],0
jmp  [g_steer_resume] ; продолжение NL (после mov+cmp)
```

`lag_steer_pick(base, index)` ищет игрока по адресу его массива записей и подставляет нашу
безопасную запись **только если** запись, которую NL собирается взять, забракована нашим
движком (`reject != nullptr`), с обязательной сверкой `server_tick` — иначе запись могла быть
переиспользована под новую. Возврат `nullptr` = «не мешай». Счётчик подмен виден в логе
(`steer hits=...`).

Защита от ошибок: сигнатура должна встречаться ровно один раз (`scan_unique`), байты сайта
сверяются перед записью, `rel32` проверяется на диапазон ±2 ГБ, оригинал сохраняется и
возвращается в `lag_record_steer_revert()`. Если что-то не сошлось — steering просто не
ставится, движок продолжает работать как раньше.

### Дефенсив: `neverlose/defensive_fix.cpp`

| Фича | Сайт | Что делаем |
|---|---|---|
| `FBL_DEFENSIVE_BT` | `80 3D ?? 00` / `0F 84 ...` / `83 3D ?? 00` / `0F 8E ...` / `B3 01` | `je` (6 байт) → `E9 rel32 + 90` в пещеру `mov byte [esi+0x1A],1; jmp resume`; resume = `hit+13`. Дефенсив включается и при стрельбе по бэктраку |
| `FBL_DEFENSIVE_EARLY` | `4F 3B 3D ?? ?? ?? ?? 0F 8F ...` | первый байт `4F` (`dec edi`) → `90`: дефенсив на тик раньше |

Оба патча — с проверкой уникальности сигнатуры, сохранением оригинальных байт и откатом
(`defensive_fix_uninstall()` вызывается и из `on_process_exit`, и из `DllMain`).

### Что проверено тестами

Харнесс в `/tmp/lagtest2` (селектор + steering) и `/tmp/deftest` (дефенсив): **все проверки
зелёные**. Покрыто: отсев по всем причинам, окно unlag, гистерезис, пустой ринг, мусорные
индексы, подстановка записи и её отсутствие, установка/откат/повторная установка всех пяти
патчей (три в лагрекорде, два в дефенсиве), сверка `rel32` и адресов возврата, поведение при
отсутствии сигнатур. Тесты на ассемблерные пещеры в 64-битном окружении проверяют только
байтовую часть — сами пещеры на x86 собираются MSVC и в песочнице не исполняются.

---

## 7.3. Таб "Patch" на месте Legit Bot

> **Актуально (обновлено):** C++-таб отключён флагом `FBL_PATCH_TAB 0`. Поиск узла меню
> требует скана кучи NL (слот сайдбара `0x424F639C` в рабочей сборке = 0), скан дорогой
> и подвешивает игру, а сам таб так и не появился. Меню патчей переехало в Lua:
> `libraries/patches/kalolose_panel.lua` — обычный скриптовый таб: `ui.sidebar("KALOLOSE",
> "wrench")` задаёт имя/иконку таба самого скрипта (NL даёт скрипту ровно один таб),
> `ui.create(group)` создаёт группы внутри, пункты — `group:switch / :slider / :combo /
> :button / :label`, байты правит сама, с проверкой перед записью. Всё, что ниже, — описание
> C++-варианта, он остался в коде под флагом.

Просьба: убрать Legit Bot и на его место положить свой таб со всеми настройками,
чтобы не пересобирать DLL ради смены клантега или окна бэктрака.

### Как занято место

У NL каждая категория сайдбара — это узел с хешем подписи. Хеши известны из его же
списка фич (`Ragebot_8E7D5B74`, `Anti Aim_0E8B7643`, `Legitbot_5E9E2857`, `World_D793AD59`,
`Main_E317F7E4`, `Scripts_AFE47FA6`, `Configs_309390AB`) — суффикс и есть хеш:

| Шаг | Что делаем |
|---|---|
| 1 | `find_node(0x5E9E2857)` — идём по вектору сайдбара (begin `+0x88`, end `+0x8C`), сверяем `+0x0C`/`+0x14` |
| 2 | `rename_node(node, "Patch")` — подменяем хеш на свой зарегистрированный |
| 3 | `clear_children(node)` — `end = begin`, все табы Legitbot пропадают с экрана |
| 4 | `add_tab` + `add_group` + `add_checkbox` — кладём свои группы |

Свои подписи рисуются через хук резолвера локализации `0x41B969A0`
(пролог `57 56 89 CE 51`): спрашивают текст по хешу — отдаём строку из своей
таблицы, остальное уходит в оригинал через трамплин. Строки держим **≤ 15 символов**,
чтобы `std::string` оставался в SSO и NL не освобождал нашу кучу чужим аллокатором.

### Что в табе

| Группа | Виджеты |
|---|---|
| Lag record | `Engine`, `Preserve valid`, `Skip break dist`, `Steer select`; радио `Fallback` (None/Newest/Native), радио `Window (ticks)` (8/10/12/14/16) |
| Defensive | `On backtrack`, `Early activate` |
| Clantag | радио `Off (NL)` / `kalolose` / `kalo` / `fbl` |
| Native | `Sync window`, `No extrapolate`, `Fakeduck valid` (патчи нативной части, см. §7.4) |
| Cheat name | радио `KALOLOSE` / `lowercase` / `neverlose` / `short` |

Слайдеров нет намеренно: проверенное API конструктора даёт только чекбоксы
(слайдер NL создаёт своей функцией `0x41CA8BA0` с неизвестной сигнатурой — звать её
наугад это краш). Поэтому числовые настройки сделаны радио-пресетами, а поведение
то же: выбрал в меню -> применилось сразу.

### Как читаются клики

Значение чекбокса лежит внутри объекта виджета, но оффсет в дампе не зафиксирован.
Он определяется в рантайме: создаются два пробных виджета с одинаковыми
`hash`/`key`/parent и разным `value` (1 и 0), буферы сравниваются побайтово
(`pick_value_offset`). Ровно одно отличие `1 vs 0` = это и есть байт значения.
Если отличий ноль или больше — оффсет считается неопределённым, таб рисуется, но
клики не применяются, и в лог пишется об этом строка. Никаких догадок «наверное +0x2C».

### Сохранение

`kalolose_patch.cfg` рядом с DLL: `lag_engine`, `lag_preserve`, `lag_skip_break`,
`lag_steer`, `lag_max_ticks`, `lag_fallback`, `def_bt`, `def_early`, `clantag`, `title`.
Загружается до инициализации модулей (значения из `femboylose_config.h` — дефолты),
применяется на лету: патчи ставятся/снимаются, steering встаёт/снимается,
клантег и название переписываются в образ NL.

### Что может пойти не так

- NL пересоберёт меню — наши узлы останутся, они в куче процесса;
- если резолвер уже перехвачен (например, включён `FBL_IN_GAME_EDITOR`) — свои
  подписи не встанут, в лог уйдёт предупреждение, таб останется без текста;
- если Legitbot не найден (другая сборка NL) — создаётся своя категория "Patch";
- выключение таба на лету не удаляет узлы (NL не умеет их выгружать), просто
  перестаёт применяться.

---

## 7.4. Нативная часть бэктрека (по присланному патчу)

Присланный Lua-патч (`2026-11-02_15-31-42-127.txt`, «PAW Backtrack») правит сам модуль
чита, а не игру. Разобрали, что из него имеет смысл тащить в наш C++.

### Что в нём

| Символ (VA в дампе) | Что делает | Как правит |
|---|---|---|
| `lagrecord_check_lagcomp_window` `0x41400BF0` (484) | окно лагкомпа, которое чита проверяет перед выстрелом | единственная константа `8` в теле функции → своё значение |
| `player_records_cleanup` `0x414441C0` (919) | чистка записей | нейтрализация: ранний возврат функцией её же хвостовым `ret` |
| `should_extrapolate` `0x413F6DB0` (33) | надо ли экстраполировать запись | `mov eax,0` + **собственный `ret` функции** |
| `backtrack_valid_while_fakeduck` `0x414961E0` (555) | валидна ли запись в фейкдаке | `mov eax,1` + тот же приём |

Плюс `sv_maxunlag` поднимается до `окно·tickinterval + исходящая задержка + 0.05`
(не выше 1.0), только вверх, и возвращается назад только если там всё ещё наше значение.

### Что взяли

1. **Окно лагкомпа.** Наш движок выбирает запись сам, но чита перед выстрелом всё равно
   проверяет окно по своей константе `8`. Теперь она подтягивается к нашему окну и двигается
   на лету из таба Patch.
2. **Запрет экстраполяции.** Пере-упаковка `mov eax,0` + возврат функции закрывает
   `should_extrapolate` целиком — ровно то, что просили («экстраполяцию не делать»).
3. **Валидность в фейкдаке.** Отдельная галочка, по умолчанию выключена.
4. **Приём с `ret`.** Payload собирается из хвоста самой функции: `C3` (cdecl/thiscall)
   или `C2 imm16` (stdcall). Тогда ранний возврат не разъезжается со стеком вызывающего —
   ровно то, чего не хватало нашим прошлым патчам, где возврат был захардкожен.
5. **Проверка привязки адресов.** Адреса из дампа пересчитываются от нашей базы модуля;
   прежде чем что-то писать, проверяем, что все 12 символов заканчиваются настоящим `ret`
   после паддинга. Не набралось 8 из 12 — не пишем ничего.

Всё это — в `native_bt.cpp`, галочки — в табе Patch, группа **Native**:

| Галочка | Настройка | По умолчанию |
|---|---|---|
| `Sync window` | `bt_native_window` | вкл |
| `No extrapolate` | `bt_no_extrap` | вкл |
| `Fakeduck valid` | `bt_fakeduck` | выкл |

### Что не взяли и почему

- **`sv_maxunlag`.** В Lua это одна строка через `cvar`, у нас cvar-интерфейса нет: чтобы
  дотянуться, надо резолвить `CreateInterface` в `engine.dll` и лезть в память `ConVar`
  по оффсетам, которых мы не проверяли. Ставить это «на глаз» — ровно тот случай, когда
  цена ошибки больше пользы, поэтому оставили в заметках, а не в коде. Если понадобится —
  делать отдельно, с проверкой имени найденного `ConVar` по строке.
- **Нейтрализация `player_records_cleanup`.** Выключенная чистка — это не «сохранённые
  записи», а растущая память и записи, которые никогда не помечаются мёртвыми. У нас уже
  есть точечный `preserve valid records` по сигнатуре — его и держим.
- **Верификация «все символы executable».** Слабая: проверяет только `VirtualProtect`-регион,
  а не то, что там функция. Заменили на проверку хвостов.

### Что проверено

Харнесс `native_bt_test` (синтетический образ модуля, функции по смещениям из дампа):

- привязка подтверждается на верной базе (12/12) и отказывает на сдвинутой — при этом
  ни один байт не пишется;
- окно: `8 -> 12` при установке, `-> 16`, `-> 4`, кламп на `20`, откат;
- `should_extrapolate`: `B8 00 00 00 00 C3` и откат;
- фейкдак: `B8 01 00 00 00 C3`, откат, и вариант со `stdcall`-хвостом — payload уносит
  и `C2 08 00`;
- две константы `8` в теле окна → отказ (неоднозначность), остальные патчи при этом живут;
- чужое значение в слоте окна: не перезаписывается и не откатывается «через голову».

Прогоны: основной сценарий — 18/18, `stdcall` — 3/3, `ambiguous` — 3/3, `badbase` — 2/2.

---

## 7.5. Встроенный сервер вместо Rust-сервера

Раньше рядом должна была крути́ться `server/rust-server` (`neverlose-server`): DLL
направляет NL-овские `MakeRequest` на `127.0.0.1:30031`, а кастомайзер брендинга
тянет оттуда `/api/settings.kv`. Теперь те же роуты отдаёт сама DLL — внешний
процесс не нужен: инжектнул DLL, и всё работает.

### Что он делает

| Роут | Ответ |
|---|---|
| `GET /api/settings.kv` | `key=value` по строкам из памяти брендинга (`menu_title=...` и т.д.) |
| `GET /api/settings` | тот же набор в JSON |
| `POST /api/settings` | применить JSON к брендингу и записать `nl_cloud/settings.json` |
| `GET /getavatar`, `/api/getavatar`, `/api/avatar` | `nl_cloud/avatar.png` или 404 |
| `POST /api/avatar` | сохранить аватарку (до 8 МБ) |
| `GET /api/items` | реальные конфиги/скрипты/стили/языки из `nl_cloud/*` (содержимое включено) |
| `GET /api/reqitem?name=` | библиотека из `nl_cloud/libraries` (или `{"succ":false,...}`) |
| `GET /lua/<name>` | та же библиотека как текст, иначе заглушка `-- lua library: <name>` |
| `GET /getitem` | 16 байт AES-128-CBC — байт в байт как у Rust-сервера |
| `GET /api/health` | `ok` |
| всё остальное | 404 `not found` + путь попадает в счётчик |

### Rust-сервер в комплекте (nl_server.exe)

Второй сервер не переписываем. Боевой `server/rust-server` собирается тем же
CI-прогоном и кладётся рядом с DLL как `nl_server.exe`; инжектор запускает его
до инжекта, а DLL присматривает, чтобы он не пропал. Итог: одно приложение для
пользователя (инжектор), а протокол облака — ровно тот же, что был
(WSS 30030 + HTTP 30031, FlatBuffers, TLS с само-подписанными сертификатами).

| Кто | Что делает |
|---|---|
| инжектор | если рядом нет `nl_server.exe` — качает его из релиза `nightly` в `%LOCALAPPDATA%\neverlose`; затем `ensure_running()` до `CreateProcess`/инжекта: если 30031 свободен и рядом есть `nl_server.exe` — запускает скрыто (`CREATE_NO_WINDOW`) |
| DLL | при старте тоже зовёт `ensure_running()`; если сервер уже держит порт — свой HTTP на 30031 не поднимает и раз в 15 с проверяет, что 30030 жив |
| встроенный HTTP в DLL | остаётся запасным: если `nl_server.exe` нет, работает он |
| PostBuild DLL | собирает Rust-сервер локально (`scripts/build_nl_server.cmd`) и кладёт `nl_server.exe` рядом с DLL |
| релиз `nightly` | содержит только `nl_server.exe`; DLL и инжектор собираются из репозитория |

### Таб Patch: поиск Legitbot без зашитых хешей

Хеши узлов меню у разных сборок NL разные, поэтому одного `0x5E9E2857`
мало. Хук локализации запоминает всё, что NL сам спрашивает
(`hash -> текст`, до 1024 записей, поиск по подписи без учёта регистра), и
`patch_tab` сначала ищет узел по известному хешу, а если не нашёл — по подписи
`Legitbot` из этой таблицы.

Если слот сайдбара пуст (в сборке пользователя `0x424F639C` = 0), корень
берётся **из контекста меню**: `*(0x4252194C)` -> `+0x1528` (layout) -> в окне
128 КБ вокруг layout ищется вектор категорий (`begin/end/cap`), у которого среди
детей хотя бы две известные категории NL. Возвращается «псевдо-корень»
`вектор − 0x88`: для `vector_push`/`vector_count` реальный объект узла не нужен.
Это дёшево и не трогает кучу игры.

И только последним шагом — скан кучи: указатели на живые узлы (vtable в образе +
вменяемый вектор детей), корень — тот, у кого среди детей ≥2 известные категории.
Скан ограничен, чтобы не морозить игру: только `MEM_PRIVATE`, регион ≤ 8 МБ,
бюджет 256 МБ за проход, не чаще раза в 20 с, и **каждое чтение** через
`VirtualQuery`/SEH — раньше именно на этом процесс падал посреди скана
(в логе видно обрыв на `[menu] регион 1: …`).

Узлы меню живут в куче, а не в образе (скан образа у пользователя дал 0
кандидатов), поэтому последняя попытка — поиск **самого значения хеша** в
память: у узла хеш лежит по `+0x0C`, значит узел начинается на 12 байт раньше;
адрес проверяется (`looks_like_node`). Проход дорогой, поэтому не чаще раза в
3 секунды. Для `rename_node`/`clear_children`/`add_group` корень не нужен —
достаточно самого узла, а он так и находится.

Если не вышло и это, в лог уходит дамп сайдбара (категории/табы с хешами и
подписями) — по нему видно, что за сборка и чем матчить.

Диагностика: вывод `nl_server.exe` пишется в `nl_server.log рядом с сервером` (скрытый
запуск иначе не оставляет следов), а `FBL_NO_SERVER=1` в окружении полностью
выключает внешний сервер — так проверяется, виноват ли он в проблеме.

Переменные, которые выставляем серверу:

- `NL_CLOUD_PATH` — та же папка `nl_cloud`, что нашло ядро, чтобы Rust-сервер и
  DLL смотрели в одно место;
- `NL_IDLE_TIMEOUT_SECS=0` — не выходить по простою (в самом сервере это новый
  ключ: по умолчанию 40 с, как было).

### Где сервер ищет nl_cloud

Папка лежит не «в облаке», а на диске — чаще всего в папке игры рядом с
`csgo.exe` (там её и держал Rust-сервер: он по умолчанию брал `nl_cloud` рядом
со своим exe). Поэтому путь не зашит, а ищется по приоритету:

| # | Кандидат | Почему |
|---|---|---|
| 1 | `%NL_CLOUD_PATH%` | тот же env, что понимает Rust-сервер (`NL_CLOUD_PATH`) |
| 2 | `<папка DLL>\nl_cloud` | если держишь всё рядом с читом |
| 3 | `<папка csgo.exe>\nl_cloud` | обычное место: рядом с игрой |
| 4 | `<папка csgo.exe>\csgo\nl_cloud` | если папка вложена в `csgo\` |

Выбор идёт в два прохода:

1. сначала ищется каталог, который **похож на nl_cloud** — внутри есть хотя бы
   одна из папок `configs`/`scripts`/`styles`/`languages`/`libraries` либо
   `state.json`/`settings.json`. Важна не позиция в списке, а содержимое:
   наполненная папка игры перебивает пустой `nl_cloud`, оставшийся от прошлого
   запуска рядом с DLL;
2. если такого нет — берётся первый **существующий** каталог (пустой `nl_cloud`
   тоже годится), и подпапки достраиваются внутри, ничего не перезаписывая;
3. если и существующих нет — создаём `nl_cloud` со всеми подпапками рядом с DLL.

Путь и то, что в нём лежит, пишется в лог, например:

```
[srv] nl_cloud найден: E:\SteamLibrary\steamapps\common\Counter-Strike Global Offensive\nl_cloud (configs=3 scripts=1 styles=0 languages=0 libraries=0)
```

Если в скобках нули — значит раскладка не совпала (имена файлов или папок
другие), и по этой строке сразу видно, что подгонять.

### Раскладка

`nl_cloud` повторяет раскладку Rust-сервера:

| Папка | Что внутри | Расширение |
|---|---|---|
| `configs/` | конфиги NL | `.cfg` |
| `scripts/` | скрипты | `.lua` |
| `styles/` | стили | `.style` |
| `languages/` | переводы | `.lang` |
| `libraries/` | Lua-библиотеки для скриптов | `.lua` / `.bin` |
| `.trash/` | удалённое | — |

Имена файлов — `<entry_id>_<имя>.<ext>`, как их пишет Rust-сервер, поэтому папку
можно просто переносить между серверами. `/api/items` листит все четыре папки и
отдаёт `entry_id`, `name` и `content` (`.trash` не читается — удалённое не
всплывает). `/api/reqitem` и `/lua/` отдают библиотеку из `libraries/` и
`libraries/open_source/`, если файла нет — прежняя заглушка.

Чтобы библиотеки были на месте сразу после сборки, в `neverlose.vcxproj` добавлен
PostBuild: `libraries\open_source\*` копируется в `$(OutDir)nl_cloud\libraries`.
Это те же 123 файла, которые Rust-сервер вшивает в бинарь через `include_bytes!`.

`/getitem` — единственный роут с шифрованием: пайплайн NL это
LZ4 + AES-128-CBC/PKCS#7 с ключом `6438 3156 2A4B 0F65 2559 0614 7049 4A7D` и
IV `5aAxpFpna5QqvYMv`. Rust отвечал `encrypt(&[])` — один блок паддинга. Наш
`aes128.h` считает ровно это, проверено на векторе FIPS-197 и на эталоне
openssl: `96 F3 7B 4C BB 37 6D 00 FA 0F F1 68 32 8E 2C 0A`.

### Чего всё ещё нет: WSS на 30030

Создание, переименование, удаление и сохранение записей в облако идут **не по HTTP**,
а по WebSocket с TLS на `127.0.0.1:30030` (`server/rust-server/src/ws.rs`):
FlatBuffer-сообщения `CreateEntry`/`UpdateEntry`/`DuplicateEntry`/`DeleteEntry`,
`StateBlob`, `ConfigAck`. Это отдельный кусок работы: TLS (SChannel), WS-фрейминг и
FlatBuffer-схема. Пока его нет, облако ведёт себя как при незапущенном
Rust-сервере: список и содержимое читаются, а сохранение остаётся локальным у NL.

### Как он устроен

- `local_server_core.cpp` — разбор HTTP, роутинг, файлы. **Никакого WinAPI**:
  сокеты приходят через `net_ops`, настройки — через `settings_backend`. Поэтому
  то же ядро гоняется тестами на хосте с POSIX-сокетами.
- `local_server.cpp` — winsock: `INADDR_LOOPBACK`, `select` с таймаутом 200 мс
  (чтобы `stop()` не висел), таймауты recv/send 3 с, лимит запроса 128 КБ.
- Слушает **только 127.0.0.1**. Если порт занят (например, Rust-сервер уже
  запущен) — `local_server_start()` возвращает false, и всё работает через
  внешний: «кто первый встал, того и порт».
- Данные — `nl_cloud/` рядом с DLL: `settings.json` и `avatar.png`. При старте
  `settings.json` читается и применяется к брендингу **до** первого запроса NL.
- Пост из самого кастомайзера (`schedule_async_save`) идёт по кругу
  «HTTP -> применить -> записать файл», но `fbl_branding_apply_json` **не
  постит назад** и не перерисовывает то, что не изменилось — иначе вышел бы
  бесконечный цикл POST -> apply -> POST.

### Браузерные запросы

`POST` с заголовком `Origin` отклоняется (403): NL и WinHTTP его не шлют, а любая
страница в браузере — шлёт. Это дешёвая защита от того, чтобы сайт поменял
название чита через `127.0.0.1`.

### Что проверено

Харнесс `srv_test` (44 проверки): поиск `nl_cloud` (пусто / обычный каталог /
папка игры / `settings.json` / создание с нуля), AES на векторе FIPS-197, `/getitem` байт в байт
с эталоном openssl, разбор запроса (включая неполные и `Origin`), все роуты и их
заголовки, листинг облака (`configs`/`scripts`/`styles`/`languages`, игнор
`.trash`), библиотеки (найдена/нет) для `/api/reqitem` и `/lua/`, отказ по
`Origin`, запись/чтение `nl_cloud/settings.json`, 404 + учёт неизвестных путей,
и **настоящий сокет-тест**: старт на порту, GET/POST через TCP (включая
`/api/items`), закрытие порта после `stop()`.

---

## Приложение А. Полная переписка (как есть)

```text
Это начало канала #nl-decompiles. 
spiny nuggie [chud],  — 14.06.2026 2039
hi. this channel will be for decompiled shit related to neverlose!!!! so you can edit it or whatnot
mostly carried by @Quit (sweephvh)
#include cstdint
#include cmath

static constexpr uintptr_t G_HISTORY_BASE_PTR        = 0x424B004C;
static constexpr uintptr_t G_GLOBALS_PTR             = 0x4223CA04;
static constexpr uintptr_t G_MAX_BACKTRACK_WINDOW    = 0x4205A9FC;  float 0.200000003

nl_backtrack (2).cpp
39 кб
 [chud], 
Quit [SWP],  — 15.06.2026 1617
i dont know if spiny posted this anywhere but using this decompile we found out that u can technically extend ur backtrack window by 1 tick  ~0.2s and so i made a lua to patch that in
--[[
414B430F
	original F3 0F 5C C8		-- subss xmm1,xmm0
	patched  90 90 90 90		-- nop nop nop nop nop

414B43B3

backtrasck_40.lua
6 кб
👍
spiny nuggie [chud],  — 15.06.2026 1619
o yea it's in ⁠luas
Quit [SWP],  — 15.06.2026 2003
obj=0x6D8972C8 ptr=0x6D8972C8 len=0 cap=15 text=
obj=0x6D8972E0 ptr=0x6D8972E0 len=0 cap=15 text=
obj=0x6D8972F8 ptr=0x6D8972F8 len=1 cap=15 text=
obj=0x6D897310 ptr=0x6D897310 len=2 cap=15 text=
obj=0x6D897328 ptr=0x6D897328 len=3 cap=15 text=
obj=0x6D897340 ptr=0x6D897340 len=1 cap=15 text=n
obj=0x6D897358 ptr=0x6D897358 len=2 cap=15 text=n3
obj=0x6D897370 ptr=0x6D897370 len=2 cap=15 text=ne
obj=0x6D897388 ptr=0x6D897388 len=3 cap=15 text=ne
obj=0x6D8973A0 ptr=0x6D8973A0 len=4 cap=15 text=ne
obj=0x6D8973B8 ptr=0x6D8973B8 len=3 cap=15 text=nev
obj=0x6D8973D0 ptr=0x6D8973D0 len=4 cap=15 text=nev3
obj=0x6D8973E8 ptr=0x6D8973E8 len=4 cap=15 text=neve
obj=0x6D897400 ptr=0x6D897400 len=5 cap=15 text=neve
obj=0x6D897418 ptr=0x6D897418 len=6 cap=15 text=neve2
obj=0x6D897430 ptr=0x6D897430 len=5 cap=15 text=never
obj=0x6D897448 ptr=0x6D897448 len=6 cap=15 text=never
obj=0x6D897460 ptr=0x6D897460 len=7 cap=15 text=never_
obj=0x6D897478 ptr=0x6D897478 len=6 cap=15 text=neverl
obj=0x6D897490 ptr=0x6D897490 len=7 cap=15 text=neverl0
obj=0x6D8974A8 ptr=0x6D8974A8 len=7 cap=15 text=neverlo
obj=0x6D8974C0 ptr=0x6D8974C0 len=8 cap=15 text=neverlo5
obj=0x6D8974D8 ptr=0x6D8974D8 len=8 cap=15 text=neverlos
obj=0x6D8974F0 ptr=0x6D8974F0 len=9 cap=15 text=neverlos3
obj=0x6D897508 ptr=0x6D897508 len=9 cap=15 text=neverlose
obj=0x6D897520 ptr=0x6D897520 len=10 cap=15 text=neverlose 
Изображение
neverlose clantag
@sitosense DUDE STOP REACTING TO MY MESSAGES
Quit [SWP],  — 15.06.2026 2112
so it seems some sections in neverlose have like these weird anti tamper checks (or maybe im doig something wrong idk) and it will freeze the game if u allocate memory in them so heres the function pointer to the internal malloc in neverlose and u can allocate memory in any section u want 👍 
 neverlose native void malloc(size)
constexpr uintptr_t NL_MALLOC = 0x41DA7B7C;

 random example
typedef void (__cdecl  nl_malloc_t)(size_t);
nl_malloc_t nl_alloc = (nl_malloc_t)widget_ctorNL_MALLOC;

void buf = nl_alloc(0x200);
if (!buf)
  return 0;
memset(buf, 0, 0x200);
bro who is reacting to my messages
i just posted this
bob [chud],  — 15.06.2026 2112
me
Quit [SWP],  — 15.06.2026 2112
why were u lurking around in this channel
 [chud], 
Quit [SWP],  — 15.06.2026 2112
oh hell no
 [SWP], 
᲼ [yuri],  — 15.06.2026 2115
Fully placebo btw 😭✌️
 [yuri], 
Quit [SWP],  — 15.06.2026 2115
what is
also long menu
Изображение
and long features
 [SWP], 
᲼ [yuri],  — 15.06.2026 2115
The lua
Quit [SWP],  — 15.06.2026 2115
Изображение
᲼ [yuri],  — 15.06.2026 2115
😔
 [yuri], 
Quit [SWP],  — 15.06.2026 2115
what lua
᲼ [yuri],  — 15.06.2026 2115
Backtraxk
Extend
Quit [SWP],  — 15.06.2026 2115
its not placebo
᲼ [yuri],  — 15.06.2026 2115
I wish it was real and not placebo tho
🥹✌️
Quit [SWP],  — 15.06.2026 2116
unless the neverlose output is wrong
u are increasing ur reported window by 0.2 ms
check out the backtrack decompile
᲼ [yuri],  — 15.06.2026 2116
So basically
Quit [SWP],  — 15.06.2026 2116
i even left some comments around the area where my backtrack fix is implemented
᲼ [yuri],  — 15.06.2026 2116
1tick more bt
Fuck yea baby
😈😈😈
Quit [SWP],  — 15.06.2026 2116
if what neverlose is reporting is correct, then yes
which i think it is true because if it wasnt then it wouldnt know what ticks to shoot
bob [chud],  — 15.06.2026 2117
nls bt is funny
 [chud], 
᲼ [yuri],  — 15.06.2026 2119
I should post my nl findings maybe
Just maybe
trol
Quit [SWP],  — 15.06.2026 2119
do it, or dont
it doesnt matter as i will uncover everything
 [SWP], 
᲼ [yuri],  — 15.06.2026 2119
Theres a lot more u can do
You can create custom windows w custom imgui styling
You can add custom buttons and styles aswell
Quit [SWP],  — 15.06.2026 2120
its almost like we have the full source code of neverlose but in assembly
᲼ [yuri],  — 15.06.2026 2120
Well, yes!
The coolest thing i’ve seen on nl is the esp preview model being replaced w the car from dust2
Quit [SWP],  — 15.06.2026 2121
😂
᲼ [yuri],  — 15.06.2026 2121
Изображение
Quit [SWP],  — 15.06.2026 2121
always the russians doing shit bro
Pins 📌 
backtrack decomp
backtrack fix lua
clantag frames
neverlose malloc pointer
Quit [SWP],  — 15.06.2026 2220
lua which lets u patch the animation frames to whatever u want, because someone asked me what to do with it
pcall(function()
    if _G.__custom_nl_clantag_restore then
        _G.__custom_nl_clantag_restore()
    end
end)

clantag_41.lua
7 кб
👍
Изображение
bob [chud],  — 19.06.2026 246
i like this
᲼ [yuri],  — 19.06.2026 554
Kinda useless 🥰☺️😘😊
Quit [SWP],  — 19.06.2026 751
Menu Resizer V2
HOW TO USE

step 1 inject neverlose then inject this dll

thats it

will i make this into a lua yes 
Изображение
Тип вложенного файла unknown
resize-neverlose.dll
102.00 KB
bob [chud],  — 19.06.2026 808
spiny nuggie [chud],  — 19.06.2026 1909
just becoming skeet atp
Quit [SWP],  — 20.06.2026 021
Menu Resizer V3
i fixed some bugz 👍 

inject neverlose, inject this dll, then drag from the bottom right corner and u can resize the menu
Тип вложенного файла unknown
NL-RESIABLEMENU.dll
105.50 KB
Pins 📌 
backtrack decomp
backtrack fix lua
clantag frames
neverlose malloc pointer
 [SWP], 
Quit [SWP],  — 20.06.2026 023
works best on 100% dpi, if u use like 200% dpi and u make the menu too small u might lost the ability to drag it so dont do dat
Quit [SWP],  — 10.08.2026 107
@1star_ovo neverlose menu resizer 
(that i ported into a standalone dll with chatgpt because the original resizing logic was part of some huge neverlosesdk i was working on and i never ended up finishing and its kinda sucks and broken)

build it
cl LD EHsc MT Ox W3 stdc++17 dllmain.cpp FeHAX!!!.dll link user32.lib


download it
#include windows.h
#include cstdint
#include cstddef
#include cstring

#if defined(_WIN64)

dllmain.cpp
34 кб
have fun!
and heres the precompiled version too
Тип вложенного файла unknown
HAX!!!.dll
90.00 KB
Quit [SWP],  — 17.08.2026 1653
unfinished neverlose sdk BY sweephvh AND chatgpt ❗
#pragma once

#ifndef NEVERLOSE_SDK_HPP
#define NEVERLOSE_SDK_HPP

#include cstdint... (осталось 113 кб)

neverlosesdk.hpp
163 кб
example usage
#include neverlosesdk.hpp
#include windows.h

static constexpr const char kIconPoop = xEFx98x99;

static uintptr_t g_category = 0;

main.cpp
2 кб
you can a add category like this
nladd_category(Sweephvh);


you can add a tab like this
nladd_tab(g_category, kIconPoop, Poop);


you can add a group like this
nladd_group(poop, Poop stuff);


you can add a checkbox like this
nladd_checkbox(poop_group, Lock Menu Layout, false);
and yeh theres really nothing much else to do with it
```

---

## Приложение Б. Что из этого куда в FemboyLose

| Материал | Куда |
|---|---|
| Фикс бэктрака (нативно) | `neverlose/backtrack_fix.cpp` — вызывается из `fix_dump()`, байты проверяются, при несовпадении сборки ничего не пишет |
| `backtrasck_40.lua` | → `libraries/patches/backtrack_window_020.lua` (Lua-вариант того же фикса, для установки в `nl_cloud/luas`) |
| `clantag_41.lua` | в репозиторий не берём: клантег делается только из кода — `neverlose/clantag_fix.cpp` + `FBL_CLANTAG` |
| `neverlosesdk.hpp` + `main.cpp` | локальный прототип для своих вкладок в меню NL; сам дамп в репозиторий не коммитим (см. §7.8) |
| `nl_backtrack_2.cpp` | справочник по бэктраку: глобалы и структуры для своих патчей/фич |
