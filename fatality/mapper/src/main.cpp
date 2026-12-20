// mapper — UNPK-дамп (.bin) → запускаемый .dll.
// Портирует логику tools/map_bin.py; флаги те же:
//   mapper <dump> [--list] [--region N] [--all] [-o out] [-d dir] [--base 0x...]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "rebuild.h"
#include "unpk.h"

using mapper::PeInfo;
using mapper::Region;
using mapper::Unpk;

namespace {

struct Args {
    std::string dump;
    bool list = false;
    int region = -1;
    bool all = false;
    std::string out;
    std::string outdir = ".";
    uint64_t base = 0;  //0 = без ребейса
};

uint64_t parse_base(const char* s) {
    char* end = nullptr;
    const unsigned long long v = std::strtoull(s, &end, 0);
    if (!end || *end != '\0' || v == 0) {
        std::fprintf(stderr, "битый --base: %s\n", s);
        std::exit(2);
    }
    return static_cast<uint64_t>(v);
}

Args parse_args(int argc, char** argv) {
    Args a;
    if (argc < 2) {
        std::fprintf(stderr,
                     "usage: mapper <dump> [--list] [--region N] [--all] "
                     "[-o out] [-d dir] [--base 0x...]\n");
        std::exit(2);
    }
    a.dump = argv[1];
    for (int i = 2; i < argc; ++i) {
        const std::string f = argv[i];
        auto need = [&](const char* opt) -> const char* {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "%s: нужен аргумент\n", opt);
                std::exit(2);
            }
            return argv[++i];
        };
        if (f == "--list") {
            a.list = true;
        } else if (f == "--all") {
            a.all = true;
        } else if (f == "--region") {
            a.region = std::atoi(need("--region"));
        } else if (f == "-o" || f == "--out") {
            a.out = need("-o");
        } else if (f == "-d" || f == "--outdir") {
            a.outdir = need("-d");
        } else if (f == "--base") {
            a.base = parse_base(need("--base"));
        } else {
            std::fprintf(stderr, "неизвестный флаг: %s\n", f.c_str());
            std::exit(2);
        }
    }
    return a;
}

std::string region_dll_name(const std::string& dir, int i) {
    return dir + "/region" + std::to_string(i) + ".dll";
}

}  // namespace

int main(int argc, char** argv) {
    try {
        const Args a = parse_args(argc, argv);
        Unpk u = mapper::parse_unpk(a.dump);

        std::printf("UNPK v%u: %u регионов, total=0x%llx\n", u.ver, u.count,
                    static_cast<unsigned long long>(u.total));

        for (size_t i = 0; i < u.regions.size(); ++i) {
            const Region& r = u.regions[i];
            const PeInfo pe = mapper::pe_info(u.d, static_cast<size_t>(r.off));

            std::string hint;
            const uint64_t chunk =
                r.span < 0x200000 ? r.span : static_cast<uint64_t>(0x200000);
            if (r.off + chunk <= u.d.size()) {
                for (uint64_t o = 0; o + 12 <= chunk; ++o) {
                    if (std::memcmp(u.d.data() + r.off + o, "fatality.win",
                                    12) == 0) {
                        hint = " <== fatality";
                        break;
                    }
                }
            }

            if (pe.valid && !pe.pe32) {
                std::printf(
                    " [%zu] va=0x%llx off=0x%llx span=0x%llx flags=%llu  "
                    "PE32+ entry=0x%x base=0x%llx img=%u nsec=%u%s\n",
                    i, static_cast<unsigned long long>(r.va),
                    static_cast<unsigned long long>(r.off),
                    static_cast<unsigned long long>(r.span),
                    static_cast<unsigned long long>(r.flags), pe.entry,
                    static_cast<unsigned long long>(pe.image_base),
                    pe.size_of_image, pe.nsec, hint.c_str());
            } else {
                std::printf(
                    " [%zu] va=0x%llx off=0x%llx span=0x%llx flags=%llu  "
                    "%s%s\n",
                    i, static_cast<unsigned long long>(r.va),
                    static_cast<unsigned long long>(r.off),
                    static_cast<unsigned long long>(r.span),
                    static_cast<unsigned long long>(r.flags),
                    pe.valid ? "PE32" : "нет PE", hint.c_str());
            }
        }
        if (a.list) return 0;

        std::vector<int> todo;
        if (a.all) {
            for (size_t i = 0; i < u.regions.size(); ++i)
                todo.push_back(static_cast<int>(i));
        } else if (a.region >= 0) {
            if (a.region >= static_cast<int>(u.regions.size())) {
                std::fprintf(stderr, "нет региона %d\n", a.region);
                return 2;
            }
            todo.push_back(a.region);
        } else {
            const int auto_i = mapper::find_fatality_region(u);
            if (auto_i < 0) {
                std::fprintf(stderr,
                             "регион с fatality не найден — укажите --region\n");
                return 2;
            }
            std::printf("авто-выбор региона %d (fatality)\n", auto_i);
            todo.push_back(auto_i);
        }

        // каталог для --all / без -o
        if (a.all || a.out.empty()) {
            std::error_code ec;
            std::filesystem::create_directories(a.outdir, ec);
            if (ec) throw std::runtime_error("не создать каталог: " + a.outdir);
        }

        for (const int i : todo) {
            const Region& r = u.regions[static_cast<size_t>(i)];
            const PeInfo pe = mapper::pe_info(u.d, static_cast<size_t>(r.off));
            std::string out = a.out;
            if (out.empty() || a.all) out = region_dll_name(a.outdir, i);
            const std::vector<uint8_t> blob =
                mapper::rebuild_dll(u, r, pe, a.base);
            std::ofstream f(out, std::ios::binary | std::ios::trunc);
            if (!f) throw std::runtime_error("не открыть выход: " + out);
            f.write(reinterpret_cast<const char*>(blob.data()),
                    static_cast<std::streamsize>(blob.size()));
            if (!f) throw std::runtime_error("ошибка записи: " + out);
            std::printf("OK: регион %d → %s (%zu байт)\n", i, out.c_str(),
                        blob.size());
        }
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "ошибка: %s\n", e.what());
        return 1;
    }
}
