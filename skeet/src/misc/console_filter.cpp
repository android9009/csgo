#include "skeet/misc/console_filter.hpp"
#include "skeet/engine/interface_call.hpp"
#include "skeet/script/cvar_api.hpp"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstring>

namespace skeet::misc {
namespace {
ConsoleFilter* current = nullptr;
constexpr char filter_text[] = "[gamesense]";
void* find_interface() {
    const auto module = GetModuleHandleA("vstdlib.dll");
    if (!module) return nullptr;
    using Factory = void* (__cdecl*)(const char*, int*);
    const auto factory = reinterpret_cast<Factory>(GetProcAddress(module, "CreateInterface"));
    return factory ? factory("VEngineCvar007", nullptr) : nullptr;
}
const char* value_string(void* variable) {
    const auto* parent = static_cast<const std::byte*>(script::cvar_parent(variable));
    const char* value = nullptr;
    std::memcpy(&value, parent + 0x24, sizeof(value));
    return value ? value : "";
}
}
ConsoleFilter::ConsoleFilter(const std::uint8_t& enabled) noexcept : enabled_(enabled) { current = this; }
ConsoleFilter::~ConsoleFilter() {
    if (current == this) current = nullptr;
    restore();
}
void ConsoleFilter::restore() {
    if (!active_) return;
    // Preserve changes made by another component after our most recent update.
    if (GetModuleHandleA("vstdlib.dll") && GetModuleHandleA("engine.dll")) {
        if (std::strcmp(value_string(text_var_), filter_text) == 0)
            engine::invoke<void>(text_var_, 14, old_text_.c_str());
        if (script::cvar_int(enable_var_) == 1)
            script::set_cvar_raw_int(enable_var_, old_enable_);
    }
    active_ = false;
    enable_var_ = text_var_ = nullptr;
    old_text_.clear();
    next_update_ = 0;
}
void ConsoleFilter::update(bool force) {
    if (!enabled_) { restore(); return; }
    if (active_ && (!GetModuleHandleA("vstdlib.dll") || !GetModuleHandleA("engine.dll"))) {
        active_ = false; enable_var_ = text_var_ = nullptr; old_text_.clear();
    }
    const auto now = GetTickCount64();
    if (!force && active_ && now < next_update_) return;
    if (!active_) {
        auto* cvar = find_interface();
        if (!cvar) return;
        auto* enable = script::find_cvar(cvar, "con_filter_enable");
        auto* text = script::find_cvar(cvar, "con_filter_text");
        if (!enable || !text || engine::invoke<bool>(enable, 1) || engine::invoke<bool>(text, 1)) return;
        enable_var_ = enable; text_var_ = text;
        old_enable_ = script::cvar_int(enable);
        old_text_ = value_string(text);
        active_ = true;
    }
    script::set_cvar_raw_int(enable_var_, 1);
    engine::invoke<void>(text_var_, 14, filter_text);
    next_update_ = now + 1000;
}
void tick_console_filter() { if (current) current->update(); }
bool console_filter_active() noexcept { return current && current->active(); }
}
