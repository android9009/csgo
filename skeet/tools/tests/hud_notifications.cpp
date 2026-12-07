#include "skeet/hud/notifications.hpp"
#include <cassert>
#include <string>
int main() {
    using namespace skeet::hud;
    add_notification(NotificationKind::hit, "hit");
    assert(notifications[0].text == "hit");
    for (int i=0;i<12;++i) add_notification(NotificationKind::miss, std::to_string(i).c_str());
    assert(notification_next==1 && notifications[0].text=="11" && notifications[1].text=="0");
    add_notification(NotificationKind::purchase, nullptr);
    assert(notification_next==1);
}
