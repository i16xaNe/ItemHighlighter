#include <sstream>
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
    {
        Rule edit;
        edit.minRequired = 2;
        edit.addRequired("fixer/explicit/one");
        verify("Adding an exact roll preserves a preconfigured minimum", edit.minRequired == 2);
        edit.addRequired("two");
        edit.removeCondition(0);
        verify("Removing a required modifier adjusts the minimum", edit.minRequired == 1);
        bool rejected = false;
        try {
            (void)json{{"mod", "bad"}, {"minimum", 1e100}}.get<Condition>();
        } catch (const std::exception&) {
            rejected = true;
        }
        verify("Reject unrepresentable imported modifier values", rejected);
        for (int first : {0, 1}) {
            edit.conditions = {{"duplicate"}, {"duplicate"}};
            edit.conditions[first].role = ModRole::Additional;
            edit.conditions[1 - first].tier = 2;
            edit.normalizeModifiers();
            verify("An additional copy cannot hide a required modifier",
                   edit.conditions.size() == 1 && edit.conditions[0].role == ModRole::Required &&
                   edit.conditions[0].tier == 2 && edit.minRequired == 1 && !matchColor(edit, {}, {}));
        }
        Category cat;
        cat.groupsByStat["stat"] = {"x", "y"};
        auto& x = cat.mods["x"];
        x.primaryStat = "stat";
        x.generation = 1;
        x.ranges.push_back({1, {{10, 20}}});
        cat.mods["y"] = x;
        const std::set<std::string> onlyX{"x"};
        Roll roll{"", 0, {15}, "stat"};
        verify("Only eligible base mods resolve stat ambiguity",
               !accepts(cat, x, {}, roll) && accepts(cat, x, {}, roll, &onlyX));
        x.generation = cat.mods["y"].generation = implicitGroup;
        roll.implicitMod = true;
        verify("Only eligible implicit mods resolve stat ambiguity",
               !accepts(cat, x, {}, roll) && accepts(cat, x, {}, roll, &onlyX));
        x.generation = 3;
        x.requiredFirstValue = 1;
        x.alternateFirstValues = {40000};
        x.passiveHash = true;
        x.byId.emplace("passive", 1);
        verify("Signed and unsigned alternate passive IDs",
               accepts(cat, x, {}, {"passive", 0, {-25536}}) &&
               accepts(cat, x, {}, {"passive", 0, {40000}}) &&
               !accepts(cat, x, {}, {"passive", 0, {-25535}}));
    }
    bool migratedNames = true;
    for (const auto& [id, item] : catalog.uniques) {
        if (item.previousBases.empty())
            continue;
        std::set<std::string> names{item.name[0], item.name[1], id};
        names.insert(item.aliases.begin(), item.aliases.end());
        for (const auto& name : names) {
            Rule old;
            old.rarity = 3;
            old.uniqueItem = name;
            old.bases = item.previousBases;
            migratedNames &= catalog.migrateVariants(old) && old.bases == item.bases &&
                        catalog.selectedUnique(old) == &item && !catalog.migrateVariants(old);
        }
    }
    verify("Moved uniques migrate by slug, alias, RU and EN names", migratedNames);
    bool complete = true;
    size_t records = 0;
    for (const auto& [path, name] : catalog.categoryOfBase) {
        Rule specific;
        specific.category = name;
        specific.bases.insert(path);
        complete &= candidate(specific, name, path, 1) && catalog.poolByBase.contains(path);
        complete &= catalog.categories.at(anyType).bases.contains(path);
        if (isShieldSubtype(name)) {
            specific.category = shieldsType;
            complete &= candidate(specific, name, path, 1) && catalog.categories.at(shieldsType).bases.contains(path);
        }
    }
    verify("All bases map to their specific and combined types", complete);
    const auto& combined = catalog.categories.at(anyType);
    bool exactAbyss = !combined.desecratedIds.empty();
    for (const auto& id : combined.desecratedIds)
        exactAbyss &= combined.isDesecratedKey("fixer/explicit/" + id) &&
                      !combined.isDesecratedKey("fixer/implicit/" + id);
    for (auto hash : combined.desecratedHashes)
        exactAbyss &= combined.isDesecratedKey("fixer/other/#" + std::to_string(hash));
    verify("Desecrated conditions from Fixer recognized by catalog ID", exactAbyss);
    // The current Abyss export contains IDs only. Exercise the optional hash fallback separately.
    Category sample;
    sample.desecratedHashes.insert(3100000000u);
    verify("Desecrated hash fallback rejects incomplete or unrelated keys",
           sample.isDesecratedKey("fixer/other/#3100000000") &&
           !sample.isDesecratedKey("fixer/other/#3100000000x") &&
           !sample.isDesecratedKey("fixer/explicit/#1"));
    bool tiers = true;
    for (const auto& [name, category] : catalog.categories) {
        if (name == anyType || name == shieldsType)
            continue;
        Rule rule;
        rule.category = name;
        rule.minRequired = 1;
        rule.conditions.resize(1);
        for (const auto& [key, mod] : category.mods) {
            if (mod.desecrated)
                tiers &= mod.sprite == catalog.mechanics.at("abyss");
            for (const auto& [id, tier] : mod.byId) {
                ++records;
                rule.conditions[0] = Condition{key, tier};
                Roll roll{id, 0, {}};
                roll.implicitMod = mod.generation == implicitGroup;
                roll.explicitMod = !roll.implicitMod;
                tiers &= matchColor(rule, category, {roll}) == rule.color;
                if (tier > 1) {
                    rule.conditions[0].tier = tier - 1;
                    tiers &= !matchColor(rule, category, {roll});
                }
                rule.conditions[0].tier = tier;
                rule.category = anyType;
                tiers &= matchColor(rule, category, {roll}, &catalog.categories.at(anyType)) == rule.color;
                rule.category = name;
            }
        }
    }
    verify("All modifier IDs match their tiers and Any type", tiers && records > 0);
    std::cout << records << " tier rows checked\n";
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
    verify("Legacy settings retain the original border width", json::object().get<Rule>().style.borderWidth == 2.4f);
    auto migrated = r;
    auto enabled = cost;
    enabled.enabled = true;
    migrated.conditions.push_back(enabled);
    migrated.normalizeModifiers();
    verify("A disabled duplicate cannot discard an active condition",
           migrated.conditions.size() == 3 && migrated.conditions.back().enabled &&
               migrated.conditions.back().mod == cost.mod && migrated.minRequired == 2);
    Profile drag{"Drag"};
    const int first = drag.addRuleGroup("Group");
    drag.rules.resize(3);
    drag.rules[0].name = "A";
    drag.rules[1].name = "B";
    drag.rules[2].name = "C";
    drag.rules[0].style.fill = false;
    verify("Drop down, then up, preserves all settings",
           drag.moveRule(0, 3, 0) == 2 && drag.rules[2].name == "A" && !drag.rules[2].style.fill &&
           drag.moveRule(2, 0, 0) == 0 && drag.rules[0].name == "A");
    drag.ruleGroups.front().collapsed = true;
    verify("Dropped rule joins group and takes the displayed order",
           drag.moveRule(1, 3, first) == 2 && drag.rules[2].groupId == first &&
           !drag.ruleGroups.front().collapsed && drag.ruleOrder() == std::vector<size_t>{2, 0, 1});
    verify("Drop outside list is ignored and order survives reload",
           drag.moveRule(0, 4, 0) == -1 && json(drag).get<Profile>().ruleOrder() == drag.ruleOrder());
    Settings settings;
    settings.profiles.push_back(Profile{"Default"});
    auto& profile = settings.profiles.front();
    r.groupId = profile.addRuleGroup("Tablets");
    r.color = 0xEEE2A0;
    profile.rules.push_back(r);
    profile.duplicateRule(0, "Test");
    profile.rules[1].conditions.clear();
    verify("Duplicates keep their group and do not share condition storage",
           profile.rules[1].groupId == r.groupId && profile.rules[1].name == "Test" &&
               profile.rules[0].conditions.size() == 3 && profile.rules[1].color == r.color);
    profile.rules[0].style.borderWidth = 5.5f;
    settings.validate();
    verify("Styles round trip through config keys",
           json(importConfigKey(exportConfigKey(settings))) == json(settings));
    profile.rules[0].style.borderWidth = 300;
    settings.validate();
    verify("Oversized borders are bounded", profile.rules[0].style.borderWidth == 10);
    profile.rules[0].style.borderWidth = -5;
    settings.validate();
    verify("Zero width hides the border and survives export",
           profile.rules[0].style.borderWidth == 0 && importConfigKey(exportConfigKey(settings)).profiles[0].rules[0].style.borderWidth == 0);
    auto previous = json::parse(R"({"version":3,"fillTransparency":42,"borderWidth":5,
        "borderTransparency":71,"profiles":[{"rules":[{"category":"Boots"},{"category":"Gloves"}]}]})").get<Settings>();
    previous.validate();
    auto& migratedRules = previous.profiles[0].rules;
    verify("Legacy style copied into each rule", migratedRules[0].style.fillTransparency == 42 &&
           migratedRules[1].style.borderWidth == 5 && migratedRules[1].style.borderTransparency == 71);
    migratedRules[0].style.fill = false;
    migratedRules[1].style.border = false;
    auto restored = importConfigKey(exportConfigKey(previous));
    verify("Layer switches round trip independently", json(restored) == json(previous));
    auto& style = migratedRules[0].style;
    style.border = false;
    verify("Invisible rules are skipped", !style.visible());
    Rule exact;
    Roll implicit{"FromFixer", 123, {7, 0}};
    implicit.implicitMod = true;
    implicit.explicitMod = false;
    exact.conditions = {{exactKey(implicit), 0, true, 7}};
    exact.minRequired = 1;
    verify("Exact implicit matches raw minimum", matchColor(exact, tablets, {implicit}) == exact.color);
    implicit.implicitMod = false;
    implicit.explicitMod = true;
    verify("Different source cannot pass", !matchColor(exact, tablets, {implicit}));
    auto legacyMods = json::parse(R"({"version":2,"profiles":[{"rules":[{"category":"Tablet",
        "conditions":[{"mod":"implicit/TowerAddAbyssToMapsImplicit"},{"mod":"corrupted/Legacy"},
        {"mod":"MapAbyssalOverrun","tier":1},{"mod":"implicit/Units","useMin":true}]}]}]})").get<Settings>();
    legacyMods.validate();
    const auto& converted = legacyMods.profiles[0].rules[0];
    Roll tower{"TowerAddAbyssToMapsImplicit", 0, {}};
    tower.explicitMod = false;
    tower.implicitMod = true;
    Rule abyss = converted;
    abyss.minRequired = 1;
    const auto* abyssPool = catalog.poolFor("Metadata/Items/TowerAugment/AbyssAugment");
    const auto* ritualPool = catalog.poolFor(*sampleRitualTablet().bases.begin());
    verify("Legacy implicits retained with base restrictions", !converted.conditions[0].exact() &&
           abyssPool && ritualPool && matchColor(abyss, tablets, {tower}, nullptr, abyssPool) &&
           !matchColor(abyss, tablets, {tower}, nullptr, ritualPool));
    std::istringstream manifest("\t\"buildid\"\t\t\"27491293\"");
    std::istringstream pending("\"buildid\" \"0\"\n\"TargetBuildID\" \"27491293\"");
    verify("Steam installed build only", Catalog::readSteamBuild(manifest) == "27491293" &&
           Catalog::readSteamBuild(pending).empty());
    json resources;
    for (auto& [key, hash] : catalog.resources)
        resources["groups"].push_back({{"id", key}, {"archive_sha256", hash}});
    std::istringstream matching(resources.dump()), unavailable("invalid");
    resources["groups"][0]["archive_sha256"] = "changed";
    std::istringstream changed(resources.dump());
    verify("Detect changed and missing resources", catalog.checkResources(matching) == 1 &&
           catalog.checkResources(unavailable) == 0 && catalog.checkResources(changed) == -1);
    size_t variants = 0;
    bool uniqueOK = true;
    for (const auto& [slug, item] : catalog.uniques) {
        Rule u;
        u.uniqueItem = slug;
        u.rarity = 3;
        u.minRequired = 1;
        uniqueOK &= catalog.offersUnique(item, u) && catalog.selectedUnique(u) == &item;
        for (const auto& [key, mod] : item.modifiers.mods) {
            if (mod.generation != 3)
                continue;
            u.conditions = {{key}};
            for (const auto& [id, tier] : mod.byId) {
                ++variants;
                Roll sample{id, 0, {static_cast<float>(mod.requiredFirstValue.value_or(0)), 0}};
                uniqueOK &= matchColor(u, item.modifiers, {sample}) == u.color;
            }
        }
    }
    verify("Unique rolls and variants", uniqueOK && variants > 0);
    std::cout << variants << " unique modifier ID and variant combinations checked\n";
    const auto& boots = catalog.categories.at("Boots");
    Rule movement;
    movement.category = "Boots";
    movement.minRequired = 1;
    movement.conditions = {{"2820036dfd3555722e49", 3}};
    verify("Movement speed T3 or better filters boots",
           matchColor(movement, boots, {Roll{"MovementVelocity6", 0, {}}}) &&
           !matchColor(movement, boots, {Roll{"MovementVelocity1", 0, {}}}));
    verify("Unique name in the current locale", matchesUniqueName("Проверка", "Проверка") &&
           matchesUniqueName("Some_Name", "Some Name") && !matchesUniqueName("A", "B"));
    return ok ? 0 : 1;
}
