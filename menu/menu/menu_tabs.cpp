#include "menu.h"

#include <algorithm>
#include <cstdio>

namespace
{
    struct PreviewPage
    {
        const char* title;
        const char* subtitle;
        int subtab_count;
        const char* subtabs[6];
    };

    struct PreviewCard
    {
        const char* title;
        const char* options[5];
    };

    const PreviewPage preview_pages[max_tabs] = {
        { "RAGE", "Gameplay layout preview", 4, { "Main", "Hitscan", "Accuracy", "Advanced" } },
        { "LEGIT", "Visual layout preview", 4, { "Main", "RCS", "Weapon", "Other" } },
        { "ANTI-HIT", "Visual layout preview", 4, { "Angles", "Fake lag", "Movement", "Other" } },
        { "VISUALS", "Character and world preview", 6, { "Enemy", "Local", "Weapons", "Modulate", "Effects", "Camera" } },
        { "MISC", "Movement and interface preview", 3, { "Movement", "Events", "Other" } },
        { "SKINS", "Inventory layout preview", 4, { "Knife", "Gloves", "Inventory", "Settings" } },
        { "CONFIGS", "Interface layout preview", 3, { "Presets", "Settings", "About" } },
    };

    const PreviewCard preview_cards[max_tabs][3] = {
        {
            { "Main", { "Enable", "Auto fire", "Hide shots", "Quick stop", "Safe points" } },
            { "Hitscan", { "Head", "Chest", "Stomach", "Arms", "Legs" } },
            { "Accuracy", { "Hit chance", "Min damage", "Auto scope", "Multipoint", "Body aim" } },
        },
        {
            { "Aim", { "Enable", "Aim key", "FOV", "Smoothing", "Backtrack" } },
            { "Trigger", { "Triggerbot", "Auto wall", "Min damage", "Hitboxes", "Delay" } },
            { "Weapon", { "Pistols", "Rifles", "Snipers", "Knives", "Custom" } },
        },
        {
            { "Angles", { "Enable", "At targets", "Pitch", "Yaw", "Jitter" } },
            { "Fake lag", { "Enable", "Standing", "Moving", "In air", "Limit" } },
            { "Movement", { "Fake duck", "Slow walk", "Edge yaw", "Freestanding", "Manual" } },
        },
        {
            { "Players", { "Boxes", "Skeleton", "Name tags", "Health", "Weapons" } },
            { "World", { "Glow", "Chams", "Tracers", "Flags", "Offscreen" } },
            { "Effects", { "Smoke", "Flash", "Fog", "Sky", "Scope" } },
        },
        {
            { "Movement", { "Bunny hop", "Fast stop", "Fast duck", "Auto strafe", "Quick peek" } },
            { "HUD", { "Keybinds", "Spectators", "Bomb timer", "Watermark", "Notifications" } },
            { "Misc", { "Chat spam", "Clip camera", "Third person", "Viewmodel", "Unhook" } },
        },
        {
            { "Knife", { "Enable", "Model", "Wear", "Seed", "StatTrak" } },
            { "Gloves", { "Enable", "Model", "Wear", "Seed", "Color" } },
            { "Inventory", { "Skins", "Paint kits", "Stickers", "Quality", "Inspect" } },
        },
        {
            { "Presets", { "Default", "Competitive", "Legit", "Rage", "Custom" } },
            { "Interface", { "Accent color", "Animations", "Snow", "Blur", "Scale" } },
            { "System", { "Load", "Save", "Reset", "Refresh", "About" } },
        },
    };

    // These values belong only to the visual mockup. They are deliberately not
    // connected to g_cfg or to any gameplay system.
    bool preview_values[max_tabs][3][5]{};
    int preview_subtabs[max_tabs]{};

    ImU32 preview_with_alpha(ImU32 color, float alpha)
    {
        const auto a = static_cast<ImU32>(std::clamp(alpha, 0.f, 1.f) * 255.f);
        return (color & 0x00FFFFFFU) | (a << 24);
    }

    void preview_text(ImDrawList* list, const ImVec2& pos, const char* text, ImU32 color, bool large = false)
    {
        auto& font = large ? RENDER->fonts.dmg : RENDER->fonts.main;
        if (font.get())
            list->AddText(font.get(), font.get_size(), pos, color, text);
    }

    void preview_centered_text(ImDrawList* list, const ImVec2& center, const char* text, ImU32 color)
    {
        const auto size = ImGui::CalcTextSize(text, nullptr, true);
        preview_text(list, ImVec2(center.x - size.x * 0.5f, center.y - size.y * 0.5f), text, color);
    }
}

void c_menu::draw_ui_items()
{
    auto* list = get_draw_list();
    if (!list)
        return;

    const auto origin = get_window_pos();
    const float menu_alpha = get_alpha();

    static int previous_tab = -1;
    if (previous_tab != tab_selector)
    {
        tab_alpha = 0.f;
        previous_tab = tab_selector;
    }
    create_animation(tab_alpha, g_cfg.misc.menu, 0.25f, skip_disable | lerp_animation);
    const float content_alpha = menu_alpha * tab_alpha;

    static bool defaults_ready = false;
    if (!defaults_ready)
    {
        for (int tab = 0; tab < max_tabs; ++tab)
        {
            for (int card = 0; card < 3; ++card)
            {
                preview_values[tab][card][0] = true;
                preview_values[tab][card][2] = ((tab + card) % 2) == 0;
            }
        }
        defaults_ready = true;
    }

    const int tab = std::clamp(tab_selector, 0, max_tabs - 1);
    const auto& page = preview_pages[tab];
    const auto previous_cursor = ImGui::GetCursorPos();
    const auto body_min = origin + ImVec2(0.f, 64.f);
    const auto body_max = origin + ImVec2(720.f, 520.f);
    const ImU32 accent = g_cfg.misc.ui_color.base().as_imcolor();
    const ImU32 secondary = IM_COL32(177, 112, 255, 255);

    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.f, 0.f, 0.f, 0.f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.f, 0.f, 0.f, 0.f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.f, 0.f, 0.f, 0.f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.f, 0.f, 0.f, 0.f));

    list->PushClipRect(body_min, body_max);
    ImGui::PushClipRect(body_min, body_max, false);

    preview_text(list, origin + ImVec2(20.f, 79.f), page.title,
        preview_with_alpha(IM_COL32(242, 245, 255, 255), content_alpha), true);
    preview_text(list, origin + ImVec2(20.f, 104.f), page.subtitle,
        preview_with_alpha(IM_COL32(137, 148, 169, 255), content_alpha));

    char preview_label[64];
    std::snprintf(preview_label, sizeof(preview_label), "VISUAL PREVIEW  /  %02d", tab + 1);
    const auto preview_label_size = ImGui::CalcTextSize(preview_label, nullptr, true);
    preview_text(list, origin + ImVec2(700.f - preview_label_size.x, 84.f), preview_label,
        preview_with_alpha(accent, content_alpha * 0.8f));

    // Subtabs stay inside each top-level group. Selecting one only changes the
    // mockup page; it does not invoke a cheat feature.
    const int subtab_count = std::clamp(page.subtab_count, 1, 6);
    const float subtab_gap = 7.f;
    const float subtab_width = std::min(112.f, (680.f - subtab_gap * (subtab_count - 1)) / subtab_count);
    for (int i = 0; i < subtab_count; ++i)
    {
        const auto button_min = origin + ImVec2(20.f + i * (subtab_width + subtab_gap), 126.f);
        const auto button_max = button_min + ImVec2(subtab_width, 28.f);
        const auto id = "##preview_subtab_" + std::to_string(tab) + "_" + std::to_string(i);

        ImGui::SetCursorScreenPos(button_min);
        bool hovered = false;
        if (ImGui::ButtonEx(id.c_str(), ImVec2(subtab_width, 28.f), 0, &hovered))
            preview_subtabs[tab] = i;

        const bool selected = preview_subtabs[tab] == i;
        const auto background = selected ? accent : IM_COL32(255, 255, 255, 255);
        const float background_alpha = selected ? 0.20f * content_alpha : (hovered ? 0.09f : 0.035f) * content_alpha;
        list->AddRectFilled(button_min, button_max, preview_with_alpha(background, background_alpha), 6.f);
        list->AddRect(button_min, button_max,
            preview_with_alpha(selected ? accent : IM_COL32(83, 94, 115, 255), (selected ? 0.75f : 0.35f) * content_alpha), 6.f);
        if (selected)
            list->AddRectFilled(button_min + ImVec2(12.f, 26.f), button_max - ImVec2(12.f, 2.f),
                preview_with_alpha(accent, content_alpha), 1.f);

        preview_centered_text(list, (button_min + button_max) * 0.5f, page.subtabs[i],
            preview_with_alpha(selected ? IM_COL32(245, 248, 255, 255) : IM_COL32(151, 162, 182, 255), content_alpha));
    }

    const float card_gap = 12.f;
    const float card_width = (680.f - card_gap * 2.f) / 3.f;
    const float card_y = 172.f;
    const float card_height = 270.f;

    for (int card = 0; card < 3; ++card)
    {
        const auto card_min = origin + ImVec2(20.f + card * (card_width + card_gap), card_y);
        const auto card_max = card_min + ImVec2(card_width, card_height);
        list->AddRectFilled(card_min + ImVec2(0.f, 4.f), card_max + ImVec2(0.f, 4.f),
            preview_with_alpha(IM_COL32(0, 0, 0, 255), 0.20f * content_alpha), 9.f);
        list->AddRectFilled(card_min, card_max, preview_with_alpha(IM_COL32(22, 27, 38, 255), 0.94f * content_alpha), 9.f);
        list->AddRect(card_min, card_max, preview_with_alpha(IM_COL32(70, 82, 105, 255), 0.55f * content_alpha), 9.f);

        preview_text(list, card_min + ImVec2(14.f, 13.f), preview_cards[tab][card].title,
            preview_with_alpha(IM_COL32(235, 240, 250, 255), content_alpha));
        char card_number[8];
        std::snprintf(card_number, sizeof(card_number), "%02d", card + 1);
        preview_text(list, card_min + ImVec2(card_width - 34.f, 14.f), card_number,
            preview_with_alpha(card == 1 ? secondary : accent, 0.75f * content_alpha));
        list->AddLine(card_min + ImVec2(14.f, 39.f), ImVec2(card_max.x - 14.f, card_min.y + 39.f),
            preview_with_alpha(IM_COL32(83, 94, 115, 255), 0.35f * content_alpha), 1.f);

        for (int option = 0; option < 5; ++option)
        {
            const auto row_min = card_min + ImVec2(12.f, 54.f + option * 34.f);
            const float row_width = card_width - 24.f;
            char id[64];
            std::snprintf(id, sizeof(id), "##preview_%d_%d_%d", tab, card, option);

            ImGui::SetCursorScreenPos(row_min);
            bool hovered = false;
            const bool pressed = ImGui::ButtonEx(id, ImVec2(row_width, 30.f), 0, &hovered);
            if (pressed)
                preview_values[tab][card][option] = !preview_values[tab][card][option];

            const bool value = preview_values[tab][card][option];
            list->AddRectFilled(row_min, row_min + ImVec2(row_width, 30.f),
                preview_with_alpha(IM_COL32(255, 255, 255, 255), (hovered ? 0.075f : 0.025f) * content_alpha), 5.f);

            const auto box_min = row_min + ImVec2(10.f, 8.f);
            const auto box_max = box_min + ImVec2(14.f, 14.f);
            list->AddRectFilled(box_min, box_max, preview_with_alpha(IM_COL32(5, 8, 14, 255), 0.85f * content_alpha), 3.f);
            list->AddRect(box_min, box_max,
                preview_with_alpha(value ? accent : IM_COL32(100, 113, 137, 255), (value ? 0.95f : 0.55f) * content_alpha), 3.f);
            if (value)
            {
                const ImU32 check_color = preview_with_alpha(IM_COL32(245, 250, 255, 255), content_alpha);
                list->AddLine(box_min + ImVec2(3.f, 7.f), box_min + ImVec2(6.f, 10.f), check_color, 1.5f);
                list->AddLine(box_min + ImVec2(6.f, 10.f), box_min + ImVec2(12.f, 3.f), check_color, 1.5f);
            }

            preview_text(list, row_min + ImVec2(34.f, 7.f), preview_cards[tab][card].options[option],
                preview_with_alpha(value ? IM_COL32(229, 235, 247, 255) : IM_COL32(157, 169, 190, 255), content_alpha));
        }

        preview_text(list, card_min + ImVec2(14.f, card_height - 25.f), "VISUAL ONLY",
            preview_with_alpha(IM_COL32(103, 116, 139, 255), 0.65f * content_alpha));
    }

    preview_text(list, origin + ImVec2(20.f, 478.f), "AIRFLOW UI  /  INTERACTIVE MOCKUP",
        preview_with_alpha(IM_COL32(117, 131, 155, 255), content_alpha));
    preview_text(list, origin + ImVec2(490.f, 478.f), "GAMEPLAY LOGIC NOT CONNECTED",
        preview_with_alpha(secondary, 0.65f * content_alpha));

    ImGui::PopClipRect();
    list->PopClipRect();
    ImGui::PopStyleColor(4);
    ImGui::SetCursorPos(previous_cursor);
}
