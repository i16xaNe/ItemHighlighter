#pragma once
#include "Inventory.h"
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

namespace items {
using Clock = std::chrono::steady_clock;

struct Highlight {
    Box rect;
    int color;
    size_t rule;
    uintptr_t address;
    Scope scope;
    Rank rank;
    std::string base;
    bool best = false;
};

struct Frame {
    uint64_t area = 0;
    std::vector<Highlight> boxes;
    Clock::time_point at{};
};

class Scanner {
  public:
    ~Scanner();
    void start(const PluginSDK::Context* c, const Catalog& data, const Profile& p);
    void stop();
    void update(const Profile& p, bool resetWinners);
    std::shared_ptr<const Frame> tick(float w, float h, uint64_t area);

  private:
    struct ScanProfile {
        explicit ScanProfile(const Profile& source);

        Profile profile;
        std::unordered_map<std::string, std::vector<size_t>> rulesByCategory;
        std::vector<size_t> dangerRules;
        bool active = false;
        bool needsCharacterLevel = false;
        bool includesUnknown = false;

        const std::vector<size_t>& rulesFor(const std::string& category) const;
    };

    const PluginSDK::Context* ctx = nullptr;
    const Catalog* catalog = nullptr;
    std::mutex mutex;
    std::condition_variable wake;
    std::thread worker;
    bool stopping = false;
    std::shared_ptr<const ScanProfile> profile;
    uint64_t version = 0;
    float width = 0, height = 0;
    Clock::time_point heartbeat{};
    std::shared_ptr<const Frame> frame;

    struct Cached {
        std::string path;
        bool identified, snapshotCorrupted;
        int revision, inventory, rarity, itemLevel, craftedModCount;
        ItemDetails details;
        Clock::time_point readAt;
    };

    std::unordered_map<uintptr_t, Cached> cache;

    struct CachedSkills {
        std::string path;
        int inventory, revision;
        uint64_t stamp;
        bool identified, corrupted;
        Clock::time_point readAt;
        std::vector<ItemSkill> skills;
    };

    struct Visible {
        const PluginSDK::InventoryItem* item;
        const Category* cat;
        const std::string* key;
        std::string path;
        Box box;
        int inventory, revision;
        bool npc;
        Scope scope;
    };

    std::unordered_map<uintptr_t, CachedSkills> skillCache;
    uint64_t lastArea = 0;
    uint64_t selectionEpoch = 0, lastSelectionEpoch = 0;
    std::vector<uintptr_t> previousWinners;
    size_t cursor = 0;

    void collectVisibleItems(const PluginSDK::Inventory& inv, Scope scope, bool npc, float w, float h,
                             bool includeUnknown, std::vector<Visible>& visible) const;
    const ItemDetails* cachedDetails(const Visible& visible, Clock::time_point now, int& reads);
    void clearCache();
    const std::vector<ItemSkill>* cachedSkills(const Visible& visible, uint64_t stamp, Clock::time_point now,
                                               int& reads);
    Frame scan(const ScanProfile& plan, uint64_t selection, float w, float h);
    void run();
};
}
