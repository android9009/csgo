// Резолв il2cpp-экспортов GameAssembly и вызов Camera.WorldToScreenPoint.
// По мотивам Universal-Unity-ESP / il2CPP-Bridge: интернал-ESP не строит
// матрицу сам, а спрашивает проекцию у движка.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>
#include <cstddef>

#include "unity_w2s.h"
#include "log.h"
#include "memory.h"
#include "offsets.h"
#include "rust.h"

namespace unity_w2s
{
    namespace
    {
        using fn_class_get_method = const void* (*)(void* klass, const char* name, int args);
        using fn_runtime_invoke = void* (*)(const void* method, void* obj,
                                            void** params, void** exc);
        using fn_object_unbox = void* (*)(void* obj);
        using fn_domain_get = void* (*)();
        using fn_domain_get_assemblies = void* (*)(void* domain, std::size_t* count);
        using fn_assembly_get_image = void* (*)(void* assembly);
        using fn_class_from_name = void* (*)(void* image, const char* ns, const char* name);

        fn_class_get_method p_get_method = nullptr;
        fn_runtime_invoke p_invoke = nullptr;
        fn_object_unbox p_unbox = nullptr;
        fn_domain_get p_domain_get = nullptr;
        fn_domain_get_assemblies p_domain_get_assemblies = nullptr;
        fn_assembly_get_image p_assembly_get_image = nullptr;
        fn_class_from_name p_class_from_name = nullptr;
        bool g_exports_done = false;

        // Cursor (static-свойства): класс + методы резолвятся один раз
        void* g_cursor_class = nullptr;
        const void* g_set_visible = nullptr;
        const void* g_set_lock = nullptr;
        bool g_cursor_tried = false;

        void* g_camera = nullptr;      // managed UnityEngine.Camera*
        const void* g_method = nullptr; // MethodInfo* WorldToScreenPoint(Vector3)

        void resolve_exports()
        {
            if (g_exports_done)
                return;
            const HMODULE ga = GetModuleHandleW(L"GameAssembly.dll");
            if (!ga)
                return; // модуля ещё нет — попробуем в следующем кадре
            p_get_method = reinterpret_cast<fn_class_get_method>(
                GetProcAddress(ga, "il2cpp_class_get_method_from_name"));
            p_invoke = reinterpret_cast<fn_runtime_invoke>(
                GetProcAddress(ga, "il2cpp_runtime_invoke"));
            p_unbox = reinterpret_cast<fn_object_unbox>(
                GetProcAddress(ga, "il2cpp_object_unbox"));
            p_domain_get = reinterpret_cast<fn_domain_get>(
                GetProcAddress(ga, "il2cpp_domain_get"));
            p_domain_get_assemblies = reinterpret_cast<fn_domain_get_assemblies>(
                GetProcAddress(ga, "il2cpp_domain_get_assemblies"));
            p_assembly_get_image = reinterpret_cast<fn_assembly_get_image>(
                GetProcAddress(ga, "il2cpp_assembly_get_image"));
            p_class_from_name = reinterpret_cast<fn_class_from_name>(
                GetProcAddress(ga, "il2cpp_class_from_name"));
            g_exports_done = (p_get_method && p_invoke);
            log::f("W2S", "il2cpp exports: method=%d invoke=%d unbox=%d domain=%d",
                   p_get_method ? 1 : 0, p_invoke ? 1 : 0, p_unbox ? 1 : 0,
                   p_domain_get ? 1 : 0);
        }

        bool resolve_cursor()
        {
            if (g_cursor_tried)
                return g_set_visible && g_set_lock;
            g_cursor_tried = true;

            if (!p_domain_get || !p_domain_get_assemblies
                || !p_assembly_get_image || !p_class_from_name || !p_get_method)
                return false;

            void* domain = p_domain_get();
            if (!domain)
                return false;
            std::size_t count = 0;
            void** assemblies = static_cast<void**>(p_domain_get_assemblies(domain, &count));
            if (!assemblies || !count)
                return false;

            for (std::size_t i = 0; i < count && !g_cursor_class; ++i)
            {
                void* image = p_assembly_get_image(assemblies[i]);
                if (image)
                    g_cursor_class = p_class_from_name(image, "UnityEngine", "Cursor");
            }
            if (!g_cursor_class)
                return false;

            g_set_visible = p_get_method(g_cursor_class, "set_visible", 1);
            g_set_lock = p_get_method(g_cursor_class, "set_lockState", 1);
            log::f("CURSOR", "Cursor class=%d set_visible=%d set_lockState=%d",
                   g_cursor_class ? 1 : 0, g_set_visible ? 1 : 0,
                   g_set_lock ? 1 : 0);
            return g_set_visible && g_set_lock;
        }

        bool resolve_camera()
        {
            if (g_camera && g_method)
                return true;

            // логируем только СМЕНУ причины отказа (без спама каждый кадр)
            static int last_fail = -1;
            auto fail = [](int why)
            {
                if (last_fail != why)
                {
                    last_fail = why;
                    static const char* names[] = {
                        "no exports", "no GameAssembly/mem", "MainCamera statics=0",
                        "camera ptr invalid", "klass invalid",
                        "WorldToScreenPoint NOT FOUND"
                    };
                    log::f("W2S", "camera resolve FAIL: %s",
                           names[why < 6 ? why : 5]);
                }
                return false;
            };

            if (!p_get_method || !mem.attached() || !mem.base())
                return fail(0);
            if (!p_get_method)
                return fail(0);

            const std::uint64_t statics =
                rust::statics(mem.base(), off::klass::MainCamera);
            if (!statics)
                return fail(2);
            const std::uint64_t cam =
                mem.read<std::uint64_t>(statics + off::camera::camera_object);
            if (!valid_addr(cam))
                return fail(3);

            void* klass = *reinterpret_cast<void**>(cam);
            if (!valid_addr(reinterpret_cast<std::uint64_t>(klass)))
                return fail(4);

            const void* m = p_get_method(klass, "WorldToScreenPoint", 1);
            if (!m)
                return fail(5);

            g_camera = reinterpret_cast<void*>(cam);
            g_method = m;
            log::f("W2S", "camera=%p method=WorldToScreenPoint OK", g_camera);
            return true;
        }
    }

    bool ready()
    {
        resolve_exports();
        return resolve_camera();
    }

    bool project(float x, float y, float z, float W, float H,
                 float& out_x, float& out_y)
    {
        if (!ready())
            return false;

        struct v3 { float x, y, z; } pos{ x, y, z };
        void* args[] = { &pos };
        void* exc = nullptr;
        void* boxed = p_invoke(g_method, g_camera, args, &exc);

        if (exc || !boxed)
        {
            // метод отвалился (смена сцены/камеры) — пересоберём в следующем кадре
            g_camera = nullptr;
            g_method = nullptr;
            return false;
        }

        const char* raw = p_unbox
            ? static_cast<const char*>(p_unbox(boxed))
            : static_cast<const char*>(boxed) + 0x10; // Il2CppObject: klass+monitor
        const float* r = reinterpret_cast<const float*>(raw);
        if (!r)
            return false;

        const float sx = r[0];
        const float sy = H - r[1]; // Unity: origin внизу слева — переворачиваем
        const float sz = r[2];     // >0 = перед камерой
        if (!(sz > 0.0f) || sx != sx || sy != sy)
            return false;

        out_x = sx;
        out_y = sy;
        return true;
    }

    void* camera()
    {
        resolve_exports();
        resolve_camera();
        return g_camera;
    }

    void* camera_klass()
    {
        resolve_exports();
        resolve_camera();
        if (!g_camera)
            return nullptr;
        return *reinterpret_cast<void**>(g_camera);
    }

    bool cursor(bool visible, int lock_mode)
    {
        resolve_exports();
        if (!resolve_cursor())
            return false;

        // static-методы → obj = nullptr
        unsigned char vis = visible ? 1 : 0;
        void* args_vis[] = { &vis };
        void* exc = nullptr;
        p_invoke(g_set_visible, nullptr, args_vis, &exc);
        if (exc)
            return false;

        int mode = lock_mode;
        void* args_lock[] = { &mode };
        exc = nullptr;
        p_invoke(g_set_lock, nullptr, args_lock, &exc);
        return exc == nullptr;
    }
}
