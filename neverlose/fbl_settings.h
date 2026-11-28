#ifndef FBL_SETTINGS_H
#define FBL_SETTINGS_H

// ---------------------------------------------------------------------------
//  Настройки KALOLOSE, которые меняются прямо в меню (таб "Patch").
//
//  Значения из femboylose_config.h — это defaults. Дальше всё живёт в
//  kalolose_patch.cfg рядом с DLL: поменял в меню -> сохранилось -> после
//  перезапуска подхватилось.
// ---------------------------------------------------------------------------

#include "femboylose_config.h"

namespace fbl
{
    struct settings
    {
        bool lag_engine     = (FBL_LAG_RECORD != 0);
        bool lag_preserve   = (FBL_LAG_RECORD_PRESERVE != 0);
        bool lag_skip_break = (FBL_LAG_RECORD_SKIP_BREAK != 0);
        bool lag_steer      = (FBL_LAG_RECORD_STEER != 0);
        int  lag_max_ticks  = FBL_LAG_RECORD_MAX_TICKS;
        int  lag_fallback   = FBL_LAG_RECORD_FALLBACK;

        bool bt_native_window = (FBL_BT_NATIVE_WINDOW != 0);
        bool bt_no_extrap     = (FBL_BT_NO_EXTRAP != 0);
        bool bt_fakeduck      = (FBL_BT_FAKEDUCK != 0);

        bool def_bt         = (FBL_DEFENSIVE_BT != 0);
        bool def_early      = (FBL_DEFENSIVE_EARLY != 0);

        int  clantag        = 0;   // индекс в kClantagPresets (0 = оригинал NL)
        int  title          = 0;   // индекс в kTitlePresets   (0 = KALOLOSE)
    };

    settings& get();

    // Пределы, которые крутит таб.
    constexpr int kMaxTicksMin = 4;
    constexpr int kMaxTicksMax = 20;

    extern const char* const kClantagPresets[];   // nullptr == не трогать
    extern const int         kClantagCount;
    extern const char* const kTitlePresets[];
    extern const int         kTitleCount;

    using apply_fn = void (*)();

    // Подписка на изменения. Колбэк зовётся сразу и на каждое изменение.
    void settings_subscribe(apply_fn fn);

    // Применить всё заново (после загрузки/изменения из меню).
    void settings_apply_all();

    void settings_load();
    void settings_save();

    // Для тестов: путь к файлу-конфигу можно переопределить (nullptr = реальный).
    void settings_set_path(const char* path);
}

#endif // FBL_SETTINGS_H
