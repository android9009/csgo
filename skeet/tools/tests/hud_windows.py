from pathlib import Path
r=Path(__file__).resolve().parents[2]
menu=(r/'src/menu/other_esp_menu.cpp').read_text()
hud=(r/'src/hud/simple_owners.cpp').read_text()
hit=(r/'src/events/hit_log.cpp').read_text()
purchase=(r/'src/misc/purchase_log.cpp').read_text()
shot=(r/'src/rage/shot_feedback.cpp').read_text()
for text in ('Hotkeys', 'Watermark', 'Logs', 'Misses', 'Fake peek', 'Hit color', 'Miss color', 'Purchase color'):
    assert text in menu
for n in (1,2,4,8,16,32,64,128): assert f'options&{n}' in hud
assert 'hotkey_active(binding,c.ping_channel.feature.keys)' in hud
assert 'NotificationKind::hit' in hit and 'NotificationKind::purchase' in purchase
assert 'NotificationKind::miss' in shot and 'log_jitter_result' in shot and 'dispatch_aim_miss' in shot
assert 'age>=7.f' in hud and 'std::chrono::steady_clock' in hud
print('HUD settings, notification event paths and feature indicator wiring OK')
