#include "Highlighter.h"
#include "ItemIcons.h"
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
        {"Resistances",
         "Сопротивления",
         {"GearFireRes", "GearColdRes", "GearLightningRes", "GearChaosRes", "GearElementRes",
          "GearMixedRes"}},
        {"Attributes", "Атрибуты", {"GearStrength", "GearDexterity", "GearIntelligence", "GearAttributes"}},
        {"Life, mana and spirit",
         "Здоровье, мана и дух",
         {"GearLife", "GearLifeGain", "GearLifeLeech", "GearLifeRegen", "GearMana", "GearManaGain",
          "GearManaLeech", "GearManaRegen", "GearSpirit"}},
        {"Defences",
         "Защита",
         {"GearArmour", "GearArmourMix", "GearBlock", "GearDeflect", "GearEnergyShield", "GearEvasion",
          "GearRecharge", "GearCritGuard", "GearStunThreshold", "GearThorns"}},
        {"Damage",
         "Урон",
         {"GearPhysical", "GearColdDamage", "GearFireDamage", "GearLightningDamage", "GearChaosDamage",
          "GearElementDamage", "GearPenetration", "GearArmourBreak"}},
        {"Critical strikes and accuracy",
         "Критические удары и меткость",
         {"GearCritChance", "GearCritDamage", "GearAccuracy"}},
        {"Speed and cooldowns",
         "Скорость и перезарядка",
         {"GearMovement", "GearAttackSpeed", "GearCastSpeed", "GearCooldown", "GearReload"}},
        {"Ailments and debuffs",
         "Состояния и ослабления",
         {"GearAilment", "GearBleed", "GearBlind", "GearFreeze", "GearIgnite", "GearPoison", "GearShock",
          "GearPin", "GearStun", "GearKnockback", "GearCurse", "GearMark"}},
        {"Skills and minions",
         "Умения и приспешники",
         {"GearArea", "GearBanner", "GearBow", "GearCompanion", "GearDuration", "GearGrenade", "GearMelee",
          "GearMinion", "GearOffering", "GearPlant", "GearProjectile", "GearShapeshift", "GearSkillLevel",
          "GearSpell", "GearTotem", "GearWarcry"}},
        {"Flasks, charms and charges",
         "Флаконы, обереги и заряды",
         {"GearCharge", "GearCharm", "GearFlask", "GearRage", "TypeCharms"}},
        {"Loot and rewards",
         "Добыча и награды",
         {"GearRarity", "experience", "gold", "itemrarity", "rarechest", "strongbox", "waystones"}},
        {"Monsters",
         "Монстры",
         {"MapMonster", "effectiveness", "magicmonsters", "mapboss", "monsterrarity", "packsize",
          "raremonsters"}},
        {"Player modifiers", "Свойства игрока", {"MapPlayer"}},
        {"Map mechanics",
         "Механики карт",
         {"abyss", "abyssaldepths", "azmerispirit", "breach", "delirium", "essence", "expedition",
          "expeditionremnant", "incursion", "randommodifier", "ritual", "rogueexile", "shrine", "stonecircle",
          "MapAbyss"}},
        {"Desecrated", "Очернённые", {"Desecrated"}},
        {"Unique properties", "Уникальные свойства", {uniqueModIcon}},
        {"Other", "Прочее", {}}};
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
    if (stat == "additional_strength" || stat == "additional_dexterity" ||
        stat == "additional_intelligence" || stat == "additional_all_attributes")
        return byIcon.at("GearAttributes");
    if (mod.icon.starts_with("Map") || stat.starts_with("tower_"))
        return byIcon.at("MapAbyss");
    return &sections[std::size(sections) - 1];
}

namespace {

std::wstring toWideString(const std::string& value) {
    if (value.empty())
        return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), nullptr, 0);
    std::wstring result(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), n);
    return result;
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

}

const std::string& previewBase(const Rule& rule) {
    return rule.category == "Waystones" ? *std::min_element(rule.bases.begin(), rule.bases.end(), tierBefore)
                                        : *rule.bases.begin();
}

void sortChoices(std::vector<Choice>& options, bool russian) {
    std::unordered_map<std::string, std::wstring> labels;
    for (const auto& option : options)
        labels.emplace(option.id, toWideString(option.label));
    const auto* locale = russian ? L"ru-RU" : L"en-US";
    std::sort(options.begin(), options.end(), [&](const Choice& a, const Choice& b) {
        if (a.section != b.section)
            return std::less<>{}(a.section, b.section);
        int order =
            CompareStringEx(locale, NORM_IGNORECASE | NORM_IGNORESYMBOLS | SORT_DIGITSASNUMBERS,
                            labels.at(a.id).c_str(), -1, labels.at(b.id).c_str(), -1, nullptr, nullptr, 0);
        return order == CSTR_EQUAL || !order ? a.id < b.id : order == CSTR_LESS_THAN;
    });
}

namespace {

bool contains(const std::string& value, const std::wstring& query) {
    if (query.empty())
        return true;
    auto label = toWideString(value);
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
    options.reserve(c.bases.size());
    for (const auto& [path, names] : c.bases)
        options.push_back({path, names[ru]});
    if (r.category == "Waystones") {
        for (auto& opt : options)
            if (int tier = waystoneTier(opt.id))
                opt.label = "T" + std::to_string(tier);
        std::sort(options.begin(), options.end(),
                  [](const Choice& a, const Choice& b) { return tierBefore(a.id, b.id); });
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
            const auto defence = [&](const Choice& choice) {
                const auto it = catalog.baseDetails.find(choice.id);
                return it == catalog.baseDetails.end() ? 0 : it->second.defence;
            };
            std::stable_sort(options.begin(), options.end(), [&](const Choice& a, const Choice& b) {
                return defence(a) > defence(b);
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
        for (size_t i = 0; i < basePicker.options.size(); ++i) {
            const auto& opt = basePicker.options[i];
            basePicker.labelWidth = std::max(basePicker.labelWidth, ImGui::CalcTextSize(opt.label.c_str()).x);
            if (!c.defences.empty()) {
                const auto found = c.defences.find(opt.id);
                const int mask = found == c.defences.end() ? 0 : found->second;
                basePicker.groups[mask >= 0 && mask < 8 ? mask : 0].push_back(i);
            }
        }
    }
    const auto& style = ImGui::GetStyle();
    const char* anyLabel =
        r.category == "Waystones" ? tr("Any tier", "Любой тир") : tr("Any base", "Любая база");
    float textWidth = std::max(basePicker.labelWidth, ImGui::CalcTextSize(anyLabel).x);
    if (!c.defences.empty())
        for (auto label : labels)
            textWidth = std::max(textWidth, ImGui::CalcTextSize(label).x + ImGui::GetFrameHeight() +
                                                style.ItemSpacing.x);
    const auto viewport = ImGui::GetMainViewport()->WorkSize;
    const float width = textWidth + 2 * ImGui::GetFrameHeight() + 2 * style.ItemSpacing.x +
                        style.ScrollbarSize + 4 * style.FramePadding.x + 2 * style.WindowPadding.x;
    const float popupWidth =
        std::min(std::max(width, ImGui::CalcItemWidth()), viewport.x - 2 * style.DisplaySafeAreaPadding.x);
    const float maxHeight =
        std::min(10 * ImGui::GetFrameHeightWithSpacing() + 2 * style.WindowPadding.y, viewport.y * .55f);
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
        markProfileChanged();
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
    auto query = toWideString(search);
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
                if (hasArt) {
                    const float artSize = ImGui::GetFontSize() * 3.5f;
                    drawModIcon("BaseItems", ImGui::GetCursorScreenPos(), artSize, info->second.sprite);
                    ImGui::Dummy({artSize, artSize});
                    ImGui::SameLine();
                }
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
            markProfileChanged();
        }
        ImGui::PopID();
    };
    auto matches = [&](const Choice& opt) {
        return query.empty() || contains(opt.label, query) || contains(opt.id, query) ||
               contains(c.bases.at(opt.id)[!ru], query);
    };
    bool found = false;
    if (c.defences.empty()) {
        for (const auto& opt : options)
            if (matches(opt)) {
                found = true;
                drawBase(opt);
            }
    } else {
        auto toggleGroup = [&](const std::string& id, const std::vector<size_t>& group) {
            const auto count = std::count_if(group.begin(), group.end(),
                                             [&](size_t i) { return r.bases.contains(options[i].id); });
            bool all = count == static_cast<decltype(count)>(group.size());
            ImGui::PushItemFlag(ImGuiItemFlags_MixedValue, count > 0 && !all);
            bool clicked = ImGui::Checkbox(id.c_str(), &all);
            ImGui::PopItemFlag();
            if (clicked) {
                for (size_t i : group) {
                    if (all)
                        r.bases.insert(options[i].id);
                    else
                        r.bases.erase(options[i].id);
                }
                markProfileChanged();
            }
        };
        for (int mask : {1, 2, 4, 3, 5, 6, 7, 0}) {
            const auto& group = basePicker.groups[mask];
            bool showAll = query.empty() || contains(labels[mask], query);
            if (group.empty() || (!showAll && std::none_of(group.begin(), group.end(),
                                                           [&](size_t i) { return matches(options[i]); })))
                continue;
            auto id = std::to_string(mask);
            found = true;
            toggleGroup("###allBases" + id, group);
            PluginUi::Tip(tr("Select the entire group", "Выбрать всю группу"));
            ImGui::SameLine();
            if (!query.empty())
                ImGui::SetNextItemOpen(true);
            auto header =
                std::string(labels[mask]) + (query.empty() ? "###defence" : "###filteredDefence") + id;
            if (!ImGui::CollapsingHeader(header.c_str(), ImGuiTreeNodeFlags_DefaultOpen))
                continue;
            for (size_t i : group)
                if (showAll || matches(options[i]))
                    drawBase(options[i]);
        }
    }
    if (!found)
        ImGui::TextDisabled("%s", tr("No matches", "Нет совпадений"));
    ImGui::EndChild();
    ImGui::EndCombo();
}

bool Highlighter::select(const char* id, const std::string& preview, std::string& key,
                         const std::function<std::vector<Choice>()>& options, const std::string& previewIcon,
                         int previewSprite) {
    bool edited = false;
    const ImGuiID pickerID = ImGui::GetID(id);
    const float width = ImGui::CalcItemWidth();
    const float maxHeight =
        std::min(ImGui::GetMainViewport()->WorkSize.y * .4f,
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
        auto query = toWideString(search);
        const auto& style = ImGui::GetStyle();
        const float room =
            std::max(1.f, maxHeight - ImGui::GetFrameHeightWithSpacing() - 2 * style.WindowPadding.y);
        if (beginSearchResults("##results", room)) {
            if (resetScroll || ImGui::IsWindowAppearing())
                ImGui::SetScrollY(0);
            bool found = false;
            ImGui::PushID(static_cast<int>(pickerID));
            const ModifierSection* previous = nullptr;
            bool showSection = true, matchesSection = false;
            const bool grouped =
                !searchOptions.empty() && searchOptions.front().section != searchOptions.back().section;
            for (const auto& option : searchOptions) {
                if (option.section && option.section != previous) {
                    previous = option.section;
                    const char* name = tr(previous->en, previous->ru);
                    matchesSection =
                        !query.empty() && (contains(previous->en, query) || contains(previous->ru, query));
                    showSection = !grouped || !query.empty() ||
                                  ImGui::CollapsingHeader(name, ImGuiTreeNodeFlags_DefaultOpen);
                    found |= grouped && query.empty();
                }
                if (!showSection ||
                    (!matchesSection && !contains(option.label, query) && !contains(option.id, query) &&
                     (!option.unique || !contains(option.unique->name[!ru], query))))
                    continue;
                found = true;
                ImGui::PushID(option.id.c_str());
                const ImVec2 pos = ImGui::GetCursorScreenPos();
                const bool hasIcon = !option.icon.empty();
                const float rowHeight = option.unique ? ImGui::GetFrameHeight()
                                                      : ImGui::GetTextLineHeight() + style.FramePadding.y;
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
                        drawUniqueTooltip(*option.unique);
                    else if (iconWidth + ImGui::CalcTextSize(option.label.c_str()).x >
                             ImGui::GetContentRegionAvail().x)
                        ImGui::SetTooltip("%s", option.label.c_str());
                }
                if (ImGui::IsItemVisible()) {
                    const ImVec2 labelPos{pos.x + iconWidth,
                                          pos.y + (rowHeight - ImGui::GetTextLineHeight()) * .5f};
                    ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), labelPos,
                                              {right, pos.y + rowHeight}, right, option.label.c_str(),
                                              nullptr, nullptr);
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
        drawInlineModIcon(previewIcon, previewSprite);
        ImGui::TextUnformatted(preview.c_str());
        ImGui::EndComboPreview();
    }
    return edited;
}

std::string Highlighter::skillName(const std::string& id) const {
    if (id.empty())
        return tr("Any · no filter", "Любое · без проверки");
    if (id == Rule::anyGrantedSkill)
        return tr("Any granted skill", "Любое даруемое умение");
    auto skill = catalog.grantedSkills.find(id);
    return skill == catalog.grantedSkills.end() ? tr("Unavailable skill", "Недоступное умение")
                                                : skill->second[ru];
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
        options.push_back(
            {id, names[ru], sprite >= 0 ? skillAtlas : "GearSkillLevel", nullptr, nullptr, sprite});
    }
    sortChoices(options, ru);
    options.insert(options.begin(), Choice{Rule::anyGrantedSkill, skillName(Rule::anyGrantedSkill)});
    options.insert(options.begin(), Choice{"", skillName("")});
    return options;
}

}
