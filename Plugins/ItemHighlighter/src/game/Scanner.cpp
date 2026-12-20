#include "Scanner.h"

namespace items {
namespace {
constexpr int maxReadsPerScan = 24;
constexpr auto cacheLifetime = std::chrono::seconds(2);

}

Scanner::ScanProfile::ScanProfile(const Profile& source) : profile(source) {
    if (!profile.ruleGroups.empty()) {
        std::vector<Rule> ordered;
        ordered.reserve(profile.rules.size());
        for (size_t i : profile.ruleOrder())
            ordered.push_back(std::move(profile.rules[i]));
        profile.rules = std::move(ordered);
    }
    auto& common = rulesByCategory[anyType];
    std::set<int> disabledGroups;
    for (const auto& group : profile.ruleGroups)
        if (!group.enabled)
            disabledGroups.insert(group.id);
    for (size_t i = 0; i < profile.rules.size(); ++i) {
        const auto& rule = profile.rules[i];
        if (!rule.enabled || !rule.style.visible() || disabledGroups.contains(rule.groupId))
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
    frame = {};
}

void Scanner::update(const Profile& p) {
    auto next = std::make_shared<const ScanProfile>(p);
    std::lock_guard lock(mutex);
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

const ItemDetails* Scanner::cachedDetails(const Visible& visible, uint64_t stamp, Clock::time_point now, int& reads) {
    const auto& item = *visible.item;
    const auto found = cache.find(item.Address);
    const bool sameItem = found != cache.end() && found->second.path == visible.path &&
                          found->second.uniqueName == item.UniqueName && found->second.stamp == stamp &&
                          found->second.inventory == visible.inventory &&
                          found->second.rarity == item.Rarity && found->second.itemLevel == item.ItemLevel &&
                          found->second.craftedModCount == item.CraftedModCount &&
                          found->second.identified == item.IsIdentified &&
                          found->second.snapshotCorrupted == item.IsCorrupted &&
                          found->second.revision == visible.revision;
    if (sameItem && found->second.details.rarity >= 0 && now - found->second.readAt < cacheLifetime)
        return &found->second.details;
    if (!visible.npc && reads >= maxReadsPerScan)
        return sameItem && found->second.details.rarity >= 0 ? &found->second.details : nullptr;
    Cached current{visible.path, item.UniqueName, stamp, item.IsIdentified, item.IsCorrupted, visible.revision, visible.inventory,
                   item.Rarity, item.ItemLevel, item.CraftedModCount, readDetails(*ctx, item), now};
    auto entry = cache.insert_or_assign(item.Address, std::move(current)).first;
    if (!visible.npc)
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
            entry.uniqueName == item.UniqueName && entry.rarity == item.Rarity &&
            entry.itemLevel == item.ItemLevel && entry.craftedModCount == item.CraftedModCount &&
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
        item.Address, CachedSkills{visible.path, item.UniqueName, item.Rarity, item.ItemLevel,
                                   item.CraftedModCount, visible.inventory, visible.revision, stamp,
                                   item.IsIdentified, item.IsCorrupted, now, std::move(*skills)});
    return &entry->second.skills;
}

void Scanner::collectVisibleItems(const PluginSDK::Inventory& inv, Scope scope, bool npc, float w, float h,
                                  bool includeUnknown, std::vector<Visible>& visible) const {
    for (const auto& it : inv.Items) {
        auto b = itemBox(inv, it, w, h);
        if (!b || !it.Address)
            continue;
        auto path = resolveItemPath(*ctx, *catalog, it, npc);
        const auto& type = catalog->typeFor(path);
        if (catalog->categoryOfBase.contains(path) ||
            (path.starts_with("Metadata/Items/") && (type != anyType || includeUnknown)))
            visible.push_back({&it, &type, std::move(path), *b,
                               inv.InventoryId, inv.ServerRequestCounter, npc, scope});
    }
}

Frame Scanner::scan(const ScanProfile& plan, float w, float h) {
    const auto& p = plan.profile;
    Frame out;
    if (!ctx->Game.IsInGame() || !ctx->Game.IsForeground() || ctx->Game.IsHostAutomationActive()) {
        clearCache();
        return out;
    }
    out.area = ctx->Game.GetAreaChangeCounter();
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
            const bool needsSkills = !r.grantedSkill.empty();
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
                // A deferred or failed read is not a negative match. Do not
                // paint this item with a less specific rule while waiting.
                if (!skills)
                    break;
                if (!matchesSkill(r, *catalog, *skills))
                    continue;
            }
            const bool needsDetails = needsItemDetails(r, checkDanger);
            if (needsDetails) {
                if (!checkedDetails) {
                    checkedDetails = true;
                    if (v.npc && !shop.stamp) {
                        vendorDetails = readDetails(*ctx, item);
                        details = &*vendorDetails;
                    } else {
                        const int previousReads = reads;
                        details = cachedDetails(v, v.npc ? shop.stamp : 0, now, reads);
                        if (reads != previousReads)
                            cursor = start + step + 1;
                    }
                }
                if (!details || (checkDanger && details->rarity < 0))
                    break;
            }
            auto color = evaluateCandidate(r, *catalog, *v.key, v.path, details, checkDanger).color;
            if (!color)
                continue;
            auto& target = v.npc ? shopMatches : out.boxes;
            target.push_back({v.box, *color, v.scope, r.style});
            if (v.npc && (needsDetails || needsSkills))
                matchedDetails.push_back({&item, needsDetails ? (vendorDetails ? std::move(vendorDetails)
                                                                             : std::optional{*details}) : std::nullopt,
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
    out.at = Clock::now();
    return out;
}

void Scanner::run() {
    std::unique_lock lock(mutex);
    while (!stopping) {
        const auto generation = version;
        if (width > 0 && height > 0 && Clock::now() - heartbeat < std::chrono::seconds(1) && profile->active) {
            auto p = profile;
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
                        next = scan(*p, w, h);
                } else {
                    clearCache();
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
