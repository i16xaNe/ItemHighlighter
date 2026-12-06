#pragma once
#include "Scanner.h"
#include "RuleColor.h"
#include "plugin_sdk/PluginUi.h"
#include <functional>
#include <d3d11.h>
#include <wrl/client.h>

namespace items {
struct ModifierSection;
struct Choice {
    std::string id, label;
    std::string icon;
    const Catalog::UniqueItem* unique = nullptr;
    const ModifierSection* section = nullptr;
    int sprite = -1;
};
const ModifierSection* modifierSection(const ModType& mod);
void drawStar(ImDrawList* dl, ImVec2 center, float radius);
class Highlighter final : public PluginSDK::Plugin {
    Catalog catalog;
    Settings settings;
    Scanner scanner;
    std::shared_ptr<const Frame> last;
    int ruleIndex = 0;
    bool ru = false, loaded = false, dirty = false, badConfig = false, failedSave = false;
    std::string search, nameInput;
    std::vector<Choice> searchOptions;
    ID3D11Device* iconDevice = nullptr;
    struct IconTexture {
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
        int width = 0, height = 0;
    };
    std::unordered_map<std::string, IconTexture> iconTextures;
    void drawModIcon(const std::string& icon, ImVec2 pos, float size, int sprite = -1);
    void drawRuleIcon(const Rule& rule, ImVec2 pos, float size);
    void modIconBeforeText(const std::string& icon, int sprite = -1);
    void uniqueTooltip(const Catalog::UniqueItem& item);
    struct {
        const Category* category = nullptr;
        bool russian = false;
        ImFont* font = nullptr;
        float fontSize = 0, labelWidth = 0;
        std::vector<Choice> options;
    } basePicker;
    Criterion groupDraft;
    int editGroupIndex = -1;
    bool rename = false;
    const char* tr(const char* en, const char* russian) const {
        return ru ? russian : en;
    }
    Profile& profile() {
        return settings.profiles[settings.active];
    }
    void changed(bool resetWinners = false) {
        dirty = true;
        scanner.update(profile(), resetWinners);
        last = {};
    }
    void bind() {
        ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx()->ImGuiContext));
    }
    std::filesystem::path file() const {
        return DirectoryPath() / "config" / "profiles.json";
    }
    std::string typeName(const std::string& key) const;
    std::string baseName(const Category& category, const std::string& path) const;
    std::string baseSummary(const Category& category, const Rule& r) const;
    std::string skillName(const std::string& id) const;
    std::vector<Choice> skillChoices(const Rule& rule, const Category& category) const;
    std::vector<Choice> baseChoices(const Category& c, const Rule& r) const;
    void chooseBases(Rule& r, const Category& c);
    bool select(const char* id, const std::string& preview, std::string& key,
                const std::function<std::vector<Choice>()>& options, const std::string& previewIcon = {}, int previewSprite = -1);
    void profiles();
    void list();
    void ruleColors(Rule& r, float filterWidth, float paletteY, float available);
    void editor();
    void conditions(Rule& r);
    void modifierGroup(Rule& r, const Category& category, int side);
    const char* criterionName(const Category& cat, const std::string& key) const;
    const char* rankLabel(const Category& cat, const Criterion& key) const;
    void groupMemberList(const Category& cat, const Rule& rule, const Criterion& group);
    void groupPopup(Rule& r, const Category& cat, const std::vector<Choice>& choices, bool focusName);
    void rankingEditor(Rule& r, const Category& cat);
    void rankingPreview(const Rule& r, const Category& cat);
    void preview();
    void display();
  public:
    const char* GetName() const override;
    bool WantsOverlay() const override;
    void OnEnable(bool) override;
    void OnDisable() override;
    void SaveSettings() override;
    void DrawUI() override;
    void DrawSettings() override;
};
}
