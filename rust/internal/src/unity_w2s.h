#pragma once
// World-to-screen через собственный Unity (как в интернал-чатах):
// Camera.WorldToScreenPoint вызывается из GameAssembly по il2cpp-экспортам.
// Работает только из главного потока игры (Present) — так и вызываем.

namespace unity_w2s
{
    // ленивый резолв: экспорты il2cpp + класс камеры + метод (1 арг)
    bool ready();

    // проекция точки; false — за камерой / ошибка вызова (тогда фолбэк на матрицу)
    bool project(float x, float y, float z, float W, float H, float& out_x, float& out_y);

    // Cursor.visible / Cursor.lockState через il2cpp (0 = None, 1 = Locked).
    // false — класс/метод не резолвнулся (тогда только Win32-фолбэк).
    bool cursor(bool visible, int lock_mode);

    // текущая managed-камера / её Il2CppClass* (для functions.cpp);
    // nullptr — пока не резолвнулась (вызвать после ready())
    void* camera();
    void* camera_klass();
}
