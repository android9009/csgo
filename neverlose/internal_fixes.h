#ifndef NEVERLOSE_INTERNAL_FIXES_H
#define NEVERLOSE_INTERNAL_FIXES_H

void fix_mem_dispatcher();
void erase_all_hooks();
void fix_sha256();
void hijack_requestor();
void install_crypto_capture();
void apply_branding_settings();

// Смена названия чита на лету (из таба Patch). <=16 символов.
void fbl_apply_menu_title(const char* title);
void apply_client_patches(void* cl);

// Forces the backtrack record window to a flat 0.200s (+1 tick). Byte-verified:
// on an unknown Neverlose build it does nothing at all.
bool apply_backtrack_window_fix();
void restore_backtrack_window_fix();

#endif // NEVERLOSE_INTERNAL_FIXES_H
