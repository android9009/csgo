#ifndef FBL_MENU_BUILDER_H
#define FBL_MENU_BUILDER_H

// ---------------------------------------------------------------------------
//  Мини-конструктор меню NL: табы/группы/чекбоксы и свои подписи.
//
//  Свои подписи рисуются через хук резолвера локализации (0x41B969A0):
//  он спрашивает текст по хешу, мы отдаём строку из своей таблицы, остальное
//  уходит в оригинал через трамплин. Строки держим <= 15 символов, чтобы
//  std::string жил в SSO и NL не освобождал нашу кучу.
//
//  Известные хеши NL (из его же списка фич): Legitbot 0x5E9E2857,
//  Ragebot 0x8E7D5B74, Anti Aim 0x0E8B7643, World 0xD793AD59,
//  Main 0xE317F7E4, Scripts 0xAFE47FA6, Configs 0x309390AB.
// ---------------------------------------------------------------------------

#include <cstdint>

namespace fbl
{
    namespace menu
    {
        bool install();          // трамплин + хук локализации; false = не вышло
        void shutdown();

        // Чем оказался узел: категория (дети — табы), таб (дети — группы)
        // или неизвестно (хеш найден сканом, а vtable не из этой сборки).
        enum class node_kind
        {
            unknown = 0,
            category,
            tab,
            group
        };

        uintptr_t sidebar();                       // корень сайдбара (0 = меню не готово)
        uintptr_t find_node(uint32_t hash);        // категория/таб по хешу NL

        // То же, но ещё и говорит, категорию нашли или таб. Нужно, чтобы
        // класть группы в таб, а не в категорию.
        uintptr_t find_node_ex(uint32_t hash, node_kind* kind);

        // vtable узла (первое поле). 0 = прочитать не удалось.
        uint32_t node_vtable(uintptr_t node);

        // От какого таба строить пробник для value_offset(). Нужно, когда таб
        // не создавали мы (нашли готовый Legitbot) — иначе add_tab не звали
        // и клики в наших чекбоксах прочитать нечем.
        void set_probe_parent(uintptr_t tab);

        bool rename_node(uintptr_t node, const char* label);  // подменить подпись
        void clear_children(uintptr_t node);                  // убрать содержимое

        uintptr_t add_category(const char* label);
        uintptr_t add_tab(uintptr_t category, const char* icon, const char* label);
        uintptr_t add_group(uintptr_t tab, const char* label);
        uintptr_t add_checkbox(uintptr_t group, const char* label, bool on);

        // Байт значения внутри виджета: 0 = определить не удалось.
        uint32_t value_offset();

        bool checkbox_get(uintptr_t widget, bool fallback);
        bool checkbox_set(uintptr_t widget, bool on);

        // Хеш, под которым зарегистрирована наша подпись (0 = не вышло).
        uint32_t label_hash(const char* label);

        // Таблица, снятая с живой локализации NL: hash -> текст. Нужна, чтобы
        // находить узлы по подписи ("Legitbot"), а не по зашитому хешу: он
        // свой у каждой сборки NL.
        uint32_t    hash_for_text(const char* needle);      // 0 = не нашли
        const char* text_for_hash(uint32_t hash);           // "" = не знаем

        // Выгрузить дерево сайдбара в лог: категории/табы с хешами и
        // подписями. Вызывается, когда узел не нашёлся, — по логу видно,
        // что реально в этой сборке.
        void dump_tree();

        constexpr uint32_t kHashLegitbot = 0x5E9E2857u;
        constexpr uint32_t kHashRagebot  = 0x8E7D5B74u;
        constexpr uint32_t kHashMain     = 0xE317F7E4u;

        // vtable'ы узлов NL (первое поле узла) — по ним и узнаём, что перед нами.
        constexpr uint32_t kVtableCategory = 0x42063124u;
        constexpr uint32_t kVtableTab      = 0x4205FC44u;
        constexpr uint32_t kVtableGroup    = 0x420620F4u;
        constexpr uint32_t kVtableCheckbox = 0x4206B564u;
    }
}

#endif // FBL_MENU_BUILDER_H
