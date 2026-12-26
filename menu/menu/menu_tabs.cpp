#include "../../globals.hpp"
#include "../config_system.h"
#include "../config_vars.h"

#include "../legacy_str.h"
#include "menu.h"
#include "skins.hpp"
#include "esp_preview.hpp"
#include "catalog.hpp"

#include <ShlObj.h>
#include <algorithm>
#include <shellapi.h>
#include <Windows.h>
#include <map>

std::vector< std::string > visual_tabs = {
	XOR("Enemy"),
	XOR("Teammates"),
	XOR("Local"),
	XOR("Weapons"),
	XOR("Modulate"),
	XOR("Camera"),
};

std::vector< std::string > misc_tabs = {
  XOR("Movement"),
  XOR("Events"),
  XOR("Other"),
};

std::vector< std::string > anti_hit_tabs = {
	XOR("Anti Aim"),
	XOR("Defensive"),
	XOR("Options"),
};

#define begin_child( text )                                                                                                                                                                                                          \
  ImGui::PushStyleColor( ImGuiCol_Text, ImVec4( 1.f, 1.f, 1.f,  get_alpha( ) ) );                                                                                                                                               \
  ImGui::Text( ( text ) );                                                                                                                                                                                                           \
  ImGui::PopStyleColor( );                                                                                                                                                                                                           \
  ImGui::ItemSize( ImVec2( 0, 1 ) );                                                                                                                                                                                                 \
  ImGui::BeginGroup( );

#define end_child                                                                                                                                                                                                                    \
  ImGui::EndGroup( );                                                                                                                                                                                                                \
  ImGui::ItemSize( ImVec2( 0, 9 ) );

std::vector< std::string > config_list{};
std::vector< std::string > empty_list = { XOR("Config folder is empty!") };

bool update_configs = false;

typedef void (*LPSEARCHFUNC)(LPCTSTR lpszFileName);

BOOL search_files(LPCTSTR lpszFileName, LPSEARCHFUNC lpSearchFunc, BOOL bInnerFolders)
{
	LPTSTR part;
	char tmp[MAX_PATH];
	char name[MAX_PATH];

	HANDLE hSearch = NULL;
	WIN32_FIND_DATA wfd;
	memset(&wfd, 0, sizeof(WIN32_FIND_DATA));

	if (bInnerFolders)
	{
		if (GetFullPathNameA(lpszFileName, MAX_PATH, tmp, &part) == 0)
			return FALSE;
		strcpy(name, part);
		strcpy(part, CXOR("*.*"));
		wfd.dwFileAttributes = FILE_ATTRIBUTE_DIRECTORY;
		if (!((hSearch = FindFirstFileA(tmp, &wfd)) == INVALID_HANDLE_VALUE))
			do
			{
				if (!strncmp(wfd.cFileName, CXOR("."), 1) || !strncmp(wfd.cFileName, CXOR(".."), 2))
					continue;

				if (wfd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
				{
					char next[MAX_PATH];
					if (GetFullPathNameA(lpszFileName, MAX_PATH, next, &part) == 0)
						return FALSE;
					strcpy(part, wfd.cFileName);
					strcat(next, CXOR("\\"));
					strcat(next, name);

					search_files(next, lpSearchFunc, TRUE);
				}
			} while (FindNextFileA(hSearch, &wfd));
			FindClose(hSearch);
	}

	if ((hSearch = FindFirstFileA(lpszFileName, &wfd)) == INVALID_HANDLE_VALUE)
		return TRUE;
	do
		if (!(wfd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
		{
			char file[MAX_PATH];
			if (GetFullPathNameA(lpszFileName, MAX_PATH, file, &part) == 0)
				return FALSE;
			strcpy(part, wfd.cFileName);

			lpSearchFunc(wfd.cFileName);
		}
	while (FindNextFileA(hSearch, &wfd));
	FindClose(hSearch);
	return TRUE;
}

void read_configs(LPCTSTR lpszFileName)
{
	config_list.push_back(lpszFileName);
}

void refresh_configs()
{
	std::string folder, file;

	config_list.clear();
	std::string config_dir = CXOR("airflow\\*");
	search_files(config_dir.c_str(), read_configs, FALSE);
}

int selector = 0;
int selector_visuals = 0;

const char* rage_hitboxes[] = {
	  xor_strs::hitbox_head.c_str(),
	  xor_strs::hitbox_body.c_str(),
	  xor_strs::hitbox_limbs.c_str(),
};

const char* weapon_configs[] = {
	  xor_strs::weapon_default.c_str(),
	  xor_strs::weapon_auto.c_str(),
	  xor_strs::weapon_heavy_pistols.c_str(),
	  xor_strs::weapon_pistols.c_str(),
	  xor_strs::weapon_ssg08.c_str(),
	  xor_strs::weapon_awp.c_str(),
};

#ifdef LEGACY
const char* knife_models[]{
	xor_strs::knife_default.c_str(),
	xor_strs::knife_bayonet.c_str(),
	xor_strs::knife_flip.c_str(),
	xor_strs::knife_gut.c_str(),
	xor_strs::knife_karambit.c_str(),
	xor_strs::knife_m9.c_str(),
	xor_strs::knife_huntsman.c_str(),
	xor_strs::knife_falchion.c_str(),
	xor_strs::knife_bowie.c_str(),
	xor_strs::knife_butterfly.c_str(),
	xor_strs::knife_shadow.c_str(),
};

#else
const char* knife_models[]{
	xor_strs::knife_default.c_str(),
	xor_strs::knife_bayonet.c_str(),
	xor_strs::knife_css.c_str(),
	xor_strs::knife_skeleton.c_str(),
	xor_strs::knife_nomad.c_str(),
	xor_strs::knife_paracord.c_str(),
	xor_strs::knife_survival.c_str(),
	xor_strs::knife_flip.c_str(),
	xor_strs::knife_gut.c_str(),
	xor_strs::knife_karambit.c_str(),
	xor_strs::knife_m9.c_str(),
	xor_strs::knife_huntsman.c_str(),
	xor_strs::knife_falchion.c_str(),
	xor_strs::knife_bowie.c_str(),
	xor_strs::knife_butterfly.c_str(),
	xor_strs::knife_shadow.c_str(),
	xor_strs::knife_ursus.c_str(),
	xor_strs::knife_navaga.c_str(),
	xor_strs::knife_stiletto.c_str(),
	xor_strs::knife_talon.c_str(),
};
#endif

const char* defensive_aa_mode[]
{
	xor_strs::defensive_trigger.c_str(),
	xor_strs::defensive_always.c_str(),
};

const char* legit_weapon_configs[] = {
	xor_strs::weapon_cfg_deagle.c_str(),
	xor_strs::weapon_cfg_duals.c_str(),
	xor_strs::weapon_cfg_fiveseven.c_str(),
	xor_strs::weapon_cfg_glock.c_str(),
	xor_strs::weapon_cfg_ak.c_str(),
	xor_strs::weapon_cfg_aug.c_str(),
	xor_strs::weapon_cfg_awp.c_str(),
	xor_strs::weapon_cfg_famas.c_str(),
	xor_strs::weapon_cfg_g3sg1.c_str(),
	xor_strs::weapon_cfg_galil.c_str(),
	xor_strs::weapon_cfg_m249.c_str(),
	xor_strs::weapon_cfg_m4a1.c_str(),
	xor_strs::weapon_cfg_m4a1s.c_str(),
	xor_strs::weapon_cfg_mac10.c_str(),
	xor_strs::weapon_cfg_p90.c_str(),
	xor_strs::weapon_cfg_mp5.c_str(),
	xor_strs::weapon_cfg_ump45.c_str(),
	xor_strs::weapon_cfg_xm1014.c_str(),
	xor_strs::weapon_cfg_bizon.c_str(),
	xor_strs::weapon_cfg_mag7.c_str(),
	xor_strs::weapon_cfg_negev.c_str(),
	xor_strs::weapon_cfg_sawed_off.c_str(),
	xor_strs::weapon_cfg_tec9.c_str(),
	xor_strs::weapon_cfg_p2000.c_str(),
	xor_strs::weapon_cfg_mp7.c_str(),
	xor_strs::weapon_cfg_mp9.c_str(),
	xor_strs::weapon_cfg_nova.c_str(),
	xor_strs::weapon_cfg_p250.c_str(),
	xor_strs::weapon_cfg_scar20.c_str(),
	xor_strs::weapon_cfg_sg553.c_str(),
	xor_strs::weapon_cfg_scout.c_str(),
	xor_strs::weapon_cfg_usps.c_str(),
	xor_strs::weapon_cfg_cz75.c_str(),
	xor_strs::weapon_cfg_revolver.c_str(),
};

const char* skin_weapon_configs[] = {
	xor_strs::weapon_cfg_deagle.c_str(),
	xor_strs::weapon_cfg_duals.c_str(),
	xor_strs::weapon_cfg_fiveseven.c_str(),
	xor_strs::weapon_cfg_glock.c_str(),
	xor_strs::weapon_cfg_ak.c_str(),
	xor_strs::weapon_cfg_aug.c_str(),
	xor_strs::weapon_cfg_awp.c_str(),
	xor_strs::weapon_cfg_famas.c_str(),
	xor_strs::weapon_cfg_g3sg1.c_str(),
	xor_strs::weapon_cfg_galil.c_str(),
	xor_strs::weapon_cfg_m249.c_str(),
	xor_strs::weapon_cfg_m4a1.c_str(),
	xor_strs::weapon_cfg_m4a1s.c_str(),
	xor_strs::weapon_cfg_mac10.c_str(),
	xor_strs::weapon_cfg_p90.c_str(),
	xor_strs::weapon_cfg_mp5.c_str(),
	xor_strs::weapon_cfg_ump45.c_str(),
	xor_strs::weapon_cfg_xm1014.c_str(),
	xor_strs::weapon_cfg_bizon.c_str(),
	xor_strs::weapon_cfg_mag7.c_str(),
	xor_strs::weapon_cfg_negev.c_str(),
	xor_strs::weapon_cfg_sawed_off.c_str(),
	xor_strs::weapon_cfg_tec9.c_str(),
	xor_strs::weapon_cfg_p2000.c_str(),
	xor_strs::weapon_cfg_mp7.c_str(),
	xor_strs::weapon_cfg_mp9.c_str(),
	xor_strs::weapon_cfg_nova.c_str(),
	xor_strs::weapon_cfg_p250.c_str(),
	xor_strs::weapon_cfg_scar20.c_str(),
	xor_strs::weapon_cfg_sg553.c_str(),
	xor_strs::weapon_cfg_scout.c_str(),
	xor_strs::weapon_cfg_usps.c_str(),
	xor_strs::weapon_cfg_cz75.c_str(),
	xor_strs::weapon_cfg_revolver.c_str(),
	xor_strs::weapon_cfg_knife.c_str(),
};


static int skin_item_definition(int group, int knife_model = 0)
{
	switch (group)
	{
	case weapon_cfg_deagle: return WEAPON_DEAGLE;
	case weapon_cfg_duals: return WEAPON_ELITE;
	case weapon_cfg_fiveseven: return WEAPON_FIVESEVEN;
	case weapon_cfg_glock: return WEAPON_GLOCK;
	case weapon_cfg_ak47: return WEAPON_AK47;
	case weapon_cfg_aug: return WEAPON_AUG;
	case weapon_cfg_awp: return WEAPON_AWP;
	case weapon_cfg_famas: return WEAPON_FAMAS;
	case weapon_cfg_g3sg1: return WEAPON_G3SG1;
	case weapon_cfg_galil: return WEAPON_GALILAR;
	case weapon_cfg_m249: return WEAPON_M249;
	case weapon_cfg_m4a1: return WEAPON_M4A1;
	case weapon_cfg_m4a1s: return WEAPON_M4A1_SILENCER;
	case weapon_cfg_mac10: return WEAPON_MAC10;
	case weapon_cfg_p90: return WEAPON_P90;
	case weapon_cfg_mp5sd: return WEAPON_MP5SD;
	case weapon_cfg_ump45: return WEAPON_UMP45;
	case weapon_cfg_xm1014: return WEAPON_XM1014;
	case weapon_cfg_bizon: return WEAPON_BIZON;
	case weapon_cfg_mag7: return WEAPON_MAG7;
	case weapon_cfg_negev: return WEAPON_NEGEV;
	case weapon_cfg_sawedoff: return WEAPON_SAWEDOFF;
	case weapon_cfg_tec9: return WEAPON_TEC9;
	case weapon_cfg_p2000: return WEAPON_HKP2000;
	case weapon_cfg_mp7: return WEAPON_MP7;
	case weapon_cfg_mp9: return WEAPON_MP9;
	case weapon_cfg_nova: return WEAPON_NOVA;
	case weapon_cfg_p250: return WEAPON_P250;
	case weapon_cfg_scar20: return WEAPON_SCAR20;
	case weapon_cfg_sg556: return WEAPON_SG556;
	case weapon_cfg_ssg08: return WEAPON_SSG08;
	case weapon_cfg_usps: return WEAPON_USP_SILENCER;
	case weapon_cfg_cz75: return WEAPON_CZ75A;
	case weapon_cfg_revolver: return WEAPON_REVOLVER;
	case weapon_cfg_knife: return skin_changer::knife_definition(knife_model);
	default: return 0;
	}
}

static const char* skin_item_icon(int group)
{
	switch (group)
	{
	case weapon_cfg_deagle: return reinterpret_cast<const char*>(u8"\uE001");
	case weapon_cfg_duals: return reinterpret_cast<const char*>(u8"\uE002");
	case weapon_cfg_fiveseven: return reinterpret_cast<const char*>(u8"\uE003");
	case weapon_cfg_glock: return reinterpret_cast<const char*>(u8"\uE004");
	case weapon_cfg_ak47: return reinterpret_cast<const char*>(u8"\uE007");
	case weapon_cfg_aug: return reinterpret_cast<const char*>(u8"\uE008");
	case weapon_cfg_awp: return reinterpret_cast<const char*>(u8"\uE009");
	case weapon_cfg_famas: return reinterpret_cast<const char*>(u8"\uE00A");
	case weapon_cfg_g3sg1: return reinterpret_cast<const char*>(u8"\uE00B");
	case weapon_cfg_galil: return reinterpret_cast<const char*>(u8"\uE00D");
	case weapon_cfg_m249: return reinterpret_cast<const char*>(u8"\uE00E");
	case weapon_cfg_m4a1: return reinterpret_cast<const char*>(u8"\uE010");
	case weapon_cfg_m4a1s: return reinterpret_cast<const char*>(u8"\uE03C");
	case weapon_cfg_mac10: return reinterpret_cast<const char*>(u8"\uE011");
	case weapon_cfg_p90: return reinterpret_cast<const char*>(u8"\uE013");
	case weapon_cfg_mp5sd: return reinterpret_cast<const char*>(u8"\uE017");
	case weapon_cfg_ump45: return reinterpret_cast<const char*>(u8"\uE018");
	case weapon_cfg_xm1014: return reinterpret_cast<const char*>(u8"\uE019");
	case weapon_cfg_bizon: return reinterpret_cast<const char*>(u8"\uE01A");
	case weapon_cfg_mag7: return reinterpret_cast<const char*>(u8"\uE01B");
	case weapon_cfg_negev: return reinterpret_cast<const char*>(u8"\uE01C");
	case weapon_cfg_sawedoff: return reinterpret_cast<const char*>(u8"\uE01D");
	case weapon_cfg_tec9: return reinterpret_cast<const char*>(u8"\uE01E");
	case weapon_cfg_p2000: return reinterpret_cast<const char*>(u8"\uE020");
	case weapon_cfg_mp7: return reinterpret_cast<const char*>(u8"\uE021");
	case weapon_cfg_mp9: return reinterpret_cast<const char*>(u8"\uE022");
	case weapon_cfg_nova: return reinterpret_cast<const char*>(u8"\uE023");
	case weapon_cfg_p250: return reinterpret_cast<const char*>(u8"\uE024");
	case weapon_cfg_scar20: return reinterpret_cast<const char*>(u8"\uE026");
	case weapon_cfg_sg556: return reinterpret_cast<const char*>(u8"\uE027");
	case weapon_cfg_ssg08: return reinterpret_cast<const char*>(u8"\uE028");
	case weapon_cfg_usps: return reinterpret_cast<const char*>(u8"\uE03D");
	case weapon_cfg_cz75: return reinterpret_cast<const char*>(u8"\uE03F");
	case weapon_cfg_revolver: return reinterpret_cast<const char*>(u8"\uE040");
	case weapon_cfg_knife: return reinterpret_cast<const char*>(u8"\uE02A");
	default: return "";
	}
}

static std::vector< int > skin_choice_indices{};
static std::vector< std::string > native_skin_names{};
static bool skin_choices_dirty = true;

static void ensure_skin_catalog()
{
	// Do not latch a failed attempt to an empty executable path. If the path
	// changes (or the file becomes available), retry instead of leaving the
	// browser permanently empty for the lifetime of the menu.
	static std::string attempted_path;
	static std::string loaded_path;
	static const void* previous_schema_memory = nullptr;
	static int previous_schema_last = -1;
	static int retry_delay = 0;
	if (HACKS->exe_path.empty())
	{
		attempted_path.clear();
		loaded_path.clear();
		retry_delay = 0;
		return;
	}

	const auto* schema_memory = HACKS->item_schema ? HACKS->item_schema->paint_kits.memory : nullptr;
	const int schema_last = schema_memory ? HACKS->item_schema->paint_kits.last_element : -1;
	const bool schema_changed = schema_memory != previous_schema_memory || schema_last != previous_schema_last;
	previous_schema_memory = schema_memory;
	previous_schema_last = schema_last;

	const std::string path = HACKS->exe_path + "scripts/items/items_game.txt";
	if (path != attempted_path)
	{
		attempted_path = path;
		retry_delay = 0;
	}
	if (skin_catalog::loaded() && loaded_path == path)
	{
		if (schema_changed)
		{
			skin_changer::init_parser();
			skin_choices_dirty = true;
		}
		return;
	}
	if (retry_delay > 0)
	{
		--retry_delay;
		return;
	}
	if (skin_catalog::load(path))
	{
		loaded_path = path;
		skin_choices_dirty = true;
		// The initial parser pass may have run before item_schema or the VDF
		// file was available. Rebuild the paint list once the catalog arrives.
		skin_changer::init_parser();
		return;
	}

	// Avoid parsing a missing/malformed 6 MB file every frame. This is a
	// retry delay, not a permanent failure: the next delay expires and the
	// same path is tried again.
	retry_delay = 60;
}

static bool skin_filter_disabled(int group, int knife_model, int item, const std::vector< int >& allowed)
{
	if (!allowed.empty())
		return false;
	// Base knife definitions (42/59) have no weapon_icons mappings in
	// items_game.txt. Keep the original all-paint behavior for the default
	// knife; individual knife definitions still use their exact mapping.
	return skin_catalog::item_name(item).empty()
		|| (group == weapon_cfg_knife && knife_model == 0);
}

static void rebuild_skin_choices(int group, int knife_model = 0)
{
	static int previous_group = -1;
	static int previous_knife_model = -1;
	static bool previous_catalog_state = false;
	static std::size_t previous_paint_count = 0;
	const bool catalog_state = skin_catalog::loaded();
	if (!skin_choices_dirty && previous_group == group && previous_knife_model == knife_model
		&& previous_catalog_state == catalog_state && previous_paint_count == skin_changer::paint_kits.size())
		return;
	previous_group = group;
	previous_knife_model = knife_model;
	previous_catalog_state = catalog_state;
	previous_paint_count = skin_changer::paint_kits.size();

	native_skin_names.clear();
	skin_choice_indices.clear();
	const int item = skin_item_definition(group, knife_model);
	const auto allowed = skin_catalog::paint_kits_for_item(item);
	const bool use_all = skin_filter_disabled(group, knife_model, item, allowed);
	for (int i = 0; i < static_cast<int>(skin_changer::paint_kits.size()); ++i)
	{
		const auto& entry = skin_changer::paint_kits[i];
		if (!use_all && std::find(allowed.begin(), allowed.end(), entry.second) == allowed.end())
			continue;
		native_skin_names.push_back(entry.first);
		skin_choice_indices.push_back(i);
	}
	skin_choices_dirty = false;
}

static void normalize_knife_skin(skin_weapon_t& config, int knife_model)
{
	const int item = skin_item_definition(weapon_cfg_knife, knife_model);
	const auto allowed = skin_catalog::paint_kits_for_item(item);
	const bool filter_disabled = skin_filter_disabled(weapon_cfg_knife, knife_model, item, allowed);
	if (skin_choice_indices.empty())
	{
		// Do not erase a saved selection merely because the catalog is still
		// unavailable. Once a known knife has no mapping, clear the stale paint.
		if (skin_catalog::loaded() && !filter_disabled)
		{
			config.skin = -1;
			config.skin_id = -1;
			config.old_skin = -1;
			config.old_skin_id = -1;
		}
		return;
	}
	if (filter_disabled)
		return;

	bool valid = false;
	if (config.skin_id >= 0)
	{
		valid = std::find(allowed.begin(), allowed.end(), config.skin_id) != allowed.end();
	}
	else if (config.skin >= 0 && config.skin < static_cast< int >(skin_changer::paint_kits.size()))
	{
		const int id = skin_changer::paint_kits[config.skin].second;
		valid = std::find(allowed.begin(), allowed.end(), id) != allowed.end();
	}
	if (valid)
		return;

	// Match the dynamic glove browser: retain a valid previous paint, or
	// choose the first paint available for the newly selected knife model.
	config.skin = skin_choice_indices.front();
	config.skin_id = skin_changer::paint_kits[config.skin].second;
	config.old_skin = -1;
	config.old_skin_id = -1;
}

struct stable_skin_choice
{
	int id{};
	std::string label{};
};

static std::string glove_model_label(const skin_catalog::item_info& item)
{
	std::string label = item.name;
	if (label.rfind("studded_", 0) == 0)
		label.erase(0, 8);
	const std::string suffix = "_gloves";
	if (label.size() >= suffix.size() && label.compare(label.size() - suffix.size(), suffix.size(), suffix) == 0)
		label.erase(label.size() - suffix.size());
	std::replace(label.begin(), label.end(), '_', ' ');
	bool word_start = true;
	for (auto& c : label)
	{
		if (word_start && c >= 'a' && c <= 'z')
			c = static_cast< char >(c - 'a' + 'A');
		word_start = c == ' ';
	}
	if (label.empty())
		label = "Glove " + std::to_string(item.id);
	return label;
}

static std::vector< stable_skin_choice > catalog_glove_models()
{
	std::vector< stable_skin_choice > choices{ { 0, XOR("Default") } };
	for (const auto& item : skin_catalog::glove_models())
		choices.push_back({ item.id, glove_model_label(item) });
	return choices;
}

static std::vector< stable_skin_choice > catalog_glove_paints(int model)
{
	std::vector< stable_skin_choice > choices;
	if (model <= 0)
		return choices;

	for (const int id : skin_catalog::paint_kits_for_item(model))
	{
		std::string label;
		for (const auto& entry : skin_changer::paint_kits)
		{
			if (entry.second == id)
			{
				label = entry.first;
				break;
			}
		}
		if (label.empty())
			label = skin_catalog::paint_kit_name(id);
		if (label.empty())
			label = "Paint kit " + std::to_string(id);
		choices.push_back({ id, std::move(label) });
	}
	std::sort(choices.begin(), choices.end(), [](const auto& a, const auto& b)
	{
		return a.label != b.label ? a.label < b.label : a.id < b.id;
	});
	return choices;
}

static bool bind_stable_choice(c_menu& menu, const char* scope, const char* label, int current_id,
	const std::vector< stable_skin_choice >& choices, int& selected_id)
{
	if (choices.empty())
	{
		selected_id = current_id;
		return false;
	}

	int selected = 0;
	for (int i = 0; i < static_cast< int >(choices.size()); ++i)
	{
		if (choices[i].id == current_id)
		{
			selected = i;
			break;
		}
	}
	const int previous = selected;
	std::vector< const char* > labels;
	labels.reserve(choices.size());
	for (const auto& choice : choices)
		labels.push_back(choice.label.c_str());

	menu.bind_combo(scope, label, &selected, labels.data(), static_cast< int >(labels.size()));
	selected_id = choices[selected].id;
	return selected != previous || current_id != selected_id;
}

static int selected_skin_position(const skin_weapon_t& config)
{
	for (int i = 0; i < static_cast<int>(skin_choice_indices.size()); ++i)
	{
		const int index = skin_choice_indices[i];
		if (index < 0 || index >= static_cast<int>(skin_changer::paint_kits.size()))
			continue;
		if (config.skin_id >= 0)
		{
			if (skin_changer::paint_kits[index].second == config.skin_id)
				return i;
		}
		else if (index == config.skin)
			return i;
	}
	return -1;
}


// Econ item icons via VGUI surface textures (Skeet-style): game PNGs are
// loaded once through ISurface and drawn in a flush pass after ImGui.
// Weapon glyphs from the icon font remain as fallback behind the texture.
struct skin_icon_rect
{
	float x0{}, y0{}, x1{}, y1{};
	int texture_id{};
};

static std::vector<skin_icon_rect> skin_icon_rects{};
static std::map<std::string, int> skin_texture_cache{};
static std::map<std::string, int> econ_texture_cache{};

static int load_surface_texture_seh(const char* path)
{
	int result = -1;
	__try
	{
		const int id = HACKS->surface->create_new_texture_id(false);
		if (id > 0)
		{
			HACKS->surface->draw_set_texture_file(id, path, 1, false);
			if (HACKS->surface->is_texture_id_valid(id))
				result = id;
			else
				HACKS->surface->delete_texture_by_id(id);
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		result = -1;
	}
	return result;
}

static int load_surface_texture(const std::string& path)
{
	if (!HACKS->surface)
		return -1;

	const auto found = skin_texture_cache.find(path);
	if (found != skin_texture_cache.end())
		return found->second;

	const int result = load_surface_texture_seh(path.c_str());

	skin_texture_cache.emplace(path, result);
	return result;
}

static int econ_icon_texture(int item_definition, int paint_kit)
{
	if (!HACKS->surface || item_definition <= 0)
		return -1;

	const std::string key = std::to_string(item_definition) + ':' + std::to_string(paint_kit);
	const auto cached = econ_texture_cache.find(key);
	if (cached != econ_texture_cache.end())
		return cached->second;

	int result = -1;
	const std::string flash_prefix = "resource/flash/";
	for (const auto& path : skin_catalog::preview_paths(item_definition, paint_kit))
	{
		std::string rel = path;
		if (rel.compare(0, flash_prefix.size(), flash_prefix) == 0)
			rel = rel.substr(flash_prefix.size());

		// current game layout first: panorama/images/econ/..._png.png,
		// then the legacy flash paths as fallback
		std::string panorama = "panorama/images/" + rel;
		std::string panorama_png = panorama;
		if (panorama_png.size() > 4 && panorama_png.compare(panorama_png.size() - 4, 4, ".png") == 0)
			panorama_png = panorama_png.substr(0, panorama_png.size() - 4) + "_png.png";
		else
			panorama_png += "_png.png";

		const std::string candidates[] = { panorama_png, panorama, rel, path };
		for (const auto& candidate : candidates)
		{
			result = load_surface_texture(candidate);
			if (result > 0)
				break;
		}
		if (result > 0)
			break;
	}
	econ_texture_cache.emplace(key, result);
	return result;
}

static void queue_skin_icon(int texture_id, float x0, float y0, float x1, float y1)
{
	if (texture_id <= 0)
		return;
	skin_icon_rects.push_back(skin_icon_rect{ x0, y0, x1, y1, texture_id });
}

// Agent preview (Fatality-style texture): panorama agent portrait when the
// game ships one for this model, otherwise the slot stays empty.
static void queue_agent_preview(int model_index, const ImVec2& origin, float x, float y, float w, float h)
{
	auto* draw_list = ImGui::GetWindowDrawList();
	const auto p0 = origin + ImVec2(x, y);
	const auto p1 = origin + ImVec2(x + w, y + h);
	draw_list->AddRectFilled(p0, p1, IM_COL32(17, 19, 24, 255), 6.f);
	draw_list->AddRect(p0, p1, IM_COL32(255, 255, 255, 26), 6.f);
	if (model_index <= 0 || !HACKS->surface)
		return;

	std::string path = skin_changer::agent_model_path(model_index);
	if (path.empty())
		return;

	const auto slash = path.find_last_of("\\/");
	if (slash != std::string::npos)
		path = path.substr(slash + 1);
	const auto dot = path.rfind('.');
	if (dot != std::string::npos)
		path.erase(dot);
	if (path.empty())
		return;

	const std::vector<std::string> candidates{
		"panorama/images/econ/agents/" + path + "_light.png",
		"panorama/images/econ/agents/" + path + ".png",
		"panorama/images/econ/agents/" + path + "_light",
		"panorama/images/econ/agents/" + path,
	};
	for (const auto& candidate : candidates)
	{
		const int tex = load_surface_texture(candidate);
		if (tex > 0)
		{
			queue_skin_icon(tex, p0.x + 3.f, p0.y + 2.f, p1.x - 3.f, p1.y - 2.f);
			break;
		}
	}
}

void flush_skin_icons()
{
	if (!skin_icon_rects.empty() && HACKS->surface)
	{
		__try
		{
			HACKS->surface->draw_set_color(255, 255, 255, 255);
			for (const auto& rect : skin_icon_rects)
			{
				HACKS->surface->draw_set_texture(rect.texture_id);
				HACKS->surface->draw_textured_rect(static_cast<int>(rect.x0), static_cast<int>(rect.y0), static_cast<int>(rect.x1), static_cast<int>(rect.y1));
			}
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
		}
	}
	skin_icon_rects.clear();
}

const char* aa_pitch[] =
{
  xor_strs::aa_disabled.c_str(),
  xor_strs::aa_pitch_down.c_str(),
  xor_strs::aa_pitch_up.c_str(),
};

const char* aa_yaw[] =
{
  xor_strs::aa_disabled.c_str(),
  xor_strs::aa_yaw_back.c_str(),
  xor_strs::aa_yaw_spin.c_str(),
};

const char* aa_jitter_yaw[] =
{
	  xor_strs::aa_disabled.c_str(),
	  xor_strs::aa_jitter_center.c_str(),
	  xor_strs::aa_jitter_offset.c_str(),
	  xor_strs::aa_jitter_random.c_str(),
	  xor_strs::aa_jitter_3way.c_str(),
};

const char* aa_desync_type[] =
{
	  xor_strs::aa_default.c_str(),
	  xor_strs::aa_desync_jitter.c_str(),
};

const char* vis_chams_type[] =
{
	xor_strs::vis_chams_textured.c_str(),
	xor_strs::vis_chams_metallic.c_str(),
	xor_strs::vis_chams_flat.c_str(),
	xor_strs::vis_chams_glass.c_str(),
	xor_strs::vis_chams_glow.c_str(),
	xor_strs::vis_chams_bubble.c_str(),
	xor_strs::vis_chams_money.c_str(),
	xor_strs::vis_chams_fadeup.c_str(),
};

const char* buybot_main[]
{
	xor_strs::buybot_none.c_str(),
	xor_strs::weapon_auto.c_str(),
	xor_strs::weapon_ssg08.c_str(),
	xor_strs::weapon_awp.c_str(),
	xor_strs::weapon_negev.c_str(),
	xor_strs::weapon_m249.c_str(),
	xor_strs::weapon_ak47.c_str(),
	xor_strs::weapon_aug.c_str(),
};

const char* buybot_second[]
{
	xor_strs::buybot_none.c_str(),
	xor_strs::weapon_duals.c_str(),
	xor_strs::weapon_p250.c_str(),
	xor_strs::weapon_cz.c_str(),
	xor_strs::weapon_heavy_pistols.c_str(),
};

const char* enemy_models[]
{
	xor_strs::chams_visible.c_str(),
	xor_strs::chams_xqz.c_str(),
	xor_strs::chams_history.c_str(),
	xor_strs::chams_onshot.c_str(),
	xor_strs::chams_ragdolls.c_str(),
};

const char* local_models[]
{
	xor_strs::chams_visible.c_str(),
	xor_strs::chams_fake.c_str(),
	xor_strs::chams_viewmodel.c_str(),
	xor_strs::chams_wpn.c_str(),
	xor_strs::chams_attachments.c_str(),
};

const char* team_models[]
{
	xor_strs::chams_visible.c_str(),
	xor_strs::chams_xqz.c_str(),
};

const char* hitsound[]
{
	xor_strs::aa_disabled.c_str(),
	xor_strs::sound_metallic.c_str(),
	xor_strs::sound_tap.c_str(),
};

const char* boxes[]
{
	xor_strs::box_default.c_str(),
	xor_strs::box_thin.c_str(),
};

const char* ragdoll_gravities[]
{
	xor_strs::buybot_none.c_str(),
	xor_strs::ragdoll_away.c_str(),
	xor_strs::ragdoll_fly.c_str(),
};

const char* target_selection[]
{
	xor_strs::target_distance.c_str(),
	xor_strs::target_damage.c_str(),
};

const char* agents[]
{
	xor_strs::agent_default.c_str(),
	xor_strs::agent_danger_a.c_str(),
	xor_strs::agent_danger_b.c_str(),
	xor_strs::agent_danger_c.c_str(),
	xor_strs::agent_cmdr_davida.c_str(),
	xor_strs::agent_cmdr_frank.c_str(),
	xor_strs::agent_cmdr_lieutenant.c_str(),
	xor_strs::agent_cmdr_michael.c_str(),
	xor_strs::agent_cmdr_operator.c_str(),
	xor_strs::agent_cmdr_spec_agent_ava.c_str(),
	xor_strs::agent_cmdr_markus.c_str(),
	xor_strs::agent_cmdr_sous.c_str(),
	xor_strs::agent_cmdr_chem_haz.c_str(),
	xor_strs::agent_cmdr_chef_d.c_str(),
	xor_strs::agent_cmdr_aspirant.c_str(),
	xor_strs::agent_cmdr_officer.c_str(),
	xor_strs::agent_cmdr_d_sq.c_str(),
	xor_strs::agent_cmdr_b_sq.c_str(),
	xor_strs::agent_cmdr_seal_team6.c_str(),
	xor_strs::agent_cmdr_bunkshot.c_str(),
	xor_strs::agent_cmdr_lt_commander.c_str(),
	xor_strs::agent_cmdr_bunkshot2.c_str(),
	xor_strs::agent_cmdr_3rd_commando.c_str(),
	xor_strs::agent_cmdr_two_times_.c_str(),
	xor_strs::agent_cmdr_two_times_2.c_str(),
	xor_strs::agent_cmdr_premeiro.c_str(),
	xor_strs::agent_cmdr_cmdr.c_str(),
	xor_strs::agent_cmdr_1st_le.c_str(),
	xor_strs::agent_cmdr_john_van.c_str(),
	xor_strs::agent_cmdr_bio_haz.c_str(),
	xor_strs::agent_cmdr_sergeant.c_str(),
	xor_strs::agent_cmdr_chem_haz__.c_str(),
	xor_strs::agent_cmdr_farwlo.c_str(),
	xor_strs::agent_cmdr_getaway_sally.c_str(),
	xor_strs::agent_cmdr_getaway_number_k.c_str(),
	xor_strs::agent_cmdr_getaway_little_kev.c_str(),
	xor_strs::agent_cmdr_safecracker.c_str(),
	xor_strs::agent_cmdr_bloody_darryl.c_str(),
	xor_strs::agent_cmdr_bloody_loud.c_str(),
	xor_strs::agent_cmdr_bloody_royale.c_str(),
	xor_strs::agent_cmdr_bloody_skullhead.c_str(),
	xor_strs::agent_cmdr_bloody_silent.c_str(),
	xor_strs::agent_cmdr_bloody_miami.c_str(),
	xor_strs::agent_street_solider.c_str(),
	xor_strs::agent_solider.c_str(),
	xor_strs::agent_slingshot.c_str(),
	xor_strs::agent_enforcer.c_str(),
	xor_strs::agent_mr_muhlik.c_str(),
	xor_strs::agent_prof_shahmat.c_str(),
	xor_strs::agent_prof_osiris.c_str(),
	xor_strs::agent_prof_ground_rebek.c_str(),
	xor_strs::agent_prof_elite_muhlik.c_str(),
	xor_strs::agent_prof_trapper.c_str(),
	xor_strs::agent_prof_trapper_aggressor.c_str(),
	xor_strs::agent_prof_vypa_sista.c_str(),
	xor_strs::agent_prof_col_magnos.c_str(),
	xor_strs::agent_prof_crasswater.c_str(),
	xor_strs::agent_prof_crasswater_forgotten.c_str(),
	xor_strs::agent_prof_solman.c_str(),
	xor_strs::agent_prof_romanov.c_str(),
	xor_strs::agent_prof_blackwolf.c_str(),
	xor_strs::agent_prof_maximus.c_str(),
	xor_strs::agent_prof_dragomir.c_str(),
	xor_strs::agent_prof_rezan.c_str(),
	xor_strs::agent_prof_rezan_red.c_str(),
	xor_strs::agent_prof_dragomir2.c_str(),
	xor_strs::agent_gign.c_str(),
	xor_strs::agent_gign_a.c_str(),
	xor_strs::agent_gign_b.c_str(),
	xor_strs::agent_gign_c.c_str(),
	xor_strs::agent_gign_d.c_str(),
	xor_strs::agent_pirate.c_str(),
	xor_strs::agent_pirate_a.c_str(),
	xor_strs::agent_pirate_b.c_str(),
	xor_strs::agent_pirate_c.c_str(),
	xor_strs::agent_pirate_d.c_str(),
	xor_strs::sky_custom.c_str(),
};

const char* masks[]
{
	xor_strs::mask_none.c_str(),
	xor_strs::mask_battle.c_str(),
	xor_strs::mask_hoxton.c_str(),
	xor_strs::mask_doll.c_str(),
	xor_strs::mask_skull.c_str(),
	xor_strs::mask_samurai.c_str(),
	xor_strs::mask_evil_clown.c_str(),
	xor_strs::mask_wolf.c_str(),
	xor_strs::mask_sheep.c_str(),
	xor_strs::mask_bunny_gold.c_str(),
	xor_strs::mask_anaglyph.c_str(),
	xor_strs::mask_kabuki_doll.c_str(),
	xor_strs::mask_dallas.c_str(),
	xor_strs::mask_pumpkin.c_str(),
	xor_strs::mask_sheep_bloody.c_str(),
	xor_strs::mask_devil_plastic.c_str(),
	xor_strs::mask_boar.c_str(),
	xor_strs::mask_chains.c_str(),
	xor_strs::mask_tiki.c_str(),
	xor_strs::mask_bunny.c_str(),
	xor_strs::mask_sheep_gold.c_str(),
	xor_strs::mask_zombie_plastic.c_str(),
	xor_strs::mask_chicken.c_str(),
	xor_strs::mask_skull_gold.c_str(),
	xor_strs::mask_demon_man.c_str(),
	xor_strs::mask_engineer.c_str(),
	xor_strs::mask_heavy.c_str(),
	xor_strs::mask_medic.c_str(),
	xor_strs::mask_pyro.c_str(),
	xor_strs::mask_scout.c_str(),
	xor_strs::mask_sniper.c_str(),
	xor_strs::mask_solider.c_str(),
	xor_strs::mask_spy.c_str(),
	xor_strs::mask_holiday_light.c_str(),
};

const char* skyboxes[]
{
	xor_strs::aa_default.c_str(),
	xor_strs::sky_tibet.c_str(),
	xor_strs::sky_bagage.c_str(),
	xor_strs::sky_italy.c_str(),
	xor_strs::sky_jungle.c_str(),
	xor_strs::sky_office.c_str(),
	xor_strs::sky_daylight.c_str(),
	xor_strs::sky_daylight2.c_str(),
	xor_strs::sky_vertigo_blue.c_str(),
	xor_strs::sky_vertigo.c_str(),
	xor_strs::sky_day.c_str(),
	xor_strs::sky_nuke_bank.c_str(),
	xor_strs::sky_venice.c_str(),
	xor_strs::sky_daylight3.c_str(),
	xor_strs::sky_daylight4.c_str(),
	xor_strs::sky_cloudy.c_str(),
	xor_strs::sky_night.c_str(),
	xor_strs::sky_nightb.c_str(),
	xor_strs::sky_night_flat.c_str(),
	xor_strs::sky_dust.c_str(),
	xor_strs::sky_vietnam.c_str(),
	xor_strs::sky_lunacy.c_str(),
	xor_strs::sky_embassy.c_str(),
	xor_strs::sky_custom.c_str(),
};

const char* glove_models[]
{
	xor_strs::glove_default.c_str(),
	xor_strs::glove_bloodhound.c_str(),
	xor_strs::glove_sporty.c_str(),
	xor_strs::glove_slick.c_str(),
	xor_strs::glove_leather_wrap.c_str(),
	xor_strs::glove_motorcycle.c_str(),
	xor_strs::glove_specialist.c_str(),
	xor_strs::glove_hydra.c_str(),
};

const char* glove_skins[]
{
	xor_strs::glove_skin_charred.c_str(),
	xor_strs::glove_skin_snakebite.c_str(),
	xor_strs::glove_skin_bronzed.c_str(),
	xor_strs::glove_skin_leather.c_str(),
	xor_strs::glove_skin_spruce.c_str(),
	xor_strs::glove_skin_lunar.c_str(),
	xor_strs::glove_skin_convoy.c_str(),
	xor_strs::glove_skin_crimson.c_str(),
	xor_strs::glove_skin_superconductor.c_str(),
	xor_strs::glove_skin_arid.c_str(),
	xor_strs::glove_skin_slaugher.c_str(),
	xor_strs::glove_skin_eclipse.c_str(),
	xor_strs::glove_skin_spearmint.c_str(),
	xor_strs::glove_skin_boom.c_str(),
	xor_strs::glove_skin_coolmint.c_str(),
	xor_strs::glove_skin_forest.c_str(),
	xor_strs::glove_skin_crimson_kimono.c_str(),
	xor_strs::glove_skin_emerald_web.c_str(),
	xor_strs::glove_skin_foundation.c_str(),
	xor_strs::glove_skin_badlands.c_str(),
	xor_strs::glove_skin_pandora.c_str(),
	xor_strs::glove_skin_hedge.c_str(),
	xor_strs::glove_skin_guerilla.c_str(),
	xor_strs::glove_skin_diamondback.c_str(),
	xor_strs::glove_skin_king.c_str(),
	xor_strs::glove_skin_imperial.c_str(),
	xor_strs::glove_skin_overtake.c_str(),
	xor_strs::glove_skin_racing.c_str(),
	xor_strs::glove_skin_amphibious.c_str(),
	xor_strs::glove_skin_bronze.c_str(),
	xor_strs::glove_skin_omega.c_str(),
	xor_strs::glove_skin_vice.c_str(),
	xor_strs::glove_skin_pow.c_str(),
	xor_strs::glove_skin_turtle.c_str(),
	xor_strs::glove_skin_transport.c_str(),
	xor_strs::glove_skin_polygon.c_str(),
	xor_strs::glove_skin_cobalt.c_str(),
	xor_strs::glove_skin_overprint.c_str(),
	xor_strs::glove_skin_duct.c_str(),
	xor_strs::glove_skin_arboreal.c_str(),
	xor_strs::glove_skin_emerald.c_str(),
	xor_strs::glove_skin_mangrove.c_str(),
	xor_strs::glove_skin_rattler.c_str(),
	xor_strs::glove_skin_case.c_str(),
	xor_strs::glove_skin_crimson_web.c_str(),
	xor_strs::glove_skin_buñkshot.c_str(),
	xor_strs::glove_skin_fade.c_str(),
	xor_strs::glove_skin_mogul.c_str(),
};

const char* tracers[]
{
	xor_strs::tracer_laser.c_str(),
	xor_strs::tracer_beam.c_str(),
	xor_strs::tracer_white.c_str(),
	xor_strs::tracer_line.c_str(),
	xor_strs::tracer_glow.c_str(),
};

void c_menu::draw_ui_items()
{
	auto window_pos = get_window_pos();
	auto prev_pos = ImGui::GetCursorPos();

	auto new_pos = ImVec2(16, 92);
	ImGui::SetCursorScreenPos(window_pos + new_pos);

	auto list = get_draw_list();

	ImRect window_bb = ImRect(window_pos + ImVec2(16, 92), window_pos + ImVec2(604, 510));
	ImGui::PushClipRect(window_bb.Min, window_bb.Max, false);

	float old_alpha = get_alpha();

	static int prev_sel = 0;
	if (tab_selector != prev_sel)
	{
		for (auto& a : item_animations)
		{
			a.second.reset();
			tab_alpha = 0.f;
		}

		prev_sel = tab_selector;
	}

	// change alpha everytime user clicks on new tab
	create_animation(tab_alpha, g_cfg.misc.menu && tab_selector == prev_sel, 0.2f, skip_disable | lerp_animation);

	alpha = tab_alpha;
	control_width = 285.f;
	control_height = 48.f;

	auto render_warning_message = [&](const std::string& type, const std::string& type2)
	{
		ImGui::PushFont(RENDER->fonts.dmg.get());

		auto old_pos = ImGui::GetCursorPos();

#ifdef LEGACY
		auto text = /*XOR("Please turn off ") + type +*/ type2 + XOR(" is not available on legacy!");
#else
		auto text = /*XOR("Please turn off ") + type +*/ XOR("Currently ") + type2 + XOR(" is under construction!");
#endif
		auto text_size = ImGui::CalcTextSize(text.c_str());

		auto half_text_size = ImVec2(text_size.x / 2.f, text_size.y / 2.f);
		auto image_size = ImVec2(32, 32);

		auto half_window = ((window_bb.Min + window_bb.Max) - ImVec2(0.f, image_size.y * 2.f)) / 2.f;
		auto half_image = image_size / 2.f;

		if (warning_texture)
			list->AddImage((void*)warning_texture, half_window - half_image, half_window + half_image, ImVec2(0, 0), ImVec2(1, 1), c_color(255, 255, 255, 150 * alpha).as_imcolor());

		ImGui::SetCursorScreenPos((window_bb.Min + window_bb.Max) * 0.5f - half_text_size + ImVec2(0.f, 40.f));

		ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.6f, 0.6f, 0.6f, 0.6f * alpha));
		ImGui::Text(text.c_str());
		ImGui::PopStyleColor();

		ImGui::PopFont();
		ImGui::SetCursorPos(old_pos);
	};

	if (tab_selector == 6)
	{
		if (!update_configs)
		{
			refresh_configs();
			update_configs = true;
		}
	}
	else
		update_configs = false;

	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
	ImGui::BeginChild(CXOR("##tab_child"), ImVec2(588.f, 418.f), false);
	ImGui::PopStyleVar();
	ImGui::SetCursorScreenPos(window_pos + new_pos);
	{
		switch (tab_selector)
		{
		case 0:
		{
			ImGui::Columns(2, 0, false);
			ImGui::SetColumnOffset(1, (tab_selector >= 2 && tab_selector <= 4) ? 273 : 303);
			{
				auto& weapon = g_cfg.rage.weapon[g_cfg.rage.group_type];

				begin_child(CXOR("Choose your weapon"))
				{
					bind_combo(CXOR("##rage_weapon_group"), CXOR(""), &g_cfg.rage.group_type, weapon_configs, IM_ARRAYSIZE(weapon_configs));

					if (g_cfg.rage.group_type > 0)
					{
						auto name = XOR("Enable config##group_") + std::to_string(g_cfg.rage.group_type);
						checkbox(name.c_str(), &g_cfg.rage.weapon[g_cfg.rage.group_type].enable);
					}
				}
				end_child;

				begin_child(CXOR("Main"))
				{
					// Enable owns the gear with auto fire / anti aim correction / dormant aimbot
					bind_checkbox(CXOR("rage_enable"), CXOR("Enable"), &g_cfg.rage.enable, settings_main);

					// Double tap owns the gear with the defensive mode and the speed
					bind_checkbox(CXOR("rage_dt"), CXOR("Double tap"), &g_cfg.rage.double_tap, settings_double_tap);
					bind_checkbox(CXOR("rage_hs"), CXOR("Hide shot"), &g_cfg.rage.hide_shots);

					bind_checkbox(CXOR("Auto peek##rage"), CXOR("Auto peek"), &g_cfg.misc.auto_peek);
					if (g_cfg.misc.auto_peek)
					{
						color_picker(CXOR("Start color##peek"), g_cfg.misc.autopeek_clr);
						color_picker(CXOR("Move color##peek"), g_cfg.misc.autopeek_clr_back);
						bind_checkbox(CXOR("Return on key release"), CXOR("Return on key release"), &g_cfg.misc.retrack_peek);
					}
				}
				end_child;

				begin_child(CXOR("Extra"))
				{
					std::vector< std::string > aim_modes = { CXOR("Off"), CXOR("Prefer"), CXOR("Force") };

					bind_combo(CXOR("extra_body"), CXOR("Body aim"), weapon.body_aim, aim_modes);
					bind_combo(CXOR("extra_safe"), CXOR("Safe points"), weapon.safe_point, aim_modes);
				}
				end_child;
			}
			ImGui::NextColumn();
			{
				auto& weapon = g_cfg.rage.weapon[g_cfg.rage.group_type];

				begin_child(CXOR("Hitscan"))
				{
					bind_multi_combo(CXOR("hc_hitbox"), CXOR("Hitbox"), weapon.hitboxes,
						{ CXOR("Head"), CXOR("Chest"), CXOR("Stomach"), CXOR("Pelvis"), CXOR("Arms"), CXOR("Legs") });

					// Multipoint owns the gear with the head / body point amount
					bind_multi_combo(CXOR("hc_multipoint"), CXOR("Multipoint"), weapon.multipoint,
						{ CXOR("Head"), CXOR("Chest"), CXOR("Stomach"), CXOR("Pelvis"), CXOR("Arms"), CXOR("Legs") }, settings_multipoint);
				}
				end_child;

				begin_child(CXOR("Accuracy"))
				{
					if (g_cfg.rage.group_type == global || g_cfg.rage.group_type == auto_snipers
						|| g_cfg.rage.group_type == scout || g_cfg.rage.group_type == awp)
						bind_checkbox(CXOR("acc_scope"), CXOR("Auto scope"), &weapon.auto_scope);

					bind_slider(CXOR("acc_hitchance"), CXOR("Hitchance"), &weapon.hitchance, 0, 100, CXOR("%d%%"));
					bind_slider(CXOR("acc_mindamage"), CXOR("Min damage"), &weapon.mindamage, 1, 120, CXOR("%d"));

					bind_checkbox(CXOR("acc_quickstop"), CXOR("Quick stop"), &weapon.quick_stop);
					bind_multi_combo(CXOR("acc_qs_options"), CXOR("Options##quick_stop"), weapon.quick_stop_options,
						{ CXOR("Early"), CXOR("Between shots"), CXOR("Force accuracy"), CXOR("In air") });
				}
				end_child;

				begin_child(CXOR("Ping spike"))
				{
					bind_slider(CXOR("spike_amt"), CXOR("Ping spike"), &g_cfg.rage.spike_amt, 0, (int)(HACKS->max_unlag * 1000.f), CXOR("%d%%"));
				}
				end_child;
			}
		}
		break;
	case 1:
		{
			render_warning_message("", XOR("legit"));
		}
		break;
		case 2:
		{
			static int selectorAA = 0;
			draw_sub_tabs(selectorAA, anti_hit_tabs);

			static int prev_sub_selAA = 0;
			if (selectorAA != prev_sub_selAA)
			{
				for (auto& a : item_animations)
				{
					a.second.reset();
					subtab_alpha2 = 0.f;
				}

				prev_sub_selAA = selectorAA;
			}

			create_animation(subtab_alpha2, g_cfg.misc.menu && selectorAA == prev_sub_selAA, 0.2f, skip_disable | lerp_animation);
			alpha = subtab_alpha2 * tab_alpha;

			ImGui::SetCursorScreenPos(get_window_pos() + ImVec2(78.f, 92.f));
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
			ImGui::BeginChild(CXOR("subtab_aa"), ImVec2(526.f, 418.f), false);
			ImGui::PopStyleVar();
			ImGui::SetCursorScreenPos(get_window_pos() + ImVec2(78.f, 92.f));
			switch (selectorAA)
			{
			case 0:
			{
				ImGui::Columns(2, 0, false);
				ImGui::SetColumnOffset(1, (tab_selector >= 2 && tab_selector <= 4) ? 273 : 303);
				{
					begin_child(CXOR("Main"))
					{
						bind_checkbox(CXOR("Enable##antiaim"), CXOR("Enable"), &g_cfg.antihit.enable);
						bind_checkbox(CXOR("At targets##antiaim"), CXOR("At targets"), &g_cfg.antihit.at_targets);

						bind_combo(CXOR("Pitch"), CXOR("Pitch"), &g_cfg.antihit.pitch, aa_pitch, IM_ARRAYSIZE(aa_pitch));
						bind_combo(CXOR("Yaw"), CXOR("Yaw"), &g_cfg.antihit.yaw, aa_yaw, IM_ARRAYSIZE(aa_yaw));
						bind_slider(CXOR("Yaw add"), CXOR("Yaw add"), &g_cfg.antihit.yaw_add, -180, 180);

						bind_combo(CXOR("Yaw jitter"), CXOR("Yaw jitter"), &g_cfg.antihit.jitter_mode, aa_jitter_yaw, IM_ARRAYSIZE(aa_jitter_yaw));
						if (g_cfg.antihit.jitter_mode > 0)
							bind_slider(CXOR("Range##jitter"), CXOR("Range"), &g_cfg.antihit.jitter_range, -180, 180);

						bind_checkbox(CXOR("Edge yaw##aa"), CXOR("Edge yaw"), &g_cfg.antihit.active_edge);
						bind_checkbox(CXOR("Freestanding##aa"), CXOR("Freestanding"), &g_cfg.antihit.freestand);

						bind_checkbox(CXOR("Manual left##aa"), CXOR("Manual left"), &g_cfg.antihit.manual_left);
						bind_checkbox(CXOR("Manual right##aa"), CXOR("Manual right"), &g_cfg.antihit.manual_right);
						bind_checkbox(CXOR("Manual back##aa"), CXOR("Manual back"), &g_cfg.antihit.manual_back);
					}
					end_child;
				}
				ImGui::NextColumn();
				{
					begin_child(CXOR("Fake angle"))
					{
						bind_checkbox(CXOR("Enable##fake_angle"), CXOR("Enable"), &g_cfg.antihit.desync);
						bind_checkbox(CXOR("Inverter##aa"), CXOR("Inverter"), &g_cfg.antihit.inverter);
						#ifndef LEGACY
						bind_combo(CXOR("Fake type"), CXOR("Fake type"), &g_cfg.antihit.desync_mode, aa_desync_type, IM_ARRAYSIZE(aa_desync_type));
						bind_slider(CXOR("Left amount##desync"), CXOR("Left amount"), &g_cfg.antihit.desync_left, 0, 58, CXOR("%d"));
						bind_slider(CXOR("Right amount##desync"), CXOR("Right amount"), &g_cfg.antihit.desync_right, 0, 58, CXOR("%d"));
						#else
						bind_slider(CXOR("LBY Delta##desync"), CXOR("LBY Delta"), &g_cfg.antihit.desync_left, 0, 180, CXOR("%d"));
						#endif
					}
					end_child;

						#ifndef LEGACY
					begin_child(CXOR("Extended fake"))
					{
						bind_checkbox(CXOR("Enable##distortion"), CXOR("Enable"), &g_cfg.antihit.distortion);
						bind_checkbox(CXOR("Force extend##aa"), CXOR("Force extend"), &g_cfg.antihit.force_extend);

						bind_slider(CXOR("Amount##body_lean"), CXOR("Amount"), &g_cfg.antihit.distortion_range, 0, 100, CXOR("%d%%"));
						bind_slider(CXOR("Height##body_lean"), CXOR("Height"), &g_cfg.antihit.distortion_pitch, 0, 50);
					}
					end_child;
						#endif
				}
			}
			break;
			case 1:
			{
				ImGui::Columns(2, 0, false);
				ImGui::SetColumnOffset(1, (tab_selector >= 2 && tab_selector <= 4) ? 273 : 303);
				{
						#ifndef LEGACY
					begin_child(CXOR("Defensive Anti-Aims"))
					{
						bind_checkbox(CXOR("Change pitch##antiaim"), CXOR("Change pitch"), &g_cfg.antihit.def_pitch);
						bind_checkbox(CXOR("Change yaw##antiaim"), CXOR("Change yaw"), &g_cfg.antihit.def_yaw);

						bind_combo(CXOR("Defensive type##antiaim"), CXOR("Defensive type"), &g_cfg.antihit.def_aa_mode, defensive_aa_mode, IM_ARRAYSIZE(defensive_aa_mode));
					}
					end_child;
						#endif
				}
			}
			break;
			case 2:
			{
				ImGui::Columns(2, 0, false);
				ImGui::SetColumnOffset(1, (tab_selector >= 2 && tab_selector <= 4) ? 273 : 303);
				{
					begin_child(CXOR("Fake lag"))
					{
						bind_checkbox(CXOR("Enable##fakelag"), CXOR("Enable"), &g_cfg.antihit.fakelag);

						bind_multi_combo(CXOR("Conditions##fakelag"), CXOR("Conditions"), g_cfg.antihit.fakelag_conditions,
							{
							  XOR("Standing"),
							  XOR("Moving"),
							  XOR("Air"),
							});

						bind_slider(CXOR("Limit"), CXOR("Limit"), &g_cfg.antihit.fakelag_limit, 1, HACKS->max_choke ? HACKS->max_choke + 1 : 15, CXOR("%d ticks"));

						bind_checkbox(CXOR("Fluctuate in air##fakelag"), CXOR("Fluctuate in air"), &g_cfg.antihit.fluctiate_in_air);
					}
					end_child;

						#ifndef LEGACY
					begin_child(CXOR("Enhancement"))
					{
						bind_checkbox(CXOR("Randomize yaw jitter"), CXOR("Randomize yaw jitter"), &g_cfg.antihit.random_jitter);
						bind_checkbox(CXOR("Randomize fake jitter"), CXOR("Randomize fake jitter"), &g_cfg.antihit.random_dsy);
						bind_checkbox(CXOR("Randomize fake amount"), CXOR("Randomize fake amount"), &g_cfg.antihit.random_amount);
					}
					end_child;
						#endif
				}
				ImGui::NextColumn();
				{
					begin_child(CXOR("Movement"))
					{
						bind_checkbox(CXOR("Fake duck##aa"), CXOR("Fake duck"), &g_cfg.misc.fake_duck);
						bind_checkbox(CXOR("Slow walk##aa"), CXOR("Slow walk"), &g_cfg.misc.slow_walk);
					}
					end_child;
				}
			}
			break;
			}
			ImGui::EndChild(false);
		}
		break;
		case 3:
		{
			static int selector = 0;
			draw_sub_tabs(selector, visual_tabs);

			ESP_PREVIEW->target = -1;

			static int prev_sub_sel = 0;
			if (selector != prev_sub_sel)
			{
				for (auto& a : item_animations)
				{
					a.second.reset();
					subtab_alpha = 0.f;
				}

				prev_sub_sel = selector;
			}

			create_animation(subtab_alpha, g_cfg.misc.menu && selector == prev_sub_sel, 0.2f, skip_disable | lerp_animation);
			alpha = subtab_alpha * tab_alpha;

			ImGui::SetCursorScreenPos(get_window_pos() + ImVec2(78.f, 92.f));
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
			ImGui::BeginChild(CXOR("subtab_vis"), ImVec2(526.f, 418.f), false);
			ImGui::PopStyleVar();
			ImGui::SetCursorScreenPos(get_window_pos() + ImVec2(78.f, 92.f));
			switch (selector)
			{
			case 0:
			{
				ImGui::Columns(2, 0, false);
				ImGui::SetColumnOffset(1, (tab_selector >= 2 && tab_selector <= 4) ? 273 : 303);
				{
					begin_child("General ");
					{
						auto& enemy_esp = g_cfg.visuals.esp[esp_enemy];
						bind_checkbox(CXOR("Enable##esp_enemy"), CXOR("Enable"), &enemy_esp.enable);
					}
					end_child;

					begin_child(CXOR("Preview "));
					{
						auto& enemy_esp = g_cfg.visuals.esp[esp_enemy];
						ESP_PREVIEW->draw_menu_preview(0);
						bind_multi_combo(CXOR("Elements##esp_enemy"), CXOR("Elements"), enemy_esp.elements,
							{
							  XOR("Box"),
							  XOR("Name"),
							  XOR("Health"),
							  XOR("Icon"),
							  XOR("Weapon"),
							  XOR("Ammo"),
							  XOR("Flags"),
							  XOR("OOF Arrow"),
							  XOR("Glow"),
#if _DEBUG || ALPHA || BETA
							  XOR("Resolver mode"),
#endif
							});

						if (enemy_esp.elements & 1)
							color_picker(CXOR("Box color##esp_enemy"), enemy_esp.colors.box);

						if (enemy_esp.elements & 2)
							color_picker(CXOR("Name color##esp_enemy"), enemy_esp.colors.name);

						if (enemy_esp.elements & 4)
							color_picker(CXOR("Health color##esp_enemy"), enemy_esp.colors.health);

						if (enemy_esp.elements & 8 || enemy_esp.elements & 16)
							color_picker(CXOR("Weapon color##esp_enemy"), enemy_esp.colors.weapon);

						if (enemy_esp.elements & 32)
							color_picker(CXOR("Ammo color##esp_enemy"), enemy_esp.colors.ammo_bar);

						if (enemy_esp.elements & 256)
							color_picker(CXOR("Glow color##esp_enemy"), enemy_esp.colors.glow);

					}
					end_child;

				}
				ImGui::NextColumn();
				{
					begin_child(CXOR("Chams  "));
					{
						static int chams_model = 0;

						bind_combo(CXOR("Type"), CXOR("Type"), &chams_model, enemy_models, IM_ARRAYSIZE(enemy_models));

						auto& enemy_config = g_cfg.visuals.chams[chams_model];

						bind_checkbox(CXOR("Enable"), CXOR("Enable"), &enemy_config.enable);
						if (chams_model == 2)
							bind_checkbox(CXOR("Full history"), CXOR("Full history"), &g_cfg.visuals.show_all_history);

						bind_combo(CXOR("Material"), CXOR("Material"), &enemy_config.material, vis_chams_type, IM_ARRAYSIZE(vis_chams_type));
						color_picker(CXOR("Material color"), enemy_config.main_color);
						if (enemy_config.material == 4)
						{
							bind_slider(CXOR("Fill"), CXOR("Fill"), &enemy_config.glow_fill, 0, 100, CXOR("%d%%"));
							color_picker(CXOR("Glow color"), enemy_config.glow_color);
						}

						if (chams_model == 3)
							bind_slider(CXOR("Shot duration"), CXOR("Shot duration"), &enemy_config.shot_duration, 1, 10, CXOR("%d s"));

						if (enemy_config.material == 6)
							input_text(CXOR("Sprite path"), enemy_config.chams_sprite, 128);
					}
					end_child;


					auto& enemy_esp = g_cfg.visuals.esp[esp_enemy];

					begin_child(CXOR("Player OOF "));
					{
						bind_slider(CXOR("Distance  "), CXOR("Distance  "), &enemy_esp.offscreen_dist, 1, 450, CXOR("%d ft"));
						bind_slider(CXOR("Size  "), CXOR("Size  "), &enemy_esp.offscreen_size, 5, 25, CXOR("%d px"));
						color_picker(CXOR("Color##esp_enemy_arrow"), enemy_esp.colors.offscreen_arrow);
						color_picker(CXOR("Outline color##esp_enemy_arrow"), enemy_esp.colors.offscreen_arrow_outline);
					}
					end_child;

					begin_child(CXOR("Bullet tracers"));
					{
						bool enemy_tracer_on = (g_cfg.misc.tracers & 1u) != 0;
						bind_checkbox(CXOR("Bullet tracers##enemy"), CXOR("Bullet tracers"), &enemy_tracer_on);
						g_cfg.misc.tracers = (g_cfg.misc.tracers & ~1u) | (enemy_tracer_on ? 1u : 0u);

						if (enemy_tracer_on)
						{
							bind_combo(CXOR("Tracer type##enemy"), CXOR("Tracer type"), &g_cfg.misc.tracer_type, tracers, IM_ARRAYSIZE(tracers));
							bind_slider(CXOR("Bullet size##enemy"), CXOR("Bullet size"), &g_cfg.misc.bullet_size, 0, 10);
							color_picker(CXOR("Enemy tracer"), g_cfg.misc.trace_clr[0]);
						}
					}
					end_child;
				}
			}
			break;

			case 1:
			{
				ImGui::Columns(2, 0, false);
				ImGui::SetColumnOffset(1, (tab_selector >= 2 && tab_selector <= 4) ? 273 : 303);
				{
					begin_child("General ");
					{
						auto& team_esp = g_cfg.visuals.esp[esp_teammate];
						bind_checkbox(CXOR("Enable##esp_teammate"), CXOR("Enable"), &team_esp.enable);
					}
					end_child;

					begin_child(CXOR("Preview "));
					{
						auto& team_esp = g_cfg.visuals.esp[esp_teammate];
						ESP_PREVIEW->draw_menu_preview(1);
						bind_multi_combo(CXOR("Elements##esp_teammate"), CXOR("Elements"), team_esp.elements,
							{
							  XOR("Box"),
							  XOR("Name"),
							  XOR("Health"),
							  XOR("Icon"),
							  XOR("Weapon"),
							  XOR("Ammo"),
							  XOR("Flags"),
							  XOR("OOF Arrow"),
							  XOR("Glow"),
#if _DEBUG || ALPHA || BETA
							  XOR("Resolver mode"),
#endif
							});

						if (team_esp.elements & 1)
							color_picker(CXOR("Box color##esp_teammate"), team_esp.colors.box);

						if (team_esp.elements & 2)
							color_picker(CXOR("Name color##esp_teammate"), team_esp.colors.name);

						if (team_esp.elements & 4)
							color_picker(CXOR("Health color##esp_teammate"), team_esp.colors.health);

						if (team_esp.elements & 8 || team_esp.elements & 16)
							color_picker(CXOR("Weapon color##esp_teammate"), team_esp.colors.weapon);

						if (team_esp.elements & 32)
							color_picker(CXOR("Ammo color##esp_teammate"), team_esp.colors.ammo_bar);

						if (team_esp.elements & 256)
							color_picker(CXOR("Glow color##esp_teammate"), team_esp.colors.glow);

					}
					end_child;

				}
				ImGui::NextColumn();
				{
					begin_child(CXOR("Chams  "));
					{
						static int chams_team_model = 0;
						static const int team_chams_slots[] = { c_team_vis, c_team_xqz };

						bind_combo(CXOR("Type##team"), CXOR("Type"), &chams_team_model, team_models, IM_ARRAYSIZE(team_models));

						auto& team_config = g_cfg.visuals.chams[team_chams_slots[std::clamp(chams_team_model, 0, 1)]];

						bind_checkbox(CXOR("Enable##team"), CXOR("Enable"), &team_config.enable);

						bind_combo(CXOR("Material##team"), CXOR("Material"), &team_config.material, vis_chams_type, IM_ARRAYSIZE(vis_chams_type));
						color_picker(CXOR("Material color##team"), team_config.main_color);
						if (team_config.material == 4)
						{
							bind_slider(CXOR("Fill##team"), CXOR("Fill"), &team_config.glow_fill, 0, 100, CXOR("%d%%"));
							color_picker(CXOR("Glow color##team"), team_config.glow_color);
						}

						if (team_config.material == 6)
							input_text(CXOR("Sprite path##team"), team_config.chams_sprite, 128);
					}
					end_child;


				}
			}
			break;

			case 2:
			{
				ImGui::Columns(2, 0, false);
				ImGui::SetColumnOffset(1, (tab_selector >= 2 && tab_selector <= 4) ? 273 : 303);
				{

					begin_child(CXOR("Crosshair    "))
					{
						bind_checkbox(CXOR("Penetration crosshair"), CXOR("Penetration crosshair"), &g_cfg.misc.pen_xhair);
						bind_checkbox(CXOR("Force crosshair on sniper"), CXOR("Force crosshair on sniper"), &g_cfg.misc.snip_crosshair);
						bind_checkbox(CXOR("Fix zoom sensitivity"), CXOR("Fix zoom sensitivity"), &g_cfg.misc.fix_sensitivity);
					}
					end_child;
				}
				ImGui::NextColumn();
				{
					static int chams_local_model = 0;
					begin_child(CXOR("Chams    "))
					{

						bind_combo(CXOR("Type##local"), CXOR("Type"), &chams_local_model, local_models, IM_ARRAYSIZE(local_models));

						static const int local_chams_slots[] = { c_local, c_fake, c_viewmodel, c_wpn, c_attachments };
						auto& local_config = g_cfg.visuals.chams[local_chams_slots[std::clamp(chams_local_model, 0, 4)]];

						bind_checkbox(CXOR("Enable##local"), CXOR("Enable"), &local_config.enable);

						bind_checkbox(CXOR("Glow##local_player"), CXOR("Glow"), &g_cfg.visuals.local_glow);

						if (g_cfg.visuals.local_glow)
							color_picker(CXOR("Glow color##local_esp_glow"), g_cfg.visuals.local_glow_color);

						bind_combo(CXOR("Material##local"), CXOR("Material"), &local_config.material, vis_chams_type, IM_ARRAYSIZE(vis_chams_type));
						color_picker(CXOR("Material color##local"), local_config.main_color);
						if (local_config.material == 4)
						{
							bind_slider(CXOR("Fill##local"), CXOR("Fill"), &local_config.glow_fill, 0, 100, CXOR("%d%%"));
							color_picker(CXOR("Glow color##local"), local_config.glow_color);
						}

						if (local_config.material == 6)
							input_text(CXOR("Sprite path"), local_config.chams_sprite, 128);
					}

						if (chams_local_model == 4)
							bind_slider(CXOR("Attachments blend"), CXOR("Attachments blend"), &g_cfg.misc.attachments_amt, 0, 100, CXOR("%d%%"));
					end_child;

					begin_child(CXOR("Transparency"));
					{
						if (chams_local_model == 0)
						{
							bind_checkbox(CXOR("Local Player Transparency"), CXOR("Local Player Transparency"), &g_cfg.misc.local_transparency);
							bind_multi_combo(CXOR("Transparent objects"), CXOR("Transparent objects"), g_cfg.misc.local_transparency_objects, { XOR("Teammates"), XOR("Scope"), XOR("Grenades") });

							if (g_cfg.misc.local_transparency)
								bind_slider(CXOR("Transparency"), CXOR("Transparency"), &g_cfg.misc.local_transparency_amt, 0, 100, CXOR("%d%%"));
						}
					}
					end_child;

					begin_child(CXOR("Bullet tracers"));
					{
						bool local_tracer_on = (g_cfg.misc.tracers & 4u) != 0;
						bind_checkbox(CXOR("Bullet tracers##local"), CXOR("Bullet tracers"), &local_tracer_on);
						g_cfg.misc.tracers = (g_cfg.misc.tracers & ~4u) | (local_tracer_on ? 4u : 0u);

						if (local_tracer_on)
						{
							bind_combo(CXOR("Tracer type##local"), CXOR("Tracer type"), &g_cfg.misc.tracer_type, tracers, IM_ARRAYSIZE(tracers));
							bind_slider(CXOR("Bullet size##local"), CXOR("Bullet size"), &g_cfg.misc.bullet_size, 0, 10);
							color_picker(CXOR("Local tracer"), g_cfg.misc.trace_clr[2]);
						}
					}
					end_child;
				}
			}
			break;
			case 3:
			{
				ImGui::Columns(2, 0, false);
				ImGui::SetColumnOffset(1, (tab_selector >= 2 && tab_selector <= 4) ? 273 : 303);
				{
					begin_child(CXOR("General     "))
					{
						auto& weapon_esp = g_cfg.visuals.esp[esp_weapon];
						bind_checkbox(CXOR("Enable##esp_weapon"), CXOR("Enable"), &weapon_esp.enable);
						bind_multi_combo(CXOR("Elements##esp_weapon"), CXOR("Elements"), weapon_esp.elements,
							{
							  XOR("Box"),
							  XOR("Icon"),
							  XOR("Name"),
							  XOR("Ammo"),
							  XOR("Inferno"),
							  XOR("Smoke"),
							  XOR("Glow"),
							});

						if (weapon_esp.elements & 1)
							color_picker(CXOR("Box color##esp_weapon"), weapon_esp.colors.box);

						if (weapon_esp.elements & 2 || weapon_esp.elements & 4)
							color_picker(CXOR("Name color##esp_weapon"), weapon_esp.colors.name);

						if (weapon_esp.elements & 8)
							color_picker(CXOR("Ammo color##esp_weapon"), weapon_esp.colors.ammo_bar);

						if (weapon_esp.elements & 16)
							color_picker(CXOR("Inferno color##esp_weapon"), weapon_esp.colors.molotov_range);

						if (weapon_esp.elements & 32)
							color_picker(CXOR("Smoke color##esp_weapon"), weapon_esp.colors.smoke_range);

						if (weapon_esp.elements & 64)
							color_picker(CXOR("Glow color##esp_weapon"), weapon_esp.colors.glow);
					}
					end_child;
				}
				ImGui::NextColumn();
				{
					begin_child(CXOR("Predictions"))
					{
						bind_checkbox(CXOR("Projectile prediction"), CXOR("Projectile prediction"), &g_cfg.visuals.grenade_predict);
						if (g_cfg.visuals.grenade_predict)
							color_picker(CXOR("Prediction color"), g_cfg.visuals.predict_clr);

					}
					end_child;

					begin_child(CXOR("Warnings"))
					{
						bind_checkbox(CXOR("Projectile warning"), CXOR("Projectile warning"), &g_cfg.visuals.grenade_warning);
						bind_checkbox(CXOR("Warning line"), CXOR("Warning line"), &g_cfg.visuals.grenade_warning_line);
						color_picker(CXOR("Warning color"), g_cfg.visuals.warning_clr);
					}
					end_child;

					auto& weapon_esp = g_cfg.visuals.esp[esp_weapon];
					begin_child(CXOR("Prediction OOF "));
					{
						bind_checkbox(CXOR("Enable##esp_pred_arrow"), CXOR("Enable"), &weapon_esp.nade_offscreen);
						bind_slider(CXOR("Distance  "), CXOR("Distance  "), &weapon_esp.offscreen_dist, 1, 450, CXOR("%d ft"));
						bind_slider(CXOR("Size  "), CXOR("Size  "), &weapon_esp.offscreen_size, 5, 25, CXOR("%d px"));
						color_picker(CXOR("Color##esp_pred_arrow"), weapon_esp.colors.offscreen_arrow);
						color_picker(CXOR("Outline color##esp_pred_arrow"), weapon_esp.colors.offscreen_arrow_outline);
					}
					end_child;
				}
			}
			break;
			case 4:
			{
				ImGui::Columns(2, 0, false);
				ImGui::SetColumnOffset(1, (tab_selector >= 2 && tab_selector <= 4) ? 273 : 303);
				{
					begin_child(CXOR("Sky & props"))
					{
						bind_combo(CXOR("Skybox"), CXOR("Skybox"), &g_cfg.misc.skybox, skyboxes, IM_ARRAYSIZE(skyboxes));
						bind_multi_combo(CXOR("Removals"), CXOR("Removals"), g_cfg.misc.removals,
							{
							XOR("Scope"),
							XOR("Visual recoil"),
							XOR("Post processing"),
							XOR("Smoke"),
							XOR("Flash"),
							XOR("Fog"),
							XOR("Shadows"),
							});
						if (g_cfg.misc.skybox == 23)
							input_text(CXOR("Sky name"), g_cfg.misc.skybox_name, 128);

						bind_slider(CXOR("Props alpha"), CXOR("Props alpha"), &g_cfg.misc.prop_alpha, 0, 100, CXOR("%d%%"));
					}
					end_child;

					begin_child(CXOR("Bloom"))
					{
						if (g_cfg.misc.world_modulation & 8u)
						{
							bind_slider(CXOR("Bloom scale"), CXOR("Bloom scale"), &g_cfg.misc.bloom_scale, 0, 5);
							bind_slider(CXOR("Exposure min"), CXOR("Exposure min"), &g_cfg.misc.exposure_min, 1, 10);
							bind_slider(CXOR("Exposure max"), CXOR("Exposure max"), &g_cfg.misc.exposure_max, 1, 10);
						}
					}
					end_child;

					begin_child(CXOR("Fog"))
					{
						if (g_cfg.misc.world_modulation & 16u)
						{
							bind_slider(CXOR("Fog start"), CXOR("Fog start"), &g_cfg.misc.fog_start, 0, 10000);
							color_picker(CXOR("Fog color"), g_cfg.misc.world_clr[fog], no_alpha_picker);
							bind_slider(CXOR("Fog end"), CXOR("Fog end"), &g_cfg.misc.fog_end, 0, 10000);
							bind_slider(CXOR("Density"), CXOR("Density"), &g_cfg.misc.fog_density, 0, 100, CXOR("%d%%"));
						}
					}
					end_child;
				}
				ImGui::NextColumn();
				{
					begin_child(CXOR("World modulation"))
					{
						bind_multi_combo(CXOR("Modifiers"), CXOR("Modifiers"), g_cfg.misc.world_modulation,
							{
							XOR("Night mode"),
							XOR("Sunset mode"),
							XOR("Fullbright"),
							XOR("Bloom"),
							XOR("Fog"),
							});

						// post_processing still reads the legacy bools
						g_cfg.misc.custom_bloom = (g_cfg.misc.world_modulation & 8u) != 0;
						g_cfg.misc.custom_fog = (g_cfg.misc.world_modulation & 16u) != 0;

						if (g_cfg.misc.world_modulation & 2u)
						{
							bind_slider(CXOR("Sun pitch"), CXOR("Sun pitch"), &g_cfg.misc.sunset_angle.x, -180, 180, CXOR("%d degrees"));
							bind_slider(CXOR("Sun yaw"), CXOR("Sun yaw"), &g_cfg.misc.sunset_angle.y, -180, 180, CXOR("%d degrees"));
							bind_slider(CXOR("Sun roll"), CXOR("Sun roll"), &g_cfg.misc.sunset_angle.z, -180, 180, CXOR("%d degrees"));
						}
					}
					end_child;

					begin_child(CXOR("Colors"))
					{
						if (g_cfg.misc.world_modulation & 1u)
						{
							color_picker(CXOR("World color"), g_cfg.misc.world_clr[world], no_alpha_picker);
							color_picker(CXOR("Props color"), g_cfg.misc.world_clr[props], no_alpha_picker);
							color_picker(CXOR("Skybox color"), g_cfg.misc.world_clr[sky], no_alpha_picker);
						}
						if (g_cfg.misc.world_modulation & 4u)
							color_picker(CXOR("Fullbright color"), g_cfg.misc.world_clr[lights], no_alpha_picker);
					}
					end_child;
				}
			}
			break;
			case 5:
			{
				ImGui::Columns(2, 0, false);
				ImGui::SetColumnOffset(1, (tab_selector >= 2 && tab_selector <= 4) ? 273 : 303);
				{
					begin_child(CXOR("World camera"))
					{
						bind_checkbox(CXOR("Thirdperson"), CXOR("Thirdperson"), &g_cfg.misc.thirdperson);
						bind_checkbox(CXOR("While dead"), CXOR("While dead"), &g_cfg.misc.thirdperson_dead);
						bind_slider(CXOR("Distance"), CXOR("Distance"), &g_cfg.misc.thirdperson_dist, 10, 300);
					}
					end_child;

					begin_child(CXOR("Viewmodel  "))
					{
						bind_slider(CXOR("Viewmodel FOV"), CXOR("Viewmodel FOV"), &g_cfg.misc.fovs[arms], 0, 30);
						bind_checkbox(CXOR("Show viewmodel in scope"), CXOR("Show viewmodel in scope"), &g_cfg.misc.viewmodel_scope);
						bind_slider(CXOR("Offset X"), CXOR("Offset X"), &g_cfg.misc.viewmodel_pos[0], -20, 20);
						bind_slider(CXOR("Offset Y"), CXOR("Offset Y"), &g_cfg.misc.viewmodel_pos[1], -20, 20);
						bind_slider(CXOR("Offset Z"), CXOR("Offset Z"), &g_cfg.misc.viewmodel_pos[2], -20, 20);
					}
					end_child;
				}
				ImGui::NextColumn();
				{
					begin_child(CXOR("World view"))
					{
						bind_slider(CXOR("Aspect ratio"), CXOR("Aspect ratio"), &g_cfg.misc.aspect_ratio, 0, 200);
						bind_slider(CXOR("FOV"), CXOR("FOV"), &g_cfg.misc.fovs[world], 0, 60);
						bind_slider(CXOR("Zoom FOV"), CXOR("Zoom FOV"), &g_cfg.misc.fovs[zoom], 0, 100, CXOR("%d%%"));
						bind_checkbox(CXOR("Skip second zoom"), CXOR("Skip second zoom"), &g_cfg.misc.skip_second_zoom);
					}
					end_child;
				}
			}
			break;
			}
			ImGui::EndChild(false);

		}
		break;
		case 4:
		{
			static int selector2 = 0;
			draw_sub_tabs(selector2, misc_tabs);

			static int prev_sub_sel2 = 0;
			if (selector2 != prev_sub_sel2)
			{
				for (auto& a : item_animations)
				{
					a.second.reset();
					subtab_alpha2 = 0.f;
				}

				prev_sub_sel2 = selector2;
			}

			create_animation(subtab_alpha2, g_cfg.misc.menu && selector2 == prev_sub_sel2, 0.2f, skip_disable | lerp_animation);
			alpha = subtab_alpha2 * tab_alpha;

			ImGui::SetCursorScreenPos(get_window_pos() + ImVec2(78.f, 92.f));
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
			ImGui::BeginChild(CXOR("subtab_misc"), ImVec2(526.f, 418.f), false);
			ImGui::PopStyleVar();
			ImGui::SetCursorScreenPos(get_window_pos() + ImVec2(78.f, 92.f));
			switch (selector2)
			{
			case 0:
			{
				ImGui::Columns(2, 0, false);
				ImGui::SetColumnOffset(1, (tab_selector >= 2 && tab_selector <= 4) ? 273 : 303);
				{
					begin_child(CXOR("Main"))
					{
						bind_checkbox(CXOR("Auto jump"), CXOR("Auto jump"), &g_cfg.misc.auto_jump);

						bind_multi_combo(CXOR("Auto strafe"), CXOR("Auto strafe"), g_cfg.misc.auto_strafe_modes, { XOR("Viewmodel"), XOR("WASD"), XOR("Legit"), XOR("Stop on WASD release") });
						g_cfg.misc.auto_strafe = g_cfg.misc.auto_strafe_modes != 0;
						bind_slider(CXOR("Turn smooth"), CXOR("Turn smooth"), &g_cfg.misc.strafe_smooth, 0, 100, CXOR("%d%%"));


					}
					end_child;
				}
				ImGui::NextColumn();
				{
					begin_child(CXOR("Helpers"))
					{
						bind_checkbox(CXOR("Edge jump"), CXOR("Edge jump"), &g_cfg.misc.edge_jump);
						bind_checkbox(CXOR("Fast stop"), CXOR("Fast stop"), &g_cfg.misc.fast_stop);
					}
					end_child;
				}
			}
			break;
			case 1:
			{
				ImGui::Columns(2, 0, false);
				ImGui::SetColumnOffset(1, (tab_selector >= 2 && tab_selector <= 4) ? 273 : 303);
				{
					begin_child(CXOR("Tracers"))
					{
						bind_checkbox(CXOR("Bullet impacts"), CXOR("Bullet impacts"), &g_cfg.misc.impacts);
						color_picker(CXOR("Server color"), g_cfg.misc.server_clr);
						color_picker(CXOR("Client color"), g_cfg.misc.client_clr);
						bind_slider(CXOR("Size"), CXOR("Size"), &g_cfg.misc.impact_size, 5, 15);				
					}
					end_child;

					begin_child(CXOR("Event log"))
					{
						bind_checkbox(CXOR("Enable##eventlog"), CXOR("Enable"), &g_cfg.visuals.eventlog.enable);
						bind_multi_combo(CXOR("Type##eventlog"), CXOR("Type"), g_cfg.visuals.eventlog.logs, { XOR("Hits"), XOR("Misses"), XOR("Debug"), XOR("Purchases"), XOR("Bomb plant"), XOR("Bomb plant") });
						bind_multi_combo(CXOR("Filter##eventlog"), CXOR("Filter"), g_cfg.visuals.eventlog.filter, { XOR("Filter console"), XOR("Remove server ads") });
						g_cfg.visuals.eventlog.filter_console = (g_cfg.visuals.eventlog.filter & 1u) != 0;
						g_cfg.misc.remove_ads = (g_cfg.visuals.eventlog.filter & 2u) != 0;
					}
					end_child;

					begin_child(CXOR("Hitsound"))
					{
						bind_combo(CXOR("Hitsound"), CXOR("Hitsound"), &g_cfg.misc.sound, hitsound, IM_ARRAYSIZE(hitsound));
						bind_slider(CXOR("Volume"), CXOR("Volume"), &g_cfg.misc.sound_volume, 0, 100, CXOR("%d%%"));

						if (g_cfg.misc.sound == 2)
							input_text(CXOR("Sound name"), g_cfg.misc.sound_name, 128);
					}
					end_child;
				}
				ImGui::NextColumn();
				{
					begin_child(CXOR("Hit indicators"))
					{
						bind_multi_combo(CXOR("Hitmarker"), CXOR("Hitmarker"), g_cfg.misc.hitmarker, { XOR("On enemy"), XOR("On screen") });
						color_picker(CXOR("Hitmarker color"), g_cfg.misc.hitmarker_clr);


						bind_checkbox(CXOR("Damage hitmarker"), CXOR("Damage hitmarker"), &g_cfg.misc.damage);
						if (g_cfg.misc.damage)
							color_picker(CXOR("Damage hitmarker color"), g_cfg.misc.damage_clr);
					}
					end_child;

					begin_child(CXOR("Buy bot"))
					{
						bind_checkbox(CXOR("Enable##buybot"), CXOR("Enable"), &g_cfg.misc.buybot.enable);
						bind_combo(CXOR("Primary weapon##buybot"), CXOR("Primary weapon"), &g_cfg.misc.buybot.main_weapon, buybot_main, IM_ARRAYSIZE(buybot_main));
						bind_combo(CXOR("Secondary weapon##buybot"), CXOR("Secondary weapon"), &g_cfg.misc.buybot.second_weapon, buybot_second, IM_ARRAYSIZE(buybot_second));

						bind_multi_combo(CXOR("Items##buybot"), CXOR("Items"), g_cfg.misc.buybot.other_items,
							{ XOR("Head armor"), XOR("Armor"), XOR("HE grenade"), XOR("Molotov"), XOR("Smoke"), XOR("Taser"), XOR("Defuse kit") });
					}
					end_child;
				}
			}
			break;
			case 2:
			{
				ImGui::Columns(2, 0, false);
				ImGui::SetColumnOffset(1, (tab_selector >= 2 && tab_selector <= 4) ? 273 : 303);
				{
					begin_child(CXOR("Hud"))
					{
						bind_checkbox(CXOR("Force engine radar"), CXOR("Force engine radar"), &g_cfg.misc.force_radar);
						bind_checkbox(CXOR("Preserve killfeed"), CXOR("Preserve killfeed"), &g_cfg.misc.preverse_killfeed);
						bind_checkbox(CXOR("Unlock inventory"), CXOR("Unlock inventory"), &g_cfg.misc.unlock_inventory);
					}
					end_child;

					begin_child(CXOR("Menu"))
					{
						color_picker(CXOR("Accent color"), g_cfg.misc.ui_color);
						bind_multi_combo(CXOR("Indicators##menu"), CXOR("Indicators"), g_cfg.misc.menu_indicators, { XOR("Keybind list"), XOR("Bomb"), XOR("Watermark"), XOR("Spectators") });
					}
					end_child;
				}
				ImGui::NextColumn();
				{
					begin_child(CXOR("Changers"))
					{
						bind_multi_combo(CXOR("Breaker animation"), CXOR("Breaker animation"), g_cfg.misc.local_breaker, { XOR("static legs air"), XOR("reverse legs"), XOR("allah legs") });
						bind_combo(CXOR("Ragdoll gravity"), CXOR("Ragdoll gravity"), &g_cfg.misc.ragdoll_gravity, ragdoll_gravities, IM_ARRAYSIZE(ragdoll_gravities));
						bind_checkbox(CXOR("Clantag changer"), CXOR("Clantag changer"), &g_cfg.misc.clantag);
					}
					end_child;

					begin_child(CXOR("Bypass"))
					{
						bind_checkbox(CXOR("Unlock hidden cvars"), CXOR("Unlock hidden cvars"), &g_cfg.misc.unlock_hidden_cvars);
						bind_checkbox(CXOR("Bypass sv_pure"), CXOR("Bypass sv_pure"), &g_cfg.misc.bypass_sv_pure);

					}
					end_child;
				}
			}
			break;
			}
			ImGui::EndChild(false);

		}
		break;
		case 5:
		{
			g_cfg.skins.group_type = std::clamp(g_cfg.skins.group_type, 0, weapon_cfg_max - 1);
			control_width = 285.f;
			control_height = 48.f;
			ensure_skin_catalog();
			const auto origin = get_window_pos();
			auto at = [&](float x, float y)
			{
				ImGui::SetCursorScreenPos(origin + ImVec2(x, y));
			};
			auto title = [&](float x, float y, const char* text)
			{
				at(x, y);
				ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 1.f, 1.f, 0.62f * alpha));
				ImGui::TextUnformatted(text);
				ImGui::PopStyleColor();
			};
			auto* draw_list = ImGui::GetWindowDrawList();

			static int picker_mode = 0; // 0 = cards, 1 = weapons, 2 = skins
			static int picker_group = 0;

			const float card_w = 109.f;
			const float card_h = 81.f;
			const float card_gap = 10.f;

			auto resolve_paint_id = [](const skin_weapon_t& cfg) -> int
			{
				if (cfg.skin_id >= 0)
					return cfg.skin_id;
				if (cfg.skin >= 0 && cfg.skin < static_cast<int>(skin_changer::paint_kits.size()))
					return skin_changer::paint_kits[cfg.skin].second;
				return -1;
			};
			auto paint_label = [](int paint_id, const skin_weapon_t& cfg) -> std::string
			{
				if (skin_catalog::loaded())
				{
					auto name = skin_catalog::paint_kit_name(paint_id);
					if (!name.empty())
						return name;
				}
				if (cfg.skin >= 0 && cfg.skin < static_cast<int>(skin_changer::paint_kits.size()))
					return skin_changer::paint_kits[cfg.skin].first;
				return std::string();
			};
			auto rarity_color = [](int paint_id) -> ImU32
			{
				const auto c = skin_catalog::paint_kit_color(paint_id);
				if (c[0] == 255 && c[1] == 255 && c[2] == 255)
					return IM_COL32(128, 128, 132, 255);
				return IM_COL32(c[0], c[1], c[2], 255);
			};
			auto fit_text = [](const std::string& text, float max_w) -> std::string
			{
				if (ImGui::CalcTextSize(text.c_str()).x <= max_w)
					return text;
				std::string out = text;
				while (!out.empty() && ImGui::CalcTextSize((out + "..").c_str()).x > max_w)
					out.pop_back();
				return out + "..";
			};
			auto contains_ci = [](const std::string& haystack, const std::string& needle) -> bool
			{
				auto lower = [](const std::string& s) -> std::string
				{
					std::string out = s;
					for (auto& c : out)
					{
						if (c >= 'A' && c <= 'Z')
							c = static_cast<char>(c - 'A' + 'a');
					}
					return out;
				};
				return lower(haystack).find(lower(needle)) != std::string::npos;
			};
			auto draw_text = [&](const ImVec2& pos, ImU32 color, const std::string& text, float font_size)
			{
				draw_list->AddText(ImGui::GetFont(), font_size, pos, color, text.c_str());
			};
			auto draw_item_icon = [&](int group, int knife_model, int paint_id, const ImVec2& rect_min, const ImVec2& rect_size)
			{
				auto& font = RENDER->fonts.weapon_icons_large;
				if (ImFont* glyph_font = font.get())
				{
					const char* glyph = skin_item_icon(group);
					if (glyph && glyph[0])
					{
						const float fs = glyph_font->FontSize;
						const ImVec2 gs = glyph_font->CalcTextSizeA(fs, 9999.f, 0.f, glyph);
						const ImVec2 pos(rect_min.x + (rect_size.x - gs.x) * 0.5f, rect_min.y + (rect_size.y - fs) * 0.5f);
						draw_list->AddText(glyph_font, fs, pos, IM_COL32(255, 255, 255, static_cast<int>(0.85f * 255.f * alpha)), glyph);
					}
				}
				const int def = skin_item_definition(group, knife_model);
				const int tex = econ_icon_texture(def, paint_id);
				if (tex > 0)
					queue_skin_icon(tex, rect_min.x + 3.f, rect_min.y + 2.f, rect_min.x + rect_size.x - 3.f, rect_min.y + rect_size.y - 2.f);
			};
			auto draw_card_shell = [&](const ImVec2& min_pos, ImU32 bar_color, bool bar_bottom)
			{
				const ImVec2 max_pos(min_pos.x + card_w, min_pos.y + card_h);
				draw_list->AddRectFilled(min_pos, max_pos, IM_COL32(17, 19, 24, 255), 6.f);
				draw_list->AddRect(min_pos, max_pos, IM_COL32(255, 255, 255, 26), 6.f);
				if (bar_bottom)
					draw_list->AddRectFilled(ImVec2(min_pos.x + 4.f, max_pos.y - 3.f), ImVec2(max_pos.x - 4.f, max_pos.y), bar_color, 1.5f);
				else
					draw_list->AddRectFilled(min_pos, ImVec2(min_pos.x + 4.f, max_pos.y), bar_color, 2.f);
			};

			if (picker_mode == 0)
			{
				title(16.f, 92.f, CXOR("Skin changer"));

				float cx = 16.f;
				float cy = 116.f;
				int column = 0;
				auto advance_card = [&]()
				{
					++column;
					cx += card_w + card_gap;
					if (column >= 5)
					{
						column = 0;
						cx = 16.f;
						cy += card_h + card_gap;
					}
				};

				for (int slot = 0; slot < weapon_cfg_max; ++slot)
				{
					auto& cfg = g_cfg.skins.skin_weapon[slot];
					if (!cfg.enable)
						continue;
					const int paint_id = resolve_paint_id(cfg);
					if (paint_id < 0)
						continue;

					const ImVec2 card_min(origin.x + cx, origin.y + cy);
					draw_card_shell(card_min, rarity_color(paint_id), false);
					draw_item_icon(slot, cfg.knife_model, paint_id, ImVec2(card_min.x + 14.f, card_min.y + 5.f), ImVec2(card_w - 28.f, 38.f));
					draw_text(ImVec2(card_min.x + 12.f, card_min.y + 50.f), IM_COL32(255, 255, 255, 255), fit_text(std::string(skin_weapon_configs[slot]) + " | " + paint_label(paint_id, cfg), card_w - 20.f), ImGui::GetFontSize());

					at(cx, cy);
					const bool pick_clicked = ImGui::InvisibleButton((std::string("##skin_card_") + std::to_string(slot)).c_str(), ImVec2(card_w, card_h));
					at(cx + card_w - 20.f, cy + 2.f);
					const bool remove_clicked = ImGui::InvisibleButton((std::string("##skin_remove_") + std::to_string(slot)).c_str(), ImVec2(18.f, 18.f));
					draw_text(ImVec2(card_min.x + card_w - 15.f, card_min.y + 2.f), IM_COL32(255, 255, 255, 130), "x", ImGui::GetFontSize());

					if (remove_clicked)
					{
						cfg.enable = false;
						cfg.skin = -1;
						cfg.skin_id = -1;
						cfg.old_skin = -1;
						cfg.old_skin_id = -1;
					}
					else if (pick_clicked)
					{
						picker_group = slot;
						picker_mode = 2;
					}

					advance_card();
				}

				{
					const ImVec2 card_min(origin.x + cx, origin.y + cy);
					const ImVec2 card_max(card_min.x + card_w, card_min.y + card_h);
					const ImU32 dash_color = IM_COL32(255, 255, 255, 70);
					const float dash = 6.f;
					for (float x = card_min.x; x < card_max.x - 1.f; x += dash + 4.f)
					{
						draw_list->AddLine(ImVec2(x, card_min.y), ImVec2(std::min(x + dash, card_max.x), card_min.y), dash_color);
						draw_list->AddLine(ImVec2(x, card_max.y), ImVec2(std::min(x + dash, card_max.x), card_max.y), dash_color);
					}
					for (float ly = card_min.y; ly < card_max.y - 1.f; ly += dash + 4.f)
					{
						draw_list->AddLine(ImVec2(card_min.x, ly), ImVec2(card_min.x, std::min(ly + dash, card_max.y)), dash_color);
						draw_list->AddLine(ImVec2(card_max.x, ly), ImVec2(card_max.x, std::min(ly + dash, card_max.y)), dash_color);
					}

					const float base_fs = ImGui::GetFontSize();
					const float big_fs = 30.f;
					const float plus_w = ImGui::CalcTextSize("+").x * (big_fs / base_fs);
					draw_text(ImVec2(card_min.x + (card_w - plus_w) * 0.5f, card_min.y + 14.f), IM_COL32(255, 255, 255, 180), "+", big_fs);
					const std::string add_label = CXOR("Add skin");
					const float label_w = ImGui::CalcTextSize(add_label.c_str()).x;
					draw_text(ImVec2(card_min.x + (card_w - label_w) * 0.5f, card_min.y + 52.f), IM_COL32(255, 255, 255, 150), add_label, base_fs);

					at(cx, cy);
					if (ImGui::InvisibleButton("##skin_add", ImVec2(card_w, card_h)))
						picker_mode = 1;
				}

				float y = cy + card_h + 18.f;
			y += 9.f;
			title(16.f, y, CXOR("Gloves"));
			y += 24.f;
			if (skin_catalog::loaded())
			{
				// Catalog choices carry item/paint IDs, not array positions. This
			// keeps saved selections stable when the game adds a glove or paint.
				const auto model_choices = catalog_glove_models();
				int selected_model = skin_changer::glove_definition();
				bool model_changed = false;
				at(16.f, y);
				model_changed = bind_stable_choice(*this, CXOR("Glove model"), CXOR("Glove model"),
					selected_model, model_choices, selected_model);
				if (model_changed || g_cfg.skins.model_glove_id < 0)
					skin_changer::select_glove_model(selected_model);
				y += 52.f;

				selected_model = skin_changer::glove_definition();
				const auto paint_choices = catalog_glove_paints(selected_model);
				int selected_paint = skin_changer::glove_paint_kit();
				bool paint_changed = false;
				at(16.f, y);
				if (paint_choices.empty())
				{
					ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.f, 1.f, 1.f, 0.45f * alpha));
					ImGui::TextUnformatted(CXOR("No paint available"));
					ImGui::PopStyleColor();
				}
				else
				{
					paint_changed = bind_stable_choice(*this, CXOR("Glove skin"), CXOR("Glove skin"),
						selected_paint, paint_choices, selected_paint);
					if (paint_changed || g_cfg.skins.glove_skin_id < 0)
						skin_changer::select_glove_paint(selected_paint);
				}
				y += 52.f;
			}
			else
			{
				// Preserve the original index-based UI until a schema file is
			// available. The stable-ID helpers in skin_changer still migrate
			// these legacy values as soon as the catalog arrives.
				at(16.f, y);
				bind_combo(CXOR("Glove model"), CXOR("Glove model"), &g_cfg.skins.model_glove, glove_models, IM_ARRAYSIZE(glove_models));
				y += 52.f;
				at(16.f, y);
				bind_combo(CXOR("Glove skin"), CXOR("Glove skin"), &g_cfg.skins.glove_skin, glove_skins, IM_ARRAYSIZE(glove_skins));
				y += 52.f;
			}

#ifndef LEGACY
			y += 9.f;
			title(16.f, y, CXOR("Player"));
			y += 24.f;
			at(16.f, y);
			bind_combo(CXOR("Mask"), CXOR("Mask"), &g_cfg.skins.masks, masks, IM_ARRAYSIZE(masks));
			y += 52.f;
			at(16.f, y);
			bind_combo(CXOR("Agent CT"), CXOR("Agent CT"), &g_cfg.skins.model_ct, agents, IM_ARRAYSIZE(agents));
			queue_agent_preview(g_cfg.skins.model_ct, origin, 16.f + control_width + 14.f, y, 132.f, 48.f);
			y += 52.f;
			if (g_cfg.skins.model_ct == 76)
			{
				at(16.f, y);
				input_text(CXOR("Model path##agent_ct"), g_cfg.skins.custom_model_ct, 128);
				y += 52.f;
			}
			at(16.f, y);
			bind_combo(CXOR("Agent T"), CXOR("Agent T"), &g_cfg.skins.model_t, agents, IM_ARRAYSIZE(agents));
			queue_agent_preview(g_cfg.skins.model_t, origin, 16.f + control_width + 14.f, y, 132.f, 48.f);
			y += 52.f;
			if (g_cfg.skins.model_t == 76)
			{
				at(16.f, y);
				input_text(CXOR("Model path##agent_t"), g_cfg.skins.custom_model_t, 128);
			}
#endif
			}
			else
			{
				const ImVec2 overlay_min(origin.x + 8.f, origin.y + 84.f);
				const ImVec2 overlay_max(origin.x + 712.f, origin.y + 512.f);
				draw_list->AddRectFilled(overlay_min, overlay_max, IM_COL32(9, 10, 13, 250), 6.f);
				draw_list->AddRect(overlay_min, overlay_max, IM_COL32(255, 255, 255, 30), 6.f);

				auto overlay_button = [&](const char* id, float x, float y, const std::string& label, float font_size) -> bool
				{
					at(x, y);
					const bool clicked = ImGui::InvisibleButton(id, ImVec2(28.f, 28.f));
					draw_text(ImVec2(origin.x + x + 9.f, origin.y + y + 4.f), IM_COL32(255, 255, 255, 210), label, font_size);
					return clicked;
				};

				if (picker_mode == 1)
				{
					title(48.f, 98.f, CXOR("Select weapon"));
					if (overlay_button("##skin_weapon_close", 588.f, 92.f, "x", 18.f))
						picker_mode = 0;

					at(16.f, 128.f);
					if (ImGui::BeginChild("##skin_weapon_grid", ImVec2(588.f, 372.f), false))
					{
						float gx = 0.f;
						float gy = 0.f;
						for (int slot = 0; slot < weapon_cfg_max; ++slot)
						{
							ImGui::SetCursorPos(ImVec2(gx, gy));
							const ImVec2 cursor = ImGui::GetCursorScreenPos();
							draw_card_shell(cursor, IM_COL32(255, 255, 255, 40), false);
							draw_item_icon(slot, g_cfg.skins.skin_weapon[slot].knife_model, -1, ImVec2(cursor.x + 14.f, cursor.y + 5.f), ImVec2(card_w - 28.f, 38.f));
							draw_text(ImVec2(cursor.x + 12.f, cursor.y + 50.f), IM_COL32(255, 255, 255, 255), fit_text(skin_weapon_configs[slot], card_w - 20.f), ImGui::GetFontSize());
							ImGui::SetCursorPos(ImVec2(gx, gy));
							if (ImGui::InvisibleButton((std::string("##skin_weapon_") + std::to_string(slot)).c_str(), ImVec2(card_w, card_h)))
							{
								picker_group = slot;
								picker_mode = 2;
							}
							gx += card_w + card_gap;
							if (gx + card_w > 588.f)
							{
								gx = 0.f;
								gy += card_h + card_gap;
							}
						}
					}
					ImGui::EndChild(false);
				}
				else
				{
					auto& cfg = g_cfg.skins.skin_weapon[picker_group];
					cfg.knife_model = std::clamp(cfg.knife_model, 0, static_cast<int>(IM_ARRAYSIZE(knife_models)) - 1);
					rebuild_skin_choices(picker_group, cfg.knife_model);
					if (picker_group == weapon_cfg_knife)
						normalize_knife_skin(cfg, cfg.knife_model);

					if (overlay_button("##skin_pick_back", 16.f, 92.f, "<", 20.f))
						picker_mode = 1;
					title(48.f, 98.f, skin_weapon_configs[picker_group]);
					if (overlay_button("##skin_pick_close", 588.f, 92.f, "x", 18.f))
						picker_mode = 0;

					if (picker_group == weapon_cfg_knife)
					{
						at(16.f, 124.f);
						const int previous_knife_model = cfg.knife_model;
						bind_combo(CXOR("Model  "), CXOR("Model  "), &cfg.knife_model, knife_models, IM_ARRAYSIZE(knife_models));
						if (cfg.knife_model != previous_knife_model)
						{
							rebuild_skin_choices(picker_group, cfg.knife_model);
							normalize_knife_skin(cfg, cfg.knife_model);
						}
					}

					at(369.f, 124.f);
					input_text(CXOR("Search##skin_search"), cfg.skins_search, 256);

					at(16.f, 180.f);
					if (ImGui::BeginChild("##skin_paint_grid", ImVec2(588.f, 320.f), false))
					{
						const int selected_paint = resolve_paint_id(cfg);
						const std::string needle = cfg.skins_search;
						float gx = 0.f;
						float gy = 0.f;
						bool applied = false;
						for (int i = 0; i < static_cast<int>(skin_choice_indices.size()) && !applied; ++i)
						{
							const int paint_index = skin_choice_indices[i];
							if (paint_index < 0 || paint_index >= static_cast<int>(skin_changer::paint_kits.size()))
								continue;
							const int paint_id = skin_changer::paint_kits[paint_index].second;
							if (!contains_ci(native_skin_names[i], needle))
								continue;

							ImGui::SetCursorPos(ImVec2(gx, gy));
							const ImVec2 cursor = ImGui::GetCursorScreenPos();
							const bool is_selected = paint_id == selected_paint;
							draw_card_shell(cursor, rarity_color(paint_id), true);
							if (is_selected)
								draw_list->AddRect(cursor, ImVec2(cursor.x + card_w, cursor.y + card_h), IM_COL32(255, 255, 255, 140), 6.f);
							draw_item_icon(picker_group, cfg.knife_model, paint_id, ImVec2(cursor.x + 14.f, cursor.y + 5.f), ImVec2(card_w - 28.f, 38.f));
							draw_text(ImVec2(cursor.x + 12.f, cursor.y + 50.f), IM_COL32(255, 255, 255, 255), fit_text(native_skin_names[i], card_w - 20.f), ImGui::GetFontSize());
							ImGui::SetCursorPos(ImVec2(gx, gy));
							if (ImGui::InvisibleButton((std::string("##skin_paint_") + std::to_string(i)).c_str(), ImVec2(card_w, card_h)))
							{
								cfg.skin = paint_index;
								cfg.skin_id = paint_id;
								cfg.enable = true;
								cfg.old_skin = -1;
								cfg.old_skin_id = -1;
								picker_mode = 0;
								applied = true;
							}
							gx += card_w + card_gap;
							if (gx + card_w > 588.f)
							{
								gx = 0.f;
								gy += card_h + card_gap;
							}
						}
					}
					ImGui::EndChild(false);
				}
			}
		}
		break;
		case 6:
		{
			static int config_select = -1;
			static char config_name[256]{};

			bool wrong_config = config_select == -1 || config_list.size() <= 0 || config_select > config_list.size() - 1;

			int cfg_flags = 0;
			if (wrong_config)
				cfg_flags |= button_wait;

			ImGui::Columns(2, 0, false);
			ImGui::SetColumnOffset(1, (tab_selector >= 2 && tab_selector <= 4) ? 273 : 303);
			{
				begin_child(CXOR("General   "))
				{
					input_text(CXOR("Config name"), config_name, 256);

					int len = std::strlen(config_name);

					button(
						CXOR("Create"),
						[]()
						{
							config::create(config_name);
							refresh_configs();
						},
						len <= 0 ? button_wait : 0);

					button(CXOR("Refresh"), []() { refresh_configs(); });

					button(CXOR("Open configs folder"),
						[]()
						{
							std::string folder = CXOR("airflow\\");
							ShellExecuteA(NULL, NULL, folder.c_str(), NULL, NULL, SW_SHOWNORMAL);
						});
				}
				end_child;

				std::string config_child_name = XOR("Config: ") + (wrong_config ? XOR("None") : config_list[config_select]);

				begin_child(config_child_name.c_str())
				{
					button(
						CXOR("Load"),
						[]()
						{
							config::load(config_list[config_select]);
							if (!HACKS->loading_config)
								HACKS->loading_config = true;
						},
						cfg_flags);

					button(
						CXOR("Save"), []() { config::save(config_list[config_select]); }, cfg_flags);

					button(
						CXOR("Reset"),
						[]()
						{
							g_cfg = configs_t();
							config::save(config_list[config_select]);
						},
						cfg_flags);

					int delete_flags = button_danger;
					if (wrong_config)
						delete_flags |= button_wait;

					button(
						CXOR("Delete"),
						[]()
						{
							config::erase(config_list[config_select]);
							refresh_configs();
						},
						delete_flags);
				}
				end_child;
			}
			ImGui::NextColumn();
			{
				static char config_search[256];

				auto list = config_list.size() <= 0 ? empty_list : config_list;
				std::string config_list_child_name = XOR("Configs | ") + std::to_string(list.size()) + XOR(" total");

				begin_child(config_list_child_name.c_str())
				{
					input_text(CXOR("Config search"), config_search, 256);
					listbox(CXOR("configlist___"), &config_select, list, 19, config_search);
				}
				end_child;
			}
		}
		break;
		}
	}
	ImGui::EndChild(false);

	alpha = old_alpha;
	ImGui::PopClipRect();
	ImGui::SetCursorPos(prev_pos);
}