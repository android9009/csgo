// PE-разбор региона и сборка запускаемого .dll (чистка + опциональный ребейс).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "unpk.h"

namespace mapper {

struct Section {
    std::string name;
    uint32_t va = 0, vsz = 0, raw = 0, rsz = 0, chars = 0;
};

struct PeInfo {
    bool valid = false;   // MZ + PE найдены
    bool pe32 = true;     // true = не PE32+ (magic != 0x20b)
    uint16_t mach = 0, nsec = 0, chars = 0;
    uint32_t entry = 0;
    uint64_t image_base = 0;
    uint32_t size_of_image = 0, size_of_headers = 0;
    uint16_t subsystem = 0, dll_chars = 0;
    // абсолютные файловые офсеты (как в Python-версии)
    uint32_t opt_off = 0, file_chars_off = 0, sec_table_off = 0, osz = 0;
    std::vector<Section> secs;
};

// Разбирает PE по абсолютному офсету off внутри d.
PeInfo pe_info(const std::vector<uint8_t>& d, size_t off);

// Собирает байты dll из региона: чистка заголовка (.dump → .text RWX,
// checksum=0, DLL-флаги); при new_base != 0 — ребейс: перенос внутренних
// u64-указателей на новый ImageBase + сбор .reloc-таблицы.
// Бросает std::runtime_error при ошибке.
std::vector<uint8_t> rebuild_dll(const Unpk& u, const Region& r,
                                 const PeInfo& pe, uint64_t new_base);

}  // namespace mapper
