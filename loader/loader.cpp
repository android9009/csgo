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
#include <cstdarg>
#include <cstdio>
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

// ------------------------------------------------------------ диагностика ---
// Лоадер остаётся тихим: ни окна, ни консоли. Но пишет status.txt рядом с
// кэшем — без него «заинжектил и ничего не происходит» не разобрать.
std::string& log_text() {
    static std::string text;
    return text;
}

void log_flush(const std::wstring& folder) {
    const std::string& text = log_text();
    write_file(folder + L"\\status.txt", std::vector<char>(text.begin(), text.end()));
}

void log_line(const std::wstring& folder, const char* format, ...) {
    char line[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(line, sizeof line, format, args);
    va_end(args);
    SYSTEMTIME now{};
    GetLocalTime(&now);
    char stamp[32];
    std::snprintf(stamp, sizeof stamp, "%02u:%02u:%02u ", now.wHour, now.wMinute, now.wSecond);
    log_text() += stamp;
    log_text() += line;
    log_text() += "\n";
    log_flush(folder);
}

// RVA экспорта по имени из уже прочитанного файла DLL: PE32, таблица экспортов.
DWORD export_rva(const std::vector<char>& data, const char* name) {
    if (!looks_like_dll(data))
        return 0;
    const auto* b = reinterpret_cast<const unsigned char*>(data.data());
    DWORD pe = 0;
    std::memcpy(&pe, b + 0x3C, sizeof pe);
    WORD sections = 0, optional_size = 0;
    std::memcpy(&sections, b + pe + 6, sizeof sections);
    std::memcpy(&optional_size, b + pe + 0x14, sizeof optional_size);
    const unsigned char* optional = b + pe + 0x18;
    DWORD directory = 0;
    std::memcpy(&directory, optional + 0x60, sizeof directory); // DataDirectory[0]
    if (!directory)
        return 0;
    const auto to_offset = [&](DWORD rva) -> DWORD {
        const unsigned char* table = optional + optional_size;
        for (WORD i = 0; i < sections; ++i) {
            const unsigned char* section = table + i * 40;
            DWORD virtual_size = 0, virtual_address = 0, raw_size = 0, raw_pointer = 0;
            std::memcpy(&virtual_size, section + 8, 4);
            std::memcpy(&virtual_address, section + 12, 4);
            std::memcpy(&raw_size, section + 16, 4);
            std::memcpy(&raw_pointer, section + 20, 4);
            const DWORD span = virtual_size ? virtual_size : raw_size;
            if (rva >= virtual_address && rva < virtual_address + span)
                return rva - virtual_address + raw_pointer;
        }
        return 0;
    };
    const DWORD base = to_offset(directory);
    if (!base)
        return 0;
    // IMAGE_EXPORT_DIRECTORY: +0x18 NumberOfNames, +0x1C AddressOfFunctions,
    // +0x20 AddressOfNames, +0x24 AddressOfNameOrdinals.
    DWORD count = 0, address_functions = 0, address_names = 0, address_ordinals = 0;
    std::memcpy(&count, b + base + 0x18, 4);
    std::memcpy(&address_functions, b + base + 0x1C, 4);
    std::memcpy(&address_names, b + base + 0x20, 4);
    std::memcpy(&address_ordinals, b + base + 0x24, 4);
    const DWORD names_offset = to_offset(address_names);
    const DWORD ordinals_offset = to_offset(address_ordinals);
    const DWORD functions_offset = to_offset(address_functions);
    if (!names_offset || !ordinals_offset || !functions_offset)
        return 0;
    for (DWORD i = 0; i < count; ++i) {
        DWORD name_rva = 0;
        std::memcpy(&name_rva, b + names_offset + i * 4, 4);
        const DWORD name_offset = to_offset(name_rva);
        if (!name_offset)
            continue;
        if (std::strcmp(reinterpret_cast<const char*>(b + name_offset), name) != 0)
            continue;
        WORD ordinal = 0;
        std::memcpy(&ordinal, b + ordinals_offset + i * 2, 2);
        DWORD rva = 0;
        std::memcpy(&rva, b + functions_offset + ordinal * 4, 4);
        return rva;
    }
    return 0;
}

// --------------------------------------------------- чтение чужой памяти ----
bool read_remote(HANDLE process, DWORD address, void* out, SIZE_T size) {
    SIZE_T read = 0;
    if (!ReadProcessMemory(process, reinterpret_cast<LPCVOID>(static_cast<std::uintptr_t>(address)),
                           out, size, &read))
        return false;
    return read == size;
}

DWORD remote_u32(HANDLE process, DWORD address) {
    DWORD value = 0;
    return read_remote(process, address, &value, sizeof value) ? value : 0;
}

// SizeOfImage PE-образа по адресу в чужом процессе; 0 — по адресу не образ.
DWORD remote_image_size(HANDLE process, DWORD base) {
    unsigned char header[0x400]{};
    if (!base || !read_remote(process, base, header, sizeof header))
        return 0;
    if (header[0] != 'M' || header[1] != 'Z')
        return 0;
    DWORD nt = 0;
    std::memcpy(&nt, header + 0x3C, sizeof nt);
    if (nt + 0x58 > sizeof header || std::memcmp(header + nt, "PE\0\0", 4) != 0)
        return 0;
    DWORD size_of_image = 0;
    std::memcpy(&size_of_image, header + nt + 0x50, sizeof size_of_image);
    return size_of_image;
}

// SizeOfImage того же образа в кэшированном файле: нужно, чтобы отличить наш
// образ в памяти от чужого модуля, случайно оказавшегося по этому адресу.
DWORD local_image_size(const std::vector<char>& image) {
    if (image.size() < 0x200 || image[0] != 'M' || image[1] != 'Z')
        return 0;
    DWORD nt = 0;
    std::memcpy(&nt, image.data() + 0x3C, sizeof nt);
    if (nt + 0x58 > image.size() || std::memcmp(image.data() + nt, "PE\0\0", 4) != 0)
        return 0;
    DWORD size_of_image = 0;
    std::memcpy(&size_of_image, image.data() + nt + 0x50, sizeof size_of_image);
    return size_of_image;
}

// Обход списка загруженных модулей прямо по PEB: Toolhelp иногда не отдаёт
// только что загруженный модуль, а PEB показывает состояние ядра загрузчика.
std::vector<MODULEENTRY32W> peb_modules(HANDLE process, DWORD* peb_out) {
    std::vector<MODULEENTRY32W> modules;
    struct BasicInformation { // 32-битный PROCESS_BASIC_INFORMATION
        LONG exit_status;
        DWORD peb;
        DWORD affinity;
        LONG base_priority;
        DWORD unique_process;
        DWORD inherited_from;
    };
    using QueryFn = LONG(__stdcall*)(HANDLE, ULONG, void*, ULONG, ULONG*);
    const auto ntdll = GetModuleHandleW(L"ntdll.dll");
    const auto query = ntdll
                           ? reinterpret_cast<QueryFn>(reinterpret_cast<void*>(
                                 GetProcAddress(ntdll, "NtQueryInformationProcess")))
                           : nullptr;
    if (!query)
        return modules;
    BasicInformation info{};
    if (query(process, 0 /*ProcessBasicInformation*/, &info, sizeof info, nullptr) < 0 ||
        !info.peb)
        return modules;
    if (peb_out)
        *peb_out = info.peb;
    const DWORD ldr = remote_u32(process, info.peb + 0x0C); // PEB->Ldr
    if (!ldr)
        return modules;
    const DWORD head = ldr + 0x0C; // PEB_LDR_DATA->InLoadOrderModuleList
    DWORD node = remote_u32(process, head);
    for (int guard = 0; node && node != head && guard != 1024; ++guard) {
        MODULEENTRY32W entry{};
        entry.dwSize = sizeof entry;
        entry.modBaseAddr = reinterpret_cast<BYTE*>(
            static_cast<std::uintptr_t>(remote_u32(process, node + 0x18))); // DllBase
        entry.modBaseSize = remote_u32(process, node + 0x20);               // SizeOfImage
        const DWORD name_length = remote_u32(process, node + 0x2C) & 0xFFFF; // BaseDllName
        const DWORD name_buffer = remote_u32(process, node + 0x30);
        if (name_length && name_buffer && name_length <= 260 * sizeof(wchar_t))
            read_remote(process, name_buffer, entry.szModule, name_length);
        entry.szModule[name_length / sizeof(wchar_t)] = L'\0';
        const DWORD full_length = remote_u32(process, node + 0x24) & 0xFFFF; // FullDllName
        const DWORD full_buffer = remote_u32(process, node + 0x28);
        if (full_length && full_buffer && full_length < 260 * sizeof(wchar_t))
            read_remote(process, full_buffer, entry.szExePath, full_length);
        modules.push_back(entry);
        node = remote_u32(process, node); // InLoadOrderLinks.Flink
    }
    return modules;
}

// Запуск куска кода в чужом процессе: CreateRemoteThread передаёт только один
// аргумент, поэтому двухаргументные функции оборачиваем в маленький толкающий
// стек байт-код.
bool run_remote_code(HANDLE process, const std::vector<unsigned char>& code, DWORD* result) {
    void* memory = VirtualAllocEx(process, nullptr, code.size(), MEM_COMMIT | MEM_RESERVE,
                                  PAGE_EXECUTE_READWRITE);
    if (!memory)
        return false;
    bool ok = WriteProcessMemory(process, memory, code.data(), code.size(), nullptr) != FALSE;
    if (ok) {
        HANDLE thread = CreateRemoteThread(process, nullptr, 0,
                                           reinterpret_cast<LPTHREAD_START_ROUTINE>(memory),
                                           nullptr, 0, nullptr);
        if (thread) {
            WaitForSingleObject(thread, 5000);
            if (result)
                GetExitCodeThread(thread, result);
            CloseHandle(thread);
        } else {
            ok = false;
        }
    }
    VirtualFreeEx(process, memory, 0, MEM_RELEASE);
    return ok;
}

void append_u32(std::vector<unsigned char>& code, DWORD value) {
    code.push_back(static_cast<unsigned char>(value & 0xFF));
    code.push_back(static_cast<unsigned char>((value >> 8) & 0xFF));
    code.push_back(static_cast<unsigned char>((value >> 16) & 0xFF));
    code.push_back(static_cast<unsigned char>((value >> 24) & 0xFF));
}

const char* status_name(DWORD status) {
    switch (status) {
    case 1: return "initializing";
    case 2: return "ready";
    case 3: return "initialization_failed";
    case 4: return "cleanup_failed";
    case 5: return "stopping";
    case 6: return "stopped";
    default: return "unknown";
    }
}

// Список DLL, от которых зависит образ: при ошибке загрузки Win32 126 нужен он.
std::vector<std::string> import_names(const std::vector<char>& data) {
    std::vector<std::string> names;
    if (!looks_like_dll(data))
        return names;
    const auto* b = reinterpret_cast<const unsigned char*>(data.data());
    DWORD pe = 0;
    std::memcpy(&pe, b + 0x3C, sizeof pe);
    WORD sections = 0, optional_size = 0;
    std::memcpy(&sections, b + pe + 6, sizeof sections);
    std::memcpy(&optional_size, b + pe + 0x14, sizeof optional_size);
    const unsigned char* optional = b + pe + 0x18;
    DWORD directory = 0, directory_size = 0;
    std::memcpy(&directory, optional + 0x68, sizeof directory); // DataDirectory[1] = импорт
    std::memcpy(&directory_size, optional + 0x6C, sizeof directory_size);
    if (!directory)
        return names;
    const auto to_offset = [&](DWORD rva) -> DWORD {
        const unsigned char* table = optional + optional_size;
        for (WORD i = 0; i < sections; ++i) {
            const unsigned char* section = table + i * 40;
            DWORD virtual_size = 0, virtual_address = 0, raw_size = 0, raw_pointer = 0;
            std::memcpy(&virtual_size, section + 8, 4);
            std::memcpy(&virtual_address, section + 12, 4);
            std::memcpy(&raw_size, section + 16, 4);
            std::memcpy(&raw_pointer, section + 20, 4);
            const DWORD span = virtual_size ? virtual_size : raw_size;
            if (rva >= virtual_address && rva < virtual_address + span)
                return rva - virtual_address + raw_pointer;
        }
        return 0;
    };
    const DWORD base = to_offset(directory);
    if (!base)
        return names;
    for (DWORD offset = base; offset + 20 <= data.size(); offset += 20) {
        DWORD name_rva = 0;
        std::memcpy(&name_rva, b + offset + 12, 4); // IMAGE_IMPORT_DESCRIPTOR.Name
        if (!name_rva)
            break;
        const DWORD name_offset = to_offset(name_rva);
        if (!name_offset || name_offset >= data.size())
            break;
        names.emplace_back(reinterpret_cast<const char*>(b + name_offset));
    }
    return names;
}

// Почему LoadLibraryW вообще может вернуть 0: код возврата нужен как есть.
const char* load_error_hint(DWORD error) {
    switch (error) {
    case 5: return "доступ запрещён — обычно антивирус или ACL на файл";
    case 87: return "неверный путь к DLL";
    case 126: return "не найдена зависимость DLL (смотри строку «импорт:» выше)";
    case 127: return "не найдена процедура в зависимости";
    case 193: return "образ не того формата — разрядность не совпадает";
    case 225: return "антивирус заблокировал загрузку файла (ERROR_VIRUS_INFECTED)";
    case 998: return "образ в памяти повреждён";
    case 1114: return "DllMain (или инициализация CRT) вернула FALSE";
    case 1157: return "часть образа не найдена — файл в кэше обрезан или битый";
    case 1920: return "система не дала доступ к файлу (антивирус/Smart App Control)";
    default: return "без расшифровки";
    }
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

// Читаем статус уже загруженной в игру DLL через её же экспорты: так видно,
// стартовала ли она, а если нет — почему (текст ошибки из SkeetCopyStartupError).
// База загруженной DLL. Главный источник — результат LoadLibraryW (exit code
// удалённого потока): он не зависит от того, попал ли модуль в списки к моменту
// опроса. Списки (PEB и Toolhelp) нужны как перепроверка и как подсказка, если
// по этой базе PE-образа нет.
DWORD resolve_module_base(HANDLE process, const std::wstring& folder, DWORD thread_base,
                          const std::vector<char>& local_dll) {
    const DWORD local_size = local_image_size(local_dll);
    DWORD module_base = 0;
    const DWORD image = remote_image_size(process, thread_base);
    if (image) {
        module_base = thread_base;
        if (!local_size)
            log_line(folder, "модуль в памяти по базе %08lX, SizeOfImage %08lX",
                     thread_base, image);
        else
            log_line(folder, "модуль в памяти по базе %08lX, SizeOfImage %08lX (%s)", thread_base,
                     image, image == local_size ? "совпадает с кэшем" : "НЕ совпадает с кэшем");
    } else {
        log_line(folder, "по базе %08lX из LoadLibraryW нет PE-образа", thread_base);
    }

    DWORD peb = 0;
    const auto modules = peb_modules(process, &peb);
    if (modules.empty()) {
        log_line(folder, "PEB игры не читается — список модулей проверить не смог");
    } else {
        log_line(folder, "в PEB игры %zu модулей", modules.size());
        for (const auto& entry : modules) {
            const auto base = static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(entry.modBaseAddr));
            if (_wcsicmp(entry.szModule, kDllName) == 0 || base == thread_base) {
                log_line(folder, "PEB: %ls по базе %08lX, размер %08lX, путь %ls",
                         entry.szModule[0] ? entry.szModule : L"(без имени)", base,
                         entry.modBaseSize, entry.szExePath[0] ? entry.szExePath : L"(нет)");
                if (!module_base && base &&
                    (!local_size || remote_image_size(process, base) == local_size))
                    module_base = base;
            }
        }
    }

    {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32,
                                                   GetProcessId(process));
        if (snapshot == INVALID_HANDLE_VALUE) {
            log_line(folder, "Toolhelp не открыл список модулей, Win32 %lu",
                     static_cast<unsigned long>(GetLastError()));
        } else {
            MODULEENTRY32W entry{};
            entry.dwSize = sizeof entry;
            size_t count = 0;
            bool named = false;
            bool based = false;
            if (Module32FirstW(snapshot, &entry)) {
                do {
                    ++count;
                    const auto base =
                        static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(entry.modBaseAddr));
                    if (_wcsicmp(entry.szModule, kDllName) == 0)
                        named = true;
                    if (base == thread_base)
                        based = true;
                } while (Module32NextW(snapshot, &entry));
            }
            const DWORD error = GetLastError();
            CloseHandle(snapshot);
            log_line(folder, "Toolhelp: %zu модулей, по имени %ls, по базе %ls", count,
                     named ? L"есть" : L"нет", based ? L"есть" : L"нет");
            if (!count)
                log_line(folder, "перечисление модулей через Toolhelp не удалось, Win32 %lu",
                         static_cast<unsigned long>(error));
        }
    }
    return module_base;
}

void report_startup_status(HANDLE process, const std::wstring& folder,
                           const std::vector<char>& local_dll, DWORD thread_base) {
    const DWORD status_rva = export_rva(local_dll, "SkeetGetStatus");
    const DWORD error_offset = export_rva(local_dll, "SkeetCopyStartupError");
    if (!status_rva) {
        log_line(folder, "в кэше DLL без экспорта SkeetGetStatus — статус не прочитать");
        return;
    }
    const DWORD module_base = resolve_module_base(process, folder, thread_base, local_dll);
    if (!module_base) {
        log_line(folder, "DLL не отображена в памяти игры — модуль выгрузился или не загрузился");
        return;
    }
    const DWORD status_function = module_base + status_rva;
    DWORD status = 0;
    bool reachable = true;
    for (int attempt = 0; attempt != 60; ++attempt) { // 60 * 500 мс = до 30 с
        std::vector<unsigned char> code;
        code.push_back(0xB8); // mov eax, imm32
        append_u32(code, status_function);
        code.push_back(0xFF);
        code.push_back(0xD0); // call eax
        code.push_back(0xC2); // ret 4
        code.push_back(0x04);
        code.push_back(0x00);
        if (!run_remote_code(process, code, &status)) {
            reachable = false;
            break;
        }
        if (status != 1) // 1 = initializing
            break;
        Sleep(500);
    }
    if (!reachable) {
        log_line(folder, "SkeetGetStatus (%08lX) не вызвался в игре — DLL не отвечает",
                 static_cast<unsigned long>(status_function));
        return;
    }
    log_line(folder, "статус DLL: %lu (%s)", static_cast<unsigned long>(status),
             status_name(status));
    if (status == 1)
        log_line(folder, "DLL застряла в инициализации (дольше 30 с) — она всё ещё стартует");
    if (status == 2)
        log_line(folder, "чит готов: меню открывается удержанием клавиши Delete");
    if ((status == 3 || status == 4) && error_offset) {
        void* buffer = VirtualAllocEx(process, nullptr, 4096, MEM_COMMIT | MEM_RESERVE,
                                      PAGE_READWRITE);
        if (buffer) {
            std::vector<unsigned char> code;
            code.push_back(0x68); // push 4096
            append_u32(code, 4096);
            code.push_back(0x68); // push buffer
            append_u32(code, static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(buffer)));
            code.push_back(0xB8); // mov eax, fn
            append_u32(code, module_base + error_offset);
            code.push_back(0xFF);
            code.push_back(0xD0); // call eax
            code.push_back(0x83); // add esp, 8
            code.push_back(0xC4);
            code.push_back(0x08);
            code.push_back(0x31); // xor eax, eax
            code.push_back(0xC0);
            code.push_back(0xC2); // ret 4
            code.push_back(0x04);
            code.push_back(0x00);
            DWORD unused = 0;
            if (run_remote_code(process, code, &unused)) {
                char text[4096]{};
                if (ReadProcessMemory(process, buffer, text, sizeof text - 1, nullptr))
                    log_line(folder, "ошибка инициализации: %s", text);
            }
            VirtualFreeEx(process, buffer, 0, MEM_RELEASE);
        }
    }
    // Контроль через пару секунд: модуль должен остаться в памяти. Если его нет,
    // DLL выгрузилась сама (так бывает при откате инициализации) — это ответ,
    // почему «заинжектил, а ничего не происходит».
    Sleep(2000);
    if (remote_image_size(process, module_base))
        log_line(folder, "контроль: модуль на месте по базе %08lX",
                 static_cast<unsigned long>(module_base));
    else
        log_line(folder, "контроль: модуль по базе %08lX из памяти исчез — DLL выгрузилась",
                 static_cast<unsigned long>(module_base));
}

struct LoadResult {
    bool loaded = false;
    DWORD base = 0;   // HMODULE, который вернул LoadLibraryW
    DWORD error = 0;  // GetLastError из того же потока игры
};

// Загрузка DLL чужим потоком с выносом причины отказа. Простой
// CreateRemoteThread(LoadLibraryW) не даёт кода ошибки: GetLastError живёт в
// потоке игры, поэтому его надо снять там же и положить в память, доступную
// лоадеру. Код-обёртка: LoadLibraryW(path) → слот HMODULE →
// GetLastError() → слот кода → ret.
LoadResult load_library_in_process(HANDLE process, const std::wstring& dll_path,
                                   const std::wstring& folder, bool altered_search_path = false) {
    LoadResult result;
    const auto kernel = GetModuleHandleW(L"kernel32.dll");
    const auto address_of = [&](const char* name) {
        const auto found = kernel ? GetProcAddress(kernel, name) : nullptr;
        return found ? static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(found)) : 0;
    };
    // Вторая попытка — LoadLibraryExW с LOAD_WITH_ALTERED_SEARCH_PATH: зависимости
    // ищутся рядом с самой DLL, а не по поисковому пути игры.
    const DWORD load_library =
        altered_search_path ? address_of("LoadLibraryExW") : address_of("LoadLibraryW");
    const DWORD last_error = address_of("GetLastError");
    if (!load_library || !last_error) {
        log_line(folder, "в kernel32 нет LoadLibraryW/GetLastError — инжект невозможен");
        return result;
    }
    const DWORD path_bytes = static_cast<DWORD>((dll_path.size() + 1) * sizeof(wchar_t));
    const DWORD hm_slot = (path_bytes + 3) & ~3u;      // выравнивание по 4
    const DWORD err_slot = hm_slot + 4;
    const DWORD code_offset = err_slot + 4;
    const DWORD block_size = code_offset + 64;
    void* block = VirtualAllocEx(process, nullptr, block_size, MEM_COMMIT | MEM_RESERVE,
                                 PAGE_EXECUTE_READWRITE);
    if (!block) {
        log_line(folder, "VirtualAllocEx не дал память в игре, Win32 %lu",
                 static_cast<unsigned long>(GetLastError()));
        return result;
    }
    const auto base = static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(block));
    const DWORD path_address = base;
    const DWORD code_address = base + code_offset;
    std::vector<unsigned char> code;
    code.push_back(0xB8); // mov eax, LoadLibraryW / LoadLibraryExW
    append_u32(code, load_library);
    if (altered_search_path) {
        code.push_back(0x6A); // push 8 = LOAD_WITH_ALTERED_SEARCH_PATH
        code.push_back(0x08);
        code.push_back(0x6A); // push 0 = hFile
        code.push_back(0x00);
    }
    code.push_back(0x68); // push путь
    append_u32(code, path_address);
    code.push_back(0xFF);
    code.push_back(0xD0); // call eax
    code.push_back(0xA3); // mov [слот], eax — HMODULE
    append_u32(code, base + hm_slot);
    code.push_back(0xB8); // mov eax, GetLastError
    append_u32(code, last_error);
    code.push_back(0xFF);
    code.push_back(0xD0); // call eax
    code.push_back(0xA3); // mov [слот], eax — код ошибки
    append_u32(code, base + err_slot);
    code.push_back(0x31); // xor eax, eax
    code.push_back(0xC0);
    code.push_back(0xC3); // ret
    bool written = WriteProcessMemory(process, block, dll_path.c_str(), path_bytes, nullptr) != FALSE;
    written = written && WriteProcessMemory(process, reinterpret_cast<void*>(
                                                         static_cast<std::uintptr_t>(code_address)),
                                            code.data(), code.size(), nullptr) != FALSE;
    if (!written) {
        log_line(folder, "WriteProcessMemory отказал, Win32 %lu",
                 static_cast<unsigned long>(GetLastError()));
        VirtualFreeEx(process, block, 0, MEM_RELEASE);
        return result;
    }
    // Первая попытка грузит сразу, следующие — повтор: антивирус иногда рубит
    // только первое обращение к свежему файлу.
    for (int attempt = 0; attempt != 3; ++attempt) {
        DWORD module = 0;
        DWORD error = 0;
        read_remote(process, base + hm_slot, &module, sizeof module);
        read_remote(process, base + err_slot, &error, sizeof error);
        HANDLE thread = CreateRemoteThread(
            process, nullptr, 0,
            reinterpret_cast<LPTHREAD_START_ROUTINE>(
                static_cast<std::uintptr_t>(code_address)),
            nullptr, 0, nullptr);
        if (!thread) {
            result.error = GetLastError();
            log_line(folder, "CreateRemoteThread не создался, Win32 %lu",
                     static_cast<unsigned long>(result.error));
            break;
        }
        const DWORD waited = WaitForSingleObject(thread, kInjectTimeoutMs);
        CloseHandle(thread);
        if (waited == WAIT_TIMEOUT) {
            log_line(folder,
                     "LoadLibraryW не вернулся за %lu мс: DllMain зависла (например, на "
                     "MessageBox с ошибкой инициализации)",
                     static_cast<unsigned long>(kInjectTimeoutMs));
            break;
        }
        read_remote(process, base + hm_slot, &module, sizeof module);
        read_remote(process, base + err_slot, &error, sizeof error);
        if (module) {
            result.loaded = true;
            result.base = module;
            log_line(folder, "LoadLibraryW в игре вернул %08lX (модуль отображён)",
                     static_cast<unsigned long>(module));
            break;
        }
        result.error = error;
        log_line(folder, "%ls в игре вернул 00000000, Win32 %lu (%s)",
                 altered_search_path ? L"LoadLibraryExW" : L"LoadLibraryW",
                 static_cast<unsigned long>(error), load_error_hint(error));
        if (attempt + 1 != 3) {
            log_line(folder, "повторная попытка загрузки %d из 3", attempt + 2);
            Sleep(700);
        }
    }
    VirtualFreeEx(process, block, 0, MEM_RELEASE);
    return result;
}

bool inject(DWORD pid, const std::wstring& dll, const std::wstring& folder,
            const std::vector<char>& local_dll) {
    if (!pid)
        return false;
    HANDLE process = nullptr;
    for (int attempt = 0; attempt != 40 && !process; ++attempt) {
        process = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
                                  PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
                              FALSE, pid);
        if (!process) {
            const DWORD error = GetLastError();
            if (attempt == 0)
                log_line(folder, "OpenProcess(pid %lu) отказ, Win32 %lu (нужны права администратора)",
                         static_cast<unsigned long>(pid), static_cast<unsigned long>(error));
            Sleep(250);
        }
    }
    if (!process) {
        log_line(folder, "не смог открыть процесс игры — инжект не выполнен");
        return false;
    }
    {
        // Перед загрузкой: разрядность игры и нет ли в ней уже нашего модуля.
        BOOL wow64 = FALSE;
        if (IsWow64Process(process, &wow64))
            log_line(folder, "игра: %s процесс", wow64 ? "64-битный (WOW64)" : "32-битный");
        else
            log_line(folder, "разрядность игры узнать не удалось, Win32 %lu",
                     static_cast<unsigned long>(GetLastError()));
        const auto existing = peb_modules(process, nullptr);
        for (const auto& entry : existing) {
            if (_wcsicmp(entry.szModule, kDllName) == 0)
                log_line(folder, "в игре уже был загружен %ls по базе %08lX (%ls)", kDllName,
                         static_cast<unsigned long>(
                             reinterpret_cast<std::uintptr_t>(entry.modBaseAddr)),
                         entry.szExePath[0] ? entry.szExePath : L"(путь неизвестен)");
        }
    }
    // Инжект в только что запущенную игру — отдельная причина отказа: пока игра
    // не догрузила client.dll, LoadLibraryW может вернуть 0 без внятного кода.
    {
        const DWORD settle_ms = 15000;  // процесс не моложе — значит уже меню
        const DWORD wait_ms = 60000;    // сколько всего ждём готовности игры
        DWORD waited = 0;
        for (;;) {
            bool client_loaded = false;
            for (const auto& entry : peb_modules(process, nullptr))
                if (_wcsicmp(entry.szModule, L"client.dll") == 0)
                    client_loaded = true;
            FILETIME created{}, exited{}, kernel_time{}, user_time{};
            ULONGLONG age_ms = 0;
            if (GetProcessTimes(process, &created, &exited, &kernel_time, &user_time)) {
                FILETIME now{};
                GetSystemTimeAsFileTime(&now);
                ULARGE_INTEGER a{}, b{};
                a.LowPart = now.dwLowDateTime;
                a.HighPart = now.dwHighDateTime;
                b.LowPart = created.dwLowDateTime;
                b.HighPart = created.dwHighDateTime;
                if (a.QuadPart > b.QuadPart)
                    age_ms = (a.QuadPart - b.QuadPart) / 10000;
            }
            if (client_loaded && age_ms >= settle_ms) {
                log_line(folder, "игра готова: client.dll загружен, процессу %llu с",
                         static_cast<unsigned long long>(age_ms / 1000));
                break;
            }
            if (waited >= wait_ms) {
                log_line(folder, "игра так и не догрузилась за %lu с (client.dll %ls, возраст %llu с) — инжекчу как есть",
                         static_cast<unsigned long>(wait_ms / 1000),
                         client_loaded ? L"есть" : L"нет",
                         static_cast<unsigned long long>(age_ms / 1000));
                break;
            }
            if (!waited)
                log_line(folder, "жду готовности игры: client.dll %ls, возраст процесса %llu с",
                         client_loaded ? L"загружен" : L"ещё нет",
                         static_cast<unsigned long long>(age_ms / 1000));
            Sleep(1000);
            waited += 1000;
        }
    }
    LoadResult load = load_library_in_process(process, dll, folder);
    if (!load.loaded && (load.error == 126 || load.error == 127)) {
        log_line(folder, "пробую LoadLibraryExW: зависимости ищем рядом с самой DLL");
        const LoadResult retry = load_library_in_process(process, dll, folder, true);
        if (retry.loaded)
            load = retry;
    }
    if (load.loaded)
        report_startup_status(process, folder, local_dll, load.base);
    else
        log_line(folder, "DLL не загрузилась в игру, Win32 %lu (%s)",
                 static_cast<unsigned long>(load.error), load_error_hint(load.error));
    CloseHandle(process);
    return load.loaded;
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

    log_text().clear();
    log_line(folder, "skeet-loader старт, кэш: %ls", folder.c_str());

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
    const std::vector<char> cached_bytes = read_bytes(dll_path);
    const bool cached = looks_like_dll(cached_bytes);
    log_line(folder, "кэш: %ls (%zu байт), метка версии %s", kDllName, cached_bytes.size(),
             local.empty() ? "нет" : local.c_str());
    if (remote.empty())
        log_line(folder, "GitHub недоступен — работаю тем, что в кэше");
    else
        log_line(folder, "GitHub: коммит %s%s", remote.c_str(),
                 remote == local ? " (совпадает с кэшем)" : " (в кэше другая версия)");

    if (remote.empty()) {
        // GitHub недоступен: работаем тем, что уже лежит в кэше.
        if (!cached) {
            log_line(folder, "кэш пуст или битый, а GitHub недоступен — инжектить нечего");
            return stop(1);
        }
    } else if (remote != local || !cached) {
        std::vector<char> dll;
        const bool fetched =
            download_dll(widen(remote), remote_path, dll) && write_file(temp_path, dll);
        bool replaced = false;
        if (fetched)
            replaced = MoveFileExW(temp_path.c_str(), dll_path.c_str(),
                                   MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
        if (replaced) {
            log_line(folder, "скачал новую DLL (%zu байт)", dll.size());
            write_file(version_path, std::vector<char>(remote.begin(), remote.end()));
        } else {
            log_line(folder, "скачать DLL не удалось%s — работаю из кэша", fetched ? "" : " (сеть)");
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
    if (!pid) {
        const DWORD cs2 = process_id_of(L"cs2.exe");
        log_line(folder, "csgo.exe не запущен%s — инжект не выполнялся",
                 cs2 ? " (найден cs2.exe: это Counter-Strike 2, наш DLL только для CS:GO)"
                     : " (запусти игру и дождись главного меню)");
        return stop(1);
    }
    log_line(folder, "нашёл csgo.exe, pid %lu", static_cast<unsigned long>(pid));
    const std::vector<char> local_dll = read_bytes(dll_path);
    log_line(folder, "инжекчу %ls (%zu байт)", dll_path.c_str(), local_dll.size());
    {
        const auto dependencies = import_names(local_dll);
        std::string joined;
        for (const auto& name : dependencies) {
            if (!joined.empty())
                joined += ", ";
            joined += name;
        }
        log_line(folder, "импорт: %s", joined.empty() ? "(нет)" : joined.c_str());
    }
    const bool injected = inject(pid, dll_path, folder, local_dll);
    log_line(folder, injected ? "инжект выполнен" : "инжект не удался");
    return injected ? 0 : stop(1);
}
