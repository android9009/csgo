#ifndef NEVERLOSE_INTERNAL_FIXES_H
#define NEVERLOSE_INTERNAL_FIXES_H

void fix_mem_dispatcher();
void erase_all_hooks();
void fix_sha256();
void hijack_requestor();
void install_crypto_capture();
void apply_branding_settings();
void apply_client_patches(void* cl);

#endif // NEVERLOSE_INTERNAL_FIXES_H
