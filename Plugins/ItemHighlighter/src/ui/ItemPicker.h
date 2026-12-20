#pragma once
#include "Catalog.h"

namespace items {

struct Choice {
    std::string id, label, alternate;
    int sprite = -1;
    bool desecrated = false;
    const Catalog::UniqueItem* unique = nullptr;
};

void sortChoices(std::vector<Choice>& options, bool russian);
const std::string& previewBase(const Rule& rule);

}
