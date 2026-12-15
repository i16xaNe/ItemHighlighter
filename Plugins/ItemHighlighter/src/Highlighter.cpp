#include "Highlighter.h"
#include "ui/ItemIcons.h"
#include <fstream>

namespace items {

namespace fs = std::filesystem;
namespace {

fs::path backupPath(fs::path path) {
    path += L".backup-" + std::to_wstring(std::chrono::system_clock::now().time_since_epoch().count());
    return path;
}

void writeSettings(const fs::path& path, const Settings& settings, bool replace = true) {
    fs::create_directories(path.parent_path());
    auto temporary = path;
    temporary += L".tmp";
    try {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out.exceptions(std::ios::badbit | std::ios::failbit);
        json data = settings;
        data["version"] = settings.fileVersion();
        out << data.dump(2);
        out.close();
        const DWORD flags = MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0);
        if (!MoveFileExW(temporary.c_str(), path.c_str(), flags))
            throw std::runtime_error("replace failed");
    } catch (const std::exception&) {
        std::error_code error;
        fs::remove(temporary, error);
        throw;
    }
}

}

const char* Highlighter::GetName() const {
    return PluginSDK_GetInfo()->name;
}

bool Highlighter::WantsOverlay() const {
    return true;
}

void Highlighter::OnEnable(bool) {
    basePicker = {};
    searchOptions.clear();
    scanner.stop();
    wellOfSouls = {};
    loaded = false;
    dirty = false;
    badConfig = false;
    failedSave = false;
    configNotice = ConfigNotice::None;
    configKey.clear();
    last = {};
    selectRule(0, true);
    if (!HostCompatible())
        return;
    ru = ctx()->Lang.UiLanguage() == "ru";
    try {
        catalog = Catalog::load(DirectoryPath() / "catalog.json");
        for (auto& [slug, item] : catalog.uniques) {
            if (item.icon.empty() && !item.bases.empty()) {
                auto category = catalog.categoryOfBase.find(*item.bases.begin());
                if (category != catalog.categoryOfBase.end())
                    item.icon = typeIcon(category->second);
            }
        }
    } catch (const std::exception&) {
        ctx()->Log.Error("Item Highlighter: catalog.json missing or unreadable");
        return;
    }
    settings = {};
    settings.profiles.push_back(Profile{"Default"});
    try {
        if (fs::exists(profilesPath())) {
            std::ifstream in(profilesPath());
            auto saved = json::parse(in).get<Settings>();
            saved.validate();
            dirty = refreshSettingsRules(saved);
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
    wellOfSouls = {};
    SaveSettings();
    loaded = false;
    last = {};
    configKey.clear();
}

bool Highlighter::refreshSettingsRules(Settings& config) {
    bool changed = false;
    for (auto& profile : config.profiles)
        for (auto& rule : profile.rules) {
            changed |= catalog.migrateVariants(rule);
            if (auto it = catalog.categories.find(rule.category); it != catalog.categories.end()) {
                const auto& mods = catalog.modifiersFor(rule, it->second);
                for (auto& condition : rule.conditions) {
                    auto def = mods.mods.find(condition.mod);
                    if (condition.component && def != mods.mods.end() && def->second.values == 1) {
                        condition.component = 0;
                        changed = true;
                    }
                    changed |= clampTierMinimum(mods, condition);
                }
            }
        }
    return changed;
}

bool Highlighter::applyImportedSettings(Settings imported) {
    refreshSettingsRules(imported);
    const auto path = profilesPath();
    try {
        if (badConfig)
            fs::copy_file(path, backupPath(path));
        writeSettings(backupPath(path), settings, false);
        writeSettings(path, imported);
    } catch (const std::exception&) {
        return false;
    }

    settings = std::move(imported);
    badConfig = false;
    failedSave = false;
    selectRule(0, true);
    basePicker = {};
    search.clear();
    searchOptions.clear();
    nameInput.clear();
    groupDraft = {};
    editGroupIndex = -1;
    rename = false;
    wellOfSouls.hide();
    markProfileChanged(true);
    dirty = false;
    return true;
}

void Highlighter::SaveSettings() {
    if (!loaded || !dirty)
        return;
    try {
        const auto path = profilesPath();
        if (badConfig) {
            fs::copy_file(path, backupPath(path));
            badConfig = false;
        }
        writeSettings(path, settings);
        failedSave = false;
        dirty = false;
    } catch (const std::exception&) {
        failedSave = true;
    }
}

}
