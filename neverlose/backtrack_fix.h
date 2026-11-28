#ifndef NEVERLOSE_BACKTRACK_FIX_H
#define NEVERLOSE_BACKTRACK_FIX_H

// Backtrack window fix.
//
// Neverlose builds its backtrack record window as
//
//     window = 0.200000003f - interval_per_tick
//
// by subtracting one tick *before* the record builder runs. NOPing both
// subtracts leaves the window at a flat 0.200000003, which is one extra tick
// of usable backtrack (~15.6 ms at 64 tick, ~7.8 ms at 128 tick).
//
//   site 0x414B430F   F3 0F 5C C8        subss xmm1, xmm0
//   site 0x414B43B3   F3 0F 5C 50 20     subss xmm2, [eax+20]
//
// Both sites are byte-verified before anything is written: if the mapped
// Neverlose build does not match, the patch silently does nothing instead of
// corrupting code.

bool apply_backtrack_window_fix();
void restore_backtrack_window_fix();
bool backtrack_window_fix_applied();

#endif // NEVERLOSE_BACKTRACK_FIX_H
