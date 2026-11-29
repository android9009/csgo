#ifndef FBL_LUA_PANEL_H
#define FBL_LUA_PANEL_H

// ---------------------------------------------------------------------------
//  Lua-панель патчей (libraries/patches/kalolose_panel.lua) в комплекте с DLL.
//
//  Скрипт лежит в ресурсах DLL (IDR_LUA_PANEL) и при старте выкладывается в
//  <nl_cloud>\luas\kalolose_panel.lua — туда, откуда NL читает скрипты.
//  Поэтому он "врубается вместе с читом": отдельно качать/класть руками не надо,
//  и обновляется вместе с DLL (перезаписываем, если содержимое отличается).
// ---------------------------------------------------------------------------

#include <string>

void lua_panel_install(const std::string& cloud_dir);

#endif // FBL_LUA_PANEL_H
