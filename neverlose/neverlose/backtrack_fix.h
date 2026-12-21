#ifndef NEVERLOSE_BACKTRACK_FIX_H
#define NEVERLOSE_BACKTRACK_FIX_H

namespace backtrack_fix
{
    // Applies (enabled) or removes (disabled) the Patcher "Backtrack fix"
    // patches. Call only from the game thread. A failed signature check is
    // logged once and retried only after the checkbox is turned off and on.
    void Sync(bool enabled);
}

#endif
