// Colors, fonts and ImGui/ImPlot styling.
#pragma once

#include <imgui.h>

namespace cw::theme {

constexpr ImU32 kUp = IM_COL32(38, 194, 129, 255);
constexpr ImU32 kDown = IM_COL32(240, 82, 82, 255);
constexpr ImU32 kUpFaint = IM_COL32(38, 194, 129, 80);
constexpr ImU32 kDownFaint = IM_COL32(240, 82, 82, 80);
constexpr ImU32 kText = IM_COL32(222, 226, 233, 255);
constexpr ImU32 kTextDim = IM_COL32(140, 148, 162, 255);
constexpr ImU32 kAccent = IM_COL32(86, 156, 255, 255);
constexpr ImU32 kWarn = IM_COL32(255, 183, 77, 255);
constexpr ImU32 kCrosshair = IM_COL32(150, 158, 172, 170);
constexpr ImU32 kLevel = IM_COL32(120, 128, 142, 140);
constexpr ImU32 kPanelBg = IM_COL32(19, 23, 30, 255);
constexpr ImU32 kChartBg = IM_COL32(13, 16, 21, 255);

inline ImVec4 v4(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

struct Fonts {
    ImFont* regular = nullptr;
    ImFont* bold = nullptr;
    ImFont* mono = nullptr;
};

// Loads system fonts (falls back to ImGui's built-in font) and applies the
// dark style. Call once after creating the ImGui and ImPlot contexts.
Fonts setup(float fontSize, float dpiScale);

}  // namespace cw::theme
