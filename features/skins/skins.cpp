#include "globals.hpp"
#include "skins.hpp"
#include "catalog.hpp"

namespace string_convert
{
	INLINE std::string to_string(const std::wstring_view str)
	{
		if (str.empty())
			return {};

		const auto len = WideCharToMultiByte(CP_UTF8, 0, str.data(), str.size(), 0, 0, 0, 0);

		std::string ret{};

		ret.resize(len);

		WideCharToMultiByte(CP_UTF8, 0, str.data(), str.size(), ret.data(), len, 0, 0);

		return ret;
	}

	INLINE std::wstring to_wstring(const std::string_view& str)
	{
		if (str.empty())
			return std::wstring();

		int size_needed = MultiByteToWideChar(CP_UTF8, 0, &str[0], static_cast<int>(str.size()), NULL, 0);

		std::wstring out(size_needed, 0);
		MultiByteToWideChar(CP_UTF8, 0, &str[0], static_cast<int>(str.size()), &out[0], size_needed);

		return out;
	}
}

namespace skin_changer
{
	bool call_force_update = false;
	bool in_force_update = false;
	bool update_hud = false;
	float last_update_time = 0.f;

	constexpr auto mask_flags = 0x10000;

#ifdef LEGACY
	constexpr auto max_knifes = 11;
#else
	constexpr auto max_knifes = 20;
#endif

	constexpr auto max_gloves = 7;
	const char* default_mask = CXOR("models/player/holiday/facemasks/facemask_battlemask.mdl");

	std::unordered_map<std::string, int> weapon_indexes{};

#ifdef LEGACY
	std::array< std::string, max_knifes - 1 > knife_models{
		XOR("models/weapons/v_knife_bayonet.mdl"),
			XOR("models/weapons/v_knife_flip.mdl"),
			XOR("models/weapons/v_knife_gut.mdl"),
			XOR("models/weapons/v_knife_karam.mdl"),
			XOR("models/weapons/v_knife_m9_bay.mdl"),
			XOR("models/weapons/v_knife_tactical.mdl"),
			XOR("models/weapons/v_knife_falchion_advanced.mdl"),
			XOR("models/weapons/v_knife_survival_bowie.mdl"),
			XOR("models/weapons/v_knife_butterfly.mdl"),
			XOR("models/weapons/v_knife_push.mdl"),
	};

	std::array< std::string, max_knifes - 1 > world_knife_models{
		XOR("models/weapons/w_knife_bayonet.mdl"),
			XOR("models/weapons/w_knife_flip.mdl"),
			XOR("models/weapons/w_knife_gut.mdl"),
			XOR("models/weapons/w_knife_karam.mdl"),
			XOR("models/weapons/w_knife_m9_bay.mdl"),
			XOR("models/weapons/w_knife_tactical.mdl"),
			XOR("models/weapons/w_knife_falchion_advanced.mdl"),
			XOR("models/weapons/w_knife_survival_bowie.mdl"),
			XOR("models/weapons/w_knife_butterfly.mdl"),
			XOR("models/weapons/w_knife_push.mdl"),
	};
#else
	std::array<std::string, max_knifes - 1> knife_models
	{
		XOR("models/weapons/v_knife_bayonet.mdl"),
			XOR("models/weapons/v_knife_css.mdl"),
			XOR("models/weapons/v_knife_skeleton.mdl"),
			XOR("models/weapons/v_knife_outdoor.mdl"),
			XOR("models/weapons/v_knife_cord.mdl"),
			XOR("models/weapons/v_knife_canis.mdl"),
			XOR("models/weapons/v_knife_flip.mdl"),
			XOR("models/weapons/v_knife_gut.mdl"),
			XOR("models/weapons/v_knife_karam.mdl"),
			XOR("models/weapons/v_knife_m9_bay.mdl"),
			XOR("models/weapons/v_knife_tactical.mdl"),
			XOR("models/weapons/v_knife_falchion_advanced.mdl"),
			XOR("models/weapons/v_knife_survival_bowie.mdl"),
			XOR("models/weapons/v_knife_butterfly.mdl"),
			XOR("models/weapons/v_knife_push.mdl"),
			XOR("models/weapons/v_knife_ursus.mdl"),
			XOR("models/weapons/v_knife_gypsy_jackknife.mdl"),
			XOR("models/weapons/v_knife_stiletto.mdl"),
			XOR("models/weapons/v_knife_widowmaker.mdl"),
	};


	std::array<std::string, max_knifes - 1> world_knife_models
	{
		XOR("models/weapons/w_knife_bayonet.mdl"),
			XOR("models/weapons/w_knife_css.mdl"),
			XOR("models/weapons/w_knife_skeleton.mdl"),
			XOR("models/weapons/w_knife_outdoor.mdl"),
			XOR("models/weapons/w_knife_cord.mdl"),
			XOR("models/weapons/w_knife_canis.mdl"),
			XOR("models/weapons/w_knife_flip.mdl"),
			XOR("models/weapons/w_knife_gut.mdl"),
			XOR("models/weapons/w_knife_karam.mdl"),
			XOR("models/weapons/w_knife_m9_bay.mdl"),
			XOR("models/weapons/w_knife_tactical.mdl"),
			XOR("models/weapons/w_knife_falchion_advanced.mdl"),
			XOR("models/weapons/w_knife_survival_bowie.mdl"),
			XOR("models/weapons/w_knife_butterfly.mdl"),
			XOR("models/weapons/w_knife_push.mdl"),
			XOR("models/weapons/w_knife_ursus.mdl"),
			XOR("models/weapons/w_knife_gypsy_jackknife.mdl"),
			XOR("models/weapons/w_knife_stiletto.mdl"),
			XOR("models/weapons/w_knife_widowmaker.mdl"),
	};
#endif

	std::array<std::string, max_gloves> gloves
	{
		XOR("models/weapons/w_models/arms/w_glove_bloodhound.mdl"),
			XOR("models/weapons/w_models/arms/w_glove_sporty.mdl"),
			XOR("models/weapons/w_models/arms/w_glove_slick.mdl"),
			XOR("models/weapons/w_models/arms/w_glove_handwrap_leathery.mdl"),
			XOR("models/weapons/w_models/arms/w_glove_motorcycle.mdl"),
			XOR("models/weapons/w_models/arms/w_glove_specialist.mdl"),
			XOR("models/weapons/w_models/arms/w_glove_bloodhound_hydra.mdl"),
	};

	struct knife_id_t
	{
		short index{};
		std::string name{};
	};

	struct weapon_info
	{
		constexpr weapon_info(const char* model, const char* icon = nullptr, int animindex = -1)
			: model(model), icon(icon), animindex(animindex) {}

		const char* model;
		const char* icon;
		int animindex;
	};

	const std::map< int, weapon_info > weaponInfoMdls =
	{
		{ WEAPON_KNIFE, { CXOR("models/weapons/v_knife_default_ct.mdl"), CXOR("knife_default_ct"), 2 } },
		{ WEAPON_KNIFE_T, { CXOR("models/weapons/v_knife_default_t.mdl"), CXOR("knife_t"), 12 } },
		{ WEAPON_KNIFE_BAYONET, { CXOR("models/weapons/v_knife_bayonet.mdl"), CXOR("bayonet"), 0 } },
		{ WEAPON_KNIFE_CSS, { CXOR("models/weapons/v_knife_css.mdl"), CXOR("css"), 0 } },
		{ WEAPON_KNIFE_FLIP, {CXOR("models/weapons/v_knife_flip.mdl"), CXOR("knife_flip"), 4}},
		{ WEAPON_KNIFE_GUT, { CXOR("models/weapons/v_knife_gut.mdl"), CXOR("knife_gut"), 5 } },
		{ WEAPON_KNIFE_KARAMBIT, {CXOR("models/weapons/v_knife_karam.mdl"), CXOR("knife_karambit"), 7}},
		{ WEAPON_KNIFE_M9_BAYONET, { CXOR("models/weapons/v_knife_m9_bay.mdl"), CXOR("knife_m9_bayonet"), 8 } },
		{ WEAPON_KNIFE_TACTICAL, { CXOR("models/weapons/v_knife_tactical.mdl"), CXOR("knife_tactical") } },
		{ WEAPON_KNIFE_FALCHION, { CXOR("models/weapons/v_knife_falchion_advanced.mdl"), CXOR("knife_falchion"), 3 } },
		{ WEAPON_KNIFE_SURVIVAL_BOWIE, { CXOR("models/weapons/v_knife_survival_bowie.mdl"), CXOR("knife_survival_bowie"), 11 } },
		{ WEAPON_KNIFE_BUTTERFLY, { CXOR("models/weapons/v_knife_butterfly.mdl"), CXOR("knife_butterfly"), 1 } },
		{ WEAPON_KNIFE_PUSH, { CXOR("models/weapons/v_knife_push.mdl"), CXOR("knife_push"), 9 } },
		{ WEAPON_KNIFE_URSUS, { CXOR("models/weapons/v_knife_ursus.mdl"), CXOR("knife_ursus"), 13 } },
		{ WEAPON_KNIFE_GYPSY_JACKKNIFE, { CXOR("models/weapons/v_knife_gypsy_jackknife.mdl"), CXOR("knife_gypsy_jackknife"), 6 } },
		{ WEAPON_KNIFE_STILETTO, { CXOR("models/weapons/v_knife_stiletto.mdl"), CXOR("knife_stiletto"), 10 } },
		{ WEAPON_KNIFE_WIDOWMAKER, { CXOR("models/weapons/v_knife_widowmaker.mdl"), CXOR("knife_widowmaker"), 14 } },
		{ GLOVE_STUDDED_BLOODHOUND, { CXOR("models/weapons/w_models/arms/w_glove_bloodhound.mdl") } },
		{ GLOVE_T, { CXOR("models/weapons/v_models/arms/glove_fingerless/v_glove_fingerless.mdl") } },
		{ GLOVE_CT, { CXOR("models/weapons/v_models/arms/glove_hardknuckle/v_glove_hardknuckle.mdl") } },
		{ GLOVE_SPORTY, { CXOR("models/weapons/w_models/arms/w_glove_sporty.mdl") } },
		{ GLOVE_SLICK, { CXOR("models/weapons/w_models/arms/w_glove_slick.mdl") } },
		{ GLOVE_LEATHER_HANDWRAPS, { CXOR("models/weapons/w_models/arms/w_glove_handwrap_leathery.mdl") } },
		{ GLOVE_MOTORCYCLE, { CXOR("models/weapons/w_models/arms/w_glove_motorcycle.mdl") } },
		{ GLOVE_SPECIALIST, { CXOR("models/weapons/w_models/arms/w_glove_specialist.mdl") } },
		{ GLOVE_STUDDED_HYDRA, { CXOR("models/weapons/w_models/arms/w_glove_bloodhound_hydra.mdl") } },
		{ 521, { CXOR("models/weapons/v_knife_outdoor.mdl"), CXOR("knife_outdoor"), 14 } },
		{ 518, { CXOR("models/weapons/v_knife_canis.mdl"), CXOR("knife_canis"), 14 } },
		{ 517, { CXOR("models/weapons/v_knife_cord.mdl"), CXOR("knife_cord"), 14 } },
		{ 525, { CXOR("models/weapons/v_knife_skeleton.mdl"), CXOR("knife_skeleton"), 14 } },
		{ 503, { CXOR("models/weapons/v_knife_css.mdl"), CXOR("knife_css"), 14 } }
	};

#ifdef LEGACY
	std::array<knife_id_t, max_knifes> knifes
	{
		knife_id_t{ WEAPON_NONE, XOR("def") },
			knife_id_t{ WEAPON_KNIFE_BAYONET, XOR("bayonet") },
			knife_id_t{ WEAPON_KNIFE_FLIP, XOR("flip") },
			knife_id_t{ WEAPON_KNIFE_GUT, XOR("gut") },
			knife_id_t{ WEAPON_KNIFE_KARAMBIT, XOR("karambit") },
			knife_id_t{ WEAPON_KNIFE_M9_BAYONET, XOR("m9 bayonet") },
			knife_id_t{ WEAPON_KNIFE_TACTICAL, XOR("tactical") },
			knife_id_t{ WEAPON_KNIFE_FALCHION, XOR("falchion") },
			knife_id_t{ WEAPON_KNIFE_SURVIVAL_BOWIE, XOR("bowie") },
			knife_id_t{ WEAPON_KNIFE_BUTTERFLY, XOR("butterfly") },
			knife_id_t{ WEAPON_KNIFE_PUSH, XOR("push") },
	};
#else
	std::array<knife_id_t, max_knifes> knifes
	{
		knife_id_t{ WEAPON_NONE, XOR("def") },
			knife_id_t{ WEAPON_KNIFE_BAYONET, XOR("bayonet") },
			knife_id_t{ WEAPON_KNIFE_CSS, XOR("css") },
			knife_id_t{ WEAPON_KNIFE_SKELETON, XOR("skeleton") },
			knife_id_t{ WEAPON_KNIFE_OUTDOOR, XOR("outdoor") },
			knife_id_t{ WEAPON_KNIFE_CORD, XOR("cord") },
			knife_id_t{ WEAPON_KNIFE_CANIS, XOR("canis") },
			knife_id_t{ WEAPON_KNIFE_FLIP, XOR("flip") },
			knife_id_t{ WEAPON_KNIFE_GUT, XOR("gut") },
			knife_id_t{ WEAPON_KNIFE_KARAMBIT, XOR("karambit") },
			knife_id_t{ WEAPON_KNIFE_M9_BAYONET, XOR("m9 bayonet") },
			knife_id_t{ WEAPON_KNIFE_TACTICAL, XOR("tactical") },
			knife_id_t{ WEAPON_KNIFE_FALCHION, XOR("falchion") },
			knife_id_t{ WEAPON_KNIFE_SURVIVAL_BOWIE, XOR("bowie") },
			knife_id_t{ WEAPON_KNIFE_BUTTERFLY, XOR("butterfly") },
			knife_id_t{ WEAPON_KNIFE_PUSH, XOR("push") },
			knife_id_t{ WEAPON_KNIFE_URSUS, XOR("ursus") },
			knife_id_t{ WEAPON_KNIFE_GYPSY_JACKKNIFE, XOR("gypsy") },
			knife_id_t{ WEAPON_KNIFE_STILETTO, XOR("stiletto") },
			knife_id_t{ WEAPON_KNIFE_WIDOWMAKER, XOR("widowmaker") }
	};
#endif

	enum knife_sequcence_t : int
	{
		sequence_default_draw = 0,
		sequence_default_idle1 = 1,
		sequence_default_idle2 = 2,
		sequence_default_light_miss1 = 3,
		sequence_default_light_miss2 = 4,
		sequence_default_heavy_miss1 = 9,
		sequence_default_heavy_hit1 = 10,
		sequence_default_heavy_backstab = 11,
		sequence_default_lookat01 = 12,

		sequence_butterfly_draw = 0,
		sequence_butterfly_draw2 = 1,
		sequence_butterfly_lookat01 = 13,
		sequence_butterfly_lookat03 = 15,

		sequence_falchion_idle1 = 1,
		sequence_falchion_heavy_miss1 = 8,
		sequence_falchion_heavy_miss1_noflip = 9,
		sequence_falchion_lookat01 = 12,
		sequence_falchion_lookat02 = 13,

		sequence_css_lookat01 = 14,
		sequence_css_lookat02 = 15,

		sequence_daggers_idle1 = 1,
		sequence_daggers_light_miss1 = 2,
		sequence_daggers_light_miss5 = 6,
		sequence_daggers_heavy_miss2 = 11,
		sequence_daggers_heavy_miss1 = 12,

		sequence_bowie_idle1 = 1,
	};

	const weapon_info* get_weapon_info(int defindex)
	{
		const auto entry = weaponInfoMdls.find(defindex);
		return entry == weaponInfoMdls.end() ? nullptr : &entry->second;
	}

	bool precached_on_round_start = true;

	__forceinline bool should_precache(const char* name)
	{
		if (name == "")
			return false;

		if (name == nullptr)
			return false;

		auto modelprecache = HACKS->network_string_table_container->find_table(CXOR("modelprecache"));
		if (!modelprecache)
			return false;

		auto idx = modelprecache->add_string(false, name);
		if (idx == -1)
			return false;

		return true;
	}

	const std::vector<std::string> mask_models =
	{
		 XOR("models\\player\\holiday\\facemasks\\facemask_battlemask.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_hoxton.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\porcelain_doll.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_skull.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_samurai.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\evil_clown.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_wolf.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_sheep_model.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_bunny_gold.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_anaglyph.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_porcelain_doll_kabuki.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_dallas.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_pumpkin.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_sheep_bloody.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_devil_plastic.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_boar.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_chains.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_tiki.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_bunny.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_sheep_gold.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_zombie_fortune_plastic.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_chicken.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_skull_gold.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_tf2_demo_model.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_tf2_engi_model.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_tf2_heavy_model.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_tf2_medic_model.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_tf2_pyro_model.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_tf2_scout_model.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_tf2_sniper_model.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_tf2_soldier_model.mdl"),
		 XOR("models\\player\\holiday\\facemasks\\facemask_tf2_spy_model.mdl"),
		 XOR("models\\props\\holiday_light\\holiday_light.mdl"),
	};

	__forceinline const char* get_mask_model_name()
	{
		if (g_cfg.skins.masks == 0 || g_cfg.skins.masks >= mask_models.size())
			return "";

		return mask_models[g_cfg.skins.masks - 1].c_str();
	}

	const std::vector<std::string> player_models =
	{
		CXOR("models\\player\\custom_player\\legacy\\tm_jumpsuit_varianta.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_jumpsuit_variantb.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_jumpsuit_variantc.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_diver_varianta.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_diver_variantb.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_diver_variantc.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_fbi_varianth.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_fbi_variantf.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_fbi_variantb.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_fbi_variantg.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_gendarmerie_varianta.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_gendarmerie_variantb.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_gendarmerie_variantc.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_gendarmerie_variantd.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_gendarmerie_variante.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_sas_variantg.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_sas_variantf.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_st6_variante.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_st6_variantg.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_st6_varianti.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_st6_variantj.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_st6_variantk.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_st6_variantl.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_st6_variantm.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_st6_variantn.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_swat_variante.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_swat_variantf.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_swat_variantg.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_swat_varianth.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_swat_varianti.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_swat_variantj.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_swat_variantk.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_professional_varj.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_professional_vari.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_professional_varh.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_professional_varg.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_professional_varf5.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_professional_varf4.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_professional_varf3.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_professional_varf2.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_professional_varf1.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_professional_varf.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_phoenix_varianti.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_phoenix_varianth.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_phoenix_variantg.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_phoenix_variantf.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_leet_variantj.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_leet_varianti.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_leet_varianth.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_leet_variantg.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_leet_variantf.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_jungle_raider_variantf2.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_jungle_raider_variantf.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_jungle_raider_variante.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_jungle_raider_variantd.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_jungle_raider_variantb2.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_jungle_raider_variantb.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_jungle_raider_varianta.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_balkan_varianth.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_balkan_variantj.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_balkan_varianti.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_balkan_variantf.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_balkan_variantg.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_balkan_variantk.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_balkan_variantl.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_gign.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_gign_variantA.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_gign_variantB.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_gign_variantC.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\ctm_gign_variantD.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_pirate.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_pirate_variantA.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_pirate_variantB.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_pirate_variantC.mdl"),
		CXOR("models\\player\\custom_player\\legacy\\tm_pirate_variantD.mdl"),
	};

	__forceinline std::string get_model_name(int team)
	{
		switch (team)
		{
		case 2:
		{

			if (g_cfg.skins.model_t == 76)
				return g_cfg.skins.custom_model_t;

			return (size_t)(g_cfg.skins.model_t - 1) < player_models.size() ? player_models[g_cfg.skins.model_t - 1] : std::string();
		}
		case 3:
		{
			if (g_cfg.skins.model_ct == 76)
				return g_cfg.skins.custom_model_ct;

			return (size_t)(g_cfg.skins.model_ct - 1) < player_models.size() ? player_models[g_cfg.skins.model_ct - 1] : std::string();
		}
		default:
			return {};
		}
	};

	// special thakns to infirms1337 for this code
	__forceinline void mask_changer(int stage)
	{
#ifndef LEGACY
		static auto current_mask = *offsets::mask_ptr.cast< char*** >();
		static int old_mask = -1;

		if (!HACKS->local || stage != FRAME_RENDER_START && stage != FRAME_NET_UPDATE_POSTDATAUPDATE_START)
			return;

		if (!precached_on_round_start)
			return;

		auto mask = get_mask_model_name();

		if (!should_precache(default_mask) || !should_precache(mask))
			return;

		if (g_cfg.skins.masks > 0)
		{
			HACKS->local->addon_bits().force(mask_flags);

			if (old_mask != g_cfg.skins.masks)
			{
				*current_mask = (char*)mask;
				offsets::update_addon_models.cast<void(__thiscall*)(void*, bool)>()(HACKS->local, true);
				old_mask = g_cfg.skins.masks;
			}
		}
		else
		{
			if (HACKS->local->addon_bits().has(mask_flags))
				HACKS->local->addon_bits().remove(mask_flags);
		}
#endif
	}

	inline int get_original_model_idx()
	{
		return HACKS->model_info->get_model_index(CXOR("models/player/custom_player/legacy/ctm_fbi_varianth.mdl"));
	}

	__forceinline void agent_changer(int stage)
	{
#ifndef LEGACY
		if (!HACKS->local || !HACKS->local->is_alive() || stage != FRAME_NET_UPDATE_POSTDATAUPDATE_START && stage != FRAME_RENDER_END)
			return;

		if (!precached_on_round_start)
			return;

		static std::string old_model_path{};
		static bool reset_model = false;
		static bool set_original_index = false;
		static auto get_viewmodel_config = offsets::viewmodel_arm_cfg.cast<std::add_pointer_t<const char** __fastcall(const char*)>>();

		int team = HACKS->local->team();
		bool set_original = team == 2 && g_cfg.skins.model_t == 0 || team == 3 && g_cfg.skins.model_ct == 0;
		bool use_custom_models = team == 2 && g_cfg.skins.model_t == 76 || team == 3 && g_cfg.skins.model_ct == 76;

		auto original_model = get_original_model_idx();

		if (set_original)
		{
			if (reset_model)
			{
				// i can't get original model index
				// so just force update and game will restore all model shit here
				call_force_update = true;

				reset_model = false;
			}

			return;
		}
		else
			reset_model = true;

		auto model = get_model_name(HACKS->local->team());
		auto full_model_path = HACKS->exe_path + model;

		if (old_model_path != full_model_path)
		{
			set_original_index = !main_utils::file_have_extension(full_model_path.c_str(), CXOR(".mdl"));
			old_model_path = full_model_path;
		}

		if (use_custom_models && set_original_index)
		{
			if (original_model != 0)
				HACKS->local->set_model_index(original_model);
			else
			{
				// i can't get original model index
				// so just force update and game will restore all model shit here
				call_force_update = true;

				return;
			}

			//printf("file %s doest not exist! \n", full_model_path.c_str());
			return;
		}

		if (stage == FRAME_NET_UPDATE_POSTDATAUPDATE_START)
		{
			if (should_precache(model.c_str()))
			{
				const auto viewmodel_arm_config = get_viewmodel_config(model.c_str());
				if (!viewmodel_arm_config || !should_precache(viewmodel_arm_config[2]) || !should_precache(viewmodel_arm_config[3]))
					return;
			}
		}

		auto idx = HACKS->model_info->get_model_index(model.c_str());
		if (idx == 0)
			return;

		HACKS->local->set_model_index(idx);
#endif
	}

	__forceinline void init_parser()
	{
		paint_kits.clear();
		const std::string items_game = HACKS->exe_path.empty()
			? std::string(CXOR("csgo/scripts/items/items_game.txt"))
			: HACKS->exe_path + "scripts/items/items_game.txt";
		skin_catalog::load(items_game);

		if (HACKS->item_schema && HACKS->item_schema->paint_kits.memory)
			for (int i = 0; i <= HACKS->item_schema->paint_kits.last_element; ++i)
		{
			const auto& paint_kit = HACKS->item_schema->paint_kits.memory[i]._value;
			if (!paint_kit || paint_kit->id <= 0 || paint_kit->id == 9001 || paint_kit->id >= 10000)
				continue;

			std::string name;
			const auto* token = paint_kit->item_name.buffer;
			if (token && token[0] == '#' && HACKS->localize)
			{
				const auto* localized = HACKS->localize->find_safe(token + 1);
				if (localized)
					name = string_convert::to_string(localized);
			}
			if (name.empty() || name == "-")
				name = skin_catalog::paint_kit_name(paint_kit->id);
			if (name.empty() || name == "-")
				continue;

			const auto duplicate = std::find_if(paint_kits.begin(), paint_kits.end(), [&](const auto& entry)
			{
				return entry.second == paint_kit->id;
			});
			if (duplicate != paint_kits.end())
				continue;
			paint_kits.emplace_back(std::move(name), paint_kit->id);
		}

		// Some installations do not expose item_schema to this process yet.
		// The VDF catalog still provides the stable IDs needed by the browser.
		// Only use it as a fallback so existing schema indices remain compatible
		// with configs written by older versions. Glove paints (IDs >= 10000)
		// stay catalog-only; mixing them into this weapon list changes its meaning.
		if (paint_kits.empty())
		{
			for (const auto& paint : skin_catalog::all_paint_kits())
			{
				if (paint.id <= 0 || paint.id == 9001 || paint.id >= 10000 || paint.name.empty())
					continue;
				paint_kits.emplace_back(paint.name, paint.id);
			}
		}

		std::sort(paint_kits.begin(), paint_kits.end(), [](const auto& a, const auto& b)
		{
			return a.first != b.first ? a.first < b.first : a.second < b.second;
		});
	}

	static auto random_sequence(const int low, const int high) -> int
	{
		return rand() % (high - low + 1) + low;
	}

	__forceinline int correct_sequence(const short& index, const int sequence)
	{
		switch (index)
		{
		case WEAPON_KNIFE_BUTTERFLY:
		{
			switch (sequence)
			{
			case sequence_default_draw:
				return random_sequence(sequence_butterfly_draw, sequence_butterfly_draw2);
			case sequence_default_lookat01:
				return random_sequence(sequence_butterfly_lookat01, sequence_butterfly_lookat03);
			default:
				return sequence + 1;
			}
		}
		case WEAPON_KNIFE_FALCHION:
		{
			switch (sequence)
			{
			case sequence_default_idle2:
				return sequence_falchion_idle1;
			case sequence_default_heavy_miss1:
				return random_sequence(sequence_falchion_heavy_miss1, sequence_falchion_heavy_miss1_noflip);
			case sequence_default_lookat01:
				return random_sequence(sequence_falchion_lookat01, sequence_falchion_lookat02);
			case sequence_default_draw:
			case sequence_default_idle1:
				return sequence;
			default:
				return sequence - 1;
			}
		}
		case WEAPON_KNIFE_CSS:
		{
			switch (sequence)
			{
			case sequence_default_lookat01:
				return random_sequence(sequence_css_lookat01, sequence_css_lookat02);
			default:
				return sequence;
			}
		}
		case WEAPON_KNIFE_PUSH:
		{
			switch (sequence)
			{
			case sequence_default_idle2:
				return sequence_daggers_idle1;
			case sequence_default_light_miss1:
			case sequence_default_light_miss2:
				return random_sequence(sequence_daggers_light_miss1, sequence_daggers_light_miss5);
			case sequence_default_heavy_miss1:
				return random_sequence(sequence_daggers_heavy_miss2, sequence_daggers_heavy_miss1);
			case sequence_default_heavy_hit1:
			case sequence_default_heavy_backstab:
			case sequence_default_lookat01:
				return sequence + 3;
			case sequence_default_draw:
			case sequence_default_idle1:
				return sequence;
			default:
				return sequence + 2;
			}
		}
		case WEAPON_KNIFE_SURVIVAL_BOWIE:
		{
			switch (sequence)
			{
			case sequence_default_draw:
			case sequence_default_idle1:
				return sequence;
			case sequence_default_idle2:
				return sequence_bowie_idle1;
			default:
				return sequence - 1;
			}
		}
		case WEAPON_KNIFE_URSUS:
		case WEAPON_KNIFE_CORD:
		case WEAPON_KNIFE_CANIS:
		case WEAPON_KNIFE_OUTDOOR:
		case WEAPON_KNIFE_SKELETON:
		{
			switch (sequence)
			{
			case sequence_default_draw:
				return random_sequence(sequence_butterfly_draw, sequence_butterfly_draw2);
			case sequence_default_lookat01:
				return random_sequence(sequence_butterfly_lookat01, 14);
			default:
				return sequence + 1;
			}
		}
		case WEAPON_KNIFE_STILETTO:
		{
			switch (sequence)
			{
			case sequence_default_lookat01:
				return random_sequence(12, 13);
			default:
				return sequence;
			}
		}
		case WEAPON_KNIFE_WIDOWMAKER:
		{
			switch (sequence)
			{
			case sequence_default_lookat01:
				return random_sequence(14, 15);
			default:
				return sequence;
			}
		}
		default:
			return sequence;
		}
	}

	namespace
	{
		// Indices used by configs written before stable glove IDs were added.
		constexpr std::array< int, 8 > legacy_glove_models{
			0, GLOVE_STUDDED_BLOODHOUND, GLOVE_SPORTY, GLOVE_SLICK,
			GLOVE_LEATHER_HANDWRAPS, GLOVE_MOTORCYCLE, GLOVE_SPECIALIST, GLOVE_STUDDED_HYDRA
		};
		constexpr std::array< int, 48 > legacy_glove_paints{
			10006, 10007, 10008, 10009, 10010, 10013, 10015, 10016,
			10018, 10019, 10021, 10024, 10026, 10027, 10028, 10030,
			10033, 10034, 10035, 10036, 10037, 10038, 10039, 10040,
			10041, 10042, 10043, 10044, 10045, 10046, 10047, 10048,
			10049, 10050, 10051, 10052, 10053, 10054, 10055, 10056,
			10057, 10058, 10059, 10060, 10061, 10062, 10063, 10064
		};

		int legacy_glove_model_index(int id)
		{
			for (std::size_t i = 1; i < legacy_glove_models.size(); ++i)
				if (legacy_glove_models[i] == id)
					return static_cast< int >(i);
			return -1;
		}

		int legacy_glove_paint_index(int id)
		{
			for (std::size_t i = 0; i < legacy_glove_paints.size(); ++i)
				if (legacy_glove_paints[i] == id)
					return static_cast< int >(i);
			return -1;
		}
	}

	int knife_definition(int model_index)
	{
		if (model_index == 0)
			return WEAPON_KNIFE;
		if (model_index < 0 || model_index >= max_knifes)
			return 0;
		return knifes[model_index].index;
	}

	const std::string& agent_model_path(int model_index)
	{
		static const std::string empty{};
		if (model_index <= 0)
			return empty;
		const auto index = static_cast<std::size_t>(model_index - 1);
		return index < player_models.size() ? player_models[index] : empty;
	}

	int glove_definition()
	{
		if (g_cfg.skins.model_glove_id >= 0)
			return g_cfg.skins.model_glove_id;
		const int legacy = g_cfg.skins.model_glove;
		return legacy > 0 && legacy < static_cast< int >(legacy_glove_models.size())
			? legacy_glove_models[legacy] : 0;
	}

	int glove_paint_kit()
	{
		if (g_cfg.skins.glove_skin_id >= 0)
			return g_cfg.skins.glove_skin_id;
		const int legacy = g_cfg.skins.glove_skin;
		return legacy >= 0 && legacy < static_cast< int >(legacy_glove_paints.size())
			? legacy_glove_paints[legacy] : 0;
	}

	void select_glove_model(int item_definition)
	{
		g_cfg.skins.model_glove_id = item_definition;
		g_cfg.skins.model_glove = item_definition == 0 ? 0 : legacy_glove_model_index(item_definition);
	}

	void select_glove_paint(int paint_kit)
	{
		g_cfg.skins.glove_skin_id = paint_kit;
		g_cfg.skins.glove_skin = legacy_glove_paint_index(paint_kit);
	}

	static __forceinline auto get_wearable_create_fn() -> create_client_class_fn
	{
		auto classes = HACKS->client->get_client_classes();

		while (classes->class_id != CEconWearable)
			classes = classes->next_ptr;

		return classes->create_fn;
	}

	static __forceinline c_base_combat_weapon* make_glove(int entry, int serial) noexcept
	{
		get_wearable_create_fn()(entry, serial);

		auto glove = (c_base_combat_weapon*)(HACKS->entity_list->get_client_entity(entry));
		if (!glove)
			return nullptr;

		glove->set_abs_origin({ 16384.0f, 16384.0f, 16384.0f });
		return glove;
	}

	__forceinline bool set_paint_kit(c_base_combat_weapon* weapon, skin_weapon_t& cfg)
	{
		cfg.knife_model = std::clamp(cfg.knife_model, 0, max_knifes - 1);

		// A missing or partially initialized catalog must not prevent a knife
		// model change. Resolve a paint only when a usable list entry exists;
		// otherwise use the no-paint sentinel and reset the runtime cache so
		// the saved selection is applied once the catalog arrives.
		int skin_index = -1;
		int skin_id = -1;
		bool has_paint = false;
		if (!paint_kits.empty())
		{
			if (cfg.skin_id < 0)
			{
				if (cfg.skin >= 0 && cfg.skin < static_cast< int >(paint_kits.size()))
				{
					skin_index = cfg.skin;
					skin_id = paint_kits[skin_index].second;
					has_paint = true;
				}
			}
			else
			{
				const auto found = std::find_if(paint_kits.begin(), paint_kits.end(), [&](const auto& entry)
				{
					return entry.second == cfg.skin_id;
				});
				if (found != paint_kits.end())
				{
					skin_index = static_cast< int >(std::distance(paint_kits.begin(), found));
					skin_id = cfg.skin_id;
					has_paint = true;
				}
			}
			if (has_paint)
			{
				cfg.skin = skin_index;
				cfg.skin_id = skin_id;
			}
		}

		auto client_class = weapon->get_client_class();
		if (!client_class)
			return false;

		const bool is_knife = client_class->class_id == CKnife;
		if (!is_knife && !has_paint)
		{
			cfg.old_skin = -1;
			cfg.old_skin_id = -1;
			return false;
		}

		// A knife can still change models while its paint catalog is unavailable.
		// Clear a stale paint in that case, but leave cfg.skin_id untouched so
		// the saved selection can be resolved when the catalog arrives.
		weapon->fallback_paint_kit() = has_paint ? skin_id : 0;
		weapon->original_owner_xuid_low() = 0;
		weapon->original_owner_xuid_high() = 0;
		weapon->fallback_wear() = 0.001f;
		weapon->item_id_high() = -1;

		if (is_knife)
		{
			if (cfg.knife_model > 0)
			{
				auto model_index = HACKS->model_info->get_model_index(knife_models.at(cfg.knife_model - 1).data());
				auto world_model_index = HACKS->model_info->get_model_index(world_knife_models.at(cfg.knife_model - 1).data());

				auto item_index = knifes[cfg.knife_model].index;

				if (item_index != weapon->item_definition_index())
				{
					weapon->item_definition_index() = item_index;

					weapon->set_model_index(model_index);

					const auto networkable = weapon->get_networkable_entity();

					using fn = void(__thiscall*)(void*, const int);
					memory::get_virtual(networkable, 6).cast<fn>()(networkable, 0);
				}

				auto view_model = (c_cs_player*)(HACKS->entity_list->get_client_entity_handle(HACKS->local->viewmodel()));
				if (view_model)
				{
					int sequence = view_model->sequence();
					int original_activity = view_model->get_sequence_activity(view_model->sequence()); // Get the original sequence activity

					auto world_weapon = (c_base_combat_weapon*)(HACKS->entity_list->get_client_entity_handle(view_model->viewmodel_weapon()));
					if (world_weapon && world_weapon == weapon)
					{
						auto world_model = (c_base_combat_weapon*)(HACKS->entity_list->get_client_entity_handle(weapon->weapon_world_model()));
						if (world_model)
						{
							view_model->set_model_index(model_index);
							world_model->set_model_index(world_model_index);
						}
					}
				}
			}

			auto updated = cfg.old_skin_id != skin_id || cfg.old_skin != skin_index;

			cfg.old_skin = skin_index;
			cfg.old_skin_id = skin_id;

			if (!updated)
				updated = cfg.old_model != cfg.knife_model;

			cfg.old_model = cfg.knife_model;

			return updated;
		}

		const auto updated = cfg.old_skin_id != skin_id || cfg.old_skin != skin_index;

		cfg.old_skin = skin_index;
		cfg.old_skin_id = skin_id;

		return updated;
	}

	__forceinline void force_update_skin(c_base_combat_weapon* weapon)
	{
		static auto m_Item = netvars::get_offset(HASH("DT_BaseCombatWeapon"), HASH("m_Item"));

#ifdef LEGACY
		* (bool*)((uintptr_t)weapon + 0x32DD) = weapon->fallback_paint_kit() <= 0;
#else
		* (bool*)((uintptr_t)weapon + 0x3370) = false;
#endif

		auto& vec0 = *(c_utl_vector< ret_counted_t* >*)((uintptr_t)weapon + m_Item + 0x14);
		for (int i{}; i < vec0.count(); ++i)
			vec0.base()[i] = nullptr;

		vec0.remove_count();

		auto& vec1 = *(c_utl_vector< ret_counted_t* >*)((uintptr_t)weapon + 0x9DC);
		for (int i{}; i < vec1.count(); ++i)
			vec1.base()[i] = nullptr;

		vec1.remove_count();

#ifdef LEGACY
		auto& vec2 = *(c_utl_vector< ret_counted_t* >*)((uintptr_t)weapon + m_Item + 0x220);
#else
		auto& vec2 = *(c_utl_vector< ret_counted_t* >*)((uintptr_t)weapon + m_Item + 0x230);
#endif
		for (int i{}; i < vec2.count(); ++i)
		{
			auto& element = vec2.base()[i];
			if (!element)
				continue;

			element->unref();
			element = nullptr;
		}

		vec2.remove_count();

		const auto networkable = weapon->get_networkable_entity();

		using fn = void(__thiscall*)(void*, const int);
		memory::get_virtual(networkable, 7).cast<fn>()(networkable, 0);
		memory::get_virtual(networkable, 5).cast<fn>()(networkable, 0);

#ifdef LEGACY
		auto hud_selection = (void*)offsets::find_hud_element.cast<DWORD(__thiscall*)(void*, const char*)>()(*offsets::get_hud_ptr.cast< uintptr_t** >(),
			CXOR("SFWeaponSelection"));

		if (!hud_selection)
			return;

		offsets::show_and_update_selection.cast<void(__thiscall*)(void*, int, c_base_combat_weapon*, bool)>()(hud_selection, 0, weapon, false);
#endif
	}

	__forceinline void force_update_hud()
	{
#ifndef LEGACY
		auto hud_base = offsets::find_hud_element.cast<DWORD(__thiscall*)(void*, const char*)>()
			(*offsets::get_hud_ptr.cast< uintptr_t** >(), CXOR("CCSGO_HudWeaponSelection"));
		auto hud_weapons = (int*)hud_base - 0x28;

		for (auto i = 0; i < *(hud_weapons + 0x20); i++)
			i = offsets::clear_hud_weapons.cast< int(__thiscall*)(int*, int) >()(hud_weapons, i);
#endif
	}

	__forceinline void glove_changer()
	{
		static int old_kit = -1;
		static short old_glove = -1;

		if (!HACKS->in_game)
		{
			old_kit = -1;
			old_glove = -1;
			return;
		}

		player_info_t info{};
		HACKS->engine->get_player_info(HACKS->local->index(), &info);

		const auto selected_glove = glove_definition();
		if (selected_glove == 0)
		{
			if (old_kit != -1 || old_glove != -1)
			{
				call_force_update = true;

				old_kit = -1;
				old_glove = -1;
			}

			return;
		}

		static auto glove_handle = uint32_t(0);
		auto wearables = HACKS->local->wearables();
		auto glove = (c_base_combat_weapon*)(HACKS->entity_list->get_client_entity_handle(wearables[0]));

		if (!glove)
		{
			auto our_glove = (c_base_combat_weapon*)(HACKS->entity_list->get_client_entity_handle(glove_handle));

			if (our_glove)
			{
				wearables[0] = glove_handle;
				glove = our_glove;
			}
		}

		if (!HACKS->local->is_alive())
		{
			if (glove)
			{
				glove->set_destroyed_on_recreate_entities();
				glove->release();
			}

			old_glove = -1;
			old_kit = -1;
			return;
		}

		if (!HACKS->weapon)
			return;

		auto glove_index = selected_glove;
		auto glove_kit = glove_paint_kit();

		// A paint ID can be valid globally but not for the selected glove.
		// Keep the saved value for the browser to migrate, but never send an
		// unknown paint to the game; use the model's first available paint.
		if (skin_catalog::loaded() && glove_kit > 0)
		{
			const auto available = skin_catalog::paint_kits_for_item(glove_index);
			if (available.empty())
				glove_kit = 0;
			else if (std::find(available.begin(), available.end(), glove_kit) == available.end())
				glove_kit = available.front();
		}

		if (glove_index)
		{
			if (!glove)
			{
				auto entry = HACKS->entity_list->get_highest_entity_index() + 1;
				auto serial = rand() % 0x1000;

				glove = make_glove(entry, serial);
				wearables[0] = entry | serial << 16;
				glove_handle = wearables[0];
			}

			static int force_update_count = 0;

			*reinterpret_cast<int*>(uintptr_t(glove) + 0x64) = -1;

			auto& paint_kit = glove->fallback_paint_kit();

			if (glove_kit != paint_kit)
			{
				paint_kit = glove_kit;

				if (old_kit != glove_kit)
				{
					force_update_count = 0;
					old_kit = glove_kit;
				}

				if (g_cfg.misc.menu && force_update_count < 1)
				{
					++force_update_count;
					call_force_update = true;
				}
			}

			glove->fallback_wear() = 0.001f;
			glove->item_id_high() = -1;

			auto& definition_index = glove->item_definition_index();

			const auto* replacement_item = get_weapon_info(glove_index);
			const std::string replacement_model = replacement_item
				? replacement_item->model : skin_catalog::item_model_path(glove_index, true);
			if (replacement_model.empty())
				return;

			if (glove_index && glove_index != definition_index)
			{

				definition_index = glove_index;

				if (weapon_indexes.find(replacement_model) == weapon_indexes.end())
					weapon_indexes.emplace(replacement_model, HACKS->model_info->get_model_index(replacement_model.c_str()));

				glove->set_model_index(weapon_indexes.at(replacement_model));
				const auto networkable = glove->get_networkable_entity();

				using fn = void(__thiscall*)(void*, const int);
				memory::get_virtual(networkable, 6).cast<fn>()(networkable, 0);

				if (old_glove != glove_index)
				{
					force_update_count = 0;
					old_glove = glove_index;
				}

				// ghetto fix
				// it gets 0 item definition index and call force update multiple times
				// but glove is still applied
				// idk how to fix it, let's just update it once then
				if (g_cfg.misc.menu && force_update_count < 1)
				{
					++force_update_count;
					call_force_update = true;
				}
			}
		}
	}

	__forceinline void on_postdataupdate_start(int stage)
	{
		if (stage == FRAME_NET_UPDATE_END && HACKS->client_state->delta_tick > 0)
			in_force_update = false;

		if (!HACKS->local)
			return;

		mask_changer(stage);

		if (stage == FRAME_NET_UPDATE_POSTDATAUPDATE_END)
			glove_changer();

		if (!HACKS->weapon)
			return;

		if (stage != FRAME_NET_UPDATE_POSTDATAUPDATE_START)
			return;

		agent_changer(stage);

		auto weapon_list = HACKS->local->get_weapons();

		for (auto weapon : weapon_list)
		{
			if (!weapon)
				continue;

			auto& skin_cfg = g_cfg.skins.skin_weapon[main_utils::get_legit_tab(weapon)];
			if (!skin_cfg.enable)
			{
				if (skin_cfg.old_skin != -1)
				{
					call_force_update = true;
					skin_cfg.old_skin = -1;
				skin_cfg.old_skin_id = -1;
				}

				continue;
			}

			if (weapon->is_misc_weapon() && !weapon->is_knife())
				continue;

			if (!set_paint_kit(weapon, skin_cfg))
				continue;

			if (g_cfg.misc.menu)
				call_force_update = true;
		}

		if (!call_force_update || HACKS->client_state->delta_tick == -1 || std::abs(HACKS->global_vars->curtime - last_update_time) < 1.f)
		{
			if (update_hud && !in_force_update)
			{
				for (auto weapon : weapon_list)
				{
					if (!weapon)
						continue;

					force_update_skin(weapon);
				}

				force_update_hud();
				update_hud = false;
			}

			return;
		}

		HACKS->client_state->delta_tick = -1;

		call_force_update = false;
		in_force_update = update_hud = true;

		last_update_time = HACKS->global_vars->curtime;
	}

	__forceinline void on_game_events(c_game_event* event)
	{
		if (std::strcmp(event->get_name(), CXOR("player_connect_full")) && std::strcmp(event->get_name(), CXOR("round_start")))
			return;

		const bool is_round_start = !std::strcmp(event->get_name(), CXOR("round_start"));
		c_cs_player* player = HACKS->local;

		if (!is_round_start)
		{
			int user_id = HACKS->engine->get_player_for_user_id(event->get_int(CXOR("userid")));
			player = (c_cs_player*)HACKS->entity_list->get_client_entity(user_id);
		}

		if (!player || player->index() != HACKS->engine->get_local_player())
			return;

		auto mask = get_mask_model_name();
		if (!precached_on_round_start)
		{
			auto result = should_precache(default_mask) && (!*mask || should_precache(mask));
			if (result)
				precached_on_round_start = true;
		}

		if (is_round_start)
		{
			if (!should_precache(CXOR("models/player/custom_player/legacy/ctm_fbi_varianth.mdl")))
				precached_on_round_start = false;
		}
	}

	__forceinline void on_frame_render_end(int stage)
	{
		if (stage != FRAME_RENDER_END)
			return;

		if (!HACKS->local || !HACKS->weapon)
			return;

		agent_changer(stage);
	}
}