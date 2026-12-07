#include "skeet/events/anti_dll.hpp"
#include "skeet/engine/interface_call.hpp"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdint>
#include <cstring>
#include <vector>

namespace skeet::events {
namespace {
struct Memory { void* data; int capacity, grow; };
struct Vector { Memory memory; int size; void* elements; };
struct Descriptor {
    int id, index; void* keys; Vector listeners;
    bool local, reliable;
    int serialized, unserialized, serialized_bits, unserialized_bits;
};
static_assert(sizeof(Descriptor) == 52);
struct Callback { void* listener; int type; };
struct Saved { void* listener; Descriptor* descriptor; int type; };
using Add = bool (__attribute__((thiscall)) *)(void*, void*, void*, int);
struct State {
    void* manager = nullptr;
    Add add = nullptr;
    std::uintptr_t start = 0, end = 0;
    bool connected = false;
    std::vector<Saved> saved;
};
State state;
bool readable(const void* p, std::size_t bytes) noexcept {
    if (!p || !bytes) return false;
    MEMORY_BASIC_INFORMATION info{};
    if (!VirtualQuery(p, &info, sizeof(info)) || info.State != MEM_COMMIT ||
        (info.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    auto address = reinterpret_cast<std::uintptr_t>(p);
    auto base = reinterpret_cast<std::uintptr_t>(info.BaseAddress);
    return address >= base && address - base < info.RegionSize && bytes <= info.RegionSize - (address - base);
}
bool valid(const Vector& v, std::size_t element_size) noexcept {
    return v.size >= 0 && v.size <= 8192 && (!v.size || readable(v.elements, std::size_t(v.size) * element_size));
}
Add find_add(HMODULE module) noexcept {
    auto* base = reinterpret_cast<std::uint8_t*>(module);
    if (!readable(base, sizeof(IMAGE_DOS_HEADER))) return nullptr;
    auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0 || dos->e_lfanew > 0x100000) return nullptr;
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
    if (!readable(nt, sizeof(*nt)) || nt->Signature != IMAGE_NT_SIGNATURE) return nullptr;
    auto* sections = IMAGE_FIRST_SECTION(nt);
    if (nt->FileHeader.NumberOfSections > 96 || !readable(sections, nt->FileHeader.NumberOfSections * sizeof(*sections))) return nullptr;
    std::uint8_t* found = nullptr;
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        const auto& section = sections[i];
        if (!(section.Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        auto* data = base + section.VirtualAddress;
        auto size = section.Misc.VirtualSize;
        if (size < 8 || !readable(data, size)) continue;
        for (std::size_t j = 0; j + 8 <= size; ++j) {
            if (data[j] == 0xe8 && data[j+5] == 0x8d && data[j+6] == 0x4e && data[j+7] == 0x01) {
                if (found) return nullptr;
                found = data + j;
            }
        }
    }
    if (!found) return nullptr;
    std::int32_t offset; std::memcpy(&offset, found + 1, sizeof offset);
    auto target = reinterpret_cast<std::uintptr_t>(found + 5) + offset;
    MEMORY_BASIC_INFORMATION info{};
    if (!VirtualQuery(reinterpret_cast<void*>(target), &info, sizeof info) || info.AllocationBase != module ||
        !(info.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) return nullptr;
    return reinterpret_cast<Add>(target);
}
bool initialize() noexcept {
    if (state.manager && state.add) return true;
    auto module = GetModuleHandleA("engine.dll");
    if (!module) return false;
    using Factory = void* (__cdecl *)(const char*, int*);
    auto factory = reinterpret_cast<Factory>(GetProcAddress(module, "CreateInterface"));
    auto add = find_add(module);
    if (!factory || !add) return false;
    auto manager = factory("GAMEEVENTSMANAGER002", nullptr);
    if (!readable(manager, sizeof(void*) + 2 * sizeof(Vector))) return false;
    state.manager = manager; state.add = add;
    return true;
}
void restore() noexcept {
    if (!state.manager || !state.add || !readable(state.manager, sizeof(void*) + 2 * sizeof(Vector))) {
        state.saved.clear(); return;
    }
    auto* descs = reinterpret_cast<Vector*>(static_cast<char*>(state.manager) + sizeof(void*));
    if (valid(*descs, sizeof(Descriptor))) {
        auto* entries = static_cast<Descriptor*>(descs->elements);
        for (auto& entry : state.saved) {
            bool present = false;
            for (int i = 0; i < descs->size; ++i) if (&entries[i] == entry.descriptor) { present = true; break; }
            MEMORY_BASIC_INFORMATION region{};
            if (present && VirtualQuery(entry.listener, &region, sizeof(region)) && region.State == MEM_COMMIT &&
                reinterpret_cast<std::uintptr_t>(region.BaseAddress) == state.start &&
                state.end - state.start == region.RegionSize)
                state.add(state.manager, entry.listener, entry.descriptor, entry.type);
        }
    }
    state.saved.clear();
}
bool filter() {
    if (!initialize()) return false;
    auto* descs = reinterpret_cast<Vector*>(static_cast<char*>(state.manager) + sizeof(void*));
    auto* callbacks = descs + 1;
    if (!valid(*descs, sizeof(Descriptor)) || !valid(*callbacks, sizeof(Callback*))) return false;
    auto* descriptors = static_cast<Descriptor*>(descs->elements);
    auto** pointers = static_cast<Callback**>(callbacks->elements);
    std::vector<void*> remove;
    std::vector<Saved> pending;
    for (int i = 0; i < callbacks->size; ++i) {
        auto* callback = pointers[i];
        if (!readable(callback, sizeof(*callback)) || !callback->listener) continue;
        auto address = reinterpret_cast<std::uintptr_t>(callback->listener);
        if (!state.start) {
            MEMORY_BASIC_INFORMATION region{};
            if (VirtualQuery(callback->listener, &region, sizeof(region)) && region.State == MEM_COMMIT && region.Protect == PAGE_EXECUTE_READWRITE) {
                state.start = reinterpret_cast<std::uintptr_t>(region.BaseAddress);
                state.end = state.start + region.RegionSize;
            }
        }
        if (!(state.start < address && address < state.end)) continue;
        bool known = false;
        for (auto* item : remove) if (item == callback->listener) { known = true; break; }
        if (known) continue;
        for (int d = 0; d < descs->size; ++d) {
            auto& listeners = descriptors[d].listeners;
            if (!valid(listeners, sizeof(Callback*))) return false;
            auto** list = static_cast<Callback**>(listeners.elements);
            for (int n = 0; n < listeners.size; ++n) {
                auto* listener = list[n];
                if (readable(listener, sizeof(*listener)) && listener->listener == callback->listener)
                    pending.push_back({listener->listener, &descriptors[d], listener->type});
            }
        }
        remove.push_back(callback->listener);
    }
    state.saved.insert(state.saved.end(), pending.begin(), pending.end());
    // Snapshot first: RemoveListener mutates the engine vectors being inspected.
    for (auto* listener : remove) engine::invoke<void>(state.manager, 5, listener);
    return true;
}
}
void update_anti_dll(void* engine_client) noexcept {
    if (!engine_client) return;
    const bool connected = engine::invoke<bool>(engine_client, 27);
    if (connected == state.connected) return;
    if (!connected) { restore(); state.start = state.end = 0; }
    if (!connected) { state.connected = false; return; }
    try { state.connected = filter(); } catch (...) { state.connected = false; }
}
void anti_dll_check_disconnect(void* engine_client) noexcept {
    if (engine_client && state.connected && !engine::invoke<bool>(engine_client, 27)) {
        restore();
        state.start = state.end = 0;
        state.connected = false;
    }
}
void shutdown_anti_dll() noexcept { restore(); state = {}; }
}
