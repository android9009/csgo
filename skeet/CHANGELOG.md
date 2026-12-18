# Changelog

- Fixed the original Skeet bug with Cyrillic characters in ESP/SPECTATORS (�).
- Small DT/OSAA quality-of-life change.
- Possible fix for the Lua system; needs testing.
- Fixed planted C4 ESP (box, label and distance now render before arming) and grenade/dropped-C4 chams.
- DT recharge is no longer gated by the weapon's fire interval: the charge is added at every eligible packet boundary, and a double-tap spends the whole charge instead of leaving a leftover that would make the next one almost instant.
- Меню: панель настроек шестерёнки в MISC→View больше не закрывается кликом внутри себя. Причина была в `Tab::focus_widget`: при передаче фокуса от вкладки к контролу вызывался `reset_input()` самой вкладки, а `RootMiscTab::reset_input()` сбрасывает `open_popup`. Теперь вкладка не сбрасывается при переводе фокуса на дочерний виджет, а пока панель открыта, фокус остаётся на вкладке (ESC и переключатель шестерёнки работают).
- Рендер-путь: текст в очереди читается без временной строки (`u16string_view` поверх payload), полилинии и наборы вершин переиспользуют буферы вместо локальных векторов на команду, `font_height` мемоизируется по провайдеру и scale, поиск текстур — по карте вместо линейного обхода; ключи ESP для dropped-weapon считаются один раз за кадр.
- Скан рейджа: запрос оружия и данные цели считаются один раз на кандидата вместо раза на точку, индекс цели берётся из кандидата, альтернативные геометрии цели перестрояются только когда включены safe-точки; в refine эти же вызовы убраны из цикла.
- Движок: ограничение шага угла после выстрела сравнивает квадрат шага с квадратом допустимого (`sqrt` не считается в частом случае «шаг не превышен»), обёртка костей читается один раз вместо двух вызовов, а предыдущая команда углов берётся из кэша лямбды; углы и направление отрыва не изменились.
- Steam-обновление: обновлён паттерн активного overlay-рендерера в `startup_renderer.cpp` (`overlay_bridge_holder`) — смещение `movss xmm0, [ebx+disp32]` изменилось с `A4 00 00 00` (+0xA4) на `14 1F 00 00` (+0x1F14): `89 1D ?? ?? ?? ?? F3 0F 10 83 A4 00 00 00 F3 0F` → `89 1D ?? ?? ?? ?? F3 0F 10 83 14 1F 00 00 F3 0F`. Короткий префикс в `build_final_startup_bindings.cpp` (`…F3 0F 10 83`) байты не затрагивает и остаётся прежним.
