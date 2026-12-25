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
// It only runs while "Shared ESP" is enabled in the cheat (Visuals > Players)
// and while its own row in the gear settings stays checked.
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

    // Row hash for the settings card; menu_resize.cpp registers the row with it.
    constexpr uint32_t SettingsRowHash = Hash("femboylose_shared_esp_steal");

    bool Install(InstallHookFn installer);
    bool Installed();

    // Draws the "Steal shared ESP" checkbox; called from the settings card.
    bool __fastcall RenderSettingsRow(nl_menu::Node* node, void* arguments);

    bool Enabled();
    void SetEnabled(bool value);

    struct Counters
    {
        uint32_t decoded = 0;
        uint32_t applied = 0;
        uint32_t rejected = 0;
    };
    Counters Snapshot();
}

#endif // NEVERLOSE_SHARED_ESP_H
