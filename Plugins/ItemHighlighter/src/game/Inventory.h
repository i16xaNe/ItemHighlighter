#pragma once
#include "Rules.h"
#include "plugin_sdk/PluginSDK.h"
#include <tuple>

namespace items {
inline constexpr int npcShopId = PSDK_INVENTORY_ID_NPC_SHOP;

struct Box {
    float x, y, w, h;
};

enum Scope { Bag, Stash, Shop, Other };

inline void lowerAscii(std::string& value) {
    for (char& ch : value)
        if (ch >= 'A' && ch <= 'Z')
            ch += 'a' - 'A';
}

inline Scope scopeOf(int id, std::string name, bool stashOpen, bool externalGrid) {
    lowerAscii(name);
    if (PluginSDK::IsMerchantTabInventoryId(id) || name == "merchanttab" || name == "unveiling1")
        return Other;
    if (id == npcShopId || id == PSDK_INVENTORY_ID_RITUAL_SHOP || name.starts_with("ritual"))
        return Shop;
    if (id == 1 || name == "maininventory1")
        return Bag;
    if (PluginSDK::IsGuildStashInventoryId(id) || name.find("stash") != name.npos)
        return Stash;
    if (!externalGrid || (id >= 2 && id <= 13) || id == 15 || id == 16 || id == 80 || id == 81 ||
        (id >= 84 && id <= 89) || id == 102 || name.starts_with("trade"))
        return Other;
    if (stashOpen)
        return Stash;
    return Other;
}

inline std::optional<Box> itemBox(const PluginSDK::Inventory& inv, const PluginSDK::InventoryItem& it,
                                  float w, float h) {
    Box b{};
    auto onScreen = [&](const Box& box) {
        return box.w > 1 && box.h > 1 && box.x >= -2 && box.y >= -2 && box.x + box.w <= w + 2 &&
               box.y + box.h <= h + 2;
    };
    if (it.ScreenValid) {
        b = {it.ScreenX, it.ScreenY, it.ScreenW, it.ScreenH};
        return onScreen(b) ? std::optional{b} : std::nullopt;
    }
    {
        const auto& g = inv.Grid;
        if (!g.Valid || g.CellSize < 1 || it.SlotX < 0 || it.SlotY < 0 || it.Width < 1 || it.Height < 1 ||
            it.SlotX > inv.TotalBoxesX || it.SlotY > inv.TotalBoxesY ||
            it.Width > inv.TotalBoxesX - it.SlotX || it.Height > inv.TotalBoxesY - it.SlotY ||
            inv.TotalBoxesX * g.CellSize > w + 2 || inv.TotalBoxesY * g.CellSize > h + 2)
            return {};
        b = {g.GridScreenX + it.SlotX * g.CellSize, g.GridScreenY + it.SlotY * g.CellSize,
             it.Width * g.CellSize, it.Height * g.CellSize};
    }
    if (!onScreen(b))
        return {};
    return b;
}

inline std::string resolveItemPath(const PluginSDK::Context& ctx, const Catalog& catalog,
                                   const PluginSDK::InventoryItem& item, bool npc) {
    std::string path = item.Path;
    if (!catalog.categoryOfBase.contains(path) && (npc || !item.IsCurrency) &&
        !path.starts_with("Metadata/Items/")) {
        auto actual = ctx.Inventory.ReadItemPath(item.Address);
        if (!actual.empty())
            path = std::move(actual);
    }
    if (!catalog.categoryOfBase.contains(path)) {
        auto byName = catalog.pathByDisplayName.find(item.BaseTypeName);
        if (byName != catalog.pathByDisplayName.end() && !byName->second.empty())
            return byName->second;
    }
    return path;
}

struct ItemDetails {
    int rarity = -1;
    bool identified = false;
    std::optional<bool> corrupted;
    std::vector<Roll> rolls;
    int itemLevel = 0;
    std::string uniqueName;
    bool operator==(const ItemDetails&) const = default;
};

struct ItemSkill {
    std::string id;
    int level;
    auto operator<=>(const ItemSkill&) const = default;
};

inline std::optional<std::vector<ItemSkill>> readSkills(const PluginSDK::Context& ctx, uintptr_t address) {
    auto result = ctx.Inventory.ReadItemGrantedSkills(address);
    if (!result.Supported || result.Status < 0)
        return {};
    std::vector<ItemSkill> skills;
    skills.reserve(result.Skills.size());
    for (auto& skill : result.Skills) {
        lowerAscii(skill.Path);
        std::string_view path = skill.Path;
        if (path.starts_with("metadata/items/gems/") || path.starts_with("metadata/items/gem/"))
            path.remove_prefix(path.find_last_of('/') + 1);
        skills.push_back({std::string(path), skill.Level});
    }
    std::sort(skills.begin(), skills.end());
    return skills;
}

inline bool matchesSkill(const Rule& rule, const Catalog& catalog, const std::vector<ItemSkill>& skills) {
    const auto& wanted = catalog.canonicalSkill(rule.grantedSkill);
    return std::any_of(skills.begin(), skills.end(), [&](const ItemSkill& skill) {
        return (wanted == Rule::anyGrantedSkill || catalog.canonicalSkill(skill.id) == wanted) &&
               (!rule.minGrantedSkillLevel || skill.level >= rule.minGrantedSkillLevel);
    });
}

enum class Reason {
    Match, Danger, Disabled, Hidden, Type, Base, Level, Skill, Missing, Corruption,
    Unique, ItemLevel, Rarity, Slots, Required, DangerMissing
};

struct Evaluation {
    Reason reason;
    std::optional<int> color{};
};

inline bool needsItemDetails(const Rule& r, bool danger) {
    return danger || (r.usesLevelFilters() && r.minItemLevel) || r.rarity >= 0 ||
           r.corruption != Corruption::Any || (!r.isUnique() && (r.minFreePrefixes || r.minFreeSuffixes)) ||
           (!r.conditions.empty() && (r.minRequired || r.minAdditional));
}

// The scanner has already checked type, base, character level and skills before reading mods.
inline Evaluation evaluateCandidate(const Rule& r, const Catalog& catalog, const std::string& type,
                                    const std::string& base, const ItemDetails* item, bool danger) {
    const auto& category = catalog.categories.at(type);
    const auto* unique = catalog.selectedUnique(r);
    const auto& mods = unique ? unique->modifiers : category;
    if (needsItemDetails(r, danger)) {
        if (!item)
            return {Reason::Missing};
        if (!matchesCorruption(r.corruption, item->corrupted))
            return {Reason::Corruption};
        if (r.usesLevelFilters() && item->itemLevel < r.minItemLevel)
            return {Reason::ItemLevel};
        if (r.rarity >= 0 && r.rarity != item->rarity)
            return {Reason::Rarity};
        if (!r.uniqueItem.empty() && !(unique ? unique->matches(base, item->uniqueName)
                                             : matchesUniqueName(r.uniqueItem, item->uniqueName)))
            return {Reason::Unique};
        if (!fitsFreeSlots(r, type, category, item->rarity, item->identified, item->rolls))
            return {Reason::Slots};
    }
    static const std::vector<Roll> empty;
    const auto& rolls = item ? item->rolls : empty;
    const auto* pool = catalog.poolFor(base);
    if (danger) {
        if (matchesDanger(r, mods, rolls, pool))
            return {Reason::Danger, r.dangerColor};
        return {Reason::DangerMissing};
    }
    auto color = matchColor(r, mods, rolls, r.category == anyType && !unique
                                             ? &catalog.categories.at(anyType) : nullptr, pool);
    return {color ? Reason::Match : Reason::Required, color};
}

inline Evaluation evaluate(const Rule& r, const Catalog& catalog, const std::string& type,
                           const std::string& base, int level, const ItemDetails* item,
                           const std::vector<ItemSkill>* skills, bool danger = false) {
    if (!r.enabled)
        return {Reason::Disabled};
    if (!r.style.visible())
        return {Reason::Hidden};
    if (!candidate(r, type, base, level)) {
        if (usesCharacterLevel(r) && (level < r.level || level > r.maxLevel))
            return {Reason::Level};
        return {!r.bases.empty() && !r.bases.contains(base) ? Reason::Base : Reason::Type};
    }
    if (!r.grantedSkill.empty() && (!skills || !matchesSkill(r, catalog, *skills)))
        return {Reason::Skill};
    return evaluateCandidate(r, catalog, type, base, item, danger);
}

inline const ModType* identifyRoll(const Catalog& catalog, const std::string& base,
                                    const ItemDetails& item, const Roll& roll) {
    if (item.rarity == 3)
        for (const auto& [slug, unique] : catalog.uniques)
            if (unique.matches(base, item.uniqueName))
                for (const auto& [key, mod] : unique.modifiers.mods)
                    if (mod.generation == 3 && accepts(unique.modifiers, mod, {}, roll))
                        return &mod;
    const auto& category = catalog.categories.at(catalog.typeFor(base));
    const auto* pool = catalog.poolFor(base);
    for (const auto& [key, mod] : category.mods)
        if ((!pool || pool->contains(key)) && accepts(category, mod, {}, roll, pool))
            return &mod;
    return nullptr;
}

inline bool sameShop(const PluginSDK::Inventory& a, const PluginSDK::Inventory& b) {
    auto grid = [](const PluginSDK::Inventory& inv) {
        return std::tie(inv.InventoryId, inv.TotalBoxesX, inv.TotalBoxesY, inv.Grid.Valid,
                        inv.Grid.GridScreenX, inv.Grid.GridScreenY, inv.Grid.CellSize);
    };
    auto slot = [](const PluginSDK::InventoryItem& it) {
        return std::tie(it.Address, it.Path, it.BaseTypeName, it.UniqueName, it.Rarity, it.StackCount,
                        it.IsIdentified, it.ItemLevel, it.IsCorrupted, it.CraftedModCount, it.SlotX, it.SlotY,
                        it.Width, it.Height, it.ScreenValid, it.ScreenX, it.ScreenY, it.ScreenW, it.ScreenH);
    };
    return grid(a) == grid(b) && a.Items.size() == b.Items.size() &&
           std::is_permutation(a.Items.begin(), a.Items.end(), b.Items.begin(), b.Items.end(),
                               [&](const auto& x, const auto& y) { return slot(x) == slot(y); });
}

struct ShopRead {
    PluginSDK::Inventory stock;
    uint64_t stamp = 0;

    bool published() const {
        return stock.InventoryId == npcShopId;
    }
};

inline ShopRead readShop(const PluginSDK::Context& ctx, uint64_t area) {
    auto snap = ctx.Inventory.ReadSnapshot(npcShopId);
    if (snap.Supported) {
        if (!snap.Ready || snap.AreaChangeCounter != area)
            return {};
        return {std::move(snap.Value), snap.ScanStamp};
    }
    auto stock = ctx.Inventory.Get(npcShopId);
    if (stock.InventoryId == npcShopId)
        return {std::move(stock)};
    if (!ctx.Ui.HasFindElements())
        return {};
    auto items = ctx.Inventory.GetItems(npcShopId);
    if (items.empty() ||
        ctx.Ui.FindElements(0, "NPCBuyWindow", PluginSDK::UiMatchKind::ControlName, 24, true, 1).empty())
        return {};
    stock.InventoryId = npcShopId;
    stock.Items = std::move(items);
    return {std::move(stock)};
}

inline std::optional<bool> itemCorruption(const PluginSDK::InventoryItem& item,
                                          const PluginSDK::ItemMods& mods) {
    if (mods.Valid)
        return mods.IsCorrupted;
    return item.IsCorrupted ? std::optional<bool>{true} : std::nullopt;
}

inline ItemDetails readDetails(const PluginSDK::Context& ctx, const PluginSDK::InventoryItem& item) {
    auto mods = ctx.Inventory.ReadItemMods(item.Address);
    ItemDetails result;
    result.corrupted = itemCorruption(item, mods);
    if (!mods.Valid)
        return result;
    result.rarity = mods.Rarity;
    result.itemLevel = mods.ItemLevel;
    result.identified = item.IsIdentified || mods.IsIdentified;
    if (result.rarity == 3)
        result.uniqueName =
            item.UniqueName.empty() ? ctx.Inventory.ReadItemUniqueName(item.Address) : item.UniqueName;
    result.rolls.reserve(mods.ExplicitMods.size() + mods.ImplicitMods.size() + mods.EnchantMods.size() +
                         mods.HellscapeMods.size() + mods.CrucibleMods.size());
    for (auto list : {&mods.ExplicitMods, &mods.ImplicitMods, &mods.EnchantMods, &mods.HellscapeMods,
                      &mods.CrucibleMods}) {
        if (!result.identified && list != &mods.ImplicitMods)
            continue;
        for (auto& m : *list) {
            // Some snapshots only expose the stat key through the ID field.
            if (m.StatKey.empty() && m.Name.empty() && m.Id.starts_with("map_"))
                m.StatKey = m.Id;
            result.rolls.push_back({std::move(m.Id),
                                    m.Hash32,
                                    {m.Value0, m.Value1},
                                    m.StatKey.empty() ? std::move(m.Name) : std::move(m.StatKey),
                                    std::move(m.AffixName),
                                    m.GenerationType,
                                    list == &mods.ExplicitMods,
                                    list == &mods.ImplicitMods,
                                    list == &mods.EnchantMods});
        }
    }
    return result;
}

struct MatchedShopItem {
    const PluginSDK::InventoryItem* item;
    std::optional<ItemDetails> details;
    std::optional<std::vector<ItemSkill>> skills;
};

inline bool shopStillMatches(const PluginSDK::Context& ctx, uint64_t area, const ShopRead& initial,
                             const std::vector<MatchedShopItem>& matched) {
    auto current = readShop(ctx, area);
    if (!current.published())
        return false;
    if (initial.stamp && initial.stamp == current.stamp)
        return true;
    if (!sameShop(initial.stock, current.stock))
        return false;

    for (const auto& [item, details, skills] : matched) {
        if ((details && readDetails(ctx, *item) != *details) ||
            (skills && readSkills(ctx, item->Address) != skills))
            return false;
    }
    if (matched.empty())
        return true;
    auto final = readShop(ctx, area);
    return final.published() && sameShop(current.stock, final.stock);
}

}
