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

    // Сколько попыток ждём настоящий узел Legitbot, прежде чем сделать свою
    // категорию. Меню поднимается раньше, чем локализация отдаёт все подписи,
    // поэтому сразу падать в фолбэк нельзя: получится вторая категория рядом
    // с живым Legitbot.
    constexpr int kGraceAttempts = 120;   // 120 * 500 мс = ~60 с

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
    bool            g_fallback = false;     // Patch создан отдельной категорией

    const char* const kGearIcon = "\xEF\x80\x93";   // FontAwesome U+F013

    void add_toggle(uintptr_t group, const char* label, bool* target)
    {
        if (g_toggle_count >= kMaxToggles)
        {
            fbl::logf("[tab] toggle '%s' не добавлен: лимит %d\n", label, kMaxToggles);
            return;
        }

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
        if (g_radio_count >= kMaxRadio)
        {
            fbl::logf("[tab] radio '%s' не добавлена: лимит %d\n", group_label, kMaxRadio);
            return;
        }

        if (!count || count > kMaxItems)
        {
            fbl::logf("[tab] radio '%s': неподходящее число пунктов (%d)\n", group_label, count);
            return;
        }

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

    // Окно unlag живёт не в своём int, а в cfg.lag_max_ticks, поэтому
    // отдельно следим за пресетом и пишем тики только при смене окна.
    void prepare_window_preset()
    {
        // Ближайший пресет к текущему значению: clamp разрешает 4..20,
        // а сетка пресетов — 8..16 с шагом 2.
        g_window_preset = (fbl::get().lag_max_ticks - 8 + 1) / 2;

        if (g_window_preset < 0) g_window_preset = 0;
        if (g_window_preset > 4) g_window_preset = 4;

        const int shown = 8 + g_window_preset * 2;

        if (shown != fbl::get().lag_max_ticks)
        {
            fbl::logf("[tab] lag_max_ticks=%d не на сетке пресетов, в табе показано %d\n",
                      fbl::get().lag_max_ticks, shown);
        }
    }

    void apply_presets()
    {
        const fbl::settings& cfg = fbl::get();

        // Применяем только изменившееся: эта функция зовётся на каждый клик в
        // табе, а клантег/название перерисовываются внутри NL недешёво.
        static int last_tag   = -1;
        static int last_title = -1;

        if (cfg.clantag != last_tag)
        {
            last_tag = cfg.clantag;

            if (cfg.clantag > 0 && cfg.clantag < fbl::kClantagCount)
                apply_clantag(fbl::kClantagPresets[cfg.clantag]);
            else
                restore_clantag();
        }

        if (cfg.title != last_title)
        {
            last_title = cfg.title;

            if (cfg.title >= 0 && cfg.title < fbl::kTitleCount)
                fbl_apply_menu_title(fbl::kTitlePresets[cfg.title]);
        }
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

    // Ищем узел Legitbot: сначала известные хеши этой сборки, потом подписи,
    // которые NL сам отдал через локализацию.
    uintptr_t find_legitbot(fbl::menu::node_kind* kind)
    {
        for (uint32_t hash : { fbl::menu::kHashLegitbot, 0x7E23C25Fu })
        {
            const uintptr_t node = fbl::menu::find_node_ex(hash, kind);

            if (node)
            {
                fbl::logf("[tab] Legitbot найден по хешу 0x%08X\n", hash);
                return node;
            }
        }

        static const char* const kNeedles[] = {
            "legitbot", "legit bot", "legit  bot",   // варианты написания в разных сборках
            "легитбот", "легит бот", "Легитбот",
        };

        for (const char* needle : kNeedles)
        {
            const uint32_t by_text = fbl::menu::hash_for_text(needle);

            if (!by_text)
                continue;

            const uintptr_t node = fbl::menu::find_node_ex(by_text, kind);

            if (node)
            {
                fbl::logf("[tab] Legitbot найден по подписи '%s', хеш 0x%08X\n", needle, by_text);
                return node;
            }
        }

        return 0;
    }

    bool build_into(uintptr_t tab)
    {
        fbl::settings& cfg = fbl::get();

        // Пробник для value_offset(): без него клики в наших чекбоксах не
        // читаются. В ветке, где таб создавали мы, это делал add_tab; когда
        // таб найден в готовом меню — привязываем руками.
        fbl::menu::set_probe_parent(tab);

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
        prepare_window_preset();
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

        static const char* const kNameLabels[] = { "KALOLOSE", "kalolose", "neverlose", "fbl" };
        add_radio(grp_name, "Cheat name", &cfg.title, kNameLabels, fbl::kTitleCount);

        // --- байт значения и первичная синхронизация ---
        const uint32_t offset = fbl::menu::value_offset();

        if (offset)
            sync_widgets();
        else
            fbl::logf("[tab] widgets built, but clicks cannot be read (value offset unknown)\n");

        return true;
    }

    enum class build_result
    {
        ok,       // таб построен
        retry,    // Legitbot ещё не видно, ждём дальше
        failed    // меню есть, но узлы не создались
    };

    build_result build(bool allow_fallback)
    {
        fbl::menu::node_kind kind = fbl::menu::node_kind::unknown;
        uintptr_t node = find_legitbot(&kind);

        uintptr_t tab = 0;

        if (node)
        {
            const uint32_t vtable = fbl::menu::node_vtable(node);

            // Legitbot в NL — категория (её дети — табы), поэтому группы
            // кладём в свой таб внутри неё. Если это всё-таки таб — пишем
            // прямо в него. Тип берём из find_node_ex, а vtable — как подсказка
            // на случай, если хеш нашли сканом.
            const bool is_tab = (kind == fbl::menu::node_kind::tab) ||
                                vtable == fbl::menu::kVtableTab;

            fbl::menu::rename_node(node, "Patch");
            fbl::menu::clear_children(node);

            if (is_tab)
            {
                tab = node;
                fbl::logf("[tab] таб 0x%08X (vtable 0x%08X) -> Patch, группы внутрь\n",
                          static_cast<unsigned>(node), vtable);
            }
            else
            {
                tab = fbl::menu::add_tab(node, kGearIcon, "Settings");
                fbl::logf("[tab] категория 0x%08X (vtable 0x%08X) -> Patch, "
                          "добавлен свой таб 0x%08X\n",
                          static_cast<unsigned>(node), vtable, static_cast<unsigned>(tab));
            }

            if (!tab)
                return build_result::failed;

            g_fallback = false;
        }
        else if (allow_fallback)
        {
            // Ни хеш, ни подпись не совпали — выгружаем дерево, чтобы по логу
            // было видно, что реально в сайдбаре этой сборки.
            fbl::menu::dump_tree();

            node = fbl::menu::add_category("Patch");
            fbl::logf("[tab] Legitbot not found, created own category (0x%08X)\n",
                      static_cast<unsigned>(node));

            if (!node)
                return build_result::failed;

            tab = fbl::menu::add_tab(node, kGearIcon, "Settings");

            if (!tab)
            {
                fbl::logf("[tab] tab not created\n");
                return build_result::failed;
            }

            g_fallback = true;
        }
        else
        {
            return build_result::retry;
        }

        if (!build_into(tab))
            return build_result::failed;

        return build_result::ok;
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

        const int window_before = g_window_preset;

        for (int i = 0; i < g_radio_count; ++i)
        {
            radio_ref& radio = g_radios[i];
            bool any_checked = false;

            for (int j = 0; j < radio.count; ++j)
            {
                if (!fbl::menu::checkbox_get(radio.items[j].widget, false))
                    continue;

                any_checked = true;

                if (radio.items[j].index != *radio.target)
                {
                    *radio.target = radio.items[j].index;
                    changed = true;

                    // радио: остальные гасим
                    for (int k = 0; k < radio.count; ++k)
                        fbl::menu::checkbox_set(radio.items[k].widget, k == j);
                }

                break;   // первый включённый пункт и есть выбранный
            }

            // Сняли единственную галочку — ни один пункт не выбран, значение
            // при этом старое. Возвращаем галочку на текущее значение, иначе
            // группа навсегда остаётся «пустой» и врёт о состоянии.
            if (!any_checked)
            {
                for (int j = 0; j < radio.count; ++j)
                {
                    if (radio.items[j].index == *radio.target)
                    {
                        fbl::menu::checkbox_set(radio.items[j].widget, true);
                        break;
                    }
                }
            }
        }

        if (!changed)
            return;

        // lag_max_ticks пишем только когда реально менялось окно: иначе любой
        // клик по чекбоксу затирал бы значение, не попавшее на сетку пресетов.
        if (g_window_preset != window_before)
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

        bool warned_grace = false;

        // Меню поднимается позже нас: ждём до ~2 минут.
        for (int i = 0; i < 240; ++i)
        {
            if (InterlockedCompareExchange(&g_stop, 0, 0) != 0)
                return 0;

            const bool installed = fbl::menu::install();
            const uintptr_t root = installed ? fbl::menu::sidebar() : 0;

            if (installed)
            {
                // Сайдбар-рут может быть нулем (слот пуст в этой сборке), но
                // find_node() внутри build() найдёт Legitbot по значению хеша
                // прямо в куче — не опираясь на сайдбар.
                const build_result result = build(i >= kGraceAttempts);

                if (result == build_result::ok)
                {
                    g_built = true;

                    if (g_fallback)
                        fbl::logf("[tab] Legitbot так и не нашёлся за %d с, "
                                  "Patch создан отдельной категорией\n",
                                  kGraceAttempts / 2);

                    break;
                }

                if (result == build_result::retry && !g_fallback && !warned_grace &&
                    i + 1 == kGraceAttempts)
                {
                    warned_grace = true;
                    fbl::logf("[tab] Legitbot не найден за %d с, переходим на свою категорию\n",
                              kGraceAttempts / 2);
                }

                if (result != build_result::retry && i && i % 20 == 0)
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
