#pragma once
#include "nlohmann/json.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <set>
#include <string>
#include <vector>

namespace items {
using json = nlohmann::json;
inline constexpr char anyType[] = "Any";
enum class ModRole { Required, Additional, Dangerous };
enum class Corruption { Any, Corrupted, Uncorrupted };

struct Condition {
    std::string mod;
    int tier = 0;
    bool useMin = false;
    float minimum = 0;
    int component = 0;
    ModRole role = ModRole::Required;
    bool enabled = true;
    NLOHMANN_DEFINE_TYPE_INTRUSIVE_ONLY_SERIALIZE(Condition, mod, tier, useMin, minimum, component, role,
                                                  enabled)

    friend void from_json(const json& j, Condition& c) {
        c.mod = j.value("mod", std::string{});
        c.tier = j.value("tier", 0);
        c.useMin = j.value("useMin", false);
        c.minimum = j.value("minimum", 0.f);
        c.component = j.value("component", 0);
        c.enabled = j.value("enabled", true);
        int role = j.value("role", j.value("additional", false) ? 1 : 0);
        c.role = role >= 0 && role <= 2 ? static_cast<ModRole>(role) : ModRole::Required;
    }
};

struct Criterion {
    std::string mod;
    bool byTier = false;
    std::set<std::string> members;
    std::string name;

    bool group() const {
        return mod.empty();
    }

    bool uses(const std::string& id) const {
        return group() ? members.contains(id) : mod == id;
    }
    NLOHMANN_DEFINE_TYPE_INTRUSIVE_WITH_DEFAULT(Criterion, mod, byTier, members, name)
};

struct Rule {
    static constexpr int maxMods = 6, maxFreePerSide = 3;
    std::string category = anyType;
    std::set<std::string> bases;
    int level = 1, minRequired = 0, minAdditional = 1;
    bool enabled = true;
    std::vector<Condition> conditions;
    int maxLevel = 100, rarity = -1;
    Corruption corruption = Corruption::Any;
    static constexpr int itemLevelCap = 100;
    static constexpr int skillLevelCap = 20;
    static constexpr char anyGrantedSkill[] = "*";
    int minItemLevel = 0;
    int minGrantedSkillLevel = 0;
    std::string grantedSkill;
    int minFreePrefixes = 0, minFreeSuffixes = 0;
    int color = 0x5BB1FF;
    int additionalColor = 0xFFB020;
    int minDangerous = 1, dangerColor = 0xFF0000;
    bool markBest = false;
    std::vector<Criterion> criteria;
    std::string name;
    std::string uniqueItem;
    int groupId = 0;

    void removeCriterionMod(const std::string& id) {
        std::erase_if(criteria, [&](Criterion& key) {
            if (!key.group())
                return key.mod == id;
            key.members.erase(id);
            return key.members.empty();
        });
    }

    bool isUnique() const {
        return rarity == 3;
    }

    bool usesLevelFilters() const {
        return !isUnique() && category != "Waystones" && category != "Tablet";
    }

    void clampMinima() {
        minDangerous = std::clamp(minDangerous, 0, maxMods);
        minRequired = std::clamp(minRequired, 0, maxMods);
        minAdditional = std::clamp(minAdditional, 0, maxMods - minRequired);
        minFreePrefixes = std::clamp(minFreePrefixes, 0, maxFreePerSide);
        minFreeSuffixes = std::clamp(minFreeSuffixes, 0, maxFreePerSide);
    }

    void normalizeModifiers() {
        std::set<std::string> keys;
        // After a catalog migration two old IDs may resolve to the same modifier.
        // Do not let a disabled copy mask a later enabled condition.
        std::set<std::string> active;
        for (const auto& c : conditions)
            if (c.enabled)
                active.insert(c.mod);
        std::array<bool, 3> mergedRoles{};
        std::erase_if(conditions, [&](const Condition& condition) {
            if (!condition.enabled && active.contains(condition.mod))
                return true;
            const bool duplicate = !keys.insert(condition.mod).second;
            if (duplicate && condition.enabled)
                mergedRoles[static_cast<size_t>(condition.role)] = true;
            return duplicate;
        });
        if (std::any_of(mergedRoles.begin(), mergedRoles.end(), [](bool merged) { return merged; })) {
            std::array<int, 3> enabled{};
            for (const auto& condition : conditions)
                if (condition.enabled)
                    ++enabled[static_cast<size_t>(condition.role)];
            auto limitMerged = [&](ModRole role, int& minimum) {
                const auto i = static_cast<size_t>(role);
                if (mergedRoles[i])
                    minimum = std::min(minimum, enabled[i]);
            };
            limitMerged(ModRole::Required, minRequired);
            limitMerged(ModRole::Additional, minAdditional);
            limitMerged(ModRole::Dangerous, minDangerous);
        }
        std::set<std::string> seen;
        std::erase_if(criteria, [&](Criterion& criterion) {
            if (criterion.group()) {
                std::erase_if(criterion.members, [&](const std::string& id) { return !keys.contains(id); });
                return criterion.members.empty();
            }
            return !keys.contains(criterion.mod) || !seen.insert(criterion.mod).second;
        });
        clampMinima();
        for (auto& condition : conditions) {
            condition.component = std::clamp(condition.component, 0, 1);
            if (condition.role == ModRole::Dangerous && category != "Waystones")
                condition.role = ModRole::Required;
        }
    }

    NLOHMANN_DEFINE_TYPE_INTRUSIVE_ONLY_SERIALIZE(Rule, category, bases, level, minRequired, minAdditional,
                                                  enabled, conditions, maxLevel, rarity, minItemLevel,
                                                  minFreePrefixes, minFreeSuffixes, color, additionalColor,
                                                  markBest, criteria, minDangerous, dangerColor, name,
                                                  uniqueItem, grantedSkill, minGrantedSkillLevel, corruption,
                                                  groupId)

    friend void from_json(const json& j, Rule& rule) {
        Rule r;
        r.name = j.value("name", std::string{});
        r.groupId = j.value("groupId", 0);
        r.category = j.value("category", std::string("Boots"));
        if (j.contains("bases"))
            j.at("bases").get_to(r.bases);
        else if (auto legacy = j.value("base", std::string{}); !legacy.empty())
            r.bases.insert(legacy);
        r.bases.erase("");
        r.level = j.value("level", r.level);
        r.minItemLevel = std::clamp(j.value("minItemLevel", 0), 0, itemLevelCap);
        r.grantedSkill = j.value("grantedSkill", std::string{});
        r.minGrantedSkillLevel =
            r.grantedSkill.empty() ? 0 : std::clamp(j.value("minGrantedSkillLevel", 0), 0, skillLevelCap);
        r.maxLevel = j.value("maxLevel", r.maxLevel);
        r.enabled = j.value("enabled", r.enabled);
        r.conditions = j.value("conditions", r.conditions);
        if (j.contains("minRequired"))
            j.at("minRequired").get_to(r.minRequired);
        else if (!r.conditions.empty())
            r.minRequired = std::clamp(j.value("needed", 1), 1, static_cast<int>(r.conditions.size()));
        r.minAdditional = j.value("minAdditional", r.minAdditional);
        r.rarity = j.value("rarity", r.rarity);
        const int corruption = j.value("corruption", 0);
        if (corruption == static_cast<int>(Corruption::Corrupted) ||
            corruption == static_cast<int>(Corruption::Uncorrupted))
            r.corruption = static_cast<Corruption>(corruption);
        if (r.rarity == 3)
            r.uniqueItem = j.value("uniqueItem", std::string{});
        r.minFreePrefixes = j.value("minFreePrefixes", 0);
        r.minFreeSuffixes = j.value("minFreeSuffixes", 0);
        r.color = j.value("color", r.color);
        r.minDangerous = j.value("minDangerous", r.minDangerous);
        r.dangerColor = j.value("dangerColor", r.dangerColor);
        r.additionalColor = j.value("additionalColor", r.additionalColor);
        r.markBest = j.value("markBest", false);
        r.criteria = j.value("criteria", r.criteria);
        rule = std::move(r);
    }
};

struct RuleGroup {
    int id = 0;
    std::string name;
    bool enabled = true;
    bool collapsed = false;
    NLOHMANN_DEFINE_TYPE_INTRUSIVE_WITH_DEFAULT(RuleGroup, id, name, enabled, collapsed)
};

struct Profile {
    std::string name;
    std::vector<Rule> rules;
    std::array<bool, 3> scopes{true, true, true};
    std::vector<RuleGroup> ruleGroups;
    NLOHMANN_DEFINE_TYPE_INTRUSIVE_WITH_DEFAULT(Profile, name, rules, scopes, ruleGroups)

    RuleGroup* findRuleGroup(int id) {
        auto found = std::find_if(ruleGroups.begin(), ruleGroups.end(),
                                  [=](const RuleGroup& group) { return group.id == id; });
        return found == ruleGroups.end() ? nullptr : &*found;
    }

    int addRuleGroup(std::string name) {
        int id = 1;
        for (const auto& group : ruleGroups)
            if (group.id >= id && group.id < std::numeric_limits<int>::max())
                id = group.id + 1;
        if (findRuleGroup(id)) {
            id = 1;
            while (findRuleGroup(id))
                ++id;
        }
        ruleGroups.push_back({id, std::move(name)});
        return id;
    }

    void removeRuleGroup(int id) {
        std::erase_if(ruleGroups, [=](const RuleGroup& group) { return group.id == id; });
        for (auto& rule : rules)
            if (rule.groupId == id)
                rule.groupId = 0;
    }

    void duplicateRule(size_t index, const std::string& title) {
        auto copy = rules.at(index);
        copy.name = title;
        rules.insert(rules.begin() + index + 1, std::move(copy));
    }

    void normalizeRuleGroups() {
        std::set<int> groups;
        std::erase_if(ruleGroups, [&](const RuleGroup& group) {
            return group.id <= 0 || !groups.insert(group.id).second;
        });
        for (auto& rule : rules)
            if (!groups.contains(rule.groupId))
                rule.groupId = 0;
    }
};

struct Settings {
    static constexpr int groupedVersion = 3;
    int version = 2, active = 0, language = 0;
    std::vector<Profile> profiles;
    int fillTransparency = 89, borderTransparency = 2;
    static constexpr float defaultBorderWidth = 2.4f;
    float borderWidth = defaultBorderWidth;
    bool wellOfSoulsTiers = false;
    NLOHMANN_DEFINE_TYPE_INTRUSIVE_WITH_DEFAULT(Settings, version, active, language, profiles,
                                                fillTransparency, borderTransparency, wellOfSoulsTiers,
                                                borderWidth)

    int fileVersion() const {
        return std::any_of(profiles.begin(), profiles.end(),
                           [](const Profile& p) { return !p.ruleGroups.empty(); }) ? groupedVersion : 2;
    }

    void validate() {
        if (version < 1 || version > groupedVersion || profiles.empty())
            throw std::runtime_error("invalid settings");
        active = std::clamp(active, 0, static_cast<int>(profiles.size()) - 1);
        language = std::clamp(language, 0, 2);
        fillTransparency = std::clamp(fillTransparency, 0, 100);
        borderTransparency = std::clamp(borderTransparency, 0, 100);
        borderWidth = std::isfinite(borderWidth) ? std::clamp(borderWidth, 0.f, 10.f) : defaultBorderWidth;
        for (auto& p : profiles) {
            p.normalizeRuleGroups();
            for (auto& r : p.rules) {
                r.level = std::clamp(r.level, 1, 100);
                r.maxLevel = std::clamp(r.maxLevel, r.level, 100);
                if (r.rarity < -1 || r.rarity > 3)
                    r.rarity = -1;
                if (r.color < 0 || r.color > 0xFFFFFF)
                    r.color = Rule{}.color;
                if (r.dangerColor < 0 || r.dangerColor > 0xFFFFFF)
                    r.dangerColor = Rule{}.dangerColor;
                if (r.additionalColor < 0 || r.additionalColor > 0xFFFFFF)
                    r.additionalColor = Rule{}.additionalColor;
                r.normalizeModifiers();
            }
        }
        version = fileVersion();
    }
};

}
