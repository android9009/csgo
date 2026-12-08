#include "skeet/skins/skin_colours.hpp"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstring>
#include <algorithm>

namespace skeet::skins {
namespace {
constexpr std::size_t color_offset = 0x80;
using GetSchema = void* (__stdcall*)();
using GetKit = void* (__thiscall*)(void*, int);
bool accessible(const void* ptr, std::size_t size, bool write = false) noexcept {
    MEMORY_BASIC_INFORMATION info{};
    if (!ptr || !VirtualQuery(ptr, &info, sizeof info) || info.State != MEM_COMMIT ||
        (info.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    if (write && !(info.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) return false;
    auto p = reinterpret_cast<std::uintptr_t>(ptr), base = reinterpret_cast<std::uintptr_t>(info.BaseAddress);
    return p >= base && p - base < info.RegionSize && size <= info.RegionSize - (p - base);
}
struct Functions { HMODULE module = nullptr; GetSchema schema = nullptr; GetKit kit = nullptr; };
Functions resolve() noexcept {
    static Functions cached{};
    auto module = GetModuleHandleA("client.dll");
    if (module && module == cached.module) return cached;
    cached = {};
    auto* base = reinterpret_cast<std::uint8_t*>(module);
    if (!accessible(base, sizeof(IMAGE_DOS_HEADER))) return {};
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0 || dos->e_lfanew > 0x100000) return {};
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (!accessible(nt, sizeof(*nt)) || nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386) return {};
    auto* sections = IMAGE_FIRST_SECTION(nt);
    if (nt->FileHeader.NumberOfSections > 96 || !accessible(sections, nt->FileHeader.NumberOfSections * sizeof(*sections))) return {};
    std::uint8_t *schema = nullptr, *lookup = nullptr;
    for (unsigned n = 0; n < nt->FileHeader.NumberOfSections; ++n) {
        auto& section = sections[n];
        if (!(section.Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        auto* data = base + section.VirtualAddress;
        const auto length = section.Misc.VirtualSize;
        if (length < 10 || !accessible(data, length)) continue;
        for (std::size_t i = 0; i + 10 <= length; ++i) {
            auto* p = data + i;
            if (p[0] == 0xa1 && p[5] == 0x85 && p[6] == 0xc0 && p[7] == 0x75 && p[8] == 0x53) {
                if (schema) return {}; schema = p;
            }
            if (p[0] == 0xe8 && p[5] == 0x8b && p[6] == 0xf0 && p[7] == 0x8b && p[8] == 0x4e && p[9] == 0x7c) {
                if (lookup) return {}; lookup = p;
            }
        }
    }
    if (!schema || !lookup) return {};
    std::int32_t displacement; std::memcpy(&displacement, lookup + 1, 4);
    auto* target = reinterpret_cast<void*>(reinterpret_cast<std::uintptr_t>(lookup + 5) + displacement);
    MEMORY_BASIC_INFORMATION info{};
    if (!VirtualQuery(target, &info, sizeof info) || info.AllocationBase != module ||
        !(info.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) return {};
    cached = {module, reinterpret_cast<GetSchema>(schema), reinterpret_cast<GetKit>(target)};
    return cached;
}
}
bool SkinColours::sync(std::span<const DesiredSkinPalette> desired) noexcept {
    try {
        if (desired.size() == applied_.size() && (desired.size() != 0 || entries_.empty()) &&
            std::equal(desired.begin(), desired.end(), applied_.begin())) return false;
        const auto functions = resolve();
        if (!functions.module) return false;
        auto* schema_owner = static_cast<std::byte*>(functions.schema());
        if (!accessible(schema_owner, 8)) return false;
        auto* schema = schema_owner + 4;
        if (schema_ != schema) { entries_.clear(); applied_.clear(); schema_ = schema; }
        // Restore entries no longer required before resolving newly selected kits.
        bool changed = false;
        for (auto it = entries_.begin(); it != entries_.end();) {
            if (std::any_of(desired.begin(), desired.end(), [&](const auto& item) { return item.paint == it->id; })) { ++it; continue; }
            auto* kit = static_cast<std::byte*>(it->kit);
            int id = 0;
            if (accessible(kit, color_offset + 16, true)) {
                std::memcpy(&id, kit, 4);
                if (id == it->id) { std::memcpy(kit + color_offset, it->original.data(), 16); changed = true; }
            }
            it = entries_.erase(it);
        }
        for (const auto& item : desired) {
            if (item.paint <= 0) continue;
            auto it = std::find_if(entries_.begin(), entries_.end(), [&](const auto& entry) { return entry.id == item.paint; });
            if (it == entries_.end()) {
                auto* kit = static_cast<std::byte*>(functions.kit(schema, item.paint));
                int id = 0;
                if (!accessible(kit, color_offset + 16, true)) continue;
                std::memcpy(&id, kit, 4);
                if (id != item.paint) continue;
                Entry entry{kit, id, {}};
                std::memcpy(entry.original.data(), kit + color_offset, 16);
                entries_.push_back(entry);
                it = entries_.end() - 1;
            }
            auto* kit = static_cast<std::byte*>(it->kit);
            if (!accessible(kit, color_offset + 16, true)) continue;
            int id; std::memcpy(&id, kit, 4);
            const auto bytes = palette_bytes(item.colors);
            if (id == it->id && std::memcmp(kit + color_offset, bytes.data(), 16)) {
                std::memcpy(kit + color_offset, bytes.data(), 16); changed = true;
            }
        }
        // Retry if a paint kit was temporarily unavailable.
        if (entries_.size() == desired.size()) applied_.assign(desired.begin(), desired.end());
        else applied_.clear();
        return changed;
    } catch (...) { return false; }
}
void SkinColours::restore() noexcept {
    if (entries_.empty()) { schema_ = nullptr; applied_.clear(); return; }
    const auto functions = resolve();
    auto* owner = functions.schema ? static_cast<std::byte*>(functions.schema()) : nullptr;
    if (owner && owner + 4 == schema_) {
        for (const auto& entry : entries_) {
            auto* kit = static_cast<std::byte*>(entry.kit);
            if (!accessible(kit, color_offset + 16, true)) continue;
            int id; std::memcpy(&id, kit, sizeof id);
            if (id == entry.id) std::memcpy(kit + color_offset, entry.original.data(), 16);
        }
    }
    entries_.clear(); applied_.clear(); schema_ = nullptr;
}
namespace { void* tick_owner = nullptr; SkinColoursTick tick_callback = nullptr; }
void bind_skin_colours_tick(void* owner, SkinColoursTick callback) noexcept { tick_owner = owner; tick_callback = callback; }
void unbind_skin_colours_tick(void* owner) noexcept { if (tick_owner == owner) { tick_owner = nullptr; tick_callback = nullptr; } }
void tick_skin_colours(bool in_game) noexcept { if (tick_owner && tick_callback) { try { tick_callback(tick_owner, in_game); } catch (...) {} } }
}
