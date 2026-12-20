#include "unpk.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace mapper {

namespace {

uint32_t rd_u32(const std::vector<uint8_t>& d, size_t off) {
    if (off + 4 > d.size()) throw std::runtime_error("u32 вне файла");
    return static_cast<uint32_t>(d[off]) |
           (static_cast<uint32_t>(d[off + 1]) << 8) |
           (static_cast<uint32_t>(d[off + 2]) << 16) |
           (static_cast<uint32_t>(d[off + 3]) << 24);
}

uint64_t rd_u64(const std::vector<uint8_t>& d, size_t off) {
    if (off + 8 > d.size()) throw std::runtime_error("u64 вне файла");
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i)
        v |= static_cast<uint64_t>(d[off + i]) << (8 * i);
    return v;
}

bool contains(const uint8_t* hay, size_t n, const char* needle) {
    const size_t nl = std::strlen(needle);
    if (nl == 0 || n < nl) return false;
    for (size_t i = 0; i + nl <= n; ++i)
        if (std::memcmp(hay + i, needle, nl) == 0) return true;
    return false;
}

}  // namespace

Unpk parse_unpk(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("не открыть файл: " + path);
    f.seekg(0, std::ios::end);
    const auto sz = static_cast<size_t>(f.tellg());
    f.seekg(0, std::ios::beg);

    Unpk u;
    u.d.resize(sz);
    if (sz && !f.read(reinterpret_cast<char*>(u.d.data()), sz))
        throw std::runtime_error("ошибка чтения: " + path);

    if (sz < 0x20 || std::memcmp(u.d.data(), "UNPK", 4) != 0)
        throw std::runtime_error("не UNPK-дамп");

    u.ver = rd_u32(u.d, 4);
    u.count = rd_u32(u.d, 8);
    u.total = rd_u64(u.d, 16);
    if (u.count == 0 || u.count > 64)
        throw std::runtime_error("битый count");

    for (uint32_t k = 0; k < u.count; ++k) {
        const size_t o = sz - 256 + static_cast<size_t>(k) * 32;
        if (o + 32 > sz) throw std::runtime_error("таблица регионов обрезана");
        Region r;
        r.va = rd_u64(u.d, o);
        r.off = rd_u64(u.d, o + 8);
        r.size = rd_u64(u.d, o + 16);
        r.flags = rd_u64(u.d, o + 24);
        u.regions.push_back(r);
    }
    for (size_t i = 0; i < u.regions.size(); ++i) {
        Region& r = u.regions[i];
        const uint64_t end = (i + 1 < u.regions.size())
                                 ? u.regions[i + 1].off
                                 : static_cast<uint64_t>(sz - 256);
        r.span = end - r.off;
        if (r.span == 0 || r.off + r.span > sz)
            throw std::runtime_error("регион: битые границы");
    }
    return u;
}

int find_fatality_region(const Unpk& u) {
    for (size_t i = 0; i < u.regions.size(); ++i) {
        const Region& r = u.regions[i];
        const uint64_t chunk =
            r.span < 0x200000 ? r.span : static_cast<uint64_t>(0x200000);
        if (r.off + chunk > u.d.size()) continue;
        if (contains(u.d.data() + r.off, static_cast<size_t>(chunk),
                     "fatality.win"))
            return static_cast<int>(i);
    }
    return -1;
}

}  // namespace mapper
