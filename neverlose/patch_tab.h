#ifndef FBL_PATCH_TAB_H
#define FBL_PATCH_TAB_H

// ---------------------------------------------------------------------------
//  Таб "Patch" в меню NL.
//
//  Категория Legitbot (хеш 0x5E9E2857) переименовывается в "Patch", её
//  содержимое вычищается и на его место кладутся наши группы:
//
//     Lag record  — движок, preserve, skip break dist, steer, фолбек, окно
//     Defensive   — on backtrack, early activate
//     Clantag     — пресеты (Off (NL) / kalolose / kalo / fbl)
//     Cheat name  — пресеты (KALOLOSE / lowercase / neverlose / short)
//
//  Всё сохраняется в kalolose_patch.cfg рядом с DLL и применяется на лету.
// ---------------------------------------------------------------------------

bool patch_tab_start();   // поток: ждём меню, строим таб, потом поллим клики

// Применить пресеты клантега/названия из настроек (можно звать до постройки таба).
void patch_tab_apply_presets();
void patch_tab_stop();

#endif // FBL_PATCH_TAB_H
