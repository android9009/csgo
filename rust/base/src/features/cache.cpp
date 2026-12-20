#include "cache.h"
#include "world.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <thread>
#include <unordered_map>

#include "memory.h"
#include "log.h"
#include "offsets.h"
#include "resources.h"

namespace
{
    std::mutex publish_mtx;
    std::shared_ptr<const cache::snapshot> published{ std::make_shared<cache::snapshot>() };

    std::atomic<bool> running{ false };
    std::thread worker;

    constexpr std::size_t max_entities = 4096;
    constexpr int tick_ms = 16; // ~60 Гц: позиции игроков без видимого запаздывания

    // klass cache
    struct klass_cache_entry { std::string name; int category; };
    std::unordered_map<std::uint64_t, klass_cache_entry> g_klass_cache;
    std::uint64_t g_klass_cache_base = 0; // session reset

    int classify_klass(std::uint64_t klass, std::string& out_name)
    {
        if (!valid_addr(klass))
            return 4;

        auto it = g_klass_cache.find(klass);
        if (it != g_klass_cache.end())
        {
            out_name = it->second.name;
            return it->second.category;
        }

        const std::string name = rust::class_name_of(klass);
        int cat = 4;
        if (!name.empty())
        {
            if (name.find("Player") != std::string::npos || name.find("NPC") != std::string::npos)
                cat = 1;
            else if (name.find("OreResource") != std::string::npos)
                cat = 2;
            else if (name.find("Collectible") != std::string::npos)
                cat = 3;
            else if (name.find("Projectile") != std::string::npos)
                cat = 5; // снаряд — для thick (world)
        }

        g_klass_cache[klass] = { name, cat };
        out_name = name;
        return cat;
    }

    // entity cache
    std::uint64_t g_cached_buffer = 0;
    std::int32_t  g_cached_count = 0;
    int           g_resolve_fails = 0;

    void publish(std::shared_ptr<cache::snapshot> snap)
    {
        // логируем только СМЕНУ состояния (не каждый тик)
        static char last_status[200] = "";
        static bool was_ready = false;
        if (snap)
        {
            if (!snap->ready)
            {
                const char* st = snap->status.empty() ? "..." : snap->status.c_str();
                if (strcmp(last_status, st) != 0)
                {
                    strncpy(last_status, st, sizeof(last_status) - 1);
                    log::f("CACHE", "not ready: %s", st);
                }
            }
            else if (!was_ready)
            {
                log::f("CACHE", "READY: players=%d ores=%d rv=%s w2s=%d/%d",
                       (int)snap->players.size(), (int)snap->ores.size(),
                       snap->rv_diag.empty() ? "-" : snap->rv_diag.c_str(),
                       snap->w2s_hits, snap->w2s_total);
                last_status[0] = 0;
            }
            was_ready = snap->ready;
        }

        std::lock_guard lock(publish_mtx);
        published = std::move(snap);
    }

    // Диагностика resolve_entity_list: какое звено цепочки не прочиталось.
    // Ставится в snap->status при неудаче — по значению видно, где рвётся.
    char g_res_diag[200] = "resolve not run";

    bool resolve_entity_list(std::uint64_t statics, std::uint64_t& buffer, std::int32_t& count)
    {
        // myrust240 (обфускации сети нет — прямые указатели), layout проверен
        // по global-metadata/GameAssembly (fieldOffsets + типы полей):
        //   BaseNetworkable.clientEntities = statics+0x0    (1-й статик, EntityRealm)
        //   EntityRealm.entityList         = +0x10          (единственное поле)
        //   ListDictionary<u4,BaseNetworkable>: key2idx@+0x10 idx2key@+0x18
        //     keys@+0x20 vals@+0x28  (все class-ссылки, 8Б)
        //   BufferList.count i32@+0x10, buffer@+0x18 -> Il2CppArray data@+0x20
        //   vals = BaseNetworkable*[] (элементы-указатели), keys = u4[]
        const std::uint64_t realm = mem.read<std::uint64_t>(statics + 0x0);
        if (!valid_addr(realm))
        {
            std::snprintf(g_res_diag, sizeof(g_res_diag),
                          "FAIL realm@statics+0 (statics=%llx)=%llx",
                          static_cast<unsigned long long>(statics),
                          static_cast<unsigned long long>(realm));
            return false;
        }

        const std::uint64_t list = mem.read<std::uint64_t>(realm + 0x10);
        if (!valid_addr(list))
        {
            std::snprintf(g_res_diag, sizeof(g_res_diag),
                          "FAIL list@realm+10 (realm=%llx)=%llx",
                          static_cast<unsigned long long>(realm),
                          static_cast<unsigned long long>(list));
            return false;
        }

        for (const std::uint64_t bl : { 0x28ull, 0x20ull }) // vals, keys
        {
            const std::uint64_t container = mem.read<std::uint64_t>(list + bl);
            if (!valid_addr(container))
            {
                std::snprintf(g_res_diag, sizeof(g_res_diag),
                              "FAIL container@list+%llx (list=%llx)=%llx",
                              static_cast<unsigned long long>(bl),
                              static_cast<unsigned long long>(list),
                              static_cast<unsigned long long>(container));
                continue;
            }

            const std::int32_t n = mem.read<std::int32_t>(container + 0x10);
            if (n <= 0 || n > 20000)
            {
                std::snprintf(g_res_diag, sizeof(g_res_diag),
                              "FAIL n@bl+10 (bl=%llx)=%d",
                              static_cast<unsigned long long>(container), n);
                continue;
            }

            const std::uint64_t arr = mem.read<std::uint64_t>(container + 0x18);
            if (!valid_addr(arr))
            {
                std::snprintf(g_res_diag, sizeof(g_res_diag),
                              "FAIL arr@bl+18 (bl=%llx, n=%d)=%llx",
                              static_cast<unsigned long long>(container), n,
                              static_cast<unsigned long long>(arr));
                continue;
            }

            // Данные Il2CppArray ИНЛАЙНОВЫЕ (гибкий массив в конце объекта) —
            // указателя на data нет, читать arr+off как указатель нельзя (то
            // и было багом: за "указатель" брались два элемента-ключa).
            // Пробуем оба расклада: max_length@+0x10/data@+0x18 (без bounds)
            // и bounds@+0x10/max_length@+0x18/data@+0x20. Санити: maxlen>=n,
            // первый ненулевой элемент должен иметь валидный klass.
            std::uint64_t data = 0;
            for (const std::uint64_t data_off : { 0x18ull, 0x20ull })
            {
                const std::uint64_t maxlen = mem.read<std::uint64_t>(arr + data_off - 8);
                if (maxlen < static_cast<std::uint64_t>(n) || maxlen > 0x1000000ull)
                    continue;

                const std::uint64_t base = arr + data_off;
                std::uint64_t probe = 0;
                for (int i = 0; i < 8 && !probe; ++i)
                {
                    const std::uint64_t e = mem.read<std::uint64_t>(base + static_cast<std::uint64_t>(i) * 8);
                    if (!valid_addr(e))
                        continue;
                    const std::uint64_t e_klass = mem.read<std::uint64_t>(e);
                    if (!rust::class_name_of(e_klass).empty())
                        probe = e;
                }
                if (probe)
                {
                    data = base;
                    break;
                }
                std::snprintf(g_res_diag, sizeof(g_res_diag),
                              "FAIL probe bl=%llx arr=%llx off=%llx maxlen=%llx n=%d",
                              static_cast<unsigned long long>(bl),
                              static_cast<unsigned long long>(arr),
                              static_cast<unsigned long long>(data_off),
                              static_cast<unsigned long long>(maxlen), n);
            }

            if (!data)
                continue;

            std::snprintf(g_res_diag, sizeof(g_res_diag),
                          "OK bl=%llx n=%d data=%llx",
                          static_cast<unsigned long long>(bl), n,
                          static_cast<unsigned long long>(data));
            buffer = data;
            count = n;
            return true;
        }

        return false;
    }

    // classify klass

    bool plausible_world_pos(const rust::vector3& v);

    std::uint64_t g_pos_offset = 0;
    int g_pos_hits = 0;

    rust::vector3 read_position(std::uint64_t model, const rust::vector3* eye = nullptr)
    {
        if (!valid_addr(model))
            return {};

        if (g_pos_offset)
        {
            const rust::vector3 v = mem.read<rust::vector3>(model + g_pos_offset);
            if (v.sane() && plausible_world_pos(v))
                return v;

            // fallback scan
            for (const std::uint64_t candidate : off::pmodel::position_candidates)
            {
                if (candidate == g_pos_offset)
                    continue;
                const rust::vector3 cv = mem.read<rust::vector3>(model + candidate);
                if (cv.sane() && plausible_world_pos(cv))
                    return cv;
            }

            return {};
        }

        rust::vector3 best{};
        std::uint64_t best_off = 0;

        for (const std::uint64_t candidate : off::pmodel::position_candidates)
        {
            const rust::vector3 v = mem.read<rust::vector3>(model + candidate);
            if (!v.sane() || !plausible_world_pos(v))
                continue;

            if (eye)
            {
                const float dx = v.x - eye->x;
                const float dz = v.z - eye->z;
                const float dy = eye->y - v.y;
                const float xz = std::sqrt(dx * dx + dz * dz);

                if (xz < 2.0f && dy > 0.5f && dy < 2.5f)
                {
                    g_pos_offset = candidate;
                    g_pos_hits = 0;
                    return v;
                }
            }

            if (!best.sane())
            {
                best = v;
                best_off = candidate;
            }
        }

        return best;
    }

    rust::vector3 bone_pos(std::uint64_t model, int index)
    {
        if (!valid_addr(model))
            return {};

        const std::uint64_t arr = mem.read<std::uint64_t>(model + off::model::bone_transforms);
        if (!valid_addr(arr))
            return {};

        const std::int32_t count = mem.read<std::int32_t>(arr + off::model::bone_arr_count);
        if (index < 0 || index >= count || count > 512)
            return {};

        const std::uint64_t data = mem.read<std::uint64_t>(arr + off::model::bone_arr_data);
        if (!valid_addr(data))
            return {};

        const std::uint64_t xform = mem.read<std::uint64_t>(data + (std::uint64_t)index * 8);
        if (!valid_addr(xform))
            return {};

        const rust::vector3 p = mem.read<rust::vector3>(xform + 0x90);
        return p.sane() ? p : rust::vector3{};
    }

    bool plausible_world_pos(const rust::vector3& v)
    {
        if (!v.sane()) return false;
        if (std::fabs(v.x) > 6000.0f || std::fabs(v.z) > 6000.0f) return false;
        if (v.y < -300.0f || v.y > 800.0f) return false;
        return std::fabs(v.x) + std::fabs(v.z) > 20.0f;
    }

    std::uint64_t g_model_offset_ore = 0;
    std::uint64_t g_model_offset_collectible = 0;

    std::uint64_t& model_slot(int kind)
    {
        return kind == 1 ? g_model_offset_ore : g_model_offset_collectible;
    }

    std::uint64_t find_model(std::uint64_t entity, int kind)
    {
        std::uint64_t& slot = model_slot(kind);
        if (slot)
        {
            const std::uint64_t cached = mem.read<std::uint64_t>(entity + slot);
            return valid_addr(cached) ? cached : 0;
        }

        for (std::uint64_t candidate = 0x08; candidate < 0x600; candidate += 8)
        {
            const std::uint64_t model = mem.read<std::uint64_t>(entity + candidate);
            if (!valid_addr(model))
                continue;

            const std::uint64_t arr = mem.read<std::uint64_t>(model + off::model::bone_transforms);
            if (!valid_addr(arr))
                continue;

            const std::int32_t count = mem.read<std::int32_t>(arr + off::model::bone_arr_count);
            if (count <= 0 || count > 512)
                continue;

            const std::uint64_t data = mem.read<std::uint64_t>(arr + off::model::bone_arr_data);
            if (!valid_addr(data))
                continue;

            const std::uint64_t first = mem.read<std::uint64_t>(data);
            if (!valid_addr(first))
                continue;

            if (!mem.read<rust::vector3>(first + 0x90).sane())
                continue;

            slot = candidate;
            return model;
        }

        return 0;
    }

    rust::vector3 world_position(std::uint64_t entity, int kind)
    {

        const std::uint64_t handle = mem.read<std::uint64_t>(entity + 0x88);
        if (valid_addr(handle))
        {
            const std::uint64_t transform = mem.read<std::uint64_t>(handle);
            if (valid_addr(transform))
            {
                const rust::vector3 v = mem.read<rust::vector3>(transform + 0x90);
                if (plausible_world_pos(v))
                    return v;
            }
        }

        const rust::vector3 lerp = mem.read<rust::vector3>(entity + off::entity::position_lerp);
        if (plausible_world_pos(lerp))
            return lerp;

        const std::uint64_t model = find_model(entity, kind);
        if (model)
        {
            const rust::vector3 v = bone_pos(model, 0);
            if (v.sane())
                return v;
        }

        return {};
    }
    std::string read_string(std::uint64_t str)
    {
        if (!valid_addr(str))
            return {};
        const std::int32_t len = mem.read<std::int32_t>(str + 0x10);
        if (len <= 0 || len > 128)
            return {};
        wchar_t buf[129]{};
        const std::int32_t to_read = std::min(len, (std::int32_t)128);
        if (!mem.read_raw(str + 0x14, buf, (std::size_t)to_read * 2))
            return {};
        std::string out;
        out.reserve((std::size_t)to_read);
        for (std::int32_t i = 0; i < to_read; ++i)
        {
            if (!buf[i]) break;
            out.push_back(buf[i] < 0x80 ? (char)buf[i] : '?');
        }
        return out;
    }

    std::string collectible_item(std::uint64_t entity)
    {
        // myrust240: CollectibleEntity.itemList@+0x150 (List<ItemAmount>*),
        // _items@+0x10 -> arr.data@+0x20, ItemAmount.itemDef@+0x10,
        // ItemDefinition.shortname@+0x20
        const std::uint64_t list = mem.read<std::uint64_t>(entity + 0x150);
        if (!valid_addr(list))
            return {};
        const std::uint64_t items = mem.read<std::uint64_t>(list + 0x10);
        if (!valid_addr(items))
            return {};
        const std::uint64_t first = mem.read<std::uint64_t>(items + 0x20);
        if (!valid_addr(first))
            return {};
        const std::uint64_t def = mem.read<std::uint64_t>(first + 0x10);
        if (!valid_addr(def))
            return {};
        return read_string(mem.read<std::uint64_t>(def + 0x20));
    }

    // BasePlayer.currentTeam через il2cpp-поля (как vlone:GetOffset по имени),
    // без жёстких оффсетов: лезем в FieldInfo, калибруем по lifestate@0x204
    // (из нашего дампа), дальше читаем битмаску отряда. Работает только во
    // внутреннем (GameAssembly.dll в своём процессе) — внешний молча выключит.
    std::atomic<std::uint64_t> g_team_off{ 0 };

    void resolve_team_offset(std::uint64_t local)
    {
        if (g_team_off.load(std::memory_order_relaxed) != 0)
            return;

        const HMODULE ga = GetModuleHandleW(L"GameAssembly.dll");
        if (!ga || !valid_addr(local))
            return;

        using fn_class_get_field = void* (*)(void* klass, const char* name);
        using fn_class_get_parent = void* (*)(void* klass);
        const auto get_field = reinterpret_cast<fn_class_get_field>(
            GetProcAddress(ga, "il2cpp_class_get_field_from_name"));
        const auto get_parent = reinterpret_cast<fn_class_get_parent>(
            GetProcAddress(ga, "il2cpp_class_get_parent"));
        if (!get_field)
            return;

        void* klass = *reinterpret_cast<void**>(local); // Il2CppClass* игрока
        if (!valid_addr(reinterpret_cast<std::uint64_t>(klass)))
            return;

        auto find_field = [&](const char* name) -> std::uint32_t
        {
            void* k = klass;
            for (int depth = 0; k && depth < 32; ++depth)
            {
                // защита от битого родителя/зацикливания: неправильный
                // указчик не должен ронять поток кэша
                if (!valid_addr(reinterpret_cast<std::uint64_t>(k)))
                    return 0;
                if (void* f = get_field(k, name))
                {
                    if (!valid_addr(reinterpret_cast<std::uint64_t>(f)))
                        return 0;
                    return static_cast<std::uint32_t>(*reinterpret_cast<int*>(
                        static_cast<char*>(f) + 24)); // FieldInfo.offset@+24
                }
                k = get_parent ? get_parent(k) : nullptr;
            }
            return 0;
        };

        const std::uint32_t f_life = find_field("lifestate");
        if (!f_life)
            return; // метаданные не отвечают — лучше без тиммейтов, чем с мусором

        int adj = 0;
        if (f_life != off::combat::lifestate)
        {
            if (f_life - 16 == off::combat::lifestate)      adj = -16; // header включён
            else if (f_life + 16 == off::combat::lifestate) adj = +16;
            else return; // не калибруется по известному полю — выключаем
        }

        const std::uint32_t f_team = find_field("currentTeam");
        if (!f_team)
            return;

        auto plausible = [](std::uint64_t v)
        {
            return v <= 0xFFull && (v & (v + 1)) == 0; // 0,1,3,7,...,255
        };

        std::uint64_t toff = static_cast<std::uint64_t>(
            static_cast<std::int64_t>(f_team) + adj);
        if (!plausible(mem.read<std::uint64_t>(local + toff)))
        {
            const std::uint64_t alt = toff >= 16 ? toff - 16 : toff + 16;
            if (!plausible(mem.read<std::uint64_t>(local + alt)))
                return;
            toff = alt;
        }
        g_team_off.store(toff, std::memory_order_relaxed);
    }

    cache::entity build_entity(std::uint64_t address, std::uint64_t local,
                               const rust::vector3* eye, const std::string& cls)
    {
        cache::entity e;
        e.address = address;
        e.is_local = (address == local);
        // список NPC как в vlone (IsNPC) + подстрока "NPC" на всякий случай
        e.npc = cls.find("NPC") != std::string::npos
             || cls == "Scientist"
             || cls == "TunnelDweller" || cls == "UnderwaterDweller"
             || cls == "BanditGuard" || cls == "HTNPlayer"
             || cls == "HumanNPC" || cls == "GingerbreadNPC";

        // batch fields

        e.dead = mem.read<std::uint32_t>(address + off::combat::lifestate) != 0;
        e.flags = mem.read<std::uint64_t>(address + off::player::flags);
        e.sleeping = (e.flags & off::player_flags::sleeping) != 0;
        e.wounded  = (e.flags & off::player_flags::wounded) != 0;

        const std::uint64_t toff = g_team_off.load(std::memory_order_relaxed);
        e.team = toff ? mem.read<std::uint64_t>(address + toff) : 0;

        // skip dead
        if (e.dead)
        {
            e.health = 0.0f;
            e.max_health = 100.0f;
            return e;
        }

        e.health = mem.read<float>(address + off::combat::health);
        e.max_health = mem.read<float>(address + off::combat::max_health);

        const std::uint64_t name_ptr = mem.read<std::uint64_t>(address + off::player::display_name);
        e.name = rust::read_unity_string(name_ptr);

        e.model = mem.read<std::uint64_t>(address + off::player::model);

        e.head = bone_pos(e.model, off::bone::head);

        e.position = read_position(e.model, eye);
        if (!e.position.sane() && e.head.sane())
            e.position = rust::vector3{ e.head.x, e.head.y - 1.6f, e.head.z };
        if (!e.position.sane())
        {
            e.pelvis = bone_pos(e.model, off::bone::pelvis);
            if (e.pelvis.sane())
                e.position = e.pelvis;
        }
        if (!e.position.sane())
        {
            const rust::vector3 lerp = mem.read<rust::vector3>(address + off::entity::position_lerp);
            if (plausible_world_pos(lerp))
                e.position = lerp;
        }

        e.has_position = e.position.sane();

        return e;
    }

    // ---- аналитический view-projection (переписан целиком) ----
    // Путь1 (основной): натив Unity Camera +0x2FC = row-major view [R|t]
    // (строки0-2; низ нулевой либо [0,0,-1,0]); fov native +0x170;
    // позиция камеры = -R^T·t. Оффсеты подтверждены внешними релизами
    // оффсетов этой же эпохи Unity (view_matrix=0x2FC, position=0x444,
    // field_of_view=0x170 — «Unity native camera state»).
    // Путь2 (фолбэк): PlayerEyes.bodyRotation (кватернион, кандидаты
    // 0x44/0x50/0x18/0x6C) + eye (viewOffset 0x38/0x60/0x28 либо нативная
    // позиция +0x444). Сверка направления с PlayerInput.bodyAngles
    // (статически верифицирован) даёт флаг '!' в rv.
    // Результат собирается под layout menu::world_to_screen: строка0/1 —
    // x/y (с учётом fov), строка3 — глубина.

    void qrot(const float* q, const float* v, float* o)
    {
        // o = v + 2 * c x (c x v + w*v), c = q.xyz, w = q.w
        const float c[3] = { q[0], q[1], q[2] };
        const float t1[3] = { c[1] * v[2] - c[2] * v[1],
                              c[2] * v[0] - c[0] * v[2],
                              c[0] * v[1] - c[1] * v[0] };
        const float in[3] = { t1[0] + q[3] * v[0],
                              t1[1] + q[3] * v[1],
                              t1[2] + q[3] * v[2] };
        const float t2[3] = { c[1] * in[2] - c[2] * in[1],
                              c[2] * in[0] - c[0] * in[2],
                              c[0] * in[1] - c[1] * in[0] };
        o[0] = v[0] + 2.0f * t2[0];
        o[1] = v[1] + 2.0f * t2[1];
        o[2] = v[2] + 2.0f * t2[2];
    }

    float dnorm(float a)
    {
        while (a > 180.0f) a -= 360.0f;
        while (a < -180.0f) a += 360.0f;
        return a;
    }

    // Направление fwd согласовано с PlayerInput.bodyAngles? (знаки
    // pitch/yaw авто-варианты — конвенцию не знаем, ловим расхождение)
    bool input_matches(const rust::vector3& fwd, bool* present)
    {
        if (present)
            *present = false;
        const auto prev = cache::get();
        if (!prev || !valid_addr(prev->local))
            return true;
        const std::uint64_t input = mem.read<std::uint64_t>(prev->local + off::player::input);
        if (!valid_addr(input))
            return true;
        const float ip = mem.read<float>(input + off::input::pitch);
        const float iy = mem.read<float>(input + off::input::yaw);
        if (!std::isfinite(ip) || !std::isfinite(iy))
            return true;
        if (std::fabs(ip) < 0.01f && std::fabs(iy) < 0.01f)
            return true; // данных ещё нет — не флагируем
        if (present)
            *present = true;

        constexpr float kDeg = 180.0f / 3.14159265f;
        const float qp = std::asin(fwd.y < -1.0f ? -1.0f : fwd.y > 1.0f ? 1.0f : fwd.y) * kDeg;
        const float qy = std::atan2(fwd.x, fwd.z) * kDeg;
        for (const int sp : { 1, -1 })
            for (const int sy : { 1, -1 })
                if (std::fabs(dnorm(sp * qp - ip)) < 6.0f
                    && std::fabs(dnorm(sy * qy - iy)) < 6.0f)
                    return true;
        return false;
    }

    // Структурная проверка row-major view [R|t] (строки0-2) + разбор
    // Ортонормальность строк3x3, низ матрицы, |t| — общая проверка:
    // ортонормальность строк ⇔ столбцов, структура не различает
    // интерпретации — различает только eye-якорь (см. build_view).
    //  A (world→view): базис = строки3x3, campos = -R^T·t
    //  B (view→world): базис = столбцы3x3, campos = t
    bool view_parse(const float* v, rust::vector3 (&rows)[3], rust::vector3& posA,
                    rust::vector3 (&cols)[3], rust::vector3& posB)
    {
        const float r0[3] = { v[0], v[1], v[2] };
        const float r1[3] = { v[4], v[5], v[6] };
        const float r2[3] = { v[8], v[9], v[10] };
        auto n3 = [](const float* a)
        { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); };
        auto d3 = [](const float* a, const float* b)
        { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };

        for (const float* r : { r0, r1, r2 })
            if (!(n3(r) > 0.8f && n3(r) < 1.2f))
                return false;
        if (std::fabs(d3(r0, r1)) > 0.15f
            || std::fabs(d3(r0, r2)) > 0.15f
            || std::fabs(d3(r1, r2)) > 0.15f)
            return false;
        if (std::fabs(v[12]) > 0.05f || std::fabs(v[13]) > 0.05f
            || std::fabs(v[15]) > 0.05f)
            return false;
        if (!(std::fabs(v[14]) < 0.05f || std::fabs(v[14] + 1.0f) < 0.05f))
            return false;
        const float t[3] = { v[3], v[7], v[11] };
        const float tm = std::fabs(t[0]) + std::fabs(t[1]) + std::fabs(t[2]);
        if (!(tm > 1.0f && tm < 200000.0f))
            return false;

        rows[0] = rust::vector3{ r0[0], r0[1], r0[2] };
        rows[1] = rust::vector3{ r1[0], r1[1], r1[2] };
        rows[2] = rust::vector3{ r2[0], r2[1], r2[2] };
        posA = rust::vector3{ -d3(r0, t), -d3(r1, t), -d3(r2, t) };

        cols[0] = rust::vector3{ v[0], v[4], v[8] };
        cols[1] = rust::vector3{ v[1], v[5], v[9] };
        cols[2] = rust::vector3{ v[2], v[6], v[10] };
        posB = rust::vector3{ t[0], t[1], t[2] };
        return posA.sane() && posB.sane();
    }

    void pack_vp(const rust::vector3& right, const rust::vector3& up,
                 const rust::vector3& fwd, const rust::vector3& eye,
                 float tanV, float aspect, float* out)
    {
        const float tanH = tanV * aspect;
        const float ox = right.x * eye.x + right.y * eye.y + right.z * eye.z;
        const float oy = up.x * eye.x + up.y * eye.y + up.z * eye.z;
        const float oz = fwd.x * eye.x + fwd.y * eye.y + fwd.z * eye.z;

        out[0] = right.x / tanH;  out[4] = right.y / tanH;
        out[8] = right.z / tanH;  out[12] = -ox / tanH;
        out[1] = up.x / tanV;     out[5] = up.y / tanV;
        out[9] = up.z / tanV;     out[13] = -oy / tanV;
        out[2] = fwd.x;           out[6] = fwd.y;
        out[10] = fwd.z;          out[14] = -oz;
        out[3] = fwd.x;           out[7] = fwd.y;
        out[11] = fwd.z;          out[15] = -oz;
    }

    bool build_view(std::uint64_t cam_native, float aspect, float* out,
                    char* diag, int diag_n)
    {
        float fov = 70.0f;
        bool fov_ok = false;
        if (cam_native && valid_addr(cam_native))
        {
            const float f = mem.read<float>(cam_native + off::camera::field_of_view);
            if (std::isfinite(f) && f > 25.0f && f < 130.0f)
            {
                fov = f;
                fov_ok = true;
            }
        }
        if (!(aspect > 0.5f && aspect < 4.0f))
            aspect = 16.0f / 9.0f;
        const float tanV = std::tan(fov * 3.14159265f / 360.0f);

        // --- eye_ref: local+viewOffset (кандидаты), иначе натив+0x444 ---
        rust::vector3 eye_ref{};
        bool have_eye_ref = false;
        std::uint64_t eyes = 0;
        const auto prev = cache::get();
        if (prev && prev->local_entity.has_position && valid_addr(prev->local))
        {
            const rust::vector3& lp = prev->local_entity.position;
            eyes = mem.read<std::uint64_t>(prev->local + off::player::eyes);
            if (valid_addr(eyes))
            {
                for (const std::uint64_t vo_off : { 0x38ull, 0x60ull, 0x28ull })
                {
                    const rust::vector3 vo = mem.read<rust::vector3>(eyes + vo_off);
                    if (std::fabs(vo.x) < 2.0f && vo.y > 0.3f && vo.y < 2.5f
                        && std::fabs(vo.z) < 2.0f)
                    {
                        const rust::vector3 e{ lp.x + vo.x, lp.y + vo.y, lp.z + vo.z };
                        if (e.sane())
                        {
                            eye_ref = e;
                            have_eye_ref = true;
                            break;
                        }
                    }
                }
            }
            if (!have_eye_ref)
            {
                rust::vector3 ne{};
                if (cache::read_eye(ne))
                {
                    const float dx = ne.x - lp.x;
                    const float dz = ne.z - lp.z;
                    const float dy = ne.y - lp.y;
                    if (dx * dx + dz * dz < 9.0f && dy > 0.3f && dy < 2.5f)
                    {
                        eye_ref = ne;
                        have_eye_ref = true;
                    }
                }
            }
        }

        // --- путь1: нативная view-матрица @+0x2FC, интерпретация по eye ---
        float vm[16]{};
        if (cam_native && valid_addr(cam_native)
            && mem.read_raw(cam_native + off::camera::view_projection, vm, sizeof(vm)))
        {
            rust::vector3 rows[3], cols[3], posA{}, posB{};
            if (view_parse(vm, rows, posA, cols, posB))
            {
                int pick = 0; // 0=A (world→view), 1=B (view→world)
                float best = 1.0e30f;
                if (have_eye_ref)
                {
                    const float dax = posA.x - eye_ref.x;
                    const float day = posA.y - eye_ref.y;
                    const float daz = posA.z - eye_ref.z;
                    const float dbx = posB.x - eye_ref.x;
                    const float dby = posB.y - eye_ref.y;
                    const float dbz = posB.z - eye_ref.z;
                    const float dA = std::sqrt(dax * dax + day * day + daz * daz);
                    const float dB = std::sqrt(dbx * dbx + dby * dby + dbz * dbz);
                    pick = (dB < dA) ? 1 : 0;
                    best = dA < dB ? dA : dB;
                }
                const rust::vector3& right = pick ? cols[0] : rows[0];
                const rust::vector3& up    = pick ? cols[1] : rows[1];
                const rust::vector3& fwd   = pick ? cols[2] : rows[2];
                const rust::vector3& pos   = pick ? posB : posA;
                pack_vp(right, up, fwd, pos, tanV, aspect, out);
                bool present = false;
                const bool match = input_matches(fwd, &present);
                std::snprintf(diag, diag_n, "vm%d%s%s%s%s",
                              static_cast<int>(fov + 0.5f),
                              pick ? "t" : "",
                              (present && !match) ? "!" : "",
                              fov_ok ? "" : "~",
                              (have_eye_ref && best > 6.0f) ? "?" : "");
                return true;
            }
        }

        // --- путь2: il2cpp eye + кватернион (фолбэк, если матрица не читается) ---
        if (have_eye_ref && valid_addr(eyes))
        {
            float q[4]{};
            bool have_q = false;
            rust::vector3 fwd{}, up{};
            for (const std::uint64_t q_off : { 0x44ull, 0x50ull, 0x18ull, 0x6Cull })
            {
                if (!mem.read_raw(eyes + q_off, q, sizeof(q)))
                    continue;
                const float n2 = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
                if (!(n2 > 0.9f && n2 < 1.1f))
                    continue;
                const float z[3] = { 0.0f, 0.0f, 1.0f };
                const float y[3] = { 0.0f, 1.0f, 0.0f };
                float f0[3], u0[3];
                qrot(q, z, f0);
                qrot(q, y, u0);
                const float fl = std::sqrt(f0[0] * f0[0] + f0[1] * f0[1] + f0[2] * f0[2]);
                const float ul = std::sqrt(u0[0] * u0[0] + u0[1] * u0[1] + u0[2] * u0[2]);
                if (fl > 0.5f && ul > 0.5f)
                {
                    fwd = rust::vector3{ f0[0] / fl, f0[1] / fl, f0[2] / fl };
                    up = rust::vector3{ u0[0] / ul, u0[1] / ul, u0[2] / ul };
                    have_q = true;
                    break;
                }
            }
            if (have_q)
            {
                const rust::vector3 right{
                    up.y * fwd.z - up.z * fwd.y,
                    up.z * fwd.x - up.x * fwd.z,
                    up.x * fwd.y - up.y * fwd.x };
                pack_vp(right, up, fwd, eye_ref, tanV, aspect, out);
                bool present = false;
                const bool match = input_matches(fwd, &present);
                std::snprintf(diag, diag_n, "q%d%s%s",
                              static_cast<int>(fov + 0.5f),
                              (present && !match) ? "!" : "",
                              fov_ok ? "" : "~");
                return true;
            }
            std::snprintf(diag, diag_n, "noquat");
            return false;
        }
        std::snprintf(diag, diag_n, "noeye");
        return false;
    }



    void tick()
    {
        auto snap = std::make_shared<cache::snapshot>();
        snap->sequence = cache::get()->sequence + 1;
        snap->build = std::string(off::build);

        if (!mem.attached())
        {
            if (!mem.attach(off::process_name))
            {
                snap->status = "waiting for RustClient.exe";
                publish(std::move(snap));
                return;
            }
        }

        if (!mem.attached() || !mem.base())
        {
            mem.detach();
            snap->status = "attached, GameAssembly.dll not found (EAC protected?)";
            publish(std::move(snap));
            return;
        }

        snap->game_assembly = mem.base();

        const std::uint64_t statics = rust::statics(snap->game_assembly, off::klass::BaseNetworkable);
        if (!statics)
        {
            snap->status = "GameAssembly up, statics not ready (menu or loading?)";
            publish(std::move(snap));
            return;
        }

        // cached list
        std::uint64_t buffer = g_cached_buffer;
        std::int32_t count = g_cached_count;
        if (!buffer || !count || ++g_resolve_fails > 10)
        {
            buffer = 0;
            count = 0;
            if (!resolve_entity_list(statics, buffer, count))
            {
                g_cached_buffer = 0;
                g_cached_count = 0;
                snap->status = std::string("entity list: ") + g_res_diag;
                publish(std::move(snap));
                return;
            }
            g_cached_buffer = buffer;
            g_cached_count = count;
            g_resolve_fails = 0;
        }
        else
        {
            // refresh count
            g_resolve_fails = 0;
        }

        {
            const std::uint64_t cam_statics = rust::statics(snap->game_assembly, off::klass::MainCamera);
            if (!cam_statics)
            {
                snap->rv_diag = "statics";
            }
            else
            {
                const std::uint64_t managed = mem.read<std::uint64_t>(cam_statics + off::camera::camera_object);
                if (!valid_addr(managed))
                {
                    snap->rv_diag = "managed";
                }
                else
                {
                    const std::uint64_t native = mem.read<std::uint64_t>(managed + off::camera::native_peer);
                    if (!valid_addr(native))
                    {
                        snap->rv_diag = "native";
                    }
                    else
                    {
                        snap->camera = native;
                        char vd[24]{};
                        snap->has_view = build_view(native, 16.0f / 9.0f,
                                                    snap->view, vd, sizeof(vd));
                        snap->rv_diag = vd;
                    }
                }
            }
        }

        const std::uint64_t lp_statics = rust::statics(snap->game_assembly, off::klass::LocalPlayer);
        if (lp_statics)
        {
            // myrust240: LocalPlayer statics+0 = Entity (BasePlayer*) напрямую, без обёртки
            const std::uint64_t entity = mem.read<std::uint64_t>(lp_statics + 0x0);
            if (valid_addr(entity))
                snap->local = entity;
        }

        const std::size_t total = static_cast<std::size_t>(std::min<std::int32_t>(count, static_cast<std::int32_t>(max_entities)));

        snap->players.reserve(64);
        snap->scanned = total;
        snap->ores.reserve(256);

        // reset cache
        if (snap->game_assembly != g_klass_cache_base)
        {
            g_klass_cache.clear();
            g_klass_cache_base = snap->game_assembly;
        }

        // batch pointers
        constexpr std::size_t batch_max = 4096;
        const std::size_t batch_n = std::min(total, batch_max);
        std::uint64_t ptrs[batch_max]{};
        mem.read_raw(buffer, ptrs, batch_n * sizeof(std::uint64_t));

        // eye position
        rust::vector3 eye{};
        const bool have_eye = cache::read_eye(eye);

        for (std::size_t i = 0; i < batch_n; ++i)
        {
            const std::uint64_t address = ptrs[i];
            if (!valid_addr(address))
                continue;

            const std::uint64_t klass = mem.read<std::uint64_t>(address);
            std::string cls;
            const int cat = classify_klass(klass, cls);

            if (cat == 4) // skip
                continue;

            if (cat == 2 || cat == 3) // ore/collectible
            {
                cache::entity ore;
                ore.address = address;

                if (cat == 3)
                {
                    const std::string item = collectible_item(address);
                    ore.kind = (int)resources::classify_item(item.c_str());
                }
                else
                {
                    // myrust240: shortPrefabID@0x58 нет — классификация по _prefabName
                    // (BaseNetworkable._prefabName@+0x60)
                    const std::uint64_t name_str = mem.read<std::uint64_t>(address + 0x60);
                    const std::string prefab = read_string(name_str);
                    ore.kind = (int)resources::classify_ore_prefab(prefab.c_str());
                }

                ore.position = world_position(address, ore.kind);
                ore.has_position = ore.position.sane();

                snap->ores.push_back(std::move(ore));
                continue;
            }

            if (cat == 5) // projectile (thick)
            {
                cache::entity proj;
                proj.address = address;
                snap->projectiles.push_back(std::move(proj));
                continue;
            }

            // player
            ++snap->matched;
            if (snap->local)
                resolve_team_offset(snap->local);
            snap->players.push_back(build_entity(address, snap->local,
                                                  have_eye ? &eye : nullptr, cls));
        }

        if (snap->players.empty())
        {
            snap->status = "chain resolved, no players in the list";
            publish(std::move(snap));
            return;
        }

        const auto local_it = std::find_if(snap->players.begin(), snap->players.end(),
                                           [](const cache::entity& e) { return e.is_local; });

        if (local_it != snap->players.end())
        {
            snap->local_entity = *local_it;

            for (cache::entity& e : snap->players)
            {
                if (e.is_local || !e.has_position || !snap->local_entity.has_position)
                    continue;

                const float dx = e.position.x - snap->local_entity.position.x;
                const float dy = e.position.y - snap->local_entity.position.y;
                const float dz = e.position.z - snap->local_entity.position.z;
                e.distance = std::sqrt(dx * dx + dy * dy + dz * dz);
            }

            std::stable_sort(snap->players.begin(), snap->players.end(),
                             [](const cache::entity& a, const cache::entity& b)
                             {
                                 if (a.is_local != b.is_local)
                                     return a.is_local;
                                 return a.distance < b.distance;
                             });
        }


        {
            static struct { std::uint64_t addr; rust::vector3 pos; std::uint64_t ms; } hist[64] = {};
            const std::uint64_t now = GetTickCount64();

            for (cache::entity& e : snap->players)
            {
                if (!e.has_position)
                    continue;

                int slot = -1;
                for (int i = 0; i < 64; ++i)
                    if (hist[i].addr == e.address) { slot = i; break; }
                for (int i = 0; i < 64 && slot < 0; ++i)
                    if (!hist[i].addr) { slot = i; break; }
                if (slot < 0)
                    continue;

                if (hist[slot].addr == e.address && hist[slot].ms && now > hist[slot].ms)
                {
                    const float dt = (float)(now - hist[slot].ms) / 1000.0f;
                    if (dt > 0.001f)
                    {
                        e.velocity.x = (e.position.x - hist[slot].pos.x) / dt;
                        e.velocity.y = (e.position.y - hist[slot].pos.y) / dt;
                        e.velocity.z = (e.position.z - hist[slot].pos.z) / dt;
                    }
                }

                hist[slot].addr = e.address;
                hist[slot].pos = e.position;
                hist[slot].ms = now;
            }
        }

        // тест W2S (экран 1920x1080): сколько позиций игроков проецируются
        // внутрь кадра — считаем после заполнения players
        if (!snap->rv_diag.empty()
            && (snap->rv_diag[0] == 'v' || snap->rv_diag[0] == 'q')) // vm* / q*
        {
            const float* v = snap->view;
            for (const cache::entity& e : snap->players)
            {
                if (e.is_local || !e.has_position)
                    continue;
                ++snap->w2s_total;
                const float cx = v[0] * e.position.x + v[4] * e.position.y + v[8] * e.position.z + v[12];
                const float cy = v[1] * e.position.x + v[5] * e.position.y + v[9] * e.position.z + v[13];
                const float cw = v[3] * e.position.x + v[7] * e.position.y + v[11] * e.position.z + v[15];
                if (!(cw > 1.0e-4f))
                    continue;
                const float sx = 960.0f * (1.0f + cx / cw);
                const float sy = 540.0f * (1.0f - cy / cw);
                if (std::isfinite(sx) && std::isfinite(sy)
                    && sx >= 0.0f && sx <= 1920.0f
                    && sy >= 0.0f && sy <= 1080.0f)
                    ++snap->w2s_hits;
            }
        }

        snap->ready = true;
        snap->status = "ok";
        publish(std::move(snap));
    }

    void run()
    {
        while (running.load(std::memory_order_relaxed))
        {
            tick();
            std::this_thread::sleep_for(std::chrono::milliseconds(tick_ms));
        }

        mem.detach();
    }
}

namespace cache
{
    std::atomic<int> ore_visible{ 0 };
    std::shared_ptr<const snapshot> get()
    {
        std::lock_guard lock(publish_mtx);
        return published;
    }

    bool capture_ui_foreground()
    {
        const HWND foreground = GetForegroundWindow();
        if (!foreground)
            return false;

        DWORD pid = 0;
        GetWindowThreadProcessId(foreground, &pid);
        if (!pid)
            return false;

        HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!proc)
            return false;

        wchar_t path[MAX_PATH]{};
        DWORD size = MAX_PATH;
        const bool ok = QueryFullProcessImageNameW(proc, 0, path, &size) != 0;
        CloseHandle(proc);

        if (!ok)
            return false;

        std::wstring exe(path);
        const std::size_t cut = exe.find_last_of(L"\\/");
        if (cut != std::wstring::npos)
            exe.erase(0, cut + 1);

        for (wchar_t& c : exe)
            if (c >= L'A' && c <= L'Z')
                c = static_cast<wchar_t>(c - L'A' + L'a');

        return exe == L"snippingtool.exe"
            || exe == L"screensketch.exe"
            || exe == L"screenclippinghost.exe"
            || exe == L"gamebar.exe";
    }

    bool read_eye(rust::vector3& eye)
    {
        if (!mem.attached() || !mem.base())
            return false;

        const std::uint64_t cam_statics = rust::statics(mem.base(), off::klass::MainCamera);
        if (!cam_statics)
            return false;

        const std::uint64_t managed = mem.read<std::uint64_t>(cam_statics + off::camera::camera_object);
        if (!valid_addr(managed))
            return false;

        const std::uint64_t native = mem.read<std::uint64_t>(managed + off::camera::native_peer);
        if (!valid_addr(native))
            return false;

        eye = mem.read<rust::vector3>(native + off::camera::position);
        return eye.sane();
    }

    bool read_view(float (&view)[16], float aspect)
    {
        if (!mem.attached() || !mem.base())
            return false;

        const std::uint64_t cam_statics = rust::statics(mem.base(), off::klass::MainCamera);
        if (!cam_statics)
            return false;

        const std::uint64_t managed = mem.read<std::uint64_t>(cam_statics + off::camera::camera_object);
        if (!valid_addr(managed))
            return false;

        const std::uint64_t native = mem.read<std::uint64_t>(managed + off::camera::native_peer);
        if (!valid_addr(native))
            return false;

        char vd[24]{};
        return build_view(native, aspect, view, vd, sizeof(vd));
    }

    bool game_focused()
    {        const std::uint32_t game_pid = mem.pid();
        if (!game_pid)
            return false;

        const HWND foreground = GetForegroundWindow();
        if (!foreground)
            return false;

        DWORD foreground_pid = 0;
        GetWindowThreadProcessId(foreground, &foreground_pid);

        if (foreground_pid == game_pid || foreground_pid == GetCurrentProcessId())
            return true;

        return capture_ui_foreground();
    }

    void start()
    {
        if (running.exchange(true))
            return;

        worker = std::thread(run);
    }

    void stop()
    {
        if (!running.exchange(false))
            return;

        if (worker.joinable())
            worker.join();
    }
}






