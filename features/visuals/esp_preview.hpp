#pragma once
#include <string>

// ESP menu preview: a real merged player model rendered into a render
// target (Fatality entity_rendering port), with the visible chams and the
// ESP elements drawn on top of it in the menu.

struct c_mdl
{
	std::byte pad_0[0x3C];
	unsigned short model_handle; // 0x003C
	std::byte pad_1[0x8]; // 0x003E
	unsigned char color[4]; // 0x0046
	std::byte pad_2[0x2]; // 0x004A
	int skin; // 0x004C
	int body; // 0x0050
	int sequence; // 0x0054
	int lod; // 0x0058
	float playback_rate; // 0x005C
	float time; // 0x0060
	float current_anim_end_time; // 0x0064
	float flex_controls[96 * 4]; // 0x0068
	vec3_t view_target; // 0x0668
	bool world_space_view_target; // 0x0674
	bool use_sequence_playback_fps; // 0x0675
	std::byte pad_3[0x2]; // 0x0676
	void* proxy_data; // 0x0678
	float time_basis_adjustment; // 0x067C
};

class c_render_to_rt_helper_object
{
public:
	virtual void draw(const matrix3x4_t& mat_root_to_world) = 0;
	virtual bool bounding_sphere(vec3_t& center, float& radius) = 0;
	virtual void* get_env_cubemap() = 0;
};

class c_merged_mdl : public c_render_to_rt_helper_object
{
public:
	virtual ~c_merged_mdl() {}
	virtual void set_mdl(unsigned short handle, void* custom_material_owner = nullptr, void* proxy_data = nullptr) = 0;
	virtual void set_mdl(const char* path, void* custom_material_owner = nullptr, void* proxy_data = nullptr) = 0;

	void set_sequence(const int new_sequence, const bool use_sequence_playback_fps)
	{
		root_mdl.sequence = new_sequence;
		root_mdl.use_sequence_playback_fps = use_sequence_playback_fps;
		root_mdl.time_basis_adjustment = root_mdl.time;
	}

	c_mdl root_mdl; // 0x0000
};

struct c_texture_handle
{
	std::byte pad_0[0xC];
	void* raw_texture; // LPDIRECT3DTEXTURE9
};

class c_texture
{
public:
	std::byte pad_0[0x50];
	c_texture_handle** texture_handles; // 0x0050

	VFUNC(get_actual_width(), int(__thiscall*)(decltype(this)), 3);
	VFUNC(get_actual_height(), int(__thiscall*)(decltype(this)), 4);
};

struct c_view_setup_full
{
	int x, x_old;
	int y, y_old;
	int width, width_old;
	int height, height_old;
	bool ortho;
	float ortho_left;
	float ortho_top;
	float ortho_right;
	float ortho_bottom;
	bool custom_view_matrix;
	matrix3x4_t mat_custom_view_matrix;
	char pad_0[0x48];
	float fov;
	float fov_viewmodel;
	vec3_t origin;
	vec3_t angles;
	float z_near;
	float z_far;
	float z_near_viewmodel;
	float z_far_viewmodel;
	float aspect_ratio;
	float near_blur_depth;
	float near_focus_depth;
	float far_focus_depth;
	float far_blur_depth;
	float near_blur_radius;
	float far_blur_radius;
	int dof_quality;
	int motion_blur_mode;
	float shutter_time;
	vec3_t shutter_open_position;
	vec3_t shutter_open_angles;
	vec3_t shutter_close_position;
	vec3_t shutter_close_angles;
	float off_center_top;
	float off_center_bottom;
	float off_center_left;
	float off_center_right;
	bool off_center : 1;
	bool render_to_subrect : 1;
	bool do_bloom_and_tone_mapping : 1;
	bool do_depth_of_field : 1;
	bool hdr_target : 1;
	bool draw_world_normal : 1;
	bool cull_front_faces : 1;
	bool cache_full_scene_state : 1;
	bool csm_view : 1;
};

class c_esp_preview
{
public:
	// rendered from FrameStageNotify FRAME_RENDER_END; consumes `target`
	void paint();

	// menu side: draws the preview texture + ESP overlay; sets `target`
	void draw_menu_preview(int preview_target);

	// called from the DrawModelExecute hook while player_render is set:
	// captures the merged model bones for the skeleton element
	void capture_bones(const draw_model_state_t& state, const matrix3x4_t* bone_to_world);

	void* get_raw_texture();

	// written by the menu before the next paint, consumed by paint()
	// -1 = hidden, 0 = enemy preview, 1 = teammates preview
	int target = -1;

	// target of the paint currently in progress (read by the DME hook)
	int paint_target = -1;

	bool player_render = false;
	bool is_setup = false;

	// diagnostics shown in the menu while the preview is offline
	// stage: 1=interfaces, 2=patterns, 3=render target, 4=alloc, 5=ok, 6=disabled after fault
	int dbg_stage = 0;
	unsigned dbg_ifaces = 0; // bit1 material, 2 memalloc, 4 model_cache, 8 global_vars, 16 render_view, 32 studio_render, 64 model_render
	std::uintptr_t dbg_create_rva = 0;
	std::uintptr_t dbg_setmerged_rva = 0;
	std::uintptr_t dbg_setupbones_rva = 0;

	// main chams material applied by draw_preview_model (restored after
	// the weapon attachments pass in the DME hook)
	i_material* active_override = nullptr;

private:
	c_texture* preview_texture = nullptr;
	void* cubemap_texture = nullptr;
	c_merged_mdl* preview_model = nullptr;
	studiohdr_t* preview_root_hdr = nullptr;

	c_view_setup_full view_setup{};
	float world_to_projection[4][4]{};

	matrix3x4_t preview_matrix[128]{};
	bool bones_captured = false;

	std::string current_model_path{};

	bool resolved = false;
	bool patterns_ok = false;
	bool disabled = false; // SEH fault in model code: never retry
	void* fn_create_model = nullptr;
	void* fn_set_merged_mdl = nullptr;
	void* fn_setup_bones = nullptr;
	bool* disable_rt_allocation = nullptr;

	bool resolve_functions();
	bool world_to_screen_rt(const vec3_t& in, vec3_t& out) const;
};

#ifdef _DEBUG
inline auto ESP_PREVIEW = std::make_unique<c_esp_preview>();
#else
CREATE_DUMMY_PTR(c_esp_preview);
DECLARE_XORED_PTR(c_esp_preview, GET_XOR_KEYUI32);

#define ESP_PREVIEW XORED_PTR(c_esp_preview)
#endif
