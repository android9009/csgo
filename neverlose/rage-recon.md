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

## The point drop inside the target scan

`0x414A5530` is the scan; it calls the settings builder at `0x414A5D0B` and the
peek/body-safety writer at `0x414A71F2`. The restriction flag and its consumers:

| item | address | bytes |
|---|---|---|
| `+0x1A` = 1 written (force-on-peek / body aim restriction) | 0x4148ED22 | `C6 86 1A 00 00 00 01`, reached only when the global byte at `0x42505215` is non zero |
| restriction tested | 0x414A8443 | `80 3F?` `cmp byte ptr [ecx + 0x1A], 0`, `ecx` = target settings |
| restriction cleared | 0x414A849B | `C6 40 1A 00` |
| point drop | 0x414A847D..0x414A848D | `cmp byte ptr [ecx+edi+0x10470], 0` / `mov edi, ebx` / `jne 0x414A8D96`, fall through at 0x414A848D |
| per-weapon gate read before the drop | 0x414A846D, 0x414A847D | `byte [root+mode*0x5D8+0x1052E]`, `byte [.. +0x10470]` |
| force/prefer selection flags | 0x414A848D.. | `[esi+0x86]`, `[esi+0x87]`, `[esi+0x70]` |

So: with the restriction armed and the per weapon gate clear, the scan throws away
the point it just built (`jne 0x414A8D96`) and that target simply is not shot at.

**This branch is left native.** An earlier build replaced the `jne` with a jump to
the fall through, which turned "I cannot vouch for this point" into "shoot it
anyway" - the aggressive direction, not the safe one. It was reverted. The safe
reading of the same fact is to keep the requirement high, see below.

## What is shipped now: the hit chance floor

`ragebot_shots.h` writes `+0x60` and, together with it, the two sample thresholds
`+0x64`/`+0x68` whenever the native percent is lower than the floor (85). The
invariant is the builder's own: percent 100 means 128 and 32 samples
(`0x4149E284..0x4149E292`), so the floor is scaled the same way. It only raises,
never lowers; a percent the native side cleared (`<= 0`, which is what Force Shot
does) stays cleared; no hitbox, multipoint, scale or saved menu value is touched.

## Correction: `+0xCC` is not an "unsure" signal

The builder fills `+0xCC` from the per mode table (`0x4149E318..0x4149E327`), and
`+0xCB` is just `(mask & 0x3F) == 0x3F`. The old Direct Shot code called `+0xCC` the
ensure-hitbox-safety mask and zeroed it to drop the restriction, but a plain, fully
resolved target that aims at the head also carries a non zero value there. Treating
`+0xCC != 0` as "the resolver is guessing" would fire the whole thing on every
normal shot, so do not do that.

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
