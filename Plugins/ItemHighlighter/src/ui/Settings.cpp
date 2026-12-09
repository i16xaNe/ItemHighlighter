#include "Highlighter.h"
#include "RuleColor.h"

namespace items {

void Highlighter::DrawSettings() {
    if (!ctx()->ImGuiContext)
        return;
    bindImGui();
    ru = settings.language == 2 || (!settings.language && ctx()->Lang.UiLanguage() == "ru");
    if (!loaded) {
        ImGui::TextWrapped("%s",
                           tr("Place catalog.json beside ItemHighlighter.dll, then re-enable the plugin.",
                              "Поместите catalog.json рядом с ItemHighlighter.dll и включите плагин снова."));
        return;
    }
    if (badConfig)
        ImGui::TextWrapped("%s", tr("Could not read config/profiles.json. The original will be backed up "
                                    "when you save new settings.",
                                    "Не удалось прочитать config/profiles.json. При сохранении новых "
                                    "настроек плагин создаст копию исходного файла."));
    if (failedSave)
        ImGui::TextWrapped("%s", tr("Could not save profiles.json.", "Не удалось сохранить profiles.json."));
    drawProfiles();
    ImGui::Spacing();
    if (ImGui::BeginTabBar("itemHighlighterTabs")) {
        if (ImGui::BeginTabItem(tr("Rules###rules", "Правила###rules"))) {
            bool columns = PluginUi::WideEnoughForTwoColumns() &&
                           ImGui::BeginTable("layout", 2, ImGuiTableFlags_Resizable);
            if (columns) {
                ImGui::TableSetupColumn("left", ImGuiTableColumnFlags_WidthStretch, .7f);
                ImGui::TableSetupColumn("right", ImGuiTableColumnFlags_WidthStretch, 1.8f);
                ImGui::TableNextColumn();
            }
            drawRuleList();
            if (columns) {
                ImGui::Spacing();
                drawItemPreview();
                ImGui::TableNextColumn();
            } else
                ImGui::Spacing();
            drawRuleEditor();
            if (!columns) {
                ImGui::Spacing();
                drawItemPreview();
            }
            if (columns)
                ImGui::EndTable();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(tr("Display###display", "Отображение###display"))) {
            drawDisplaySettings();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(tr("Misc###misc", "Разное###misc"))) {
            drawMiscSettings();
            ImGui::EndTabItem();
        }
        drawExtraSettingsTabs(profile(), ruleIndex);
        ImGui::EndTabBar();
    }
}

void Highlighter::drawMiscSettings() {
    PluginUi::BeginCard("wellOfSoulsCard");
    PluginUi::Heading(ICON_FA_EYE, tr("The Well of Souls", "Колодец душ"));
    const bool supported = ctx()->Inventory.HasUnveilOptions();
    ImGui::BeginDisabled(!supported);
    if (PluginUi::Check(tr("Show modifier tiers", "Показывать тиры модов"), "wellOfSoulsTiers",
                        &settings.wellOfSoulsTiers)) {
        dirty = true;
        if (!settings.wellOfSoulsTiers)
            wellOfSouls = {};
    }
    ImGui::EndDisabled();
    if (!supported)
        ImGui::TextWrapped("%s", tr("Requires Fixer 396 or newer.", "Требуется Fixer 396 или новее."));
    PluginUi::EndCard();
}

void Highlighter::drawProfiles() {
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
                markProfileChanged(true);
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
        markProfileChanged(true);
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
            markProfileChanged(!rename);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::EndPopup();
    }
    PluginUi::EndCard();
}

void Highlighter::drawRuleList() {
    PluginUi::BeginCard("rulesCard");
    PluginUi::Heading(ICON_FA_LIST, tr("Profile rules", "Правила профиля"));
    auto& rules = profile().rules;
    int remove = -1;
    const float side = ImGui::GetFrameHeight();
    for (int i = 0; i < static_cast<int>(rules.size()); ++i) {
        auto& r = rules[i];
        ImGui::PushID(i);
        if (ImGui::Checkbox("##enabled", &r.enabled))
            markProfileChanged();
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
                                      {pos.x + labelWidth, pos.y + side}, pos.x + labelWidth, title.c_str(),
                                      nullptr, nullptr);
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
                                               ImGuiInputTextFlags_EnterReturnsTrue |
                                                   ImGuiInputTextFlags_AutoSelectAll);
            if (ImGui::Button(tr("Save###saveName", "Сохранить###saveName")) || enter) {
                auto first = nameInput.find_first_not_of(" \t\r\n");
                r.name = first == nameInput.npos
                             ? ""
                             : nameInput.substr(first, nameInput.find_last_not_of(" \t\r\n") - first + 1);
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
        markProfileChanged(true);
    }
    if (ImGui::Button(tr("+ Add rule", "+ Добавить правило"))) {
        rules.emplace_back();
        ruleIndex = static_cast<int>(rules.size()) - 1;
        markProfileChanged();
    }
    PluginUi::EndCard();
}

void Highlighter::drawDisplaySettings() {
    PluginUi::BeginCard("displayCard");
    PluginUi::Heading(ICON_FA_EYE, tr("Highlight in", "Где подсвечивать"));
    const char* labels[] = {tr("Inventory", "Инвентарь"), tr("Stash", "Тайник"), tr("Vendors", "Торговцы")};
    for (int i = 0; i < 3; ++i) {
        ImGui::PushID(i);
        if (PluginUi::Check(labels[i], "scope", &profile().scopes[i]))
            markProfileChanged();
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
    if (PluginUi::SliderIntRow(col, fillLabel, "##fillTransparency", &settings.fillTransparency, 0, 100,
                               "%d%%", tip))
        dirty = true;
    if (PluginUi::SliderIntRow(col, borderLabel, "##borderTransparency", &settings.borderTransparency, 0, 100,
                               "%d%%", tip))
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
