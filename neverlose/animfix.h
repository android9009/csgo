#ifndef NEVERLOSE_ANIMFIX_H
#define NEVERLOSE_ANIMFIX_H

// Native replacement for the Lua animating-library starter.
//
// The cheat ships "animating.lua" as a *framework*: it hooks
// CBasePlayer::UpdateClientSideAnimation in client.dll and then waits for a
// script to tell it where each player should be drawn (SetOriginal /
// SetHitboxesPosition). Nothing in the bundle ever calls those, which is why
// loading the library alone does not fix anything.
//
// This module owns the same hook natively. Phase one installs the hook and
// samples the entity struct around every animation update, so the exact
// offsets of the networked origin, the interpolated absolute origin and the
// simulation time can be read off a single game session instead of being
// guessed. Nothing is written into the entity until those offsets are known.
void install_animfix_hook();
void remove_animfix_hook();

#endif // NEVERLOSE_ANIMFIX_H
