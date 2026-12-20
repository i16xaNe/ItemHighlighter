#pragma once
#include "Unveil.h"
#include <chrono>
#include "imgui.h"

namespace items {

class WellOfSouls {
  public:
    void hide();
    void draw(const PluginSDK::Context& ctx, const Catalog& catalog, bool ru, uint64_t area,
              ImDrawList& drawList, ImVec2 origin);

  private:
    uintptr_t panel = 0;
    uint64_t lastArea = 0;
    std::chrono::steady_clock::time_point nextScan{}, validUntil{};
    std::array<Box, 3> boxes{};
    std::array<UnveilLabel, 3> labels{};
};

}
