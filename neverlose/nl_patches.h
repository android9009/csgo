#ifndef NEVERLOSE_NL_PATCHES_H
#define NEVERLOSE_NL_PATCHES_H

// Runtime patches applied to the cheat's own image (mapped at 0x412A0000).
//
//   * defensive timing: "defensive on backtrack" forced on, defensive armed
//     3 ticks earlier and held 3 ticks longer than the native behaviour,
//   * record selection: the native backtrack record choice replaced with the
//     "deepest valid record while the target is not firing" stub ported from
//     viera utils, plus its fallback path,
//   * the two viera record-scan patches: valid records are no longer dropped
//     by the scan, and the break-distance call inside the scan is turned into
//     a constant "not too far" so it stops delaying a selection.
//
// Both are idempotent, validated against the expected bytes before a single
// write, and reverted by revert_nl_patches().
void apply_nl_patches();
void revert_nl_patches();

#endif // NEVERLOSE_NL_PATCHES_H
