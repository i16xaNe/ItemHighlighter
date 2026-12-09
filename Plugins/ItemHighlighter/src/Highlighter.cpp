#include "Highlighter.h"
#include <fstream>

namespace items {

namespace fs = std::filesystem;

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
    settings = {};
    settings.profiles.push_back(Profile{tr("Default", "Основной")});
    try {
        if (fs::exists(profilesPath())) {
            std::ifstream in(profilesPath());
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
    wellOfSouls = {};
    SaveSettings();
    loaded = false;
    last = {};
}

void Highlighter::SaveSettings() {
    if (!loaded || !dirty)
        return;
    try {
        fs::create_directories(profilesPath().parent_path());
        if (badConfig) {
            auto backup = profilesPath();
            backup +=
                L".backup-" + std::to_wstring(std::chrono::system_clock::now().time_since_epoch().count());
            fs::copy_file(profilesPath(), backup);
            badConfig = false;
        }
        auto tmp = profilesPath();
        tmp += L".tmp";
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out.exceptions(std::ios::badbit | std::ios::failbit);
        out << json(settings).dump(2);
        out.close();
        if (!MoveFileExW(tmp.c_str(), profilesPath().c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("replace failed");
        failedSave = false;
        dirty = false;
    } catch (const std::exception&) {
        failedSave = true;
    }
}

}
