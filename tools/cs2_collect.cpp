// cs2_collect.exe — собирает файлы CS2 для реверса.
//
// Зачем: в папке установки Counter-Strike Global Offensive лежат сразу два
// клиента — легаси CS:GO (32-битный: csgo.exe, bin\*.dll, csgo\bin\*.dll) и
// CS2 (64-битный: game\bin\win64\*.dll, game\bin\win64\cs2.exe). Инструмент
// отличает их по PE-заголовку (Machine 0x8664 = x64, у CS:GO 0x014C = x86),
// копирует всё нужное для CS2 в одну папку и пишет отчёт: что, откуда, какие
// файлы ядра не нашлись.
//
// По умолчанию копирует ТОЛЬКО те файлы, что нужны для чита (25 штук), плюс
// индексы VPK для схем. Всё остальное из game\bin\win64 считается, но не
// копируется; нужно всё подряд — ключ --all.
//
// Запуск:
//   cs2_collect.exe                            — только нужные файлы, пути по умолчанию
//   cs2_collect.exe --all                      — всё из game\bin\win64, кроме редистов
//   cs2_collect.exe "D:\...\Counter-Strike Global Offensive"
//   cs2_collect.exe "D:\...\Counter-Strike Global Offensive" "D:\dump"
// Можно просто перетащить папку игры на exe.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <conio.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <string>
#include <vector>

namespace {

// ---------------------------------------------------------------- настройки --
constexpr wchar_t kDefaultRoot[] =
    L"E:\\SteamLibrary\\steamapps\\common\\Counter-Strike Global Offensive";
constexpr wchar_t kDefaultDest[] = L"C:\\Users\\pc\\Desktop\\cs2 file";
constexpr int kMaxDepth = 12;
constexpr std::uint64_t kVpkLimit = 512ull * 1024 * 1024; // индексы VPK маленькие

// Что нужно, чтобы писать свой чит под CS2. Список используется только для
// отчёта («ядро на месте / не найдено»), копируется всё x64-ное.
const wchar_t* const kCore[] = {
    L"client.dll",        L"engine2.dll",        L"schemasystem.dll", L"tier0.dll",
    L"animationsystem.dll", L"networksystem.dll", L"vphysics2.dll",    L"materialsystem2.dll",
    L"shaderapidx11.dll", L"scenesystem.dll",    L"rendersystemdx11.dll",
    L"panorama.dll",      L"panoramauiclient.dll", L"resourcesystem.dll",
    L"filesystem_stdio.dll", L"soundsystem.dll", L"particles.dll",     L"meshsystem.dll",
    L"pulse_system.dll",  L"matchmaking.dll",    L"server.dll",       L"host.dll",
    L"steamnetworkingsockets.dll", L"libsteam_api64.dll", L"cs2.exe"};

const wchar_t* const kCoreWhy[] = {
    L"сущности, игрок, оружие, хитбоксы",
    L"интерфейсы движка, CGlobalVars, prediction",
    L"CSchemaSystem: классы и поля (оффсеты CS2)",
    L"ConVar, аллокаторы, логи",
    L"скелет, кости, hitbox-сеты",
    L"слоты, сетевая сериализация",
    L"трейсы/raycast: видимость, пробитие",
    L"материалы: чамсы",
    L"шейдерный рендер",
    L"сцена, draw-очередь",
    L"рендер-девайс",
    L"GUI: панорама",
    L"GUI: UI-клиент панорамы",
    L"ресурсы и схемы",
    L"файловая система движка",
    L"звук",
    L"частицы",
    L"меши",
    L"Pulse (скрипты UI)",
    L"матчмейкинг",
    L"сервер (локальные тесты)",
    L"хост-команды движка",
    L"сетевые сокеты",
    L"Steam API (Linux/клиент)",
    L"сам процесс игры"};

// Редистрибутивы, которые лежат в game\bin\win64 рядом с CS2: к реверсу игры
// отношения не имеют, места занимают много, поэтому не копируются никогда.
const wchar_t* const kRedist[] = {
    L"d3dcompiler_47.dll",  L"vcruntime140.dll",  L"vcruntime140_1.dll",
    L"msvcp140.dll",        L"msvcp140_1.dll",    L"msvcp140_2.dll",
    L"msvcp140_atomic_wait.dll", L"msvcp140_codecvt_ids.dll",
    L"concrt140.dll",       L"ucrtbase.dll",      L"steam_api64.dll",
    L"d3dx9_43.dll",        L"xinput1_3.dll"};

// ------------------------------------------------------------------ утилиты --
std::wstring lower(std::wstring text) {
    for (auto& ch : text)
        ch = static_cast<wchar_t>(towlower(ch));
    return text;
}

bool ends_with(const std::wstring& text, const wchar_t* suffix) {
    const std::size_t length = wcslen(suffix);
    return text.size() >= length && _wcsicmp(text.c_str() + text.size() - length, suffix) == 0;
}

bool contains_directory(const std::wstring& path, const wchar_t* what) {
    return lower(path).find(lower(what)) != std::wstring::npos;
}

std::string utf8(const std::wstring& text) {
    if (text.empty())
        return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                                         nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(), size,
                        nullptr, nullptr);
    return out;
}

void out(const std::string& text) {
    std::fwrite(text.data(), 1, text.size(), stdout);
    std::fflush(stdout);
}

void line(const std::string& text) { out(text + "\n"); }

std::string hex32(std::uint32_t value, int digits) {
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, "%0*X", digits, value);
    return buffer;
}

bool file_exists(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES;
}

bool is_directory(const std::wstring& path) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
}

// Создаёт папку со всеми промежуточными уровнями.
bool ensure_directory(const std::wstring& path) {
    if (path.empty())
        return false;
    std::wstring current;
    for (std::size_t i = 0; i <= path.size(); ++i) {
        if (i == path.size() || path[i] == L'\\' || path[i] == L'/') {
            if (!current.empty() && current.back() != L':')
                CreateDirectoryW(current.c_str(), nullptr);
            if (i == path.size())
                break;
        }
        if (i < path.size())
            current.push_back(path[i]);
    }
    return is_directory(path);
}

// Убирает кавычки и хвостовые слэши: путь может прийти из перетаскивания папки.
std::wstring clean_path(std::wstring path) {
    while (!path.empty() && (path.front() == L'"' || path.front() == L' '))
        path.erase(path.begin());
    while (!path.empty() && (path.back() == L'"' || path.back() == L' '))
        path.pop_back();
    while (path.size() > 3 && (path.back() == L'\\' || path.back() == L'/'))
        path.pop_back();
    return path;
}

std::wstring file_name_of(const std::wstring& path) {
    const std::size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

// ------------------------------------------------------------- PE-заголовок --
struct PeInfo {
    bool pe = false;
    unsigned short machine = 0;
    unsigned short magic = 0;
    unsigned short subsystem = 0;
    std::uint32_t size_of_image = 0;
    std::uint32_t timestamp = 0;
    bool dll = false;
};

// Чистый разбор: dos — начало файла, nt — то, на что указывает e_lfanew.
bool analyze(const unsigned char* dos, std::size_t dos_size, const unsigned char* nt,
             std::size_t nt_size, PeInfo& info) {
    info = PeInfo{};
    if (!dos || dos_size < 0x40 || dos[0] != 'M' || dos[1] != 'Z')
        return false;
    std::uint32_t nt_offset = 0;
    std::memcpy(&nt_offset, dos + 0x3C, sizeof nt_offset);
    if (nt_offset < 0x40) // e_lfanew не может указывать внутрь DOS-заголовка
        return false;
    if (!nt || nt_size < 0x60 || std::memcmp(nt, "PE\0\0", 4) != 0)
        return false;
    info.pe = true;
    std::memcpy(&info.machine, nt + 4, sizeof info.machine);       // Machine
    std::memcpy(&info.timestamp, nt + 8, sizeof info.timestamp);   // TimeDateStamp
    unsigned short characteristics = 0;
    std::memcpy(&characteristics, nt + 0x16, sizeof characteristics); // Characteristics
    info.dll = (characteristics & 0x2000) != 0;                     // IMAGE_FILE_DLL
    std::memcpy(&info.magic, nt + 0x18, sizeof info.magic);         // OptionalHeader.Magic
    std::memcpy(&info.subsystem, nt + 0x5C, sizeof info.subsystem); // OptionalHeader.Subsystem
    std::memcpy(&info.size_of_image, nt + 0x50, sizeof info.size_of_image); // SizeOfImage
    return true;
}

// Читает заголовок реального файла: сначала DOS-часть, потом PE по смещению.
bool read_pe(const std::wstring& path, PeInfo& info, std::uint64_t* file_size) {
    info = PeInfo{};
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER size{};
    GetFileSizeEx(file, &size);
    if (file_size)
        *file_size = static_cast<std::uint64_t>(size.QuadPart);
    unsigned char dos[0x40]{};
    DWORD read = 0;
    const bool dos_ok = ReadFile(file, dos, sizeof dos, &read, nullptr) != FALSE && read == sizeof dos;
    unsigned char nt[0x100]{};
    bool nt_ok = false;
    DWORD nt_read = 0;
    if (dos_ok && dos[0] == 'M' && dos[1] == 'Z') {
        std::uint32_t nt_offset = 0;
        std::memcpy(&nt_offset, dos + 0x3C, sizeof nt_offset);
        LARGE_INTEGER where{};
        where.QuadPart = nt_offset;
        if (SetFilePointerEx(file, where, nullptr, FILE_BEGIN) &&
            ReadFile(file, nt, sizeof nt, &nt_read, nullptr))
            nt_ok = true;
    }
    CloseHandle(file);
    if (!dos_ok)
        return false;
    return analyze(dos, sizeof dos, nt, nt_ok ? nt_read : 0, info);
}

constexpr unsigned short kMachineAmd64 = 0x8664;
constexpr unsigned short kMachineI386 = 0x014C;

bool is_x64(const PeInfo& info) {
    return info.pe && info.machine == kMachineAmd64 && info.magic == 0x20B; // PE32+
}

// ------------------------------------------------------------------ поиск ----
struct Found {
    std::wstring path;
    std::wstring name;
    std::uint64_t size = 0;
    PeInfo info;
    bool vpk_index = false;
    bool in_game_tree = false;
    bool core = false;
    std::size_t core_index = 0;
};

struct Stats {
    std::size_t scanned = 0;
    std::size_t x64 = 0;
    std::size_t x86 = 0;
    std::size_t skipped_other = 0;
    std::vector<std::wstring> x86_examples;
};

void scan_directory(const std::wstring& directory, int depth, std::vector<Found>& found,
                    Stats& stats) {
    if (depth > kMaxDepth)
        return;
    std::wstring pattern = directory;
    if (!pattern.empty() && pattern.back() != L'\\')
        pattern.push_back(L'\\');
    pattern += L"*";

    WIN32_FIND_DATAW data{};
    HANDLE search = FindFirstFileW(pattern.c_str(), &data);
    if (search == INVALID_HANDLE_VALUE)
        return;
    do {
        const std::wstring name = data.cFileName;
        if (name == L"." || name == L"..")
            continue;
        std::wstring full = directory;
        if (!full.empty() && full.back() != L'\\')
            full.push_back(L'\\');
        full += name;

        if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
            if ((data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
                continue; // символические ссылки Steam-библиотек не обходим
            scan_directory(full, depth + 1, found, stats);
            continue;
        }

        const bool is_dll = ends_with(name, L".dll");
        const bool is_exe = ends_with(name, L".exe");
        const bool is_vpk = ends_with(name, L"_dir.vpk");
        if (!is_dll && !is_exe && !is_vpk)
            continue;

        ++stats.scanned;
        const std::uint64_t size =
            (static_cast<std::uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;

        if (is_vpk) {
            if (size == 0 || size > kVpkLimit) {
                ++stats.skipped_other;
                continue;
            }
            Found item;
            item.path = full;
            item.name = name;
            item.size = size;
            item.vpk_index = true;
            item.in_game_tree = contains_directory(full, L"\\game\\");
            found.push_back(item);
            continue;
        }

        PeInfo info;
        if (!read_pe(full, info, nullptr) || !info.pe) {
            ++stats.skipped_other;
            continue;
        }
        if (!is_x64(info)) {
            if (info.machine == kMachineI386) {
                ++stats.x86;
                if (stats.x86_examples.size() < 6)
                    stats.x86_examples.push_back(full);
            } else {
                ++stats.skipped_other;
            }
            continue;
        }

        Found item;
        item.path = full;
        item.name = name;
        item.size = size;
        item.info = info;
        item.in_game_tree = contains_directory(full, L"\\game\\");
        for (std::size_t i = 0; i < sizeof kCore / sizeof kCore[0]; ++i) {
            if (_wcsicmp(name.c_str(), kCore[i]) == 0) {
                item.core = true;
                item.core_index = i;
                break;
            }
        }
        ++stats.x64;
        found.push_back(item);
    } while (FindNextFileW(search, &data));
    FindClose(search);
}

// Автопоиск установки, если указанного пути нет: перебираем диски и обычные
// места установки Steam.
std::wstring guess_root() {
    static const wchar_t* const relative[] = {
        L"\\SteamLibrary\\steamapps\\common\\Counter-Strike Global Offensive",
        L"\\Games\\SteamLibrary\\steamapps\\common\\Counter-Strike Global Offensive",
        L"\\Program Files (x86)\\Steam\\steamapps\\common\\Counter-Strike Global Offensive",
        L"\\Program Files\\Steam\\steamapps\\common\\Counter-Strike Global Offensive",
        L"\\Steam\\steamapps\\common\\Counter-Strike Global Offensive"};
    const DWORD drives = GetLogicalDrives();
    for (int letter = 0; letter != 26; ++letter) {
        if ((drives & (1u << letter)) == 0)
            continue;
        const wchar_t drive[3] = {static_cast<wchar_t>(L'A' + letter), L':', L'\0'};
        for (const wchar_t* suffix : relative) {
            std::wstring candidate = drive;
            candidate += suffix;
            if (file_exists(candidate) && is_directory(candidate))
                return candidate;
        }
    }
    return {};
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleTitleW(L"cs2_collect — файлы CS2 для реверса");

    line("=== cs2_collect: собираю файлы CS2 (x64), легаси CS:GO (x86) пропускаю ===");

    // Разбор аргументов: по умолчанию только ядро (--core), --all — всё.
    bool core_only = true;
    std::vector<std::wstring> positional;
    for (int i = 1; i < argc; ++i) {
        std::wstring argument = clean_path(argv[i]);
        if (_wcsicmp(argument.c_str(), L"--core") == 0) {
            core_only = true;
            continue;
        }
        if (_wcsicmp(argument.c_str(), L"--all") == 0) {
            core_only = false;
            continue;
        }
        if (!argument.empty())
            positional.push_back(argument);
    }

    std::wstring root = positional.size() > 0 ? positional[0] : kDefaultRoot;
    std::wstring dest = positional.size() > 1 ? positional[1] : kDefaultDest;

    if (!is_directory(root) && file_exists(root)) {
        // Перетащили файл вместо папки — берём его каталог.
        const std::size_t slash = root.find_last_of(L"\\/");
        if (slash != std::wstring::npos)
            root = root.substr(0, slash);
    }

    if (!is_directory(root)) {
        line("папка игры не найдена: " + utf8(root));
        const std::wstring guessed = guess_root();
        if (guessed.empty()) {
            line("и не смог найти установку автоматически.");
            line("запусти так: cs2_collect.exe \"<путь к Counter-Strike Global Offensive>\"");
            line("по умолчанию копируются только нужные файлы; --all — всё подряд");
            line("");
            line("нажми любую клавишу, чтобы закрыть окно...");
            (void)_getch();
            return 1;
        }
        root = guessed;
        line("нашёл сам: " + utf8(root));
    }

    if (!file_exists(L"C:\\Users\\pc\\Desktop") && positional.size() <= 1) {
        wchar_t profile[MAX_PATH]{};
        if (GetEnvironmentVariableW(L"USERPROFILE", profile, MAX_PATH)) {
            dest = std::wstring(profile) + L"\\Desktop\\cs2 file";
        }
    }

    line("игра:  " + utf8(root));
    line("куда:  " + utf8(dest));

    if (file_exists(root + L"\\csgo.exe"))
        line("в папке есть легаси CS:GO (csgo.exe) — его 32-битные файлы будут пропущены");

    std::vector<Found> found;
    Stats stats;
    line("сканирую дерево...");
    scan_directory(root, 0, found, stats);

    // x64 вне дерева game\ — обычно это чужие библиотеки (Steam, оверлеи).
    std::vector<Found> copy;
    copy.reserve(found.size());
    std::size_t foreign = 0;
    std::size_t redist = 0;
    for (const auto& item : found) {
        bool is_redist = false;
        for (const wchar_t* name : kRedist) {
            if (_wcsicmp(item.name.c_str(), name) == 0) {
                is_redist = true;
                break;
            }
        }
        if (is_redist) {
            ++redist;
            continue;
        }
        if (core_only && !item.core && !item.vpk_index) {
            ++foreign;
            continue;
        }
        if (item.vpk_index || item.in_game_tree) {
            copy.push_back(item);
        } else {
            ++foreign;
        }
    }
    if (core_only)
        line("режим по умолчанию: копирую только файлы, нужные для чита (25 штук); "
             "всё подряд — ключ --all");
    else
        line("режим --all: копирую все x64-файлы CS2, кроме редистрибутивов");

    if (copy.empty() && !found.empty()) {
        // В путях нет \game\ (папку игры перенесли/переименовали) — копируем всё
        // x64-ное, что нашли, чтобы не остаться с пустой папкой вывода.
        line("в путях нет \\game\\ — копирую все найденные x64-файлы");
        copy = found;
        foreign = 0;
    }

    if (copy.empty()) {
        line("не нашёл ни одного x64-файла CS2.");
        line("проверь, что CS2 установлен (game\\bin\\win64\\client.dll), а не только легаси CS:GO.");
        line("");
        line("нажми любую клавишу, чтобы закрыть окно...");
        (void)_getch();
        return 2;
    }

    if (!ensure_directory(dest)) {
        line("не смог создать папку вывода: " + utf8(dest));
        line("");
        line("нажми любую клавишу, чтобы закрыть окно...");
        (void)_getch();
        return 3;
    }

    line("");
    line("--- копирую ---");

    std::vector<std::pair<std::wstring, Found>> written; // имя на диске -> исходник
    std::vector<std::wstring> report;
    std::size_t copied_bytes = 0;

    for (const auto& item : copy) {
        std::wstring target = dest + L"\\" + item.name;
        const std::size_t dot = item.name.find_last_of(L'.');
        for (int attempt = 2; file_exists(target) && dot != std::wstring::npos && attempt < 100;
             ++attempt) {
            const std::wstring stem = item.name.substr(0, dot);
            const std::wstring extension = item.name.substr(dot);
            target = dest + L"\\" + stem + L"_" + std::to_wstring(attempt) + extension;
        }
        if (!CopyFileW(item.path.c_str(), target.c_str(), FALSE)) {
            line("[!] не скопировал " + utf8(item.name) + ", Win32 " +
                 std::to_string(static_cast<unsigned long>(GetLastError())));
            continue;
        }
        copied_bytes += item.size;
        written.emplace_back(file_name_of(target), item);

        std::string tag = item.vpk_index ? "[vpk] " : (item.core ? "[ядро] " : "[x64]  ");
        std::string text = tag;
        text += utf8(item.name);
        while (text.size() < 34)
            text.push_back(' ');
        text += std::to_string(item.size) + " Б";
        if (!item.vpk_index) {
            text += "  Machine " + hex32(item.info.machine, 4);
            text += "  Image " + hex32(item.info.size_of_image, 8);
            text += "  Subsystem " + std::to_string(item.info.subsystem);
            text += "  TimeDateStamp " + hex32(item.info.timestamp, 8);
        }
        line(text);
    }

    // --- чего не хватает из ядра ---------------------------------------------
    std::vector<std::wstring> missing;
    for (std::size_t i = 0; i < sizeof kCore / sizeof kCore[0]; ++i) {
        bool present = false;
        for (const auto& item : written) {
            if (_wcsicmp(item.first.c_str(), kCore[i]) == 0) {
                present = true;
                break;
            }
        }
        if (!present)
            missing.push_back(kCore[i]);
    }

    line("");
    line("--- итог ---");
    line("файлов просмотрено:        " + std::to_string(stats.scanned));
    line("CS2 (x64) скопировано:     " + std::to_string(written.size()) + ", " +
         std::to_string(copied_bytes) + " байт");
    line("CS:GO (x86) пропущено:     " + std::to_string(stats.x86));
    line("редистрибутивов отброшено: " + std::to_string(redist));
    line("прочее пропущено:         " + std::to_string(stats.skipped_other + foreign));
    if (!stats.x86_examples.empty()) {
        line("примеры пропущенного CS:GO:");
        for (const auto& example : stats.x86_examples)
            line("  " + utf8(example));
    }
    if (missing.empty()) {
        line("все файлы ядра на месте — этого хватает, чтобы писать чит под CS2");
    } else {
        line("не нашлось из ядра:");
        for (const auto& name : missing)
            line("  " + utf8(name));
    }

    // --- отчёт ---------------------------------------------------------------
    std::string text;
    text += "cs2_collect: файлы CS2 для реверса\n";
    text += core_only ? "режим: только файлы, нужные для чита\n"
                      : "режим: --all, всё из game\\bin\\win64 кроме редистрибутивов\n";
    text += "игра: " + utf8(root) + "\n";
    text += "куда: " + utf8(dest) + "\n\n";
    text += "файл; байт; machine; SizeOfImage; TimeDateStamp; ядро; исходный путь\n";
    for (const auto& item : written) {
        text += utf8(item.first) + ";";
        text += std::to_string(item.second.size) + ";";
        if (item.second.vpk_index)
            text += "-;-;-;индекс VPK (схемы);";
        else
            text += hex32(item.second.info.machine, 4) + ";" +
                    hex32(item.second.info.size_of_image, 8) + ";" +
                    hex32(item.second.info.timestamp, 8) + ";" +
                    (item.second.core ? "да" : "нет") + ";";
        text += utf8(item.second.path) + "\n";
    }
    text += "\nCS:GO (x86) пропущено: " + std::to_string(stats.x86) + "\n";
    for (const auto& example : stats.x86_examples)
        text += "  " + utf8(example) + "\n";
    if (!missing.empty()) {
        text += "\nне нашлось из ядра:\n";
        for (const auto& name : missing)
            text += "  " + utf8(name) + "\n";
    }
    text += "\nсхемы (классы и поля) лежат в game\\csgo\\pak01_*.vpk; индексы "
            "(*_dir.vpk) скопированы, оффсеты полей берутся через cs2-dumper "
            "или Source2Viewer.\n";
    text += "\nчто зачем (файлы ядра):\n";
    for (std::size_t i = 0; i < sizeof kCore / sizeof kCore[0]; ++i)
        text += "  " + utf8(kCore[i]) + " — " + utf8(kCoreWhy[i]) + "\n";

    const std::wstring report_path = dest + L"\\report.txt";
    HANDLE report_file = CreateFileW(report_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                     FILE_ATTRIBUTE_NORMAL, nullptr);
    if (report_file != INVALID_HANDLE_VALUE) {
        const unsigned char bom[3] = {0xEF, 0xBB, 0xBF};
        DWORD written_bytes = 0;
        WriteFile(report_file, bom, sizeof bom, &written_bytes, nullptr);
        WriteFile(report_file, text.data(), static_cast<DWORD>(text.size()), &written_bytes,
                  nullptr);
        CloseHandle(report_file);
        line("отчёт: " + utf8(report_path));
    }

    line("");
    line("схемы CS2 (классы и поля) лежат в game\\csgo\\pak01_*.vpk — индексы");
    line("(*_dir.vpk) скопированы; сами оффсеты полей берутся через cs2-dumper");
    line("или Source2Viewer, из этих DLL их не вытащить.");
    line("");
    line("готово. папка с файлами: " + utf8(dest));
    line("");
    line("нажми любую клавишу, чтобы закрыть окно...");
    (void)_getch();
    return 0;
}
