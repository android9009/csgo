#ifndef NEVERLOSE_DORMANT_AIMBOT_H
#define NEVERLOSE_DORMANT_AIMBOT_H

#include <cstddef>
#include <cstdint>

namespace nl_menu { struct Node; }

// Custom dormant aimbot plumbing.
//
// The cheat's own "Dormant Aimbot" checkbox (Aimbot > Ragebot > Main, label hash
// 0x462E0606) is turned invisible and pinned to "off" through its own override
// bytes, so neither the menu, a bind nor a config can re-enable the native
// behaviour. The same node keeps its keybind: every change of its stored value is
// forwarded to the loader's own "dormant aimbot" row (lower case, so it is
// obvious which row is ours), which drives the custom
// implementation (neverlose/shared_esp.cpp + the dormant_aimbot Lua library).
namespace dormant_aimbot
{
    using InstallHookFn = bool (*)(uintptr_t address, void* replacement,
        void** trampoline, size_t nop_bytes);

    constexpr uint32_t Hash(const char* text)
    {
        uint32_t value = 5381;
        while (*text)
            value = value * 33u + static_cast<unsigned char>(*text++);
        return value;
    }

    // Name of the loader's own row (unique child hash inside the Ragebot Main card).
    constexpr uint32_t SettingsRowHash = Hash("govnolose_dormant_aimbot");

    // Hash of the native "Dormant Aimbot" label from the image catalogue.
    constexpr uint32_t NativeLabelHash = 0x462E0606u;

    bool Install(InstallHookFn installer);

    // True while the custom row is checked.
    bool Enabled();
    void SetEnabled(bool value);

    // Draws the loader's checkbox; registered as a callback row next to the
    // native one.
    bool __fastcall RenderRow(nl_menu::Node* node, void* arguments);

    // Periodical reconciliation (bind forwarding, hiding, state sync). The module
    // runs it from its own worker; exposed for the menu hook as well.
    void Poll();
}

#endif // NEVERLOSE_DORMANT_AIMBOT_H
