#include "nl_server.h"

// winsock2.h обязательно раньше windows.h: иначе windows.h подтянет старый
// winsock.h и MSVC начнёт ругаться на переопределение struct sockaddr.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <Windows.h>

#include <cstring>
#include <string>

#pragma comment(lib, "ws2_32.lib")

namespace nlsrv
{
    namespace
    {
        // Порты зашиты в server/rust-server/src/config.rs.
        constexpr unsigned short kHttpPort = 30031;
        constexpr unsigned short kWsPort = 30030;

        // Имя рядом с DLL/инжектором. Собираем из src/bin neverlose-server.exe,
        // в CI переименовываем в короткое nl_server.exe.
        constexpr const char* kExeName = "nl_server.exe";

        // Второе имя — как cargo называет бинарь до переименования.
        constexpr const char* kExeNameAlt = "neverlose-server.exe";

        bool wsa_ready()
        {
            static const bool ok = [] {
                WSADATA data{};
                return WSAStartup(MAKEWORD(2, 2), &data) == 0;
            }();
            return ok;
        }

        // Ждём, пока сервер поднимет порт. Возвращает true, если дождались.
        bool wait_for_port(unsigned short port, DWORD timeout_ms)
        {
            const DWORD step = 100;

            for (DWORD waited = 0; waited <= timeout_ms; waited += step)
            {
                if (port_open(port))
                    return true;

                Sleep(step);
            }

            return false;
        }

        DWORD g_started_pid = 0;   // 0 = процесс не наш, не трогаем

        // FBL_NO_SERVER=1 полностью выключает внешний сервер: нужно, чтобы
        // отделить наши проблемы от чужих (например проверить, не из-за него
        // ли чит ругается на лицензию).
        bool server_disabled()
        {
            char value[8] = { 0 };
            if (GetEnvironmentVariableA("FBL_NO_SERVER", value, sizeof(value)) == 0)
                return false;

            return value[0] == '1' || value[0] == 'y' || value[0] == 'Y';
        }

        // Вывод сервера уходит в nl_server.log рядом с ним самим: собрал в
        // Release — все логи там же. Фолбэк — %TEMP%, если каталог не пишется.
        HANDLE open_log(const char* dir)
        {
            std::string path = std::string(dir ? dir : "") + "nl_server.log";

            SECURITY_ATTRIBUTES sa{};
            sa.nLength = sizeof(sa);
            sa.bInheritHandle = TRUE;

            HANDLE log = CreateFileA(path.c_str(), FILE_APPEND_DATA,
                                     FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                                     OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

            if (log == INVALID_HANDLE_VALUE)
            {
                // Каталог сервера не пишется — уходим в %TEMP%.
                char temp[MAX_PATH] = { 0 };
                if (!GetTempPathA(MAX_PATH, temp))
                    return INVALID_HANDLE_VALUE;

                path = std::string(temp) + "nl_server.log";
                log = CreateFileA(path.c_str(), FILE_APPEND_DATA,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                                  OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            }

            if (log != INVALID_HANDLE_VALUE)
            {
                DWORD written = 0;
                const char* banner = "\r\n=== nl_server.exe (запуск из чита) ===\r\n";
                WriteFile(log, banner, static_cast<DWORD>(strlen(banner)), &written, nullptr);
            }

            return log;
        }
    }

    unsigned short http_port()
    {
        return kHttpPort;
    }

    unsigned short ws_port()
    {
        return kWsPort;
    }

    bool port_open(unsigned short port)
    {
        if (!wsa_ready())
            return false;

        const SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s == INVALID_SOCKET)
            return false;

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

        // Loopback: если никто не слушает, connect сразу отдаёт WSAECONNREFUSED.
        const bool open = connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0;

        closesocket(s);
        return open;
    }

    bool ws_alive()
    {
        return port_open(kWsPort);
    }

    bool exe_present(const char* dir)
    {
        if (!dir || !*dir)
            return false;

        std::string base(dir);
        if (base.back() != '\\' && base.back() != '/')
            base += '\\';

        for (const char* name : { kExeName, kExeNameAlt })
        {
            const DWORD attrs = GetFileAttributesA((base + name).c_str());
            if (attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY))
                return true;
        }

        return false;
    }

    state ensure_running(const char* dir_with_exe, const char* cloud_path)
    {
        if (server_disabled())
            return state::missing;

        if (!dir_with_exe || !*dir_with_exe)
            return state::failed;

        // Порты уже заняты — сервер поднят кем-то другим (или нами раньше).
        if (ws_alive() || port_open(kHttpPort))
            return state::running;

        std::string dir(dir_with_exe);
        if (dir.back() != '\\' && dir.back() != '/')
            dir += '\\';

        // Имя: короткое, иначе карго-шное (если exe не переименовали).
        std::string exe;
        for (const char* name : { kExeName, kExeNameAlt })
        {
            const DWORD attrs = GetFileAttributesA((dir + name).c_str());
            if (attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY))
            {
                exe = dir + name;
                break;
            }
        }

        if (exe.empty())
            return state::missing;

        // Обе переменные видит и сам сервер, и наше ядро (resolve_data_dir читает
        // NL_CLOUD_PATH первым), поэтому папка облака у них всегда одна.
        if (cloud_path && *cloud_path)
            SetEnvironmentVariableA("NL_CLOUD_PATH", cloud_path);

        // 0 = не выходить по простою: сервер живёт всю игровую сессию.
        SetEnvironmentVariableA("NL_IDLE_TIMEOUT_SECS", "0");

        std::string cmdline = "\"" + exe + "\"";

        STARTUPINFOA si{};
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;

        // Логи сервера — в файл, иначе скрытый запуск не оставляет следов.
        const HANDLE log = open_log(dir.c_str());
        const bool redirect = log != INVALID_HANDLE_VALUE;

        if (redirect)
        {
            si.dwFlags |= STARTF_USESTDHANDLES;
            si.hStdOutput = log;
            si.hStdError = log;
            si.hStdInput = nullptr;
        }

        PROCESS_INFORMATION pi{};

        const BOOL ok = CreateProcessA(exe.c_str(), cmdline.empty() ? nullptr : &cmdline[0],
                                       nullptr, nullptr, redirect ? TRUE : FALSE, CREATE_NO_WINDOW,
                                       nullptr, dir_with_exe, &si, &pi);

        if (redirect)
            CloseHandle(log);

        if (!ok)
            return state::failed;

        // Процесс живёт сам по себе: в игре он не должен умирать вместе с нами.
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);

        g_started_pid = pi.dwProcessId;

        // Сертификаты при первом запуске генерируются заново — даём время.
        if (wait_for_port(kHttpPort, 8000) || ws_alive())
            return state::started;

        return state::failed;
    }

    void stop_started()
    {
        if (!g_started_pid)
            return;

        if (HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, g_started_pid))
        {
            TerminateProcess(process, 0);
            CloseHandle(process);
        }

        g_started_pid = 0;
    }

    const char* describe(state s)
    {
        switch (s)
        {
        case state::missing: return "не найден рядом, работаю на встроенном сервере";
        case state::running: return "уже запущен, порт занят им";
        case state::started: return "запущен";
        case state::failed:  return "не поднялся, работаю на встроенном сервере";
        }

        return "неизвестно";
    }
}
