#pragma once
// The look of the UI: dark, translucent, one accent colour. Everything is defined at scale 1 (a 15 px font on a 1280x720 window) and scaled together
// by ui_prepare(), so spacing and text keep their proportions from a laptop to 4K. The planet is the picture: panels are small and see-through.
#include <imgui.h>

namespace ohop::ui_theme {

constexpr float kFontPx = 15.0f;  // base font size at scale 1

// colours (linear in the sense ImGui uses: plain sRGB floats)
constexpr ImVec4 kPanel{0.043f, 0.059f, 0.090f, 0.66f};   // bars and cards: see-through, so the sky shows through
constexpr ImVec4 kPanelSolid{0.043f, 0.059f, 0.090f, 0.90f};  // popups and tooltips sit on top of busy content
constexpr ImVec4 kBorder{1.0f, 1.0f, 1.0f, 0.09f};
constexpr ImVec4 kText{0.91f, 0.93f, 0.96f, 1.0f};
constexpr ImVec4 kTextDim{0.64f, 0.69f, 0.76f, 1.0f};
constexpr ImVec4 kAccent{0.98f, 0.73f, 0.36f, 1.0f};      // the one accent: warm amber, the Sun's colour against a cold sky
constexpr ImVec4 kAccentSoft{0.98f, 0.73f, 0.36f, 0.22f};
constexpr ImVec4 kWidget{1.0f, 1.0f, 1.0f, 0.095f};
constexpr ImVec4 kWidgetHover{1.0f, 1.0f, 1.0f, 0.15f};
constexpr ImVec4 kWidgetActive{1.0f, 1.0f, 1.0f, 0.22f};

constexpr float kRounding = 8.0f, kMargin = 12.0f, kPad = 10.0f, kGap = 8.0f, kFramePadX = 12.0f, kFramePadY = 6.0f;

inline ImU32 u32(ImVec4 c, float alpha_mul = 1.0f) { c.w *= alpha_mul; return ImGui::ColorConvertFloat4ToU32(c); }

// The whole style at scale 1; the caller scales it with ScaleAllSizes.
inline ImGuiStyle make_style() {
  ImGuiStyle st;
  ImGui::StyleColorsDark(&st);
  st.WindowPadding = {kPad, kPad};
  st.FramePadding = {kFramePadX, kFramePadY};
  st.ItemSpacing = {kGap, kGap};
  st.ItemInnerSpacing = {6.0f, 6.0f};
  st.WindowRounding = kRounding + 2;
  st.ChildRounding = kRounding;
  st.FrameRounding = kRounding - 2;
  st.PopupRounding = kRounding;
  st.GrabRounding = 6.0f;
  st.ScrollbarRounding = 6.0f;
  st.WindowBorderSize = 1.0f;
  st.FrameBorderSize = 1.0f;  // a hairline gives every control an edge even over a bright planet
  st.PopupBorderSize = 1.0f;
  st.ScrollbarSize = 8.0f;
  st.GrabMinSize = 12.0f;
  st.SeparatorTextBorderSize = 1.0f;
  st.SeparatorTextPadding = {0.0f, 4.0f};
  st.WindowTitleAlign = {0.0f, 0.5f};
  st.HoverDelayNormal = 0.35f;
  st.HoverStationaryDelay = 0.25f;
  ImVec4* c = st.Colors;
  c[ImGuiCol_Text] = kText;
  c[ImGuiCol_TextDisabled] = kTextDim;
  c[ImGuiCol_WindowBg] = kPanel;
  c[ImGuiCol_ChildBg] = {0, 0, 0, 0};
  c[ImGuiCol_PopupBg] = kPanelSolid;
  c[ImGuiCol_Border] = kBorder;  // (also the hairline of controls)
  c[ImGuiCol_BorderShadow] = {0, 0, 0, 0};
  c[ImGuiCol_FrameBg] = kWidget;
  c[ImGuiCol_FrameBgHovered] = kWidgetHover;
  c[ImGuiCol_FrameBgActive] = kWidgetActive;
  c[ImGuiCol_Button] = kWidget;
  c[ImGuiCol_ButtonHovered] = kWidgetHover;
  c[ImGuiCol_ButtonActive] = kWidgetActive;
  c[ImGuiCol_Header] = kWidget;
  c[ImGuiCol_HeaderHovered] = kWidgetHover;
  c[ImGuiCol_HeaderActive] = kWidgetActive;
  c[ImGuiCol_SliderGrab] = kAccent;
  c[ImGuiCol_SliderGrabActive] = {1.0f, 0.82f, 0.5f, 1.0f};
  c[ImGuiCol_CheckMark] = kAccent;
  c[ImGuiCol_Separator] = kBorder;
  c[ImGuiCol_ScrollbarBg] = {0, 0, 0, 0};
  c[ImGuiCol_ScrollbarGrab] = {1, 1, 1, 0.16f};
  c[ImGuiCol_ScrollbarGrabHovered] = {1, 1, 1, 0.28f};
  c[ImGuiCol_ScrollbarGrabActive] = {1, 1, 1, 0.38f};
  c[ImGuiCol_TextSelectedBg] = kAccentSoft;
  c[ImGuiCol_NavHighlight] = {0, 0, 0, 0};
  return st;
}

}  // namespace ohop::ui_theme
