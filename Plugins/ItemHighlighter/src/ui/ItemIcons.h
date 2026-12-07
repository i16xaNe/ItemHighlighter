#pragma once
#include "imgui/imgui.h"
#include <string>

namespace items {

inline constexpr char skillAtlas[] = "GrantedSkills";
void drawStar(ImDrawList* dl, ImVec2 center, float radius);
std::string typeIcon(const std::string& category);

}
