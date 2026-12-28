-- [[nl-defensive-timing v1]]
--
-- Defensive on backtrack + early defensive activation, both shifted by 3 ticks:
--
--   * the "defensive on backtrack" gate is forced, so every backtracked shot
--     arms defensive mode (same byte-level idea as "Defensive on backtrack" in
--     viera utils, which re-uses the native arm site),
--   * the backtrack-depth threshold that decides when defensive arms is
--     compared 3 ticks lower, i.e. defensive turns on three ticks earlier than
--     native would,
--   * the arm flag (+0x1A) is no longer cleared on the first tick the shoot
--     path runs without a live shot: it is held for three more ticks and only
--     then released.
--
-- Everything is derived from patterns in the loaded image, nothing is
-- hardcoded by address:
--
--   gate   80 3D ? ? ? ? 00 0F 84 ? ? ? ? 83 3D ? ? ? ? 00 0F 8E ? ? ? ? B3 01
--   depth  4F 3B 3D ? ? ? ? 0F 8F ? ? ? ? 8B 45        (dec edi / cmp / jg)
--   arm    C6 46 1A 01 E9 ? ? ? ?                      (mov [esi+0x1A],1 / jmp)
--   clear  8B 46 0C C6 40 1A 00 8B 46 40 8B 40 04 80 BE 86 00 00 00
--
-- The threshold global is read out of the depth site (+2), the hold counter
-- lives in the same code cave as the stubs.

local ffi = require("ffi")
local bit = require("bit")

local EARLY_TICKS = 3 -- activate defensive this many ticks earlier
local HOLD_TICKS  = 3 -- hold it this many ticks longer

-- ------------------------------------------------------------------ winapi
ffi.cdef [[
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
    void*         GetCurrentProcess();
]]

local MBI_SZ                 = ffi.sizeof("MEMORY_BASIC_INFORMATION")
local PAGE_EXECUTE_READWRITE = 0x40
local MEM_COMMIT_RESERVE     = 0x3000
local MEM_RELEASE            = 0x8000
local WILD                   = 0x1000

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

-- ------------------------------------------------------------------ scanning
-- Fast path: the loader's own pattern scanner. Slow path: walk the committed
-- executable regions once and verify candidates found through string.find on
-- the literal head of the pattern, so no per-byte Lua loop over 50 MB.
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

-- ------------------------------------------------------------------ stubs
-- Layout of the code cave (offsets are fixed, the references are computed from
-- the addresses at runtime):
--   0x00  stub A - depth compare, activated EARLY_TICKS ticks earlier
--   0x20  stub B - arm the flag and reload the hold counter
--   0x40  stub C - hold the flag HOLD_TICKS ticks longer before clearing it
--   0x70  stub D - defensive on backtrack, forced arm
--   0xA0  hold counter
local CAVE_SIZE  = 0x200
local HOLD_OFF   = 0xA0
local A_OFF      = 0x00
local B_OFF      = 0x20
local C_OFF      = 0x40
local D_OFF      = 0x70

local function build_cave(cave_base, threshold, hold_addr, targets)
    local code = {}
    local function u8(off, ...)
        local bytes = { ... }
        for i = 1, #bytes do code[off + i - 1] = bit.band(bytes[i], 0xFF) end
    end
    local function u32(off, value)
        u8(off, value % 256, math.floor(value / 256) % 256,
           math.floor(value / 65536) % 256, math.floor(value / 16777216) % 256)
    end
    local function rel8(next_addr, target)
        return bit.band(target - next_addr, 0xFF)
    end
    local function rel32(next_addr, target)
        return (target - next_addr) % 4294967296
    end

    local A = cave_base + A_OFF
    local B = cave_base + B_OFF
    local C = cave_base + C_OFF
    local D = cave_base + D_OFF

    -- stub A: cmp edi, (threshold - EARLY_TICKS)
    u8(0x00, 0xA1); u32(0x01, threshold)              -- mov eax, [threshold]
    u8(0x05, 0x85, 0xC0)                              -- test eax, eax
    u8(0x07, 0x7E, rel8(A + 0x09, A + 0x15))          -- jle arm   (threshold <= 0)
    u8(0x09, 0x83, 0xE8, EARLY_TICKS)                 -- sub eax, EARLY_TICKS
    u8(0x0C, 0x3B, 0xF8)                              -- cmp edi, eax
    u8(0x0E, 0x7F, rel8(A + 0x10, A + 0x15))          -- jg arm
    u8(0x10, 0xE9); u32(0x11, rel32(A + 0x15, targets.epilogue))
    u8(0x15, 0xE9); u32(0x16, rel32(A + 0x1A, targets.arm))

    -- stub B: arm + reload the hold counter
    u8(0x20, 0xC6, 0x46, 0x1A, 0x01)                  -- mov byte [esi+0x1A], 1
    u8(0x24, 0xC7, 0x05); u32(0x26, hold_addr)        -- mov dword [hold], HOLD
    u32(0x2A, HOLD_TICKS)
    u8(0x2E, 0xE9); u32(0x2F, rel32(B + 0x13, targets.epilogue))

    -- stub C: hold the flag, clear it only once the counter runs out
    u8(0x40, 0x8B, 0x46, 0x0C)                        -- mov eax, [esi+0x0C]
    u8(0x43, 0xFF, 0x0D); u32(0x45, hold_addr)        -- dec dword [hold]
    u8(0x49, 0x7F, rel8(C + 0x0B, C + 0x1E))          -- jg done
    u8(0x4B, 0xC6, 0x40, 0x1A, 0x00)                  -- mov byte [eax+0x1A], 0
    u8(0x4F, 0xC7, 0x05); u32(0x51, hold_addr)        -- mov dword [hold], HOLD
    u32(0x55, HOLD_TICKS)
    u8(0x59, 0xE9); u32(0x5A, rel32(C + 0x1E, targets.after_clear))
    u8(0x5E, 0xE9); u32(0x5F, rel32(C + 0x23, targets.after_clear))

    -- stub D: defensive on backtrack - arm no matter what the gate said
    u8(0x70, 0xC6, 0x46, 0x1A, 0x01)                  -- mov byte [esi+0x1A], 1
    u8(0x74, 0xC7, 0x05); u32(0x76, hold_addr)        -- mov dword [hold], HOLD
    u32(0x7A, HOLD_TICKS)
    u8(0x7E, 0xE9); u32(0x7F, rel32(D + 0x13, targets.after_gate))

    return code
end

-- ------------------------------------------------------------------ install
-- E9 rel32 filled up with NOPs: the jump always covers a whole instruction
-- block, so nothing half-decoded is ever left behind.
local function make_jump(addr, size, target)
    local bytes = { 0xE9 }
    local displacement = (target - (addr + 5)) % 4294967296
    bytes[2] = displacement % 256
    bytes[3] = math.floor(displacement / 256) % 256
    bytes[4] = math.floor(displacement / 65536) % 256
    bytes[5] = math.floor(displacement / 16777216) % 256
    for i = 6, size do bytes[i] = 0x90 end
    return bytes
end

local PATTERNS = {
    gate  = { 0x80, 0x3D, WILD, WILD, WILD, WILD, 0x00,
              0x0F, 0x84, WILD, WILD, WILD, WILD,
              0x83, 0x3D, WILD, WILD, WILD, WILD, 0x00,
              0x0F, 0x8E, WILD, WILD, WILD, WILD, 0xB3, 0x01 },
    depth = { 0x4F, 0x3B, 0x3D, WILD, WILD, WILD, WILD,
              0x0F, 0x8F, WILD, WILD, WILD, WILD, 0x8B, 0x45 },
    arm   = { 0xC6, 0x46, 0x1A, 0x01, 0xE9, WILD, WILD, WILD, WILD },
    clear = { 0x8B, 0x46, 0x0C, 0xC6, 0x40, 0x1A, 0x00,
              0x8B, 0x46, 0x40, 0x8B, 0x40, 0x04,
              0x80, 0xBE, 0x86, 0x00, 0x00, 0x00, 0x00 },
}

local HEX = {
    gate  = "80 3D ? ? ? ? 00 0F 84 ? ? ? ? 83 3D ? ? ? ? 00 0F 8E ? ? ? ? B3 01",
    depth = "4F 3B 3D ? ? ? ? 0F 8F ? ? ? ? 8B 45",
    arm   = "C6 46 1A 01 E9 ? ? ? ?",
    clear = "8B 46 0C C6 40 1A 00 8B 46 40 8B 40 04 80 BE 86 00 00 00 00",
}

local state = {
    installed = false,
    cave      = nil,
    saved     = {},
}

local function resolve_sites()
    local gate = find(PATTERNS.gate, HEX.gate)
    local depth = find(PATTERNS.depth, HEX.depth)
    local arm = find(PATTERNS.arm, HEX.arm)
    local clear = find(PATTERNS.clear, HEX.clear)
    if gate == nil or depth == nil or arm == nil or clear == nil then
        return nil, string.format("pattern missing (gate=%s depth=%s arm=%s clear=%s)",
            tostring(gate), tostring(depth), tostring(arm), tostring(clear))
    end

    local gate_addr = ptr(gate)
    local depth_addr = ptr(depth)
    local arm_addr = ptr(arm)
    local clear_addr = ptr(clear)

    return {
        -- 0F 84 rel32: the taken branch is "gate global == 0 -> arm"
        gate_je      = gate_addr + 7,
        gate_disp    = gate_addr + 9,
        gate_after   = gate_addr + 13,  -- 0x4148EE62
        depth_block  = depth_addr,      -- 0x4148EF1D, 13 bytes: dec/cmp/jg
        depth_end    = depth_addr + 13, -- 0x4148EF2A
        threshold    = read_u32(depth_addr + 2),
        arm_site     = arm_addr,        -- 0x4148ED22, 9 bytes: mov + jmp
        clear_site   = clear_addr,      -- 0x414A8498, 7 bytes: mov eax/mov byte
        clear_after  = clear_addr + 7,  -- 0x414A849F
    }
end

local function install()
    if state.installed then return true end

    local sites, err = resolve_sites()
    if sites == nil then
        print("[defensive-timing] " .. tostring(err))
        return false
    end
    local expected = {
        { addr = sites.depth_block, bytes = { 0x4F, 0x3B, 0x3D } },
        { addr = sites.depth_block + 7, bytes = { 0x0F, 0x8F } },
        { addr = sites.arm_site, bytes = { 0xC6, 0x46, 0x1A, 0x01, 0xE9 } },
        { addr = sites.clear_site, bytes = { 0x8B, 0x46, 0x0C, 0xC6, 0x40, 0x1A, 0x00 } },
        { addr = sites.gate_je, bytes = { 0x0F, 0x84 } },
    }
    for _, check in ipairs(expected) do
        local current = save(check.addr, #check.bytes)
        for i = 1, #check.bytes do
            if current[i] ~= check.bytes[i] then
                print(string.format(
                    "[defensive-timing] unexpected bytes at 0x%X (byte %d: 0x%02X), " ..
                    "the script or another patch already changed it",
                    check.addr, i, current[i]))
                return false
            end
        end
    end

    local cave = ffi.C.VirtualAlloc(nil, CAVE_SIZE, MEM_COMMIT_RESERVE, PAGE_EXECUTE_READWRITE)
    if cave == nil then
        print("[defensive-timing] VirtualAlloc failed")
        return false
    end

    local cave_base = ptr(ffi.cast("uint8_t*", cave))
    local code = build_cave(cave_base, sites.threshold, cave_base + HOLD_OFF, {
        epilogue       = sites.depth_end,
        arm            = sites.arm_site,
        after_clear    = sites.clear_after,
        after_gate     = sites.gate_after,
    })

    local cave_bytes = ffi.cast("uint8_t*", cave)
    for offset, value in pairs(code) do
        cave_bytes[offset] = value
    end
    ffi.C.FlushInstructionCache(ffi.C.GetCurrentProcess(), cave, CAVE_SIZE)

    -- patch sites: validate the original bytes first, then rewrite them
    local entry_a = cave_base + A_OFF
    local entry_b = cave_base + B_OFF
    local entry_c = cave_base + C_OFF
    local entry_d = cave_base + D_OFF

    local plan = {
        { addr = sites.depth_block, size = 13, bytes = make_jump(sites.depth_block, 13, entry_a) },
        { addr = sites.arm_site,    size =  9, bytes = make_jump(sites.arm_site, 9, entry_b) },
        { addr = sites.clear_site,  size =  7, bytes = make_jump(sites.clear_site, 7, entry_c) },
    }

    for _, step in ipairs(plan) do
        local old = ffi.new("unsigned long[1]")
        if ffi.C.VirtualProtect(ffi.cast("void*", step.addr), step.size,
                                PAGE_EXECUTE_READWRITE, old) == 0 then
            print("[defensive-timing] VirtualProtect failed")
            ffi.C.VirtualFree(cave, 0, MEM_RELEASE)
            return false
        end
        state.saved[#state.saved + 1] = { addr = step.addr, bytes = save(step.addr, step.size) }
        patch(step.addr, step.bytes)
        ffi.C.VirtualProtect(ffi.cast("void*", step.addr), step.size, old[0], old)
        ffi.C.FlushInstructionCache(ffi.C.GetCurrentProcess(),
                                    ffi.cast("void*", step.addr), step.size)
    end

    -- defensive on backtrack: redirect the taken branch of the gate je to stub D
    do
        local old = ffi.new("unsigned long[1]")
        local je_addr = sites.gate_je
        if ffi.C.VirtualProtect(ffi.cast("void*", je_addr), 6,
                                PAGE_EXECUTE_READWRITE, old) == 0 then
            print("[defensive-timing] VirtualProtect failed on the gate")
        else
            state.saved[#state.saved + 1] = { addr = sites.gate_disp, bytes = save(sites.gate_disp, 4) }
            local displacement = (entry_d - sites.gate_after) % 4294967296
            wi32(ffi.cast("uint8_t*", sites.gate_disp), displacement)
            ffi.C.VirtualProtect(ffi.cast("void*", je_addr), 6, old[0], old)
            ffi.C.FlushInstructionCache(ffi.C.GetCurrentProcess(),
                                        ffi.cast("void*", je_addr), 6)
        end
    end

    state.cave = cave
    state.installed = true
    print(string.format(
        "[defensive-timing] installed: defensive %d tick(s) earlier, held %d tick(s) longer, " ..
        "defensive on backtrack forced (threshold=0x%X)",
        EARLY_TICKS, HOLD_TICKS, sites.threshold))
    return true
end

local function uninstall()
    if not state.installed then return end

    for i = #state.saved, 1, -1 do
        local step = state.saved[i]
        local old = ffi.new("unsigned long[1]")
        if ffi.C.VirtualProtect(ffi.cast("void*", step.addr), #step.bytes,
                                PAGE_EXECUTE_READWRITE, old) ~= 0 then
            patch(step.addr, step.bytes)
            ffi.C.VirtualProtect(ffi.cast("void*", step.addr), #step.bytes, old[0], old)
            ffi.C.FlushInstructionCache(ffi.C.GetCurrentProcess(),
                                        ffi.cast("void*", step.addr), #step.bytes)
        end
    end
    state.saved = {}

    if state.cave ~= nil then
        ffi.C.VirtualFree(state.cave, 0, MEM_RELEASE)
        state.cave = nil
    end

    state.installed = false
    print("[defensive-timing] restored")
end

local ok, err = pcall(install)
if not ok then
    print("[defensive-timing] install failed: " .. tostring(err))
end

pcall(function()
    events.shutdown(function() uninstall() end, true)
end)

return {
    install     = install,
    uninstall   = uninstall,
    build_cave  = build_cave,
    make_jump   = make_jump,
    sites       = resolve_sites,
    early_ticks = EARLY_TICKS,
    hold_ticks  = HOLD_TICKS,
}
