# Ragebot recon (nl.bin, static)

Everything below was read out of `neverlose/bins/nl.bin` by disassembly, not guessed.
It exists so the next patch does not have to redo the work.

## Image mapping

`nl.bin` has no `MZ` header at file offset 0, but the code is stored flat and maps
linearly to runtime virtual addresses:

    file_offset = virtual_address - 0x412A0000

Verified by locating five unique byte guards taken from our own hook code, each found
exactly once, all with the same delta:

| guard | VA | file offset |
|---|---|---|
| `ragebot_misses` CaptureGuard | 0x414BA8C9 | 0x021A8C9 |
| TraceCallGuard | 0x414C225C | 0x022225C |
| CorrectionGuard | 0x414C2655 | 0x0222655 |
| LabelGuard | 0x414C3462 | 0x0223462 |
| TraceResultGuard | 0x414BE7F3 | 0x021E7F3 |

Tooling used: `capstone`, 32-bit mode, `skipdata` on (the region contains data
islands). The ragebot area `0x41480000..0x414D8000` is 86,875 instructions.

## Ragebot per-shot target settings (`0x4149DFE0`, builder)

Disassembled from `0x4149DFE0` to `0x4149E360`. `edi` is the transient target
settings; this is the struct our shot hook already writes.

| offset | meaning | where |
|---|---|---|
| +0x50 | base hit chance from the weapon config | read at 0x4149E088, 0x4149E0CC, 0x4149E0DE, 0x4149E101, 0x4149E1B1 |
| +0x54 | resolved hit chance (percent) | written 0x4149E1BC |
| +0x58 | mode table value (byte-indexed table at `edx+0x18C`, `ebx+0x184`) | 0x4149E1DA..0x4149E1E9 |
| +0x5C | second mode table value (`edx+0x294`, `ebx+0x28c`) | 0x4149E1EC..0x4149E1FB |
| +0x60 | required hit chance percent, clamped 0..100 | 0x4149E1D7, 0x4149E26D, 0x4149E284, 0x4149E299 |
| +0x64 | 128-sample threshold = `ceil(hc * [0x42074ce0])`; 0x80 when hc >= 100, 0 when hc <= 0 | 0x4149E28B, 0x4149E2A0, 0x4149E2DF |
| +0x68 | 32-sample threshold = `ceil(hc * [0x42078010])`; 0x20 when hc >= 100, 0 when hc <= 0 | 0x4149E292, 0x4149E2A7, 0x4149E315 |
| +0xCC | hitbox mask from the per-mode table (`ebx+ecx+0x594` -> `edx+eax*4+0x58c`) | 0x4149E318..0x4149E327 |
| +0xCB | derived "every hitbox" flag: 1 when the weapon id is 0x1F (knife), when a mode table entry equals 2, or when `(mask & 0x3F) == 0x3F` (all six hitboxes) | 0x4149E32D..0x4149E35C |

Consequences that matter for patches:

- `+0x60/+0x64/+0x68 = 0` is exactly "no HC requirement" - that is the native
  mechanism our Force Shot uses, and it is the one to reuse for any "still allow the
  shot" behaviour.
- `+0xCC` (mask) and `+0xCB` (all hitboxes) are the per-shot hitbox selection. Menu
  multipoint/head-scale values are *not* in this struct, so touching these two fields
  does not alter saved settings.
- The HC sample thresholds are derived from the percent, so the "percent" and the
  "samples" cannot be changed independently: writing 0x60 alone leaves 0x64/0x68 stale.

## Still to locate (next steps)

1. The HC evaluation itself: the loop that turns spread samples into a hit fraction.
   It consumes `+0x64` / `+0x68`, so its callers are the place to look. Call sites of
   the trace function 0x414BE620 are only four (0x414B82E4, 0x414C225C, 0x414C27E7,
   0x414C2A6A), so the per-sample simulation uses a lower level routine, not that one.
2. The resolver confidence state: which field/flag marks "the side is a guess", and
   which branch turns that into a lower hitbox mask or a held shot.

## Patch shape (once 1 and 2 are known)

Always on, no menu row, in the same style as `ragebot_shots.h`: guard-check the target
bytes, hook the builder tail (we already run there), and only for the "resolver is a
guess" case rewrite the per-shot fields the native builder already owns. Never touch
saved menu values, never touch the percent when the samples are reset.
