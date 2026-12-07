# VISUALS / MISC preview

A browser-only approximation of the current in-game VISUALS and MISC menus. Open
`index.html` or run `python3 -m http.server 4173 --bind 0.0.0.0` in this
directory. Controls are local to the page and reset on refresh; this does not
connect to the game or modify any configuration. Local ESP is a menu preview.
Left-click a bind to assign a key, right-click to change its mode.

The preview uses the tab icon atlas and 4x4 background texture from the native
menu. It scales the whole window to the phone screen instead of independently
enlarging individual controls. This is still a browser reproduction: font
rasterization and behavior can differ from the game.

Comboboxes and multiselects open in-page popups rather than native mobile
selectors. Slider tracks and value placement follow the recovered game widget;
values only affect the preview. MISC action buttons are visual-only and do not execute game actions.

MISC uses Main, General and Settings selector pages, with Movement on the right of Main.

On Settings, menu controls are on the left. Menu other and Other settings
are on the right; the latter includes Rebuy fix.

General has View and Miscellaneous on the left, and Matchmaking on the right.

The browser preview does not affect the game or persist settings. The Viewmodel
popup models the native custom bob/sway ConVar controls; actual values may be
clamped by the game. Thirdperson settings are likewise only a preview here.
