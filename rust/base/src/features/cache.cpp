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
#include "offsets.h"
#include "resources.h"

namespace
{
    std::mutex publish_mtx;
    std::shared_ptr<const cache::snapshot> published{ std::make_shared<cache::snapshot>() };

    std::atomic<bool> running{ false };
    std::thread worker;

    constexpr std::size_t max_entities = 4096;
    constexpr int tick_ms = 50;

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

    cache::entity build_entity(std::uint64_t address, std::uint64_t local,
                               const rust::vector3* eye)
    {
        cache::entity e;
        e.address = address;
        e.is_local = (address == local);

        // batch fields

        e.dead = mem.read<std::uint32_t>(address + off::combat::lifestate) != 0;
        e.flags = mem.read<std::uint64_t>(address + off::player::flags);
        e.sleeping = (e.flags & off::player_flags::sleeping) != 0;
        e.wounded  = (e.flags & off::player_flags::wounded) != 0;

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

    // ---- view-projection: конвенции + авто-поиск offset'а ----
    //  A (column-major): перспективная строка f3,f7,f11 (норма ~1),
    //                    трансляция f12,f13,f14 (большая)
    //  B (row-major):    наоборот — перспектива f12,f13,f14, трансляция f3,f7,f11
    // Нативный offset в этой сборке не 0x2FC (данные там не матрица:
    // A=92.8 B=0.00) — ищем сканом по объекту камеры.
    std::atomic<std::uint64_t> g_view_native{ 0 };
    std::atomic<std::uint64_t> g_view_off{ ~std::uint64_t(0) };

    int view_convention(const float* v)
    {
        const float pA = std::sqrt(v[3] * v[3] + v[7] * v[7] + v[11] * v[11]);
        const float tA = std::fabs(v[12]) + std::fabs(v[13]) + std::fabs(v[14]);
        if (pA > 0.7f && pA < 1.4f && tA > 1.0f && std::fabs(v[15]) < 0.05f)
            return 1;

        const float pB = std::sqrt(v[12] * v[12] + v[13] * v[13] + v[14] * v[14]);
        const float tB = std::fabs(v[3]) + std::fabs(v[7]) + std::fabs(v[11]);
        if (pB > 0.7f && pB < 1.4f && tB > 1.0f && std::fabs(v[15]) < 0.05f)
            return 2;
        return 0;
    }

    void transpose16(float* v)
    {
        for (int i = 0; i < 4; ++i)
            for (int j = i + 1; j < 4; ++j)
            {
                const float t = v[i * 4 + j];
                v[i * 4 + j] = v[j * 4 + i];
                v[j * 4 + i] = t;
            }
    }

    bool normalize_view(float* v)
    {
        const int c = view_convention(v);
        if (!c)
            return false;
        if (c == 2)
            transpose16(v);
        return true;
    }

    // проекция точки должна лежать возле центра экрана (1920x1080)
    bool projects_center(const float* v, const rust::vector3& p, float tol)
    {
        const float cx = v[0] * p.x + v[4] * p.y + v[8] * p.z + v[12];
        const float cy = v[1] * p.x + v[5] * p.y + v[9] * p.z + v[13];
        const float cw = v[3] * p.x + v[7] * p.y + v[11] * p.z + v[15];
        if (!(cw > 1.0e-4f))
            return false;
        const float sx = 960.0f * (1.0f + cx / cw);
        const float sy = 540.0f * (1.0f - cy / cw);
        return std::isfinite(sx) && std::isfinite(sy)
            && std::fabs(sx - 960.0f) < tol
            && std::fabs(sy - 540.0f) < tol;
    }

    // полная проверка кандидата: глаз в центре, взгляд (если есть) в центре,
    // мир-вверх проецируется выше центра
    bool eye_validate(const float* v, const rust::vector3& eye,
                      bool have_fwd, const rust::vector3& fwd)
    {
        if (!projects_center(v, eye, 90.0f))
            return false;
        if (have_fwd)
        {
            const rust::vector3 farp{ eye.x + fwd.x * 10.0f,
                                      eye.y + fwd.y * 10.0f,
                                      eye.z + fwd.z * 10.0f };
            if (!projects_center(v, farp, 90.0f))
                return false;
        }
        const float uy = v[1] * eye.x + v[5] * (eye.y + 0.6f) + v[9] * eye.z + v[13];
        const float uw = v[3] * eye.x + v[7] * (eye.y + 0.6f) + v[11] * eye.z + v[15];
        if (uw > 1.0e-4f)
        {
            const float sy = 540.0f * (1.0f - uy / uw);
            if (!(sy < 525.0f))
                return false;
        }
        return true;
    }

    // глаз: il2cpp (local.position + PlayerEyes.viewOffset, взгляд из bodyRotation)
    // — оффсеты реальные (fieldOffsets); фолбэк — натив+0x444 с кросс-чеком.
    // возврат: 0=нет, 1=native, 2=il2cpp
    int resolve_eye(rust::vector3& eye, rust::vector3& fwd, bool& have_fwd)
    {
        have_fwd = false;
        const auto prev = cache::get();
        if (!prev || !prev->local_entity.has_position || !valid_addr(prev->local))
            return 0;
        const rust::vector3& lp = prev->local_entity.position;

        const std::uint64_t eyes = mem.read<std::uint64_t>(prev->local + off::player::eyes);
        if (valid_addr(eyes))
        {
            const rust::vector3 vo = mem.read<rust::vector3>(eyes + off::player::viewOffset);
            if (std::fabs(vo.x) < 2.0f && vo.y > 0.3f && vo.y < 2.5f && std::fabs(vo.z) < 2.0f)
            {
                eye = rust::vector3{ lp.x + vo.x, lp.y + vo.y, lp.z + vo.z };
                if (eye.sane())
                {
                    float q[4]{};
                    if (mem.read_raw(eyes + off::player::bodyRotation, q, sizeof(q)))
                    {
                        const float n2 = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
                        if (n2 > 0.9f && n2 < 1.1f)
                        {
                            auto cross = [](const float* a, const float* b, float* o)
                            {
                                o[0] = a[1] * b[2] - a[2] * b[1];
                                o[1] = a[2] * b[0] - a[0] * b[2];
                                o[2] = a[0] * b[1] - a[1] * b[0];
                            };
                            const float c[3] = { q[0], q[1], q[2] };
                            const float z[3] = { 0.0f, 0.0f, 1.0f };
                            float t1[3], inner[3], outer[3];
                            cross(c, z, t1);
                            inner[0] = t1[0];
                            inner[1] = t1[1];
                            inner[2] = t1[2] + q[3];
                            cross(c, inner, outer);
                            fwd = rust::vector3{ 2.0f * outer[0],
                                                 2.0f * outer[1],
                                                 1.0f + 2.0f * outer[2] };
                            const float fl = std::sqrt(fwd.x * fwd.x + fwd.y * fwd.y + fwd.z * fwd.z);
                            if (fl > 0.5f)
                            {
                                fwd.x /= fl;
                                fwd.y /= fl;
                                fwd.z /= fl;
                                have_fwd = true;
                            }
                        }
                    }
                    return 2;
                }
            }
        }

        rust::vector3 ne{};
        if (cache::read_eye(ne))
        {
            const float dx = ne.x - lp.x;
            const float dz = ne.z - lp.z;
            const float dy = ne.y - lp.y;
            if (dx * dx + dz * dz < 4.0f && dy > 0.3f && dy < 2.5f)
            {
                eye = ne;
                return 1;
            }
        }
        return 0;
    }

    std::atomic<int> g_view_eye{ 0 };

    bool fetch_view(std::uint64_t native, float* out)
    {
        if (!native)
            return false;

        // валидатор: глаз (il2cpp предпочтительно) + взгляд + мир-вверх
        rust::vector3 eye{}, fwd{};
        bool have_fwd = false;
        const int eye_kind = resolve_eye(eye, fwd, have_fwd);
        g_view_eye.store(eye_kind, std::memory_order_relaxed);

        // кэш offset'а для этого нативного объекта
        const std::uint64_t off = g_view_off.load(std::memory_order_relaxed);
        if (off != ~std::uint64_t(0)
            && g_view_native.load(std::memory_order_relaxed) == native)
        {
            if (mem.read_raw(native + off, out, 64) && normalize_view(out)
                && (eye_kind == 0 || eye_validate(out, eye, have_fwd, fwd)))
                return true;
            g_view_off.store(~std::uint64_t(0), std::memory_order_relaxed); // устарел → рескан
        }

        // скан объекта камеры: структура матрицы (+ глаз/взгляд, если доступны)
        float v[16];
        for (std::uint64_t o = 0; o + 64 <= 0x1000; o += 4)
        {
            if (!mem.read_raw(native + o, v, sizeof(v)))
                continue;
            const int c = view_convention(v);
            if (!c)
                continue;
            if (c == 2)
                transpose16(v);
            if (eye_kind != 0 && !eye_validate(v, eye, have_fwd, fwd))
                continue;
            g_view_off.store(o, std::memory_order_relaxed);
            g_view_native.store(native, std::memory_order_relaxed);
            std::memcpy(out, v, sizeof(v));
            return true;
        }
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
                        if (fetch_view(native, snap->view))
                        {
                            snap->has_view = true;
                            const int ek = g_view_eye.load(std::memory_order_relaxed);
                            char b[40];
                            std::snprintf(b, sizeof(b), "ok@0x%llX%c",
                                          static_cast<unsigned long long>(
                                              g_view_off.load(std::memory_order_relaxed)),
                                          ek == 2 ? 'e' : ek == 1 ? 'n' : '-');
                            snap->rv_diag = b;
                        }
                        else
                        {
                            snap->rv_diag = g_view_eye.load() ? "scan0e" : "scan0";
                        }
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
            snap->players.push_back(build_entity(address, snap->local,
                                                  have_eye ? &eye : nullptr));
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
        if (snap->rv_diag.rfind("ok", 0) == 0)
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
        (void)aspect;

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

        return fetch_view(native, view);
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






