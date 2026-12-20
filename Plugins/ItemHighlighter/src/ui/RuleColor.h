#pragma once
#include "Profile.h"
#include "imgui/imgui.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace items {
inline int highlightAlpha(int transparency) {
    return ((100 - transparency) * 255 + 50) / 100;
}

inline ImU32 rgba(int rgb, int alpha) {
    return IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, alpha);
}

inline void drawHighlight(ImDrawList& draw, ImVec2 a, ImVec2 b, int color, const HighlightStyle& style) {
    if (style.fill && style.fillTransparency < 100)
        draw.AddRectFilled(a, b, rgba(color, highlightAlpha(style.fillTransparency)));
    const float width = std::min(style.borderWidth, std::min(b.x - a.x, b.y - a.y) * .5f);
    if (style.border && style.borderTransparency < 100 && width > 0) {
        const float inset = std::max(0.f, (width - HighlightStyle::defaultWidth) * .5f);
        draw.AddRect({a.x + inset, a.y + inset}, {b.x - inset, b.y - inset},
                     rgba(color, highlightAlpha(style.borderTransparency)), 2.f, width);
    }
}

inline ImVec4 rgbVector(int rgb) {
    return ImGui::ColorConvertU32ToFloat4(rgba(rgb, 255));
}

inline bool parseRgb(const char* input, int& rgb) {
    int r = 0, g = 0, b = 0;
    for (auto format :
         {" RGB ( %3d , %3d , %3d ) %n", " rgb ( %3d , %3d , %3d ) %n", " %3d , %3d , %3d %n"}) {
        int end = -1;
        if (std::sscanf(input, format, &r, &g, &b, &end) != 3 || end < 0 || input[end] != '\0')
            continue;
        if (r < 0 || r > 255 || g < 0 || g > 255 || b < 0 || b > 255)
            return false;
        rgb = (r << 16) | (g << 8) | b;
        return true;
    }
    return false;
}

inline bool ruleColorPicker(int& color, bool ru) {
    int original = color;
    constexpr auto swatchFlags =
        ImGuiColorEditFlags_NoAlpha | ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop;
    char hex[9];
    std::snprintf(hex, sizeof(hex), "#%06X", static_cast<unsigned>(color));
    bool open = ImGui::ColorButton("##swatch", rgbVector(color), swatchFlags);
    ImGui::SameLine();
    open |= ImGui::Button(hex);
    if (open)
        ImGui::OpenPopup("picker");
    if (!ImGui::BeginPopup("picker"))
        return false;

    auto* storage = ImGui::GetStateStorage();
    auto initial = ImGui::GetID("initial"), hueKey = ImGui::GetID("hue"), satKey = ImGui::GetID("saturation");
    auto v = rgbVector(color);
    float hue, sat, value;
    ImGui::ColorConvertRGBtoHSV(v.x, v.y, v.z, hue, sat, value);
    if (ImGui::IsWindowAppearing()) {
        storage->SetInt(initial, color);
        storage->SetFloat(hueKey, hue);
        storage->SetFloat(satKey, sat);
    }
    float savedHue = storage->GetFloat(hueKey);
    if (sat == 0 || (hue == 0 && savedHue == 1))
        hue = savedHue;
    if (value == 0)
        sat = storage->GetFloat(satKey);
    const float em = ImGui::GetFontSize(), width = 15 * em, height = width * .42f;
    auto* dl = ImGui::GetWindowDrawList();
    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("sv", {width, height});
    bool editHSV = ImGui::IsItemActive();
    ImVec2 mouse = ImGui::GetIO().MousePos;
    if (editHSV) {
        sat = std::clamp((mouse.x - pos.x) / width, 0.f, 1.f);
        value = 1.f - std::clamp((mouse.y - pos.y) / height, 0.f, 1.f);
    }
    auto hueColor = [](float h) {
        ImVec4 c(0, 0, 0, 1);
        ImGui::ColorConvertHSVtoRGB(h, 1, 1, c.x, c.y, c.z);
        return ImGui::ColorConvertFloat4ToU32(c);
    };
    ImVec2 end(pos.x + width, pos.y + height);
    dl->AddRectFilledMultiColor(pos, end, IM_COL32_WHITE, hueColor(hue), hueColor(hue), IM_COL32_WHITE);
    dl->AddRectFilledMultiColor(pos, end, 0, 0, IM_COL32_BLACK, IM_COL32_BLACK);
    ImVec2 cursor(pos.x + sat * width, pos.y + (1 - value) * height);
    dl->AddCircle(cursor, 4, IM_COL32_BLACK, 0, 3);
    dl->AddCircle(cursor, 4, IM_COL32_WHITE, 0, 1.3f);

    pos = ImGui::GetCursorScreenPos();
    const float bar = em * .75f;
    ImGui::InvisibleButton("hueBar", {width, bar});
    if (ImGui::IsItemActive()) {
        hue = std::clamp((mouse.x - pos.x) / width, 0.f, 1.f);
        editHSV = true;
    }
    for (int i = 0; i < 6; ++i) {
        auto a = hueColor(i / 6.f), b = hueColor((i + 1) / 6.f);
        dl->AddRectFilledMultiColor({pos.x + width * i / 6, pos.y},
                                    {pos.x + width * (i + 1) / 6, pos.y + bar}, a, b, b, a);
    }
    float hx = std::clamp(pos.x + width * hue, pos.x + 2, pos.x + width - 2);
    dl->AddRect({hx - 2, pos.y}, {hx + 2, pos.y + bar}, IM_COL32_WHITE);
    if (editHSV) {
        storage->SetFloat(hueKey, hue);
        storage->SetFloat(satKey, sat);
        ImGui::ColorConvertHSVtoRGB(hue, sat, value, v.x, v.y, v.z);
    }

    constexpr auto fields = swatchFlags | ImGuiColorEditFlags_NoPicker | ImGuiColorEditFlags_NoOptions |
                            ImGuiColorEditFlags_NoSmallPreview | ImGuiColorEditFlags_Uint8;
    ImGui::SetNextItemWidth(width);
    bool edited = ImGui::ColorEdit3("##hex", &v.x, fields | ImGuiColorEditFlags_DisplayHex);
    if (editHSV || edited) {
        auto channel = [](float f) { return static_cast<int>(std::lround(std::clamp(f, 0.f, 1.f) * 255)); };
        color = (channel(v.x) << 16) | (channel(v.y) << 8) | channel(v.z);
    }
    char rgb[48];
    std::snprintf(rgb, sizeof(rgb), "RGB (%d, %d, %d)", (color >> 16) & 255, (color >> 8) & 255, color & 255);
    ImGui::SetNextItemWidth(width);
    if (ImGui::InputText("##rgb", rgb, sizeof(rgb), ImGuiInputTextFlags_AutoSelectAll))
        parseRgb(rgb, color);
    constexpr int presets[] = {0xFF0000, 0xFF8000, 0xFFFF00, 0x80FF00, 0x00FF00, 0x00FF80,
                               0x00FFFF, 0x0080FF, 0x0000FF, 0x8000FF, 0xFF00FF, 0xFF0080,
                               0xFFFFFF, 0x808080, 0x000000, 0x5BB1FF};
    float size = (width - 7 * ImGui::GetStyle().ItemSpacing.x) / 8;
    for (int i = 0; i < 16; ++i) {
        if (i % 8)
            ImGui::SameLine();
        ImGui::PushID(i);
        if (ImGui::ColorButton("##preset", rgbVector(presets[i]), swatchFlags, {size, size}))
            color = presets[i];
        ImGui::PopID();
    }
    ImGui::ColorButton("##current", rgbVector(color), swatchFlags, {2 * size, 2 * size});
    ImGui::SameLine();
    if (ImGui::Button(ru ? "Вернуть" : "Reset"))
        color = storage->GetInt(initial, original);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", ru ? "Вернуть исходный цвет" : "Restore original colour");
    ImGui::SameLine();
    ImGui::Button(ru ? "Пипетка" : "Pick");
    const bool sampling = ImGui::IsItemActive();
    const bool picked = ImGui::IsItemDeactivated() && ImGui::IsMouseReleased(ImGuiMouseButton_Left) &&
                        !ImGui::IsItemHovered();
    if (sampling)
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", ru ? "Перетащите пипетку к нужному цвету и отпустите"
                                   : "Drag to a screen colour and release");
    if (picked) {
        POINT point{};
        if (GetCursorPos(&point)) {
            if (HDC dc = GetDC(nullptr)) {
                COLORREF pixel = GetPixel(dc, point.x, point.y);
                ReleaseDC(nullptr, dc);
                if (pixel != CLR_INVALID)
                    color = (GetRValue(pixel) << 16) | (GetGValue(pixel) << 8) | GetBValue(pixel);
            }
        }
    }
    ImGui::EndPopup();
    return color != original;
}
}
