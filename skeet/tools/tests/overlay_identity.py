from pathlib import Path
root = Path(__file__).resolve().parents[2]
def read(p): return (root / p).read_text()

# Steam updates move the overlay's NT header (the old builds pinned e_lfanew
# to 0x130 and whitelisted two timestamps). Identity must locate the header
# through the DOS field and describe the loaded image instead.
h = read('include/skeet/engine/overlay_build.hpp')
assert 'read(0x3C)' in h, 'identity must read e_lfanew from the DOS header'
assert 'nt_offset < 0x40 || nt_offset > 0x800' in h, 'e_lfanew must be range-checked'
assert '0x6AF24B4E' not in h and 'switch (timestamp)' not in h, \
    'the retired build whitelist must be gone'
assert 'image_size' in h and 'nt_offset' in h

# Both consumers pass the image's own header numbers through; no pinned
# 0x130 layout or 0x190000 size may remain on the overlay path.
fr = read('src/engine/build_final_startup_bindings.cpp')
assert 'checked(pointer, identity.nt_offset, identity.timestamp, identity.image_size,' in fr
assert '0x190000' not in fr, 'overlay image size must not be pinned'
assert 'pattern is absent: ' in fr, 'absent-pattern errors must carry the bytes'

rr = read('src/render/startup_renderer.cpp')
assert 'checked_image(module, identity.nt_offset, identity.timestamp, identity.image_size,' in rr
assert '0x190000' not in rr and 'checked_image(module, 0x130' not in rr, \
    'renderer must not pin the old NT offset or image size'
assert 'producer was not found: ' in rr, 'producer errors must carry the bytes'

print('Overlay identity follows e_lfanew; call sites pass the header through; patterns self-report')
