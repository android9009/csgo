#ifndef NEVERLOSE_NL_STUB_BYTES_H
#define NEVERLOSE_NL_STUB_BYTES_H
#include <cstdint>

// Byte builders for the patches applied to the cheat's own image:
//   * record selection / fallback selection / thirdperson recoil (animfix),
//     ported from "viera utils.lua" (block `record_select_patch`),
//   * defensive timing (defensive on backtrack, defensive 3 ticks earlier and
//     held 3 ticks longer).
// Everything here is free of Windows headers so the stubs can be built and
// compared byte for byte against the reference outside the game.
namespace nl_stubs
{
    // ---------------------------------------------------------- record selection
    // One 0x1000 executable allocation, fixed offsets, absolute references:
    //   0x000 select stub          0x16A recoil stub
    //   0x26E entindex dword       0x272 entity index capture
    //   0x290 fallback stub        0x3B0 is_firing[65]
    //   0x4B8 thirdperson recoil[65]
    constexpr uint32_t kSelectOff      = 0x000;
    constexpr uint32_t kRecoilOff      = 0x16A;
    constexpr uint32_t kEntIndexOff    = 0x26E;
    constexpr uint32_t kEixOff         = 0x272;
    constexpr uint32_t kFallbackOff    = 0x290;
    constexpr uint32_t kFiringOff      = 0x3B0;
    constexpr uint32_t kRecoilArrOff   = 0x4B8;
    constexpr uint32_t kRecordCaveSize = 0x1000;

    struct record_sites_t
    {
        uintptr_t cmd_ctx;          // global the selection reads the command from
        uintptr_t valid;            // record_valid
        uintptr_t expired;          // record_expired
        uintptr_t ret_addr;         // where the patched call returns
        uintptr_t addr_527;         // "custom path bails out" target
        uintptr_t addr_7e2;         // native selection continuation
        uintptr_t eix_after;        // entity index site + 5
        uintptr_t eix_short;        // entity index site + 5 + 0x26
        uintptr_t fallback_global;  // global replayed at the fallback site
        uintptr_t fallback_site;    // fallback selection site
        uintptr_t recoil_site;      // animfix recoil site
    };

    void build_select(uint8_t* cave, const record_sites_t& sites);
    void build_eix(uint8_t* cave, const record_sites_t& sites);
    void build_fallback(uint8_t* cave, const record_sites_t& sites);
    void build_recoil(uint8_t* cave, const record_sites_t& sites, uint32_t recoil_offset);

    // ------------------------------------------------------------ defensive timing
    // 0x200 executable allocation:
    //   0x00 stub A (depth compare)  0x20 stub B (arm + reload)
    //   0x40 stub C (hold then clear) 0x70 stub D (forced arm)
    //   0xA0 hold counter (dword)
    constexpr uint32_t kDefCaveSize = 0x200;
    constexpr uint32_t kDefStubA    = 0x00;
    constexpr uint32_t kDefStubB    = 0x20;
    constexpr uint32_t kDefStubC    = 0x40;
    constexpr uint32_t kDefStubD    = 0x70;
    constexpr uint32_t kDefHoldOff  = 0xA0;

    // how many ticks earlier defensive arms and how many ticks longer it is kept
    constexpr uint8_t kEarlyTicks = 3;
    constexpr uint32_t kHoldTicks = 3;

    struct defensive_sites_t
    {
        uintptr_t epilogue;     // after the depth comparison
        uintptr_t arm;          // native "arm defensive" entry
        uintptr_t after_clear;  // after the native clear
        uintptr_t after_gate;   // after the "defensive on backtrack" gate
    };

    void build_defensive(uint8_t* cave, uint32_t threshold, const defensive_sites_t& sites);

    // 0 = stub A, 1 = stub B, 2 = stub C, 3 = stub D
    uintptr_t defensive_entry(uintptr_t cave, uint32_t stub);
} // namespace nl_stubs

#endif // NEVERLOSE_NL_STUB_BYTES_H
