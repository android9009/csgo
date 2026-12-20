#ifndef NEVERLOSE_RAGEBOT_CONTROLS_H
#define NEVERLOSE_RAGEBOT_CONTROLS_H

#include <cstddef>
#include <cstdint>

namespace ragebot_controls
{
    using HookInstaller = bool(*)(uintptr_t, void*, void**, size_t nop_bytes);
    // Call only after ragebot_shots::Install succeeds and before native menu
    // construction. Each native sidebar owns its rows; gameplay getters use
    // only the fully registered sidebar published by the native global pointer.
    bool Install(HookInstaller install_hook);
    bool Ready();
    bool DirectShot();
    bool DirectShotIgnoreMinDamage();
    bool ForceShot(unsigned weapon_context);
    bool BacktrackFix();
    bool BacktrackCustomFallback();
}

#endif
