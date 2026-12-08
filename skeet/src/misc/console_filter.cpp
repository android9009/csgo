#include "skeet/misc/console_filter.hpp"
#include "skeet/misc/console_filter_policy.hpp"
#include "skeet/engine/interface_call.hpp"
#include "skeet/script/cvar_api.hpp"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstring>

namespace skeet::misc {
namespace {
ConsoleFilter* current = nullptr;
// The producer is not in the recovered source. Filter this one message at the
// engine console boundary rather than disabling diagnostic or Rage logging.
constexpr char debug_text[] = "invaliding client ticks:";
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
    // Restore only values still owned by us. Never undo another writer's change.
    if (GetModuleHandleA("vstdlib.dll") && GetModuleHandleA("engine.dll")) {
        if (changed_enable_ && std::strcmp(value_string(enable_var_), "1") == 0)
            engine::invoke<void>(enable_var_, 14, old_enable_.c_str());
        if (changed_text_ && std::strcmp(value_string(text_var_), applied_text_.c_str()) == 0)
            engine::invoke<void>(text_var_, 14, old_text_.c_str());
        if (changed_out_ && std::strcmp(value_string(out_var_), debug_text) == 0)
            engine::invoke<void>(out_var_, 14, old_out_.c_str());
    }
    active_ = false;
    enable_var_ = text_var_ = out_var_ = nullptr;
    old_enable_.clear(); old_text_.clear(); old_out_.clear(); applied_text_.clear();
    changed_enable_ = changed_text_ = changed_out_ = false;
    next_update_ = 0;
}
void ConsoleFilter::update(bool force) {
    const bool requested = enabled_ != 0;
    if (requested != selected_) {
        restore();
        relinquished_ = false;
        selected_ = requested;
        force = true;
    }
    if (active_ && (!GetModuleHandleA("vstdlib.dll") || !GetModuleHandleA("engine.dll"))) {
        active_ = false; enable_var_ = text_var_ = out_var_ = nullptr;
        old_enable_.clear(); old_text_.clear(); old_out_.clear(); applied_text_.clear();
        changed_enable_ = changed_text_ = changed_out_ = false;
    }
    const auto now = GetTickCount64();
    if (!force && now < next_update_) return;
    next_update_ = now + 1000;
    if (active_) {
        // Respect external changes rather than continually fighting the console.
        if (script::cvar_int(enable_var_) != 1 ||
            std::strcmp(value_string(enable_var_), "1") != 0 ||
            std::strcmp(value_string(text_var_), applied_text_.c_str()) != 0 ||
            (changed_out_ && std::strcmp(value_string(out_var_), debug_text) != 0)) {
            restore(); relinquished_ = true;
        }
        return;
    }
    if (relinquished_) return;
    auto* cvar = find_interface();
    if (!cvar) return;
    auto* enable = script::find_cvar(cvar, "con_filter_enable");
    auto* text = script::find_cvar(cvar, "con_filter_text");
    auto* out = script::find_cvar(cvar, "con_filter_text_out");
    if (!enable || !text || engine::invoke<bool>(enable, 1) || engine::invoke<bool>(text, 1)) return;
    const int prior_mode = script::cvar_int(enable);
    // Respect other filter modes and existing user exclusion strings unless
    // the user explicitly enabled the existing Gamesense-only filter.
    const bool out_usable = out && !engine::invoke<bool>(out, 1) && !*value_string(out);
    const auto plan = console_filter_plan(requested, prior_mode, value_string(text), out_usable);
    if (!plan.apply) return;
    enable_var_ = enable; text_var_ = text; out_var_ = out;
    old_enable_ = value_string(enable); old_text_ = value_string(text);
    old_out_ = out_usable ? value_string(out) : "";
    if (plan.include.empty()) applied_text_.clear();
    else applied_text_.assign(plan.include.data(), plan.include.size());
    changed_enable_ = std::strcmp(old_enable_.c_str(), "1") != 0;
    changed_text_ = old_text_ != applied_text_;
    changed_out_ = plan.exclude_debug;
    active_ = true;
    // Use the engine setters; no writes to encoded fields or callbacks.
    if (changed_text_) engine::invoke<void>(text_var_, 14, applied_text_.c_str());
    if (changed_out_) engine::invoke<void>(out_var_, 14, debug_text);
    if (changed_enable_) engine::invoke<void>(enable_var_, 14, "1");
    if (script::cvar_int(enable_var_) != 1 || std::strcmp(value_string(enable_var_), "1") != 0 ||
        std::strcmp(value_string(text_var_), applied_text_.c_str()) != 0 ||
        (changed_out_ && std::strcmp(value_string(out_var_), debug_text) != 0)) {
        restore(); relinquished_ = true;
    }
}
void tick_console_filter() { if (current) current->update(); }
bool console_filter_active() noexcept { return current && current->active(); }
}
