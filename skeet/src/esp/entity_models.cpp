#include "skeet/esp/entity_models.hpp"
#include "skeet/effects/glow.hpp"
#include "skeet/esp/frame.hpp"
#include "skeet/engine/interface_call.hpp"
#include "skeet/events/game_events.hpp"

namespace skeet::esp {
namespace {
void* model_table(void* const& tables) { //433AE8B7, wanted9FE6B136
    const auto count = engine::invoke<std::int32_t>(tables, 5);
    for (std::int32_t index = 0; index < count; ++index) {
        auto* table = engine::invoke<void*>(tables, 4, index);
        if (!table)
            continue;
        const auto* name = engine::invoke<const char*>(table, 1);
        if (name && events::event_hash(name) == 0x9FE6B136u)
            return table;
    }
    return nullptr;
}
}
void reset_esp_frame_owner(EspFrameOwner& owner, effects::GlowRuntime& glow) {
    owner.frame.timer = 0;
    owner.state_6b4 = 0;
    owner.sounds.ring_model = -1;
    glow.bomb_handle = -1;
    owner.bomb_peak_damage = 500.0f;
    owner.frame.transient = 0;
    glow.weapons_active = false;
    glow.grenades_active = false;
    owner.pickups.count = 0;
    owner.notice_entity = -1;
}
void initialize_esp_entity_models(EspFrameOwner& owner, effects::GlowRuntime& glow,
                                  const WorldEspConfig&, void* const& tables) {
    reset_esp_frame_owner(owner, glow);
    auto* models = model_table(tables);
    if (!models) return;
    const auto count = engine::invoke<std::int32_t>(models, 3);
    for (std::int32_t index = 0; index < count; ++index) {
        const auto* name = engine::invoke<const char*>(models, 9, index);
        if (name && std::char_traits<char>::length(name) == 28 &&
            events::event_hash(name) == 0x58A15B00u)
            owner.defuse_kit_model = index;
    }
    owner.sounds.initialize_model_table(models);
}
} // namespace skeet::esp
