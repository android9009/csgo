# Перенос исходников Skeet

Источник для сравнения: `makavtoJJ1/Skeet-hook-source`, коммит `972cbaf4312a6cd0fb3f359adb8db446a76c6748`.

Перенесены сканирование точек и уточнение хитбоксов, выбор основной/запасных точек, обработка body aim, подготовка и восстановление выстрела, проверка готовности и журналы выстрелов. Из сканера исключён дополнительный расчёт хитчанса для каждой точки; текущий финальный расчёт и настройки хитчанса сохранены. Для действующего тикшифта оставлена публикация `rage_peek`.

В лагкомпенсацию перенесён код источника для публикации анимаций, обработки резолвера и записи истории. Экспериментальные ветки анимации и исправлений резолвера в исходнике включаются переключателями Experimental RAGE; в текущем меню их нет, поэтому они **по умолчанию выключены и не подключены к настройкам**. Обычный путь работает без них. Существующие определение flick и проверки при выборе записей сохранены из-за зависимостей текущего резолвера и экстраполяции.

Это **не побайтовый полный перенос**: выбор кандидатов, некоторые связанные с хитчансом и экстраполяцией пути и привязки текущего меню отличаются от источника. Файлы меню и экстраполяции не заменялись; поведение общего пайплайна в результате других изменений может отличаться. Текущие клавиши меню и вычисление хитчанса сохранены.

Полная Windows x86-сборка в Linux через Zig 0.14.1 и отдельный тест выбора точек выполняются без игры; это не подтверждает работу в CS:GO. Копия результата находится в `binaries/skeet.dll`; она не проверена в игре. Каталог `build/` не отслеживается. Старые DLL и загрузчик удалены; новая DLL в игре не проверена.

Исходный инжектор пользователя сохранён в `injector/`. Адаптация и собранный `binaries/skeet-loader.exe` скачивают DLL из текущей ветки и ожидают состояние главного меню, найденное по присланным DLL; в Windows и игре не проверялись. Старый лоадер удалён. Подробнее: `injector/README.md`.

## VISUALS groups

The VISUALS selector separates Enemy, Teammate, Local, Weapon and World. Enemy retains
its original descriptor keys; the supported teammate overlay controls use their
own persisted descriptors. Teammate currently covers box, health, name, flags,
weapon text/icon, ammo, distance and skeleton. Enemy-only controls such as
sound, glow, line of sight and dormant are not exposed as teammate controls;
Enemy and Teammate each have an independent persisted Enable and activation
key (the enemy key retains its old descriptor). Their ESP overlays are gated
independently. Local Player ESP uses independent saved switches and hotkey,
and draws the live local player using the existing projection and overlay path.
Local colored-model settings remain the existing separate model settings. World uses World, Removals, Effects and Other ESP boxes; Weapon has
Weapon, Grenades, C4 and Hostages boxes. This layout and runtime behavior have not been verified in game.

On shot and Backtrack are displayed under Enemy; this only moves their existing
controls and does not alter the underlying effect. Ragdolls and Disable model
occlusion use independent Enemy and Teammate descriptors and apply by player
relation. The original keys remain Enemy settings; teammate values default off.
Occlusion requires the corresponding group's behind-wall models. The existing weapon
controls are on the Weapon tab and props remain in the World box. Night mode uses the existing
brightness setting and color; the removed Fullbright mode is reset to Off on
loading. Removals is a multiselect backed by the original individual settings.
Weather and its Rain/Snow selector remain UI-only and are not persisted. The rearrangement has not been checked in game.

VISUALS no longer registers Upgrade tablet or Danger Zone item ESP settings,
handlers, and item models. The ESP update observer remains for glow only.
The recovered central netvar initialization manifest still includes tablet
field recipes: its key stream is shared with unrelated engine offsets, so the
manifest order is intentionally preserved even though the removed features no
longer read those fields. Old config records for the removed options are ignored.

World / Other ESP shows Windows and Feature indicators multiselects directly
under the Indicators checkbox. Shared ESP and its dependent controls are in
Enemy / Other ESP. The Indicators grouping checkbox controls menu visibility;
it does not disable existing rendering. Windows / Spectators maps to the
existing saved Spectators setting; Hotkeys, Watermark and Logs have saved
settings. Feature indicators keeps its original saved bitmask.

Inaccuracy overlay, Recoil overlay, Crosshair, and Penetration reticle remain
separate checkboxes.

The Weapon tab has Weapon, Grenades, C4 and Hostages categories. C4 and
Hostages Enable use the existing saved Bomb and Hostages master switches.
C4 Text and Distance now independently draw the dropped bomb; Timer controls the
planted-bomb timer/warnings and Glow controls planted-bomb glow, each with its
own saved color. Hostages Box, Text and Distance use independent saved settings
and colors rather than Enemy settings. Those options default off in older
configs. All four groups have saved Enable and hotkey settings for their ESP and glow.
Weapon Enable and its key also gate dropped-weapon chams; its visible and
behind-wall material controls apply to unowned non-grenade weapons. Existing
owned-weapon chams retain their original behavior. C4 Box projects collision
bounds for dropped and ticking planted bombs. Saved C4, Grenades and Hostages
visible/behind-wall chams use the model-render path; the world scan publishes
renderable identities for planted C4 and hostages. This is limited to entities
seen by that scan, and behind-wall rendering depends on engine model submission.
Hostages Health and Glow remain UI-only: the available glow offset is derived
from CBaseGrenade, and the player health vtable slot is not verified for CHostage.
Grenades Enable and its dropped-grenade Icon, Text, Glow and Distance controls
are saved. None of these changes have been verified in game.

World and Weapon each use two columns. Radar is labeled Radar reveal; Removals is a multiselect within the Effects category. Weapon / Grenades is for dropped
grenades and provides Icon, Text, Glow and Distance plus visible/behind-wall
colored-model controls. ESP and grenade chams options are saved.
World / Other ESP's existing grenade-projectile feature is unchanged. Scrollbars remain available
when expanded controls do not fit or the window is resized too small.

Weapon-tab ESP selectors are separate checkbox/color rows. The weapon
checkboxes retain the original saved dropped-weapon bitmask. Icon keeps the
original color descriptor; Text, Glow, Ammo and Distance each use a separate
saved color in their existing rendering paths. Older configs that only set the
original shared color get default colors for the newly independent rows. The unsupported
item rows listed above remain UI-only.

Checkbox-associated color pickers are shown only while their checkbox is on.
Backtrack and Enemy/Teammate Ragdolls expose saved material and color controls
connected to their model rendering. Backtrack uses the existing shadow/history
pose and its existing color; Ragdolls use their own visible material and color.
These rendering changes have not been verified in game.

MISC has a Select tab bar with Main, General and Settings pages; Movement is on the right of Main.
Main and General filter the remaining Miscellaneous rows; Movement has its
own category. Saved descriptors, bindings and feature logic are unchanged. The
browser preview mirrors these pages; action buttons only simulate the menu.

Knifebot and Zeusbot controls and production command-owner registrations have
been removed. Their legacy implementations remain in the source tree, but the
production startup does not instantiate them or register their configuration,
so saved configs cannot enable them. Other weapon and movement logic is unchanged.

MISC General follows the original relative order of its remaining controls.
Settings has menu controls and Unload on the left; the right column has Menu
other (Lock menu layout, Low FPS warning, Hide from OBS) and Other settings
including Rebuy fix. Moved controls retain their original config descriptors
and callbacks; named script references have aliases in their old categories.

MISC General has a separate Matchmaking category with competitive ranks,
Overwatch reveal, auto-accept and Dump MM wins. The original widgets, callbacks
and saved descriptors are reused; named legacy script references retain aliases.

General groups FOV, zoom FOV and Free look in View, with the remaining
Miscellaneous controls below and Matchmaking on the right. The existing
settings and callbacks are retained.

Fast walk is removed from the Movement UI and execution paths; its legacy
config descriptor remains for compatibility. No fall damage retains its stored
indicator color, but the color picker is no longer exposed in the menu.

General View provides fixed, menu-relative gear popups for Viewmodel, FOV
changer, and Thirdperson options. Existing FOV sliders use their original
config values. Thirdperson in the View popup now uses the existing alive/dead
camera settings and alive hotkey, preserving old configuration and script
aliases. The old Visuals controls are hidden. Thirdperson Distance and Avoid
collision remain UI-only, with no saved values or runtime effect. Popup
interaction and camera behavior have not been verified in game. Viewmodel
support and its remaining limitations are described below.

In Enemy, Teammate and Local, Player ESP is left and Colored models is
right. Enemy additionally has Other ESP below Colored models, containing
the original Shared ESP settings and hotkey.

World / Other ESP / Windows provides a configurable watermark, a fixed-position
active-hotkeys panel for supported built-in hotkeys, and timed hit, miss, and
purchase notifications. These are inspired by the supplied scripts rather than
exact ports: hotkey dragging, animation and Lua-created hotkeys are not yet
supported. FPS is measured from HUD frames; username is the in-game player name.
Feature indicators include Fake peek, local desync and fake lag, plus optional
circles and high/low colors. They use local pose parameter 11 and a five-command
choke history, respectively. The source Lua lists Resolver override but never
draws it, so no resolver override indicator is inferred. These paths have not
been tested in game. Local-only skin recoloring is not implemented: the supplied script writes
shared paint-kit palettes and can affect other players, so it is not safe to use
for the requested per-player behavior without a verified isolated material path.

Viewmodel research: tools/check_viewmodel_patterns.py audits candidate patterns
from origin/main offsets.cpp against an x86 client image. Unique byte matches
do not establish ABI or safety. The main branch demonstrates positional
viewmodel offsets before calc_viewmodel_view, but its bob hooks just call the
original; Bobbing/Lower weapon/Ladder bob are not yet reverse-engineered.
The original player preparation path excludes the current view player; Local
ESP instead uses a separate live-local overlay path. No new player/viewmodel hooks
are enabled by the audit.

Additional comparison: Osiris commit 74cf600e28ca866f0fdbd3e736299a77899e8dbe
(2023-09-21) uses the Windows ClientMode slot 35 for viewmodel FOV and its
Visuals.cpp uses the existing input interface for thirdperson. NullHooks commit
535351569ca599cadd21a286d88098b6dc057a46 excludes the local or spectated
player from player ESP; it is not a ready-made Local ESP implementation.
The supplied client contains the names viewmodel_fov, viewmodel_offset_x/y/z,
cl_bob_lower_amt, cl_bobamt_lat/vert, cl_bobcycle and cl_wpn_sway_scale/interp;
string presence alone does not prove their flags, range, ownership, or effects.
Source references: https://github.com/danielkrupinski/Osiris/blob/74cf600e28ca866f0fdbd3e736299a77899e8dbe/Source/Hooks/ClientModeHooks.h
and https://github.com/NullHooks/NullHooks/blob/535351569ca599cadd21a286d88098b6dc057a46/src/core/features/visuals/player_esp.cpp
Viewmodel FOV uses an independently saved control, existing ICvar lookup and
ConVar float setter. The prior value is restored when disabled or the menu is
destroyed. Its UI range is deliberately conservative (54–68), and the engine
may clamp values or apply its own restrictions. These are not the unrestricted
slot-35 FOV override from Osiris. Other software or game presets changing these
same ConVars while the feature is active can conflict with restoration. Runtime
behavior has not been verified in game. Landing bob and Override modifier
remain UI-only pending verified build-specific implementations.

October client viewmodel follow-up: RTTI identifies the primary
C_PredictedViewModel table at RVA 0xbe09f4. Slot 250 targets 0x3420e0;
its non-alternate path forwards three arguments to C_BaseViewModel method
0x1b7f80 (base table slot 250), which copies the two Vector arguments.
The existing slot-250 wrapper now offsets copies of origin/angles for the
local owner only, before its existing recoil transaction. This path checks the
original target and instruction prefixes and leaves unsupported builds alone.
XYZ offsets are additive to the engine's own viewmodel_offset values; rotation
uses Source pitch/yaw/roll order. XYZ and rotation settings persist. No new
inline detour or guessed bob offsets are installed. Neither this hook nor its
interactions with animations have been tested in game. FOV still uses the
restricted ConVar path; bob/ladder/landing modifiers remain unimplemented.

Local live-player ESP is now gated by the existing CInput slot-32
thirdperson query; a missing input interface fails closed. The weapon viewmodel
material has a saved two-bit perspective selection (first, third; default
both for compatibility): first-person viewmodels and local-owned world-weapon
models are gated separately, without changing other players' weapons or hands.
Third-person weapon chams still require the engine to submit that model.
Health numbers are right-aligned to the left of the bar. These changes have
not been verified in game.

View gear popups size to visible controls up to the menu height instead of a
fixed 400-pixel panel; Free look is aligned with the other View rows. Movement
Easy strafe, Z-Hop and Pre-speed have been removed from the menu and disabled
at both command dispatch paths even when old config values remain. Air strafe
Options adapts the existing direction mask and collision boolean, preserving
both stored settings. Last second defuse now has its own saved enable switch
(0x72F77C02) and retains its existing hotkey. It defaults off. These UI and
in-game changes have not been tested in the game. Viewmodel FOV still uses the
restricted ConVar path; Override modifier remains UI-only.

Thirdperson distance follow-up: the saved 0–150 slider feeds both the normal
thirdperson collision trace and free-look camera trace while the Thirdperson
checkbox is enabled. Disabled/uninitialized settings fall back to cam_idealdist.
Collision tracing remains enabled; the separate Avoid collision checkbox is not
implemented. The bind and distance controls are hidden when Thirdperson is off.
This change is not tested in game.

Modifier investigation (October client, SHA256 in check_viewmodel_patterns.py):
The client contains cl_bobamt_lat, cl_bobamt_vert, cl_bob_lower_amt, cl_bobcycle,
cl_wpn_sway_scale and cl_wpn_sway_interp strings. These names suggest separate
movement bob and weapon sway mechanisms, not proof that the three UI sliders map
one-to-one to them. Candidate function at RVA 0x1b56b0 takes a pointer argument,
tracks state at object offsets 0x3024/0x3028/0x3061/0x3064 and modifies the
argument's Z component; its observed behavior is compatible with a view-height
transition, but the historical signature name alone does not establish that it
is the desired weapon bob function. RVA 0x6a50a0 is another candidate. Calling
conventions, effect boundaries, defaults, ladder and landing semantics remain
unverified; Override modifier and Disable landing bob remain UI-only. No claim is
made that CS:GO lacks these effects or that CS2 percentage sliders correspond to
these specific ConVars.

Follow-up: the old placeholder modifier and landing-bob controls were removed.
Custom bob / sway exposes the six named ConVars through ICvar and the float
setter; saved values are restored on disable/unload unless changed externally.
The engine may clamp them or ignore some values; this is not a verified landing
bob or ladder-specific implementation. Runtime behavior is not tested in game.

Console filter: MISC → General → Console filter uses normal engine ConVar
setters for `con_filter_enable` and `con_filter_text` (`[gamesense]`), without
raw writes to encoded fields. Filtering remains active during connection and
loading. External changes are respected and previous values conditionally
restored on disable/unload. This is a mitigation, not a verified connection fix:
the cause of the reported hang is unknown and in-game behavior has not been
tested.

Skin browser StatTrak: the optional counter slider is stored separately by
model/paint to preserve the existing inventory and weapon-config layouts. The
configured initial count is applied to local fallback weapons; normal in-game
kill increments are not saved back to this slider across entity recreation.

Viewmodel → Override Lua viewmodel blocks writes through this client's Lua CVar
setter API for enabled viewmodel features. With XYZ enabled, engine offsets are
neutralized and conditionally restored when override is disabled. Lua using
console commands, FFI, other clients, or other viewmodel hooks is not covered.
Both features require in-game verification.
