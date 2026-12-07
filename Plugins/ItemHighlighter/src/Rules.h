#pragma once
#include "Catalog.h"
#include <cmath>
#include <compare>
#include <limits>
#include <optional>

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

inline bool fits(const ModType::Range& range, const Roll& roll) {
    if (range.limits.size() > roll.values.size())
        return false;
    for (size_t i = 0; i < range.limits.size(); ++i)
        if (!(roll.values[i] >= range.limits[i][0] && roll.values[i] <= range.limits[i][1]))
            return false;
    return true;
}

inline float displayStatValue(const ModType& type, float value, int component) {
    float divisor = type.divisors.at(component);
    if (divisor == 1)
        return value;
    const float scale = type.precision.at(component) == 1 ? 10.f : 100.f;
    return std::round(value / divisor * scale) / scale;
}

inline float displayRollValue(const ModType& type, const Roll& roll, int component) {
    return displayStatValue(type, roll.values.at(component + type.valueOffset), component);
}

inline std::optional<float> tierRollFloor(const Category& category, const Condition& condition) {
    if (condition.tier <= 0 || condition.component < 0)
        return {};
    std::optional<float> floor;
    auto include = [&](const std::string& id) {
        auto it = category.mods.find(id);
        if (it == category.mods.end() || condition.component >= it->second.values)
            return;
        const auto& mod = it->second;
        size_t index = condition.component + mod.valueOffset;
        for (const auto& range : mod.ranges) {
            if (range.tier != condition.tier || index >= range.limits.size())
                continue;
            const auto& [a, b] = range.limits[index];
            float low = std::min(displayStatValue(mod, a, condition.component),
                                 displayStatValue(mod, b, condition.component));
            if (!floor || low < *floor)
                floor = low;
        }
    };
    if (auto family = category.alternatives.find(condition.mod); family != category.alternatives.end())
        for (const auto& id : family->second)
            include(id);
    else
        include(condition.mod);
    return floor;
}

inline bool clampTierMinimum(const Category& category, Condition& condition) {
    if (!condition.useMin)
        return false;
    auto floor = tierRollFloor(category, condition);
    if (!floor || condition.minimum >= *floor)
        return false;
    condition.minimum = *floor;
    return true;
}

inline bool matchesPassiveHash(float value, int hash) {
    return value == hash || (hash >= 32768 && value == hash - 65536);
}

inline bool accepts(const Category& category, const ModType& type, const Condition& c, const Roll& roll,
                    int* matchedTier = nullptr) {
    if (c.useMin && (c.component < 0 || c.component >= type.values))
        return false;
    if (type.generation == implicitGroup) {
        if (!roll.implicitMod)
            return false;
        if (!type.byId.contains(roll.id) && !type.byHash.contains(roll.hash)) {
            if (type.primaryStat.empty() || type.primaryStat != roll.stat ||
                (!roll.id.empty() && roll.id != roll.stat && roll.id != roll.affix))
                return false;
            const auto group = category.groupsByStat.find(roll.stat);
            if (group == category.groupsByStat.end() ||
                std::count_if(group->second.begin(), group->second.end(), [&](const auto& key) {
                    return category.mods.at(key).generation == implicitGroup;
                }) != 1)
                return false;
        }
        if (matchedTier)
            *matchedTier = 0;
        return !c.tier && (!c.useMin || displayRollValue(type, roll, c.component) >= c.minimum);
    }
    if (roll.implicitMod || (type.explicitOnly && !roll.explicitMod))
        return false;
    if (type.generation == 3) {
        const bool readableSource = roll.explicitMod || (type.allowEnchant && roll.enchantMod);
        if (!readableSource || !type.byId.contains(roll.id))
            return false;
    }
    if (type.requiredFirstValue &&
        !(type.passiveHash ? matchesPassiveHash(roll.values[0], *type.requiredFirstValue)
                           : roll.values[0] == *type.requiredFirstValue) &&
        std::find(type.alternateFirstValues.begin(), type.alternateFirstValues.end(), roll.values[0]) ==
            type.alternateFirstValues.end())
        return false;
    if (c.useMin && !(displayRollValue(type, roll, c.component) >= c.minimum))
        return false;
    auto tierFits = [&](int tier) {
        if (matchedTier)
            *matchedTier = tier;
        return !c.tier || (tier > 0 && tier <= c.tier);
    };
    if (auto id = type.byId.find(roll.id); id != type.byId.end())
        return tierFits(id->second);
    if (auto hash = type.byHash.find(roll.hash); hash != type.byHash.end())
        return tierFits(hash->second);
    if (type.desecrated && !type.byAffix.contains(roll.affix))
        return false;
    if ((!roll.id.empty() && roll.id != roll.stat && roll.id != roll.affix) ||
        (roll.hash && category.sidesByHash.contains(roll.hash)) || type.primaryStat.empty() ||
        type.primaryStat != roll.stat || (roll.generation && roll.generation != type.generation))
        return false;
    const auto& groups = category.groupsByStat.at(roll.stat);
    if (groups.size() > 1) {
        int best = 0;
        size_t ties = 0;
        const ModType* chosen = nullptr;
        for (const auto& key : groups) {
            const auto& group = category.mods.at(key);
            if (group.generation == implicitGroup)
                continue;
            if (group.desecrated && !group.byAffix.contains(roll.affix))
                continue;
            if (roll.generation && roll.generation != group.generation)
                continue;
            bool rangeMatch = std::any_of(group.ranges.begin(), group.ranges.end(),
                                          [&](const auto& range) { return fits(range, roll); });
            int rank = (group.byAffix.contains(roll.affix) ? 2 : 0) + int(rangeMatch);
            if (!rank)
                continue;
            if (rank > best) {
                best = rank;
                chosen = &group;
                ties = 1;
            } else if (rank == best)
                ++ties;
        }
        if (chosen != &type || ties != 1)
            return false;
    }
    if (!c.tier && !matchedTier)
        return true;
    if (auto name = type.byAffix.find(roll.affix); name != type.byAffix.end() && name->second.size() == 1)
        return tierFits(*name->second.begin());
    int inferred = 0;
    for (auto& range : type.ranges) {
        if (!fits(range, roll))
            continue;
        if (inferred && inferred != range.tier)
            return tierFits(0);
        inferred = range.tier;
    }
    return tierFits(inferred);
}

inline bool fitsFreeSlots(const Rule& rule, const std::string& categoryKey, const Category& category,
                          int rarity, bool identified, const std::vector<Roll>& rolls) {
    if (rule.isUnique() || (!rule.minFreePrefixes && !rule.minFreeSuffixes))
        return true;
    if (!identified || (rarity != 1 && rarity != 2))
        return false;
    if (categoryKey == anyType)
        return false;
    const int capacity = rarity == 1 ? 1 : (categoryKey == "Jewels" || categoryKey == "Tablet" ? 2 : 3);
    int prefixCapacity = capacity, suffixCapacity = capacity;
    int prefixes = 0, suffixes = 0, unknown = 0;
    for (const auto& roll : rolls) {
        const bool desecrated =
            !roll.implicitMod && (category.desecratedIds.contains(roll.id) ||
                                  (roll.hash && category.desecratedHashes.contains(roll.hash)));
        if (!roll.explicitMod && !desecrated) {
            bool paired = roll.id.starts_with("RingImplicitPrefixSuffixAllowed") ||
                          roll.id.starts_with("AmuletImplicitPrefixSuffixAllowed");
            auto delta = [&](int component) {
                float v = roll.values[component];
                return std::isfinite(v) ? static_cast<int>(std::clamp(v, -6.f, 6.f)) : 0;
            };
            if (roll.stat == "local_maximum_suffixes_allowed_+") {
                suffixCapacity += delta(0);
                if (paired)
                    prefixCapacity += delta(1);
            } else if (paired || roll.stat == "local_maximum_prefixes_allowed_+") {
                prefixCapacity += delta(0);
                if (paired)
                    suffixCapacity += delta(1);
            }
            continue;
        }
        int side = roll.generation;
        if (side != 1 && side != 2) {
            int sides = 0;
            if (auto id = category.sidesById.find(roll.id);
                !roll.id.empty() && id != category.sidesById.end())
                sides |= id->second;
            if (auto hash = category.sidesByHash.find(roll.hash);
                roll.hash && hash != category.sidesByHash.end())
                sides |= hash->second;
            if (!sides && (roll.id.empty() || roll.id == roll.stat || roll.id == roll.affix)) {
                auto found = category.groupsByStat.find(roll.stat);
                if (found != category.groupsByStat.end())
                    for (const auto& key : found->second) {
                        int generation = category.mods.at(key).generation;
                        if (generation == 1 || generation == 2)
                            sides |= generation;
                    }
            }
            side = sides;
        }
        if (side == 1)
            ++prefixes;
        else if (side == 2)
            ++suffixes;
        else
            ++unknown;
    }
    return (!rule.minFreePrefixes || prefixCapacity - prefixes - unknown >= rule.minFreePrefixes) &&
           (!rule.minFreeSuffixes || suffixCapacity - suffixes - unknown >= rule.minFreeSuffixes);
}

using ModChoices = std::vector<std::vector<int>>;

inline std::optional<std::vector<int>> assignRolls(const Rule& rule, const ModChoices& choices,
                                                   const std::vector<unsigned>& allowed, unsigned role,
                                                   int minimum) {
    std::vector<int> owner(rule.conditions.size(), -1), used(choices.size(), -1);
    std::vector<int> visited(owner.size(), -1);
    auto assign = [&](auto&& self, int roll, int attempt) -> bool {
        for (int condition : choices[roll]) {
            if (visited[condition] == attempt)
                continue;
            visited[condition] = attempt;
            if (owner[condition] >= 0 && !self(self, owner[condition], attempt))
                continue;
            owner[condition] = roll;
            return true;
        }
        return false;
    };
    for (int j = 0; minimum > 0 && j < static_cast<int>(choices.size()); ++j) {
        if (!(allowed[j] & role) || choices[j].empty())
            continue;
        if (assign(assign, j, j)) {
            used[j] = j;
            --minimum;
        }
    }
    if (minimum > 0)
        return {};
    return used;
}

inline bool matchesDanger(const Rule& rule, const Category& category, const std::vector<Roll>& rolls) {
    if (rule.minDangerous <= 0 || rolls.size() < static_cast<size_t>(rule.minDangerous))
        return false;
    ModChoices choices(rolls.size());
    for (size_t i = 0; i < rule.conditions.size(); ++i) {
        const auto& c = rule.conditions[i];
        if (!c.enabled || c.role != ModRole::Dangerous)
            continue;
        auto found = category.mods.find(c.mod);
        if (found == category.mods.end())
            continue;
        for (size_t j = 0; j < rolls.size(); ++j)
            if (accepts(category, found->second, c, rolls[j]))
                choices[j].push_back(static_cast<int>(i));
    }
    return assignRolls(rule, choices, std::vector<unsigned>(rolls.size(), 1), 1, rule.minDangerous)
        .has_value();
}

struct RankValue {
    bool present = false;
    int tierOrder = 0;
    double value = 0;
    auto operator<=>(const RankValue&) const = default;
};

using Rank = std::vector<RankValue>;

struct RankHit {
    size_t roll;
    int tier;
    double value;
};

using RankingHits = std::map<std::string, std::vector<RankHit>>;

inline int groupTierCeiling(const Criterion& key, const Category& category) {
    int ceiling = 1;
    for (const auto& member : key.members) {
        auto it = category.mods.find(member);
        if (it != category.mods.end() && !it->second.tiers.empty())
            ceiling = std::max(ceiling, *it->second.tiers.rbegin());
    }
    return ceiling;
}

inline RankValue rankGroup(const Criterion& key, const Category& category, const RankingHits& hits,
                           size_t rollCount) {
    int ceiling = key.byTier ? groupTierCeiling(key, category) : 0;
    auto score = [&](const RankHit& hit) {
        return RankValue{true, key.byTier && hit.tier > 0 ? std::max(1, ceiling - hit.tier + 1) : 0,
                         hit.value};
    };
    auto add = [](RankValue total, const RankValue& next) {
        return RankValue{true, total.tierOrder + next.tierOrder, total.value + next.value};
    };
    std::vector<int> uses(rollCount);
    std::vector<const std::vector<RankHit>*> members, shared;
    for (const auto& id : key.members) {
        auto it = hits.find(id);
        if (it == hits.end() || it->second.empty())
            continue;
        members.push_back(&it->second);
        for (const auto& hit : it->second)
            ++uses[hit.roll];
    }
    RankValue total;
    for (const auto* member : members) {
        if (std::any_of(member->begin(), member->end(),
                        [&](const RankHit& hit) { return uses[hit.roll] > 1; })) {
            shared.push_back(member);
            continue;
        }
        RankValue best;
        for (const auto& hit : *member)
            best = std::max(best, score(hit));
        total = add(total, best);
    }
    if (shared.empty())
        return total;
    std::vector<bool> used(rollCount);
    std::pair<int, RankValue> best{-1, {}};
    auto assign = [&](auto&& self, size_t index, int assigned, RankValue value) -> void {
        if (assigned + static_cast<int>(shared.size() - index) < best.first)
            return;
        if (index == shared.size()) {
            best = std::max(best, std::pair{assigned, value});
            return;
        }
        for (const auto& hit : *shared[index]) {
            if (used[hit.roll])
                continue;
            used[hit.roll] = true;
            self(self, index + 1, assigned + 1, add(value, score(hit)));
            used[hit.roll] = false;
        }
        self(self, index + 1, assigned, value);
    };
    assign(assign, 0, 0, total);
    return best.second;
}

inline std::optional<int> matchColor(const Rule& rule, const Category& category,
                                     const std::vector<Roll>& rolls, Rank* rank = nullptr,
                                     const Category* rankingCategory = nullptr) {
    const int required = rule.minRequired;
    if (rank)
        rank->assign(rule.criteria.size(), {});
    if (required > static_cast<int64_t>(rolls.size()))
        return {};
    if (rule.conditions.empty()) {
        if (rank)
            rank->clear();
        return required ? std::nullopt : std::optional<int>(rule.color);
    }
    if (!rank && !required && !rule.minAdditional)
        return rule.color;
    ModChoices main(rolls.size()), extra(rolls.size());
    int mainCount = 0, extraCount = 0;
    RankingHits hits;
    std::vector<const ModType*> definitions;
    for (int i = 0; i < static_cast<int>(rule.conditions.size()); ++i) {
        const auto& c = rule.conditions[i];
        if (!c.enabled || c.role == ModRole::Dangerous)
            continue;
        if (c.role == ModRole::Additional && !rank && !rule.minAdditional)
            continue;
        definitions.clear();
        auto addDefinition = [&](const std::string& id) {
            if (auto def = category.mods.find(id); def != category.mods.end())
                definitions.push_back(&def->second);
        };
        if (rule.category == anyType && rankingCategory && rankingCategory->alternatives.contains(c.mod))
            for (const auto& id : rankingCategory->alternatives.at(c.mod))
                addDefinition(id);
        else
            addDefinition(c.mod);
        if (definitions.empty())
            continue;
        if (c.role == ModRole::Additional)
            ++extraCount;
        else
            ++mainCount;
        auto& choices = c.role == ModRole::Additional ? extra : main;
        std::vector<RankHit>* ranked = nullptr;
        bool needTier = false;
        if (rank)
            for (const auto& k : rule.criteria)
                if (k.uses(c.mod)) {
                    ranked = &hits[c.mod];
                    needTier |= k.byTier;
                }
        for (size_t j = 0; j < rolls.size(); ++j) {
            int tier = 0;
            auto matched = std::find_if(definitions.begin(), definitions.end(), [&](const ModType* def) {
                return accepts(category, *def, c, rolls[j], needTier ? &tier : nullptr);
            });
            if (matched == definitions.end())
                continue;
            choices[j].push_back(i);
            if (ranked) {
                const auto& type = **matched;
                float value = c.component < 0 || c.component >= type.values
                                  ? 0.f
                                  : displayRollValue(type, rolls[j], c.component);
                if (std::isfinite(value))
                    ranked->push_back({j, tier, value});
            }
        }
    }
    if (required > mainCount)
        return {};
    std::vector<unsigned> allowed(rolls.size(), 3);
    auto primary = assignRolls(rule, main, allowed, 1, rule.minRequired);
    if (!primary)
        return {};
    int limit = std::min<int64_t>(extraCount, static_cast<int64_t>(rolls.size()) - required);

    auto canUseBoth = [&](auto&& self, const std::vector<int>& usedMain, int minimum) -> bool {
        auto usedExtra = assignRolls(rule, extra, allowed, 2, minimum);
        if (!usedExtra)
            return false;
        for (size_t j = 0; j < rolls.size(); ++j) {
            if (usedMain[j] < 0 || (*usedExtra)[j] < 0)
                continue;
            allowed[j] = 1;
            bool found = self(self, usedMain, minimum);
            if (!found) {
                allowed[j] = 2;
                auto alternative = assignRolls(rule, main, allowed, 1, rule.minRequired);
                found = alternative && self(self, *alternative, minimum);
            }
            allowed[j] = 3;
            return found;
        }
        return true;
    };
    if (rank) {
        if (hits.empty())
            rank->clear();
        else
            for (size_t i = 0; i < rule.criteria.size(); ++i) {
                const auto& k = rule.criteria[i];
                if (k.group()) {
                    (*rank)[i] =
                        rankGroup(k, rankingCategory ? *rankingCategory : category, hits, rolls.size());
                    continue;
                }
                auto it = hits.find(k.mod);
                if (it != hits.end())
                    for (const auto& hit : it->second) {
                        int order = k.byTier ? (hit.tier ? -hit.tier : std::numeric_limits<int>::min()) : 0;
                        (*rank)[i] = std::max((*rank)[i], RankValue{true, order, hit.value});
                    }
            }
    }
    return rule.minAdditional > 0 && rule.minAdditional <= limit &&
                   canUseBoth(canUseBoth, *primary, rule.minAdditional)
               ? rule.additionalColor
               : rule.color;
}

inline bool usesCharacterLevel(const Rule& rule) {
    return rule.enabled && rule.usesLevelFilters() && (rule.level > 1 || rule.maxLevel < 100);
}

inline bool candidate(const Rule& rule, const std::string& category, const std::string& base, int level) {
    return rule.enabled && (!usesCharacterLevel(rule) || (level >= rule.level && level <= rule.maxLevel)) &&
           (rule.category == anyType || rule.category == category) &&
           (rule.bases.empty() || rule.bases.contains(base));
}

inline bool matchesCorruption(Corruption filter, std::optional<bool> corrupted) {
    return filter == Corruption::Any || (corrupted && *corrupted == (filter == Corruption::Corrupted));
}

}
