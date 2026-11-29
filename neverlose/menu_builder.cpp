#include "menu_builder.h"
#include "menu_builder_detail.h"
#include "fbl_util.h"

#include <Windows.h>
#include <cstring>
#include <new>
#include <string>

using namespace fbl::menu::detail;

// Адреса конструкторов NL: на них ссылается __asm, поэтому имена должны быть
// без C++-манглинга (extern "C") и лежать в глобальной области.
extern "C" uintptr_t g_widget_ctor_fn;
extern "C" uintptr_t g_category_ctor_fn;
uintptr_t g_widget_ctor_fn   = 0x412E9ED0;
uintptr_t g_category_ctor_fn = 0x412E7A80;

namespace fbl
{
    namespace menu
    {
        namespace
        {
            // --- адреса NL (те же, что в его же списке фич/локализации) ---
            constexpr uintptr_t kLocalize       = 0x41B969A0;
            constexpr uintptr_t kVtCheckbox     = 0x4206B564;
            constexpr uintptr_t kVtGroup        = 0x420620F4;
            constexpr uintptr_t kVtTab          = 0x4205FC44;
            constexpr uintptr_t kVtCategory     = 0x42063124;
            constexpr uintptr_t kSidebarSlot    = 0x424F639C;

            constexpr uintptr_t kImageBase = 0x412A0000;
            constexpr uintptr_t kImageEnd  = 0x412A0000 + 0x3501000;

            // Контекст меню (см. docs §2.2): глобальный указатель на него и
            // смещение меню-layout внутри. Из контекста сайдбар ищем без скана
            // всей кучи — это в сотни раз дешевле и не морозит игру.
            constexpr uintptr_t kContextSlot   = 0x4252194C;
            constexpr uint32_t  kMenuLayoutOff = 0x1528;
            constexpr uintptr_t kLayoutWindow  = 0x20000;   // 128 КБ вокруг layout

            const uint8_t kLocalizePrologue[5] = { 0x57, 0x56, 0x89, 0xCE, 0x51 };

            struct label_entry
            {
                uint32_t hash;
                char     text[kMaxLabelLen + 1];
            };

            label_entry g_labels[kMaxLabels];
            int         g_label_count = 0;
            uint32_t    g_next_hash   = kLabelHashBase;

            uint8_t     g_localize_orig[5] = { 0 };
            void*       g_localize_tramp   = nullptr;
            bool        g_hooked           = false;

            bool in_image(uintptr_t ptr);   // определён ниже
            bool safe_read_u32(uintptr_t addr, uint32_t* out);   // определён ниже

            // Что это за узел — по vtable (первое поле узла).
            node_kind kind_of(uintptr_t node)
            {
                if (!node)
                    return node_kind::unknown;

                uint32_t vtable = 0;
                if (!safe_read_u32(node, &vtable))
                    return node_kind::unknown;

                switch (vtable)
                {
                case kVtCategory: return node_kind::category;
                case kVtTab:      return node_kind::tab;
                case kVtGroup:    return node_kind::group;
                default:          return node_kind::unknown;
                }
            }

            // Поиск подстроки без учёта регистра. Учитываем только ASCII:
            // кириллица в UTF-8 так не складывается, поэтому в needles
            // передаём сразу нужные варианты ("Легит" и "легит").
            inline int lower_ascii(int c)
            {
                return (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c;
            }

            inline bool strstr_ci(const char* hay, const char* needle)
            {
                if (!hay || !needle || !*needle)
                    return false;

                for (const char* p = hay; *p; ++p)
                {
                    const char* h = p;
                    const char* n = needle;

                    while (*h && *n && lower_ascii(static_cast<unsigned char>(*h)) ==
                                           lower_ascii(static_cast<unsigned char>(*n)))
                    {
                        ++h;
                        ++n;
                    }

                    if (!*n)
                        return true;
                }

                return false;
            }

            // ---------------- поиск дерева без зашитого слота ----------------
            //
            // У пользователя слот 0x424F639C оказался нулём, то есть в его
            // сборке сайдбар лежит в другом месте. Поэтому умеем искать корень
            // сами: проходим по данным образа, берём значения, похожие на
            // указатели живых узлов (vtable в образе + вменяемый вектор детей),
            // и проверяем, у кого среди детей есть известные категории.

            struct mem_region
            {
                uintptr_t base;
                uintptr_t end;
            };

            constexpr int kMaxRegions    = 384;
            constexpr int kMaxCandidates = 192;

            // Скан кучи дорогой (сотни МБ), поэтому полный проход — не чаще
            // раза в 20 с. Между проходами кеш живёт, а промах стоит дёшево.
            constexpr DWORD kHeavyScanMs = 20000;

            // Регион больше этого не сканируем: узлы меню — мелкие аллокации.
            constexpr uintptr_t kMaxScanRegion = 8 * 1024 * 1024;

            // Сколько всего байт разрешено прочитать за один проход.
            constexpr uintptr_t kMaxScanTotal  = 256ull * 1024 * 1024;

            DWORD g_last_parent_scan = 0;
            DWORD g_last_value_scan  = 0;

            mem_region g_regions[kMaxRegions];
            int        g_region_count = -1;

            uintptr_t  g_parents[kMaxCandidates];
            int        g_parent_count = -1;

            uintptr_t  g_scanned_root = 0;

            void collect_regions()
            {
                if (g_region_count >= 0)
                    return;

                g_region_count = 0;

                uintptr_t address = 0x10000;

                while (address < 0x7FFF0000u && g_region_count < kMaxRegions)
                {
                    MEMORY_BASIC_INFORMATION mbi{};

                    if (!VirtualQuery(reinterpret_cast<void*>(address), &mbi, sizeof(mbi)))
                        break;

                    const uintptr_t base = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
                    const uintptr_t size = mbi.RegionSize;

                    if (!size)
                        break;

                    // Только приватная куча: узлы меню живут там. MEM_IMAGE и
                    // MEM_MAPPED (образ NL, dll'ы, файловые маппинги) отсекаем —
                    // это десятки мегабайт, где узлов заведомо нет.
                    if (mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE &&
                        !(mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
                    {
                        g_regions[g_region_count].base = base;
                        g_regions[g_region_count].end  = base + size;
                        ++g_region_count;
                    }

                    address = base + size > address ? base + size : address + 0x1000;
                }
            }

            bool in_regions(uintptr_t ptr, size_t size)
            {
                collect_regions();

                if (!ptr || !size)
                    return false;

                for (int i = 0; i < g_region_count; ++i)
                {
                    if (ptr >= g_regions[i].base && ptr + size <= g_regions[i].end)
                        return true;
                }

                return false;
            }

            // Диапазон целиком закоммичен и читается. Проверяем через
            // VirtualQuery, а не по кешу регионов: кеш снимается один раз, а
            // игра за это время успевает отдать/забрать страницы — именно на
            // этом раньше и падало (лог обрывался посреди скана кучи).
            bool readable_range(uintptr_t addr, size_t size)
            {
                if (!addr || !size)
                    return false;

                uintptr_t cur  = addr;
                const uintptr_t last = addr + size;

                if (last < addr)          // переполнение
                    return false;

                while (cur < last)
                {
                    MEMORY_BASIC_INFORMATION mbi{};

                    if (!VirtualQuery(reinterpret_cast<void*>(cur), &mbi, sizeof(mbi)))
                        return false;

                    if (mbi.State != MEM_COMMIT)
                        return false;

                    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))
                        return false;

                    const uintptr_t end = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;

                    if (end <= cur)
                        return false;

                    cur = end;
                }

                return true;
            }

            bool looks_like_node(uintptr_t node)
            {
                if (!node || (node & 3))
                    return false;

                if (!readable_range(node, 0x94))
                    return false;

                uint32_t vtable = 0, begin = 0, end = 0, cap = 0;

                if (!safe_read_u32(node, &vtable) || !in_image(vtable))
                    return false;

                if (!safe_read_u32(node + 0x88, &begin) ||
                    !safe_read_u32(node + 0x8C, &end) ||
                    !safe_read_u32(node + 0x90, &cap))
                    return false;

                if (!begin || end < begin || cap < end)
                    return false;

                if (end - begin > 0x4000)
                    return false;

                return readable_range(begin, end - begin);
            }

            // Безопасное чтение uint32_t с защитой от AV.
            // Под MSVC — SEH, под g++ (для синтакс-проверки) — обычное чтение.
            inline bool safe_read_u32(uintptr_t addr, uint32_t* out)
            {
                if (!out)
                    return false;

#if defined(_MSC_VER)
                __try
                {
                    *out = *reinterpret_cast<const uint32_t*>(addr);
                    return true;
                }
                __except (EXCEPTION_EXECUTE_HANDLER)
                {
                    return false;
                }
#else
                *out = *reinterpret_cast<const uint32_t*>(addr);
                return true;
#endif
            }

            void build_parent_cache()
            {
                if (g_parent_count >= 0)
                    return;

                const DWORD now = GetTickCount();

                if (g_last_parent_scan && now - g_last_parent_scan < kHeavyScanMs)
                    return;   // недавно сканировали — ждём, не грузим игру

                g_last_parent_scan = now;

                g_parent_count = 0;
                collect_regions();

                fbl::logf("[menu] building parent cache: %d regions\n", g_region_count);

                // Общий бюджет прохода: даже если куча огромная, не читаем
                // больше kMaxScanTotal за один заход — иначе игра стоит.
                uintptr_t scanned = 0;

                // Узлы меню живут в куче — сканируем только writable регионы.
                // Образ (код) не содержит узлов: они создаются в рантайме в куче.
                for (int r = 0; r < g_region_count && g_parent_count < kMaxCandidates; ++r)
                {
                    const uintptr_t base = g_regions[r].base;
                    const uintptr_t end  = g_regions[r].end;

                    if (end - base > kMaxScanRegion)   // крупные регионы — не наш случай
                        continue;

                    if (scanned + (end - base) > kMaxScanTotal)
                    {
                        fbl::logf("[menu] скан: бюджет %u МБ исчерпан на регионе %d\n",
                                  static_cast<unsigned>(kMaxScanTotal / (1024 * 1024)), r);
                        break;
                    }

                    scanned += end - base;

                    // Только writable регионы — узлы меню не живут в read-only или execute-only памяти.
                    MEMORY_BASIC_INFORMATION mbi{};
                    if (!VirtualQuery(reinterpret_cast<void*>(base), &mbi, sizeof(mbi)))
                        continue;

#if defined(PAGE_READWRITE)
                    const unsigned long kWritable = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
#else
                    const unsigned long kWritable = 0x04 | 0x08 | 0x40 | 0x80;
#endif

                    if (!(mbi.Protect & kWritable))
                        continue;

                    fbl::logf("[menu] регион %d: 0x%08X-0x%08X (%u байт, writable)\n",
                              r, static_cast<unsigned>(base), static_cast<unsigned>(end - base),
                              static_cast<unsigned>(end - base));

                    for (uintptr_t p = (base + 3) & ~static_cast<uintptr_t>(3); p + 4 <= end; p += 4)
                    {
                        uint32_t candidate_raw = 0;
                        if (!safe_read_u32(p, &candidate_raw))
                            continue;

                        const uintptr_t candidate = candidate_raw;
                        // Узлы меню живут в куче, не в образе — не отсекаем
                        // по in_image, иначе кандидатов будет 0. looks_like_node
                        // уже проверяет, что vtable узла в образе.
                        if (!looks_like_node(candidate))
                            continue;

                        if (!vector_count(candidate))
                            continue;

                        bool known = false;
                        for (int i = 0; i < g_parent_count; ++i)
                        {
                            if (g_parents[i] == candidate)
                            {
                                known = true;
                                break;
                            }
                        }

                        if (known)
                            continue;

                        g_parents[g_parent_count++] = candidate;

                        fbl::logf("[menu] кандидат 0x%08X: vtable=0x%08X детей=%u\n",
                                  static_cast<unsigned>(candidate),
                                  static_cast<unsigned>(*reinterpret_cast<const uint32_t*>(candidate)),
                                  vector_count(candidate));
                    }
                }

                if (g_parent_count)
                    fbl::logf("[menu] скан памяти: узлов-кандидатов %d\n", g_parent_count);
                else
                    fbl::logf("[menu] скан памяти: кандидатов не найдено\n");
            }

            // Известные подписи категорий — по ним узнаём корень сайдбара.
            bool is_category_hash(uint32_t hash)
            {
                if (!hash)
                    return false;

                static const uint32_t kKnown[] = {
                    0x5E9E2857u, 0x8E7D5B74u, 0x0E8B7643u, 0xD793AD59u,   // старый набор
                    0xF1CCEBA1u, 0x7C681DACu, 0xC9B375F9u, 0x34F3FE29u,   // сборка пользователя
                    0x2A6346A7u, 0xB446B545u, 0x10A7356Du, 0xAC696FF3u,
                };

                for (uint32_t known : kKnown)
                {
                    if (known == hash)
                        return true;
                }

                for (const char* label : { "Aimbot", "Visuals", "Miscellaneous", "Players" })
                {
                    if (hash_for_text(label) == hash)
                        return true;
                }

                return false;
            }

            // Корень сайдбара без скана кучи: контекст меню -> layout ->
            // вектор категорий, в котором хотя бы две известные категории NL.
            // Возвращается "псевдо-корень" (адрес вектора - 0x88): дальше с ним
            // работают vector_push/vector_count/vector_at, а настоящий объект
            // узла для этого не нужен.
            uintptr_t g_ctx_root     = 0;
            DWORD     g_ctx_attempt  = 0;

            uintptr_t find_root_from_context()
            {
                if (g_ctx_root)
                    return g_ctx_root;

                const DWORD now = GetTickCount();

                if (g_ctx_attempt && now - g_ctx_attempt < 2000)
                    return 0;

                g_ctx_attempt = now;

                uintptr_t ctx = 0;
                if (!safe_read_u32(kContextSlot, &ctx) || !ctx || !readable_range(ctx, 0x10))
                    return 0;

                uintptr_t layout = 0;
                if (!safe_read_u32(ctx + kMenuLayoutOff, &layout) || !layout)
                    return 0;

                if (!readable_range(layout, 0x10))
                    return 0;

                MEMORY_BASIC_INFORMATION mbi{};
                if (!VirtualQuery(reinterpret_cast<void*>(layout), &mbi, sizeof(mbi)))
                    return 0;

                if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
                    return 0;

                uintptr_t start = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
                uintptr_t stop  = start + mbi.RegionSize;

                if (stop - start > kLayoutWindow)
                {
                    start = layout & ~static_cast<uintptr_t>(0xFFF);
                    stop  = start + kLayoutWindow;
                }

                for (uintptr_t p = (start + 3) & ~static_cast<uintptr_t>(3); p + 12 <= stop; p += 4)
                {
                    uint32_t begin = 0, end = 0, cap = 0;

                    if (!safe_read_u32(p, &begin) ||
                        !safe_read_u32(p + 4, &end) ||
                        !safe_read_u32(p + 8, &cap))
                        continue;

                    if (!begin || end <= begin || cap < end || ((end - begin) & 3))
                        continue;

                    const uint32_t count = (end - begin) / 4;

                    if (count < 2 || count > 32)
                        continue;

                    if (!readable_range(begin, end - begin))
                        continue;

                    int known = 0;

                    for (uint32_t i = 0; i < count && known < 2; ++i)
                    {
                        uint32_t child = 0, h1 = 0, h2 = 0;

                        if (!safe_read_u32(begin + i * 4, &child) || !child)
                            continue;

                        if (!safe_read_u32(child + 0x0C, &h1) || !safe_read_u32(child + 0x14, &h2))
                            continue;

                        if ((is_category_hash(h1) || is_category_hash(h2)) && looks_like_node(child))
                            ++known;
                    }

                    if (known < 2)
                        continue;

                    if (p < 0x88)
                        continue;

                    g_ctx_root = p - 0x88;

                    fbl::logf("[menu] сайдбар найден от контекста: вектор 0x%08X, "
                              "корень 0x%08X (%u категорий)\n",
                              static_cast<unsigned>(p), static_cast<unsigned>(g_ctx_root), count);
                    return g_ctx_root;
                }

                fbl::logf("[menu] от контекста сайдбар не нашёлся (ctx=0x%08X layout=0x%08X)\n",
                          static_cast<unsigned>(ctx), static_cast<unsigned>(layout));
                return 0;
            }

            // Узлы меню лежат в куче, а не в образе (скан образа дал 0
            // кандидатов), поэтому ищем сам хеш: у узла он лежит по +0x0C.
            // Нашли значение — значит узел начинается на 12 байт раньше.
            uintptr_t find_node_by_value(uint32_t hash)
            {
                if (!hash)
                    return 0;

                // Дорогой проход по всей куче. Раньше ограничение было "на
                // хеш" — а мы перебираем два хеша подряд, и лимит обходился:
                // получалось две полных вычитки памяти каждые 500 мс. Теперь
                // один общий троттлинг, как у build_parent_cache.
                const DWORD now = GetTickCount();

                if (g_last_value_scan && now - g_last_value_scan < kHeavyScanMs)
                    return 0;

                g_last_value_scan = now;

                collect_regions();

                fbl::logf("[menu] сканируем память на хеш 0x%08X (регионов %d)\n",
                          hash, g_region_count);

                for (int i = 0; i < g_region_count; ++i)
                {
                    const uintptr_t base = g_regions[i].base;
                    const uintptr_t end  = g_regions[i].end;

                    if (end - base > kMaxScanRegion)   // крупные регионы — не наш случай
                        continue;

                    // Узлы меню живут в куче — сканируем только writable регионы.
                    MEMORY_BASIC_INFORMATION mbi{};
                    if (!VirtualQuery(reinterpret_cast<void*>(base), &mbi, sizeof(mbi)))
                        continue;

#if defined(PAGE_READWRITE)
                    const unsigned long kWritable = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
#else
                    const unsigned long kWritable = 0x04 | 0x08 | 0x40 | 0x80;
#endif

                    if (!(mbi.Protect & kWritable))
                        continue;

                    fbl::logf("[menu] регион %d: 0x%08X-0x%08X (%u байт)\n",
                              i, static_cast<unsigned>(base), static_cast<unsigned>(end - base),
                              static_cast<unsigned>(end - base));

                    for (uintptr_t p = (base + 3) & ~static_cast<uintptr_t>(3); p + 4 <= end; p += 4)
                    {
                        uint32_t val = 0;
                        if (!safe_read_u32(p, &val))
                            continue;

                        if (val != hash)
                            continue;

                        if (p < 0x0C)
                            continue;

                        const uintptr_t node = p - 0x0C;

                        uint32_t vtable = 0;
                        if (!safe_read_u32(node, &vtable))
                            continue;

                        if (!looks_like_node(node))
                        {
                            fbl::logf("[menu] хеш 0x%08X по адресу 0x%08X, узел 0x%08X, но looks_like_node=false (vtable=0x%08X)\n",
                                      hash, static_cast<unsigned>(p), static_cast<unsigned>(node), vtable);
                            continue;
                        }

                        fbl::logf("[menu] узел с хешем 0x%08X найден в памяти: 0x%08X\n",
                                  hash, static_cast<unsigned>(node));
                        return node;
                    }
                }

                fbl::logf("[menu] хеш 0x%08X не найден в памяти (регионов %d)\n",
                          hash, g_region_count);
                return 0;
            }

            // Ищем любой узел с нужным хешем среди детей кандидатов.
            uintptr_t find_child_scan(uint32_t hash, uintptr_t* parent_out)
            {
                if (!hash)
                    return 0;

                build_parent_cache();

                fbl::logf("[menu] find_child_scan: хеш 0x%08X, кандидатов %d\n",
                          hash, g_parent_count);

                for (int i = 0; i < g_parent_count; ++i)
                {
                    const uintptr_t parent = g_parents[i];
                    const uint32_t children = vector_count(parent);

                    fbl::logf("[menu]   кандидат 0x%08X: детей %u\n",
                              static_cast<unsigned>(parent), children);

                    for (uint32_t j = 0; j < children; ++j)
                    {
                        const uintptr_t child = vector_at(parent, j);
                        if (!child || !readable_range(child, 0x94))
                            continue;

                        uint32_t h1 = 0, h2 = 0;
                        if (!safe_read_u32(child + 0x0C, &h1) || !safe_read_u32(child + 0x14, &h2))
                            continue;

                        if (h1 == hash || h2 == hash)
                        {
                            if (parent_out)
                                *parent_out = parent;

                            fbl::logf("[menu]   найден хеш 0x%08X у ребёнка 0x%08X (родитель 0x%08X)\n",
                                      hash, static_cast<unsigned>(child), static_cast<unsigned>(parent));
                            return child;
                        }
                    }
                }

                return 0;
            }

            uintptr_t find_root_scan()
            {
                if (g_scanned_root)
                    return g_scanned_root;

                build_parent_cache();

                for (int i = 0; i < g_parent_count; ++i)
                {
                    const uintptr_t parent = g_parents[i];
                    const uint32_t children = vector_count(parent);

                    int categories = 0;

                    for (uint32_t j = 0; j < children; ++j)
                    {
                        const uintptr_t child = vector_at(parent, j);
                        if (!child || !readable_range(child, 0x94))
                            continue;

                        uint32_t h1 = 0, h2 = 0;
                        if (!safe_read_u32(child + 0x0C, &h1) || !safe_read_u32(child + 0x14, &h2))
                            continue;

                        if (is_category_hash(h1) || is_category_hash(h2))
                            ++categories;
                    }

                    if (categories >= 2)
                    {
                        g_scanned_root = parent;
                        fbl::logf("[menu] сайдбар найден сканом: 0x%08X (категорий %d)\n",
                                  static_cast<unsigned>(parent), categories);
                        return parent;
                    }
                }

                // Меню могло ещё не создаться: сбрасываем кеш, чтобы следующий
                // заход построил его заново. Дорогой скан при этом ограничен
                // троттлингом в build_parent_cache (раз в kHeavyScanMs).
                g_parent_count = -1;
                return 0;
            }

            uintptr_t   g_last_tab         = 0;
            uint32_t    g_value_offset     = 0xFFFFFFFFu;

            // Что NL сам отдаёт на наши вопросы: hash -> текст. Собирается из
            // хука локализации, поэтому подписи и хеши всегда из этой сборки.
            struct l10n_entry
            {
                uint32_t hash;
                char     text[64];
            };

            constexpr int kMaxL10n = 1024;
            l10n_entry   g_l10n[kMaxL10n];
            int          g_l10n_count = 0;
            bool         g_l10n_full   = false;

            bool g_warned_slot = false;
            bool g_warned_vec  = false;

            void record_l10n(uint32_t hash, const void* out)
            {
                if (!hash)
                    return;

                if (g_l10n_count >= kMaxL10n)
                {
                    // Таблица заполнилась: дальше подписи не запоминаем, но
                    // хотя бы один раз говорим об этом в лог.
                    if (!g_l10n_full)
                    {
                        g_l10n_full = true;
                        fbl::logf("[l10n] таблица подписей заполнена (%d), новые не пишем\n",
                                  kMaxL10n);
                    }

                    return;
                }

                for (int i = 0; i < g_l10n_count; ++i)
                    if (g_l10n[i].hash == hash)
                        return;

                // NL держит строку в своём NLString (SSO 16 байт + длина +
                // capacity) — читаем ровно по длине, без указателей наугад.
                const auto* str = static_cast<const nl_string*>(out);
                if (!str || str->length == 0 || str->length > 48)
                    return;

                const char* text = str->length < 16 ? str->buf : str->heap;
                if (!text || !fbl::readable(const_cast<char*>(text), str->length))
                    return;

                l10n_entry& e = g_l10n[g_l10n_count++];
                e.hash = hash;

                size_t n = str->length;
                if (n > sizeof(e.text) - 1)
                    n = sizeof(e.text) - 1;

                memcpy(e.text, text, n);
                e.text[n] = 0;

                fbl::logf("[l10n] 0x%08X = %s\n", hash, e.text);
            }

            void* alloc_node(size_t size)
            {
                return HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size);
            }

            bool in_image(uintptr_t ptr)
            {
                return ptr >= kImageBase && ptr < kImageEnd;
            }

            const char* lookup(uint32_t hash)
            {
                for (int i = 0; i < g_label_count; ++i)
                {
                    if (g_labels[i].hash == hash)
                        return g_labels[i].text;
                }

                return nullptr;
            }

            uint32_t register_label(const char* text)
            {
                if (!text || !text[0])
                    return 0;

                if (const uint32_t existing = label_hash(text))
                    return existing;

                if (g_label_count >= kMaxLabels)
                    return 0;

                label_entry& e = g_labels[g_label_count++];
                e.hash = g_next_hash++;

                size_t n = strlen(text);
                if (n > kMaxLabelLen)
                    n = kMaxLabelLen;

                memcpy(e.text, text, n);
                e.text[n] = 0;
                return e.hash;
            }

            // ---------------- хук локализации ----------------

            using localize_fn = void* (FBL_THISCALL*)(void* self, void* out, uint32_t hash, int a3, int a4);

            void* FBL_FASTCALL hk_localize(void* self, void* /*edx*/, void* out, uint32_t hash,
                                         int a3, int a4)
            {
                if (const char* text = lookup(hash))
                {
                    // Строки <= 15 символов -> SSO, куча не задействуется.
                    new (out) std::string(text);
                    return out;
                }

                void* result =
                    reinterpret_cast<localize_fn>(g_localize_tramp)(self, out, hash, a3, a4);

                // Запоминаем, как NL называет свои узлы: по этой таблице потом
                // ищем Legitbot и остальное без зашитых хешей.
                record_l10n(hash, out);
                return result;
            }

            bool install_localize_hook()
            {
                auto* site = reinterpret_cast<uint8_t*>(kLocalize);

                if (site[0] == 0xE9)
                {
                    fbl::logf("[menu] localize already hooked, own labels disabled\n");
                    return false;
                }

                if (memcmp(site, kLocalizePrologue, sizeof(kLocalizePrologue)) != 0)
                {
                    fbl::logf("[menu] localize prologue mismatch, own labels disabled\n");
                    return false;
                }

                auto* tramp = static_cast<uint8_t*>(
                    VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));

                if (!tramp)
                    return false;

                // Трамплин: оригинальные 5 байт (все без относительных переходов) + jmp назад.
                memcpy(tramp, site, 5);
                tramp[5] = 0xE9;

                const int32_t back = static_cast<int32_t>((kLocalize + 5) -
                                                          (reinterpret_cast<uintptr_t>(tramp) + 10));
                memcpy(tramp + 6, &back, sizeof(back));
                FlushInstructionCache(GetCurrentProcess(), tramp, 10);

                memcpy(g_localize_orig, site, 5);

                uint8_t patch[5] = { 0xE9, 0, 0, 0, 0 };
                const int32_t rel = static_cast<int32_t>(
                    reinterpret_cast<uintptr_t>(&hk_localize) - (kLocalize + 5));
                memcpy(patch + 1, &rel, sizeof(rel));

                if (!fbl::write_bytes(kLocalize, patch, sizeof(patch)))
                {
                    VirtualFree(tramp, 0, MEM_RELEASE);
                    return false;
                }

                g_localize_tramp = tramp;
                g_hooked = true;
                fbl::logf("[menu] localize hooked, tramp=0x%08X\n",
                          static_cast<uint32_t>(reinterpret_cast<uintptr_t>(tramp)));
                return true;
            }

            // ---------------- создание узлов ----------------

            uintptr_t make_group(uintptr_t tab, uint32_t hash)
            {
                auto* buf = static_cast<uint8_t*>(alloc_node(0x200));
                if (!buf)
                    return 0;

                const uintptr_t group = reinterpret_cast<uintptr_t>(buf);

                *reinterpret_cast<uint32_t*>(group + 0x00) = static_cast<uint32_t>(kVtGroup);
                *reinterpret_cast<uint32_t*>(group + 0x08) = 1;
                *reinterpret_cast<uint32_t*>(group + 0x0C) = hash;
                *reinterpret_cast<uint32_t*>(group + 0x14) = hash;
                *reinterpret_cast<float*>(group + 0x54) = 1.0f;
                *reinterpret_cast<float*>(group + 0x58) = 1.0f;
                *reinterpret_cast<uint32_t*>(group + 0x5C) = static_cast<uint32_t>(tab);

                auto* children = static_cast<uint8_t*>(alloc_node(0x40));
                if (!children)
                    return 0;

                *reinterpret_cast<uint32_t*>(group + 0x88) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(children));
                *reinterpret_cast<uint32_t*>(group + 0x8C) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(children));
                *reinterpret_cast<uint32_t*>(group + 0x90) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(children) + 0x40);
                return group;
            }

            uintptr_t make_tab(uintptr_t category, uint32_t hash, const char* icon)
            {
                auto* buf = static_cast<uint8_t*>(alloc_node(0x200));
                if (!buf)
                    return 0;

                const uintptr_t tab = reinterpret_cast<uintptr_t>(buf);

                *reinterpret_cast<uint32_t*>(tab + 0x00) = static_cast<uint32_t>(kVtTab);
                *reinterpret_cast<uint32_t*>(tab + 0x08) = 1;
                *reinterpret_cast<uint32_t*>(tab + 0x0C) = hash;
                *reinterpret_cast<uint32_t*>(tab + 0x14) = hash;
                *reinterpret_cast<float*>(tab + 0x54) = 1.0f;
                *reinterpret_cast<float*>(tab + 0x58) = 1.0f;
                *reinterpret_cast<uint32_t*>(tab + 0x5C) = static_cast<uint32_t>(category);

                auto* children = static_cast<uint8_t*>(alloc_node(0x20));
                if (!children)
                    return 0;

                *reinterpret_cast<uint32_t*>(tab + 0x88) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(children));
                *reinterpret_cast<uint32_t*>(tab + 0x8C) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(children));
                *reinterpret_cast<uint32_t*>(tab + 0x90) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(children) + 0x20);

                if (icon && icon[0])
                {
                    auto* str = reinterpret_cast<nl_string*>(tab + 0xA8);
                    fill_label_string(str, icon);
                }

                return tab;
            }

#if defined(_MSC_VER) && defined(_M_IX86)
            // Мост к конструктору виджета NL: он __thiscall и ждёт готовый стек.
            __declspec(naked) uintptr_t FBL_STDCALL
            call_widget_ctor(uintptr_t /*this*/, uintptr_t /*parent*/, uint32_t /*hash*/,
                             uint32_t /*key*/, uint32_t /*value*/)
            {
                __asm
                {
                    push ebp
                    mov  ebp, esp
                    push edi
                    push esi
                    sub  esp, 60h
                    mov  edi, esp
                    xor  eax, eax
                    mov  ecx, 18h
                    rep  stosd
                    mov  eax, [ebp + 10h]
                    mov  [esp + 00h], eax        ; hash
                    mov  eax, [ebp + 0Ch]
                    mov  [esp + 04h], eax        ; parent
                    mov  eax, [ebp + 18h]
                    mov  [esp + 08h], al         ; value
                    mov  eax, [ebp + 14h]
                    mov  [esp + 0Ch], eax        ; key
                    mov  ecx, [ebp + 08h]        ; this (буфер)
                    mov  eax, dword ptr [g_widget_ctor_fn]
                    call eax
                    pop  esi
                    pop  edi
                    mov  esp, ebp
                    pop  ebp
                    ret  14h
                }
            }

            __declspec(naked) uintptr_t FBL_STDCALL
            call_category_ctor(uintptr_t /*buf*/, uint32_t /*flag*/)
            {
                __asm
                {
                    push ebp
                    mov  ebp, esp
                    mov  ecx, [ebp + 08h]
                    mov  eax, [ebp + 0Ch]
                    push eax
                    mov  eax, dword ptr [g_category_ctor_fn]
                    call eax
                    mov  esp, ebp
                    pop  ebp
                    ret  8
                }
            }
#else
            // Заглушки для сборки/тестов вне MSVC x86.
            uintptr_t FBL_STDCALL call_widget_ctor(uintptr_t, uintptr_t, uint32_t, uint32_t, uint32_t)
            {
                return 0;
            }

            uintptr_t FBL_STDCALL call_category_ctor(uintptr_t, uint32_t)
            {
                return 0;
            }
#endif

            uintptr_t make_checkbox(uintptr_t group, uint32_t hash, uint32_t key, bool on)
            {
                auto* buf = static_cast<uint8_t*>(alloc_node(0x100));
                if (!buf)
                    return 0;

                const uintptr_t widget = call_widget_ctor(reinterpret_cast<uintptr_t>(buf), group,
                                                          hash, key, on ? 1u : 0u);
                if (!widget)
                    return 0;

                *reinterpret_cast<uint32_t*>(widget) = static_cast<uint32_t>(kVtCheckbox);
                return widget;
            }

            uintptr_t make_category(uint32_t hash)
            {
                auto* buf = static_cast<uint8_t*>(alloc_node(0x2000));
                if (!buf)
                    return 0;

                const uintptr_t cat = call_category_ctor(reinterpret_cast<uintptr_t>(buf), 0);
                if (!cat)
                    return 0;

                auto* tabs = static_cast<uint8_t*>(alloc_node(0x20));
                if (!tabs)
                    return 0;

                *reinterpret_cast<uint32_t*>(cat + 0x00) = static_cast<uint32_t>(kVtCategory);
                *reinterpret_cast<uint32_t*>(cat + 0x08) = 1;
                *reinterpret_cast<uint32_t*>(cat + 0x0C) = hash;
                *reinterpret_cast<uint32_t*>(cat + 0x14) = hash;
                *reinterpret_cast<float*>(cat + 0x54) = 1.0f;
                *reinterpret_cast<uint32_t*>(cat + 0x88) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(tabs));
                *reinterpret_cast<uint32_t*>(cat + 0x8C) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(tabs));
                *reinterpret_cast<uint32_t*>(cat + 0x90) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(tabs) + 0x20);
                return cat;
            }
        }

        // ------------------------- публичное -------------------------

        bool install()
        {
            if (!fbl::readable(reinterpret_cast<void*>(kLocalize), 5))
                return false;

            if (!g_hooked)
                return install_localize_hook();

            return true;
        }

        void shutdown()
        {
            if (g_hooked)
            {
                fbl::write_bytes(kLocalize, g_localize_orig, 5);
                g_hooked = false;
            }

            if (g_localize_tramp)
            {
                VirtualFree(g_localize_tramp, 0, MEM_RELEASE);
                g_localize_tramp = nullptr;
            }
        }

        uint32_t label_hash(const char* label)
        {
            if (!label)
                return 0;

            for (int i = 0; i < g_label_count; ++i)
            {
                if (!strcmp(g_labels[i].text, label))
                    return g_labels[i].hash;
            }

            return 0;
        }

        uintptr_t sidebar()
        {
            // 0. Контекст меню -> layout -> вектор категорий. Без скана кучи:
            //    именно скан на сотни МБ морозил игру и валил процесс.
            if (const uintptr_t by_ctx = find_root_from_context())
                return by_ctx;

            // 1. Штатный слот. Если в этой сборке он пуст (видели ноль в логе
            //    пользователя) — не сдаёмся, а ищем корень сканом.
            if (!fbl::readable(reinterpret_cast<void*>(kSidebarSlot), 4))
            {
                if (!g_warned_slot)
                {
                    g_warned_slot = true;
                    fbl::logf("[menu] слот сайдбара 0x%08X недоступен для чтения, ищу сканом\n",
                              static_cast<unsigned>(kSidebarSlot));
                }

                return find_root_scan();
            }

            const uintptr_t slot = *reinterpret_cast<const uint32_t*>(kSidebarSlot);

            if (in_image(slot) && !(slot & 3) && fbl::readable(reinterpret_cast<void*>(slot), 0x94))
            {
                const uint32_t vtable = *reinterpret_cast<const uint32_t*>(slot);
                const node_vector v = read_vector(slot);

                if (in_image(vtable) && v.begin && v.end >= v.begin && v.cap >= v.end)
                    return slot;
            }

            if (!g_warned_slot)
            {
                g_warned_slot = true;
                fbl::logf("[menu] слот сайдбара 0x%08X пуст/не похож на узел, ищу сканом\n",
                          static_cast<unsigned>(slot));
            }

            return find_root_scan();
        }

        uint32_t hash_for_text(const char* needle)
        {
            if (!needle || !*needle)
                return 0;

            // Подпись ищем без учёта регистра: в разных сборках NL один и тот
            // же узел зовётся "Legitbot", "Legit Bot", "LEGITBOT".
            // Из всех совпадений берём самое короткое — оно ближе всего к
            // точному имени узла, а не к длинной фразе, где оно упомянуто.
            uint32_t best_hash = 0;
            size_t   best_len  = 0;
            const char* best_text = "";

            for (int i = 0; i < g_l10n_count; ++i)
            {
                if (!strstr_ci(g_l10n[i].text, needle))
                    continue;

                const size_t len = strlen(g_l10n[i].text);

                if (!best_hash || len < best_len)
                {
                    best_hash = g_l10n[i].hash;
                    best_len  = len;
                    best_text = g_l10n[i].text;
                }
            }

            if (best_hash)
                fbl::logf("[menu] подпись '%s' -> хеш 0x%08X (%s)\n",
                          needle, best_hash, best_text);

            return best_hash;
        }

        const char* text_for_hash(uint32_t hash)
        {
            for (int i = 0; i < g_l10n_count; ++i)
                if (g_l10n[i].hash == hash)
                    return g_l10n[i].text;

            // Известные хеши из шапки NL — на случай, пока локализация ещё
            // не спросила эти подписи.
            switch (hash)
            {
            case kHashLegitbot: return "Legitbot";
            case kHashRagebot:  return "Ragebot";
            case kHashMain:     return "Main";
            default:            return "";
            }
        }

        void dump_tree()
        {
            const uintptr_t root = sidebar();
            if (!root)
            {
                fbl::logf("[menu] dump: сайдбар недоступен, дампить нечего\n");
                return;
            }

            const uint32_t categories = vector_count(root);
            fbl::logf("[menu] dump: сайдбар 0x%08X, категорий %u\n",
                      static_cast<unsigned>(root), categories);

            for (uint32_t i = 0; i < categories; ++i)
            {
                const uintptr_t cat = vector_at(root, i);
                if (!cat)
                    continue;

                const uint32_t h1 = *reinterpret_cast<const uint32_t*>(cat + 0x0C);
                const uint32_t h2 = *reinterpret_cast<const uint32_t*>(cat + 0x14);

                fbl::logf("[menu]   категория 0x%08X: 0x%08X/0x%08X \"%s\"\n",
                          static_cast<unsigned>(cat), h1, h2, text_for_hash(h1));

                const uint32_t tabs = vector_count(cat);
                for (uint32_t j = 0; j < tabs; ++j)
                {
                    const uintptr_t tab = vector_at(cat, j);
                    if (!tab)
                        continue;

                    const uint32_t t1 = *reinterpret_cast<const uint32_t*>(tab + 0x0C);
                    const uint32_t t2 = *reinterpret_cast<const uint32_t*>(tab + 0x14);

                    fbl::logf("[menu]     таб 0x%08X: 0x%08X/0x%08X \"%s\"\n",
                              static_cast<unsigned>(tab), t1, t2, text_for_hash(t1));
                }
            }
        }

        uintptr_t find_node(uint32_t hash)
        {
            return find_node_ex(hash, nullptr);
        }

        uintptr_t find_node_ex(uint32_t hash, node_kind* kind)
        {
            if (kind)
                *kind = node_kind::unknown;

            if (!hash)
                return 0;

            fbl::logf("[menu] find_node entered: hash=0x%08X\n", hash);

            const uintptr_t root = sidebar();

            fbl::logf("[menu] find_node: sidebar=0x%08X\n", static_cast<unsigned>(root));

            if (root)
            {
                const uint32_t categories = vector_count(root);

                fbl::logf("[menu] find_node: root has %u categories\n", categories);

                for (uint32_t i = 0; i < categories; ++i)
                {
                    const uintptr_t cat = vector_at(root, i);
                    if (!cat || !fbl::readable(reinterpret_cast<void*>(cat), 0x94))
                        continue;

                    const uint32_t cat_hash = *reinterpret_cast<const uint32_t*>(cat + 0x0C);
                    const uint32_t cat_hash2 = *reinterpret_cast<const uint32_t*>(cat + 0x14);

                    if (cat_hash == hash || cat_hash2 == hash)
                    {
                        fbl::logf("[menu] find_node: found hash 0x%08X in category 0x%08X\n",
                                  hash, static_cast<unsigned>(cat));

                        if (kind)
                            *kind = node_kind::category;

                        return cat;
                    }

                    const uint32_t tabs = vector_count(cat);

                    for (uint32_t j = 0; j < tabs; ++j)
                    {
                        const uintptr_t tab = vector_at(cat, j);
                        if (!tab || !fbl::readable(reinterpret_cast<void*>(tab), 0x94))
                            continue;

                        const uint32_t h1 = *reinterpret_cast<const uint32_t*>(tab + 0x0C);
                        const uint32_t h2 = *reinterpret_cast<const uint32_t*>(tab + 0x14);

                        if (h1 == hash || h2 == hash)
                        {
                            fbl::logf("[menu] find_node: found hash 0x%08X in tab 0x%08X\n",
                                      hash, static_cast<unsigned>(tab));

                            if (kind)
                                *kind = node_kind::tab;

                            return tab;
                        }
                    }
                }
            }

            // Узлы меню живут в куче, а не в образе (скан образа дал 0
            // кандидатов), поэтому ищем сам хеш в памяти: узел начинается
            // на 0x0C раньше значения хеша (+0x0C).
            fbl::logf("[menu] find_node: calling find_node_by_value(0x%08X)\n", hash);
            if (const uintptr_t by_value = find_node_by_value(hash))
            {
                fbl::logf("[menu] find_node: find_node_by_value returned 0x%08X\n",
                          static_cast<unsigned>(by_value));

                if (kind)
                    *kind = kind_of(by_value);

                return by_value;
            }

            fbl::logf("[menu] find_node: find_node_by_value returned 0\n");

            // Корень мог быть не тем (или пустым) — ищем узел сканом по образу.
            uintptr_t parent = 0;
            const uintptr_t found = find_child_scan(hash, &parent);

            if (found)
            {
                if (!g_scanned_root && parent)
                    g_scanned_root = parent;

                fbl::logf("[menu] узел 0x%08X найден сканом под 0x%08X\n",
                          static_cast<unsigned>(found), static_cast<unsigned>(parent));

                if (kind)
                    *kind = kind_of(found);

                return found;
            }

            fbl::logf("[menu] find_node: hash 0x%08X not found, returning 0\n", hash);
            return 0;
        }

        bool rename_node(uintptr_t node, const char* label)
        {
            if (!node || !label)
                return false;

            const uint32_t hash = register_label(label);
            if (!hash)
                return false;

            *reinterpret_cast<uint32_t*>(node + 0x0C) = hash;
            *reinterpret_cast<uint32_t*>(node + 0x14) = hash;
            return true;
        }

        void clear_children(uintptr_t node)
        {
            if (!node)
                return;

            const node_vector v = read_vector(node);
            if (!v.begin)
                return;

            *reinterpret_cast<uint32_t*>(node + 0x8C) = static_cast<uint32_t>(v.begin);
        }

        uintptr_t add_category(const char* label)
        {
            const uintptr_t root = sidebar();
            const uint32_t hash = register_label(label);

            if (!root || !hash)
                return 0;

            const uintptr_t cat = make_category(hash);
            if (!cat)
                return 0;

            if (!vector_push(root, cat, -1, alloc_node))
                return 0;

            return cat;
        }

        uintptr_t add_tab(uintptr_t category, const char* icon, const char* label)
        {
            const uint32_t hash = register_label(label);

            if (!category || !hash)
                return 0;

            const uintptr_t tab = make_tab(category, hash, icon);
            if (!tab)
                return 0;

            if (!vector_push(category, tab, -1, alloc_node))
                return 0;

            g_last_tab = tab;
            return tab;
        }

        uintptr_t add_group(uintptr_t tab, const char* label)
        {
            const uint32_t hash = register_label(label);

            if (!tab || !hash)
                return 0;

            const uintptr_t group = make_group(tab, hash);
            if (!group)
                return 0;

            if (!vector_push(tab, group, -1, alloc_node))
                return 0;

            return group;
        }

        uintptr_t add_checkbox(uintptr_t group, const char* label, bool on)
        {
            const uint32_t hash = register_label(label);

            if (!group || !hash)
                return 0;

            static uint32_t s_key = 0x51ED0001u;
            return make_checkbox(group, hash, s_key++, on);
        }

        uint32_t value_offset()
        {
            // Удачный результат кешируем навсегда, неудачный — нет: первый
            // заход бывает до того, как меню доготовилось, и раньше провал
            // оставался на всю сессию (клики потом не читались вовсе).
            if (g_value_offset != 0xFFFFFFFFu && g_value_offset != 0)
                return g_value_offset;

            if (g_value_offset == 0)
            {
                static DWORD last_fail = 0;
                const DWORD now = GetTickCount();

                if (last_fail && now - last_fail < 3000)
                    return 0;

                last_fail = now;
            }

            uint32_t found = 0;

            // Пробная группа висит на нашем табе, но в вектор таба не попадает:
            // NL её не рисует, а parent у виджетов валидный.
            if (g_last_tab)
            {
                const uint32_t probe_hash = register_label("##probe");
                const uintptr_t group = make_group(g_last_tab, probe_hash ? probe_hash : 0x4B4CFFFFu);

                if (group)
                {
                    auto* on_buf  = static_cast<uint8_t*>(alloc_node(0x100));
                    auto* off_buf = static_cast<uint8_t*>(alloc_node(0x100));

                    if (on_buf && off_buf)
                    {
                        const uint32_t key = 0x51EDF00Du;
                        const uintptr_t on_w = call_widget_ctor(reinterpret_cast<uintptr_t>(on_buf),
                                                                group, 0x4B4CFFF1u, key, 1);
                        const uintptr_t off_w = call_widget_ctor(reinterpret_cast<uintptr_t>(off_buf),
                                                                 group, 0x4B4CFFF1u, key, 0);

                        if (on_w && off_w && (on_w == reinterpret_cast<uintptr_t>(on_buf)) &&
                            (off_w == reinterpret_cast<uintptr_t>(off_buf)))
                        {
                            found = pick_value_offset(on_buf, off_buf, 0x100);
                        }
                    }
                }
            }

            fbl::logf("[menu] checkbox value offset: %u%s\n", found,
                      found ? "" : " (не определён: клики не применяются)");

            g_value_offset = found;
            return found;
        }

        uint32_t node_vtable(uintptr_t node)
        {
            uint32_t tail = 0;
            return (node && safe_read_u32(node, &tail)) ? tail : 0;
        }

        void set_probe_parent(uintptr_t tab)
        {
            if (!tab || g_last_tab == tab)
                return;

            g_last_tab = tab;

            // Родитель сменился — старый пробник больше не показателен,
            // смещение пересчитаем на следующем обращении.
            g_value_offset = 0xFFFFFFFFu;
            fbl::logf("[menu] пробник value_offset привязан к табу 0x%08X\n",
                      static_cast<unsigned>(tab));
        }

        bool checkbox_get(uintptr_t widget, bool fallback)
        {
            const uint32_t offset = value_offset();

            if (!widget || !offset || !fbl::readable(reinterpret_cast<void*>(widget + offset), 1))
                return fallback;

            return *reinterpret_cast<const uint8_t*>(widget + offset) != 0;
        }

        bool checkbox_set(uintptr_t widget, bool on)
        {
            const uint32_t offset = value_offset();

            if (!widget || !offset || !fbl::readable(reinterpret_cast<void*>(widget + offset), 1))
                return false;

            *reinterpret_cast<uint8_t*>(widget + offset) = on ? 1 : 0;
            return true;
        }
    }
}
