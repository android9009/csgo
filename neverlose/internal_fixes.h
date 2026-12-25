#ifndef NEVERLOSE_INTERNAL_FIXES_H
#define NEVERLOSE_INTERNAL_FIXES_H

void fix_mem_dispatcher();
void erase_all_hooks();
void fix_sha256();
void hijack_requestor();
void install_crypto_capture();
void apply_branding_settings();
void branding_set_menu_state(const bool* state);
bool apply_menu_resize();
void save_menu_layout_if_dirty();
void hide_legitbot_tab();
bool apply_fake_latency_limit();
void apply_client_patches(void* cl);
void apply_materialsystem_patches(void* mat);
void apply_voice_codec_patch();

#endif // NEVERLOSE_INTERNAL_FIXES_H
