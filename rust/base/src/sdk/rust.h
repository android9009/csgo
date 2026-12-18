#pragma once
#include <cstdint>
#include <string>

#include "memory.h"

namespace rust
{
    struct vector3 final
    {
        float x{ 0.0f };
        float y{ 0.0f };
        float z{ 0.0f };

        bool sane() const
        {

            return (x != 0.0f || y != 0.0f || z != 0.0f)
                && x > -1.0e5f && x < 1.0e5f
                && y > -1.0e5f && y < 1.0e5f
                && z > -1.0e5f && z < 1.0e5f;
        }
    };

    std::uint64_t statics(std::uint64_t game_assembly_base, std::uint64_t klass_rva);

    std::uint64_t resolve_handle(std::uint64_t handle);

    std::uint64_t decrypt_wrapper(std::uint64_t wrapper, std::uint32_t (*fn)(std::uint32_t));

    std::uint32_t unscramble_client_entities(std::uint32_t w);
    std::uint32_t unscramble_entity_list(std::uint32_t w);

    std::string class_name_of(std::uint64_t klass);
    std::string read_unity_string(std::uint64_t string_ptr);
}
