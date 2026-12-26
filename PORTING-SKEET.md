# Skeet → airflow: карта переноса логики

Источник: ветка `arena/cb7ae079-csgo`, папка `skeet/` (восстановленный клиент
Skeet для CS:GO x86, 904 TU, свой CMake/рантайм/меню/конфиг). Коммит источника
на момент переноса: `c19c39ba2a9e941f2a3e70f476e2785fa636e1ad`.

Skeet — это отдельный чит со своей архитектурой (engine-биндинги, хуки,
records, конфиг, рендер), а не набор файлов под SDK airflow. Поэтому
переносится **алгоритмическая логика**, выраженная на типах и инфраструктуре
airflow (`anim_record_t`, `penetration::simulate`, `can_hit_hitbox`, конфиг
`rage_weapon_t`), а не дерево файлов skeet как есть.

## Перенесено (волна 1)

| Логика skeet | Источник в skeet | Куда в airflow |
|---|---|---|
| Капсульные multipoint-точки: support-точки по базису глаз→цель (`upper`/`side`/`-side`), отдельная точка по оси ноги, боковые точки желудка, разворот(head)-точки при перекрытии грудью | `src/rage_points.cpp` (`capsule_points`) | `features/rage/ragebot.cpp` `c_ragebot::get_points`, геометрия в `features/rage/skeet_hitscan.hpp` |
| Корректировка первичной точки: голова — если опущенный центр задевает грудь, точка сдвигается на 0.6 к верхней support-точке; желудок — середина к центру таза | `src/rage_points.cpp` (`append_rage_regular_hitbox_points`) | `adjust_primary_aim_point` + вызов в `get_hitbox_points` |
| Динамическое масштабирование multipoint: усадка к центру конусом spread/inaccuracy, отбрасывание точек внутри margin | `src/rage_point_scaling.cpp` | `skeet_port::scale_points_dynamic`, `accuracy` = существующий hitchance% оружия |
| Safe-точки: пересечение side-support диапазона хитбокса по трём альтернативным позам (`left`/`right`/`zero`), средняя точка + масштабированные граничные; для головы при перекрытии грудью — поиск экстремумов по 15 углам × 2 оси | `src/rage_safe_points.cpp`, `src/rage_head_points.cpp` | `skeet_port::build_safe_bounds`, сбор кандидатов в `collect_damage_from_multipoint`; гейт — существующий `Safe points` (aim_off/prefer/force), тег `rage_point_t::skeet_safe` |
| Hitchance по ближайшему хитбоксу: сид засчитывается, если ближайшая капсула на луче — целевой хитгрупп, либо её мультипликатор сам по себе проходит `minimum_multiplier` | `src/rage_hitchance.cpp`, `src/rage_math.hpp` | Цикл сидов в `hitchance()` (`ragebot.cpp`); мультипликаторы и `shots_to_kill`/`minimum_multiplier` в `skeet_hitscan.hpp`. Airflow оставляет 256 сидов (у skeet 32), бокс-хитбоксы без радиуса идут по старому пути |
| Refinement: мультипоинт bisec'ится к центру хитбокса 4 итерации, сохраняется самая внешняя доля с тем же shots-to-kill, затем шаг назад на полпути к исходной точке | `src/rage/scanning_refinement.cpp` | Блок в `c_ragebot::run()` перед финальной трассой; работает для всех не-центральных точек |
| Валидация velocity в anim-fix: NaN → 0, компоненты клампятся в `±sv_maxvelocity` | `src/lagcomp/velocity_validation.cpp` | Конец `fix_velocity` в `features/anti_aim/animations.cpp` |
| Фильтр записей истории: неконечные sim/origin/velocity/duck не считаются shootable | `include/skeet/lagcomp/record_validity.hpp` | Условие в `pre_cache_centers` перед `is_tick_valid` |
| ESP-флаги BLIND (flash), RELOAD, FD (fake duck по истории записей) | `src/esp/flags.cpp` (`active_flags`, `fake_duck`) | `draw_player_esp` в `features/visuals/esp.cpp` под существующим elements-битом 64; добавлены нетвары `m_flFlashDuration`, `m_flFlashMaxAlpha`, `m_bInReload` в `sdk/entities.hpp`. Скорость для FD: у airflow нет квантованного capture speed skeet, условие `speed == 8` заменено на `< 16 u/s` |

## Сознательно не переносилось (и чем закрыто в airflow)

- **Рантайм skeet целиком** (owners/bindings, command pipeline, hooks,
  меню, конфиг, Lua, свой рендер/ESP-пайплайн): это вторая копия всего чита
  поверх airflow с конфликтами по хукам, интерфейсам и глобальному состоянию.
  Инфраструктурные роли уже играют airflow `sdk/hooks`, `ANIMFIX`,
  `LAGCOMP`, `menu/config_system`.
- **Lagcomp-история skeet** (record ring, интерполяция/экстраполяция,
  `history_selection`): у airflow свои рекорды в `animations.hpp`; перенесены
  только проверки валидности выше. Окно валидности тика у airflow уже совпадает
  с `record_time_valid` (0.2 c, дробные часы — без усечения до секунд).
- **Resolver skeet** (`history_resolver_update`, environment probe,
  `resolver_detection`): airflow резольвер (layers/freestanding/brute в
  `resolver.cpp`) уже покрывает те же режимы; детект flick из skeet включает
  environment-путь, эквивалент которого — `prepare_freestanding`. Отдельного
  поведения не добавлялось.
- **Anim-fix хуки skeet** (`fix_animations.cpp` с vtable-перехватами):
  airflow `animations.cpp` делает тот же фикс через bone builder/sides;
  перенесена только валидация velocity.
- **`teammate_blocks` skeet**: в airflow точка принимается только если
  `penetration::simulate` вернула `traced_target == player`, то есть
  блокирующий тиммейт уже отсекается движковой трассой.
- **Safe-гипотезы skeet** (9 матриц по yaw-колебанию > 30°): у airflow
  альтернативы — `matrix_left/right/zero` (+roll в подсчёте safety), этого
  хватает для `build_safe_bounds`.

## Сборка и проверка

- DLL и инжектор собираются имеющимся CI (`.github/workflows/msbuild.yml`,
  Live Win32): `opaihook.vcxproj` + `injector/`, результат — `Bins/csgo_release.dll`
  и `Bins/injector.exe`, коммитится обратно в ветку самим воркфлоу.
- Проверка только компиляцией: в песочнице нет CS:GO/MSVC, поведение safe-точек,
  hitchance и refinement в игре не верифицировано.
