#pragma once
#include "Inventory.h"
#include <chrono>
#include "imgui.h"

namespace items {

class WellOfSouls {
  public:
    void hide();
    void draw(const PluginSDK::Context& ctx, uint64_t area, ImDrawList& drawList, ImVec2 origin);

  private:
    uintptr_t panel = 0;
    uint64_t lastArea = 0;
    std::chrono::steady_clock::time_point nextScan{};
    std::array<Box, 3> boxes{};
    std::array<int, 3> tiers{};
};

}
