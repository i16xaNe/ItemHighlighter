#include "game/Scanner.h"
#include "game/Unveil.h"
#include "TabletRule.h"
#include <atomic>
#include <cstring>
#include <iostream>

using namespace items;

namespace {
std::atomic<int> version{0};
std::atomic<bool> foreground{true}, readable{true};
int itemCount = 1;
const char* itemPath = "Metadata/Items/TowerAugment/RitualAugment";

size_t copyText(const char* value, char* dst, size_t capacity) {
    auto size = std::strlen(value) + 1;
    if (dst && capacity >= size)
        std::memcpy(dst, value, size);
    return size;
}

void enumerateItems(int32_t, PsdkInventoryItemVisitorFn visit, void* data) {
    InventoryItemAbi item{};
    item.address = 1;
    item.is_identified = 1;
    item.rarity = 2;
    item.screen_valid = 1;
    item.screen_x = 50;
    item.screen_y = 60;
    item.screen_w = 48;
    item.screen_h = 48;
    item.crafted_mod_count = version.load();
    for (int i = 0; i < itemCount; ++i) {
        item.address = i + 1;
        item.screen_x = 50 + (i % 10) * 50;
        item.screen_y = 60 + (i / 10) * 50;
        visit(&item, data);
    }
}

void enumerateMods(uintptr_t, PsdkModVisitorFn visit, void* data) {
    ModAbi gold{};
    gold.generation_type = 1;
    gold.value0 = 26;
    visit(&gold, PSDK_MOD_KIND_EXPLICIT, data);
    ModAbi cost{};
    cost.generation_type = 2;
    cost.hash32 = 3153441295u;
    cost.value0 = -30;
    visit(&cost, PSDK_MOD_KIND_EXPLICIT, data);
    ModAbi rarity{};
    rarity.generation_type = 1;
    rarity.value0 = 15;
    visit(&rarity, PSDK_MOD_KIND_EXPLICIT, data);
    ModAbi omen{};
    omen.generation_type = 2;
    omen.id_addr = version.load() == 0 ? 1 : 2;
    omen.value0 = 65;
    visit(&omen, PSDK_MOD_KIND_EXPLICIT, data);
}
}

int main() {
    HostAbi host{};
    host.size_bytes = sizeof(host);
    host.version = PLUGIN_SDK_VERSION;
    host.game.is_in_game = []() -> int32_t { return 1; };
    host.game.is_foreground = []() -> int32_t { return foreground.load(); };
    host.inventory.enumerate = [](PsdkInventoryVisitorFn visit, void* data) {
        InventoryAbi inv{};
        inv.inventory_id = 36;
        visit(&inv, data);
    };
    host.inventory.get_name = [](int32_t) { return "Stash1"; };
    host.inventory.enumerate_items = enumerateItems;
    host.inventory.read_item_mods_summary = [](uintptr_t, ItemModsSummaryAbi* summary) -> int32_t {
        if (!readable)
            return 0;
        summary->rarity = 2;
        summary->valid = summary->is_identified = 1;
        return 1;
    };
    host.inventory.read_item_path = [](uintptr_t, char* dst, size_t n) {
        return copyText(itemPath, dst, n);
    };
    host.memory.read_string = [](uintptr_t id, char* dst, size_t n) {
        return copyText(id == 1 ? "map_ritual_omen_chance_+%" : "TowerRitualMagicMonsters", dst, n);
    };
    host.inventory.enumerate_item_mods_by_entity = enumerateMods;
    PluginSDK::Context context{};
    context.Inventory.Init(&host.inventory, &host);
    context.Game.Init(&host.game, &host);
    auto catalog = Catalog::load("Plugins/ItemHighlighter/catalog.json");
    {
        PluginSDK::UnveilOption offer;
        offer.Index = 1;
        offer.Id = "IncreasedAccuracy8";
        offer.GenerationType = 1;
        const std::string ring = "Metadata/Items/Rings/FourRing1";
        const std::string quiver = "Metadata/Items/Quivers/FourQuiver1";
        if (unveilLabel(catalog, ring, offer, true).text != "T1*" ||
            unveilLabel(catalog, quiver, offer, true).text != "T2*" ||
            unveilLabel(catalog, "", offer, true).text != "T?")
            return 40;
        offer.Hash32 = 3851656426u;
        offer.Id.clear();
        if (unveilLabel(catalog, quiver, offer, false).text != "T2*")
            return 41;
        offer.Id = "Unknown";
        if (unveilLabel(catalog, ring, offer, false).text != "T?")
            return 42;
        offer.Tier = 3;
        if (unveilLabel(catalog, ring, offer, false).text != "T3")
            return 43;
        offer.Id = "AbyssModArmourJewelleryUlamanSuffixLightningChaosResistance";
        if (unveilLabel(catalog, ring, offer, true).text != "Уламан  T3")
            return 44;
        offer.Tier = 0;
        offer.ItemEntity = 5;
        offer.GenerationType = 2;
        auto second = offer;
        second.Index = 0;
        second.Id = "AbyssModArmourJewelleryAmanamuSuffixFireChaosResistance";
        auto third = offer;
        third.Index = 2;
        third.Id = "AbyssModArmourJewelleryKurgalSuffixColdChaosResistance";
        auto labels = unveilLabels(context, catalog, {offer, third, second}, true);
        if (labels[0].text != "Аманаму" || labels[1].text != "Уламан" || labels[2].text != "Каргал")
            return 45;
        labels = unveilLabels(context, catalog, {third, offer, second}, false);
        if (labels[0].text != "Amanamu" || labels[1].text != "Ulaman" || labels[2].text != "Kurgal")
            return 46;
        labels = unveilLabels(context, catalog, {second, second, third}, false);
        if (!labels[0].text.empty() || !labels[1].text.empty() || labels[2].text != "Kurgal")
            return 47;
        second.ItemEntity = 6;
        labels = unveilLabels(context, catalog, {second, third}, false);
        if (!labels[0].text.empty() || !labels[2].text.empty())
            return 48;
        offer.Id.clear();
        offer.AffixName = "Усиленная Каргалом";
        if (unveilFamily(offer) != Lich::Kurgal)
            return 49;
        std::cout << "PASS Well of Souls RU/EN, three Liches, class-specific tiers, unknown and duplicate slots\n";
    }
    Rule grant;
    for (const auto& [id, names] : catalog.grantedSkills) {
        grant.grantedSkill = id;
        grant.minGrantedSkillLevel = 10;
        if (!matchesSkill(grant, catalog, {{id, 10}}) || matchesSkill(grant, catalog, {{id, 9}}) ||
            catalog.skillSprite(id) < 0 || names[0].empty() || names[1].empty())
            return 20;
    }
    grant.grantedSkill = "skillgemwitheringpresence";
    if (!matchesSkill(grant, catalog, {{"uniqueskillgemwitheringpresence2", 10}}))
        return 21;
    grant = {};
    grant.rarity = 2;
    for (const auto& [base, type] : catalog.categoryOfBase) {
        grant.category = type;
        grant.bases = {base};
        auto skills = catalog.availableSkills(grant);
        auto it = catalog.skillsByBase.find(base);
        if (catalog.baseSprite(base) < 0 || (it == catalog.skillsByBase.end() ? !skills.empty() : skills != it->second))
            return 22;
        for (const auto& id : skills) {
            grant.grantedSkill = id;
            grant.minGrantedSkillLevel = 5;
            if (catalog.normalizeSkill(grant))
                return 23;
            ItemDetails sample;
            sample.rarity = 2;
            std::vector<ItemSkill> live{{id, 5}};
            if (!evaluate(grant, catalog, type, base, 1, &sample, &live).color)
                return 24;
            live.front().level = 4;
            if (evaluate(grant, catalog, type, base, 1, &sample, &live).color)
                return 25;
        }
    }
    grant.category = "Bows";
    grant.bases.clear();
    grant.grantedSkill = Rule::anyGrantedSkill;
    if (!catalog.availableSkills(grant).empty() || !catalog.normalizeSkill(grant) ||
        !grant.grantedSkill.empty() || grant.minGrantedSkillLevel)
        return 26;
    grant.category = "Amulets";
    grant.bases = {"Metadata/Items/Amulets/FourAmuletB1a","Metadata/Items/Amulets/FourAmuletB1b"};
    if (!catalog.availableSkills(grant).contains("skillgemarcaneparry") ||
        !catalog.availableSkills(grant).contains("skillgemblink"))
        return 27;
    grant.grantedSkill = "skillgemblink";
    grant.minGrantedSkillLevel = 8;
    grant.bases.erase("Metadata/Items/Amulets/FourAmuletB1b");
    if (!catalog.normalizeSkill(grant) || grant.minGrantedSkillLevel || !grant.grantedSkill.empty())
        return 28;
    grant = {};
    grant.rarity = 3;
    for (const auto& [id, item] : catalog.uniques) {
        grant.uniqueItem = id;
        if (catalog.availableSkills(grant) != item.skills)
            return 29;
        for (auto& name : item.name) {
            ItemDetails sample;
            sample.rarity = 3;
            sample.uniqueName = name;
            const auto& base = *item.bases.begin();
            for (const auto& key : item.skills) {
                grant.grantedSkill = key;
                std::vector<ItemSkill> live{{key, 1}};
                if (!evaluate(grant, catalog, catalog.typeFor(base), base, 1, &sample, &live).color)
                    return 30;
            }
        }
    }
    std::cout << "PASS All skill levels, base pools, unique skills in RU/EN and stale filter resets\n";
    Profile profile{"Test"};
    profile.scopes = {false, true, false};
    Rule r = sampleRitualTablet();
    r.color = 0x18CACA;
    Rule hidden;
    hidden.style.fill = hidden.style.border = false;
    profile.rules.push_back(hidden);
    r.style.borderWidth = 6;
    r.style.fill = false;
    profile.rules.push_back(r);
    Scanner scanner;
    Rule unique;
    unique.rarity = 3;
    unique.uniqueItem = "Midnight_Braid";
    unique.conditions = {{"unique/UniqueIncreasedMana10"}};
    unique.minRequired = 1;
    ItemDetails test;
    test.rarity = 3;
    test.identified = true;
    test.uniqueName = "Полуночная тесьма";
    test.rolls = {Roll{"UniqueIncreasedMana27", 0, {}}};
    const std::string belt = "Metadata/Items/Belts/FourBelt2";
    auto reason = [&] { return evaluate(unique, catalog, "Belts", belt, 1, &test, nullptr).reason; };
    if (reason() != Reason::Match || !identifyRoll(catalog, belt, test, test.rolls[0]))
        return 10;
    test.uniqueName = "Other";
    if (reason() != Reason::Unique)
        return 11;
    test.uniqueName = "Midnight Braid";
    test.rolls[0].id = "FutureUnknownRoll";
    if (reason() != Reason::Required || identifyRoll(catalog, belt, test, test.rolls[0]))
        return 12;
    unique.conditions = {{exactKey(test.rolls[0])}};
    if (reason() != Reason::Match)
        return 13;
    unique.enabled = false;
    if (reason() != Reason::Disabled)
        return 14;
    unique.enabled = true;
    unique.bases = {"Unknown"};
    if (reason() != Reason::Base)
        return 15;
    std::cout << "Unique names, diagnostics and unknown exact mods passed\n";
    scanner.start(&context, catalog, profile);
    auto wait = [&](size_t expected) {
        const auto limit = Clock::now() + std::chrono::milliseconds(1400);
        while (Clock::now() < limit) {
            auto frame = scanner.tick(1280, 720, 0);
            if (frame && frame->boxes.size() == expected)
                return !expected ||
                       (frame->boxes[0].scope == Stash && frame->boxes[0].color == r.color &&
                        !frame->boxes[0].style.fill && frame->boxes[0].style.borderWidth == 6);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    };
    if (!wait(1))
        return 1;
    std::cout << "PASS Stash tablet highlighted via SDK path, hash and stat fallback\n";
    version = 1;
    if (!wait(0))
        return 2;
    std::cout << "PASS In-place item change clears stale matches before cache expiry\n";
    scanner.stop();
    version = 0;
    itemCount = 25;
    Rule fallback;
    fallback.color = 0xFF00FF;
    profile.rules.push_back(fallback);
    scanner.start(&context, catalog, profile);
    bool complete = false;
    const auto deadline = Clock::now() + std::chrono::seconds(2);
    while (Clock::now() < deadline) {
        auto frame = scanner.tick(1280, 720, 0);
        if (frame) {
            for (const auto& box : frame->boxes)
                if (box.color == fallback.color)
                    return 31;
            if (frame->boxes.size() == itemCount) {
                complete = true;
                break;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    if (!complete)
        return 32;
    std::cout << "PASS Pending reads never fall through to a lower rule on a 25-item scan\n";
    foreground = false;
    std::this_thread::sleep_for(std::chrono::milliseconds(520));
    if (scanner.tick(1280, 720, 0))
        return 33;
    readable = false;
    foreground = true;
    const auto resume = Clock::now() + std::chrono::milliseconds(1200);
    std::shared_ptr<const Frame> resumed;
    while (Clock::now() < resume && !(resumed = scanner.tick(1280, 720, 0)))
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    if (!resumed || std::any_of(resumed->boxes.begin(), resumed->boxes.end(),
                                [&](const auto& box) { return box.color == r.color; }))
        return 34;
    std::cout << "PASS Resume discards cached highlights even when item revision is unchanged\n";
    scanner.stop();
    foreground = true;
    itemPath = "Metadata/Items/Maps/MapKeyTier1";
    itemCount = 1;
    Rule danger;
    danger.category = "Waystones";
    danger.conditions = {{"fixer/explicit/Danger"}};
    danger.conditions[0].role = ModRole::Dangerous;
    // Danger checks run ahead of the first ordinary rule, regardless of list order.
    profile.rules = {fallback, danger};
    scanner.start(&context, catalog, profile);
    if (!wait(0))
        return 35;
    readable = true;
    const auto retry = Clock::now() + std::chrono::seconds(2);
    while (Clock::now() < retry) {
        auto frame = scanner.tick(1280, 720, 0);
        if (frame && frame->boxes.size() == 1 && frame->boxes.front().color == fallback.color) {
            std::cout << "PASS Failed Waystone read blocks the fallback until a successful retry\n";
            return 0;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return 36;
}
