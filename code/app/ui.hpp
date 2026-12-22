#pragma once
// The user interface: a top bar (body, three views, gear), a bottom bar (time, date, camera orbit, Travel), the Travel card, the Advanced side panel and,
// during a hop, the hop card with its timeline, the once-per-hop explanation and the route map. The logic that decides WHAT happens (Esc order, Tab, H, Enter,
// the explanation shown once per hop, the hint dismissed by the first drag) is plain code on UiState and Session, so it is tested without a window; draw_ui
// only draws and forwards clicks to the same functions.
#include <string>
#include <vector>

#include "session.hpp"
#include "overlay.hpp"

struct ImFont;

namespace ohop {

struct UiStats {
  float frame_ms = 0, scene_ms = 0, tonemap_ms = 0;
  const char* device = "";
  int width = 0, height = 0;  // framebuffer pixels
  int recreations = 0;
};

struct UiRect { std::string name; int win = 0; float x0 = 0, y0 = 0, x1 = 0, y1 = 0; bool scrolls = false; };  // scrolls: a window whose content is taller than it (a tiny display): its items may be scrolled out

// the keys the UI and the window loop care about, as "held now"; ui_keys finds the edges itself
struct UiKeys { bool esc = false, tab = false, h = false, enter = false, f = false, space = false, k1 = false, k2 = false, k3 = false, left = false, right = false; };
struct UiControl { std::string name; bool tip = false; };  // every interactive widget drawn this frame and whether it has a tooltip (a selftest asserts all do)

struct UiState {
  // what is open
  bool whatif_open = false;      // the What if card
  bool kp_[11] = {};             // previous state of the keys (edges are found in ui_keys, every frame)
  bool explain_asked = false;    // the explanation was opened by the user ("?"), not by the start of a hop: it wins over Advanced on a tiny window
  bool info_init = false;        // the Info panel's first draw has chosen open or collapsed (open, unless the window is too narrow to leave the planet clear)
  bool info_collapsed = false;   // remembered for the whole session
  bool keys_open = false;        // Advanced > Keyboard and mouse is expanded
  bool advanced = false, travel_open = false, explain_open = false, date_editing = false;
  bool date_focus = false;       // the date field has just opened: give it the keyboard
  bool popup_open = false;       // an ImGui popup (a body list) is open: it closes itself on Esc, which then must not also close a panel or quit
  bool hint_visible = true;      // the first-start line; the first drag dismisses it
  int dest = -1;                 // the destination chosen in the Travel card
  int hop_seen = 0;              // Session::hop_count already dealt with: the explanation opens when it changes
  double explain_age = 0;        // real seconds the explanation has been open on its own
  double est_age = 1e9;          // real seconds since the trip estimate was made
  int est_dest = -2, est_body = -2;
  double est_beta = 0;
  Session::TripEstimate est;
  char date_buf[48] = "";
  std::string notice, notice_prev;  // a short message from a view change; it fades after a few seconds
  double notice_age = 0;
  // options owned by the UI and read by the window loop
  OverlayOptions ov;
  float bloom = 0.0f;
  // HDR10 output (Advanced > Display): asked for by the UI, offered/active as reported by the window loop
  bool hdr = false, hdr_available = false, hdr_active = false;
  float hdr_peak = 1000.0f, hdr_paper = 203.0f, hdr_ui_white = 203.0f;  // nits: the display's peak, scene value 1.0 (BT.2408 reference white), the UI's white
  int wi_body = bodies::find("jupiter");
  float wi_factor = 100.0f;      // the What if card's mass factor
  // set by the window loop
  bool quit = false;
  // layout, rebuilt every frame: the windows and the widgets of the bars and cards (checked by ui_check_layout, used to block camera input)
  float scale = 1.0f;
  std::vector<UiRect> wins, items;
  std::vector<UiControl> controls;
  float explain_h = 0;  // height of the explanation card when last drawn
  float top_bottom = 0, bottom_top = 0, bar_top = 0;  // bar_top: y of the upper edge of the bottom bar alone (the cards stack above it)  // y of the lower edge of the top bar and the upper edge of the bottom bar / hop card
  ImFont* font = nullptr;
  ImFont* font_medium = nullptr;
  bool styled = false;
  float styled_scale = 0;
};

// ---- text (pure) -----------------------------------------------------------------------------------------------------------------------------
std::string speed_text(double beta);                    // "99.99 % of light speed"
std::string duration_text(double seconds);              // "31 s", "4.2 min", "3.1 hours", "12 days", "3.4 years"
std::string rate_text(double rate, bool paused);        // "Paused", "Real time", "1 day per second"
std::string date_text(const time::Epoch& e);            // "24 Nov 2026, 12:00:05"
std::string turn_text(double turn_seconds);             // "1 turn in 4 min", "Stopped"
// The explanation of aberration with the numbers of the given speed: a direction 150 deg from the heading appears at aberrated_angle(150 deg, beta)
struct AberrationNote { std::string headline, detail; double angle_deg = 0; };
AberrationNote aberration_note(double beta);

// What every key does, as shown in Advanced > Controls (a selftest checks that each key the window loop reads is listed, and that Enter's two jobs are explained)
struct KeyHelp { const char* key; const char* effect; };
const std::vector<KeyHelp>& key_legend();

// ---- logic (pure, no ImGui) ------------------------------------------------------------------------------------------------------------------
// Per frame, before drawing: opens the explanation when a new hop has begun, ages it, keeps the destination valid.
void ui_update(UiState&, const Session&, double dt_real);
// Esc: closes the top-most thing (an ImGui popup closes itself; then the explanation, the date field, the Travel card, Advanced); true = nothing was open, quit.
bool ui_escape(UiState&, Session&);
void ui_tab(UiState&);                                  // Advanced on/off
void ui_key_h(UiState&, const Session&);                // Travel card on/off (not during a hop)
void ui_toggle_explain(UiState&, const Session&);        // the "?" on the hop card: the explanation on/off at any time during a trip
bool ui_key_enter(UiState&, Session&);                  // starts the trip when the Travel card is open; true if it started
bool ui_start_trip(UiState&, Session&);                 // the same as the Start button
void ui_on_drag(UiState&);                              // any use of the scene (left drag, right drag, wheel, click) dismisses the hint
// All shortcuts, from the keys held now. Edges are tracked every frame whatever else is going on, so a key held while a text field takes it (Enter committing
// a date) does not fire when the field closes. With a text field or a popup open no shortcut fires (Esc still does its job). True = quit.
bool ui_keys(UiState&, Session&, const UiKeys& now, bool text_input, double aspect);
// The What if card: Start applies the masses and goes to the right view and time step; Back to reality puts everything back.
std::string ui_start_whatif(UiState&, Session&, double aspect);
void ui_back_to_reality(UiState&, Session&, double aspect);
void ui_set_destination(UiState&, const Session&, int dest);
int ui_default_destination(const Session&);
// True when (x, y), in ImGui units, is over a window of the UI: the camera must not see that click, drag or wheel.
bool ui_covers(const UiState&, float x, float y);

// ---- drawing ---------------------------------------------------------------------------------------------------------------------------------
float ui_scale_for(float w, float h, float content_scale);  // the whole UI scale for a window of this size (ImGui units) on a monitor with this content scale
void ui_init_fonts();                                       // once per ImGui context, before the first frame
void ui_prepare(UiState&, float w, float h, float content_scale);  // before NewFrame: scale the style and the font
void draw_ui(UiState&, Session&, const UiStats&);           // between NewFrame and Render
// Every item inside the display, none overlapping another in its window, no two windows over each other (except the hint pill). Empty string = fine.
std::string ui_check_layout(const UiState&, float w, float h);

// Headless harness (selftests, layout checks): an ImGui context with no renderer, one frame at the given size.
struct UiHeadless {
  UiHeadless();
  ~UiHeadless();
  void frame(UiState&, Session&, float w, float h, float content_scale = 1.0f, float mouse_x = -1, float mouse_y = -1);
  bool want_mouse = false;
};

}  // namespace ohop
