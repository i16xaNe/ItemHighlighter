#include "Highlighter.h"
#include "ConfigKey.h"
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
            drawRulesTab();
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

void Highlighter::drawRulesTab() {
    const float rowHeight = ImGui::GetFrameHeightWithSpacing();
    const float available = ImGui::GetContentRegionAvail().y - ImGui::GetStyle().ItemSpacing.y;
    if (PluginUi::WideEnoughForTwoColumns() && ImGui::BeginTable("layout", 2, ImGuiTableFlags_Resizable)) {
        const float height = std::max(10.f * rowHeight, available);
        ImGui::TableSetupColumn("left", ImGuiTableColumnFlags_WidthStretch, .7f);
        ImGui::TableSetupColumn("right", ImGuiTableColumnFlags_WidthStretch, 1.8f);
        ImGui::TableNextColumn();
        drawRuleList(height);
        ImGui::TableNextColumn();
        if (resetRuleEditorScroll)
            ImGui::SetNextWindowScroll({-1.f, 0.f});
        if (ImGui::BeginChild("ruleEditorPane", {0.f, height})) {
            resetRuleEditorScroll = false;
            drawRuleEditor();
            ImGui::Spacing();
            drawItemPreview();
        }
        ImGui::EndChild();
        ImGui::EndTable();
    } else {
        drawRuleList(std::clamp(available * .45f, 6.f * rowHeight, 14.f * rowHeight));
        ImGui::Spacing();
        drawRuleEditor();
        ImGui::Spacing();
        drawItemPreview();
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

void Highlighter::drawConfigTransfer() {
    if (!ImGui::CollapsingHeader(tr("Import / export###configTransfer", "Импорт и экспорт###configTransfer")))
        return;
    ImGui::TextWrapped("%s", tr("The key includes all profiles and plugin settings. Import replaces the current "
                               "configuration and saves a backup.",
                               "Ключ включает все профили и настройки плагина. При импорте текущий конфиг "
                               "заменяется, а его копия сохраняется."));
    if (PluginUi::SubtleButton(tr("Copy key###copyConfigKey", "Копировать ключ###copyConfigKey"))) {
        try {
            const auto key = exportConfigKey(settings);
            ImGui::SetClipboardText(key.c_str());
            configNotice = ConfigNotice::Copied;
        } catch (const std::exception&) {
            configNotice = ConfigNotice::ExportFailed;
        }
    }

    ImGui::SetNextItemWidth(-FLT_MIN);
    if (PluginUi::InputString("##configKey", tr("Paste configuration key", "Вставьте ключ конфига"), configKey))
        configNotice = ConfigNotice::None;
    ImGui::BeginDisabled(configKey.empty());
    if (ImGui::Button(tr("Import key###importConfigKey", "Импортировать ключ###importConfigKey"))) {
        try {
            if (applyImportedSettings(importConfigKey(configKey))) {
                configKey.clear();
                configNotice = ConfigNotice::Imported;
            } else {
                configNotice = ConfigNotice::ImportFailed;
            }
        } catch (const std::exception&) {
            configNotice = ConfigNotice::InvalidKey;
        }
    }
    ImGui::EndDisabled();

    const char* message = nullptr;
    switch (configNotice) {
    case ConfigNotice::None:
        break;
    case ConfigNotice::Copied:
        message = tr("Configuration key copied.", "Ключ конфига скопирован.");
        break;
    case ConfigNotice::Imported:
        message = tr("Configuration imported. Backup saved in config/.",
                     "Конфиг импортирован. Резервная копия сохранена в config/.");
        break;
    case ConfigNotice::ExportFailed:
        message = tr("Could not export the configuration key.", "Не удалось создать ключ конфига.");
        break;
    case ConfigNotice::InvalidKey:
        message = tr("Invalid or unsupported configuration key.", "Ключ конфига повреждён или не поддерживается.");
        break;
    case ConfigNotice::ImportFailed:
        message = tr("Could not save the import. The current configuration is still active.",
                     "Не удалось сохранить импорт. Текущий конфиг по-прежнему активен.");
        break;
    }
    if (message)
        ImGui::TextWrapped("%s", message);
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
                selectRule(0, true);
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
        selectRule(0, true);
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
                selectRule(0, true);
            }
            markProfileChanged(!rename);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::EndPopup();
    }
    ImGui::Spacing();
    drawConfigTransfer();
    PluginUi::EndCard();
}

void Highlighter::drawRuleList(float height) {
    PluginUi::BeginCard("rulesCard");
    const float top = ImGui::GetCursorPosY();
    PluginUi::Heading(ICON_FA_LIST, tr("Profile rules", "Правила профиля"));
    auto& rules = profile().rules;
    if (ImGui::Button(tr("+ Add rule", "+ Добавить правило"))) {
        rules.emplace_back();
        selectRule(static_cast<int>(rules.size()) - 1, true);
        markProfileChanged();
    }

    if (!rules.empty()) {
        const auto& style = ImGui::GetStyle();
        const float rowHeight = ImGui::GetFrameHeightWithSpacing();
        const float contentHeight = static_cast<float>(rules.size()) * rowHeight - style.ItemSpacing.y;
        const float available = height - (ImGui::GetCursorPosY() - top) - 2.f * style.WindowPadding.y -
                                2.f * style.ChildBorderSize;
        const float listHeight = std::min(contentHeight, std::max(3.f * rowHeight, available));
        ImGui::SetNextWindowContentSize({0.f, contentHeight});
        if (revealRuleInList) {
            const float bottom = (ruleIndex + 1) * rowHeight - style.ItemSpacing.y;
            ImGui::SetNextWindowScroll({-1.f, std::max(0.f, bottom - listHeight)});
        }

        int remove = -1;
        if (ImGui::BeginChild("ruleRows", {0.f, listHeight})) {
            revealRuleInList = false;
            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(rules.size()), rowHeight);
            while (clipper.Step())
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                    if (drawRuleRow(rules[i], i))
                        remove = i;
        }
        ImGui::EndChild();
        if (remove >= 0) {
            rules.erase(rules.begin() + remove);
            resetRuleEditorScroll |= ruleIndex == remove;
            if (remove < ruleIndex)
                --ruleIndex;
            ruleIndex = std::min(ruleIndex, std::max(0, static_cast<int>(rules.size()) - 1));
            markProfileChanged(true);
        }
    }
    PluginUi::EndCard();
}

bool Highlighter::drawRuleRow(Rule& r, int i) {
    const float side = ImGui::GetFrameHeight();
    ImGui::PushID(i);
    if (ImGui::Checkbox("##enabled", &r.enabled))
        markProfileChanged();
    ImGui::SameLine();
    if (ImGui::ColorButton("##ruleColor", rgbVector(r.color),
                           ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop,
                           ImVec2(side, side)))
        selectRule(i);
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
        selectRule(i);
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
    const bool remove = PluginUi::ConfirmPopup("deleteRule", message.c_str(), tr("Delete", "Удалить"),
                                               tr("Cancel", "Отмена"));
    ImGui::PopID();
    return remove;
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
