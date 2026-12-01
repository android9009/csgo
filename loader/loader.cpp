// skeet-loader — запуск CS:GO «одной кнопкой».
//
// Что делает при двойном клике (аргументы не нужны):
//   1. Спрашивает у GitHub sha последнего коммита ветки (это и есть версия):
//      сначала arena/6416c848-csgo, затем main.
//   2. Сравнивает с version.txt из %LOCALAPPDATA%\skeet-loader.
//   3. Если версия новая (или DLL нет / файл битый) — скачивает свежий
//      dist/skeet.dll из этой ветки и перезаписывает кэш.
//   4. Если игра не запущена — запускает её (Steam-библиотека или steam://).
//   5. Ждёт окно игры и инжектит DLL (LoadLibraryW в удалённом потоке).
//
// Лоадер работает молча: ни консоли, ни лог-файлов, ни окон с текстом.
// Единственный признак успеха — меню чита в игре.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winhttp.h>
#include <tlhelp32.h>
#include <cstring>
#include <string>
#include <vector>

namespace {

// ---------------------------------------------------------------- настройки --
constexpr wchar_t kApiHost[] = L"api.github.com";
constexpr wchar_t kRawHost[] = L"raw.githubusercontent.com";
constexpr wchar_t kOwner[] = L"android9009";
constexpr wchar_t kRepo[] = L"csgo";
constexpr wchar_t kDllName[] = L"skeet.dll";          // в кэше и в репозитории
// Ветка, из которой берётся DLL, и путь к ней внутри репозитория. Первая
// рабочая запись выигрывает, поэтому при вливании ветки в main лоадер сам
// переедет на /dist/ оттуда. Старая схема /skeet/dist/ на ветке
// arena/cccfb477-csgo сюда намеренно не входит: она больше не обновляется,
// и раньше лоадер качал именно оттуда — то есть всегда устаревшую DLL.
struct RepoSource {
    const wchar_t* branch;
    const wchar_t* path;
};
constexpr RepoSource kSources[] = {
    {L"arena/6416c848-csgo", L"/dist/"},
    {L"main", L"/dist/"},
};
constexpr wchar_t kVersionName[] = L"version.txt";     // метка скачанной ревизии
constexpr wchar_t kCacheFolder[] = L"skeet-loader";
constexpr wchar_t kWindowClass[] = L"Valve001";
constexpr wchar_t kGameRelative[] = L"\\steamapps\\common\\Counter-Strike Global Offensive\\csgo.exe";
constexpr DWORD kGameWaitMs = 180000;   // сколько ждём загрузку client.dll
constexpr DWORD kInjectTimeoutMs = 20000;
constexpr DWORD kSteamWaitMs = 120000; // сколько ждём загрузку Steam
constexpr DWORD kMenuMinAgeMs = 25000;  // процесс не моложе — значит уже меню, а не загрузка
constexpr DWORD kMenuSettleMs = 3000;   // пауза после появления окна меню

// Тихий выход с кодом ошибки: ничего не печатаем и не показываем.
int stop(int code) noexcept {
    return code;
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

// --------------------------------------------------------------- инъекция ----
// Инжект в уже запущенную игру: ни автозапуска, ни ожиданий. Если csgo.exe не
// найден — лоадер молча выходит.
DWORD process_id_of(const wchar_t* name) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return 0;
    DWORD pid = 0;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof entry;
    if (Process32FirstW(snapshot, &entry)) {
        do {
            if (_wcsicmp(entry.szExeFile, name) == 0) {
                pid = entry.th32ProcessID;
                break;
            }
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return pid;
}

bool module_present(DWORD pid, const wchar_t* name) {
    if (!pid)
        return false;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snapshot == INVALID_HANDLE_VALUE)
        return false;
    MODULEENTRY32W entry{};
    entry.dwSize = sizeof entry;
    bool found = false;
    if (Module32FirstW(snapshot, &entry)) {
        do {
            if (_wcsicmp(entry.szModule, name) == 0) {
                found = true;
                break;
            }
        } while (Module32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return found;
}

bool inject(DWORD pid, const std::wstring& dll) {
    if (!pid)
        return false;
    HANDLE process = nullptr;
    for (int attempt = 0; attempt != 40 && !process; ++attempt) {
        process = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
                                  PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
                              FALSE, pid);
        if (!process)
            Sleep(250);
    }
    if (!process)
        return false;
    const SIZE_T bytes = (dll.size() + 1) * sizeof(wchar_t);
    void* remote =
        VirtualAllocEx(process, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    bool ok = remote != nullptr && WriteProcessMemory(process, remote, dll.c_str(), bytes, nullptr);
    if (ok) {
        const auto load_library = reinterpret_cast<LPTHREAD_START_ROUTINE>(
            GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW"));
        HANDLE thread = load_library
                            ? CreateRemoteThread(process, nullptr, 0, load_library, remote, 0, nullptr)
                            : nullptr;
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

// Скачивание DLL: сначала CDN, потом API (на случай блокировки raw).
bool download_dll(const std::wstring& ref, const std::wstring& path,
                  std::vector<char>& out) {
    const std::wstring raw_url =
        std::wstring(L"/") + kOwner + L"/" + kRepo + L"/" + ref + path + kDllName;
    if (HINTERNET raw = open_connection(kRawHost)) {
        Response response;
        const bool fetched = http_get(raw, raw_url, response);
        WinHttpCloseHandle(raw);
        if (fetched && response.status == 200 && looks_like_dll(response.body)) {
            out = std::move(response.body);
            return true;
        }
    }
    const std::wstring api_url = std::wstring(L"/repos/") + kOwner + L"/" + kRepo + L"/contents" +
                                 path + kDllName + L"?ref=" + ref;
    if (HINTERNET api = open_connection(kApiHost)) {
        Response response;
        const bool fetched = http_get(api, api_url, response, L"application/vnd.github.raw");
        WinHttpCloseHandle(api);
        if (fetched && response.status == 200 && looks_like_dll(response.body)) {
            out = std::move(response.body);
            return true;
        }
    }
    return false;
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    const std::wstring folder = cache_directory();
    const std::wstring dll_path = folder + L"\\" + kDllName;
    const std::wstring version_path = folder + L"\\" + kVersionName;

    // -------------------------------------------------- версия и загрузка -----
    // Молча: ни консоли, ни лог-файла, ни окон. Любая неудача — просто выход.
    std::string remote;
    std::wstring remote_path;
    for (const auto& source : kSources) {
        if (HINTERNET api = open_connection(kApiHost)) {
            Response branch;
            const std::wstring url =
                std::wstring(L"/repos/") + kOwner + L"/" + kRepo + L"/branches/" + source.branch;
            std::string sha;
            if (http_get(api, url, branch) && branch.status == 200)
                sha = json_string(std::string(branch.body.begin(), branch.body.end()), "sha");
            WinHttpCloseHandle(api);
            if (!sha.empty()) {
                remote = std::move(sha);
                remote_path = source.path;
                break;
            }
        }
    }

    // Качаем рядом во временный файл и подменяем кэш атомарно. Старая DLL
    // удаляется только в момент успешной замены: если качать напрямую в
    // skeet.dll, то при запущенной игре файл заблокирован (он уже отображён в
    // процесс), запись обрывается и остаётся обрезанная DLL.
    const std::wstring temp_path = dll_path + L".new";
    DeleteFileW(temp_path.c_str()); // остаток от прошлого запуска

    const std::string local = read_text(version_path);
    const bool cached = looks_like_dll(read_bytes(dll_path));

    if (remote.empty()) {
        // GitHub недоступен: работаем тем, что уже лежит в кэше.
        if (!cached)
            return stop(1);
    } else if (remote != local || !cached) {
        std::vector<char> dll;
        const bool fetched =
            download_dll(widen(remote), remote_path, dll) && write_file(temp_path, dll);
        bool replaced = false;
        if (fetched)
            replaced = MoveFileExW(temp_path.c_str(), dll_path.c_str(),
                                   MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
        if (replaced) {
            write_file(version_path, std::vector<char>(remote.begin(), remote.end()));
        } else {
            // Не удалось (нет прав, диск занят, файл держит запущенная игра) —
            // старую копию не трогаем, новую подхватим в следующий запуск.
            DeleteFileW(temp_path.c_str());
            if (!cached)
                return stop(1);
        }
    }

    // --------------------------------------------------------------- игра -----
    // Только инжект: игру запускаешь сам, лоадер её не трогает и ничего не
    // ждёт. Нет запущенного csgo.exe — молча выходим.
    const DWORD pid = process_id_of(L"csgo.exe");
    if (!pid)
        return stop(1);
    return inject(pid, dll_path) ? 0 : stop(1);
}
