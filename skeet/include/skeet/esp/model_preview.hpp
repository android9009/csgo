#pragma once
#include "skeet/effects/model_render.hpp"
#include "skeet/sdk/render_types.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace skeet::esp {
// One engine-rendered portrait per agent. The renderer snapshots the studio draw
// arguments the engine produced for a live player (studio render instance,
// DrawModel info, bone matrices, origin and flags), then replays that draw
// inside a private render target while the ESP pass runs. Replaying the engine
// arguments keeps the merged-model problem out of the path: no merged model is
// created, no draw struct is reconstructed, and the exact material/skin/bone
// state the engine used is preserved.
class ModelPreviewRenderer {
public:
    static constexpr std::uint32_t maximum_slots = 64;
    struct Bindings {
        void* material_system = nullptr; // IMaterialSystem, live 4346A4E0
        void* render_view = nullptr;     // IVRenderView, VEngineRenderView014
        void* model_render = nullptr;    // IVModelRender, VEngineModel016
        void* allocator = nullptr;       // IMemAlloc vtable; reserved for merged models
    };

    ModelPreviewRenderer() noexcept = default;
    explicit ModelPreviewRenderer(Bindings bindings) noexcept {
        initialize(bindings);
    }
    ModelPreviewRenderer(const ModelPreviewRenderer&) = delete;
    ModelPreviewRenderer& operator=(const ModelPreviewRenderer&) = delete;
    ~ModelPreviewRenderer();

    // Starts a new frame: captured slots from the previous frame stay valid for
    // sampling, but each slot may be captured again.
    void begin_frame() noexcept;
    bool initialize(Bindings bindings) noexcept;
    void shutdown() noexcept;
    bool ready() const noexcept {
        return bindings_.material_system != nullptr && bindings_.render_view != nullptr;
    }

    // Called from the studio draw hook for every player-category draw. The first
    // capture of a slot in a frame wins; later draws of the same agent (hand
    // switching, viewmodel passes) are ignored.
    void capture(void* studio_render, const skeet::effects::ModelDrawArguments& arguments,
                 void* entity) noexcept;

    // Fills the slot's render target. Returns false when the slot has no
    // captured draw or the engine refused the render target.
    bool render(std::uint32_t slot, std::int32_t width, std::int32_t height) noexcept;
    void* texture(std::uint32_t slot) noexcept;
    void* d3d_texture(std::uint32_t slot) noexcept;
    void release(std::uint32_t slot) noexcept;

private:
    struct Slot {
        std::vector<std::byte> info;   // engine draw arguments, byte-for-byte
        std::vector<std::byte> bones;  // matrix3x4_t array, copied
        std::array<float, 3> origin{};
        std::uint32_t flags = 0;
        void* results = nullptr;
        void* studio_render = nullptr;
        std::uint64_t captured_frame = 0;
        bool captured = false;
        void* texture = nullptr;
        std::int32_t width = 0, height = 0;
    };
    static constexpr std::size_t draw_info_bytes = 0x80;
    static constexpr std::size_t studio_header_bones = 0x9C;

    void* create_texture(Slot& slot, std::int32_t width, std::int32_t height) noexcept;
    void destroy_texture(Slot& slot) noexcept;

    Bindings bindings_{};
    std::array<Slot, maximum_slots + 1> slots_{};
    std::uint64_t frame_ = 0;
};

} // namespace skeet::esp
