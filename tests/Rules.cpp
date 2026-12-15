#include "ConfigKey.h"
#include "Rules.h"
#include "TabletRule.h"
#include <iostream>

using namespace items;

int main() {
    bool ok = true;
    auto verify = [&](const char* description, bool passed) {
        std::cout << (passed ? "PASS " : "FAIL ") << description << '\n';
        ok &= passed;
    };
    const auto catalog = Catalog::load("Plugins/ItemHighlighter/catalog.json");
    const auto& forged =
        catalog.baseDetails.at("Metadata/Items/Armours/BodyArmours/FourBodyDex10EndgameVerisium");
    verify("Runeforged bases expose stats and implicits",
           forged.level == 80 && !forged.stats[0].empty() && !forged.description[0].empty() &&
               catalog.baseDetails.size() == catalog.categoryOfBase.size());
    const auto& tablets = catalog.categories.at("Tablet");
    Rule r = sampleRitualTablet();
    const auto pool = catalog.availablePoolMods(r);
    verify("Ritual suffixes are selectable",
           r.conditions.size() == 3 && r.minRequired == 2 &&
               std::all_of(r.conditions.begin(), r.conditions.end(),
                           [&](const auto& c) { return pool.contains(c.mod); }));
    const Roll omen{"TowerRitualOmenChance", 0, {65, 0}};
    const Roll defer{"TowerRitualDeferCostIncrease", 0, {-30, 0}};
    const Roll reroll{"TowerRitualRerollCostIncrease", 0, {-25, 0}};
    verify("Example matches at 65% omen chance and 30% cheaper deferrals",
           matchColor(r, tablets, {omen, defer}) == r.color);
    verify("Any pair matches, a repeated suffix cannot count twice",
           matchColor(r, tablets, {omen, reroll}) && matchColor(r, tablets, {defer, reroll}) &&
               !matchColor(r, tablets, {omen, omen}) && !matchColor(r, tablets, {defer}));
    verify("Hash and stat fallbacks work without translated text",
           matchColor(r, tablets,
                      {Roll{"", 175538458, {65, 0}},
                       Roll{"", 0, {-30, 0}, "map_ritual_defer_reward_tribute_cost_+%"}})
               .has_value());
    r.minRequired = 3;
    verify("Strict rules stay strict and impossible minima can be flagged",
           possibleRequired(r, tablets) == 2 && !matchColor(r, tablets, {omen, defer, defer}));
    r.minRequired = 2;
    auto& cost = r.conditions[1];
    cost.useMin = true;
    cost.minimum = 30;
    verify("The deferral discount uses only its displayed value",
           tablets.mods.at(cost.mod).values == 1 && cost.minimum == 30 && cost.useMin &&
               tierRollRange(tablets, cost.mod, 1, 0) == std::array{20.f, 30.f} &&
               !tierRollRange(tablets, cost.mod, 1, 1) && matchColor(r, tablets, {omen, defer}));
    cost.minimum = 31;
    verify("A lower discount cannot pass", !matchColor(r, tablets, {omen, defer}));
    cost.enabled = false;
    cost.minimum = 30;
    verify("Disabled discounts do not count towards the minimum",
           !matchColor(r, tablets, {omen, defer}) && matchColor(r, tablets, {omen, reroll}));
    verify("Legacy settings retain the original border width", json::object().get<Settings>().borderWidth == 2.4f);
    auto migrated = r;
    auto enabled = cost;
    enabled.enabled = true;
    migrated.conditions.push_back(enabled);
    migrated.normalizeModifiers();
    verify("A disabled duplicate cannot discard an active condition",
           migrated.conditions.size() == 3 && migrated.conditions.back().enabled &&
               migrated.conditions.back().mod == cost.mod && migrated.minRequired == 2);
    Settings settings;
    settings.profiles.push_back(Profile{"Default"});
    auto& profile = settings.profiles.front();
    r.groupId = profile.addRuleGroup("Tablets");
    r.color = 0xEEE2A0;
    r.criteria.push_back(Criterion{r.conditions[1].mod});
    profile.rules.push_back(r);
    profile.duplicateRule(0, "Test");
    profile.rules[1].conditions.clear();
    verify("Duplicates keep their group and do not share condition storage",
           profile.rules[1].groupId == r.groupId && profile.rules[1].name == "Test" &&
               profile.rules[0].conditions.size() == 3 && profile.rules[1].color == r.color);
    profile.rules[1].criteria.clear();
    settings.borderWidth = 5.5f;
    settings.validate();
    verify("Styles round trip through config keys",
           json(importConfigKey(exportConfigKey(settings))) == json(settings));
    settings.borderWidth = 300;
    settings.validate();
    verify("Oversized borders are bounded", settings.borderWidth == 10);
    settings.borderWidth = -5;
    settings.validate();
    verify("Zero width hides the border and survives export",
           settings.borderWidth == 0 && importConfigKey(exportConfigKey(settings)).borderWidth == 0);
    bool selectable = true;
    for (const auto& [slug, item] : catalog.uniques) {
        Rule named;
        named.uniqueItem = slug;
        named.rarity = 3;
        selectable &= !item.bases.empty() && catalog.offersUnique(item, named);
        for (const auto& path : item.bases)
            selectable &= catalog.categoryOfBase.contains(path) && item.matches(path, item.name[0]) &&
                          item.matches(path, item.name[1]);
    }
    verify("All uniques are selectable and match in both locales", selectable);
    Rule moved;
    moved.category = "Belts";
    moved.rarity = 3;
    moved.uniqueItem = "Midnight_Braid";
    moved.bases = {"Metadata/Items/Belts/FourBelt1"};
    verify("Named rules migrate only known obsolete bases",
           catalog.migrateVariants(moved) && catalog.offersUnique(*catalog.selectedUnique(moved), moved) &&
               !catalog.migrateVariants(moved));
    const auto& flask = catalog.uniques.at("Cradle_of_Blood");
    verify("New unique flask and its modifiers can be filtered",
           flask.matches("Metadata/Items/Flasks/FourFlaskManaUnique1", "Cradle of Blood") &&
               !flask.modifiers.mods.empty());
    return ok ? 0 : 1;
}
