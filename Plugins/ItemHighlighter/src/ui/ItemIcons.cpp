#include "Highlighter.h"
#include "ItemIcons.h"
#include "imgui/imgui_internal.h"
#include <cmath>

namespace items {

namespace {

struct IconImage {
    std::string_view name;
    UINT width, height;
    const uint32_t* pixels;
};

#include "MechanicIcons.inc"

Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> createIconTexture(ID3D11Device* device,
                                                                   const IconImage& image) {
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = image.width;
    desc.Height = image.height;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA data{image.pixels, image.width * static_cast<UINT>(sizeof(uint32_t)), 0};
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
    if (SUCCEEDED(device->CreateTexture2D(&desc, &data, &texture)))
        device->CreateShaderResourceView(texture.Get(), nullptr, &view);
    return view;
}

}

void drawStar(ImDrawList* dl, ImVec2 center, float radius) {
    ImVec2 points[10];
    for (int i = 0; i < 10; ++i) {
        float angle = (i - 2.5f) * 0.62831853f;
        float r = (i % 2 == 0) ? radius : radius * .46f;
        points[i] = {center.x + r * std::cos(angle), center.y + r * std::sin(angle)};
    }
    dl->AddCircleFilled(center, radius + 1, IM_COL32(23, 20, 16, 215));
    dl->AddConcavePolyFilled(points, 10, IM_COL32(255, 209, 71, 255));
}

std::string typeIcon(const std::string& category) {
    if (isShieldSubtype(category))
        return "TypeShields";
    if (category == "Sanctified Relics")
        return "TypeRelics";
    if (category == "Traps" || category == "Fishing Rods")
        return "TypeAny";
    std::string name = "Type" + category;
    std::erase(name, ' ');
    return name;
}

void Highlighter::drawModIcon(const std::string& icon, ImVec2 pos, float size, int sprite) {
    auto* draw = ImGui::GetWindowDrawList();
    if (icon == uniqueModIcon) {
        const ImVec2 center{pos.x + size * .5f, pos.y + size * .5f};
        const float radius = size * .32f;
        draw->AddCircleFilled(center, radius, IM_COL32(37, 19, 9, 255));
        draw->AddCircle(center, radius, IM_COL32(163, 99, 50, 255), 0, std::max(1.f, size * .075f));
        return;
    }
    auto* device = static_cast<ID3D11Device*>(ctx()->D3DDevice);
    if (device != iconDevice) {
        iconTextures.clear();
        iconDevice = device;
    }
    if (!device)
        return;
    auto [slot, added] = iconTextures.try_emplace(icon);
    auto& texture = slot->second;
    if (added) {
        for (const auto& image : mechanicImages)
            if (image.name == icon) {
                texture.view = createIconTexture(device, image);
                texture.width = static_cast<int>(image.width);
                texture.height = static_cast<int>(image.height);
                break;
            }
    }
    if (!texture.view)
        return;
    ImVec2 uv0{0, 0}, uv1{1, 1};
    if (sprite >= 0) {
        const int tile = icon == skillAtlas ? 32 : icon == "UniqueItems" ? 64 : 40;
        const int columns = texture.width / tile;
        if (!columns || sprite >= columns * (texture.height / tile))
            return;
        float x = static_cast<float>((sprite % columns) * tile),
              y = static_cast<float>((sprite / columns) * tile);
        uv0 = {(x + .5f) / texture.width, (y + .5f) / texture.height};
        uv1 = {(x + tile - .5f) / texture.width, (y + tile - .5f) / texture.height};
    }
    auto id = reinterpret_cast<ImTextureID>(texture.view.Get());
    if (icon == skillAtlas && sprite >= 0) {
        const float radius = size * .5f;
        const float inset = std::max(1.f, size * .085f);
        const float rim = std::max(1.f, size * .055f);
        const ImVec2 center{pos.x + radius, pos.y + radius};
        draw->AddCircleFilled(center, radius, IM_COL32(25, 18, 14, 255));
        draw->AddImageRounded(id, {pos.x + inset, pos.y + inset},
                              {pos.x + size - inset, pos.y + size - inset}, uv0, uv1,
                              IM_COL32(240, 228, 213, 255), radius - inset);
        draw->AddCircle(center, radius - rim * .5f, IM_COL32(132, 92, 54, 255), 0, rim);
        draw->PathArcTo(center, radius - rim * .5f, IM_PI, IM_PI * 1.65f);
        draw->PathStroke(IM_COL32(191, 145, 85, 255), 0, rim);
        return;
    }
    draw->AddImage(id, pos, {pos.x + size, pos.y + size}, uv0, uv1);
}

void Highlighter::drawRuleIcon(const Rule& rule, ImVec2 pos, float size) {
    if (auto unique = catalog.selectedUnique(rule); unique && !unique->icon.empty()) {
        drawModIcon(unique->icon, pos, size, unique->sprite);
        return;
    }
    if (!rule.bases.empty()) {
        auto base = catalog.baseDetails.find(previewBase(rule));
        if (base != catalog.baseDetails.end() && base->second.sprite >= 0) {
            drawModIcon("BaseItems", pos, size, base->second.sprite);
            return;
        }
    }
    drawModIcon(typeIcon(rule.category), pos, size);
}

void Highlighter::drawUniqueTooltip(const Catalog::UniqueItem& item) {
    if (!ImGui::BeginTooltip())
        return;
    if (!item.icon.empty()) {
        const float side = ImGui::GetFontSize() * 4.f;
        drawModIcon(item.icon, ImGui::GetCursorScreenPos(), side, item.sprite);
        ImGui::Dummy({side, side});
        ImGui::SameLine();
    }
    ImGui::BeginGroup();
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetFontSize() * 26.f);
    ImGui::TextUnformatted(item.name[ru].c_str());
    if (!item.details[ru].empty())
        ImGui::TextUnformatted(item.details[ru].c_str());
    if (!item.description[ru].empty()) {
        ImGui::Spacing();
        ImGui::TextDisabled("%s", item.description[ru].c_str());
    }
    ImGui::PopTextWrapPos();
    ImGui::EndGroup();
    ImGui::EndTooltip();
}

void Highlighter::drawInlineModIcon(const std::string& icon, int sprite) {
    if (icon.empty())
        return;
    const float size = ImGui::GetTextLineHeight();
    auto pos = ImGui::GetCursorScreenPos();
    pos.y += ImGui::GetCurrentWindow()->DC.CurrLineTextBaseOffset;
    drawModIcon(icon, pos, size, sprite);
    ImGui::Dummy({size, size});
    ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
}

}
