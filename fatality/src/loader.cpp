// fatality loader-DLL — «маппер, собранный в длл».
//
// Вшитый образ fatality (см. build.sh: payload/fatality.dll → payload.S
// .incbin) маппится в текущий процесс при загрузке этой DLL:
//   VirtualAlloc → копия заголовков/секций → фиксап внутренних указателей
//   (delta = факт. база − ImageBase дампа) → протекты секций →
//   вызов entry(image, DLL_PROCESS_ATTACH, NULL).
//
// Всё логируется в mapper.log рядом с DLL (формат как в
// rust/base/src/core/log.h): [HH:MM:SS.mmm] [MAP] сообщение.
//
// Запуск: DLL грузится вашим загрузчиком (rust/injector, LoadLibrary —
// логика маппинга выполняется в отдельном потоке, чтобы не висеть под
// loader lock, если entry полезет в LoadLibrary).

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>

// Символы из payload.S (.incbin)
extern "C" {
extern const unsigned char payload_start[];
extern const unsigned char payload_end[];
}

namespace {

// ---------------------------------------------------------------- лог ----
FILE* g_log = nullptr;

void log_init(HMODULE self) {
    char path[MAX_PATH]{};
    if (self) GetModuleFileNameA(self, path, MAX_PATH);
    char* slash = nullptr;
    for (char* p = path; *p; ++p)
        if (*p == '\\' || *p == '/') slash = p;
    const size_t n = slash ? static_cast<size_t>(slash - path + 1) : 0;
    snprintf(path + n, sizeof(path) - n, "mapper.log");
    g_log = fopen(path, "w");
    if (g_log) setvbuf(g_log, nullptr, _IONBF, 0);
}

void log_close() {
    if (g_log) {
        fclose(g_log);
        g_log = nullptr;
    }
}

void MAP(const char* fmt, ...) {
    if (!g_log) return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    fprintf(g_log, "[%02u:%02u:%02u.%03u] [MAP] ", st.wHour, st.wMinute,
            st.wSecond, st.wMilliseconds);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
}

// ------------------------------------------------------------- PE-чтение --
uint32_t rd32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

uint64_t rd64(const uint8_t* p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= static_cast<uint64_t>(p[i]) << (8 * i);
    return v;
}

void wr64(uint8_t* p, uint64_t v) {
    for (int i = 0; i < 8; ++i) p[i] = static_cast<uint8_t>(v >> (8 * i));
}

struct Section {
    uint32_t va = 0, vsz = 0, rsz = 0, raw = 0, chars = 0;
    char name[9] = {};
};

struct Pe {
    uint32_t entry = 0;
    uint64_t image_base = 0;
    uint32_t size_of_image = 0, size_of_headers = 0;
    uint16_t nsec = 0;
    Section secs[96];
};

bool parse_pe(const uint8_t* b, size_t n, Pe& pe) {
    if (n < 0x40 || b[0] != 'M' || b[1] != 'Z') return false;
    const uint32_t e = rd32(b + 0x3C);
    if (e < 0x40 || static_cast<size_t>(e) + 24 > n) return false;
    if (std::memcmp(b + e, "PE\0\0", 4) != 0) return false;
    const uint8_t* base = b + e;
    const uint16_t nsec = static_cast<uint16_t>(base[6] | (base[7] << 8));
    const uint16_t osz = static_cast<uint16_t>(base[20] | (base[21] << 8));
    const uint8_t* opt = base + 24;
    if (static_cast<size_t>(opt - b) + osz > n) return false;
    const uint16_t magic = static_cast<uint16_t>(opt[0] | (opt[1] << 8));
    if (magic != 0x20b) {
        MAP("ERROR: не PE32+ (magic=0x%x)", magic);
        return false;
    }
    pe.entry = rd32(opt + 16);
    pe.image_base = rd64(opt + 24);
    pe.size_of_image = rd32(opt + 56);
    pe.size_of_headers = rd32(opt + 60);
    pe.nsec = nsec > 96 ? 96 : nsec;
    const uint8_t* sec = opt + osz;
    for (uint16_t i = 0; i < pe.nsec; ++i) {
        const uint8_t* s = sec + static_cast<size_t>(i) * 40;
        if (static_cast<size_t>(s - b) + 40 > n) return false;
        Section& sc = pe.secs[i];
        std::memcpy(sc.name, s, 8);
        sc.name[8] = 0;
        sc.vsz = rd32(s + 8);
        sc.va = rd32(s + 12);
        sc.rsz = rd32(s + 16);
        sc.raw = rd32(s + 20);
        sc.chars = rd32(s + 36);
    }
    return true;
}

uint32_t prot_from(uint32_t chars) {
    const bool x = (chars & 0x20000000) != 0;
    const bool w = (chars & 0x80000000) != 0;
    if (x && w) return PAGE_EXECUTE_READWRITE;
    if (x) return PAGE_EXECUTE_READ;
    if (w) return PAGE_READWRITE;
    return PAGE_READONLY;
}

// -------------------------------------------------------------- маппинг --
bool map_payload() {
    const uint8_t* blob = payload_start;
    const size_t blob_sz = static_cast<size_t>(payload_end - payload_start);
    MAP("payload: %zu bytes", blob_sz);

    Pe pe;
    if (!parse_pe(blob, blob_sz, pe)) {
        MAP("ERROR: PE не разобран");
        return false;
    }
    MAP("PE: entry=0x%x base=0x%llx img=%u headers=%u nsec=%u", pe.entry,
        static_cast<unsigned long long>(pe.image_base), pe.size_of_image,
        pe.size_of_headers, pe.nsec);
    if (pe.entry >= pe.size_of_image ||
        pe.size_of_headers > pe.size_of_image) {
        MAP("ERROR: битые размеры (entry/headers вне образа)");
        return false;
    }

    void* mem = VirtualAlloc(nullptr, pe.size_of_image, MEM_COMMIT | MEM_RESERVE,
                             PAGE_READWRITE);
    if (!mem) {
        MAP("ERROR: VirtualAlloc(%u) failed, err=%lu", pe.size_of_image,
            GetLastError());
        return false;
    }
    const uint64_t new_base = reinterpret_cast<uint64_t>(mem);
    const int64_t delta = static_cast<int64_t>(new_base - pe.image_base);
    MAP("alloc: %p, delta=%lld (%s)", mem, static_cast<long long>(delta),
        delta ? "перенос указателей" : "база совпала");

    // копия заголовков
    uint32_t hdr = pe.size_of_headers;
    if (hdr > blob_sz) hdr = static_cast<uint32_t>(blob_sz);
    std::memcpy(mem, blob, hdr);

    // копия секций
    for (uint16_t i = 0; i < pe.nsec; ++i) {
        const Section& s = pe.secs[i];
        if (static_cast<uint64_t>(s.raw) + s.rsz > blob_sz) {
            MAP("ERROR: секция %.8s вне payload (raw=0x%x rsz=0x%x)", s.name,
                s.raw, s.rsz);
            return false;
        }
        if (s.va >= pe.size_of_image) {
            MAP("ERROR: секция %.8s va вне образа", s.name);
            return false;
        }
        uint32_t sz = s.rsz;
        if (static_cast<uint64_t>(s.va) + sz > pe.size_of_image)
            sz = pe.size_of_image - s.va;
        std::memcpy(static_cast<uint8_t*>(mem) + s.va, blob + s.raw, sz);
        MAP("section %.8s va=0x%x rsz=0x%x copied", s.name, s.va, s.rsz);
    }

    // фиксап внутренних u64-указателей (как у map_bin.py --base)
    if (delta != 0) {
        size_t fixed = 0;
        for (uint16_t i = 0; i < pe.nsec; ++i) {
            const Section& s = pe.secs[i];
            uint64_t o = (static_cast<uint64_t>(s.va) + 7) & ~7ull;
            const uint64_t end =
                static_cast<uint64_t>(s.va) +
                (s.rsz < pe.size_of_image - s.va ? s.rsz
                                                 : pe.size_of_image - s.va);
            for (; o + 8 <= end; o += 8) {
                uint8_t* p = static_cast<uint8_t*>(mem) + o;
                const uint64_t v = rd64(p);
                if (v >= pe.image_base &&
                    v < pe.image_base + pe.size_of_image) {
                    wr64(p, static_cast<uint64_t>(
                                static_cast<int64_t>(v) + delta));
                    ++fixed;
                }
            }
        }
        MAP("fixed up %zu pointers", fixed);
    }

    // протекты секций
    for (uint16_t i = 0; i < pe.nsec; ++i) {
        const Section& s = pe.secs[i];
        uint32_t sz = s.vsz;
        if (static_cast<uint64_t>(s.va) + sz > pe.size_of_image)
            sz = pe.size_of_image - s.va;
        if (!sz) continue;
        DWORD old = 0;
        const DWORD prot = prot_from(s.chars);
        if (!VirtualProtect(static_cast<uint8_t*>(mem) + s.va, sz, prot,
                            &old)) {
            MAP("ERROR: VirtualProtect(%.8s) err=%lu", s.name, GetLastError());
            return false;
        }
        MAP("protect %.8s =0x%x", s.name, prot);
    }
    {   // заголовки — read-only
        DWORD old = 0;
        VirtualProtect(mem, pe.size_of_headers, PAGE_READONLY, &old);
    }
    FlushInstructionCache(GetCurrentProcess(), mem, pe.size_of_image);

    // entry (DllMain-сигнатура оригинального модуля)
    using DllEntry = BOOL(WINAPI*)(HINSTANCE, DWORD, LPVOID);
    auto entry = reinterpret_cast<DllEntry>(static_cast<uint8_t*>(mem) + pe.entry);
    MAP("call entry @%p", reinterpret_cast<void*>(entry));
    BOOL ok = FALSE;
#if defined(_MSC_VER)
    __try {
        ok = entry(static_cast<HINSTANCE>(mem), DLL_PROCESS_ATTACH, nullptr);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        MAP("ERROR: исключение0x%08lX в entry", GetExceptionCode());
        return false;
    }
#else
    ok = entry(static_cast<HINSTANCE>(mem), DLL_PROCESS_ATTACH, nullptr);
#endif
    MAP("entry returned %d", static_cast<int>(ok));
    MAP("done: fatality mapped at %p", mem);
    return true;
}

DWORD WINAPI map_thread(LPVOID) {
    map_payload();
    return 0;
}

}  // namespace

extern "C" BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID) {
    switch (reason) {
        case DLL_PROCESS_ATTACH:
            log_init(self);
            MAP("loader attach");
            DisableThreadLibraryCalls(self);
            // отдельный поток: entry может звать LoadLibrary, а DllMain
            // при обычной загрузке идёт под loader lock
            if (HANDLE th = CreateThread(nullptr, 0, map_thread, nullptr, 0,
                                          nullptr)) {
                CloseHandle(th);
                MAP("map thread started");
            } else {
                MAP("ERROR: CreateThread err=%lu", GetLastError());
            }
            break;
        case DLL_PROCESS_DETACH:
            MAP("loader detach (payload остаётся в памяти)");
            log_close();
            break;
        default:
            break;
    }
    return TRUE;
}
