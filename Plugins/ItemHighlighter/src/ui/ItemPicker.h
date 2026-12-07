#pragma once
#include "Catalog.h"

namespace items {

struct ModifierSection;

struct Choice {
    std::string id, label;
    std::string icon;
    const Catalog::UniqueItem* unique = nullptr;
    const ModifierSection* section = nullptr;
    int sprite = -1;
};

const ModifierSection* modifierSection(const ModType& mod);

void sortChoices(std::vector<Choice>& options, bool russian);
const std::string& previewBase(const Rule& rule);

}
