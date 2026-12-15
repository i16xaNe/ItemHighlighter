#pragma once
#include "Profile.h"

// The same mod keys used in saved profiles, in the order selected in the editor.
inline items::Rule sampleRitualTablet() {
    items::Rule rule;
    rule.category = "Tablet";
    rule.bases = {"Metadata/Items/TowerAugment/RitualAugment"};
    rule.minRequired = 2;
    rule.conditions = {{"498614a10df129baa5dd"},  // Omen chance
                       {"e71478dfe9efcfd7b4fe"},  // Deferral cost
                       {"91c6b3b4403311302b30"}}; // Reroll cost
    return rule;
}
