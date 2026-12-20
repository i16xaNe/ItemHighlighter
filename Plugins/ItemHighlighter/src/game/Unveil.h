#pragma once
#include "Inventory.h"

namespace items {

enum class Lich { None, Ulaman, Amanamu, Kurgal };

// These identify the offered modifier, not how the item was crafted.
inline Lich unveilFamily(const PluginSDK::UnveilOption& offer) {
    const auto& id = offer.Id;
    if (id.starts_with("AbyssMod")) {
        auto named = [&](std::string_view family) {
            const auto pos = id.find(family);
            if (pos == id.npos)
                return false;
            const auto tail = std::string_view(id).substr(pos + family.size());
            return tail.starts_with("Prefix") || tail.starts_with("Suffix");
        };
        if (named("Ulaman")) return Lich::Ulaman;
        if (named("Amanamu")) return Lich::Amanamu;
        if (named("Kurgal")) return Lich::Kurgal;
    }
    if (id.empty()) {
        const auto& name = offer.AffixName;
        if (name == "of Ulaman" || name == "Ulaman's" || name == "Уламана" || name.ends_with(" Уламаном"))
            return Lich::Ulaman;
        if (name == "of Amanamu" || name == "Amanamu's" || name == "Аманаму" || name.ends_with(" Аманаму"))
            return Lich::Amanamu;
        if (name == "of Kurgal" || name == "Kurgal's" || name == "Каргала" || name.ends_with(" Каргалом"))
            return Lich::Kurgal;
    }
    return Lich::None;
}

struct UnveilLabel {
    Lich family = Lich::None;
    std::string text;
};

inline int catalogUnveilTier(const Catalog& catalog, const std::string& base,
                             const PluginSDK::UnveilOption& offer) {
    const auto* pool = catalog.poolFor(base);
    if (!pool || (offer.Id.empty() && !offer.Hash32) ||
        (offer.GenerationType != 1 && offer.GenerationType != 2))
        return 0;
    const auto& category = catalog.categories.at(catalog.typeFor(base));
    int result = 0;
    for (const auto& key : *pool) {
        auto it = category.mods.find(key);
        if (it == category.mods.end())
            continue;
        const auto& mod = it->second;
        // Named and special groups often have a single placeholder tier in the filter.
        if (mod.desecrated || mod.corrupted || mod.generation != offer.GenerationType)
            continue;
        int tier = 0;
        if (!offer.Id.empty()) {
            const auto id = mod.byId.find(offer.Id);
            if (id == mod.byId.end())
                continue;
            tier = id->second;
        } else {
            const auto hash = mod.byHash.find(offer.Hash32);
            if (hash == mod.byHash.end())
                continue;
            tier = hash->second;
        }
        if (tier <= 0 || (result && result != tier))
            return 0;
        result = tier;
    }
    return result;
}

inline UnveilLabel unveilLabel(const Catalog& catalog, const std::string& base,
                               const PluginSDK::UnveilOption& offer, bool ru) {
    UnveilLabel label{unveilFamily(offer)};
    switch (label.family) {
    case Lich::Ulaman:  label.text = ru ? "Уламан" : "Ulaman"; break;
    case Lich::Amanamu: label.text = ru ? "Аманаму" : "Amanamu"; break;
    case Lich::Kurgal:  label.text = ru ? "Каргал" : "Kurgal"; break;
    default: break;
    }
    if (offer.Tier > 0) {
        if (!label.text.empty())
            label.text += "  ";
        label.text += "T" + std::to_string(offer.Tier);
    } else if (label.text.empty()) {
        const int tier = catalogUnveilTier(catalog, base, offer);
        label.text = tier ? "T" + std::to_string(tier) + "*" : "T?";
    }
    return label;
}

inline std::array<UnveilLabel, 3> unveilLabels(const PluginSDK::Context& ctx, const Catalog& catalog,
                                               const std::vector<PluginSDK::UnveilOption>& offers, bool ru) {
    std::array<UnveilLabel, 3> labels{};
    std::array<bool, 3> seen{};
    uintptr_t item = 0;
    bool needsBase = false;
    for (const auto& offer : offers) {
        if (offer.ItemEntity) {
            if (item && item != offer.ItemEntity)
                return {}; // The slot changed while reading.
            item = offer.ItemEntity;
        }
        needsBase |= offer.Tier <= 0 && unveilFamily(offer) == Lich::None;
    }
    const auto base = needsBase && item ? ctx.Inventory.ReadItemPath(item) : std::string{};
    for (const auto& offer : offers) {
        if (offer.Index < 0 || static_cast<size_t>(offer.Index) >= labels.size())
            continue;
        const auto i = static_cast<size_t>(offer.Index);
        labels[i] = seen[i] ? UnveilLabel{} : unveilLabel(catalog, base, offer, ru);
        seen[i] = true;
    }
    return labels;
}
}
