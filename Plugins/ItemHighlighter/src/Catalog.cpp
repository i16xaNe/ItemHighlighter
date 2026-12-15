#include "Catalog.h"
#include <fstream>
#include <tuple>

namespace items {
namespace {
void readSkills(Catalog& catalog, const json& file) {
    if (file.contains("grantedSkills"))
        file.at("grantedSkills").get_to(catalog.grantedSkills);
    if (file.contains("skillsByBase"))
        file.at("skillsByBase").get_to(catalog.skillsByBase);
    std::map<Text, std::string> skillByName;
    for (const auto& [id, label] : catalog.grantedSkills) {
        auto [entry, first] = skillByName.try_emplace(label, id);
        if (!first)
            catalog.skillAliases.emplace(id, entry->second);
    }
    if (file.contains("skillSprites")) {
        std::map<std::string, int> sprites;
        file.at("skillSprites").get_to(sprites);
        for (const auto& [id, index] : sprites)
            if (index >= 0 && catalog.grantedSkills.contains(id))
                catalog.skillSprites.try_emplace(catalog.canonicalSkill(id), index);
    }
    for (auto& [base, skills] : catalog.skillsByBase) {
        std::set<std::string> canonical;
        for (const auto& id : skills)
            canonical.insert(catalog.canonicalSkill(id));
        skills = std::move(canonical);
    }
}

void readBaseDetails(Catalog& catalog, const json& file) {
    if (file.contains("baseDetails"))
        for (const auto& [id, row] : file.at("baseDetails").items())
            catalog.baseDetails.emplace(
                id, Catalog::BaseDetails{row.at(0).get<int>(), row.at(1).get<int>(), row.at(2).get<Text>(),
                                         row.size() > 3 ? row.at(3).get<Text>() : Text{},
                                         row.size() > 4 ? row.at(4).get<int>() : 0});
}

void readModifier(Category& category, const std::string& modId, const json& def) {
    auto& mod = category.mods[modId];
    def.at("text").get_to(mod.text);
    mod.desecrated = def.value("desecrated", false);
    mod.corrupted = def.value("corrupted", false);
    mod.explicitOnly = def.value("explicitOnly", false);
    if (def.contains("divisors"))
        def.at("divisors").get_to(mod.divisors);
    if (def.contains("precision"))
        def.at("precision").get_to(mod.precision);
    mod.icon = def.value("icon", def.value("abyss", false) ? "abyss" : "");
    mod.valueOffset = std::clamp(def.value("valueOffset", 0), 0, 1);
    mod.values =
        std::clamp(def.value("values", static_cast<int>(def.at("stats").size())), 0, 2 - mod.valueOffset);
    auto affix = def.value("affix", "");
    mod.generation = affix == "implicit" ? implicitGroup : affix == "prefix" ? 1 : 2;
    category.hasImplicits |= mod.generation == implicitGroup;
    if (!def.at("stats").empty()) {
        mod.primaryStat = def.at("stats")[0].get<std::string>();
        category.groupsByStat[mod.primaryStat].push_back(modId);
    }
    for (auto& [id, row] : def.at("tiers").items()) {
        int tier = row.at(0).get<int>();
        mod.byId[id] = tier;
        if (mod.desecrated)
            category.desecratedIds.insert(id);
        if (mod.generation != implicitGroup)
            category.sidesById[id] |= mod.generation;
        if (!row.at(1).is_null()) {
            auto hash = row.at(1).get<uint32_t>();
            mod.byHash[hash] = tier;
            if (mod.desecrated)
                category.desecratedHashes.insert(hash);
            if (mod.generation != implicitGroup)
                category.sidesByHash[hash] |= mod.generation;
        }
        mod.tiers.insert(tier);
        if (row.size() >= 4) {
            for (const auto& text : row[2]) {
                std::string name = text.get<std::string>();
                if (!name.empty())
                    mod.byAffix[name].insert(tier);
            }
            ModType::Range range{tier};
            for (const auto& pair : row[3])
                if (pair.size() == 2 && pair[0].is_number() && pair[1].is_number())
                    range.limits.push_back({pair[0].get<float>(), pair[1].get<float>()});
            if (!range.limits.empty())
                mod.ranges.push_back(std::move(range));
        }
    }
}

void readCategory(Catalog& catalog, const std::string& key, const json& data) {
    auto& category = catalog.categories[key];
    data.at("ru").get_to(category.ru);
    data.at("bases").get_to(category.bases);
    for (const auto& pool : data.at("pools")) {
        auto index = catalog.modPools.size();
        category.poolIds.push_back(index);
        for (const auto& base : pool.at("bases"))
            catalog.poolByBase.emplace(base.get<std::string>(), index);
        catalog.modPools.push_back(pool.at("mods").get<std::set<std::string>>());
    }
    if (data.contains("defences"))
        data.at("defences").get_to(category.defences);
    for (auto& [pathId, names] : category.bases) {
        if (auto skills = catalog.skillsByBase.find(pathId); skills != catalog.skillsByBase.end())
            category.grantedSkills.insert(skills->second.begin(), skills->second.end());
        catalog.categoryOfBase.emplace(pathId, key);
        auto folder = pathId.substr(0, pathId.find_last_of('/'));
        auto [folderEntry, added] = catalog.categoryByFolder.emplace(folder, key);
        if (!added && folderEntry->second != key)
            folderEntry->second.clear();
        for (auto& name : names) {
            if (name.empty())
                continue;
            auto [it, fresh] = catalog.pathByDisplayName.emplace(name, pathId);
            if (!fresh && it->second != pathId)
                it->second.clear();
        }
    }
    for (const auto& [modId, def] : data.at("mods").items())
        readModifier(category, modId, def);
    if (data.contains("modifierAliases"))
        data.at("modifierAliases").get_to(category.modifierAliases);
}

Category combineCategories(const std::map<std::string, Category>& categories, bool shieldsOnly = false) {
    Category all;
    all.ru = shieldsOnly ? "Щиты" : "Любой тип";
    for (const auto& [key, cat] : categories) {
        if (shieldsOnly && !isShieldSubtype(key))
            continue;
        all.hasImplicits |= cat.hasImplicits;
        all.poolIds.insert(all.poolIds.end(), cat.poolIds.begin(), cat.poolIds.end());
        all.bases.insert(cat.bases.begin(), cat.bases.end());
        all.defences.insert(cat.defences.begin(), cat.defences.end());
        all.grantedSkills.insert(cat.grantedSkills.begin(), cat.grantedSkills.end());
        for (const auto& [oldId, newId] : cat.modifierAliases) {
            auto [alias, added] = all.modifierAliases.emplace(oldId, newId);
            if (!added && alias->second != newId)
                alias->second.clear();
        }
        for (const auto& [hash, sides] : cat.sidesByHash)
            all.sidesByHash[hash] |= sides;
        for (const auto& [id, sides] : cat.sidesById)
            all.sidesById[id] |= sides;
        for (const auto& [id, mod] : cat.mods) {
            auto [it, fresh] = all.mods.try_emplace(id, mod);
            if (fresh) {
                if (!mod.primaryStat.empty())
                    all.groupsByStat[mod.primaryStat].push_back(id);
                continue;
            }
            auto& combined = it->second;
            combined.tiers.insert(mod.tiers.begin(), mod.tiers.end());
            auto mergeTiers = [](auto& dst, const auto& src) {
                for (const auto& [key, tier] : src) {
                    auto [entry, added] = dst.emplace(key, tier);
                    if (!added && entry->second != tier)
                        entry->second = 0;
                }
            };
            mergeTiers(combined.byId, mod.byId);
            mergeTiers(combined.byHash, mod.byHash);
            for (const auto& [name, tiers] : mod.byAffix)
                combined.byAffix[name].insert(tiers.begin(), tiers.end());
            for (const auto& range : mod.ranges)
                if (std::none_of(combined.ranges.begin(), combined.ranges.end(), [&](const auto& other) {
                        return other.tier == range.tier && other.limits == range.limits;
                    }))
                    combined.ranges.push_back(range);
        }
    }
    std::erase_if(all.modifierAliases, [&](const auto& alias) {
        return all.mods.contains(alias.first) || !all.mods.contains(alias.second);
    });
    if (shieldsOnly)
        return all;

    std::map<std::tuple<int, bool, std::string>, std::vector<std::string>> families;
    for (auto& [id, mod] : all.mods) {
        std::string label = mod.text[0];
        std::string suffix = mod.generation == 1 ? " · prefix" : " · suffix";
        if (label.ends_with(suffix))
            label.resize(label.size() - suffix.size());
        families[{mod.generation, mod.corrupted, label}].push_back(id);
    }
    for (const auto& [label, ids] : families) {
        if (ids.size() < 2)
            continue;
        std::set<int> tiers;
        for (const auto& id : ids) {
            const auto& mod = all.mods.at(id);
            tiers.insert(mod.tiers.begin(), mod.tiers.end());
        }
        for (const auto& id : ids) {
            all.alternatives.emplace(id, ids);
            all.mods.at(id).tiers = tiers;
        }
    }
    return all;
}

void readUniqueItem(Catalog& catalog, const std::string& slug, const json& entry) {
    auto& item = catalog.uniques[slug];
    item.partial = entry.value("partial", false);
    entry.at("name").get_to(item.name);
    item.sprite = entry.value("sprite", -1);
    if (item.sprite >= 0)
        item.icon = "UniqueItems";
    if (entry.contains("aliases"))
        entry.at("aliases").get_to(item.aliases);
    if (entry.contains("previousBases"))
        entry.at("previousBases").get_to(item.previousBases);
    item.description = entry.value("description", Text{});
    item.details = entry.value("details", Text{});
    entry.at("bases").get_to(item.bases);
    for (const auto& base : item.bases) {
        if (item.sprite < 0) {
            const auto details = catalog.baseDetails.find(base);
            if (details != catalog.baseDetails.end() && details->second.sprite >= 0) {
                item.sprite = details->second.sprite;
                item.icon = "BaseItems";
            }
        }
        const auto pool = catalog.poolByBase.find(base);
        if (pool == catalog.poolByBase.end())
            continue;
        const auto& baseMods = catalog.categories.at(catalog.categoryOfBase.at(base)).mods;
        for (const auto& key : catalog.modPools[pool->second]) {
            const auto& def = baseMods.at(key);
            if (def.generation != implicitGroup || !item.modifiers.mods.try_emplace(key, def).second)
                continue;
            item.modifiers.hasImplicits = true;
            if (!def.primaryStat.empty())
                item.modifiers.groupsByStat[def.primaryStat].push_back(key);
        }
    }
    for (auto& [id, row] : entry.at("mods").items()) {
        auto& mod = item.modifiers.mods["unique/" + id];
        row.at("text").get_to(mod.text);
        mod.icon = uniqueModIcon;
        mod.generation = 3;
        for (const auto& alias : row.at("ids"))
            mod.byId.emplace(alias.get<std::string>(), 0);
        const auto& units = row.at("divisors");
        mod.valueOffset = row.value("valueOffset", 0);
        mod.passiveHash = row.value("passiveHash", false);
        mod.allowEnchant = row.value("allowEnchant", false);
        if (mod.valueOffset < 0 || mod.valueOffset > 1)
            throw std::runtime_error("invalid unique modifier value offset: " + id);
        if (row.contains("matchValue"))
            mod.requiredFirstValue = row.at("matchValue").get<int>();
        mod.values = std::min<int>(2 - mod.valueOffset, static_cast<int>(units.size()));
        for (int i = 0; i < mod.values; ++i)
            mod.divisors[i] = units[i].get<float>();
        if (row.contains("variants"))
            for (const auto& [value, label] : row.at("variants").items()) {
                auto& variant = item.modifiers.mods.emplace("unique/" + id + "/" + value, mod).first->second;
                variant.requiredFirstValue = std::stoi(value);
                label.get_to(variant.text);
            }
        if (row.contains("variantAliases")) {
            const std::string prefix = "unique/" + id + "/";
            for (const auto& [alias, target] : row.at("variantAliases").items()) {
                std::string key = prefix + target.get<std::string>();
                item.modifiers.mods.at(key).alternateFirstValues.push_back(std::stoi(alias));
                catalog.renamedVariants.emplace(prefix + alias, key);
            }
        }
    }
}
}

Catalog Catalog::load(const std::filesystem::path& path) {
    std::ifstream input(path);
    const auto file = json::parse(input);
    if (file.at("format") != 2)
        throw std::runtime_error("catalog format");

    Catalog catalog;
    readSkills(catalog, file);
    readBaseDetails(catalog, file);
    for (const auto& [key, data] : file.at("categories").items())
        readCategory(catalog, key, data);
    if (catalog.categories.empty())
        throw std::runtime_error("empty catalog");
    catalog.categories.emplace(anyType, combineCategories(catalog.categories));
    if (!catalog.categories.contains(shieldsType) &&
        std::any_of(shieldSubtypes.begin(), shieldSubtypes.end(),
                    [&](const char* type) { return catalog.categories.contains(type); }))
        catalog.categories.emplace(shieldsType, combineCategories(catalog.categories, true));
    if (file.contains("uniqueItems"))
        for (const auto& [slug, entry] : file.at("uniqueItems").items())
            readUniqueItem(catalog, slug, entry);
    return catalog;
}

bool Catalog::migrateVariants(Rule& rule) const {
    bool changed = false;
    if (rule.uniqueItem == "Horns_of_Bynden" && uniques.contains("Horns_of_Brynden")) {
        rule.uniqueItem = "Horns_of_Brynden";
        changed = true;
    }
    const auto category = categories.find(rule.category);
    if (auto* item = selectedUnique(rule); item && !rule.bases.empty() && category != categories.end() &&
        std::all_of(rule.bases.begin(), rule.bases.end(),
                    [&](const auto& path) { return item->previousBases.contains(path); })) {
        // A named unique can move to a new base in a game update.
        auto updated = item->bases;
        std::erase_if(updated, [&](const auto& path) { return !category->second.bases.contains(path); });
        if (!updated.empty()) {
            rule.bases = std::move(updated);
            changed = true;
        }
    }
    auto canonical = [&](const std::string& key) -> const std::string& {
        if (category != categories.end()) {
            const auto& aliases = category->second.modifierAliases;
            if (const auto alias = aliases.find(key); alias != aliases.end()) {
                changed = true;
                return alias->second;
            }
        }
        auto it = renamedVariants.find(key);
        if (it == renamedVariants.end() || it->second == key)
            return key;
        changed = true;
        return it->second;
    };
    for (auto& condition : rule.conditions)
        condition.mod = canonical(condition.mod);
    for (auto& criterion : rule.criteria) {
        criterion.mod = canonical(criterion.mod);
        if (std::any_of(criterion.members.begin(), criterion.members.end(), [&](const auto& member) {
                return renamedVariants.contains(member) ||
                       (category != categories.end() && category->second.modifierAliases.contains(member));
            })) {
            std::set<std::string> members;
            for (const auto& member : criterion.members)
                members.insert(canonical(member));
            criterion.members = std::move(members);
        }
    }
    if (changed)
        rule.normalizeModifiers();
    return changed;
}

const Catalog::UniqueItem* Catalog::selectedUnique(const Rule& rule) const {
    if (rule.rarity != 3 || rule.uniqueItem.empty())
        return nullptr;
    auto found = uniques.find(rule.uniqueItem);
    return found == uniques.end() ? nullptr : &found->second;
}

const Category& Catalog::modifiersFor(const Rule& rule, const Category& fallback) const {
    auto unique = selectedUnique(rule);
    return unique ? unique->modifiers : fallback;
}

bool Catalog::offersUnique(const UniqueItem& unique, const Rule& rule) const {
    const auto& category = categories.at(rule.category);
    return std::any_of(unique.bases.begin(), unique.bases.end(), [&](const auto& path) {
        return category.bases.contains(path) && (rule.bases.empty() || rule.bases.contains(path));
    });
}

const std::string& Catalog::canonicalSkill(const std::string& id) const {
    auto alias = skillAliases.find(id);
    return alias == skillAliases.end() ? id : alias->second;
}

int Catalog::skillSprite(const std::string& id) const {
    auto sprite = skillSprites.find(canonicalSkill(id));
    return sprite == skillSprites.end() ? -1 : sprite->second;
}

std::set<std::string> Catalog::availablePoolMods(const Rule& rule) const {
    const auto& category = categories.at(rule.category);
    std::set<size_t> pools;
    const auto* unique = selectedUnique(rule);
    const auto& bases = unique && rule.bases.empty() ? unique->bases : rule.bases;
    if (bases.empty() && !unique)
        pools.insert(category.poolIds.begin(), category.poolIds.end());
    else
        for (const auto& path : bases) {
            auto it = poolByBase.find(path);
            if (it != poolByBase.end() && category.bases.contains(path) &&
                (!unique || unique->bases.contains(path)))
                pools.insert(it->second);
        }
    std::set<std::string> result;
    for (auto pool : pools)
        for (const auto& id : modPools[pool]) {
            auto family = category.alternatives.find(id);
            result.insert(unique || family == category.alternatives.end() ? id : family->second.front());
        }
    return result;
}
}
