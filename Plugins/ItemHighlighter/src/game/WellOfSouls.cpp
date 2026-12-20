#include "WellOfSouls.h"
#include <cmath>

namespace items {
namespace {

using Rows = std::array<Box, 3>;

std::optional<Rows> readRows(const PluginSDK::Context& ctx, uintptr_t panel) {
    // The observed panel contains the row wrappers a few levels below its root.
    // These are UI layout units, independent of resolution and screen scaling.
    std::vector<std::pair<uintptr_t, int>> nodes{{panel, 0}};
    std::vector<Box> rows;
    for (size_t i = 0; i < nodes.size() && i < 160; ++i) {
        const auto [node, depth] = nodes[i];
        const auto element = ctx.Ui.Read(node);
        if (!element.Valid || !element.IsVisible)
            continue;
        if (std::abs(element.UnscaledWidth - 760.f) <= 1.f &&
            std::abs(element.UnscaledHeight - 120.f) <= 1.f) {
            Box box{};
            if (ctx.Ui.ComputeScreenRect(node, box.x, box.y, box.w, box.h) && box.w > 0 && box.h > 0) {
                rows.push_back(box);
                continue;
            }
        }
        if (depth < 5) {
            for (auto child : ctx.Ui.GetChildren(node))
                nodes.emplace_back(child, depth + 1);
        }
    }
    if (rows.size() != 3)
        return {};
    std::sort(rows.begin(), rows.end(), [](const Box& a, const Box& b) { return a.y < b.y; });
    for (size_t i = 1; i < rows.size(); ++i) {
        const auto& a = rows[i - 1];
        const auto& b = rows[i];
        if (std::abs(a.x - b.x) > 2 || std::abs(a.w - b.w) > 2 ||
            std::abs(a.y + a.h - b.y) > a.h * .1f)
            return {};
    }
    return Rows{rows[0], rows[1], rows[2]};
}

std::optional<Rows> findRows(const PluginSDK::Context& ctx, uintptr_t& panel) {
    using Kind = PluginSDK::UiMatchKind;
    if (panel && ctx.Ui.IsVisible(panel))
        if (auto rows = readRows(ctx, panel))
            return rows;
    panel = 0;
    const auto root = ctx.Ui.GetGameUiRoot();
    if (!root)
        return {};
    const auto uiRoot = ctx.Ui.GetUiRoot();
    const bool russian = ctx.Lang.GameLanguage().gameCode == "ru";
    for (const auto label : {russian ? "Колодец душ" : "The Well of Souls", "Well of Souls"}) {
        auto anchors = ctx.Ui.FindElements(root, label, Kind::StringId, 20, true, 12);
        if (anchors.empty() && uiRoot && uiRoot != root)
            anchors = ctx.Ui.FindElements(uiRoot, label, Kind::StringId, 22, true, 12);
        for (auto node : anchors) {
            for (int level = 0; node && level < 6; ++level) {
                const auto element = ctx.Ui.Read(node);
                if (!element.Valid || !element.IsVisible)
                    break;
                if (element.ChildCount >= 3) {
                    if (auto rows = readRows(ctx, node)) {
                        panel = node;
                        return rows;
                    }
                }
                node = element.ParentAddress;
            }
        }
    }

    // The title can be a texture. In that case require the observed whole-panel
    // geometry as well as the three vertically stacked option rectangles.
    std::vector<std::pair<uintptr_t, int>> nodes{{root, 0}};
    if (uiRoot && uiRoot != root)
        nodes.emplace_back(uiRoot, 0);
    for (size_t i = 0; i < nodes.size() && i < 420; ++i) {
        const auto [node, depth] = nodes[i];
        const auto element = ctx.Ui.Read(node);
        if (!element.Valid || !element.IsVisible)
            continue;
        if (element.ChildCount == 7 && std::abs(element.UnscaledWidth - 960.f) < 30.f &&
            std::abs(element.UnscaledHeight - 1000.f) < 30.f) {
            if (auto rows = readRows(ctx, node)) {
                panel = node;
                return rows;
            }
        }
        if (depth < 3)
            for (auto child : ctx.Ui.GetChildren(node))
                nodes.emplace_back(child, depth + 1);
    }
    return {};
}

void drawLabel(ImDrawList& draw, ImVec2 origin, Box row, const UnveilLabel& label) {
    ImU32 ink = IM_COL32(237, 218, 164, 255);
    switch (label.family) {
    case Lich::Ulaman:  ink = IM_COL32(115, 219, 255, 255); break;
    case Lich::Amanamu: ink = IM_COL32(170, 235, 137, 255); break;
    case Lich::Kurgal:  ink = IM_COL32(220, 166, 255, 255); break;
    default:
        if (label.text == "T?")
            ink = IM_COL32(183, 184, 189, 255);
        break;
    }
    const bool named = label.family != Lich::None;
    const float fontSize = std::clamp(row.h * (named ? .175f : .21f), 9.f, 34.f);
    const float padding = fontSize * .42f;
    ImFont* font = ImGui::GetFont();
    const ImVec2 text = font->CalcTextSizeA(fontSize, FLT_MAX, 0.f, label.text.c_str());
    const float edge = origin.x + row.x + row.w;
    const float outside = edge + row.h * .08f + text.x + 2 * padding;
    const float right = named && outside < origin.x + ImGui::GetIO().DisplaySize.x - 4.f
                            ? outside : edge - row.h * .19f;
    const float center = origin.y + row.y + row.h * .5f;
    const ImVec2 a{right - text.x - 2 * padding, center - fontSize * .74f};
    const ImVec2 b{right, center + fontSize * .74f};
    const float rounding = fontSize * .20f;
    draw.AddRectFilled(a, b, IM_COL32(19, 17, 12, 237), rounding);
    draw.AddRect(a, b, named ? ink : IM_COL32(153, 131, 77, 220), rounding);
    draw.AddText(font, fontSize, {a.x + padding, center - text.y * .5f}, ink, label.text.c_str());
}

}

void WellOfSouls::hide() {
    panel = 0;
    nextScan = {};
    validUntil = {};
    labels = {};
}

void WellOfSouls::draw(const PluginSDK::Context& ctx, const Catalog& catalog, bool ru, uint64_t area,
                       ImDrawList& drawList, ImVec2 origin) {
    if (!ctx.Inventory.HasUnveilOptions())
        return;
    if (area != lastArea) {
        hide();
        lastArea = area;
    }
    if (panel && !ctx.Ui.IsVisible(panel))
        hide();
    const auto now = std::chrono::steady_clock::now();
    if (now >= nextScan) {
        const auto previousPanel = panel;
        const auto rows = findRows(ctx, panel);
        nextScan = now + std::chrono::milliseconds(rows ? 250 : 500);
        if (!rows) {
            labels = {};
        } else {
            boxes = *rows;
            const auto read = ctx.Inventory.ReadUnveilOptions();
            if (read.Status > 0 && static_cast<size_t>(read.Status) == read.Options.size()) {
                validUntil = now + std::chrono::milliseconds(500);
                labels = unveilLabels(ctx, catalog, read.Options, ru);
            } else if (read.Status != -1 || previousPanel != panel)
                labels = {};
        }
    }
    if (now >= validUntil)
        return;
    for (size_t i = 0; i < labels.size(); ++i)
        if (!labels[i].text.empty())
            drawLabel(drawList, origin, boxes[i], labels[i]);
}

}
