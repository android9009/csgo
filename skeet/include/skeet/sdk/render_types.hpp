#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

// Layout-compatible declarations of the studio-render value types used by the
// preview pass. Field order and names follow reversed2603/fatality_source
// internal_hvh/sdk/interfaces/IVModelRender.h and sdk/CMergedMDL.h; the archived
// headers describe the fields but do not publish byte offsets, so no offset is
// asserted here beyond what the engine itself publishes (see MergedModelLayout).
namespace skeet::sdk {

// Opaque engine lighting descriptor. The preview path passes zero local lights,
// so the descriptor never has to be interpreted.
struct LightDesc_t;

// Opaque colour-mesh descriptor; unused by the preview path.
struct ColorMeshInfo_t;

// Mirrors DrawModelInfo_t from IVModelRender.h. The preview path never builds
// one: it replays the engine's own draw arguments, which is why the field order
// is kept for documentation and for future merged-model work.
struct DrawModelInfo_t {
    void* studio_hdr = nullptr;      // studiohdr_t*
    void* hardware_data = nullptr;   // studiohwdata_t*
    std::uint32_t decals = 0;        // StudioDecalHandle_t
    std::int32_t skin = 0;
    std::int32_t body = 0;
    std::int32_t hitbox_set = 0;
    void* client_entity = nullptr;   // IClientEntity*
    std::int32_t lod = 0;
    void* color_meshes = nullptr;    // ColorMeshInfo_t*
    bool static_lighting = false;
    std::array<float, 24> ambient_cube{}; // Vector4D m_vecAmbientCube[6]
    std::int32_t local_light_count = 0;
    LightDesc_t* local_lights = nullptr; // LightDesc_t m_LocalLightDescs[4]
};

// Mirrors DrawModelState_t from IVModelRender.h. The merged-model implementation
// uses it as the per-draw cache; the preview path does not need it.
struct DrawModelState_t {
    void* studio_hdr = nullptr;
    void* hardware_data = nullptr;
    void* renderable = nullptr;
    void* model_to_world = nullptr;
    std::uint32_t decals = 0;
    std::uint32_t draw_flags = 0;
    std::int32_t lod = 0;
};

// Mirrors ModelRenderInfo_t from IVModelRender.h. The engine's studio draw hook
// supplies the concrete instance; the preview pass only snapshots it.
struct ModelRenderInfo_t {
    float origin[3] = {};
    float angles[3] = {};
    std::uint32_t pad[4] = {};
    void* renderable = nullptr;
    void* model = nullptr;
    void* model_to_world = nullptr;
    void* lighting_offset = nullptr;
    void* lighting_origin = nullptr;
    std::uint32_t flags = 0;
    std::int32_t entity_index = -1;
    std::int32_t skin = 0;
    std::int32_t body = 0;
    std::int32_t hitbox_set = 0;
    std::int32_t instance = 0;
};

// Byte layout of Fatality's C_MergedMDL. create() is not present in the archived
// source, so Skеet does not fabricate a vtable from this layout; it is kept as
// the reference for anything that must address the merged-model object.
struct MergedModelLayout {
    static constexpr std::size_t size = 0x75C;
    static constexpr std::size_t root_command = 0x0;
    static constexpr std::size_t merged_models = 0x69C;
    static constexpr std::size_t pose_parameters = 0x6E9;
    static constexpr std::size_t sequence_layer_count = 0x749;
    static constexpr std::size_t sequence_layers = 0x74D;
};

// Field offsets of Fatality's CMDL inside C_MergedMDL::RootMDL.
struct MergedModelCommandLayout {
    static constexpr std::size_t sequence = 0x54;
    static constexpr std::size_t playback_rate = 0x5C;
    static constexpr std::size_t time = 0x60;
    static constexpr std::size_t model_to_world = 0x698;
};

// The studio view passed to IVRenderView::Push3DView. Only the fields the
// preview sets are initialised; the remaining ones keep the engine defaults
// used by the main-menu render path.
struct ModelRenderViewSetup {
    std::int32_t width = 0;
    std::int32_t height = 0;
    float field_of_view = 0.0f;
    float field_of_view_viewmodel = 0.0f;
    float origin[3] = {0.0f, 0.0f, 0.0f};
    float angles[3] = {0.0f, 0.0f, 0.0f};
    float near_z = 0.0f;
    float far_z = 0.0f;
    float aspect_ratio = 1.0f;
    bool ortho = false;
    float ortho_width = 0.0f;
    float ortho_height = 0.0f;
};

// Six planes of (normal, distance), matching VPlane in Fatality's IVRenderView.h.
struct ModelRenderFrustumPlane {
    float normal[3] = {0.0f, 0.0f, 0.0f};
    float distance = 0.0f;
};

} // namespace skeet::sdk
