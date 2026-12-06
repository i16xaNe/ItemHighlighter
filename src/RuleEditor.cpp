#include "Highlighter.h"
#include "Utf8.h"
#include "imgui/imgui_internal.h"
#include <charconv>

namespace items {
struct ModifierSection {
    const char* en;
    const char* ru;
    std::initializer_list<std::string_view> icons;
};

const ModifierSection* modifierSection(const ModType& mod) {
    static const ModifierSection sections[] = {
        {"Resistances", "Сопротивления", {"GearFireRes", "GearColdRes", "GearLightningRes", "GearChaosRes", "GearElementRes", "GearMixedRes"}},
        {"Attributes", "Атрибуты", {"GearStrength", "GearDexterity", "GearIntelligence", "GearAttributes"}},
        {"Life, mana and spirit", "Здоровье, мана и дух", {"GearLife", "GearLifeGain", "GearLifeLeech", "GearLifeRegen", "GearMana", "GearManaGain", "GearManaLeech", "GearManaRegen", "GearSpirit"}},
        {"Defences", "Защита", {"GearArmour", "GearArmourMix", "GearBlock", "GearDeflect", "GearEnergyShield", "GearEvasion", "GearRecharge", "GearCritGuard", "GearStunThreshold", "GearThorns"}},
        {"Damage", "Урон", {"GearPhysical", "GearColdDamage", "GearFireDamage", "GearLightningDamage", "GearChaosDamage", "GearElementDamage", "GearPenetration", "GearArmourBreak"}},
        {"Critical strikes and accuracy", "Критические удары и меткость", {"GearCritChance", "GearCritDamage", "GearAccuracy"}},
        {"Speed and cooldowns", "Скорость и перезарядка", {"GearMovement", "GearAttackSpeed", "GearCastSpeed", "GearCooldown", "GearReload"}},
        {"Ailments and debuffs", "Состояния и ослабления", {"GearAilment", "GearBleed", "GearBlind", "GearFreeze", "GearIgnite", "GearPoison", "GearShock", "GearPin", "GearStun", "GearKnockback", "GearCurse", "GearMark"}},
        {"Skills and minions", "Умения и приспешники", {"GearArea", "GearBanner", "GearBow", "GearCompanion", "GearDuration", "GearGrenade", "GearMelee", "GearMinion", "GearOffering", "GearPlant", "GearProjectile", "GearShapeshift", "GearSkillLevel", "GearSpell", "GearTotem", "GearWarcry"}},
        {"Flasks, charms and charges", "Флаконы, обереги и заряды", {"GearCharge", "GearCharm", "GearFlask", "GearRage", "TypeCharms"}},
        {"Loot and rewards", "Добыча и награды", {"GearRarity", "experience", "gold", "itemrarity", "rarechest", "strongbox", "waystones"}},
        {"Monsters", "Монстры", {"MapMonster", "effectiveness", "magicmonsters", "mapboss", "monsterrarity", "packsize", "raremonsters"}},
        {"Player modifiers", "Свойства игрока", {"MapPlayer"}},
        {"Map mechanics", "Механики карт", {"abyss", "abyssaldepths", "azmerispirit", "breach", "delirium", "essence", "expedition", "expeditionremnant", "incursion", "randommodifier", "ritual", "rogueexile", "shrine", "stonecircle", "MapAbyss"}},
        {"Desecrated", "Очернённые", {"Desecrated"}},
        {"Unique properties", "Уникальные свойства", {uniqueModIcon}},
        {"Other", "Прочее", {}}
    };
    static const auto byIcon = [] {
        std::unordered_map<std::string_view, const ModifierSection*> result;
        for (const auto& section : sections)
            for (auto icon : section.icons)
                result.emplace(icon, &section);
        return result;
    }();
    if (mod.desecrated)
        return byIcon.at("Desecrated");
    std::string_view icon = mod.icon;
    for (std::string_view prefix : {"MapMonster", "MapPlayer"})
        if (icon.starts_with(prefix))
            icon = prefix;
    if (auto it = byIcon.find(icon); it != byIcon.end())
        return it->second;
    const std::string_view stat = mod.primaryStat;
    if (stat.ends_with("damage_resistance_%") || stat.find("resist_all_elements") != stat.npos)
        return byIcon.at("GearElementRes");
    if (stat == "additional_strength" || stat == "additional_dexterity" || stat == "additional_intelligence" ||
        stat == "additional_all_attributes")
        return byIcon.at("GearAttributes");
    if (mod.icon.starts_with("Map") || stat.starts_with("tower_"))
        return byIcon.at("MapAbyss");
    return &sections[std::size(sections) - 1];
}

namespace {
constexpr char skillAtlas[] = "GrantedSkills";
struct IconImage {
    std::string_view name;
    UINT width, height;
    const uint32_t* pixels;
};
#include "MechanicIcons.inc"

Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> createIconTexture(ID3D11Device* device, const IconImage& image) {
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

int waystoneTier(std::string_view path) {
    constexpr std::string_view prefix = "Metadata/Items/Maps/MapKeyTier";
    if (!path.starts_with(prefix))
        return 0;
    path.remove_prefix(prefix.size());
    int tier = 0;
    const auto end = path.data() + path.size();
    auto parsed = std::from_chars(path.data(), end, tier);
    return parsed.ec == std::errc{} && parsed.ptr == end && tier > 0 ? tier : 0;
}
bool tierBefore(const std::string& a, const std::string& b) {
    int first = waystoneTier(a), second = waystoneTier(b);
    if (first && second)
        return first < second;
    return first != second ? first != 0 : a < b;
}
const std::string& previewBase(const Rule& rule) {
    return rule.category == "Waystones" ? *std::min_element(rule.bases.begin(), rule.bases.end(), tierBefore)
                                        : *rule.bases.begin();
}
std::string typeIcon(const std::string& category) {
    std::string name = "Type" + category;
    std::erase(name, ' ');
    return name;
}
void pruneModifiers(Rule& r, const Category& category) {
    auto before = r.conditions.size();
    std::erase_if(r.conditions, [&](const auto& cond) { return !category.mods.contains(cond.mod); });
    for (auto& cond : r.conditions)
        clampTierMinimum(category, cond);
    std::erase_if(r.criteria, [&](Criterion& key) {
        if (!key.group())
            return !category.mods.contains(key.mod);
        std::erase_if(key.members, [&](const auto& mod) { return !category.mods.contains(mod); });
        return key.members.empty();
    });
    if (r.conditions.size() != before) {
        auto required = std::count_if(r.conditions.begin(), r.conditions.end(), [](const Condition& c) {
            return c.enabled && c.role == ModRole::Required;
        });
        r.minRequired = std::min(r.minRequired, static_cast<int>(required));
    }
}
ImVec4 roleInk(ModRole role) {
    const auto text = ImGui::GetStyleColorVec4(ImGuiCol_Text);
    if (role == ModRole::Dangerous)
        return text.y > .5f ? ImVec4{1.f, .55f, .52f, 1.f} : ImVec4{.57f, .08f, .06f, 1.f};
    return text.y > .5f ? ImVec4{1.f, .84f, .51f, 1.f} : ImVec4{.40f, .23f, .02f, 1.f};
}
void sortChoices(std::vector<Choice>& options, bool russian) {
    std::unordered_map<std::string, std::wstring> labels;
    for (const auto& option : options)
        labels.emplace(option.id, wide(option.label));
    const auto* locale = russian ? L"ru-RU" : L"en-US";
    std::sort(options.begin(), options.end(), [&](const Choice& a, const Choice& b) {
        if (a.section != b.section)
            return std::less<>{}(a.section, b.section);
        int order = CompareStringEx(locale, NORM_IGNORECASE | NORM_IGNORESYMBOLS | SORT_DIGITSASNUMBERS,
                                    labels.at(a.id).c_str(), -1, labels.at(b.id).c_str(), -1, nullptr, nullptr, 0);
        return order == CSTR_EQUAL || !order ? a.id < b.id : order == CSTR_LESS_THAN;
    });
}
bool contains(const std::string& value, const std::wstring& query) {
    if (query.empty())
        return true;
    auto label = wide(value);
    return !label.empty() &&
           FindNLSStringEx(LOCALE_NAME_INVARIANT, FIND_FROMSTART | NORM_IGNORECASE, label.data(),
                           static_cast<int>(label.size()), query.data(), static_cast<int>(query.size()),
                           nullptr, nullptr, nullptr, 0) >= 0;
}
bool beginSearchResults(const char* id, float maxHeight) {
    const float line = ImGui::GetTextLineHeight();
    ImGui::SetNextWindowSizeConstraints({0, line}, {FLT_MAX, std::max(line, maxHeight)});
    return ImGui::BeginChild(id, {0, 0}, ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysAutoResize);
}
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
        float x = static_cast<float>((sprite % columns) * tile), y = static_cast<float>((sprite / columns) * tile);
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
    if (auto unique = catalog.selectedUnique(rule); unique && unique->sprite >= 0) {
        drawModIcon("UniqueItems", pos, size, unique->sprite);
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

void Highlighter::uniqueTooltip(const Catalog::UniqueItem& item) {
    if (!ImGui::BeginTooltip())
        return;
    if (item.sprite >= 0) {
        const float side = ImGui::GetFontSize() * 4.f;
        drawModIcon("UniqueItems", ImGui::GetCursorScreenPos(), side, item.sprite);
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

void Highlighter::modIconBeforeText(const std::string& icon, int sprite) {
    if (icon.empty())
        return;
    const float size = ImGui::GetTextLineHeight();
    auto pos = ImGui::GetCursorScreenPos();
    pos.y += ImGui::GetCurrentWindow()->DC.CurrLineTextBaseOffset;
    drawModIcon(icon, pos, size, sprite);
    ImGui::Dummy({size, size});
    ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
}

std::string Highlighter::typeName(const std::string& key) const {
    if (!ru && key == "Foci")
        return "Focus";
    auto pos = catalog.categories.find(key);
    return ru && pos != catalog.categories.end() ? pos->second.ru : key;
}
std::string Highlighter::baseName(const Category& category, const std::string& path) const {
    auto found = category.bases.find(path);
    return found == category.bases.end() ? tr("Unknown base", "Неизвестная база") : found->second[ru];
}
std::string Highlighter::baseSummary(const Category& category, const Rule& r) const {
    if (r.bases.empty())
        return r.category == "Waystones" ? tr("Any tier", "Любой тир") : tr("Any base", "Любая база");
    const auto& first = previewBase(r);
    int tier = r.category == "Waystones" ? waystoneTier(first) : 0;
    auto label = tier ? "T" + std::to_string(tier) : baseName(category, first);
    if (r.bases.size() > 1)
        label += "  +" + std::to_string(r.bases.size() - 1);
    return label;
}
std::vector<Choice> Highlighter::baseChoices(const Category& c, const Rule& r) const {
    std::vector<Choice> options;
    for (auto& [path, names] : c.bases) {
        if (names[0].starts_with("Runeforged ") || (!catalog.baseDetails.empty() && !catalog.baseDetails.contains(path)))
            continue;
        options.push_back({path, names[ru]});
    }
    if (r.category == "Waystones") {
        for (auto& opt : options)
            if (int tier = waystoneTier(opt.id))
                opt.label = "T" + std::to_string(tier);
        std::sort(options.begin(), options.end(), [](const Choice& a, const Choice& b) { return tierBefore(a.id, b.id); });
    } else {
        std::map<std::string, int> counts;
        for (const auto& opt : options)
            ++counts[opt.label];
        for (auto& opt : options) {
            auto info = catalog.baseDetails.find(opt.id);
            if (counts[opt.label] > 1 && info != catalog.baseDetails.end() && info->second.level > 0)
                opt.label += tr(" · Lv. ", " · Ур. ") + std::to_string(info->second.level);
        }
        counts.clear();
        std::map<std::string, int> sequence;
        for (const auto& opt : options)
            ++counts[opt.label];
        for (auto& opt : options)
            if (counts[opt.label] > 1)
                opt.label += tr(" · Variant ", " · Вариант ") + std::to_string(++sequence[opt.label]);
        sortChoices(options, ru);
        if (r.category != anyType && !catalog.baseDetails.empty()) {
            std::stable_sort(options.begin(), options.end(), [&](const Choice& a, const Choice& b) {
                return catalog.baseDetails.at(a.id).defence > catalog.baseDetails.at(b.id).defence;
            });
        }
    }
    return options;
}
void Highlighter::chooseBases(Rule& r, const Category& c) {
    const char* labels[] = {tr("Other", "Прочие"),
                            tr("Armour", "Броня"),
                            tr("Evasion", "Уклонение"),
                            tr("Armour / Evasion", "Броня / уклонение"),
                            tr("Energy Shield (ES)", "Энергетический щит"),
                            tr("Armour / ES", "Броня / энергощит"),
                            tr("Evasion / ES", "Уклонение / энергощит"),
                            tr("Armour / Evasion / ES", "Броня / уклонение / энергощит")};
    if (basePicker.category != &c || basePicker.russian != ru || basePicker.font != ImGui::GetFont() ||
        basePicker.fontSize != ImGui::GetFontSize()) {
        basePicker = {&c, ru, ImGui::GetFont(), ImGui::GetFontSize(), 0};
        basePicker.options = baseChoices(c, r);
        for (const auto& opt : basePicker.options)
            basePicker.labelWidth = std::max(basePicker.labelWidth, ImGui::CalcTextSize(opt.label.c_str()).x);
    }
    const auto& style = ImGui::GetStyle();
    const char* anyLabel = r.category == "Waystones" ? tr("Any tier", "Любой тир") : tr("Any base", "Любая база");
    float textWidth = std::max(basePicker.labelWidth, ImGui::CalcTextSize(anyLabel).x);
    if (!c.defences.empty())
        for (auto label : labels)
            textWidth = std::max(textWidth, ImGui::CalcTextSize(label).x + ImGui::GetFrameHeight() + style.ItemSpacing.x);
    const auto viewport = ImGui::GetMainViewport()->WorkSize;
    const float width = textWidth + 2 * ImGui::GetFrameHeight() + 2 * style.ItemSpacing.x + style.ScrollbarSize
                        + 4 * style.FramePadding.x + 2 * style.WindowPadding.x;
    const float popupWidth = std::min(std::max(width, ImGui::CalcItemWidth()), viewport.x - 2 * style.DisplaySafeAreaPadding.x);
    const float maxHeight = std::min(10 * ImGui::GetFrameHeightWithSpacing() + 2 * style.WindowPadding.y, viewport.y * .55f);
    ImGui::SetNextWindowSizeConstraints({popupWidth, 0}, {popupWidth, maxHeight});
    if (!ImGui::BeginCombo("##bases", baseSummary(c, r).c_str()))
        return;
    if (ImGui::IsWindowAppearing()) {
        search.clear();
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(-1);
    bool resetScroll = PluginUi::InputString("##search", tr("Search...", "Поиск..."), search);
    bool any = r.bases.empty();
    if (ImGui::Checkbox(anyLabel, &any) && any) {
        r.bases.clear();
        changed();
    }
    ImGui::Separator();
    const float fixedHeight = ImGui::GetCursorPosY() + style.WindowPadding.y;
    if (!beginSearchResults("##baseList", maxHeight - fixedHeight)) {
        ImGui::EndChild();
        ImGui::EndCombo();
        return;
    }
    if (resetScroll || ImGui::IsWindowAppearing())
        ImGui::SetScrollY(0);
    auto query = wide(search);
    const auto& options = basePicker.options;
    auto drawBase = [&](const Choice& opt) {
        bool selected = r.bases.contains(opt.id);
        ImGui::PushID(opt.id.c_str());
        auto info = catalog.baseDetails.find(opt.id);
        const auto pos = ImGui::GetCursorScreenPos();
        const auto spacing = style.ItemInnerSpacing;
        const float side = ImGui::GetFrameHeight();
        const bool hasArt = info != catalog.baseDetails.end() && info->second.sprite >= 0;
        if (hasArt)
            ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, ImVec2{side + 2 * spacing.x, spacing.y});
        bool toggled = ImGui::Checkbox(opt.label.c_str(), &selected);
        if (hasArt) {
            ImGui::PopStyleVar();
            if (ImGui::IsItemVisible())
                drawModIcon("BaseItems", {pos.x + side + spacing.x, pos.y}, side, info->second.sprite);
        }
        if (info != catalog.baseDetails.end()) {
            const auto& description = info->second.description[ru];
            const auto& stats = info->second.stats[ru];
            if ((info->second.level > 0 || !description.empty() || !stats.empty()) &&
                ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal) && ImGui::BeginTooltip()) {
                const float artSize = ImGui::GetFontSize() * 3.5f;
                drawModIcon("BaseItems", ImGui::GetCursorScreenPos(), artSize, info->second.sprite);
                ImGui::Dummy({artSize, artSize});
                ImGui::SameLine();
                ImGui::BeginGroup();
                ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetFontSize() * 26.f);
                ImGui::TextUnformatted(opt.label.c_str());
                if (!stats.empty())
                    ImGui::TextUnformatted(stats.c_str());
                else if (info->second.level > 0)
                    ImGui::TextDisabled(tr("Requires level %d", "Требуется уровень %d"), info->second.level);
                if (!description.empty()) {
                    ImGui::Spacing();
                    ImGui::TextUnformatted(description.c_str());
                }
                ImGui::PopTextWrapPos();
                ImGui::EndGroup();
                ImGui::EndTooltip();
            }
        }
        if (toggled) {
            if (selected)
                r.bases.insert(opt.id);
            else
                r.bases.erase(opt.id);
            changed();
        }
        ImGui::PopID();
    };
    auto matches = [&](const Choice& opt) { return contains(opt.label, query) || contains(opt.id, query); };
    bool found = false;
    if (c.defences.empty()) {
        for (const auto& opt : options)
            if (matches(opt)) {
                found = true;
                drawBase(opt);
            }
    } else {
        std::array<std::vector<const Choice*>, 8> groups;
        for (const auto& opt : options) {
            auto it = c.defences.find(opt.id);
            int mask = it == c.defences.end() ? 0 : it->second;
            groups[mask >= 0 && mask < 8 ? mask : 0].push_back(&opt);
        }
        auto toggleGroup = [&](const std::string& id, const std::vector<const Choice*>& group) {
            const auto count = std::count_if(group.begin(), group.end(),
                                             [&](auto opt) { return r.bases.contains(opt->id); });
            bool all = count == static_cast<decltype(count)>(group.size());
            ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, count > 0 && !all);
            bool clicked = ImGui::Checkbox(id.c_str(), &all);
            ImGui::PopItemFlag();
            if (clicked) {
                for (auto opt : group) {
                    if (all)
                        r.bases.insert(opt->id);
                    else
                        r.bases.erase(opt->id);
                }
                changed();
            }
        };
        for (int mask : {1, 2, 4, 3, 5, 6, 7, 0}) {
            const auto& group = groups[mask];
            bool showAll = query.empty() || contains(labels[mask], query);
            if (group.empty() || (!showAll && std::none_of(group.begin(), group.end(),
                                                           [&](auto opt) { return matches(*opt); })))
                continue;
            auto id = std::to_string(mask);
            found = true;
            toggleGroup("###allBases" + id, group);
            PluginUi::Tip(tr("Select the entire group", "Выбрать всю группу"));
            ImGui::SameLine();
            if (!query.empty())
                ImGui::SetNextItemOpen(true);
            auto header = std::string(labels[mask]) + (query.empty() ? "###defence" : "###filteredDefence") + id;
            if (!ImGui::CollapsingHeader(header.c_str(), ImGuiTreeNodeFlags_DefaultOpen))
                continue;
            for (auto opt : group)
                if (showAll || matches(*opt))
                    drawBase(*opt);
        }
    }
    if (!found)
        ImGui::TextDisabled("%s", tr("No matches", "Нет совпадений"));
    ImGui::EndChild();
    ImGui::EndCombo();
}
bool Highlighter::select(const char* id, const std::string& preview, std::string& key,
                         const std::function<std::vector<Choice>()>& options, const std::string& previewIcon, int previewSprite) {
    bool edited = false;
    const ImGuiID pickerID = ImGui::GetID(id);
    const float width = ImGui::CalcItemWidth();
    const float maxHeight = std::min(ImGui::GetMainViewport()->WorkSize.y * .4f,
                                     ImGui::GetFrameHeightWithSpacing() + 12 * ImGui::GetTextLineHeightWithSpacing());
    ImGui::SetNextWindowSizeConstraints({width, 0}, {width, maxHeight});
    if (ImGui::BeginCombo(id, previewIcon.empty() ? preview.c_str() : nullptr)) {
        if (ImGui::IsWindowAppearing()) {
            search.clear();
            searchOptions = options();
            if (!searchOptions.empty() && searchOptions.front().section)
                sortChoices(searchOptions, ru);
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::SetNextItemWidth(-1);
        bool resetScroll = PluginUi::InputString("##search", tr("Search...", "Поиск..."), search);
        auto query = wide(search);
        const auto& style = ImGui::GetStyle();
        const float room = std::max(1.f, maxHeight - ImGui::GetFrameHeightWithSpacing() - 2 * style.WindowPadding.y);
        if (beginSearchResults("##results", room)) {
            if (resetScroll || ImGui::IsWindowAppearing())
                ImGui::SetScrollY(0);
            bool found = false;
            ImGui::PushID(static_cast<int>(pickerID));
            const ModifierSection* previous = nullptr;
            bool showSection = true, matchesSection = false;
            const bool grouped = !searchOptions.empty() && searchOptions.front().section != searchOptions.back().section;
            for (const auto& option : searchOptions) {
                if (option.section && option.section != previous) {
                    previous = option.section;
                    const char* name = tr(previous->en, previous->ru);
                    matchesSection = !query.empty() && (contains(previous->en, query) || contains(previous->ru, query));
                    showSection = !grouped || !query.empty() || ImGui::CollapsingHeader(name, ImGuiTreeNodeFlags_DefaultOpen);
                    found |= grouped && query.empty();
                }
                if (!showSection || (!matchesSection && !contains(option.label, query) && !contains(option.id, query)))
                    continue;
                found = true;
                ImGui::PushID(option.id.c_str());
                const ImVec2 pos = ImGui::GetCursorScreenPos();
                const bool hasIcon = !option.icon.empty();
                const float rowHeight = option.unique ? ImGui::GetFrameHeight() : ImGui::GetTextLineHeight() + style.FramePadding.y;
                const float iconSize = option.unique ? rowHeight : ImGui::GetTextLineHeight();
                const float iconWidth = hasIcon ? iconSize + style.ItemInnerSpacing.x : 0.f;
                const float right = pos.x + ImGui::GetContentRegionAvail().x;
                bool selected = ImGui::Selectable("##option", key == option.id, 0, {0, rowHeight});
                if (hasIcon && ImGui::IsItemVisible())
                    drawModIcon(option.icon, {pos.x, pos.y + (rowHeight - iconSize) * .5f}, iconSize,
                                option.unique ? option.unique->sprite : option.sprite);
                if (selected) {
                    key = option.id;
                    edited = true;
                    ImGui::CloseCurrentPopup();
                }
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
                    if (option.unique)
                        uniqueTooltip(*option.unique);
                    else if (iconWidth + ImGui::CalcTextSize(option.label.c_str()).x > ImGui::GetContentRegionAvail().x)
                        ImGui::SetTooltip("%s", option.label.c_str());
                }
                if (ImGui::IsItemVisible()) {
                    const ImVec2 labelPos{pos.x + iconWidth, pos.y + (rowHeight - ImGui::GetTextLineHeight()) * .5f};
                    ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), labelPos, {right, pos.y + rowHeight},
                                              right, option.label.c_str(), nullptr, nullptr);
                }
                ImGui::PopID();
            }
            ImGui::PopID();
            if (!found)
                ImGui::TextDisabled("%s", tr("No matches", "Нет совпадений"));
        }
        ImGui::EndChild();
        ImGui::EndCombo();
    }
    if (!previewIcon.empty() && ImGui::BeginComboPreview()) {
        modIconBeforeText(previewIcon, previewSprite);
        ImGui::TextUnformatted(preview.c_str());
        ImGui::EndComboPreview();
    }
    return edited;
}
void Highlighter::profiles() {
    PluginUi::BeginCard("profilesCard");
    PluginUi::Heading(ICON_FA_LAYER_GROUP, tr("Profiles", "Профили"));
    const char* create = tr("+ New profile", "+ Новый профиль");
    const char* renameLabel = tr("Rename", "Переименовать");
    const char* erase = tr("Delete", "Удалить");
    const float available = ImGui::GetContentRegionAvail().x;
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const float actions = PluginUi::ButtonWidth(create) + PluginUi::ButtonWidth(renameLabel) +
                          PluginUi::ButtonWidth(erase) + 3 * gap;
    const float em = ImGui::GetFontSize();
    const bool inlineActions = available >= actions + 10 * em;
    ImGui::SetNextItemWidth(std::min(19 * em, inlineActions ? available - actions : available));
    if (ImGui::BeginCombo("##profiles", profile().name.c_str())) {
        for (int i = 0; i < static_cast<int>(settings.profiles.size()); ++i) {
            ImGui::PushID(i);
            if (ImGui::Selectable(settings.profiles[i].name.c_str(), i == settings.active)) {
                settings.active = i;
                ruleIndex = 0;
                changed(true);
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (inlineActions)
        ImGui::SameLine();
    if (ImGui::Button(create)) {
        rename = false;
        nameInput.clear();
        ImGui::OpenPopup("profileName");
    }
    if (available >= PluginUi::ButtonWidth(create) + gap + PluginUi::ButtonWidth(renameLabel))
        ImGui::SameLine();
    if (PluginUi::SubtleButton(renameLabel)) {
        rename = true;
        nameInput = profile().name;
        ImGui::OpenPopup("profileName");
    }
    if (ImGui::GetItemRectMax().x + gap + PluginUi::ButtonWidth(erase) <=
        ImGui::GetCursorScreenPos().x + available)
        ImGui::SameLine();
    ImGui::BeginDisabled(settings.profiles.size() < 2);
    if (PluginUi::SubtleButton(erase))
        ImGui::OpenPopup("deleteProfile");
    ImGui::EndDisabled();
    if (PluginUi::ConfirmPopup(
            "deleteProfile",
            tr("Delete this profile and its rules?", "Удалить этот профиль со всеми правилами?"),
            tr("Delete", "Удалить"), tr("Cancel", "Отмена"))) {
        settings.profiles.erase(settings.profiles.begin() + settings.active);
        settings.active = 0;
        ruleIndex = 0;
        changed(true);
    }
    if (ImGui::BeginPopup("profileName")) {
        ImGui::TextUnformatted(tr("Profile name", "Название профиля"));
        if (ImGui::IsWindowAppearing())
            ImGui::SetKeyboardFocusHere();
        bool enter = PluginUi::InputString("##name", "", nameInput, ImGuiInputTextFlags_EnterReturnsTrue);
        bool valid = nameInput.find_first_not_of(" \t\r\n") != nameInput.npos;
        ImGui::BeginDisabled(!valid);
        if ((ImGui::Button(tr("Save", "Сохранить")) || enter) && valid) {
            if (rename)
                profile().name = nameInput;
            else {
                settings.profiles.push_back(Profile{nameInput});
                settings.active = static_cast<int>(settings.profiles.size()) - 1;
                ruleIndex = 0;
            }
            changed(!rename);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::EndPopup();
    }
    PluginUi::EndCard();
}
void Highlighter::list() {
    PluginUi::BeginCard("rulesCard");
    PluginUi::Heading(ICON_FA_LIST, tr("Profile rules", "Правила профиля"));
    auto& rules = profile().rules;
    int remove = -1;
    const float side = ImGui::GetFrameHeight();
    for (int i = 0; i < static_cast<int>(rules.size()); ++i) {
        auto& r = rules[i];
        ImGui::PushID(i);
        if (ImGui::Checkbox("##enabled", &r.enabled))
            changed();
        ImGui::SameLine();
        if (ImGui::ColorButton("##ruleColor", rgbVector(r.color),
                               ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop,
                               ImVec2(side, side)))
            ruleIndex = i;
        ImGui::SameLine();
        std::string label = typeName(r.category);
        auto c = catalog.categories.find(r.category);
        if (!r.bases.empty() && c != catalog.categories.end())
            label += " · " + baseSummary(c->second, r);
        const auto* unique = catalog.selectedUnique(r);
        const auto& title = !r.name.empty() ? r.name : unique ? unique->name[ru] : label;
        float labelWidth =
            std::max(1.f, ImGui::GetContentRegionAvail().x - 2 * (side + ImGui::GetStyle().ItemSpacing.x));
        const auto& style = ImGui::GetStyle();
        const bool selected = ruleIndex == i;
        ImGui::PushStyleColor(ImGuiCol_Button, selected ? style.Colors[ImGuiCol_Header] : ImVec4{0, 0, 0, 0});
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, style.Colors[ImGuiCol_HeaderHovered]);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, style.Colors[ImGuiCol_HeaderActive]);
        if (ImGui::Button("##rule", {labelWidth, side}))
            ruleIndex = i;
        ImGui::PopStyleColor(3);
        const auto pos = ImGui::GetItemRectMin();
        auto* draw = ImGui::GetWindowDrawList();
        draw->PushClipRect(pos, {pos.x + labelWidth, pos.y + side}, true);
        float iconSize = std::min(side, ImGui::GetTextLineHeight() * 1.35f);
        float iconX = pos.x + ImGui::GetStyle().FramePadding.x;
        float textX = iconX + iconSize + ImGui::GetStyle().ItemInnerSpacing.x;
        if (ImGui::IsItemVisible())
            drawRuleIcon(r, {iconX, pos.y + (side - iconSize) * .5f}, iconSize);
        if (textX < pos.x + labelWidth)
            ImGui::RenderTextEllipsis(draw, {textX, pos.y + (side - ImGui::GetTextLineHeight()) * .5f},
                                      {pos.x + labelWidth, pos.y + side}, pos.x + labelWidth, title.c_str(), nullptr, nullptr);
        draw->PopClipRect();
        if (ImGui::IsItemHovered()) {
            if (!r.name.empty())
                ImGui::SetTooltip("%s\n%s", r.name.c_str(), label.c_str());
            else if (textX - pos.x + ImGui::CalcTextSize(title.c_str()).x > labelWidth)
                ImGui::SetTooltip("%s", title.c_str());
        }
        ImGui::SameLine();
        if (PluginUi::SubtleButton(ICON_FA_PEN "###renameRule", {side, side})) {
            nameInput = r.name;
            ImGui::OpenPopup("ruleName");
        }
        PluginUi::Tip(tr("Rename rule", "Переименовать правило"));
        if (ImGui::BeginPopup("ruleName")) {
            ImGui::TextUnformatted(tr("Rule name", "Название правила"));
            if (ImGui::IsWindowAppearing())
                ImGui::SetKeyboardFocusHere();
            bool enter = PluginUi::InputString("##name", label.c_str(), nameInput,
                                               ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
            if (ImGui::Button(tr("Save###saveName", "Сохранить###saveName")) || enter) {
                auto first = nameInput.find_first_not_of(" \t\r\n");
                r.name = first == nameInput.npos ? "" : nameInput.substr(first, nameInput.find_last_not_of(" \t\r\n") - first + 1);
                dirty = true;
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button(tr("Cancel###cancelName", "Отмена###cancelName")))
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(143, 43, 49, 255));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(184, 52, 61, 255));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(113, 32, 40, 255));
        if (ImGui::Button(ICON_FA_TRASH_CAN "###delete", {side, side}))
            ImGui::OpenPopup("deleteRule");
        ImGui::PopStyleColor(3);
        PluginUi::Tip(tr("Delete rule", "Удалить правило"));
        auto message = std::string(tr("Delete this rule?", "Удалить это правило?")) + "\n" + title;
        if (PluginUi::ConfirmPopup("deleteRule", message.c_str(), tr("Delete", "Удалить"),
                                   tr("Cancel", "Отмена")))
            remove = i;
        ImGui::PopID();
    }
    if (remove >= 0) {
        rules.erase(rules.begin() + remove);
        if (remove < ruleIndex)
            --ruleIndex;
        ruleIndex = std::min(ruleIndex, std::max(0, static_cast<int>(rules.size()) - 1));
        changed(true);
    }
    if (ImGui::Button(tr("+ Add rule", "+ Добавить правило"))) {
        rules.emplace_back();
        ruleIndex = static_cast<int>(rules.size()) - 1;
        changed();
    }
    PluginUi::EndCard();
}
void Highlighter::ruleColors(Rule& r, float filterWidth, float paletteY, float available) {
    const int count = r.category == "Waystones" ? 3 : 2;
    const char* labels[] = {tr("Main colour", "Основной цвет"), tr("With additional mods", "С дополнительными модами"),
                            tr("Danger colour", "Цвет опасной карты")};
    int* colors[] = {&r.color, &r.additionalColor, &r.dangerColor};
    float labelWidth = 0.f;
    for (int i = 0; i < count; ++i)
        labelWidth = std::max(labelWidth, ImGui::CalcTextSize(labels[i]).x);
    const auto& style = ImGui::GetStyle();
    const float gap = ImGui::GetFontSize() * 2.f;
    const float controls = ImGui::GetFrameHeight() + ImGui::CalcTextSize("#FFFFFF").x
                         + style.FramePadding.x * 2 + style.ItemSpacing.x * 2;
    const bool beside = available >= filterWidth + gap + labelWidth + controls;
    const float filtersEnd = ImGui::GetCursorPosY();
    if (beside)
        ImGui::SetCursorPos({ImGui::GetCursorPosX() + filterWidth + gap, paletteY});
    ImGui::BeginGroup();
    const float controlsX = ImGui::GetCursorPosX() + labelWidth + style.ItemSpacing.x;
    for (int i = 0; i < count; ++i) {
        ImGui::PushID(i);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(labels[i]);
        if (available >= labelWidth + controls) {
            ImGui::SameLine();
            ImGui::SetCursorPosX(controlsX);
        }
        if (ruleColorPicker(*colors[i], ru))
            changed();
        ImGui::PopID();
    }
    ImGui::EndGroup();
    if (beside && ImGui::GetCursorPosY() < filtersEnd)
        ImGui::SetCursorPosY(filtersEnd);
}
void Highlighter::editor() {
    PluginUi::BeginCard("editorCard");
    PluginUi::Heading(ICON_FA_FILTER, tr("Item rule", "Правило предмета"));
    auto& rules = profile().rules;
    if (rules.empty()) {
        PluginUi::Hint(
            tr("Add a rule to choose an item type.", "Добавьте правило, чтобы выбрать тип предмета."));
        PluginUi::EndCard();
        return;
    }
    auto& r = rules.at(ruleIndex);
    bool showConditions = false, showRanking = false;
    if (ImGui::BeginTabBar("ruleTabs")) {
        if (ImGui::BeginTabItem(tr("Conditions###conditions", "Условия###conditions"))) {
            showConditions = true;
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(tr("Best item###ranking", "Лучший предмет###ranking"))) {
            showRanking = true;
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    if (showConditions)
        conditions(r);
    if (showRanking) {
        if (auto cat = catalog.categories.find(r.category); cat != catalog.categories.end())
            rankingEditor(r, catalog.modifiersFor(r, cat->second));
    }
    PluginUi::EndCard();
}
std::string Highlighter::skillName(const std::string& id) const {
    if (id.empty())
        return tr("Any · no filter", "Любое · без проверки");
    if (id == Rule::anyGrantedSkill)
        return tr("Any granted skill", "Любое даруемое умение");
    auto skill = catalog.grantedSkills.find(id);
    return skill == catalog.grantedSkills.end() ? tr("Unavailable skill", "Недоступное умение") : skill->second[ru];
}

std::vector<Choice> Highlighter::skillChoices(const Rule& rule, const Category& category) const {
    std::set<std::string> relevant;
    if (!rule.isUnique()) {
        if (rule.bases.empty())
            relevant = category.grantedSkills;
        else
            for (const auto& path : rule.bases)
                if (auto skills = catalog.skillsByBase.find(path); skills != catalog.skillsByBase.end())
                    relevant.insert(skills->second.begin(), skills->second.end());
    }
    std::vector<Choice> options;
    for (const auto& [id, names] : catalog.grantedSkills) {
        if (catalog.skillAliases.contains(id) || (!relevant.empty() && !relevant.contains(id)))
            continue;
        int sprite = catalog.skillSprite(id);
        options.push_back({id, names[ru], sprite >= 0 ? skillAtlas : "GearSkillLevel", nullptr, nullptr, sprite});
    }
    sortChoices(options, ru);
    options.insert(options.begin(), Choice{"", skillName("")});
    return options;
}

void Highlighter::conditions(Rule& r) {
    float available = ImGui::GetContentRegionAvail().x;
    ImGui::BeginGroup();
    PluginUi::LabelColumn col(
        {tr("Item type", "Тип предмета"), tr("Base types", "Базы предмета"), tr("Unique item", "Уникальный предмет"),
         tr("Character level", "Уровень персонажа"), tr("Item level from", "Уровень предмета от"), tr("Item rarity", "Редкость предмета"),
         tr("Corrupted item", "Предмет осквернён"),
         tr("Granted skill", "Даруемое умение"), tr("Granted skill level from", "Уровень умения от"),
         tr("Minimum required", "Минимум обязательных"), tr("Minimum additional", "Минимум дополнительных"),
         r.category == "Waystones" ? tr("Minimum dangerous", "Минимум опасных") : "",
         tr("Min. free prefixes", "Свободных префиксов от"),
         tr("Min. free suffixes", "Свободных суффиксов от")});
    col.Row(tr("Item type", "Тип предмета"));
    auto types = [&] {
        std::vector<Choice> choices;
        for (const auto& [key, category] : catalog.categories)
            if (key != anyType)
                choices.push_back({key, typeName(key), typeIcon(key)});
        sortChoices(choices, ru);
        choices.insert(choices.begin(), Choice{anyType, typeName(anyType), typeIcon(anyType)});
        return choices;
    };
    auto oldType = r.category;
    if (select("##type", typeName(r.category), r.category, types, typeIcon(r.category)) && oldType != r.category) {
        const auto& next = catalog.categories.at(r.category);
        if (oldType == anyType) {
            const auto& alternatives = catalog.categories.at(anyType).alternatives;
            auto localKey = [&](const std::string& id) {
                if (!next.mods.contains(id) && alternatives.contains(id))
                    for (const auto& alias : alternatives.at(id))
                        if (next.mods.contains(alias))
                            return alias;
                return id;
            };
            for (auto& cond : r.conditions)
                cond.mod = localKey(cond.mod);
            for (auto& key : r.criteria) {
                if (!key.group())
                    key.mod = localKey(key.mod);
                else {
                    std::set<std::string> members;
                    for (const auto& member : key.members)
                        members.insert(localKey(member));
                    key.members = std::move(members);
                }
            }
        }
        if (r.category != "Waystones")
            for (auto& cond : r.conditions)
                if (cond.role == ModRole::Dangerous)
                    cond.role = ModRole::Required;
        std::erase_if(r.bases, [&](const auto& path) { return !next.bases.contains(path); });
        if (auto unique = catalog.selectedUnique(r); unique && !catalog.offersUnique(*unique, r))
            r.uniqueItem.clear();
        pruneModifiers(r, catalog.modifiersFor(r, next));
        changed();
    }
    auto cat = catalog.categories.find(r.category);
    if (cat != catalog.categories.end()) {
        auto& c = cat->second;
        col.Row(r.category == "Waystones" ? tr("Tier", "Тир") : tr("Base types", "Базы предмета"));
        chooseBases(r, c);
        if (auto unique = catalog.selectedUnique(r); unique && !catalog.offersUnique(*unique, r)) {
            r.uniqueItem.clear();
            pruneModifiers(r, c);
            changed();
        }
        int rarity = r.rarity + 1;
        col.Row(tr("Item rarity", "Редкость предмета"));
        if (PluginUi::Combo("##rarity", rarity,
                            {tr("Any", "Любая"), tr("Normal", "Обычная"), tr("Magic", "Магическая"),
                             tr("Rare", "Редкая"), tr("Unique", "Уникальная")})) {
            r.rarity = rarity - 1;
            if (r.rarity != 3 && !r.uniqueItem.empty()) {
                r.uniqueItem.clear();
                pruneModifiers(r, c);
            }
            changed();
        }
        if (r.rarity == 3) {
            col.Row(tr("Unique item", "Уникальный предмет"));
            auto unique = catalog.selectedUnique(r);
            const char* any = tr("Any unique", "Любой уникальный");
            std::string label = unique ? unique->name[ru] : r.uniqueItem.empty() ? any : r.uniqueItem;
            auto choices = [&] {
                std::vector<Choice> options;
                for (const auto& [slug, item] : catalog.uniques)
                    if (catalog.offersUnique(item, r))
                        options.push_back({slug, item.name[ru], item.sprite >= 0 ? "UniqueItems" : "", &item});
                sortChoices(options, ru);
                options.insert(options.begin(), Choice{"", any});
                return options;
            };
            if (select("##uniqueItem", label, r.uniqueItem, choices,
                       unique && unique->sprite >= 0 ? "UniqueItems" : "", unique ? unique->sprite : -1)) {
                pruneModifiers(r, catalog.modifiersFor(r, c));
                changed();
            }
        }
        col.Row(tr("Corrupted item", "Предмет осквернён"));
        int corruption = static_cast<int>(r.corruption);
        if (PluginUi::Combo("##corruption", corruption, {tr("Any", "Любой"), tr("Yes", "Да"), tr("No", "Нет")})) {
            r.corruption = static_cast<Corruption>(corruption);
            changed();
        }
        col.Row(tr("Granted skill", "Даруемое умение"));
        const bool skillsSupported = ctx()->Inventory.HasGrantedSkills();
        const int skillSprite = catalog.skillSprite(r.grantedSkill);
        if (select("##grantedSkill", skillName(r.grantedSkill), r.grantedSkill,
                   [&] { return skillChoices(r, c); },
                   skillSprite >= 0 ? skillAtlas : catalog.grantedSkills.contains(r.grantedSkill) ? "GearSkillLevel" : "",
                   skillSprite)) {
            if (r.grantedSkill.empty())
                r.minGrantedSkillLevel = 0;
            changed();
        }
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", skillsSupported
                ? tr("The skill the item itself grants, such as a skill granted by an amulet.",
                     "Умение, которое даёт сам предмет, например амулет.")
                : tr("Granted skill filters require Fixer 395 or newer.",
                     "Для фильтра по умениям нужен Fixer 395 или новее."));
        if (!skillsSupported && !r.grantedSkill.empty())
            PluginUi::Hint(tr("Fixer 395 or newer is required for this rule to match.",
                              "Это правило сработает в Fixer 395 или новее."));
        if (!r.grantedSkill.empty() &&
            PluginUi::SliderIntRow(col, tr("Granted skill level from", "Уровень умения от"), "##skillLevel",
                                   &r.minGrantedSkillLevel, 0, Rule::skillLevelCap,
                                   r.minGrantedSkillLevel ? "%d" : tr("0 · Any", "0 · Любой"),
                                   tr("Minimum base level of the skill granted by the item. 0 ignores level.",
                                      "Минимальный базовый уровень умения на предмете. При 0 уровень не проверяется.")))
            changed();
        if (r.usesLevelFilters()) {
            if (PluginUi::SliderIntRow(col, tr("Item level from", "Уровень предмета от"), "##minItemLevel",
                                       &r.minItemLevel, 0, Rule::itemLevelCap,
                                       r.minItemLevel ? "%d" : tr("0 · Any", "0 · Любой"),
                                       tr("Minimum item level (ilvl). Set to 0 to ignore item level.",
                                          "Минимальный ilvl включительно. При 0 уровень предмета не проверяется.")))
                changed();
            col.Row(tr("Character level", "Уровень персонажа"));
            if (ImGui::DragIntRange2("##levels", &r.level, &r.maxLevel, 1, 1, 100, tr("From %d", "От %d"),
                                     tr("To %d", "До %d"), ImGuiSliderFlags_AlwaysClamp))
                changed();
        }
        const float paletteY = ImGui::GetCursorPosY();
        if (PluginUi::SliderIntRow(
                col, tr("Minimum required", "Минимум обязательных"), "##minRequired", &r.minRequired, 0,
                Rule::maxMods, "%d",
                tr("Matches needed for the main colour. At 0, only the other filters apply.",
                   "Столько обязательных модов нужно для основного цвета. При 0 достаточно остальных "
                   "фильтров."))) {
            r.clampMinima();
            changed();
        }
        int additionalMax = Rule::maxMods - r.minRequired;
        ImGui::BeginDisabled(additionalMax == 0);
        if (PluginUi::SliderIntRow(col, tr("Minimum additional", "Минимум дополнительных"), "##minAdditional",
                                   &r.minAdditional, 0, additionalMax, "%d",
                                   tr("Matches needed for the second colour. 0 disables it. The two "
                                      "thresholds can total up to 6.",
                                      "Столько дополнительных модов нужно для второго цвета. 0 отключает "
                                      "этот цвет. Сумма двух минимумов — до 6.")))
            changed();
        ImGui::EndDisabled();
        if (r.category == "Waystones" &&
            PluginUi::SliderIntRow(col, tr("Minimum dangerous", "Минимум опасных"), "##minDangerous",
                                   &r.minDangerous, 0, Rule::maxMods, r.minDangerous ? "%d" : tr("0 · Off", "0 · Выкл."),
                                   tr("Dangerous mods on the selected waystone tiers take priority over all normal highlights. 0 disables the warning.",
                                      "На выбранных тирах опасные моды имеют приоритет над обычной подсветкой всех правил. При 0 предупреждение выключено.")))
            changed();
        if (!r.isUnique()) {
            const char* zeroFree = tr("%d · Any", "%d · Без проверки");
            if (PluginUi::SliderIntRow(
                    col, tr("Min. free prefixes", "Свободных префиксов от"), "##minFreePrefixes",
                    &r.minFreePrefixes, 0, Rule::maxFreePerSide, r.minFreePrefixes ? "%d" : zeroFree,
                    tr("0 ignores free prefix slots. 1–3 requires at least that many free prefixes.",
                       "При 0 свободные префиксы не проверяются. При 1–3 нужно хотя бы столько свободных "
                       "префиксов.")))
                changed();
            if (PluginUi::SliderIntRow(
                    col, tr("Min. free suffixes", "Свободных суффиксов от"), "##minFreeSuffixes",
                    &r.minFreeSuffixes, 0, Rule::maxFreePerSide, r.minFreeSuffixes ? "%d" : zeroFree,
                    tr("0 ignores free suffix slots. 1–3 requires at least that many free suffixes.",
                       "При 0 свободные суффиксы не проверяются. При 1–3 нужно хотя бы столько свободных "
                       "суффиксов.")))
                changed();
        }
        ImGui::EndGroup();
        float filterWidth = ImGui::GetItemRectSize().x;
        ImGui::PushID(settings.active);
        ImGui::PushID(ruleIndex);
        ruleColors(r, filterWidth, paletteY, available);
        ImGui::PopID();
        ImGui::PopID();
        const auto& mods = catalog.modifiersFor(r, c);
        if (auto unique = catalog.selectedUnique(r)) {
            modifierGroup(r, mods, 3);
            if (unique->partial)
                PluginUi::Hint(tr("Some random modifiers are missing from the catalog.",
                                  "Для этого предмета в каталоге есть только часть случайных модов."));
            if (mods.mods.empty())
                PluginUi::Hint(tr("No verified modifiers for this unique. You can filter by its name.",
                                  "Для этого предмета нет подтверждённых модов. Доступен фильтр по имени."));
        } else {
            modifierGroup(r, mods, 1);
            modifierGroup(r, mods, 2);
        }
        if (mods.hasImplicits)
            modifierGroup(r, mods, implicitGroup);
        if (std::any_of(r.conditions.begin(), r.conditions.end(),
                        [&](const Condition& cond) { return !mods.mods.contains(cond.mod); }))
            modifierGroup(r, mods, 0);
    } else
        ImGui::EndGroup();
}
void Highlighter::modifierGroup(Rule& r, const Category& category, int side) {
    ImGui::PushID(side);
    PluginUi::Heading(
        nullptr,
        side == 1   ? tr("Prefixes", "Префиксы")
        : side == 2 ? tr("Suffixes", "Суффиксы")
                    : side == implicitGroup ? tr("Implicit modifiers", "Собственные модификаторы")
                    : side == 3 ? tr("Unique modifiers", "Уникальные модификаторы")
                    : tr("Unavailable mods", "Недоступные моды"),
        side == implicitGroup ? tr("The Vaal Orb marks corruption implicits.", "Сфера ваал отмечает осквернённые имплиситы.") :
        side == 3 ? tr("Each enabled mod counts once towards its role when its value matches.",
                       "Каждый включённый мод учитывается один раз в своей роли, если подходит значение.") :
        tr("The selected tier or better counts. T3 includes T1, T2 and T3. The minimum value also applies.",
           "Подходит выбранный тир или лучше. При T3 засчитываются T1, T2 и T3. Минимальное значение тоже учитывается."));
    auto inGroup = [&](const Condition& cond) {
        auto def = category.mods.find(cond.mod);
        return (def == category.mods.end() ? 0 : def->second.generation) == side;
    };
    int count = static_cast<int>(std::count_if(r.conditions.begin(), r.conditions.end(), inGroup));
    int remove = -1;
    const bool showTier = side != 3 && side != implicitGroup;
    const bool showMinimum = std::any_of(r.conditions.begin(), r.conditions.end(), [&](const Condition& cond) {
        auto mod = category.mods.find(cond.mod);
        return inGroup(cond) && (mod == category.mods.end() || mod->second.values > 0);
    });
    const auto& style = ImGui::GetStyle();
    const float em = ImGui::GetFontSize(), button = ImGui::GetFrameHeight();
    const char* roles[] = {tr("Required", "Обязательный"), tr("Additional", "Дополнительный"),
                           tr("Dangerous mod", "Опасный мод")};
    float roleWidth = std::max(ImGui::CalcTextSize(roles[0]).x, ImGui::CalcTextSize(roles[1]).x);
    if (r.category == "Waystones")
        roleWidth = std::max(roleWidth, ImGui::CalcTextSize(roles[2]).x);
    roleWidth += button + 2 * style.FramePadding.x;
    const char* tierLabel = tr("Min. tier", "Мин. тир");
    const float tierWidth = std::max(ImGui::CalcTextSize(tierLabel).x,
                                     ImGui::CalcTextSize(tr("Any", "Любой")).x + button + 2 * style.FramePadding.x);
    const char* minimumLabel = tr("Minimum value", "Минимальное значение");
    const float minimumWidth = std::max(8.f * em, ImGui::CalcTextSize(minimumLabel).x);
    const int columns = 3 + int(showTier) + int(showMinimum);
    const bool compact = ImGui::GetContentRegionAvail().x < 14 * em + roleWidth + button +
        (showTier ? tierWidth : 0.f) + (showMinimum ? minimumWidth : 0.f) + columns * 2 * style.CellPadding.x;
    if (count && ImGui::BeginTable("mods", columns - int(compact),
                                   ImGuiTableFlags_RowBg |
                                       ImGuiTableFlags_BordersInnerH)) {
        ImGui::TableSetupColumn(compact ? tr("Mod / Role", "Мод / Роль") : tr("Mod", "Мод"),
                                ImGuiTableColumnFlags_WidthStretch, 2.4f);
        if (!compact)
            ImGui::TableSetupColumn(tr("Role", "Роль"), ImGuiTableColumnFlags_WidthFixed, roleWidth);
        if (showTier)
            ImGui::TableSetupColumn(tierLabel, ImGuiTableColumnFlags_WidthFixed, tierWidth);
        if (showMinimum)
            ImGui::TableSetupColumn(minimumLabel, compact ? ImGuiTableColumnFlags_WidthStretch : ImGuiTableColumnFlags_WidthFixed,
                                    compact ? 1.f : minimumWidth);
        ImGui::TableSetupColumn("##remove", ImGuiTableColumnFlags_WidthFixed, button);
        ImGui::TableHeadersRow();
        for (int i = 0; i < static_cast<int>(r.conditions.size()); ++i) {
            auto& cond = r.conditions[i];
            if (!inGroup(cond))
                continue;
            auto def = category.mods.find(cond.mod);
            auto rollChanged = [&] {
                clampTierMinimum(category, cond);
                changed();
            };
            ImGui::PushID(i);
            ImGui::TableNextColumn();
            if (ImGui::Checkbox("##enabledMod", &cond.enabled))
                changed();
            const bool emphasized = cond.enabled && cond.role != ModRole::Additional;
            if (emphasized)
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, cond.role == ModRole::Dangerous
                    ? IM_COL32(218, 60, 53, 48) : IM_COL32(216, 156, 50, 35));
            ImGui::SameLine();
            if (def != category.mods.end())
                modIconBeforeText(def->second.icon);
            if (emphasized)
                ImGui::PushStyleColor(ImGuiCol_Text, roleInk(cond.role));
            ImGui::TextWrapped("%s", def == category.mods.end() ? tr("Unavailable mod", "Мод недоступен")
                                                                : def->second.text[ru].c_str());
            if (emphasized)
                ImGui::PopStyleColor();
            if (!compact)
                ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(compact ? std::min(roleWidth, ImGui::GetContentRegionAvail().x) : -1.f);
            int role = static_cast<int>(cond.role);
            if (PluginUi::Combo("##role", role, roles, r.category == "Waystones" ? 3 : 2)) {
                cond.role = static_cast<ModRole>(role);
                if (cond.role == ModRole::Dangerous)
                    r.removeCriterionMod(cond.mod);
                changed();
            }
            if (showTier) {
                ImGui::TableNextColumn();
                ImGui::SetNextItemWidth(-1);
            }
            std::string tier = cond.tier ? "T" + std::to_string(cond.tier) : tr("Any", "Любой");
            if (showTier && ImGui::BeginCombo("##tier", tier.c_str())) {
                if (ImGui::Selectable(tr("Any", "Любой"), !cond.tier)) {
                    cond.tier = 0;
                    changed();
                }
                if (def != category.mods.end())
                    for (int t : def->second.tiers) {
                        if (ImGui::Selectable(("T" + std::to_string(t)).c_str(), t == cond.tier)) {
                            cond.tier = t;
                            rollChanged();
                        }
                    }
                ImGui::EndCombo();
            }
            if (showMinimum)
                ImGui::TableNextColumn();
            if (showMinimum && (def == category.mods.end() || def->second.values > 0)) {
                if (ImGui::Checkbox("##minimumOn", &cond.useMin))
                    rollChanged();
                PluginUi::Tip(tr("Set a minimum roll", "Задать минимальное значение"));
                if (cond.useMin) {
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(-1);
                    if (ImGui::InputFloat("##value", &cond.minimum, 0, 0, "%.2f"))
                        rollChanged();
                    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                        if (auto floor = tierRollFloor(category, cond))
                            ImGui::SetTooltip(tr("T%d starts at %.7g", "Минимум для T%d: %.7g"), cond.tier, *floor);
                    if (def != category.mods.end() && def->second.values > 1) {
                        ImGui::SetNextItemWidth(-1);
                        if (PluginUi::Combo(
                                "##component", cond.component,
                                {tr("First value", "Первое значение"), tr("Second value", "Второе значение")}))
                            rollChanged();
                    }
                }
            }
            ImGui::TableNextColumn();
            if (PluginUi::SubtleButton(ICON_FA_XMARK "###removeMod", {button, button}))
                remove = i;
            PluginUi::Tip(tr("Remove modifier", "Убрать модификатор"));
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (remove >= 0) {
        const auto& id = r.conditions[remove].mod;
        r.removeCriterionMod(id);
        r.conditions.erase(r.conditions.begin() + remove);
        changed();
    }
    if (!side) {
        ImGui::PopID();
        return;
    }
    std::string addition;
    auto availableMods = [&] {
        std::vector<Choice> options;
        auto addOption = [&](const std::string& key, const ModType& def) {
            if (def.generation != side)
                return;
            auto family = category.alternatives.find(key);
            if (std::none_of(r.conditions.begin(), r.conditions.end(), [&](const Condition& c) {
                    return c.mod == key || (family != category.alternatives.end() &&
                                            std::find(family->second.begin(), family->second.end(), c.mod) !=
                                                family->second.end());
                })) {
                options.push_back({key, def.text[ru], def.icon, nullptr, modifierSection(def)});
            }
        };
        if (side == 3) {
            options.reserve(category.mods.size());
            for (const auto& [key, def] : category.mods)
                addOption(key, def);
        } else {
            for (const auto& key : catalog.availablePoolMods(r))
                if (auto def = category.mods.find(key); def != category.mods.end())
                    addOption(key, def->second);
        }
        return options;
    };
    ImGui::SetNextItemWidth(std::min(ImGui::GetContentRegionAvail().x, 38.f * em));
    const char* add =
        side == 3 ? tr("+ Add unique modifier", "+ Добавить уникальный мод")
        : side == implicitGroup ? tr("+ Add implicit modifier", "+ Добавить собственный мод")
        : side == 1 ? tr("+ Add prefix", "+ Добавить префикс") : tr("+ Add suffix", "+ Добавить суффикс");
    if (select("##newMod", add, addition, availableMods)) {
        if ((r.category == anyType || side == 3) && r.conditions.empty() && !r.minRequired) {
            r.minRequired = 1;
            r.clampMinima();
        }
        r.conditions.push_back(Condition{addition});
        changed();
    }
    ImGui::PopID();
}
void Highlighter::preview() {
    const auto& rules = profile().rules;
    if (rules.empty())
        return;
    const auto& r = rules.at(ruleIndex);
    auto found = catalog.categories.find(r.category);
    if (found == catalog.categories.end())
        return;
    const auto& c = catalog.modifiersFor(r, found->second);
    ImGui::PushStyleColor(ImGuiCol_Border, rgba(r.color, 235));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, PluginUi::Colors().Surface);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, std::max(1.f, ImGui::GetFontSize() * .12f));
    ImGui::BeginChild("rulePreview", {0, 0},
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY |
                          ImGuiChildFlags_AlwaysUseWindowPadding);
    PluginUi::Heading(ICON_FA_EYE, tr("Item preview", "Предпросмотр предмета"));
    const auto* unique = catalog.selectedUnique(r);
    const float size = ImGui::GetFontSize() * 3.f;
    drawRuleIcon(r, ImGui::GetCursorScreenPos(), size);
    ImGui::Dummy({size, size});
    ImGui::SameLine();
    ImGui::BeginGroup();
    if (unique)
        ImGui::TextWrapped("%s", unique->name[ru].c_str());
    if (!r.bases.empty())
        ImGui::TextWrapped("%s", baseSummary(found->second, r).c_str());
    const char* rarities[] = {tr("Any rarity", "Любая редкость"), tr("Normal", "Обычная"),
                              tr("Magic", "Магическая"), tr("Rare", "Редкая"), tr("Unique", "Уникальная")};
    ImGui::TextWrapped("%s · %s", typeName(r.category).c_str(), rarities[r.rarity + 1]);
    ImGui::EndGroup();
    if (unique && !unique->description[ru].empty())
        ImGui::TextWrapped("%s", unique->description[ru].c_str());
    if (r.corruption != Corruption::Any)
        ImGui::TextUnformatted(r.corruption == Corruption::Corrupted ? tr("Corrupted", "Осквернён")
                                                                    : tr("Uncorrupted", "Не осквернён"));
    if (!r.grantedSkill.empty()) {
        auto skill = skillName(r.grantedSkill);
        if (r.minGrantedSkillLevel)
            skill += tr(" · level ", " · уровень ") + std::to_string(r.minGrantedSkillLevel) + "+";
        const int sprite = catalog.skillSprite(r.grantedSkill);
        modIconBeforeText(sprite >= 0 ? skillAtlas : "GearSkillLevel", sprite);
        ImGui::TextWrapped("%s · %s", tr("Granted skill", "Даруемое умение"), skill.c_str());
    }
    if (r.usesLevelFilters()) {
        if (r.minItemLevel)
            ImGui::TextWrapped(tr("Item level %d+", "Уровень предмета %d+"), r.minItemLevel);
        ImGui::TextWrapped(tr("Character level %d–%d", "Уровень персонажа %d–%d"), r.level, r.maxLevel);
    }
    ImGui::TextWrapped(tr("Minimum required: %d", "Минимум обязательных: %d"), r.minRequired);
    ImGui::TextWrapped(tr("Minimum additional: %d", "Минимум дополнительных: %d"), r.minAdditional);
    if (r.category == "Waystones")
        ImGui::TextWrapped(tr("Minimum dangerous: %d", "Минимум опасных: %d"), r.minDangerous);
    if (!r.isUnique() && r.minFreePrefixes)
        ImGui::TextWrapped(tr("Free prefixes ≥ %d", "Свободных префиксов ≥ %d"), r.minFreePrefixes);
    if (!r.isUnique() && r.minFreeSuffixes)
        ImGui::TextWrapped(tr("Free suffixes ≥ %d", "Свободных суффиксов ≥ %d"), r.minFreeSuffixes);
    if (r.conditions.empty())
        PluginUi::Hint(tr("No mods selected", "Моды не выбраны"));
    else {
        for (int side : {1, 2, implicitGroup, 3, 0}) {
            bool heading = false;
            for (const auto& cond : r.conditions) {
                auto mod = c.mods.find(cond.mod);
                if ((mod == c.mods.end() ? 0 : mod->second.generation) != side)
                    continue;
                if (!heading) {
                    ImGui::Separator();
                    const char* group = side == 1   ? tr("Prefixes", "Префиксы")
                                        : side == 2 ? tr("Suffixes", "Суффиксы")
                                        : side == implicitGroup ? tr("Implicit modifiers", "Собственные модификаторы")
                                        : side == 3 ? tr("Unique modifiers", "Уникальные модификаторы")
                                                    : tr("Unavailable mods", "Недоступные моды");
                    ImGui::TextUnformatted(group);
                    heading = true;
                }
                std::string line = mod == c.mods.end() ? cond.mod : mod->second.text[ru];
                switch (cond.role) {
                case ModRole::Required: line = tr("Required · ", "Обязательный · ") + line; break;
                case ModRole::Additional: line += tr(" · additional", " · дополнительный"); break;
                case ModRole::Dangerous: line = tr("Dangerous · ", "Опасный · ") + line; break;
                }
                if (!cond.enabled)
                    line += tr(" · off", " · выключен");
                if (cond.tier)
                    line += " · T" + std::to_string(cond.tier) + tr(" or better", " или лучше");
                if (cond.useMin) {
                    char value[48];
                    std::snprintf(value, sizeof(value), "%.7g", static_cast<double>(cond.minimum));
                    if (mod != c.mods.end() && mod->second.values > 1)
                        line += cond.component ? tr(" · second value", " · второе значение")
                                               : tr(" · first value", " · первое значение");
                    line += " ≥ " + std::string(value);
                }
                if (mod != c.mods.end())
                    modIconBeforeText(mod->second.icon);
                const bool styled = !cond.enabled || cond.role != ModRole::Additional;
                if (styled)
                    ImGui::PushStyleColor(ImGuiCol_Text, cond.enabled ? roleInk(cond.role) : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
                ImGui::TextWrapped("%s", line.c_str());
                if (styled)
                    ImGui::PopStyleColor();
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
}
void Highlighter::display() {
    PluginUi::BeginCard("displayCard");
    PluginUi::Heading(ICON_FA_EYE, tr("Highlight in", "Где подсвечивать"));
    const char* labels[] = {tr("Inventory", "Инвентарь"), tr("Stash", "Тайник"), tr("Vendors", "Торговцы")};
    for (int i = 0; i < 3; ++i) {
        ImGui::PushID(i);
        if (PluginUi::Check(labels[i], "scope", &profile().scopes[i]))
            changed();
        ImGui::PopID();
    }
    PluginUi::EndCard();
    ImGui::Spacing();
    PluginUi::BeginCard("transparencyCard");
    PluginUi::Heading(ICON_FA_EYE, tr("Highlight transparency", "Прозрачность подсветки"));
    const char* fillLabel = tr("Fill", "Заливка");
    const char* borderLabel = tr("Border", "Рамка");
    PluginUi::LabelColumn col({fillLabel, borderLabel});
    const char* tip = tr("0% is fully opaque. 100% is invisible.",
                         "0% — полностью непрозрачно. 100% — полностью прозрачно.");
    if (PluginUi::SliderIntRow(col, fillLabel, "##fillTransparency", &settings.fillTransparency, 0, 100, "%d%%", tip))
        dirty = true;
    if (PluginUi::SliderIntRow(col, borderLabel, "##borderTransparency", &settings.borderTransparency, 0, 100, "%d%%", tip))
        dirty = true;
    PluginUi::EndCard();
    ImGui::Spacing();
    PluginUi::BeginCard("languageCard");
    PluginUi::Heading(ICON_FA_SLIDERS, tr("Menu language", "Язык меню"));
    ImGui::SetNextItemWidth(std::min(ImGui::GetContentRegionAvail().x, 15.f * ImGui::GetFontSize()));
    if (PluginUi::Combo("##language", settings.language,
                        {tr("Follow Fixer", "Как в Fixer"), "English", "Русский"}))
        dirty = true;
    PluginUi::EndCard();
}

}
