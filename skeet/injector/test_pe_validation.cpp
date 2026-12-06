#include "pe_validation.hpp"
#include <cassert>
#include <fstream>
#include <iterator>
#include <vector>
int main(int argc, char** argv) {
    assert(argc == 2);
    std::ifstream input(argv[1], std::ios::binary);
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(input)), {});
    assert(loader::valid_x86_dll(bytes));
    const auto pe = loader::u32(bytes, 0x3c);
    auto invalid = bytes;
    invalid[0] = 0;
    assert(!loader::valid_x86_dll(invalid));
    invalid = bytes; invalid[pe + 4] = 0x64;
    assert(!loader::valid_x86_dll(invalid));
    invalid = bytes; invalid[pe + 23] &= ~0x20;
    assert(!loader::valid_x86_dll(invalid));
    invalid.resize(64);
    assert(!loader::valid_x86_dll(invalid));
    assert(!loader::valid_x86_dll({}));
}
