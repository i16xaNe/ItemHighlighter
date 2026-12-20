#pragma once
#include <map>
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
    bool exact() const {
        return mod.starts_with("fixer/");
    }

    NLOHMANN_DEFINE_TYPE_INTRUSIVE_ONLY_SERIALIZE(Condition, mod, tier, useMin, minimum, component, role,
                                                  enabled)

    friend void from_json(const json& j, Condition& c) {
        c.mod = j.value("mod", std::string{});
        c.tier = j.value("tier", 0);
        c.useMin = j.value("useMin", false);
        const double minimum = j.value("minimum", 0.0);
        if (!std::isfinite(minimum) || std::abs(minimum) > std::numeric_limits<float>::max())
            throw std::runtime_error("invalid modifier minimum");
        c.minimum = static_cast<float>(minimum);
        c.component = j.value("component", 0);
        c.enabled = j.value("enabled", true);
        int role = j.value("role", j.value("additional", false) ? 1 : 0);
        c.role = role >= 0 && role <= 2 ? static_cast<ModRole>(role) : ModRole::Required;
    }
};

struct HighlightStyle {
    static constexpr float defaultWidth = 2.4f;
    bool fill = true, border = true;
    int fillTransparency = 89, borderTransparency = 2;
    float borderWidth = defaultWidth;

    void validate() {
        fillTransparency = std::clamp(fillTransparency, 0, 100);
        borderTransparency = std::clamp(borderTransparency, 0, 100);
        borderWidth = std::isfinite(borderWidth) ? std::clamp(borderWidth, 0.f, 10.f) : defaultWidth;
    }

    bool visible() const {
        return (fill && fillTransparency < 100) || (border && borderWidth > 0 && borderTransparency < 100);
    }

    NLOHMANN_DEFINE_TYPE_INTRUSIVE_WITH_DEFAULT(HighlightStyle, fill, border, fillTransparency,
                                                borderTransparency, borderWidth)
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
    static constexpr int skillLevelCap = 40;
    static constexpr char anyGrantedSkill[] = "*";
    int minItemLevel = 0;
    int minGrantedSkillLevel = 0;
    std::string grantedSkill;
    int minFreePrefixes = 0, minFreeSuffixes = 0;
    int color = 0x5BB1FF;
    int additionalColor = 0xFFB020;
    int minDangerous = 1, dangerColor = 0xFF0000;
    HighlightStyle style;
    std::string name;
    std::string uniqueItem;
    int groupId = 0;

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

    void addRequired(std::string key) {
        if (conditions.empty() && !minRequired)
            minRequired = 1;
        conditions.push_back(Condition{std::move(key)});
        clampMinima();
    }

    void adjustRequiredAfterRemoval() {
        const int remaining = static_cast<int>(std::count_if(conditions.begin(), conditions.end(),
            [](const Condition& c) { return c.enabled && c.role == ModRole::Required; }));
        minRequired = std::min(minRequired, remaining);
    }

    void removeCondition(size_t i) {
        const bool required = conditions.at(i).enabled && conditions[i].role == ModRole::Required;
        conditions.erase(conditions.begin() + i);
        if (required || conditions.empty())
            adjustRequiredAfterRemoval();
    }

    void normalizeModifiers() {
        // A migration can merge IDs. Preserve an enabled required condition
        // even when an additional or disabled copy came first.
        std::map<std::string, size_t> winner;
        std::array<bool, 3> mergedRoles{};
        std::vector<bool> discard(conditions.size());
        for (size_t i = 0; i < conditions.size(); ++i) {
            auto& c = conditions[i];
            c.component = std::clamp(c.component, 0, 1);
            if (c.role == ModRole::Dangerous && category != "Waystones")
                c.role = ModRole::Required;
            auto [entry, added] = winner.emplace(c.mod, i);
            if (added)
                continue;
            const auto& previous = conditions[entry->second];
            size_t loser = i;
            if (c.enabled && (!previous.enabled ||
                (previous.role == ModRole::Additional && c.role != ModRole::Additional)))
                std::swap(entry->second, loser);
            discard[loser] = true;
            if (conditions[loser].enabled)
                mergedRoles[static_cast<size_t>(conditions[loser].role)] = true;
        }
        // Keep surviving rows in their original order, including enabled copies.
        if (winner.size() != conditions.size()) {
            size_t kept = 0;
            for (size_t i = 0; i < conditions.size(); ++i)
                if (!discard[i]) {
                    if (kept != i)
                        conditions[kept] = std::move(conditions[i]);
                    ++kept;
                }
            conditions.resize(kept);
        }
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
        clampMinima();
    }

    NLOHMANN_DEFINE_TYPE_INTRUSIVE_ONLY_SERIALIZE(Rule, category, bases, level, minRequired, minAdditional,
                                                  enabled, conditions, maxLevel, rarity, minItemLevel,
                                                  minFreePrefixes, minFreeSuffixes, color, additionalColor,
                                                  style, minDangerous, dangerColor, name,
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
        r.style = j.value("style", HighlightStyle{});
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

    // Each group keeps its internal order. Ungrouped rules appear last.
    std::vector<size_t> ruleOrder() const {
        std::map<int, size_t> groups;
        for (size_t i = 0; i < ruleGroups.size(); ++i)
            groups.emplace(ruleGroups[i].id, i);
        std::vector<std::vector<size_t>> rows(ruleGroups.size() + 1);
        for (size_t i = 0; i < rules.size(); ++i) {
            auto slot = groups.find(rules[i].groupId);
            rows[slot == groups.end() ? ruleGroups.size() : slot->second].push_back(i);
        }
        std::vector<size_t> order;
        order.reserve(rules.size());
        for (auto& row : rows)
            order.insert(order.end(), row.begin(), row.end());
        return order;
    }

    // 'gap' is a position between rows before removing the source.
    int moveRule(int source, int gap, int groupId) {
        const int count = static_cast<int>(rules.size());
        if (source < 0 || source >= count || gap < 0 || gap > count)
            return -1;
        auto* group = findRuleGroup(groupId);
        if (groupId && !group)
            return -1;
        const int target = gap > source ? gap - 1 : gap;
        if (group)
            group->collapsed = false;
        rules[source].groupId = groupId;
        if (target < source)
            std::rotate(rules.begin() + target, rules.begin() + source, rules.begin() + source + 1);
        else if (target > source)
            std::rotate(rules.begin() + source, rules.begin() + source + 1, rules.begin() + target + 1);
        return target;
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
    static constexpr int currentVersion = 4;
    int version = currentVersion, active = 0, language = 0;
    std::vector<Profile> profiles;
    bool wellOfSoulsTiers = false;
    NLOHMANN_DEFINE_TYPE_INTRUSIVE_ONLY_SERIALIZE(Settings, version, active, language, profiles, wellOfSoulsTiers)

    friend void from_json(const json& j, Settings& out) {
        Settings next;
        next.version = j.value("version", 1);
        next.active = j.value("active", 0);
        next.language = j.value("language", 0);
        next.wellOfSoulsTiers = j.value("wellOfSoulsTiers", false);
        next.profiles = j.value("profiles", std::vector<Profile>{});
        if (next.version < currentVersion) {
            const auto legacyStyle = j.get<HighlightStyle>();
            for (auto& profile : next.profiles) {
                for (auto& rule : profile.rules) {
                    rule.style = legacyStyle;
                }
            }
        }
        out = std::move(next);
    }

    void validate() {
        if (version < 1 || version > currentVersion || profiles.empty())
            throw std::runtime_error("invalid settings");
        active = std::clamp(active, 0, static_cast<int>(profiles.size()) - 1);
        language = std::clamp(language, 0, 2);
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
                r.style.validate();
                r.normalizeModifiers();
            }
        }
        version = currentVersion;
    }
};

}
