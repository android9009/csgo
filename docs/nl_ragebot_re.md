# Reversing `neverlose/bins/nl.bin` — ragebot surface

Status: work in progress. Everything below is either **verified** against the dump
(reproducible with `tools/nl_re.py`) or explicitly marked **open**.

## What the artifact actually is

* Raw mapped snapshot of the cheat image, `file_offset = va - 0x412A0000`,
  `0x3501000` bytes (53.0 MB). It is **not** a PE file (`e_lfanew == 0`), so there
  are no section headers, no import table, no relocations.
* The code is ordinary x86 (32-bit). Entropy of the code window
  `0x412A1000..0x41C00000` sits at 6.0–6.7 bits/byte, i.e. normal compiled code,
  not packed: only 10 of 2399 pages are above 7.6 bits/byte.
* **No strings.** Not one occurrence, ASCII or UTF-16, of `client.dll`,
  `engine.dll`, `CreateInterface`, `VClientEntityList`, `CBaseEntity`,
  `DT_BaseEntity`, `netvar`, `recvtable`, `convar`, `sv_cheats`, `vstdlib`,
  `steam_api`, `CSGO`, nor of any ragebot label (`Hit chance`, `Double tap`,
  `Dormant`, `Hitscan`, `Min damage`, `Safe point`). The ASCII text that is in the
  image comes from bundled third-party code (curl, libpng, ...) and menu hashes.
* 4195 full-zero 4K pages — a large part of the data section simply is not in the
  snapshot.
* There are embedded junk islands that look like ciphertext and break a linear
  sweep. Example: `0x4148F1AC..0x4148F1D1` (38 bytes of noise) sits exactly on the
  fall-through path of the `jb` at `0x4148F1AA`, between two perfectly sane
  instructions. An ad-hoc brute force of all 256 single-byte
  XOR/SUB/ADD transforms does not turn it into code either; the islands are junk,
  not a simple-key cipher, and they are not what the ragebot work needs.

Consequence: **name-driven reversing is impossible on this artifact.** No
`"sv_maxusrcmdprocessticks"` to grep for, no `"m_bDormant"`, no `"hitchance"`
string. Everything has to be found structurally (patterns + call graph + field
offsets), and the cheat's *settings* (hit chance slider, hitscan points, dormant
aim, double tap) are menu/heap state, not statics — see "Settings" below.

## Verified anchors (all reachable with `tools/nl_re.py`)

Entity index idiom — the one piece of the entity API that is confirmed twice in
the dump, at `0x4134EADA` and `0x4148F1A4`:

```
mov  eax, [ebx]        ; entity vtable
mov  ecx, ebx
call dword ptr [eax+0x28]   ; entindex  -> eax
cmp  eax, 0x41              ; MAX_PLAYERS = 65
jb   ...
```

so **vtable slot 10 (`+0x28`) = `entindex()`** on the entity class NL uses.

Record selection / lag compensation block: `0x4148E000..0x41490000`.

| what | address | how it was verified |
|---|---|---|
| selection head (39 bytes patched) | `0x4148F4E1` | viera `record_select` signature, exact byte match |
| entity index capture (5 bytes) | `0x4148F19C` | viera `eix` signature, exact match |
| fallback selection (6 bytes) | `0x4148F57C` | viera signature, exact match |
| defensive gate | `0x4148EE55` | signature, used by the defensive stubs |
| defensive depth compare | `0x4148EF1D` | signature |
| defensive arm | `0x4148ED22` | signature |
| defensive clear | `0x414A8498` | signature |
| record valid / expired | `0x413FE710` / `0x413F6D50` | called by the selection stub with the record in `ecx` |
| record return site | `0x4148F2A0` | call whose result is the chosen record |
| record ring table global | `0x4134EAC6` (site) | `mov [esi+0xB0],eax; mov eax,[global]; mov [esi+0xAC],eax` |
| preserve valid records | `0x4148F52E` | viera signature (a `jne`'s displacement byte) |
| break distance A / B | `0x4148F43B` / `0x4148F7A5` | viera signatures |
| backtrack defensive threshold | `0x4250527C` (global) | read by the defensive stub A |
| fallback global | `0x424B004C` (global) | replayed at the fallback site |

Field offsets used by the selection code (from the verified disassembly at
`0x4148F4DB..0x4148F503`):

* `[record+0xB0] bit 3` — record/entity flag byte tested first (`test byte [ecx+0xB0], 8`);
* `[record+0xA4]` — second flag byte (`cmp byte [eax+0xA4], 0`);
* `[record+0x0C]` and `[record+0x10]` — added to form the tick index (`mov eax,[esi+0x0C]; add eax,[esi+0x10]; dec eax`);
* `[record+0x08]` — ring mask (`dec; and` with the index);
* ring entries — `[[record+0x04] + index*4]`, each entry is the record pointer (`mov ecx,[edi+eax*4]`);
* origin — `+0x00/+0x04/+0x08` of the record entry (`movss xmm1,[esp]`, then `[ecx+0x04]`, `[ecx+0x08]`);
* `+0x68` — `m_flSimulationTime`-like float used for the z/angle wrap test against 180.0/360.0.

Constants baked into the selection stub: `8.0` (distance tolerance),
`180.0`, `-180.0`, `360.0` (angle wrap).

## Settings: where hit chance / hitscan / dormant / double tap really live

NL keeps its ragebot configuration in menu nodes on the heap (the sidebar tree
reached from `*(0x424F639C)`); the cheat reads the same nodes the Lua `menu` API
exposes. We already drive that tree for Force Shot:

* sidebar root `*(0x424F639C)`, constructor `0x412E54D0`, vtable `0x4206A674`;
* accuracy group at `bytes+0x10C0` (`0x0B5C29D3`), gear slices at
  `bytes+0x1188+i*0x4B8`, selection at `bytes+0x5DD0+i*0xA30`, hit chance group at
  `selection+0x508` (`0xB64FF853`), hit chance child auto-stop `+0x1B8`
  (`0xA5574D24`); bool node value via `nl_controls` (`0x412E9ED0` constructor).

That means the settings are **editable without any binary patch** — as soon as we
know a node's hash we can read and write its value. What is missing is only the
hash ↔ label mapping, and the dump cannot give it (no label strings). Two ways to
get it:

1. walking the sidebar tree from the DLL (`ChildCount`/`FindChild`/`Value` already
   exist in `nl_menu.h`/`nl_controls.h`), or `ui.find(path):get()` from Lua;
2. static: match the hashes used at the ragebot's read sites against djb2 of a
   candidate label list (`tools/nl_re.py hash`). Note the test that already
   failed: `0xB64FF853` (`Hit chance` in the sidebar) is not djb2 of
   `"Hit chance"`, `"hit_chance"` or any prefixed variant, so the labels the
   menu uses are not the plain English strings.

Double tap is not a menu node only — the charge logic runs against
`sv_maxusrcmdprocessticks` and the local `m_nTickBase`, both of which need the
ConVar interface and a netvar offset, i.e. runtime resolution as well.

## Open items and the plan

| target | status |
|---|---|
| hit chance / hitscan nodes (read + write) | needs hash ↔ label map (runtime walk is the fast path) |
| dormant aim (`m_bDormant`, last known origin) | needs netvar table (runtime) or the literal field offset found structurally |
| double tap (charge, tickbase shift, `sv_maxusrcmdprocessticks`) | needs ConVar interface + `m_nTickBase` |
| `is_firing[]` fill for the record stub | needs `m_fLastShotTime` (weapon netvar) + ring walk per tick — viera's own fill is in `/tmp/viera.lua:977` |
| aimbot core (min damage, penetration, hitbox selection) | not located yet; plan: callers of the selection label, then follow the config reads |

## Open items and the plan

| target | status |
|---|---|
| hit chance / hitscan nodes (read + write) | needs hash ↔ label map (runtime walk is the fast path) |
| dormant aim (`m_bDormant`, last known origin) | needs netvar table (runtime) or the literal field offset found structurally |
| double tap (charge, tickbase shift, `sv_maxusrcmdprocessticks`) | needs ConVar interface + `m_nTickBase` |
| `is_firing[]` fill for the record stub | needs `m_fLastShotTime` (weapon netvar) + ring walk per tick — viera's own fill is in `/tmp/viera.lua:977` |
| aimbot core (min damage, penetration, hitbox selection) | not located yet; plan: callers of the selection label, then follow the config reads |

## Lua dumper

`libraries/open_source/dumper.lua` runs inside the cheat (`require('dumper')`, or
copy it into `scripts`), waits for the first command and prints/writes:

* the full native menu tree out of memory - `0x424F639C` root, vtable
  `0x4206A674`, node layout from `nl_menu.h`, bool values through the verified
  `+0xBE ? +0xBD : +0xBC` rule, labels through `ui.localize` when it accepts a
  hash;
* every ragebot path we know from the shipped libraries with its live value
  (`Aimbot / Ragebot / Main / Double Tap`, `Hide Shots`, `Hit Chance`,
  `Dormant Aim`, ...);
* netvar offsets via `utils.get_netvar_offset` (`m_bDormant`, `m_nTickBase`,
  `m_iShotsFired`, `m_flSimulationTime`, `m_fLastShotTime`, ...);
* the exploit cvars (`sv_maxusrcmdprocessticks`, `sv_maxunlag`, interp ratios);
* `rage.exploit`, tick count / choke, local `m_nTickBase`, and the shape of
  `db.records` / `db.sorted_records`.

## Toolkit

```
python3 tools/nl_re.py strings --grep RE      # ASCII strings with VA (sparse by design)
python3 tools/nl_re.py find "A9 08 08 00 00 75 0F 43"
python3 tools/nl_re.py dis 0x4148F4E1 --count 60
python3 tools/nl_re.py around 0x4148F1A7 --before 12 --after 8
python3 tools/nl_re.py xref 0x4250527C        # absolute references to a VA
python3 tools/nl_re.py callers 0x413FE710     # call rel32 sites
python3 tools/nl_re.py jumpers 0x4148F527     # jmp rel32/rel8 sites
python3 tools/nl_re.py hash "Hit chance" "Double tap"
```

Note: `dis`/`around` start wherever you ask, and a few islands are not code, so
always confirm an alignment with a known-good signature before trusting a listing
(that mistake produced a bogus listing around `0x4134EAC6` on the first pass).
