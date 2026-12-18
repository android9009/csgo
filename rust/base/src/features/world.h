#pragma once

#include <cstdint>

namespace world
{
    inline bool  time_on = false;
    inline float hour = 12.0f;
    inline bool  fov_on = false;
    inline float fov = 90.0f;
    inline bool  thick_on = false;
    inline float thick_value = 2.0f;

    void start();
    void stop();
}

