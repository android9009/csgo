#include "internal_fixes.h"
#include "nl_patches.h"
#include "animfix.h"
#include "neverlose.h"
#include "HookFn.h"
#include "FindPattern.h"
#include "detours.h"
#include <vector>

enum operation_t
{
    OPERATION_REGISTER_HOOK = 1,
    OPERATION_EMPLACE_HOOKS,
    OPERATION_ERASE_HOOKS,
    OPERATION_SIGSCAN = 6,
};

#pragma pack(push, 1)
struct sigscan_t
{
    PVOID64 Base;
    PVOID64 Signature;
    size_t Length;
    PVOID64 Result;
};

struct hook_t
{
    PVOID64 Address;
    PVOID64 Hook;
    PVOID64 pTrampoline;
};
#pragma pack(pop)

struct HookDesc
{
    bool IsActive;
    PVOID Address;
    PVOID Trampoline;
    PVOID Hook;
};

static auto& g_HkDesc = *reinterpret_cast<std::vector<HookDesc>*>(0x42500C44);
static bool TransactionAlive = false;
static PVOID g_originalSignonStateHook = (PVOID)0x415DCE40;
static PVOID g_signonTrampoline = nullptr;

__declspec(naked) void hkSignonStateHookCallback()
{
    __asm
    {
        pushad
        pushfd
        mov eax, 0x415DEBD0
        call eax
        popfd
        popad
        jmp dword ptr [g_signonTrampoline]
    };
}

BOOL __cdecl hkMemDispatcher(operation_t type, void* ptr)
{
    BOOL result = FALSE;

    //printf("[0x%p] MemDispatcher(%s, 0x%p)", NtCurrentThreadId(), optostr[type], ptr);
    switch (type)
    {
    case OPERATION_SIGSCAN:
    {
        auto* data = (sigscan_t*)ptr;
        data->Result = FindPattern(data->Base, 0x7FFFFFFF, (PBYTE)data->Signature, data->Length, 0xCC, 0);
        //printf(" -> 0x%llX", data->Result);
        result = TRUE;
    };
    break;
    case OPERATION_REGISTER_HOOK:
    {
        if (!TransactionAlive)
        {
            DetourTransactionBegin();
            DetourUpdateThread(GetCurrentThread());
            TransactionAlive = true;
        };

        auto* data = (hook_t*)ptr;
        PVOID pTramp = data->Address;
        if (data->Hook == (PVOID)0x415A9820 && !*((DWORD*)&data->Hook + 1)) return TRUE;
        if (data->Hook == (PVOID)0x415DCE40)
        {
            g_originalSignonStateHook = (PVOID)data->Hook;
            data->Hook = (PVOID)hkSignonStateHookCallback;
        }
        else if (data->Address == (PBYTE)GetModuleHandle(L"engine.dll") + 0xF0470) return TRUE;
        if (DetourAttachEx(&pTramp, data->Hook, (PDETOUR_TRAMPOLINE*)data->pTrampoline, NULL, NULL) == NO_ERROR)
        {
            //printf(" 0x%llX -> 0x%llX", data->Address, *(PVOID64*)data->pTrampoline);
            if (data->Hook == (PVOID)hkSignonStateHookCallback)
                g_signonTrampoline = *(PVOID*)data->pTrampoline;
            result = TRUE;
        }
        else
        {
            result = FALSE;
        }
    };
    break;
    case OPERATION_EMPLACE_HOOKS:
        if (TransactionAlive)
        {
            DetourTransactionCommit();
            TransactionAlive = false;
            result = TRUE;
        }
        else
            result = FALSE;
        break;
    case OPERATION_ERASE_HOOKS:
    {
        if (TransactionAlive)
        {
            DetourTransactionAbort();
            TransactionAlive = false;
        }
        DetourTransactionBegin();
        DetourUpdateThread(GetCurrentThread());

        PVOID restoredShutdownTarget = nullptr;
        PVOID restoredSignonTarget = nullptr;

        for (auto& hook : g_HkDesc)
        {
            if (hook.IsActive && hook.Trampoline)
            {
                PVOID detour = hook.Hook;
                if (detour == g_originalSignonStateHook)
                    detour = (PVOID)hkSignonStateHookCallback;

                PVOID targetAddr = hook.Address;
                DetourDetach(&hook.Trampoline, detour);
                hook.IsActive = false;

                if (detour == (PVOID)hkSignonStateHookCallback && targetAddr)
                    restoredSignonTarget = targetAddr;

                // nl.bin's shutdown hook (0x415DE500) caches its own trampoline in
                // [0x425081F0] BEFORE calling OPERATION_ERASE_HOOKS, then calls
                // [0x425081F0] right afterward. DetourDetach+Commit frees the old
                // trampoline, so redirect [0x425081F0] to the restored original
                // function address instead of the freed trampoline.
                if (detour == (PVOID)0x415DE500 && targetAddr)
                    restoredShutdownTarget = targetAddr;
            };
        };
        DetourTransactionCommit();

        if (restoredSignonTarget)
            g_signonTrampoline = restoredSignonTarget;
        if (restoredShutdownTarget)
            *reinterpret_cast<PVOID*>(0x425081F0) = restoredShutdownTarget;
        result = TRUE;
    };
    break;
    default:
        break;
    };
    //printf("\n");
    return result;
};


static bool g_hooks_erased = false;

void erase_all_hooks()
{
    if (g_hooks_erased)
        return;
    g_hooks_erased = true;
    // Put the cheat's image back to its original bytes first: the image is
    // pinned for the process lifetime, but the patched sites must not outlive
    // a re-map or a re-load of the script VM.
    revert_nl_patches();
    remove_animfix_hook();

    __try
    {
        hkMemDispatcher(OPERATION_ERASE_HOOKS, nullptr);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
    }
}

void fix_mem_dispatcher()
{
	HookFn((PVOID)0x41DA0BA0, hkMemDispatcher, 0);
};
