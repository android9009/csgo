#pragma once
#include "skeet/skins/config.hpp"
#include "skeet/skins/browser_counters.hpp"
#include "skeet/skins/browser_team_attributes.hpp"
#include <map>
#include "skeet/skins/team_loadout.hpp"
#include "skeet/skins/apply.hpp"
#include "skeet/skins/refresh.hpp"
#include "skeet/skins/sticker_runtime.hpp"
#include "skeet/engine/offset_storage.hpp"
#include <cstddef>
#include <cstdint>

namespace skeet::skins {
struct NativeInventoryBindings {
    void* const& engine_client; // live 4346A514
    void* const& resolver; // owner's capture of4346A890 at43490315, receiver+4
    const std::byte* const& counter_rows; // live 43467EF4, first row +4
    const std::int32_t* const& counters; // live 434670C4
    const engine::NativeOffsetGlobals& offsets;
    ConfigLink* config_registry = nullptr;
};

// Concrete entity-update receiver for 4347030C slot1. The incoming engine
// snapshot has eight-byte entries at +44 and its signed count at +4044.
// No semantic entity resolver or feature-level write callback is substituted.
class NativeInventoryRuntime {
public:
    NativeInventoryRuntime(const WeaponSkinsConfig& settings, NativeInventoryBindings bindings,
                           CounterRandom& random, WeaponRefresh& refresh);
    ~NativeInventoryRuntime();
    void prepare_stickers(void* local_player);
    void process(void* local_player, std::uintptr_t incoming); // complete 4339D6B2
private:
    std::int32_t stattrak_counter(void* item);
    const WeaponSkinsConfig& settings_;
    NativeInventoryBindings bindings_;
    CounterRandom& random_;
    WeaponRefresh& refresh_;
    StickerRuntime stickers_;
    struct AppliedCounter { int definition, paint, team, configured; };
    std::map<void*, AppliedCounter> applied_counters_;
};
// Rebuild the local weapon target set independently of packet delta contents.
void prepare_local_weapon_stickers(void* local_player);
} // namespace skeet::skins
