// Разбор UNPK-дампов (.bin): заголовок + таблица регионов в хвосте файла.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace mapper {

// Одна запись таблицы регионов (хвост файла,32 байта):
//   u64 region_va, u64 file_off, u64 size, u64 flags
// flags:0 = чистый PE,2 = PE c TLS,3 = сырой дамп-обёртка (.dump)
struct Region {
    uint64_t va = 0;
    uint64_t off = 0;
    uint64_t size = 0;
    uint64_t flags = 0;
    uint64_t span = 0;  // вычислен: следующий off − свой
};

struct Unpk {
    uint32_t ver = 0;
    uint32_t count = 0;
    uint64_t total = 0;
    std::vector<uint8_t> d;          // содержимое файла
    std::vector<Region> regions;
};

// Читает файл и разбирает контейнер. Бросает std::runtime_error при ошибке.
Unpk parse_unpk(const std::string& path);

// Индекс региона, в первых min(span, 0x200000) байтах которого есть
// "fatality.win"; -1 если не найден.
int find_fatality_region(const Unpk& u);

}  // namespace mapper
