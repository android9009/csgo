#include "skeet/skins/native_agents.hpp"
#include "skeet/network/data_update_observers.hpp"
#include "skeet/skins/browser_inventory.hpp"
#include "skeet/skins/sticker_runtime.hpp"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bit>
#include <cstring>

namespace skeet::skins {
namespace {
NativeAgentRuntime* active_patch_runtime = nullptr;
template <class T> T field(const void* object, std::ptrdiff_t offset) {
    T value;
    std::memcpy(&value, static_cast<const std::byte*>(object) + offset, sizeof(value));
    return value;
}
void set_model(void* object, std::ptrdiff_t offset, std::int32_t model) {
    const auto value = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(model));
    std::memcpy(static_cast<std::byte*>(object) + offset, &value, sizeof(value));
}
}
NativeAgentRuntime::NativeAgentRuntime(const Settings& settings, NativeCatalog& catalog,
                                       NativeAgentBindings bindings, ModelInfo& models,
                                       StringTables& tables,
                                       network::DataUpdateObserverRegistry& observers)
    : settings_(settings), catalog_(catalog), bindings_(bindings), models_(models),
      tables_(tables) {
    observers.append(*this); // 4347DAB7: secondary receiver registered through 4337EFD9.
    active_patch_runtime = this;
}
NativeAgentRuntime::~NativeAgentRuntime() {
    if (active_patch_runtime == this) active_patch_runtime = nullptr;
}
void update_local_agent_patches(void* player) {
    if (active_patch_runtime) active_patch_runtime->update_local_patches(player);
}
void NativeAgentRuntime::update_local_patches(void* player) {
    if (!player || !bindings_.engine_client || !bindings_.entity_list ||
        engine::invoke<bool>(bindings_.engine_client, 82) ||
        engine::invoke<bool>(bindings_.engine_client, 93)) return;
    const auto& globals = bindings_.offsets;
    const auto team = field<std::int32_t>(player, std::ptrdiff_t(
        *globals.pointers.at(0x434688B0) ^ globals.keys.at(0x4346A518) ^ 0x8B5586F6));
    const bool enabled = team == 2 ? settings_.agent_t.value != 0 :
                         team == 3 ? settings_.agent_ct.value != 0 : false;
    const auto selected = team == 2 ? settings_.agent_model_t.value :
                          team == 3 ? settings_.agent_model_ct.value : 0;
    update_patches(player, team, enabled, static_cast<std::uint32_t>(selected));
}
void NativeAgentRuntime::update_patches(void* player, int team, bool enabled, std::uint32_t selected) {
    // The fixed build's player RecvProp is five dwords at player+0x119C4;
    // OnDataChanged checks these values before rebuilding character patches.
    // Never access it on another client build or a non-local player.
    auto* base = reinterpret_cast<std::byte*>(GetModuleHandleW(L"client.dll"));
    if (!base) return;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew != 0x150) return;
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base+dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
        nt->FileHeader.TimeDateStamp != 0x65272025u || nt->OptionalHeader.SizeOfImage != 0x5509000u ||
        nt->OptionalHeader.CheckSum != 0xFA635Fu ||
        std::memcmp(base+0x3E0CB3, "\x8d\xb3\xc4\x19\x01\x00", 6) != 0) return;
    if (!bindings_.engine_client || !bindings_.entity_list ||
        engine::invoke<void*>(bindings_.entity_list, 3, engine::invoke<std::int32_t>(bindings_.engine_client, 12)) != player)
        return;
    const auto* handle = engine::invoke<const std::uint32_t*>(player, 2);
    if (!handle || *handle == 0xffffffffu) return;
    const auto* config = find_browser_decals_config(bindings_.config_registry);
    const std::array<std::uint32_t, 3>* desired_ptr = nullptr;
    std::array<std::uint32_t, 3> desired{};
    if (enabled && config && (team == 2 || team == 3) && selected < browser_agent_ct_offset) {
        if (const auto found = find_browser_decals(*config, browser_agent_id(team, int(selected)), 0)) {
            const auto& kits = (*config)[*found].kits;
            const auto& catalog = catalog_.image_catalog().decals;
            bool valid = true;
            for (std::size_t i=0;i<desired.size();++i) {
                desired[i] = kits[i];
                const auto it = catalog.find(kits[i]);
                if (kits[i] && (it == catalog.end() || !it->second.patch)) valid = false;
            }
            if (valid) desired_ptr = &desired;
        }
    }
    std::array<std::uint32_t, 3> current{};
    std::memcpy(current.data(), static_cast<std::byte*>(player)+0x119C4, sizeof(current));
    patch_state_.apply(*handle, current, desired_ptr);
    std::memcpy(static_cast<std::byte*>(player)+0x119C4, current.data(), sizeof(current));
}
void NativeAgentRuntime::process(void* player, std::int32_t update) {
    (void)update;
    if (bindings_.original_model == -1 || !player)
        return;
    if (engine::invoke<bool>(bindings_.engine_client, 82))
        return;
    if (engine::invoke<bool>(bindings_.engine_client, 93))
        return;
    const auto& globals = bindings_.offsets;
    const auto offset = [&](std::uint32_t pointer, std::uint32_t mask, std::uint32_t key) {
        return std::ptrdiff_t(*globals.pointers.at(pointer) ^ globals.keys.at(mask) ^ key);
    };
    const auto team = field<std::int32_t>(player, offset(0x434688B0, 0x4346A518, 0x8B5586F6));
    bool enabled = false;
    std::uint32_t selected = 0;
    if (team == 2) {
        enabled = settings_.agent_t.value != 0;
        selected = static_cast<std::uint32_t>(settings_.agent_model_t.value);
    } else if (team == 3) {
        enabled = settings_.agent_ct.value != 0;
        selected = static_cast<std::uint32_t>(settings_.agent_model_ct.value);
    }
    if (enabled && field<std::uint8_t>(player, offset(0x43468360, 0x4346891C, 0x40C98EF6)) == 0) {
        const auto paths = catalog_.agent_paths(team);
        if (selected >= paths.size())
            return;
        const auto& path = paths[selected];
        const auto index = resolve_model_index(path, models_, tables_);
        if (index == -1)
            return;
        const auto* support = bindings_.support_models(const_cast<char*>(path.c_str()));
        if (support) {
            const auto* first = field<const char*>(support, 8);
            resolve_model_index(first ? std::string_view(first) : std::string_view{}, models_,
                                tables_);
            const auto* second = field<const char*>(support, 0xC);
            resolve_model_index(second ? std::string_view(second) : std::string_view{}, models_,
                                tables_);
        }
        if (field<std::uint8_t>(player, offset(0x43468E78, 0x434684E4, 0x9D920E35)) == 0) {
            set_model(player, offset(0x43468978, 0x43468F7C, 0x47877DEB), index);
            return;
        }
        const auto handle =
            field<std::uint32_t>(player, offset(0x434691A0, 0x434670F0, 0xD5D91363));
        if (handle == 0xFFFFFFFFu)
            return;
        auto* ragdoll = engine::invoke<void*>(bindings_.entity_list, 4, handle);
        if (ragdoll)
            set_model(ragdoll, offset(0x43468978, 0x43468F7C, 0x47877DEB), index);
        return;
    }
    if (bindings_.original_model == -1)
        return;
    const auto* handle = engine::invoke<const std::uint32_t*>(player, 2);
    if (*handle == bindings_.original_handle)
        set_model(player, offset(0x43468978, 0x43468F7C, 0x47877DEB), bindings_.original_model);
}
} // namespace skeet::skins
