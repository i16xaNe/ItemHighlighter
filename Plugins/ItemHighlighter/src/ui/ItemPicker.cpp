#include "Highlighter.h"
#include "imgui/imgui_internal.h"
#include <charconv>

namespace items {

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
        auto pinned = [](const std::string& id) {
            if (id.empty() || id == anyType)
                return 0;
            return id == Rule::anyGrantedSkill ? 1 : 2;
        };
        if (a.desecrated != b.desecrated)
            return !a.desecrated;
        if (pinned(a.id) != pinned(b.id))
            return pinned(a.id) < pinned(b.id);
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
        std::map<std::string, int> sequence;
        for (const auto& opt : options)
            ++counts[opt.label];
        for (auto& opt : options)
            if (counts[opt.label] > 1)
                opt.label += tr(" · Variant ", " · Вариант ") + std::to_string(++sequence[opt.label]);
        sortChoices(options, ru);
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
    const float width = textWidth + 3 * ImGui::GetFrameHeight() + 2 * style.ItemSpacing.x +
                        style.ScrollbarSize + 4 * style.FramePadding.x + 2 * style.WindowPadding.x;
    const float popupWidth =
        std::min(std::max(width, ImGui::CalcItemWidth()), viewport.x - 2 * style.DisplaySafeAreaPadding.x);
    const float maxHeight =
        std::min(10 * ImGui::GetFrameHeightWithSpacing() + 2 * style.WindowPadding.y, viewport.y * .55f);
    ImGui::SetNextWindowSizeConstraints({popupWidth, 0}, {popupWidth, maxHeight});
    if (!r.bases.empty()) {
        inlineIcon(catalog.baseSprite(previewBase(r)), ImGui::GetFrameHeight());
        ImGui::SetNextItemWidth(-1.f);
    }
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
        const auto sprite = catalog.baseSprite(opt.id);
        inlineIcon(sprite, ImGui::GetFrameHeight());
        bool toggled = ImGui::Checkbox(opt.label.c_str(), &selected);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(30.f * ImGui::GetFontSize());
            const float size = 4.f * ImGui::GetFontSize();
            if (drawIcon(sprite, ImGui::GetCursorScreenPos(), size))
                ImGui::Dummy({size, size});
            ImGui::TextUnformatted(opt.label.c_str());
            if (auto info = catalog.baseDetails.find(opt.id); info != catalog.baseDetails.end()) {
                const auto& d = info->second;
                if (d.level)
                    ImGui::Text(tr("Level %d", "Уровень %d"), d.level);
                for (auto line : {&d.stats[ru], &d.description[ru]})
                    if (!line->empty())
                        ImGui::TextUnformatted(line->c_str());
            }
            ImGui::TextDisabled("%s", opt.id.c_str());
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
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
                         const std::function<std::vector<Choice>()>& options) {
    bool edited = false;
    const ImGuiID pickerID = ImGui::GetID(id);
    const float width = std::max(ImGui::CalcItemWidth(), std::min(ImGui::GetFontSize() * 35.f,
        ImGui::GetMainViewport()->WorkSize.x * .85f));
    const float maxHeight =
        std::min(ImGui::GetMainViewport()->WorkSize.y * .4f,
                 ImGui::GetFrameHeightWithSpacing() + 12 * ImGui::GetTextLineHeightWithSpacing());
    ImGui::SetNextWindowSizeConstraints({width, 0}, {width, maxHeight});
    if (ImGui::BeginCombo(id, preview.c_str())) {
        if (ImGui::IsWindowAppearing()) {
            search.clear();
            searchOptions = options();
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
            for (const auto& option : searchOptions) {
                if (!contains(option.label, query) && !contains(option.id, query) &&
                    !contains(option.alternate, query))
                    continue;
                found = true;
                ImGui::PushID(option.id.c_str());
                const float iconSize = ImGui::GetTextLineHeight() * (option.unique ? 1.9f : 1.35f);
                const auto pos = ImGui::GetCursorScreenPos();
                const bool decorated = option.sprite >= 0 && ctx()->D3DDevice;
                const bool selected = ImGui::Selectable("##pick", key == option.id, 0,
                    {0.f, decorated ? iconSize : ImGui::GetTextLineHeight()});
                auto* draw = ImGui::GetWindowDrawList();
                const float pad = decorated ? iconSize + ImGui::GetStyle().ItemInnerSpacing.x : 0.f;
                if (decorated)
                    drawIcon(option.sprite, pos, iconSize);
                const auto bottom = ImGui::GetItemRectMax();
                const float dy = decorated ? (iconSize - ImGui::GetTextLineHeight()) * .5f : 0.f;
                ImGui::RenderTextEllipsis(draw, {pos.x + pad, pos.y + dy}, bottom, bottom.x,
                                          option.label.c_str(), nullptr, nullptr);
                if (selected) {
                    key = option.id;
                    edited = true;
                    ImGui::CloseCurrentPopup();
                }
                if (option.unique && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
                    drawUniqueDetails(*option.unique);
                } else if (!option.unique && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal) && ImGui::BeginTooltip()) {
                    inlineIcon(option.sprite, 2.5f * ImGui::GetFontSize());
                    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetFontSize() * 28);
                    ImGui::TextUnformatted(option.label.c_str());
                    ImGui::PopTextWrapPos();
                    ImGui::EndTooltip();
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
    return edited;
}

std::string Highlighter::skillName(const std::string& id) const {
    if (id.empty())
        return tr("Any · no filter", "Любое · без проверки");
    if (id == Rule::anyGrantedSkill)
        return tr("Any granted skill", "Любое даруемое умение");
    auto skill = catalog.grantedSkills.find(catalog.canonicalSkill(id));
    return skill == catalog.grantedSkills.end() ? id : skill->second[ru];
}

std::vector<Choice> Highlighter::skillChoices(const Rule& rule) const {
    std::vector<Choice> options;
    for (const auto& id : catalog.availableSkills(rule)) {
        const auto& names = catalog.grantedSkills.at(id);
        options.push_back({id, names[ru], names[!ru], catalog.skillSprite(id)});
    }
    options.insert(options.begin(), Choice{Rule::anyGrantedSkill, skillName(Rule::anyGrantedSkill)});
    options.insert(options.begin(), Choice{"", skillName("")});
    return options;
}

void Highlighter::refreshItemChoices(const Rule& rule, uint64_t area) {
    itemChoices.clear();
    ctx()->Inventory.Scan(-1);
    if (profile().scopes[Shop])
        ctx()->Inventory.Scan(npcShopId);
    auto inventories = ctx()->Inventory.GetAll();
    std::erase_if(inventories, [](const auto& inv) { return inv.InventoryId == npcShopId; });
    if (profile().scopes[Shop]) {
        auto shop = readShop(*ctx(), area);
        if (shop.published())
            inventories.push_back(std::move(shop.stock));
    }
    const auto game = ctx()->Game.GetScreenSize();
    const auto screen = game.Width > 0 && game.Height > 0 ? ImVec2{game.Width, game.Height}
                                                         : ImGui::GetIO().DisplaySize;
    const bool stashOpen = profile().scopes[Stash] &&
        ctx()->Game.EnumerateStashTabs(PluginSDK::StashDomain::Own).IsOpen();
    for (const auto& inv : inventories) {
        const char* name = ctx()->Inventory.GetName(inv.InventoryId);
        auto scope = scopeOf(inv.InventoryId, name ? name : "", stashOpen,
                             inv.TotalBoxesY >= 4 && inv.TotalBoxesX >= 4);
        if (scope == Other || !profile().scopes[scope])
            continue;
        for (const auto& item : inv.Items) {
            if (!item.Address || !itemBox(inv, item, screen.x, screen.y))
                continue;
            auto path = resolveItemPath(*ctx(), catalog, item, inv.InventoryId == npcShopId);
            const auto& type = catalog.typeFor(path);
            if ((!catalog.categoryOfBase.contains(path) && !path.starts_with("Metadata/Items/")) ||
                (!showAllItems && !itemTypeMatches(rule, type, path)))
                continue;
            const auto& bases = catalog.categories.at(type).bases;
            auto title = item.UniqueName.empty() ? item.BaseTypeName : item.UniqueName;
            if (title.empty())
                title = bases.contains(path) ? bases.at(path)[ru] : path.substr(path.find_last_of('/') + 1);
            title += "  ·  " + std::string(scope == Bag ? tr("Bag", "Инвентарь") :
                     scope == Stash ? tr("Stash", "Тайник") : tr("Vendor", "Торговец"));
            title += "  " + std::to_string(item.SlotX + 1) + ", " + std::to_string(item.SlotY + 1);
            itemChoices.push_back({item, std::move(path), std::move(title)});
        }
    }
}

void Highlighter::drawDiagnosis(Rule& rule) {
    const auto& type = catalog.typeFor(sourceBase);
    const auto* skills = skillsRead ? &sourceSkills : nullptr;
    auto check = [&](const Rule& r, bool danger = false) {
        return evaluate(r, catalog, type, sourceBase, sourceLevel, sourceItem.rarity < 0 ? nullptr : &sourceItem,
                        skills, danger);
    };
    auto active = [&](const Rule& r) {
        auto group = profile().findRuleGroup(r.groupId);
        return !group || group->enabled;
    };
    auto result = check(rule);
    if (type == "Waystones" && rule.category == type && rule.minDangerous && check(rule, true).color)
        result = check(rule, true);
    auto describe = [&](Reason reason) {
        switch (reason) {
        case Reason::Match: return tr("Rule matches", "Правило подходит");
        case Reason::Danger: return tr("Dangerous Waystone", "Опасный путевой камень");
        case Reason::Disabled: return tr("Rule disabled", "Правило выключено");
        case Reason::Hidden: return tr("Highlight hidden", "Заливка и рамка невидимы");
        case Reason::Type: return tr("Different item type", "Другой тип предмета");
        case Reason::Base: return tr("Base excluded", "База не выбрана");
        case Reason::Level: return tr("Character level outside range or unavailable", "Уровень персонажа вне диапазона или неизвестен");
        case Reason::Skill: return tr("Skill missing or level too low", "Нет нужного умения или мал его уровень");
        case Reason::Missing: return tr("Item data unavailable", "Fixer не вернул данные предмета");
        case Reason::Corruption: return tr("Corruption differs or is unknown", "Осквернение отличается или неизвестно");
        case Reason::Unique: return tr("Unique name or base differs", "Другое имя или база уникального предмета");
        case Reason::ItemLevel: return tr("Item level too low", "Низкий уровень предмета");
        case Reason::Rarity: return tr("Different rarity", "Другая редкость");
        case Reason::Slots: return tr("Insufficient or unknown free affixes", "Недостаточно свободных аффиксов или их число неизвестно");
        case Reason::Required: return tr("Too few distinct required modifiers", "Мало разных обязательных модов");
        case Reason::DangerMissing: return tr("Danger threshold missed", "Порог опасности не достигнут");
        }
        return "";
    };
    ImGui::SeparatorText(tr("Rule check", "Проверка правила"));
    if (!active(rule))
        ImGui::TextUnformatted(tr("Rule group disabled", "Группа выключена"));
    else {
        ImGui::TextWrapped("%s", describe(result.reason));
        if (result.color) {
            for (int pass = type == "Waystones" ? 0 : 1; pass < 2; ++pass) {
                bool winner = false;
                for (size_t i : profile().ruleOrder()) {
                    const auto& r = profile().rules[i];
                    if (!active(r) || (!pass && (r.category != type || !r.minDangerous)) || !check(r, !pass).color)
                        continue;
                    if (i != static_cast<size_t>(ruleIndex))
                        ImGui::TextWrapped(tr("Highlighted by %s", "Подсветку задаёт правило «%s»"),
                                           r.name.empty() ? typeName(r.category).c_str() : r.name.c_str());
                    winner = true;
                    break;
                }
                if (winner)
                    break;
            }
        }
    }
    if (sourceItem.rarity < 0) {
        ImGui::TextDisabled("%s", tr("No modifier data", "Нет данных о модах"));
        return;
    }
    if (!sourceItem.identified)
        ImGui::TextDisabled("%s", tr("Unidentified. Only implicits are visible.", "Не опознано. Видны только собственные свойства."));
    if (!catalog.poolFor(sourceBase))
        ImGui::TextDisabled("%s", tr("Unknown base. Pool unavailable.", "Новая база. Список модов неизвестен."));
    if (!itemTypeMatches(rule, type, sourceBase))
        return;
    const auto& mods = catalog.modifiersFor(rule, catalog.categories.at(type));
    const auto* families = rule.category == anyType && !catalog.selectedUnique(rule)
                               ? &catalog.categories.at(anyType) : nullptr;
    Rule probe;
    probe.category = rule.category;
    probe.minRequired = 1;
    for (const auto& cond : rule.conditions) {
        if (!cond.enabled)
            continue;
        probe.conditions = {cond};
        auto& one = probe.conditions.front();
        one.role = ModRole::Required;
        auto found = [&] { return matchColor(probe, mods, sourceItem.rolls, families, catalog.poolFor(sourceBase)).has_value(); };
        if (found())
            continue;
        one.useMin = false;
        const char* cause = tr("Missing", "Нет на предмете");
        if (found())
            cause = tr("Below minimum", "Ниже минимума");
        else {
            one.tier = 0;
            if (found())
                cause = tr("Tier too low or unknown", "Тир слабее или неизвестен");
            else if (!cond.exact() && !mods.mods.contains(cond.mod) && !(families && families->alternatives.contains(cond.mod)))
                cause = tr("Unavailable", "Недоступен");
        }
        const auto& label = mods.mods.contains(cond.mod) ? mods.mods.at(cond.mod).text[ru] : cond.mod;
        ImGui::TextWrapped("%s  ·  %s", cause, label.c_str());
    }
}

void Highlighter::drawItemSource(Rule& rule, bool open) {
    if (open) {
        sourceItem = {};
        sourceSkills.clear();
        pickedItem = showAllItems = false;
        nextItemRead = {};
        ImGui::OpenPopup("sourceItem");
    }
    if (!ImGui::IsPopupOpen("sourceItem"))
        return;
    ImGui::SetNextWindowSizeConstraints({0, 0}, {ImGui::GetMainViewport()->WorkSize.x * .8f,
                                                ImGui::GetMainViewport()->WorkSize.y * .65f});
    if (!ImGui::BeginPopup("sourceItem"))
        return;
    const auto area = ctx()->Game.GetAreaChangeCounter();
    if (!ctx()->Game.IsInGame() || ctx()->Game.IsHostAutomationActive()) {
        ImGui::TextUnformatted(tr("Open the inventory in game.", "Откройте инвентарь в игре."));
    } else if (!pickedItem || area != sourceArea) {
        pickedItem = false;
        if (ImGui::Checkbox(tr("Show other types and bases", "Показать другие типы и базы"), &showAllItems))
            nextItemRead = {};
        if (ImGui::IsWindowAppearing() || sourceArea != area || Clock::now() >= nextItemRead) {
            sourceItem = {};
            sourceArea = area;
            refreshItemChoices(rule, area);
            nextItemRead = Clock::now() + std::chrono::milliseconds(300);
        }
        for (const auto& choice : itemChoices) {
            ImGui::PushID(reinterpret_cast<const void*>(choice.item.Address));
            if (ImGui::Selectable(choice.title.c_str(), false, ImGuiSelectableFlags_NoAutoClosePopups)) {
                sourceItem = readDetails(*ctx(), choice.item);
                auto skills = choice.item.IsCurrency ? std::nullopt : readSkills(*ctx(), choice.item.Address);
                skillsRead = skills.has_value();
                sourceSkills = skills.value_or(std::vector<ItemSkill>{});
                auto player = ctx()->Entities.GetPlayer();
                sourceLevel = player.Components.Player ? ctx()->Components.ReadPlayer(player.Components.Player).Level : 0;
                pickedItem = true;
                sourceBase = choice.path;
                sourceRollOrder.clear();
                for (size_t i = 0; i < sourceItem.rolls.size(); ++i)
                    sourceRollOrder.push_back(i);
                const auto& all = catalog.categories.at(anyType);
                std::stable_partition(sourceRollOrder.begin(), sourceRollOrder.end(), [&](size_t i) {
                    const auto& roll = sourceItem.rolls[i];
                    const auto* def = identifyRoll(catalog, sourceBase, sourceItem, roll);
                    return !(def && def->desecrated) && !all.isDesecratedKey(exactKey(roll));
                });
                sourceTitle = choice.title;
            }
            ImGui::PopID();
        }
        if (itemChoices.empty())
            ImGui::TextUnformatted(tr("No visible items of this type.", "Нет видимых предметов этого типа."));
    } else {
        if (ImGui::Button(tr("Back", "Назад"))) {
            sourceItem = {};
            pickedItem = false;
            nextItemRead = {};
            ImGui::EndPopup();
            return;
        }
        ImGui::SameLine();
        ImGui::TextUnformatted(sourceTitle.c_str());
        drawDiagnosis(rule);
        ImGui::SeparatorText(tr("Use in this rule", "Добавить в правило"));
        const auto& type = catalog.typeFor(sourceBase);
        ImGui::BeginDisabled(rule.category != anyType && type != rule.category &&
                             !(rule.category == shieldsType && isShieldSubtype(type)));
        if (catalog.poolFor(sourceBase) && ImGui::Selectable(tr("Use this base only", "Выбрать только эту базу"))) {
            rule.bases = {sourceBase};
            markProfileChanged();
        }
        if (!sourceItem.uniqueName.empty() && ImGui::Selectable(sourceItem.uniqueName.c_str())) {
            rule.rarity = 3;
            rule.uniqueItem = sourceItem.uniqueName;
            for (const auto& [slug, item] : catalog.uniques)
                if (item.matches(sourceBase, sourceItem.uniqueName)) {
                    rule.uniqueItem = slug;
                    break;
                }
            markProfileChanged();
        }
        const auto permitted = catalog.availableSkills(rule);
        for (const auto& skill : sourceSkills) {
            if (!permitted.contains(catalog.canonicalSkill(skill.id)))
                continue;
            inlineIcon(catalog.skillSprite(skill.id), ImGui::GetTextLineHeight());
            ImGui::PushID(skill.id.c_str());
            if (!skill.id.empty() && ImGui::Selectable(skillName(skill.id).c_str())) {
                rule.grantedSkill = skill.id;
                rule.minGrantedSkillLevel = 0;
                markProfileChanged();
            }
            ImGui::PopID();
        }
        ImGui::SeparatorText(tr("Exact modifiers · raw values", "Точные моды · значения Fixer"));
        std::set<std::string> listed;
        for (const auto i : sourceRollOrder) {
            const auto& roll = sourceItem.rolls[i];
            const auto key = exactKey(roll);
            if (key.empty() || !listed.insert(key).second)
                continue;
            const bool exists = std::any_of(rule.conditions.begin(), rule.conditions.end(),
                                            [&](const Condition& c) { return c.mod == key; });
            char values[64];
            std::snprintf(values, sizeof(values), "  ·  %.7g / %.7g", roll.values[0], roll.values[1]);
            auto label = key.substr(6) + values;
            if (!roll.affix.empty())
                label = roll.affix + "  ·  " + label;
            const auto* known = identifyRoll(catalog, sourceBase, sourceItem, roll);
            if (known) {
                inlineIcon(known->sprite, ImGui::GetTextLineHeight());
                label = known->text[ru] + "  ·  " + label;
            }
            else {
                label = tr("Unrecognized  ·  ", "Не распознан  ·  ") + label;
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{1.f, .72f, .34f, 1.f});
            }
            ImGui::PushID(key.c_str());
            bool add = ImGui::Selectable(label.c_str(), exists) && !exists;
            ImGui::PopID();
            if (!known)
                ImGui::PopStyleColor();
            if (add) {
                rule.addRequired(key);
                markProfileChanged();
            }
        }
        ImGui::EndDisabled();
    }
    ImGui::EndPopup();
}
}
