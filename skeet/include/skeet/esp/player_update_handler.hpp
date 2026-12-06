#pragma once
#include "other_config.hpp"
#include "skeet/effects/glow.hpp"
#include "skeet/network/update_observers.hpp"
#include <array>
#include <cstddef>

namespace skeet::esp {
class PlayerEspUpdateHandler final : public network::UpdateObserver {
public:
    PlayerEspUpdateHandler(engine::OwnerRegistryBinding, effects::GlowRuntime&);

private:
#if defined(_M_IX86) || defined(__i386__)
#define SKEET_ESP_MEMBER __thiscall
#define SKEET_ESP_FAST __fastcall
#else
#define SKEET_ESP_MEMBER
#define SKEET_ESP_FAST
#endif
    static void SKEET_ESP_MEMBER glow(void*);
    static void SKEET_ESP_MEMBER unchanged(void*);
    static void SKEET_ESP_FAST unchanged_player(void*, void*, std::uintptr_t, std::uintptr_t,
                                                std::uintptr_t);
    static void SKEET_ESP_FAST unchanged_view(void*, float*, float*, float*);
    static void SKEET_ESP_FAST unchanged_post(void*, void*);
    inline static constexpr network::UpdateObserverVtable entries_{
        {unchanged, unchanged, unchanged, glow, unchanged},
        unchanged_player,
        unchanged_view,
        unchanged_post};
#undef SKEET_ESP_MEMBER
#undef SKEET_ESP_FAST
    effects::GlowRuntime& glow_;
};
} // namespace skeet::esp
