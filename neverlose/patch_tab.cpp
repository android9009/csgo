#include "patch_tab.h"
#include "menu_builder.h"
#include "menu_builder_detail.h"
#include "fbl_settings.h"
#include "fbl_util.h"

#include "clantag_fix.h"
#include "internal_fixes.h"
#include "lag_record.h"
#include "defensive_fix.h"

#include <Windows.h>
#include <cstdint>

namespace
{
    constexpr int kMaxToggles = 12;
    constexpr int kMaxRadio   = 4;
    constexpr int kMaxItems   = 8;

    struct toggle_ref
    {
        uintptr_t widget;
        bool*     target;
    };

    struct radio_item
    {
        uintptr_t widget;
        int       index;
    };

    struct radio_ref
    {
        int        *target;
        radio_item  items[kMaxItems];
        int         count;
    };

    toggle_ref g_toggles[kMaxToggles];
    int        g_toggle_count = 0;

    radio_ref  g_radios[kMaxRadio];
    int        g_radio_count = 0;

    // окно unlag: индекс пресета (8/10/12/14/16 тиков) -> значение в fill-настройке
    int             g_window_preset = 2;

    HANDLE          g_thread   = nullptr;
    volatile LONG   g_stop     = 0;
    bool            g_built    = false;

    const char* const kGearIcon = "\xEF\x80\x93";   // FontAwesome U+F013

    void add_toggle(uintptr_t group, const char* label, bool* target)
    {
        if (g_toggle_count >= kMaxToggles)
            return;

        const uintptr_t widget = fbl::menu::add_checkbox(group, label, *target);
        if (!widget)
        {
            fbl::logf("[tab] widget '%s' not created\n", label);
            return;
        }

        g_toggles[g_toggle_count++] = { widget, target };
    }

    void add_radio(uintptr_t group, const char* group_label, int* target,
                   const char* const* labels, int count)
    {
        if (g_radio_count >= kMaxRadio || !count || count > kMaxItems)
            return;

        radio_ref& radio = g_radios[g_radio_count];
        radio.target = target;
        radio.count  = 0;

        for (int i = 0; i < count; ++i)
        {
            const uintptr_t widget = fbl::menu::add_checkbox(group, labels[i], *target == i);
            if (!widget)
            {
                fbl::logf("[tab] radio '%s' item '%s' not created\n", group_label, labels[i]);
                continue;
            }

            radio.items[radio.count++] = { widget, i };
        }

        if (radio.count)
            ++g_radio_count;
    }

    void apply_presets()
    {
        const fbl::settings& cfg = fbl::get();

        if (cfg.clantag > 0 && cfg.clantag < fbl::kClantagCount)
            apply_clantag(fbl::kClantagPresets[cfg.clantag]);
        else
            restore_clantag();

        if (cfg.title >= 0 && cfg.title < fbl::kTitleCount)
            fbl_apply_menu_title(fbl::kTitlePresets[cfg.title]);
    }

    // Показать текущие значения в виджетах (после постройки/загрузки).
    void sync_widgets()
    {
        for (int i = 0; i < g_toggle_count; ++i)
            fbl::menu::checkbox_set(g_toggles[i].widget, *g_toggles[i].target);

        for (int i = 0; i < g_radio_count; ++i)
        {
            radio_ref& radio = g_radios[i];

            for (int j = 0; j < radio.count; ++j)
                fbl::menu::checkbox_set(radio.items[j].widget, radio.items[j].index == *radio.target);
        }
    }

    bool build()
    {
        fbl::settings& cfg = fbl::get();

        // --- занять место Legitbot ---
        // Сначала по хешу из списка фич NL, а если в этой сборке он другой —
        // по подписи: локализация NL сама называет свои узлы, мы это слышим
        // через хук и запоминаем.
        // Хеши Legitbot у разных сборок NL разные: старый 0x5E9E2857 и тот,
        // что отдала локализация у пользователя (0x7E23C25F). Плюс попытка
        // по подписи из живой таблицы локализации.
        uintptr_t node = 0;

        for (uint32_t hash : { fbl::menu::kHashLegitbot, 0x7E23C25Fu })
        {
            node = fbl::menu::find_node(hash);

            if (node)
            {
                fbl::logf("[tab] Legitbot найден по хешу 0x%08X\n", hash);
                break;
            }
        }

        if (!node)
        {
            const uint32_t by_text = fbl::menu::hash_for_text("Legitbot");

            if (by_text)
            {
                node = fbl::menu::find_node(by_text);

                if (node)
                    fbl::logf("[tab] Legitbot найден по подписи, хеш 0x%08X\n", by_text);
            }
        }

        uintptr_t tab = 0;

        if (node)
        {
            // Найденный узел — сам таб Legitbot, группы живут прямо в нём.
            fbl::menu::rename_node(node, "Patch");
            fbl::menu::clear_children(node);
            tab = node;
            fbl::logf("[tab] Legitbot -> Patch (подпись подменена, содержимое очищено)\n");
        }
        else
        {
            // Ни хеш, ни подпись не совпали — выгружаем дерево, чтобы по логу
            // было видно, что реально в сайдбаре этой сборки.
            fbl::menu::dump_tree();

            node = fbl::menu::add_category("Patch");
            fbl::logf("[tab] Legitbot not found, created own category (0x%08X)\n",
                      static_cast<unsigned>(node));

            if (!node)
                return false;

            tab = fbl::menu::add_tab(node, kGearIcon, "Settings");

            if (!tab)
            {
                fbl::logf("[tab] tab not created\n");
                return false;
            }
        }

        // --- группы ---
        const uintptr_t grp_lag  = fbl::menu::add_group(tab, "Lag record");
        const uintptr_t grp_def  = fbl::menu::add_group(tab, "Defensive");
        const uintptr_t grp_tag  = fbl::menu::add_group(tab, "Clantag");
        const uintptr_t grp_name = fbl::menu::add_group(tab, "Cheat name");

        if (!grp_lag || !grp_def || !grp_tag || !grp_name)
        {
            fbl::logf("[tab] groups not created\n");
            return false;
        }

        add_toggle(grp_lag, "Engine",          &cfg.lag_engine);
        add_toggle(grp_lag, "Preserve valid",  &cfg.lag_preserve);
        add_toggle(grp_lag, "Skip break dist", &cfg.lag_skip_break);
        add_toggle(grp_lag, "Steer select",    &cfg.lag_steer);

        static const char* const kFallbackLabels[] = { "None", "Newest", "Native" };
        add_radio(grp_lag, "Fallback", &cfg.lag_fallback, kFallbackLabels, 3);

        static const char* const kWindowLabels[] = { "8", "10", "12", "14", "16" };
        g_window_preset = (cfg.lag_max_ticks - 8) / 2;
        if (g_window_preset < 0) g_window_preset = 0;
        if (g_window_preset > 4) g_window_preset = 4;
        add_radio(grp_lag, "Window (ticks)", &g_window_preset, kWindowLabels, 5);

        add_toggle(grp_def, "On backtrack",   &cfg.def_bt);
        add_toggle(grp_def, "Early activate", &cfg.def_early);

        const uintptr_t grp_native = fbl::menu::add_group(tab, "Native");
        if (grp_native)
        {
            add_toggle(grp_native, "Sync window",    &cfg.bt_native_window);
            add_toggle(grp_native, "No extrapolate", &cfg.bt_no_extrap);
            add_toggle(grp_native, "Fakeduck valid", &cfg.bt_fakeduck);
        }
        else
        {
            fbl::logf("[tab] native group not created\n");
        }

        static const char* const kTagLabels[] = { "Off (NL)", "kalolose", "kalo", "fbl" };
        add_radio(grp_tag, "Clantag", &cfg.clantag, kTagLabels, fbl::kClantagCount);

        static const char* const kNameLabels[] = { "KALOLOSE", "lowercase", "neverlose", "short" };
        add_radio(grp_name, "Cheat name", &cfg.title, kNameLabels, fbl::kTitleCount);

        // --- байт значения и первичная синхронизация ---
        const uint32_t offset = fbl::menu::value_offset();

        if (offset)
            sync_widgets();
        else
            fbl::logf("[tab] widgets built, but clicks cannot be read (value offset unknown)\n");

        return true;
    }

    void poll()
    {
        fbl::settings& cfg = fbl::get();
        bool changed = false;

        for (int i = 0; i < g_toggle_count; ++i)
        {
            const bool value = fbl::menu::checkbox_get(g_toggles[i].widget, *g_toggles[i].target);

            if (value != *g_toggles[i].target)
            {
                *g_toggles[i].target = value;
                changed = true;
            }
        }

        for (int i = 0; i < g_radio_count; ++i)
        {
            radio_ref& radio = g_radios[i];

            for (int j = 0; j < radio.count; ++j)
            {
                if (!fbl::menu::checkbox_get(radio.items[j].widget, false))
                    continue;

                if (radio.items[j].index != *radio.target)
                {
                    *radio.target = radio.items[j].index;
                    changed = true;

                    // радио: остальные гасим
                    for (int k = 0; k < radio.count; ++k)
                        fbl::menu::checkbox_set(radio.items[k].widget, k == j);
                }

                break;
            }
        }

        if (!changed)
            return;

        // окно: индекс пресета -> тики
        cfg.lag_max_ticks = 8 + g_window_preset * 2;

        fbl::logf("[tab] changed: engine=%d preserve=%d skip=%d steer=%d fallback=%d "
                  "ticks=%d bt_window=%d noextrap=%d fakeduck=%d def_bt=%d def_early=%d "
                  "tag=%d name=%d\n",
                  cfg.lag_engine, cfg.lag_preserve, cfg.lag_skip_break, cfg.lag_steer,
                  cfg.lag_fallback, cfg.lag_max_ticks, cfg.bt_native_window,
                  cfg.bt_no_extrap, cfg.bt_fakeduck, cfg.def_bt, cfg.def_early,
                  cfg.clantag, cfg.title);

        fbl::settings_apply_all();
        fbl::settings_save();
    }

    DWORD WINAPI worker(LPVOID)
    {
        // Настройки и подписки уже сделаны в setup_hooks до нас;
        // здесь только ждём меню и строим таб.
        fbl::settings_load();

        // Меню поднимается позже нас: ждём до ~2 минут.
        for (int i = 0; i < 240; ++i)
        {
            if (InterlockedCompareExchange(&g_stop, 0, 0) != 0)
                return 0;

            const bool installed = fbl::menu::install();
            const uintptr_t root = installed ? fbl::menu::sidebar() : 0;

            if (installed)
            {
                // 사이드бар-рут может быть нулем (слот пуст в этой сборке),
                // но find_node() внутри build() найдёт Legitbot по значению
                // хеша прямо в куче — не опираясь на сайдбар.
                if (build())
                {
                    g_built = true;
                    break;
                }
                else if (i && i % 20 == 0)
                {
                    // Раз в 10 секунд: хук стоит, но таб не построен.
                    fbl::logf("[tab] хук установлен, но таб не построен (sidebar=0x%08X)\n",
                              static_cast<unsigned>(root));
                }
            }
            else if (i && i % 20 == 0)
            {
                // Раз в 10 секунд: почему ещё не строим (хук/сайдбар).
                fbl::logf("[tab] ждём меню: install=%d sidebar=0x%08X\n",
                          installed ? 1 : 0, static_cast<unsigned>(root));
            }

            Sleep(500);
        }

        if (!g_built)
            fbl::logf("[tab] menu never became ready, tab not built\n");

        while (InterlockedCompareExchange(&g_stop, 0, 0) == 0)
        {
            if (g_built)
                poll();

            Sleep(100);
        }

        return 0;
    }
}

void patch_tab_apply_presets()
{
    apply_presets();
}

bool patch_tab_start()
{
    if (g_thread)
        return true;

    InterlockedExchange(&g_stop, 0);
    g_thread = CreateThread(nullptr, 0, worker, nullptr, 0, nullptr);
    return g_thread != nullptr;
}

void patch_tab_stop()
{
    if (!g_thread)
        return;

    InterlockedExchange(&g_stop, 1);
    WaitForSingleObject(g_thread, 1000);
    CloseHandle(g_thread);
    g_thread = nullptr;

    fbl::menu::shutdown();
}
