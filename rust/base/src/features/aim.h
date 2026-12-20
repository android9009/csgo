#pragma once

#include <atomic>
#include "../sdk/rust.h"

namespace aim
{
    void start();
    void stop();
    bool running();

    // общий конфиг: заполняется меню (внешним или внутренним) и читается
    // рабочим потоком аима — так aim.cpp не зависит от конкретного меню
    struct config final
    {
        bool  enabled = false;
        int   method = 0;        // 0 = memory, 1 = silent
        int   hitbox = 0;
        float fov = 180.0f;
        float silentFov = 720.0f;
        float smooth = 4.0f;
        int   key = 0;           // 0 = NONE (всегда активен)
        int   keyMode = 2;       // 0 toggle, 1 hold, 2 always, 3 off
        bool  ignoreSleep = true;
        bool  ignoreWounded = false;
        bool  ignoreTeam = true;
        bool  ignoreNpc = true;
    };

    extern config cfg;

    extern std::atomic<bool> g_have_target;
    extern std::atomic<rust::vector3> g_target;
}
