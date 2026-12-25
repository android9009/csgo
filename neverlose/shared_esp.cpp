#include "shared_esp.h"

#include <Windows.h>
#include <Psapi.h>

#include <cmath>
#include <cstdint>
#include <cstring>

#include "FindPattern.h"
#include "dormant_aimbot.h"
#include "nl_controls.h"
#include "nl_imgui.h"
#include "nl_menu.h"

namespace
{
    // ---------------------------------------------------------------- layout
    // CBaseEntity members used to place a recovered snapshot on the entity.
    constexpr uintptr_t kOriginOffset = 0x138;  // Vector m_vecOrigin
    constexpr uintptr_t kHealthOffset = 0x100;  // int   m_iHealth
    constexpr uintptr_t kTeamOffset = 0xF4;     // int   m_iTeamNum
    constexpr uintptr_t kDormantOffset = 0xED;  // bool  m_bDormant

    constexpr uint32_t kSharedEspLabelHash = nl_menu::Hash("shared esp");
    constexpr int kMaxEntityIndex = 64;
    constexpr float kMaxCoordinate = 16384.0f;

    // engine.dll: CClientState::Process_SVC_MsgVoiceData (prologue .. payload check).
    constexpr unsigned char kVoiceHandler[] =
        "\x55\x8B\xEC\x83\xE4\xF8\xA1\xCC\xCC\xCC\xCC\x81\xEC\xCC\xCC\xCC\xCC"
        "\x53\x56\x8B\xF1\xB9\xCC\xCC\xCC\xCC\x57\xFF\x50\x34\x8B\x7D\x08\x85"
        "\xC0\x74\x13\x8B\x47\x08\x40\x50";
    constexpr unsigned char kVoiceHandlerShort[] =
        "\x55\x8B\xEC\x83\xE4\xF8\xA1\xCC\xCC\xCC\xCC\x81\xEC\xCC\xCC\xCC\xCC"
        "\x53\x56\x8B\xF1";
    // push ebp / mov ebp, esp / and esp, -8 / mov eax, [x] -> 11 bytes of real
    // instructions; the 5-byte jump is padded with 6 nops.
    constexpr size_t kVoiceHandlerNops = 6;

    // ------------------------------------------------------------ interfaces
    struct player_info_t
    {
        uint64_t version;
        union
        {
            int64_t xuid;
            struct
            {
                uint32_t xuid_low;
                uint32_t xuid_high;
            };
        };
        char name[128];
        int user_id;
        char guid[33];
        uint32_t friends_id;
        char friends_name[128];
        bool fakeplayer;
        bool hltv;
        int customfiles[4];
        unsigned char files_downloaded;
    };

    struct msvc_string
    {
        union
        {
            char buffer[16];
            char* pointer;
        } data;
        uint32_t size;
        uint32_t capacity;
    };

    // CSVCMsg_VoiceData as the client receives it (engine/bitbuf packed payload).
    struct svc_voice_data
    {
        char pad_0000[8];
        int client;
        int audible_mask;
        uint32_t xuid_low;
        uint32_t xuid_high;
        msvc_string* voice_data;
        int proximity;
        bool caster;
        int format;
        int sequence_bytes;
        uint32_t section_number;
        uint32_t uncompressed_sample_offset;
    };
    static_assert(offsetof(svc_voice_data, client) == 0x08, "voice data layout");
    static_assert(offsetof(svc_voice_data, xuid_low) == 0x10, "voice data layout");
    static_assert(offsetof(svc_voice_data, voice_data) == 0x18, "voice data layout");
    static_assert(offsetof(svc_voice_data, format) == 0x24, "voice data layout");
    static_assert(offsetof(svc_voice_data, sequence_bytes) == 0x28, "voice data layout");
    static_assert(offsetof(svc_voice_data, section_number) == 0x2C, "voice data layout");
    static_assert(offsetof(svc_voice_data, uncompressed_sample_offset) == 0x30, "voice data layout");

    template <typename Fn>
    Fn VFunc(void* instance, int index)
    {
        if (!instance)
            return nullptr;
        auto** table = *static_cast<void***>(instance);
        if (!table)
            return nullptr;
        return reinterpret_cast<Fn>(table[index]);
    }

    void* CreateInterface(const wchar_t* module_name, const char* interface_name)
    {
        HMODULE module = GetModuleHandleW(module_name);
        if (!module)
            return nullptr;
        auto create = reinterpret_cast<void*(*)(const char*, int*)>(
            GetProcAddress(module, "CreateInterface"));
        if (!create)
            return nullptr;
        return create(interface_name, nullptr);
    }

    HMODULE g_client = nullptr;
    HMODULE g_engine = nullptr;
    uintptr_t g_client_begin = 0;
    uintptr_t g_client_end = 0;
    void* g_engine_client = nullptr;
    void* g_entity_list = nullptr;

    // ---------------------------------------------------------------- state
    bool g_installed = false;
    bool g_master_enabled = true;
    bool g_gate_cached = true;
    ULONGLONG g_gate_stamp = 0;
    bool g_player_info_ready = false;

    using VoiceDataFn = bool(__fastcall*)(void*, void*, svc_voice_data*);
    VoiceDataFn g_original = nullptr;

    volatile long g_decoded = 0;
    volatile long g_applied = 0;
    volatile long g_rejected = 0;

    // ------------------------------------------------------------- bit reader
    struct BitReader
    {
        const unsigned char* data = nullptr;
        size_t bit_count = 0;
        size_t cursor = 0;

        void Reset() { cursor = 0; }

        uint32_t ReadBits(int count)
        {
            uint32_t value = 0;
            for (int i = 0; i < count; ++i)
            {
                if (cursor >= bit_count)
                    return value;
                const size_t byte_index = cursor >> 3;
                const int bit_index = static_cast<int>(cursor & 7u);
                value |= (static_cast<uint32_t>((data[byte_index] >> bit_index) & 1u) << i);
                ++cursor;
            }
            return value;
        }

        float ReadCoord()
        {
            const uint32_t integer_flag = ReadBits(1);
            const uint32_t fraction_flag = ReadBits(1);
            if (!integer_flag && !fraction_flag)
                return 0.0f;

            const uint32_t sign = ReadBits(1);
            const uint32_t integer = integer_flag ? ReadBits(14) + 1 : 0;
            const uint32_t fraction = fraction_flag ? ReadBits(5) : 0;

            float value = static_cast<float>(integer) + static_cast<float>(fraction) / 32.0f;
            return sign ? -value : value;
        }
    };

    // --------------------------------------------------------------- packets
    struct Decoded
    {
        int entity = 0;
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        int health = 0;
        bool has_health = false;
    };

    bool CoordinateIsSane(float value)
    {
        return std::isfinite(value) && value >= -kMaxCoordinate && value <= kMaxCoordinate;
    }

    bool PacketIsSane(const Decoded& packet)
    {
        return packet.entity >= 1 && packet.entity <= kMaxEntityIndex
            && CoordinateIsSane(packet.x) && CoordinateIsSane(packet.y) && CoordinateIsSane(packet.z);
    }

    bool PlayerInfoFor(int index, player_info_t& info)
    {
        if (!g_player_info_ready)
            return false;
        using Fn = bool(__thiscall*)(void*, int, player_info_t*);
        auto get_player_info = VFunc<Fn>(g_engine_client, 8);
        if (!get_player_info)
            return false;
        std::memset(&info, 0, sizeof(info));
        return get_player_info(g_engine_client, index, &info);
    }

    // -------------------------------------------------------------- decoders
    bool DecodePrimordial(BitReader& reader, const svc_voice_data&, Decoded& out)
    {
        reader.ReadBits(64);
        const uint32_t key_one = reader.ReadBits(8);
        const uint32_t entity = reader.ReadBits(8);
        const uint32_t entity_key = reader.ReadBits(8);
        const uint32_t location_key = reader.ReadBits(8);
        const uint32_t x = reader.ReadBits(16);
        const uint32_t y = reader.ReadBits(16);
        const uint32_t z = reader.ReadBits(16);
        const uint32_t key_two = reader.ReadBits(8);

        const uint32_t key = key_one ^ key_two;
        if (key != 77 && key != 67)
            return false;

        out.entity = static_cast<int>(entity ^ entity_key);
        out.x = static_cast<float>(x ^ location_key);
        out.y = static_cast<float>(y ^ location_key);
        out.z = static_cast<float>(z ^ location_key);
        return true;
    }

    bool DecodeFatality(BitReader& reader, const svc_voice_data&, Decoded& out)
    {
        const uint32_t identifier = reader.ReadBits(16);
        if (identifier != 32762 && identifier != 32763)
            return false;

        out.entity = static_cast<int>(reader.ReadBits(8));
        reader.ReadBits(8); // weapon id
        reader.ReadBits(32); // tick count
        out.x = reader.ReadCoord();
        out.y = reader.ReadCoord();
        out.z = reader.ReadCoord();
        return true;
    }

    bool DecodeEvolve(BitReader& reader, const svc_voice_data& message, Decoded& out)
    {
        player_info_t info{};
        const int index = message.client;
        if (index < 1 || index > kMaxEntityIndex || !PlayerInfoFor(index, info))
            return false;
        if (info.xuid_low == 0)
            return false;

        const uint32_t identifier = reader.ReadBits(16);
        const uint32_t entity = reader.ReadBits(8);
        const uint32_t weapon = reader.ReadBits(8);
        const float x = reader.ReadCoord();
        const float y = reader.ReadCoord();
        const float z = reader.ReadCoord();
        reader.ReadBits(16);
        reader.ReadBits(32);

        const uint32_t key = (static_cast<uint32_t>(info.xuid_high) ^ static_cast<uint32_t>(index))
            % info.xuid_low
            | ((static_cast<uint32_t>(info.xuid_high) ^ info.xuid_low) & 0xFFFFu);
        const uint32_t parts[4] = {
            key & 0xFFu, (key >> 8) & 0xFFu, (key >> 16) & 0xFFu, (key >> 24) & 0xFFu,
        };
        (void)weapon;

        const uint32_t decoded_identifier = (identifier ^ parts[0]) & 0xFFFFu;
        if (decoded_identifier != 32764 && decoded_identifier != 32765)
            return false;

        out.entity = static_cast<int>((entity ^ parts[1]) & 0xFFu);
        out.x = static_cast<float>(static_cast<int>(x) ^ static_cast<int>(parts[0]));
        out.y = static_cast<float>(static_cast<int>(y) ^ static_cast<int>(parts[1]));
        out.z = static_cast<float>(static_cast<int>(z) ^ static_cast<int>(parts[2]));
        return true;
    }

    bool DecodePandora(BitReader& reader, const svc_voice_data&, Decoded& out)
    {
        const uint32_t identifier = reader.ReadBits(32);
        if (identifier != 6969u && identifier != 420187u)
            return false;

        out.entity = static_cast<int>(reader.ReadBits(32));
        out.x = reader.ReadCoord();
        out.y = reader.ReadCoord();
        out.z = reader.ReadCoord();
        return true;
    }

    bool DecodePlague(BitReader& reader, const svc_voice_data&, Decoded& out)
    {
        const uint32_t identifier = reader.ReadBits(32);
        if (identifier != 907415600u)
            return false;

        out.entity = static_cast<int>(reader.ReadBits(8));
        out.health = static_cast<int>(reader.ReadBits(8));
        out.has_health = true;
        out.x = static_cast<float>(reader.ReadBits(16));
        out.y = static_cast<float>(reader.ReadBits(16));
        out.z = static_cast<float>(reader.ReadBits(16));
        reader.ReadBits(8);
        reader.ReadBits(24);
        reader.ReadBits(32);
        return true;
    }

    // nixware / spirthack share one layout, only the identifier differs
    bool DecodeNixwareFamily(BitReader& reader, uint32_t expected, Decoded& out)
    {
        const uint32_t identifier = reader.ReadBits(16);
        if (identifier != expected)
            return false;

        out.entity = static_cast<int>(reader.ReadBits(7)) + 1;
        out.x = reader.ReadCoord();
        out.y = reader.ReadCoord();
        out.z = reader.ReadCoord();
        reader.ReadBits(32); // tick count
        out.health = static_cast<int>(reader.ReadBits(7));
        out.has_health = true;
        return true;
    }

    bool DecodeNixware(BitReader& reader, const svc_voice_data&, Decoded& out)
    {
        return DecodeNixwareFamily(reader, 48879u, out);
    }

    bool DecodeSpirthack(BitReader& reader, const svc_voice_data&, Decoded& out)
    {
        return DecodeNixwareFamily(reader, 53456u, out);
    }

    // gamesense key stream: fixed permutation shuffled with the sender identity
    // and the voice packet counters.
    constexpr unsigned char kGamesenseTable[256] = {
        0x5E, 0x04, 0xB8, 0x1C, 0x8F, 0xD2, 0xF1, 0x38, 0xCF, 0xAB, 0x88, 0x3D,
        0xC2, 0x3B, 0x73, 0x58, 0x41, 0xCC, 0x06, 0xF9, 0x20, 0x44, 0x79, 0x4D,
        0xAC, 0x2F, 0xCA, 0x96, 0xD9, 0xED, 0x22, 0xF7, 0x2C, 0xF4, 0x43, 0x93,
        0x0D, 0xD0, 0x46, 0x2D, 0x8D, 0x2A, 0xB4, 0xE1, 0x0C, 0x35, 0x59, 0x10,
        0x72, 0x12, 0xEC, 0xA5, 0x4F, 0xBC, 0xAE, 0x3A, 0x47, 0x66, 0xCD, 0x28,
        0xA0, 0x68, 0x9A, 0xB5, 0x5C, 0x63, 0xF6, 0xB7, 0x24, 0x2B, 0xC3, 0x33,
        0x5A, 0x51, 0x4C, 0x8C, 0x31, 0xD4, 0xB1, 0x9F, 0x7A, 0x56, 0xEB, 0x52,
        0x70, 0xFD, 0x02, 0x87, 0x54, 0x97, 0xE8, 0x53, 0x0A, 0x60, 0x78, 0x1D,
        0x91, 0xB3, 0x86, 0xBF, 0x62, 0xBD, 0xC9, 0xC7, 0x07, 0x2E, 0x50, 0x6A,
        0x69, 0x3E, 0xBE, 0xA2, 0xA6, 0x16, 0x77, 0x1A, 0xC4, 0xEE, 0x57, 0xAF,
        0x92, 0xA4, 0xB0, 0x71, 0x09, 0xAD, 0x98, 0x29, 0xCE, 0x19, 0xE0, 0x36,
        0xC6, 0xDC, 0xE6, 0x6B, 0xD3, 0xDF, 0x94, 0x5F, 0x83, 0x15, 0x34, 0xEA,
        0x99, 0x21, 0xDD, 0xC0, 0x13, 0x0B, 0xFE, 0x6F, 0x42, 0x9B, 0x4B, 0x32,
        0x40, 0xDB, 0xDE, 0x6D, 0x0E, 0x1B, 0x7C, 0x55, 0xFF, 0x5B, 0x9E, 0x27,
        0x39, 0x67, 0x8A, 0x05, 0x49, 0xC1, 0x25, 0x1E, 0x1F, 0x74, 0xE4, 0x08,
        0xD8, 0x6E, 0x7F, 0xCB, 0xF5, 0xF2, 0x89, 0xFA, 0x26, 0x11, 0x48, 0xA9,
        0x7D, 0xA7, 0xC8, 0x8E, 0xF3, 0x17, 0x23, 0x5D, 0x80, 0xC5, 0x30, 0x4A,
        0x82, 0x01, 0xF0, 0xFB, 0xB6, 0x90, 0xB9, 0x6C, 0xD1, 0xA3, 0x00, 0x0F,
        0x14, 0xD7, 0xA1, 0x81, 0xAA, 0x3F, 0x84, 0x3C, 0xFC, 0x7E, 0xEF, 0xE5,
        0xBB, 0x8B, 0xD5, 0xBA, 0xDA, 0x9C, 0x95, 0xE7, 0x45, 0x9D, 0x37, 0x18,
        0x65, 0x64, 0xD6, 0x75, 0xB2, 0xE2, 0x85, 0xE9, 0xF8, 0x4E, 0x76, 0x7B,
        0xA8, 0x03, 0x61, 0xE3,
    };

    bool DecodeGamesense(BitReader& reader, const svc_voice_data& message, Decoded& out)
    {
        player_info_t info{};
        const int index = message.client;
        if (index < 1 || index > kMaxEntityIndex || !PlayerInfoFor(index, info))
            return false;

        const uint64_t padding = static_cast<uint64_t>(reader.ReadBits(32))
            | (static_cast<uint64_t>(reader.ReadBits(32)) << 32);
        const uint32_t entity = reader.ReadBits(8);
        reader.ReadBits(8);
        const float x = reader.ReadCoord();
        const float y = reader.ReadCoord();
        const float z = reader.ReadCoord();

        unsigned char state[24]{};
        uint32_t words[6]{};
        words[0] = info.xuid_low;
        words[1] = info.xuid_high;
        words[2] = message.section_number;
        words[3] = static_cast<uint32_t>(message.sequence_bytes);
        words[4] = message.uncompressed_sample_offset;
        std::memcpy(state, words, sizeof(state));

        unsigned char table[256];
        std::memcpy(table, kGamesenseTable, sizeof(table));

        int cursor = 7;
        for (int i = 0; i <= 20; ++i)
        {
            const unsigned char value = table[i + 129];
            const int swap_index = (cursor + value) & 0xFF;

            table[i + 129] = table[swap_index];
            table[swap_index] = value;
            cursor = swap_index;

            state[i] = static_cast<unsigned char>(state[i] ^ table[(value + table[i + 129]) & 0xFF]);
        }

        for (int i = 0; i <= 4; ++i)
            words[i] ^= state[i * 4];

        out.entity = static_cast<int>((entity ^ words[0]) & 0xFFu);
        out.x = static_cast<float>(static_cast<int>(x) ^ static_cast<int>(words[1]));
        out.y = static_cast<float>(static_cast<int>(y) ^ static_cast<int>(words[2]));
        out.z = static_cast<float>(static_cast<int>(z) ^ static_cast<int>(words[3]));

        const uint64_t tick = padding ^ words[4];
        (void)tick;
        return true;
    }

    bool DecodeOnetap(BitReader& reader, const svc_voice_data&, Decoded& out)
    {
        reader.ReadBits(32);
        const uint32_t entity = reader.ReadBits(8);
        reader.ReadBits(8);
        const uint32_t x = reader.ReadBits(16);
        const uint32_t y = reader.ReadBits(16);
        const uint32_t z = reader.ReadBits(16);

        constexpr uint32_t key_one = 359866515u;
        constexpr uint32_t key_two = 928134322u;
        const uint32_t parts_one[4] = {
            key_one & 0xFFu, (key_one >> 8) & 0xFFu, (key_one >> 16) & 0xFFu, (key_one >> 24) & 0xFFu,
        };
        const uint32_t parts_two[4] = {
            key_two & 0xFFu, (key_two >> 8) & 0xFFu, (key_two >> 16) & 0xFFu, (key_two >> 24) & 0xFFu,
        };

        out.entity = static_cast<int>((entity ^ parts_one[0]) & 0xFFu);
        out.x = static_cast<float>((x ^ parts_two[0]) & 0xFFFFu);
        out.y = static_cast<float>((y ^ parts_two[1]) & 0xFFFFu);
        out.z = static_cast<float>((z ^ parts_two[2]) & 0xFFFFu);
        return true;
    }

    struct Decoder
    {
        const char* name;
        bool (*decode)(BitReader&, const svc_voice_data&, Decoded&);
        bool needs_confirmation; // no plaintext identifier: require two packets
    };

    constexpr Decoder kDecoders[] = {
        { "primordial", &DecodePrimordial, false },
        { "fatality", &DecodeFatality, false },
        { "ev0lve", &DecodeEvolve, false },
        { "pandora", &DecodePandora, false },
        { "plague", &DecodePlague, false },
        { "nixware", &DecodeNixware, false },
        { "spirthack", &DecodeSpirthack, false },
        { "gamesense", &DecodeGamesense, true },
        { "onetap", &DecodeOnetap, true },
    };

    // ---------------------------------------------------------- confirmation
    struct Pending
    {
        const char* decoder = nullptr;
        int entity = 0;
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        ULONGLONG stamp = 0;
    };

    constexpr size_t kPendingCount = 64;
    Pending g_pending[kPendingCount];
    size_t g_pending_cursor = 0;

    bool Confirmed(const Decoder& decoder, const Decoded& packet)
    {
        const ULONGLONG now = GetTickCount64();
        Pending* slot = nullptr;

        for (size_t i = 0; i < kPendingCount; ++i)
        {
            Pending& candidate = g_pending[i];
            if (candidate.decoder == decoder.name && candidate.entity == packet.entity)
            {
                slot = &candidate;
                break;
            }
        }

        if (!slot)
        {
            Pending& fresh = g_pending[g_pending_cursor];
            g_pending_cursor = (g_pending_cursor + 1) % kPendingCount;
            fresh = Pending{};
            fresh.decoder = decoder.name;
            fresh.entity = packet.entity;
            fresh.x = packet.x;
            fresh.y = packet.y;
            fresh.z = packet.z;
            fresh.stamp = now;
            return false;
        }

        const float dx = packet.x - slot->x;
        const float dy = packet.y - slot->y;
        const float dz = packet.z - slot->z;
        const bool fresh = (now - slot->stamp) <= 1000;
        const bool close = (dx * dx + dy * dy + dz * dz) <= (150.0f * 150.0f);

        slot->x = packet.x;
        slot->y = packet.y;
        slot->z = packet.z;
        slot->stamp = now;

        return fresh && close;
    }

    // ---------------------------------------------------------------- entity
    void* ClientEntity(int index)
    {
        using Fn = void*(__thiscall*)(void*, int);
        auto get_entity = VFunc<Fn>(g_entity_list, 3);
        if (!get_entity)
            return nullptr;
        return get_entity(g_entity_list, index);
    }

    bool LooksLikePlayer(void* entity)
    {
        if (!entity || !g_client_begin)
            return false;

        // the object must be a client.dll instance, not some recycled pointer
        const auto vtable = reinterpret_cast<uintptr_t>(*reinterpret_cast<void**>(entity));
        if (vtable < g_client_begin || vtable >= g_client_end)
            return false;

        auto* bytes = static_cast<unsigned char*>(entity);
        const int health = *reinterpret_cast<int*>(bytes + kHealthOffset);
        const int team = *reinterpret_cast<int*>(bytes + kTeamOffset);
        const unsigned char dormant = *(bytes + kDormantOffset);

        if (health <= 0 || health > 1000)
            return false;
        if (team < 2 || team > 3)
            return false;
        if (dormant != 1)
            return false;

        const float* origin = reinterpret_cast<const float*>(bytes + kOriginOffset);
        return std::isfinite(origin[0]) && std::isfinite(origin[1]) && std::isfinite(origin[2]);
    }

    bool Apply(const Decoder& decoder, const Decoded& packet)
    {
        void* entity = ClientEntity(packet.entity);
        if (!entity || !LooksLikePlayer(entity))
            return false;

        auto* bytes = static_cast<unsigned char*>(entity);
        auto* origin = reinterpret_cast<float*>(bytes + kOriginOffset);
        origin[0] = packet.x;
        origin[1] = packet.y;
        origin[2] = packet.z;
        *(bytes + kDormantOffset) = 0;

        if (packet.has_health)
            *reinterpret_cast<int*>(bytes + kHealthOffset) = packet.health;

        (void)decoder;
        InterlockedIncrement(&g_applied);
        return true;
    }

    // ------------------------------------------------------------------ gate
    nl_menu::Node* FindByHash(nl_menu::Node* node, uint32_t hash, int depth, int& budget)
    {
        if (!node || depth > 8 || budget <= 0)
            return nullptr;
        --budget;

        if (node->hash == hash)
            return node;

        const size_t count = nl_menu::ChildCount(node);
        for (size_t i = 0; i < count && budget > 0; ++i)
        {
            if (auto* found = FindByHash(node->children_begin[i], hash, depth + 1, budget))
                return found;
        }
        return nullptr;
    }

    bool CheatSharedEspEnabled()
    {
        bool enabled = true;
        __try
        {
            nl_menu::Node* root = nl_menu::SidebarRoot();
            if (!root)
                return true;

            int budget = 4096;
            nl_menu::Node* node = FindByHash(root, kSharedEspLabelHash, 0, budget);
            if (!node || node->vtable != nl_controls::BoolVtable)
            {
                static bool reported = false;
                if (!reported)
                {
                    reported = true;
                    OutputDebugStringA("[shared esp] the cheat's Shared ESP switch was not found; "
                        "the module keeps running and only the settings row can turn it off.\n");
                }
                return true;
            }

            enabled = nl_controls::Value(reinterpret_cast<const nl_controls::Bool*>(node));
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            enabled = true;
        }
        return enabled;
    }

    bool GateOpen()
    {
        if (!g_master_enabled)
            return false;

        // the custom dormant aimbot needs the recovered positions even when the
        // ESP checkbox is off
        if (dormant_aimbot::Enabled())
            return true;

        const ULONGLONG now = GetTickCount64();
        if (now - g_gate_stamp > 500)
        {
            g_gate_cached = CheatSharedEspEnabled();
            g_gate_stamp = now;
        }
        return g_gate_cached;
    }

    // ---------------------------------------------------------------- packets
    void ProcessVoiceData(const svc_voice_data& message)
    {
        if (!message.voice_data)
            return;

        const msvc_string& payload = *message.voice_data;
        if (payload.size == 0 || payload.size > 4096)
            return;

        const char* data = payload.capacity < 16 ? payload.data.buffer : payload.data.pointer;
        if (!data)
            return;

        BitReader reader;
        reader.data = reinterpret_cast<const unsigned char*>(data);
        reader.bit_count = static_cast<size_t>(payload.size) * 8;

        for (const Decoder& decoder : kDecoders)
        {
            reader.Reset();

            Decoded packet{};
            if (!decoder.decode(reader, message, packet))
                continue;
            if (!PacketIsSane(packet))
            {
                InterlockedIncrement(&g_rejected);
                continue;
            }

            InterlockedIncrement(&g_decoded);

            if (decoder.needs_confirmation && !Confirmed(decoder, packet))
                continue;

            Apply(decoder, packet);
            return;
        }
    }

    bool __fastcall HookVoiceData(void* self, void* edx, svc_voice_data* message)
    {
        __try
        {
            if (message && GateOpen())
                ProcessVoiceData(*message);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            InterlockedIncrement(&g_rejected);
        }

        if (!g_original)
            return true;
        return g_original(self, edx, message);
    }
}

namespace shared_esp
{
    bool Install(InstallHookFn installer)
    {
        if (g_installed)
            return true;

        g_client = GetModuleHandleA("client.dll");
        g_engine = GetModuleHandleA("engine.dll");
        if (!g_client || !g_engine || !installer)
        {
            OutputDebugStringA("[shared esp] game modules are not loaded yet.\n");
            return false;
        }

        MODULEINFO client_info{};
        if (!GetModuleInformation(GetCurrentProcess(), g_client, &client_info, sizeof(client_info))
            || !client_info.lpBaseOfDll || !client_info.SizeOfImage)
        {
            OutputDebugStringA("[shared esp] client.dll module info failed.\n");
            return false;
        }
        g_client_begin = reinterpret_cast<uintptr_t>(client_info.lpBaseOfDll);
        g_client_end = g_client_begin + client_info.SizeOfImage;

        g_engine_client = CreateInterface(L"engine.dll", "VEngineClient014");
        g_entity_list = CreateInterface(L"client.dll", "VClientEntityList003");
        if (!g_engine_client || !g_entity_list)
        {
            OutputDebugStringA("[shared esp] engine interfaces are missing.\n");
            return false;
        }

        // the vfunc is all we need here; a failing call just drops that packet
        using GetPlayerInfoFn = bool(__thiscall*)(void*, int, player_info_t*);
        g_player_info_ready = VFunc<GetPlayerInfoFn>(g_engine_client, 8) != nullptr;

        MODULEINFO info{};
        if (!GetModuleInformation(GetCurrentProcess(), g_engine, &info, sizeof(info)) || !info.lpBaseOfDll)
        {
            OutputDebugStringA("[shared esp] engine.dll module info failed.\n");
            return false;
        }

        void* target = FindPattern(info.lpBaseOfDll, info.SizeOfImage,
            const_cast<PBYTE>(kVoiceHandler), sizeof(kVoiceHandler) - 1, 0xCC, 0);
        if (!target)
        {
            target = FindPattern(info.lpBaseOfDll, info.SizeOfImage,
                const_cast<PBYTE>(kVoiceHandlerShort), sizeof(kVoiceHandlerShort) - 1, 0xCC, 0);
        }
        if (!target)
        {
            OutputDebugStringA("[shared esp] voice handler signature was not found.\n");
            return false;
        }

        if (!installer(reinterpret_cast<uintptr_t>(target), reinterpret_cast<void*>(&HookVoiceData),
            reinterpret_cast<void**>(&g_original), kVoiceHandlerNops))
        {
            OutputDebugStringA("[shared esp] hook installation failed.\n");
            return false;
        }

        g_installed = true;
        OutputDebugStringA("[shared esp] inbound voice hook installed.\n");
        return true;
    }

    bool Installed()
    {
        return g_installed;
    }

    bool __fastcall RenderSettingsRow(nl_menu::Node*, void*)
    {
        __try
        {
            bool value = g_master_enabled;
            if (nl_imgui::Checkbox("Steal shared ESP from other cheats", &value))
                SetEnabled(value);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }
        return false;
    }

    bool Enabled()
    {
        return g_master_enabled && (g_gate_stamp ? g_gate_cached : true);
    }

    void SetEnabled(bool value)
    {
        g_master_enabled = value;
        g_gate_stamp = 0;
    }

    Counters Snapshot()
    {
        Counters counters{};
        counters.decoded = static_cast<uint32_t>(InterlockedCompareExchange(&g_decoded, 0, 0));
        counters.applied = static_cast<uint32_t>(InterlockedCompareExchange(&g_applied, 0, 0));
        counters.rejected = static_cast<uint32_t>(InterlockedCompareExchange(&g_rejected, 0, 0));
        return counters;
    }
}
