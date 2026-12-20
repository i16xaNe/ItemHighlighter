#include "Highlighter.h"
#include "ConfigKey.h"
#include "RuleColor.h"
#include <unordered_map>
#include <fstream>

namespace items {

namespace {

constexpr char rulePayload[] = "ITEM_HIGHLIGHTER_RULE";
struct DragRule {
    int profile, index;
};

enum class RuleListKind { Group, Ungrouped, Rule };

struct RuleListRow {
    RuleListKind kind;
    int index;
    int groupIndex = -1;
};

enum class Action { Rename, Copy, Delete };

bool actionButton(Action action) {
    const float side = ImGui::GetFrameHeight();
    const bool trash = action == Action::Delete;
    const char* id = trash ? "##trash" : action == Action::Copy ? "##copy" : "##renameRule";
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{0, 0, 0, 0});
    if (trash) {
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(173, 57, 57, 195));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(153, 43, 43, 240));
    }
    const bool clicked = ImGui::Button(id, {side, side});
    ImGui::PopStyleColor(trash ? 3 : 1);
    if (!ImGui::IsItemVisible())
        return clicked;
    auto* pen = ImGui::GetWindowDrawList();
    const auto origin = ImGui::GetItemRectMin();
    auto point = [&](float x, float y) { return ImVec2{origin.x + side*x, origin.y + side*y}; };
    const auto ink = ImGui::GetColorU32(ImGui::IsItemHovered() ? ImGuiCol_Text : ImGuiCol_TextDisabled);
    const float stroke = std::max(1.25f, side * .065f);
    if (action == Action::Rename) {
        pen->AddQuadFilled(point(.28f,.61f), point(.62f,.27f), point(.74f,.39f), point(.40f,.73f), ink);
        pen->AddQuadFilled(point(.66f,.23f), point(.73f,.16f), point(.85f,.28f), point(.78f,.35f), ink);
        pen->AddTriangleFilled(point(.24f,.65f), point(.36f,.77f), point(.20f,.81f), ink);
    } else if (action == Action::Copy) {
        pen->AddRect(point(.35f,.35f), point(.78f,.81f), ink, .08f*side, stroke);
        pen->PathLineTo(point(.23f,.63f));
        pen->PathLineTo(point(.23f,.20f));
        pen->PathLineTo(point(.63f,.20f));
        pen->PathStroke(ink, stroke);
    } else {
        pen->AddLine(point(.38f,.19f), point(.62f,.19f), ink, stroke);
        pen->AddLine(point(.20f,.30f), point(.80f,.30f), ink, stroke);
        pen->PathLineTo(point(.28f,.38f));
        pen->PathLineTo(point(.32f,.81f));
        pen->PathLineTo(point(.68f,.81f));
        pen->PathLineTo(point(.72f,.38f));
        pen->PathStroke(ink, stroke);
        for (float x : {.43f, .57f})
            pen->AddLine(point(x,.43f), point(x,.70f), ink, stroke * .8f);
    }
    return clicked;
}

std::string activeSteamBuild(HWND window) {
    DWORD pid = 0;
    if (!window || !GetWindowThreadProcessId(window, &pid))
        return {};
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process)
        return {};
    wchar_t image[32768];
    DWORD size = static_cast<DWORD>(std::size(image));
    const auto found = QueryFullProcessImageNameW(process, 0, image, &size);
    CloseHandle(process);
    if (!found)
        return {};
    auto folder = std::filesystem::path(image).parent_path();
    while (!folder.empty() && folder != folder.root_path()) {
        if (_wcsicmp(folder.filename().c_str(), L"steamapps") == 0) {
            std::ifstream input(folder / "appmanifest_2694490.acf");
            return Catalog::readSteamBuild(input);
        }
        folder = folder.parent_path();
    }
    return {};
}
}

void Highlighter::drawCompatibility() {
    if (Clock::now() >= nextCompatibilityCheck) {
        nextCompatibilityCheck = Clock::now() + std::chrono::seconds(30);
        std::ifstream manifest(DirectoryPath().parent_path().parent_path() / "Resources/gamedata/installed.json");
        resourcesState = manifest ? catalog.checkResources(manifest) : 0;
        currentBuild = activeSteamBuild(ctx()->Game.GetGameWindow());
    }
    const bool mismatch = !currentBuild.empty() && !catalog.steamBuild.empty() && currentBuild != catalog.steamBuild;
    if (resourcesState < 0 || mismatch)
        ImGui::TextWrapped("%s", tr("Game or Fixer data changed. Check the catalog before relying on base restrictions.",
                                    "Версия игры или данные Fixer изменились. Проверьте ограничения модов по базам."));

}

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
    const auto language = tr("Language", "Язык");
    // Some hosts place the enable checkbox directly before DrawSettings.
    // Other layouts start a fresh child window, where there is no previous row.
    const auto cursor = ImGui::GetCursorScreenPos();
    const auto previous = ImGui::GetItemRectMax();
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const float space = ImGui::CalcTextSize(language).x + 11.f * ImGui::GetFontSize() + 3 * gap;
    if (ImGui::GetItemID() && previous.x > cursor.x &&
        std::abs(previous.y + ImGui::GetStyle().ItemSpacing.y - cursor.y) < 1.f &&
        std::abs(ImGui::GetItemRectSize().y - ImGui::GetFrameHeight()) < 1.f &&
        previous.x + space <= cursor.x + ImGui::GetContentRegionAvail().x)
        ImGui::SameLine(0, 2 * gap);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(language);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(std::min(ImGui::GetContentRegionAvail().x, 11.f * ImGui::GetFontSize()));
    if (PluginUi::Combo("##language", settings.language,
                        {tr("Follow Fixer", "Как в Fixer"), "English", "Русский"})) {
        dirty = true;
        ru = settings.language == 2 || (!settings.language && ctx()->Lang.UiLanguage() == "ru");
    }
    // Only tint controls in our own panel. Keep light host themes unchanged.
    int colors = 0;
    if (ImGui::GetStyleColorVec4(ImGuiCol_Text).y > .65f) {
        auto tint = [&](ImGuiCol key, ImU32 value) {
            ImGui::PushStyleColor(key, value);
            ++colors;
        };
        const auto accent = IM_COL32(105, 212, 189, 255);
        const auto active = IM_COL32(39, 101, 92, 255);
        const auto hover = IM_COL32(46, 85, 82, 255);
        const auto surface = IM_COL32(44, 54, 59, 255);
        tint(ImGuiCol_CheckMark, accent);
        tint(ImGuiCol_SliderGrab, IM_COL32(44, 126, 111, 255));
        tint(ImGuiCol_SliderGrabActive, active);
        tint(ImGuiCol_Header, IM_COL32(37, 69, 67, 255));
        tint(ImGuiCol_HeaderActive, active);
        tint(ImGuiCol_HeaderHovered, hover);
        tint(ImGuiCol_Button, surface);
        tint(ImGuiCol_ButtonHovered, hover);
        tint(ImGuiCol_ButtonActive, active);
        tint(ImGuiCol_FrameBg, IM_COL32(24, 30, 34, 255));
        tint(ImGuiCol_FrameBgHovered, hover);
        tint(ImGuiCol_FrameBgActive, active);
        tint(ImGuiCol_Tab, surface);
        tint(ImGuiCol_TabSelected, active);
        tint(ImGuiCol_TabHovered, hover);
        tint(ImGuiCol_Separator, IM_COL32(67, 81, 85, 255));
        tint(ImGuiCol_TextDisabled, IM_COL32(167, 180, 185, 255));
    }
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.f);
    ImGui::PushStyleVar(ImGuiStyleVar_TabRounding, 4.f);
    ImGui::PushStyleVar(ImGuiStyleVar_SeparatorTextBorderSize, 1.f);
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2{5.f, 4.f});
    drawProfiles();
    drawCompatibility();
    if (ImGui::BeginTabBar("itemHighlighterTabs")) {
        if (ImGui::BeginTabItem(tr("Rules###rules", "Правила###rules"))) {
            drawRulesTab();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(tr("Misc###misc", "Разное###misc"))) {
            drawConfigTransfer();
            drawMiscSettings();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(colors);
}

void Highlighter::drawRulesTab() {
    const float rowHeight = ImGui::GetFrameHeightWithSpacing();
    const float available = ImGui::GetContentRegionAvail().y - ImGui::GetStyle().ItemSpacing.y;
    if (ImGui::GetContentRegionAvail().x >= 57.f * ImGui::GetFontSize() && ImGui::BeginTable("layout", 2, ImGuiTableFlags_Resizable)) {
        const float height = std::max(10.f * rowHeight, available);
        ImGui::TableSetupColumn("left", ImGuiTableColumnFlags_WidthStretch, 1.f);
        ImGui::TableSetupColumn("right", ImGuiTableColumnFlags_WidthStretch, 1.8f);
        ImGui::TableNextColumn();
        drawRuleList(height);
        ImGui::TableNextColumn();
        if (resetRuleEditorScroll)
            ImGui::SetNextWindowScroll({-1.f, 0.f});
        if (ImGui::BeginChild("ruleEditorPane", {0.f, height})) {
            resetRuleEditorScroll = false;
            drawRuleEditor();
        }
        ImGui::EndChild();
        ImGui::EndTable();
    } else {
        drawRuleList(std::clamp(available * .45f, 6.f * rowHeight, 14.f * rowHeight));
        ImGui::Spacing();
        drawRuleEditor();
        ImGui::Spacing();
    }
}

void Highlighter::drawMiscSettings() {
    PluginUi::BeginCard("wellOfSoulsCard");
    PluginUi::Heading(nullptr, tr("The Well of Souls", "Колодец душ"));
    const bool supported = ctx()->Inventory.HasUnveilOptions();
    ImGui::BeginDisabled(!supported);
    if (PluginUi::Check(tr("Show tiers and Lich names", "Показывать тиры и имена личей"), "wellOfSoulsTiers",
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
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(tr("Profile", "Профиль"));
    ImGui::SameLine();
    const char* create = tr("New", "Создать");
    const float available = ImGui::GetContentRegionAvail().x;
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const float actions = PluginUi::ButtonWidth(create) + 2 * ImGui::GetFrameHeight() + 3 * gap;
    const float em = ImGui::GetFontSize();
    const bool inlineActions = available >= actions + 10 * em;
    ImGui::SetNextItemWidth(std::min(19 * em, inlineActions ? available - actions : available));
    if (ImGui::BeginCombo("##profiles", profile().name.c_str())) {
        for (int i = 0; i < static_cast<int>(settings.profiles.size()); ++i) {
            ImGui::PushID(i);
            if (ImGui::Selectable(settings.profiles[i].name.c_str(), i == settings.active)) {
                settings.active = i;
                selectRule(0, true);
                markProfileChanged();
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    if (inlineActions)
        ImGui::SameLine();
    if (actionButton(Action::Rename)) {
        rename = true;
        nameInput = profile().name;
        ImGui::OpenPopup("profileName");
    }
    PluginUi::Tip(tr("Rename profile", "Переименовать профиль"));
    if (inlineActions || available >= PluginUi::ButtonWidth(create) + gap + ImGui::GetFrameHeight())
        ImGui::SameLine();
    if (ImGui::Button(create)) {
        rename = false;
        nameInput.clear();
        ImGui::OpenPopup("profileName");
    }
    if (inlineActions || ImGui::GetItemRectMax().x + gap + ImGui::GetFrameHeight() <=
        ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x)
        ImGui::SameLine();
    ImGui::BeginDisabled(settings.profiles.size() < 2);
    if (actionButton(Action::Delete))
        ImGui::OpenPopup("deleteProfile");
    PluginUi::Tip(tr("Delete profile", "Удалить профиль"));
    ImGui::EndDisabled();
    if (PluginUi::ConfirmPopup(
            "deleteProfile",
            tr("Delete this profile and its rules?", "Удалить этот профиль со всеми правилами?"),
            tr("Delete", "Удалить"), tr("Cancel", "Отмена"))) {
        settings.profiles.erase(settings.profiles.begin() + settings.active);
        settings.active = 0;
        selectRule(0, true);
        markProfileChanged();
    }
    if (ImGui::BeginPopup("profileName")) {
        ImGui::TextUnformatted(tr("Profile name", "Название профиля"));
        if (ImGui::IsWindowAppearing())
            ImGui::SetKeyboardFocusHere();
        bool enter = PluginUi::InputString("##name", "", nameInput, ImGuiInputTextFlags_EnterReturnsTrue);
        bool valid = nameInput.find_first_not_of(" \t\r\n") != nameInput.npos;
        ImGui::BeginDisabled(!valid);
        if ((ImGui::Button(tr("Save", "Сохранить")) || enter) && valid) {
            if (rename) {
                profile().name = nameInput;
                dirty = true;
            } else {
                settings.profiles.push_back(Profile{nameInput});
                settings.active = static_cast<int>(settings.profiles.size()) - 1;
                selectRule(0, true);
                markProfileChanged();
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::EndPopup();
    }
    const char* labels[] = {tr("Inventory", "Инвентарь"), tr("Stash", "Тайник"), tr("Vendors", "Торговцы")};
    float scopesWidth = 3 * (ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x + gap);
    for (auto label : labels)
        scopesWidth += ImGui::CalcTextSize(label).x;
    if (inlineActions && ImGui::GetItemRectMax().x + gap + scopesWidth <
                         ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x)
        ImGui::SameLine(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - scopesWidth);
    else
        ImGui::Spacing();
    for (int i = 0; i < 3; ++i) {
        if (i && ImGui::GetItemRectMax().x + gap + ImGui::GetFrameHeight() +
                     ImGui::CalcTextSize(labels[i]).x + ImGui::GetStyle().ItemInnerSpacing.x <
                     ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x)
            ImGui::SameLine();
        ImGui::PushID(i);
        if (PluginUi::Check(labels[i], "scope", &profile().scopes[i]))
            markProfileChanged();
        ImGui::PopID();
    }
    PluginUi::EndCard();
}

void Highlighter::drawRuleList(float height) {
    PluginUi::BeginCard("rulesCard");
    const float top = ImGui::GetCursorPosY();
    ImGui::SeparatorText(tr("Profile rules", "Правила профиля"));
    PluginUi::Tip(tr("Drag a rule by its name to move it.", "Перетащите правило за название."));
    auto& current = profile();
    auto& rules = current.rules;
    auto& groups = current.ruleGroups;
    const auto& style = ImGui::GetStyle();
    const char* addRule = tr("+ Add rule", "+ Правило");
    const char* addGroup = tr("+ Group", "+ Группа");
    const float availableWidth = ImGui::GetContentRegionAvail().x;
    const bool wide = availableWidth >= PluginUi::ButtonWidth(addRule) + style.ItemSpacing.x + PluginUi::ButtonWidth(addGroup);
    const float actionWidth = wide ? (availableWidth - style.ItemSpacing.x) * .5f : -1.f;
    if (ImGui::Button(addRule, {actionWidth, 0})) {
        rules.emplace_back();
        selectRule(static_cast<int>(rules.size()) - 1, true);
        markProfileChanged();
    }
    if (wide)
        ImGui::SameLine();
    if (PluginUi::SubtleButton(addGroup, {actionWidth, 0})) {
        nameInput.clear();
        ImGui::OpenPopup("newRuleGroup");
    }
    std::string groupName;
    if (drawRuleGroupNamePopup("newRuleGroup", groupName)) {
        revealRuleGroup = current.addRuleGroup(std::move(groupName));
        dirty = true;
    }

    const auto* payload = ImGui::GetDragDropPayload();
    int dragging = -1;
    if (payload && payload->IsDataType(rulePayload) && payload->DataSize == sizeof(DragRule)) {
        auto source = *static_cast<const DragRule*>(payload->Data);
        if (source.profile == settings.active && source.index >= 0 && source.index < static_cast<int>(rules.size()))
            dragging = source.index;
    }
    std::vector<std::vector<int>> members;
    std::vector<RuleListRow> rows;
    if (!groups.empty()) {
        std::unordered_map<int, size_t> slots;
        slots.reserve(groups.size());
        members.resize(groups.size() + 1);
        for (size_t i = 0; i < groups.size(); ++i)
            slots.emplace(groups[i].id, i);
        for (int i = 0; i < static_cast<int>(rules.size()); ++i) {
            const auto group = slots.find(rules[i].groupId);
            members[group == slots.end() ? groups.size() : group->second].push_back(i);
        }
        rows.reserve(groups.size() + rules.size() + 1);
        for (int i = 0; i < static_cast<int>(groups.size()); ++i) {
            rows.push_back({RuleListKind::Group, i});
            if (!groups[i].collapsed)
                for (int index : members[i])
                    rows.push_back({RuleListKind::Rule, index, i});
        }
        if (!members.back().empty() || dragging >= 0) {
            rows.push_back({RuleListKind::Ungrouped, 0});
            for (int index : members.back())
                rows.push_back({RuleListKind::Rule, index});
        }
    }

    const int rowCount = static_cast<int>(groups.empty() ? rules.size() : rows.size());
    if (rowCount > 0) {
        const float rowHeight = ImGui::GetFrameHeightWithSpacing();
        const float contentHeight = static_cast<float>(rowCount) * rowHeight - style.ItemSpacing.y;
        const float available = height - (ImGui::GetCursorPosY() - top) - 2.f * style.WindowPadding.y -
                                2.f * style.ChildBorderSize;
        const float listHeight = std::min(contentHeight, std::max(3.f * rowHeight, available));
        ImGui::SetNextWindowContentSize({0.f, contentHeight});
        int reveal = -1;
        if (groups.empty()) {
            if (revealRuleInList)
                reveal = ruleIndex;
        } else if (revealRuleInList || revealRuleGroup) {
            for (int i = 0; i < rowCount; ++i) {
                const auto& row = rows[i];
                if (revealRuleGroup ? row.kind == RuleListKind::Group && groups[row.index].id == revealRuleGroup
                                    : row.kind == RuleListKind::Rule && row.index == ruleIndex) {
                    reveal = i;
                    break;
                }
            }
        }
        if (reveal >= 0) {
            const float bottom = (reveal + 1) * rowHeight - style.ItemSpacing.y;
            ImGui::SetNextWindowScroll({-1.f, std::max(0.f, bottom - listHeight)});
        }

        int remove = -1;
        int duplicate = -1;
        int removeGroup = 0;
        int insertAt = -1, destination = 0;
        if (ImGui::BeginChild("ruleRows", {0.f, listHeight})) {
            revealRuleInList = false;
            revealRuleGroup = 0;
            const auto first = ImGui::GetCursorScreenPos();
            auto rowAt = [&](int i) {
                return groups.empty() ? RuleListRow{RuleListKind::Rule, i} : rows[i];
            };
            ImGuiListClipper clipper;
            clipper.Begin(rowCount, rowHeight);
            if (dragging >= 0)
                for (int i = 0; i < rowCount; ++i) {
                    auto row = rowAt(i);
                    if (row.kind == RuleListKind::Rule && row.index == dragging) {
                        clipper.IncludeItemByIndex(i);
                        break;
                    }
                }
            while (clipper.Step()) {
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
                    const auto row = rowAt(i);
                    if (row.kind == RuleListKind::Group) {
                        if (drawRuleGroupRow(groups[row.index], members[row.index].size()))
                            removeGroup = groups[row.index].id;
                    } else if (row.kind == RuleListKind::Ungrouped) {
                        ImGui::AlignTextToFramePadding();
                        ImGui::TextDisabled("%s", tr("Ungrouped", "Без группы"));
                    } else {
                        const float indent = 2.f * style.ItemSpacing.x;
                        if (row.groupIndex >= 0)
                            ImGui::Indent(indent);
                        if (drawRuleRow(rules[row.index], row.index,
                                        row.groupIndex >= 0 && !groups[row.groupIndex].enabled, duplicate))
                            remove = row.index;
                        if (row.groupIndex >= 0)
                            ImGui::Unindent(indent);
                    }
                }
            }
            const auto region = ImGui::GetCurrentWindow()->InnerClipRect;
            if (dragging >= 0 && ImGui::BeginDragDropTargetCustom(region, ImGui::GetID("##moveRule"))) {
                const auto* drop = ImGui::AcceptDragDropPayload(rulePayload,
                    ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect);
                if (drop) {
                    const float y = ImGui::GetIO().MousePos.y;
                    const int line = std::clamp(int((y - first.y + style.ItemSpacing.y * .5f) / rowHeight),
                                                0, rowCount - 1);
                    const auto row = rowAt(line);
                    const float topY = first.y + line * rowHeight;
                    const bool after = row.kind == RuleListKind::Rule && y >= topY + ImGui::GetFrameHeight() * .5f;
                    int gap;
                    if (row.kind == RuleListKind::Rule) {
                        gap = row.index + int(after);
                        destination = rules[row.index].groupId;
                    } else {
                        const bool grouped = row.kind == RuleListKind::Group;
                        destination = grouped ? groups[row.index].id : 0;
                        const auto& groupRows = grouped ? members[row.index] : members.back();
                        gap = groupRows.empty() ? static_cast<int>(rules.size()) : groupRows.front();
                    }
                    const float marker = std::clamp(topY + (after || row.kind != RuleListKind::Rule ? rowHeight : 0)
                                                    - style.ItemSpacing.y * .5f, region.Min.y + 1, region.Max.y - 1);
                    auto* draw = ImGui::GetWindowDrawList();
                    draw->AddLine({region.Min.x, marker}, {region.Max.x, marker},
                                  ImGui::GetColorU32(ImGuiCol_CheckMark), 2.f);
                    if (drop->IsDelivery())
                        insertAt = gap;
                    else if (ImGui::GetScrollMaxY() > 0) {
                        const float edge = std::min(rowHeight * .7f, region.GetHeight() * .22f);
                        const float speed = rowHeight * 10.f * ImGui::GetIO().DeltaTime;
                        if (y < region.Min.y + edge)
                            ImGui::SetScrollY(ImGui::GetScrollY() - speed);
                        else if (y > region.Max.y - edge)
                            ImGui::SetScrollY(ImGui::GetScrollY() + speed);
                    }
                }
                ImGui::EndDragDropTarget();
            }
        }
        ImGui::EndChild();
        if (insertAt >= 0) {
            if (int moved = current.moveRule(dragging, insertAt, destination); moved >= 0) {
                selectRule(moved);
                markProfileChanged();
            }
        }
        if (removeGroup) {
            current.removeRuleGroup(removeGroup);
            revealRuleInList = true;
            markProfileChanged();
        }
        if (remove >= 0) {
            rules.erase(rules.begin() + remove);
            resetRuleEditorScroll |= ruleIndex == remove;
            if (remove < ruleIndex)
                --ruleIndex;
            ruleIndex = std::min(ruleIndex, std::max(0, static_cast<int>(rules.size()) - 1));
            markProfileChanged();
        } else if (duplicate >= 0) {
            const auto& original = rules[duplicate];
            std::string title = !original.name.empty() ? original.name : typeName(original.category);
            current.duplicateRule(duplicate, title + tr(" (copy)", " (копия)"));
            selectRule(duplicate + 1, true);
            markProfileChanged();
        }
    }
    PluginUi::EndCard();
}

bool Highlighter::drawRuleGroupNamePopup(const char* popup, std::string& name) {
    if (!ImGui::BeginPopup(popup))
        return false;
    ImGui::TextUnformatted(tr("Group name", "Название группы"));
    if (ImGui::IsWindowAppearing())
        ImGui::SetKeyboardFocusHere();
    const bool enter = PluginUi::InputString("##groupName", "", nameInput, ImGuiInputTextFlags_EnterReturnsTrue |
                                                                           ImGuiInputTextFlags_AutoSelectAll);
    const auto first = nameInput.find_first_not_of(" \t\r\n");
    const bool valid = first != nameInput.npos;
    ImGui::BeginDisabled(!valid);
    const bool saved = (ImGui::Button(tr("Save", "Сохранить")) || enter) && valid;
    ImGui::EndDisabled();
    if (saved) {
        name = nameInput.substr(first, nameInput.find_last_not_of(" \t\r\n") - first + 1);
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Cancel", "Отмена")))
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    return saved;
}

bool Highlighter::drawRuleGroupRow(RuleGroup& group, size_t count) {
    ImGui::PushID("ruleGroups");
    ImGui::PushID(group.id);
    if (ImGui::Checkbox("##groupEnabled", &group.enabled))
        markProfileChanged();
    PluginUi::Tip(tr("Enable all active rules in this group", "Включить активные правила этой группы"));
    ImGui::SameLine();
    const auto& style = ImGui::GetStyle();
    const float side = ImGui::GetFrameHeight();
    const float width = std::max(1.f, ImGui::GetContentRegionAvail().x - 2 * (side + style.ItemSpacing.x));
    ImGui::PushStyleColor(ImGuiCol_Button, style.Colors[ImGuiCol_Header]);
    if (ImGui::Button("##groupTitle", {width, side})) {
        group.collapsed = !group.collapsed;
        dirty = true;
    }
    ImGui::PopStyleColor();
    if (ImGui::IsItemVisible()) {
        const std::string title = group.name + "  (" + std::to_string(count) + ")";
        auto pos = ImGui::GetItemRectMin();
        pos.x += style.FramePadding.x;
        pos.y += style.FramePadding.y;
        const auto end = ImGui::GetItemRectMax();
        if (pos.x < end.x) {
            if (!group.enabled)
                ImGui::PushStyleColor(ImGuiCol_Text, style.Colors[ImGuiCol_TextDisabled]);
            ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), pos, end, end.x - style.FramePadding.x,
                                      title.c_str(), nullptr, nullptr);
            if (!group.enabled)
                ImGui::PopStyleColor();
        }
    }
    PluginUi::Tip(group.name.c_str());
    ImGui::SameLine();
    if (actionButton(Action::Rename)) {
        nameInput = group.name;
        ImGui::OpenPopup("renameRuleGroup");
    }
    PluginUi::Tip(tr("Rename group", "Переименовать группу"));
    if (drawRuleGroupNamePopup("renameRuleGroup", group.name))
        dirty = true;
    ImGui::SameLine();
    if (actionButton(Action::Delete))
        ImGui::OpenPopup("deleteRuleGroup");
    PluginUi::Tip(tr("Delete group", "Удалить группу"));
    const char* message = group.enabled
                              ? tr("Delete this group? Its rules will become ungrouped.",
                                   "Удалить группу? Её правила останутся без группы.")
                              : tr("Delete this group? Its enabled rules will become active again.",
                                   "Удалить группу? Её включённые правила снова станут активны.");
    const bool remove = PluginUi::ConfirmPopup("deleteRuleGroup", message, tr("Delete", "Удалить"),
                                               tr("Cancel", "Отмена"));
    ImGui::PopID();
    ImGui::PopID();
    return remove;
}

void Highlighter::drawRename(Rule& r, const std::string& label) {
    if (actionButton(Action::Rename)) {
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
}

bool Highlighter::drawRuleRow(Rule& r, int i, bool paused, int& duplicate) {
    const float side = ImGui::GetFrameHeight();
    ImGui::PushID(i);
    if (ImGui::Checkbox("##enabled", &r.enabled))
        markProfileChanged();
    ImGui::SameLine();
    drawRuleImages(r, side, i);
    ImGui::SameLine();
    std::string label = typeName(r.category);
    auto c = catalog.categories.find(r.category);
    if (!r.bases.empty() && c != catalog.categories.end())
        label += " · " + baseSummary(c->second, r);
    const auto& title = r.name.empty() ? label : r.name;
    const float actionGap = std::min(2.f, ImGui::GetStyle().ItemSpacing.x);
    const float labelWidth = std::max(1.f, ImGui::GetContentRegionAvail().x - 3 * (side + actionGap));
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
    float textX = pos.x + style.FramePadding.x;
    paused |= !r.enabled || !r.style.visible();
    if (selected)
        draw->AddRectFilled(pos, {pos.x + 2.f, pos.y + side}, ImGui::GetColorU32(ImGuiCol_CheckMark));
    if (paused)
        ImGui::PushStyleColor(ImGuiCol_Text, style.Colors[ImGuiCol_TextDisabled]);
    if (textX < pos.x + labelWidth)
        ImGui::RenderTextEllipsis(draw, {textX, pos.y + (side - ImGui::GetTextLineHeight()) * .5f},
                                  {pos.x + labelWidth, pos.y + side}, pos.x + labelWidth, title.c_str(),
                                  nullptr, nullptr);
    if (paused)
        ImGui::PopStyleColor();
    draw->PopClipRect();
    if (ImGui::BeginDragDropSource()) {
        const DragRule drag{settings.active, i};
        ImGui::SetDragDropPayload(rulePayload, &drag, sizeof(drag));
        ImGui::TextUnformatted(title.c_str());
        ImGui::EndDragDropSource();
    }
    if (ImGui::IsItemHovered()) {
        if (!r.name.empty())
            ImGui::SetTooltip("%s\n%s", r.name.c_str(), label.c_str());
        else if (textX - pos.x + ImGui::CalcTextSize(title.c_str()).x > labelWidth)
            ImGui::SetTooltip("%s", title.c_str());
    }
    ImGui::SameLine(0, actionGap);
    drawRename(r, label);
    ImGui::SameLine(0, actionGap);
    if (actionButton(Action::Copy))
        duplicate = i;
    PluginUi::Tip(tr("Duplicate rule", "Дублировать правило"));
    ImGui::SameLine(0, actionGap);
    if (actionButton(Action::Delete))
        ImGui::OpenPopup("deleteRule");
    PluginUi::Tip(tr("Delete rule", "Удалить правило"));
    bool remove = false;
    if (ImGui::IsPopupOpen("deleteRule")) {
        const auto message = std::string(tr("Delete this rule?", "Удалить это правило?")) + "\n" + title;
        remove = PluginUi::ConfirmPopup("deleteRule", message.c_str(), tr("Delete", "Удалить"),
                                        tr("Cancel", "Отмена"));
    }
    ImGui::PopID();
    return remove;
}

}
