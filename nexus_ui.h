#pragma once

namespace NexusUI {

static ImVec4 Shade(int gray, float alpha = 1.0f)
{
    const float v = gray / 255.0f;
    return ImVec4(v, v, v, alpha);
}

struct Palette {
    ImVec4 canvas, panel, ink, muted, line, edge, field, hover, pressed;
};

static const Palette dark = {
    Shade(16), Shade(27), Shade(250), Shade(181), Shade(53), Shade(102), Shade(38), Shade(48), Shade(66)
};
static const Palette light = {
    Shade(255), Shade(244), Shade(17), Shade(89), Shade(218), Shade(150), Shade(255), Shade(230), Shade(208)
};
static Palette colors = dark;

static void ApplyPalette()
{
    colors = g_darkMode ? dark : light;
    auto& c = ImGui::GetStyle().Colors;
    for (int i = 0; i < ImGuiCol_COUNT; ++i) c[i] = colors.muted;
    c[ImGuiCol_Text] = colors.ink;
    c[ImGuiCol_TextDisabled] = colors.muted;
    c[ImGuiCol_WindowBg] = colors.canvas;
    c[ImGuiCol_ChildBg] = c[ImGuiCol_PopupBg] = colors.panel;
    c[ImGuiCol_Border] = c[ImGuiCol_Separator] = colors.line;
    c[ImGuiCol_BorderShadow] = c[ImGuiCol_ScrollbarBg] = Shade(0, 0);
    c[ImGuiCol_FrameBg] = c[ImGuiCol_Button] = c[ImGuiCol_TitleBg] = colors.field;
    c[ImGuiCol_FrameBgHovered] = c[ImGuiCol_ButtonHovered] = c[ImGuiCol_HeaderHovered] = colors.hover;
    c[ImGuiCol_FrameBgActive] = c[ImGuiCol_ButtonActive] = c[ImGuiCol_HeaderActive] = colors.pressed;
    c[ImGuiCol_Header] = c[ImGuiCol_TitleBgActive] = colors.field;
    c[ImGuiCol_CheckMark] = c[ImGuiCol_NavCursor] = c[ImGuiCol_SliderGrabActive] = colors.ink;
    c[ImGuiCol_ScrollbarGrab] = colors.edge;
    c[ImGuiCol_ScrollbarGrabActive] = colors.ink;
    c[ImGuiCol_TextSelectedBg] = Shade(128, 0.45f);
    c[ImGuiCol_ModalWindowDimBg] = Shade(0, 0.62f);
}

static void ApplyStyle()
{
    auto& s = ImGui::GetStyle();
    s.WindowRounding = s.ChildRounding = s.PopupRounding = 8;
    s.FrameRounding = s.GrabRounding = s.ScrollbarRounding = 6;
    s.WindowBorderSize = s.ChildBorderSize = s.FrameBorderSize = s.PopupBorderSize = 1;
    s.WindowPadding = ImVec2(16, 14);
    s.FramePadding = ImVec2(10, 8);
    s.ItemSpacing = ImVec2(8, 0);
    s.ScrollbarSize = 10;
    s.GrabMinSize = 14;
    s.DisabledAlpha = 0.70f;
    ApplyPalette();
}

static void Font(ImFont* font)
{
    ImGui::PushFont(font ? font : ImGui::GetIO().Fonts->Fonts[0]);
}

static ImU32 Ink(const ImVec4& c) { return ImGui::GetColorU32(c); }
static bool ItemDisabled() { return (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) != 0; }
static ImU32 ControlInk() { return Ink(ItemDisabled() ? colors.muted : colors.ink); }

static void Gap(float height) { ImGui::Dummy(ImVec2(0, height)); }

static void Note(const char* text)
{
    Font(g_fontSmall);
    ImGui::PushStyleColor(ImGuiCol_Text, colors.muted);
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(text);
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

enum class Icon { Map, Camera, Layers, Display, Categories, File };

static void DrawIcon(Icon icon, ImVec2 p)
{
    auto* dl = ImGui::GetWindowDrawList();
    const auto ink = Ink(colors.ink);
    auto point = [p](float x, float y) { return ImVec2(p.x + x, p.y + y); };
    auto line = [&](int x, int y, int a, int b) { dl->AddLine(point(x, y), point(a, b), ink, 1.5f); };
    switch (icon) {
        case Icon::Map:
            for (int i = 0; i <= 3; ++i) {
                int x = 1 + 5 * i, y = i % 2 ? 1 : 4;
                line(x, y, x, y + 12);
                if (i < 3) {
                    line(x, y, x + 5, 5 - y);
                    line(x, y + 12, x + 5, 17 - y);
                }
            }
            break;
        case Icon::Camera:
            dl->AddRect(point(0, 4), point(17, 16), ink, 3, 0, 1.5f);
            dl->AddCircle(point(9, 10), 3, ink, 16, 1.5f);
            line(5, 4, 7, 1); line(7, 1, 11, 1); line(11, 1, 13, 4);
            break;
        case Icon::Layers:
            dl->AddQuad(point(9, 1), point(17, 5), point(9, 9), point(1, 5), ink, 1.5f);
            for (int y : {9, 13}) { line(1, y, 9, y + 4); line(9, y + 4, 17, y); }
            break;
        case Icon::Display:
            dl->AddRect(point(0, 1), point(17, 13), ink, 2, 0, 1.5f);
            line(9, 13, 9, 17); line(4, 17, 14, 17);
            break;
        case Icon::Categories:
            for (int x : {1, 11}) for (int y : {1, 11})
                dl->AddRect(point(x, y), point(x + 6, y + 6), ink, 1.5f, 0, 1.5f);
            break;
        case Icon::File:
            dl->AddRect(point(2, 0), point(15, 17), ink, 2, 0, 1.5f);
            line(5, 6, 12, 6); line(5, 10, 10, 10);
            break;
    }
}

static void BeginPanel(const char* id)
{
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoScrollbar |
                                   (g_page == 0 ? ImGuiWindowFlags_NoScrollWithMouse : ImGuiWindowFlags_None);
    ImGui::BeginChild(id, ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY |
                     ImGuiChildFlags_AlwaysAutoResize, flags);
}

static void Heading(Icon icon, const char* text, bool compact = false)
{
    auto p = ImGui::GetCursorScreenPos();
    DrawIcon(icon, ImVec2(p.x, p.y + 3));
    ImGui::SetCursorScreenPos(ImVec2(p.x + 28, p.y + 1));
    Font(g_fontBold);
    ImGui::TextUnformatted(text);
    ImGui::PopFont();
    Gap(compact ? 6 : 12);
    ImGui::Separator();
    Gap(compact ? 3 : 5);
}

template<typename Left, typename Right>
static void Columns(const char* id, Left left, Right right, float minWidth = 650)
{
    if (ImGui::GetContentRegionAvail().x < minWidth) {
        left();
        Gap(16);
        right();
        return;
    }
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(8, 0));
    if (ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_NoPadOuterX)) {
        ImGui::TableNextColumn();
        left();
        ImGui::TableNextColumn();
        right();
        ImGui::EndTable();
    }
    ImGui::PopStyleVar();
}

static bool Button(const char* label, float width, bool primary = false)
{
    if (primary) {
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0);
        ImGui::PushStyleColor(ImGuiCol_Text, colors.canvas);
        ImGui::PushStyleColor(ImGuiCol_Button, colors.ink);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, g_darkMode ? Shade(224) : Shade(42));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, g_darkMode ? Shade(196) : Shade(67));
    }
    const bool clicked = ImGui::Button(label, ImVec2(width, 34));
    if (primary) {
        ImGui::PopStyleColor(4);
        ImGui::PopStyleVar();
    }
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return clicked;
}

static bool Check(const char* label, bool& value, float height = 38, bool compact = false)
{
    const float width = compact ? ImGui::CalcTextSize(label).x + 30 : ImGui::GetContentRegionAvail().x;
    const auto p = ImGui::GetCursorScreenPos();
    const bool changed = ImGui::InvisibleButton(label, ImVec2(width, height));
    if (changed) value = !value;
    const bool hover = ImGui::IsItemHovered();
    if (hover) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    auto* dl = ImGui::GetWindowDrawList();
    if (hover) dl->AddRectFilled(ImVec2(p.x - 6, p.y + 1), ImVec2(p.x + width + 6, p.y + height - 1), Ink(colors.hover), 6);
    float x = compact ? p.x : p.x + width - 20;
    float y = p.y + (height - 20) / 2;
    const ImU32 foreground = ControlInk();
    const ImU32 empty = Ink(ItemDisabled() ? colors.line : colors.field);
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + 20, y + 20), value ? foreground : empty, 6);
    if (!value) dl->AddRect(ImVec2(x, y), ImVec2(x + 20, y + 20), hover ? foreground : Ink(colors.edge), 6);
    if (value) ImGui::RenderCheckMark(dl, ImVec2(x + 4, y + 4), Ink(colors.canvas), 12);
    dl->AddText(ImVec2(p.x + (compact ? 30 : 0), p.y + (height - ImGui::GetFontSize()) / 2), foreground, label);
    return changed;
}

static bool Slider(const char* label, float& value, float low, float high)
{
    ImGui::PushID(label);
    Gap(6);
    const auto p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    ImGui::TextUnformatted(label);
    Gap(5);
    const bool editing = ImGui::TempInputIsActive(ImGui::GetID("##value"));
    if (!editing) {
        for (auto c : { ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive,
                        ImGuiCol_Text, ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive, ImGuiCol_Border })
            ImGui::PushStyleColor(c, Shade(0, 0));
    }
    ImGui::SetNextItemWidth(w);
    const bool changed = ImGui::SliderFloat("##value", &value, low, high, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    auto* dl = ImGui::GetWindowDrawList();
    if (!editing) {
        ImGui::PopStyleColor(7);
        const float y = ImGui::GetItemRectMin().y + ImGui::GetItemRectSize().y / 2;
        const float x = p.x + 9, end = p.x + w - 9;
        const float thumb = x + (end - x) * std::clamp((value - low) / (high - low), 0.0f, 1.0f);
        dl->AddRectFilled(ImVec2(x, y - 2), ImVec2(end, y + 2), Ink(colors.edge), 2);
        if (thumb > x) dl->AddRectFilled(ImVec2(x, y - 2), ImVec2(thumb, y + 2), Ink(colors.ink), 2);
        dl->AddCircleFilled(ImVec2(thumb, y), ImGui::IsItemHovered() || ImGui::IsItemActive() ? 9 : 7, Ink(colors.ink));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ctrl-click to enter a value");
    }
    char text[32];
    std::snprintf(text, sizeof(text), "%.0f", value);
    dl->AddText(ImVec2(p.x + w - ImGui::CalcTextSize(text).x, p.y), Ink(colors.muted), text);
    ImGui::PopID();
    return changed;
}

static void MapPanel(bool compact)
{
    BeginPanel("Map");
    Heading(Icon::Map, "Map features", compact);
    const float rowHeight = compact ? 30 : (g_featClickableUnits.enabled ? 36 : 40);
    for (int i = 0; i < g_allFeaturesCount; ++i) {
        bool on = g_allFeatures[i].toggle->enabled;
        if (Check(g_allFeatures[i].name, on, rowHeight)) {
            if (on) {
                EnableFeature(*g_allFeatures[i].toggle);
            } else {
                DisableFeature(*g_allFeatures[i].toggle);
                if (g_allFeatures[i].toggle == &g_featMaphack)
                    SetFogMode(g_fogMode);
            }
        }
        if (g_allFeatures[i].toggle == &g_featClickableUnits && g_featClickableUnits.enabled) {
            Note("Warning: Some custom games can detect this. (DotA is safe!)");
            Gap(6);
        }
    }
    ImGui::EndChild();
}

static void ViewPanel(bool compact)
{
    BeginPanel("Camera");
    Heading(Icon::Camera, "Camera", compact);
    float dist = g_desiredCamDist > 0.0f ? g_desiredCamDist : CAMERA_DIST_DEFAULT;
    ImGui::BeginDisabled(!g_matchId);
    if (Slider("Camera distance", dist, CAMERA_DIST_DEFAULT, 3000.0f) && g_matchId) {
        if (dist <= CAMERA_DIST_DEFAULT + 1.0f) {
            SetCameraDistance(CAMERA_DIST_DEFAULT);
            g_desiredCamDist = 0.0f;
            g_camZoomOn = false;
        } else {
            SetCameraDistance(dist);
            NudgeCameraDistance(dist);
            g_camZoomOn = true;
        }
    }
    ImGui::EndDisabled();
    Gap(6);
    if (g_camZoomOn) Note("Zoom out in-game with the mouse wheel to reach it.");
    else if (!g_matchId) Note("Available during a match.");
    else Note("Ctrl-click the slider to enter a distance.");
    ImGui::EndChild();

    Gap(compact ? 8 : 16);
    BeginPanel("Fog");
    Heading(Icon::Layers, "Fog of war", compact);
    const char* descriptions[] = { "Default fog of war", "Allied vision sharing", "Full map revealed" };
    const float rowHeight = compact ? 42 : 52;
    ImGui::BeginDisabled(!g_matchId);
    for (int i = 0; i < FOG_MODE_COUNT; ++i) {
        const auto p = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x;
        if (ImGui::InvisibleButton(FOG_MODE_NAMES[i], ImVec2(w, rowHeight))) SetFogMode(i);
        const float centerY = p.y + rowHeight / 2;
        auto* dl = ImGui::GetWindowDrawList();
        if (ImGui::IsItemHovered()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            dl->AddRectFilled(ImVec2(p.x - 6, p.y), ImVec2(p.x + w + 6, p.y + rowHeight), Ink(colors.hover), 6);
        }
        const ImU32 foreground = ControlInk();
        dl->AddText(ImVec2(p.x, centerY - 19), foreground, FOG_MODE_NAMES[i]);
        dl->AddText(g_fontSmall, g_fontSmall->FontSize, ImVec2(p.x, centerY + 2), Ink(colors.muted), descriptions[i]);
        const ImVec2 center(p.x + w - 10, centerY);
        dl->AddCircle(center, 9, i == g_fogMode ? foreground : Ink(colors.edge), 24, 1.5f);
        if (i == g_fogMode) dl->AddCircleFilled(center, 5, foreground, 20);
    }
    ImGui::EndDisabled();
    ImGui::EndChild();
}

static void Hotkey(int hk)
{
    char text[48] = "Set key";
    const bool listening = g_hkCapture == hk;
    if (listening) std::snprintf(text, sizeof(text), "Press a key...");
    else if (g_hkKey[hk]) KeyName(g_hkKey[hk], text, sizeof(text));
    ImGui::PushID(hk);
    if (Button(text, 116, listening)) g_hkCapture = listening ? -1 : hk;
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
        g_hkKey[hk] = 0;
        g_hkCapture = -1;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Hotkey for %s\nClick, then press a key. Esc or right-click removes it.", HK_NAMES[hk]);
    ImGui::PopID();
}

static void DisplayPanel()
{
    BeginPanel("Display");
    Heading(Icon::Display, "Display");
    Check("Boxes", g_espBoxes);
    Check("ESP for units in view", g_espInView);
    if (g_espInView) {
        Note("Show boxes, names and HP bars on visible units.");
        Gap(5);
    }
    Check("Unit names", g_espNames);
    Check("Gold mine workers", g_espMineWorkers);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Counts workers from all players, including those returning gold.\nWorks even when Allies is off.");
    if (g_espNames || g_espMineWorkers) Slider("Text size", g_espTextSize, 15, 40);
    Check("HP bars", g_hpBarsUserWant);
    if (g_hpBarsUserWant) {
        Note("Recommended: Turn off \"Always show health bars\" in the game settings.");
        Gap(6);
        bool vertical = g_hpBarOrient == HPBAR_VERTICAL;
        if (Check("Vertical", vertical)) g_hpBarOrient = vertical ? HPBAR_VERTICAL : HPBAR_HORIZONTAL;
        bool side = g_hpBarSide == 1;
        if (Check(vertical ? "Place on the right" : "Place below", side)) g_hpBarSide = side ? 1 : 0;
    }
    Check("Mana bars", g_manaBars);
    Check("Off-screen hero arrows", g_heroArrows);
    ImGui::EndChild();
}

static void CategoryPanel()
{
    BeginPanel("Categories");
    Heading(Icon::Categories, "Customization");
    Check("Player colors and names", g_playerColors);
    ImGui::BeginDisabled(g_playerColors);
    for (int c = 0; c < ESP_CAT_COUNT; ++c) {
        ImGui::PushID(c);
        auto* rgba = g_espColors[c];
        const auto p = ImGui::GetCursorScreenPos();
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + 8));
        const ImVec4 swatch = g_playerColors ? colors.edge : ImVec4(rgba[0], rgba[1], rgba[2], 1.0f);
        if (ImGui::ColorButton("##swatch", swatch, ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop,
                               ImVec2(40, 22))) ImGui::OpenPopup("Color");
        if (ImGui::IsItemHovered()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ImGui::SetTooltip("Edit color and opacity for %s", ESP_CAT_NAMES[c]);
        }
        if (ImGui::BeginPopup("Color")) {
            ImGui::TextUnformatted(ESP_CAT_NAMES[c]);
            Gap(10);
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6, 6));
            ImGui::SetNextItemWidth(268);
            ImGui::ColorPicker4("##pick", rgba, ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_AlphaBar |
                                                ImGuiColorEditFlags_NoSmallPreview);
            ImGui::PopStyleVar();
            ImGui::EndPopup();
        }
        ImGui::SetCursorScreenPos(ImVec2(p.x + 52, p.y));
        Check(ESP_CAT_NAMES[c], g_espShow[c]);
        ImGui::PopID();
    }
    ImGui::EndDisabled();
    ImGui::EndChild();
}

static void ExtraPage()
{
    BeginPanel("Tracking");
    const auto p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    Font(g_fontBold);
    Check("Enemy ESP", g_espOn, 34, true);
    ImGui::PopFont();
    ImGui::SetCursorScreenPos(ImVec2(p.x + w - 116, p.y));
    Hotkey(HK_ESP);
    if (g_espOn) {
        char status[128];
        if (g_espNote) std::snprintf(status, sizeof(status), "%s", g_espNote);
        else if (g_espMineWorkers && !g_goldMines.empty())
            std::snprintf(status, sizeof(status), "%d units tracked, %d active gold mine%s",
                          static_cast<int>(g_enemies.size()), static_cast<int>(g_goldMines.size()),
                          g_goldMines.size() == 1 ? "" : "s");
        else if (!g_enemies.empty())
            std::snprintf(status, sizeof(status), "%d units tracked", static_cast<int>(g_enemies.size()));
        else if (!g_espFilter.walked)
            std::snprintf(status, sizeof(status), "0 units: the unit walk found nothing (see log)");
        else
            std::snprintf(status, sizeof(status), "0 shown of %d: %d yours, %d dead, %d no HP, %d category off",
                          g_espFilter.walked, g_espFilter.mine, g_espFilter.dead, g_espFilter.noHp, g_espFilter.toggledOff);
        Gap(6);
        Note(status);
    }
    ImGui::EndChild();
    Gap(16);
    Columns("ExtraColumns", DisplayPanel, CategoryPanel);
}

static void ConfigName(const char* name, float width, bool loaded)
{
    if (loaded) Font(g_fontBold);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    ImGui::TextUnformatted(name);
    ImGui::PopTextWrapPos();
    if (loaded) ImGui::PopFont();
}

static void ConfigEditor()
{
    BeginPanel("Editor");
    const auto p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    if (g_cfgLoaded[0]) {
        Font(g_fontSmall);
        ImGui::TextDisabled("Active config");
        ImGui::PopFont();
        ConfigName(g_cfgLoaded, w - 208, true);
        float bottom = ImGui::GetCursorScreenPos().y;
        ImGui::SetCursorScreenPos(ImVec2(p.x + w - 192, p.y));
        if (Button("Save", 92, true)) {
            char name[CFG_NAME_LEN];
            std::snprintf(name, sizeof(name), "%s", g_cfgLoaded);
            SaveConfig(name);
            RefreshConfigList();
        }
        ImGui::SameLine();
        if (Button("Unload", 92)) UnloadConfig();
        ImGui::SetCursorScreenPos(ImVec2(p.x, std::max(bottom, p.y + 34)));
        Gap(14);
        ImGui::Separator();
        Gap(14);
    }
    ImGui::SetNextItemWidth(w - 112);
    const bool submit = ImGui::InputTextWithHint("##new", "Config name", g_cfgNewName,
                                                sizeof(g_cfgNewName), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    ImGui::BeginDisabled(!g_cfgNewName[0]);
    if (Button("Save as", 104, true) || submit) {
        SanitizeName(g_cfgNewName);
        if (g_cfgNewName[0]) {
            SaveConfig(g_cfgNewName);
            RefreshConfigList();
            g_cfgNewName[0] = 0;
        }
    }
    ImGui::EndDisabled();
    if (g_cfgStatus[0]) {
        Gap(10);
        Note(g_cfgStatus);
    }
    ImGui::EndChild();
}

static void ConfirmDelete()
{
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20, 20));
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Delete config", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
        const auto* name = g_cfgDeleting >= 0 && g_cfgDeleting < g_cfgCount ? g_cfgList[g_cfgDeleting] : "";
        Font(g_fontBold);
        ImGui::TextUnformatted("Delete config?");
        ImGui::PopFont();
        Gap(12);
        ConfigName(name, 294, false);
        Gap(4);
        Note("This cannot be undone.");
        Gap(20);
        if (Button("Cancel", 144)) {
            g_cfgDeleting = -1;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (Button("Delete", 144, true)) {
            if (name[0]) {
                char copy[CFG_NAME_LEN];
                std::snprintf(copy, sizeof(copy), "%s", name);
                DeleteConfig(copy);
            }
            g_cfgDeleting = -1;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

static void ConfigPage()
{
    static bool listed = false;
    if (!listed) {
        RefreshConfigList();
        listed = true;
    }
    ConfigEditor();
    Gap(16);
    BeginPanel("Library");
    const auto top = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    DrawIcon(Icon::File, ImVec2(top.x, top.y + 8));
    ImGui::SetCursorScreenPos(ImVec2(top.x + 28, top.y + 7));
    Font(g_fontBold);
    ImGui::TextUnformatted("Saved configs");
    ImGui::PopFont();
    const bool showUnload = !g_cfgLoaded[0];
    const bool narrow = w < 360 && showUnload;
    ImGui::SetCursorScreenPos(ImVec2(top.x + w - (showUnload ? 192 : 92), top.y + (narrow ? 36 : 0)));
    if (showUnload) {
        if (Button("Unload", 92)) UnloadConfig();
        ImGui::SameLine();
    }
    if (Button("Refresh", 92)) RefreshConfigList();
    Gap(12);
    ImGui::Separator();
    if (!g_cfgCount) {
        Gap(20);
        Note("No saved configs yet.");
        Gap(14);
    }
    int load = -1, rename = -1;
    bool confirm = false;
    for (int i = 0; i < g_cfgCount; ++i) {
        ImGui::PushID(i);
        Gap(10);
        if (g_cfgRenaming == i) {
            ImGui::SetNextItemWidth(w - 168);
            const bool submit = ImGui::InputText("##rename", g_cfgRenameBuf, sizeof(g_cfgRenameBuf),
                                                 ImGuiInputTextFlags_EnterReturnsTrue);
            ImGui::SameLine();
            if (Button("OK", 68, true) || submit) rename = i;
            ImGui::SameLine();
            if (Button("Cancel", 84)) g_cfgRenaming = -1;
        } else {
            const bool loaded = std::strcmp(g_cfgLoaded, g_cfgList[i]) == 0;
            const auto p = ImGui::GetCursorScreenPos();
            const bool stack = w < 410;
            Gap(7);
            ConfigName(g_cfgList[i], stack ? w : w - 268, loaded);
            const float bottom = ImGui::GetCursorScreenPos().y;
            ImGui::SetCursorScreenPos(ImVec2(p.x + w - 252, stack ? bottom + 8 : p.y));
            if (Button("Load", 68)) load = i;
            ImGui::SameLine();
            if (Button("Rename", 88)) {
                g_cfgRenaming = i;
                std::snprintf(g_cfgRenameBuf, sizeof(g_cfgRenameBuf), "%s", g_cfgList[i]);
            }
            ImGui::SameLine();
            if (Button("Delete", 80)) {
                g_cfgDeleting = i;
                confirm = true;
            }
            if (bottom > ImGui::GetCursorScreenPos().y) ImGui::SetCursorScreenPos(ImVec2(p.x, bottom));
        }
        if (i + 1 < g_cfgCount) {
            Gap(10);
            ImGui::Separator();
        }
        ImGui::PopID();
    }
    if (load >= 0) LoadConfig(g_cfgList[load]);
    if (rename >= 0) {
        char from[CFG_NAME_LEN];
        std::snprintf(from, sizeof(from), "%s", g_cfgList[rename]);
        SanitizeName(g_cfgRenameBuf);
        RenameConfig(from, g_cfgRenameBuf);
        g_cfgRenaming = -1;
    }
    if (confirm) ImGui::OpenPopup("Delete config");
    ConfirmDelete();
    ImGui::EndChild();
    Gap(12);
    Note(g_cfgDir[0] ? g_cfgDir : "Documents folder could not be located");
}

static void Header(ImVec2 p, float w)
{
    auto* dl = ImGui::GetWindowDrawList();
    const float bottom = p.y + 68;
    dl->AddLine(ImVec2(p.x, bottom), ImVec2(p.x + w, bottom), Ink(colors.line));
    dl->AddText(g_fontTitle, g_fontTitle->FontSize, ImVec2(p.x + 20, p.y + 20), Ink(colors.ink), MENU_TITLE);
    const char* tabs[] = { TAB1_NAME, TAB2_NAME, TAB3_NAME };
    const float tabWidth = std::min(96.0f, (w - 144) / 3);
    const float start = w < 554 ? w - 3 * tabWidth - 10 : (w - 3 * tabWidth) / 2;
    for (int i = 0; i < 3; ++i) {
        const float x = p.x + start + i * tabWidth;
        ImGui::SetCursorScreenPos(ImVec2(x, p.y + 10));
        if (ImGui::InvisibleButton(tabs[i], ImVec2(tabWidth, 48))) g_page = i;
        const bool hover = ImGui::IsItemHovered();
        if (hover) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const float tw = ImGui::CalcTextSize(tabs[i]).x;
        dl->AddText(ImVec2(x + (tabWidth - tw) / 2, p.y + 25), Ink(i == g_page || hover ? colors.ink : colors.muted), tabs[i]);
        if (i == g_page)
            dl->AddRectFilled(ImVec2(x + 12, bottom - 2), ImVec2(x + tabWidth - 12, bottom + 1), Ink(colors.ink), 1);
    }
    if (w >= 554) {
        Font(g_fontSmall);
        const char* text = g_matchId ? "In match" : "No match";
        const float x = p.x + w - 22 - ImGui::CalcTextSize(text).x;
        dl->AddText(ImVec2(x, p.y + 26), Ink(colors.muted), text);
        if (g_matchId) dl->AddCircleFilled(ImVec2(x - 12, p.y + 34), 4, Ink(colors.ink));
        else dl->AddCircle(ImVec2(x - 12, p.y + 34), 4, Ink(colors.muted), 16, 1.5f);
        ImGui::PopFont();
    }
}

static void Footer(ImVec2 p, float w)
{
    auto* dl = ImGui::GetWindowDrawList();
    dl->AddLine(p, ImVec2(p.x + w, p.y), Ink(colors.line));
    Font(g_fontSmall);
    if (w >= 420) {
        dl->AddRect(ImVec2(p.x + 22, p.y + 14), ImVec2(p.x + 76, p.y + 40), Ink(colors.edge), 6);
        dl->AddText(ImVec2(p.x + 31, p.y + 19), Ink(colors.ink), "Home");
        dl->AddText(ImVec2(p.x + 86, p.y + 19), Ink(colors.muted), "Hide menu");
    }
    const float width = ImGui::CalcTextSize("Watermark").x + ImGui::CalcTextSize("Dark mode").x + 84;
    ImGui::SetCursorScreenPos(ImVec2(p.x + w - width - 22, p.y + 10));
    if (Check("Watermark", g_showWatermark, 34, true)) SaveUiPrefs();
    ImGui::SameLine(0, 24);
    if (Check("Dark mode", g_darkMode, 34, true)) SaveUiPrefs();
    ImGui::PopFont();
}

static void DrawMenu()
{
    ApplyPalette();
    const auto display = ImGui::GetIO().DisplaySize;
    const ImVec2 size(std::clamp(display.x - 24, 340.0f, 784.0f), std::clamp(display.y - 24, 280.0f, 560.0f));
    static ImVec2 previousDisplay;
    if (display.x != previousDisplay.x || display.y != previousDisplay.y) {
        ImGui::SetNextWindowPos(ImVec2(display.x / 2, display.y / 2), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        previousDisplay = display;
    }
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##wc3menu", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    const auto p = ImGui::GetWindowPos();
    g_espMenuRect = { p.x - 10, p.y - 10, p.x + size.x + 10, p.y + size.y + 10 };
    g_espMenuShown = true;

    Header(p, size.x);
    ImGui::SetCursorScreenPos(ImVec2(p.x + 2, p.y + 69));
    const bool main = g_page == 0;
    const bool compact = main && (size.y < 560 || size.x < 716);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, compact ? ImVec2(10, 6) : ImVec2(18, 18));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, colors.canvas);
    const char* pages[] = { "##main", "##extra", "##config" };
    const ImGuiWindowFlags pageFlags = main ? ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse
                                            : ImGuiWindowFlags_None;
    ImGui::BeginChild(pages[g_page], ImVec2(size.x - 4, size.y - 124), ImGuiChildFlags_AlwaysUseWindowPadding, pageFlags);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    if (main) {
        if (compact) ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 6));
        Columns("MainColumns", [compact] { MapPanel(compact); }, [compact] { ViewPanel(compact); }, 510);
        if (compact) ImGui::PopStyleVar();
    } else if (g_page == 1) ExtraPage();
    else ConfigPage();
    ImGui::EndChild();
    Footer(ImVec2(p.x, p.y + size.y - 54), size.x);
    ImGui::End();
}

static void Badge(const char* text, float y)
{
    auto* dl = ImGui::GetForegroundDrawList();
    const ImVec2 p(12, y), end(p.x + ImGui::CalcTextSize(text).x + 24, y + 32);
    const auto& theme = g_darkMode ? dark : light;
    dl->AddRectFilled(p, end, Ink(theme.canvas), 7);
    dl->AddRect(p, end, Ink(theme.line), 7);
    dl->AddText(ImVec2(p.x + 12, y + 7), Ink(theme.ink), text);
}

}
