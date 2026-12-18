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
# the Steam update does not touch it; it must still be unique-registered there.
final = read('src/engine/build_final_startup_bindings.cpp')
assert 'overlay.unique({0x89, 0x1D, -1, -1, -1, -1, 0xF3, 0x0F, 0x10, 0x83})' in final

print('Overlay producer pattern uses +0x1F14; short final-startup prefix unchanged')
