#include "skeet/esp/player_update_handler.hpp"
#include "skeet/engine/interface_call.hpp"
#include <cstring>

#pragma STDC FENV_ACCESS ON

namespace skeet::esp {
PlayerEspUpdateHandler::PlayerEspUpdateHandler(engine::OwnerRegistryBinding registry,
                                               effects::GlowRuntime& glow)
    : glow_(glow) {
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
