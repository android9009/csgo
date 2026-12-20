#pragma once

#include <d3d11.h>

#include "imgui/imgui.h"
#include "resources/font.h"
#include "resources/logo_monarch.h"
#include "components.h"
#include "theme.h"
#include "../features/cache.h"
#include "../features/visuals/box.h"
#include "../features/visuals/health.h"
#include "../features/visuals/name.h"
#include "../features/aim.h"
#include "../features/world.h"
#include "../sdk/resources.h"
#include "res_icons.h"
#include "../core/memory.h"
#include "../sdk/offsets.h"
#include <cstdio>
#include <cctype>
#include <string>
#include <vector>
#include <fstream>
#include <filesystem>
#include <algorithm>
#include <Windows.h>
#include <shlobj.h>
#include <cstring>

extern bool g_vsync;
extern int g_fpsCap;
extern bool g_streamProof;
extern bool g_captureMode;
extern int g_menuKeyVk;

namespace Menu {

    ID3D11ShaderResourceView* LoadIconTexture(const unsigned char* png, int len);

    inline ID3D11ShaderResourceView* res_icon(int kind)
    {
        static ID3D11ShaderResourceView* cache[resources::kind_count] = {};
        static bool tried[resources::kind_count] = {};

        if (kind <= 0 || kind >= resources::kind_count)
            return nullptr;

        if (!tried[kind])
        {
            tried[kind] = true;
            if (const char* b64 = res_icons::blob(kind))
            {
                const std::vector<unsigned char> png = res_icons::decode(b64);
                if (!png.empty())
                    cache[kind] = LoadIconTexture(png.data(), (int)png.size());
            }
        }
        return cache[kind];
    }

    inline int imgui_key_to_vk(ImGuiKey k)    {
        if (k >= ImGuiKey_A && k <= ImGuiKey_Z)
            return 'A' + static_cast<int>(k - ImGuiKey_A);
        if (k >= ImGuiKey_0 && k <= ImGuiKey_9)
            return '0' + static_cast<int>(k - ImGuiKey_0);
        if (k >= ImGuiKey_F1 && k <= ImGuiKey_F12)
            return VK_F1 + static_cast<int>(k - ImGuiKey_F1);

        switch (k)
        {
        case ImGuiKey_Tab:         return VK_TAB;
        case ImGuiKey_Space:       return VK_SPACE;
        case ImGuiKey_Insert:      return VK_INSERT;
        case ImGuiKey_Delete:      return VK_DELETE;
        case ImGuiKey_Home:        return VK_HOME;
        case ImGuiKey_End:         return VK_END;
        case ImGuiKey_PageUp:      return VK_PRIOR;
        case ImGuiKey_PageDown:    return VK_NEXT;
        case ImGuiKey_LeftShift:   return VK_LSHIFT;
        case ImGuiKey_RightShift:  return VK_RSHIFT;
        case ImGuiKey_LeftCtrl:    return VK_LCONTROL;
        case ImGuiKey_RightCtrl:   return VK_RCONTROL;
        case ImGuiKey_LeftAlt:     return VK_LMENU;
        case ImGuiKey_RightAlt:    return VK_RMENU;
        case ImGuiKey_CapsLock:    return VK_CAPITAL;
        case ImGuiKey_MouseLeft:   return VK_LBUTTON;
        case ImGuiKey_MouseRight:  return VK_RBUTTON;
        case ImGuiKey_MouseMiddle: return VK_MBUTTON;
        default:                   return 0;
        }
    }

    inline ImGuiKey vk_to_imgui_key(int vk)
    {
        if (vk >= 'A' && vk <= 'Z')
            return static_cast<ImGuiKey>(ImGuiKey_A + (vk - 'A'));
        if (vk >= '0' && vk <= '9')
            return static_cast<ImGuiKey>(ImGuiKey_0 + (vk - '0'));
        if (vk >= VK_F1 && vk <= VK_F12)
            return static_cast<ImGuiKey>(ImGuiKey_F1 + (vk - VK_F1));

        switch (vk)
        {
        case VK_TAB:      return ImGuiKey_Tab;
        case VK_SPACE:    return ImGuiKey_Space;
        case VK_INSERT:   return ImGuiKey_Insert;
        case VK_DELETE:   return ImGuiKey_Delete;
        case VK_HOME:     return ImGuiKey_Home;
        case VK_END:      return ImGuiKey_End;
        case VK_PRIOR:    return ImGuiKey_PageUp;
        case VK_NEXT:     return ImGuiKey_PageDown;
        case VK_LSHIFT:   return ImGuiKey_LeftShift;
        case VK_RSHIFT:   return ImGuiKey_RightShift;
        case VK_LCONTROL: return ImGuiKey_LeftCtrl;
        case VK_RCONTROL: return ImGuiKey_RightCtrl;
        case VK_LMENU:    return ImGuiKey_LeftAlt;
        case VK_RMENU:    return ImGuiKey_RightAlt;
        case VK_CAPITAL:  return ImGuiKey_CapsLock;
        case VK_LBUTTON:  return ImGuiKey_MouseLeft;
        case VK_RBUTTON:  return ImGuiKey_MouseRight;
        case VK_MBUTTON:  return ImGuiKey_MouseMiddle;
        default:          return ImGuiKey_None;
        }
    }

    inline constexpr int MENU_WIDTH = 580;
    inline constexpr int MENU_HEIGHT = 540;
    inline constexpr float MENU_RADIUS = 6.0f;

    inline bool g_boxEsp = false;
    inline int  g_boxStyle = 0;
    inline int  g_healthStyle = 0;
    inline ImGuiKey g_freecamKey = ImGuiKey_None;
    inline int  g_freecamKeyVk = 0;

    inline ImGuiKey g_aimKey = ImGuiKey_MouseX2;
    inline int  g_aimKeyVk = VK_XBUTTON2;
    inline int  g_aimMethod = 0;
    inline int  g_aimHitbox = 0;
    inline int  g_aimKeyMode = 2;
    inline float g_aimSmooth = 4.0f;
    inline float g_aimFov = 180.0f;
    inline bool g_aimShowFov = false;
    inline bool g_aimSilent = false;
    inline bool g_aimEnabled = false;
    inline float g_silentFov = 720.0f;
    inline bool g_showSilentFov = false;
    inline bool g_showTracer = true;

    inline bool g_aimMethodOpen = false;
    inline bool g_aimHitboxOpen = false;
    inline bool g_aimKeyMenuOpen = false;
    inline bool g_boxStyleOpen = false;
    inline bool g_healthStyleOpen = false;
    inline bool g_optsOpen = false;
    inline bool g_cfgPopup = false;

    inline ImU32 g_espBoxColor = IM_COL32(255, 255, 255, 255);
    inline ImU32 g_espNameColor = IM_COL32(255, 255, 255, 255);
    inline ImU32 g_espDistanceColor = IM_COL32(235, 235, 242, 255);
    inline ImU32 g_espHealthColor = IM_COL32(96, 200, 120, 255);
    inline ImU32 g_espOreColor = IM_COL32(255, 200, 60, 255);

    inline bool  g_resOn[resources::kind_count] = {};
    inline bool  g_oreLabels = true;

    inline bool any_res_on()
    {
        for (int k = 1; k < resources::kind_count; ++k)
            if (g_resOn[k]) return true;
        return false;
    }

    inline ImU32 g_resColor[resources::kind_count] = {
        IM_COL32(255, 255, 255, 255),
        IM_COL32(255, 210, 60, 255),
        IM_COL32(190, 195, 205, 255),
        IM_COL32(210, 210, 210, 255),
        IM_COL32(120, 170, 255, 255),
        IM_COL32(120, 220, 130, 255),
        IM_COL32(190, 140, 90, 255),
        IM_COL32(225, 225, 225, 255),
        IM_COL32(160, 160, 175, 255),
        IM_COL32(235, 205, 90, 255),
        IM_COL32(200, 110, 160, 255),
        IM_COL32(200, 200, 240, 255),
        IM_COL32(240, 190, 100, 255),
        IM_COL32(230, 60, 90, 255),
        IM_COL32(180, 120, 220, 255),
        IM_COL32(250, 210, 90, 255),
        IM_COL32(90, 80, 60, 255),
        IM_COL32(210, 160, 70, 255),
        IM_COL32(255, 140, 190, 255) };

    inline constexpr int g_espSlots = 5 + resources::kind_count;

    inline ImU32* g_espCols[g_espSlots] = {
        &g_espBoxColor, &g_espNameColor, &g_espHealthColor, &g_espDistanceColor, &g_espOreColor,
        &g_resColor[0],  &g_resColor[1],  &g_resColor[2],  &g_resColor[3],  &g_resColor[4],
        &g_resColor[5],  &g_resColor[6],  &g_resColor[7],  &g_resColor[8],  &g_resColor[9],
        &g_resColor[10], &g_resColor[11], &g_resColor[12], &g_resColor[13], &g_resColor[14],
        &g_resColor[15], &g_resColor[16], &g_resColor[17], &g_resColor[18] };

    inline ImU32 g_espColDefault[g_espSlots] = {
        IM_COL32(255, 255, 255, 255),
        IM_COL32(255, 255, 255, 255),
        IM_COL32(235, 235, 242, 255),
        IM_COL32(96, 200, 120, 255),
        IM_COL32(255, 200, 60, 255),
        IM_COL32(255, 255, 255, 255),
        IM_COL32(255, 210, 60, 255),
        IM_COL32(190, 195, 205, 255),
        IM_COL32(210, 210, 210, 255),
        IM_COL32(120, 170, 255, 255),
        IM_COL32(120, 220, 130, 255),
        IM_COL32(190, 140, 90, 255),
        IM_COL32(225, 225, 225, 255),
        IM_COL32(160, 160, 175, 255),
        IM_COL32(235, 205, 90, 255),
        IM_COL32(200, 110, 160, 255),
        IM_COL32(200, 200, 240, 255),
        IM_COL32(240, 190, 100, 255),
        IM_COL32(230, 60, 90, 255),
        IM_COL32(180, 120, 220, 255),
        IM_COL32(250, 210, 90, 255),
        IM_COL32(90, 80, 60, 255),
        IM_COL32(210, 160, 70, 255),
        IM_COL32(255, 140, 190, 255) };
    inline int   g_colCtx = -1;
    inline ImVec2 g_colCtxPos{};
    inline ImVec2 g_selPos{};

    inline bool  eCtxOpen = false;
    inline int   eCtxTarget = 0;
    inline ImVec2 eCtxPos{};
    inline int   eCtxFrame = -1;

    inline bool  g_espOpen = false;
    inline int   g_espTarget = -1;
    inline ImVec2 g_espAnchor{};
    inline float eh = 0.0f, es = 0.0f, ev = 1.0f, ealpha = 1.0f;
    inline int   g_colTarget = -1;
    inline ImVec2 g_colAnchor{};
    inline float g_colH = 0.0f, g_colS = 0.0f, g_colV = 1.0f, g_colA = 1.0f;

    inline void ClosePopups()
    {
        g_aimMethodOpen = false;
        g_aimHitboxOpen = false;
        g_aimKeyMenuOpen = false;
        g_boxStyleOpen = false;
        g_healthStyleOpen = false;
        g_optsOpen = false;
        g_espOpen = false;
        eCtxOpen = false;
    }
    inline bool g_espName = false;
    inline bool g_espHealth = false;
    inline bool g_espHealthText = false;
    inline bool g_espDistance = false;

    inline bool world_to_screen(const float* m, const rust::vector3& p, float w, float h, ImVec2& out)
    {
        const float cx = m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12];
        const float cy = m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13];
        const float cw = m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15];

        if (!(cw > 1.0e-4f))
            return false;

        const float inv = 1.0f / cw;
        out.x = w * 0.5f * (1.0f + cx * inv);
        out.y = h * 0.5f * (1.0f - cy * inv);

        return std::isfinite(out.x) && std::isfinite(out.y);
    }

    inline void RenderOverlays(ImDrawList* dl, int sw, int sh)
    {
        if (!dl || !cache::game_focused())
            return;

        // синк настроек аима в общий конфиг рабочего потока aim
        aim::cfg.enabled = g_aimEnabled;
        aim::cfg.method = g_aimMethod;
        aim::cfg.hitbox = g_aimHitbox;
        aim::cfg.fov = g_aimFov;
        aim::cfg.silentFov = g_silentFov;
        aim::cfg.smooth = g_aimSmooth;
        aim::cfg.key = g_aimKeyVk;
        aim::cfg.keyMode = g_aimKeyMode;

        if (g_aimShowFov && g_aimFov > 0.0f)
        {
            const ImVec2 centre((float)sw * 0.5f, (float)sh * 0.5f);
            dl->AddCircle(centre, g_aimFov, IM_COL32(255, 255, 255, 90), 64, 1.0f);
            dl->AddCircle(centre, g_aimFov + 1.0f, IM_COL32(0, 0, 0, 120), 64, 1.0f);
        }

        if (g_showSilentFov && g_silentFov > 0.0f)
        {
            const ImVec2 centre((float)sw * 0.5f, (float)sh * 0.5f);
            dl->AddCircle(centre, g_silentFov, IM_COL32(255, 90, 90, 70), 96, 1.0f);
        }
        if (!g_boxEsp && !any_res_on())
            return;

        float view[16]{};
        if (!cache::read_view(view, (float)sw / (float)sh))
            return;

        const auto snap = cache::get();
        if (!snap || !snap->ready)
            return;

        const float W = (float)sw;
        const float H = (float)sh;

        if (g_boxEsp)
        {
            for (const cache::entity& e : snap->players)
            {
                if (e.is_local || !e.has_position || e.dead)
                    continue;
                const rust::vector3 head = e.head.sane()
                    ? e.head
                    : rust::vector3{ e.position.x, e.position.y + 1.8f, e.position.z };

                const rust::vector3 feet = e.pelvis.sane()
                    ? rust::vector3{ e.pelvis.x, e.pelvis.y - 0.95f, e.pelvis.z }
                    : e.position;

                const float height = head.y - feet.y;
                if (!(height > 0.2f && height < 3.0f))
                    continue;

                const float half = height * 0.24f;
                const float top_y = head.y - 0.06f;
                const float bot_y = feet.y + 0.06f;

                ImVec2 mn(1.0e9f, 1.0e9f), mx(-1.0e9f, -1.0e9f);
                bool ok = true;

                for (int i = 0; i < 8 && ok; ++i)
                {
                    const rust::vector3 corner{
                        head.x + ((i & 1) ? half : -half),
                        (i & 2) ? top_y : bot_y,
                        head.z + ((i & 4) ? half : -half) };

                    ImVec2 s{};
                    if (!world_to_screen(view, corner, W, H, s))
                    {
                        ok = false;
                        break;
                    }

                    mn.x = s.x < mn.x ? s.x : mn.x;
                    mn.y = s.y < mn.y ? s.y : mn.y;
                    mx.x = s.x > mx.x ? s.x : mx.x;
                    mx.y = s.y > mx.y ? s.y : mx.y;
                }

                if (!ok)
                    continue;

                const float bw = mx.x - mn.x;
                const float bh = mx.y - mn.y;

                if (bw < 2.0f || bh < 2.0f)
                    continue;
                if (bw > W * 1.5f || bh > H * 1.5f)
                    continue;
                if (mx.x < 0.0f || mx.y < 0.0f || mn.x > W || mn.y > H)
                    continue;

                if (g_boxStyle == 1)
                    visuals::box::draw_corner(dl, mn.x, mn.y, mx.x, mx.y, g_espBoxColor, true);
                else
                    visuals::box::draw(dl, mn.x, mn.y, mx.x, mx.y, g_espBoxColor, true);

                if (g_espHealth)
                {
                    visuals::health::draw(dl, mn.x, mn.y, mx.x, mx.y,
                                          e.health, e.max_health > 0.01f ? e.max_health : 100.0f, true,
                                          IM_COL32(0, 0, 0, 255), g_healthStyle == 0, true, 1.0f,
                                          g_healthStyle == 1 ? g_espHealthColor : 0);

                    if (g_espHealthText)
                    {
                        char hp_buf[16];
                        snprintf(hp_buf, sizeof(hp_buf), "%.0f", e.health);
                        ImFont* hf = visuals::text::font();
                        float fs = visuals::text::size();
                        if (hf)
                        {
                            const ImVec2 ts = hf->CalcTextSizeA(fs, FLT_MAX, 0.0f, hp_buf);
                            const float tx = mn.x - 8.0f - ts.x;
                            const float ty = (mn.y + mx.y) * 0.5f - ts.y * 0.5f;
                            visuals::text::outlined(dl, tx, ty, hp_buf, g_espHealthColor);
                        }
                    }
                }

                if (g_espName && !e.name.empty())
                    visuals::text::above(dl, mn.x, mn.y, mx.x, e.name, g_espNameColor);

                if (g_espDistance)
                {
                    char dist_buf[32];
                    snprintf(dist_buf, sizeof(dist_buf), "%.0fm", e.distance);
                    visuals::text::below(dl, mn.x, mx.y, mx.x, dist_buf, g_espDistanceColor);
                }
            }
        }

        if (g_showTracer && Menu::g_aimMethod == 1 && aim::g_have_target.load())
        {
            ImVec2 s{};
            if (world_to_screen(view, aim::g_target.load(), W, H, s))
            {
                dl->AddLine(ImVec2(W * 0.5f, H * 0.5f), s, IM_COL32(255, 90, 90, 140), 1.0f);
                dl->AddCircle(s, 5.0f, IM_COL32(255, 90, 90, 200), 12, 1.0f);
            }
        }

        if (any_res_on())
        {
            int drawn = 0;
            for (const cache::entity& o : snap->ores)
            {
                ImVec2 sp{};
                if (o.has_position && world_to_screen(view, o.position, W, H, sp)) ++drawn;
            }

            cache::ore_visible.store(drawn);

            const rust::vector3 from = snap->local_entity.has_position
                ? snap->local_entity.position
                : rust::vector3{};

            for (const cache::entity& o : snap->ores)
            {
                if (!o.has_position)
                    continue;
                if (o.kind <= 0 || o.kind >= resources::kind_count || !g_resOn[o.kind])
                    continue;

                ImVec2 s{};
                if (!world_to_screen(view, o.position, W, H, s))
                    continue;
                if (s.x < -32.0f || s.y < -32.0f || s.x > W + 32.0f || s.y > H + 32.0f)
                    continue;

                float dist = 0.0f;
                if (from.sane())
                {
                    const float dx = o.position.x - from.x;
                    const float dy = o.position.y - from.y;
                    const float dz = o.position.z - from.z;
                    dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                }

                const ImU32 col = g_resColor[o.kind];

                const float hs = 12.0f;
                if (ID3D11ShaderResourceView* tex = res_icon(o.kind))
                    dl->AddImage((ImTextureID)tex, ImVec2(s.x - hs, s.y - hs * 2.0f), ImVec2(s.x + hs, s.y));
                else
                    dl->AddCircleFilled(ImVec2(s.x, s.y - hs), 4.0f, col);

                if (g_oreLabels)
                {
                    char buf[56];
                    snprintf(buf, sizeof(buf), "%s %.0fm", resources::name((resources::kind)o.kind), dist);
                    visuals::text::below(dl, s.x - 40.0f, s.y + 1.0f, s.x + 40.0f, buf, col);
                }
            }
        }
    }

    inline ImVec4 u32_to_v4(ImU32 c) {
        return ImVec4(
            ((c >> IM_COL32_R_SHIFT) & 0xFF) / 255.0f,
            ((c >> IM_COL32_G_SHIFT) & 0xFF) / 255.0f,
            ((c >> IM_COL32_B_SHIFT) & 0xFF) / 255.0f,
            ((c >> IM_COL32_A_SHIFT) & 0xFF) / 255.0f);
    }

    inline ImU32 v4_to_u32(const ImVec4& v) {
        return IM_COL32(
            (int)(v.x * 255.0f + 0.5f),
            (int)(v.y * 255.0f + 0.5f),
            (int)(v.z * 255.0f + 0.5f),
            (int)(v.w * 255.0f + 0.5f));
    }

    inline void ColorButton(const char* label, ImU32* col, int id) {
        ImVec4 c = u32_to_v4(*col);
        ImGui::PushID(id);
        if (ImGui::ColorEdit4(label, &c.x, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_AlphaBar))
            *col = v4_to_u32(c);
        ImGui::PopID();
    }

    inline void ApplyTheme()
    {
        ImGuiStyle& s = ImGui::GetStyle();
        s.WindowRounding = MENU_RADIUS;
        s.FrameRounding = 4.0f;
        s.GrabRounding = 3.0f;
        s.TabRounding = 4.0f;
        s.ScrollbarRounding = 4.0f;
        s.WindowBorderSize = 1.0f;
        s.FrameBorderSize = 0.0f;
        s.WindowPadding = ImVec2(10, 10);
        s.FramePadding = ImVec2(6, 4);
        s.ItemSpacing = ImVec2(8, 6);
        s.ScrollbarSize = 10.0f;
        s.GrabMinSize = 8.0f;
        s.TabBorderSize = 0.0f;

        ImVec4* c = s.Colors;
        c[ImGuiCol_WindowBg]           = ImVec4(0.11f, 0.11f, 0.12f, 1.00f);
        c[ImGuiCol_ChildBg]            = ImVec4(0.14f, 0.14f, 0.15f, 1.00f);
        c[ImGuiCol_PopupBg]            = ImVec4(0.14f, 0.14f, 0.15f, 1.00f);
        c[ImGuiCol_Border]             = ImVec4(1.00f, 1.00f, 1.00f, 0.08f);
        c[ImGuiCol_FrameBg]            = ImVec4(1.00f, 1.00f, 1.00f, 0.06f);
        c[ImGuiCol_FrameBgHovered]     = ImVec4(1.00f, 1.00f, 1.00f, 0.10f);
        c[ImGuiCol_FrameBgActive]      = ImVec4(1.00f, 1.00f, 1.00f, 0.14f);
        c[ImGuiCol_TitleBg]            = ImVec4(0.11f, 0.11f, 0.12f, 1.00f);
        c[ImGuiCol_TitleBgActive]      = ImVec4(0.11f, 0.11f, 0.12f, 1.00f);
        c[ImGuiCol_MenuBarBg]          = ImVec4(0.14f, 0.14f, 0.15f, 1.00f);
        c[ImGuiCol_ScrollbarBg]        = ImVec4(0.00f, 0.00f, 0.00f, 0.00f);
        c[ImGuiCol_ScrollbarGrab]      = ImVec4(1.00f, 1.00f, 1.00f, 0.15f);
        c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(1.00f, 1.00f, 1.00f, 0.25f);
        c[ImGuiCol_ScrollbarGrabActive]  = ImVec4(1.00f, 1.00f, 1.00f, 0.35f);
        c[ImGuiCol_CheckMark]          = ImVec4(1.00f, 0.55f, 0.70f, 1.00f);
        c[ImGuiCol_SliderGrab]         = ImVec4(1.00f, 0.55f, 0.70f, 1.00f);
        c[ImGuiCol_SliderGrabActive]   = ImVec4(1.00f, 0.65f, 0.78f, 1.00f);
        c[ImGuiCol_Button]             = ImVec4(1.00f, 1.00f, 1.00f, 0.06f);
        c[ImGuiCol_ButtonHovered]      = ImVec4(1.00f, 1.00f, 1.00f, 0.12f);
        c[ImGuiCol_ButtonActive]       = ImVec4(1.00f, 0.55f, 0.70f, 0.40f);
        c[ImGuiCol_Header]             = ImVec4(1.00f, 0.55f, 0.70f, 0.20f);
        c[ImGuiCol_HeaderHovered]      = ImVec4(1.00f, 0.55f, 0.70f, 0.30f);
        c[ImGuiCol_HeaderActive]       = ImVec4(1.00f, 0.55f, 0.70f, 0.40f);
        c[ImGuiCol_Separator]          = ImVec4(1.00f, 1.00f, 1.00f, 0.08f);
        c[ImGuiCol_Tab]                = ImVec4(0.14f, 0.14f, 0.15f, 1.00f);
        c[ImGuiCol_TabHovered]         = ImVec4(1.00f, 0.55f, 0.70f, 0.30f);
        c[ImGuiCol_TabActive]          = ImVec4(1.00f, 0.55f, 0.70f, 0.20f);
        c[ImGuiCol_Text]               = ImVec4(0.90f, 0.90f, 0.92f, 1.00f);
        c[ImGuiCol_TextDisabled]       = ImVec4(0.50f, 0.50f, 0.52f, 1.00f);
    }

    inline void RenderMenu(bool open)
    {
        if (!open || !cache::game_focused())
        {
            ClosePopups();
            return;
        }

        static bool s_themed = false;
        if (!s_themed) { ApplyTheme(); s_themed = true; }

        static ImVec2 s_pos(60.0f, 50.0f);

        static bool g_vs = false, g_notif = true, g_auto = true, g_sp = false, g_cap = false;
        static float g_fps = 144.0f;
        static bool g_showFpsOverlay = false;

        static char cfgName[48] = "";
        static char cfgSearch[32] = "";
        static std::vector<std::string> cfgList;
        static bool cfgRefresh = true;
        static std::string cfgSel;

        static const std::string cfgDir = []
        {
            char p[MAX_PATH] = { 0 };
            SHGetFolderPathA(nullptr, CSIDL_DESKTOPDIRECTORY, nullptr, 0, p);
            return std::string(p) + "\\configs";
        }();

        auto cfgClean = [](const char* buf)
        {
            std::string out;
            for (const char* c = buf; c && *c && out.size() < 40; ++c)
            {
                if (std::strchr("\\/:*?\"<>|", *c)) continue;
                out.push_back(*c);
            }
            size_t a = out.find_first_not_of(" \t");
            size_t b = out.find_last_not_of(" \t");
            out = (a == std::string::npos) ? std::string() : out.substr(a, b - a + 1);
            if (out.size() > 4 && out.substr(out.size() - 4) == ".ini") out = out.substr(0, out.size() - 4);
            return out;
        };

        auto saveCfg = [&](const std::string& n)
        {
            std::error_code ec;
            std::filesystem::create_directories(cfgDir, ec);
            std::ofstream f(cfgDir + "\\" + n + ".ini", std::ios::trunc);
            if (!f) return;
            f << "vsync " << (g_vs ? 1 : 0) << "\n";
            f << "notifications " << (g_notif ? 1 : 0) << "\n";
            f << "autosave " << (g_auto ? 1 : 0) << "\n";
            f << "streamproof " << (g_sp ? 1 : 0) << "\n";
            f << "fps " << g_fps << "\n";
            f << "esp_box " << (g_boxEsp ? 1 : 0) << "\n";
            f << "esp_name " << (g_espName ? 1 : 0) << "\n";
            f << "esp_health " << (g_espHealth ? 1 : 0) << "\n";
            f << "esp_health_text " << (g_espHealthText ? 1 : 0) << "\n";
            f << "esp_distance " << (g_espDistance ? 1 : 0) << "\n";
            f << "box_style " << g_boxStyle << "\n";
            f << "health_style " << g_healthStyle << "\n";
            f << "aim_key " << g_aimKeyVk << "\n";
            f << "aim_method " << g_aimMethod << "\n";
            f << "aim_hitbox " << g_aimHitbox << "\n";
            f << "aim_smooth " << (int)(g_aimSmooth + 0.5f) << "\n";
            f << "aim_fov " << (int)(g_aimFov + 0.5f) << "\n";
            f << "aim_showfov " << (g_aimShowFov ? 1 : 0) << "\n";
            f << "aim_mode " << g_aimKeyMode << "\n";
            f << "esp_box_col " << (int)(g_espBoxColor & 0x00FFFFFFu) << "\n";
            f << "esp_name_col " << (int)(g_espNameColor & 0x00FFFFFFu) << "\n";
            f << "esp_dist_col " << (int)(g_espDistanceColor & 0x00FFFFFFu) << "\n";
            f << "esp_hp_col " << (int)(g_espHealthColor & 0x00FFFFFFu) << "\n";
        };

        auto loadCfg = [&](const std::string& n)
        {
            std::ifstream f(cfgDir + "\\" + n + ".ini");
            if (!f) return;
            std::string k;
            while (f >> k)
            {
                if (k == "keybind" || k == "watermark") { int v; f >> v; }
                else if (k == "vsync") { int v; f >> v; g_vs = v != 0; }
                else if (k == "notifications") { int v; f >> v; g_notif = v != 0; }
                else if (k == "autosave") { int v; f >> v; g_auto = v != 0; }
                else if (k == "streamproof") { int v; f >> v; g_sp = v != 0; }
                else if (k == "fps") { float v; f >> v; g_fps = std::clamp(v, 30.0f, 240.0f); }
                else if (k == "esp_box") { int v; f >> v; g_boxEsp = v != 0; }
                else if (k == "esp_name") { int v; f >> v; g_espName = v != 0; }
                else if (k == "esp_health") { int v; f >> v; g_espHealth = v != 0; }
                else if (k == "esp_health_text") { int v; f >> v; g_espHealthText = v != 0; }
                else if (k == "esp_distance") { int v; f >> v; g_espDistance = v != 0; }
                else if (k == "box_style") { int v; f >> v; g_boxStyle = (v == 1) ? 1 : 0; }
                else if (k == "health_style") { int v; f >> v; g_healthStyle = (v == 1) ? 1 : 0; }
                else if (k == "freecam_key") { int v; f >> v; g_freecamKeyVk = v; g_freecamKey = vk_to_imgui_key(v); }
                else if (k == "aim_key") { int v; f >> v; g_aimKeyVk = v; g_aimKey = vk_to_imgui_key(v); }
                else if (k == "aim_method") { int v; f >> v; g_aimMethod = (v == 1) ? 1 : 0; }
                else if (k == "aim_hitbox") { int v; f >> v; g_aimHitbox = std::clamp(v, 0, 3); }
                else if (k == "aim_smooth") { int v; f >> v; g_aimSmooth = (float)std::clamp(v, 1, 20); }
                else if (k == "aim_fov") { int v; f >> v; g_aimFov = (float)std::clamp(v, 20, 500); }
                else if (k == "aim_showfov") { int v; f >> v; g_aimShowFov = v != 0; }
                else if (k == "aim_mode") { int v; f >> v; g_aimKeyMode = std::clamp(v, 0, 3); }
                else if (k == "esp_box_col") { int v; f >> v; g_espBoxColor = IM_COL32((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF, 255); }
                else if (k == "esp_name_col") { int v; f >> v; g_espNameColor = IM_COL32((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF, 255); }
                else if (k == "esp_dist_col") { int v; f >> v; g_espDistanceColor = IM_COL32((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF, 255); }
                else if (k == "esp_hp_col") { int v; f >> v; g_espHealthColor = IM_COL32((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF, 255); }
                else { std::string skip; std::getline(f, skip); }
            }
        };

        ImGui::SetNextWindowPos(s_pos, ImGuiCond_Once);
        ImGui::SetNextWindowSize(ImVec2((float)MENU_WIDTH, (float)MENU_HEIGHT), ImGuiCond_Once);

        ImGui::Begin("mmallocate##menu", nullptr, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoResize);
        s_pos = ImGui::GetWindowPos();

        static int s_sel = 0;

        if (ImGui::BeginTabBar("##tabs"))
        {
            if (ImGui::BeginTabItem("Aim"))    { s_sel = 0; ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Visuals")) { s_sel = 1; ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("World"))   { s_sel = 2; ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Settings")){ s_sel = 3; ImGui::EndTabItem(); }
            ImGui::EndTabBar();
        }

        ImGui::BeginChild("##content", ImVec2(0, 0), true);

        if (s_sel == 0)
        {
            static bool aimCap = false;
            static const char* modeNames[4] = { "Toggle", "Hold", "Always on", "Hold off" };
            static const char* methodNames[2] = { "Memory", "Silent Aim" };
            static const char* hitboxNames[4] = { "Head", "Torso", "Left Leg", "Right Leg" };

            ImGui::Checkbox("Aim Enabled", &g_aimEnabled);

            ImGui::Text("Aim Key: %s", aimCap ? "Press a key..." : (g_aimKey == ImGuiKey_None ? "None" : ImGui::GetKeyName(g_aimKey)));
            ImGui::SameLine();
            if (ImGui::SmallButton(aimCap ? "Cancel" : "Bind"))
                aimCap = !aimCap;

            if (aimCap)
            {
                for (int k = ImGuiKey_Tab; k < ImGuiKey_NamedKey_END; ++k)
                {
                    if (!ImGui::IsKeyPressed(static_cast<ImGuiKey>(k), false))
                        continue;
                    g_aimKey = static_cast<ImGuiKey>(k);
                    g_aimKeyVk = imgui_key_to_vk(g_aimKey);
                    aimCap = false;
                    break;
                }
            }

            ImGui::Combo("Key Mode", &g_aimKeyMode, modeNames, 4);
            ImGui::Combo("Method", &g_aimMethod, methodNames, 2);
            ImGui::Combo("Hitbox", &g_aimHitbox, hitboxNames, 4);

            ImGui::Separator();

            ImGui::Checkbox("Thick Bullets", &world::thick_on);
            ImGui::SliderFloat("Thickness", &world::thick_value, 0.1f, 8.0f, "%.1f");

            ImGui::Separator();

            ImGui::SliderFloat("Smoothness", &g_aimSmooth, 1.0f, 20.0f, "%.0f");
            ImGui::SliderFloat("FOV", &g_aimFov, 20.0f, 500.0f, "%.0f");
            ImGui::SliderFloat("Silent FOV", &g_silentFov, 20.0f, 1080.0f, "%.0f");

            ImGui::Separator();

            ImGui::Checkbox("Show FOV Circle", &g_aimShowFov);
            ImGui::Checkbox("Show Silent FOV", &g_showSilentFov);
            ImGui::Checkbox("Tracer", &g_showTracer);
        }
        else if (s_sel == 1)
        {
            ImGui::Text("Player ESP");
            ImGui::Separator();

            ImGui::Checkbox("Box ESP", &g_boxEsp);
            if (g_boxEsp)
            {
                ImGui::SameLine();
                ColorButton("##boxcol", &g_espBoxColor, 100);
                static const char* styleNames[2] = { "Full", "Corner" };
                ImGui::Combo("Box Style", &g_boxStyle, styleNames, 2);
            }

            ImGui::Checkbox("Name", &g_espName);
            if (g_espName) { ImGui::SameLine(); ColorButton("##namecol", &g_espNameColor, 101); }

            ImGui::Checkbox("Health", &g_espHealth);
            if (g_espHealth)
            {
                ImGui::SameLine();
                ColorButton("##hpcol", &g_espHealthColor, 102);
                static const char* healthNames[2] = { "Gradient", "Solid" };
                ImGui::Combo("Health Style", &g_healthStyle, healthNames, 2);
                ImGui::Checkbox("Health Text", &g_espHealthText);
            }

            ImGui::Checkbox("Distance", &g_espDistance);
            if (g_espDistance) { ImGui::SameLine(); ColorButton("##distcol", &g_espDistanceColor, 103); }

            ImGui::Spacing();
            ImGui::Text("Resources / Ores");
            ImGui::Separator();

            ImGui::Checkbox("Show Labels", &g_oreLabels);

            static const int kinds[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17 };
            for (int i = 0; i < 17; ++i)
            {
                const int k = kinds[i];
                ImGui::PushID(200 + k);
                ImGui::Checkbox(resources::name((resources::kind)k), &g_resOn[k]);
                ImGui::SameLine();
                ImVec4 rc = u32_to_v4(g_resColor[k]);
                if (ImGui::ColorEdit4("##rcol", &rc.x, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel))
                    g_resColor[k] = v4_to_u32(rc);
                ImGui::PopID();
            }
        }
        else if (s_sel == 2)
        {
            ImGui::Checkbox("Time Changer", &world::time_on);
            if (world::time_on)
                ImGui::SliderFloat("Hour", &world::hour, 0.0f, 24.0f, "%.1f h");

            ImGui::Spacing();

            ImGui::Checkbox("FOV Override", &world::fov_on);
            if (world::fov_on)
                ImGui::SliderFloat("FOV##world", &world::fov, 40.0f, 140.0f, "%.0f");
        }
        else if (s_sel == 3)
        {
            ImGui::Text("General");
            ImGui::Separator();

            ImGui::Checkbox("Vsync", &g_vs);
            ImGui::Checkbox("Notifications", &g_notif);
            ImGui::Checkbox("Auto-save", &g_auto);
            ImGui::Checkbox("Stream-proof", &g_sp);
            ImGui::Checkbox("Capture Mode", &g_cap);

            ImGui::SliderFloat("FPS Cap", &g_fps, 30.0f, 240.0f, "%.0f");

            ImGui::Spacing();
            ImGui::Text("Configs");
            ImGui::Separator();

            if (cfgRefresh)
            {
                cfgRefresh = false;
                cfgList.clear();
                std::error_code ec;
                std::filesystem::create_directories(cfgDir, ec);
                for (auto& e : std::filesystem::directory_iterator(cfgDir, ec))
                {
                    if (!e.is_regular_file(ec)) continue;
                    auto p = e.path();
                    if (p.extension() != ".ini") continue;
                    cfgList.push_back(p.stem().string());
                }
                std::sort(cfgList.begin(), cfgList.end());
            }

            ImGui::InputTextWithHint("##cfgSearch", "Search...", cfgSearch, sizeof(cfgSearch));

            auto lower = [](std::string s) { for (auto& c : s) c = (char)std::tolower((unsigned char)c); return s; };
            const std::string sl = lower(std::string(cfgSearch));

            if (ImGui::BeginListBox("##cfgList", ImVec2(-FLT_MIN, 100)))
            {
                for (auto& n : cfgList)
                {
                    if (!sl.empty() && lower(n).find(sl) == std::string::npos) continue;
                    const bool sel = (n == cfgSel);
                    if (ImGui::Selectable(n.c_str(), sel))
                        cfgSel = n;
                }
                ImGui::EndListBox();
            }

            ImGui::InputTextWithHint("##cfgName", "Config name", cfgName, sizeof(cfgName));

            if (ImGui::Button("Create", ImVec2(80, 0)))
            {
                std::string clean = cfgClean(cfgName);
                if (!clean.empty()) { saveCfg(clean); cfgSel = clean; cfgName[0] = '\0'; cfgRefresh = true; }
            }
            ImGui::SameLine();
            if (ImGui::Button("Load", ImVec2(80, 0)))
            {
                if (!cfgSel.empty()) loadCfg(cfgSel);
            }
            ImGui::SameLine();
            if (ImGui::Button("Save", ImVec2(80, 0)))
            {
                if (!cfgSel.empty()) saveCfg(cfgSel);
                else { std::string clean = cfgClean(cfgName); if (!clean.empty()) { saveCfg(clean); cfgSel = clean; cfgName[0] = '\0'; cfgRefresh = true; } }
            }
            ImGui::SameLine();
            if (ImGui::Button("Delete", ImVec2(80, 0)))
            {
                if (!cfgSel.empty())
                {
                    std::error_code ec;
                    std::filesystem::remove(cfgDir + "\\" + cfgSel + ".ini", ec);
                    cfgSel.clear();
                    cfgRefresh = true;
                }
            }
        }

        ImGui::EndChild();

        g_vsync = g_vs;
        g_streamProof = g_sp;
        g_captureMode = g_cap;
        g_fpsCap = (int)(g_fps + 0.5f);

        ImGui::End();
    }
}
