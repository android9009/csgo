#include "skeet/skins/sticker_runtime.hpp"
#include "skeet/skins/sticker_values.hpp"
#include <mutex>
#include <utility>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace skeet::skins {
namespace {
using FloatFn = float(__thiscall*)(void*, int, int, float);
using IntFn = std::uint32_t(__thiscall*)(void*, int, int, std::uint32_t);
std::mutex mutex;
StickerTargets active;
FloatFn original_float = nullptr;
IntFn original_int = nullptr;
void** hooked_table = nullptr;

float __fastcall sticker_float(void* object, void*, int slot, int attribute, float fallback) {
    {
        std::lock_guard lock(mutex);
        const auto it = active.find(object);
        if (it != active.end())
            if (const auto value = sticker_float_value(slot, attribute)) return *value;
    }
    return original_float(object, slot, attribute, fallback);
}
std::uint32_t __fastcall sticker_int(void* object, void*, int slot, int attribute, std::uint32_t fallback) {
    {
        std::lock_guard lock(mutex);
        const auto it = active.find(object);
        if (it != active.end())
            if (const auto value = sticker_index_value(it->second, slot, attribute)) return *value;
    }
    return original_int(object, slot, attribute, fallback);
}
// The supplied October 2023 client has C_EconItemView's IEconItemInterface
// secondary vtable at RVA CBA0B4 (RTTI offset +C). Slots 4 and 5 implement
// float/int sticker lookups and each returns with ret 0xC. Refuse any other
// build or pre-existing hook rather than guessing the ABI.
bool install() {
    if (hooked_table) return true;
    auto* base = reinterpret_cast<std::byte*>(GetModuleHandleW(L"client.dll"));
    if (!base) return false;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew != 0x150) return false;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
        nt->FileHeader.TimeDateStamp != 0x65272025u || nt->OptionalHeader.SizeOfImage != 0x5509000u ||
        nt->OptionalHeader.CheckSum != 0xFA635Fu) return false;
    auto** table = reinterpret_cast<void**>(base + 0xCBA0B4);
    if (table[-1] != base + 0xD7DC68 || table[4] != base + 0x6E28B0 || table[5] != base + 0x6E29A0)
        return false;
    DWORD previous;
    if (!VirtualProtect(table + 4, sizeof(void*) * 2, PAGE_READWRITE, &previous)) return false;
    original_float = reinterpret_cast<FloatFn>(base + 0x6E28B0);
    original_int = reinterpret_cast<IntFn>(base + 0x6E29A0);
    auto* old_float = InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(table+4),
                                                          reinterpret_cast<void*>(&sticker_float), reinterpret_cast<void*>(original_float));
    bool ok = old_float == reinterpret_cast<void*>(original_float);
    if (ok) {
        auto* old_int = InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(table+5),
                                                           reinterpret_cast<void*>(&sticker_int), reinterpret_cast<void*>(original_int));
        ok = old_int == reinterpret_cast<void*>(original_int);
        if (!ok) InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(table+4), old_float,
                                                    reinterpret_cast<void*>(&sticker_float));
    }
    DWORD ignored;
    VirtualProtect(table + 4, sizeof(void*) * 2, previous, &ignored);
    if (ok) hooked_table = table;
    return ok;
}
}
void StickerRuntime::update(StickerTargets targets) {
    if (!targets.empty() && !install()) targets.clear();
    std::lock_guard lock(mutex);
    active = std::move(targets);
}
StickerRuntime::~StickerRuntime() {
    {
        std::lock_guard lock(mutex);
        active.clear();
    }
    if (!hooked_table) return;
    DWORD previous;
    if (VirtualProtect(hooked_table+4, sizeof(void*)*2, PAGE_READWRITE, &previous)) {
        InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(hooked_table+4),
                                          reinterpret_cast<void*>(original_float), reinterpret_cast<void*>(&sticker_float));
        InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(hooked_table+5),
                                          reinterpret_cast<void*>(original_int), reinterpret_cast<void*>(&sticker_int));
        DWORD ignored;
        VirtualProtect(hooked_table+4, sizeof(void*)*2, previous, &ignored);
    }
    hooked_table = nullptr;
}
}
