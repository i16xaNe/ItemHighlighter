#include "Highlighter.h"
#include "RuleColor.h"

namespace items {

namespace {

void pruneModifiers(Rule& r, const Category& category) {
    auto before = r.conditions.size();
    std::erase_if(r.conditions, [&](const auto& cond) { return !cond.exact() && !category.mods.contains(cond.mod); });
    for (auto& cond : r.conditions)
        clampTierMinimum(category, cond);
    if (r.conditions.size() != before)
        r.adjustRequiredAfterRemoval();
}

ImVec4 roleInk(ModRole role) {
    const auto text = ImGui::GetStyleColorVec4(ImGuiCol_Text);
    if (role == ModRole::Dangerous)
        return text.y > .5f ? ImVec4{1.f, .55f, .52f, 1.f} : ImVec4{.57f, .08f, .06f, 1.f};
    return text.y > .5f ? ImVec4{1.f, .84f, .51f, 1.f} : ImVec4{.40f, .23f, .02f, 1.f};
}

}

void Highlighter::drawStyle(Rule& rule) {
    auto& style = rule.style;
    bool changed = false;
    auto layer = [&](const char* id, const char* label, bool& enabled, int& transparency) {
        ImGui::PushID(id);
        changed |= ImGui::Checkbox(label, &enabled);
        ImGui::BeginDisabled(!enabled);
        if (ImGui::GetContentRegionAvail().x > ImGui::GetFontSize() * 18.f)
            ImGui::SameLine(ImGui::GetFontSize() * 7.f);
        ImGui::SetNextItemWidth(-1);
        changed |= ImGui::SliderInt("##alpha", &transparency, 0, 100,
                                    tr("Transparency %d%%", "Прозрачность %d%%"), ImGuiSliderFlags_AlwaysClamp);
        ImGui::EndDisabled();
        ImGui::PopID();
    };
    layer("fill", tr("Fill", "Заливка"), style.fill, style.fillTransparency);
    layer("border", tr("Border", "Рамка"), style.border, style.borderTransparency);
    if (style.border) {
        ImGui::SetNextItemWidth(-1);
        changed |= ImGui::SliderFloat("##width", &style.borderWidth, 0.f, 10.f,
                                      tr("Border width %.1f px", "Толщина рамки %.1f пкс"),
                                      ImGuiSliderFlags_AlwaysClamp);
    }
    const char* labels[] = {tr("Main", "Основной"), tr("Additional", "Дополнительный"),
                            tr("Danger", "Опасность")};
    int* colors[] = {&rule.color, &rule.additionalColor, &rule.dangerColor};
    const int count = rule.category == "Waystones" ? 3 : 2;
    const int columns = ImGui::GetContentRegionAvail().x > count * ImGui::GetFontSize() * 10.f ? count : 1;
    if (ImGui::BeginTable("ruleColors", columns, ImGuiTableFlags_SizingStretchSame)) {
        for (int i = 0; i < count; ++i) {
            ImGui::TableNextColumn();
            ImGui::PushID(i);
            ImGui::TextWrapped("%s", labels[i]);
            changed |= ruleColorPicker(*colors[i], ru);
            if (!style.visible()) {
                ImGui::PopID();
                continue;
            }
            const auto start = ImGui::GetCursorScreenPos();
            const ImVec2 size{ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight()};
            ImGui::Dummy(size);
            drawHighlight(*ImGui::GetWindowDrawList(), start, {start.x + size.x, start.y + size.y},
                          *colors[i], style);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (!style.visible())
        PluginUi::Hint(tr("This rule is invisible and skipped.", "Подсветка скрыта. Правило пропускается."));
    if (changed)
        markProfileChanged();
}

void Highlighter::drawRuleEditor() {
    PluginUi::BeginCard("editorCard");
    const char* heading = tr("Item rule", "Правило предмета");
    auto& rules = profile().rules;
    if (rules.empty()) {
        PluginUi::Heading(nullptr, heading);
        PluginUi::Hint(
            tr("Add a rule to choose an item type.", "Добавьте правило, чтобы выбрать тип предмета."));
        PluginUi::EndCard();
        return;
    }
    auto& r = rules.at(ruleIndex);
    ImGui::PushID(settings.active);
    ImGui::PushID(ruleIndex);
    const auto type = typeName(r.category);
    const auto& title = r.name.empty() ? type : r.name;
    const auto side = ImGui::GetFrameHeight();
    drawRuleImages(r, side);
    ImGui::SameLine();
    const float width = std::max(1.f, std::min(ImGui::CalcTextSize(title.c_str()).x + 2.f,
                          ImGui::GetContentRegionAvail().x));
    const auto pos = ImGui::GetCursorScreenPos();
    ImGui::Dummy({width, side});
    ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), {pos.x, pos.y + ImGui::GetStyle().FramePadding.y},
                              {pos.x + width, pos.y + side}, pos.x + width, title.c_str(), nullptr, nullptr);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", title.c_str());
    if (const auto* group = profile().findRuleGroup(r.groupId); !r.enabled || (group && !group->enabled))
        ImGui::TextDisabled("%s", tr("Paused", "На паузе"));
    else if (!r.style.visible())
        ImGui::TextDisabled("%s", tr("Highlight hidden", "Подсветка скрыта"));
    else
        ImGui::TextDisabled(tr("%s   /   Required %d   /   Extra %d", "%s   /   Обязательных %d   /   Доп. %d"),
                            type.c_str(), r.minRequired, r.minAdditional);
    bool inspectItem = false;
    ImGui::Spacing();
    const bool tabs = ImGui::BeginTabBar("ruleTabs");
    if (tabs) {
        if (ImGui::BeginTabItem(tr("  Item  ###item", "  Предмет  ###item"))) {
            drawRuleConditions(r);
            drawRuleGroupPicker(r);
            ImGui::EndTabItem();
        }
        const bool modsTab = ImGui::BeginTabItem(tr("  Modifiers  ###mods", "  Моды  ###mods"));
        inspectItem = ImGui::IsItemClicked(ImGuiMouseButton_Right);
        PluginUi::Tip(tr("Right-click to inspect an item and select modifiers.",
                         "ПКМ по вкладке, чтобы проверить предмет и выбрать моды."));
        if (modsTab) {
            if (auto cat = catalog.categories.find(r.category); cat != catalog.categories.end())
                drawMods(r, cat->second);
            else
                PluginUi::Hint(tr("Choose an item type first.", "Сначала выберите тип предмета."));
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(tr("  Highlight  ###style", "  Подсветка  ###style"))) {
            drawStyle(r);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    drawItemSource(r, inspectItem);
    ImGui::PopID();
    ImGui::PopID();
    PluginUi::EndCard();
}

void Highlighter::drawRuleGroupPicker(Rule& rule) {
    auto& current = profile();
    if (current.ruleGroups.empty())
        return;
    const char* label = tr("Group", "Группа");
    const char* ungrouped = tr("Ungrouped", "Без группы");
    const auto* group = current.findRuleGroup(rule.groupId);
    std::string preview = group ? group->name : ungrouped;
    if (group && !group->enabled)
        preview += tr(" (off)", " (выкл.)");
    PluginUi::LabelColumn column({label, tr("Minimum additional", "Минимум дополнительных"),
                                  tr("Min. free prefixes", "Свободных префиксов от")});
    column.RowNoWidth(label);
    ImGui::SetNextItemWidth(-1.f);
    if (!ImGui::BeginCombo("##ruleGroup", preview.c_str()))
        return;

    auto option = [&](int id, const char* name) {
        ImGui::PushID(id);
        const bool selected = rule.groupId == id;
        const bool picked = ImGui::Selectable(name, selected) && !selected;
        if (selected)
            ImGui::SetItemDefaultFocus();
        ImGui::PopID();
        return picked;
    };
    int pickedGroupId = rule.groupId;
    if (option(0, ungrouped))
        pickedGroupId = 0;
    for (auto& choice : current.ruleGroups) {
        if (option(choice.id, choice.name.c_str())) {
            pickedGroupId = choice.id;
            choice.collapsed = false;
        }
    }
    ImGui::EndCombo();
    if (pickedGroupId != rule.groupId) {
        rule.groupId = pickedGroupId;
        revealRuleInList = true;
        markProfileChanged();
    }
}

void Highlighter::drawRuleConditions(Rule& r) {
    PluginUi::LabelColumn col(
        {tr("Item type", "Тип предмета"), tr("Base types", "Базы предмета"),
         tr("Unique item", "Уникальный предмет"), tr("Character level", "Уровень персонажа"),
         tr("Item level from", "Уровень предмета от"), tr("Item rarity", "Редкость предмета"),
         tr("Corrupted item", "Предмет осквернён"), tr("Granted skill", "Даруемое умение"),
         tr("Granted skill level from", "Уровень умения от"), tr("Minimum required", "Минимум обязательных"),
         tr("Minimum additional", "Минимум дополнительных"),
         r.category == "Waystones" ? tr("Minimum dangerous", "Минимум опасных") : "",
         tr("Min. free prefixes", "Свободных префиксов от"),
         tr("Min. free suffixes", "Свободных суффиксов от")});
    col.RowNoWidth(tr("Item type", "Тип предмета"));
    ImGui::SetNextItemWidth(-1.f);
    auto types = [&] {
        std::vector<Choice> choices;
        for (const auto& [key, category] : catalog.categories)
            if (key != anyType)
                choices.push_back({key, typeName(key), category.ru, catalog.typeSprites.at(key)});
        choices.insert(choices.begin(), Choice{anyType, typeName(anyType), {}, catalog.typeSprites.at(anyType)});
        return choices;
    };
    auto oldType = r.category;
    if (select("##type", typeName(r.category), r.category, types) &&
        oldType != r.category) {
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
        }
        std::erase_if(r.bases, [&](const auto& path) { return !next.bases.contains(path); });
        pruneModifiers(r, catalog.modifiersFor(r, next));
        r.normalizeModifiers();
        markProfileChanged();
    }
    auto cat = catalog.categories.find(r.category);
    if (cat != catalog.categories.end()) {
        auto& c = cat->second;
        col.RowNoWidth(r.category == "Waystones" ? tr("Tier", "Тир") : tr("Base types", "Базы предмета"));
        ImGui::SetNextItemWidth(-1.f);
        chooseBases(r, c);
        int rarity = r.rarity + 1;
        col.RowNoWidth(tr("Item rarity", "Редкость предмета"));
        ImGui::SetNextItemWidth(-1.f);
        if (PluginUi::Combo("##rarity", rarity,
                            {tr("Any", "Любая"), tr("Normal", "Обычная"), tr("Magic", "Магическая"),
                             tr("Rare", "Редкая"), tr("Unique", "Уникальная")})) {
            r.rarity = rarity - 1;
            if (!r.isUnique())
                r.uniqueItem.clear();
            markProfileChanged();
        }
        if (r.isUnique()) {
            col.RowNoWidth(tr("Unique item", "Уникальный предмет"));
            const auto* current = catalog.selectedUnique(r);
            if (current)
                inlineIcon(current->sprite, ImGui::GetFrameHeight());
            ImGui::SetNextItemWidth(-1.f);
            std::string preview = current ? current->name[ru] : r.uniqueItem;
            if (preview.empty())
                preview = tr("Any", "Любой");
            if (select("##unique", preview, r.uniqueItem, [&] {
                    std::vector<Choice> choices{{"", tr("Any", "Любой")}};
                    for (const auto& [key, item] : catalog.uniques)
                        if (catalog.offersUnique(item, r))
                            choices.push_back({key, item.name[ru], item.name[!ru], item.sprite, false, &item});
                    return choices;
                }))
                markProfileChanged();
            if (auto* chosen = catalog.selectedUnique(r)) {
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                    drawUniqueDetails(*chosen);
                if (!catalog.offersUnique(*chosen, r))
                    PluginUi::Hint(tr("Change the base for this unique.", "Для этого уникального предмета нужна другая база."));
                else if (chosen->partial)
                    PluginUi::Hint(tr("Partial data. Check actual rolls on the item.", "Данные неполные. Сверьте моды на предмете."));
            }
        }
        col.RowNoWidth(tr("Corrupted item", "Предмет осквернён"));
        ImGui::SetNextItemWidth(-1.f);
        int corruption = static_cast<int>(r.corruption);
        if (PluginUi::Combo("##corruption", corruption,
                            {tr("Any", "Любой"), tr("Yes", "Да"), tr("No", "Нет")})) {
            r.corruption = static_cast<Corruption>(corruption);
            markProfileChanged();
        }
        if (!selectedRuleHasSkills.has_value())
            selectedRuleHasSkills = !catalog.availableSkills(r).empty();
        const bool hasSkills = *selectedRuleHasSkills;
        const bool extraFilters = !r.grantedSkill.empty() || (r.usesLevelFilters() &&
            (r.minItemLevel || r.level > 1 || r.maxLevel < 100)) ||
            (!r.isUnique() && (r.minFreePrefixes || r.minFreeSuffixes));
        const auto more = extraFilters
            ? tr("More filters (active)###more", "Дополнительные фильтры (активны)###more")
            : hasSkills ? tr("Granted skills and filters###more", "Даруемые умения и фильтры###more")
                        : tr("Additional filters###more", "Дополнительные фильтры###more");
        if ((hasSkills || !r.isUnique()) &&
            ImGui::CollapsingHeader(more, extraFilters ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
            if (hasSkills) {
                col.RowNoWidth(tr("Granted skill", "Даруемое умение"));
                inlineIcon(catalog.skillSprite(r.grantedSkill), ImGui::GetFrameHeight());
                ImGui::SetNextItemWidth(-1.f);
                const bool skillsSupported = ctx()->Inventory.HasGrantedSkills();
                if (select("##grantedSkill", skillName(r.grantedSkill), r.grantedSkill,
                           [&] { return skillChoices(r); })) {
                    if (r.grantedSkill.empty())
                        r.minGrantedSkillLevel = 0;
                    markProfileChanged();
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip(
                        "%s", skillsSupported
                                  ? tr("The skill the item itself grants, such as a skill granted by an amulet.",
                                       "Умение, которое даёт сам предмет, например амулет.")
                                  : tr("Granted skill filters require Fixer 395 or newer.",
                                       "Для фильтра по умениям нужен Fixer 395 или новее."));
                if (!skillsSupported && !r.grantedSkill.empty())
                    PluginUi::Hint(tr("Fixer 395 or newer is required for this rule to match.",
                                      "Это правило сработает в Fixer 395 или новее."));
                if (!r.grantedSkill.empty() &&
                    PluginUi::SliderIntRow(
                        col, tr("Granted skill level from", "Уровень умения от"), "##skillLevel",
                        &r.minGrantedSkillLevel, 0, Rule::skillLevelCap,
                        r.minGrantedSkillLevel ? "%d" : tr("0 · Any", "0 · Любой"),
                        tr("Minimum base level of the skill granted by the item. 0 ignores level.",
                           "Минимальный базовый уровень умения на предмете. При 0 уровень не проверяется.")))
                    markProfileChanged();
            }
            if (r.usesLevelFilters()) {
                if (PluginUi::SliderIntRow(
                        col, tr("Item level from", "Уровень предмета от"), "##minItemLevel", &r.minItemLevel, 0,
                        Rule::itemLevelCap, r.minItemLevel ? "%d" : tr("0 · Any", "0 · Любой"),
                        tr("Minimum item level (ilvl). Set to 0 to ignore item level.",
                           "Минимальный ilvl включительно. При 0 уровень предмета не проверяется.")))
                    markProfileChanged();
                col.RowNoWidth(tr("Character level", "Уровень персонажа"));
                ImGui::SetNextItemWidth(-1.f);
                if (ImGui::DragIntRange2("##levels", &r.level, &r.maxLevel, 1, 1, 100, tr("From %d", "От %d"),
                                         tr("To %d", "До %d"), ImGuiSliderFlags_AlwaysClamp))
                    markProfileChanged();
            }
            if (!r.isUnique()) {
                const char* zeroFree = tr("%d · Any", "%d · Без проверки");
                if (PluginUi::SliderIntRow(
                        col, tr("Min. free prefixes", "Свободных префиксов от"), "##minFreePrefixes",
                        &r.minFreePrefixes, 0, Rule::maxFreePerSide, r.minFreePrefixes ? "%d" : zeroFree,
                        tr("0 ignores free prefix slots. 1–3 requires at least that many free prefixes.",
                           "При 0 свободные префиксы не проверяются. При 1–3 нужно хотя бы столько свободных "
                           "префиксов.")))
                    markProfileChanged();
                if (PluginUi::SliderIntRow(
                        col, tr("Min. free suffixes", "Свободных суффиксов от"), "##minFreeSuffixes",
                        &r.minFreeSuffixes, 0, Rule::maxFreePerSide, r.minFreeSuffixes ? "%d" : zeroFree,
                        tr("0 ignores free suffix slots. 1–3 requires at least that many free suffixes.",
                           "При 0 свободные суффиксы не проверяются. При 1–3 нужно хотя бы столько свободных "
                           "суффиксов.")))
                    markProfileChanged();
            }
        }
    } else {
        PluginUi::Hint(tr("Choose an available item type.", "Выберите доступный тип предмета."));
    }
}

void Highlighter::drawMods(Rule& r, const Category& c) {
    PluginUi::LabelColumn col({tr("Minimum required", "Минимум обязательных"),
                               tr("Minimum additional", "Минимум дополнительных"),
                               tr("Minimum dangerous", "Минимум опасных")});
    if (PluginUi::SliderIntRow(
            col, tr("Minimum required", "Минимум обязательных"), "##minRequired", &r.minRequired, 0,
            Rule::maxMods, "%d",
            tr("Matches needed for the main colour. At 0, only the other filters apply.",
               "Столько обязательных модов нужно для основного цвета. При 0 достаточно остальных "
               "фильтров."))) {
        r.clampMinima();
        markProfileChanged();
    }
    int additionalMax = Rule::maxMods - r.minRequired;
    ImGui::BeginDisabled(additionalMax == 0);
    if (PluginUi::SliderIntRow(col, tr("Minimum additional", "Минимум дополнительных"), "##minAdditional",
                               &r.minAdditional, 0, additionalMax, "%d",
                               tr("Matches needed for the second colour. 0 disables it. The two "
                                  "thresholds can total up to 6.",
                                  "Столько дополнительных модов нужно для второго цвета. 0 отключает "
                                  "этот цвет. Сумма двух минимумов — до 6.")))
        markProfileChanged();
    ImGui::EndDisabled();
    if (r.category == "Waystones" &&
        PluginUi::SliderIntRow(col, tr("Minimum dangerous", "Минимум опасных"), "##minDangerous",
                               &r.minDangerous, 0, Rule::maxMods,
                               r.minDangerous ? "%d" : tr("0 · Off", "0 · Выкл."),
                               tr("Dangerous mods on the selected waystone tiers take priority over all "
                                  "normal highlights. 0 disables the warning.",
                                  "На выбранных тирах опасные моды имеют приоритет над обычной "
                                  "подсветкой всех правил. При 0 предупреждение выключено.")))
        markProfileChanged();
    const auto& mods = catalog.modifiersFor(r, c);
    if (!r.bases.empty() && !r.conditions.empty()) {
        auto available = catalog.availablePoolMods(r);
        for (const auto& cond : r.conditions) {
            if (!cond.enabled || cond.exact() || !mods.mods.contains(cond.mod))
                continue;
            auto family = mods.alternatives.find(cond.mod);
            auto& key = family == mods.alternatives.end() ? cond.mod : family->second.front();
            if (mods.mods.at(cond.mod).generation != 3 && !available.contains(key))
                ImGui::TextWrapped(tr("Unavailable on these bases: %s", "Нет на выбранных базах: %s"),
                                   mods.mods.at(cond.mod).text[ru].c_str());
        }
    }
    if (!r.conditions.empty() || r.minRequired) {
        const int possible = possibleRequired(r, mods);
        if (r.minRequired > possible) {
            ImGui::PushStyleColor(ImGuiCol_Text, roleInk(ModRole::Dangerous));
            ImGui::TextWrapped(tr("No matches possible. Required: %d, available: %d.",
                                  "Правило не сработает. Нужно совпадений: %d, доступно: %d."),
                               r.minRequired, possible);
            ImGui::PopStyleColor();
        } else if (r.category == "Tablet" && !r.isUnique() && possible) {
            if (!r.minRequired)
                PluginUi::Hint(tr("At zero, required mods do not filter tablets.",
                                  "При нуле обязательные моды не влияют на отбор плиток."));
            else
                ImGui::TextDisabled(tr("Required matches: %d. A rare tablet has up to two suffixes.",
                                       "Нужно совпадений: %d. У редкой плитки до двух суффиксов."),
                                    r.minRequired);
        }
    }
    if (r.category != "Tablet" && !r.minRequired && possibleRequired(r, mods))
        PluginUi::Hint(tr("At zero, required modifiers do not filter items.",
                          "При нуле обязательные моды не влияют на отбор."));
    if (mods.mods.empty())
        PluginUi::Hint(tr("Choose modifiers from an item of this type.",
                          "Моды этого типа можно выбрать с видимого предмета."));
    else if (catalog.selectedUnique(r))
        drawModifierGroup(r, mods, 3);
    else {
        drawModifierGroup(r, mods, 1);
        drawModifierGroup(r, mods, 2);
    }
    if (mods.hasImplicits)
        drawModifierGroup(r, mods, implicitGroup);
    if (std::any_of(r.conditions.begin(), r.conditions.end(), [](const Condition& c) { return c.exact(); }))
        drawModifierGroup(r, mods, 5);
    if (std::any_of(r.conditions.begin(), r.conditions.end(),
                    [&](const Condition& cond) { return !cond.exact() && !mods.mods.contains(cond.mod); })) {
        PluginUi::Hint(tr("Replace unavailable conditions using a visible item.",
                          "Замените недоступные условия модами с видимого предмета."));
        drawModifierGroup(r, mods, 0);
    }
}

void Highlighter::drawModifierGroup(Rule& r, const Category& category, int side) {
    ImGui::PushID(side);
    PluginUi::Heading(
        nullptr,
        side == 1               ? tr("Prefixes", "Префиксы")
        : side == 2             ? tr("Suffixes", "Суффиксы")
        : side == 3 ? tr("Unique modifiers", "Уникальные моды")
        : side == implicitGroup ? tr("Implicits", "Собственные свойства")
        : side == 5 ? tr("From Fixer", "С предмета")
                    : tr("Unavailable mods", "Недоступные моды"),
        side == 5 ? tr("Exact modifier ID and raw values from Fixer.", "Точный ID мода и исходные значения Fixer.")
                  : (side == 1 || side == 2) ? tr("T3 includes T1, T2 and T3.", "При T3 подходят T1, T2 и T3.") : nullptr);
    auto inGroup = [&](const Condition& cond) {
        if (cond.exact())
            return side == 5;
        auto def = category.mods.find(cond.mod);
        return (def == category.mods.end() ? 0 : def->second.generation) == side;
    };
    int count = static_cast<int>(std::count_if(r.conditions.begin(), r.conditions.end(), inGroup));
    int remove = -1;
    const bool showTier = side == 1 || side == 2;
    const bool showMinimum =
        std::any_of(r.conditions.begin(), r.conditions.end(), [&](const Condition& cond) {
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
    const float tierWidth =
        std::max(ImGui::CalcTextSize(tierLabel).x,
                 ImGui::CalcTextSize(tr("Any", "Любой")).x + button + 2 * style.FramePadding.x);
    const char* minimumLabel = tr("Value from", "Значение от");
    const float minimumWidth = std::max(8.f * em, ImGui::CalcTextSize(minimumLabel).x);
    const int columns = 3 + int(showTier) + int(showMinimum);
    const bool compact = ImGui::GetContentRegionAvail().x <
                         14 * em + roleWidth + button + (showTier ? tierWidth : 0.f) +
                             (showMinimum ? minimumWidth : 0.f) + columns * 2 * style.CellPadding.x;
    if (count && ImGui::BeginTable("mods", columns - int(compact),
                                   ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
        ImGui::TableSetupColumn(compact ? tr("Mod / Role", "Мод / Роль") : tr("Mod", "Мод"),
                                ImGuiTableColumnFlags_WidthStretch, 2.4f);
        if (!compact)
            ImGui::TableSetupColumn(tr("Role", "Роль"), ImGuiTableColumnFlags_WidthFixed, roleWidth);
        if (showTier)
            ImGui::TableSetupColumn(tierLabel, ImGuiTableColumnFlags_WidthFixed, tierWidth);
        if (showMinimum)
            ImGui::TableSetupColumn(
                minimumLabel, compact ? ImGuiTableColumnFlags_WidthStretch : ImGuiTableColumnFlags_WidthFixed,
                compact ? 1.f : minimumWidth);
        ImGui::TableSetupColumn("##remove", ImGuiTableColumnFlags_WidthFixed, PluginUi::ButtonWidth(tr("Del", "Убрать")));
        ImGui::TableHeadersRow();
        // Sort the displayed indices only, preserving condition identities and saved order.
        std::vector<int> order;
        for (int i = 0; i < static_cast<int>(r.conditions.size()); ++i)
            if (inGroup(r.conditions[i]))
                order.push_back(i);
        std::stable_partition(order.begin(), order.end(), [&](int i) {
            const auto& cond = r.conditions[i];
            if (auto def = category.mods.find(cond.mod); def != category.mods.end())
                return !def->second.desecrated;
            if (cond.exact()) {
                const auto& all = catalog.categories.at(anyType);
                return !all.isDesecratedKey(cond.mod);
            }
            return true;
        });
        for (int i : order) {
            auto& cond = r.conditions[i];
            auto def = category.mods.find(cond.mod);
            auto rollChanged = [&] {
                clampTierMinimum(category, cond);
                markProfileChanged();
            };
            ImGui::PushID(i);
            ImGui::TableNextColumn();
            if (ImGui::Checkbox("##enabledMod", &cond.enabled))
                markProfileChanged();
            const bool emphasized = cond.enabled && cond.role != ModRole::Additional;
            if (emphasized)
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, cond.role == ModRole::Dangerous
                                                                      ? IM_COL32(218, 60, 53, 48)
                                                                      : IM_COL32(216, 156, 50, 35));
            ImGui::SameLine();
            if (emphasized)
                ImGui::PushStyleColor(ImGuiCol_Text, roleInk(cond.role));
            if (def != category.mods.end())
                inlineIcon(def->second.sprite, ImGui::GetTextLineHeight());
            else if (cond.exact() && catalog.categories.at(anyType).isDesecratedKey(cond.mod))
                inlineIcon(catalog.mechanics.at("abyss"), ImGui::GetTextLineHeight());
            const char* label = def == category.mods.end() ? cond.mod.c_str() : def->second.text[ru].c_str();
            ImGui::TextWrapped("%s", cond.exact() ? label + 6 : label);
            if (emphasized)
                ImGui::PopStyleColor();
            if (!compact)
                ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(compact ? std::min(roleWidth, ImGui::GetContentRegionAvail().x) : -1.f);
            int role = static_cast<int>(cond.role);
            if (PluginUi::Combo("##role", role, roles, r.category == "Waystones" ? 3 : 2)) {
                const auto before = cond.role;
                cond.role = static_cast<ModRole>(role);
                if (cond.role == ModRole::Required && r.conditions.size() == 1 && !r.minRequired) {
                    r.minRequired = 1;
                    r.clampMinima();
                }
                if (before == ModRole::Required && cond.enabled && cond.role != before)
                    r.adjustRequiredAfterRemoval();
                markProfileChanged();
            }
            if (showTier) {
                ImGui::TableNextColumn();
                ImGui::SetNextItemWidth(-1);
            }
            std::string tier = cond.tier ? "T" + std::to_string(cond.tier) : tr("Any", "Любой");
            if (showTier && ImGui::BeginCombo("##tier", tier.c_str())) {
                if (ImGui::Selectable(tr("Any", "Любой"), !cond.tier)) {
                    cond.tier = 0;
                    markProfileChanged();
                }
                if (def != category.mods.end())
                    for (int t : def->second.tiers) {
                        if (ImGui::Selectable(("T" + std::to_string(t)).c_str(), t == cond.tier)) {
                            cond.tier = t;
                            rollChanged();
                        }
                        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
                            const auto first = tierRollRange(category, cond.mod, t, 0);
                            const auto second = tierRollRange(category, cond.mod, t, 1);
                            if (first && second)
                                ImGui::SetTooltip(tr("First value  %.7g–%.7g\nSecond value  %.7g–%.7g",
                                                     "Первое значение  %.7g–%.7g\nВторое значение  %.7g–%.7g"),
                                                  (*first)[0], (*first)[1], (*second)[0], (*second)[1]);
                            else if (first)
                                ImGui::SetTooltip("%.7g–%.7g", (*first)[0], (*first)[1]);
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
                        if (const auto range = tierRollRange(category, cond.mod, cond.tier, cond.component))
                            ImGui::SetTooltip("T%d  %.7g–%.7g", cond.tier, (*range)[0], (*range)[1]);
                    if (cond.exact() || (def != category.mods.end() && def->second.values > 1)) {
                        ImGui::SetNextItemWidth(-1);
                        if (PluginUi::Combo("##component", cond.component,
                                            {tr("First value", "Первое значение"),
                                             tr("Second value", "Второе значение")}))
                            rollChanged();
                    }
                }
            }
            ImGui::TableNextColumn();
            if (PluginUi::SubtleButton(tr("Del###removeMod", "Убрать###removeMod")))
                remove = i;
            PluginUi::Tip(tr("Remove modifier", "Убрать модификатор"));
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (remove >= 0) {
        r.removeCondition(remove);
        markProfileChanged();
    }
    if (!side || side == 5) {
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
                std::string alternate = def.text[!ru];
                if (def.desecrated)
                    alternate += " Abyss Бездна";
                options.push_back({key, def.text[ru], std::move(alternate), def.sprite, def.desecrated});
            }
        };
        if (side == 3) {
            for (const auto& [key, def] : category.mods)
                addOption(key, def);
            return options;
        }
        for (const auto& key : catalog.availablePoolMods(r))
            if (auto def = category.mods.find(key); def != category.mods.end())
                addOption(key, def->second);
        return options;
    };
    ImGui::SetNextItemWidth(-1.f);
    const char* add = side == 3 ? tr("+ Unique modifier", "+ Уникальный мод")
                    : side == implicitGroup ? tr("+ Implicit", "+ Собственное свойство")
                    : side == 1 ? tr("+ Add prefix", "+ Добавить префикс")
                                : tr("+ Add suffix", "+ Добавить суффикс");
    if (select("##newMod", add, addition, availableMods)) {
        r.addRequired(std::move(addition));
        markProfileChanged();
    }
    ImGui::PopID();
}

}
