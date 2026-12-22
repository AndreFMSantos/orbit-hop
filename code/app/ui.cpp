#include "ui.hpp"

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "body_facts.hpp"
#include "ohop/relativity.hpp"
#include "ui_theme.hpp"

extern const unsigned char ohop_font_regular[];
extern const unsigned long long ohop_font_regular_size;
extern const unsigned char ohop_font_medium[];
extern const unsigned long long ohop_font_medium_size;

namespace ohop {

// ============================================================ text =====================================================================================
namespace {
std::string trim_num(std::string s) {  // "4.0" -> "4"
  const size_t dot = s.find('.');
  if (dot == std::string::npos) return s;
  size_t e = s.size();
  while (e > dot + 1 && s[e - 1] == '0') --e;
  if (e == dot + 1) --e;
  return s.substr(0, e);
}
std::string fix1(double v) { char b[32]; std::snprintf(b, sizeof b, "%.1f", v); return b; }
std::string num(double v, int digits) { char b[48]; std::snprintf(b, sizeof b, "%.*f", digits, v); return trim_num(b); }
}  // namespace

std::string speed_text(double beta) {
  const double x = -std::log10(std::max(1e-12, 1.0 - beta));
  const int n = int(std::floor(x + 1e-9));
  return num(beta * 100.0, std::clamp(n - 1, 0, 6)) + " % of light speed";
}

std::string duration_text(double s) {
  if (!(s >= 0)) return "-";
  if (s < 60) return num(s, s < 10 ? 1 : 0) + " s";
  if (s < 3600) return num(s / 60, s < 600 ? 1 : 0) + " min";
  if (s < 86400) return num(s / 3600, s < 36000 ? 1 : 0) + " hours";
  if (s < 86400.0 * 365.25 * 2) return num(s / 86400, s < 864000 ? 1 : 0) + " days";
  return num(s / (86400.0 * 365.25), 1) + " years";
}

std::string rate_text(double rate, bool paused) {
  if (paused) return "Paused";
  if (rate == 1.0) return "Real time";
  struct U { const char* n; double s; };
  static constexpr U units[] = {{"month", 2629800}, {"week", 604800}, {"day", 86400}, {"hour", 3600}, {"minute", 60}, {"second", 1}};
  for (const U& u : units) {
    if (rate < u.s * 0.999) continue;
    const double v = rate / u.s;
    const std::string n = num(v, v < 10 ? 1 : 0);
    return n + " " + u.n + (n == "1" ? "" : "s") + " per second";
  }
  return num(rate, 2) + "x real time";
}

std::string date_text(const time::Epoch& e) {
  static const char* months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  const auto c = time::to_calendar(e);
  char b[64];
  std::snprintf(b, sizeof b, "%d %s %04d, %02d:%02d:%02d", c.day, months[std::clamp(c.month, 1, 12) - 1], c.year, c.hour, c.minute, int(c.second));
  return b;
}

std::string turn_text(double t) { return t <= 0 ? "Stopped" : "1 turn in " + duration_text(t); }

AberrationNote aberration_note(double beta) {
  AberrationNote n;
  n.angle_deg = rel::aberrated_angle(150.0 * M_PI / 180.0, beta) * 180.0 / M_PI;
  const std::string sp = speed_text(beta);
  if (beta < 0.5) {
    n.headline = "At " + sp + " the sky is only starting to bunch up ahead of you.";
    n.detail = "Faster, it will squeeze everything, even what is behind you, into a small region ahead.";
  } else {
    n.headline = "At " + sp + ", aberration squeezes the whole sky, including what is behind you, into a small region ahead.";
    n.detail = "A star 150\xC2\xB0 from your heading, almost behind you, appears " + fix1(n.angle_deg) + "\xC2\xB0 from it.";
  }
  return n;
}

const std::vector<KeyHelp>& key_legend() {
  static const std::vector<KeyHelp> k = {
      {"Esc", "Closes the top-most open thing: a list, the trip explanation, the date field, Travel, What if, then Advanced. With nothing open it quits."},
      {"Tab", "Shows or hides this Advanced panel."},
      {"H", "Opens or closes Travel to (not during a trip or an experiment)."},
      {"Enter", "Starts the trip when Travel to is open. In the date field it sets the date instead, and never starts a trip."},
      {"F", "Re-centres the view after looking around with the right button."},
      {"Space", "Pauses or resumes time."},
      {"1 2 3", "Planet, Planet + moons, Solar system view."},
      {"Left / Right", "Selects the previous or next body (the same as the top-bar list)."},
      {"F12", "Saves a screenshot of the window to ./shots/."}};
  return k;
}

// ============================================================ logic ====================================================================================
int ui_default_destination(const Session& s) {
  const int pref[] = {bodies::find("jupiter"), bodies::find("mars"), bodies::find("earth"), bodies::find("moon")};
  for (const int p : pref) if (p >= 0 && p != s.body) return p;
  return 0;
}

void ui_set_destination(UiState& st, const Session& s, int dest) {
  const int n = int(bodies::catalogue().size());
  st.dest = (dest >= 0 && dest < n && dest != s.body && s.shown(dest)) ? dest : ui_default_destination(s);
}

void ui_update(UiState& st, const Session& s, double dt) {
  if (s.hop_count != st.hop_seen) {  // a new hop: the explanation, once
    st.hop_seen = s.hop_count;
    st.explain_open = true;
    st.explain_asked = false;
    st.explain_age = 0;
    st.travel_open = false;
  }
  if (st.explain_open) st.explain_age += dt;  // only a statistic: the card stays until the user closes it (it used to vanish after 30 s and the age made "?" close it again at once)
  if (s.mode == Mode::Orbit && !s.hop_pending()) { st.explain_open = false; st.explain_asked = false; }
  if (st.dest < 0 || st.dest == s.body || !s.shown(st.dest)) ui_set_destination(st, s, st.dest);
  st.est_age += dt;
  if (st.notice != st.notice_prev) { st.notice_prev = st.notice; st.notice_age = 0; }
  else if (!st.notice.empty() && (st.notice_age += dt) > 4.0) { st.notice.clear(); st.notice_prev.clear(); }
}

bool ui_escape(UiState& st, Session&) {
  if (st.popup_open) return false;  // ImGui closes it on this same key press
  if (st.explain_open) { st.explain_open = false; return false; }
  if (st.date_editing) { st.date_editing = false; return false; }
  if (st.travel_open) { st.travel_open = false; return false; }
  if (st.whatif_open) { st.whatif_open = false; return false; }
  if (st.advanced) { st.advanced = false; return false; }
  return true;
}

void ui_tab(UiState& st) { st.advanced = !st.advanced; st.explain_asked = false; }

void ui_key_h(UiState& st, const Session& s) {
  if (s.mode != Mode::Orbit || s.experiment) return;  // not in a hop, and not through an experiment
  st.travel_open = !st.travel_open;
  if (st.travel_open) { st.whatif_open = false; ui_set_destination(st, s, st.dest); }  // one card at a time, in the same place
}

std::string ui_start_whatif(UiState& st, Session& s, double aspect) {
  const std::string why = s.whatif_begin(st.wi_body, double(st.wi_factor), aspect);
  if (why.empty()) { st.whatif_open = false; st.ov.show = OrbitLines::Auto; st.hint_visible = false; }  // the lines are the point of it: make sure they are on
  return why;
}
void ui_back_to_reality(UiState& st, Session& s, double aspect) { s.whatif_end(aspect); st.whatif_open = false; }

bool ui_keys(UiState& st, Session& s, const UiKeys& k, bool text_input, double aspect) {
  const bool now[11] = {k.esc, k.tab, k.h, k.enter, k.f, k.space, k.k1, k.k2, k.k3, k.left, k.right};
  bool e[11];
  for (int i = 0; i < 11; ++i) { e[i] = now[i] && !st.kp_[i]; st.kp_[i] = now[i]; }  // every frame, whatever else is going on
  bool quit = false;
  if (e[0]) quit = ui_escape(st, s);
  if (text_input || st.popup_open) return quit;
  if (e[1]) ui_tab(st);
  if (e[2]) ui_key_h(st, s);
  if (e[3]) ui_key_enter(st, s);
  if (e[4]) s.recentre();
  if (e[5]) s.paused = !s.paused;
  for (int i = 0; i < 3; ++i)
    if (e[6 + i]) st.notice = s.go_to(i == 0 ? views::View::Planet : i == 1 ? views::View::Moons : views::View::System, aspect);
  const int n = int(bodies::catalogue().size());
  auto step = [&](int dir) { int i = s.body; do i = (i + dir + n) % n; while (i != s.body && !s.shown(i)); return i; };  // past the moons not shown now
  if (e[9]) s.select(step(-1));
  if (e[10]) s.select(step(+1));
  return quit;
}

bool ui_start_trip(UiState& st, Session& s) {
  if (s.mode != Mode::Orbit || st.dest < 0 || s.experiment) return false;
  const bool ok = s.start_hop(st.dest);
  if (ok) st.travel_open = false;
  return ok;
}

void ui_toggle_explain(UiState& st, const Session& s) {
  if (s.mode == Mode::Orbit && !s.hop_pending()) return;  // nothing to explain outside a trip
  st.explain_open = !st.explain_open;
  st.explain_asked = st.explain_open;
  st.explain_age = 0;
}

bool ui_key_enter(UiState& st, Session& s) { return st.travel_open && ui_start_trip(st, s); }

void ui_on_drag(UiState& st) { st.hint_visible = false; }

bool ui_covers(const UiState& st, float x, float y) {
  for (const UiRect& w : st.wins) if (w.name != "hint" && x >= w.x0 && x <= w.x1 && y >= w.y0 && y <= w.y1) return true;
  return false;
}

float ui_scale_for(float w, float h, float content_scale) {
  const float by_size = std::clamp(std::sqrt(std::min(w / 1280.0f, h / 720.0f)), 0.9f, 2.2f);
  // a monitor with a content scale above 1 whose windows are in physical pixels (X11) needs at least that much; Wayland already reports logical units
  return std::clamp(std::max(by_size, content_scale), 0.9f, 3.0f);
}

std::string ui_check_layout(const UiState& st, float w, float h) {
  char b[256];
  const float eps = 0.75f;
  for (const UiRect& r : st.items) {
    if (st.wins[size_t(r.win)].scrolls) continue;  // content scrolls in a window too small for it: the window itself is checked below
    if (r.x0 < -eps || r.y0 < -eps || r.x1 > w + eps || r.y1 > h + eps) {
      std::snprintf(b, sizeof b, "'%s' leaves the display: %.1f,%.1f - %.1f,%.1f in %.0fx%.0f", r.name.c_str(), r.x0, r.y0, r.x1, r.y1, w, h);
      return b;
    }
    const UiRect& win = st.wins[size_t(r.win)];
    if (r.x0 < win.x0 - eps || r.x1 > win.x1 + eps || r.y0 < win.y0 - eps || r.y1 > win.y1 + eps) {
      std::snprintf(b, sizeof b, "'%s' sticks out of its window '%s'", r.name.c_str(), win.name.c_str());
      return b;
    }
  }
  for (size_t i = 0; i < st.items.size(); ++i)
    for (size_t j = i + 1; j < st.items.size(); ++j) {
      const UiRect &p = st.items[i], &q = st.items[j];
      if (p.win != q.win) continue;
      if (p.x0 < q.x1 - eps && q.x0 < p.x1 - eps && p.y0 < q.y1 - eps && q.y0 < p.y1 - eps) {
        std::snprintf(b, sizeof b, "'%s' overlaps '%s'", p.name.c_str(), q.name.c_str());
        return b;
      }
    }
  for (size_t i = 0; i < st.wins.size(); ++i) {
    const UiRect& p = st.wins[i];
    if (p.x0 < -eps || p.y0 < -eps || p.x1 > w + eps || p.y1 > h + eps) {
      std::snprintf(b, sizeof b, "window '%s' leaves the display (%.1f,%.1f - %.1f,%.1f in %.0fx%.0f)", p.name.c_str(), p.x0, p.y0, p.x1, p.y1, w, h);
      return b;
    }
    for (size_t j = i + 1; j < st.wins.size(); ++j) {
      const UiRect& q = st.wins[j];
      if (p.name == "hint" || q.name == "hint") continue;
      if (p.x0 < q.x1 - eps && q.x0 < p.x1 - eps && p.y0 < q.y1 - eps && q.y0 < p.y1 - eps) {
        std::snprintf(b, sizeof b, "window '%s' overlaps window '%s'", p.name.c_str(), q.name.c_str());
        return b;
      }
    }
  }
  return "";
}

// ============================================================ drawing ==================================================================================
namespace {
using namespace ui_theme;

struct Metrics {
  float k = 1, font = 15, itemh = 30, pad = 10, gap = 8, margin = 12, fpx = 12;
  ImVec2 disp{1280, 720};
};
Metrics M;
UiState* S = nullptr;
Session* SS = nullptr;
const UiStats* ST = nullptr;
int g_win = 0;

float text_w(const char* t) { return ImGui::CalcTextSize(t).x; }
float btn_w(const char* t) { return text_w(t) + 2 * M.fpx; }

void begin_metrics(UiState& st) {
  M.k = st.scale;
  M.font = ImGui::GetFontSize();
  M.fpx = ImGui::GetStyle().FramePadding.x;
  M.itemh = M.font + 2 * ImGui::GetStyle().FramePadding.y;
  M.pad = ImGui::GetStyle().WindowPadding.x;
  M.gap = ImGui::GetStyle().ItemSpacing.x;
  M.margin = kMargin * M.k;
  M.disp = ImGui::GetIO().DisplaySize;
}

void rec(const char* name) {
  const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
  S->items.push_back({name, g_win, a.x, a.y, b.x, b.y});
}

void ctl(const std::string& name) { S->controls.push_back({name, false}); }

void tip(const char* t, bool control = true) {
  if (control && !S->controls.empty()) S->controls.back().tip = true;
  if (!ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_ForTooltip)) return;
  ImGui::BeginTooltip();
  ImGui::PushTextWrapPos(M.k * 300.0f);
  ImGui::TextUnformatted(t);
  ImGui::PopTextWrapPos();
  ImGui::EndTooltip();
}

// a window of the UI: fixed place, no decoration, remembered in S->wins
bool begin_win(const char* name, ImVec2 pos, ImVec2 size, ImVec2 pivot, ImGuiWindowFlags extra = 0) {
  ImGui::SetNextWindowPos(pos, ImGuiCond_Always, pivot);
  if (size.x > 0 || size.y > 0) ImGui::SetNextWindowSize(size, ImGuiCond_Always);
  const ImGuiWindowFlags f = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | extra;
  const bool open = ImGui::Begin(name, nullptr, f);
  g_win = int(S->wins.size());
  const ImVec2 p = ImGui::GetWindowPos(), z = ImGui::GetWindowSize();
  S->wins.push_back({name, g_win, p.x, p.y, p.x + z.x, p.y + z.y});
  return open;
}
void end_win() {
  const ImVec2 p = ImGui::GetWindowPos(), z = ImGui::GetWindowSize();
  UiRect& w = S->wins[size_t(g_win)];
  w.x0 = p.x; w.y0 = p.y; w.x1 = p.x + z.x; w.y1 = p.y + z.y;
  w.scrolls = ImGui::GetScrollMaxY() > 0.5f;
  ImGui::End();
}

bool btn(const char* label, float w, bool active = false, bool enabled = true) {
  ImGui::PushStyleColor(ImGuiCol_Button, active ? kAccentSoft : kWidget);
  ImGui::PushStyleColor(ImGuiCol_Text, active ? kAccent : kText);
  if (!enabled) ImGui::BeginDisabled();
  const bool r = ImGui::Button(label, {w, M.itemh});
  ctl(label);
  if (!enabled) ImGui::EndDisabled();
  ImGui::PopStyleColor(2);
  return r && enabled;
}

// a flat call-to-action: accent fill, dark text
bool cta(const char* label, float w) {
  ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4{1.0f, 0.80f, 0.48f, 1.0f});
  ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4{0.90f, 0.62f, 0.26f, 1.0f});
  ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{0.08f, 0.07f, 0.05f, 1.0f});
  ImGui::PushFont(S->font_medium, 0.0f);
  const bool r = ImGui::Button(label, {w, M.itemh});
  ctl(label);
  ImGui::PopFont();
  ImGui::PopStyleColor(4);
  return r;
}

void chevron(ImVec2 c, ImU32 col) {
  const float r = M.font * 0.28f;
  ImGui::GetWindowDrawList()->AddTriangleFilled({c.x - r, c.y - r * 0.6f}, {c.x + r, c.y - r * 0.6f}, {c.x, c.y + r * 0.7f}, col);
}

// a button that looks like a drop-down: left-aligned text and a chevron. Returns true when clicked.
bool dropdown(const char* label, float w, bool active = false, bool enabled = true) {
  ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, {0.0f, 0.5f});
  const bool r = btn(label, w, active, enabled);
  ImGui::PopStyleVar();
  const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
  chevron({b.x - M.fpx - M.font * 0.2f, 0.5f * (a.y + b.y)}, u32(kTextDim));
  return r;
}
float dropdown_w(const char* label) { return btn_w(label) + M.font * 0.9f; }

void label_text(const char* t, const ImVec4& col = kTextDim) {  // text centred on the height of an item
  const ImVec2 c = ImGui::GetCursorPos();
  ImGui::SetCursorPos({c.x, c.y + 0.5f * (M.itemh - M.font)});
  ImGui::TextColored(col, "%s", t);
}

// ---- layout of a row of items ---------------------------------------------------------------------------------------------------------------
struct Slot { float x = 0; int row = 0; };
// left-aligned in rows of width `avail`, wrapping when the next item does not fit; returns the last row used
int wrap_items(const std::vector<float>& w, float avail, float gap, int row0, std::vector<Slot>& out) {
  float x = 0;
  int row = row0;
  for (const float iw : w) {
    if (x > 0 && x + iw > avail + 0.01f) { x = 0; ++row; }
    out.push_back({x, row});
    x += iw + gap;
  }
  return row;
}
void put(const Slot& s) { ImGui::SetCursorPos({M.pad + s.x, M.pad + float(s.row) * (M.itemh + M.gap)}); }
float bar_h(int rows) { return 2 * M.pad + float(rows) * M.itemh + float(rows - 1) * M.gap; }

// ---- the list of bodies (planets, then each planet's moons) ---------------------------------------------------------------------------------
// Opens as a popup placed by `pos`/`pivot`; returns the chosen index or -1.
int body_popup(const char* id, int current, int exclude, ImVec2 pos, ImVec2 pivot) {
  const auto& cat = bodies::catalogue();
  int chosen = -1;
  ImGui::SetNextWindowPos(pos, ImGuiCond_Always, pivot);
  const float max_h = pivot.y > 0.5f
    ? std::max(M.itemh * 4.0f, pos.y - M.margin)
    : std::max(M.itemh * 4.0f, M.disp.y - M.margin - pos.y);
  ImGui::SetNextWindowSizeConstraints({M.k * 190.0f, 0}, {FLT_MAX, max_h});
  if (ImGui::BeginPopup(id)) {
    auto item = [&](int i) {
      if (i == exclude) return;
      const bool cur = i == current;
      if (cur) ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
      if (ImGui::Selectable(display_name(cat[size_t(i)].name).c_str(), cur, 0, {0, 0})) chosen = i;
      if (cur) ImGui::PopStyleColor();
    };
    auto header = [&](const std::string& t) { ImGui::Spacing(); ImGui::TextColored(kTextDim, "%s", t.c_str()); };
    item(0);
    header("Planets");
    for (int i = 1; i < int(cat.size()); ++i) if (cat[size_t(i)].parent == 0) item(i);
    for (int p = 1; p < int(cat.size()); ++p) {
      bool any = false;
      for (int i = 1; i < int(cat.size()); ++i) any = any || (cat[size_t(i)].parent == p && i != exclude && SS->shown(i));
      if (!any) continue;
      header("Moons of " + display_name(cat[size_t(p)].name));
      for (int i = 1; i < int(cat.size()); ++i) if (cat[size_t(i)].parent == p && SS->shown(i)) item(i);
    }
    if (chosen >= 0) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }
  return chosen;
}

// ---- icons ----------------------------------------------------------------------------------------------------------------------------------
void icon_pause(bool paused) {
  const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax(), c{0.5f * (a.x + b.x), 0.5f * (a.y + b.y)};
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float r = M.font * 0.42f;
  const ImU32 col = u32(paused ? kAccent : kText);
  if (paused) dl->AddTriangleFilled({c.x - r * 0.7f, c.y - r}, {c.x - r * 0.7f, c.y + r}, {c.x + r * 0.9f, c.y}, col);
  else { dl->AddRectFilled({c.x - r * 0.75f, c.y - r}, {c.x - r * 0.15f, c.y + r}, col, 1.0f); dl->AddRectFilled({c.x + r * 0.15f, c.y - r}, {c.x + r * 0.75f, c.y + r}, col, 1.0f); }
}
void icon_close() {
  const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax(), c{0.5f * (a.x + b.x), 0.5f * (a.y + b.y)};
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float r = M.font * 0.26f, th = std::max(1.5f, M.font * 0.1f);
  const ImU32 col = u32(kTextDim, 1.2f);
  dl->AddLine({c.x - r, c.y - r}, {c.x + r, c.y + r}, col, th);
  dl->AddLine({c.x - r, c.y + r}, {c.x + r, c.y - r}, col, th);
}
bool close_btn(const char* id, const char* name) {
  const bool r = btn(id, M.itemh);
  icon_close();
  rec(name);
  tip("Close (Esc)");
  return r;
}
void title(const char* t) {
  ImGui::AlignTextToFramePadding();
  ImGui::PushFont(S->font_medium, 0.0f);
  ImGui::TextUnformatted(t);
  ImGui::PopFont();
}
void icon_gear(bool on) {
  const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax(), c{0.5f * (a.x + b.x), 0.5f * (a.y + b.y)};
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float r = M.font * 0.36f, th = std::max(1.5f, M.font * 0.11f);
  const ImU32 col = u32(on ? kAccent : kText);
  dl->AddCircle(c, r, col, 24, th);
  for (int i = 0; i < 8; ++i) {
    const float t = float(i) * float(M_PI) / 4.0f, cs = std::cos(t), sn = std::sin(t);
    dl->AddLine({c.x + cs * r, c.y + sn * r}, {c.x + cs * (r + M.font * 0.17f), c.y + sn * (r + M.font * 0.17f)}, col, th * 1.5f);
  }
}

// ---- the top bar --------------------------------------------------------------------------------------------------------------------------
void top_bar() {
  Session& s = *SS;
  const bool hop = s.mode != Mode::Orbit;
  const std::string sel = display_name(s.current().name);
  const double aspect = M.disp.x / std::max(1.0f, M.disp.y);
  const views::View now = s.current_view(aspect);
  const char* vlabel[3] = {"Planet", "Planet + moons", "Solar system"};
  const views::View vid[3] = {views::View::Planet, views::View::Moons, views::View::System};
  const float gear_w = M.itemh;
  std::vector<float> w{dropdown_w(sel.c_str()) + M.k * 24.0f};
  for (const char* l : vlabel) w.push_back(btn_w(l));
  w.push_back(btn_w("What if"));
  w.push_back(dropdown_w("Probes"));
  const float avail = M.disp.x - 2 * M.margin - 2 * M.pad;
  std::vector<Slot> slots;
  const int last = wrap_items(w, avail - gear_w - M.gap, M.gap, 0, slots);
  const float hgt = bar_h(last + 1);
  begin_win("top", {M.margin, M.margin}, {M.disp.x - 2 * M.margin, hgt}, {0, 0});
  put(slots[0]);
  if (dropdown((sel + "##body").c_str(), w[0], false, !hop)) { ImGui::OpenPopup("bodies"); }
  rec("body");
  tip(hop ? "Not during a trip." : "Choose a planet or a moon. The camera moves there at once (no trip). For a real relativistic trip use Travel.");
  const ImVec2 bp = ImGui::GetItemRectMin();
  const int pick = body_popup("bodies", s.body, -1, {bp.x, ImGui::GetItemRectMax().y + 4}, {0, 0});
  if (pick >= 0) s.select_framed(pick);
  const char* tips[3] = {"Close-up of the planet: three planet radii away.", "Pulls back to show the planet with all its moons on their orbits. Moon positions only move when you speed up time.",
                          "Pulls far back to the whole solar system out to Neptune's orbit. Zoom in to see the inner planets."};
  for (int i = 0; i < 3; ++i) {
    put(slots[size_t(i) + 1]);
    const bool off = vid[i] == views::View::Moons && !s.has_moons();
    if (btn(vlabel[i], w[size_t(i) + 1], !hop && vid[i] == now, !off && !hop)) S->notice = s.go_to(vid[i], aspect);
    rec(vlabel[i]);
    tip(hop ? "Not during a trip." : off ? s.moons_unavailable().c_str() : tips[i]);
  }
  put(slots[4]);
  if (btn("What if", w[4], s.experiment || S->whatif_open, !hop)) { S->whatif_open = !S->whatif_open; if (S->whatif_open) S->travel_open = false; }
  rec("What if");
  tip(hop ? "Not during a trip." : "An experiment: change the mass of a planet or the Sun and watch how the orbits change, next to what really happens.");
  put(slots[5]);
  if (dropdown("Probes##probes", w[5], false, !hop)) ImGui::OpenPopup("probe_list");
  rec("probes");
  tip(hop ? "Not during a trip." : "Voyager, New Horizons and other probes: see where they all are, or jump to the day one of them passed a planet.");
  ImGui::SetNextWindowPos({ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + 4}, ImGuiCond_Always);
  if (ImGui::BeginPopup("probe_list")) {
    if (ImGui::Selectable("Where they are now", false, probes::active() ? 0 : ImGuiSelectableFlags_Disabled)) s.frame_probes(aspect);
    ImGui::Separator();
    for (int p = 0; p < int(probes::catalogue().size()); ++p) {  // every probe, with why it is missing; a click opens its card
      const std::string why = probe_unavailable(p, s.epoch), name(probes::catalogue()[size_t(p)].name);
      if (ImGui::Selectable((why.empty() ? name : name + "  (" + why + ")").c_str(), s.probe_card == p, probes::active() ? 0 : ImGuiSelectableFlags_Disabled)) s.select_probe(p);
    }
    ImGui::Separator();
    for (int k = 0; k < int(satellites::catalogue().size()); ++k) {
      const satellites::Info& si = satellites::catalogue()[size_t(k)];
      const bool launched = !satellites::active() || time::diff(s.epoch, satellites::active()->launch_epoch(k)) >= 0.0;
      char label[128];
      if (launched) std::snprintf(label, sizeof label, "%.*s", int(si.name.size()), si.name.data());
      else std::snprintf(label, sizeof label, "%.*s  (starts %04d-%02d-%02d)", int(si.name.size()), si.name.data(), si.launch_year, si.launch_month, si.launch_day);
      if (ImGui::Selectable(label, s.sat_card == k, satellites::active() ? 0 : ImGuiSelectableFlags_Disabled)) s.select_sat(k);
    }
    ImGui::Separator();
    for (const events::Event& e : events::all()) {
      const std::string why = event_unavailable(e);
      if (ImGui::Selectable(std::string(e.title).c_str(), false, why.empty() ? 0 : ImGuiSelectableFlags_Disabled)) S->notice = s.jump_to(e);
      if (!why.empty()) tip(why.c_str(), false);
    }
    ImGui::EndPopup();
  }
  ImGui::SetCursorPos({M.pad + avail - gear_w, M.pad});
  if (btn("##gear", gear_w, S->advanced)) { S->advanced = !S->advanced; S->explain_asked = false; }
  icon_gear(S->advanced);
  rec("gear");
  tip("Advanced settings: details, camera, relativity, appearance, performance. (Tab)");
  S->top_bottom = M.margin + hgt;
  end_win();
}

// ---- the bottom bar -----------------------------------------------------------------------------------------------------------------------
void bottom_bar() {
  Session& s = *SS;
  struct Step { const char* label; double rate; const char* tip; };
  static constexpr Step steps[] = {
      {"1\xC3\x97", 1, "Real time. The planet turns at its true pace, so almost nothing visibly moves: speed time up to see it."},
      {"1 min/s", 60, "One minute of simulated time every second: clouds and shadows creep."},
      {"1 h/s", 3600, "One hour per second: you see the planet rotate and the day/night line sweep."},
      {"1 day/s", 86400, "One day per second: moons visibly circle their planet."},
      {"1 week/s", 604800, "One week per second: inner planets start to sweep around the Sun."},
      {"1 month/s", 2629800, "One month per second: the planets crawl along their orbits."}};
  const float pause_w = M.itemh * 1.25f;
  const std::string rt = rate_text(s.rate, s.paused);  // always the rate: a notice has its own pill
  const std::string datet = date_text(s.epoch);
  const char* travel_l = "Travel to";
  const float travel_w = dropdown_w(travel_l);
  const float date_w = std::max(text_w("00 Mar 0000, 00:00:00"), text_w(datet.c_str())) + 2 * M.fpx;
  const float orbit_lab = text_w("Orbit"), orbit_sl = M.k * 120.0f;
  std::vector<float> left{pause_w};
  for (const Step& st : steps) left.push_back(btn_w(st.label));
  left.push_back(M.k * 150.0f);  // the readable rate (room for "2.5 months per second")
  const float now_w = btn_w("Now");
  std::vector<float> right{date_w, now_w, orbit_lab + M.gap + orbit_sl, travel_w};
  const float avail = M.disp.x - 2 * M.margin - 2 * M.pad;
  auto sum = [&](const std::vector<float>& v) { float t = 0; for (float x : v) t += x + M.gap; return t - M.gap; };
  std::vector<Slot> ls, rs;
  int rows;
  if (sum(left) + M.gap * 2 + sum(right) <= avail) {  // one row: time on the left, date, orbit and Travel flush right
    rows = 1;
    wrap_items(left, avail, M.gap, 0, ls);
    float x = avail - sum(right);
    for (const float iw : right) { rs.push_back({x, 0}); x += iw + M.gap; }
  } else {
    const int r0 = wrap_items(left, avail, M.gap, 0, ls);
    rows = wrap_items(right, avail, M.gap, r0 + 1, rs) + 1;
  }
  const float hgt = bar_h(rows);
  begin_win("bottom", {M.margin, M.disp.y - M.margin}, {M.disp.x - 2 * M.margin, hgt}, {0, 1});
  put(ls[0]);
  if (btn("##pause", pause_w, s.paused)) s.paused = !s.paused;
  icon_pause(s.paused);
  rec("pause");
  tip(s.paused ? "Resume time. (Space)" : "Freeze time; you can still move the camera. (Space)");
  for (size_t i = 0; i < std::size(steps); ++i) {
    put(ls[i + 1]);
    if (btn(steps[i].label, left[i + 1], !s.paused && s.rate == steps[i].rate)) { s.rate = steps[i].rate; s.paused = false; }
    rec(steps[i].label);
    tip(steps[i].tip);
  }
  put(ls.back());
  label_text(rt.c_str(), kText);
  rec("rate");
  tip("How fast simulated time runs against real time. It changes only the motion of the bodies, never the camera.", false);
  put(rs[0]);
  if (S->date_editing) {
    ImGui::SetNextItemWidth(date_w);
    if (S->date_focus) ImGui::SetKeyboardFocusHere();
    const bool enter = ImGui::InputText("##date", S->date_buf, sizeof S->date_buf, ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
    ctl("date field");
    rec("date");
    tip("Type a date as YYYY-MM-DD HH:MM:SS and press Enter to set it (Enter here never starts a trip). Esc cancels.");
    if (enter) {
      time::Epoch e;
      if (parse_date(S->date_buf, e)) { s.set_epoch(e); S->date_editing = false; S->notice.clear(); }
      else S->notice = "Type a date as YYYY-MM-DD HH:MM:SS";
    } else if (S->date_focus) S->date_focus = false;
    else if (!ImGui::IsItemActive()) S->date_editing = false;
  } else {
    if (btn((datet + "##date").c_str(), date_w)) {
      S->date_editing = true; S->date_focus = true;
      std::snprintf(S->date_buf, sizeof S->date_buf, "%.19s", format_date(s.epoch).c_str());
    }
    rec("date");
    tip("The simulated date and time (TDB, no leap seconds). Click to type another one, e.g. 2030-05-01 12:00:00.");
  }
  put(rs[1]);
  if (btn("Now", now_w)) { s.set_epoch(current_utc_epoch()); S->date_editing = false; }
  rec("now");
  tip("Jump to the current date and time (UTC).");
  put(rs[2]);
  label_text("Orbit");
  ImGui::SetCursorPos({M.pad + rs[2].x + orbit_lab + M.gap, M.pad + float(rs[2].row) * (M.itemh + M.gap)});  // level with its neighbours (SameLine would inherit the text's offset)
  // 0 = stopped, 1 = one turn in 20 s, log in between (600 s .. 20 s)
  float u = s.orbit_turn_seconds <= 0 ? 0.0f : float(std::log(s.orbit_turn_seconds / 600.0) / std::log(20.0 / 600.0));
  ImGui::SetNextItemWidth(orbit_sl);
  ImGui::BeginDisabled(s.kepler_orbit);
  if (ImGui::SliderFloat("##orbit", &u, 0.0f, 1.0f, "")) s.orbit_turn_seconds = u < 0.02f ? 0.0 : 600.0 * std::pow(20.0 / 600.0, double(u));
  ImGui::EndDisabled();
  ctl("orbit slider");
  rec("orbit");
  tip((s.kepler_orbit ? std::string("The camera follows a real Keplerian orbit (set in Advanced), so this speed does not apply.")
                      : "How fast the camera circles the body: " + turn_text(s.orbit_turn_seconds) + ". It never changes with zoom or time speed. Drag the planet to stop it for a moment.").c_str());
  put(rs[3]);
  if (dropdown((std::string(travel_l) + "##travel").c_str(), travel_w, S->travel_open, !s.experiment)) ImGui::OpenPopup("travel_to");
  rec("travel");
  tip(s.experiment ? "Not during an experiment: press Back to reality first." : "Travel (H): a relativistic trip to another body at a fraction of the speed of light. Choosing a body in the top bar only moves the camera.");
  const ImVec2 tb = ImGui::GetItemRectMin(), te = ImGui::GetItemRectMax();
  const int pick = body_popup("travel_to", -1, s.body, {te.x, tb.y - 4}, {1, 1});
  if (pick >= 0) { ui_set_destination(*S, s, pick); S->travel_open = true; S->whatif_open = false; }
  S->bottom_top = M.disp.y - M.margin - hgt;
  S->bar_top = M.disp.y - M.margin - hgt;
  end_win();
}

// ---- the Travel card ----------------------------------------------------------------------------------------------------------------------
float card_right() { return M.disp.x - M.margin - (S->advanced ? M.k * 340.0f + M.gap : 0.0f); }

void row_kv(const char* k, const std::string& v, const char* name) {
  ImGui::TextColored(kTextDim, "%s", k);
  ImGui::SameLine(M.k * 118.0f);
  ImGui::TextUnformatted(v.c_str());
  rec(name);
}

void travel_card() {
  Session& s = *SS;
  const float W = std::min(M.k * 360.0f, M.disp.x - 2 * M.margin);
  ImGui::SetNextWindowSizeConstraints({0, 0}, {FLT_MAX, std::max(M.itemh * 4, S->bottom_top - M.gap - S->top_bottom - M.gap)});
  begin_win("travel", {card_right(), S->bottom_top - M.gap}, {W, 0}, {1, 1}, ImGuiWindowFlags_AlwaysAutoResize);
  const float inner = W - 2 * M.pad;
  title("Travel");
  rec("title");
  ImGui::SameLine(W - M.pad - M.itemh);
  if (close_btn("##close", "close")) S->travel_open = false;
  ImGui::PushTextWrapPos(W - M.pad);
  ImGui::TextColored(kTextDim, "A relativistic trip: you fly there at a fraction of the speed of light and the sky changes as you go. To just look at another body, use the top bar.");
  ImGui::PopTextWrapPos();
  rec("intro");
  ImGui::Dummy({0, M.gap * 0.5f});
  ImGui::TextColored(kTextDim, "To");
  rec("to_l");
  if (S->dest < 0 || S->dest >= int(bodies::catalogue().size())) ui_set_destination(*S, *SS, S->dest);  // normally ui_update has; never index the catalogue with -1
  if (dropdown((display_name(bodies::catalogue()[size_t(S->dest)].name) + "##dest").c_str(), inner)) ImGui::OpenPopup("dest_list");
  rec("dest");
  tip("Where to go. The trip starts from where the camera is now and ends in front of the destination.");
  const ImVec2 db = ImGui::GetItemRectMin();
  const int pick = body_popup("dest_list", S->dest, s.body, {db.x, db.y - 4}, {0, 1});
  if (pick >= 0) ui_set_destination(*S, s, pick);

  ImGui::Dummy({0, M.gap * 0.25f});
  ImGui::TextColored(kTextDim, "Speed");
  rec("speed_l");
  struct Preset { const char* n; double beta; };
  static constexpr Preset presets[] = {{"Fast", 0.99}, {"Faster", 0.999}, {"Fastest", 0.9999}};
  const float pw = (inner - 2 * M.gap) / 3;
  for (int i = 0; i < 3; ++i) {
    if (i) ImGui::SameLine(0, M.gap);
    if (btn(presets[i].n, pw, std::abs(s.hop_beta - presets[i].beta) < 1e-9)) s.hop_beta = presets[i].beta;
    rec(presets[i].n);
    tip(("Cruise at " + speed_text(presets[i].beta) + ". The closer to light speed, the shorter the time on board and the stronger the sky distortion.").c_str());
  }
  float x = float(-std::log10(1.0 - s.hop_beta));
  const std::string sp = speed_text(s.hop_beta);
  std::string fmt = sp;
  for (size_t p = fmt.find('%'); p != std::string::npos; p = fmt.find('%', p + 2)) fmt.insert(p, "%");
  ImGui::SetNextItemWidth(inner);
  if (ImGui::SliderFloat("##speed", &x, 0.3f, 5.0f, fmt.c_str(), ImGuiSliderFlags_AlwaysClamp)) {
    s.hop_beta = 1.0 - std::pow(10.0, -double(x));
  }
  ctl("speed slider");
  rec("speed");
  tip("Fine control of the cruise speed. Each step to the right adds another 9: 99 %, 99.9 %, 99.99 %...");

  // the trip in numbers (kept from the last estimate until speed or destination changes)
  if (S->est_dest != S->dest || S->est_body != s.body || S->est_beta != s.hop_beta || S->est_age > 2.0) {
    S->est = s.trip_estimate(S->dest, s.hop_beta);
    S->est_dest = S->dest; S->est_body = s.body; S->est_beta = s.hop_beta; S->est_age = 0;
  }
  ImGui::Dummy({0, M.gap * 0.25f});
  if (S->est.ok) {
    const double gam = 1.0 / std::sqrt(1.0 - s.hop_beta * s.hop_beta);
    row_kv("Distance", distance_text(S->est.distance), "k_dist");
    row_kv("Time on board", duration_text(S->est.ship_s), "k_ship");
    row_kv("Time at home", duration_text(S->est.home_s), "k_home");
    (void)gam;
  } else { ImGui::TextColored(kTextDim, "This trip cannot be planned."); rec("k_none"); }
  float hs = float(s.hop_seconds);
  ImGui::Dummy({0, M.gap * 0.5f});
  ImGui::TextColored(kTextDim, "Playback length");
  rec("play_l");
  ImGui::SetNextItemWidth(inner);
  if (ImGui::SliderFloat("##play", &hs, 20.0f, 600.0f, "%.0f s", ImGuiSliderFlags_Logarithmic)) s.hop_seconds = hs;
  ctl("playback slider");
  rec("play");
  tip("How long the trip lasts on screen. The ship clock runs faster than real time when the trip is longer than this.");
  if (!s.warning.empty()) { ImGui::PushTextWrapPos(W - M.pad); ImGui::TextColored(kAccent, "%s", s.warning.c_str()); ImGui::PopTextWrapPos(); rec("warn"); }
  ImGui::Dummy({0, M.gap * 0.25f});
  if (cta("Start trip  (Enter)", inner)) ui_start_trip(*S, s);
  rec("start");
  tip("Begin the trip (Enter, while this card is open). You can abort at any time.");
  end_win();
}

// ---- during a hop -------------------------------------------------------------------------------------------------------------------------
void explain_card(double beta) {
  const float W = std::min(M.k * 420.0f, M.disp.x - 2 * M.margin);
  const AberrationNote n = aberration_note(beta);
  begin_win("explain", {M.disp.x * 0.5f, S->bottom_top - M.gap}, {W, 0}, {0.5f, 1}, ImGuiWindowFlags_AlwaysAutoResize);
  title("What you are seeing");
  rec("e_title");
  ImGui::SameLine(W - M.pad - M.itemh);
  if (close_btn("##e_close", "e_close")) S->explain_open = false;
  ImGui::PushTextWrapPos(W - M.pad);
  ImGui::TextUnformatted(n.headline.c_str());
  rec("e_head");
  ImGui::TextColored(kTextDim, "%s", n.detail.c_str());
  rec("e_detail");
  ImGui::PopTextWrapPos();
  S->bottom_top = ImGui::GetWindowPos().y;  // what is above (Advanced, the map) stops short of it
  S->explain_h = ImGui::GetWindowHeight();
  end_win();
}

void hop_card() {
  Session& s = *SS;
  const auto& cat = bodies::catalogue();
  const Hud h = s.hud();
  const float W = std::min(M.k * 620.0f, M.disp.x - 2 * M.margin);
  const float inner = W - 2 * M.pad;
  const std::string from = display_name(cat[size_t(s.trip_from)].name), to = display_name(cat[size_t(s.trip_to)].name);
  begin_win("hop", {M.disp.x * 0.5f, M.disp.y - M.margin}, {W, 0}, {0.5f, 1}, ImGuiWindowFlags_AlwaysAutoResize);
  ImGui::PushFont(S->font_medium, 0.0f);
  ImGui::TextUnformatted(from.c_str());
  ImGui::SameLine(0, M.gap);
  ImGui::TextColored(kTextDim, "to");
  ImGui::SameLine(0, M.gap);
  ImGui::TextColored(kAccent, "%s", to.c_str());
  ImGui::PopFont();
  rec("route");
  const char* phase = s.mode == Mode::Align ? "Turning to face the destination" : std::strcmp(h.phase, "accelerating") == 0 ? "Speeding up" : std::strcmp(h.phase, "cruise") == 0 ? "Cruising" : std::strcmp(h.phase, "decelerating") == 0 ? "Slowing down" : h.phase;
  const float pw = text_w(phase);
  ImGui::SameLine(inner + M.pad - pw);
  ImGui::TextColored(kTextDim, "%s", phase);
  rec("phase");
  if (s.mode == Mode::Trip) {
    const auto& pr = s.plan.prof;
    const double total = pr.total_tau();
    ImGui::Dummy({inner, M.font * 0.9f});
    rec("timeline");
    const ImVec2 o = ImGui::GetItemRectMin();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float y0 = o.y + M.font * 0.25f, y1 = o.y + M.font * 0.65f, xa = o.x + inner * float(pr.tau_a / total), xb = o.x + inner * float((pr.tau_a + pr.tau_c) / total), px = o.x + inner * float(s.trip_tau / total);
    const float r = (y1 - y0) * 0.5f;
    dl->AddRectFilled({o.x, y0}, {o.x + inner, y1}, u32(kWidget, 1.4f), r);
    dl->AddRectFilled({o.x, y0}, {xa, y1}, u32(kAccent, 0.30f), r, ImDrawFlags_RoundCornersLeft);
    dl->AddRectFilled({xa, y0}, {xb, y1}, u32(kAccent, 0.55f));
    dl->AddRectFilled({xb, y0}, {o.x + inner, y1}, u32(kAccent, 0.30f), r, ImDrawFlags_RoundCornersRight);
    dl->AddRectFilled({o.x, y0}, {std::max(o.x + 1, px), y1}, u32(kText, 0.30f), r);
    dl->AddCircleFilled({px, 0.5f * (y0 + y1)}, r * 1.7f, u32(kText));
    ImGui::Dummy({0, M.gap * 0.25f});
    const double left_m = std::max(0.0, s.plan.prof.total_distance() - s.plan.prof.distance(s.trip_tau));
    row_kv("On board", duration_text(h.ship_elapsed) + " of " + duration_text(h.ship_total), "h_ship");
    row_kv("At home", duration_text(h.coord_elapsed) + " of " + duration_text(h.coord_total), "h_home");
    row_kv("Speed", speed_text(h.beta), "h_speed");
    row_kv("Distance left", distance_text(left_m), "h_left");
    ImGui::Dummy({0, M.gap * 0.25f});
    ImGui::Checkbox("Look back", &s.look_back);
    ctl("Look back");
    rec("rear");
    tip("Turn the view around to see what you are leaving behind. It stays as you set it for the next trips too (also in Advanced).");
  } else {
    ImGui::TextColored(kTextDim, "The camera turns so that the trip leaves the planet clear behind you.");
    rec("align");
  }
  const float ab = btn_w("Abort"), qb = M.itemh;
  ImGui::SameLine(inner + M.pad - ab - qb - M.gap);
  if (btn("?##explain", qb, S->explain_open)) ui_toggle_explain(*S, s);
  rec("help");
  tip("Why does the sky look different? Click to show or hide the explanation.");
  ImGui::SameLine(inner + M.pad - ab);
  if (btn("Abort", ab)) s.abort_hop();
  rec("abort");
  tip("Stop the trip and go back to orbiting where you started.");
  S->bottom_top = M.disp.y - M.margin - ImGui::GetWindowHeight();
  end_win();
}

// A trip was asked for from the Moons or system view (or from far away): the camera first comes in to the planet, the mode is still Orbit
void pending_card() {
  Session& s = *SS;
  const float W = std::min(M.k * 320.0f, M.disp.x - 2 * M.margin);
  begin_win("pending", {M.disp.x * 0.5f, S->bottom_top - M.gap}, {W, 0}, {0.5f, 1}, ImGuiWindowFlags_AlwaysAutoResize);
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted("Moving into position\xE2\x80\xA6");
  rec("pending_text");
  ImGui::SameLine(W - M.pad - btn_w("Abort"));
  if (btn("Abort##pending", btn_w("Abort"))) s.abort_hop();
  rec("pending_abort");
  tip("Cancel the trip. The camera stays where it is.");
  end_win();
}

// the route map: the ecliptic seen from the north, centred on the Sun, scaled to the hop
void route_map() {
  Session& s = *SS;
  const auto& cat = bodies::catalogue();
  const float Sz = std::min(M.k * 210.0f, 0.4f * M.disp.x);
  if (S->top_bottom + M.gap + Sz + M.font + M.gap + M.pad > S->bottom_top - M.gap) return;  // no room above the hop card (a very small window): the map is optional
  begin_win("map", {card_right(), S->top_bottom + M.gap}, {Sz, 2 * M.pad + M.font + M.gap + (Sz - 2 * M.pad)}, {1, 0}, ImGuiWindowFlags_NoScrollbar);
  ImGui::TextColored(kTextDim, "Route, seen from the north");
  rec("map_title");
  const ImVec2 o = ImGui::GetCursorScreenPos();
  const float side = Sz - 2 * M.pad;
  ImGui::Dummy({side, side});
  rec("map_area");
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 mc{o.x + side / 2, o.y + side / 2};
  auto ecl = [&](Vec3 v) {
    const double c = std::cos(bodies::kObliquity), sn = std::sin(bodies::kObliquity);
    return Vec3{v.x, c * v.y + sn * v.z, -sn * v.y + c * v.z};
  };
  const Vec3 sun = bodies::position(0, s.epoch);
  const Vec3 a = ecl(s.plan.start - sun), z = ecl(s.plan.start + s.plan.distance * s.plan.dir - sun), ship = ecl(trip::pose_at(s.plan, s.trip_tau).pos - sun);
  const double ext = 1.25 * std::max({std::hypot(a.x, a.y), std::hypot(z.x, z.y), 1.0e11});
  auto mp = [&](Vec3 e) { return ImVec2(mc.x + float(e.x / ext) * side / 2, mc.y - float(e.y / ext) * side / 2); };
  dl->PushClipRect({o.x, o.y}, {o.x + side, o.y + side}, true);
  for (int i = 1; i < int(cat.size()); ++i) {
    if (cat[size_t(i)].parent != 0) continue;
    const kepler::State st = bodies::state(i, s.epoch), sst = bodies::state(0, s.epoch);
    const kepler::OrbitShape sh = kepler::orbit_shape(st.r - sst.r, st.v - sst.v, cat[size_t(0)].gm + cat[size_t(i)].gm);
    if (!sh.valid) continue;
    ImVec2 prev{};
    bool have = false;
    for (int k = 0; k <= 120; ++k) {
      const Vec3 q = ecl(sh.point(2 * M_PI * k / 120.0));
      if (std::hypot(q.x, q.y) > ext) { have = false; continue; }
      const ImVec2 cur = mp(q);
      if (have) dl->AddLine(prev, cur, u32(kText, 0.16f));
      prev = cur; have = true;
    }
    const Vec3 pe = ecl(st.r - sst.r);
    if (std::hypot(pe.x, pe.y) < ext) {
      const bool special = i == s.trip_from || i == s.trip_to;
      dl->AddCircleFilled(mp(pe), special ? 3.5f * M.k : 2.0f * M.k, special ? u32(kAccent) : u32(kText, 0.5f));
      if (special) dl->AddText({mp(pe).x + 5 * M.k, mp(pe).y - M.font}, u32(kAccent), display_name(cat[size_t(i)].name).c_str());
    }
  }
  dl->AddCircleFilled(mp({0, 0, 0}), 3.5f * M.k, u32(kText));
  dl->AddLine(mp(a), mp(z), u32(kAccent, 0.5f), 1.5f * M.k);
  dl->AddLine(mp(a), mp(ship), u32(kText), 2.5f * M.k);
  dl->AddCircleFilled(mp(ship), 4.0f * M.k, u32(kText));
  dl->PopClipRect();
  end_win();
}

// ---- the hint / notice pill -----------------------------------------------------------------------------------------------------------------
// A line of text in a small pill above the bars. It takes no input (the pointer goes through to the scene) and its text is centred.
void hint_pill(const char* text) {
  const float Wmax = std::min(M.k * 560.0f, M.disp.x - 2 * M.margin);
  const ImVec2 ts = ImGui::CalcTextSize(text, nullptr, false, Wmax - 2 * M.pad);
  const float W = ts.x + 2 * M.pad + 2.0f, H = ts.y + 2 * M.pad;
  ImGui::SetNextWindowBgAlpha(0.5f);
  begin_win("hint", {M.disp.x * 0.5f, S->bottom_top - M.gap}, {W, H}, {0.5f, 1}, ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoScrollbar);
  ImGui::SetCursorPos({M.pad + 1.0f, M.pad});
  ImGui::PushTextWrapPos(M.pad + 1.0f + ts.x + 1.0f);
  ImGui::TextColored(kTextDim, "%s", text);
  ImGui::PopTextWrapPos();
  end_win();
}

// ---- the Advanced panel -------------------------------------------------------------------------------------------------------------------
void field(const char* label) { ImGui::TextColored(kTextDim, "%s", label); }

bool slider(const char* label, const char* id, float* v, float lo, float hi, const char* fmt, const char* tip_text, ImGuiSliderFlags fl = 0) {
  char val[48];
  std::snprintf(val, sizeof val, fmt, double(*v));
  field(label);
  ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - text_w(val));
  ImGui::TextUnformatted(val);
  ImGui::SetNextItemWidth(-FLT_MIN);
  const bool r = ImGui::SliderFloat(id, v, lo, hi, "", fl);
  ctl(label);
  tip(tip_text);
  return r;
}
bool check(const char* label, bool* v, const char* tip_text) {
  const bool r = ImGui::Checkbox(label, v);
  ctl(label);
  tip(tip_text);
  return r;
}

void section(const char* name) { ImGui::Dummy({0, M.gap * 0.5f}); ImGui::PushFont(S->font_medium, 0.0f); ImGui::TextUnformatted(name); ImGui::PopFont(); ImGui::Separator(); }

void detail_row(const char* k, const std::string& v, const char* tip_text) {
  ImGui::TextColored(kTextDim, "%s", k);
  ImGui::SameLine(M.k * 150.0f);
  ImGui::PushTextWrapPos(0);
  ImGui::TextUnformatted(v.c_str());
  ImGui::PopTextWrapPos();
  tip(tip_text, false);
}

// read-only numbers the old panel used to show
void details() {
  Session& s = *SS;
  const Hud h = s.hud();
  if (s.mode == Mode::Trip) {
    const auto& cat = bodies::catalogue();
    char b[64];
    std::snprintf(b, sizeof b, "%.1f", h.doppler_forward);
    detail_row("Colour shift ahead", std::string("x") + b, "How much the light from straight ahead is blue-shifted: its frequency is this many times higher than at rest (the Doppler factor).");
    std::snprintf(b, sizeof b, "%.1f", h.gamma);
    detail_row("Time stretch (gamma)", b, "At this speed your clock runs this many times slower than clocks at home.");
    detail_row(("Light from " + display_name(cat[size_t(s.trip_from)].name)).c_str(), duration_text(h.origin_light_age) + " old", "What you see of the place you left is this old: its light took this long to reach you.");
    detail_row(("Light from " + display_name(cat[size_t(s.trip_to)].name)).c_str(), duration_text(h.dest_light_age) + " old", "What you see of the destination is this old: its light took this long to reach you.");
    detail_row("Light alone would take", duration_text(h.plain_light_time), "How long a flash of light needs for the same track. You cannot beat it, but the time on board is much shorter.");
    return;
  }
  detail_row("Altitude", distance_text(s.cam.distance - s.current().radius), "How high the camera is above the surface of the body.");
  const double d = s.sun_distance();
  char b[64];
  detail_row("Distance to the Sun", distance_text(d) + (s.current().parent < 0 ? "" : ""), "How far this body is from the Sun right now. 1 au is the distance from the Earth to the Sun.");
  std::snprintf(b, sizeof b, "%.3g x Earth's", s.irradiance_rel());
  detail_row("Sunlight", b, "How strong the sunlight is here compared with what Earth gets. Twice as far means a quarter of the light.");
  detail_row("Sunlight takes", duration_text(d / 299792458.0), "The time light needs to come from the Sun to here. It is also how old the Sun you see is.");
}

void legend() {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float len = M.k * 30.0f;
  ImVec2 o = ImGui::GetCursorScreenPos();
  const ImU32 col = u32(kText, 0.9f);
  ImGui::Dummy({len, M.font});
  dl->AddLine({o.x, o.y + M.font * 0.5f}, {o.x + len, o.y + M.font * 0.5f}, col, 2.0f * M.k);
  ImGui::SameLine(0, M.gap);
  ImGui::TextUnformatted("Solid: with your change");
  rec("legend_solid");
  o = ImGui::GetCursorScreenPos();
  ImGui::Dummy({len, M.font});
  const float y = o.y + M.font * 0.5f, dash = 5.0f * M.k;
  for (float x = 0; x + dash <= len; x += 2 * dash) dl->AddLine({o.x + x, y}, {o.x + x + dash, y}, col, 2.0f * M.k);
  dl->AddCircle({o.x + len * 0.5f, y}, 4.0f * M.k, col, 16, 1.5f * M.k);
  ImGui::SameLine(0, M.gap);
  ImGui::TextUnformatted("Dashed: what really happens");
  rec("legend_dashed");
}

// ---- What if ------------------------------------------------------------------------------------------------------------------------------
std::string mass_text(int body, double factor) {
  char b[48];
  std::snprintf(b, sizeof b, "%.3g", factor);
  return display_name(bodies::catalogue()[size_t(body)].name) + " at \xC3\x97" + b + " its real mass";
}

void whatif_card() {
  Session& s = *SS;
  const float W = std::min(M.k * 360.0f, M.disp.x - 2 * M.margin);
  const float inner = W - 2 * M.pad;
  const double aspect = M.disp.x / std::max(1.0f, M.disp.y);
  ImGui::SetNextWindowSizeConstraints({0, 0}, {FLT_MAX, std::max(M.itemh * 4, S->bottom_top - M.gap - S->top_bottom - M.gap)});
  begin_win("whatif", {card_right(), S->bottom_top - M.gap}, {W, 0}, {1, 1}, ImGuiWindowFlags_AlwaysAutoResize);
  title("What if");
  rec("title");
  ImGui::SameLine(W - M.pad - M.itemh);
  if (close_btn("##wi_close", "close")) S->whatif_open = false;
  ImGui::PushTextWrapPos(W - M.pad);
  ImGui::TextUnformatted("Change a mass and watch how the orbits change.");
  rec("intro");
  ImGui::TextColored(kTextDim, "The solid lines show the solar system with your change; the dashed lines show what really happens.");
  rec("intro2");
  ImGui::PopTextWrapPos();
  if (s.experiment) {
    ImGui::Dummy({0, M.gap * 0.5f});
    ImGui::TextColored(kAccent, "%s", mass_text(s.exp_body, s.exp_factor).c_str());
    rec("running");
    if (btn("Back to reality", inner)) ui_back_to_reality(*S, s, aspect);
    rec("back");
    tip("Put everything back: real masses, the date, the time speed and the view you had before.");
  }
  ImGui::Dummy({0, M.gap * 0.5f});
  ImGui::TextColored(kTextDim, "Try one");
  rec("try_l");
  struct Preset { const char* label; const char* body; double factor; };
  static constexpr Preset presets[] = {{"Jupiter \xC3\x97" "100", "jupiter", 100}, {"Sun \xC3\x97" "0.5", "sun", 0.5}, {"Io \xC3\x97" "100", "io", 100}};
  const char* ptips[] = {"Jupiter 100 times heavier: it drags the other planets off their orbits. Shows the whole solar system.", "A Sun half as heavy: it holds the planets less tightly and they drift outward. Shows the whole solar system.",
                         "Io, Jupiter's volcanic moon, 100 times heavier: it pulls its neighbours Europa and Ganymede off their orbits. Shows Jupiter and its moons."};
  const float pw = (inner - 2 * M.gap) / 3;
  for (int i = 0; i < 3; ++i) {
    if (i) ImGui::SameLine(0, M.gap);
    const int pb = bodies::find(presets[i].body);
    const bool on = S->wi_body == pb && std::abs(double(S->wi_factor) - presets[i].factor) < 1e-6;
    if (btn(presets[i].label, pw, on)) { S->wi_body = pb; S->wi_factor = float(presets[i].factor); }
    rec(presets[i].label);
    tip(ptips[i]);
  }
  ImGui::Dummy({0, M.gap * 0.25f});
  ImGui::TextColored(kTextDim, "Or choose a body");
  rec("body_l");
  if (dropdown((display_name(bodies::catalogue()[size_t(S->wi_body)].name) + "##wi_body").c_str(), inner)) ImGui::OpenPopup("wi_list");
  rec("wi_body");
  tip("The body whose mass you change.");
  const ImVec2 db = ImGui::GetItemRectMin();
  const int pick = body_popup("wi_list", S->wi_body, -1, {db.x, db.y - 4}, {0, 1});
  if (pick >= 0) S->wi_body = pick;
  slider("Mass, times its real value", "##wi_factor", &S->wi_factor, 0.01f, 1000.0f, "\xC3\x97%.3g", "How many times heavier (above 1) or lighter (below 1) this body is than in reality.", ImGuiSliderFlags_Logarithmic);
  rec("wi_factor");
  ImGui::Dummy({0, M.gap * 0.25f});
  if (cta(s.experiment ? "Restart with this change" : "Start", inner)) { const std::string why = ui_start_whatif(*S, s, aspect); if (!why.empty()) S->notice = why; }
  rec("wi_start");
  tip("Start the experiment. The view moves to the whole solar system (or to Jupiter and its moons for a moon), and time speeds up.");
  ImGui::TextColored(kTextDim, "Newtonian physics, point masses and J2");
  rec("limits");
  tip("The experiment is a simulation with Newtonian gravity, bodies as point masses plus the flattening (J2) of the planets. It is not general relativity, and it leaves out asteroids and tides, so even with real masses it drifts a little from the real positions (NASA JPL DE441). It runs up to 1 month per second and slows itself down if your computer cannot keep up.", false);
  end_win();
}

// the small panel while an experiment runs: legend, the biggest change so far, Back to reality
void whatif_run_panel() {
  Session& s = *SS;
  const float W = std::min(M.k * 340.0f, M.disp.x - 2 * M.margin);
  const float inner = W - 2 * M.pad;
  const double aspect = M.disp.x / std::max(1.0f, M.disp.y);
  begin_win("whatif_run", {M.margin, S->top_bottom + M.gap}, {W, 0}, {0, 0}, ImGuiWindowFlags_AlwaysAutoResize);
  title("What if");
  rec("title");
  ImGui::PushTextWrapPos(W - M.pad);
  ImGui::TextColored(kAccent, "%s", mass_text(s.exp_body, s.exp_factor).c_str());
  rec("running");
  ImGui::PopTextWrapPos();
  ImGui::Dummy({0, M.gap * 0.25f});
  legend();
  ImGui::Dummy({0, M.gap * 0.25f});
  ImGui::PushTextWrapPos(W - M.pad);
  ImGui::TextUnformatted(s.whatif_sentence().c_str());
  rec("sentence");
  tip("The biggest difference so far between the experiment and what really happens.", false);
  if (!s.whatif_notice.empty()) { ImGui::TextColored(kAccent, "%s", s.whatif_notice.c_str()); rec("notice"); }
  ImGui::PopTextWrapPos();
  ImGui::Dummy({0, M.gap * 0.25f});
  const float cw = btn_w("Change");
  if (cta("Back to reality", inner - cw - M.gap)) ui_back_to_reality(*S, s, aspect);
  rec("back");
  tip("Put everything back: real masses, the date, the time speed and the view you had before.");
  ImGui::SameLine(0, M.gap);
  if (btn("Change", cw)) { S->whatif_open = true; S->travel_open = false; }
  rec("change");
  tip("Open the What if card to try another mass.");
  end_win();
}

void advanced_panel(const UiStats& st) {
  Session& s = *SS;
  const float W = M.k * 340.0f;
  const float y0 = S->top_bottom + M.gap, y1 = S->bottom_top - M.gap;
  if (y1 - y0 < M.itemh * 4) return;  // a window so small that the bars and cards leave no room: the panel waits until there is some
  begin_win("advanced", {M.disp.x - M.margin, y0}, {W, y1 - y0}, {1, 0});
  title("Advanced");
  ImGui::SameLine(W - M.pad - M.itemh);
  if (close_btn("##adv_close", "adv_close")) S->advanced = false;

  {  // keys and mouse: at the top, a click away (it used to sit below the fold, so nobody found what Enter does)
    ImGui::Dummy({0, M.gap * 0.5f});
    ImGui::SetNextItemOpen(S->keys_open, ImGuiCond_Always);
    S->keys_open = ImGui::CollapsingHeader("Keyboard and mouse");
    tip("What each key and mouse button does.", false);
    if (S->keys_open) {
      ImGui::PushTextWrapPos(0);
      ImGui::TextColored(kTextDim, "Left drag turns the planet. Right drag looks around. Wheel zooms. Click a body to select it.");
      ImGui::PopTextWrapPos();
      for (const KeyHelp& k : key_legend()) {
        ImGui::TextColored(kAccent, "%s", k.key);
        ImGui::SameLine(M.k * 96.0f);
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(kTextDim, "%s", k.effect);
        ImGui::PopTextWrapPos();
      }
    }
  }

  section("Details");
  details();

  section("Camera");
  float fov = float(s.fov_deg);
  if (slider("Field of view", "##fov", &fov, 0.1f, 140.0f, "%.1f\xC2\xB0", "A narrower view zooms in on the centre without moving the camera; a wider one shows more sky and bends the edges.", ImGuiSliderFlags_Logarithmic)) s.fov_deg = fov;
  check("Real Keplerian orbit", &s.kepler_orbit, "The camera circles the body like a real satellite at that height, faster the closer it is, following the time speed. Only in the close-up view.");
  check("Invert mouse", &s.invert_mouse, "Reverses the direction in which dragging turns the planet and looks around.");
  if (ImGui::Button("Re-centre the view (F)")) s.recentre();
  ctl("Re-centre");
  tip("Undo free look (right-drag): look at the body again. (F)");

  section("Relativity");
  check("Aberration", &s.aberration, "On a trip, the sky bunches up ahead of you. Off: the sky stays as if you stood still.");
  check("Doppler shift", &s.doppler, "On a trip, colours shift: blue ahead of you, red behind.");
  check("Light time", &s.light_time, "Bodies are drawn where they were when their light left them, so the Sun is 8 minutes old from Earth.");
  check("Look back during trips", &s.look_back, "Turns the view around during trips, to see what you are leaving behind. The same switch as Look back on the trip card; it stays as you set it.");

  section("Appearance");
  float ex = float(s.exposure_stops);
  if (slider("Object brightness", "##stops", &ex, -12.0f, 12.0f, "%+.1f stops", "Brightens or darkens the planet, rings and atmosphere. The sky and the Sun do not change.")) s.exposure_stops = ex;
  check("Automatic brightness", &s.auto_exposure, "Keeps the body you look at well exposed at any distance from the Sun, like a camera. Aesthetic, not physical.");
  slider("Glow around bright things", "##bloom", &S->bloom, 0.0f, 1.0f, "%.2f", "Adds a soft halo around the brightest parts. Aesthetic.");
  if (S->hdr_available || S->hdr) {
    check("HDR10 output", &S->hdr, "Sends the picture to an HDR display as HDR10 (PQ, BT.2020): sunlit surfaces and the Sun keep their brightness instead of being squeezed into white. The display and the desktop must be in HDR mode.");
    if (S->hdr_active) {
      slider("Display peak", "##hdrpeak", &S->hdr_peak, 400.0f, 4000.0f, "%.0f nits", "The brightest your display can show. Highlights above three quarters of it are eased into it instead of clipping.", ImGuiSliderFlags_Logarithmic);
      slider("Reference white", "##hdrpaper", &S->hdr_paper, 80.0f, 400.0f, "%.0f nits", "How bright a white surface lit like the scene's reference is drawn. 203 nits is the broadcast standard (ITU-R BT.2408).", ImGuiSliderFlags_Logarithmic);
      slider("Interface brightness", "##hdrui", &S->hdr_ui_white, 80.0f, 400.0f, "%.0f nits", "How bright the white of the panels and text is.", ImGuiSliderFlags_Logarithmic);
    } else if (S->hdr) {
      ImGui::TextColored(kTextDim, "HDR10 is not available on this display.");
    }
  }
  check("Rings", &s.show_rings, "Saturn's, Uranus's and Neptune's rings.");
  check("Atmospheres", &s.atmospheres, "The glowing air at the edge of a planet and its haze.");
  check("Eclipses", &s.eclipses, "Shadows of one body falling on another.");
  bool lines = S->ov.show == OrbitLines::Auto;
  if (check("Orbit lines", &lines, "Orbit paths: moon orbits in the planet-and-moons view, planet orbits in the solar-system view.")) S->ov.show = lines ? OrbitLines::Auto : OrbitLines::Off;
  check("Names", &S->ov.labels, "Labels next to the bodies.");
  check("Probes", &s.show_probes, "Markers and paths of Voyager 1 and 2, New Horizons, Parker Solar Probe and the James Webb telescope, at the dates for which there is data.");
  check("Landmarks", &s.show_landmarks, "Surface markers for historic landings and rovers on the Moon, Mars, Venus and Titan.");
  check("Live Earth clouds", &s.live_clouds, "Uses a near-real-time global satellite cloud map when the date is within 3 days of today. Falls back to the static map offline or for other dates.");
  {
    ImGui::TextColored(kTextDim, "Earth texture:");
    ImGui::SameLine();
    const float bw = text_w("24K") + 2 * M.fpx;
    if (btn("8K", bw, s.earth_quality == Session::EarthQuality::Q8K)) s.earth_quality = Session::EarthQuality::Q8K;
    tip("8192x4096 (lowest VRAM, Solar System Scope map).");
    ImGui::SameLine();
    if (btn("16K", bw, s.earth_quality == Session::EarthQuality::Q16K)) s.earth_quality = Session::EarthQuality::Q16K;
    tip("16384x8192 NASA Blue Marble (single texture).");
    ImGui::SameLine();
    if (btn("24K", bw, s.earth_quality == Session::EarthQuality::Q24K)) s.earth_quality = Session::EarthQuality::Q24K;
    tip("24000x12000 NASA Blue Marble (4x2 tiled array, sharpest close-up). Falls back to 16K/8K if not downloaded.");
  }

  section("What if");
  ImGui::PushTextWrapPos(0);
  ImGui::TextColored(kTextDim, "Change the mass of a body and watch what happens to the orbits.");
  ImGui::PopTextWrapPos();
  if (ImGui::Button("Open What if")) { S->whatif_open = true; S->travel_open = false; }
  ctl("Open What if");
  tip("Opens the What if card, the same as the What if button in the top bar.");

  section("Performance");
  ImGui::TextColored(kTextDim, "%s", st.device);
  ImGui::Text("%dx%d, %.1f ms (%.0f fps)", st.width, st.height, st.frame_ms, st.frame_ms > 0 ? 1000.0 / st.frame_ms : 0.0);
  ImGui::Text("GPU: scene %.2f ms, tone-map %.2f ms", st.scene_ms, st.tonemap_ms);
  ImGui::Text("Window resizes: %d", st.recreations);

  end_win();
}


// ---- the Info panel -----------------------------------------------------------------------------------------------------------------------
// Facts about the selected body and an honest note on what its picture is made from (app/body_facts.hpp). Left column under the top bar (below the What if
// panel while an experiment runs). Open by default; a header button collapses it to a small pill and the choice is kept for the session. It never
// covers another window: with no room it shrinks to the pill, and with no room for that either it waits. A window narrower than the planet needs starts collapsed.
void icon_chevron_up() {
  const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax(), c{0.5f * (a.x + b.x), 0.5f * (a.y + b.y)};
  const float r = M.font * 0.28f;
  ImGui::GetWindowDrawList()->AddTriangleFilled({c.x - r, c.y + r * 0.6f}, {c.x + r, c.y + r * 0.6f}, {c.x, c.y - r * 0.7f}, u32(kTextDim, 1.2f));
}

bool info_overlaps(float x0, float y0, float x1, float y1) {
  for (const UiRect& w : S->wins) {
    if (w.name == "hint") continue;
    if (x0 < w.x1 && w.x0 < x1 && y0 < w.y1 && w.y0 < y1) return true;
  }
  return false;
}

// v3 block 6: fly in to the craft's 3D model (focusing it first)
void close_up_button(Session& s, int probe, int sat) {
  ImGui::Dummy({0, M.gap * 0.25f});
  if (ImGui::Button("Close-up (3D model)")) {
    if (probe >= 0 && s.focus_probe != probe) s.select_probe(probe);
    if (sat >= 0 && s.focus_sat != sat) s.select_sat(sat);
    s.close_up();
  }
  rec("craft_close_up");
  tip("Fly in to a few metres from the spacecraft. The model is schematic: its overall size follows NASA and ESA figures, the details are "
      "illustrative, and it is turned as the craft is flown (arrays to the Sun, antenna to the Earth, shield to the Sun).", false);
}

// The card of a clicked probe, where the Info panel sits
void probe_panel(float x, float y, float ymax) {
  Session& s = *SS;
  const probes::Probes* data = probes::active();
  const probes::Info& info = probes::catalogue()[size_t(s.probe_card)];
  const float W = std::min(M.k * 310.0f, M.disp.x - 2 * M.margin);
  if (!data || ymax - y < 5 * M.itemh || info_overlaps(x, y, x + W, ymax)) return;
  ImGui::SetNextWindowSizeConstraints({0, 0}, {FLT_MAX, ymax - y});
  begin_win("info", {x, y}, {W, 0}, {0, 0}, ImGuiWindowFlags_AlwaysAutoResize);
  title(std::string(info.name).c_str());
  rec("probe_title");
  ImGui::SameLine(W - M.pad - M.itemh);
  const int p = s.probe_card;
  const bool close = close_btn("##probe_close", "probe_close");
  const time::Calendar launch = time::to_calendar(data->first(p));
  ImGui::PushTextWrapPos(W - M.pad);
  ImGui::TextColored(kTextDim, "%s", std::string(info.agency).c_str());
  ImGui::Text("Launched %04d-%02d-%02d", launch.year, launch.month, launch.day);
  kepler::State st;
  if (data->state(p, s.epoch, st)) {
    ImGui::Text("%.2f au from the Sun", norm(st.r - bodies::position(0, s.epoch)) / bodies::kAu);
    const double spd_kms = norm(st.v - bodies::state(0, s.epoch).v) / 1000.0;
    ImGui::Text("%.1f km/s relative to the Sun", spd_kms);
    const double lt = norm(st.r - bodies::position(bodies::find("earth"), s.epoch)) / lighttime::kC;
    ImGui::Text("Light from Earth takes %s", duration_text(lt).c_str());
  } else {
    ImGui::TextColored(kTextDim, "No data for this date.");
  }
  rec("probe_data");
  if (data->state(p, s.epoch, st) && craft::model(info.key)) close_up_button(s, p, -1);
  if (const ProbeFacts* pf = probe_facts(info.key)) {
    ImGui::Dummy({0, M.gap * 0.25f});
    ImGui::TextColored(kAccent, "Mission");
    ImGui::TextUnformatted(pf->purpose.data(), pf->purpose.data() + pf->purpose.size());
    ImGui::Dummy({0, M.gap * 0.25f});
    ImGui::TextColored(kAccent, "Key findings");
    for (const std::string_view item : pf->findings) {
      if (item.empty()) continue;
      ImGui::Bullet();
      ImGui::TextUnformatted(item.data(), item.data() + item.size());
    }
    ImGui::Dummy({0, M.gap * 0.25f});
    ImGui::TextColored(kAccent, "Curiosities");
    for (const std::string_view item : pf->curiosities) {
      if (item.empty()) continue;
      ImGui::Bullet();
      ImGui::TextUnformatted(item.data(), item.data() + item.size());
    }
    ImGui::Dummy({0, M.gap * 0.25f});
    ImGui::TextColored(kTextDim, "%.*s", int(pf->status.size()), pf->status.data());
  }
  ImGui::PopTextWrapPos();
  end_win();
  if (close) s.probe_card = -1;
}

void sat_panel(float x, float y, float ymax) {
  Session& s = *SS;
  const satellites::Satellites* data = satellites::active();
  const satellites::Info& info = satellites::catalogue()[size_t(s.sat_card)];
  const float W = std::min(M.k * 310.0f, M.disp.x - 2 * M.margin);
  if (!data || ymax - y < 5 * M.itemh || info_overlaps(x, y, x + W, ymax)) return;
  ImGui::SetNextWindowSizeConstraints({0, 0}, {FLT_MAX, ymax - y});
  begin_win("info", {x, y}, {W, 0}, {0, 0}, ImGuiWindowFlags_AlwaysAutoResize);
  title(std::string(info.name).c_str());
  rec("probe_title");
  ImGui::SameLine(W - M.pad - M.itemh);
  const int p = s.sat_card;
  const bool close = close_btn("##probe_close", "probe_close");
  ImGui::PushTextWrapPos(W - M.pad);
  ImGui::TextColored(kTextDim, "%s", std::string(info.agency).c_str());
  ImGui::Text("Launched %04d-%02d-%02d", info.launch_year, info.launch_month, info.launch_day);
  kepler::State st;
  bool approx = false;
  if (data->state_geocentric(p, s.epoch, st, &approx)) {
    const int earth = bodies::find("earth");
    const double R_earth = bodies::catalogue()[size_t(earth)].radius;
    const double alt_km = std::max(0.0, (norm(st.r) - R_earth) / 1000.0);
    const double spd_kms = norm(st.v) / 1000.0;
    const double per_min = data->period_seconds(p) / 60.0;
    const Vec3 to_sun = normalize(bodies::position(0, s.epoch) - bodies::position(earth, s.epoch));
    const double proj = dot(st.r, to_sun);
    const bool in_shadow = proj < 0.0 && norm(st.r - proj * to_sun) < R_earth;
    const time::Calendar tle_c = time::to_calendar(data->tle_epoch(p));
    ImGui::Text("%.0f km above Earth  (%.2f km/s)", alt_km, spd_kms);
    ImGui::Text("Period %.1f min  -  %s", per_min, in_shadow ? "In Earth's shadow" : "In sunlight");
    ImGui::TextColored(kTextDim, "TLE epoch %04d-%02d-%02d", tle_c.year, tle_c.month, tle_c.day);
    if (approx) ImGui::TextColored(kAccent, "Approximate orbit (far from TLE epoch).");
    ImGui::Dummy({0, M.gap * 0.25f});
    const bool riding = s.riding() && s.focus_sat == p;
    if (ImGui::Button(riding ? "Leave (back to orbit)" : "Ride along (astronaut's view)")) {
      if (riding) s.stop_ride();
      else s.start_ride(p);
    }
    rec("sat_ride");
    if (riding) ImGui::TextColored(kTextDim, "Drag to look around; F looks ahead again.");
  } else {
    ImGui::TextColored(kTextDim, "Not launched yet on this date (starts %04d-%02d-%02d).", info.launch_year, info.launch_month, info.launch_day);
  }
  rec("probe_data");
  if (data->state_geocentric(p, s.epoch, st) && !(s.riding() && s.focus_sat == p)) close_up_button(s, -1, p);
  if (const ProbeFacts* pf = probe_facts(info.key)) {
    ImGui::Dummy({0, M.gap * 0.25f});
    ImGui::TextColored(kAccent, "Mission");
    ImGui::TextUnformatted(pf->purpose.data(), pf->purpose.data() + pf->purpose.size());
    ImGui::Dummy({0, M.gap * 0.25f});
    ImGui::TextColored(kAccent, "Key findings");
    for (const std::string_view item : pf->findings) {
      if (item.empty()) continue;
      ImGui::Bullet();
      ImGui::TextUnformatted(item.data(), item.data() + item.size());
    }
    ImGui::Dummy({0, M.gap * 0.25f});
    ImGui::TextColored(kAccent, "Curiosities");
    for (const std::string_view item : pf->curiosities) {
      if (item.empty()) continue;
      ImGui::Bullet();
      ImGui::TextUnformatted(item.data(), item.data() + item.size());
    }
    ImGui::Dummy({0, M.gap * 0.25f});
    ImGui::TextColored(kTextDim, "%.*s", int(pf->status.size()), pf->status.data());
  }
  ImGui::PopTextWrapPos();
  end_win();
  if (close) s.sat_card = -1;
}

void landmark_panel(float x, float y, float ymax) {
  Session& s = *SS;
  const auto& lcat = landmarks::catalogue();
  if (s.landmark_card < 0 || s.landmark_card >= int(lcat.size())) return;
  const landmarks::Landmark& lm = lcat[size_t(s.landmark_card)];
  const float W = std::min(M.k * 310.0f, M.disp.x - 2 * M.margin);
  if (ymax - y < 5 * M.itemh || info_overlaps(x, y, x + W, ymax)) return;
  ImGui::SetNextWindowSizeConstraints({0, 0}, {FLT_MAX, ymax - y});
  begin_win("info", {x, y}, {W, 0}, {0, 0}, ImGuiWindowFlags_AlwaysAutoResize);
  title(std::string(lm.name).c_str());
  rec("probe_title");
  ImGui::SameLine(W - M.pad - M.itemh);
  const int idx = s.landmark_card;
  const bool close = close_btn("##probe_close", "probe_close");
  ImGui::PushTextWrapPos(W - M.pad);
  const std::string body_disp = display_name(lm.body);
  ImGui::TextColored(kTextDim, "%.*s  -  %s", int(lm.agency.size()), lm.agency.data(), body_disp.c_str());
  ImGui::Text("%.*s", int(lm.site.size()), lm.site.data());
  const double lon_abs = std::abs(lm.lon_east_deg > 180.0 ? lm.lon_east_deg - 360.0 : lm.lon_east_deg);
  const char ns = lm.lat_deg >= 0 ? 'N' : 'S';
  const char ew = (lm.lon_east_deg >= 0 && lm.lon_east_deg <= 180.0) ? 'E' : 'W';
  ImGui::Text("%.2f deg %c, %.2f deg %c", std::abs(lm.lat_deg), ns, lon_abs, ew);
  if (landmarks::exists_at(idx, s.epoch)) {
    ImGui::Text("Landed %04d-%02d-%02d", lm.year, lm.month, lm.day);
  } else {
    ImGui::TextColored(kAccent, "Not landed yet on this date (lands %04d-%02d-%02d).", lm.year, lm.month, lm.day);
  }
  rec("probe_data");
  ImGui::Dummy({0, M.gap * 0.25f});
  ImGui::TextColored(kAccent, "Mission");
  ImGui::TextUnformatted(lm.purpose.data(), lm.purpose.data() + lm.purpose.size());
  ImGui::Dummy({0, M.gap * 0.25f});
  ImGui::TextColored(kAccent, "Key findings");
  for (const std::string_view item : lm.findings) {
    if (item.empty()) continue;
    ImGui::Bullet();
    ImGui::TextUnformatted(item.data(), item.data() + item.size());
  }
  ImGui::Dummy({0, M.gap * 0.25f});
  ImGui::TextColored(kAccent, "Curiosities");
  for (const std::string_view item : lm.curiosities) {
    if (item.empty()) continue;
    ImGui::Bullet();
    ImGui::TextUnformatted(item.data(), item.data() + item.size());
  }
  ImGui::Dummy({0, M.gap * 0.25f});
  ImGui::TextColored(kTextDim, "%.*s", int(lm.status.size()), lm.status.data());
  ImGui::PopTextWrapPos();
  end_win();
  if (close) s.landmark_card = -1;
}

void info_panel() {
  Session& s = *SS;
  const auto& cat = bodies::catalogue();
  const BodyFacts* f = body_facts(cat[size_t(s.body)].name);
  if (!f) return;
  const float W = std::min(M.k * 310.0f, M.disp.x - 2 * M.margin);
  const float x = M.margin;
  float y = S->top_bottom + M.gap;
  for (const UiRect& w : S->wins) if (w.name == "whatif_run") y = std::max(y, w.y1 + M.gap);
  const float ymax = S->bottom_top - M.gap;
  if (s.landmark_card >= 0) { landmark_panel(x, y, ymax); return; }
  if (s.sat_card >= 0) { sat_panel(x, y, ymax); return; }
  if (s.probe_card >= 0) { probe_panel(x, y, ymax); return; }
  if (!S->info_init) { S->info_init = true; S->info_collapsed = x + W + M.gap > 0.3f * M.disp.x; }  // the planet sits in the middle: keep its 40 % clear
  const std::string who = display_name(cat[size_t(s.body)].name);
  const bool wide = !S->info_collapsed && ymax - y >= 6 * M.itemh && !info_overlaps(x, y, x + W, ymax);
  if (!wide) {
    const std::string lab = "Info";
    const float pw = dropdown_w(lab.c_str()) + 2 * M.pad;
    const float ph = M.itemh + 2 * M.pad;
    if (y + ph > ymax + M.gap || info_overlaps(x, y, x + pw, y + ph)) return;  // no room even for the pill
    begin_win("info", {x, y}, {pw, ph}, {0, 0});
    if (dropdown("Info##info_open", pw - 2 * M.pad)) S->info_collapsed = false;
    rec("info_open");
    tip(S->info_collapsed ? ("Show facts about " + who + " and what its picture in the app is made from.").c_str() : "Not enough room next to the other panels: close one, or make the window larger.");
    end_win();
    return;
  }
  ImGui::SetNextWindowSizeConstraints({0, 0}, {FLT_MAX, ymax - y});
  begin_win("info", {x, y}, {W, 0}, {0, 0}, ImGuiWindowFlags_AlwaysAutoResize);
  const float inner = W - 2 * M.pad;
  const bool the = who == "Sun" || who == "Moon";
  title((std::string("About ") + (the ? "the " : "") + who).c_str());
  rec("info_title");
  ImGui::SameLine(W - M.pad - M.itemh);
  if (btn("##info_toggle", M.itemh)) S->info_collapsed = true;
  icon_chevron_up();
  rec("info_toggle");
  tip("Hide this panel. A small Info button stays to bring it back.");
  ImGui::PushTextWrapPos(W - M.pad);
  ImGui::TextColored(kTextDim, "%s", body_numbers(s.body).c_str());
  rec("info_numbers");
  ImGui::PopTextWrapPos();
  char nm[24];
  for (int i = 0; i < int(f->fact.size()); ++i) {
    if (f->fact[size_t(i)].empty()) continue;
    ImGui::Bullet();
    ImGui::PushTextWrapPos(W - M.pad);
    ImGui::TextUnformatted(f->fact[size_t(i)].data(), f->fact[size_t(i)].data() + f->fact[size_t(i)].size());
    ImGui::PopTextWrapPos();
    std::snprintf(nm, sizeof nm, "info_fact%d", i);
    rec(nm);
  }
  {
    const auto& lcat = landmarks::catalogue();
    bool has_lm = false;
    for (const auto& lm : lcat) if (lm.body == cat[size_t(s.body)].name) { has_lm = true; break; }
    if (has_lm) {
      ImGui::Dummy({0, M.gap * 0.25f});
      ImGui::TextColored(kAccent, "Surface missions");
      for (int idx = 0; idx < int(lcat.size()); ++idx) {
        if (lcat[size_t(idx)].body != cat[size_t(s.body)].name) continue;
        const landmarks::Landmark& lm = lcat[size_t(idx)];
        const bool landed = landmarks::exists_at(idx, s.epoch);
        char lbl[96];
        if (landed) std::snprintf(lbl, sizeof lbl, "%.*s  (%d)", int(lm.name.size()), lm.name.data(), lm.year);
        else std::snprintf(lbl, sizeof lbl, "%.*s  (lands %d)", int(lm.name.size()), lm.name.data(), lm.year);
        if (!landed) ImGui::PushStyleColor(ImGuiCol_Text, kTextDim);
        if (ImGui::Selectable(lbl, s.landmark_card == idx)) s.select_landmark(idx);
        if (!landed) ImGui::PopStyleColor();
      }
    }
  }
  ImGui::Dummy({0, M.gap * 0.25f});
  ImGui::TextColored(kAccent, "About the data");
  rec("info_data_l");
  ImGui::PushTextWrapPos(W - M.pad);
  ImGui::TextUnformatted(f->data_note.data(), f->data_note.data() + f->data_note.size());
  rec("info_data");
  if (cat[size_t(s.body)].name == "earth") {
    if (s.live_clouds_active && !s.live_clouds_stamp.empty()) {
      ImGui::TextColored(kAccent, "Live clouds: updated %s (global satellite composite).", s.live_clouds_stamp.c_str());
    } else if (s.live_clouds) {
      ImGui::TextColored(kTextDim, "Showing static clouds (date outside +/-3 days of today, or offline).");
    }
  }
  {
    const views::View v = s.current_view(M.disp.x / std::max(1.0f, M.disp.y));
    ImGui::Dummy({0, M.gap * 0.25f});
    ImGui::TextColored(kTextDim, "%s", v == views::View::Planet ? "This view: a close-up. Size and distance are true to scale."
                                       : v == views::View::Moons ? "This view: the planet and its moons. Orbits are true to scale; the moons only move when you speed up time."
                                                                 : "This view: the whole solar system, true to scale, so the planets are tiny. The markers show where they are.");
    rec("info_view");
  }
  if (s.experiment || S->whatif_open) { ImGui::TextColored(kTextDim, "This describes the real body, not the experiment."); rec("info_whatif"); }
  ImGui::PopTextWrapPos();
  (void)inner;
  end_win();
}

}  // namespace

// ============================================================ entry points =============================================================================
void ui_init_fonts() {
  ImGuiIO& io = ImGui::GetIO();
  ImFontConfig cfg;
  cfg.FontDataOwnedByAtlas = false;  // the data is embedded in the binary
  cfg.OversampleH = 2;
  io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(ohop_font_regular), int(ohop_font_regular_size), ui_theme::kFontPx, &cfg);
  io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(ohop_font_medium), int(ohop_font_medium_size), ui_theme::kFontPx, &cfg);
}

void ui_prepare(UiState& st, float w, float h, float content_scale) {
  const float k = ui_scale_for(w, h, content_scale);
  ImGuiIO& io = ImGui::GetIO();
  if (!st.font) { st.font = io.Fonts->Fonts[0]; st.font_medium = io.Fonts->Fonts.Size > 1 ? io.Fonts->Fonts[1] : io.Fonts->Fonts[0]; }
  if (st.styled && std::abs(st.styled_scale - k) < 1e-4f) return;
  ImGuiStyle& style = ImGui::GetStyle();
  style = ui_theme::make_style();
  style.ScaleAllSizes(k);
  style.FontSizeBase = ui_theme::kFontPx;
  style.FontScaleMain = k;
  st.scale = k;
  st.styled = true;
  st.styled_scale = k;
}

void draw_ui(UiState& st, Session& s, const UiStats& stats) {
  S = &st; SS = &s; ST = &stats;
  st.wins.clear();
  st.items.clear();
  st.controls.clear();
  begin_metrics(st);
  ImGui::PushFont(st.font, 0.0f);
  const bool hop = s.mode != Mode::Orbit;
  // on a window too narrow for a card and Advanced side by side, the one just asked for wins
  if ((st.travel_open || st.whatif_open || s.experiment) && !hop && M.disp.x < 2 * M.margin + M.k * (360.0f + 340.0f) + M.gap) st.advanced = false;
  if (s.experiment && st.travel_open) st.travel_open = false;  // a trip through an experiment makes no sense: Back to reality first
  top_bar();
  if (hop) {
    hop_card();
    // Advanced is the one asked for: on a window too small for it above the hop card as well as the explanation, the explanation closes
    if (st.advanced && st.explain_open) {
      const float room = st.bottom_top - st.top_bottom - 2 * M.gap, explain_h = std::max(st.explain_h, 5.5f * M.itemh);
      if (room - explain_h - M.gap < 4 * M.itemh) { if (st.explain_asked) st.advanced = false; else st.explain_open = false; }  // the one the user asked for last wins
    }
    if (st.explain_open) explain_card(s.mode == Mode::Trip && s.hud().beta > 0.5 ? s.hud().beta : s.hop_beta);
    route_map();
  } else {
    bottom_bar();
    if (s.hop_pending()) pending_card();
    if (st.travel_open) travel_card();
    else if (st.whatif_open) whatif_card();
    else if (s.experiment) whatif_run_panel();
    const std::string& note = !st.notice.empty() ? st.notice : s.notice;  // a notice has a pill of its own: the rate readout always shows the rate
    if (!note.empty() && !s.hop_pending()) hint_pill(note.c_str());
    else if (st.hint_visible && !s.hop_pending() && !st.travel_open && !st.whatif_open && !s.experiment) hint_pill("Drag to turn the planet.   Scroll to zoom.   Use the time buttons below to see things move.");
  }
  if (st.advanced) advanced_panel(stats);
  if (!hop && !s.hop_pending()) info_panel();  // last: it fits itself into what the other windows leave free
  // the views fit into what the bars leave free
  const float bars = hop ? st.top_bottom : std::max(st.top_bottom, M.disp.y - st.bar_top);
  if (!hop) s.ui_inset = std::clamp(double(bars / std::max(1.0f, M.disp.y)), 0.0, 0.3);
  st.popup_open = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
  ImGui::PopFont();
}

// ============================================================ headless =================================================================================
UiHeadless::UiHeadless() {
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
  ui_init_fonts();
  io.Fonts->Build();
}
UiHeadless::~UiHeadless() { ImGui::DestroyContext(); }

void UiHeadless::frame(UiState& st, Session& s, float w, float h, float content_scale, float mx, float my) {
  ImGuiIO& io = ImGui::GetIO();
  io.DisplaySize = {w, h};
  io.DeltaTime = 1.0f / 60.0f;
  ui_prepare(st, w, h, content_scale);
  io.AddMousePosEvent(mx, my);
  ImGui::NewFrame();
  UiStats stats;
  stats.device = "Test device";
  stats.width = int(w); stats.height = int(h);
  draw_ui(st, s, stats);
  want_mouse = io.WantCaptureMouse;
  ImGui::Render();
  for (ImTextureData* tex : ImGui::GetPlatformIO().Textures) {
    if (tex->Status == ImTextureStatus_WantCreate || tex->Status == ImTextureStatus_WantUpdates) { tex->SetTexID(ImTextureID(1)); tex->SetStatus(ImTextureStatus_OK); }
    else if (tex->Status == ImTextureStatus_WantDestroy) tex->SetStatus(ImTextureStatus_Destroyed);
  }
}

}  // namespace ohop
