#pragma once
#include "Catalog.h"
#include <compare>

namespace items {
struct Roll {
    std::string id;
    uint32_t hash;
    std::array<float, 2> values;
    std::string stat, affix;
    int generation = 0;
    bool explicitMod = true;
    bool implicitMod = false;
    bool enchantMod = false;
    bool operator==(const Roll&) const = default;
};

struct RankValue {
    bool present = false;
    int tierOrder = 0;
    double value = 0;
    auto operator<=>(const RankValue&) const = default;
};

using Rank = std::vector<RankValue>;

float displayStatValue(const ModType& type, float value, int component);
float displayRollValue(const ModType& type, const Roll& roll, int component);
std::optional<std::array<float, 2>> tierRollRange(const Category& category, const std::string& id,
                                                 int tier, int component);
bool clampTierMinimum(const Category& category, Condition& condition);
bool accepts(const Category& category, const ModType& type, const Condition& c, const Roll& roll,
             int* matchedTier = nullptr);
bool fitsFreeSlots(const Rule& rule, const std::string& categoryKey, const Category& category, int rarity,
                   bool identified, const std::vector<Roll>& rolls);
bool matchesDanger(const Rule& rule, const Category& category, const std::vector<Roll>& rolls);
int possibleRequired(const Rule& rule, const Category& category);
int groupTierCeiling(const Criterion& key, const Category& category);
std::optional<int> matchColor(const Rule& rule, const Category& category, const std::vector<Roll>& rolls,
                              Rank* rank = nullptr, const Category* rankingCategory = nullptr);
bool usesCharacterLevel(const Rule& rule);
bool candidate(const Rule& rule, const std::string& category, const std::string& base, int level);
bool matchesCorruption(Corruption filter, std::optional<bool> corrupted);
}
