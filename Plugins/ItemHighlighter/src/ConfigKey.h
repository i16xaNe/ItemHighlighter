#pragma once
#include "Profile.h"
#include <string_view>

namespace items {

std::string exportConfigKey(const Settings& settings);
Settings importConfigKey(std::string_view key);

}
