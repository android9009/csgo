#include "skeet/esp/model_preview.hpp"
#include "skeet/core.hpp"
#include "skeet/engine/interface_call.hpp"
#include <algorithm>
#include <bit>
#include <cstring>

namespace skeet::esp {
namespace {
// Material-system vtable. 83 CreateMaterial, 91 FindTexture, 94/95/136 the
// render-target allocation trio and 115 GetRenderContext are already used by
// src/effects/blur.cpp and src/effects/projectile_ribbons.cpp; 97
// CreateNamedRenderTargetTextureEx and 36 GetBackBufferFormat are the
// neighbouring allocation slots documented by Fatality's IMaterialSystem.h.
constexpr std::size_t material_begin_rt_allocation = 94;
constexpr std::size_t material_end_rt_allocation = 95;
constexpr std::size_t material_finish_rt_allocation = 136;
constexpr std::size_t material_create_rt = 97;
constexpr std::size_t material_backbuffer_format = 36;
constexpr std::int32_t render_target_size_default = 1;
constexpr std::int32_t render_target_depth_shared = 0;
constexpr std::uint32_t render_target_texture_flags = 0x4u | 0x8u; // CLAMPS | CLAMPT
constexpr std::uint32_t render_target_hdr_flag = 0x1u;

// IMatRenderContext. 1 Flush, 2 BeginRender, 3 EndRender, 6 SetRenderTarget and
// 40 Viewport are verified by src/effects/blur.cpp; 118/119 PushRenderTargetAndViewport
// and PopRenderTargetAndViewport are the matching CS:GO render-context entries.
constexpr std::size_t context_set_render_target = 6;
constexpr std::size_t context_viewport = 40;
constexpr std::size_t context_push_render_target = 118;
constexpr std::size_t context_pop_render_target = 119;

// IVRenderView. Fatality's IVRenderView.h lists Push3DView(CMatRenderContext*,
// view, flags, texture, frustum), PopView(context, frustum) and
// GetMatricesForView in this order; the surrounding entries match the hl2sdk
// declaration order for the same interface version.
constexpr std::size_t render_view_push_3d_view = 43;
constexpr std::size_t render_view_pop_view = 45;
constexpr std::uint32_t view_clear_flags = 0x1u | 0x2u | 0x20u; // color | depth | stencil

// IStudioRender. 20 SetAmbientLightColors2(Vector4D*), 22 SetLocalLights2 and
// 29 DrawModel; 29 is also the slot Skеet installs its studio draw hook on.
constexpr std::size_t studio_ambient_light_colors = 20;
constexpr std::size_t studio_local_lights = 22;
constexpr std::size_t studio_draw_model = 29;
// IVModelRender.
constexpr std::size_t model_suppress_engine_lighting = 24;
// ITexture reference counting (Fatality's ITexture; 11 is also the release slot
// Skеet uses in src/effects/model_render_lifecycle.cpp).
constexpr std::size_t texture_increment_reference = 10;
constexpr std::size_t texture_decrement_reference = 11;
constexpr std::size_t texture_raw_handle_offset = 0xC;
constexpr std::size_t texture_handle_table_offset = 0x50;

template <class T> T read(const void* object, std::ptrdiff_t offset) noexcept {
    T value;
    std::memcpy(&value, static_cast<const std::byte*>(object) + offset, sizeof value);
    return value;
}

bool valid_pointer(const void* pointer) noexcept {
    return pointer != nullptr && reinterpret_cast<std::uintptr_t>(pointer) >= 0x10000u;
}

} // namespace

ModelPreviewRenderer::~ModelPreviewRenderer() {
    shutdown();
}
void ModelPreviewRenderer::begin_frame() noexcept {
    ++frame_;
}
bool ModelPreviewRenderer::initialize(Bindings bindings) noexcept {
    if (bindings.material_system == nullptr || bindings.render_view == nullptr ||
        bindings.model_render == nullptr)
        return false;
    bindings_ = bindings;
    return true;
}
void ModelPreviewRenderer::shutdown() noexcept {
    for (auto& slot : slots_) {
        destroy_texture(slot);
        slot.info.clear();
        slot.bones.clear();
        slot.captured = false;
    }
    bindings_ = {};
    frame_ = 0;
}
void ModelPreviewRenderer::capture(void* studio_render,
                                   const skeet::effects::ModelDrawArguments& arguments,
                                   void* entity) noexcept {
    if (!ready() || !studio_render || !entity || !arguments.info || !arguments.bones)
        return;
    const auto index = engine::invoke<std::uint32_t>(static_cast<std::byte*>(entity) + 8, 10);
    if (!index || index > maximum_slots)
        return;
    auto& slot = slots_.at(index);
    if (slot.captured && slot.captured_frame == frame_)
        return;
    slot.captured = false;
    slot.info.resize(draw_info_bytes);
    std::memcpy(slot.info.data(), arguments.info, draw_info_bytes);
    auto* header = read<void*>(arguments.info, 4);
    const auto bone_count =
        header ? read<std::int32_t>(header, studio_header_bones) : std::int32_t(0);
    if (bone_count <= 0 || bone_count > static_cast<std::int32_t>(animation::maximum_bones))
        return;
    const auto count = static_cast<std::size_t>(bone_count);
    slot.bones.resize(count * sizeof(Matrix3x4));
    if (!slot.bones.empty())
        std::memcpy(slot.bones.data(), arguments.bones, slot.bones.size());
    slot.origin = {read<float>(arguments.origin, 0), read<float>(arguments.origin, 4),
                   read<float>(arguments.origin, 8)};
    slot.flags = arguments.flags;
    slot.results = arguments.results;
    slot.studio_render = studio_render;
    slot.captured_frame = frame_;
    slot.captured = true;
}
void* ModelPreviewRenderer::texture(std::uint32_t slot) noexcept {
    if (slot > maximum_slots)
        return nullptr;
    return slots_.at(slot).texture;
}
void* ModelPreviewRenderer::d3d_texture(std::uint32_t slot) noexcept {
    auto* const engine_texture = texture(slot);
    if (!valid_pointer(engine_texture))
        return nullptr;
    // Fatality's ITexture exposes pTextureHandles at 0x50; the raw D3D9 object
    // sits at +0xC of the entry it points at. Accept the single-entry spelling
    // too, because the archived header names the field in the plural but the
    // engine's older header used it for one Texture_t.
    auto* const table = read<void*>(engine_texture, texture_handle_table_offset);
    if (!valid_pointer(table))
        return nullptr;
    auto* const entry = read<void*>(table, 0);
    auto* const raw = valid_pointer(entry) ? read<void*>(entry, texture_raw_handle_offset)
                                           : read<void*>(table, texture_raw_handle_offset);
    return valid_pointer(raw) ? raw : nullptr;
}
void ModelPreviewRenderer::release(std::uint32_t slot) noexcept {
    if (slot > maximum_slots)
        return;
    auto& record = slots_.at(slot);
    destroy_texture(record);
    record.info.clear();
    record.bones.clear();
    record.captured = false;
}
void* ModelPreviewRenderer::create_texture(Slot& slot, std::int32_t width, std::int32_t height) noexcept {
    auto* const system = bindings_.material_system;
    const auto format = engine::invoke<std::int32_t>(system, material_backbuffer_format);
    if (format == 0)
        return nullptr;
    static const char name[] = "skeet_agent_preview";
    auto* const texture = engine::invoke<void*>(system, material_create_rt, name, width, height,
                                               render_target_size_default, format,
                                               render_target_depth_shared,
                                               render_target_texture_flags, render_target_hdr_flag);
    if (!valid_pointer(texture))
        return nullptr;
    engine::invoke<void>(texture, texture_increment_reference);
    slot.texture = texture;
    slot.width = width;
    slot.height = height;
    return texture;
}
void ModelPreviewRenderer::destroy_texture(Slot& slot) noexcept {
    if (valid_pointer(slot.texture)) {
        engine::invoke<void>(slot.texture, texture_decrement_reference);
        slot.texture = nullptr;
    }
    slot.width = 0;
    slot.height = 0;
}
bool ModelPreviewRenderer::render(std::uint32_t slot, std::int32_t width, std::int32_t height) noexcept {
    if (!ready() || slot > maximum_slots || width <= 0 || height <= 0)
        return false;
    auto& record = slots_.at(slot);
    if (!record.captured || record.info.empty() || record.bones.empty())
        return false;
    if (!record.studio_render)
        return false;
    auto* const context = engine::invoke<void*>(bindings_.material_system, 115);
    if (!valid_pointer(context))
        return false;
    auto* const system = bindings_.material_system;
    auto* const view = bindings_.render_view;
    auto* const studio = record.studio_render;
    if (record.texture && (record.width != width || record.height != height)) {
        destroy_texture(record);
        record.texture = nullptr;
    }
    if (!record.texture) {
        engine::invoke<void>(system, material_begin_rt_allocation);
        if (!create_texture(record, width, height)) {
            engine::invoke<void>(system, material_end_rt_allocation);
            return false;
        }
        engine::invoke<void>(system, material_end_rt_allocation);
        engine::invoke<void>(system, material_finish_rt_allocation);
    }
    engine::invoke<void>(context, context_push_render_target);
    engine::invoke<void>(context, context_set_render_target, record.texture);
    engine::invoke<void>(context, context_viewport, std::int32_t(0), std::int32_t(0), width, height);
    skeet::sdk::ModelRenderViewSetup setup{};
    setup.width = width;
    setup.height = height;
    setup.field_of_view = 12.0f;
    setup.origin[0] = -329.0f;
    setup.origin[1] = 0.0f;
    setup.origin[2] = 52.0f;
    setup.angles[0] = 2.0f;
    setup.angles[1] = 0.0f;
    setup.angles[2] = 0.0f;
    setup.near_z = 20.0f;
    setup.far_z = 1000.0f;
    setup.aspect_ratio = float(width) / float(height);
    std::array<skeet::sdk::ModelRenderFrustumPlane, 6> frustum{};
    engine::invoke<void*>(view, render_view_push_3d_view, context, &setup, view_clear_flags,
                          record.texture, frustum.data());
    std::array<std::array<float, 4>, 6> ambient{};
    for (auto& cube_face : ambient)
        cube_face = {1.0f, 1.0f, 1.0f, 1.0f};
    engine::invoke<void>(bindings_.model_render, model_suppress_engine_lighting, std::uint32_t(1));
    engine::invoke<void>(studio, studio_ambient_light_colors, ambient.data());
    engine::invoke<void>(studio, studio_local_lights, std::int32_t(0), static_cast<void*>(nullptr));
    const auto saved = skeet::effects::ModelRenderRuntime::save_state(studio);
    engine::invoke<void>(studio, studio_draw_model, record.results,
                         reinterpret_cast<void*>(record.info.data()), record.bones.data(),
                         static_cast<void*>(nullptr), static_cast<void*>(nullptr), record.origin.data(),
                         record.flags);
    skeet::effects::ModelRenderRuntime::restore_state(studio, saved);
    engine::invoke<void>(bindings_.model_render, model_suppress_engine_lighting, std::uint32_t(0));
    engine::invoke<void*>(view, render_view_pop_view, context, frustum.data());
    engine::invoke<void>(context, context_pop_render_target);
    return true;
}
} // namespace skeet::esp
