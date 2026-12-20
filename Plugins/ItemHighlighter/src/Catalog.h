#pragma once
#include "Profile.h"
#include <array>
#include <filesystem>
#include <map>
#include <optional>
#include <string_view>
#include <unordered_map>

namespace items {

inline constexpr int implicitGroup = 4;
inline constexpr char shieldsType[] = "Shields";
inline constexpr std::array shieldSubtypes{"Crest Shields", "Targes", "Tower Shields"};

inline bool isShieldSubtype(std::string_view category) {
    return std::find(shieldSubtypes.begin(), shieldSubtypes.end(), category) != shieldSubtypes.end();
}

using Text = std::array<std::string, 2>;

struct ModType {
    Text text;
    int sprite = -1;

    std::map<std::string, int> byId;
    std::unordered_map<uint32_t, int> byHash;
    std::set<int> tiers;
    std::string primaryStat;
    std::unordered_map<std::string, std::set<int>> byAffix;

    struct Range {
        int tier;
        std::vector<std::array<float, 2>> limits;
    };

    std::vector<Range> ranges;
    int generation = 0;
    int values = 1;
    std::optional<int> requiredFirstValue;
    std::vector<int> alternateFirstValues;
    bool passiveHash = false;
    bool allowEnchant = false;
    int valueOffset = 0;
    bool desecrated = false;
    bool corrupted = false;
    bool explicitOnly = false;
    std::array<float, 2> divisors{1, 1};
    std::array<int, 2> precision{2, 2};
};

struct Category {
    bool hasImplicits = false;
    std::string ru;
    std::vector<size_t> poolIds;
    std::map<std::string, Text> bases;
    std::set<std::string> grantedSkills;
    std::map<std::string, int> defences;
    std::map<std::string, ModType> mods;
    std::map<std::string, std::string> modifierAliases;
    std::unordered_map<std::string, std::vector<std::string>> groupsByStat;
    std::map<std::string, std::vector<std::string>> alternatives;
    std::unordered_map<std::string, int> sidesById;
    std::unordered_map<uint32_t, int> sidesByHash;
    std::set<std::string> desecratedIds;
    std::set<uint32_t> desecratedHashes;

    bool isDesecratedKey(const std::string& key) const;
};

struct Catalog {
    struct BaseDetails {
        int level;
        Text description;
        Text stats;
        int defence = 0;
    };

    struct UniqueItem {
        Text name, description, details;
        int sprite = -1;

        std::set<std::string> aliases;
        std::set<std::string> previousBases;

        std::set<std::string> bases;
        Category modifiers;
        std::set<std::string> skills;
        bool partial = false;

        bool matches(const std::string& path, const std::string& itemName) const {
            return !itemName.empty() && bases.contains(path) &&
                   (itemName == name[0] || itemName == name[1] || aliases.contains(itemName));
        }
    };

    std::map<std::string, UniqueItem> uniques;
    std::map<std::string, std::string> renamedVariants;

    std::unordered_map<std::string, BaseDetails> baseDetails;
    std::map<std::string, Text> grantedSkills;

    std::unordered_map<std::string, std::string> skillAliases;
    std::unordered_map<std::string, int> baseSprites, skillSprites, mechanics, typeSprites;
    int baseSprite(const std::string& path) const;
    int skillSprite(const std::string& id) const;
    std::set<std::string> availableSkills(const Rule& rule) const;
    bool normalizeSkill(Rule& rule) const;
    std::unordered_map<std::string, std::set<std::string>> skillsByBase;

    std::map<std::string, Category> categories;
    std::unordered_map<std::string, std::string> categoryOfBase;
    std::unordered_map<std::string, std::string> categoryByFolder;
    std::unordered_map<std::string, std::string> pathByDisplayName;
    std::vector<std::set<std::string>> modPools;
    std::unordered_map<std::string, size_t> poolByBase;

    std::map<std::string, std::string> resources;
    std::string steamBuild;
    const std::set<std::string>* poolFor(const std::string& base) const;
    const std::string& typeFor(const std::string& path) const;
    static std::string readSteamBuild(std::istream& manifest);
    int checkResources(std::istream& input) const;
    static Catalog load(const std::filesystem::path& path);
    bool migrateVariants(Rule& rule) const;
    const UniqueItem* selectedUnique(const Rule& rule) const;
    const Category& modifiersFor(const Rule& rule, const Category& fallback) const;
    bool offersUnique(const UniqueItem& unique, const Rule& rule) const;
    const std::string& canonicalSkill(const std::string& id) const;

    std::set<std::string> availablePoolMods(const Rule& rule) const;
};

}
