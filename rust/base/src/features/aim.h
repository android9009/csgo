#pragma once

#include <atomic>
#include "../sdk/rust.h"

namespace aim
{
    void start();
    void stop();
    bool running();

    extern std::atomic<bool> g_have_target;
    extern std::atomic<rust::vector3> g_target;
}

