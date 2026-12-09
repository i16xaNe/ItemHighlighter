#include "Highlighter.h"
#include "ItemIcons.h"
#include "RuleColor.h"

namespace items {

void Highlighter::DrawUI() {
    if (!loaded || !ctx()->ImGuiContext)
        return;
    bindImGui();
    if (!ctx()->Game.IsInGame() || !ctx()->Game.IsForeground() || ctx()->Game.IsHostAutomationActive()) {
        last.reset();
        wellOfSouls.hide();
        return;
    }
    auto size = ImGui::GetIO().DisplaySize;
    const auto area = ctx()->Game.GetAreaChangeCounter();
    auto* dl = ctx()->Game.IsMenuVisible() ? ImGui::GetBackgroundDrawList() : ImGui::GetForegroundDrawList();
    auto origin = ImGui::GetMainViewport()->Pos;
    if (settings.wellOfSoulsTiers)
        wellOfSouls.draw(*ctx(), area, *dl, origin);
    last = scanner.tick(size.x, size.y, area);
    if (!last)
        return;
    const int fillAlpha = highlightAlpha(settings.fillTransparency);
    const int borderAlpha = highlightAlpha(settings.borderTransparency);
    for (auto& box : last->boxes) {
        auto& b = box.rect;
        int color = box.color;
        ImVec2 a(origin.x + b.x + 1, origin.y + b.y + 1),
            end(origin.x + b.x + b.w - 1, origin.y + b.y + b.h - 1);
        if (fillAlpha)
            dl->AddRectFilled(a, end, rgba(color, fillAlpha));
        if (borderAlpha)
            dl->AddRect(a, end, rgba(color, borderAlpha), 2.f, 2.4f);
        if (box.best) {
            float radius = std::min({ImGui::GetFontSize() * .7f, b.w * .22f, b.h * .22f});
            drawStar(dl, {end.x - radius - 2, a.y + radius + 2}, radius);
        }
    }
}

}
