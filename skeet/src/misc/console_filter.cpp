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
    // Do not overwrite changes made by the player or another component.
    if (GetModuleHandleA("vstdlib.dll") && GetModuleHandleA("engine.dll")) {
        if (script::cvar_int(enable_var_) == 1 && std::strcmp(value_string(enable_var_), "1") == 0)
            engine::invoke<void>(enable_var_, 14, old_enable_.c_str());
        if (std::strcmp(value_string(text_var_), filter_text) == 0)
            engine::invoke<void>(text_var_, 14, old_text_.c_str());
    }
    active_ = false;
    enable_var_ = text_var_ = nullptr;
    old_enable_.clear(); old_text_.clear(); next_update_ = 0;
}
void ConsoleFilter::before_signon() {
    gate_.before_signon();
    in_game_ = false;
    restore();
}
void ConsoleFilter::after_signon(int state, bool succeeded) noexcept {
    gate_.after_signon(state, succeeded);
    // A new connection may retry after an external override or a refused setter.
    if (state == 6 && succeeded) relinquished_ = false;
}
void ConsoleFilter::tick(void* engine) {
    in_game_ = engine && engine::invoke<bool>(engine, 26);
    update();
}
void ConsoleFilter::update(bool force) {
    if (!enabled_) { restore(); relinquished_ = false; return; }
    if (!gate_.allows(in_game_)) { restore(); return; }
    if (active_ && (!GetModuleHandleA("vstdlib.dll") || !GetModuleHandleA("engine.dll"))) {
        active_ = false; enable_var_ = text_var_ = nullptr; old_enable_.clear(); old_text_.clear();
    }
    const auto now = GetTickCount64();
    if (!force && now < next_update_) return;
    next_update_ = now + 1000;
    if (active_) {
        // Respect changes made elsewhere instead of forcing values every frame.
        if (script::cvar_int(enable_var_) != 1 || std::strcmp(value_string(enable_var_), "1") != 0 ||
            std::strcmp(value_string(text_var_), filter_text) != 0) {
            restore(); relinquished_ = true;
        }
        return;
    }
    if (relinquished_) return;
    auto* cvar = find_interface();
    if (!cvar) return;
    auto* enable = script::find_cvar(cvar, "con_filter_enable");
    auto* text = script::find_cvar(cvar, "con_filter_text");
    if (!enable || !text || engine::invoke<bool>(enable, 1) || engine::invoke<bool>(text, 1)) return;
    enable_var_ = enable; text_var_ = text;
    old_enable_ = value_string(enable);
    old_text_ = value_string(text);
    active_ = true;
    // Use the engine setters: do not modify encoded fields, flags or callbacks.
    engine::invoke<void>(text_var_, 14, filter_text);
    engine::invoke<void>(enable_var_, 14, "1");
    if (script::cvar_int(enable_var_) != 1 || std::strcmp(value_string(enable_var_), "1") != 0 ||
        std::strcmp(value_string(text_var_), filter_text) != 0) {
        restore(); relinquished_ = true;
    }
}
void tick_console_filter(void* engine) { if (current) current->tick(engine); }
void console_filter_before_signon() { if (current) current->before_signon(); }
void console_filter_after_signon(int state, bool succeeded) noexcept {
    if (current) current->after_signon(state, succeeded);
}
bool console_filter_active() noexcept { return current && current->active(); }
}
