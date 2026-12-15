#include "Scanner.h"

namespace items {
namespace {
constexpr int maxReadsPerScan = 24;
constexpr auto cacheLifetime = std::chrono::seconds(2);

void markWinners(std::vector<Highlight>& boxes, std::vector<uintptr_t>& previous, size_t ruleCount) {
    previous.resize(ruleCount);
    std::vector<Highlight*> winners(ruleCount, nullptr);
    for (auto& box : boxes) {
        box.best = false;
        if (box.rank.empty())
            continue;
        auto& winner = winners[box.rule];
        auto tieOrder = [&](const Highlight& h) {
            return std::tuple(h.address != previous[h.rule], h.address, h.rect.y, h.rect.x);
        };
        if (!winner || box.rank > winner->rank ||
            (box.rank == winner->rank && tieOrder(box) < tieOrder(*winner)))
            winner = &box;
    }
    for (size_t i = 0; i < ruleCount; ++i) {
        previous[i] = winners[i] ? winners[i]->address : 0;
        if (winners[i])
            winners[i]->best = true;
    }
}

}

Scanner::ScanProfile::ScanProfile(const Profile& source) : profile(source) {
    auto& common = rulesByCategory[anyType];
    std::set<int> disabledGroups;
    for (const auto& group : profile.ruleGroups)
        if (!group.enabled)
            disabledGroups.insert(group.id);
    for (size_t i = 0; i < profile.rules.size(); ++i) {
        const auto& rule = profile.rules[i];
        if (!rule.enabled || disabledGroups.contains(rule.groupId))
            continue;
        rulesByCategory[rule.category].push_back(i);
        if (rule.category == shieldsType)
            for (const char* child : shieldSubtypes)
                rulesByCategory[child].push_back(i);
        active = true;
        needsCharacterLevel |= usesCharacterLevel(rule);
        includesUnknown |= rule.category == anyType && rule.bases.empty();
        if (rule.category == "Waystones" && rule.minDangerous > 0 &&
            std::any_of(rule.conditions.begin(), rule.conditions.end(),
                        [](const Condition& c) { return c.enabled && c.role == ModRole::Dangerous; }))
            dangerRules.push_back(i);
    }
    active &= std::any_of(profile.scopes.begin(), profile.scopes.end(), [](bool enabled) { return enabled; });
    if (common.empty())
        return;
    for (auto& [category, rules] : rulesByCategory) {
        if (category == anyType)
            continue;
        std::vector<size_t> combined;
        combined.reserve(rules.size() + common.size());
        std::merge(rules.begin(), rules.end(), common.begin(), common.end(), std::back_inserter(combined));
        rules = std::move(combined);
    }
}

const std::vector<size_t>& Scanner::ScanProfile::rulesFor(const std::string& category) const {
    const auto found = rulesByCategory.find(category);
    return found == rulesByCategory.end() ? rulesByCategory.at(anyType) : found->second;
}

Scanner::~Scanner() {
    stop();
}

void Scanner::start(const PluginSDK::Context* c, const Catalog& data, const Profile& p) {
    stop();
    ctx = c;
    catalog = &data;
    profile = std::make_shared<const ScanProfile>(p);
    stopping = false;
    width = height = 0;
    worker = std::thread([this] { run(); });
}

void Scanner::stop() {
    {
        std::lock_guard lock(mutex);
        stopping = true;
    }
    wake.notify_all();
    if (worker.joinable())
        worker.join();
    clearCache();
    previousWinners.clear();
    frame = {};
}

void Scanner::update(const Profile& p, bool resetWinners) {
    auto next = std::make_shared<const ScanProfile>(p);
    std::lock_guard lock(mutex);
    if (resetWinners)
        ++selectionEpoch;
    profile = std::move(next);
    ++version;
    frame = {};
    wake.notify_one();
}

std::shared_ptr<const Frame> Scanner::tick(float w, float h, uint64_t area) {
    std::lock_guard lock(mutex);
    if (width != w || height != h) {
        frame = {};
        ++version;
        wake.notify_one();
    }
    width = w;
    height = h;
    heartbeat = Clock::now();
    if (!frame || frame->area != area || heartbeat - frame->at > std::chrono::seconds(1))
        return {};
    return frame;
}

void Scanner::clearCache() {
    cache.clear();
    skillCache.clear();
}

const ItemDetails* Scanner::cachedDetails(const Visible& visible, Clock::time_point now, int& reads) {
    const auto& item = *visible.item;
    const auto found = cache.find(item.Address);
    const bool sameItem = found != cache.end() && found->second.path == visible.path &&
                          found->second.inventory == visible.inventory &&
                          found->second.rarity == item.Rarity && found->second.itemLevel == item.ItemLevel &&
                          found->second.craftedModCount == item.CraftedModCount &&
                          found->second.identified == item.IsIdentified &&
                          found->second.snapshotCorrupted == item.IsCorrupted &&
                          found->second.revision == visible.revision;
    if (sameItem && found->second.details.rarity >= 0 && now - found->second.readAt < cacheLifetime)
        return &found->second.details;
    if (reads >= maxReadsPerScan)
        return sameItem ? &found->second.details : nullptr;
    Cached current{visible.path, item.IsIdentified, item.IsCorrupted, visible.revision, visible.inventory,
                   item.Rarity, item.ItemLevel, item.CraftedModCount, readDetails(*ctx, item), now};
    auto entry = cache.insert_or_assign(item.Address, std::move(current)).first;
    ++reads;
    return &entry->second.details;
}

const std::vector<ItemSkill>* Scanner::cachedSkills(const Visible& visible, uint64_t stamp,
                                                    Clock::time_point now, int& reads) {
    const auto& item = *visible.item;
    auto hit = skillCache.find(item.Address);
    if (hit != skillCache.end()) {
        const auto& entry = hit->second;
        if (entry.path == visible.path && entry.inventory == visible.inventory &&
            entry.revision == visible.revision && entry.stamp == stamp &&
            entry.identified == item.IsIdentified && entry.corrupted == item.IsCorrupted &&
            (stamp || now - entry.readAt < cacheLifetime))
            return &entry.skills;
    }
    if (!visible.npc) {
        if (reads >= maxReadsPerScan)
            return nullptr;
        ++reads;
    }
    auto skills = readSkills(*ctx, item.Address);
    if (!skills)
        return nullptr;
    auto [entry, _] = skillCache.insert_or_assign(
        item.Address, CachedSkills{visible.path, visible.inventory, visible.revision, stamp,
                                   item.IsIdentified, item.IsCorrupted, now, std::move(*skills)});
    return &entry->second.skills;
}

void Scanner::collectVisibleItems(const PluginSDK::Inventory& inv, Scope scope, bool npc, float w, float h,
                                  bool includeUnknown, std::vector<Visible>& visible) const {
    const auto all = catalog->categories.find(anyType);
    for (const auto& it : inv.Items) {
        auto b = itemBox(inv, it, w, h);
        if (!b || !it.Address)
            continue;
        std::string path = it.Path;
        auto found = catalog->categoryOfBase.find(path);
        if (found == catalog->categoryOfBase.end() && (npc || !it.IsCurrency) &&
            !path.starts_with("Metadata/Items/")) {
            auto entityPath = ctx->Inventory.ReadItemPath(it.Address);
            if (!entityPath.empty()) {
                path = std::move(entityPath);
                found = catalog->categoryOfBase.find(path);
            }
        }
        if (found == catalog->categoryOfBase.end()) {
            auto byName = catalog->pathByDisplayName.find(it.BaseTypeName);
            if (byName != catalog->pathByDisplayName.end())
                found = catalog->categoryOfBase.find(byName->second);
        }
        if (found != catalog->categoryOfBase.end())
            visible.push_back({&it, &catalog->categories.at(found->second), &found->second, found->first, *b,
                               inv.InventoryId, inv.ServerRequestCounter, npc, scope});
        else if (path.starts_with("Metadata/Items/")) {
            const auto folder = catalog->categoryByFolder.find(path.substr(0, path.find_last_of('/')));
            const auto type = folder != catalog->categoryByFolder.end() && !folder->second.empty()
                                  ? catalog->categories.find(folder->second)
                                  : all;
            if (type != all || includeUnknown)
                visible.push_back({&it, &type->second, &type->first, std::move(path), *b, inv.InventoryId,
                                   inv.ServerRequestCounter, npc, scope});
        }
    }
}

Frame Scanner::scan(const ScanProfile& plan, uint64_t selection, float w, float h) {
    const auto& p = plan.profile;
    Frame out;
    if (!ctx->Game.IsInGame() || !ctx->Game.IsForeground() || ctx->Game.IsHostAutomationActive()) {
        clearCache();
        return out;
    }
    out.area = ctx->Game.GetAreaChangeCounter();
    if (out.area != lastArea || lastSelectionEpoch != selection) {
        previousWinners.clear();
        lastSelectionEpoch = selection;
    }
    if (out.area != lastArea) {
        clearCache();
        lastArea = out.area;
    }
    int level = 0;
    if (plan.needsCharacterLevel) {
        const auto player = ctx->Entities.GetPlayer();
        if (player.Components.Player)
            level = ctx->Components.ReadPlayer(player.Components.Player).Level;
    }
    auto inventories = ctx->Inventory.GetAll();
    bool stash = p.scopes[Stash] && ctx->Game.EnumerateStashTabs(PluginSDK::StashDomain::Own).IsOpen();
    std::vector<Visible> visible;
    const auto all = catalog->categories.find(anyType);
    for (auto& inv : inventories) {
        if (inv.InventoryId == npcShopId || inv.Items.empty())
            continue;
        const char* raw = ctx->Inventory.GetName(inv.InventoryId);
        const char* name = raw ? raw : "";
        bool externalGrid = inv.TotalBoxesY >= 4 && inv.TotalBoxesX >= 4;
        Scope scope = scopeOf(inv.InventoryId, name, stash, externalGrid);
        if (scope != Other && p.scopes[scope])
            collectVisibleItems(inv, scope, false, w, h, plan.includesUnknown, visible);
    }
    ShopRead shop{};
    if (p.scopes[Shop]) {
        shop = readShop(*ctx, out.area);
        if (shop.published())
            collectVisibleItems(shop.stock, Shop, true, w, h, plan.includesUnknown, visible);
    }
    std::vector<Highlight> shopMatches;
    std::vector<MatchedShopItem> matchedDetails;
    auto now = Clock::now();
    std::erase_if(cache, [&](auto& kv) { return now - kv.second.readAt > std::chrono::seconds(6); });
    std::erase_if(skillCache, [&](auto& kv) { return now - kv.second.readAt > std::chrono::seconds(6); });
    const bool skillsSupported = ctx->Inventory.HasGrantedSkills();
    size_t start = visible.empty() ? 0 : cursor % visible.size();
    int reads = 0, skillReads = 0;
    for (size_t step = 0; step < visible.size(); ++step) {
        const auto& v = visible[(start + step) % visible.size()];
        auto& item = *v.item;
        std::optional<ItemDetails> vendorDetails;
        std::optional<std::vector<ItemSkill>> vendorSkills;
        const std::vector<ItemSkill>* skills = nullptr;
        const ItemDetails* details = nullptr;
        bool checkedSkills = false;
        bool checkedDetails = false;
        const auto& candidates = plan.rulesFor(*v.key);
        const size_t dangerCount = *v.key == "Waystones" ? plan.dangerRules.size() : 0;
        for (size_t pass = 0; pass < dangerCount + candidates.size(); ++pass) {
            const bool checkDanger = pass < dangerCount;
            const size_t ri = checkDanger ? plan.dangerRules[pass] : candidates[pass - dangerCount];
            const auto& r = p.rules[ri];
            if (!candidate(r, *v.key, v.path, level))
                continue;
            const bool needsSkills = !checkDanger && !r.grantedSkill.empty();
            if (needsSkills) {
                if (!skillsSupported || item.IsCurrency)
                    continue;
                if (!checkedSkills) {
                    checkedSkills = true;
                    if (v.npc && !shop.stamp) {
                        vendorSkills = readSkills(*ctx, item.Address);
                        if (vendorSkills)
                            skills = &*vendorSkills;
                    } else {
                        int previousReads = skillReads;
                        skills = cachedSkills(v, v.npc ? shop.stamp : 0, now, skillReads);
                        if (skillReads != previousReads)
                            cursor = start + step + 1;
                    }
                }
                if (!skills || !matchesSkill(r, *catalog, *skills))
                    continue;
            }
            const int minItemLevel = r.usesLevelFilters() ? r.minItemLevel : 0;
            const bool needsDetails =
                checkDanger || minItemLevel > 0 || r.rarity >= 0 || r.corruption != Corruption::Any ||
                (!r.isUnique() && (r.minFreePrefixes || r.minFreeSuffixes)) ||
                (!r.conditions.empty() &&
                 (r.minRequired || r.minAdditional || (r.markBest && !r.criteria.empty())));
            if (needsDetails) {
                if (!checkedDetails) {
                    checkedDetails = true;
                    if (v.npc) {
                        vendorDetails = readDetails(*ctx, item);
                        details = &*vendorDetails;
                    } else {
                        const int previousReads = reads;
                        details = cachedDetails(v, now, reads);
                        if (reads != previousReads)
                            cursor = start + step + 1;
                    }
                }
                if (!details) {
                    if (checkDanger)
                        break;
                    continue;
                }
            }
            if (!matchesCorruption(r.corruption, details ? details->corrupted : std::nullopt))
                continue;
            auto unique = catalog->selectedUnique(r);
            if (!r.uniqueItem.empty() && (!unique || !details || details->rarity != 3 ||
                                          !unique->matches(v.path, details->uniqueName)))
                continue;
            const auto& mods = unique ? unique->modifiers : *v.cat;
            if (needsDetails && !checkDanger) {
                if (minItemLevel > 0 && details->itemLevel < minItemLevel)
                    continue;
                if (r.rarity >= 0 && r.rarity != details->rarity)
                    continue;
                if (!fitsFreeSlots(r, *v.key, *v.cat, details->rarity, details->identified, details->rolls))
                    continue;
            }
            static const std::vector<Roll> noRolls;
            Rank rank;
            std::optional<int> color;
            if (checkDanger) {
                if (matchesDanger(r, mods, details->rolls))
                    color = r.dangerColor;
            } else {
                color = matchColor(r, mods, needsDetails ? details->rolls : noRolls,
                                   r.markBest && !r.criteria.empty() ? &rank : nullptr,
                                   !unique && r.category == anyType ? &all->second : &mods);
            }
            if (!color)
                continue;
            auto& target = v.npc ? shopMatches : out.boxes;
            std::string base = rank.empty() ? std::string{} : v.path;
            target.push_back({v.box, *color, ri, item.Address, v.scope, std::move(rank), std::move(base)});
            if (v.npc && (needsDetails || needsSkills))
                matchedDetails.push_back({&item, needsDetails ? std::move(vendorDetails) : std::nullopt,
                                          needsSkills ? std::optional{*skills} : std::nullopt});
            break;
        }
    }
    if (!shopMatches.empty()) {
        const bool stable = shopStillMatches(*ctx, out.area, shop, matchedDetails);
        if (stable) {
            out.boxes.insert(out.boxes.end(), std::make_move_iterator(shopMatches.begin()),
                             std::make_move_iterator(shopMatches.end()));
        }
    }
    if (out.area != ctx->Game.GetAreaChangeCounter())
        return {};
    if (p.scopes[Shop])
        ctx->Inventory.Scan(npcShopId);
    markWinners(out.boxes, previousWinners, p.rules.size());
    out.at = Clock::now();
    return out;
}

void Scanner::run() {
    std::unique_lock lock(mutex);
    while (!stopping) {
        const auto generation = version;
        if (width > 0 && height > 0 && Clock::now() - heartbeat < std::chrono::seconds(1) && profile->active) {
            auto p = profile;
            auto selection = selectionEpoch;
            float w = width, h = height;
            lock.unlock();
            Frame next;
            try {
                if (ctx->Game.IsInGame() && ctx->Game.IsForeground() && !ctx->Game.IsHostAutomationActive()) {
                    auto area = ctx->Game.GetAreaChangeCounter();
                    ctx->Inventory.Scan(-1);
                    lock.lock();
                    if (wake.wait_for(lock, std::chrono::milliseconds(85),
                                      [&] { return stopping || version != generation; }))
                        continue;
                    lock.unlock();
                    if (area == ctx->Game.GetAreaChangeCounter())
                        next = scan(*p, selection, w, h);
                }
            } catch (const std::exception&) {
                clearCache();
            }
            lock.lock();
            if (generation == version && !stopping)
                frame =
                    next.at == Clock::time_point{} ? nullptr : std::make_shared<const Frame>(std::move(next));
        } else {
            frame = {};
            clearCache();
        }
        wake.wait_for(lock, std::chrono::milliseconds(230),
                      [&] { return stopping || version != generation; });
    }
}
}
