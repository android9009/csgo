#include "animfix.h"

// same include ritual as setup_hooks.cpp: Windows first, status codes second,
// phnt only through HookFn.h/FindPattern.h
#define WIN32_NO_STATUS
#include <winsock2.h>
#include <Windows.h>

#undef WIN32_NO_STATUS
#include <ntstatus.h>

#include <Psapi.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "HookFn.h"
#include "FindPattern.h"

namespace
{
    // "8B F1 80 BE ? ? ? ? ? 74 36" is the head of
    // CBasePlayer::UpdateClientSideAnimation; the function itself starts five
    // bytes earlier (mov esi,ecx is preceded by the usual frame setup).
    constexpr uint8_t kSigUpdateClientSideAnimation[] = {
        0x8B, 0xF1, 0x80, 0xBE, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0x74, 0x36
    };
    constexpr int kFunctionPrefix = 5;

    constexpr size_t kWindow = 0x200;   // bytes of the entity we watch
    constexpr size_t kSlots = 32;
    constexpr long kMaxFrameLogs = 150; // per entity, then quiet

    using update_fn = void(__fastcall*)(void* self, void* edx);

    struct sample_slot
    {
        void* entity = nullptr;
        uint8_t bytes[kWindow] = {};
        bool valid = false;
        long logged = 0;
    };

    sample_slot g_slots[kSlots];
    update_fn g_update = nullptr;
    bool g_installed = false;

    void log_text(const char* text)
    {
        OutputDebugStringA("[animfix] ");
        OutputDebugStringA(text);
        OutputDebugStringA("\n");
    }

    bool is_plausible_float(float value)
    {
        return std::isfinite(value) && value > -1.0e6f && value < 1.0e6f;
    }

    sample_slot* slot_for(void* entity)
    {
        for (auto& slot : g_slots)
        {
            if (slot.entity == entity)
                return &slot;
        }
        for (auto& slot : g_slots)
        {
            if (slot.entity == nullptr)
            {
                slot.entity = entity;
                slot.valid = false;
                slot.logged = 0;
                return &slot;
            }
        }
        return nullptr;
    }

    // Everything that changes between two animation updates is printed as
    // offset + float pair, which is how the networked origin (changes once per
    // server update), the interpolated abs origin (changes every frame) and the
    // pose parameters are told apart.
    void log_frame_diff(const sample_slot& slot, const uint8_t* current)
    {
        char line[256];
        int written = sprintf_s(line, "[animfix] self=%p", slot.entity);
        int reported = 0;

        for (size_t offset = 0; offset + 4 <= kWindow; offset += 4)
        {
            uint32_t before = 0;
            uint32_t after = 0;
            std::memcpy(&before, slot.bytes + offset, 4);
            std::memcpy(&after, current + offset, 4);
            if (before == after)
                continue;

            float previous_value = 0.0f;
            float current_value = 0.0f;
            std::memcpy(&previous_value, &before, 4);
            std::memcpy(&current_value, &after, 4);

            int room = static_cast<int>(sizeof(line)) - written - 1;
            if (reported >= 6 || room < 40)
                break;

            if (is_plausible_float(current_value) && is_plausible_float(previous_value))
            {
                written += sprintf_s(line + written, sizeof(line) - written,
                                     " +%03X:%.3f->%.3f",
                                     static_cast<unsigned>(offset), previous_value, current_value);
                ++reported;
            }
        }

        if (reported > 0)
            OutputDebugStringA(line);
    }

    void observe(void* entity)
    {
        if (!entity)
            return;

        sample_slot* slot = slot_for(entity);
        if (!slot)
            return;

        uint8_t current[kWindow];
        std::memcpy(current, entity, sizeof(current));

        if (slot->valid && slot->logged < static_cast<long>(kMaxFrameLogs))
        {
            log_frame_diff(*slot, current);
            ++slot->logged;
        }

        std::memcpy(slot->bytes, current, sizeof(current));
        slot->valid = true;
    }

    void __fastcall on_update_client_side_animation(void* self, void* edx)
    {
        __try
        {
            observe(self);
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }

        if (g_update)
            g_update(self, edx);
    }
} // namespace

void install_animfix_hook()
{
    if (g_installed)
        return;

    HMODULE client = GetModuleHandleA("client.dll");
    if (!client)
    {
        log_text("client.dll is not loaded yet, skipped");
        return;
    }

    MODULEINFO info{};
    if (!GetModuleInformation(GetCurrentProcess(), client, &info, sizeof(info)) || !info.lpBaseOfDll)
    {
        log_text("client.dll module info failed, skipped");
        return;
    }

    void* head = FindPattern(info.lpBaseOfDll, info.SizeOfImage,
                             const_cast<PBYTE>(kSigUpdateClientSideAnimation),
                             sizeof(kSigUpdateClientSideAnimation), 0xCC, 0);
    if (!head)
    {
        log_text("UpdateClientSideAnimation signature was not found, skipped");
        return;
    }

    void* target = static_cast<uint8_t*>(head) - kFunctionPrefix;
    const auto status = HookFn(target, reinterpret_cast<void*>(&on_update_client_side_animation),
                               0, reinterpret_cast<void**>(&g_update));

    char line[160];
    sprintf_s(line, "UpdateClientSideAnimation=%p status=0x%08lX trampoline=%p",
              target, static_cast<unsigned long>(status), reinterpret_cast<void*>(g_update));
    OutputDebugStringA("[animfix] ");
    OutputDebugStringA(line);
    OutputDebugStringA("\n");

    if (!NT_SUCCESS(status) || !g_update)
    {
        log_text("hook failed, skipped");
        return;
    }

    g_installed = true;
    log_text("hook installed, sampling the entity layout (no writes yet)");
}

void remove_animfix_hook()
{
    if (!g_installed)
        return;

    // The hook lives in client.dll and the trampoline is process lifetime
    // memory; stop forwarding instead of tearing the jump out from under the
    // engine. Nothing in the entity is ever written by phase one, so this is
    // only about not calling into a module that may be unloaded.
    g_update = nullptr;
    g_installed = false;
    log_text("detached");
}
