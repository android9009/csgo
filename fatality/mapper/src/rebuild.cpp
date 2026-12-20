#include "rebuild.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace mapper {

namespace {

uint16_t rd16(const std::vector<uint8_t>& d, size_t off) {
    return static_cast<uint16_t>(d[off] | (d[off + 1] << 8));
}

uint32_t rd32(const std::vector<uint8_t>& d, size_t off) {
    return static_cast<uint32_t>(d[off]) |
           (static_cast<uint32_t>(d[off + 1]) << 8) |
           (static_cast<uint32_t>(d[off + 2]) << 16) |
           (static_cast<uint32_t>(d[off + 3]) << 24);
}

uint64_t rd64(const std::vector<uint8_t>& d, size_t off) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i)
        v |= static_cast<uint64_t>(d[off + i]) << (8 * i);
    return v;
}

void wr16(std::vector<uint8_t>& b, size_t off, uint16_t v) {
    b[off] = static_cast<uint8_t>(v);
    b[off + 1] = static_cast<uint8_t>(v >> 8);
}

void wr32(std::vector<uint8_t>& b, size_t off, uint32_t v) {
    for (int i = 0; i < 4; ++i)
        b[off + i] = static_cast<uint8_t>(v >> (8 * i));
}

void wr64(std::vector<uint8_t>& b, size_t off, uint64_t v) {
    for (int i = 0; i < 8; ++i)
        b[off + i] = static_cast<uint8_t>(v >> (8 * i));
}

void append32(std::vector<uint8_t>& v, uint32_t x) {
    for (int i = 0; i < 4; ++i) v.push_back(static_cast<uint8_t>(x >> (8 * i)));
}

void append16(std::vector<uint8_t>& v, uint16_t x) {
    v.push_back(static_cast<uint8_t>(x));
    v.push_back(static_cast<uint8_t>(x >> 8));
}

}  // namespace

PeInfo pe_info(const std::vector<uint8_t>& d, size_t off) {
    PeInfo pe;
    if (off + 0x40 > d.size() || d[off] != 'M' || d[off + 1] != 'Z')
        return pe;
    const uint32_t e = rd32(d, off + 0x3C);
    if (!(e > 0 && e < 0x400) || off + e + 24 > d.size()) return pe;
    if (d[off + e] != 'P' || d[off + e + 1] != 'E' || d[off + e + 2] != 0 ||
        d[off + e + 3] != 0)
        return pe;

    const size_t base = off + e;
    pe.mach = rd16(d, base + 4);
    pe.nsec = rd16(d, base + 6);
    pe.osz = rd16(d, base + 20);
    pe.chars = rd16(d, base + 22);
    pe.file_chars_off = static_cast<uint32_t>(base + 4);
    pe.valid = true;

    const size_t opt = base + 24;
    pe.opt_off = static_cast<uint32_t>(opt);
    const uint16_t magic = rd16(d, opt);
    if (magic != 0x20b) {
        pe.pe32 = true;
        return pe;
    }
    pe.pe32 = false;
    pe.entry = rd32(d, opt + 16);
    pe.image_base = rd64(d, opt + 24);
    pe.size_of_image = rd32(d, opt + 56);
    pe.size_of_headers = rd32(d, opt + 60);
    pe.subsystem = rd16(d, opt + 68);
    pe.dll_chars = rd16(d, opt + 70);

    const size_t sec = opt + pe.osz;
    pe.sec_table_off = static_cast<uint32_t>(sec);
    for (uint16_t i = 0; i < pe.nsec; ++i) {
        const size_t s = sec + static_cast<size_t>(i) * 40;
        if (s + 40 > d.size()) break;
        Section sc;
        size_t nl = 0;
        while (nl < 8 && d[s + nl] != 0) ++nl;
        sc.name.assign(reinterpret_cast<const char*>(d.data() + s), nl);
        sc.vsz = rd32(d, s + 8);
        sc.va = rd32(d, s + 12);
        sc.rsz = rd32(d, s + 16);
        sc.raw = rd32(d, s + 20);
        sc.chars = rd32(d, s + 36);
        pe.secs.push_back(sc);
    }
    return pe;
}

std::vector<uint8_t> rebuild_dll(const Unpk& u, const Region& r,
                                 const PeInfo& pe, uint64_t new_base) {
    if (!pe.valid)
        throw std::runtime_error("регион без PE — сырой формат, не поддержан");
    if (r.off + r.span > u.d.size())
        throw std::runtime_error("регион вне файла");

    std::vector<uint8_t> blob(u.d.begin() + static_cast<long>(r.off),
                              u.d.begin() + static_cast<long>(r.off + r.span));

    // Абсолютный файловый офсет → офсет внутри blob региона.
    auto rel = [&](uint64_t abs_off) -> size_t {
        if (abs_off < r.off) throw std::runtime_error("офсет вне региона");
        const size_t o = static_cast<size_t>(abs_off - r.off);
        if (o >= blob.size()) throw std::runtime_error("офсет вне региона");
        return o;
    };

    if (!pe.pe32) {
        wr32(blob, rel(pe.opt_off + 64), 0);  // CheckSum = 0
        // FileHeader: DLL | EXECUTABLE | LARGE_ADDRESS_AWARE, снять RELOCS_STRIPPED
        wr16(blob, rel(pe.file_chars_off + 14),
             static_cast<uint16_t>((pe.chars | 0x2000 | 0x0002 | 0x0020) &
                                   ~0x0001));
        // секции: сырой дамп-обёртке — RWX и рабочее имя
        for (size_t i = 0; i < pe.secs.size(); ++i) {
            const size_t soff = rel(pe.sec_table_off + i * 40);
            if (pe.secs[i].name == ".dump") {
                static const char nm[8] = {'.', 't', 'e', 'x', 't', 0, 0, 0};
                std::memcpy(blob.data() + soff, nm, 8);
                wr32(blob, soff + 36, 0xE0000020);
            }
        }

        if (new_base != 0 && new_base != pe.image_base) {
            const uint64_t old = pe.image_base;
            const uint64_t imgsize = pe.size_of_image;
            // скан u64-указателей внутри образа → правка + сбор .reloc
            std::vector<std::pair<uint32_t, uint16_t>> entries;
            for (const Section& s : pe.secs) {
                const uint64_t start = s.raw;
                const uint64_t end = s.raw + s.rsz;
                const uint64_t lim =
                    std::min<uint64_t>(end, blob.size() > 7 ? blob.size() - 7
                                                            : 0);
                for (uint64_t fo = start; fo < lim; fo += 8) {
                    const uint64_t v = rd64(blob, static_cast<size_t>(fo));
                    if (v >= old && v < old + imgsize) {
                        wr64(blob, static_cast<size_t>(fo),
                             v - old + new_base);
                        const uint32_t rva =
                            static_cast<uint32_t>(fo - s.raw) + s.va;
                        entries.emplace_back(rva, static_cast<uint16_t>(0xA000));
                    }
                }
            }
            if (entries.empty())
                throw std::runtime_error("ребейс: внутренних указателей нет");
            std::sort(entries.begin(), entries.end());

            std::vector<uint8_t> reloc;
            for (size_t i = 0; i < entries.size();) {
                const uint32_t page = entries[i].first & ~0xFFFu;
                size_t j = i;
                while (j < entries.size() &&
                       (entries[j].first & ~0xFFFu) == page)
                    ++j;
                append32(reloc, page);
                append32(reloc, static_cast<uint32_t>(8 + 2 * (j - i)));
                for (size_t k = i; k < j; ++k)
                    append16(reloc,
                             static_cast<uint16_t>(entries[k].second |
                                                   (entries[k].first & 0xFFF)));
                i = j;
            }
            append32(reloc, 0);
            append32(reloc, 0);  // terminator
            while (reloc.size() % 4096) reloc.push_back(0);

            const uint64_t reloc_rva = (blob.size() + 0xFFF) & ~0xFFFull;
            while (blob.size() < reloc_rva) blob.push_back(0);
            blob.insert(blob.end(), reloc.begin(), reloc.end());

            // директория релоков (индекс5) + снять RELOCS_STRIPPED
            wr32(blob, rel(pe.opt_off + 112 + 5 * 8),
                 static_cast<uint32_t>(reloc_rva));
            wr32(blob, rel(pe.opt_off + 112 + 5 * 8 + 4),
                 static_cast<uint32_t>(reloc.size()));
            const uint16_t fc = rd16(blob, rel(pe.file_chars_off + 14));
            wr16(blob, rel(pe.file_chars_off + 14),
                 static_cast<uint16_t>(fc & ~0x1));
            // ImageBase
            wr64(blob, rel(pe.opt_off + 24), new_base);
            // SizeOfImage += рело-страниц
            const uint32_t szimg = rd32(blob, rel(pe.opt_off + 56));
            wr32(blob, rel(pe.opt_off + 56),
                 szimg + static_cast<uint32_t>(reloc.size()));
            // расширить последнюю секцию (данные релоков должны в неё попасть)
            const size_t last =
                rel(pe.sec_table_off + static_cast<uint64_t>(pe.nsec - 1) * 40);
            const uint32_t vsz = rd32(blob, last + 8);
            const uint32_t sec_va = rd32(blob, last + 12);
            const uint64_t new_vsz =
                reloc_rva + reloc.size() - static_cast<uint64_t>(sec_va);
            if (new_vsz > vsz)
                wr32(blob, last + 8, static_cast<uint32_t>(new_vsz));
        }
    }
    return blob;
}

}  // namespace mapper
