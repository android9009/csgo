#include "skeet/movement/command_bindings.hpp"
#include "skeet/engine/interface_call.hpp"
#include "movement_math.hpp"
#include <bit>
#include <cstring>

namespace skeet {
namespace {
using namespace movement_detail;
template <class T> T field(const void* object, std::uint32_t offset) noexcept {
    T result;
    std::memcpy(&result, static_cast<const std::byte*>(object) + offset, sizeof result);
    return result;
}
const void* terminal(const void* object) noexcept {
    for (;;) {
        const auto* parent = field<const void*>(object, 0x1Cu);
        if (parent == object)
            return object;
        object = parent;
    }
}
bool self_integer(const void* object) noexcept {
    object = terminal(object);
    return field<std::uint32_t>(object, 0x30u) ==
           static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(object));
}
}

float movement_command_convar_float(const void* object) noexcept {
    object = terminal(object);
    return std::bit_cast<float>(
        field<std::uint32_t>(object, 0x2Cu) ^
        static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(object)));
}
std::uint32_t movement_command_player_flags(void* player,
                                            const MovementCommandBindings& b) noexcept {
    return field<std::uint32_t>(player, b.environment.fields.player_flags_e2fbe695);
}
std::uint8_t movement_command_player_type(void* player, const MovementCommandBindings& b) noexcept {
    return field<std::uint8_t>(player, b.fields.movement_type_7501cb91);
}
MovementVector movement_command_velocity(void* player, const MovementCommandBindings& b) noexcept {
    return field<MovementVector>(player, b.fields.velocity_36375c23);
}
MovementVector movement_command_position(void* player) {
    return *engine::invoke<const MovementVector*>(player, 0x28u / 4u);
}
const MovementVector& movement_command_position_ref(void* player) {
    return *engine::invoke<const MovementVector*>(player, 0x28u / 4u);
}
std::uint32_t movement_command_trace_mask(void* player) {
    return engine::invoke<std::uint32_t>(player, 0x260u / 4u);
}
PlayerAirGateBindings capture_player_air_gate_bindings(const MovementCommandBindings& b) noexcept {
    return {{b.fields.movement_type_7501cb91, b.fields.player_state_ac7f2913,
             b.fields.velocity_36375c23, b.fields.weapon_definition_5c9f0fbb,
             b.fields.weapon_blocked_b8969256, b.fields.player_next_attack_de530a8b,
             b.fields.weapon_next_attack_f71ce331},
            b.environment,
            &b.weapon_policy,
            &b.current_time,
            b.bunny_hop_guard};
}
bool movement_command_weapon_blocked(void* weapon, const MovementCommandBindings& b) noexcept {
    return field<std::uint8_t>(weapon, b.fields.weapon_blocked_b8969256) != 0;
}
float movement_command_player_attack(void* player, const MovementCommandBindings& b) noexcept {
    return field<float>(player, b.fields.player_next_attack_de530a8b);
}
float movement_command_weapon_attack(void* weapon, const MovementCommandBindings& b) noexcept {
    return field<float>(weapon, b.fields.weapon_next_attack_f71ce331);
}
float movement_command_attack_guard(void* player, const MovementCommandBindings& b) noexcept {
    return field<float>(player, b.fields.attack_guard_8815d240);
}
std::uint16_t movement_command_weapon_definition(void* weapon,
                                                 const MovementCommandBindings& b) noexcept {
    return field<std::uint16_t>(weapon, b.fields.weapon_definition_5c9f0fbb);
}
MovementCommandFriction
capture_movement_command_friction(const MovementCommandBindings& b) noexcept {
    MovementCommandFriction result;
    result.stop_speed = movement_command_convar_float(b.environment.convars.stop_speed);
    result.friction = movement_command_convar_float(b.environment.convars.friction);
    result.interval = *b.environment.interval;
    return result;
}

void process_live_duck_peek(MovementCommandOwner& owner, void* player, void* weapon,
                            UserCommand& command, std::uint8_t& send,
                            const MovementCommandBindings& b) {
    auto& state = owner.duck_peek;
    auto& flags = b.scheduler_flags;
    // Fake duck: чекбокс 0x4C1B7E92 — мастер-выключатель, а включает его только
    // своя клавиша (0xD23ED2A7) — то же условие, что и у индикатора DUCK.
    // Пустая привязка не считается клавишей: у неё бит клавиши равен нулю, а
    // бит 0 в битмапе ввода — это ЛКМ, из-за чего fake duck раньше срабатывал
    // от стрельбы. Ни quick stop, ни бит 0x20, ни флаг 0x100 тут не участвуют.
    const bool fake_duck_key = (b.duck_peek_hotkey.packed >> 2) != 0;
    const bool fake_duck =
        b.fake_duck != 0 && fake_duck_key && hotkey_active(b.duck_peek_hotkey, b.input);
    const DuckPeekSettings settings{b.duck_peek_hotkey, b.infinite_duck != 0, fake_duck};
    DuckPeekFrame frame{};
    // Outside a live round there is no local player; report "not on ground" so
    // the shared processor takes its reset branch instead of dereferencing it.
    frame.physics.player_flags = player ? movement_command_player_flags(player, b) : 0u;
    // Fake duck включается только когда включён чекбокс И нажата его клавиша;
    // стрельба и один чекбокс его не включают. Схема как в рабочей реализации:
    // IN_BULLRUSH (мгновенное приседание на полной скорости) плюс чередование
    // стойка/присед по счётчику зачоканных команд. Стойка уходит в зачоканные
    // команды, присед приходится на момент отправки пакета — серверная моделька
    // сидит, а клиент стоит и стреляет как стоя.
    if (fake_duck && (frame.physics.player_flags & on_ground) &&
        !(command.buttons & jump_button)) {
        command.buttons |= 0x400000u; // IN_BULLRUSH
        // Чередование по чоку, как в рабочей реализации: на зачоканных командах
        // стойка (и пакет не отправляется), на набранном чоке — присед, так что
        // на сервер уходит именно присевшее состояние. Если fake lag не копит
        // чок, работает собственный счётчик — иначе моделька просто замирала.
        const bool choke_cycle = state.choked > 0;
        state.delay = (state.delay + 1) & 7;
        const bool crouch = choke_cycle ? (state.choked >= 7) : (state.delay >= 4);
        if (crouch)
            command.buttons |= duck_button;
        else {
            command.buttons &= ~duck_button;
            if (choke_cycle)
                send = 0; // стойку держим в зачоканных командах
        }
        state.crouch_active = crouch ? 1 : 0;
        return;
    }
    if (!(frame.physics.player_flags & on_ground) || (command.buttons & jump_button) ||
        (!hotkey_active(settings.hotkey, b.input) && !settings.fake_duck)) {
        process_duck_peek(settings, b.input, state, frame, command, flags, send);
        return;
    }
    if (!settings.crouch_cycle) {
        const auto velocity = movement_command_velocity(player, b);
        const float squared =
            (velocity.x * velocity.x + velocity.y * velocity.y) + velocity.z * velocity.z;
        if (!(squared <= 10.0f))
            return;
        command.buttons |= duck_button;
        if (weapon) {
            const float elapsed =
                b.current_time - field<float>(weapon, b.fields.weapon_simulation_time_0176a381);
            const float weapon_delay = engine::invoke<float>(weapon, 0x6C4u / 4u);
            const float cvar_delay = movement_command_convar_float(b.duck_delay);
            if (elapsed > maximum_number(cvar_delay, weapon_delay) + 0.75f)
                command.buttons &= ~duck_button;
        }
        return;
    }
    const bool separate = (state.original_buttons & duck_button) && state.last_key != 27 &&
                          std::uint32_t(state.last_key) != (settings.hotkey.packed >> 2);
    if (separate) {
        if ((!(state.previous_buttons & duck_button) || state.release_latch) && state.choked < 14)
            frame.physics.duck_amount =
                field<float>(player, b.environment.fields.duck_amount_3309c0cf);
    } else {
        // Поля позы и бюджета заполняются всегда. Раньше они оставались
        // нулями, если не проходил гейт по duck rate или по бюджету команд, и
        // цикл приседания молча вырождался в ноль — именно поэтому fake duck
        // визуально ничего не делал. Сами
        // отсечки живут в process_duck_peek, где у них есть осмысленный
        // fallback.
        frame.duck_delay = movement_command_convar_float(b.duck_delay);
        frame.player_duck_time = field<float>(player, b.fields.duck_time_04b798c6);
        frame.current_time = b.current_time;
        frame.physics.duck_speed = field<float>(player, b.environment.fields.duck_speed_fb7e3404);
        frame.command_budget = client::query_command_budget(b.budget);
        frame.physics.interval_per_tick = *b.environment.interval;
        frame.physics.duck_amount = field<float>(player, b.environment.fields.duck_amount_3309c0cf);
    }
    const auto before = command.buttons;
    process_duck_peek(settings, b.input, state, frame, command, flags, send);
    // The recovered cycle can still decline (choke budget exhausted, duck rate
    // below six, duck delay not elapsed). In crouch-cycle mode that used to
    // leave the player standing while the bind and the HUD indicator showed it
    // as active, so keep a minimal two-command crouch spam as the floor: one
    // crouched, choked command followed by a released one.
    if (settings.crouch_cycle && !(flags & 0x40u) && command.buttons == before) {
        state.release_latch = state.release_latch ? 0 : 1;
        if (state.release_latch) {
            command.buttons |= duck_button;
            send = 0;
        } else
            command.buttons &= ~duck_button;
        flags |= 0x40u;
        state.crouch_active = true;
    }
}

MovementCommandHull capture_quick_peek_origin_hull(void* player) {
    MovementCommandHull result;
    result.mask = engine::invoke<std::uint32_t>(player, 0x260u / 4u);
    auto* collideable = engine::invoke<void*>(player, 0xCu / 4u);
    const auto* maximum = engine::invoke<const MovementVector*>(collideable, 2);
    collideable = engine::invoke<void*>(player, 0xCu / 4u);
    const auto* minimum = engine::invoke<const MovementVector*>(collideable, 1);
    result.maximum = *maximum;
    result.minimum = *minimum;
    return result;
}
MovementCommandHull capture_quick_peek_limit_hull(void* player) {
    MovementCommandHull result;
    const auto* minimum = engine::invoke<const MovementVector*>(player, 0x130u / 4u);
    const auto* maximum = engine::invoke<const MovementVector*>(player, 0x134u / 4u);
    result.minimum = *minimum;
    result.maximum = *maximum;
    result.mask = engine::invoke<std::uint32_t>(player, 0x260u / 4u);
    return result;
}
QuickPeekHistory capture_quick_peek_history(void* player, std::int32_t number,
                                            const MovementCommandBindings& b) {
    QuickPeekHistory result;
    result.command_number = number;
    result.position = movement_command_position(player);
    result.unavailable = b.history_command != -1 && b.history_available != 0;
    result.grounded = (movement_command_player_flags(player, b) & on_ground) != 0;
    return result;
}
bool movement_command_quick_peek_shot(const QuickPeekState& state, void* player,
                                      const MovementCommandBindings& b) noexcept {
    std::int32_t previous = -1;
    for (int i = 0; i < 16; ++i) {
        const auto number =
            std::bit_cast<std::int32_t>(std::uint32_t(b.last_acknowledged) - std::uint32_t(i));
        const auto* record =
            prediction::CommandHistoryView::from_owner(b.history_owner).find(number);
        if (!record)
            break;
        if ((record->flags & 1u) && record->shot_time != 0.0f && record->fired) {
            previous = number;
            break;
        }
    }
    if (previous != -1) {
        for (int i = 1; i < 16; ++i) {
            const auto number =
                std::bit_cast<std::int32_t>(std::uint32_t(previous) + std::uint32_t(i));
            if (number > b.last_acknowledged)
                break;
            const auto* record =
                prediction::CommandHistoryView::from_owner(b.history_owner).find(number);
            if (!record)
                break;
            if ((record->flags & 1u) && record->shot_time == 0.0f && !record->fired)
                return true;
        }
    }
    return field<std::int32_t>(player, b.fields.shot_counter_8cfc633a) > state.shot_counter;
}
MovementPhysics capture_movement_command_speed(void* player, const MovementCommandBindings& b) {
    return capture_movement_command_physics(player, b.environment);
}

GroundAcceleration movement_command_ground_acceleration(void* player, const UserCommand& command,
                                                        MovementVector velocity,
                                                        MovementVector direction, float wish_speed,
                                                        const MovementCommandBindings& b) {
    MovementPhysics physics{};
    physics.accelerate = movement_command_convar_float(b.environment.convars.accelerate);
    if (0.0f >= wish_speed - dot(velocity, direction))
        return {0.0f, 250.0f, physics.accelerate};
    UserCommand copied{};
    copied.buttons = command.buttons;
    if (!(copied.buttons & duck_button)) {
        physics.ducking = field<std::uint8_t>(player, b.environment.fields.ducking_6b1a59b5) != 0;
        if (!physics.ducking)
            physics.player_flags = movement_command_player_flags(player, b);
    }
    physics.weapon_speed_enabled = !self_integer(b.environment.convars.accelerate_weapon_speed);
    if (physics.weapon_speed_enabled) {
        const auto handle =
            field<std::int32_t>(player, b.environment.fields.weapon_handle_cd812654);
        if (handle != -1) {
            auto* weapon = engine::invoke<void*>(b.environment.entity_list, 4, handle);
            if (weapon) {
                physics.has_weapon = true;
                physics.weapon_max_speed = engine::invoke<float>(weapon, 0x6E8u / 4u);
                physics.weapon_mode_count = engine::invoke<std::int32_t>(weapon, 0x738u / 4u);
                if (physics.weapon_mode_count > 0)
                    physics.weapon_mode = engine::invoke<std::int32_t>(weapon, 0x6ECu / 4u);
            }
        }
    }
    physics.interval_per_tick = *b.environment.interval;
    return ground_acceleration(physics, copied, velocity, direction, wish_speed);
}
bool write_live_movement_counter(void* player, UserCommand& command, MovementVector velocity,
                                 MovementAngleView angles, const MovementCommandBindings& b) {
    command.buttons &= ~0x61au;
    command.forward_move = 0.0f;
    command.side_move = 0.0f;
    const float speed = horizontal_length(velocity);
    if (!(speed >= 0.1f))
        return false;
    const auto friction = capture_movement_command_friction(b);
    const float remaining =
        maximum_number(speed - (maximum_number(friction.stop_speed, speed) * friction.friction) *
                                   friction.interval,
                       0.0f);
    if (!(remaining >= 0.1f))
        return false;
    const float factor = remaining / speed;
    const MovementVector decayed{velocity.x * factor, velocity.y * factor, factor * 0.0f};
    const MovementVector reverse{negate(velocity.x), negate(velocity.y), 0.0f};
    angles = horizontal_angles(reverse, false);
    command.forward_move = 450.0f;
    const auto physics = capture_movement_command_speed(player, b);
    const float maximum = minimum_number(physics.player_speed_limit, physics.player_max_speed);
    const auto acceleration = movement_command_ground_acceleration(
        player, command, decayed, normalize_horizontal(reverse), maximum, b);
    if (acceleration.amount > remaining)
        command.forward_move = 0.001f;
    return true;
}
} // namespace skeet
