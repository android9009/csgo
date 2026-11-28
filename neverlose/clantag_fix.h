#ifndef NEVERLOSE_CLANTAG_FIX_H
#define NEVERLOSE_CLANTAG_FIX_H

// Custom clantag animation, controlled by FBL_CLANTAG in femboylose_config.h.
//
//   FBL_CLANTAG == nullptr / ""  -> disabled, Neverlose keeps its original
//                                   frames, no thread is started.
//   FBL_CLANTAG == "some text"   -> frames are generated from the text
//                                   (up to 15 chars) and written into NL's
//                                   frame vector at 0x42506C04 .. 0x42506C08.
//
// The frame vector is owned by Neverlose and can be rebuilt when the menu
// reloads, so the enabled path runs a small watchdog thread that re-applies the
// tag when the vector pointer changes.

bool clantag_fix_enabled();

// No-op when disabled.
void install_clantag_fix();
void shutdown_clantag_fix();

// Manual control, usable regardless of FBL_CLANTAG.
bool apply_clantag(const char* tag);  // nullptr/"" restores the original frames
void restore_clantag();

#endif // NEVERLOSE_CLANTAG_FIX_H
