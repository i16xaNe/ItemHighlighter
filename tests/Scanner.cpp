#include "game/Scanner.h"
#include "TabletRule.h"
#include <atomic>
#include <cstring>
#include <iostream>

using namespace items;

namespace {
std::atomic<int> version{0};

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
    visit(&item, data);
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
    host.game.is_in_game = host.game.is_foreground = []() -> int32_t { return 1; };
    host.inventory.enumerate = [](PsdkInventoryVisitorFn visit, void* data) {
        InventoryAbi inv{};
        inv.inventory_id = 36;
        visit(&inv, data);
    };
    host.inventory.get_name = [](int32_t) { return "Stash1"; };
    host.inventory.enumerate_items = enumerateItems;
    host.inventory.read_item_mods_summary = [](uintptr_t, ItemModsSummaryAbi* summary) -> int32_t {
        summary->rarity = 2;
        summary->valid = summary->is_identified = 1;
        return 1;
    };
    host.inventory.read_item_path = [](uintptr_t, char* dst, size_t n) {
        return copyText("Metadata/Items/TowerAugment/RitualAugment", dst, n);
    };
    host.memory.read_string = [](uintptr_t id, char* dst, size_t n) {
        return copyText(id == 1 ? "map_ritual_omen_chance_+%" : "TowerRitualMagicMonsters", dst, n);
    };
    host.inventory.enumerate_item_mods_by_entity = enumerateMods;
    PluginSDK::Context context{};
    context.Inventory.Init(&host.inventory, &host);
    context.Game.Init(&host.game, &host);
    auto catalog = Catalog::load("Plugins/ItemHighlighter/catalog.json");
    Profile profile{"Test"};
    profile.scopes = {false, true, false};
    Rule r = sampleRitualTablet();
    r.color = 0x18CACA;
    profile.rules.push_back(r);
    Scanner scanner;
    scanner.start(&context, catalog, profile);
    auto wait = [&](size_t expected) {
        const auto limit = Clock::now() + std::chrono::milliseconds(1400);
        while (Clock::now() < limit) {
            auto frame = scanner.tick(1280, 720, 0);
            if (frame && frame->boxes.size() == expected)
                return !expected ||
                       (frame->boxes[0].scope == Stash && frame->boxes[0].color == r.color);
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
    return 0;
}
