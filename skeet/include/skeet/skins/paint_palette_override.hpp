#pragma once
#include <array>
#include <cstdint>
#include <map>

namespace skeet::skins {
// Engine-independent lifetime policy for paint-kit palettes. A paint kit is
// shared game data, so an integration must also decide which objects may use
// that kit and how generated materials are invalidated. This class intentionally
// does not guess an engine layout or install an in-game hook.
using PaintRgba = std::array<std::uint8_t, 4>;
using PaintColors = std::array<PaintRgba, 4>;
struct PaintPaletteSnapshot {
    // Identifies the schema incarnation, not just a reusable paint-kit ID.
    std::uint64_t generation = 0;
    PaintColors colors{};
};
class PaintPaletteBackend {
public:
    virtual ~PaintPaletteBackend() = default;
    virtual bool read(std::uint32_t kit, PaintPaletteSnapshot& out) = 0;
    // Only write when BOTH generation and expected colors still match. This
    // prevents us from restoring over a newer schema or another owner.
    virtual bool replace_if_equal(std::uint32_t kit, const PaintPaletteSnapshot& expected,
                                  const PaintColors& replacement) = 0;
};
enum class PaletteResult { applied, unchanged, unavailable, conflict };
class PaintPaletteOverrides {
public:
    explicit PaintPaletteOverrides(PaintPaletteBackend& backend) : backend_(backend) {}
    PaintPaletteOverrides(const PaintPaletteOverrides&) = delete;
    PaintPaletteOverrides& operator=(const PaintPaletteOverrides&) = delete;

    PaletteResult apply(std::uint32_t kit, const PaintColors& colors) {
        PaintPaletteSnapshot current;
        if (!backend_.read(kit, current)) return PaletteResult::unavailable;
        auto it = owned_.find(kit);
        if (it != owned_.end() && it->second.original.generation != current.generation) {
            // The prior schema no longer exists. Never write its backup to a
            // replacement merely because the kit number was reused.
            owned_.erase(it);
            it = owned_.end();
        }
        if (it != owned_.end() && current.colors != it->second.written)
            return PaletteResult::conflict;
        if (current.colors == colors) return PaletteResult::unchanged;
        if (!backend_.replace_if_equal(kit, current, colors)) return PaletteResult::conflict;
        if (it == owned_.end()) owned_.emplace(kit, Owned{current, colors});
        else it->second.written = colors;
        return PaletteResult::applied;
    }
    PaletteResult restore(std::uint32_t kit) {
        const auto it = owned_.find(kit);
        if (it == owned_.end()) return PaletteResult::unchanged;
        PaintPaletteSnapshot current;
        if (!backend_.read(kit, current)) return PaletteResult::unavailable;
        if (current.generation != it->second.original.generation) {
            owned_.erase(it);
            return PaletteResult::unchanged;
        }
        if (current.colors != it->second.written ||
            !backend_.replace_if_equal(kit, current, it->second.original.colors)) {
            // Another owner changed it. Relinquish without overwriting them.
            owned_.erase(it);
            return PaletteResult::conflict;
        }
        owned_.erase(it);
        return PaletteResult::applied;
    }
    void restore_all() {
        // Unavailable kits stay recorded so a caller can retry when a schema
        // becomes accessible; no pointers into engine memory are retained.
        auto it = owned_.begin();
        while (it != owned_.end()) {
            const auto kit = it++->first;
            restore(kit);
        }
    }
    std::size_t owned_count() const noexcept { return owned_.size(); }
private:
    struct Owned { PaintPaletteSnapshot original; PaintColors written; };
    PaintPaletteBackend& backend_;
    std::map<std::uint32_t, Owned> owned_;
};
} // namespace skeet::skins
