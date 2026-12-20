#pragma once
#include "game/Scanner.h"
#include "game/WellOfSouls.h"
#include "ui/ItemPicker.h"
#include "plugin_sdk/PluginUi.h"
#include <functional>
#include <d3d11.h>
#include <wrl/client.h>

namespace items {
class Highlighter final : public PluginSDK::Plugin {
  public:
    const char* GetName() const override;
    bool WantsOverlay() const override;
    void OnEnable(bool) override;
    void OnDisable() override;
    void SaveSettings() override;
    void DrawUI() override;
    void DrawSettings() override;

  private:
    ID3D11Device* iconDevice = nullptr;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> iconTexture;
    bool drawIcon(int sprite, ImVec2 pos, float size);
    void inlineIcon(int sprite, float size);
    void drawRuleImages(const Rule& rule, float size, int index = -1);
    void drawUniqueDetails(const Catalog::UniqueItem& item);
    Catalog catalog;
    Settings settings;
    Scanner scanner;
    WellOfSouls wellOfSouls;
    int ruleIndex = 0;
    int revealRuleGroup = 0;
    bool revealRuleInList = true, resetRuleEditorScroll = true;
    bool ru = false, loaded = false, dirty = false, badConfig = false, failedSave = false;
    bool backupLegacy = false;
    std::string search, nameInput;
    std::string configKey;
    struct ItemChoice {
        PluginSDK::InventoryItem item;
        std::string path, title;
    };
    std::vector<ItemChoice> itemChoices;
    Clock::time_point nextItemRead{};
    ItemDetails sourceItem;
    std::vector<size_t> sourceRollOrder;
    std::vector<ItemSkill> sourceSkills;
    std::string sourceBase, sourceTitle;
    uint64_t sourceArea = 0;
    enum class ConfigNotice { None, Copied, Imported, ExportFailed, InvalidKey, ImportFailed };
    ConfigNotice configNotice = ConfigNotice::None;
    std::vector<Choice> searchOptions;
    std::optional<bool> selectedRuleHasSkills;
    struct {
        const Category* category = nullptr;
        bool russian = false;
        ImFont* font = nullptr;
        float fontSize = 0, labelWidth = 0;
        std::vector<Choice> options;
        std::array<std::vector<size_t>, 8> groups;
    } basePicker;

    bool rename = false;

    Profile& profile() {
        return settings.profiles[settings.active];
    }

    void selectRule(int index, bool reveal = false) {
        selectedRuleHasSkills.reset();
        resetRuleEditorScroll |= ruleIndex != index || reveal;
        revealRuleInList |= reveal;
        if (reveal)
            revealRuleGroup = 0;
        ruleIndex = index;
    }

    void markProfileChanged() {
        selectedRuleHasSkills.reset();
        if (ruleIndex >= 0 && ruleIndex < static_cast<int>(profile().rules.size()))
            catalog.normalizeSkill(profile().rules[ruleIndex]);
        dirty = true;
        scanner.update(profile());
    }

    void bindImGui() {
        ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx()->ImGuiContext));
    }

    std::filesystem::path profilesPath() const {
        return DirectoryPath() / "config" / "profiles.json";
    }

    bool refreshSettingsRules(Settings& config);
    bool applyImportedSettings(Settings imported);
    std::string typeName(const std::string& key) const;
    std::string baseName(const Category& category, const std::string& path) const;
    std::string baseSummary(const Category& category, const Rule& r) const;
    std::string skillName(const std::string& id) const;
    std::vector<Choice> skillChoices(const Rule& rule) const;
    std::vector<Choice> baseChoices(const Category& c, const Rule& r) const;
    void chooseBases(Rule& r, const Category& c);
    bool select(const char* id, const std::string& preview, std::string& key,
                const std::function<std::vector<Choice>()>& options);
    void drawProfiles();
    void drawRulesTab();
    void drawRuleList(float height);
    bool drawRuleRow(Rule& rule, int index, bool paused, int& duplicate);
    bool drawRuleGroupRow(RuleGroup& group, size_t count);
    bool drawRuleGroupNamePopup(const char* popup, std::string& name);
    void drawRuleGroupPicker(Rule& rule);
    void drawRename(Rule& r, const std::string& label);
    void drawRuleEditor();
    void drawMods(Rule& r, const Category& c);
    void drawCompatibility();
    void drawDiagnosis(Rule& rule);
    bool showAllItems = false, pickedItem = false, skillsRead = false;
    int sourceLevel = 0;
    Clock::time_point nextCompatibilityCheck{};
    int resourcesState = 0;
    std::string currentBuild;
    void drawRuleConditions(Rule& r);
    void drawModifierGroup(Rule& r, const Category& category, int side);
    void drawStyle(Rule& rule);
    void refreshItemChoices(const Rule& rule, uint64_t area);
    void drawItemSource(Rule& rule, bool open);
    void drawMiscSettings();
    void drawConfigTransfer();

    const char* tr(const char* en, const char* russian) const {
        return ru ? russian : en;
    }
};
}
