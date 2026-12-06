#include "skeet/esp/tablet_upgrade.hpp"
#include "skeet/engine/interface_call.hpp"
#include <cstring>

#pragma STDC FENV_ACCESS ON

namespace skeet::esp {
// Kept as no-op entry points for the existing observer ABI. Old configs must
// not reactivate the removed VISUALS tablet feature or restore stale fields.
void prepare_tablet_upgrade(TabletUpgradeState&, const TabletUpgradeBindings&) {}
void restore_tablet_upgrade(TabletUpgradeState&, const TabletUpgradeBindings&) {}

PlayerEspUpdateHandler::PlayerEspUpdateHandler(engine::OwnerRegistryBinding registry,
                                               TabletUpgradeState& state,
                                               const TabletUpgradeBindings& bindings,
                                               effects::GlowRuntime& glow)
    : state_(state), bindings_(bindings), glow_(glow) {
    network::register_update_observer(registry, *this);
    vtable = &entries_;
}
#if defined(_M_IX86) || defined(__i386__)
#define SKEET_ESP_MEMBER __thiscall
#define SKEET_ESP_FAST __fastcall
#else
#define SKEET_ESP_MEMBER
#define SKEET_ESP_FAST
#endif
void SKEET_ESP_MEMBER PlayerEspUpdateHandler::prepare(void* object) {
    auto& self =
        *static_cast<PlayerEspUpdateHandler*>(static_cast<network::UpdateObserver*>(object));
    prepare_tablet_upgrade(self.state_, self.bindings_);
}
void SKEET_ESP_MEMBER PlayerEspUpdateHandler::restore(void* object) {
    auto& self =
        *static_cast<PlayerEspUpdateHandler*>(static_cast<network::UpdateObserver*>(object));
    restore_tablet_upgrade(self.state_, self.bindings_);
}
void SKEET_ESP_MEMBER PlayerEspUpdateHandler::glow(void* object) {
    static_cast<PlayerEspUpdateHandler*>(static_cast<network::UpdateObserver*>(object))
        ->glow_.update();
}
void SKEET_ESP_MEMBER PlayerEspUpdateHandler::unchanged(void*) {} //433CCE8E
void SKEET_ESP_FAST PlayerEspUpdateHandler::unchanged_player(void*, void*, std::uintptr_t,
                                                             std::uintptr_t, std::uintptr_t) {
} //4337D653
void SKEET_ESP_FAST PlayerEspUpdateHandler::unchanged_view(void*, float*, float*, float*) {
} //4334A269
void SKEET_ESP_FAST PlayerEspUpdateHandler::unchanged_post(void*, void*) {} //433CCE8E
#undef SKEET_ESP_MEMBER
#undef SKEET_ESP_FAST
} // namespace skeet::esp
