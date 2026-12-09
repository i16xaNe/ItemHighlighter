#include "Highlighter.h"
#include "ItemIcons.h"
#include "RuleColor.h"
#include <limits>

namespace items {
namespace {
enum class ModFamily { AttackDamage, Resistance, Attribute };

struct MemberLabel {
    const char* text;
    const char* en;
    const char* ru;
    ModFamily family;
};

constexpr MemberLabel memberLabels[] = {
    {"Adds # to # Cold damage to Attacks", "Cold damage to attacks", "Урон холодом к атакам",
     ModFamily::AttackDamage},
    {"Adds # to # Fire damage to Attacks", "Fire damage to attacks", "Урон огнём к атакам",
     ModFamily::AttackDamage},
    {"Adds # to # Lightning damage to Attacks", "Lightning damage to attacks", "Урон молнией к атакам",
     ModFamily::AttackDamage},
    {"Adds # to # Physical Damage to Attacks", "Physical damage to attacks", "Физический урон к атакам",
     ModFamily::AttackDamage},
    {"#% to Chaos Resistance", "Chaos resistance", "Сопротивление хаосу", ModFamily::Resistance},
    {"#% to Cold Resistance", "Cold resistance", "Сопротивление холоду", ModFamily::Resistance},
    {"#% to Fire Resistance", "Fire resistance", "Сопротивление огню", ModFamily::Resistance},
    {"#% to Lightning Resistance", "Lightning resistance", "Сопротивление молнии", ModFamily::Resistance},
    {"# to Strength", "Strength", "Сила", ModFamily::Attribute},
    {"# to Dexterity", "Dexterity", "Ловкость", ModFamily::Attribute},
    {"# to Intelligence", "Intelligence", "Интеллект", ModFamily::Attribute},
};

const MemberLabel* memberLabel(const Category& cat, const std::string& id) {
    auto it = cat.mods.find(id);
    if (it != cat.mods.end())
        for (const auto& label : memberLabels)
            if (it->second.text[0] == label.text)
                return &label;
    return nullptr;
}

}

const char* Highlighter::criterionName(const Category& cat, const std::string& key) const {
    auto it = cat.mods.find(key);
    return it == cat.mods.end() ? tr("Unavailable mod", "Мод недоступен") : it->second.text[ru].c_str();
}

const char* Highlighter::rankLabel(const Category& cat, const Criterion& key) const {
    if (!key.group())
        return criterionName(cat, key.mod);
    if (!key.name.empty())
        return key.name.c_str();
    std::optional<ModFamily> family;
    for (const auto& id : key.members) {
        const auto* label = memberLabel(cat, id);
        if (!label || (family && *family != label->family))
            return tr("Mod group", "Группа модов");
        family = label->family;
    }
    if (family == ModFamily::AttackDamage)
        return tr("Added attack damage", "Добавленный урон к атакам");
    if (family == ModFamily::Resistance)
        return tr("Resistances", "Сопротивления");
    if (family == ModFamily::Attribute)
        return tr("Attributes", "Характеристики");
    return tr("Mod group", "Группа модов");
}

void Highlighter::drawGroupMembers(const Category& cat, const Rule& rule, const Criterion& group) {
    const auto& style = ImGui::GetStyle();
    const float indent = ImGui::GetFontSize();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
                        {style.ItemSpacing.x, std::max(2.f, style.ItemSpacing.y * .65f)});
    for (const auto& condition : rule.conditions) {
        if (!group.members.contains(condition.mod))
            continue;
        const char* full = criterionName(cat, condition.mod);
        const auto* shortName = memberLabel(cat, condition.mod);
        std::string line = shortName ? tr(shortName->en, shortName->ru) : full;
        if (!condition.enabled)
            line += tr(" (off)", " (выкл.)");
        auto pos = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddCircleFilled(
            {pos.x + indent * .4f, pos.y + ImGui::GetTextLineHeight() * .5f}, std::max(1.5f, indent * .12f),
            ImGui::GetColorU32(ImGuiCol_TextDisabled));
        ImGui::Indent(indent);
        if (auto mod = cat.mods.find(condition.mod); mod != cat.mods.end())
            drawInlineModIcon(mod->second.icon);
        ImGui::TextWrapped("%s", line.c_str());
        if (shortName)
            PluginUi::Tip(full);
        ImGui::Unindent(indent);
    }
    ImGui::PopStyleVar();
}

void Highlighter::drawGroupPopup(Rule& r, const Category& cat, const std::vector<Choice>& choices,
                                 bool focusName) {
    if (!ImGui::BeginPopup("editRankGroup"))
        return;
    if (editGroupIndex >= 0 && (static_cast<size_t>(editGroupIndex) >= r.criteria.size() ||
                               !r.criteria[editGroupIndex].group())) {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    ImGui::TextUnformatted(tr("Group name", "Название группы"));
    if (focusName)
        ImGui::SetKeyboardFocusHere();
    ImGui::SetNextItemWidth(23 * ImGui::GetFontSize());
    bool enter =
        PluginUi::InputString("##groupName", tr("Mod group", "Группа модов"), groupDraft.name,
                              ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);
    for (const auto& opt : choices) {
        bool selected = groupDraft.members.contains(opt.id);
        ImGui::PushID(opt.id.c_str());
        drawInlineModIcon(opt.icon);
        if (ImGui::Checkbox(opt.label.c_str(), &selected)) {
            if (selected)
                groupDraft.members.insert(opt.id);
            else
                groupDraft.members.erase(opt.id);
        }
        ImGui::PopID();
    }
    for (const auto& condition : r.conditions) {
        if ((condition.enabled && cat.mods.contains(condition.mod)) ||
            !groupDraft.members.contains(condition.mod))
            continue;
        bool keep = true;
        std::string label = criterionName(cat, condition.mod);
        label += tr(" (inactive)", " (выкл.)");
        ImGui::PushID(condition.mod.c_str());
        if (ImGui::Checkbox(label.c_str(), &keep))
            groupDraft.members.erase(condition.mod);
        ImGui::PopID();
    }
    ImGui::BeginDisabled(groupDraft.members.empty());
    if ((ImGui::Button(tr("Save###saveGroup", "Сохранить###saveGroup")) || enter) &&
        !groupDraft.members.empty()) {
        if (editGroupIndex < 0)
            r.criteria.push_back(groupDraft);
        else
            r.criteria.at(editGroupIndex) = groupDraft;
        markProfileChanged();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button(tr("Cancel###cancelGroup", "Отмена###cancelGroup")))
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void Highlighter::drawRankingEditor(Rule& r, const Category& cat) {
    if (PluginUi::Check(tr("Mark the best item with a star", "Отмечать лучший предмет звездой"), "markBest",
                        &r.markBest))
        markProfileChanged();
    PluginUi::Hint(tr("Compare visible items highlighted by this rule.",
                      "Сравниваются видимые предметы, подсвеченные этим правилом."));
    PluginUi::Heading(nullptr, tr("Comparison order", "Порядок сравнения"));
    PluginUi::Hint(
        tr("Use the next criterion to break a tie.", "При равенстве учитывается следующая строка."));
    std::vector<Choice> choices;
    for (const auto& c : r.conditions) {
        if (!c.enabled || c.role == ModRole::Dangerous || !cat.mods.contains(c.mod))
            continue;
        const auto& mod = cat.mods.at(c.mod);
        choices.push_back({c.mod, criterionName(cat, c.mod), mod.icon, nullptr, modifierSection(mod)});
    }
    auto available = [&](const std::string& current) {
        std::vector<Choice> options;
        for (const auto& choice : choices)
            if (choice.id == current || std::none_of(r.criteria.begin(), r.criteria.end(),
                                                     [&](const Criterion& c) { return c.mod == choice.id; }))
                options.push_back(choice);
        return options;
    };
    int from = -1, to = -1, openGroup = -1;
    bool focusName = false;
    const float buttonSize = ImGui::GetFrameHeight(), gap = ImGui::GetStyle().ItemSpacing.x;
    const float modeWidth = std::max(ImGui::CalcTextSize(tr("By value", "По значению")).x,
                                     ImGui::CalcTextSize(tr("By tier", "По тиру")).x) +
                            buttonSize + 2 * ImGui::GetStyle().FramePadding.x;
    const float orderWidth = 3 * buttonSize + 2 * gap;
    bool compact = ImGui::GetContentRegionAvail().x < 22 * ImGui::GetFontSize() + modeWidth + orderWidth;
    if (!r.criteria.empty() &&
        ImGui::BeginTable("criteria", compact ? 2 : 4,
                          ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH |
                              ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings)) {
        ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 1.7f);
        ImGui::TableSetupColumn(tr("Criterion", "Критерий"), ImGuiTableColumnFlags_WidthStretch);
        if (!compact) {
            ImGui::TableSetupColumn(tr("Comparison", "Сравнение"), ImGuiTableColumnFlags_WidthFixed,
                                    modeWidth);
            ImGui::TableSetupColumn(tr("Order", "Порядок"), ImGuiTableColumnFlags_WidthFixed, orderWidth);
        }
        ImGui::TableHeadersRow();
        for (int i = 0; i < static_cast<int>(r.criteria.size()); ++i) {
            auto& key = r.criteria[i];
            ImGui::PushID(i);
            ImGui::TableNextColumn();
            ImGui::Text("%d", i + 1);
            ImGui::TableNextColumn();
            ImGui::SetNextItemWidth(-1);
            if (key.group()) {
                std::string label = rankLabel(cat, key);
                label += " (" + std::to_string(key.members.size()) + ")###groupMembers";
                float nameWidth =
                    std::max(1.f, std::min(PluginUi::ButtonWidth(label.c_str()),
                                           ImGui::GetContentRegionAvail().x - buttonSize - gap));
                ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, {0.f, .5f});
                if (PluginUi::SubtleButton(label.c_str(), {nameWidth, 0}))
                    openGroup = i;
                ImGui::PopStyleVar();
                PluginUi::Tip(tr("Edit group members", "Изменить состав группы"));
                ImGui::SameLine();
                if (PluginUi::SubtleButton(ICON_FA_PEN "###renameGroup", {buttonSize, 0})) {
                    openGroup = i;
                    focusName = true;
                }
                PluginUi::Tip(tr("Rename group", "Переименовать группу"));
                drawGroupMembers(cat, r, key);
            } else {
                std::string label = criterionName(cat, key.mod);
                if (auto mod = cat.mods.find(key.mod); mod != cat.mods.end() && !mod->second.icon.empty()) {
                    drawInlineModIcon(mod->second.icon);
                    ImGui::SetNextItemWidth(-1);
                }
                if (std::none_of(choices.begin(), choices.end(),
                                 [&](const Choice& c) { return c.id == key.mod; }))
                    label += tr(" (inactive)", " (выкл.)");
                if (select("##criterion", label, key.mod, [&] { return available(key.mod); })) {
                    key.byTier = false;
                    markProfileChanged();
                }
            }
            if (!compact)
                ImGui::TableNextColumn();
            int mode = key.byTier;
            const bool inlineOrder =
                compact && ImGui::GetContentRegionAvail().x >= modeWidth + gap + orderWidth;
            ImGui::SetNextItemWidth(compact ? std::min(modeWidth, ImGui::GetContentRegionAvail().x) : -1.f);
            ImGui::BeginDisabled(!r.uniqueItem.empty());
            if (PluginUi::Combo("##mode", mode, {tr("By value", "По значению"), tr("By tier", "По тиру")})) {
                key.byTier = mode == 1;
                markProfileChanged();
            }
            ImGui::EndDisabled();
            if (key.group() && ImGui::IsItemHovered()) {
                if (key.byTier) {
                    int n = groupTierCeiling(key, cat);
                    ImGui::SetTooltip(
                        tr("T1 = %d points, T%d = 1. Ties use the sum of values.",
                           "T1 = %d балл., T%d = 1. При равенстве сравнивается сумма значений."),
                        n, n);
                } else
                    ImGui::SetTooltip("%s", tr("Sum of matching values.", "Сумма значений совпавших модов."));
            }
            if (!compact)
                ImGui::TableNextColumn();
            else if (inlineOrder)
                ImGui::SameLine();
            ImGui::BeginDisabled(i == 0);
            if (ImGui::ArrowButton("up", ImGuiDir_Up)) {
                from = i;
                to = i - 1;
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(i + 1 == static_cast<int>(r.criteria.size()));
            if (ImGui::ArrowButton("down", ImGuiDir_Down)) {
                from = i;
                to = i + 1;
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (PluginUi::SubtleButton(ICON_FA_XMARK "###removeCriterion", {buttonSize, buttonSize})) {
                from = i;
                to = -1;
            }
            PluginUi::Tip(tr("Remove criterion", "Удалить критерий"));
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    if (from >= 0) {
        if (to < 0)
            r.criteria.erase(r.criteria.begin() + from);
        else
            std::swap(r.criteria[from], r.criteria[to]);
        markProfileChanged();
    }
    const bool hasUnused = std::any_of(choices.begin(), choices.end(), [&](const Choice& choice) {
        return std::none_of(r.criteria.begin(), r.criteria.end(),
                            [&](const Criterion& criterion) { return criterion.mod == choice.id; });
    });
    std::string added;
    ImGui::SetNextItemWidth(std::min(ImGui::GetContentRegionAvail().x, 38.f * ImGui::GetFontSize()));
    ImGui::BeginDisabled(!hasUnused);
    if (select("##addCriterion", tr("+ Add criterion", "+ Добавить критерий"), added,
               [&] { return available({}); })) {
        r.criteria.push_back({added});
        markProfileChanged();
    }
    ImGui::EndDisabled();
    ImGui::BeginDisabled(choices.empty());
    bool create = ImGui::Button(tr("+ Mod group###newRankGroup", "+ Группа модов###newRankGroup"));
    ImGui::EndDisabled();
    if (create || openGroup >= 0) {
        editGroupIndex = openGroup;
        groupDraft = create ? Criterion{} : r.criteria.at(openGroup);
        ImGui::OpenPopup("editRankGroup");
    }
    drawGroupPopup(r, cat, choices, focusName || create);
    if (choices.empty())
        PluginUi::Hint(tr("Enable a modifier in Conditions.", "Включите мод на вкладке «Условия»."));
    if (r.markBest && !r.criteria.empty())
        drawRankingPreview(r, cat);
}

void Highlighter::drawRankingPreview(const Rule& r, const Category& cat) {
    PluginUi::Heading(ICON_FA_EYE, tr("Preview", "Предпросмотр"));
    const Highlight* first = nullptr;
    const Highlight* second = nullptr;
    bool fresh = last && Clock::now() - last->at < std::chrono::seconds(1) &&
                 last->area == ctx()->Game.GetAreaChangeCounter();
    if (fresh)
        for (const auto& box : last->boxes)
            if (box.rule == static_cast<size_t>(ruleIndex) && box.best) {
                first = &box;
                break;
            }
    if (!first) {
        PluginUi::Hint(tr("No items to compare.", "Нет предметов для сравнения."));
        return;
    }
    for (const auto& box : last->boxes) {
        if (box.rule != first->rule || box.address == first->address || box.rank.empty())
            continue;
        if (!second || box.rank > second->rank || (box.rank == second->rank && box.address < second->address))
            second = &box;
    }
    constexpr auto flags = ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings |
                           ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg;
    if (!ImGui::BeginTable("rankingPreview", second ? 3 : 2, flags))
        return;
    ImGui::TableSetupColumn(tr("Criterion", "Критерий"), ImGuiTableColumnFlags_WidthStretch, 1.6f);
    ImGui::TableSetupColumn(tr("Best item", "Лучший предмет"), ImGuiTableColumnFlags_WidthStretch, 1.f);
    if (second)
        ImGui::TableSetupColumn(tr("Comparison item", "Для сравнения"), ImGuiTableColumnFlags_WidthStretch,
                                1.f);
    ImGui::TableHeadersRow();
    ImGui::TableNextColumn();
    const char* scopeNames[] = {tr("Inventory", "Инвентарь"), tr("Stash", "Тайник"),
                                tr("Vendor", "Торговец")};
    for (const auto* box : {first, second})
        if (box) {
            ImGui::TableNextColumn();
            auto pos = ImGui::GetCursorScreenPos();
            float size = ImGui::GetFrameHeight();
            auto* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(pos, {pos.x + size, pos.y + size}, rgba(box->color, 35));
            dl->AddRect(pos, {pos.x + size, pos.y + size}, rgba(box->color, 250), 2.f, 2.f);
            if (box->best)
                drawStar(dl, {pos.x + size * .5f, pos.y + size * .5f}, size * .38f);
            ImGui::Dummy({size, size});
            ImGui::SameLine();
            ImGui::TextWrapped("%s", baseName(catalog.categories.at(r.category), box->base).c_str());
            ImGui::TextDisabled("%s", scopeNames[box->scope]);
        }
    for (size_t i = 0; i < r.criteria.size(); ++i) {
        const auto& key = r.criteria[i];
        ImGui::TableNextColumn();
        ImGui::TextWrapped("%s", rankLabel(cat, key));
        for (const auto* box : {first, second})
            if (box) {
                ImGui::TableNextColumn();
                const auto score = i < box->rank.size() ? box->rank[i] : RankValue{};
                if (!score.present)
                    ImGui::TextDisabled("—");
                else if (key.group() && key.byTier)
                    ImGui::TextWrapped(tr("%d pts · sum %.7g", "%d балл. · сумма %.7g"), score.tierOrder,
                                       score.value);
                else if (key.group())
                    ImGui::Text(tr("Sum %.7g", "Сумма %.7g"), score.value);
                else if (key.byTier && score.tierOrder < 0 &&
                         score.tierOrder != std::numeric_limits<int>::min())
                    ImGui::Text("T%d · %.7g", -score.tierOrder, score.value);
                else
                    ImGui::Text("%.7g", score.value);
            }
    }
    ImGui::EndTable();
}

}
