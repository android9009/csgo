// Порядок здесь не косметика: winsock2.h обязан попасть в файл раньше любого
// windows.h, иначе windows.h подтянет старый winsock.h и MSVC выдаст
// «переопределение типа struct sockaddr» плюс сотню ошибок про accept/select.
// А windows.h тянет fbl_util.h, который подключается ниже, поэтому winsock2.h
// идёт самым первым — до всех наших заголовков. WIN32_LEAN_AND_MEAN закрывает
// winsock.h для всех windows.h в этом файле.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>

#include "local_server.h"
#include "lua_panel.h"
#include "local_server_core.h"
#include "nl_server.h"
#include "fbl_settings.h"
#include "fbl_util.h"
#include "femboylose_config.h"
#include "internal_fixes.h"

#include <Windows.h>

#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "ws2_32.lib")

namespace
{
    bool g_wsa = false;

    constexpr int  kAcceptTimeoutMs = 200;   // чтобы stop() не ждал вечно
    constexpr int  kRecvTimeoutMs   = 3000;
    constexpr int  kSendTimeoutMs   = 3000;

    void* listen_loopback(uint16_t port)
    {
        if (!g_wsa)
        {
            WSADATA data = { 0 };
            if (WSAStartup(MAKEWORD(2, 2), &data) != 0)
                return nullptr;

            g_wsa = true;
        }

        SOCKET srv = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (srv == INVALID_SOCKET)
            return nullptr;

        // Только loopback: снаружи порт не открывается.
        sockaddr_in addr = { 0 };
        addr.sin_family      = AF_INET;
        addr.sin_port        = htons(port);
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

        if (bind(srv, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == SOCKET_ERROR ||
            listen(srv, 8) == SOCKET_ERROR)
        {
            closesocket(srv);
            return nullptr;
        }

        DWORD timeout = kRecvTimeoutMs;
        setsockopt(srv, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout),
                   sizeof(timeout));

        return reinterpret_cast<void*>(srv);
    }

    void* accept_conn(void* srv)
    {
        SOCKET server = reinterpret_cast<SOCKET>(srv);
        if (server == INVALID_SOCKET)
            return nullptr;

        fd_set read_set;
        FD_ZERO(&read_set);
        FD_SET(server, &read_set);

        timeval tv = { 0, kAcceptTimeoutMs * 1000 };

        const int ready = select(0, &read_set, nullptr, nullptr, &tv);
        if (ready <= 0)
            return nullptr;   // таймаут или остановка — цикл сам проверит флаг

        SOCKET conn = accept(server, nullptr, nullptr);
        if (conn == INVALID_SOCKET)
            return nullptr;

        DWORD timeout = kRecvTimeoutMs;
        setsockopt(conn, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout),
                   sizeof(timeout));
        setsockopt(conn, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&timeout),
                   sizeof(timeout));

        return reinterpret_cast<void*>(conn);
    }

    int recv_some(void* conn, char* buf, int len)
    {
        const int n = recv(reinterpret_cast<SOCKET>(conn), buf, len, 0);
        return n > 0 ? n : (n == 0 ? 0 : -1);
    }

    int send_all(void* conn, const char* buf, int len)
    {
        int sent = 0;

        while (sent < len)
        {
            const int n = send(reinterpret_cast<SOCKET>(conn), buf + sent, len - sent, 0);
            if (n <= 0)
                return 0;

            sent += n;
        }

        return 1;
    }

    void close_conn(void* conn)
    {
        closesocket(reinterpret_cast<SOCKET>(conn));
    }

    void close_listen(void* srv)
    {
        closesocket(reinterpret_cast<SOCKET>(srv));
    }

    // Файловая часть для ядра: листинг, проверка и создание каталогов.
    bool list_dir(const std::string& dir, std::vector<std::string>& names)
    {
        std::string pattern = dir;
        pattern += "\\*";

        WIN32_FIND_DATAA data = { 0 };
        HANDLE handle = FindFirstFileA(pattern.c_str(), &data);

        if (handle == INVALID_HANDLE_VALUE)
            return false;

        do
        {
            if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;

            names.push_back(data.cFileName);
        } while (FindNextFileA(handle, &data));

        FindClose(handle);
        return true;
    }

    bool dir_exists(const std::string& dir)
    {
        const DWORD attrs = GetFileAttributesA(dir.c_str());
        return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY);
    }

    bool file_exists(const std::string& path)
    {
        const DWORD attrs = GetFileAttributesA(path.c_str());
        return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
    }

    bool make_dir(const std::string& dir)
    {
        if (CreateDirectoryA(dir.c_str(), nullptr))
            return true;

        return GetLastError() == ERROR_ALREADY_EXISTS;
    }

    fbl::ls::net_ops make_ops()
    {
        fbl::ls::net_ops ops = { 0 };
        ops.listen_loopback = listen_loopback;
        ops.accept_conn     = accept_conn;
        ops.recv_some       = recv_some;
        ops.send_all        = send_all;
        ops.close_conn      = close_conn;
        ops.close_listen    = close_listen;
        return ops;
    }

    std::string module_dir(HMODULE module)
    {
        char path[MAX_PATH] = { 0 };
        if (!GetModuleFileNameA(module, path, MAX_PATH))
            return std::string();

        char* slash = strrchr(path, '\\');
        if (!slash)
            return std::string();

        slash[1] = 0;
        return std::string(path);
    }

    // Куда смотреть в поисках nl_cloud, по приоритету:
    //   1. NL_CLOUD_PATH (тот же env, что у Rust-сервера)
    //   2. рядом с DLL
    //   3. рядом с csgo.exe (там nl_cloud и лежит у большинства)
    //   4. <папка игры>\csgo\nl_cloud
    // Библиотеки lua едут рядом с DLL (их кладёт PostBuild), а папка облака
    // может лежать в игре и быть без libraries — тогда /lua/<name> отдавать
    // нечего. Копируем недостающие файлы один раз, ничего не перезаписывая.
    void copy_missing_libraries(const std::string& target_dir, const std::string& dll_dir)
    {
        if (target_dir.empty() || dll_dir.empty())
            return;

        const std::string source = dll_dir + "nl_cloud\\libraries";
        const std::string dest   = target_dir + "\\libraries";

        if (!dir_exists(source) || dir_exists(dest))
            return;

        if (!make_dir(dest))
            return;

        WIN32_FIND_DATAA data{};
        const std::string pattern = source + "\\*.lua";
        const HANDLE find = FindFirstFileA(pattern.c_str(), &data);

        if (find == INVALID_HANDLE_VALUE)
            return;

        int copied = 0;

        do
        {
            if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;

            const std::string from = source + "\\" + data.cFileName;
            const std::string to   = dest + "\\" + data.cFileName;

            // FALSE = не перезаписывать: у пользователя могло быть своё.
            if (CopyFileA(from.c_str(), to.c_str(), FALSE))
                ++copied;
        }
        while (FindNextFileA(find, &data));

        FindClose(find);

        if (copied)
            fbl::logf("[srv] библиотеки lua скопированы в облако: %d\n", copied);
    }

    std::string resolve_data_dir()
    {
        std::vector<std::string> candidates;

        char env[MAX_PATH] = { 0 };
        if (GetEnvironmentVariableA("NL_CLOUD_PATH", env, MAX_PATH) > 0 && env[0])
            candidates.push_back(env);

        HMODULE self = nullptr;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(&local_server_start), &self);

        const std::string near_dll = module_dir(self);
        const std::string near_exe = module_dir(nullptr);

        if (!near_dll.empty())
            candidates.push_back(near_dll + "nl_cloud");

        if (!near_exe.empty())
        {
            candidates.push_back(near_exe + "nl_cloud");
            candidates.push_back(near_exe + "csgo\\nl_cloud");
        }

        bool is_cloud = false;
        const std::string found = fbl::ls::pick_data_dir(candidates, &is_cloud);

        if (!found.empty())
        {
            if (is_cloud)
            {
                fbl::logf("[srv] nl_cloud найден: %s (%s)\n", found.c_str(),
                          fbl::ls::cloud_summary(found).c_str());
            }
            else
            {
                // Каталог есть, но раскладки нет — достраиваем подпапки внутри,
                // ничего не перезаписывая.
                fbl::ls::ensure_cloud_dirs(found);
                fbl::logf("[srv] nl_cloud найден без раскладки: %s (подпапки созданы)\n",
                          found.c_str());
            }

            copy_missing_libraries(found, near_dll);

            // Скрипт-панель патчей едет внутри DLL и выкладывается в облако
            // игры — так она "врубается вместе с читом", без ручной раскладки.
            lua_panel_install(found);

            return found;
        }

        // Ничего не нашли — создаём рядом с DLL, а если игра не даёт — рядом
        // с DLL всё равно (это единственное, что нам точно разрешено).
        if (!near_dll.empty())
        {
            const std::string fresh = near_dll + "nl_cloud";

            if (fbl::ls::ensure_cloud_dirs(fresh))
            {
                fbl::logf("[srv] nl_cloud создан: %s\n", fresh.c_str());
                copy_missing_libraries(fresh, near_dll);
                return fresh;
            }
        }

        fbl::logf("[srv] nl_cloud не найден и не создан, работаю без хранилища\n");
        return std::string();
    }

    // Каталог самой DLL (с завершающим слэшем) — там ищем nl_server.exe.
    std::string own_dir()
    {
        HMODULE self = nullptr;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(&own_dir), &self);
        return module_dir(self);
    }

    bool g_supervise = false;

    // Присмотр за nl_server.exe: сам по себе он живёт, но если упадёт (или его
    // закроют) — поднимаем снова, чтобы облако не отваливалось посреди игры.
    void supervisor_loop(std::string dir, std::string data_dir)
    {
        while (g_supervise)
        {
            for (int i = 0; i < 15 && g_supervise; ++i)
                Sleep(1000);

            if (!g_supervise)
                return;

            if (nlsrv::ws_alive())
                continue;

            const nlsrv::state st = nlsrv::ensure_running(dir.c_str(), data_dir.c_str());
            if (st == nlsrv::state::started)
                fbl::logf("[srv] nl_server.exe перезапущен\n");
        }
    }

    void supervisor_start(const std::string& dir, const std::string& data_dir)
    {
        if (g_supervise)
            return;

        g_supervise = true;
        std::thread(supervisor_loop, dir, data_dir).detach();
    }

    std::string branding_kv()
    {
        return fbl_branding_kv();
    }

    std::string branding_json()
    {
        return fbl_branding_json();
    }

    bool branding_apply(const std::string& json)
    {
        return fbl_branding_apply_json(json);
    }

    std::string g_data_dir;
}

bool local_server_start()
{
    constexpr uint16_t kPort = static_cast<uint16_t>(FBL_LOCAL_SERVER_PORT);

    if (fbl::ls::running())
        return true;   // повторный вызов не переаллоцирует строку с путём

    // Файловые операции ставим ДО поиска каталога: resolve_data_dir() ходит
    // по кандидатам через них (list_dir/dir_exists/make_dir). Из-за обратного
    // порядка поиск всегда возвращал "не найден и не создан" — видел в логе
    // пользователя.
    fbl::ls::fs_ops fs = { 0 };
    fs.list_dir     = list_dir;
    fs.dir_exists   = dir_exists;
    fs.make_dir     = make_dir;
    fs.file_exists  = file_exists;
    fbl::ls::set_fs_ops(fs);

    g_data_dir = resolve_data_dir();

    // Сначала пробуем настоящий Rust-сервер (nl_server.exe): он держит те же
    // 30030/30031 и работает ровно как раньше — WSS, FlatBuffers, TLS.
    const std::string dll_dir = own_dir();
    bool external = false;
    {
        const nlsrv::state st = nlsrv::ensure_running(dll_dir.c_str(), g_data_dir.c_str());
        fbl::logf("[srv] nl_server.exe: %s (%s)\n", nlsrv::describe(st), dll_dir.c_str());
        external = st == nlsrv::state::running || st == nlsrv::state::started;
    }

    fbl::ls::settings_backend backend = { 0 };
    backend.get_kv     = branding_kv;
    backend.get_json   = branding_json;
    backend.apply_json = branding_apply;
    backend.data_dir   = g_data_dir.c_str();
    fbl::ls::set_backend(backend);

    // Настройки кастомайзера с прошлого запуска (nl_cloud/settings.json).
    if (fbl::ls::load_settings())
        fbl::logf("[srv] settings loaded from %s\\settings.json\n", g_data_dir.c_str());

    // Внешний сервер уже на порту — свой HTTP не поднимаем, но присматриваем
    // за ним, чтобы он не пропал.
    if (external)
    {
        fbl::logf("[srv] облако обслуживает nl_server.exe на 127.0.0.1:%u, "
                  "встроенный сервер не нужен\n", static_cast<unsigned>(kPort));
        supervisor_start(dll_dir, g_data_dir);
        return true;
    }

    const fbl::ls::net_ops ops = make_ops();

    if (!fbl::ls::start(kPort, ops))
    {
        fbl::logf("[srv] not started on 127.0.0.1:%u (%s), внешний сервер главнее\n",
                  static_cast<unsigned>(kPort), fbl::ls::last_error());
        return false;
    }

    fbl::logf("[srv] listening on 127.0.0.1:%u, data=%s\n",
              static_cast<unsigned>(kPort), g_data_dir.c_str());
    return true;
}

void local_server_stop()
{
    g_supervise = false;

    if (!fbl::ls::running())
    {
        nlsrv::stop_started();
        return;
    }

    const std::string unhandled = fbl::ls::unhandled_report();
    if (!unhandled.empty())
        fbl::logf("[srv] unhandled requests: %s\n", unhandled.c_str());

    fbl::ls::stop();
    nlsrv::stop_started();
    fbl::logf("[srv] stopped\n");
}

bool local_server_up()
{
    return fbl::ls::running();
}

uint16_t local_server_port()
{
    return fbl::ls::port();
}

const char* local_server_error()
{
    return fbl::ls::last_error();
}
