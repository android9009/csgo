from pathlib import Path
import re

root = Path(__file__).resolve().parents[2]
def read(p): return (root / p).read_text()

# Steam update moved the disp32 of the overlay frame producer's
# `movss xmm0, [ebx+disp32]` from +0xA4 to +0x1F14:
#   89 1D ?? ?? ?? ?? F3 0F 10 83 A4 00 00 00 F3 0F
# -> 89 1D ?? ?? ?? ?? F3 0F 10 83 14 1F 00 00 F3 0F
renderer = read('src/render/startup_renderer.cpp')
block = renderer.split('static constexpr std::array<int, 32> pattern{', 1)[1].split('};', 1)[0]
values = [int(tok, 0) for tok in re.findall(r'-?0x[0-9A-Fa-f]+|-?\d+', block)]
expected = [
    0x8B, 0x0D, -1, -1, -1, -1, 0x85, 0xC9, 0x0F, 0x85, -1, -1, -1, -1, 0xDD, 0xD8,
    0x89, 0x1D, -1, -1, -1, -1, 0xF3, 0x0F, 0x10, 0x83, 0x14, 0x1F, 0, 0, 0xF3, 0x0F,
]
assert len(values) == 32, f'expected 32 pattern entries, got {len(values)}'
assert values == expected, f'overlay producer pattern drifted: {values}'
assert 0xA4 not in values, 'stale +0xA4 displacement returned to the pattern'

# The short overlay prefix in final startup stops before the displacement, so
# the Steam update does not touch it. Both supplied xref forms are accepted,
# with ambiguous matches still rejected by Image::find.
final = read('src/engine/build_final_startup_bindings.cpp')
assert 'overlay.find({0x89, 0x1D, -1, -1, -1, -1, 0xF3, 0x0F, 0x10, 0x83})' in final
assert 'overlay.find({0x89, 0x3D, -1, -1, -1, -1, 0xF3, 0x0F, 0x10, 0x87})' in final

call_slots = read('include/skeet/engine/overlay_call_slots.hpp')
assert '{0x741A7, 0x24, 0x28}' in call_slots
assert '{0x741BC, 0x28, 0x2C}' in call_slots

# The overlay must not fall back to the old fixed NT offset/identity gate.
header = read('include/skeet/engine/overlay_build.hpp')
assert 'nt_offset = read32(0x3C)' in header
assert '0x6AF24B4E' not in header and '0x6AF66EF3' not in header
assert 'checked_overlay_image(module, identity)' in renderer
assert 'Image checked_overlay(void* pointer)' in final
assert 'return checked(pointer, 0x130' not in final

print('Overlay PE layout, supplied patterns, and supplied call slots are wired')
