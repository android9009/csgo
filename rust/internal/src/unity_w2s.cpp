// Резолв il2cpp-экспортов GameAssembly и вызов Camera.WorldToScreenPoint.
// По мотивам Universal-Unity-ESP / il2CPP-Bridge: интернал-ESP не строит
// матрицу сам, а спрашивает проекцию у движка.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>

#include "unity_w2s.h"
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

        fn_class_get_method p_get_method = nullptr;
        fn_runtime_invoke p_invoke = nullptr;
        fn_object_unbox p_unbox = nullptr;
        bool g_exports_done = false;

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
            g_exports_done = (p_get_method && p_invoke);
        }

        bool resolve_camera()
        {
            if (g_camera && g_method)
                return true;
            if (!p_get_method || !mem.attached() || !mem.base())
                return false;

            const std::uint64_t statics =
                rust::statics(mem.base(), off::klass::MainCamera);
            if (!statics)
                return false;
            const std::uint64_t cam =
                mem.read<std::uint64_t>(statics + off::camera::camera_object);
            if (!valid_addr(cam))
                return false;

            void* klass = *reinterpret_cast<void**>(cam);
            if (!valid_addr(reinterpret_cast<std::uint64_t>(klass)))
                return false;

            const void* m = p_get_method(klass, "WorldToScreenPoint", 1);
            if (!m)
                return false;

            g_camera = reinterpret_cast<void*>(cam);
            g_method = m;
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
}
