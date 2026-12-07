#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
namespace skeet::hud {
// Snapshots are captured once per accepted local command, not once per render
// frame. The pose formula and five choke samples match the supplied Lua.
struct ExtraIndicatorState {
    std::array<int,5> choked{};
    std::int32_t last_command = -1;
    float desync = 0;
    bool valid = false;
    void reset() noexcept { *this = {}; last_command=-1; }
    void record(std::int32_t command, int choke, std::uint32_t buttons, float pose) noexcept {
        if (command == last_command) return;
        last_command = command;
        for (std::size_t i=choked.size()-1;i>0;--i) choked[i]=choked[i-1];
        choked[0]=std::clamp(choke,0,64);
        valid=true;
        if (choke==0) {
            if (buttons & (1u<<5)) desync=0.f; // IN_USE
            else if (std::isfinite(pose)) desync=std::min(57.f,std::fabs(pose*120.f-60.f));
            else desync=0.f;
        }
    }
};
inline ExtraIndicatorState extra_indicator_state;
inline std::uint32_t indicator_gradient(std::uint32_t low, std::uint32_t high, float fraction) noexcept {
    if (!std::isfinite(fraction)) fraction=0;
    fraction=std::clamp(fraction,0.f,1.f);
    std::uint32_t result=0;
    for (int shift=0;shift<32;shift+=8) {
        const float a=float((low>>shift)&255), b=float((high>>shift)&255);
        result |= std::uint32_t(a+(b-a)*fraction+0.5f)<<shift;
    }
    return result;
}
}
