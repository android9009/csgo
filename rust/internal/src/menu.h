#pragma once

#include <cmath>
#include <string>
#include <cstdio>
#include <cstring>
#include <algorithm>

#include "../../base/src/menu/imgui/imgui.h"
#include "../../base/src/features/cache.h"
#include "../../base/src/features/visuals/box.h"
#include "../../base/src/features/visuals/health.h"
#include "../../base/src/features/visuals/name.h"
#include "../../base/src/sdk/resources.h"
#include "../../base/src/features/aim.h"
#include "unity_w2s.h"
#include "log.h"

namespace Menu
{
    // определения — ниже, в этом же namespace
    inline bool world_to_screen(const float* v, const rust::vector3& p,
                                float W, float H, ImVec2& out);
    inline bool esp_project(const float* view, const rust::vector3& p,
                            float W, float H, ImVec2& out);
    inline bool any_res_on();

    inline bool g_open = false;

    // ---------- настройки меню ----------
    inline float g_fontScale = 1.0f;
    inline float g_padX = 10.0f;
    inline float g_padY = 10.0f;
    inline float g_alpha = 1.0f;
    inline ImVec4 g_accent = ImVec4(1.f, 0.55f, 0.70f, 1.f);

    inline const char* g_fonts[] = { "Default", "Pixel", "Icons" };
    inline int g_fontPick = 0;

    // ---------- категорий ESP (по мотивам vlone: Team/Sleeper/Npc) ----------
    struct EspCat
    {
        bool box = false;
        bool name = false;
        bool hp = false;
        bool hptext = false;
        bool dist = false;
        ImU32 c_box   = IM_COL32(255, 255, 255, 255);
        ImU32 c_name  = IM_COL32(255, 255, 255, 255);
        ImU32 c_hp    = IM_COL32(80, 255, 80, 255);
        ImU32 c_dist  = IM_COL32(220, 220, 220, 255);
        int box_style = 0;   // 0 = box2d, 1 = corner
        int hp_style  = 0;   // 0 = bar, 1 = текст, 2 = bar + текст

        bool any() const { return box || name || hp || hptext || dist; }
    };

    inline EspCat g_enemy{ true, true, false, false, false };   // враги (включено по умолчанию — ESP видно сразу)
    inline EspCat g_bots;    // NPC (ScientistNPC, TunnelDweller, ...)
    inline EspCat g_team;    // тиммейты (currentTeam совпал с локальным)
    inline EspCat g_sleep;   // спящие/раненые
    inline EspCat g_localEsp;// локальный игрок

    // ---------- аим ----------
    inline bool  g_aimEnabled = false;
    inline int   g_aimMethod = 0;   // 0 = memory, 1 = silent
    inline int   g_aimHitbox = 0;
    inline float g_aimFov = 30.f;
    inline float g_aimSilentFov = 100.f;
    inline bool  g_aimShowFov = false;
    inline bool  g_aimShowSilent = false;
    inline bool  g_aimTracer = false;
    inline float g_aimSmooth = 6.f;
    inline int   g_aimKey = 0;
    inline int   g_aimKeyMode = 2;
    // игнор-флаги целей (vlone Combat.Settings)
    inline bool  g_aimIgnoreSleep = true;
    inline bool  g_aimIgnoreTeam = true;
    inline bool  g_aimIgnoreNpc = true;
    inline bool  g_aimIgnoreWounded = false;

    // thick bullets (world)
    inline bool  g_thick = false;
    inline float g_thickVal = 0.25f;

    // ---------- world ----------
    inline bool  g_resOn[resources::kind_count] = {};
    inline ImU32 g_resColor[resources::kind_count] = {};
    inline bool  g_oreLabels = false;
    inline float g_oreDist = 300.f;
    inline bool  g_timeChanger = false;
    inline float g_timeVal = 14.f;
    inline bool  g_fovOv = false;
    inline float g_fovOvVal = 90.f;

    // ---------- functions (vlone-функции) ----------
    inline bool  g_fly = false;
    inline float g_flySpeed = 12.f;
    inline bool  g_fakeAdmin = false;
    inline bool  g_spin = false;
    inline float g_spinSpeed = 120.f;
    inline bool  g_noSway = false;

    // ---------- misc ----------
    inline bool  g_crosshair = false;
    inline float g_crosshairSize = 6.f;
    inline bool  g_showFps = false;

    // ---------- хоткей ----------
    inline int  g_hotkeyIndex = -1;
    inline bool g_hotkeyCapture = false;

    inline bool key_names(int k, char* buf, int n)
    {
        if (k <= 0) { snprintf(buf, n, "NONE"); return false; }
        static const struct { int v; const char* s; } tab[] = {
            { VK_LBUTTON, "MOUSE1" }, { VK_RBUTTON, "MOUSE2" },
            { VK_MBUTTON, "MOUSE3" }, { VK_XBUTTON1, "MOUSE4" },
            { VK_XBUTTON2, "MOUSE5" },
            { VK_SHIFT, "SHIFT" }, { VK_CONTROL, "CTRL" }, { VK_MENU, "ALT" },
            { VK_SPACE, "SPACE" }, { VK_TAB, "TAB" }, { VK_RETURN, "ENTER" },
            { VK_ESCAPE, "ESC" }, { VK_INSERT, "INS" }, { VK_DELETE, "DEL" },
            { VK_HOME, "HOME" }, { VK_END, "END" }, { VK_PRIOR, "PGUP" },
            { VK_NEXT, "PGDN" },
        };
        for (const auto& t : tab)
            if (t.v == k) { snprintf(buf, n, "%s", t.s); return true; }
        if (k >= 'A' && k <= 'Z') { snprintf(buf, n, "%c", (char)k); return true; }
        if (k >= '0' && k <= '9') { snprintf(buf, n, "%c", (char)k); return true; }
        if (k >= VK_F1 && k <= VK_F24) { snprintf(buf, n, "F%d", k - VK_F1 + 1); return true; }
        snprintf(buf, n, "KEY%d", k);
        return true;
    }

    inline void set_hotkey(int idx, int key)
    {
        switch (idx)
        {
        case 0: g_aimKey = key; break;
        }
    }

    inline ImU32 ToU32(const ImVec4& c)
    {
        auto b = [](float v) { return (int)(v * 255.0f + 0.5f); };
        return IM_COL32(b(c.x), b(c.y), b(c.z), b(c.w));
    }

    inline bool ColorButton(const char* id, ImU32& col)
    {
        ImVec4 tmp(
            ((col >> 0) & 0xFF) / 255.0f,
            ((col >> 8) & 0xFF) / 255.0f,
            ((col >> 16) & 0xFF) / 255.0f,
            ((col >> 24) & 0xFF) / 255.0f);

        if (ImGui::ColorEdit3(id, &tmp.x,
            ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel))
        {
            col = ToU32(ImVec4(tmp.x, tmp.y, tmp.z, 1.0f));
            return true;
        }
        return false;
    }

    inline const char* res_name(int k)
    {
        switch (k)
        {
        case resources::ore_sulfur:     return "Sulfur";
        case resources::ore_metal:      return "Metal";
        case resources::ore_stone:      return "Stone";
        case resources::ore_hqm:        return "HQM";
        case resources::collect_hemp:   return "Hemp";
        case resources::collect_wood:   return "Wood";
        case resources::collect_stone:  return "Stone (col)";
        case resources::collect_metal:  return "Metal (col)";
        case resources::collect_sulfur: return "Sulfur (col)";
        case resources::collect_berry:  return "Berries";
        case resources::collect_mushroom: return "Mushroom";
        case resources::collect_crop:   return "Crop";
        case resources::collect_rose:   return "Rose";
        case resources::collect_orchid: return "Orchid";
        case resources::collect_sunflower: return "Sunflower";
        case resources::collect_oil:    return "Crude Oil";
        case resources::collect_diesel: return "Diesel";
        case resources::unknown_node:   return "Node?";
        default:                        return "Node";
        }
    }

    // оффсеты для загрузки/сохранения категорий
    inline const char* cat_key(int c, const char* field)
    {
        static const char* cats[] = { "esp", "bots", "team", "sleep", "local" };
        static char buf[64];
        snprintf(buf, sizeof(buf), "%s_%s", cats[c], field);
        return buf;
    }

    inline EspCat& cat_by_index(int c)
    {
        switch (c)
        {
        case 1:  return g_bots;
        case 2:  return g_team;
        case 3:  return g_sleep;
        case 4:  return g_localEsp;
        default: return g_enemy;
        }
    }

    // ---------- отрисовка одного игрока по категории ----------
    inline void draw_esp_player(ImDrawList* dl, const float* view,
                                const cache::entity& e, float W, float H,
                                const EspCat& c)
    {
        if (!c.any())
            return;
        if (!(e.has_position && e.head.sane() && e.pelvis.sane()))
            return;

        const float hh = e.head.y - e.pelvis.y;
        if (hh < 0.1f || hh > 4.0f)
            return;

        const bool sleeper = e.sleeping || e.wounded;

        ImVec2 head{}, pelvis{};
        if (!esp_project(view, e.head, W, H, head) ||
            !esp_project(view, e.pelvis, W, H, pelvis))
            return;

        const float half = std::fabs(head.y - pelvis.y) * 0.30f;
        const float cx = (head.x + pelvis.x) * 0.5f;
        float y0 = head.y - half, y1 = pelvis.y + half;
        if (y1 < y0) { float t = y0; y0 = y1; y1 = t; }

        ImU32 box_col = c.box ? c.c_box : c.c_name;
        if (sleeper)
            box_col = (box_col & 0x00FFFFFFu) | (140u << 24);

        // box / corner
        if (c.box)
        {
            const float w = (y1 - y0) * 0.30f;
            const float x0 = cx - w, x1 = cx + w;
            if (c.box_style == 1)
                visuals::box::draw_corner(dl, x0, y0, x1, y1, box_col, true);
            else
                visuals::box::draw(dl, x0, y0, x1, y1, box_col, true);
        }

        // health
        if (c.hp && c.hp_style != 1 && e.max_health > 0.0f)
        {
            const float w = (y1 - y0) * 0.30f;
            visuals::health::draw(dl, cx - w, y0, cx - w, y1,
                e.health, e.max_health > 0.01f ? e.max_health : 100.0f,
                true, IM_COL32(0, 0, 0, 255),
                c.hp_style == 0, true, 1.0f,
                c.hp_style == 2 ? c.c_hp : 0);
        }

        // name
        if (c.name)
        {
            std::string label = e.name.empty()
                ? (e.is_local ? "You" : (e.npc ? "NPC" : "Player"))
                : e.name;
            if (sleeper)
                label += " [zZ]";
            visuals::text::above(dl, cx - 40.0f, y0, cx + 40.0f, label, c.c_name);
        }

        // hp text
        if (c.hptext && c.hp_style != 0)
        {
            char hps[32];
            snprintf(hps, sizeof(hps), "%.0f", std::floor(e.health));
            visuals::text::below(dl, cx - 40.0f, y1, cx + 40.0f, hps, c.c_hp);
        }

        // distance
        if (c.dist)
        {
            char dbuf[32];
            if (e.distance > 0.0f)
                snprintf(dbuf, sizeof(dbuf), "%.0fm", e.distance);
            else
                snprintf(dbuf, sizeof(dbuf), "??");
            visuals::text::below(dl, cx - 40.0f,
                                 y1 + ((c.hptext && c.hp_style != 0) ? 14.0f : 0.0f),
                                 cx + 40.0f, dbuf, c.c_dist);
        }
    }

    // лог смены состояния ESP-гейта (одно изменение = одна строка в логе)
    inline void esp_gate(const char* msg)
    {
        static char last[160] = "";
        if (strcmp(last, msg) != 0)
        {
            strncpy(last, msg, sizeof(last) - 1);
            log::f("ESP", "%s", msg);
        }
    }

    // синк настроек аима в общий конфиг рабочего потока aim (читает aim::cfg)
    inline void SyncAimCfg()
    {
        aim::cfg.enabled = g_aimEnabled;
        aim::cfg.method = g_aimMethod;
        aim::cfg.hitbox = g_aimHitbox;
        aim::cfg.fov = g_aimFov;
        aim::cfg.silentFov = g_aimSilentFov;
        aim::cfg.smooth = g_aimSmooth;
        aim::cfg.key = g_aimKey;
        aim::cfg.keyMode = g_aimKeyMode;
        aim::cfg.ignoreSleep = g_aimIgnoreSleep;
        aim::cfg.ignoreWounded = g_aimIgnoreWounded;
        aim::cfg.ignoreTeam = g_aimIgnoreTeam;
        aim::cfg.ignoreNpc = g_aimIgnoreNpc;
    }

    // ---------- ESP: главный кадр ----------
    inline void RenderEsp(ImDrawList* dl, float W, float H)
    {
        SyncAimCfg();

        // FOV-круги аима — рисуем всегда, даже без view-матрицы
        const ImVec2 centre(W * 0.5f, H * 0.5f);
        if (g_aimShowFov && g_aimFov > 0.0f)
        {
            dl->AddCircle(centre, g_aimFov, IM_COL32(255, 255, 255, 90), 64, 1.0f);
            dl->AddCircle(centre, g_aimFov + 1.0f, IM_COL32(0, 0, 0, 120), 64, 1.0f);
        }
        if (g_aimShowSilent && g_aimSilentFov > 0.0f)
        {
            dl->AddCircle(centre, g_aimSilentFov, IM_COL32(255, 90, 90, 70), 96, 1.0f);
            dl->AddCircle(centre, g_aimSilentFov + 1.0f, IM_COL32(0, 0, 0, 120), 96, 1.0f);
        }

        using cache::get;
        auto snap = get();
        if (!snap || !snap->ready)
        {
            // статус ВСЕГДА виден: без этого невозможно понять, где всё встало
            char sbuf[160];
            if (!snap)
                snprintf(sbuf, sizeof(sbuf), "esp: snapshot NONE (cache dead)");
            else
                snprintf(sbuf, sizeof(sbuf), "esp: not ready | %s",
                         snap->status.empty() ? "..." : snap->status.c_str());
            esp_gate(sbuf);
            visuals::text::outlined(dl, 8.0f, 8.0f, sbuf, IM_COL32(255, 90, 90, 230));
            return;
        }

        float view[16]{};
        const bool have_view = cache::read_view(view, W / H);
        if (!have_view && !unity_w2s::ready())
        {
            char sbuf[160];
            snprintf(sbuf, sizeof(sbuf), "esp: NO VIEW | %s | uni=%d",
                     snap->rv_diag.empty() ? "?" : snap->rv_diag.c_str(),
                     unity_w2s::ready() ? 1 : 0);
            esp_gate(sbuf);
            visuals::text::outlined(dl, 8.0f, 8.0f, sbuf, IM_COL32(255, 90, 90, 230));
            return; // нет ни матрыцы, ни Unity-проекции — рисовать нечем
        }
        esp_gate("running");

        // трейсер к текущей цели аима (silent)
        if (g_aimTracer && g_aimMethod == 1 && aim::g_have_target.load() && have_view)
        {
            ImVec2 s{};
            if (world_to_screen(view, aim::g_target.load(), W, H, s))
            {
                dl->AddLine(ImVec2(W * 0.5f, H * 0.5f), s, IM_COL32(255, 90, 90, 140), 1.0f);
                dl->AddCircle(s, 5.0f, IM_COL32(255, 90, 90, 200), 12, 1.0f);
            }
        }

        // диагностическая строка: источник проекции (uni/mtx), view-цепочка,
        // доля игроков в кадре и сколько руд в кадре/всего
        {
            char vbuf[128];
            int ore_vis = cache::ore_visible.load();
            snprintf(vbuf, sizeof(vbuf), "%s | view %s | w2s %d/%d | ore %d/%d",
                     unity_w2s::ready() ? "uni" : "mtx",
                     snap->rv_diag.c_str(), snap->w2s_hits, snap->w2s_total,
                     ore_vis, (int)snap->ores.size());
            visuals::text::outlined(dl, 8.0f, 8.0f, vbuf, IM_COL32(255, 255, 255, 190));
        }

        if (any_res_on())
        {
            int drawn = 0;
            for (const cache::entity& o : snap->ores)
            {
                ImVec2 s{};
                if (o.has_position && esp_project(view, o.position, W, H, s)) ++drawn;
            }
            cache::ore_visible.store(drawn);
        }

        bool any_cat = false;
        for (int i = 0; i < 5; ++i)
            if (cat_by_index(i).any()) { any_cat = true; break; }
        if (!any_cat && !any_res_on())
            return;

        if (any_cat)
        {
            const cache::entity& loc = snap->local_entity;
            for (const cache::entity& e : snap->players)
            {
                // категория: local → sleep → bot → teammate → enemy
                const EspCat* cat = nullptr;
                if (e.is_local)
                    cat = &g_localEsp;
                else if (e.sleeping || e.wounded)
                    cat = &g_sleep;
                else if (e.npc)
                    cat = &g_bots;
                else if (loc.team && e.team && e.team == loc.team)
                    cat = &g_team;
                else
                    cat = &g_enemy;

                if (cat->any())
                    draw_esp_player(dl, view, e, W, H, *cat);
            }
        }

        if (any_res_on())
        {
            for (const cache::entity& o : snap->ores)
            {
                if (o.kind <= 0 || o.kind >= resources::kind_count || !g_resOn[o.kind])
                    continue;

                ImVec2 s{};
                if (!esp_project(view, o.position, W, H, s))
                    continue;
                if (s.x < -32.0f || s.y < -32.0f || s.x > W + 32.0f || s.y > H + 32.0f)
                    continue;

                const float r = 6.0f;
                dl->AddCircleFilled(s, r, g_resColor[o.kind], 16);

                if (g_oreLabels)
                {
                    char lbuf[64];
                    snprintf(lbuf, sizeof(lbuf), "%s", res_name(o.kind));
                    visuals::text::outlined(dl, s.x + 10.0f, s.y - 8.0f, lbuf,
                                            g_resColor[o.kind]);
                    if (o.distance_to_eye > 0.0f && o.distance_to_eye < g_oreDist)
                    {
                        char dbuf[32];
                        snprintf(dbuf, sizeof(dbuf), "%.0fm", o.distance_to_eye);
                        visuals::text::outlined(dl, s.x + 10.0f, s.y + 6.0f, dbuf,
                                                IM_COL32(200, 200, 200, 255));
                    }
                }
            }
        }
    }

    // ---------- вспомогательные виджеты ----------
    inline void DrawHotkey(const char* label, int idx, int* value, int width = 140)
    {
        char buf[32];
        key_names(*value, buf, sizeof(buf));

        ImGui::PushID(label);
        if (g_hotkeyCapture && g_hotkeyIndex == idx)
            snprintf(buf, sizeof(buf), "...");

        if (ImGui::Button(buf, ImVec2((float)width, 0)))
        {
            g_hotkeyCapture = true;
            g_hotkeyIndex = idx;
        }

        if (g_hotkeyCapture && g_hotkeyIndex == idx)
        {
            for (int k = 1; k < 256; ++k)
            {
                if (k == VK_LBUTTON || k == VK_RBUTTON || k == VK_MBUTTON ||
                    k == VK_XBUTTON1 || k == VK_XBUTTON2)
                    continue;
                if ((GetAsyncKeyState(k) & 0x8000) != 0)
                {
                    if (k == VK_ESCAPE)
                        *value = 0;
                    else
                        *value = k;
                    g_hotkeyCapture = false;
                    g_hotkeyIndex = -1;
                    break;
                }
            }
            // мышка
            for (int m = 1; m <= 5; ++m)
            {
                int vk = (m == 1) ? VK_LBUTTON : (m == 2) ? VK_RBUTTON :
                         (m == 3) ? VK_MBUTTON : (m == 4) ? VK_XBUTTON1 : VK_XBUTTON2;
                if ((GetAsyncKeyState(vk) & 0x8000) != 0)
                {
                    *value = vk;
                    g_hotkeyCapture = false;
                    g_hotkeyIndex = -1;
                    break;
                }
            }
        }
        ImGui::PopID();
        ImGui::SameLine();
        ImGui::TextUnformatted(label);
    }

    inline void TabButton(const char* label, int tab, int& cur, float w)
    {
        const bool active = (cur == tab);
        if (active)
            ImGui::PushStyleColor(ImGuiCol_Button, g_accent);
        if (ImGui::Button(label, ImVec2(w, 34)))
            cur = tab;
        if (active)
            ImGui::PopStyleColor();
        ImGui::SameLine();
    }

    inline void DrawEspCatWidgets(EspCat& c)
    {
        ImGui::Checkbox("Box", &c.box); ImGui::SameLine();
        const char* styles[] = { "Box2D", "Corner" };
        ImGui::PushID("boxstyle");
        ImGui::Combo("##s", &c.box_style, styles, 2);
        ImGui::PopID();

        ImGui::Checkbox("Name", &c.name); ImGui::SameLine();
        ImGui::Checkbox("Health", &c.hp); ImGui::SameLine();
        ImGui::Checkbox("HP Text", &c.hptext);

        ImGui::Checkbox("Distance", &c.dist);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(90);
        const char* hps[] = { "Bar", "Text", "Both" };
        ImGui::PushID("hpstyle");
        ImGui::Combo("##h", &c.hp_style, hps, 3);
        ImGui::PopID();

        ColorButton("BoxCol", c.c_box); ImGui::SameLine();
        ImGui::TextUnformatted("Box");
        ColorButton("NameCol", c.c_name); ImGui::SameLine();
        ImGui::TextUnformatted("Name");
        ImGui::PushID("hpc");
        ColorButton("##c", c.c_hp); ImGui::SameLine();
        ImGui::PopID();
        ImGui::TextUnformatted("Health");
        ImGui::PushID("distc");
        ColorButton("##c", c.c_dist); ImGui::SameLine();
        ImGui::PopID();
        ImGui::TextUnformatted("Distance");
    }

    // ---------- рендер меню ----------
    inline void RenderMenu(float W, float H)
    {
        ImGui::SetNextWindowSize(ImVec2(920.0f, 540.0f), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin("rUSt", &g_open,
            ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings))
        {
            ImGui::End();
            return;
        }

        const float width = ImGui::GetWindowWidth();
        const float avail = width - ImGui::GetStyle().WindowPadding.x * 2.0f - ImGui::GetStyle().ItemSpacing.x * 4.0f;
        const float tw = avail / 6.0f;

        static int tab = 0;
        TabButton("Aimbot", 0, tab, tw);
        TabButton("Visuals", 1, tab, tw);
        TabButton("World", 2, tab, tw);
        TabButton("Functions", 3, tab, tw);
        TabButton("Misc", 4, tab, tw);
        TabButton("Settings", 5, tab, tw);
        ImGui::Separator();

        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 6.0f));

        if (tab == 0)
        {
            // ===== AIMBOT: Rage | Legit | Other =====
            if (ImGui::BeginTabBar("aimtabs"))
            {
                if (ImGui::BeginTabItem("Rage"))
                {
                    ImGui::Checkbox("Aim Enabled", &g_aimEnabled); ImGui::SameLine();
                    const char* methods[] = { "Memory", "Silent" };
                    ImGui::SetNextItemWidth(120);
                    ImGui::Combo("Method", &g_aimMethod, methods, 2);

                    const char* boxes[] = { "Head", "Neck", "Chest", "Stomach", "Pelvis" };
                    ImGui::SetNextItemWidth(140);
                    ImGui::Combo("Hitbox", &g_aimHitbox, boxes, 5);

                    ImGui::SliderFloat("FOV", &g_aimFov, 1.f, 180.f, "%.0f");
                    ImGui::SliderFloat("Silent FOV", &g_aimSilentFov, 1.f, 180.f, "%.0f");
                    ImGui::Checkbox("Show FOV", &g_aimShowFov); ImGui::SameLine();
                    ImGui::Checkbox("Show Silent FOV", &g_aimShowSilent);
                    ImGui::Checkbox("Tracer", &g_aimTracer);
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Legit"))
                {
                    ImGui::SliderFloat("Smoothness", &g_aimSmooth, 1.f, 20.f, "%.1f");
                    DrawHotkey("Aim Key", 0, &g_aimKey);
                    const char* modes[] = { "Toggle", "Hold", "Always", "Off" };
                    ImGui::SetNextItemWidth(120);
                    ImGui::Combo("Key Mode", &g_aimKeyMode, modes, 4);
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Other"))
                {
                    ImGui::Checkbox("Ignore Sleepers", &g_aimIgnoreSleep); ImGui::SameLine();
                    ImGui::Checkbox("Ignore Wounded", &g_aimIgnoreWounded);
                    ImGui::Checkbox("Ignore Team", &g_aimIgnoreTeam); ImGui::SameLine();
                    ImGui::Checkbox("Ignore NPC", &g_aimIgnoreNpc);
                    ImGui::Separator();
                    ImGui::Checkbox("Thick Bullets", &g_thick);
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(160);
                    ImGui::SliderFloat("##thick", &g_thickVal, 0.05f, 1.0f, "%.2f");
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
        }
        else if (tab == 1)
        {
            // ===== VISUALS: Enemy(Enemy|Bots) | Teammate | Sleep | Local =====
            if (ImGui::BeginTabBar("vistabs"))
            {
                if (ImGui::BeginTabItem("Enemy"))
                {
                    if (ImGui::BeginTabBar("enemytabs"))
                    {
                        if (ImGui::BeginTabItem("Enemy"))
                        {
                            DrawEspCatWidgets(g_enemy);
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem("Bots"))
                        {
                            DrawEspCatWidgets(g_bots);
                            ImGui::EndTabItem();
                        }
                        ImGui::EndTabBar();
                    }
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Teammate"))
                {
                    DrawEspCatWidgets(g_team);
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Sleep"))
                {
                    DrawEspCatWidgets(g_sleep);
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Local"))
                {
                    DrawEspCatWidgets(g_localEsp);
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
        }
        else if (tab == 2)
        {
            // ===== WORLD: руды/ресурсы + время/FOV =====
            if (ImGui::BeginTabBar("worldtabs"))
            {
                if (ImGui::BeginTabItem("Ores"))
                {
                    ImGui::Checkbox("Show Labels", &g_oreLabels);
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(140);
                    ImGui::SliderFloat("##oredist", &g_oreDist, 50.f, 3000.f, "%.0f m");
                    ImGui::SameLine();
                    ImGui::TextUnformatted("Max Distance");

                    for (int i = 1; i < resources::kind_count; ++i)
                    {
                        ImGui::PushID(i);
                        ImGui::Checkbox(res_name(i), &g_resOn[i]);
                        ImGui::SameLine();
                        char cid[32];
                        snprintf(cid, sizeof(cid), "##c%d", i);
                        ColorButton(cid, g_resColor[i]);
                        ImGui::PopID();
                        if (i % 4 != 0)
                            ImGui::SameLine();
                    }
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Time / FOV"))
                {
                    ImGui::Checkbox("Time Changer", &g_timeChanger);
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(200);
                    ImGui::SliderFloat("##time", &g_timeVal, 0.f, 24.f, "%.1f h");
                    ImGui::Checkbox("FOV Override", &g_fovOv);
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(200);
                    ImGui::SliderFloat("##fovov", &g_fovOvVal, 60.f, 120.f, "%.0f");
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }
        }
        else if (tab == 3)
        {
            // ===== FUNCTIONS (vlone) =====
            ImGui::Checkbox("Fly", &g_fly);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(140);
            ImGui::SliderFloat("##flysp", &g_flySpeed, 2.f, 60.f, "%.0f m/s");
            ImGui::TextDisabled("W/S - вперёд/назад, SPACE - вверх, CTRL - вниз");
            ImGui::Checkbox("Fake Admin", &g_fakeAdmin);
            ImGui::Checkbox("SpinBot", &g_spin);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(140);
            ImGui::SliderFloat("##spinsp", &g_spinSpeed, 30.f, 720.f, "%.0f deg/s");
            ImGui::Checkbox("No Sway", &g_noSway);
        }
        else if (tab == 4)
        {
            // ===== MISC =====
            ImGui::Checkbox("Crosshair", &g_crosshair);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(160);
            ImGui::SliderFloat("##chsize", &g_crosshairSize, 2.f, 20.f, "%.0f px");
            ImGui::Checkbox("Show FPS", &g_showFps);
        }
        else if (tab == 5)
        {
            // ===== SETTINGS =====
            ImGui::SliderFloat("Menu Size", &g_fontScale, 0.80f, 1.30f, "%.2f");
            ImGui::SliderFloat("Menu Padding X", &g_padX, -20.f, 40.f, "%.0f");
            ImGui::SliderFloat("Menu Padding Y", &g_padY, -20.f, 60.f, "%.0f");
            ImGui::SliderFloat("Menu Alpha", &g_alpha, 0.40f, 1.00f, "%.2f");
            ImGui::ColorEdit4("Menu Accent", &g_accent.x, ImGuiColorEditFlags_NoInputs);
            ImGui::Separator();

            if (ImGui::Button("Save Config"))
            {
                FILE* f = nullptr;
                if (fopen_s(&f, "rust_internal.cfg", "w"))
                {
                    ImGui::OpenPopup("##cfgerr");
                }
                else
                {
                    fprintf(f, "%d %d %d %d %d %d %d %d %d %d %d %d\n",
                        g_enemy.box, g_enemy.name, g_enemy.hp, g_enemy.hptext,
                        g_enemy.dist, (int)g_enemy.c_box, (int)g_enemy.c_name,
                        (int)g_enemy.c_hp, (int)g_enemy.c_dist,
                        g_enemy.box_style, g_enemy.hp_style, g_aimKey);
                    fprintf(f, "%d %d %d %d %d %d %d %d %d %d %d\n",
                        g_aimEnabled, g_aimMethod, g_aimHitbox,
                        (int)g_aimFov, (int)g_aimSilentFov,
                        g_aimShowFov, g_aimShowSilent, g_aimTracer,
                        (int)g_aimSmooth, g_aimKeyMode, g_thick);
                    fprintf(f, "%d %d %d %d %d %d %d\n",
                        g_bots.box, g_bots.name, (int)g_bots.c_box,
                        g_team.box, g_team.name, (int)g_team.c_box, g_sleep.box);
                    fprintf(f, "%d %d %d %d %d %d\n",
                        g_localEsp.box, g_localEsp.name, g_sleep.name,
                        g_sleep.dist, g_team.hp, g_bots.hp);
                    fprintf(f, "%d %f %d\n", g_crosshair ? 1 : 0, g_crosshairSize,
                        g_showFps ? 1 : 0);
                    for (int i = 1; i < resources::kind_count; ++i)
                        fprintf(f, "%d %u ", g_resOn[i] ? 1 : 0, g_resColor[i]);
                    fprintf(f, "\n");
                    fclose(f);
                }
            }
            ImGui::SameLine();
            if (ImGui::Button("Load Config"))
            {
                FILE* f = nullptr;
                if (!fopen_s(&f, "rust_internal.cfg", "r"))
                {
                    int a, b, c, d, e2, g, h, i2, j, k2, l;
                    if (fscanf(f, "%d %d %d %d %d %d %d %d %d %d %d %d",
                        &a, &b, &c, &d, &e2, (int*)&g_enemy.c_box, (int*)&g_enemy.c_name,
                        (int*)&g_enemy.c_hp, (int*)&g_enemy.c_dist,
                        &g_enemy.box_style, &g_enemy.hp_style, &g_aimKey) == 12)
                    {
                        g_enemy.box = a; g_enemy.name = b; g_enemy.hp = c;
                        g_enemy.hptext = d; g_enemy.dist = e2;
                    }
                    if (fscanf(f, "%d %d %d %d %d %d %d %d %d %d %d",
                        &a, &b, &c, &d, &e2, &g, &h, &i2, &j, &k2, &l) == 11)
                    {
                        g_aimEnabled = a; g_aimMethod = b; g_aimHitbox = c;
                        g_aimFov = (float)d; g_aimSilentFov = (float)e2;
                        g_aimShowFov = g; g_aimShowSilent = h; g_aimTracer = i2;
                        g_aimSmooth = (float)j; g_aimKeyMode = k2; g_thick = l;
                    }
                    if (fscanf(f, "%d %d %d %d %d %d %d",
                        &a, &b, (int*)&g_bots.c_box, &c, &d, (int*)&g_team.c_box, &e2) == 7)
                    {
                        g_bots.box = a; g_bots.name = b;
                        g_team.box = c; g_team.name = d; g_sleep.box = e2;
                    }
                    if (fscanf(f, "%d %d %d %d %d %d",
                        &a, &b, &c, &d, &e2, &g) == 6)
                    {
                        g_localEsp.box = a; g_localEsp.name = b; g_sleep.name = c;
                        g_sleep.dist = d; g_team.hp = e2; g_bots.hp = g;
                    }
                    float fs;
                    if (fscanf(f, "%d %f %d", &a, &fs, &b) == 3)
                    {
                        g_crosshair = a; g_crosshairSize = fs; g_showFps = b;
                    }
                    for (int i = 1; i < resources::kind_count; ++i)
                    {
                        int on; unsigned col;
                        if (fscanf(f, "%d %u", &on, &col) == 2)
                        {
                            g_resOn[i] = on; g_resColor[i] = col;
                        }
                    }
                    fclose(f);
                }
            }
        }

        ImGui::PopStyleVar();
        ImGui::End();
    }

    inline void ApplyTheme()
    {
        ImGuiStyle& st = ImGui::GetStyle();
        st.WindowPadding = ImVec2(10 + g_padX, 10 + g_padY);
        st.FramePadding = ImVec2(8, 5);
        st.ItemSpacing = ImVec2(8, 6);
        st.ScrollbarSize = 12.0f;
        st.WindowRounding = 6.0f;
        st.FrameRounding = 4.0f;
        st.PopupRounding = 6.0f;
        st.GrabRounding = 4.0f;
        st.ScrollbarRounding = 6.0f;
        st.Alpha = g_alpha;

        ImVec4* c = st.Colors;
        c[ImGuiCol_Text] = ImVec4(0.93f, 0.93f, 0.95f, 1.00f);
        c[ImGuiCol_TextDisabled] = ImVec4(0.50f, 0.50f, 0.55f, 1.00f);
        c[ImGuiCol_WindowBg] = ImVec4(0.11f, 0.11f, 0.12f, 1.00f);
        c[ImGuiCol_ChildBg] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
        c[ImGuiCol_PopupBg] = ImVec4(0.11f, 0.11f, 0.12f, 0.99f);
        c[ImGuiCol_Border] = ImVec4(0.20f, 0.20f, 0.24f, 0.60f);
        c[ImGuiCol_BorderShadow] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
        c[ImGuiCol_FrameBg] = ImVec4(0.16f, 0.16f, 0.18f, 1.00f);
        c[ImGuiCol_FrameBgHovered] = ImVec4(0.22f, 0.22f, 0.26f, 1.00f);
        c[ImGuiCol_FrameBgActive] = ImVec4(0.28f, 0.28f, 0.33f, 1.00f);
        c[ImGuiCol_TitleBg] = ImVec4(0.09f, 0.09f, 0.10f, 1.00f);
        c[ImGuiCol_TitleBgActive] = ImVec4(0.13f, 0.13f, 0.15f, 1.00f);
        c[ImGuiCol_TitleBgCollapsed] = ImVec4(0.09f, 0.09f, 0.10f, 1.00f);
        c[ImGuiCol_MenuBarBg] = ImVec4(0.13f, 0.13f, 0.15f, 1.00f);
        c[ImGuiCol_ScrollbarBg] = ImVec4(0.10f, 0.10f, 0.12f, 0.60f);
        c[ImGuiCol_ScrollbarGrab] = ImVec4(0.30f, 0.30f, 0.35f, 1.00f);
        c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.40f, 0.40f, 0.46f, 1.00f);
        c[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.50f, 0.50f, 0.58f, 1.00f);
        c[ImGuiCol_CheckMark] = g_accent;
        c[ImGuiCol_SliderGrab] = g_accent;
        c[ImGuiCol_SliderGrabActive] = ImVec4(1.0f, 0.70f, 0.82f, 1.00f);
        c[ImGuiCol_Button] = ImVec4(0.20f, 0.20f, 0.24f, 1.00f);
        c[ImGuiCol_ButtonHovered] = ImVec4(0.27f, 0.27f, 0.32f, 1.00f);
        c[ImGuiCol_ButtonActive] = ImVec4(0.35f, 0.35f, 0.41f, 1.00f);
        c[ImGuiCol_Header] = ImVec4(0.24f, 0.24f, 0.30f, 1.00f);
        c[ImGuiCol_HeaderHovered] = ImVec4(0.31f, 0.31f, 0.38f, 1.00f);
        c[ImGuiCol_HeaderActive] = ImVec4(0.38f, 0.38f, 0.46f, 1.00f);
        c[ImGuiCol_Separator] = ImVec4(0.28f, 0.28f, 0.33f, 1.00f);
        c[ImGuiCol_SeparatorHovered] = g_accent;
        c[ImGuiCol_SeparatorActive] = ImVec4(1.0f, 0.70f, 0.82f, 1.00f);
        c[ImGuiCol_ResizeGrip] = ImVec4(0.26f, 0.26f, 0.30f, 1.00f);
        c[ImGuiCol_ResizeGripHovered] = g_accent;
        c[ImGuiCol_ResizeGripActive] = ImVec4(1.0f, 0.70f, 0.82f, 1.00f);
        c[ImGuiCol_Tab] = ImVec4(0.16f, 0.16f, 0.19f, 1.00f);
        c[ImGuiCol_TabHovered] = ImVec4(0.30f, 0.30f, 0.36f, 1.00f);
        c[ImGuiCol_TabActive] = ImVec4(0.24f, 0.24f, 0.30f, 1.00f);
        c[ImGuiCol_TabUnfocused] = ImVec4(0.13f, 0.13f, 0.15f, 1.00f);
        c[ImGuiCol_TabUnfocusedActive] = ImVec4(0.18f, 0.18f, 0.21f, 1.00f);
        c[ImGuiCol_PlotLines] = g_accent;
        c[ImGuiCol_PlotHistogram] = g_accent;
        c[ImGuiCol_TableHeaderBg] = ImVec4(0.19f, 0.19f, 0.22f, 1.00f);
        c[ImGuiCol_TableBorderStrong] = ImVec4(0.30f, 0.30f, 0.35f, 1.00f);
        c[ImGuiCol_TableBorderLight] = ImVec4(0.24f, 0.24f, 0.28f, 1.00f);
        c[ImGuiCol_TableRowBg] = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
        c[ImGuiCol_TableRowBgAlt] = ImVec4(1.00f, 1.00f, 1.00f, 0.03f);
        c[ImGuiCol_TextSelectedBg] = ImVec4(0.30f, 0.30f, 0.40f, 0.55f);
        c[ImGuiCol_DragDropTarget] = g_accent;
        c[ImGuiCol_NavCursor] = g_accent;
        c[ImGuiCol_ModalWindowDimBg] = ImVec4(0.05f, 0.05f, 0.07f, 0.55f);
    }

    // ---------- world_to_screen: своя view-матрица (фолбэк) ----------
    inline bool world_to_screen(const float* v, const rust::vector3& p,
                                float W, float H, ImVec2& out)
    {
        const float x = v[0] * p.x + v[4] * p.y + v[8] * p.z + v[12];
        const float y = v[1] * p.x + v[5] * p.y + v[9] * p.z + v[13];
        const float w = v[3] * p.x + v[7] * p.y + v[11] * p.z + v[15];
        if (w <= 0.001f)
            return false;
        out.x = (x / w * 0.5f + 0.5f) * W;
        out.y = (0.5f - y / w * 0.5f) * H;
        return true;
    }

    // точка → экран: сперва спрашиваем Unity (Camera.WorldToScreenPoint —
    // стандарт интернал-ESP), при недоступности — своя view-матрица
    inline bool esp_project(const float* view, const rust::vector3& p,
                            float W, float H, ImVec2& out)
    {
        if (unity_w2s::project(p.x, p.y, p.z, W, H, out.x, out.y))
            return true;
        return world_to_screen(view, p, W, H, out);
    }

    inline bool any_res_on()
    {
        for (int k = 1; k < resources::kind_count; ++k)
            if (g_resOn[k]) return true;
        return false;
    }
}
