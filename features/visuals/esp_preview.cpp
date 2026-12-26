#include "globals.hpp"
#include "esp_preview.hpp"
#include "chams.hpp"
#include "skins.hpp"

namespace
{
	using create_mdl_fn = void(__thiscall*)(void*);
	using set_merged_mdl_fn = void(__thiscall*)(void*, const char*, void*, void*, bool);
	using setup_bones_fn = void(__thiscall*)(void*);

	// client.dll RVAs of the C_MergedMDL helpers, recovered from the Fatality
	// source (offsets::X ^ randomized_hash::X ^ runtime_basis). The create
	// entry is additionally located with a pattern scan at runtime and the
	// found RVA must match before the other two are trusted, so a game
	// update simply disables the preview instead of calling wrong code.
	constexpr std::uintptr_t client_rva_mdl_create = 0x9AAE50;
	constexpr std::uintptr_t client_rva_set_merged_mdl = 0x9AB930;
	constexpr std::uintptr_t client_rva_setup_bones_attachment = 0x9AB380;
	constexpr std::uintptr_t client_rva_disable_rt_allocation = 0x9EC;

	constexpr int rt_width = 235;
	constexpr int rt_height = 370;

	constexpr float light_col1[6][4] = {
		{ 0.68f, 1.53f, 1.7f, 1.f },
		{ 0.68f, 1.53f, 1.7f, 1.f },
		{ 0.68f, 1.53f, 1.7f, 1.f },
		{ 0.68f, 1.53f, 1.7f, 1.f },
		{ 0.68f, 1.53f, 1.7f, 1.f },
		{ 0.68f, 1.53f, 1.7f, 1.f },
	};

	constexpr float light_col2[6][4] = {
		{ 0.68f, 0.68f, 0.68f, 3.7f },
		{ 0.68f, 0.68f, 0.68f, 3.7f },
		{ 0.68f, 0.68f, 0.68f, 3.7f },
		{ 0.68f, 0.68f, 0.68f, 3.7f },
		{ 0.68f, 0.68f, 0.68f, 3.7f },
		{ 0.68f, 0.68f, 0.68f, 3.7f },
	};
}

bool c_esp_preview::resolve_functions()
{
	if (resolved)
		return patterns_ok;

	resolved = true;

	const auto client_base = reinterpret_cast<std::uintptr_t>(HACKS->modules.client);
	if (!client_base)
		return false;

	const auto found = memory::get_pattern(HACKS->modules.client, CXOR("53 8B D9 56 57 8D 4B 04 C7 03 ? ? ? ? E8 ? ? ? ? 6A"));
	if (!found.pointer || found.pointer - client_base != client_rva_mdl_create)
		return false;

	fn_create_model = reinterpret_cast<void*>(found.pointer);
	fn_set_merged_mdl = reinterpret_cast<void*>(client_base + client_rva_set_merged_mdl);
	fn_setup_bones = reinterpret_cast<void*>(client_base + client_rva_setup_bones_attachment);
	disable_rt_allocation = reinterpret_cast<bool*>(client_base + client_rva_disable_rt_allocation);

	patterns_ok = true;
	return true;
}

void c_esp_preview::paint()
{
	paint_target = target;
	target = -1; // consumed; the menu re-sets it every frame

	if (paint_target < 0 || !g_cfg.misc.menu)
		return;

	if (!HACKS->material_system || !HACKS->memalloc || !HACKS->model_cache || !HACKS->global_vars)
		return;

	if (!resolve_functions())
		return;

	auto* material_system = HACKS->material_system;

	if (!preview_texture)
	{
		const bool old_begin = *disable_rt_allocation;
		*disable_rt_allocation = false;
		material_system->begin_render_target_allocation();
		*disable_rt_allocation = old_begin;

		// RT_SIZE_NO_CHANGE | shared depth | clampS|clampT | HDR
		preview_texture = reinterpret_cast<c_texture*>(material_system->create_named_render_target_texture_ex(
			CXOR("airflow_esp_preview"), rt_width, rt_height, 0, material_system->get_back_buffer_format(), 0, 0x4 | 0x8, 0x1));

		const bool old_end = *disable_rt_allocation;
		*disable_rt_allocation = false;
		material_system->end_render_target_allocation();
		*disable_rt_allocation = old_end;

		material_system->finish_render_target_allocation();

		if (!preview_texture)
			return;
	}

	if (!cubemap_texture)
		cubemap_texture = material_system->find_texture(CXOR("editor/cubemap.hdr"), CXOR("CubeMap textures"));

	// agent of the previewed side: enemies for the enemy preview, own team
	// for the teammates preview (Fatality picks the configured skinchanger
	// model; we additionally mirror it per preview target)
	auto model_path_for_target = [&]()
	{
		auto team = 3; // CT by default
		if (HACKS->local)
		{
			const auto local_team = HACKS->local->team();
			if (paint_target == 0)
				team = local_team == 2 ? 3 : 2;
			else if (local_team == 2 || local_team == 3)
				team = local_team;
		}

		const auto cfg_index = team == 2 ? g_cfg.skins.model_t : g_cfg.skins.model_ct;
		auto path = skin_changer::agent_model_path(cfg_index);
		if (!path.empty())
			return path;

		return std::string(team == 2
			? CXOR("models/player/custom_player/legacy/tm_phoenix_variantd.mdl")
			: CXOR("models/player/custom_player/legacy/ctm_fbi_variantb.mdl"));
	};

	const auto path = model_path_for_target();

	if (preview_model && current_model_path != path)
	{
		HACKS->memalloc->free(preview_model);
		preview_model = nullptr;
		preview_root_hdr = nullptr;
		bones_captured = false;
	}

	if (!preview_model)
	{
		preview_model = reinterpret_cast<c_merged_mdl*>(HACKS->memalloc->alloc(0x75C));
		if (!preview_model)
			return;

		reinterpret_cast<create_mdl_fn>(fn_create_model)(preview_model);

		preview_model->set_mdl(CXOR("models/player/custom_player/uiplayer/animset_uiplayer.mdl"));
		reinterpret_cast<set_merged_mdl_fn>(fn_set_merged_mdl)(preview_model, path.c_str(), nullptr, nullptr, false);
		reinterpret_cast<set_merged_mdl_fn>(fn_set_merged_mdl)(preview_model, CXOR("models/weapons/w_snip_ssg08.mdl"), nullptr, nullptr, false);

		preview_model->set_sequence(113, false);
		reinterpret_cast<setup_bones_fn>(fn_setup_bones)(preview_model);

		preview_model->root_mdl.time = 20.f;
		preview_root_hdr = HACKS->model_cache->get_studio_hdr(preview_model->root_mdl.model_handle);
		current_model_path = path;
	}

	preview_model->root_mdl.time += HACKS->global_vars->frametime * 0.5f;

	view_setup = {};
	view_setup.x = 0;
	view_setup.y = 0;
	view_setup.width = rt_width;
	view_setup.height = rt_height;
	view_setup.ortho = false;
	view_setup.fov = 12.f;
	view_setup.origin = vec3_t(-329.f, 0.f, 52.f);
	view_setup.angles = vec3_t(2.f, 0.f, 0.f);
	view_setup.z_near = 20.f;
	view_setup.z_far = 1000.f;
	view_setup.do_bloom_and_tone_mapping = true;

	float dummy_matrix[4][4]{};
	HACKS->render_view->get_matrices_for_view(&view_setup, dummy_matrix, dummy_matrix, world_to_projection, dummy_matrix);

	auto* ctx = reinterpret_cast<c_mat_render_context*>(material_system->get_render_context());
	if (!ctx)
		return;

	ctx->begin_render();
	ctx->push_render_target_and_viewport();
	ctx->set_render_target(preview_texture);
	ctx->bind_local_cubemap(cubemap_texture);
	ctx->set_lighting_origin(-65.f, 10.f, 100.f);
	ctx->set_int_rendering_parameter(10, 0);

	float frustum[6][4]{};
	// VIEW_CLEAR_COLOR | VIEW_CLEAR_DEPTH | VIEW_CLEAR_STENCIL
	HACKS->render_view->push_3d_view(ctx, &view_setup, 0x1 | 0x2 | 0x20, preview_texture, frustum);

	auto& chams_cfg = paint_target == 1 ? g_cfg.visuals.chams[c_team_vis] : g_cfg.visuals.chams[c_vis];
	const bool use_chams = chams_cfg.enable;

	ctx->clear_color4ub(0, 0, 0, 0);
	ctx->clear_buffers(true, true, true);
	ctx->set_ambient_light_cube(use_chams ? light_col2[0] : light_col1[0]);

	HACKS->studio_render->set_ambient_light_colors(use_chams ? light_col2[0] : light_col1[0]);
	HACKS->studio_render->set_local_lights(0, nullptr);

	matrix3x4_t mat_player_view{};
	mat_player_view.angle_matrix(vec3_t(0.f, 180.f, 0.f));

	HACKS->model_render->suppress_engine_lighting(true);

	player_render = true;
	if (use_chams)
		CHAMS->draw_preview_model(preview_model, mat_player_view, chams_cfg);
	else
		preview_model->draw(mat_player_view);
	player_render = false;

	active_override = nullptr;

	HACKS->model_render->suppress_engine_lighting(false);

	HACKS->render_view->pop_view(ctx, frustum);
	ctx->bind_local_cubemap(nullptr);
	ctx->pop_render_target_and_viewport();

	// CMatRenderContextPtr parity: EndRender + SafeRelease(EndRender + Release)
	ctx->end_render();
	ctx->end_render();
	ctx->release_ref();

	is_setup = true;
}

bool c_esp_preview::world_to_screen_rt(const vec3_t& in, vec3_t& out) const
{
	const auto& m = world_to_projection;

	out.x = m[0][0] * in.x + m[0][1] * in.y + m[0][2] * in.z + m[0][3];
	out.y = m[1][0] * in.x + m[1][1] * in.y + m[1][2] * in.z + m[1][3];
	out.z = 0.f;

	const auto w = m[3][0] * in.x + m[3][1] * in.y + m[3][2] * in.z + m[3][3];
	if (w < 0.001f)
	{
		out.x *= 100000.f;
		out.y *= 100000.f;
		return false;
	}

	const auto inv_w = 1.f / w;
	out.x *= inv_w;
	out.y *= inv_w;

	out.x = (rt_width / 2.f) + (out.x * rt_width) / 2.f;
	out.y = (rt_height / 2.f) - (out.y * rt_height) / 2.f;

	return true;
}

void c_esp_preview::capture_bones(const draw_model_state_t& state, const matrix3x4_t* bone_to_world)
{
	if (!bone_to_world || !state.studio_hdr || !preview_root_hdr)
		return;

	if (state.studio_hdr != preview_root_hdr)
		return;

	const auto count = std::min(state.studio_hdr->bones, 128);
	if (count <= 0)
		return;

	std::memcpy(preview_matrix, bone_to_world, sizeof(matrix3x4_t) * count);
	bones_captured = true;
}

void* c_esp_preview::get_raw_texture()
{
	if (!preview_texture || !preview_texture->texture_handles || !preview_texture->texture_handles[0])
		return nullptr;

	return preview_texture->texture_handles[0]->raw_texture;
}

void c_esp_preview::draw_menu_preview(int preview_target)
{
	target = preview_target;

	auto& esp_cfg = preview_target == 1 ? g_cfg.visuals.esp[esp_teammate] : g_cfg.visuals.esp[esp_enemy];

	constexpr float disp_w = 165.f;
	constexpr float disp_h = 260.f;

	auto* raw_texture = is_setup ? get_raw_texture() : nullptr;
	if (!raw_texture)
	{
		ImGui::Text(CXOR("..."));
		ImGui::Dummy(ImVec2(disp_w, disp_h));
		return;
	}

	const auto pos = ImGui::GetCursorScreenPos();
	ImGui::Image(reinterpret_cast<ImTextureID>(raw_texture), ImVec2(disp_w, disp_h));

	if (!esp_cfg.enable)
		return;

	auto* dl = ImGui::GetWindowDrawList();
	const float scale = disp_w / static_cast<float>(rt_width);

	auto rt_point = [&](float x, float y) { return ImVec2(pos.x + x * scale, pos.y + y * scale); };

	// fake player box in render-target space (Fatality preview anchor)
	const auto top_center = rt_point(115.f, 50.f);
	const auto bot_center = rt_point(115.f, 335.f);
	const float box_h = bot_center.y - top_center.y;
	const float box_w = box_h / 3.8f;
	const ImVec2 box_min(bot_center.x - box_w * 0.5f, top_center.y);
	const ImVec2 box_max(bot_center.x + box_w * 0.5f, bot_center.y);

	auto to_im_col = [](const c_float_color& cfg)
	{
		const auto c = cfg.base();
		return IM_COL32(c.r(), c.g(), c.b(), c.a());
	};

	auto draw_text_outlined = [&](ImVec2 at, const char* text, ImU32 color, bool centered = true)
	{
		const auto text_size = ImGui::CalcTextSize(text);
		if (centered)
			at = ImVec2(at.x - text_size.x * 0.5f, at.y - text_size.y * 0.5f);

		const ImU32 outline = IM_COL32(0, 0, 0, 230);
		dl->AddText(ImVec2(at.x + 1.f, at.y), outline, text);
		dl->AddText(ImVec2(at.x - 1.f, at.y), outline, text);
		dl->AddText(ImVec2(at.x, at.y + 1.f), outline, text);
		dl->AddText(ImVec2(at.x, at.y - 1.f), outline, text);
		dl->AddText(at, color, text);

		return text_size.y;
	};

	// glow behind the box (in game the glow applies to the character)
	if (esp_cfg.elements & 256)
	{
		const auto glow = esp_cfg.colors.glow.base();
		for (int i = 3; i >= 1; --i)
		{
			const float grow = static_cast<float>(i) * 2.f;
			const int alpha = static_cast<int>(glow.a() * (0.35f - 0.08f * static_cast<float>(i)));
			dl->AddRect(
				ImVec2(box_min.x - grow, box_min.y - grow),
				ImVec2(box_max.x + grow, box_max.y + grow),
				IM_COL32(glow.r(), glow.g(), glow.b(), alpha), 1.f);
		}
		dl->AddRectFilled(box_min, box_max, IM_COL32(glow.r(), glow.g(), glow.b(), static_cast<int>(glow.a() * 0.18f)));
	}

	// skeleton from the captured merged-model bones
	if ((esp_cfg.elements & 512) && bones_captured && preview_root_hdr)
	{
		const auto skeleton = esp_cfg.colors.skeleton.base();
		const ImU32 skeleton_col = IM_COL32(skeleton.r(), skeleton.g(), skeleton.b(), skeleton.a());
		const auto numbones = preview_root_hdr->bones;

		constexpr int chest_bone = 7;

		for (int i = 0; i < numbones && i < 128; ++i)
		{
			const auto bone = preview_root_hdr->bone(i);
			if (!bone)
				continue;

			if (!(bone->flags & BONE_USED_BY_BONE_MERGE))
				continue;

			if (bone->parent == -1)
				continue;

			if (i != 9 && i != 6 && i != 5 && i != 4 && i != 72 && i != 76 && i != 77 && i != 73 && i != 74 && i != 66 && i != 70 && i != 71 && i != 67 && i != 68 && i != 39 && i != 64 && i != 65 && i != 40 && i != 62 && i != 63 && i != 11 && i != 36 && i != 37 && i != 12 && i != 34 && i != 35 && i != 41 && i != 13)
				continue;

			auto child_bone = preview_matrix[i].get_origin();
			auto parent_bone = preview_matrix[bone->parent].get_origin();

			const auto chest_origin = preview_matrix[chest_bone].get_origin();
			const auto next_origin = preview_matrix[chest_bone + 1].get_origin();
			const vec3_t breast_bone{
				chest_origin.x + (next_origin.x - chest_origin.x) * 0.5f,
				chest_origin.y + (next_origin.y - chest_origin.y) * 0.5f,
				chest_origin.z + (next_origin.z - chest_origin.z) * 0.5f
			};

			if (i == chest_bone - 1)
				child_bone = breast_bone;

			if (i == chest_bone)
				continue;

			if (bone->parent == chest_bone)
				continue;

			if (preview_root_hdr->bone(bone->parent)->parent == chest_bone)
				parent_bone = breast_bone;

			vec3_t child_screen{}, parent_screen{};
			if (!world_to_screen_rt(child_bone, child_screen) || !world_to_screen_rt(parent_bone, parent_screen))
				continue;

			dl->AddLine(rt_point(child_screen.x, child_screen.y), rt_point(parent_screen.x, parent_screen.y), skeleton_col, 1.f);
		}
	}

	// box
	if (esp_cfg.elements & 1)
	{
		const ImU32 black = IM_COL32(0, 0, 0, 150);
		dl->AddRect(ImVec2(box_min.x - 1.f, box_min.y - 1.f), ImVec2(box_max.x + 1.f, box_max.y + 1.f), black, 1.f);
		dl->AddRect(ImVec2(box_min.x + 1.f, box_min.y + 1.f), ImVec2(box_max.x - 1.f, box_max.y - 1.f), black, 1.f);
		dl->AddRect(box_min, box_max, to_im_col(esp_cfg.colors.box), 1.f);
	}

	const float font_h = ImGui::GetFontSize();

	// name above the box
	if (esp_cfg.elements & 2)
	{
		draw_text_outlined(
			ImVec2(bot_center.x, box_min.y - font_h * 0.5f - 2.f),
			preview_target == 1 ? CXOR("teammate") : CXOR("enemy"),
			to_im_col(esp_cfg.colors.name));
	}

	// health bar on the left + number on the fill
	if (esp_cfg.elements & 4)
	{
		constexpr float fake_health = 72.f;
		constexpr float bar_w = 4.f;
		const float bar_x = box_min.x - bar_w - 3.f;

		const auto health_col = esp_cfg.colors.health.base();
		const float step = 1.f - fake_health / 100.f;
		const auto fill_col = health_col.multiply({ 255, 33, 33 }, step);

		dl->AddRectFilled(ImVec2(bar_x, box_min.y), ImVec2(bar_x + bar_w, box_max.y), IM_COL32(0, 0, 0, 200));
		const float fill_y = box_max.y - box_h * (fake_health / 100.f);
		dl->AddRectFilled(
			ImVec2(bar_x + 1.f, fill_y),
			ImVec2(bar_x + bar_w - 1.f, box_max.y - 1.f),
			IM_COL32(fill_col.r(), fill_col.g(), fill_col.b(), health_col.a()));

		char health_buf[8]{};
		std::snprintf(health_buf, sizeof(health_buf), "%d", static_cast<int>(fake_health));
		draw_text_outlined(
			ImVec2(bar_x + bar_w * 0.5f, box_min.y + box_h * 0.28f),
			health_buf,
			IM_COL32(255, 255, 255, 255));
	}

	// flags on the right
	if (esp_cfg.elements & 64)
	{
		const char* flags[] = { CXOR("HK"), CXOR("ZOOM") };
		float flag_y = box_min.y;
		for (const auto flag : flags)
		{
			const float th = draw_text_outlined(ImVec2(box_max.x + 4.f, flag_y), flag, IM_COL32(255, 255, 255, 255), false);
			flag_y += th + 1.f;
		}
	}

	// weapon text / icon below the box, ammo bar underneath
	float below_y = box_max.y + 3.f;
	if (esp_cfg.elements & 16)
	{
		const float th = draw_text_outlined(
			ImVec2(bot_center.x, below_y + font_h * 0.5f),
			CXOR("SSG08"),
			to_im_col(esp_cfg.colors.weapon));
		below_y += th + 2.f;
	}
	else if (esp_cfg.elements & 8)
	{
		const float th = draw_text_outlined(
			ImVec2(bot_center.x, below_y + font_h * 0.5f),
			CXOR("SSG08"),
			to_im_col(esp_cfg.colors.weapon));
		below_y += th + 2.f;
	}

	if (esp_cfg.elements & 32)
	{
		const float ammo_bar_h = 4.f;
		const auto ammo_col = to_im_col(esp_cfg.colors.ammo_bar);
		dl->AddRectFilled(ImVec2(box_min.x, below_y), ImVec2(box_max.x, below_y + ammo_bar_h), IM_COL32(0, 0, 0, 200));
		const float fill_w = box_w * (24.f / 28.f);
		dl->AddRectFilled(
			ImVec2(box_min.x + 1.f, below_y + 1.f),
			ImVec2(box_min.x + fill_w - 1.f, below_y + ammo_bar_h - 1.f),
			ammo_col);
	}
}
