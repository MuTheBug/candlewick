#include "app/theme.hpp"

#include <implot.h>
#include <sys/stat.h>

#include <string>

namespace cw::theme {

static bool exists(const std::string& p) {
    struct stat st{};
    return ::stat(p.c_str(), &st) == 0;
}

static ImFont* loadFirst(const char* const* candidates, float size) {
    ImGuiIO& io = ImGui::GetIO();
    for (const char* const* c = candidates; *c; ++c) {
        if (exists(*c)) {
            if (ImFont* f = io.Fonts->AddFontFromFileTTF(*c, size)) return f;
        }
    }
    return nullptr;
}

Fonts setup(float fontSize, float dpiScale) {
    Fonts fonts;
    static const char* regular[] = {
        "/usr/share/fonts/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        nullptr,
    };
    static const char* bold[] = {
        "/usr/share/fonts/noto/NotoSans-SemiBold.ttf",
        "/usr/share/fonts/noto/NotoSans-Bold.ttf",
        "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/liberation/LiberationSans-Bold.ttf",
        nullptr,
    };
    static const char* mono[] = {
        "/usr/share/fonts/TTF/JetBrainsMonoNerdFontMono-Regular.ttf",
        "/usr/share/fonts/TTF/JetBrainsMono-Regular.ttf",
        "/usr/share/fonts/noto/NotoSansMono-Regular.ttf",
        "/usr/share/fonts/TTF/DejaVuSansMono.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
        nullptr,
    };
    fonts.regular = loadFirst(regular, fontSize);
    if (!fonts.regular) fonts.regular = ImGui::GetIO().Fonts->AddFontDefault();
    fonts.bold = loadFirst(bold, fontSize);
    if (!fonts.bold) fonts.bold = fonts.regular;
    fonts.mono = loadFirst(mono, fontSize - 1);
    if (!fonts.mono) fonts.mono = fonts.regular;
    ImGui::GetIO().FontDefault = fonts.regular;

    ImGuiStyle& s = ImGui::GetStyle();
    ImGui::StyleColorsDark(&s);
    s.WindowRounding = 6;
    s.ChildRounding = 6;
    s.FrameRounding = 5;
    s.PopupRounding = 6;
    s.GrabRounding = 5;
    s.TabRounding = 5;
    s.ScrollbarRounding = 6;
    s.WindowBorderSize = 1;
    s.FrameBorderSize = 0;
    s.WindowPadding = ImVec2(10, 10);
    s.FramePadding = ImVec2(9, 5);
    s.ItemSpacing = ImVec2(8, 7);
    s.ItemInnerSpacing = ImVec2(6, 5);
    s.ScrollbarSize = 13;
    s.CellPadding = ImVec2(7, 4);

    ImVec4* c = s.Colors;
    c[ImGuiCol_Text] = v4(kText);
    c[ImGuiCol_TextDisabled] = v4(kTextDim);
    c[ImGuiCol_WindowBg] = v4(kPanelBg);
    c[ImGuiCol_ChildBg] = v4(IM_COL32(16, 20, 26, 255));
    c[ImGuiCol_PopupBg] = v4(IM_COL32(24, 29, 38, 250));
    c[ImGuiCol_Border] = v4(IM_COL32(42, 49, 61, 255));
    c[ImGuiCol_FrameBg] = v4(IM_COL32(30, 36, 46, 255));
    c[ImGuiCol_FrameBgHovered] = v4(IM_COL32(40, 47, 60, 255));
    c[ImGuiCol_FrameBgActive] = v4(IM_COL32(48, 57, 72, 255));
    c[ImGuiCol_TitleBg] = v4(IM_COL32(19, 23, 30, 255));
    c[ImGuiCol_TitleBgActive] = v4(IM_COL32(26, 31, 40, 255));
    c[ImGuiCol_MenuBarBg] = v4(IM_COL32(19, 23, 30, 255));
    c[ImGuiCol_Button] = v4(IM_COL32(34, 41, 53, 255));
    c[ImGuiCol_ButtonHovered] = v4(IM_COL32(46, 56, 72, 255));
    c[ImGuiCol_ButtonActive] = v4(IM_COL32(58, 72, 94, 255));
    c[ImGuiCol_Header] = v4(IM_COL32(40, 50, 66, 255));
    c[ImGuiCol_HeaderHovered] = v4(IM_COL32(50, 62, 82, 255));
    c[ImGuiCol_HeaderActive] = v4(IM_COL32(60, 76, 100, 255));
    c[ImGuiCol_Tab] = v4(IM_COL32(24, 29, 38, 255));
    c[ImGuiCol_TabHovered] = v4(IM_COL32(50, 62, 82, 255));
    c[ImGuiCol_TabSelected] = v4(IM_COL32(38, 48, 64, 255));
    c[ImGuiCol_TabSelectedOverline] = v4(kAccent);
    c[ImGuiCol_CheckMark] = v4(kAccent);
    c[ImGuiCol_SliderGrab] = v4(kAccent);
    c[ImGuiCol_SliderGrabActive] = v4(IM_COL32(120, 178, 255, 255));
    c[ImGuiCol_Separator] = v4(IM_COL32(42, 49, 61, 255));
    c[ImGuiCol_TableHeaderBg] = v4(IM_COL32(24, 29, 38, 255));
    c[ImGuiCol_TableRowBgAlt] = v4(IM_COL32(255, 255, 255, 6));
    c[ImGuiCol_TableBorderStrong] = v4(IM_COL32(42, 49, 61, 255));
    c[ImGuiCol_TableBorderLight] = v4(IM_COL32(34, 40, 50, 255));

    s.ScaleAllSizes(dpiScale);
    s.FontScaleDpi = dpiScale;

    ImPlotStyle& ps = ImPlot::GetStyle();
    ps.PlotPadding = ImVec2(4, 4);
    ps.LabelPadding = ImVec2(4, 3);
    ps.PlotBorderSize = 0;
    ps.MinorAlpha = 0.0f;
    ps.Colors[ImPlotCol_FrameBg] = v4(kChartBg);
    ps.Colors[ImPlotCol_PlotBg] = v4(kChartBg);
    ps.Colors[ImPlotCol_PlotBorder] = v4(IM_COL32(42, 49, 61, 255));
    ps.Colors[ImPlotCol_AxisGrid] = v4(IM_COL32(255, 255, 255, 14));
    ps.Colors[ImPlotCol_AxisText] = v4(kTextDim);
    ps.Colors[ImPlotCol_AxisBgHovered] = v4(IM_COL32(255, 255, 255, 10));
    ps.Colors[ImPlotCol_AxisBgActive] = v4(IM_COL32(255, 255, 255, 18));
    ps.UseISO8601 = true;
    ps.Use24HourClock = true;
    return fonts;
}

}  // namespace cw::theme
