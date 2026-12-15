# Changelog

- В главном меню справа от вкладок появилась отдельная панель превью: у каждого врага и союзника — своя карточка с моделью/скином, состоянием и командой.
- В ESP у врагов, союзников и локального игрока появились превью: модель рендерится движком в отдельный рендер-таргет и собирается в квад справа от ESP-бокса.
- Добавлены типы рендер-пасса и layout объединённой модели из fatality_source (DrawModelInfo_t, DrawModelState_t, ModelRenderInfo_t, C_MergedMDL) как именованные определения; превью пока не создаёт merged-модель, а повторяет draw, который сделал движок.
- Fixed the original Skeet bug with Cyrillic characters in ESP/SPECTATORS (�).
- Small DT/OSAA quality-of-life change.
- Possible fix for the Lua system; needs testing.
- Fixed planted C4 ESP (box, label and distance now render before arming) and grenade/dropped-C4 chams.
- DT recharge is now paced by the weapon's fire interval (measured on the shot), and a double-tap spends the whole charge instead of leaving a leftover that would make the next one almost instant.
