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
    Catalog catalog;
    Settings settings;
    Scanner scanner;
    WellOfSouls wellOfSouls;
    std::shared_ptr<const Frame> last;
    int ruleIndex = 0;
    int revealRuleGroup = 0;
    bool revealRuleInList = true, resetRuleEditorScroll = true;
    bool ru = false, loaded = false, dirty = false, badConfig = false, failedSave = false;
    std::string search, nameInput;
    std::string configKey;
    enum class ConfigNotice { None, Copied, Imported, ExportFailed, InvalidKey, ImportFailed };
    ConfigNotice configNotice = ConfigNotice::None;
    std::vector<Choice> searchOptions;
    ID3D11Device* iconDevice = nullptr;

    struct IconTexture {
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
        int width = 0, height = 0;
    };

    std::unordered_map<std::string, IconTexture> iconTextures;
    void drawModIcon(const std::string& icon, ImVec2 pos, float size, int sprite = -1);
    void drawRuleIcon(const Rule& rule, ImVec2 pos, float size);
    void drawInlineModIcon(const std::string& icon, int sprite = -1);
    void drawUniqueTooltip(const Catalog::UniqueItem& item);

    struct {
        const Category* category = nullptr;
        bool russian = false;
        ImFont* font = nullptr;
        float fontSize = 0, labelWidth = 0;
        std::vector<Choice> options;
        std::array<std::vector<size_t>, 8> groups;
    } basePicker;

    Criterion groupDraft;
    int editGroupIndex = -1;
    bool rename = false;

    Profile& profile() {
        return settings.profiles[settings.active];
    }

    void selectRule(int index, bool reveal = false) {
        resetRuleEditorScroll |= ruleIndex != index || reveal;
        revealRuleInList |= reveal;
        if (reveal)
            revealRuleGroup = 0;
        ruleIndex = index;
    }

    void markProfileChanged(bool resetWinners = false) {
        dirty = true;
        scanner.update(profile(), resetWinners);
        last = {};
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
    std::vector<Choice> skillChoices(const Rule& rule, const Category& category) const;
    std::vector<Choice> baseChoices(const Category& c, const Rule& r) const;
    void chooseBases(Rule& r, const Category& c);
    bool select(const char* id, const std::string& preview, std::string& key,
                const std::function<std::vector<Choice>()>& options, const std::string& previewIcon = {},
                int previewSprite = -1);
    void drawProfiles();
    void drawRulesTab();
    void drawRuleList(float height);
    bool drawRuleRow(Rule& rule, int index, bool paused, int& duplicate);
    bool drawRuleGroupRow(RuleGroup& group, size_t count);
    bool drawRuleGroupNamePopup(const char* popup, std::string& name);
    void drawRuleGroupPicker(Rule& rule);
    void drawRuleColors(Rule& r, float filterWidth, float paletteY, float available);
    void drawRuleEditor();
    void drawRuleConditions(Rule& r);
    void drawModifierGroup(Rule& r, const Category& category, int side);
    const char* criterionName(const Category& cat, const std::string& key) const;
    const char* rankLabel(const Category& cat, const Criterion& key) const;
    void drawGroupMembers(const Category& cat, const Rule& rule, const Criterion& group);
    void drawGroupPopup(Rule& r, const Category& cat, const std::vector<Choice>& choices, bool focusName);
    void drawRankingEditor(Rule& r, const Category& cat);
    void drawRankingPreview(const Rule& r, const Category& cat);
    void drawItemPreview();
    void drawDisplaySettings();
    void drawMiscSettings();
    void drawConfigTransfer();

    const char* tr(const char* en, const char* russian) const {
        return ru ? russian : en;
    }
};
}
