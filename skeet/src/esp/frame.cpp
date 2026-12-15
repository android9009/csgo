#include "skeet/esp/frame.hpp"
#include "skeet/esp/world_engine.hpp"
#include "skeet/esp/player_engine.hpp"
#include "skeet/engine/interface_call.hpp"
#include "detail.hpp"
#include <cstring>

#pragma STDC FENV_ACCESS ON

namespace skeet::esp {
void draw_esp_frame(ui::RenderQueue& queue, EspFrameOwner& owner, std::int32_t& cursor,
                    const EspFrameContext& c) {
    begin_player_frame(owner.frame, c.player_config.activation.value.binding, c.keys,
                       c.players.absolute_frame_time());
    owner.frame.activation = owner.frame.activation && c.player_config.enabled.value;
    const bool team_activation = c.teammate_config
        ? c.teammate_config->enabled.value && hotkey_active(c.teammate_config->activation.value.binding, c.keys)
        : bool(owner.frame.activation);
    if (c.world_config.bomb.enabled.value && hotkey_active(c.world_config.bomb_key.value.binding, c.keys) && c.world_config.bomb_timer.value && owner.frame.timer > 0.0f &&
        owner.notice_entity != -1) {
        const auto site = c.entities.bomb_site(owner.notice_entity);
        const auto fraction =
            detail::sse_min(detail::sse_max((3.0f - owner.frame.timer) / 3.0f, 0.0f), 1.0f);
        if (c.draw.scripts)
            draw_indicator(*c.draw.scripts, queue, cursor, {&site, 1}, 0xFF69F3FCu,
                           c.indicator_layout, c.entities.indicator_texture(), fraction);
        else
            draw_indicator(queue, cursor, {&site, 1}, 0xFF69F3FCu, c.indicator_layout,
                           c.entities.indicator_texture(), fraction);
    }
    c.world_config.item_models.clear();
    auto* initial_view = effective_view_player(c.players);
    if (!initial_view)
        return;
    WorldEntityScan collected, dropped_grenades;
    std::array<WorldEntity, 65> dropped_entities;
    const auto highest = c.entities.highest_entity_index();
    const auto world_maximum_players = c.entities.maximum_players();
    // Key state is one snapshot for the whole frame; resolve the dropped-weapon
    // scan once instead of once per world entity.
    const auto dropped_scan_options = c.world_config.dropped_weapon_enable.value &&
            hotkey_active(c.world_config.dropped_weapon_key.value.binding, c.keys)
        ? std::uint32_t(c.world_config.dropped_weapons.value)
        : 0u;
    for (auto index = world_maximum_players + 1; index < highest; ++index) {
        if (std::uint32_t(index) & 0xFFFF0000u)
            continue;
        auto* entity = c.entities.by_index(index);
        if (!entity)
            continue;
        if (c.entities.dormant(entity))
            continue;
        const auto class_index = c.entities.client_class_index(entity);
        const bool registered = class_index < owner.class_handlers.size() &&
                                owner.class_handlers[class_index] != EntityOverlayHandler::none;
        if (registered) {
            const auto handler = owner.class_handlers[class_index];
            if (handler == EntityOverlayHandler::hostage || handler == EntityOverlayHandler::planted_bomb)
                c.world_config.item_models.add(handler == EntityOverlayHandler::planted_bomb,
                                              reinterpret_cast<std::uintptr_t>(entity) + 4u);
            c.entities.dispatch(queue, owner, cursor, c, *initial_view, entity, handler);
            continue;
        }
        // This branch already captured an absent class handler. The native
        // owner has no deferred specialized vector and does not look it up
        // again after the IsWeapon engine call.
        c.entities.collect_dropped(collected, dropped_grenades, dropped_entities, entity, index,
                                   dropped_scan_options, owner, c);
    }
    draw_dropped_entities(queue, collected, c.world_config, c.dropped, c.entities);
    draw_dropped_grenades(queue, dropped_grenades, c.world_config, c.dropped, c.entities);
    // Local ESP is independent of the enemy/teammate paths, which intentionally
    // reject the current view player. Draw only a live, actual local entity.
    const bool local_thirdperson = c.camera_input && *c.camera_input &&
        engine::invoke<std::int32_t>(*c.camera_input, 32, std::int32_t(-1)) != 0;
    if (local_thirdperson && c.local_config && c.local_config->enabled.value &&
        hotkey_active(c.local_config->activation.value.binding, c.keys)) {
        auto* local = c.players.local();
        if (local && local == initial_view && c.players.is_player(*local) &&
            c.players.life(*local) == 0 && !c.players.dormant(*local) &&
            !c.players.suppressed(*local)) {
            const auto index = c.players.index(*local);
            if (index > 0 && index <= 64) {
              if (auto* cached = owner.players.cache.get(std::uint32_t(index))) {
                auto& shared = *cached;
                auto& geometry = shared.geometry;
                update_player_geometry(geometry, *local, c.players, c.players.origin(*local));
                geometry.alpha = 1.0f;
                shared.cached_definition = 0;
                const auto handle = c.players.active_weapon(*local);
                if (handle != -1)
                    if (auto* weapon = c.players.weapon(handle))
                        shared.cached_definition = c.players.definition(*weapon);
                const PreparedPlayer prepared{PreparedPlayerStage::overlay, local, local, &geometry,
                                              index, false, true, &shared};
                const std::uint8_t no_money = 0;
                const PlayerDrawContext draw{c.draw.projection, c.draw.cache, c.draw.camera_fov,
                    no_money, c.draw.flags, c.draw.icons, c.draw.names, c.draw.scripts,
                    c.draw.script_flags};
                queue.set_alpha(1.0f);
                draw_live_prepared_player(queue, *c.local_config, c.world_config, prepared, draw, c.players);
              }
            }
        }
    }
    const auto maximum_players = c.players.maximum_players();
    for (std::int32_t slot = 1; slot < maximum_players; ++slot) {
        const bool blocked =
            c.player_adjustments.records[std::uint32_t(slot)].adjustments.disable_visuals != 0;
        auto* target = c.players.by_index(slot);
        if (target && target == c.players.local()) continue;
        const bool teammate = target && target != initial_view && c.players.is_player(*target) &&
            !(c.players.dormant(*target) ? dormant_enemy(initial_view, target, c.players)
                                        : live_enemy(initial_view, target, c.players));
        const auto& config = teammate && c.teammate_config ? *c.teammate_config : c.player_config;
        const auto prepared =
            prepare_live_player(queue, owner.players, config, c.world_config, c.players,
                                initial_view, slot, teammate ? team_activation : bool(owner.frame.activation), blocked);
        if (prepared.stage == PreparedPlayerStage::observer_panel) {
            draw_live_observer(queue, owner.frame, c.players, initial_view, prepared);
        } else if (prepared.stage == PreparedPlayerStage::overlay) {
            if (teammate && c.teammate_config) {
                // Money is a separate shared legacy descriptor; do not leak it into teammate ESP.
                const std::uint8_t no_money = 0;
                const PlayerDrawContext draw{c.draw.projection, c.draw.cache, c.draw.camera_fov,
                    no_money, c.draw.flags, c.draw.icons, c.draw.names, c.draw.scripts,
                    c.draw.script_flags};
                draw_live_prepared_player(queue, config, c.world_config, prepared, draw, c.players);
            } else {
                draw_live_prepared_player(queue, config, c.world_config, prepared, c.draw, c.players);
            }
        }
    }
}

} // namespace skeet::esp
