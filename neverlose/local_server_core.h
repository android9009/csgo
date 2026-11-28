#ifndef FBL_LOCAL_SERVER_CORE_H
#define FBL_LOCAL_SERVER_CORE_H

// ---------------------------------------------------------------------------
//  Ядро встроенного HTTP-сервера (127.0.0.1) — без WinAPI, чтобы его можно
//  было целиком прогнать тестами на хосте.
//
//  Зачем: DLL сама ходит на 127.0.0.1:30031 (Requestor.cpp направляет туда
//  запросы NL, branding.cpp тянет /api/settings.kv и постит /api/settings).
//  Раньше рядом должен был крутиться Rust-сервер. Теперь те же роуты отдаёт
//  сама DLL — внешний процесс не нужен.
//
//  Сокеты подключаются через net_ops: в DLL это winsock, в тестах — POSIX.
//  Настройки — через backend: в DLL это функции branding.cpp, в тестах —
//  фейк. Логика роутинга одна и та же.
// ---------------------------------------------------------------------------

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace fbl
{
    namespace ls
    {
        // ---- сетевой слой ----
        struct net_ops
        {
            void* (*listen_loopback)(uint16_t port);                    // 0 = не вышло
            void* (*accept_conn)(void* srv);                            // 0 = ошибка/остановка
            int   (*recv_some)(void* conn, char* buf, int len);         // >0 байты, 0 EOF, <0 ошибка
            int   (*send_all)(void* conn, const char* buf, int len);    // 1 = отправлено всё
            void  (*close_conn)(void* conn);
            void  (*close_listen)(void* srv);
        };

        // ---- настройки ----
        // get_kv   — текущие настройки брендинга в формате key=value (для NL и кастомайзера)
        // get_json — они же в JSON (GET /api/settings)
        // apply_json — применить пришедший JSON (POST /api/settings)
        struct settings_backend
        {
            std::string (*get_kv)();
            std::string (*get_json)();
            bool        (*apply_json)(const std::string& json);
            const char* data_dir;   // nl_cloud: settings.json, avatar.png
        };

        // Листинг каталога (nl_cloud/configs, .../libraries). В DLL — FindFirstFileA,
        // в тестах — opendir, поэтому ядро снова без WinAPI.
        struct fs_ops
        {
            bool (*list_dir)(const std::string& dir, std::vector<std::string>& names);
            bool (*dir_exists)(const std::string& dir);
            bool (*make_dir)(const std::string& dir);          // false = не создалось (уже есть = true)
            bool (*file_exists)(const std::string& path);
        };

        void set_fs_ops(const fs_ops& ops);

        // nl_cloud ищем, а не угадываем: каталог может лежать и рядом с DLL,
        // и в папке игры (там же, где csgo.exe), и в ...\csgo\.
        //
        // Два прохода: сначала ищем каталог, который *похож* на nl_cloud (есть
        // знакомые подпапки) — даже если он последний в списке; только если
        // такого нет, берём первый существующий (пустой nl_cloud тоже годится,
        // подпапки создадим внутри). is_cloud отличает эти два случая.
        std::string pick_data_dir(const std::vector<std::string>& candidates,
                                  bool* is_cloud = nullptr);

        // "configs=3 scripts=1 libraries=123" — для лога, чтобы сразу видеть,
        // что реально лежит в найденной папке.
        std::string cloud_summary(const std::string& dir);

        // Похож ли каталог на nl_cloud: есть хотя бы одна знакомая подпапка
        // или файл состояния.
        bool looks_like_cloud(const std::string& dir);

        // Создать корень и все подпапки (configs/scripts/styles/languages/libraries).
        bool ensure_cloud_dirs(const std::string& root);

        struct request
        {
            std::string method;
            std::string target;
            std::string path;
            std::string query;
            std::string body;
            std::string origin;   // заголовок Origin (браузеры шлют его всегда)
        };

        // ---- жизненный цикл ----
        void     set_backend(const settings_backend& backend);
        bool     start(uint16_t port, const net_ops& ops);
        void     stop();
        bool     running();
        uint16_t port();
        const char* last_error();

        // ---- чистая часть (тесты) ----
        // true = запрос собран целиком (заголовки и тело по Content-Length).
        bool parse_request(const char* data, size_t len, request& out);

        // Полный HTTP-ответ (заголовки + тело) на разобранный запрос.
        std::string handle(const request& req);

        // Что NL просил, а мы не знаем: путь -> счётчик. Для лога.
        std::string unhandled_report();
        void        unhandled_reset();

        // Работа с файлами nl_cloud (используется и при старте).
        bool load_settings();
        bool save_settings(const std::string& json);
        bool read_avatar(std::string& out);
    }
}

#endif // FBL_LOCAL_SERVER_CORE_H
