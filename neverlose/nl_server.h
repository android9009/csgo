#ifndef FBL_NL_SERVER_H
#define FBL_NL_SERVER_H

// ---------------------------------------------------------------------------
//  Rust-сервер (nl_server.exe) — тот самый server/rust-server, который раньше
//  запускали руками рядом с игрой. Теперь он лежит в одной папке с DLL и
//  инжектором и поднимается автоматически: инжектор — до запуска игры, DLL —
//  присматривает, чтобы он не пропал (сам сервер выходит через 40 секунд без
//  подключений, если не попросить его не выходить).
//
//  Смысл: не переписывать протокол (WSS на 30030, FlatBuffers, TLS), а
//  использовать боевую логику как есть — один в один, что и было.
//
//  Встроенный HTTP-сервер в DLL (30031) при этом остаётся запасным вариантом:
//  если nl_server.exe рядом нет, работает он.
// ---------------------------------------------------------------------------

namespace nlsrv
{
    // Порт HTTP и порт WSS из server/rust-server/src/config.rs.
    unsigned short http_port();
    unsigned short ws_port();

    // Кто-то слушает 127.0.0.1:port.
    bool port_open(unsigned short port);

    // Жив ли WSS-порт (30030) — только Rust-сервер его держит, наш встроенный
    // HTTP туда не лезет. По нему и понимаем, что сервер работает.
    bool ws_alive();

    enum class state
    {
        missing,   // рядом нет nl_server.exe
        running,   // уже был запущен (наш или пользователя) — не трогаем
        started,   // запустили только что и дождались порта
        failed     // файл есть, но поднять не удалось (см. лог Windows)
    };

    // Есть ли nl_server.exe (или neverlose-server.exe) в этом каталоге.
    bool exe_present(const char* dir);

    // Ищет nl_server.exe в dir_with_exe, при необходимости запускает скрыто.
    // cloud_path (может быть пустым) уходит в NL_CLOUD_PATH, чтобы сервер и DLL
    // смотрели в одну и ту же папку nl_cloud.
    state ensure_running(const char* dir_with_exe, const char* cloud_path);

    // Прибирает процесс, если запускали его мы сами (выгрузка DLL).
    void stop_started();

    const char* describe(state s);
}

#endif // FBL_NL_SERVER_H
