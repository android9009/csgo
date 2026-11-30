// skeet-loader — запуск CS:GO «одной кнопкой».
//
// Что делает при двойном клике (аргументы не нужны):
//   1. Спрашивает у GitHub sha последнего коммита ветки (это и есть версия).
//   2. Сравнивает с version.txt из %LOCALAPPDATA%\skeet-loader.
//   3. Если версия новая (или DLL нет / файл битый) — скачивает свежий
//      skeet/dist/skeet.dll и перезаписывает кэш.
//   4. Если игра не запущена — запускает её (Steam-библиотека или steam://).
//   5. Ждёт окно игры и инжектит DLL (LoadLibraryW в удалённом потоке).
//
// Всё общение — MessageBox, консоли нет (подсистема Windows).
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>
#include <tlhelp32.h>
#include <cstdarg>
#include <cstring>
#include <string>
#include <vector>

namespace {

// ---------------------------------------------------------------- настройки --
constexpr wchar_t kApiHost[] = L"api.github.com";
constexpr wchar_t kRawHost[] = L"raw.githubusercontent.com";
constexpr wchar_t kOwner[] = L"android9009";
constexpr wchar_t kRepo[] = L"csgo";
constexpr wchar_t kBranch[] = L"arena/cccfb477-csgo";
constexpr wchar_t kDllName[] = L"skeet.dll";          // в кэше и в репозитории
constexpr wchar_t kDllRepoPath[] = L"/skeet/dist/";    // путь внутри репозитория
constexpr wchar_t kVersionName[] = L"version.txt";     // метка скачанной ревизии
constexpr wchar_t kCacheFolder[] = L"skeet-loader";
constexpr wchar_t kWindowClass[] = L"Valve001";
constexpr wchar_t kGameRelative[] = L"\\steamapps\\common\\Counter-Strike Global Offensive\\csgo.exe";
constexpr DWORD kGameWaitMs = 180000;   // сколько ждём окно игры
constexpr DWORD kInjectTimeoutMs = 20000;

std::wstring g_log;

void log(const wchar_t* fmt, ...) {
    wchar_t buffer[1024]{};
    va_list args;
    va_start(args, fmt);
    wvsprintfW(buffer, fmt, args);
    va_end(args);
    g_log += buffer;
    g_log += L"\r\n";
}

int fail(const wchar_t* fmt, ...) {
    wchar_t buffer[2048]{};
    va_list args;
    va_start(args, fmt);
    wvsprintfW(buffer, fmt, args);
    va_end(args);
    std::wstring text = buffer;
    if (!g_log.empty()) {
        text += L"\r\n\r\n--- подробности ---\r\n";
        text += g_log;
    }
    MessageBoxW(nullptr, text.c_str(), L"skeet loader", MB_ICONERROR | MB_OK);
    return 1;
}

// --------------------------------------------------------------------- HTTP --
struct Response {
    std::vector<char> body;
    DWORD status = 0;
};

// Сессия живёт до конца работы: закрытие сессии закрывает и её соединения,
// поэтому WinHttpCloseHandle(session) сразу после WinHttpConnect нельзя.
HINTERNET g_session = nullptr;

HINTERNET session() {
    if (!g_session)
        g_session = WinHttpOpen(L"skeet-loader/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    return g_session;
}

HINTERNET open_connection(const wchar_t* host) {
    HINTERNET handle = session();
    return handle ? WinHttpConnect(handle, host, INTERNET_DEFAULT_HTTPS_PORT, 0) : nullptr;
}

bool http_get(HINTERNET connect, const std::wstring& path, Response& out,
              const wchar_t* accept = nullptr) {
    const wchar_t* types[] = {accept, nullptr};
    HINTERNET request = WinHttpOpenRequest(connect, L"GET", path.c_str(), nullptr, nullptr,
                                           accept ? types : nullptr, WINHTTP_FLAG_SECURE);
    if (!request)
        return false;
    // Редиректы (GitHub отдаёт raw через 302) должны проходиться автоматически.
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof policy);
    BOOL ok = WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                 WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
              WinHttpReceiveResponse(request, nullptr);
    if (ok) {
        DWORD code = 0;
        DWORD size = sizeof code;
        if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &code, &size,
                                 WINHTTP_NO_HEADER_INDEX))
            ok = FALSE;
        out.status = code;
    }
    if (ok) {
        for (;;) {
            DWORD available = 0;
            if (!WinHttpQueryDataAvailable(request, &available) || available == 0)
                break;
            const size_t offset = out.body.size();
            out.body.resize(offset + available);
            DWORD read = 0;
            if (!WinHttpReadData(request, out.body.data() + offset, available, &read))
                break;
            out.body.resize(offset + read);
        }
    }
    WinHttpCloseHandle(request);
    return ok != FALSE;
}

std::string json_string(const std::string& json, const char* key) {
    const std::string pattern = std::string("\"") + key + "\"";
    const auto pos = json.find(pattern);
    if (pos == std::string::npos)
        return {};
    const auto colon = json.find(':', pos + pattern.size());
    if (colon == std::string::npos)
        return {};
    const auto begin = json.find('"', colon);
    if (begin == std::string::npos)
        return {};
    const auto end = json.find('"', begin + 1);
    if (end == std::string::npos)
        return {};
    return json.substr(begin + 1, end - begin - 1);
}

std::wstring widen(const std::string& text) {
    std::wstring result;
    result.reserve(text.size());
    for (const char ch : text)
        result += wchar_t(static_cast<unsigned char>(ch));
    return result;
}

// ------------------------------------------------------------- файлы/пути ----
// %LOCALAPPDATA%\skeet-loader: туда пишем DLL и метку версии. Рядом с exe
// писать нельзя — загрузчик могут запускать из «Загрузок» или из архива.
std::wstring cache_directory() {
    wchar_t buffer[MAX_PATH]{};
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH);
    std::wstring root;
    if (length > 0 && length < MAX_PATH) {
        root.assign(buffer, length);
    } else {
        wchar_t temp[MAX_PATH]{};
        const DWORD temp_length = GetTempPathW(MAX_PATH, temp);
        if (temp_length == 0 || temp_length > MAX_PATH)
            return L".";
        root.assign(temp, temp_length);
    }
    const std::wstring folder = root + L"\\" + kCacheFolder;
    CreateDirectoryW(folder.c_str(), nullptr);
    return folder;
}

bool file_exists(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

std::string read_text(const std::wstring& path) {
    std::string data;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return data;
    char buffer[4096];
    DWORD read = 0;
    while (ReadFile(file, buffer, sizeof buffer, &read, nullptr) && read)
        data.append(buffer, read);
    CloseHandle(file);
    while (!data.empty() && (data.back() == '\n' || data.back() == '\r' || data.back() == ' '))
        data.pop_back();
    while (!data.empty() && (data.front() == '\n' || data.front() == '\r' || data.front() == ' '))
        data.erase(data.begin());
    return data;
}

std::vector<char> read_bytes(const std::wstring& path) {
    std::vector<char> data;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return data;
    char buffer[65536];
    DWORD read = 0;
    while (ReadFile(file, buffer, sizeof buffer, &read, nullptr) && read)
        data.insert(data.end(), buffer, buffer + read);
    CloseHandle(file);
    return data;
}

bool write_file(const std::wstring& path, const std::vector<char>& data) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    DWORD written = 0;
    const BOOL ok = WriteFile(file, data.data(), DWORD(data.size()), &written, nullptr) &&
                    written == data.size();
    CloseHandle(file);
    return ok != FALSE;
}

// Настоящая PE32 (i386) DLL, а не HTML-страница ошибки GitHub.
bool looks_like_dll(const std::vector<char>& data) {
    if (data.size() < 0x100 || data[0] != 'M' || data[1] != 'Z')
        return false;
    const auto* bytes = reinterpret_cast<const unsigned char*>(data.data());
    DWORD pe = 0;
    std::memcpy(&pe, bytes + 0x3C, sizeof pe);
    if (pe + 0x18 >= data.size() || std::memcmp(bytes + pe, "PE\0\0", 4) != 0)
        return false;
    WORD machine = 0, characteristics = 0;
    std::memcpy(&machine, bytes + pe + 4, sizeof machine);
    std::memcpy(&characteristics, bytes + pe + 0x16, sizeof characteristics);
    return machine == 0x014C && (characteristics & 0x2000) != 0;
}

// --------------------------------------------------------------- процессы ----
bool process_running(const wchar_t* name) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return false;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof entry;
    bool found = false;
    if (Process32FirstW(snapshot, &entry)) {
        do {
            if (_wcsicmp(entry.szExeFile, name) == 0) {
                found = true;
                break;
            }
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return found;
}

bool run(const std::wstring& command_line) {
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION info{};
    std::wstring mutable_command = command_line;
    if (!CreateProcessW(nullptr, mutable_command.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        nullptr, &startup, &info))
        return false;
    CloseHandle(info.hThread);
    CloseHandle(info.hProcess);
    return true;
}

// Установку ищем по библиотекам Steam (libraryfolders.vdf), затем по умолчанию.
std::wstring find_game() {
    wchar_t steam[MAX_PATH]{};
    DWORD size = sizeof steam;
    std::vector<std::wstring> roots;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath",
                     RRF_RT_REG_SZ, nullptr, steam, &size) == ERROR_SUCCESS) {
        roots.emplace_back(steam);
        const std::string text =
            read_text(std::wstring(steam) + L"\\steamapps\\libraryfolders.vdf");
        std::size_t pos = 0;
        while ((pos = text.find("\"path\"", pos)) != std::string::npos) {
            const auto open = text.find('"', text.find('"', pos + 6) + 1);
            const auto close = open == std::string::npos ? open : text.find('"', open + 1);
            if (open == std::string::npos || close == std::string::npos)
                break;
            std::wstring root;
            for (std::size_t i = open + 1; i < close; ++i)
                root += wchar_t(static_cast<unsigned char>(text[i]));
            if (!root.empty())
                roots.push_back(root);
            pos = close;
        }
    }
    for (const auto& root : roots) {
        const std::wstring candidate = root + kGameRelative;
        if (file_exists(candidate))
            return candidate;
    }
    if (file_exists(L"C:\\Program Files (x86)\\Steam" + std::wstring(kGameRelative)))
        return L"C:\\Program Files (x86)\\Steam" + std::wstring(kGameRelative);
    return {};
}

bool inject(HWND window, const std::wstring& dll) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (!pid)
        return false;
    HANDLE process = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
                                     PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
                                 FALSE, pid);
    if (!process)
        return false;
    const SIZE_T bytes = (dll.size() + 1) * sizeof(wchar_t);
    void* remote =
        VirtualAllocEx(process, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    bool ok = remote != nullptr && WriteProcessMemory(process, remote, dll.c_str(), bytes, nullptr);
    if (ok) {
        const auto load_library = reinterpret_cast<LPTHREAD_START_ROUTINE>(
            GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW"));
        HANDLE thread = CreateRemoteThread(process, nullptr, 0, load_library, remote, 0, nullptr);
        if (thread) {
            WaitForSingleObject(thread, kInjectTimeoutMs);
            DWORD exit_code = 0;
            GetExitCodeThread(thread, &exit_code);
            ok = exit_code != 0;
            CloseHandle(thread);
        } else {
            ok = false;
        }
    }
    if (remote)
        VirtualFreeEx(process, remote, 0, MEM_RELEASE);
    CloseHandle(process);
    return ok;
}

HWND wait_for_game_window() {
    const DWORD start = GetTickCount();
    while (GetTickCount() - start < kGameWaitMs) {
        if (HWND window = FindWindowW(kWindowClass, nullptr))
            return window;
        Sleep(500);
    }
    return nullptr;
}

// Скачивание DLL: сначала CDN, потом API (на случай блокировки raw).
bool download_dll(const std::wstring& ref, std::vector<char>& out) {
    const std::wstring raw_url =
        std::wstring(L"/") + kOwner + L"/" + kRepo + L"/" + ref + kDllRepoPath + kDllName;
    log(L"Скачиваю %s%s", kRawHost, raw_url.c_str());
    if (HINTERNET raw = open_connection(kRawHost)) {
        Response response;
        const bool fetched = http_get(raw, raw_url, response);
        WinHttpCloseHandle(raw);
        if (fetched && response.status == 200 && looks_like_dll(response.body)) {
            out = std::move(response.body);
            return true;
        }
        log(L"CDN не отдал файл (HTTP %u), пробую API.", response.status);
    }
    const std::wstring api_url = std::wstring(L"/repos/") + kOwner + L"/" + kRepo + L"/contents" +
                                 kDllRepoPath + kDllName + L"?ref=" + ref;
    log(L"Скачиваю через %s%s", kApiHost, api_url.c_str());
    if (HINTERNET api = open_connection(kApiHost)) {
        Response response;
        const bool fetched = http_get(api, api_url, response, L"application/vnd.github.raw");
        WinHttpCloseHandle(api);
        if (fetched && response.status == 200 && looks_like_dll(response.body)) {
            out = std::move(response.body);
            return true;
        }
        log(L"API не отдал файл (HTTP %u).", response.status);
    }
    return false;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    const std::wstring folder = cache_directory();
    const std::wstring dll_path = folder + L"\\" + kDllName;
    const std::wstring version_path = folder + L"\\" + kVersionName;
    log(L"Кэш: %s", folder.c_str());

    // -------------------------------------------------- версия и загрузка -----
    std::string remote;
    HINTERNET api = open_connection(kApiHost);
    if (api) {
        Response branch;
        const std::wstring url =
            std::wstring(L"/repos/") + kOwner + L"/" + kRepo + L"/branches/" + kBranch;
        if (http_get(api, url, branch) && branch.status == 200)
            remote = json_string(std::string(branch.body.begin(), branch.body.end()), "sha");
        WinHttpCloseHandle(api);
    }

    const std::string local = read_text(version_path);
    log(L"Версия на GitHub: %s", remote.empty() ? L"(неизвестна)" : widen(remote).c_str());
    log(L"Версия в кэше: %s", local.empty() ? L"(нет)" : widen(local).c_str());

    if (remote.empty()) {
        if (!file_exists(dll_path))
            return fail(L"GitHub недоступен, а скачанной DLL нет.\r\n"
                        L"Проверь интернет/VPN и запусти лоадер снова.");
        log(L"GitHub недоступен — беру уже скачанную DLL из кэша.");
    } else if (remote != local || !looks_like_dll(read_bytes(dll_path))) {
        std::vector<char> dll;
        if (!download_dll(widen(remote), dll)) {
            if (!file_exists(dll_path))
                return fail(L"Не удалось скачать DLL с GitHub. Проверь интернет/VPN.");
            log(L"Скачать не вышло — инжекчу старую DLL из кэша.");
        } else {
            if (!write_file(dll_path, dll))
                return fail(L"Не удалось записать %s (антивирус блокирует? нет прав?)",
                            dll_path.c_str());
            write_file(version_path, std::vector<char>(remote.begin(), remote.end()));
            log(L"Обновлено до %s (%u байт).", widen(remote).c_str(), DWORD(dll.size()));
        }
    } else {
        log(L"Уже свежая версия, перекачивать не нужно.");
    }

    // --------------------------------------------------------------- игра -----
    HWND window = FindWindowW(kWindowClass, nullptr);
    if (!window) {
        const std::wstring game = find_game();
        if (!game.empty()) {
            log(L"Запускаю игру: %s", game.c_str());
            run(L"\"" + game + L"\"");
        } else if (run(L"steam://rungameid/730")) {
            log(L"Запускаю игру через Steam.");
        } else {
            return fail(L"Не нашёл CS:GO. Проверь, что игра установлена в Steam.");
        }
        log(L"Жду окно игры (до %u сек)...", kGameWaitMs / 1000);
        window = wait_for_game_window();
        if (!window)
            return fail(L"Игра не показала окно за %u сек.\r\n"
                        L"Запусти её вручную и открой лоадер ещё раз.",
                        kGameWaitMs / 1000);
    } else {
        log(L"Игра уже запущена.");
    }

    log(L"Инжекчу %s", dll_path.c_str());
    if (!inject(window, dll_path))
        return fail(L"Инжект не удался.\r\n\r\n"
                    L"Возможные причины: игра ещё на экране загрузки, антивирус удалил DLL, "
                    L"не хватает прав (запусти от администратора).");

    log(L"Готово.");
    MessageBoxW(nullptr,
                (std::wstring(L"skeet загружен.\r\nВерсия: ") +
                 (remote.empty() ? widen(local) : widen(remote)) + L"\r\n\r\nМеню — Insert.")
                    .c_str(),
                L"skeet loader", MB_ICONINFORMATION | MB_OK);
    return 0;
}
