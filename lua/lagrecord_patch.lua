-- [[nl-lagrecord-patch v1]]
--
-- Custom lag-record selection for the native lag compensation ring, ported from
-- "viera utils.lua" (block `record_select_patch`): "Custom record selection",
-- "Custom fallback selection" and the thirdperson-recoil half of the same
-- block. The machine code below is his stub, byte for byte; what changed is the
-- surroundings - no menu, it installs on load, every site is checked against
-- the expected bytes before anything is written, and everything is reverted on
-- shutdown.
--
-- What it does in engine terms. The per-player ring is a `lag_ringbuf_t`
-- (stride 0x10940, one per entity index) holding `lag_record_t` entries; the
-- function at the `select` site decides which record the shot is resolved
-- against:
--
--   * the stub reads `is_firing[entindex]` - an array this script fills in
--     `createmove` from the real `m_fLastShotTime` of the target's weapon. The
--     entity index is captured by the `eix` hook, which is why the stub can
--     tell whose record it is looking at;
--   * when the shot is ours and the target is effectively standing still
--     (oldest vs newest: distance <= 8 units, |abs yaw delta| <= 8 degrees) the
--     stub returns the OLDEST record that passes `record_valid` and is not
--     `record_expired`. That is the deepest backtrack the history allows,
--     instead of whatever record the native selection would have taken;
--   * otherwise it falls back to the native path, unchanged;
--   * `fallback` does the same for the second-chance selection path;
--   * `recoil` (animfix) restores the networked thirdperson recoil into the
--     animation state while we are firing, so the target's animation does not
--     get punched by our own shot.
--
-- Revert at any time with `uninstall()`; `events.shutdown` calls it as well.

local ffi = require("ffi")
local bit = require("bit")

local ENABLE_CUSTOM_SELECTION = true -- custom record selection
local ENABLE_CUSTOM_FALLBACK  = true -- custom fallback selection
local ENABLE_ANIMFIX_RECOIL   = true -- thirdperson recoil fix

ffi.cdef [[
    typedef struct { float x, y, z; } vec3_t;
    typedef float matrix3x4_t[3][4];

    typedef struct {
        float anim_time;
        float fade_out_time;
        void* studio_hdr;
        int   dispatched_src;
        int   dispatched_dst;
        int   order;
        int   sequence;
        float prev_cycle;
        float weight;
        float weight_delta_rate;
        float playback_rate;
        float cycle;
        void* owner;
        int   invalidate_physics_bits;
    } anim_layer_t;

    typedef struct {
        matrix3x4_t* matrix_center;
        matrix3x4_t* matrix_left;
        matrix3x4_t* matrix_right;
        matrix3x4_t* matrix_secondary;
        float  pose_parameters[24];
        anim_layer_t anim_layers[13];
        char   pad[184];
    } lag_anim_data_t;

    -- Offsets the stub itself relies on, checked against this layout:
    --   +0x00 origin, +0x68 abs_yaw, +0x84 server_tick, +0xA4 lagcomp_valid,
    --   +0xB0 record_flags, +0x24 simulation_time.
    typedef struct {
        vec3_t origin;
        vec3_t velocity;
        vec3_t abs_velocity;
        float  simulation_time;
        vec3_t mins;
        float  maxs_x;
        float  maxs_y;
        float  aim_yaw_max;
        int    choked_ticks;
        char   pad_44[24];
        float  desync_weight;
        char   pad_60[4];
        float  eye_pitch;
        float  abs_yaw;
        float  body_yaw;
        vec3_t view_offset;
        float  origin_prev_x;
        float  origin_prev_y;
        int    server_tick;
        char   pad_88[12];
        float  lagcomp_simtime;
        float  duck_amount;
        char   pad_9C[4];
        float  maxs_z;
        int    lagcomp_valid;
        char   pad_A8[4];
        int    extrap_cleared;
        int    record_flags;
        char   pad_B4[4];
        lag_anim_data_t anim;
    } lag_record_t;

    typedef struct {
        void*          pad;
        lag_record_t** records;
        int            capacity;
        int            head;
        int            count;
    } lag_ringbuf_t;

    typedef struct {
        void*         BaseAddress;
        void*         AllocationBase;
        unsigned long AllocationProtect;
        unsigned long RegionSize;
        unsigned long State;
        unsigned long Protect;
        unsigned long Type;
    } MEMORY_BASIC_INFORMATION;

    unsigned long VirtualQuery(const void*, MEMORY_BASIC_INFORMATION*, unsigned long);
    void*         VirtualAlloc(void*, unsigned long, unsigned long, unsigned long);
    int           VirtualFree(void*, unsigned long, unsigned long);
    int           VirtualProtect(void*, unsigned long, unsigned long, unsigned long*);
    int           FlushInstructionCache(void*, const void*, unsigned long);
    void*         GetCurrentProcess(void);
]]

local MBI_SZ                 = ffi.sizeof("MEMORY_BASIC_INFORMATION")
local PAGE_EXECUTE_READWRITE = 0x40
local MEM_COMMIT_RESERVE     = 0x3000
local MEM_RELEASE            = 0x8000
local WILD                   = 0x1000

local MAX_ENTITY_INDEX = 64
local RING_STRIDE      = 0x10940
local CAVE_SIZE        = 0x1000

local function VirtualQuery(addr)
    local mbi = ffi.new("MEMORY_BASIC_INFORMATION")
    if ffi.C.VirtualQuery(addr, mbi, MBI_SZ) == 0 then return nil end
    return mbi
end

local function ptr(cdata)
    return tonumber(ffi.cast("uintptr_t", cdata))
end

local function as_ptr(addr)
    return ffi.cast("uint8_t*", ffi.cast("uintptr_t", addr))
end

local function wi32(addr, value)
    local p = as_ptr(addr)
    p[0] = bit.band(value, 0xFF)
    p[1] = bit.band(bit.rshift(value, 8), 0xFF)
    p[2] = bit.band(bit.rshift(value, 16), 0xFF)
    p[3] = bit.band(bit.rshift(value, 24), 0xFF)
end

local function read_u32(addr)
    return tonumber(ffi.cast("uint32_t*", ffi.cast("uintptr_t", addr))[0])
end

local function read_i32(addr)
    return tonumber(ffi.cast("int32_t*", ffi.cast("uintptr_t", addr))[0])
end

local function read_i8(addr)
    return tonumber(ffi.cast("int8_t*", ffi.cast("uintptr_t", addr))[0])
end

local function patch(addr, bytes)
    local p = as_ptr(addr)
    for i, b in ipairs(bytes) do
        p[i - 1] = b
    end
end

local function save(addr, n)
    local p = as_ptr(addr)
    local out = {}
    for i = 0, n - 1 do out[i + 1] = p[i] end
    return out
end

local function matches(addr, pattern)
    local p = as_ptr(addr)
    for i, b in ipairs(pattern) do
        if b ~= WILD and p[i - 1] ~= b then return false end
    end
    return true
end

-- ---------------------------------------------------------------- scanning
local function scan_native(module, pattern_hex, offset)
    local ok, addr = pcall(utils.opcode_scan, module, pattern_hex, offset or 0)
    if ok and addr ~= nil then return addr end
    return nil
end

local function literal_head(pattern)
    local head = {}
    for _, b in ipairs(pattern) do
        if b == WILD then break end
        head[#head + 1] = string.char(b)
    end
    return table.concat(head)
end

local function scan_regions(pattern)
    local head = literal_head(pattern)
    if #head < 4 then return nil end

    local addr = 0x10000
    while addr < 0x7FFF0000 do
        local mbi = VirtualQuery(ffi.cast("void*", addr))
        if mbi == nil then
            addr = addr + 0x10000
        else
            local base_n = tonumber(ffi.cast("uintptr_t", mbi.BaseAddress))
            local size_n = tonumber(mbi.RegionSize)
            local next_addr = base_n + size_n
            local committed = mbi.State == 0x1000
            local executable = bit.band(mbi.Protect, 0xF0) ~= 0
            local guarded = bit.band(mbi.Protect, 0x100) ~= 0

            if committed and executable and not guarded and size_n > #head then
                local blob = ffi.string(ffi.cast("uint8_t*", base_n), size_n)
                local cursor = 1
                while true do
                    local found = string.find(blob, head, cursor, true)
                    if found == nil then break end
                    local candidate = base_n + found - 1
                    if matches(candidate, pattern) then return candidate end
                    cursor = found + 1
                end
            end

            addr = next_addr > addr and next_addr or (addr + 0x10000)
        end
    end

    return nil
end

local function find(pattern, pattern_hex)
    local addr = scan_native("client.dll", pattern_hex, 0)
    if addr == nil then
        addr = scan_native("csgo.exe", pattern_hex, 0)
    end
    if addr == nil then
        addr = scan_regions(pattern)
    end
    return addr
end

-- ---------------------------------------------------------------- patterns
local PATTERNS = {
    -- 89 86 B0 00 00 00 A1 ???? 89 86 AC 00 00 00 - the ring table global
    ring = { 0x89, 0x86, 0xB0, 0x00, 0x00, 0x00, 0xA1, WILD, WILD, WILD, WILD,
             0x89, 0x86, 0xAC, 0x00, 0x00, 0x00 },
    -- record selection entry, 39 bytes get replaced
    select = { 0xF6, 0x81, 0xB0, 0x00, 0x00, 0x00, 0x08,
               0xF3, 0x0F, 0x10, 0x0C, 0x24,
               0x0F, 0x85, WILD, WILD, WILD, WILD,
               0x8B, 0x04, 0x87,
               0x80, 0xB8, 0xA4, 0x00, 0x00, 0x00, 0x00 },
    -- entindex capture site: ... FF 50 28 83 F8 41 (+ 72 26)
    eix = { 0x8D, 0x59, 0x08, 0x8B, 0x41, 0x08, 0x89, 0xD9, 0xFF, 0x50, 0x28,
            0x83, 0xF8, 0x41 },
    -- fallback selection path
    fallback = { 0x8B, 0x0D, WILD, WILD, WILD, WILD,
                 0x8D, 0x87, 0xA4, 0x00, 0x00, 0x00,
                 0xF3, 0x0F, 0x10, 0x87, 0x94, 0x00, 0x00, 0x00 },
    -- record_valid(record*)
    valid = { 0x83, 0x79, 0x10, 0x02, 0x73, 0x03, 0x31, 0xC0, 0xC3, 0x56, 0x8B, 0x41, 0x0C },
    -- record_expired(record*)
    expired = { 0x56, 0xA1, WILD, WILD, WILD, WILD, 0x89, 0xC2, 0xC1, 0xEA, 0x1F, 0x01, 0xC2, 0xD1, 0xFA },
    -- return site of the call whose result is the chosen record
    ret = { 0xFF, 0x74, 0x24, WILD, 0xFF, 0x74, 0x24, WILD, 0xE8, WILD, WILD, WILD, WILD,
            0x89, 0xC6, 0x8B, 0x4C, 0x24, 0x0C, 0x31, 0xE1 },
    -- animfix: movss xmm2,[edx+370h] / movss [eax+180h],xmm2
    recoil = { 0xF3, 0x0F, 0x10, 0x92, 0x70, 0x03, 0x00, 0x00,
               0xF3, 0x0F, 0x11, 0x90, 0x80, 0x01, 0x00, 0x00 },
}

local HEX = {
    ring     = "89 86 B0 00 00 00 A1 ? ? ? ? 89 86 AC 00 00 00",
    select   = "F6 81 B0 00 00 00 08 F3 0F 10 0C 24 0F 85 ? ? ? ? 8B 04 87 80 B8 A4 00 00 00 00",
    eix      = "8D 59 08 8B 41 08 89 D9 FF 50 28 83 F8 41",
    fallback = "8B 0D ? ? ? ? 8D 87 A4 00 00 00 F3 0F 10 87 94 00 00 00",
    valid    = "83 79 10 02 73 03 31 C0 C3 56 8B 41 0C",
    expired  = "56 A1 ? ? ? ? 89 C2 C1 EA 1F 01 C2 D1 FA",
    ret      = "FF 74 24 ? FF 74 24 ? E8 ? ? ? ? 89 C6 8B 4C 24 0C 31 E1",
    recoil   = "F3 0F 10 92 70 03 00 00 F3 0F 11 90 80 01 00 00",
}

-- ---------------------------------------------------------------- cave layout
-- The stub addresses its own data with absolute references, so the offsets
-- inside the allocation are fixed and everything else is computed at runtime:
--   0x000 select stub          (0x16A bytes)
--   0x16A recoil stub          (0x049 bytes)
--   0x26E dword  entindex
--   0x272 eix stub             (0x014 bytes)
--   0x290 fallback stub        (0x116 bytes)
--   0x3B0 float  is_firing[65]
--   0x4B8 float  thirdperson_recoil[65]
local OFF_STUB     = 0x000
local OFF_RECOIL   = 0x16A
local OFF_ENTINDEX = 0x26E
local OFF_EIX      = 0x272
local OFF_FALLBACK = 0x290
local OFF_FIRING   = 0x3B0
local OFF_RECOIL_A = 0x4B8

-- ---------------------------------------------------------------- stub bytes
-- Written out exactly as in viera utils: the comments carry the offsets the
-- relocation `fix()` calls below refer to.
local SELECT_BYTES = {
    -- ===== SAVE REGISTERS =====
    0x56,                                       -- 00: push esi
    0x57,                                       -- 01: push edi
    0x52,                                       -- 02: push edx
    0x51,                                       -- 03: push ecx
    -- [+0]=ecx(head) [+4]=edx(rdata) [+8]=edi(recs) [+C]=esi
    -- [+10]=prev_dist [+18]=ring_saved [+34]=arg_0

    -- ===== GET OLDEST RECORD =====
    0x8B, 0x74, 0x24, 0x18,                    -- 04: mov esi,[esp+18h]  ring_saved
    0x8B, 0x46, 0x0C,                           -- 08: mov eax,[esi+0Ch] head_index
    0x03, 0x46, 0x10,                           -- 0B: add eax,[esi+10h] +count
    0x48,                                       -- 0E: dec eax
    0x8B, 0x72, 0x08,                           -- 0F: mov esi,[edx+8]   capacity
    0x4E,                                       -- 12: dec esi
    0x21, 0xF0,                                 -- 13: and eax,esi        oldest_idx
    0x8B, 0x34, 0x87,                           -- 15: mov esi,[edi+eax*4] oldest→esi

    -- ===== CMD_TICK CHECK =====
    0xA1, 0,0,0,0,                             -- 18: mov eax,[g_cmd_ctx] @19
    0x8B, 0x80, 0x6C, 0x01, 0x00, 0x00,        -- 1D: mov eax,[eax+16Ch]
    0x3B, 0x81, 0x84, 0x00, 0x00, 0x00,        -- 23: cmp eax,[ecx+84h]  head->tick
    0x0F, 0x84, 0x03, 0x01, 0x00, 0x00,        -- 29: je .no_custom(132)

    -- ===== FIRING_SHOT CHECK (g_is_firing[g_entindex]) =====
    0xA1, 0,0,0,0,                              -- 2F: mov eax,[g_entindex] @30
    0xF3, 0x0F, 0x10, 0x04, 0x85, 0,0,0,0,     -- 34: movss xmm0,[eax*4+g_is_firing] @39
    0x0F, 0x57, 0xC9,                           -- 3D: xorps xmm1,xmm1
    0x0F, 0x2E, 0xC1,                           -- 40: ucomiss xmm0,xmm1
    0x0F, 0x87, 0xA4, 0x00, 0x00, 0x00,        -- 43: ja .try_head(ED)
    0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, -- 49: nop*30
    0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90,
    0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90,
    0x90, 0x90, 0x90, 0x90, 0x90, 0x90,        -- 66: end nops

    -- ===== DISTANCE CHECK =====
    0x8B, 0x0C, 0x24,                           -- 67: mov ecx,[esp] .skip_fire
    0xF3, 0x0F, 0x10, 0x01,                    -- 6A: movss xmm0,[ecx]
    0xF3, 0x0F, 0x5C, 0x06,                    -- 6E: subss xmm0,[esi]
    0xF3, 0x0F, 0x59, 0xC0,                    -- 72: mulss xmm0,xmm0
    0xF3, 0x0F, 0x10, 0x49, 0x04,              -- 76: movss xmm1,[ecx+4]
    0xF3, 0x0F, 0x5C, 0x4E, 0x04,              -- 7B: subss xmm1,[esi+4]
    0xF3, 0x0F, 0x59, 0xC9,                    -- 80: mulss xmm1,xmm1
    0xF3, 0x0F, 0x58, 0xC1,                    -- 84: addss xmm0,xmm1
    0xF3, 0x0F, 0x10, 0x49, 0x08,              -- 88: movss xmm1,[ecx+8]
    0xF3, 0x0F, 0x5C, 0x4E, 0x08,              -- 8D: subss xmm1,[esi+8]
    0xF3, 0x0F, 0x59, 0xC9,                    -- 92: mulss xmm1,xmm1
    0xF3, 0x0F, 0x58, 0xC1,                    -- 96: addss xmm0,xmm1
    0xF3, 0x0F, 0x51, 0xC0,                    -- 9A: sqrtss xmm0,xmm0
    0x0F, 0x2E, 0x05, 0,0,0,0,                -- 9E: ucomiss xmm0,[8f] @A1
    0x73, 0x46,                                 -- A5: jae .try_head(ED)

    -- ===== ANGLE CHECK =====
    0xF3, 0x0F, 0x10, 0x41, 0x68,              -- A7: movss xmm0,[ecx+68h] abs_yaw
    0xF3, 0x0F, 0x5C, 0x46, 0x68,              -- AC: subss xmm0,[esi+68h]
    0x0F, 0x2E, 0x05, 0,0,0,0,                -- B1: ucomiss xmm0,[180f] @B4
    0x76, 0x08,                                 -- B8: jbe .not_above(C2)
    0xF3, 0x0F, 0x5C, 0x05, 0,0,0,0,          -- BA: subss xmm0,[360f] @BE
    0xF3, 0x0F, 0x10, 0x0D, 0,0,0,0,          -- C2: movss xmm1,[-180f] @C6
    0x0F, 0x2E, 0xC8,                           -- CA: ucomiss xmm1,xmm0
    0x76, 0x08,                                 -- CD: jbe .not_below(D7)
    0xF3, 0x0F, 0x58, 0x05, 0,0,0,0,          -- CF: addss xmm0,[360f] @D3
    0x0F, 0x57, 0xC9,                           -- D7: xorps xmm1,xmm1
    0xF3, 0x0F, 0x5C, 0xC8,                    -- DA: subss xmm1,xmm0
    0xF3, 0x0F, 0x5F, 0xC1,                    -- DE: maxss xmm0,xmm1
    0x0F, 0x2E, 0x05, 0,0,0,0,                -- E2: ucomiss xmm0,[8f] @E5
    0x77, 0x02,                                 -- E9: ja .try_head(ED)
    0xEB, 0x03,                                 -- EB: jmp .validate(F0)

    -- ===== TRY HEAD =====
    0x8B, 0x34, 0x24,                           -- ED: mov esi,[esp]

    -- ===== VALIDATE =====
    0x8B, 0x4C, 0x24, 0x18,                    -- F0: mov ecx,[esp+18h] ring_saved
    0xB8, 0,0,0,0,                             -- F4: mov eax,fn_valid @F5
    0xFF, 0xD0,                                 -- F9: call eax
    0x84, 0xC0,                                 -- FB: test al,al
    0x74, 0x0F,                                 -- FD: jz .ret_oldest(10E)

    0x8B, 0xCE,                                 -- FF: mov ecx,esi
    0xB8, 0,0,0,0,                             -- 101: mov eax,fn_expired @102
    0xFF, 0xD0,                                 -- 106: call eax
    0x84, 0xC0,                                 -- 108: test al,al
    0x75, 0x02,                                 -- 10A: jnz .ret_oldest(10E)

    0xEB, 0x1C,                                 -- 10C: jmp .finish_return(12A)

    -- ===== RET OLDEST =====
    0x8B, 0x54, 0x24, 0x04,                    -- 10E: mov edx,[esp+4]
    0x8B, 0x7C, 0x24, 0x08,                    -- 112: mov edi,[esp+8]
    0x8B, 0x44, 0x24, 0x18,                    -- 116: mov eax,[esp+18h]
    0x8B, 0x48, 0x0C,                           -- 11A: mov ecx,[eax+Ch]
    0x03, 0x48, 0x10,                           -- 11D: add ecx,[eax+10h]
    0x49,                                       -- 120: dec ecx
    0x8B, 0x42, 0x08,                           -- 121: mov eax,[edx+8]
    0x48,                                       -- 124: dec eax
    0x21, 0xC1,                                 -- 125: and ecx,eax
    0x8B, 0x34, 0x8F,                           -- 127: mov esi,[edi+ecx*4]

    -- ===== FINISH RETURN =====
    0x83, 0xC4, 0x10,                           -- 12A: add esp,10h
    0xE9, 0,0,0,0,                             -- 12D: jmp return @12E

    -- ===== NO CUSTOM (original path) =====
    0x59,                                       -- 132: pop ecx
    0x5A,                                       -- 133: pop edx
    0x5F,                                       -- 134: pop edi
    0x5E,                                       -- 135: pop esi
    0x8B, 0x42, 0x08,                           -- 136: mov eax,[edx+8]
    0x48,                                       -- 139: dec eax
    0x21, 0xD8,                                 -- 13A: and eax,ebx
    0xF3, 0x0F, 0x10, 0x0C, 0x24,              -- 13C: movss xmm1,[esp]
    0x8B, 0x04, 0x87,                           -- 141: mov eax,[edi+eax*4]
    0x80, 0xB8, 0xA4, 0x00, 0x00, 0x00, 0x00,  -- 144: cmp byte[eax+A4h],0
    0x8B, 0x7C, 0x24, 0x08,                    -- 14B: mov edi,[esp+8]
    0x0F, 0x85, 0,0,0,0,                       -- 14F: jnz 527 @151
    0xE9, 0,0,0,0,                             -- 155: jmp 7E2 @156

    -- ===== DATA =====
    0x00, 0x00, 0x00, 0x41,                    -- 15A: 8.0f
    0x00, 0x00, 0x34, 0x43,                    -- 15E: 180.0f
    0x00, 0x00, 0x34, 0xC3,                    -- 162: -180.0f
    0x00, 0x00, 0xB4, 0x43,                    -- 166: 360.0f
    -- 16A: cave3 (animfix thirdperson_recoil patch)
}

local EIX_BYTES = {
    0xA3, 0,0,0,0,                             -- 00: mov [g_entindex],eax
    0x83, 0xF8, 0x41,                           -- 05: cmp eax,41h
    0x72, 0x05,                                 -- 08: jb .ok(0F)
    0xE9, 0,0,0,0,                             -- 0A: jmp rs_eix_site+5 (fall-through)
    0xE9, 0,0,0,0,                             -- 0F: jmp rs_eix_site+5+0x26 (jb target)
}

local FALLBACK_BYTES = {
    0x51,                                       -- 00: push ecx
    0x52,                                       -- 01: push edx
    0x8B, 0xC3,                                 -- 02: mov eax,ebx
    0x8B, 0x55, 0x08,                           -- 04: mov edx,[ebp+8]
    0x4A,                                       -- 07: dec edx
    0x21, 0xD0,                                 -- 08: and eax,edx
    0x8B, 0x55, 0x04,                           -- 0A: mov edx,[ebp+4]
    0x8B, 0x14, 0x82,                           -- 0D: mov edx,[edx+eax*4]
    0x52,                                       -- 10: push edx

    -- ===== FIRING_SHOT CHECK (g_is_firing[g_entindex]) =====
    0xA1, 0,0,0,0,                              -- 11: mov eax,[g_entindex] @12
    0xF3, 0x0F, 0x10, 0x04, 0x85, 0,0,0,0,     -- 16: movss xmm0,[eax*4+g_is_firing] @1B
    0x0F, 0x57, 0xC9,                           -- 1F: xorps xmm1,xmm1
    0x0F, 0x2E, 0xC1,                           -- 22: ucomiss xmm0,xmm1
    0x0F, 0x87, 0x9E, 0x00, 0x00, 0x00,        -- 25: ja .try_head(C9)
    0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, -- 2B: nop*20
    0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90,
    0x90, 0x90, 0x90, 0x90,                     -- 3E: end nops

    0x8B, 0x0C, 0x24,                           -- 3F: mov ecx,[esp]
    0xF3, 0x0F, 0x10, 0x01,                    -- 42: movss xmm0,[ecx]
    0xF3, 0x0F, 0x5C, 0x07,                    -- 46: subss xmm0,[edi]
    0xF3, 0x0F, 0x59, 0xC0,                    -- 4A: mulss xmm0,xmm0
    0xF3, 0x0F, 0x10, 0x49, 0x04,              -- 4E: movss xmm1,[ecx+4]
    0xF3, 0x0F, 0x5C, 0x4F, 0x04,              -- 53: subss xmm1,[edi+4]
    0xF3, 0x0F, 0x59, 0xC9,                    -- 58: mulss xmm1,xmm1
    0xF3, 0x0F, 0x58, 0xC1,                    -- 5C: addss xmm0,xmm1
    0xF3, 0x0F, 0x10, 0x49, 0x08,              -- 60: movss xmm1,[ecx+8]
    0xF3, 0x0F, 0x5C, 0x4F, 0x08,              -- 65: subss xmm1,[edi+8]
    0xF3, 0x0F, 0x59, 0xC9,                    -- 6A: mulss xmm1,xmm1
    0xF3, 0x0F, 0x58, 0xC1,                    -- 6E: addss xmm0,xmm1
    0xF3, 0x0F, 0x51, 0xC0,                    -- 72: sqrtss xmm0,xmm0
    0x0F, 0x2E, 0x05, 0,0,0,0,                -- 76: ucomiss xmm0,[8f] @79
    0x0F, 0x83, 0x46, 0x00, 0x00, 0x00,        -- 7D: jae .try_head(C9)

    0xF3, 0x0F, 0x10, 0x41, 0x68,              -- 83: movss xmm0,[ecx+68h] abs_yaw
    0xF3, 0x0F, 0x5C, 0x47, 0x68,              -- 88: subss xmm0,[edi+68h]
    0x0F, 0x2E, 0x05, 0,0,0,0,                -- 8D: ucomiss xmm0,[180f] @90
    0x76, 0x08,                                 -- 94: jbe .not_above(9E)
    0xF3, 0x0F, 0x5C, 0x05, 0,0,0,0,          -- 96: subss xmm0,[360f] @9A
    0xF3, 0x0F, 0x10, 0x0D, 0,0,0,0,          -- 9E: movss xmm1,[-180f] @A2
    0x0F, 0x2E, 0xC8,                           -- A6: ucomiss xmm1,xmm0
    0x76, 0x08,                                 -- A9: jbe .not_below(B3)
    0xF3, 0x0F, 0x58, 0x05, 0,0,0,0,          -- AB: addss xmm0,[360f] @AF
    0x0F, 0x57, 0xC9,                           -- B3: xorps xmm1,xmm1
    0xF3, 0x0F, 0x5C, 0xC8,                    -- B6: subss xmm1,xmm0
    0xF3, 0x0F, 0x5F, 0xC1,                    -- BA: maxss xmm0,xmm1
    0x0F, 0x2E, 0x05, 0,0,0,0,                -- BE: ucomiss xmm0,[8f] @C1
    0x77, 0x02,                                 -- C5: ja .try_head(C9)
    0xEB, 0x2F,                                 -- C7: jmp .no_custom(F8)

    0x8B, 0xCD,                                 -- C9: mov ecx,ebp
    0xB8, 0,0,0,0,                             -- CB: mov eax,fn_valid @CC
    0xFF, 0xD0,                                 -- D0: call eax
    0x84, 0xC0,                                 -- D2: test al,al
    0x74, 0x17,                                 -- D4: jz .ret_oldest(ED)
    0x8B, 0xCF,                                 -- D6: mov ecx,edi
    0xB8, 0,0,0,0,                             -- D8: mov eax,fn_expired @D9
    0xFF, 0xD0,                                 -- DD: call eax
    0x84, 0xC0,                                 -- DF: test al,al
    0x75, 0x0A,                                 -- E1: jnz .ret_oldest(ED)
    0x8B, 0xF7,                                 -- E3: mov esi,edi
    0x83, 0xC4, 0x0C,                           -- E5: add esp,0Ch
    0xE9, 0,0,0,0,                             -- E8: jmp return @E9

    0x8B, 0x34, 0x24,                           -- ED: mov esi,[esp]
    0x83, 0xC4, 0x0C,                           -- F0: add esp,0Ch
    0xE9, 0,0,0,0,                             -- F3: jmp return @F4

    0x83, 0xC4, 0x0C,                           -- F8: add esp,0Ch
    0x8B, 0x0D, 0,0,0,0,                       -- FB: mov ecx,[g_pdc] @FD
    0xE9, 0,0,0,0,                             -- 101: jmp back @102

    0x00, 0x00, 0x00, 0x41,                    -- 106: 8.0f
    0x00, 0x00, 0x34, 0x43,                    -- 10A: 180.0f
    0x00, 0x00, 0x34, 0xC3,                    -- 10E: -180.0f
    0x00, 0x00, 0xB4, 0x43,                    -- 112: 360.0f
}

local RECOIL_BYTES = {
    -- original: movss xmm2,[edx+370h]; movss [eax+180h],xmm2
    0xF3, 0x0F, 0x10, 0x92, 0x70, 0x03, 0x00, 0x00, -- 00: movss xmm2,[edx+370h]
    0xF3, 0x0F, 0x11, 0x90, 0x80, 0x01, 0x00, 0x00, -- 08: movss [eax+180h],xmm2
    -- check is_firing via g_is_firing[g_entindex]
    0x51,                                             -- 10: push ecx
    0x8B, 0x0D, 0,0,0,0,                             -- 11: mov ecx,[g_entindex] @13
    0xF3, 0x0F, 0x10, 0x14, 0x8D, 0,0,0,0,           -- 17: movss xmm2,[ecx*4+g_is_firing] @1C
    0x0F, 0x57, 0xDB,                                 -- 20: xorps xmm3,xmm3
    0x0F, 0x2E, 0xD3,                                 -- 23: ucomiss xmm2,xmm3
    0x76, 0x1B,                                        -- 26: jbe .skip(43)
    -- load thirdperson_recoil from g_tpr_arr[g_entindex] (ecx still = entindex)
    0xF3, 0x0F, 0x10, 0x14, 0x8D, 0,0,0,0,           -- 28: movss xmm2,[ecx*4+g_tpr_arr] @2D
    -- write to player entity
    0x8B, 0x8E, 0xE0, 0x02, 0x00, 0x00,               -- 31: mov ecx,[esi+2E0h]
    0x85, 0xC9,                                        -- 37: test ecx,ecx
    0x74, 0x08,                                        -- 39: jz .skip(43)
    0xF3, 0x0F, 0x11, 0x91, 0,0,0,0,                  -- 3B: movss [ecx+tpr_offset],xmm2 @3F
    -- .skip:
    0x59,                                              -- 43: pop ecx
    0xE9, 0,0,0,0,                                    -- 44: jmp af_ret @45
}

local function fix32(bytes, offset, value)
    local v = value % 4294967296
    bytes[offset + 1] = v % 256
    bytes[offset + 2] = math.floor(v / 256) % 256
    bytes[offset + 3] = math.floor(v / 65536) % 256
    bytes[offset + 4] = math.floor(v / 16777216) % 256
end

local function copy(list)
    local out = {}
    for i = 1, #list do out[i] = list[i] end
    return out
end

-- ---------------------------------------------------------------- sites
local state = {
    installed = false,
    cave      = nil,
    saved     = {},
    sites     = nil,
    tpr       = nil,
}

local function resolve_sites()
    local ring = find(PATTERNS.ring, HEX.ring)
    local select = find(PATTERNS.select, HEX.select)
    local eix = find(PATTERNS.eix, HEX.eix)
    local fallback = find(PATTERNS.fallback, HEX.fallback)
    local valid = find(PATTERNS.valid, HEX.valid)
    local expired = find(PATTERNS.expired, HEX.expired)
    local ret = find(PATTERNS.ret, HEX.ret)
    local recoil = find(PATTERNS.recoil, HEX.recoil)

    if ring == nil or select == nil or eix == nil or valid == nil
       or expired == nil or ret == nil then
        return nil, string.format(
            "pattern missing (ring=%s select=%s eix=%s valid=%s expired=%s ret=%s)",
            tostring(ring), tostring(select), tostring(eix),
            tostring(valid), tostring(expired), tostring(ret))
    end

    local select_addr = ptr(select)
    local eix_addr = ptr(eix) + 11
    local ret_addr = ptr(ret) + 15

    -- the two relative targets inside the selection function
    local addr_527 = select_addr + 34 + read_i8(select_addr + 33)
    local addr_7E2 = select_addr + 39 + read_i32(select_addr + 35)

    return {
        ring_table = read_u32(ptr(ring) + 7),
        select_site = select_addr,
        select_len = 39,
        eix_site = eix_addr,
        eix_after = eix_addr + 5,
        eix_short = eix_addr + 5 + 0x26,
        cmd_ctx = read_u32(addr_7E2 + 8),
        addr_527 = addr_527,
        addr_7E2 = addr_7E2,
        ret_addr = ret_addr,
        valid = ptr(valid),
        expired = ptr(expired),
        fallback_site = fallback and ptr(fallback) or nil,
        fallback_global = fallback and read_u32(ptr(fallback) + 2) or nil,
        recoil_site = recoil and ptr(recoil) or nil,
    }
end

-- The thirdperson recoil offset is the only thing taken from the game's netvar
-- tables rather than from a pattern. If neither lookup works the recoil stub is
-- skipped, the record selection still installs.
local function recoil_offset()
    local ok, value = pcall(function()
        return utils.get_netvar_offset("DT_CSPlayer", "m_flThirdpersonRecoil")
    end)
    if ok and tonumber(value) ~= nil and tonumber(value) > 0 then
        return tonumber(value)
    end
    ok, value = pcall(function()
        return utils.get_netvar("DT_CSPlayer", "m_flThirdpersonRecoil")
    end)
    if ok and tonumber(value) ~= nil and tonumber(value) > 0 then
        return tonumber(value)
    end
    return nil
end

-- ---------------------------------------------------------------- build
-- Pure: returns the bytes of all four stubs for a given cave base, so the
-- relocation can be checked without allocating anything.
local function build_stubs(sites, cave, tpr)
    local select = copy(SELECT_BYTES)
    local eix = copy(EIX_BYTES)
    local fallback = copy(FALLBACK_BYTES)
    local recoil = copy(RECOIL_BYTES)

    local d_8f = cave + 0x15A
    local d_180 = cave + 0x15E
    local d_n180 = cave + 0x162
    local d_360 = cave + 0x166
    local g_entindex = cave + OFF_ENTINDEX
    local g_is_firing = cave + OFF_FIRING
    local g_tpr = cave + OFF_RECOIL_A

    fix32(select, 0x19,  sites.cmd_ctx)
    fix32(select, 0x30,  g_entindex)
    fix32(select, 0x39,  g_is_firing)
    fix32(select, 0xA1,  d_8f)
    fix32(select, 0xB4,  d_180)
    fix32(select, 0xBE,  d_360)
    fix32(select, 0xC6,  d_n180)
    fix32(select, 0xD3,  d_360)
    fix32(select, 0xE5,  d_8f)
    fix32(select, 0xF5,  sites.valid)
    fix32(select, 0x102, sites.expired)
    fix32(select, 0x12E, sites.ret_addr - (cave + 0x132))
    fix32(select, 0x151, sites.addr_527 - (cave + 0x155))
    fix32(select, 0x156, sites.addr_7E2 - (cave + 0x15A))

    local eix_stub = cave + OFF_EIX
    fix32(eix, 0x01, g_entindex)
    fix32(eix, 0x0B, sites.eix_after - (eix_stub + 0x0F))
    fix32(eix, 0x10, sites.eix_short - (eix_stub + 0x14))

    local cave2 = cave + OFF_FALLBACK
    local d2_8f = cave2 + 0x106
    local d2_180 = cave2 + 0x10A
    local d2_n180 = cave2 + 0x10E
    local d2_360 = cave2 + 0x112

    fix32(fallback, 0x12,  g_entindex)
    fix32(fallback, 0x1B,  g_is_firing)
    fix32(fallback, 0x79,  d2_8f)
    fix32(fallback, 0x90,  d2_180)
    fix32(fallback, 0x9A,  d2_360)
    fix32(fallback, 0xA2,  d2_n180)
    fix32(fallback, 0xAF,  d2_360)
    fix32(fallback, 0xC1,  d2_8f)
    fix32(fallback, 0xCC,  sites.valid)
    fix32(fallback, 0xD9,  sites.expired)
    fix32(fallback, 0xE9,  sites.ret_addr - (cave2 + 0xED))
    fix32(fallback, 0xF4,  sites.ret_addr - (cave2 + 0xF8))
    fix32(fallback, 0xFD,  sites.fallback_global or 0)
    fix32(fallback, 0x102, sites.fallback_site and (sites.fallback_site + 6) - (cave2 + 0x106) or 0)

    local cave3 = cave + OFF_RECOIL
    fix32(recoil, 0x13, g_entindex)
    fix32(recoil, 0x1C, g_is_firing)
    fix32(recoil, 0x2D, g_tpr)
    fix32(recoil, 0x3F, tpr or 0)
    fix32(recoil, 0x45, sites.recoil_site and (sites.recoil_site + 16) - (cave3 + 0x49) or 0)

    return { select = select, eix = eix, fallback = fallback, recoil = recoil }
end

local function jump_bytes(addr, size, target)
    local bytes = { 0xE9 }
    local displacement = (target - (addr + 5)) % 4294967296
    bytes[2] = displacement % 256
    bytes[3] = math.floor(displacement / 256) % 256
    bytes[4] = math.floor(displacement / 65536) % 256
    bytes[5] = math.floor(displacement / 16777216) % 256
    for i = 6, size do bytes[i] = 0x90 end
    return bytes
end

local function write_protected(addr, bytes)
    local old = ffi.new("unsigned long[1]")
    if ffi.C.VirtualProtect(ffi.cast("void*", addr), #bytes,
                            PAGE_EXECUTE_READWRITE, old) == 0 then
        return false
    end
    patch(addr, bytes)
    ffi.C.VirtualProtect(ffi.cast("void*", addr), #bytes, old[0], old)
    ffi.C.FlushInstructionCache(ffi.C.GetCurrentProcess(), ffi.cast("void*", addr), #bytes)
    return true
end

-- ---------------------------------------------------------------- install
local function install()
    if state.installed then return true end

    local sites, err = resolve_sites()
    if sites == nil then
        print("[lagrecord-patch] " .. tostring(err))
        return false
    end

    local tpr = nil
    if ENABLE_ANIMFIX_RECOIL and sites.recoil_site ~= nil then
        tpr = recoil_offset()
        if tpr == nil then
            print("[lagrecord-patch] thirdperson recoil netvar unknown, " ..
                  "the recoil fix stays off")
        end
    end

    local checks = {
        { addr = sites.select_site, bytes = {
            0xF6, 0x81, 0xB0, 0x00, 0x00, 0x00, 0x08,
            0xF3, 0x0F, 0x10, 0x0C, 0x24,
            0x0F, 0x85,
            0x8B, 0x04, 0x87,
            0x80, 0xB8, 0xA4, 0x00, 0x00, 0x00, 0x00,
            0x8B, 0x7C, 0x24, 0x08, 0x75 } },
        { addr = sites.eix_site, bytes = { 0x83, 0xF8, 0x41, 0x72 } },
        { addr = sites.valid, bytes = { 0x83, 0x79, 0x10, 0x02 } },
        { addr = sites.expired, bytes = { 0x56, 0xA1 } },
    }
    if ENABLE_CUSTOM_FALLBACK and sites.fallback_site ~= nil then
        checks[#checks + 1] = { addr = sites.fallback_site, bytes = { 0x8B, 0x0D } }
    end
    if tpr ~= nil then
        checks[#checks + 1] = { addr = sites.recoil_site, bytes = {
            0xF3, 0x0F, 0x10, 0x92, 0x70, 0x03, 0x00, 0x00,
            0xF3, 0x0F, 0x11, 0x90, 0x80, 0x01, 0x00, 0x00 } }
    end
    for _, check in ipairs(checks) do
        local current = save(check.addr, #check.bytes)
        for i = 1, #check.bytes do
            if current[i] ~= check.bytes[i] then
                print(string.format(
                    "[lagrecord-patch] unexpected bytes at 0x%X (byte %d: 0x%02X got, 0x%02X expected)",
                    check.addr + i - 1, i, current[i], check.bytes[i]))
                return false
            end
        end
    end

    local cave = ffi.C.VirtualAlloc(nil, CAVE_SIZE, MEM_COMMIT_RESERVE, PAGE_EXECUTE_READWRITE)
    if cave == nil then
        print("[lagrecord-patch] VirtualAlloc failed")
        return false
    end
    local cave_addr = ptr(cave)

    local stubs = build_stubs(sites, cave_addr, tpr)
    patch(cave_addr + OFF_STUB, stubs.select)
    patch(cave_addr + OFF_EIX, stubs.eix)
    if ENABLE_CUSTOM_FALLBACK and sites.fallback_site ~= nil then
        patch(cave_addr + OFF_FALLBACK, stubs.fallback)
    end
    if tpr ~= nil then
        patch(cave_addr + OFF_RECOIL, stubs.recoil)
    end
    wi32(cave_addr + OFF_ENTINDEX, 0)
    ffi.fill(ffi.cast("void*", cave_addr + OFF_FIRING), 65 * 4, 0)
    ffi.fill(ffi.cast("void*", cave_addr + OFF_RECOIL_A), 65 * 4, 0)

    state.cave = cave
    state.sites = sites
    state.tpr = tpr
    state.saved = {}

    local ok = true
    local steps = {
        { addr = sites.eix_site, size = 5,
          bytes = jump_bytes(sites.eix_site, 5, cave_addr + OFF_EIX) },
        { addr = sites.select_site, size = 39,
          bytes = jump_bytes(sites.select_site, 39, cave_addr + OFF_STUB) },
    }
    if ENABLE_CUSTOM_FALLBACK and sites.fallback_site ~= nil then
        steps[#steps + 1] = { addr = sites.fallback_site, size = 6,
          bytes = jump_bytes(sites.fallback_site, 6, cave_addr + OFF_FALLBACK) }
    end
    if tpr ~= nil then
        steps[#steps + 1] = { addr = sites.recoil_site, size = 16,
          bytes = jump_bytes(sites.recoil_site, 16, cave_addr + OFF_RECOIL) }
    end

    for _, step in ipairs(steps) do
        if step.bytes ~= nil then
            state.saved[#state.saved + 1] = { addr = step.addr, bytes = save(step.addr, step.size) }
            if not write_protected(step.addr, step.bytes) then
                print(string.format("[lagrecord-patch] VirtualProtect failed at 0x%X", step.addr))
                ok = false
                break
            end
        end
    end

    if not ok then
        for i = #state.saved, 1, -1 do
            write_protected(state.saved[i].addr, state.saved[i].bytes)
        end
        ffi.C.VirtualFree(cave, 0, MEM_RELEASE)
        state.cave = nil
        state.saved = {}
        return false
    end

    state.installed = true
    print(string.format(
        "[lagrecord-patch] installed: selection=0x%X fallback=%s recoil=%s",
        sites.select_site,
        (ENABLE_CUSTOM_FALLBACK and sites.fallback_site ~= nil) and "on" or "off",
        tpr ~= nil and "on" or "off"))
    return true
end

local function uninstall()
    if not state.installed then return end

    for i = #state.saved, 1, -1 do
        write_protected(state.saved[i].addr, state.saved[i].bytes)
    end
    state.saved = {}

    if state.cave ~= nil then
        ffi.C.VirtualFree(state.cave, 0, MEM_RELEASE)
        state.cave = nil
    end

    state.installed = false
    state.sites = nil
    print("[lagrecord-patch] restored")
end

-- ---------------------------------------------------------------- runtime fill
-- The stubs read `is_firing` and the real recoil per entity index, so both
-- arrays are refreshed once per command from the record ring and the target's
-- weapon. Anything that cannot be read is left at zero, which makes the stub
-- take the native path for that player.
local function ring_for(index)
    local sites = state.sites
    if sites == nil then return nil end
    if index < 0 or index > MAX_ENTITY_INDEX then return nil end

    local holder = ffi.cast("uint8_t**", sites.ring_table)
    local table_base = holder[0]
    if table_base == nil or table_base == ffi.NULL then return nil end

    local ring = ffi.cast("lag_ringbuf_t*", ffi.cast("uint8_t*", table_base) + index * RING_STRIDE)
    if ring.records == nil or ring.capacity <= 0 or ring.count <= 0 then return nil end
    return ring
end

local function record_at(ring, offset)
    if ring == nil or ring.count <= 0 then return nil end
    if offset < 0 or offset >= ring.count then return nil end
    local slot = bit.band(ring.head + offset, ring.capacity - 1)
    local record = ring.records[slot]
    if record == nil then return nil end
    local mbi = VirtualQuery(record)
    if mbi == nil or mbi.State ~= 0x1000 then return nil end
    if bit.band(mbi.Protect, 0x101) ~= 0 then return nil end
    return record
end

local function last_shot_time(player)
    local ok, value = pcall(function()
        local weapon = player:get_player_weapon()
        if weapon == nil then return 0 end
        local v = weapon.m_fLastShotTime
        if type(v) == "number" then return v end
        return 0
    end)
    if ok and type(value) == "number" then return value end
    return 0
end

local function recoil_value(player)
    local tpr = state.tpr
    if tpr == nil then return 0 end
    local ok, value = pcall(function()
        local base = ffi.cast("uintptr_t", player[0])
        return ffi.cast("float*", base + tpr)[0]
    end)
    if ok and type(value) == "number" then return value end
    return 0
end

local function fill_shot_state()
    if not state.installed or state.cave == nil then return end

    local firing = ffi.cast("float*", ptr(state.cave) + OFF_FIRING)
    local recoil = ffi.cast("float*", ptr(state.cave) + OFF_RECOIL_A)
    ffi.fill(firing, 65 * 4, 0)
    ffi.fill(recoil, 65 * 4, 0)

    local ok, players = pcall(function() return entity.get_players(true) end)
    if not ok or players == nil then return end

    for _, player in ipairs(players) do
        if player ~= nil then
            local alive = false
            pcall(function() alive = player:is_alive() end)
            if alive then
                local index = nil
                pcall(function() index = player:get_index() end)
                if index ~= nil and index >= 0 and index <= MAX_ENTITY_INDEX then
                    local ring = ring_for(index)
                    if ring ~= nil then
                        local newest = record_at(ring, 0)
                        local oldest = ring.count > 1 and record_at(ring, ring.count - 1) or nil
                        if newest ~= nil then
                            local shot = last_shot_time(player)
                            if oldest ~= nil and shot > 0
                               and newest.simulation_time >= shot
                               and shot > oldest.simulation_time then
                                firing[index] = 1.0
                            end
                            recoil[index] = recoil_value(player)
                        end
                    end
                end
            end
        end
    end
end

-- ---------------------------------------------------------------- entry point
if ENABLE_CUSTOM_SELECTION then
    local ok, err = pcall(install)
    if not ok then
        print("[lagrecord-patch] install failed: " .. tostring(err))
    end
end

pcall(function()
    if events.createmove ~= nil and events.createmove.set ~= nil then
        events.createmove:set(fill_shot_state)
    else
        events.createmove(fill_shot_state)
    end
end)

pcall(function()
    events.shutdown(function() uninstall() end, true)
end)

return {
    install     = install,
    uninstall   = uninstall,
    build_stubs = build_stubs,
    sites       = resolve_sites,
    fill        = fill_shot_state,
    ring_for    = ring_for,
    recoil_offset = recoil_offset,
    layout      = {
        stub = OFF_STUB,
        recoil = OFF_RECOIL,
        entindex = OFF_ENTINDEX,
        eix = OFF_EIX,
        fallback = OFF_FALLBACK,
        firing = OFF_FIRING,
        recoil_array = OFF_RECOIL_A,
    },
}
