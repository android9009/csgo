#pragma once
#include "other_config.hpp"
namespace skeet::effects { class GlowRuntime; }
namespace skeet::esp {
struct EspFrameOwner;
void reset_esp_frame_owner(EspFrameOwner&, effects::GlowRuntime&);
void initialize_esp_entity_models(EspFrameOwner&, effects::GlowRuntime&, const WorldEspConfig&,
                                  void* const& network_string_tables);
}
