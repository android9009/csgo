#include "rust.h"

#include <array>
#include <bit>

#include "offsets.h"

namespace
{
    constexpr std::uint32_t rol32(std::uint32_t v, int n)
    {
        return (v << n) | (v >> (32 - n));
    }
}

namespace rust
{
    std::uint64_t statics(std::uint64_t game_assembly_base, std::uint64_t klass_rva)
    {
        if (!game_assembly_base || !klass_rva)
            return 0;

        const std::uint64_t klass = mem.read<std::uint64_t>(game_assembly_base + klass_rva);
        if (!valid_addr(klass))
            return 0;

        const std::uint64_t sf = mem.read<std::uint64_t>(klass + off::static_fields);
        return valid_addr(sf) ? sf : 0;
    }

    std::uint64_t resolve_handle(std::uint64_t handle)
    {
        if (!valid_addr(handle))
            return 0;

        const std::uint64_t page = handle & ~static_cast<std::uint64_t>(0x1FFF);

        const std::uint8_t type = mem.read<std::uint8_t>(page + 0x20);
        if (type >= 4)
            return 0;

        const std::int64_t slot = static_cast<std::int64_t>(handle - page - 0x28) >> 3;
        if (slot < 0)
            return 0;

        const std::uint32_t size = mem.read<std::uint32_t>(page + 0x1C);
        if (static_cast<std::uint64_t>(slot) >= size)
            return 0;

        const std::uint64_t bitmap = mem.read<std::uint64_t>(page + 0x10);
        if (!valid_addr(bitmap))
            return 0;

        const std::uint32_t mask = mem.read<std::uint32_t>(bitmap + 4 * (static_cast<std::uint32_t>(slot) >> 5));
        if (!((mask >> (slot & 0x1F)) & 1))
            return 0;

        const std::uint64_t entry = mem.read<std::uint64_t>(page + 8 * (static_cast<std::uint32_t>(slot) + 5));

        const std::uint64_t obj = (type > 1) ? entry : static_cast<std::uint32_t>(~entry);
        return valid_addr(obj) ? obj : 0;
    }

    std::uint32_t unscramble_client_entities(std::uint32_t w)
    {
        std::uint32_t v = w + 0x3C63355u;
        v = rol32(v, 5);
        return v + 0x6EAC64B4u;
    }

    std::uint32_t unscramble_entity_list(std::uint32_t w)
    {
        std::uint32_t v = w ^ 0x62B68A42u;
        v += 0xFE02568u;
        v = rol32(v, 7);
        return v ^ 0x8A4BABu;
    }

    std::uint64_t decrypt_wrapper(std::uint64_t wrapper, std::uint32_t (*fn)(std::uint32_t))
    {
        if (!valid_addr(wrapper))
            return 0;

        const std::uint8_t gate = mem.read<std::uint8_t>(wrapper + off::net::wrapper_gate);
        const std::uint64_t raw = mem.read<std::uint64_t>(wrapper + off::net::wrapper_cipher);
        if (!raw)
            return 0;

        std::uint64_t handle = raw;
        if (gate)
        {
            const auto words = std::bit_cast<std::array<std::uint32_t, 2>>(raw);
            handle = (static_cast<std::uint64_t>(fn(words[1])) << 32) | fn(words[0]);
        }

        return resolve_handle(handle);
    }

    std::string class_name_of(std::uint64_t klass)
    {
        if (!valid_addr(klass))
            return {};

        const std::uint64_t name_ptr = mem.read<std::uint64_t>(klass + off::klass_name_ptr);
        if (!valid_addr(name_ptr))
            return {};

        char buf[64]{};
        if (!mem.read_raw(name_ptr, buf, sizeof(buf) - 1))
            return {};

        return std::string(buf);
    }

    std::string read_unity_string(std::uint64_t string_ptr)
    {
        if (!valid_addr(string_ptr))
            return {};

        const std::int32_t length = mem.read<std::int32_t>(string_ptr + off::str::length);
        if (length <= 0 || length > 64)
            return {};

        wchar_t buf[65]{};
        if (!mem.read_raw(string_ptr + off::str::chars, buf, sizeof(wchar_t) * length))
            return {};

        buf[length] = L'\0';

        std::string out;
        out.reserve(static_cast<std::size_t>(length));
        for (int i = 0; i < length; ++i)
            out.push_back(buf[i] < 128 ? static_cast<char>(buf[i]) : '?');

        return out;
    }
}
