#include "Highlighter.h"
#include "RuleColor.h"
#include "ItemIcons.h"

namespace items {

namespace {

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

}

void Highlighter::drawRuleColors(Rule& r, float filterWidth, float paletteY, float available) {
    const int count = r.category == "Waystones" ? 3 : 2;
    const char* labels[] = {tr("Main colour", "Основной цвет"),
                            tr("With additional mods", "С дополнительными модами"),
                            tr("Danger colour", "Цвет опасной карты")};
    int* colors[] = {&r.color, &r.additionalColor, &r.dangerColor};
    float labelWidth = 0.f;
    for (int i = 0; i < count; ++i)
        labelWidth = std::max(labelWidth, ImGui::CalcTextSize(labels[i]).x);
    const auto& style = ImGui::GetStyle();
    const float gap = ImGui::GetFontSize() * 2.f;
    const float controls = ImGui::GetFrameHeight() + ImGui::CalcTextSize("#FFFFFF").x +
                           style.FramePadding.x * 2 + style.ItemSpacing.x * 2;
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
            markProfileChanged();
        ImGui::PopID();
    }
    ImGui::EndGroup();
    if (beside && ImGui::GetCursorPosY() < filtersEnd)
        ImGui::SetCursorPosY(filtersEnd);
}

void Highlighter::drawRuleEditor() {
    PluginUi::BeginCard("editorCard");
    const char* heading = tr("Item rule", "Правило предмета");
    auto& rules = profile().rules;
    if (rules.empty()) {
        PluginUi::Heading(ICON_FA_FILTER, heading);
        PluginUi::Hint(
            tr("Add a rule to choose an item type.", "Добавьте правило, чтобы выбрать тип предмета."));
        PluginUi::EndCard();
        return;
    }
    auto& r = rules.at(ruleIndex);
    PluginUi::Heading(ICON_FA_FILTER, r.name.empty() ? heading : r.name.c_str());
    drawRuleGroupPicker(r);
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
        drawRuleConditions(r);
    if (showRanking) {
        if (auto cat = catalog.categories.find(r.category); cat != catalog.categories.end())
            drawRankingEditor(r, catalog.modifiersFor(r, cat->second));
    }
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
    PluginUi::LabelColumn column({label});
    column.Row(label);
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
        markProfileChanged(true);
    }
}

void Highlighter::drawRuleConditions(Rule& r) {
    float available = ImGui::GetContentRegionAvail().x;
    ImGui::BeginGroup();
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
    if (select("##type", typeName(r.category), r.category, types, typeIcon(r.category)) &&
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
        std::erase_if(r.bases, [&](const auto& path) { return !next.bases.contains(path); });
        if (auto unique = catalog.selectedUnique(r); unique && !catalog.offersUnique(*unique, r))
            r.uniqueItem.clear();
        pruneModifiers(r, catalog.modifiersFor(r, next));
        r.normalizeModifiers();
        markProfileChanged();
    }
    auto cat = catalog.categories.find(r.category);
    if (cat != catalog.categories.end()) {
        auto& c = cat->second;
        col.Row(r.category == "Waystones" ? tr("Tier", "Тир") : tr("Base types", "Базы предмета"));
        chooseBases(r, c);
        if (auto unique = catalog.selectedUnique(r); unique && !catalog.offersUnique(*unique, r)) {
            r.uniqueItem.clear();
            pruneModifiers(r, c);
            markProfileChanged();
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
            markProfileChanged();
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
                        options.push_back({slug, item.name[ru], item.icon, &item});
                sortChoices(options, ru);
                options.insert(options.begin(), Choice{"", any});
                return options;
            };
            if (select("##uniqueItem", label, r.uniqueItem, choices,
                       unique ? unique->icon : "", unique ? unique->sprite : -1)) {
                pruneModifiers(r, catalog.modifiersFor(r, c));
                markProfileChanged();
            }
        }
        col.Row(tr("Corrupted item", "Предмет осквернён"));
        int corruption = static_cast<int>(r.corruption);
        if (PluginUi::Combo("##corruption", corruption,
                            {tr("Any", "Любой"), tr("Yes", "Да"), tr("No", "Нет")})) {
            r.corruption = static_cast<Corruption>(corruption);
            markProfileChanged();
        }
        col.Row(tr("Granted skill", "Даруемое умение"));
        const bool skillsSupported = ctx()->Inventory.HasGrantedSkills();
        const int skillSprite = catalog.skillSprite(r.grantedSkill);
        if (select(
                "##grantedSkill", skillName(r.grantedSkill), r.grantedSkill,
                [&] { return skillChoices(r, c); },
                skillSprite >= 0                                 ? skillAtlas
                : catalog.grantedSkills.contains(r.grantedSkill) ? "GearSkillLevel"
                                                                 : "",
                skillSprite)) {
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
        if (r.usesLevelFilters()) {
            if (PluginUi::SliderIntRow(
                    col, tr("Item level from", "Уровень предмета от"), "##minItemLevel", &r.minItemLevel, 0,
                    Rule::itemLevelCap, r.minItemLevel ? "%d" : tr("0 · Any", "0 · Любой"),
                    tr("Minimum item level (ilvl). Set to 0 to ignore item level.",
                       "Минимальный ilvl включительно. При 0 уровень предмета не проверяется.")))
                markProfileChanged();
            col.Row(tr("Character level", "Уровень персонажа"));
            if (ImGui::DragIntRange2("##levels", &r.level, &r.maxLevel, 1, 1, 100, tr("From %d", "От %d"),
                                     tr("To %d", "До %d"), ImGuiSliderFlags_AlwaysClamp))
                markProfileChanged();
        }
        const float paletteY = ImGui::GetCursorPosY();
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
        ImGui::EndGroup();
        float filterWidth = ImGui::GetItemRectSize().x;
        ImGui::PushID(settings.active);
        ImGui::PushID(ruleIndex);
        drawRuleColors(r, filterWidth, paletteY, available);
        ImGui::PopID();
        ImGui::PopID();
        const auto& mods = catalog.modifiersFor(r, c);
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
        if (auto unique = catalog.selectedUnique(r)) {
            drawModifierGroup(r, mods, 3);
            if (unique->partial)
                PluginUi::Hint(tr("Some modifiers are shown only in the tooltip and cannot be filtered.",
                                  "Часть свойств видна только в подсказке. Фильтр по ним недоступен."));
            if (mods.mods.empty())
                PluginUi::Hint(tr("No verified modifiers for this unique. You can filter by its name.",
                                  "Для этого предмета нет подтверждённых модов. Доступен фильтр по имени."));
        } else {
            drawModifierGroup(r, mods, 1);
            drawModifierGroup(r, mods, 2);
        }
        if (mods.hasImplicits)
            drawModifierGroup(r, mods, implicitGroup);
        if (std::any_of(r.conditions.begin(), r.conditions.end(),
                        [&](const Condition& cond) { return !mods.mods.contains(cond.mod); }))
            drawModifierGroup(r, mods, 0);
    } else
        ImGui::EndGroup();
}

void Highlighter::drawModifierGroup(Rule& r, const Category& category, int side) {
    ImGui::PushID(side);
    PluginUi::Heading(
        nullptr,
        side == 1               ? tr("Prefixes", "Префиксы")
        : side == 2             ? tr("Suffixes", "Суффиксы")
        : side == implicitGroup ? tr("Implicit modifiers", "Собственные модификаторы")
        : side == 3             ? tr("Unique modifiers", "Уникальные модификаторы")
                                : tr("Unavailable mods", "Недоступные моды"),
        side == implicitGroup
            ? tr("The Vaal Orb marks corruption implicits.", "Сфера ваал отмечает осквернённые имплиситы.")
        : side == 3 ? tr("Each enabled mod counts once towards its role when its value matches.",
                         "Каждый включённый мод учитывается один раз в своей роли, если подходит значение.")
                    : tr("The selected tier or better counts. T3 includes T1, T2 and T3. The minimum value "
                         "also applies.",
                         "Подходит выбранный тир или лучше. При T3 засчитываются T1, T2 и T3. Минимальное "
                         "значение тоже учитывается."));
    auto inGroup = [&](const Condition& cond) {
        auto def = category.mods.find(cond.mod);
        return (def == category.mods.end() ? 0 : def->second.generation) == side;
    };
    int count = static_cast<int>(std::count_if(r.conditions.begin(), r.conditions.end(), inGroup));
    int remove = -1;
    const bool showTier = side != 3 && side != implicitGroup;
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
    const char* minimumLabel = tr("Minimum value", "Минимальное значение");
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
        ImGui::TableSetupColumn("##remove", ImGuiTableColumnFlags_WidthFixed, button);
        ImGui::TableHeadersRow();
        for (int i = 0; i < static_cast<int>(r.conditions.size()); ++i) {
            auto& cond = r.conditions[i];
            if (!inGroup(cond))
                continue;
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
            if (def != category.mods.end())
                drawInlineModIcon(def->second.icon);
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
                    if (def != category.mods.end() && def->second.values > 1) {
                        ImGui::SetNextItemWidth(-1);
                        if (PluginUi::Combo("##component", cond.component,
                                            {tr("First value", "Первое значение"),
                                             tr("Second value", "Второе значение")}))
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
        markProfileChanged();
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
    const char* add = side == 3               ? tr("+ Add unique modifier", "+ Добавить уникальный мод")
                      : side == implicitGroup ? tr("+ Add implicit modifier", "+ Добавить собственный мод")
                      : side == 1             ? tr("+ Add prefix", "+ Добавить префикс")
                                              : tr("+ Add suffix", "+ Добавить суффикс");
    if (select("##newMod", add, addition, availableMods)) {
        if ((r.category == anyType || r.category == "Tablet" || side == 3) && r.conditions.empty() && !r.minRequired) {
            r.minRequired = 1;
            r.clampMinima();
        }
        r.conditions.push_back(Condition{addition});
        markProfileChanged();
    }
    ImGui::PopID();
}

void Highlighter::drawItemPreview() {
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
        drawInlineModIcon(sprite >= 0 ? skillAtlas : "GearSkillLevel", sprite);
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
                                        : side == implicitGroup
                                            ? tr("Implicit modifiers", "Собственные модификаторы")
                                        : side == 3 ? tr("Unique modifiers", "Уникальные модификаторы")
                                                    : tr("Unavailable mods", "Недоступные моды");
                    ImGui::TextUnformatted(group);
                    heading = true;
                }
                std::string line = mod == c.mods.end() ? cond.mod : mod->second.text[ru];
                switch (cond.role) {
                case ModRole::Required:
                    line = tr("Required · ", "Обязательный · ") + line;
                    break;
                case ModRole::Additional:
                    line += tr(" · additional", " · дополнительный");
                    break;
                case ModRole::Dangerous:
                    line = tr("Dangerous · ", "Опасный · ") + line;
                    break;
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
                    drawInlineModIcon(mod->second.icon);
                const bool styled = !cond.enabled || cond.role != ModRole::Additional;
                if (styled)
                    ImGui::PushStyleColor(ImGuiCol_Text,
                                          cond.enabled ? roleInk(cond.role)
                                                       : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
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

}
