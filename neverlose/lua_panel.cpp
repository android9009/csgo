#include "lua_panel.h"
#include "resource.h"
#include "fbl_util.h"

#include <Windows.h>
#include <cstdio>
#include <vector>

namespace
{
    const char* const kPanelName = "kalolose_panel.lua";

    HMODULE self_module()
    {
        HMODULE self = nullptr;

        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(&lua_panel_install), &self);

        return self;
    }

    // Содержимое скрипта из ресурсов DLL.
    bool load_resource(HMODULE self, const void** data, DWORD* size)
    {
        *data = nullptr;
        *size = 0;

        if (!self)
            return false;

        const HRSRC res = FindResourceA(self, MAKEINTRESOURCEA(IDR_LUA_PANEL), MAKEINTRESOURCEA(10));
        if (!res)
            return false;

        const HGLOBAL handle = LoadResource(self, res);
        if (!handle)
            return false;

        *data = LockResource(handle);
        *size = SizeofResource(self, res);

        return *data != nullptr && *size > 0;
    }

    bool read_file(const std::string& path, std::vector<char>& out)
    {
        FILE* f = nullptr;

        if (fopen_s(&f, path.c_str(), "rb") != 0 || !f)
            return false;

        char buffer[4096];
        size_t got = 0;

        while ((got = fread(buffer, 1, sizeof(buffer), f)) > 0)
            out.insert(out.end(), buffer, buffer + got);

        fclose(f);
        return true;
    }

    bool write_file(const std::string& path, const void* data, size_t size)
    {
        FILE* f = nullptr;

        if (fopen_s(&f, path.c_str(), "wb") != 0 || !f)
            return false;

        const bool ok = fwrite(data, 1, size, f) == size;
        fclose(f);
        return ok;
    }

    bool dir_exists(const std::string& path)
    {
        const DWORD attr = GetFileAttributesA(path.c_str());

        return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
    }

    // Раньше панель писалась в <nl_cloud>\luas, откуда NL скрипты не читает.
    // Убираем оставшийся там наш файл, но только если он ровно наш.
    void remove_legacy(const std::string& cloud_dir, const void* data, DWORD size)
    {
        const std::string legacy = cloud_dir + "\\luas\\" + kPanelName;

        std::vector<char> existing;

        if (!read_file(legacy, existing))
            return;

        if (existing.size() == size && memcmp(existing.data(), data, size) == 0)
            DeleteFileA(legacy.c_str());
    }
}

void lua_panel_install(const std::string& cloud_dir)
{
    if (cloud_dir.empty())
        return;

    const void* data = nullptr;
    DWORD size = 0;

    if (!load_resource(self_module(), &data, &size))
    {
        fbl::logf("[lua] панель патчей: ресурс не найден (собрано без libraries/patches?)\n");
        return;
    }

    // Отпечаток сборки: по нему в логе видно, какой именно DLL запущен
    // (частая проблема — старый файл из кэша загрузчика).
    fbl::logf("[build] KALOLOSE %s %s, панель %lu байт\n", __DATE__, __TIME__,
              static_cast<unsigned long>(size));

    // NL читает пользовательские скрипты из <nl_cloud>\scripts (тип "Script",
    // расширение .lua — см. server/rust-server/src/storage/scan.rs). Папка
    // \luas — это не облако NL, скрипт из неё не подхватывался: таба не было.
    const std::string scripts = cloud_dir + "\\scripts";

    if (!dir_exists(scripts) && !CreateDirectoryA(scripts.c_str(), nullptr) &&
        GetLastError() != ERROR_ALREADY_EXISTS)
    {
        fbl::logf("[lua] панель патчей: не создаётся %s\n", scripts.c_str());
        return;
    }

    const std::string path = scripts + "\\" + kPanelName;

    // Если файл уже ровно такой же — не трогаем (не сбиваем дату/конфиг NL).
    std::vector<char> existing;

    if (read_file(path, existing) && existing.size() == size &&
        memcmp(existing.data(), data, size) == 0)
    {
        fbl::logf("[lua] панель патчей уже на месте: %s\n", path.c_str());
        remove_legacy(cloud_dir, data, size);
        return;
    }

    if (!write_file(path, data, size))
    {
        fbl::logf("[lua] панель патчей: запись не удалась: %s\n", path.c_str());
        return;
    }

    fbl::logf("[lua] панель патчей записана: %s (%lu байт)\n", path.c_str(),
              static_cast<unsigned long>(size));

    remove_legacy(cloud_dir, data, size);
}
