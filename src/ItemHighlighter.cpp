#include "Highlighter.h"
#define ITEM_HIGHLIGHTER_NAME "Item Highlighter"
POEFIXER_PLUGIN_INFO(
    "ItemHighlighter", ITEM_HIGHLIGHTER_NAME, "1.4.4", "Item Highlighter",
    "Highlight matching items in inventory, stash and shops.")

namespace items {
namespace fs = std::filesystem;
void drawStar(ImDrawList* dl, ImVec2 center, float radius) {
    ImVec2 points[10];
    for (int i = 0; i < 10; ++i) {
        float angle = (i - 2.5f) * 0.62831853f;
        float r = (i % 2 == 0) ? radius : radius * .46f;
        points[i] = {center.x + r * std::cos(angle), center.y + r * std::sin(angle)};
    }
    dl->AddCircleFilled(center, radius + 1, IM_COL32(23, 20, 16, 215));
    dl->AddConcavePolyFilled(points, 10, IM_COL32(255, 209, 71, 255));
}

const char* Highlighter::GetName() const {
    return ITEM_HIGHLIGHTER_NAME;
}
bool Highlighter::WantsOverlay() const {
    return true;
}
void Highlighter::OnEnable(bool) {
    basePicker = {};
    searchOptions.clear();
    scanner.stop();
    loaded = false;
    dirty = false;
    badConfig = false;
    failedSave = false;
    last = {};
    ruleIndex = 0;
    if (!HostCompatible())
        return;
    ru = ctx()->Lang.UiLanguage() == "ru";
    try {
        catalog = Catalog::load(DirectoryPath() / "catalog.json");
    } catch (const std::exception&) {
        ctx()->Log.Error("Item Highlighter: catalog.json missing or unreadable");
        return;
    }
    settings = Settings::example(ru);
    try {
        if (fs::exists(file())) {
            std::ifstream in(file());
            auto saved = json::parse(in).get<Settings>();
            saved.validate();
            for (auto& profile : saved.profiles)
                for (auto& rule : profile.rules) {
                    catalog.migrateVariants(rule);
                    if (auto it = catalog.categories.find(rule.category); it != catalog.categories.end())
                        for (auto& cond : rule.conditions)
                            if (clampTierMinimum(catalog.modifiersFor(rule, it->second), cond))
                                dirty = true;
                }
            settings = std::move(saved);
        }
    } catch (const std::exception&) {
        badConfig = true;
        ctx()->Log.Warn("Item Highlighter: invalid profiles.json; keeping original");
    }
    loaded = true;
    scanner.start(ctx(), catalog, profile());
}
void Highlighter::OnDisable() {
    iconTextures.clear();
    iconDevice = nullptr;
    scanner.stop();
    SaveSettings();
    loaded = false;
    last = {};
}
void Highlighter::SaveSettings() {
    if (!loaded || !dirty)
        return;
    try {
        fs::create_directories(file().parent_path());
        if (badConfig) {
            auto backup = file();
            backup +=
                L".backup-" + std::to_wstring(std::chrono::system_clock::now().time_since_epoch().count());
            fs::copy_file(file(), backup);
            badConfig = false;
        }
        auto tmp = file();
        tmp += L".tmp";
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out.exceptions(std::ios::badbit | std::ios::failbit);
        out << json(settings).dump(2);
        out.close();
        if (!MoveFileExW(tmp.c_str(), file().c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("replace failed");
        failedSave = false;
        dirty = false;
    } catch (const std::exception&) {
        failedSave = true;
    }
}
void Highlighter::DrawUI() {
    if (!loaded || !ctx()->ImGuiContext)
        return;
    bind();
    if (!ctx()->Game.IsInGame() || !ctx()->Game.IsForeground() || ctx()->Game.IsHostAutomationActive()) {
        last.reset();
        return;
    }
    auto size = ImGui::GetIO().DisplaySize;
    last = scanner.tick(size.x, size.y, ctx()->Game.GetAreaChangeCounter());
    if (!last)
        return;
    auto* dl = ctx()->Game.IsMenuVisible() ? ImGui::GetBackgroundDrawList() : ImGui::GetForegroundDrawList();
    auto origin = ImGui::GetMainViewport()->Pos;
    const int fillAlpha = highlightAlpha(settings.fillTransparency);
    const int borderAlpha = highlightAlpha(settings.borderTransparency);
    for (auto& box : last->boxes) {
        auto& b = box.rect;
        int color = box.color;
        ImVec2 a(origin.x + b.x + 1, origin.y + b.y + 1),
            end(origin.x + b.x + b.w - 1, origin.y + b.y + b.h - 1);
        if (fillAlpha)
            dl->AddRectFilled(a, end, rgba(color, fillAlpha));
        if (borderAlpha)
            dl->AddRect(a, end, rgba(color, borderAlpha), 2.f, 2.4f);
        if (box.best) {
            float radius = std::min({ImGui::GetFontSize() * .7f, b.w * .22f, b.h * .22f});
            drawStar(dl, {end.x - radius - 2, a.y + radius + 2}, radius);
        }
    }
}
void Highlighter::DrawSettings() {
    if (!ctx()->ImGuiContext)
        return;
    bind();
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
    profiles();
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
            list();
            if (columns) {
                ImGui::Spacing();
                preview();
                ImGui::TableNextColumn();
            } else
                ImGui::Spacing();
            editor();
            if (!columns) {
                ImGui::Spacing();
                preview();
            }
            if (columns)
                ImGui::EndTable();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(tr("Display###display", "Отображение###display"))) {
            display();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
}
}
extern "C" PLUGIN_API PluginSDK::Plugin* CreatePlugin() {
    return new items::Highlighter();
}
extern "C" PLUGIN_API void DestroyPlugin(PluginSDK::Plugin* p) {
    delete p;
}
