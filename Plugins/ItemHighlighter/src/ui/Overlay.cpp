#include "Highlighter.h"
#include "RuleColor.h"

namespace items {

void Highlighter::DrawUI() {
    if (!loaded || !ctx()->ImGuiContext)
        return;
    bindImGui();
    if (!ctx()->Game.IsInGame() || !ctx()->Game.IsForeground() || ctx()->Game.IsHostAutomationActive()) {
        wellOfSouls.hide();
        return;
    }
    auto size = ImGui::GetIO().DisplaySize;
    const auto area = ctx()->Game.GetAreaChangeCounter();
    auto* dl = ctx()->Game.IsMenuVisible() ? ImGui::GetBackgroundDrawList() : ImGui::GetForegroundDrawList();
    auto origin = ImGui::GetMainViewport()->Pos;
    if (settings.wellOfSoulsTiers)
        wellOfSouls.draw(*ctx(), catalog, ru, area, *dl, origin);
    const auto last = scanner.tick(size.x, size.y, area);
    if (!last)
        return;
    for (const auto& box : last->boxes) {
        const auto& b = box.rect;
        drawHighlight(*dl, {origin.x + b.x + 1, origin.y + b.y + 1},
                      {origin.x + b.x + b.w - 1, origin.y + b.y + b.h - 1}, box.color, box.style);
    }
}
}
