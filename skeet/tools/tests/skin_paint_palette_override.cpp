#include "skeet/skins/paint_palette_override.hpp"
#include <cassert>
#include <map>
using namespace skeet::skins;
struct Backend final : PaintPaletteBackend {
    std::map<std::uint32_t, PaintPaletteSnapshot> palettes;
    bool race = false;
    bool read(std::uint32_t kit, PaintPaletteSnapshot& out) override {
        const auto it = palettes.find(kit);
        if (it == palettes.end()) return false;
        out = it->second; return true;
    }
    bool replace_if_equal(std::uint32_t kit, const PaintPaletteSnapshot& expected,
                          const PaintColors& replacement) override {
        const auto it = palettes.find(kit);
        if (it == palettes.end() || race || it->second.generation != expected.generation ||
            it->second.colors != expected.colors) return false;
        it->second.colors = replacement; return true;
    }
};
int main() {
    Backend backend;
    PaintColors original{}, red{}, blue{}, external{};
    red[0] = {255, 0, 0, 255}; blue[0] = {0, 0, 255, 255}; external[0] = {1, 2, 3, 4};
    backend.palettes[10] = {1, original};
    PaintPaletteOverrides overrides(backend);
    assert(overrides.apply(10, original) == PaletteResult::unchanged && overrides.owned_count() == 0);
    assert(overrides.apply(10, red) == PaletteResult::applied && backend.palettes[10].colors == red);
    assert(overrides.apply(10, blue) == PaletteResult::applied && backend.palettes[10].colors == blue);
    assert(overrides.restore(10) == PaletteResult::applied && backend.palettes[10].colors == original);
    assert(overrides.apply(11, red) == PaletteResult::unavailable);
    backend.race = true;
    assert(overrides.apply(10, red) == PaletteResult::conflict && overrides.owned_count() == 0);
    backend.race = false;
    assert(overrides.apply(10, red) == PaletteResult::applied);
    backend.palettes[10].colors = external;
    assert(overrides.apply(10, blue) == PaletteResult::conflict);
    assert(overrides.restore(10) == PaletteResult::conflict && backend.palettes[10].colors == external);
    assert(overrides.apply(10, red) == PaletteResult::applied);
    backend.palettes[10] = {2, blue};
    assert(overrides.restore(10) == PaletteResult::unchanged && backend.palettes[10].colors == blue);
    assert(overrides.apply(10, red) == PaletteResult::applied);
    backend.palettes.erase(10);
    overrides.restore_all();
    assert(overrides.owned_count() == 1);
    backend.palettes[10] = {2, red};
    overrides.restore_all();
    assert(overrides.owned_count() == 0 && backend.palettes[10].colors == blue);
}
