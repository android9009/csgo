// Реализация функций из vlone под наш билд: всё через il2cpp-резолв по
// именам (без чужих дамп-оффсетов) и прямые записи в память своего процесса.
// Ничего не хукает — если резолв не удался, функция молча не работает.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>
#include <cstddef>
#include <cmath>

#include "functions.h"
#include "log.h"
#include "menu.h"
#include "unity_w2s.h"
#include "features/cache.h"
#include "memory.h"
#include "offsets.h"
#include "rust.h"

namespace func
{
    namespace
    {
        using fn_class_get_field = void* (*)(void* klass, const char* name);
        using fn_class_get_parent = void* (*)(void* klass);
        using fn_class_from_name = void* (*)(void* image, const char* ns, const char* name);
        using fn_class_get_method = const void* (*)(void* klass, const char* name, int args);
        using fn_runtime_invoke = void* (*)(const void* method, void* obj,
                                            void** params, void** exc);
        using fn_domain_get = void* (*)();
        using fn_domain_get_assemblies = void* (*)(void* domain, std::size_t* count);
        using fn_assembly_get_image = void* (*)(void* assembly);
        using fn_class_get_static_fields = void* (*)(void* klass);

        struct il2cpp_api
        {
            HMODULE mod = nullptr;
            fn_class_get_field get_field = nullptr;
            fn_class_get_parent get_parent = nullptr;
            fn_class_from_name class_from_name = nullptr;
            fn_class_get_method get_method = nullptr;
            fn_runtime_invoke invoke = nullptr;
            fn_domain_get domain_get = nullptr;
            fn_domain_get_assemblies domain_get_assemblies = nullptr;
            fn_assembly_get_image assembly_get_image = nullptr;
            fn_class_get_static_fields get_static_fields = nullptr;
            bool tried = false;
            bool ok = false;
        };
        il2cpp_api g_api;

        bool api()
        {
            if (g_api.tried)
                return g_api.ok;
            g_api.tried = true;
            g_api.mod = GetModuleHandleW(L"GameAssembly.dll");
            if (!g_api.mod)
                return false;
            g_api.get_field = reinterpret_cast<fn_class_get_field>(
                GetProcAddress(g_api.mod, "il2cpp_class_get_field_from_name"));
            g_api.get_parent = reinterpret_cast<fn_class_get_parent>(
                GetProcAddress(g_api.mod, "il2cpp_class_get_parent"));
            g_api.class_from_name = reinterpret_cast<fn_class_from_name>(
                GetProcAddress(g_api.mod, "il2cpp_class_from_name"));
            g_api.get_method = reinterpret_cast<fn_class_get_method>(
                GetProcAddress(g_api.mod, "il2cpp_class_get_method_from_name"));
            g_api.invoke = reinterpret_cast<fn_runtime_invoke>(
                GetProcAddress(g_api.mod, "il2cpp_runtime_invoke"));
            g_api.domain_get = reinterpret_cast<fn_domain_get>(
                GetProcAddress(g_api.mod, "il2cpp_domain_get"));
            g_api.domain_get_assemblies = reinterpret_cast<fn_domain_get_assemblies>(
                GetProcAddress(g_api.mod, "il2cpp_domain_get_assemblies"));
            g_api.assembly_get_image = reinterpret_cast<fn_assembly_get_image>(
                GetProcAddress(g_api.mod, "il2cpp_assembly_get_image"));
            g_api.get_static_fields = reinterpret_cast<fn_class_get_static_fields>(
                GetProcAddress(g_api.mod, "il2cpp_class_get_static_fields"));
            g_api.ok = g_api.get_field && g_api.get_method && g_api.invoke;
            return g_api.ok;
        }

        // калибровка заголовка il2cpp-объекта по известному lifestate@0x204
        int g_adj = 0x7FFFFFFF;

        void* find_class_in_all(const char* ns, const char* name)
        {
            if (!api() || !g_api.domain_get || !g_api.domain_get_assemblies
                || !g_api.assembly_get_image || !g_api.class_from_name)
                return nullptr;
            void* domain = g_api.domain_get();
            if (!domain)
                return nullptr;
            std::size_t count = 0;
            void** asms = static_cast<void**>(
                g_api.domain_get_assemblies(domain, &count));
            if (!asms)
                return nullptr;
            for (std::size_t i = 0; i < count; ++i)
            {
                void* img = g_api.assembly_get_image(asms[i]);
                if (img)
                {
                    void* k = g_api.class_from_name(img, ns, name);
                    if (k)
                        return k;
                }
            }
            return nullptr;
        }

        std::uint32_t raw_field(void* klass, const char* name)
        {
            if (!api() || !klass)
                return 0;
            for (void* k = klass; k;)
            {
                if (!valid_addr(reinterpret_cast<std::uint64_t>(k)))
                    return 0;
                if (void* f = g_api.get_field(k, name))
                {
                    if (!valid_addr(reinterpret_cast<std::uint64_t>(f)))
                        return 0;
                    return static_cast<std::uint32_t>(
                        *reinterpret_cast<int*>(static_cast<char*>(f) + 24));
                }
                k = g_api.get_parent ? g_api.get_parent(k) : nullptr;
            }
            return 0;
        }

        // оффсет INSTANCE-поля с калибровкой;0 = не найдено
        std::uint32_t inst_field(void* klass, const char* name, void* player_klass)
        {
            if (g_adj == 0x7FFFFFFF)
            {
                const std::uint32_t life = raw_field(player_klass, "lifestate");
                if (life == off::combat::lifestate)
                    g_adj = 0;
                else if (life && life - 16 == off::combat::lifestate)
                    g_adj = -16;
                else if (life && life + 16 == off::combat::lifestate)
                    g_adj = 16;
                else
                    g_adj = 0;
            }
            const std::uint32_t f = raw_field(klass, name);
            if (!f)
                return 0;
            const std::int64_t off = static_cast<std::int64_t>(f) + g_adj;
            return off > 0 ? static_cast<std::uint32_t>(off) : 0;
        }

        const void* find_method(void* klass, const char* name, int argc)
        {
            if (!api() || !klass)
                return nullptr;
            for (void* k = klass; k;)
            {
                if (!valid_addr(reinterpret_cast<std::uint64_t>(k)))
                    return nullptr;
                if (const void* m = g_api.get_method(k, name, argc))
                    return m;
                k = g_api.get_parent ? g_api.get_parent(k) : nullptr;
            }
            return nullptr;
        }

        bool invoke(const void* method, void* obj, void** args, void** exc)
        {
            if (!api() || !method)
                return false;
            *exc = nullptr;
            g_api.invoke(method, obj, args, exc);
            return *exc == nullptr;
        }

        // ---- кэши резолва ----
        std::uint32_t g_ms_off = 0;        // BasePlayer.modelState
        std::uint32_t g_ms_flags_off = 0;  // ModelState.flags
        const void* m_set_fov = nullptr;
        const void* m_get_transform = nullptr;
        const void* m_get_position = nullptr;
        const void* m_set_position = nullptr;
        void* g_transform_klass = nullptr;
        void* g_time_statics = nullptr;
        std::uint32_t g_time_off = 0;
        bool g_time_tried = false;
        bool g_fly_prev = false;
        std::uint64_t g_last_ms = 0;

        void resolve_tick(std::uint64_t local, void* player_klass)
        {
            if (!g_ms_off)
            {
                static bool fail_logged = false;
                g_ms_off = inst_field(player_klass, "modelState", player_klass);
                if (g_ms_off)
                {
                    const std::uint64_t ms = mem.read<std::uint64_t>(local + g_ms_off);
                    if (valid_addr(ms))
                    {
                        void* ms_klass = *reinterpret_cast<void**>(ms);
                        g_ms_flags_off = inst_field(ms_klass, "flags", player_klass);
                    }
                    log::f("FUNC", "fly: modelState=0x%X ModelState.flags=0x%X adj=%d",
                           g_ms_off, g_ms_flags_off, g_adj);
                }
                else if (!fail_logged)
                {
                    fail_logged = true;
                    log::f("FUNC", "fly: field modelState NOT FOUND");
                }
            }

            if (!m_set_fov)
            {
                static int tries = 0;
                if (void* cam_klass = unity_w2s::camera_klass())
                    m_set_fov = find_method(cam_klass, "set_fieldOfView", 1);
                if (m_set_fov)
                    log::f("FUNC", "fov: Camera.set_fieldOfView resolved");
                else if (++tries == 600) // ~10 c попыток
                    log::f("FUNC", "fov: set_fieldOfView NOT FOUND");
            }

            if (!m_get_transform)
            {
                static bool logged = false;
                m_get_transform = find_method(player_klass, "get_transform", 0);
                if (m_get_transform && !logged)
                {
                    logged = true;
                    log::f("FUNC", "fly: get_transform resolved");
                }
            }

            if (!g_transform_klass)
            {
                static bool logged = false;
                g_transform_klass = find_class_in_all("UnityEngine", "Transform");
                if (g_transform_klass)
                {
                    m_get_position = find_method(g_transform_klass, "get_position", 0);
                    m_set_position = find_method(g_transform_klass, "set_position", 1);
                    log::f("FUNC", "fly: Transform class ok, get_position=%d set_position=%d",
                           m_get_position ? 1 : 0, m_set_position ? 1 : 0);
                }
                else if (!logged)
                {
                    logged = true;
                    log::f("FUNC", "fly: class UnityEngine.Transform NOT FOUND");
                }
            }

            // TimeChanger: statics класса + float-поле (имена из vlone/наши догадки)
            if (!g_time_tried && Menu::g_timeChanger)
            {
                g_time_tried = true;
                void* tk = find_class_in_all("", "TimeChanger");
                if (!tk) tk = find_class_in_all("ConVar", "TimeChanger");
                if (!tk) tk = find_class_in_all("UnityEngine", "TimeChanger");
                if (!tk)
                    log::f("FUNC", "time: class TimeChanger NOT FOUND");
                if (tk && g_api.get_static_fields)
                {
                    void* stat = g_api.get_static_fields(tk);
                    if (stat && valid_addr(reinterpret_cast<std::uint64_t>(stat)))
                    {
                        // для STATIC-полей заголовок объекта не участвует —
                        // берём сырый оффсет FieldInfo
                        for (const char* fname : { "TimeValue", "time", "Time", "_time" })
                        {
                            const std::uint32_t f = raw_field(tk, fname);
                            if (f && f < 0x1000)
                            {
                                g_time_statics = stat;
                                g_time_off = f;
                                log::f("FUNC", "time: TimeChanger statics field '%s' off=0x%X",
                                       fname, f);
                                break;
                            }
                        }
                        if (!g_time_statics)
                            log::f("FUNC", "time: TimeChanger field NOT FOUND");
                    }
                }
            }
        }
    }

    void frame()
    {
        if (!api())
            return;

        using cache::get;
        auto snap = get();
        if (!snap || !snap->ready || !snap->local)
            return;
        const std::uint64_t local = snap->local;
        if (!valid_addr(local))
            return;

        void* player_klass = *reinterpret_cast<void**>(local);
        if (!valid_addr(reinterpret_cast<std::uint64_t>(player_klass)))
            return;

        resolve_tick(local, player_klass);

        const std::uint64_t now = GetTickCount64();
        float dt = 0.016f;
        if (g_last_ms && now > g_last_ms)
            dt = static_cast<float>(now - g_last_ms) / 1000.0f;
        g_last_ms = now;
        if (dt > 0.1f)
            dt = 0.1f;

        // ---------- Fake Admin: playerFlags |= 4 (vlone SetFlag(4)) ----------
        if (Menu::g_fakeAdmin)
        {
            static std::uint64_t last = 0;
            if (now - last > 500)
            {
                last = now;
                const std::uint64_t flags =
                    mem.read<std::uint64_t>(local + off::player::flags);
                if ((flags & 4ull) == 0)
                    mem.write<std::uint64_t>(local + off::player::flags, flags | 4ull);
            }
        }

        // ---------- Fly: ModelState.flags |= 0x5C (vlone SetFlying) ----------
        if (g_ms_off && g_ms_flags_off)
        {
            const std::uint64_t ms = mem.read<std::uint64_t>(local + g_ms_off);
            if (valid_addr(ms))
            {
                if (Menu::g_fly)
                {
                    const std::uint32_t f =
                        mem.read<std::uint32_t>(ms + g_ms_flags_off);
                    mem.write<std::uint32_t>(ms + g_ms_flags_off,
                                             (f & ~0x40u) | 0x5Cu);
                }
                else if (g_fly_prev)
                {
                    const std::uint32_t f =
                        mem.read<std::uint32_t>(ms + g_ms_flags_off);
                    mem.write<std::uint32_t>(ms + g_ms_flags_off, f & ~0x40u);
                }
            }
        }
        g_fly_prev = Menu::g_fly;

        // ---------- движение полёта: transform.set_position ----------
        if (Menu::g_fly && m_get_transform && m_get_position && m_set_position)
        {
            float dx = 0.f, dy = 0.f, dz = 0.f;
            if (GetAsyncKeyState(VK_SPACE) & 0x8000) dy += 1.f;
            if (GetAsyncKeyState(VK_CONTROL) & 0x8000) dy -= 1.f;
            float view[16]{};
            if (cache::read_view(view, 1.77f))
            {
                const float fx = -view[8], fy = -view[9], fz = -view[10];
                if (GetAsyncKeyState('W') & 0x8000) { dx += fx; dz += fz; dy += fy; }
                if (GetAsyncKeyState('S') & 0x8000) { dx -= fx; dz -= fz; dy -= fy; }
            }
            if (dx || dy || dz)
            {
                void* exc = nullptr;
                void* transform = g_api.invoke(m_get_transform,
                                        reinterpret_cast<void*>(local), nullptr, &exc);
                if (!exc && transform
                    && valid_addr(reinterpret_cast<std::uint64_t>(transform)))
                {
                    rust::vector3 pos{};
                    void* e2 = nullptr;
                    void* r2 = g_api.invoke(m_get_position, transform, nullptr, &e2);
                    if (!e2 && r2)
                    {
                        // Vector3 возвращается как Il2CppObject*-обёртка: данные
                        // после заголовка (16 байт); на случай «сырого» возврата
                        // пробуем оба смещения и валидируем разумность координат
                        const float* a = reinterpret_cast<const float*>(
                            static_cast<const char*>(r2) + 16);
                        const float* b = reinterpret_cast<const float*>(r2);
                        auto ok3 = [](const float* p)
                        {
                            return std::isfinite(p[0]) && std::isfinite(p[1])
                                && std::isfinite(p[2])
                                && std::fabs(p[0]) < 1e7f
                                && std::fabs(p[1]) < 1e7f
                                && std::fabs(p[2]) < 1e7f;
                        };
                        const float* p = ok3(a) ? a : (ok3(b) ? b : nullptr);
                        if (p)
                            pos = rust::vector3{ p[0], p[1], p[2] };
                    }
                    if (pos.sane())
                    {
                        const float sp = Menu::g_flySpeed * dt;
                        pos.x += dx * sp;
                        pos.y += dy * sp;
                        pos.z += dz * sp;
                        void* args[] = { &pos };
                        void* e3 = nullptr;
                        invoke(m_set_position, transform, args, &e3);
                    }
                }
            }
        }

        // ---------- SpinBot: yaw ввода ----------
        if (Menu::g_spin)
        {
            const std::uint64_t input =
                mem.read<std::uint64_t>(local + off::player::input);
            if (valid_addr(input))
            {
                float yaw = mem.read<float>(input + off::input::yaw);
                yaw += Menu::g_spinSpeed * dt;
                while (yaw > 180.f) yaw -= 360.f;
                while (yaw < -180.f) yaw += 360.f;
                mem.write<float>(input + off::input::yaw, yaw);
            }
        }

        // ---------- No Sway: aimSway/aimSwaySpeed = 0 (поля PlayerEyes) ----------
        if (Menu::g_noSway)
        {
            static std::uint32_t s_sway = 0, s_swaySpeed = 0;
            static bool s_tried = false;
            const std::uint64_t eyes =
                mem.read<std::uint64_t>(local + off::player::eyes);
            if (valid_addr(eyes))
            {
                void* ek = *reinterpret_cast<void**>(eyes);
                if (!s_tried && valid_addr(reinterpret_cast<std::uint64_t>(ek)))
                {
                    s_tried = true;
                    s_sway = inst_field(ek, "aimSway", player_klass);
                    s_swaySpeed = inst_field(ek, "aimSwaySpeed", player_klass);
                }
                if (s_sway)
                    mem.write<float>(eyes + s_sway, 0.f);
                if (s_swaySpeed)
                    mem.write<float>(eyes + s_swaySpeed, 0.f);
            }
        }

        // ---------- FOV: Camera.set_fieldOfView ----------
        if (Menu::g_fovOv && m_set_fov)
        {
            if (void* cam = unity_w2s::camera())
            {
                float v = Menu::g_fovOvVal;
                void* args[] = { &v };
                void* exc = nullptr;
                invoke(m_set_fov, cam, args, &exc);
            }
        }

        // ---------- Time Changer: statics + float-поле ----------
        if (Menu::g_timeChanger && g_time_statics && g_time_off)
        {
            const float v = Menu::g_timeVal;
            mem.write<float>(
                reinterpret_cast<std::uint64_t>(g_time_statics) + g_time_off, v);
        }
    }
}
