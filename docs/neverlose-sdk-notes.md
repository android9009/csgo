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
| `dllmain.cpp` | Standalone **Menu Resizer V3** — отдельная DLL, только ресайз меню | 34 КБ, 1373 строки |
| `nl_backtrack_2.cpp` | Декомпил бэктрака NL (псевдокод с глобалами и структурами) | 39 КБ, 1442 строки |
| `backtrasck_40.lua` | Lua-патч: форс окна бэктрака `0.200s` (NOP двух вычитаний тика) | 6 КБ |
| `clantag_41.lua` | Lua-патч: свои кадры анимации клантега NL | 7 КБ |
| `Новый текстовый документ.txt` | Сам дамп переписки | 8 КБ |

---

## 1. TL;DR — как этим пользоваться

Три независимых сценария, все под **x86** (NL — 32-битная DLL в `csgo.exe`):

1. **Своя вкладка в меню NL** — `#include "neverlosesdk.hpp"`, собрать DLL, инжектить **после** NL.
   В `DllMain` нельзя строить UI сразу: меню NL ещё не готово → нужен рабочий поток с ретраями.
2. **Пропатчить поведение NL** — Lua-скрипт, который через `ffi` делает `VirtualProtect` + запись байт по адресу.
   Кладётся туда, откуда NL читает скрипты (в FemboyLose это `nl_cloud` рядом с `neverlose-server.exe`).
3. **Отдельная DLL-утилита** (как `dllmain.cpp`) — инжектится после NL, лезет в его меню напрямую по смещениям.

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
Аллокация — через внутренний аллокатор NL (см. §7), не через `VirtualAlloc`.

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
Кадр — это `NLString` (SSO), поэтому писать надо аккуратно: длину и capacity тоже (§5.2).

### 2.9 `nl::icons`

`create_custom_glyph`, `encode_fa_glyph`, `find_glyph`. Иконки — FontAwesome-глифы в UTF-8,
в примере используется `"\xEF\x98\x99"` (💩).

### 2.10 `nl::inject`, `nl::backtrack`

`nl::inject` — точка «мы уже внутри NL». `nl::backtrack` — чтение окна бэктрака (перекликается с §6).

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

## 4. `dllmain.cpp` — standalone Menu Resizer V3

Отдельная DLL: инжектится **после** NL, даёт тянуть меню за правый нижний угол. По словам автора, писалась
как порт логики из большого SDK (который так и не доделали).

Смещения и константы (совпадают с §2.5):

| Константа | Значение | Смысл |
|---|---|---|
| `MENU_LAYOUT_OFF` | `0x1528` | layout меню в контексте |
| `MENU_WIDTH_OFF` | `0x694` | текущая ширина |
| `MOUSE_X_OFF` / `MOUSE_Y_OFF` | `0x390` / `0x394` | позиция мыши |
| `MOUSE1_OFF` | `0xF8` | состояние ЛКМ |
| `OFF_VALUE` | `0xBC` | значение-«смещение» |
| `SCAN_LO` … `SCAN_HI` | `0x41000000` … `0x43000000` | диапазон поиска кода NL |

Как устроено: два хука в код-пещерах — `height_hooked` (перехват финализации высоты меню, оригинал
сохраняется в `height_orig[12]`) и `poscap_hooked` (сайт позиционирования, `poscap_orig[20]`), плюс
границы `min/max width/height`, зона захвата `zone` и `lock_cb`.
Точки входа: `enable_menu_resize`, `disable_menu_resize`, `UninstallResize`, `ResizeStartupThread`.

Сборка и грабли (из чата):

```bat
cl /LD /EHsc /MT /Ox /W3 /std:c++17 dllmain.cpp /FeHAX!!!.dll /link user32.lib
```

- `#if defined(_WIN64) → #error build it in x86 bruh` — только x86.
- Работает корректно на **100% DPI**. На 200% можно утащить меню в размер, из которого его уже не
  ухватить мышью.

---

## 5. Lua-патчи

Оба скрипта — самодостаточные, с восстановлением состояния: при загрузке проверяют, не пропатчено ли уже,
при выключении/`events.shutdown` возвращают оригинальные байты. Патчинг — `ffi` + `VirtualProtect` →
запись → возврат старой защиты → `FlushInstructionCache`.

### 5.1 `backtrasck_40.lua` — форс окна бэктрака `0.200s`

Основано на декомпиле бэктрака (§6): перед билдером записей из константы `0.200000003` вычитается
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

### 5.2 `clantag_41.lua` — свои кадры клантега

Хватает `FRAME_BEGIN_PTR = 0x42506C04` / `FRAME_END_PTR = 0x42506C08` и переписывает `NLString`-объекты
кадров (SSO, поэтому через `write_small_string` с обрезкой до 15 символов и корректной установкой
`length`/`capacity`).

Оригинальная анимация (26 кадров) — она же «эталон» для восстановления:

```
"", "", "|", "|\", "|\|",
"n", "n3", "ne", "ne\", "ne\/",
"nev", "nev3", "neve", "neve|", "neve|2",
"never", "never|", "never|_", "neverl", "neverl0",
"neverlo", "neverlo5", "neverlos", "neverlos3",
"neverlose", "neverlose "
```

Дальше можно писать любые свои кадры той же длины/в том же формате, с `restore_default` на выключение
и `_G.__custom_nl_clantag_restore()` для перезагрузки скрипта.

### 5.3 Куда класть Lua

NL читает скрипты из своей папки рядом с сервером. В FemboyLose это `nl_cloud` (см. `README.md`:
«All Neverlose configs, scripts, styles, and language files are stored next to `neverlose-server.exe`
in the `nl_cloud` folder») — то есть `nl_cloud/luas` и рядом.

---

## 6. `nl_backtrack_2.cpp` — декомпил бэктрака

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
и привели к патчу из §5.1.

---

## 7. `NL_MALLOC = 0x41DA7B7C`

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

## 8. Грабли, собранные из чата

1. **Адреса = конкретный билд NL.** Обновился NL — пере-резолв (`resolve_init()` вернёт `false`).
2. **Анти-тампер.** Аллокация «не там» → фриз. Только `nl_alloc` / код-пещеры NL.
3. **Порядок инжекта.** NL первым, своя DLL второй. Иначе `resolve_init()` нечего искать.
4. **Фриз при выходе из игры** — лечится `install_exit_guard()`; в standalone-версиях аналог — `UninstallResize()`.
5. **`install_postdataupdate_fix()` — deprecated**, в примере закомментирован намеренно.
6. **DPI.** Ресайз рассчитан на 100%. На 200% можно потерять меню за краем.
7. **`0.2s` в бэктраке** — это `0.200000003 - interval_per_tick`; форс даёт ровно один тик разницы.
8. **Ничего не публиковать как «свой» SDK.** `neverlosesdk.hpp` / `nl_backtrack_2.cpp` — декомпил
   чужого коммерческого продукта (Neverlose). В публичном репозитории держим только свои заметки и свои
   патчи; сами дампы — локально.

---

## 8.1. Где менять брендинг и клантег в коде

Одна точка правки — `neverlose/femboylose_config.h`:

| Константа | Смысл | По умолчанию |
|---|---|---|
| `FBL_MENU_TITLE` | название чита в заголовке меню | `"FEMBOYLOSE"` |
| `FBL_ABOUT_TITLE` | название на странице About | `"FEMBOYLOSE"` |
| `FBL_WATERMARK` | watermark в углу | `"femboylose"` |
| `FBL_CLANTAG` | своя анимация клантега, до 15 символов; `nullptr` = оригинал NL | `nullptr` |

Правила:

- **пустая строка `""` = оставить как в оригинальном Neverlose** (для клантега — `nullptr`);
- значения из конфига — это *defaults*: если в `nl_cloud/settings.json` уже лежат настройки,
  приоритет у них, потому что их меняют через панель **Customizer** прямо в меню и они сохраняются
  на сервере (`branding.cpp`: `fetch_settings_from_server` → `g_settings`);
- клантег применяется модулем `neverlose/clantag_fix.cpp`: он ждёт, пока NL построит вектор кадров
  (`0x42506C04` … `0x42506C08`), пишет `NLString`-кадры и раз в секунду проверяет, не пересобрал ли
  NL вектор заново. При `nullptr` поток не стартует вообще — нулевой оверхед и оригинальная анимация;
- откат — `restore_clantag()` (26 оригинальных кадров) или `shutdown_clantag_fix()` на выгрузке DLL.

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
| `clantag_41.lua` | → `libraries/patches/clantag_frames.lua` (установка в `nl_cloud/luas`) |
| `dllmain.cpp` (resizer), своя DLL на SDK | собирается отдельно (x86), инжектится **после** NL, кладётся рядом с `neverlose.dll` / `injector.exe` |
| `neverlosesdk.hpp` + `main.cpp` | локальный прототип для своих вкладок в меню NL; сам дамп в репозиторий не коммитим (см. §8.8) |
| `nl_backtrack_2.cpp` | справочник по бэктраку: глобалы и структуры для своих патчей/фич |
