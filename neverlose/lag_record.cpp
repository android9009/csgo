#include "lag_record.h"
#include "femboylose_config.h"
#include "fbl_util.h"
#include "fbl_settings.h"

#include <Windows.h>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

// ---------------------------------------------------------------------------
//  Всё, что ниже, — наши собственные решения, а не перенос логики NL.
//  Офсеты зафиксированы static_assert'ами, адреса резолвятся в рантайме по
//  сигнатурам, любое чтение — через проверку региона, любая запись — с
//  сохранением оригинальных байт.
// ---------------------------------------------------------------------------

namespace
{
    constexpr uintptr_t kImageSize     = 0x3501000;  // nl.bin 1:1 в память
    constexpr uintptr_t kEntityStride  = 0x10940;
    constexpr int       kMaxEntity     = 64;
    constexpr int       kMaxRecords    = 16;         // сколько смотрим на игрока

    // record_flags (наши имена, значения взяты из наблюдаемого поведения)
    constexpr int32_t RF_VALID       = 0x001;
    constexpr int32_t RF_BREAK_LC    = 0x004;
    constexpr int32_t RF_TELEPORT    = 0x008;
    constexpr int32_t RF_TICK_EXPIRE = 0x010;
    constexpr int32_t RF_RESOLVED    = 0x020;
    constexpr int32_t RF_DORMANT     = 0x800;

    constexpr BYTE WILD = 0xCC;

#pragma pack(push, 1)
    struct nl_lag_record
    {
        float   origin[3];        // 0x000
        float   velocity[3];      // 0x00C
        float   abs_velocity[3];  // 0x018
        float   simulation_time;  // 0x024
        float   mins[3];          // 0x028
        float   maxs_x;           // 0x034
        float   maxs_y;           // 0x038
        float   aim_yaw_max;      // 0x03C
        int32_t choked_ticks;     // 0x040
        uint8_t pad_44[0x18];     // 0x044
        float   desync_weight;    // 0x05C
        uint8_t pad_60[4];        // 0x060
        float   eye_pitch;        // 0x064
        float   abs_yaw;          // 0x068
        float   body_yaw;         // 0x06C
        float   view_offset[3];   // 0x070
        float   origin_prev_x;    // 0x07C
        float   origin_prev_y;    // 0x080
        int32_t server_tick;      // 0x084
        uint8_t pad_88[12];       // 0x088
        float   lagcomp_simtime;  // 0x094
        float   duck_amount;      // 0x098
        uint8_t pad_9c[4];        // 0x09C
        float   maxs_z;           // 0x0A0
        int32_t lagcomp_valid;    // 0x0A4
        uint8_t pad_a8[4];        // 0x0A8
        int32_t extrap_cleared;   // 0x0AC
        int32_t record_flags;     // 0x0B0
        uint8_t pad_b4[4];        // 0x0B4
        uint8_t anim[0x40];       // 0x0B8 (matrix center/left/right)
    };

    struct nl_lag_ring
    {
        void*           unknown;  // 0x00
        nl_lag_record** records;  // 0x04
        int32_t         capacity; // 0x08
        int32_t         head;     // 0x0C
        int32_t         count;    // 0x10
    };
#pragma pack(pop)

    static_assert(offsetof(nl_lag_record, simulation_time) == 0x024, "layout");
    static_assert(offsetof(nl_lag_record, choked_ticks)    == 0x040, "layout");
    static_assert(offsetof(nl_lag_record, server_tick)     == 0x084, "layout");
    static_assert(offsetof(nl_lag_record, lagcomp_simtime) == 0x094, "layout");
    static_assert(offsetof(nl_lag_record, duck_amount)     == 0x098, "layout");
    static_assert(offsetof(nl_lag_record, lagcomp_valid)   == 0x0A4, "layout");
    static_assert(offsetof(nl_lag_record, record_flags)    == 0x0B0, "layout");
    static_assert(sizeof(nl_lag_record) == 0x0F8, "layout");
#if defined(_M_IX86) || defined(__i386__)
    // Только для 32-битной цели: в x64 указатели другие, там этот модуль не собирается.
    static_assert(offsetof(nl_lag_ring, records)  == 0x04, "layout");
    static_assert(offsetof(nl_lag_ring, capacity) == 0x08, "layout");
    static_assert(offsetof(nl_lag_ring, head)     == 0x0C, "layout");
    static_assert(offsetof(nl_lag_ring, count)    == 0x10, "layout");
    static_assert(sizeof(nl_lag_ring) == 0x14, "layout");
#endif

    uintptr_t g_base            = 0;
    uint32_t* g_server_tick     = nullptr;
    void**    g_ring_table_slot = nullptr;
    HANDLE    g_thread          = nullptr;
    volatile LONG g_stop        = 0;
    volatile LONG g_tick_count  = 0;

    lag_entity_snapshot g_snap[kMaxEntity + 1];
    nl_lag_record*      g_chosen[kMaxEntity + 1];
    nl_lag_record*      g_chosen_prev[kMaxEntity + 1];

    using fbl::logf;

    // ---- steering: что отдаём NL вместо забракованной записи ----
    void*         g_ring_records[kMaxEntity + 1] = { 0 };
    int           g_ring_capacity[kMaxEntity + 1] = { 0 };
    const void*   g_eval_ptr[kMaxEntity + 1][kMaxRecords] = { { 0 } };
    const char*   g_eval_reject[kMaxEntity + 1][kMaxRecords] = { { 0 } };
    int32_t       g_eval_tick[kMaxEntity + 1][kMaxRecords] = { { 0 } };

    uintptr_t     g_steer_site = 0;
    uintptr_t     g_steer_cave_addr = 0;   // 0 = своя пещера; в тестах подменяется
    uint8_t       g_steer_orig[8] = { 0 };
    volatile LONG g_steer_hits = 0;

    // Кэш последнего проверенного региона: записи лежат кучно, поэтому
    // VirtualQuery на каждый указатель на каждом тике — лишние сисколлы.
    struct region_cache
    {
        uintptr_t start;
        uintptr_t end;
        bool      valid;
    };

    region_cache g_region = { 0, 0, false };

    void region_cache_reset()
    {
        g_region.valid = false;
    }

    bool readable(const void* ptr, size_t size)
    {
        if (!ptr)
            return false;

        const uintptr_t start = reinterpret_cast<uintptr_t>(ptr);
        const uintptr_t stop  = start + size;

        if (g_region.valid && start >= g_region.start && stop <= g_region.end)
            return true;

        MEMORY_BASIC_INFORMATION mbi = { 0 };
        if (!VirtualQuery(ptr, &mbi, sizeof(mbi)))
            return false;

        if (mbi.State != MEM_COMMIT)
            return false;

        if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))
            return false;

        const uintptr_t end = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;

        g_region.start = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
        g_region.end   = end;
        g_region.valid = true;

        return stop <= end;
    }

    // Скан внутри образа NL (fbl::scan с wildcard 0xCC).
    uintptr_t scan(const BYTE* pattern, size_t len)
    {
        if (!g_base || len > kImageSize)
            return 0;

        return fbl::scan(g_base + 0x1000, kImageSize - 0x1000, pattern, len);
    }

    nl_lag_ring* ring_for(int index)
    {
        if (index <= 0 || index > kMaxEntity || !g_ring_table_slot)
            return nullptr;

        void* table = *g_ring_table_slot;
        if (!table)
            return nullptr;

        auto* ring = reinterpret_cast<nl_lag_ring*>(
            reinterpret_cast<uint8_t*>(table) + static_cast<uintptr_t>(index) * kEntityStride);

        if (!readable(ring, sizeof(nl_lag_ring)))
            return nullptr;

        if (ring->capacity <= 0 || ring->capacity > 0x1000)
            return nullptr;

        if ((ring->capacity & (ring->capacity - 1)) != 0)   // степень двойки
            return nullptr;

        if (ring->count < 0 || ring->count > ring->capacity)
            return nullptr;

        if (!readable(ring->records, static_cast<size_t>(ring->capacity) * sizeof(void*)))
            return nullptr;

        return ring;
    }

    float vec2_len(float x, float y)
    {
        return static_cast<float>(sqrt(static_cast<double>(x) * x + static_cast<double>(y) * y));
    }

    // --------------------------- валидация ---------------------------------

    // Возвращает nullptr, если запись годная, иначе строку-причину.
    const char* evaluate(const nl_lag_record* rec, const nl_lag_record* older,
                         uint32_t server_tick, int age_limit, lag_record_info& out)
    {
        if (!readable(rec, sizeof(nl_lag_record)))
            return "unreadable";

        const int32_t flags = rec->record_flags;

        if (flags & RF_DORMANT)
            return "dormant";

        if (flags & RF_TELEPORT)
            return "teleport-flag";

        if (flags & RF_TICK_EXPIRE)
            return "tick-expire";

        if (!rec->lagcomp_valid)
            return "lagcomp-invalid";

        if (server_tick)
        {
            const int32_t age = static_cast<int32_t>(server_tick) - rec->server_tick;

            if (age < -2)
                return "tick-in-future";

            if (age > age_limit)
                return "too-old";
        }

        // origin / velocity должны сходиться с прошлой позицией.
        if (older && readable(older, sizeof(nl_lag_record)))
        {
            const float dx = rec->origin[0] - older->origin[0];
            const float dy = rec->origin[1] - older->origin[1];
            const float moved = vec2_len(dx, dy);

            float speed = vec2_len(rec->velocity[0], rec->velocity[1]);
            if (speed < 0.0f)
                speed = 0.0f;

            const float allowed = speed * (1.0f / 64.0f) * 3.0f + 24.0f;
            if (moved > allowed && moved > 96.0f)
                return "position-jump";

            // скачок duck = смена хитбоксов
            const float duck_delta = rec->duck_amount - older->duck_amount;
            if (duck_delta > 0.30f || duck_delta < -0.30f)
                return "duck-jump";

            // simtime должен убывать с возрастом
            if (rec->simulation_time < older->simulation_time - 0.001f)
                return "simtime-order";
        }

        out.address        = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(rec));
        out.flags          = flags;
        out.sim_time       = rec->simulation_time;
        out.lagcomp_simtime= rec->lagcomp_simtime;
        out.velocity_2d    = vec2_len(rec->velocity[0], rec->velocity[1]);
        out.duck           = rec->duck_amount;
        out.lagcomp_valid  = rec->lagcomp_valid;
        out.sim_delta      = 0.0f;
        out.age_ticks      = server_tick ? static_cast<int32_t>(server_tick) - rec->server_tick : 0;
        out.reject         = nullptr;
        return nullptr;
    }

    // ------------------------- собственный выбор ---------------------------

    void evaluate_entity(int index)
    {
        if (index < 0 || index > kMaxEntity)
            return;

        lag_entity_snapshot& snap = g_snap[index];
        snap.index        = index;
        snap.count        = 0;
        snap.valid        = 0;
        snap.chosen       = -1;
        snap.fallback_used= false;
        g_chosen[index]   = nullptr;

        nl_lag_ring* ring = ring_for(index);
        if (!ring || ring->count <= 0)
        {
            g_ring_records[index] = nullptr;
            return;
        }

        g_ring_records[index]  = ring->records;
        g_ring_capacity[index] = ring->capacity;

        const uint32_t server_tick = g_server_tick ? static_cast<uint32_t>(*g_server_tick) : 0;
        const int limit = fbl::get().lag_max_ticks;

        // Семантику head (write-index или oldest-index) не гадаем: смотрим все
        // слоты кольца и сами оставляем kMaxRecords самых свежих по server_tick.
        nl_lag_record* list[kMaxRecords] = { 0 };
        int total = 0;

        const int slots = (ring->capacity < 256) ? ring->capacity : 256;

        for (int i = 0; i < slots; ++i)
        {
            nl_lag_record* rec = ring->records[i];

            if (!readable(rec, sizeof(nl_lag_record)))
                continue;

            if (rec->server_tick <= 0 || rec->server_tick > 0x7FFFFFF)
                continue;

            if (total < kMaxRecords)
            {
                list[total++] = rec;
                continue;
            }

            // Место кончилось — выкидываем самую старую из уже собранных.
            int oldest = 0;
            for (int j = 1; j < total; ++j)
            {
                if (list[j]->server_tick < list[oldest]->server_tick)
                    oldest = j;
            }

            if (rec->server_tick > list[oldest]->server_tick)
                list[oldest] = rec;
        }

        // Сортируем сами по server_tick (не полагаемся на порядок в ринге).
        for (int i = 1; i < total; ++i)
        {
            nl_lag_record* key = list[i];
            int j = i - 1;
            while (j >= 0 && list[j]->server_tick < key->server_tick)
            {
                list[j + 1] = list[j];
                --j;
            }
            list[j + 1] = key;
        }

        snap.count = total;

        int best = -1;
        for (int i = 0; i < total; ++i)
        {
            lag_record_info info = { 0 };
            nl_lag_record* older = (i + 1 < total) ? list[i + 1] : nullptr;
            const char* reject = evaluate(list[i], older, server_tick, limit, info);

            if (reject)
            {
                info.address   = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(list[i]));
                info.age_ticks = server_tick ? static_cast<int32_t>(server_tick) - list[i]->server_tick : 0;
                info.reject    = reject;
            }

            if (i < 16)
                snap.records[i] = info;

            if (i < kMaxRecords)
            {
                g_eval_ptr[index][i]    = list[i];
                g_eval_reject[index][i] = reject;
                g_eval_tick[index][i]   = list[i]->server_tick;
            }

            if (!reject)
            {
                ++snap.valid;

                if (best < 0)
                    best = i;
            }
        }

        if (best >= 0)
        {
            // Гистерезис: если прошлая запись ещё жива и отличается от свежей
            // не больше чем на тик — не дёргаем выбор между тиками.
            nl_lag_record* prev = g_chosen_prev[index];
            int keep = -1;

            if (prev)
            {
                for (int i = 0; i < total; ++i)
                {
                    if (list[i] == prev && snap.records[i].reject == nullptr)
                    {
                        keep = i;
                        break;
                    }
                }
            }

            int pick = best;
            if (keep >= 0)
            {
                const int age_new  = snap.records[best].age_ticks;
                const int age_keep = snap.records[keep].age_ticks;
                if (keep > best && age_keep - age_new <= 1)
                    pick = keep;
            }

            snap.chosen          = pick;
            g_chosen[index]      = list[pick];
            g_chosen_prev[index] = list[pick];
            return;
        }

        // Кастомный fallback.
        g_chosen_prev[index] = nullptr;

        switch (static_cast<lag_fallback>(fbl::get().lag_fallback))
        {
        case lag_fallback::newest:
            if (total > 0)
            {
                snap.fallback_used = true;
                snap.chosen        = 0;
                g_chosen[index]    = list[0];
            }
            break;

        case lag_fallback::none:
            snap.fallback_used = true;
            break;

        case lag_fallback::native:
        default:
            break;
        }
    }

    void dump_entity(int index)
    {
        const lag_entity_snapshot& snap = g_snap[index];
        if (snap.count <= 0)
            return;

        logf("[lag] ent %2d  records=%d valid=%d chosen=%d%s\n",
             index, snap.count, snap.valid, snap.chosen,
             snap.fallback_used ? " (fallback)" : "");

        for (int i = 0; i < snap.count && i < 16; ++i)
        {
            const lag_record_info& r = snap.records[i];
            if (!r.address)
                continue;

            logf("        [%d] rec=0x%08X age=%3d flags=0x%03X v2d=%6.1f duck=%.2f lc=%d sim=%.3f %s\n",
                 i, r.address, r.age_ticks, r.flags, r.velocity_2d, r.duck, r.lagcomp_valid,
                 r.sim_time, r.reject ? r.reject : "OK");
        }
    }

    // Со steering'ом снапшот должен быть свежим: NL успевает спросить запись
    // несколько раз за тик, поэтому 10 мс, иначе 100 мс.
    constexpr DWORD kPeriodMs = FBL_LAG_RECORD_STEER ? 10 : 100;
    constexpr LONG  kLogEvery = static_cast<LONG>(3000 / kPeriodMs);

    DWORD WINAPI worker(LPVOID)
    {
        for (;;)
        {
            if (InterlockedCompareExchange(&g_stop, 0, 0) != 0)
                break;

            lag_record_tick();
            Sleep(kPeriodMs);
        }

        return 0;
    }

    // ----------------------------- патчи -----------------------------------

    struct byte_patch
    {
        uintptr_t address;
        BYTE      expected[16];
        BYTE      replacement[16];
        size_t    size;
        BYTE      original[16];
        bool      applied;
        const char* name;
        int       kind;      // 0 = preserve, 1 = skip break distance
    };

    byte_patch g_patches[] =
    {
        // "preserve valid records": test eax,0x808 / jne +0F / inc ebx
        // снимаем условный переход -> валидные записи не выбрасываются.
        { 0, { 0xA9, 0x08, 0x08, 0x00, 0x00, 0x75, 0x0F, 0x43 },
             { 0xA9, 0x08, 0x08, 0x00, 0x00, 0x90, 0x90, 0x43 }, 8, { 0 }, false,
          "preserve-valid-records", 0 },

        // "skip break distance": call lagrecord_within_break_distance -> mov al,0
        { 0, { 0x49, 0x21, 0xD9, 0x8B, 0x0C, 0x88, 0xE8, WILD, WILD, WILD, WILD,
               0x84, 0xC0, 0x0F, 0x84 },
             { 0 }, 15, { 0 }, false, "skip-break-distance-1", 1 },

        { 0, { 0x48, 0x21, 0xD8, 0x8B, 0x0C, 0x81, 0xE8, WILD, WILD, WILD, WILD,
               0x84, 0xC0, 0x74 },
             { 0 }, 14, { 0 }, false, "skip-break-distance-2", 1 },
    };

    bool write_bytes(uintptr_t address, const BYTE* bytes, size_t size)
    {
        return fbl::write_bytes(address, bytes, size);
    }

    bool apply_one(byte_patch& patch, bool enabled)
    {
        if (!enabled)
            return false;

        // preserve-valid-records ищется по полному совпадению,
        // break-distance — по сигнатуре с wildcard'ами.
        uintptr_t site = 0;

        if (patch.size == 8)
            site = scan(patch.expected, 8);
        else
            site = scan(patch.expected, patch.size);

        if (!site)
        {
            logf("[lag] patch %s: signature not found\n", patch.name);
            return false;
        }

        // Для wildcard-патчей копируем реальные байты как «expected».
        memcpy(patch.expected, reinterpret_cast<const void*>(site), patch.size);

        if (patch.size > 8)
        {
            // заменяем только call-часть: call rel32 (5 байт) -> mov al,0; nop*3... nop*4
            patch.replacement[0] = 0xB0;
            patch.replacement[1] = 0x00;
            patch.replacement[2] = 0x90;
            patch.replacement[3] = 0x90;
            patch.replacement[4] = 0x90;
        }

        const size_t patch_size = (patch.size > 8) ? 5 : patch.size;

        patch.address = site + ((patch.size > 8) ? 6 : 0);
        memcpy(patch.original, reinterpret_cast<const void*>(patch.address), patch_size);

        if (!write_bytes(patch.address, patch.replacement, patch_size))
        {
            logf("[lag] patch %s: VirtualProtect failed\n", patch.name);
            return false;
        }

        patch.applied = true;
        logf("[lag] patch %s applied at 0x%08X\n", patch.name,
             static_cast<uint32_t>(patch.address));
        return true;
    }

    void revert_one(byte_patch& patch)
    {
        if (!patch.applied)
            return;

        write_bytes(patch.address, patch.original, (patch.size > 8) ? 5 : patch.size);
        patch.applied = false;
        logf("[lag] patch %s reverted\n", patch.name);
    }
}


// ---------------------------------------------------------------------------
//  Steering: вызывается из пещеры в момент, когда NL загружает очередную
//  запись из кольца (`mov eax,[edi+eax*4]`). base = records, index = номер.
//  Если эта запись нами забракована — отдаём свою безопасную.
//  Возврат nullptr = «оставь как есть» (пещера сама сделает оригинальный load).
// ---------------------------------------------------------------------------
extern "C" uintptr_t g_steer_resume;
uintptr_t g_steer_resume = 0;

extern "C" FBL_NOINLINE void* FBL_CDECL lag_steer_pick(void* base, int index)
{
    if (!base || index < 0)
        return nullptr;

    for (int e = 1; e <= kMaxEntity; ++e)
    {
        if (g_ring_records[e] != base)
            continue;

        if (index >= g_ring_capacity[e])
            return nullptr;

        void* rec = static_cast<void**>(base)[index];
        if (!rec)
            return nullptr;

        void* chosen = g_chosen[e];
        if (!chosen || chosen == rec)
            return nullptr;

        // Запись могла быть освобождена/переиспользована — читаем только
        // после проверки региона.
        if (!fbl::readable(rec, 0x88))
            return nullptr;

        const int32_t rec_tick = static_cast<nl_lag_record*>(rec)->server_tick;

        for (int i = 0; i < kMaxRecords; ++i)
        {
            // Запись могла быть переиспользована под новую — тогда сверяем тик.
            if (g_eval_ptr[e][i] != rec || g_eval_tick[e][i] != rec_tick)
                continue;

            if (g_eval_reject[e][i])
            {
                InterlockedIncrement(&g_steer_hits);
                return chosen;
            }

            return nullptr;   // запись годная — не мешаем
        }

        return nullptr;
    }

    return nullptr;
}

#if defined(_MSC_VER) && defined(_M_IX86)
extern "C" void lag_steer_cave();

// Вход: jmp с сайта (edi = records, eax = index). Выход: eax = запись,
// дальше повторяем `cmp byte [eax+0xA4],0` и уходим на оригинальное продолжение.
extern "C" __declspec(naked) void lag_steer_cave()
{
    __asm
    {
        pushad
        mov  eax, dword ptr [esp]          ; index (сохранённый eax)
        mov  edx, dword ptr [esp + 28]     ; records (сохранённый edi)
        push eax                           ; cdecl: аргументы справа налево
        push edx                           ; -> [esp+4] = base, [esp+8] = index
        call lag_steer_pick
        add  esp, 8
        test eax, eax
        jz   short cave_orig
        mov  dword ptr [esp], eax          ; подменяем сохранённый eax
        popad
        cmp  byte ptr [eax + 0A4h], 0
        jmp  dword ptr [g_steer_resume]
    cave_orig:
        popad
        mov  eax, dword ptr [edi + eax * 4]
        cmp  byte ptr [eax + 0A4h], 0
        jmp  dword ptr [g_steer_resume]
    }
}
#else
extern "C" void lag_steer_cave()
{
}
#endif

bool lag_record_steer_install()
{
    if (!FBL_LAG_RECORD_STEER || !g_base || g_steer_site)
        return false;

    // F6 81 ?? ?? ?? ?? 08 | F3 0F 10 0C 24 (5) | 0F 85 ?? ?? ?? ?? (6) |
    // 8B 04 87 | 80 B8 A4 00 00 00 00
    //
    // Внимание: `test byte [ecx+disp32], 8` — это 7 байт (F6 /0 + modrm 81 +
    // disp32 + imm8), поэтому mov eax,[edi+eax*4] начинается с +18, а не с +17.
    static const BYTE sig[] =
    {
        0xF6, 0x81, 0xB0, FBL_WILD, FBL_WILD, FBL_WILD, 0x08,
        0xF3, 0x0F, 0x10, 0x0C, 0x24,
        0x0F, 0x85, FBL_WILD, FBL_WILD, FBL_WILD, FBL_WILD,
        0x8B, 0x04, 0x87,
        0x80, 0xB8, 0xA4, 0x00, 0x00, 0x00, 0x00
    };

    const uintptr_t hit = fbl::scan_unique(g_base, kImageSize, sig, sizeof(sig));
    if (!hit)
    {
        logf("[lag] steer: rs signature not found or ambiguous\n");
        return false;
    }

    const uintptr_t site   = hit + 18;   // 8B 04 87 (7 + 5 + 6)
    const uintptr_t resume = site + 10;  // после mov (3) + cmp (7)

    static const BYTE expect[] = { 0x8B, 0x04, 0x87, 0x80, 0xB8, 0xA4, 0x00, 0x00, 0x00, 0x00 };
    if (memcmp(reinterpret_cast<const void*>(site), expect, sizeof(expect)) != 0)
    {
        logf("[lag] steer: site bytes mismatch at 0x%08X\n", static_cast<uint32_t>(site));
        return false;
    }

    g_steer_resume = resume;

    // Пещера вызывает lag_steer_pick из ассемблера — не даём линкеру его выкинуть.
    static volatile const void* keep_alive = reinterpret_cast<const void*>(&lag_steer_pick);
    (void)keep_alive;

    BYTE patch[5] = { 0 };

    const uintptr_t cave = g_steer_cave_addr ? g_steer_cave_addr
                                             : reinterpret_cast<uintptr_t>(&lag_steer_cave);

    if (!fbl::make_rel32(patch, 0xE9, site, cave))
    {
        logf("[lag] steer: cave out of rel32 range\n");
        return false;
    }

    memcpy(g_steer_orig, reinterpret_cast<const void*>(site), sizeof(patch));

    if (!fbl::write_bytes(site, patch, sizeof(patch)))
    {
        logf("[lag] steer: write failed\n");
        return false;
    }

    g_steer_site = site;
    logf("[lag] steer installed at 0x%08X (cave 0x%08X, resume 0x%08X)\n",
         static_cast<uint32_t>(site),
         static_cast<uint32_t>(cave),
         static_cast<uint32_t>(resume));
    return true;
}

void lag_record_steer_revert()
{
    if (!g_steer_site)
        return;

    if (fbl::write_bytes(g_steer_site, g_steer_orig, 5))
        logf("[lag] steer reverted\n");

    g_steer_site = 0;
}

int lag_record_steer_hits()
{
    return static_cast<int>(g_steer_hits);
}

// ------------------------------- public ------------------------------------

bool lag_record_init(void* image_base)
{
    if (!FBL_LAG_RECORD)
        return false;

    g_base = reinterpret_cast<uintptr_t>(image_base);
    if (!g_base)
        return false;

    // Таблица рингов: mov [esi+0B0h],eax; mov eax,[abs]; mov [esi+0ACh],eax
    static const BYTE ring_sig[] = {
        0x89, 0x86, 0xB0, 0x00, 0x00, 0x00,
        0xA1, WILD, WILD, WILD, WILD,
        0x89, 0x86, 0xAC, 0x00, 0x00, 0x00
    };

    if (const uintptr_t hit = scan(ring_sig, sizeof(ring_sig)))
    {
        const uint32_t slot = *reinterpret_cast<const uint32_t*>(hit + 7);
        if (readable(reinterpret_cast<const void*>(slot), sizeof(void*)))
            g_ring_table_slot = reinterpret_cast<void**>(slot);
    }

    // Серверный тик: mov eax,[abs]; sub eax,[edi+74h]
    static const BYTE tick_sig[] = {
        0xA1, WILD, WILD, WILD, WILD,
        0x2B, 0x47, 0x74
    };

    if (const uintptr_t hit = scan(tick_sig, sizeof(tick_sig)))
    {
        const uint32_t addr = *reinterpret_cast<const uint32_t*>(hit + 1);
        if (readable(reinterpret_cast<const void*>(addr), sizeof(uint32_t)))
            g_server_tick = reinterpret_cast<uint32_t*>(addr);
    }

    logf("[lag] init base=0x%08X ring_slot=%p server_tick=%p\n",
         static_cast<uint32_t>(g_base), static_cast<void*>(g_ring_table_slot),
         static_cast<void*>(g_server_tick));

    // Патчи не зависят от таблицы рингов — ставим их по настройкам.
    lag_record_apply_settings();

    if (!g_ring_table_slot)
    {
        logf("[lag] ring table unresolved: selection engine stays off, patches stay on\n");
        return false;
    }

    InterlockedExchange(&g_stop, 0);
    g_thread = CreateThread(nullptr, 0, worker, nullptr, 0, nullptr);
    return g_thread != nullptr;
}

void lag_record_apply_settings()
{
    const fbl::settings& cfg = fbl::get();

    // патчи: включено -> ставим, выключено -> снимаем
    for (auto& patch : g_patches)
    {
        const bool enabled = (patch.kind == 0) ? cfg.lag_preserve : cfg.lag_skip_break;

        if (enabled && !patch.applied && g_base)
            apply_one(patch, true);
        else if (!enabled && patch.applied)
            revert_one(patch);
    }

    if (cfg.lag_steer && g_base && !g_steer_site)
        lag_record_steer_install();
    else if (!cfg.lag_steer && g_steer_site)
        lag_record_steer_revert();
}

void lag_record_shutdown()
{
    if (g_thread)
    {
        InterlockedExchange(&g_stop, 1);
        WaitForSingleObject(g_thread, 1000);
        CloseHandle(g_thread);
        g_thread = nullptr;
    }

    lag_record_steer_revert();
    lag_record_patches_revert();

    fbl::log_close();
}

bool lag_record_patches_apply()
{
    const fbl::settings& cfg = fbl::get();

    bool ok = false;

    for (auto& patch : g_patches)
    {
        const bool enabled = (patch.kind == 0) ? cfg.lag_preserve : cfg.lag_skip_break;

        if (!enabled || patch.applied)
            continue;

        ok = apply_one(patch, true) || ok;
    }

    return ok;
}

void lag_record_patches_revert()
{
    for (auto& patch : g_patches)
        revert_one(patch);
}

void lag_record_tick()
{
    const fbl::settings& cfg = fbl::get();

    if (!g_ring_table_slot)
        return;

    if (!cfg.lag_engine && !cfg.lag_steer)
        return;

    InterlockedIncrement(&g_tick_count);
    region_cache_reset();

    for (int i = 1; i <= kMaxEntity; ++i)
        evaluate_entity(i);

    if (!FBL_LAG_RECORD_DEBUG)
        return;

    if ((g_tick_count % kLogEvery) != 0)   // ~ раз в 3 секунды
        return;

    logf("[lag] steer hits=%d\n", static_cast<int>(g_steer_hits));

    for (int i = 1; i <= kMaxEntity; ++i)
    {
        if (g_snap[i].count > 0)
            dump_entity(i);
    }
}

const lag_entity_snapshot* lag_record_snapshot(int entity_index)
{
    if (entity_index < 0 || entity_index > kMaxEntity)
        return nullptr;

    if (g_snap[entity_index].count <= 0)
        return nullptr;

    return &g_snap[entity_index];
}

const void* lag_record_chosen_ptr(int entity_index)
{
    if (entity_index < 0 || entity_index > kMaxEntity)
        return nullptr;

    return g_chosen[entity_index];
}

uint32_t lag_record_chosen(int entity_index)
{
    return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(lag_record_chosen_ptr(entity_index)));
}

void lag_record_dump()
{
    for (int i = 1; i <= kMaxEntity; ++i)
    {
        if (g_snap[i].count > 0)
            dump_entity(i);
    }

}
