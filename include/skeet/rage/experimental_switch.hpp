#pragma once
#include <cstdint>

namespace skeet::rage {
struct ExperimentalSwitch {
    const std::uint8_t* value = nullptr;
    const std::uint8_t* master = nullptr;

    constexpr ExperimentalSwitch() = default;
    constexpr ExperimentalSwitch(const std::uint8_t* option, const std::uint8_t* parent = nullptr)
        : value(option), master(parent) {}

    // Экспериментальный RAGE удалён: переключатель всегда выключен, поэтому
    // ни одна экспериментальная ветка (animation/extrapolated pose/resolver)
    // не включается даже сохранённым конфигом или Lua-скриптом.
    explicit operator bool() const noexcept {
        (void)value;
        (void)master;
        return false;
    }
};
}
