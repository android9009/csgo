# Рейдж: как сканирование тратит CPU и как его перестроить

Статус: разбор + первый проход оптимизации. Замеры на игре здесь нет (в песочнице
нет CS2/движка/D3D9-устройства), поэтому формулировки «дороже/дешевле» — по
структуре цикла, а не по процентам.

## 1. Кто сканирует и когда

- `prepare_and_submit_target_records` (`src/rage/acquisition_records.cpp:31`) для
  каждой тик-гипотезы кладёт `candidate` + `record` в `AcquisitionStorage`;
  `submit_acquisition_scan` (`src/rage/acquisition_jobs.cpp:28`) либо вызывает
  `scan_candidate` сразу, либо ставит work in queue.
- `scan_work` (`acquisition_jobs.cpp:19`) пропускает кандидата, если его бит уже
  поставлен в `previous_targets` — то есть повторная запись того же сида на
  следующем тике не пересканировывается.
- `scan_candidate` (`src/rage/scanning.cpp:141`) — основной «долгий» участок.
- Параллельный режим (`settings_menu.multithreading`) даёт jobs; он уменьшает
  задержку, но не суммарную CPU-работу — для вопроса «меньше CPU» он не главный.

## 2. Что происходит с одной целью

1. `scan_detail::model` (`src/rage/scanning_model.cpp:40`) — разбор hitbox-set,
   выделение `std::vector` для hitboxes/bones.
2. `prepare_rage_scan_hitboxes` (`src/rage_hitboxes.cpp:36`) — 19 капсул на
   «основную» геометрию; при флаге записи 0x80 — ещё три набора по
   альтернативным матрицам (3 × 19 трансформаций).
3. `build_optional_scan_hypotheses` (`src/rage/scan_hypotheses.cpp:54`) —
   временно перезаписывает состояние цели (yaw/duck/origin) и пересчитывает
   матрицы; включается только при `additional_hypotheses` и если среднее
   колебание yaw > 30°.
4. `descriptors` (`src/rage/scanning.cpp:15`) — по 14 hitboxes: обычные точки
   (центр, multipoint-дополнения) и, для включённых safe-групп, генерация
   safe-точек: для тела — bounds по 3/9 гипотезам + сетка, для головы —
   поиск по 15 углам (`src/rage_safe_points.cpp`).
5. Цикл по точкам:
   - `project` — `intersect_scan_hitboxes` (`src/rage/scanning_geometry.cpp:7`):
     до 15 клипов; для капсуль — чистая математика, для box-hitboxes —
     `box_clipper.clip` (элементарный вызов движка);
   - для safe-точек: `safe_multiplier` (pow/sqrt + броня) и `rage_point_safe`
     (`src/rage_safety.cpp:5`);
   - `trace_ballistic_bullet` (`src/rage/ballistics.cpp:257`) — полный trace с
     пробитием: до 4 шагов, на каждом — `trace_ray` и `entity_info`;
   - расчёт урона `final_bullet_damage`, при необходимости — шанс.
6. Шанс (`evaluate_rage_hitchance`, `src/rage_hitchance.cpp:26`; для safe —
   `evaluate_scan_safe_hitchance`, `src/rage/scanning_chance.cpp:5`): 32
   выборки, каждая — ещё до 15 клипов. Вычисляется **только** когда
   `configuration_flags & 0x10` и damage уже не ниже `minimum_damage`.
7. `admit_rage_point` (`src/rage_selection.cpp:8`) — отсев по damage/chance;
   затем `select_target_points` (`src/rage/targeting_policy.cpp:5`) выбирает
   primary и alternates.
8. `refine` (`src/rage/scanning_refinement.cpp:8`) — для точек с флагом 2
   (устойчивость к интерполяции) бисекция из 4 итераций: `project` + trace +
   damage, и отдельный пересчёт шанса.
9. `teammate_blocks` (`src/rage/scanning_model.cpp:66`) — для primary и для
   точек shortlist: обход 64 слотов, на каждом ~10 вызовов движка, для
   близких — `model()` и 19 клипов.

## 3. Что уже экономит

- пропуск уже виденных сидов (`previous_targets`);
- шанс не считается, если damage < `minimum_damage` — такие точки всё равно
  отклоняются в `admit_rage_point`;
- шанс не считается, если флаг минимальной цели выключен;
- shortlist ограничен двумя точками (`chance_point_shortlist`), поэтому
  `refine`/`teammate_blocks` после основного прохода идут не по всем точкам.

## 4. Где реально большая цена

Отсортировано по «работа на точку × число точек»:

1. **Trace на точку.** `trace_ballistic_bullet` — единственная операция,
   которая уходит в движок с полным raycast и циклом пробития. Число вызовов
   примерно равно числу descriptors, т.е. растёт с числом включённых
   hitbox-групп и safe-точек.
2. **Шанс 32 × клип.** Если включён порог минимальной цели, каждая принятая
   точка платит 32 выборки; safe-точки дополнительно идут через
   `rage_point_safe` (для головы — 3 гипотезы).
3. **`teammate_blocks`.** Повторяется для primary и для shortlist; внутри —
   64 итерации с invoke и, для близких, повторный разбор модели и 19 клипов.
   Этот расход не зависит от числа точек, но умножается на число проверок.
4. **Генерация safe-точек.** `build_safe_point_bounds` + сетки + head-углы;
   дорогов на 9 гипотезах.
5. **Аллокации.** `model`, `descriptors`, `points`, `accepted`,
   `prepare_target_bullet` (крупная структура) — на кандидата/на точку.

## 5. Как перестроить логику (ступени)

**A. Инварианты на кандидата** (уже сделано в этой правке):
`prepare_target_bullet` и `entity_info(target)` считаются один раз на кандидата,
а не на точку; индекс цели берётся из `candidate.entity_index` вместо повторного
`engine::invoke`; альтернативные геометрии строятся только если
`policy.hitboxes.safe != 0` (они нужны исключительно safe-проверкам); в
`descriptors` зарезервирована вместимость.

**B. Двухфазная адмишен.** Геометрия → damage (trace) → chance → `admit`.
Порядок уже таков; важно не регрессировать: шанс нельзя считать раньше damage,
иначе тратится на точки, которые всё равно будут отклонены.

**C. Кэш геометрии teammate'ов на кандидата.** Подготовленные hitboxes близких
союзников (19 капсул) и их центры можно собрать один раз на кандидата и
переиспользовать для primary/shortlist; на точку останется только
`clipper.clip`. Семантика сохраняется, если кэш строится из того же snapshot
(состояние цели не меняется внутри кандидата). Это самый крупный остаток после
trace/шанса, но требует переписывания `teammate_blocks` и аккуратной жизни
кэша.

**D. Предподготовка descriptors.** `append_rage_regular_hitbox_points` создаёт
временный `std::vector` на hitbox; его можно вынести в scratch. Safe-точки
продолжают доминировать по числу, поэтому экономить здесь — только аллокации,
не алгоритм.

**E. Что не трогать.** 32 выборки шанса, 4 итерации бисекции, цикл пробития —
это исходная логика; уменьшение числа изменит результат стрельбы, а не «только
оптимизирует».

## 6. Что сделано в этой правке

- `src/rage/scanning.cpp`: bullet-запрос и `entity_info` на кандидата;
  `normal_chance` принимает индекс; `safe_multiplier` — броню/шлем без вызова
  движка; альтернативные геометрии — только при safe mask; reserve в
  `descriptors`.
- `src/rage/scanning_refinement.cpp`: индекс цели и `entity_info` считаются один
  раз на `refine`, а не на итерацию.
- Поведение не менялось: те же матрицы, те же trace-вызовы, тот же порядок
  адмишена.

## 7. Что осталось

- C: кэш teammate-геометрии (64 invoke → один раз на кандидата).
- D: scratch для multipoint-дополнений.
- Измерение: счётчики «кандидатов / точек / trace / chance / teammate-проверок»
  (аналогично `client.render_stats`, который ещё не добавлен) — чтобы следующие
  ступени оценивались числами, а не по ощущению.

## 8. Ограничения

`scan_candidate` не покрыт host-тестами (тесты в `tools/tests` проверяют выборку
точек/приоритеты, но не полный цикл). В песочнице нельзя воспроизвести сценарий
(нет исполняемого, движка и D3D9-устройства), поэтому правки проверены только
компиляцией и статическим разбором; визуальный/тайминговый критерий — на игре.
