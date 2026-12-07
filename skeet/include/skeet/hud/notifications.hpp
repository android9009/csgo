#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <string>
namespace skeet::hud {
enum class NotificationKind { hit, miss, purchase };
struct Notification { std::string text; NotificationKind kind{}; std::chrono::steady_clock::time_point time{}; };
inline std::array<Notification,12> notifications{};
inline std::size_t notification_next=0;
inline void add_notification(NotificationKind kind, const char* text) {
    if (!text || !*text) return;
    notifications[notification_next] = {text,kind,std::chrono::steady_clock::now()};
    notification_next=(notification_next+1)%notifications.size();
}
}
