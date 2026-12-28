#ifndef NEVERLOSE_SHARED_ESP_H
#define NEVERLOSE_SHARED_ESP_H

#include <cstddef>
#include <cstdint>

namespace nl_menu { struct Node; }

// Native shared ESP collector.
//
// Other cheats broadcast their ESP over the voice channel (svc_VoiceData); this
// module hooks the inbound handler, decodes the per-cheat payloads and drops the
// recovered origin/dormant state onto the matching client entity, so the cheat's
// own ESP shows enemies the server no longer sends updates for.
//
// It always runs: no menu row, no toggle, and it does not depend on the cheat's
// own "Shared ESP" switch either - every voice payload is inspected.
namespace shared_esp
{
    using InstallHookFn = bool (*)(uintptr_t address, void* replacement,
        void** trampoline, size_t nop_bytes);

    // djb2, same function the native menu uses for its child hashes.
    constexpr uint32_t Hash(const char* text)
    {
        uint32_t value = 5381;
        while (*text)
            value = value * 33u + static_cast<unsigned char>(*text++);
        return value;
    }

    bool Install(InstallHookFn installer);
    bool Installed();

    // Always on: no settings row, no toggle. Kept for callers that ask.
    bool Enabled();

    struct Counters
    {
        uint32_t decoded = 0;
        uint32_t applied = 0;
        uint32_t rejected = 0;
    };
    Counters Snapshot();
}

#endif // NEVERLOSE_SHARED_ESP_H
