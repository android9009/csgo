#pragma once

namespace skeet::rage {
// Признак «идёт размен»: rage нашёл цель, по которой есть реальный урон, и
// выстрел ещё не зафиксирован. Пакетный слой (тикшейфт) читает его, чтобы
// включать лаг-пик только когда противник реально может нас видеть и бить,
// а не просто потому, что сдвиг заряжен (так сделано в старой базе:
// c_anti_aim::is_peeking -> HACKS->can_peek -> defensive в fake_lag).
//
// Публикует rage-команда один раз за команду; читает поток отправки пакетов.
void publish_rage_peek(bool can_peek) noexcept;
bool rage_peek() noexcept;
} // namespace skeet::rage
