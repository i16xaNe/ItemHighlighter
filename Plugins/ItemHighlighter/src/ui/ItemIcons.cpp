#include "Highlighter.h"

namespace items {
namespace {
constexpr int atlasWidth = 1600, itemHeight = 1320, atlasHeight = itemHeight + 1472;
constexpr int largeOffset = 1320;
const uint32_t pixels[] = {
#include "ItemAtlas.inc"
};
static_assert(std::size(pixels) == atlasWidth * atlasHeight);
}

bool Highlighter::drawIcon(int sprite, ImVec2 pos, float size) {
    if (sprite < 0 || sprite >= largeOffset + 25 * 23)
        return false;
    const bool large = sprite >= largeOffset;
    const int tile = large ? 64 : 40;
    const int columns = atlasWidth / tile;
    if (large)
        sprite -= largeOffset;
    auto* device = static_cast<ID3D11Device*>(ctx()->D3DDevice);
    if (device != iconDevice) {
        iconDevice = device;
        iconTexture.Reset();
    }
    if (!device)
        return false;
    if (!iconTexture) {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = atlasWidth;
        desc.Height = atlasHeight;
        desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA data{pixels, desc.Width * 4, 0};
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        if (FAILED(device->CreateTexture2D(&desc, &data, &texture)) ||
            FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, &iconTexture)))
            return false;
    }
    const float x = float((sprite % columns) * tile);
    const float y = float((sprite / columns) * tile + (large ? itemHeight : 0));
    ImGui::GetWindowDrawList()->AddImage(reinterpret_cast<ImTextureID>(iconTexture.Get()), pos,
        {pos.x + size, pos.y + size}, {(x + .5f) / atlasWidth, (y + .5f) / atlasHeight},
        {(x + tile - .5f) / atlasWidth, (y + tile - .5f) / atlasHeight});
    return true;
}

void Highlighter::inlineIcon(int sprite, float size) {
    if (drawIcon(sprite, ImGui::GetCursorScreenPos(), size)) {
        ImGui::Dummy({size, size});
        ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
    }
}

void Highlighter::drawUniqueDetails(const Catalog::UniqueItem& item) {
    if (!ImGui::BeginTooltip())
        return;
    const float em = ImGui::GetFontSize();
    const float width = std::min(28.f * em, ImGui::GetMainViewport()->WorkSize.x * .8f);
    const auto& text = item.details[ru];
    const auto first = text.find('\n');
    const auto base = text.substr(0, first);
    auto properties = first == text.npos ? std::string{} : text.substr(first + 1);
    std::string requirements;
    if (properties.starts_with("Requires") || properties.starts_with("Требуется")) {
        const auto end = properties.find('\n');
        requirements = properties.substr(0, end);
        properties = end == text.npos ? std::string{} : properties.substr(end + 1);
    }
    const bool dark = ImGui::GetStyleColorVec4(ImGuiCol_Text).y > .65f;
    const ImVec4 gold = dark ? ImVec4{1.f,.67f,.33f,1.f} : ImVec4{.57f,.24f,.03f,1.f};
    const ImVec4 ink = dark ? ImVec4{.75f,.8f,1.f,1.f} : ImVec4{.18f,.22f,.53f,1.f};
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    inlineIcon(item.sprite, std::min(4.5f * em, width * .26f));
    ImGui::BeginGroup();
    ImGui::TextColored(gold, "%s", item.name[ru].c_str());
    ImGui::TextUnformatted(base.c_str());
    if (!requirements.empty())
        ImGui::TextDisabled("%s", requirements.c_str());
    ImGui::EndGroup();
    if (!properties.empty()) {
        ImGui::Separator();
        ImGui::TextColored(ink, "%s", properties.c_str());
    }
    if (!item.description[ru].empty()) {
        ImGui::Separator();
        ImGui::TextColored(gold, "%s", item.description[ru].c_str());
    }
    if (item.partial)
        ImGui::TextDisabled("%s", tr("Some rolls are not indexed.", "Часть свойств отсутствует в фильтре."));
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

void Highlighter::drawRuleImages(const Rule& rule, float size, int index) {
    const auto* unique = catalog.selectedUnique(rule);
    const size_t count = unique ? 1 : std::max<size_t>(1, rule.bases.size());
    const float room = ImGui::GetContentRegionAvail().x;
    const size_t cap = room >= 11 * size ? 3 : room >= 8 * size ? 2 : 1;
    const size_t shown = std::min(count, cap);
    const auto more = count > shown ? "+" + std::to_string(count - shown) : "";
    const float advance = size * .85f;
    const float images = size + (shown - 1) * advance;
    const float width = images + (more.empty() ? 0.f : ImGui::CalcTextSize(more.c_str()).x + 3.f);
    const auto origin = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("##items", {width, size}) && index >= 0)
        selectRule(index);
    auto type = catalog.typeSprites.find(rule.category);
    int fallback = type == catalog.typeSprites.end() ? catalog.typeSprites.at(anyType) : type->second;
    auto it = rule.bases.begin();
    for (size_t i = 0; i < shown; ++i) {
        const int sprite = unique ? unique->sprite : it == rule.bases.end() ? fallback : catalog.baseSprite(*it++);
        drawIcon(sprite < 0 ? fallback : sprite, {origin.x + i * advance, origin.y}, size);
    }
    if (!more.empty())
        ImGui::GetWindowDrawList()->AddText({origin.x + images + 3.f,
            origin.y + (size - ImGui::GetTextLineHeight()) * .5f}, ImGui::GetColorU32(ImGuiCol_Text), more.c_str());
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
        return;
    if (unique) {
        drawUniqueDetails(*unique);
    } else if (ImGui::BeginTooltip()) {
        ImGui::TextUnformatted(typeName(rule.category).c_str());
        const auto category = catalog.categories.find(rule.category);
        if (!rule.bases.empty() && category != catalog.categories.end()) {
            ImGui::Separator();
            size_t displayed = 0;
            for (const auto& base : rule.bases) {
                if (displayed == 10) {
                    ImGui::TextDisabled("+%zu", rule.bases.size() - displayed);
                    break;
                }
                inlineIcon(catalog.baseSprite(base), size);
                ImGui::TextUnformatted(baseName(category->second, base).c_str());
                ++displayed;
            }
        }
        ImGui::EndTooltip();
    }
}
}
