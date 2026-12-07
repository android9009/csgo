#pragma once
#include <cstdint>
namespace skeet::misc {
// Menu-owned configuration pointers; used only by the Lua CVar setters.
struct ViewmodelLuaOverride {
    const std::uint8_t* enabled = nullptr;
    const std::uint8_t* position = nullptr;
    const std::uint8_t* fov = nullptr;
    const std::uint8_t* bob = nullptr;
};
inline ViewmodelLuaOverride viewmodel_lua_override;
}
