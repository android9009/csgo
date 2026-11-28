#include "local_server_core.h"
#include "aes128.h"

#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <thread>

#if !defined(_MSC_VER)
#define FBL_PATH_SEP '/'
#else
#define FBL_PATH_SEP '\\'
#endif

namespace fbl
{
    namespace ls
    {
        namespace
        {
            constexpr size_t kMaxRequest = 128 * 1024;
            constexpr size_t kMaxAvatar  = 8 * 1024 * 1024;

            net_ops          g_ops = { nullptr, nullptr, nullptr, nullptr, nullptr, nullptr };
            fs_ops           g_fs = { nullptr, nullptr, nullptr, nullptr };
            settings_backend g_backend = { nullptr, nullptr, nullptr, nullptr };

            // Ключ/IV пайплайна NL (nl_parser/src/pipeline.rs): без них
            // /getitem не совпадёт с тем, что ждёт модуль.
            const uint8_t kPipelineKey[16] =
                { 0x64, 0x38, 0x31, 0x56, 0x2A, 0x4B, 0x0F, 0x65,
                  0x25, 0x59, 0x06, 0x14, 0x70, 0x49, 0x4A, 0x7D };
            const uint8_t kPipelineIv[16] =
                { '5', 'a', 'A', 'x', 'p', 'F', 'p', 'n', 'a', '5', 'Q', 'q', 'v', 'Y', 'M', 'v' };

            std::atomic<bool> g_stop{ false };
            std::thread       g_thread;
            void*             g_srv = nullptr;
            uint16_t          g_port = 0;
            char              g_error[192] = { 0 };

            std::mutex              g_unhandled_lock;
            std::map<std::string, int> g_unhandled;

            void set_error(const char* text)
            {
                if (!text)
                {
                    g_error[0] = 0;
                    return;
                }

                size_t i = 0;
                for (; text[i] && i < sizeof(g_error) - 1; ++i)
                    g_error[i] = text[i];
                g_error[i] = 0;
            }

            void note_unhandled(const std::string& path)
            {
                std::lock_guard<std::mutex> lock(g_unhandled_lock);

                if (g_unhandled.size() < 64 || g_unhandled.count(path))
                    ++g_unhandled[path];
            }

            // ------------------------------ ответы ------------------------------

            const char* status_text(int code)
            {
                switch (code)
                {
                case 200: return "OK";
                case 400: return "Bad Request";
                case 403: return "Forbidden";
                case 404: return "Not Found";
                case 405: return "Method Not Allowed";
                case 413: return "Payload Too Large";
                case 500: return "Internal Server Error";
                default:  return "OK";
                }
            }

            std::string make_response(int code, const char* content_type,
                                      const std::string& body, const char* extra = nullptr)
            {
                std::string head = "HTTP/1.1 ";
                head += std::to_string(code);
                head += ' ';
                head += status_text(code);
                head += "\r\nContent-Type: ";
                head += content_type;
                head += "\r\nContent-Length: ";
                head += std::to_string(body.size());
                head += "\r\nCache-Control: no-store\r\nConnection: close\r\n";

                if (extra)
                    head += extra;

                head += "\r\n";
                head += body;
                return head;
            }

            std::string json_escape(const std::string& text)
            {
                std::string out;
                out.reserve(text.size() + 8);

                for (char c : text)
                {
                    switch (c)
                    {
                    case '"':  out += "\\\""; break;
                    case '\\': out += "\\\\"; break;
                    case '\n': out += "\\n";  break;
                    case '\r': out += "\\r";  break;
                    case '\t': out += "\\t";  break;
                    default:
                        if (static_cast<unsigned char>(c) >= 0x20)
                            out.push_back(c);
                        break;
                    }
                }

                return out;
            }

            // NL режет kv построчно, поэтому '\n' — разделитель, а не мусор:
            // вычищаем только '\r' (и добиваем перевод строки в конце).
            std::string sanitize_kv(std::string text)
            {
                for (char& c : text)
                {
                    if (c == '\r')
                        c = ' ';
                }

                if (!text.empty() && text.back() != '\n')
                    text.push_back('\n');

                return text;
            }


            std::string data_dir()
            {
                return (g_backend.data_dir && g_backend.data_dir[0]) ? g_backend.data_dir : ".";
            }

            std::string file_path(const char* name)
            {
                std::string path = data_dir();
                path += FBL_PATH_SEP;
                path += name;
                return path;
            }

            bool open_file(FILE** f, const std::string& path, const char* mode)
            {
#if defined(_MSC_VER)
                return fopen_s(f, path.c_str(), mode) == 0 && *f != nullptr;
#else
                *f = std::fopen(path.c_str(), mode);
                return *f != nullptr;
#endif
            }

            bool read_file(const std::string& path, std::string& out, size_t limit)
            {
                FILE* f = nullptr;
                if (!open_file(&f, path, "rb"))
                    return false;

                out.clear();
                char buf[4096];

                for (;;)
                {
                    const size_t n = fread(buf, 1, sizeof(buf), f);
                    if (n == 0)
                        break;

                    if (out.size() + n > limit)
                    {
                        fclose(f);
                        out.clear();
                        return false;
                    }

                    out.append(buf, n);
                }

                fclose(f);
                return !out.empty();
            }

            bool write_file(const std::string& path, const std::string& data)
            {
                FILE* f = nullptr;
                if (!open_file(&f, path, "wb"))
                    return false;

                const size_t written = data.empty() ? 0 : fwrite(data.data(), 1, data.size(), f);
                fclose(f);
                return written == data.size();
            }

            // ------------------------------ хранилище ------------------------------

            // Типы записей NL и их папки/расширения — как в Rust-сервере:
            // Config -> configs/*.cfg, Script -> scripts/*.lua,
            // Style -> styles/*.style, Language -> languages/*.lang.
            struct entry_type_info
            {
                const char* name;   // как в JSON ("Config")
                const char* dir;    // папка в nl_cloud
                const char* ext;    // расширение файла
                const char* json;   // ключ в ответе /api/items
            };

            const entry_type_info kEntryTypes[] =
            {
                { "Config",   "configs",   "cfg",   "configs"   },
                { "Script",   "scripts",   "lua",   "scripts"   },
                { "Style",    "styles",    "style", "styles"    },
                { "Language", "languages", "lang",  "languages" },
            };

            struct cloud_entry
            {
                std::string name;
                std::string content;
                std::string type;   // json-ключ
                int         id = 0;
            };

            bool has_suffix(const std::string& text, const std::string& suffix)
            {
                return text.size() >= suffix.size() &&
                       text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
            }

            // "12_mоя_сборка.cfg" -> id=12, name="моя_сборка"
            void parse_entry_filename(const std::string& file, const std::string& ext,
                                      cloud_entry& out)
            {
                std::string stem = file;
                const std::string suffix = "." + ext;
                if (has_suffix(stem, suffix))
                    stem.resize(stem.size() - suffix.size());

                const size_t underscore = stem.find('_');
                if (underscore != std::string::npos && underscore > 0)
                {
                    bool numeric = true;
                    for (size_t i = 0; i < underscore; ++i)
                        if (!isdigit(static_cast<unsigned char>(stem[i])))
                            numeric = false;

                    if (numeric)
                    {
                        out.id   = atoi(stem.substr(0, underscore).c_str());
                        out.name = stem.substr(underscore + 1);
                        return;
                    }
                }

                out.name = stem;
            }

            void collect_entries(std::vector<cloud_entry>& out)
            {
                if (!g_fs.list_dir)
                    return;

                for (const entry_type_info& type : kEntryTypes)
                {
                    std::string dir = data_dir();
                    dir += FBL_PATH_SEP;
                    dir += type.dir;

                    std::vector<std::string> names;
                    if (!g_fs.list_dir(dir, names))
                        continue;

                    for (const std::string& file : names)
                    {
                        if (!has_suffix(file, std::string(".") + type.ext))
                            continue;

                        cloud_entry entry;
                        entry.type = type.json;
                        parse_entry_filename(file, type.ext, entry);

                        std::string content;
                        std::string path = dir;
                        path += FBL_PATH_SEP;
                        path += file;

                        if (!read_file(path, content, 8 * 1024 * 1024))
                            content.clear();

                        entry.content = content;
                        out.push_back(entry);
                    }
                }
            }

            // nm_cloud/libraries или nl_cloud/libraries/open_source
            bool read_library(const std::string& name, std::string& out)
            {
                if (name.empty())
                    return false;

                const char* subdirs[] = { "libraries", "libraries/open_source" };

                for (const char* subdir : subdirs)
                {
                    std::string base = data_dir();
                    base += FBL_PATH_SEP;
                    base += subdir;

                    const std::string candidates[] =
                    {
                        base + FBL_PATH_SEP + name,
                        base + FBL_PATH_SEP + name + ".lua",
                        base + FBL_PATH_SEP + name + ".bin",
                    };

                    for (const std::string& path : candidates)
                    {
                        if (read_file(path, out, 16 * 1024 * 1024))
                            return true;
                    }
                }

                return false;
            }

            // /getitem: тот же пайплайн, что у Rust-сервера — AES-128-CBC с PKCS#7.
            // Rust отдаёт encrypt(&[]), то есть один блок паддинга; так же и мы.
            std::string pipeline_empty_payload()
            {
                uint8_t out[16] = { 0 };
                const size_t size = fbl::aes::cbc_encrypt(kPipelineKey, kPipelineIv, nullptr, 0, out);
                return std::string(reinterpret_cast<const char*>(out), size);
            }

        }

        // ------------------------------ lifecycle ------------------------------

        void set_backend(const settings_backend& backend)
        {
            g_backend = backend;
        }

        void set_fs_ops(const fs_ops& ops)
        {
            g_fs = ops;
        }

        bool looks_like_cloud(const std::string& dir)
        {
            if (dir.empty() || !g_fs.dir_exists || !g_fs.dir_exists(dir))
                return false;

            static const char* const kKnown[] =
                { "configs", "scripts", "styles", "languages", "libraries" };

            for (const char* sub : kKnown)
            {
                const std::string path = dir + FBL_PATH_SEP + sub;
                if (g_fs.dir_exists(path))
                    return true;
            }

            if (g_fs.file_exists)
            {
                for (const char* file : { "state.json", "settings.json" })
                {
                    if (g_fs.file_exists(dir + FBL_PATH_SEP + file))
                        return true;
                }
            }

            return false;
        }

        std::string pick_data_dir(const std::vector<std::string>& candidates, bool* is_cloud)
        {
            if (is_cloud)
                *is_cloud = false;

            // Проход 1: настоящий nl_cloud с содержимым.
            for (const std::string& candidate : candidates)
            {
                if (looks_like_cloud(candidate))
                {
                    if (is_cloud)
                        *is_cloud = true;
                    return candidate;
                }
            }

            // Проход 2: каталог существует, но раскладки ещё нет.
            if (g_fs.dir_exists)
            {
                for (const std::string& candidate : candidates)
                {
                    if (g_fs.dir_exists(candidate))
                        return candidate;
                }
            }

            return std::string();
        }

        std::string cloud_summary(const std::string& dir)
        {
            if (dir.empty() || !g_fs.list_dir)
                return std::string();

            std::string out;

            for (const entry_type_info& type : kEntryTypes)
            {
                std::vector<std::string> names;
                const std::string path = dir + FBL_PATH_SEP + type.dir;

                size_t count = 0;
                if (g_fs.list_dir(path, names))
                {
                    for (const std::string& name : names)
                        if (has_suffix(name, std::string(".") + type.ext))
                            ++count;
                }

                out += type.dir;
                out += '=';
                out += std::to_string(count);
                out += ' ';
            }

            std::vector<std::string> libs;
            if (g_fs.list_dir(dir + FBL_PATH_SEP + "libraries", libs))
            {
                out += "libraries=";
                out += std::to_string(libs.size());
            }
            else
            {
                out += "libraries=0";
            }

            return out;
        }

        bool ensure_cloud_dirs(const std::string& root)
        {
            if (root.empty() || !g_fs.make_dir || !g_fs.dir_exists)
                return false;

            static const char* const kSubdirs[] =
                { "", "configs", "scripts", "styles", "languages", "libraries" };

            bool ok = true;

            for (const char* sub : kSubdirs)
            {
                std::string path = root;
                if (sub[0])
                {
                    path += FBL_PATH_SEP;
                    path += sub;
                }

                if (!g_fs.dir_exists(path) && !g_fs.make_dir(path))
                    ok = false;
            }

            return ok;
        }

        bool running()
        {
            return g_thread.joinable() && !g_stop.load(std::memory_order_acquire);
        }

        uint16_t port()
        {
            return g_port;
        }

        const char* last_error()
        {
            return g_error;
        }

        bool load_settings()
        {
            if (!g_backend.apply_json)
                return false;

            std::string text;
            if (!read_file(file_path("settings.json"), text, 64 * 1024))
                return false;

            return g_backend.apply_json(text);
        }

        bool save_settings(const std::string& json)
        {
            return write_file(file_path("settings.json"), json);
        }

        bool read_avatar(std::string& out)
        {
            return read_file(file_path("avatar.png"), out, kMaxAvatar);
        }

        // ------------------------------ разбор ------------------------------

        bool parse_request(const char* data, size_t len, request& out)
        {
            if (!data || len < 4)
                return false;

            const std::string raw(data, len);
            const size_t head_end = raw.find("\r\n\r\n");

            if (head_end == std::string::npos)
                return false;

            const size_t line_end = raw.find("\r\n");
            if (line_end == std::string::npos || line_end > head_end)
                return false;

            // METHOD SP TARGET SP VERSION
            const std::string line = raw.substr(0, line_end);
            const size_t sp1 = line.find(' ');
            const size_t sp2 = (sp1 == std::string::npos) ? std::string::npos : line.find(' ', sp1 + 1);

            if (sp1 == std::string::npos)
                return false;

            out.method = line.substr(0, sp1);
            out.target = line.substr(sp1 + 1, (sp2 == std::string::npos ? line.size() : sp2) - sp1 - 1);

            const size_t q = out.target.find('?');
            if (q == std::string::npos)
            {
                out.path  = out.target;
                out.query.clear();
            }
            else
            {
                out.path  = out.target.substr(0, q);
                out.query = out.target.substr(q + 1);
            }

            // Content-Length
            size_t content_length = 0;
            size_t pos = line_end + 2;

            while (pos < head_end)
            {
                size_t eol = raw.find("\r\n", pos);
                if (eol == std::string::npos || eol > head_end)
                    eol = head_end;

                const std::string header = raw.substr(pos, eol - pos);
                pos = eol + 2;

                const size_t colon = header.find(':');
                if (colon == std::string::npos)
                    continue;

                std::string name = header.substr(0, colon);
                for (char& c : name)
                    c = static_cast<char>(tolower(static_cast<unsigned char>(c)));

                if (name == "origin")
                {
                    size_t v = colon + 1;
                    while (v < header.size() && (header[v] == ' ' || header[v] == '\t'))
                        ++v;
                    out.origin = header.substr(v);
                    continue;
                }

                if (name != "content-length")
                    continue;

                content_length = static_cast<size_t>(strtoul(header.c_str() + colon + 1, nullptr, 10));
                if (content_length > kMaxRequest)
                    return false;
            }

            const size_t body_start = head_end + 4;
            if (raw.size() < body_start + content_length)
                return false;

            out.body = raw.substr(body_start, content_length);
            return true;
        }

        // ------------------------------ роутинг ------------------------------

        std::string handle(const request& req)
        {
            const std::string& path = req.path;
            const bool get  = (req.method == "GET" || req.method == "HEAD");
            const bool post = (req.method == "POST");

            // Браузер всегда шлёт Origin на cross-origin запрос. NL и WinHTTP —
            // никогда. Так что POST с Origin — это страница из браузера,
            // которая пытается поменять настройки: не пускаем.
            if (post && !req.origin.empty())
                return make_response(403, "text/plain; charset=utf-8", "browser requests refused");

            if (path == "/api/settings.kv")
            {
                if (!get)
                    return make_response(405, "text/plain; charset=utf-8", "method not allowed");

                const std::string kv = g_backend.get_kv ? g_backend.get_kv() : std::string();
                return make_response(200, "text/plain; charset=utf-8", sanitize_kv(kv));
            }

            if (path == "/api/settings")
            {
                if (get)
                {
                    const std::string json = g_backend.get_json ? g_backend.get_json() : std::string("{}");
                    return make_response(200, "application/json; charset=utf-8", json);
                }

                if (!post)
                    return make_response(405, "text/plain; charset=utf-8", "method not allowed");

                if (req.body.empty())
                    return make_response(400, "text/plain; charset=utf-8", "empty body");

                if (!g_backend.apply_json || !g_backend.apply_json(req.body))
                    return make_response(500, "application/json", "{\"status\":\"error\"}");

                save_settings(req.body);
                return make_response(200, "application/json", "{\"status\":\"ok\"}");
            }

            if (path == "/getavatar" || path == "/api/getavatar" ||
                (path == "/api/avatar" && get))
            {
                std::string png;
                if (!read_avatar(png))
                    return make_response(404, "text/plain; charset=utf-8", "no avatar");

                return make_response(200, "image/png", png,
                                     "Pragma: no-cache\r\nExpires: 0\r\n");
            }

            if (path == "/api/avatar" && post)
            {
                if (req.body.empty())
                    return make_response(400, "text/plain; charset=utf-8", "empty body");

                if (req.body.size() > kMaxAvatar)
                    return make_response(413, "text/plain; charset=utf-8", "too large");

                if (!write_file(file_path("avatar.png"), req.body))
                    return make_response(500, "text/plain; charset=utf-8", "write failed");

                return make_response(200, "application/json", "{\"status\":\"ok\"}");
            }

            if (path == "/api/items")
            {
                // Реальные конфиги/скрипты/стили/языки из nl_cloud.
                std::vector<cloud_entry> entries;
                collect_entries(entries);

                std::string json = "{\"status\":\"ok\"";

                for (const entry_type_info& type : kEntryTypes)
                {
                    json += ",\"";
                    json += type.json;
                    json += "\":[";
                    bool first = true;

                    for (const cloud_entry& entry : entries)
                    {
                        if (entry.type != type.json)
                            continue;

                        if (!first)
                            json += ',';
                        first = false;

                        json += "{\"entry_id\":";
                        json += std::to_string(entry.id);
                        json += ",\"name\":\"";
                        json += json_escape(entry.name);
                        json += "\",\"content\":\"";
                        json += json_escape(entry.content);
                        json += "\"}";
                    }

                    json += ']';
                }

                json += '}';
                return make_response(200, "application/json; charset=utf-8", json);
            }

            // NL тянет отсюда зашифрованный пакет (скины/предметы). Rust отдавал
            // encrypt(&[]) — ровно это и отдаём, чтобы ответ был байт в байт.
            if (path == "/getitem")
            {
                return make_response(200, "application/octet-stream", pipeline_empty_payload());
            }

            if (path == "/api/reqitem")
            {
                std::string name;

                // ?name=...
                size_t pos = req.query.find("name=");
                if (pos != std::string::npos)
                {
                    pos += 5;
                    size_t end = req.query.find('&', pos);
                    if (end == std::string::npos)
                        end = req.query.size();
                    name = req.query.substr(pos, end - pos);
                }

                std::string content;

                if (read_library(name, content))
                {
                    std::string json = "{\"succ\":true,\"closure\":0,\"name\":\"";
                    json += json_escape(name);
                    json += "\",\"type\":\"library\",\"content\":\"";
                    json += json_escape(content);
                    json += "\",\"data\":\"";
                    json += json_escape(content);
                    json += "\"}";

                    return make_response(200, "application/json; charset=utf-8", json);
                }

                std::string json = "{\"succ\":false,\"error\":\"library '";
                json += json_escape(name);
                json += "' not found\",\"name\":\"";
                json += json_escape(name);
                json += "\"}";

                return make_response(200, "application/json; charset=utf-8", json);
            }

            if (path.rfind("/lua/", 0) == 0)
            {
                std::string name = path.substr(5);
                for (char& c : name)
                {
                    if (static_cast<unsigned char>(c) < 0x20 || c == '\\' || c == ':' ||
                        c == '"' || c == '|' || c == '?' || c == '*' || c == '<' || c == '>')
                        c = '_';
                }

                if (name.empty() || name.size() > 160)
                    return make_response(400, "text/plain; charset=utf-8", "bad name");

                std::string content;
                if (read_library(name, content))
                    return make_response(200, "text/plain; charset=utf-8", content);

                return make_response(200, "text/plain; charset=utf-8",
                                     "-- lua library: " + name + "\n");
            }

            if (path == "/api/health" || path == "/health")
                return make_response(200, "text/plain; charset=utf-8", "ok\n");

            // Всё остальное — как будто сервера нет: NL получает пустоту, но мы
            // запоминаем путь, чтобы потом видеть, чего не хватает.
            note_unhandled(path);
            return make_response(404, "text/plain; charset=utf-8", "not found");
        }

        std::string unhandled_report()
        {
            std::lock_guard<std::mutex> lock(g_unhandled_lock);

            std::string out;
            for (const auto& item : g_unhandled)
            {
                out += item.first;
                out += " (";
                out += std::to_string(item.second);
                out += ") ";
            }

            return out;
        }

        void unhandled_reset()
        {
            std::lock_guard<std::mutex> lock(g_unhandled_lock);
            g_unhandled.clear();
        }

        // ------------------------------ цикл сервера ------------------------------

        namespace
        {
            void serve_connection(void* conn)
            {
                std::string raw;
                char buf[4096];
                std::string reply;

                while (raw.size() < kMaxRequest)
                {
                    const int n = g_ops.recv_some(conn, buf, static_cast<int>(sizeof(buf)));
                    if (n <= 0)
                        break;

                    raw.append(buf, static_cast<size_t>(n));

                    request req;
                    if (parse_request(raw.data(), raw.size(), req))
                    {
                        reply = handle(req);
                        break;
                    }
                }

                if (!reply.empty())
                    g_ops.send_all(conn, reply.data(), static_cast<int>(reply.size()));

                g_ops.close_conn(conn);
            }

            void accept_loop()
            {
                while (!g_stop.load(std::memory_order_acquire))
                {
                    void* conn = g_ops.accept_conn(g_srv);
                    if (!conn)
                        continue;

                    serve_connection(conn);
                }
            }
        }

        bool start(uint16_t p, const net_ops& ops)
        {
            if (g_thread.joinable())
                return true;

            if (!ops.listen_loopback || !ops.accept_conn || !ops.recv_some ||
                !ops.send_all || !ops.close_conn || !ops.close_listen)
            {
                set_error("incomplete net_ops");
                return false;
            }

            g_ops = ops;
            g_stop.store(false, std::memory_order_release);

            g_srv = g_ops.listen_loopback(p);
            if (!g_srv)
            {
                set_error("bind/listen failed (port busy?)");
                return false;
            }

            g_port = p;
            set_error(nullptr);

            g_thread = std::thread(accept_loop);
            return true;
        }

        void stop()
        {
            if (!g_thread.joinable())
                return;

            g_stop.store(true, std::memory_order_release);

            // Закрываем слушающий сокет до join: accept/select в цикле
            // проснётся с ошибкой и увидит флаг остановки.
            if (g_srv && g_ops.close_listen)
                g_ops.close_listen(g_srv);

            g_thread.join();
            g_srv = nullptr;
        }
    }
}
