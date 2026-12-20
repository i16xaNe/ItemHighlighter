#include "Catalog.h"
#include <charconv>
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
    for (const auto& [alias, target] : file.at("skillAliases").items()) {
        auto id = target.get<std::string>();
        if (!catalog.grantedSkills.contains(id))
            throw std::runtime_error("unknown granted skill alias");
        catalog.skillAliases.emplace(alias, catalog.canonicalSkill(id));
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
                id, Catalog::BaseDetails{row.at(0).get<int>(), row.at(1).get<Text>(),
                                         row.size() > 2 ? row.at(2).get<Text>() : Text{},
                                         row.size() > 3 ? row.at(3).get<int>() : 0});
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
    for (const auto& [modId, def] : data.at("mods").items()) {
        readModifier(category, modId, def);
        auto& mod = category.mods.at(modId);
        if (mod.desecrated || def.contains("mechanic"))
            mod.sprite = catalog.mechanics.at(mod.desecrated ? "abyss" : def.at("mechanic").get<std::string>());
    }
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
        all.desecratedIds.insert(cat.desecratedIds.begin(), cat.desecratedIds.end());
        all.desecratedHashes.insert(cat.desecratedHashes.begin(), cat.desecratedHashes.end());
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
    item.sprite = entry.at("sprite").get<int>();
    if (entry.contains("skills"))
        for (const auto& id : entry.at("skills"))
            item.skills.insert(catalog.canonicalSkill(id.get<std::string>()));
    item.partial = entry.value("partial", false);
    entry.at("name").get_to(item.name);
    if (entry.contains("aliases"))
        entry.at("aliases").get_to(item.aliases);
    if (entry.contains("previousBases"))
        entry.at("previousBases").get_to(item.previousBases);
    item.description = entry.value("description", Text{});
    item.details = entry.value("details", Text{});
    entry.at("bases").get_to(item.bases);
    for (const auto& base : item.bases) {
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
        mod.generation = 3;
        if (row.contains("mechanic"))
            mod.sprite = catalog.mechanics.at(row.at("mechanic").get<std::string>());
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

const std::set<std::string>* Catalog::poolFor(const std::string& base) const {
    auto pool = poolByBase.find(base);
    return pool == poolByBase.end() ? nullptr : &modPools.at(pool->second);
}

const std::string& Catalog::typeFor(const std::string& path) const {
    if (auto found = categoryOfBase.find(path); found != categoryOfBase.end())
        return found->second;
    auto folder = categoryByFolder.find(path.substr(0, path.find_last_of('/')));
    if (folder != categoryByFolder.end() && !folder->second.empty())
        return folder->second;
    return categories.find(anyType)->first;
}

std::string Catalog::readSteamBuild(std::istream& manifest) {
    std::string line;
    while (std::getline(manifest, line)) {
        auto key = line.find_first_not_of(" \t");
        if (key == line.npos || line.compare(key, 9, "\"buildid\"") != 0)
            continue;
        auto start = line.find('"', key + 9);
        if (start == line.npos)
            return {};
        auto end = line.find('"', ++start);
        if (end == line.npos)
            return {};
        auto value = line.substr(start, end - start);
        if (value != "0" && value.find_first_not_of("0123456789") == value.npos)
            return value;
    }
    return {};
}

int Catalog::checkResources(std::istream& input) const {
    auto manifest = json::parse(input, nullptr, false);
    if (!manifest.is_object() || !manifest.contains("groups") || resources.empty())
        return 0;
    std::set<std::string> seen;
    for (const auto& entry : manifest.at("groups")) {
        if (!entry.is_object() || !entry.contains("id") || !entry.at("id").is_string() ||
            !entry.contains("archive_sha256") || !entry.at("archive_sha256").is_string())
            continue;
        auto row = resources.find(entry.at("id").get<std::string>());
        if (row == resources.end())
            continue;
        if (entry.at("archive_sha256") != row->second)
            return -1;
        seen.insert(row->first);
    }
    return seen.size() == resources.size() ? 1 : 0;
}

bool Category::isDesecratedKey(const std::string& key) const {
    if (!key.starts_with("fixer/") || key.starts_with("fixer/implicit/") || key.find("/stat/") != key.npos)
        return false;
    const auto id = key.substr(key.find_last_of('/') + 1);
    if (!id.starts_with('#'))
        return desecratedIds.contains(id);
    uint32_t hash = 0;
    const auto end = id.data() + id.size();
    const auto parsed = std::from_chars(id.data() + 1, end, hash);
    return parsed.ec == std::errc{} && parsed.ptr == end && desecratedHashes.contains(hash);
}

Catalog Catalog::load(const std::filesystem::path& path) {
    std::ifstream input(path);
    const auto file = json::parse(input);
    if (file.at("format") != 6)
        throw std::runtime_error("catalog format");

    Catalog catalog;
    file.at("resources").get_to(catalog.resources);
    catalog.steamBuild = file.value("steamBuild", "");
    file.at("typeSprites").get_to(catalog.typeSprites);
    file.at("baseSprites").get_to(catalog.baseSprites);
    file.at("skillSprites").get_to(catalog.skillSprites);
    file.at("mechanics").get_to(catalog.mechanics);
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
    for (const auto& [key, category] : catalog.categories)
        if (!catalog.typeSprites.contains(key))
            throw std::runtime_error("missing type sprite for " + key);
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
    auto oldBasesMatch = [&](const UniqueItem& item) {
        return !rule.bases.empty() && std::all_of(rule.bases.begin(), rule.bases.end(),
                    [&](const auto& path) { return item.previousBases.contains(path); });
    };
    const auto* item = selectedUnique(rule);
    if (!item && rule.isUnique() && !rule.uniqueItem.empty() && !rule.bases.empty() && category != categories.end()) {
        // Localized names from older profiles may no longer pass the current base filter.
        for (const auto& [slug, candidate] : uniques) {
            if (!oldBasesMatch(candidate) || (candidate.name[0] != rule.uniqueItem &&
                candidate.name[1] != rule.uniqueItem && !candidate.aliases.contains(rule.uniqueItem)))
                continue;
            if (item) {
                item = nullptr; // Ambiguous name, leave the original filter intact.
                break;
            }
            item = &candidate;
        }
    }
    if (item && category != categories.end() && oldBasesMatch(*item)) {
        // A named unique can move to a new base in a game update.
        auto updated = item->bases;
        std::erase_if(updated, [&](const auto& path) { return !category->second.bases.contains(path); });
        if (!updated.empty() && updated != rule.bases) {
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
    if (changed)
        rule.normalizeModifiers();
    return changed;
}

const Catalog::UniqueItem* Catalog::selectedUnique(const Rule& rule) const {
    if (rule.rarity != 3 || rule.uniqueItem.empty())
        return nullptr;
    auto found = uniques.find(rule.uniqueItem);
    if (found != uniques.end())
        return &found->second;
    for (const auto& [slug, item] : uniques)
        if ((item.name[0] == rule.uniqueItem || item.name[1] == rule.uniqueItem ||
             item.aliases.contains(rule.uniqueItem)) && categories.contains(rule.category) && offersUnique(item, rule))
            return &item;
    return nullptr;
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
    const auto it = skillSprites.find(canonicalSkill(id));
    return it == skillSprites.end() ? -1 : it->second;
}

int Catalog::baseSprite(const std::string& path) const {
    const auto it = baseSprites.find(path);
    return it == baseSprites.end() ? -1 : it->second;
}

std::set<std::string> Catalog::availableSkills(const Rule& rule) const {
    const auto category = categories.find(rule.category);
    if (category == categories.end())
        return {};
    if (auto* item = selectedUnique(rule))
        return offersUnique(*item, rule) ? item->skills : std::set<std::string>{};

    std::set<std::string> result;
    if (!rule.isUnique() || !rule.uniqueItem.empty()) {
        if (rule.bases.empty())
            result = category->second.grantedSkills;
        else
            for (const auto& path : rule.bases) {
                auto it = skillsByBase.find(path);
                if (it != skillsByBase.end() && category->second.bases.contains(path))
                    result.insert(it->second.begin(), it->second.end());
            }
    }
    if (rule.rarity < 0 || rule.isUnique())
        for (const auto& [slug, item] : uniques)
            if (!item.skills.empty() && offersUnique(item, rule))
                result.insert(item.skills.begin(), item.skills.end());
    return result;
}

bool Catalog::normalizeSkill(Rule& rule) const {
    if (!rule.grantedSkill.empty()) {
        const auto allowed = availableSkills(rule);
        if (rule.grantedSkill == Rule::anyGrantedSkill ? !allowed.empty()
                                                       : allowed.contains(canonicalSkill(rule.grantedSkill)))
            return false;
    }
    if (rule.grantedSkill.empty() && !rule.minGrantedSkillLevel)
        return false;
    rule.grantedSkill.clear();
    rule.minGrantedSkillLevel = 0;
    return true;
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
