#pragma once
// The interactive state of P2: which body, when, from where, and how it is shown. Pure CPU, so the same code feeds the window, --shot and the tests.
#include <algorithm>
#include <cmath>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <memory>
#include <vector>
#include <string>

#include "ohop/craft.hpp"
#include "ohop/eclipse.hpp"
#include "ohop/events.hpp"
#include "ohop/landmarks.hpp"
#include "ohop/probes.hpp"
#include "ohop/satellites.hpp"
#include "ohop/atmosphere.hpp"
#include "ohop/bodies.hpp"
#include "ohop/rings.hpp"
#include "ohop/surface.hpp"
#include "ohop/lighttime.hpp"
#include "ohop/nbody.hpp"
#include "ohop/orbit_camera.hpp"
#include "ohop/relativity.hpp"
#include "ohop/trip.hpp"
#include "ohop/views.hpp"
#include "ohop/orientation.hpp"
#include "ohop/timebase.hpp"
#include "view.hpp"

#include <cctype>
#include <string_view>

namespace ohop {

inline std::string distance_text_m(double m) {
  char b[48];
  if (m < 1e9) std::snprintf(b, sizeof b, "%.0f km", m / 1e3);
  else if (m < 0.1 * bodies::kAu) std::snprintf(b, sizeof b, "%.1f million km", m / 1e9);  // never "0.04 au"
  else if (m < 1.5e12) std::snprintf(b, sizeof b, "%.2f au", m / bodies::kAu);
  else std::snprintf(b, sizeof b, "%.1f au", m / bodies::kAu);
  return b;
}

// "earth" -> "Earth": the catalogue keeps lower-case keys, people read proper names
inline std::string display_name(std::string_view n) {
  std::string s(n);
  if (!s.empty()) s[0] = char(std::toupper(static_cast<unsigned char>(s[0])));
  return s;
}

struct Scene {
  gfx::SceneParams params{};  // zeroed: bodies without an atmosphere, ring or texture leave their fields unset
  float exposure = 1;  // tone-map exposure: always 1 now; object brightness is params.gain (Session::object_gain), so the sky never changes with it
  int drawn = 0;       // bodies the shader loops over (after culling)
};

enum class Mode { Orbit, Align, Trip };

// What the heads-up display shows during a hop
struct Hud {
  Mode mode = Mode::Orbit;
  const char* phase = "orbit";
  double coord_elapsed = 0, coord_total = 0;  // s of rest-frame time since departure / for the whole hop
  double ship_elapsed = 0, ship_total = 0;    // s of ship time
  double beta = 0, gamma = 1, one_minus_beta = 1, doppler_forward = 1;
  double dist_to_dest = 0;                    // m, now (geometric)
  double dest_light_age = 0, origin_light_age = 0;  // s: the destination (origin) you see left it this long ago
  double real_remaining = 0;                  // s of wall-clock time at the current compression
  double plain_light_time = 0;                // s: what light would take over the same track
};

constexpr double kSunRadiance = 4.6247e4;  // sigma T^4 / 1361 W m^-2 for T = 5772 K: the Sun's radiance in units where a Lambert planet is albedo x E_rel x cos
// Radiance of the brightest city-light texel (a full-sun white surface = 1). Aesthetic: real lights are ~1e-5 of daylight and would be invisible; 0.004 (the old value) was
// 11/255 on screen. Not multiplied by the object gain (the lights are not metered), so it must be readable at gain 1.
constexpr double kNightLightsRadiance = 0.25;
constexpr double kMeterTarget = 0.4;    // displayed value of the metered body's mean albedo under full sun: leaves headroom for clouds and deserts (2.5 x the mean)
constexpr double kSunTemperature = 5772.0;
// v3 block 6, the spacecraft models: drawn once their bounding sphere is this many pixels in radius (smaller, the marker stands for them); the
// close-up puts the camera at kCloseUpBounds bounding radii; a probe in focus is metered as a surface of albedo kCraftMeterAlbedo in its own sunlight.
constexpr double kCraftMinPx = 1.5, kCloseUpBounds = 3.0, kCraftMeterAlbedo = 0.5;

class Session {
 public:
  time::Epoch epoch = time::from_calendar(2026, 11, 23, 12, 0, 0);
  double rate = 1;        // simulated seconds per real second; scales time only, never the rendered physics, and nothing else (not zoom, not the camera orbit)
  bool paused = false;
  // the camera's own motion about the focus, independent of `rate` and of zoom
  double orbit_turn_seconds = 240;  // real seconds per turn of the steady orbit (longitude at constant latitude); 0 = stopped
  bool kepler_orbit = false;        // instead: a true great circle at sqrt(GM/r^3) in simulated time (only while the view is on the body, w = 0)
  bool invert_mouse = false;
  double ui_inset = 0;    // fraction of the window height the UI bars cover at the top and at the bottom (the larger of the two): views fit into the rest. 0 = no UI (headless)
  int body = bodies::find("earth");
  orbitcam::OrbitCamera cam;
  double fov_deg = 40;    // vertical; >= 0.1 so that float precision on the GPU is not exhausted (see notes/physics/02-on-rails.md)
  double exposure_stops = 0;   // object brightness: multiplies only the object gain (never the sky or the Sun)
  bool auto_exposure = false;  // AESTHETIC: meter the body in focus (object gain); off = physical, gain 1
  double sky_gain = 1.0, sky_texel_angle = 0;  // arbitrary units (the NASA map has no absolute scale); 1 keeps the sky far dimmer than a sunlit planet
  double surf_texel_angle = 0, surf_luma = 1;  // 0 = no surface texture bound for the current body (set by whoever uploads it)
  // The maps of the bodies that are not in focus (the renderer's array, one layer per catalogue index; the focus body keeps its full-resolution map above).
  // texel_angle 0 = not uploaded (flat albedo). Filled lazily by whoever uploads (surface_loader.hpp: apply_context_textures).
  struct ContextTexture { double texel_angle = 0, luma = 1; bool failed = false; };  // failed: missing file or wrong size, do not retry
  std::vector<ContextTexture> ctx_tex = std::vector<ContextTexture>(64);
  // physical effects, each switchable for comparison (all on by default)
  bool aberration = true, doppler = true, light_time = true, eclipses = true, show_rings = true, atmospheres = true;
  bool show_probes = true;  // markers and paths of the deep-space probes
  bool cull_bodies = true;  // send the shader only the bodies that can touch the screen (the image is the same bit for bit; off for the selftest)
  bool show_landmarks = true;  // historic and active surface mission pins (Moon, Mars, Venus, Titan)
  bool live_clouds = false;    // near-real-time satellite clouds for Earth within +/-3 days of today (window default: on; headless/tests stay deterministic)
  bool live_clouds_active = false;
  std::string live_clouds_stamp;
  enum class EarthQuality { Q8K = 0, Q16K = 1, Q24K = 2 };
  EarthQuality earth_quality = EarthQuality::Q24K;
  bool surf_tiled = false;
  bool night_tiled = false;
  int probe_card = -1;      // the probe whose card is open (index in probes::catalogue()), -1 = none
  int focus_probe = -1;     // the probe currently orbited by the camera, -1 = orbiting `body`
  int sat_card = -1;        // the LEO satellite whose card is open (index in satellites::catalogue()), -1 = none
  int focus_sat = -1;       // the LEO satellite currently orbited by the camera, -1 = not orbiting a satellite
  bool ride = false;        // ride along with focus_sat (the astronaut's view); only riding() says whether it is on
  int landmark_card = -1;   // the surface mission whose card is open (index in landmarks::catalogue()), -1 = none
  double night_gain = 0, cloud_strength = 0;              // set by apply_textures() for the focus body (Earth)
  double earth_night_gain = 0, earth_cloud_strength = 0;  // kept across focus changes so Earth keeps clouds & lights as a context body
  bool look_back = false;  // rear view during a hop

  // the hop
  Mode mode = Mode::Orbit;
  double hop_beta = 0.9999;    // cruise speed / c
  double hop_seconds = 150;    // wall-clock duration the hop is played back in; ship time runs at max(1, ship duration / this) x real time
  trip::Plan plan;
  double trip_tau = 0;         // ship seconds since departure (the clock that drives the hop)
  double trip_t = 0;           // rest-frame seconds since departure, derived from trip_tau
  double ship_rate = 1;        // ship seconds per real second
  // image "up" during the hop is a function of the look only, from state fixed at departure (orbitcam::hop_up), so --at can jump anywhere
  Vec3 hop_look0{0, 0, 1}, hop_up0{0, 1, 0}, hop_axis{1, 0, 0};
  // a straight track through a body is detoured: first leg to a waypoint beside it (the ship stops there), second leg to the destination
  bool via_pending = false, via_leg2 = false;
  Vec3 via_point{0, 0, 0}, arrival_offset{0, 0, 0};
  int trip_from = 0, trip_to = 0;
  double arrival_radius = 0;
  Vec3 align_dir{1, 0, 0};     // unit direction from the origin body the camera turns to before leaving (clears the body)
  std::string warning;         // e.g. a track that passes close to a body
  int hop_count = 0;           // hops begun (Align entered) since the start: the UI shows its once-per-hop explanation when this changes

  // "what if" mode: positions come from an N-body integration started now, with optional mass multipliers
  std::vector<double> mass_scale = std::vector<double>(bodies::kCount, 1.0);
  bool whatif() const { return run_ != nullptr; }
  // v3: whether body i is in the scene now. The small moons exist only where moons.obe covers the date (elsewhere they would sit at their planet's
  // centre); during a "what if" run, the bodies that take part in it (those that existed when it started; the others would drift in a straight line).
  bool shown(int i) const { return whatif() ? run_->system().active(size_t(i)) : bodies::exists(i, epoch); }
  unsigned long whatif_id() const { return whatif_gen_; }  // identifies the run: counts every start (the overlay cache keys on it; a pointer could be reused)
  size_t whatif_history_size() const { return run_ ? run_->history_size() : 0; }
  unsigned long whatif_gen_ = 0;
  long seen_clamped_ = 0;
  size_t seen_merges_ = 0;
  // the bodies that fell into another during this run (moons into a planet made heavier, planets into a heavier Sun), in order
  std::vector<nbody::Merge> whatif_merges() const { return run_ ? run_->system().merges() : std::vector<nbody::Merge>{}; }
  std::string merge_notice_(size_t from) const;  // "Phobos and Deimos fell into Mars ...", defined below with display_name
  void set_whatif(bool on) {
    if (on == whatif()) return;
    if (on) {
      ++whatif_gen_;
      run_ = std::make_shared<nbody::Run>(nbody::System::from_catalogue(epoch, mass_scale), kWhatifHistoryS);
      seen_clamped_ = 0;
      seen_merges_ = 0;
      bodies::set_override([](void* ctx, int idx, const time::Epoch& t, kepler::State& out) { return static_cast<nbody::Run*>(ctx)->state(idx, t, out); }, run_.get());
      if (cam.distance > max_distance()) { cancel_transition(); zoom_goal_ = 0; cam.distance = max_distance(); }  // beyond the history: come in at once
    } else {
      bodies::set_override(nullptr, nullptr);
      run_.reset();
    }
  }
  // ---- the experiment: "what if this body had another mass" ---------------------------------------------------------------------------------
  static constexpr double kRateSteps[6] = {1, 60, 3600, 86400, 604800, 2629800};  // the time steps of the UI: real time ... 1 month per second
  static constexpr const char* kRateNames[6] = {"real time", "1 minute per second", "1 hour per second", "1 day per second", "1 week per second", "1 month per second"};
  // How far back the run remembers (light-time lookups): the farthest thing the camera can see is a body 50 au beyond the 150 au distance limit, 27.6 h of light
  static constexpr double kWhatifHistoryS = 30.0 * 3600.0;
  static constexpr double kMaxIntegrationMs = 12.0;  // a frame's integration above this drops the rate one step
  bool experiment = false;      // an experiment is running: 'Back to reality' puts everything back
  int exp_body = -1, exp_host = -1;  // the body whose mass was changed; the planet whose moons are shown (-1: the whole system)
  double exp_factor = 1;
  std::string whatif_notice;    // what the experiment wants the user to know: slowed down, restarted, reached the end
  int whatif_restarts = 0;      // times the run was restarted by a jump of the date (never silently: whatif_notice says so)
  // Start (or change) the experiment: body `b` gets `factor` times its mass (0.01..1000). Goes to the system view at 1 month/s, or, when the body is a
  // moon, to the Moons view of its planet at 1 day/s (so that the moons visibly move). Returns "" or why not.
  std::string whatif_begin(int b, double factor, double aspect) {
    if (mode != Mode::Orbit) return "not during a trip";
    if (b < 0 || b >= int(bodies::catalogue().size())) return "unknown body";
    factor = std::clamp(factor, 0.01, 1000.0);
    if (!experiment) { base_ = {epoch, rate, paused, body, current_view(aspect), mass_scale}; }
    experiment = true;
    exp_body = b; exp_factor = factor;
    std::fill(mass_scale.begin(), mass_scale.end(), 1.0);
    mass_scale[size_t(b)] = factor;
    whatif_notice.clear();
    if (whatif()) restart_whatif(); else set_whatif(true);
    paused = false;
    const auto& cat = bodies::catalogue();
    // A moon's mass is about its planet's moons (Moons view). A planet's or the Sun's mass is about the orbits around the Sun (system view): a planet made 100 times
    // heavier would only fling its own moons into it (point masses), which is no experiment to watch.
    exp_host = cat[size_t(b)].parent > 0 ? cat[size_t(b)].parent : -1;
    if (exp_host > 0) { if (body != exp_host) select(exp_host); go_to(views::View::Moons, aspect); rate = kRateSteps[3]; }
    else { go_to(views::View::System, aspect); rate = kRateSteps[5]; }
    return "";
  }
  // Back to reality: the real ephemeris, the masses, date, time rate, pause and view from before the experiment
  void whatif_end(double aspect) {
    if (!experiment) return;
    experiment = false;
    set_whatif(false);
    mass_scale = base_.masses;
    paused = base_.paused; rate = base_.rate;
    set_epoch(base_.epoch);
    if (mode == Mode::Orbit) { if (body != base_.body) select(base_.body); go_to(base_.view, aspect); }
    whatif_notice.clear();
    exp_body = exp_host = -1;
  }
  // The cost of the last frame's integration (ms): above 12 ms the rate drops one step, and the notice says so. Not again for the next 30 frames.
  void whatif_integration_ms(double ms) {
    if (cooldown_ > 0) { --cooldown_; return; }
    if (ms <= kMaxIntegrationMs) return;
    int idx = 0;
    for (int i = 0; i < 6; ++i) if (kRateSteps[i] <= rate * (1 + 1e-9)) idx = i;
    const bool between = rate > kRateSteps[idx] * 1.001;
    if (!between && idx == 0) return;
    const int to = between ? idx : idx - 1;
    rate = kRateSteps[to];
    whatif_notice = std::string("The simulation could not keep up, so time slowed to ") + kRateNames[to] + ".";
    cooldown_ = 30;
  }
  // the body that is furthest from where it would really be: in a moons experiment the moons relative to their planet, else the Sun and planets
  bool whatif_biggest(int& idx, double& metres) const {
    if (!whatif()) return false;
    const auto& cat = bodies::catalogue();
    idx = -1; metres = 0;
    for (int i = 0; i < int(cat.size()); ++i) {
      if (!shown(i)) continue;
      double d;
      if (exp_host > 0) {
        if (cat[size_t(i)].parent != exp_host) continue;
        d = norm((bodies::position(i, epoch) - bodies::position(exp_host, epoch)) - (bodies::reference_state(i, epoch).r - bodies::reference_state(exp_host, epoch).r));
      } else {
        if (cat[size_t(i)].parent > 0) continue;
        d = whatif_divergence(i);
      }
      if (d > metres) { metres = d; idx = i; }
    }
    return idx >= 0;
  }
  std::string whatif_sentence() const;  // defined below, after display_name and distance text are available
  void restart_whatif() { if (whatif()) { set_whatif(false); set_whatif(true); } }  // new masses or a new date: start again from the ephemeris
  // how far the N-body position of a body is from the real ephemeris now (m); 0 when the mode is off
  double whatif_divergence(int idx) const { return whatif() ? norm(bodies::position(idx, epoch) - bodies::reference_state(idx, epoch).r) : 0.0; }

  Session() { set_distance_radii(3.0); cam.lat = 0.4; face_sun(); }
  ~Session() { if (run_ && run_.use_count() == 1) bodies::set_override(nullptr, nullptr); }

  const bodies::Body& current() const { return bodies::catalogue()[size_t(body)]; }
  double distance_radii() const { return cam.distance / current().radius; }
  double min_distance() const {
    kepler::State st;
    if (sat_focus_state(st) || probe_focus_state(st)) {  // a craft: just outside its model (10 km / 100 km for a craft without one)
      if (const craft::Model* m = focus_model()) return 1.2 * m->view_radius();
      return focus_sat >= 0 ? 1.0e4 : 1.0e5;
    }
    return orbitcam::kMinRadii * bodies::bounding_radius(body);  // an ellipsoid (Phobos, Deimos): its long axis, not the mean radius, sets how close the camera comes
  }
  // how far the camera may go: 800 au, but 150 au in a what-if run, whose 30 h history is the light time of the bodies it must draw
  double max_distance() const { return whatif() ? 150.0 * bodies::kAu : orbitcam::kMaxDistance; }
  void set_distance_radii(double d) { cam.distance = std::clamp(d * current().radius, min_distance(), max_distance()); zoom_goal_ = 0; framed_.on = false; cancel_transition(); }

  // ---- camera: focus, frame, pose ----------------------------------------------------------------------------------------------------------
  bool probe_focus_state(kepler::State& st) const {
    return mode == Mode::Orbit && focus_probe >= 0 && probes::active() &&
           probes::active()->state(focus_probe, epoch, st);
  }
  bool sat_focus_state(kepler::State& st, bool* approx = nullptr) const {
    return mode == Mode::Orbit && focus_sat >= 0 && satellites::active() &&
           satellites::active()->state_barycentric(focus_sat, epoch, st, approx);
  }
  // Riding along: the eye at the focused LEO satellite, looking out. The frame is the satellite's (x radial, y along-track, z orbit normal):
  // ahead = y, up = the zenith, and the free look (yaw about the zenith, then pitch) never rolls the horizon.
  bool riding() const { kepler::State st; return ride && sat_focus_state(st); }
  // Zooming out moves the focus from the body (or focused probe/satellite) to the Sun and turns the frame to the ecliptic, both with weight w.
  double system_w() const {
    if (riding()) return 0.0;
    kepler::State st;
    if (sat_focus_state(st)) return orbitcam::system_weight(cam.distance, norm(bodies::position(0, epoch) - st.r));
    if (probe_focus_state(st)) return orbitcam::system_weight(cam.distance, norm(bodies::position(0, epoch) - st.r));
    return current().parent < 0 ? 0.0 : orbitcam::system_weight(cam.distance, sun_distance());
  }
  orbitcam::Frame body_frame() const {
    kepler::State st;
    if (sat_focus_state(st)) {
      const int earth = bodies::find("earth");
      if (earth >= 0) {
        const kepler::State es = bodies::state(earth, epoch);
        const Vec3 r = st.r - es.r, v = st.v - es.v, h = cross(r, v);
        if (norm(r) > 1.0 && norm(h) > 1.0) {
          orbitcam::Frame f;
          f.x = normalize(r);
          f.z = normalize(h);
          f.y = normalize(cross(f.z, f.x));
          return f;
        }
      }
      return orbitcam::frame_from_pole(bodies::ecliptic_to_icrf({0, 0, 1}));
    }
    if (probe_focus_state(st)) return orbitcam::frame_from_pole(bodies::ecliptic_to_icrf({0, 0, 1}));
    return orbitcam::frame_from_pole(orbitcam::body_pole(body, epoch));
  }
  orbitcam::Frame frame() const {
    const double w = system_w();
    const orbitcam::Frame f = body_frame();
    return w > 0 ? orbitcam::blend(f, orbitcam::frame_from_pole(bodies::ecliptic_to_icrf({0, 0, 1})), w) : f;
  }
  Vec3 focus_position() const {
    const double w = system_w();
    return w > 0 ? body_position() + w * to_sun() : body_position();
  }
  // Where the camera is, in ICRF: the focus plus the camera pose, pushed radially out of any body it would otherwise be inside (closer than 1.2 R).
  // The push is a projection, so it is continuous in time. Everything that needs the camera's place (scene, overlays, hop start) uses this.
  Vec3 camera_position() const {
    if (riding()) return focus_position();  // at the satellite (w = 0)
    Vec3 pos = focus_position() + orbitcam::pose(cam, frame()).rel;
    const auto& cat = bodies::catalogue();
    const int earth_idx = focus_sat >= 0 ? bodies::find("earth") : -1;
    for (int pass = 0; pass < 4; ++pass) {  // a moon's push can land inside its planet: a few passes settle it
      bool moved = false;
      for (size_t i = 0; i < cat.size(); ++i) {
        if (!shown(int(i))) continue;
        const Vec3 bp = bodies::position(int(i), epoch), v = pos - bp;
        const double min_r = (int(i) == earth_idx) ? 1.02 : orbitcam::kMinRadii;
        const double r = norm(v), lim = min_r * bodies::bounding_radius(int(i));
        if (r >= lim) continue;
        pos = bp + lim * (r > 0 ? (1.0 / r) * v : Vec3{1, 0, 0});
        moved = true;
      }
      if (!moved) break;
    }
    return pos;
  }
  orbitcam::Pose pose() const {  // relative to the focus; position as camera_position()
    if (riding()) {
      const orbitcam::Frame f = body_frame();
      orbitcam::Pose p;
      p.basis.fwd = f.y;
      p.basis.up = f.x;
      p.basis.right = cross(f.y, f.x);  // right x up = -fwd
      orbitcam::apply_free_look(p.basis, cam.yaw, cam.pitch);
      p.rel = {0, 0, 0};
      return p;
    }
    orbitcam::Pose p = orbitcam::pose(cam, frame());
    p.rel = camera_position() - focus_position();
    return p;
  }
  // the same, relative to the body's centre (what the orbit-line overlay works in)
  orbitcam::Pose body_pose() const {
    orbitcam::Pose p = pose();
    p.rel = p.rel + (focus_position() - body_position());
    return p;
  }

  // ---- views ---------------------------------------------------------------------------------------------------------------------------
  // The planet whose moons the Moons view shows: the body itself when it has moons, its parent when it is a moon, else -1 (the Sun, Mercury and Venus;
  // Mars and Uranus too when the small moons' file is missing or the date is outside it).
  bool own_moons() const { return !moons_of_(body).empty(); }
  int moon_host() const { return own_moons() ? body : (current().parent > 0 ? current().parent : -1); }
  bool has_moons() const { return moon_host() > 0; }
  // why the Moons view cannot be used, or "" when it can (the UI shows this as the tooltip of the disabled button)
  std::string moons_unavailable() const { return has_moons() ? std::string() : display_name(current().name) + " has no moons"; }
  bool transitioning() const { return tr_active_; }
  bool hop_pending() const { return hop_dest_ >= 0; }  // a hop is waiting for the camera to come in to the planet before it aligns

  // Distance from the focus of a view (m), for a window of this aspect ratio and the session's field of view. Planet: 3 R. Moons: the planet's
  // outermost moon orbit (apoapsis + the moon's radius) fits. System: Neptune's orbit about the Sun fits (limited to max_distance(): a very tall window shows
  // slightly less than all of it).
  // The reference latitude the classification and the line fade use (the default camera latitude); go_to fits at the camera's own latitude.
  static constexpr double kReferenceLat = 0.4;
  double view_distance(views::View v, double aspect, double lat = kReferenceLat) const {
    // the UI bars cover a strip of the window at the top and the bottom: fit into what is left (the same centre; only the vertical extent shrinks)
    const double free_k = 1.0 - 2.0 * ui_inset, tv = std::tan(0.5 * fov_deg * M_PI / 180) * free_k;
    const double fov = 2.0 * std::atan(tv);
    aspect /= free_k;
    double d = views::kPlanetRadii * current().radius;
    // the planet view: 3 radii is the minimum; with bars, the camera backs off until the disc fits the free height with 6 % air
    if (ui_inset > 0) d = std::max(d, current().radius / std::sin(std::atan(tv / 1.06)));
    if (v != views::View::Planet) {
      // the orbits to be seen, as points relative to the focus: the moons about the planet, or Neptune about the Sun. The fit is tight on their projection
      // (views::fit_points) for the camera latitude, worst over longitude, so it holds while the camera orbit turns.
      std::vector<Vec3> pts;
      auto add = [&](int idx, int centre, bool bound_only = false) {
        const auto& cat = bodies::catalogue();
        const kepler::State a = bodies::state(idx, epoch), c = bodies::state(centre, epoch);
        const kepler::OrbitShape sh = kepler::orbit_shape(a.r - c.r, a.v - c.v, cat[size_t(centre)].gm + cat[size_t(idx)].gm);
        if (!sh.valid) { if (!bound_only) pts.push_back(a.r - c.r); return; }  // a moon the what-if has flung out has no orbit to fit (it would stretch the Moons view past the system view)
        for (int k = 0; k < 72; ++k) pts.push_back(sh.point(2 * M_PI * k / 72));
      };
      orbitcam::Frame f;
      if (v == views::View::Moons) {
        const int host = moon_host();
        if (host > 0) { for (const int m : moons_of_(host)) add(m, host, true); f = orbitcam::frame_from_pole(orbitcam::body_pole(host, epoch)); }
      } else {
        add(bodies::find("neptune"), 0);
        f = orbitcam::frame_from_pole(bodies::ecliptic_to_icrf({0, 0, 1}));
      }
      if (!pts.empty()) d = views::fit_points(pts, f.x, f.y, f.z, lat, fov, aspect);
      // the views keep their order whatever the moons do: Planet < Moons < System (a what-if can leave the moons on orbits wider than the system view,
      // or none at all; the line fade and the classification read the three distances as an ordered set)
      if (v == views::View::Moons) {
        const double sys = view_distance(views::View::System, aspect, lat);
        d = std::clamp(d, 2.0 * view_distance(views::View::Planet, aspect, lat), 0.25 * sys);
      }
    }
    return std::clamp(d, min_distance(), max_distance());
  }
  // the view the camera is in, by its actual (displayed) distance: the nearest view in log distance. aspect <= 0: the last one used.
  views::View current_view(double aspect = 0) const {
    const double a = aspect > 0 ? aspect : view_aspect_;
    views::Distances v;
    v.planet = view_distance(views::View::Planet, a);
    v.moons = own_moons() ? view_distance(views::View::Moons, a) : 0.0;
    v.system = view_distance(views::View::System, a);
    return views::classify(cam.distance * std::exp(cam.log_off), v);
  }
  // Go to a view: the camera eases log distance to it over about a second (immediately when `instant`), whatever the time rate or pause. Returns "" or the
  // reason it cannot (a body without moons has no Moons view); then nothing has changed. With a moon selected the Moons view selects and focuses its parent.
  std::string go_to(views::View v, double aspect, bool instant = false) {
    if (mode != Mode::Orbit) return "not during a hop";
    if (v == views::View::Planet && (focus_probe >= 0 || focus_sat >= 0)) {
      focus_probe = -1; probe_card = -1;
      focus_sat = -1; sat_card = -1;
    }
    if (v == views::View::Moons) {
      focus_probe = -1;
      focus_sat = -1;
      if (!has_moons()) return moons_unavailable();
      if (!own_moons()) select(current().parent);
    }
    cancel_transition();
    view_aspect_ = aspect;
    glide_.stop();
    zoom_goal_ = 0;
    ease_to_(view_distance(v, aspect, cam.lat), instant);
    framed_ = v == views::View::Planet ? FramedKey{} : FramedKey{true, v, body, cam.lat, aspect, ui_inset, fov_deg};
    return "";
  }
  void set_aspect(double aspect) { if (aspect > 0) view_aspect_ = aspect; }

  // Put the camera on the sunlit side of the body (offset rad of longitude before the sub-solar meridian, so the disc is a gibbous phase, not full)
  void face_sun(double offset = 0.7) {
    const orbitcam::Frame f = frame();
    const Vec3 s = sun_direction();
    cam.lon = orbitcam::wrap_lon(std::atan2(dot(s, f.y), dot(s, f.x)) - offset);
    cam.great_circle = {0, 0, 0};
  }
  // a cut to another focus (no teleport settle): jumps to dates and framings
  void jump_camera_(int idx) {
    cancel_transition();
    glide_.stop();
    framed_ = FramedKey{};
    probe_card = -1;
    focus_probe = -1;
    sat_card = -1;
    focus_sat = -1;
    landmark_card = -1;
    body = idx;
    zoom_goal_ = 0;
    cam.log_off = 0; cam.q_off = quat::Q{};
    recentre();
  }
  // distance at which a sphere of radius `extent` about the focus fits what the UI bars leave of the window
  double fit_free_(double extent, double aspect) const {
    const double free_k = 1.0 - 2.0 * ui_inset, tv = std::tan(0.5 * fov_deg * M_PI / 180) * free_k;
    return views::fit_distance(extent, 2.0 * std::atan(tv), aspect / free_k);
  }
  // look from `dir` (ICRF, any length) about the focus; the legacy --inc/--node/--phase and --over land here
  void set_direction(Vec3 dir) { orbitcam::set_direction(cam, frame(), dir); }

  // Teleport. At w = 0: same distance in body radii and same view direction at the first frame, then the view settles on the new target. In the
  // blended views (w > 0): the camera stays where it is in space and only the view eases to the new focus (the target keeps its distance in metres).
  void select(int idx) {
    if (idx >= 0 && idx < int(bodies::kCount) && !shown(idx)) return;  // a small moon at a date its ephemeris does not cover
    if (idx >= 0 && mode == Mode::Orbit) { probe_card = -1; sat_card = -1; landmark_card = -1; }
    const bool was_craft = focus_probe >= 0 || focus_sat >= 0;
    if (idx < 0 || mode != Mode::Orbit || (idx == body && !was_craft)) return;
    focus_probe = -1;
    focus_sat = -1;
    cancel_transition();
    const double w_old = system_w();
    const orbitcam::Pose before = pose();       // includes a settle still running
    const Vec3 pos_old = focus_position() + before.rel;
    const double r_old = current().radius, d_radii = distance_radii(), d_m = cam.distance;
    body = idx;
    zoom_goal_ = 0;
    cam.log_off = 0; cam.q_off = quat::Q{};
    glide_.stop();
    if (w_old > 0) {
      cam.distance = std::clamp(d_m, min_distance(), max_distance());
      const orbitcam::Frame f = frame();
      orbitcam::set_direction(cam, f, pos_old - focus_position());
      orbitcam::Pose here = before;
      here.rel = pos_old - focus_position();
      orbitcam::teleport(cam, here, 1.0, cam.distance, 1.0, f);  // radii of 1 m: displayed distance in metres is kept
    } else {
      cam.distance = std::clamp(d_radii * current().radius, min_distance(), max_distance());
      face_sun();
      orbitcam::teleport(cam, before, r_old, cam.distance, current().radius, frame());
    }
  }

  // ---- probes (v2) ---------------------------------------------------------------------------------------------------------------------------
  // Set the date to a flyby, stop time, and look at the planet from the side, far enough for the probe to be in the picture
  // Returns "" or why not (and then nothing changes)
  std::string jump_to(const events::Event& e) {
    if (mode != Mode::Orbit) return "not during a trip";
    if (const std::string why = event_unavailable(e); !why.empty()) return why;
    const int planet = bodies::find(e.body);
    if (experiment) whatif_end(view_aspect_);
    set_epoch(e.when());
    paused = true;
    show_probes = true;
    jump_camera_(planet);
    const probes::Probes* data = probes::active();
    kepler::State st;
    if (!data || !data->state(e.probe, epoch, st)) return "";
    const Vec3 rel = st.r - focus_position();
    set_distance_radii(std::max(5.0, fit_free_(1.6 * norm(rel), view_aspect_) / current().radius));  // room for the bars
    Vec3 side = cross(rel, bodies::ecliptic_to_icrf({0, 0, 1}));
    if (dot(side, bodies::position(0, epoch) - focus_position()) < 0) side = -1.0 * side;  // from the side the Sun lights
    set_direction(normalize(side));
    return "";
  }
  // Focus and orbit a probe (when it has data at the current epoch), easing the camera smoothly to a comfortable distance around it.
  void select_probe(int p) {
    if (mode != Mode::Orbit || p < 0 || p >= int(probes::catalogue().size())) return;
    if (experiment) whatif_end(view_aspect_);
    show_probes = true;
    probe_card = p;
    sat_card = -1;
    focus_sat = -1;
    landmark_card = -1;
    kepler::State st;
    if (!probes::active() || !probes::active()->state(p, epoch, st)) return;
    cancel_transition();
    glide_.stop();
    framed_ = FramedKey{};
    const orbitcam::Pose before = pose();
    const Vec3 pos_old = focus_position() + before.rel;
    focus_probe = p;
    zoom_goal_ = 0;
    cam.log_off = 0; cam.q_off = quat::Q{};
    const double sun_d = norm(st.r - bodies::position(0, epoch));
    const double target_d = std::clamp(0.03 * sun_d, 2.0e9, 2.0 * bodies::kAu);
    const orbitcam::Frame f = frame();
    const Vec3 to_cam = pos_old - st.r;
    const double d_here = norm(to_cam);
    cam.distance = std::clamp(d_here > 1e5 ? d_here : target_d, min_distance(), max_distance());
    if (d_here > 1e5) orbitcam::set_direction(cam, f, to_cam);
    else {
      Vec3 side = cross(st.r - bodies::position(0, epoch), bodies::ecliptic_to_icrf({0, 0, 1}));
      if (norm(side) < 1e-6) side = {1, 0, 0};
      orbitcam::set_direction(cam, f, normalize(side));
    }
    ease_to_(target_d, false);
  }
  // the model of the craft in focus (nullptr: no craft in focus, or no model for it)
  const craft::Model* focus_model() const {
    if (focus_sat >= 0) return craft::model(satellites::catalogue()[size_t(focus_sat)].key);
    if (focus_probe >= 0) return craft::model(probes::catalogue()[size_t(focus_probe)].key);
    return nullptr;
  }
  // A close look at the model of the craft in focus: the camera turns to its sunlit side (or beside it, or behind it with the Sun in view) and
  // eases in to kCloseUpBounds framing radii.
  enum class CloseUp { Lit, Side, Backlit };
  void close_up(bool instant = false, CloseUp view = CloseUp::Lit) {
    const craft::Model* m = focus_model();
    kepler::State st;
    if (mode != Mode::Orbit || !m || riding() || !(sat_focus_state(st) || probe_focus_state(st))) return;
    cancel_transition();
    glide_.stop();
    framed_ = FramedKey{};
    zoom_goal_ = 0;
    cam.log_off = 0; cam.q_off = quat::Q{};
    const Vec3 s = normalize(bodies::position(0, epoch) - st.r), north = bodies::ecliptic_to_icrf({0, 0, 1});
    Vec3 side = cross(s, north);
    if (norm(side) < 1e-6) side = {1, 0, 0};
    side = normalize(side);
    Vec3 dir = view == CloseUp::Lit ? s + 0.8 * side + 0.35 * north : view == CloseUp::Side ? side + 0.3 * s + 0.2 * north : -1.0 * s + 0.3 * side + 0.1 * north;
    if (focus_sat >= 0 && view == CloseUp::Lit) {  // a satellite: from above as well, so the Earth is behind it
      const int earth = bodies::find("earth");
      if (earth >= 0) dir = s + 0.5 * side + 1.2 * normalize(st.r - bodies::position(earth, epoch));
    }
    set_direction(normalize(dir));
    ease_to_(kCloseUpBounds * m->view_radius(), instant);
  }
  // Ride along with a LEO satellite (the astronaut's view): focus it if needed, then look ahead along the track. Anything that changes the focus
  // ends the ride: select_sat clears it, and riding() needs focus_sat.
  void start_ride(int k) {
    if (mode != Mode::Orbit) return;
    if (focus_sat != k) select_sat(k);
    kepler::State st;
    if (focus_sat != k || !sat_focus_state(st)) return;
    cancel_transition();
    glide_.stop();
    dragging_ = false;
    zoom_goal_ = 0;
    cam.q_off = quat::Q{};
    cam.log_off = 0;
    ride = true;
    cam.yaw = 0;
    cam.pitch = ride_pitch0();
  }
  // back to orbiting the satellite from outside
  void stop_ride() {
    if (!ride) return;
    ride = false;
    cam.yaw = 0;
    cam.pitch = 0;
    if (focus_sat >= 0) ease_to_(1.8e6, false);
  }
  // the default look when riding: down by the horizon's dip plus a quarter of the vertical field, so the horizon sits a quarter of the view
  // below the top edge and the Earth fills the rest
  double ride_pitch0() const {
    kepler::State st;
    const int earth = bodies::find("earth");
    if (!sat_focus_state(st) || earth < 0) return 0.0;
    const double R = bodies::catalogue()[size_t(earth)].radius, r = norm(st.r - bodies::position(earth, epoch));
    return -(std::acos(std::clamp(R / r, -1.0, 1.0)) + 0.25 * fov_deg * M_PI / 180);
  }
  // Focus and orbit a LEO satellite (ISS, Hubble) above Earth.
  void select_sat(int k) {
    if (mode != Mode::Orbit || k < 0 || k >= int(satellites::catalogue().size())) return;
    ride = false;
    if (experiment) whatif_end(view_aspect_);
    show_probes = true;
    sat_card = k;
    probe_card = -1;
    focus_probe = -1;
    landmark_card = -1;
    kepler::State st;
    if (!satellites::active() || !satellites::active()->state_barycentric(k, epoch, st)) return;
    cancel_transition();
    glide_.stop();
    framed_ = FramedKey{};
    const orbitcam::Pose before = pose();
    const Vec3 pos_old = focus_position() + before.rel;
    const int earth = bodies::find("earth");
    if (earth >= 0) body = earth;
    focus_sat = k;
    zoom_goal_ = 0;
    cam.log_off = 0; cam.q_off = quat::Q{};
    const double target_d = 1.8e6;  // ~1,800 km so Earth's limb and orbital ring frame cleanly
    const orbitcam::Frame f = frame();
    const Vec3 to_cam = pos_old - st.r;
    const double d_here = norm(to_cam);
    cam.distance = std::clamp(d_here > 1e4 ? std::min(d_here, 12.0 * target_d) : target_d, min_distance(), max_distance());
    orbitcam::set_direction(cam, f, normalize(0.90 * f.x - 0.43 * f.y));
    ease_to_(target_d, false);
  }
  // Focus a surface mission (landmark): opens its card, switches to its body if needed, rotates camera to face the site, and eases to Planet view.
  void select_landmark(int idx) {
    if (mode != Mode::Orbit || idx < 0 || idx >= int(landmarks::catalogue().size())) return;
    if (experiment) whatif_end(view_aspect_);
    show_landmarks = true;
    probe_card = -1;
    sat_card = -1;
    focus_probe = -1;
    focus_sat = -1;
    const int b_idx = bodies::find(landmarks::catalogue()[size_t(idx)].body);
    if (b_idx >= 0 && b_idx != body) {
      select(b_idx);
      cam.log_off = 0;
      cam.q_off = quat::Q{};
    }
    landmark_card = idx;
    Vec3 n_icrf;
    if (landmarks::exists_at(idx, epoch) && landmarks::surface_normal_icrf(idx, epoch, n_icrf)) {
      cancel_transition();
      glide_.stop();
      framed_ = FramedKey{};
      orbitcam::set_direction(cam, frame(), n_icrf);
      ease_to_(view_distance(views::View::Planet, view_aspect_, cam.lat), false);
    }
  }
  // Look at the Sun from above the planets' plane, far enough for every probe that exists at this date
  void frame_probes(double aspect) {
    if (mode != Mode::Orbit) return;
    if (experiment) whatif_end(aspect);
    show_probes = true;
    jump_camera_(0);
    double far = 31.0 * bodies::kAu;  // at least out to Neptune
    for (int p = 0; probes::active() && p < int(probes::catalogue().size()); ++p) {
      kepler::State st;
      if (probes::active()->state(p, epoch, st)) far = std::max(far, norm(st.r - focus_position()));
    }
    set_distance_radii(fit_free_(far, aspect) / current().radius);
    set_direction(bodies::ecliptic_to_icrf({0, 0, 1}));
  }

  // A body picked by a click: select() (the camera does not jump) and then the ordinary Planet-view easing, so the body ends framed by its own sphere
  // whatever view it was picked in. select() alone keeps the displayed distance, which left a clicked moon a few pixels wide.
  void select_framed(int idx) {
    if (mode != Mode::Orbit || idx < 0) return;
    select(idx);
    cancel_transition();
    framed_ = FramedKey{};
    ease_to_(view_distance(views::View::Planet, view_aspect_, cam.lat), false);
  }

  // The bodies (catalogue indices, largest on the screen first) that have a surface map, are not the one in focus, show at least `min_px` pixels of radius
  // in a window `height` pixels tall, and have no context map uploaded yet: what the loader should fetch next.
  std::vector<int> wanted_context_textures(int height, double min_px = 2.0) const {
    std::vector<std::pair<double, int>> w;
    const auto& cat = bodies::catalogue();
    const Vec3 cp = camera_position();
    const int focus = surface_body();
    const double tv = std::tan(0.5 * fov_deg * M_PI / 180);
    for (size_t i = 0; i < cat.size() && i < ctx_tex.size(); ++i) {
      if (int(i) == focus || !surface::texture_file(cat[i].name) || orient::find(cat[i].name) < 0 || ctx_tex[i].texel_angle > 0 || ctx_tex[i].failed) continue;
      const double d = norm(bodies::position(int(i), epoch) - cp);
      const double px = std::tan(std::asin(std::min(1.0, cat[i].radius / std::max(d, cat[i].radius)))) / tv * 0.5 * height;
      if (px >= min_px) w.push_back({px, int(i)});
    }
    std::sort(w.begin(), w.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<int> out;
    for (const auto& e : w) out.push_back(e.second);
    return out;
  }

  // ---- mouse -------------------------------------------------------------------------------------------------------------------------------
  // Left drag grabs the planet. The angles per pixel follow the surface point at the disc centre near the planet and a fixed angle per pixel in the
  // system view (orbitcam::drag_scale); the orbit is suspended while dragging and for a second after; the last motion glides on (orbitcam::Glide).
  void begin_drag() { if (mode != Mode::Orbit) return; dragging_ = true; glide_.stop(); cancel_transition(); }
  void cancel_glide() { glide_.stop(); }  // focus lost or a hitch: whatever motion was being carried is not to be trusted
  void drag_pixels(double dx, double dy, int width, int height) {
    if (!dragging_ || mode != Mode::Orbit || (dx == 0 && dy == 0)) return;
    const double w = (focus_sat >= 0 || focus_probe >= 0) ? 1.0 : system_w();
    const double s = orbitcam::drag_scale(cam.distance / current().radius, fov_deg * M_PI / 180, height, width, w);
    const double sign = invert_mouse ? -1.0 : 1.0;
    const double lon0 = cam.lon, lat0 = cam.lat;
    orbitcam::drag(cam, sign * dx * s * orbitcam::lon_gain(cam.lat, w), sign * dy * s);
    glide_.sample(orbitcam::wrap_lon(cam.lon - lon0), cam.lat - lat0, last_dt_);
  }
  void end_drag() {
    if (!dragging_) return;
    dragging_ = false;
    glide_.release();
    orbit_hold_ = 1.0;
  }
  bool dragging() const { return dragging_; }
  // wheel notches (positive = in): a constant factor per notch, eased over a few frames; never touches time or the orbit rates
  void wheel(double notches) {
    if (mode != Mode::Orbit || notches == 0 || riding()) return;  // riding: there is no distance to change
    cancel_transition();
    const double g = zoom_goal_ > 0 ? zoom_goal_ : cam.distance;
    zoom_goal_ = std::clamp(g * std::exp(-0.1 * notches), min_distance(), max_distance());
  }
  // F: look at the focus again (riding: ahead along the track, the default framing)
  void recentre() { cam.yaw = 0; cam.pitch = riding() ? ride_pitch0() : 0.0; }

  // Sets the date; with an ephemeris loaded, dates outside its span are clamped (never extrapolated) and `notice` says so
  void set_epoch(const time::Epoch& e) {
    epoch = e;
    notice.clear();
    if (const eph::Ephemeris* x = bodies::ephemeris()) {
      if (time::diff(epoch, x->begin()) < 0) { epoch = x->begin(); notice = "date clamped to the start of the ephemeris"; }
      else if (time::diff(x->end(), epoch) < 0) { epoch = x->end(); notice = "date clamped to the end of the ephemeris"; }
    }
  }
  std::string notice;     // shown in the UI while non-empty

  // ---- observer ----------------------------------------------------------------------------------------------------------------------------
  struct Observer {
    Vec3 pos;                // barycentric
    Vec3 bhat{0, 0, 1};
    double eta = 0;
    cam::Basis basis;
  };

  Observer observer() const {
    Observer o;
    if (mode == Mode::Trip) {
      const trip::Pose p = trip::pose_at(plan, trip_tau);
      o.pos = p.pos;
      o.bhat = plan.dir;
      o.eta = p.eta;
      const rel::Motion m{plan.dir, p.eta};
      // the director: look at the origin while leaving it, then swing round to look ahead at the destination
      const double ta = plan.prof.tau_a, tc = plan.prof.tau_c;
      const double t1 = ta + std::min(2.0, 0.1 * tc), t2 = ta + std::min(10.0, 0.3 * tc);
      const double u = std::clamp((trip_tau - t1) / std::max(t2 - t1, 1e-9), 0.0, 1.0), w = u * u * (3 - 2 * u);
      Vec3 a = observed_direction(trip_from, p.pos, epoch, m), b = observed_direction(trip_to, p.pos, epoch, m);
      Vec3 look = look_back ? -1.0 * plan.dir : slerp_dir(a, b, via_leg2 ? 1.0 : w, hop_axis);
      o.basis = cam::look_at({0, 0, 0}, look, orbitcam::hop_up(hop_look0, hop_up0, hop_axis, look));
      orbitcam::apply_free_look(o.basis, cam.yaw, cam.pitch);
      return o;
    }
    const orbitcam::Pose p = pose();
    o.pos = focus_position() + p.rel;
    o.basis = p.basis;  // the orbital speed (< 1e-4 c) is neglected: the observer is at rest in the barycentric frame
    return o;
  }

  // where body `idx` appears from a ship at `pos` moving with `m`: retarded position, then aberration; (unit vector in the observer frame)
  Vec3 observed_direction(int idx, Vec3 pos, const time::Epoch& at, const rel::Motion& m) const {
    auto pos_of = [&](const time::Epoch& e) { return bodies::position(idx, e); };
    const Vec3 pb = light_time ? lighttime::retarded(pos_of, at, pos).pos : pos_of(at);
    const Vec3 c = normalize(pb - pos);
    return aberration && m.eta != 0 ? rel::to_observer(c, m) : c;
  }
  static Vec3 slerp_dir(Vec3 a, Vec3 b, double w, Vec3 fallback_axis = {0, 0, 1}) {
    const double d = std::clamp(dot(a, b), -1.0, 1.0), th = std::acos(d);
    if (th < 1e-9) return a;
    Vec3 axis = cross(a, b);
    if (norm(axis) < 1e-12) axis = fallback_axis;
    return quat::rotate(quat::from_axis_angle(axis, th * w), a);
  }

  // ---- the hop --------------------------------------------------------------------------------------------------------------------------------
  // Start a hop to `dest`: first the camera turns about the origin body (along a great circle, by the smallest angle) to a direction from which
  // the straight track leaves the body behind it (Align), then the trip proper.
  bool start_hop(int dest) {
    if (mode != Mode::Orbit || dest == body || dest < 0 || !shown(dest)) return false;
    warning.clear();
    glide_.stop();
    dragging_ = false;
    framed_.on = false;
    cancel_transition();
    if (distance_radii() > 10.0 || system_w() > 0) {
      // From the Moons or system view (or anywhere beyond 10 radii) the camera first comes in to the planet view by the ordinary view transition; the
      // mode stays Orbit until it has arrived, then the hop proper starts. Acting before that (drag, wheel, select, another view) cancels the hop.
      zoom_goal_ = 0;
      hop_dest_ = dest;
      ease_to_(view_distance(views::View::Planet, view_aspect_, cam.lat), false);
      return true;
    }
    return begin_align_(dest);
  }

  // The hop proper: the camera turns about the origin body (along a great circle, by the smallest angle) to a direction from which the straight track
  // leaves the body behind it (Align), then the trip.
  bool begin_align_(int dest) {
    focus_probe = -1;
    focus_sat = -1;
    trip_from = body; trip_to = dest;
    via_pending = via_leg2 = false;
    const double R = current().radius;
    const Vec3 pos = camera_position() - focus_position();  // the camera as displayed, about the body (w = 0 here)
    const double r = cam.distance;  // the distance the ship leaves from, not the displayed one if a settle is still running
    const Vec3 d0 = normalize(pos);
    // the outgoing direction depends on where we leave from: iterate the (weak) dependence to a fixed point
    Vec3 d = d0;
    for (int it = 0; it < 40; ++it) {
      const Vec3 start = body_position() + r * d;
      const Vec3 tgt = bodies::position(dest, time::advance(epoch, norm(bodies::position(dest, epoch) - start) / trip::kC));
      const Vec3 nd = orbitcam::rotate_to_clear(d0, r, 1.05 * R, normalize(tgt - start));
      const bool done = norm(nd - d) < 1e-13;
      d = nd;
      if (done) break;
    }
    align_dir = d;
    mode = Mode::Align;
    ++hop_count;
    return true;
  }

  // What a hop to `dest` at speed `beta` would read off the clocks, planned from the body's centre to the arrival sphere at the planet-view distance
  // (the real plan starts from the camera and is within a fraction of a percent of this). ok = false when it cannot be planned.
  struct TripEstimate { bool ok = false; double distance = 0, home_s = 0, ship_s = 0; };
  TripEstimate trip_estimate(int dest, double beta) const {
    TripEstimate e;
    if (dest < 0 || dest == body || dest >= int(bodies::catalogue().size())) return e;
    const Vec3 start = body_position();
    auto target = [dest](const time::Epoch& t) { return bodies::position(dest, t); };
    const Vec3 tc = target(time::advance(epoch, norm(target(epoch) - start) / trip::kC));
    const Vec3 offset = (views::kPlanetRadii * bodies::catalogue()[size_t(dest)].radius) * normalize(start - tc);
    const trip::Plan p = trip::make_plan(epoch, start, target, offset, beta);
    if (!p.ok) return e;
    const trip::Summary sm = trip::summarize(p);
    return {true, sm.distance, sm.home_s, sm.ship_s};
  }

  void abort_hop() {
    if (mode == Mode::Orbit) { cancel_transition(); return; }
    glide_.stop();
    dragging_ = false;
    mode = Mode::Orbit;
    body = trip_from;
    face_sun();
  }

  void tick(double dt_real) {
    tick_inner(dt_real);
    if (run_) {
      const double jump = time::diff(epoch, run_->time());
      // What a frame may legitimately advance is this frame's own step (rate x dt), plus a little slack; any other jump, forward or back, is a date set elsewhere:
      // the run starts again from the ephemeris at the new date and says so, instead of integrating months in one frame (a freeze, then a false 'too slow').
      const double allowed = std::max(2.0 * 86400.0, 1.5 * last_dt_ * rate);
      if (jump < -1.0 || jump > allowed) {
        restart_whatif(); ++whatif_restarts;
        whatif_notice = "The date jumped, so the simulation started again from the real positions.";
        cost_ema_ = 0;  // the restart frame says nothing about the cost of integrating
      } else {
        const auto t0 = std::chrono::steady_clock::now();
        run_->advance_to(epoch);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        cost_ema_ = 0.75 * cost_ema_ + 0.25 * ms;  // a single hiccup (a page fault, the first frame) must not slow the experiment: the load has to last
        whatif_integration_ms(cost_ema_);
        if (run_->system().merges().size() > seen_merges_) {  // a body fell into another: it leaves the run, and the user is told
          whatif_notice = merge_notice_(seen_merges_);
          seen_merges_ = run_->system().merges().size();
        }
        if (run_->clamped_queries() > seen_clamped_) {  // a body further away than the run remembers: drawn where it was at the oldest stored time, and said so
          seen_clamped_ = run_->clamped_queries();
          whatif_notice = "Some bodies are further than the simulation remembers (" + std::to_string(int(kWhatifHistoryS / 3600)) + " hours of light), so they are drawn where they were then.";
        }
      }
      if (mode == Mode::Orbit && !paused && experiment) {  // at the end of the ephemeris: stop there, with a notice, never restart
        const eph::Ephemeris* x = bodies::ephemeris();
        if (x && time::diff(x->end(), epoch) <= 0) { paused = true; whatif_notice = "Reached the end of the ephemeris (" + std::to_string(time::to_calendar(x->end()).year) + "): the simulation stops here."; }
      }
    }
    // the body in focus left the dates its ephemeris covers (a small moon outside moons.obe): over to its planet, and say why
    if (mode == Mode::Orbit && focus_probe < 0 && focus_sat < 0 && !shown(body) && current().parent >= 0) {
      const std::string gone(current().name);
      const int host = current().parent;
      select(host);
      warning = gone + (whatif() ? " fell into another body and left the simulation" : " has no known position at this date") + ", so the view moved to " +
                std::string(bodies::catalogue()[size_t(host)].name);
    }
  }

  void tick_inner(double dt_real) {
    last_dt_ = dt_real;
    if (mode == Mode::Orbit) {
      const double dt_sim = paused ? 0.0 : dt_real * rate;
      set_epoch(time::advance(epoch, dt_sim));
      if (zoom_goal_ > 0) {  // the wheel eases the distance in log space
        const double k = 1.0 - std::exp(-dt_real / 0.08);
        cam.distance = std::exp(std::log(cam.distance) + k * (std::log(zoom_goal_) - std::log(cam.distance)));
        if (std::abs(std::log(zoom_goal_ / cam.distance)) < 1e-6) { cam.distance = zoom_goal_; zoom_goal_ = 0; }
      }
      step_transition_(dt_real);
      refit_framed_(dt_real);
      if (dragging_) glide_.wait(dt_real);
      else glide_.step(cam, dt_real);
      if (dragging_) { /* the orbit waits for the hand */ }
      else if (orbit_hold_ > 0) orbit_hold_ -= dt_real;
      else if (focus_sat >= 0) { /* chase along the satellite's orbital route; no auto-spin around it */ }
      else if (kepler_orbit) {
        if (system_w() == 0.0 && dt_sim != 0.0) {
          orbitcam::advance_orbit_kepler(cam, frame(), current().gm, dt_sim);
        }
      } else if (orbit_turn_seconds > 0) {
        orbitcam::advance_orbit_steady(cam, 2 * M_PI / orbit_turn_seconds, dt_real);
      }
      orbitcam::settle(cam, dragging_ ? 5.0 * dt_real : dt_real);  // a settle still running while the planet is grabbed finishes fast (tau 0.1 s): no lag under the hand
    } else if (mode == Mode::Align) {
      orbitcam::settle(cam, dt_real);
      const orbitcam::Frame f = frame();
      const Vec3 d = orbitcam::direction(f, cam.lon, cam.lat);
      const double rem = std::atan2(norm(cross(d, align_dir)), dot(d, align_dir));
      const double step = std::min(rem, 1.5 * dt_real);
      const bool settled = std::abs(cam.log_off) < 0.01;  // a far camera is still coming in to 3 R
      if (settled && (rem < 1e-9 || step >= rem)) { orbitcam::set_direction(cam, f, align_dir); begin_trip(); }
      else if (rem < 1e-9 || step >= rem) orbitcam::set_direction(cam, f, align_dir);
      else orbitcam::set_direction(cam, f, quat::rotate(quat::from_axis_angle(cross(d, align_dir), step), d));
    } else {
      if (!paused) trip_tau = std::min(plan.prof.total_tau(), trip_tau + dt_real * ship_rate);
      trip_t = plan.prof.coord_time(trip_tau);
      epoch = time::advance(plan.t0, trip_t);
      orbitcam::settle(cam, dt_real);  // runs the settle offsets (no orbital motion)
      if (trip_tau >= plan.prof.total_tau()) { if (via_pending) begin_leg_two(); else arrive(); }
    }
  }

  Vec3 body_position() const {
    kepler::State st;
    if (sat_focus_state(st)) return st.r;
    if (probe_focus_state(st)) return st.r;
    return bodies::position(body, epoch);
  }
  Vec3 to_sun() const { return bodies::position(0, epoch) - body_position(); }  // the Sun is body 0
  double sun_distance() const { return norm(to_sun()); }
  Vec3 sun_direction() const { return current().parent < 0 ? Vec3{1, 0, 0} : normalize(to_sun()); }
  double irradiance_rel() const { return current().parent < 0 ? 1.0 : std::pow(bodies::kAu / sun_distance(), 2); }  // relative to 1 au

  // the body whose texture is wanted: the one you are orbiting, or during a hop the origin until the half-way point and then the destination
  int surface_body() const { return mode == Mode::Trip && trip_t > 0.5 * plan.prof.total_coord_time() ? trip_to : (mode == Mode::Trip ? trip_from : body); }

  Hud hud() const {
    Hud h;
    h.mode = mode;
    h.phase = mode == Mode::Orbit ? "orbit" : mode == Mode::Align ? "aligning" : "";
    if (mode != Mode::Trip) return h;
    const trip::Pose p = trip::pose_at(plan, trip_tau);
    switch (trip::phase_at(plan, trip_tau)) {
      case trip::Phase::Accelerate: h.phase = "accelerating"; break;
      case trip::Phase::Cruise: h.phase = "cruise"; break;
      case trip::Phase::Decelerate: h.phase = "decelerating"; break;
      default: h.phase = "arriving"; break;
    }
    h.coord_elapsed = trip_t; h.coord_total = plan.prof.total_coord_time();
    h.ship_elapsed = p.tau; h.ship_total = plan.prof.total_tau();
    rel::Motion m{plan.dir, p.eta};
    h.beta = p.beta; h.gamma = p.gamma; h.one_minus_beta = m.one_minus_beta(); h.doppler_forward = 1.0 / (p.gamma * h.one_minus_beta);
    h.dist_to_dest = norm(bodies::position(trip_to, epoch) - p.pos);
    h.dest_light_age = lighttime::retarded([&](const time::Epoch& e) { return bodies::position(trip_to, e); }, epoch, p.pos).tau;
    h.origin_light_age = lighttime::retarded([&](const time::Epoch& e) { return bodies::position(trip_from, e); }, epoch, p.pos).tau;
    h.real_remaining = (plan.prof.total_tau() - trip_tau) / std::max(ship_rate, 1e-9);
    h.plain_light_time = plan.distance / trip::kC;
    return h;
  }

  // ---- exposure ----------------------------------------------------------------------------------------------------------------------------
  // What a camera metering the body in focus would do: scale reflected light so that body reads kMeterTarget (albedo x sunlight at 1 au = 1). The Sun and bodies
  // without an albedo give 1: they are not metered, and the Sun's own disc is never scaled in the shader anyway.
  double focus_gain(int i) const {
    const bodies::Body& b = bodies::catalogue()[size_t(i)];
    if (b.parent < 0 || b.albedo <= 0) return 1.0;
    const double irr = std::pow(bodies::kAu / norm(bodies::position(0, epoch) - bodies::position(i, epoch)), 2);
    return kMeterTarget / std::max(1e-9, b.albedo * irr);
  }
  // What is metered in orbit: a probe in focus by its own sunlight (it may be far from every body, and its model is what fills the view), else the body
  double meter_gain_() const {
    kepler::State st;
    if (probe_focus_state(st)) return kMeterTarget / std::max(1e-12, kCraftMeterAlbedo * std::pow(bodies::kAu / norm(bodies::position(0, epoch) - st.r), 2));
    return focus_gain(body);
  }
  // The per-frame object gain: 2^stops x (auto ? metered gain : 1). During a hop the metered gain blends in log from the origin's to the destination's
  // with the hop's progress; zooming out to the system view it blends in log to 1 (the Sun-focused view is not metered on a planet).
  double object_gain() const {
    double g = 1.0;
    if (auto_exposure) {
      if (mode == Mode::Trip) {
        const double total = plan.prof.total_coord_time(), leg = total > 0 ? std::clamp(trip_t / total, 0.0, 1.0) : 1.0;
        // a detoured hop has two legs, each with its own plan and clock: they cover the blend's first and second half, so it is monotonic and continuous at the waypoint
        const double w = via_pending ? 0.5 * leg : via_leg2 ? 0.5 + 0.5 * leg : leg;
        g = std::exp((1 - w) * std::log(focus_gain(trip_from)) + w * std::log(focus_gain(trip_to)));
      } else {
        g = std::exp((1 - system_w()) * std::log(meter_gain_()));
      }
    }
    return std::exp2(exposure_stops) * g;
  }

  // ---- what the shader gets -----------------------------------------------------------------------------------------------------------------
  Scene scene(int w, int h) const {
    const Observer ob = observer();
    const auto& cat = bodies::catalogue();
    rel::Motion m{ob.bhat, ob.eta};
    Scene s;
    gfx::SceneParams& p = s.params;
    auto put = [](float* d, Vec3 x, double wv = 0) { d[0] = float(x.x); d[1] = float(x.y); d[2] = float(x.z); d[3] = float(wv); };
    for (auto& r : p.rings) r.pole[3] = -1.0f;
    p.extra[0] = eclipses ? 1.0f : 0.0f;
    p.extra[1] = float(night_gain);
    p.extra[2] = float(cloud_strength);
    p.extra[3] = 1.0f;  // Sun limb darkening
    put(p.fwd, ob.basis.fwd);
    put(p.right, ob.basis.right);
    put(p.up, ob.basis.up);
    p.view[0] = float(std::tan(0.5 * fov_deg * M_PI / 180));
    p.view[1] = float(w);
    p.view[2] = float(h);
    p.skyp[0] = float(sky_gain);
    p.skyp[1] = float(sky_texel_angle);
    p.skyp[2] = float((aberration ? 1 : 0) | (doppler ? 2 : 0));
    put(p.motion, ob.bhat, ob.eta);
    p.motion2[0] = float(m.gamma()); p.motion2[1] = float(m.one_minus_beta()); p.motion2[2] = float(m.beta()); p.motion2[3] = float(cat.size());

    const int focus = surface_body();
    int drawn = 0;
    for (size_t i = 0; i < cat.size(); ++i) {
      const bodies::Body& b = cat[i];
      auto pos_of = [&](const time::Epoch& e) { return bodies::position(int(i), e); };
      Vec3 pb;
      time::Epoch tb = epoch;
      if (light_time) {
        const auto r = lighttime::retarded(pos_of, epoch, ob.pos);
        pb = r.pos;
        tb = time::advance(epoch, -r.tau);
      } else {
        pb = pos_of(epoch);
      }
      const Vec3 d = pb - ob.pos;
      const double dist = norm(d);
      const Vec3 c = (1.0 / dist) * d;
      // sunlight at the body: the Sun as it was when the light that now leaves the body set out
      Vec3 sdir{1, 0, 0};
      double irr = 1.0;
      if (b.parent >= 0) {
        const auto rs = light_time ? lighttime::retarded([&](const time::Epoch& e) { return bodies::position(0, e); }, tb, pb) : lighttime::Retarded{0, bodies::position(0, tb), 0};
        const Vec3 ds = rs.pos - pb;
        sdir = (1.0 / norm(ds)) * ds;
        irr = std::pow(bodies::kAu / norm(ds), 2);
      }
      const Vec3 cobs = aberration ? rel::to_observer(c, m) : c;
      const double Db = aberration ? rel::doppler_obs(cobs, m) : 1.0;  // geometric: how much solid angle shrinks (D^-2); the colour factor is computed in the shader
      gfx::BodyParams& bp = p.bodies[i];
      put(bp.dir, c, dist);
      const Vec3 tri = bodies::triaxial_radii(int(i));  // (0, 0, 0) for a sphere
      {  // can this body (disc, atmosphere shell, rings, or its point-source Gaussian) touch the screen? The test is a cone about the view axis, conservative
        double r_ext = std::max({b.radius, tri.x, tri.y, tri.z});
        if (atmospheres) { const atmosphere::Params ap = atmosphere::for_body(b.name); if (ap.present) r_ext += ap.top; }
        if (show_rings && (b.name == "saturn" || b.name == "uranus" || b.name == "neptune"))
          r_ext = std::max(r_ext, 1e3 * rings::kSystems[b.name == "saturn" ? rings::kSaturn : b.name == "uranus" ? rings::kUranus : rings::kNeptune].outer_km);
        bool keep = !cull_bodies || r_ext >= dist;
        if (!keep) {
          const double ang = std::asin(r_ext / dist);
          if (ang > 0.05) keep = true;  // a large disc: the aberration map is no longer a plain scaling of its radius, keep it
          else {
            const Vec3 co = aberration ? rel::to_observer(c, m) : c;
            const double Dg = aberration ? rel::doppler_obs(co, m) : 1.0;
            const double tan_half = std::tan(0.5 * fov_deg * M_PI / 180), aspect = double(w) / double(h);
            const double half_diag = std::atan(tan_half * std::sqrt(1.0 + aspect * aspect));
            const double px = 2.0 * tan_half / double(h);                 // one pixel at the centre (rad); larger than at the edges
            const double ext = 1.5 * ang / std::max(Dg, 1e-6) + 4.0 * px;  // the observed radius with room to spare, and the 5-sigma (3 px) point
            const double off_axis = std::acos(std::clamp(dot(co, ob.basis.fwd), -1.0, 1.0));
            keep = off_axis <= half_diag + ext;
          }
        }
        if (keep && shown(int(i))) { p.vis[drawn / 4][drawn % 4] = int32_t(i); ++drawn; }
      }
      bp.phys[0] = float(b.radius);
      bp.phys[1] = float(b.albedo);
      const bool expose_sun = auto_exposure && (int(i) == focus || (focus_probe >= 0 && probes::catalogue()[size_t(focus_probe)].key == "parker"));
      const double sun_emit = expose_sun ? 0.8 * std::pow(2.0, exposure_stops) : kSunRadiance;
      bp.phys[2] = b.emissive ? float(sun_emit) : 0.0f;
      bp.phys[3] = float(kSunTemperature);
      put(bp.sun, sdir, irr);
      put(bp.obs, cobs, Db);
      bp.geo[0] = float(std::asin(std::min(1.0, b.radius / dist)) / std::max(Db, 1e-6));
      bp.geo[1] = 1.0f;
      // bodies that can shadow this one, at the emission time of the light we see: its parent, its moons, and the other moons of its planet. Only
      // those whose umbra or penumbra can reach it: on its sunward side, closer to the line through it towards the Sun than the two radii plus the
      // penumbra's growth over the gap. Saturn has seven moons and the shader takes six: the nearest to the shadow line come first.
      {
        struct Occ { double score; Vec3 rel; double r; };
        std::array<Occ, bodies::kCount> occ{};
        size_t no = 0;
        const Vec3 pi = bodies::position(int(i), tb);
        const double alpha_sun = cat[0].radius * std::sqrt(irr) / bodies::kAu;  // angular radius of the Sun seen from the body (irr = (1 au / d)^2)
        for (size_t j = 0; j < cat.size(); ++j) {
          if (j == i) continue;
          const bool related = cat[j].parent == int(i) || b.parent == int(j) || (b.parent > 0 && cat[j].parent == b.parent);
          if (!related || cat[j].parent < 0 || !shown(int(j))) continue;
          const Vec3 rel = bodies::position(int(j), tb) - pi;
          const double along = dot(rel, sdir), reach = b.radius + cat[j].radius + (std::max(along, 0.0) + b.radius) * alpha_sun;
          if (along <= -(b.radius + cat[j].radius)) continue;  // behind it, seen from the Sun
          const double lateral = norm(rel - along * sdir);
          if (lateral >= reach) continue;
          occ[no++] = {lateral / reach, rel, cat[j].radius};
        }
        std::sort(occ.begin(), occ.begin() + long(no), [](const Occ& a, const Occ& c) { return a.score < c.score; });
        int n = 0;
        for (; n < gfx::kMaxOccluders && size_t(n) < no; ++n) put(bp.occ[n], occ[size_t(n)].rel, occ[size_t(n)].r);
        for (; n < gfx::kMaxOccluders; ++n) put(bp.occ[n], {0, 0, 0}, 0.0);
      }
      if (tri.x > 0) {  // v3 triaxial moons (Phobos, Deimos): the shader intersects the ellipsoid in the body frame
        const int oi = orient::find(b.name);
        if (oi >= 0) {
          const orient::Mat3 b2i = orient::body_to_icrf(oi, tb);  // rows ICRF -> body, as for a textured context body
          auto row = [](float* dd, double x, double y, double z) { dd[0] = float(x); dd[1] = float(y); dd[2] = float(z); dd[3] = 0; };
          row(bp.rot[0], b2i.r0.x, b2i.r1.x, b2i.r2.x);
          row(bp.rot[1], b2i.r0.y, b2i.r1.y, b2i.r2.y);
          row(bp.rot[2], b2i.r0.z, b2i.r1.z, b2i.r2.z);
          bp.shape[0] = float(tri.x / b.radius); bp.shape[1] = float(tri.y / b.radius); bp.shape[2] = float(tri.z / b.radius); bp.shape[3] = 1.0f;
        }
      }
      if (atmospheres) {
        const atmosphere::Params ap = atmosphere::for_body(b.name);
        if (ap.present) {
          bp.atm0[0] = float(ap.H_rayleigh); bp.atm0[1] = float(ap.H_mie); bp.atm0[2] = float(ap.top); bp.atm0[3] = float(ap.g);
          put(bp.atm1, ap.beta_rayleigh); put(bp.atm2, ap.beta_mie); put(bp.atm3, ap.beta_abs);
          put(bp.atm4, ap.beta_ozone, 1 + atmosphere::lut_layer(b.name));  // 0 (no LUT layer) = not drawn
        }
      }
      if (show_rings && (b.name == "saturn" || b.name == "uranus" || b.name == "neptune")) {
        const int ring_id = b.name == "saturn" ? rings::kSaturn : b.name == "uranus" ? rings::kUranus : rings::kNeptune;
        const int oi = orient::find(b.name);
        const orient::Mat3 b2i = orient::body_to_icrf(oi, tb);
        gfx::RingParams& rp = p.rings[ring_id];
        rp.pole[0] = float(b2i.r0.z); rp.pole[1] = float(b2i.r1.z); rp.pole[2] = float(b2i.r2.z); rp.pole[3] = float(i);
        rp.misc[0] = float(ring_id); rp.misc[1] = float(rings::kSystems[ring_id].omega);
        rp.misc[2] = float(rings::kSystems[ring_id].inner_km); rp.misc[3] = float(rings::kSystems[ring_id].outer_km);
      }
      if (int(i) == focus && surf_texel_angle > 0) {
        const int oi = orient::find(b.name);
        if (oi >= 0) {
          const orient::Mat3 b2i = orient::body_to_icrf(oi, tb);  // body -> ICRF; the shader wants the transpose (ICRF -> body) rows
          auto row = [](float* dd, double x, double y, double z) { dd[0] = float(x); dd[1] = float(y); dd[2] = float(z); dd[3] = 0; };
          row(p.rot0, b2i.r0.x, b2i.r1.x, b2i.r2.x);
          row(p.rot1, b2i.r0.y, b2i.r1.y, b2i.r2.y);
          row(p.rot2, b2i.r0.z, b2i.r1.z, b2i.r2.z);
          p.surf[0] = float(surf_texel_angle);
          p.surf[1] = float(focus);
          p.surf[2] = float(surf_luma);
          p.surf[3] = float((surf_tiled ? 1 : 0) | (night_tiled ? 2 : 0));
        }
      } else if (i < ctx_tex.size() && ctx_tex[i].texel_angle > 0) {
        const int oi = orient::find(b.name);
        if (oi >= 0) {
          const orient::Mat3 b2i = orient::body_to_icrf(oi, tb);
          auto row = [](float* dd, double x, double y, double z) { dd[0] = float(x); dd[1] = float(y); dd[2] = float(z); dd[3] = 0; };
          row(bp.rot[0], b2i.r0.x, b2i.r1.x, b2i.r2.x);
          row(bp.rot[1], b2i.r0.y, b2i.r1.y, b2i.r2.y);
          row(bp.rot[2], b2i.r0.z, b2i.r1.z, b2i.r2.z);
          bp.tex[0] = float(ctx_tex[i].texel_angle); bp.tex[1] = float(ctx_tex[i].luma); bp.tex[2] = float(i);
          bp.tex[3] = (b.name == "earth" && (earth_cloud_strength > 0 || earth_night_gain > 0)) ? 1.0f : 0.0f;
        }
      }
    }
    p.cull[0] = 1.0f;
    p.motion2[3] = float(drawn);
    s.drawn = drawn;
    p.gain[0] = float(object_gain());  // the tone-map exposure stays 1: only the objects are metered, never the sky
    p.gain[1] = float(earth_night_gain);
    p.gain[2] = float(earth_cloud_strength);
    p.gain[3] = float(bodies::find("earth"));
    fill_craft_(p, ob, h);
    return s;
  }

 private:
  // The spacecraft models of this frame (v3 block 6): the craft in focus first, then others whose model is resolved, at most gfx::kMaxCraft. Each is
  // placed where it was when the light now reaching the camera left it, turned by its attitude rule, lit by the Sun (times the visible part of the Sun's
  // disc, from every body) and by the planet that lights it most. Not in a what-if run (as the markers), and not the satellite being ridden.
  void fill_craft_(gfx::SceneParams& p, const Observer& ob, int h) const {
    if (whatif() || !show_probes) return;
    auto put = [](float* d, Vec3 x, double wv = 0) { d[0] = float(x.x); d[1] = float(x.y); d[2] = float(x.z); d[3] = float(wv); };
    const double px = 2.0 * std::tan(0.5 * fov_deg * M_PI / 180) / double(h);
    struct Cand { std::string_view key; const craft::Model* m; Vec3 pos, vel; double ang; bool focus; };
    std::vector<Cand> cands;
    auto consider = [&](std::string_view key, bool focus, const auto& state_at) {
      const craft::Model* m = craft::model(key);
      kepler::State st;
      if (!m || !state_at(epoch, st)) return;
      for (int it = 0; light_time && it < 3; ++it) {  // crafts move at < 1e-3 c: a few fixed-point steps are exact to millimetres
        kepler::State s2;
        if (!state_at(time::advance(epoch, -norm(st.r - ob.pos) / trip::kC), s2)) break;
        st = s2;
      }
      const double d = norm(st.r - ob.pos);  // may be inside the bounding sphere (Voyager's close-up is within its boom's reach): rays from inside a part miss it
      const double ang = m->bound / std::max(d, 1e-3);
      if (ang < kCraftMinPx * px) return;
      cands.push_back({key, m, st.r, st.v, ang, focus});
    };
    if (const satellites::Satellites* sats = satellites::active())
      for (int k = 0; k < int(satellites::catalogue().size()); ++k) {
        if (riding() && k == focus_sat) continue;
        consider(satellites::catalogue()[size_t(k)].key, k == focus_sat, [&](const time::Epoch& e, kepler::State& s) { return sats->state_barycentric(k, e, s); });
      }
    if (const probes::Probes* pr = probes::active())
      for (int k = 0; k < int(probes::catalogue().size()); ++k)
        consider(probes::catalogue()[size_t(k)].key, k == focus_probe, [&](const time::Epoch& e, kepler::State& s) { return pr->state(k, e, s); });
    std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.focus != b.focus ? a.focus : a.ang > b.ang; });
    const auto& cat = bodies::catalogue();
    const int earth = bodies::find("earth");
    int used = 0, nc = 0;
    for (const Cand& c : cands) {
      if (nc >= gfx::kMaxCraft || used + int(c.m->parts.size()) > gfx::kMaxParts) continue;
      const Vec3 sunp = bodies::position(0, epoch), to_s = sunp - c.pos;
      const double ds = norm(to_s);
      const Vec3 s = (1.0 / ds) * to_s;
      double vis = 1.0;
      if (eclipses)
        for (size_t j = 1; j < cat.size(); ++j)
          if (shown(int(j))) vis = std::min(vis, eclipse::sun_visibility({0, 0, 0}, s, cat[0].radius / ds, bodies::position(int(j), epoch) - c.pos, cat[j].radius));
      // the planet that lights it most: largest (mean disc radiance x the share of the sky it fills)
      double best = 0, shine_rad = 0, shine_sr = 0;
      Vec3 shine_dir{1, 0, 0};
      for (size_t j = 1; j < cat.size(); ++j) {
        if (!shown(int(j)) || cat[j].albedo <= 0 || cat[j].emissive) continue;
        const Vec3 pj = bodies::position(int(j), epoch), rel = pj - c.pos, sj = sunp - pj;
        const double dj = norm(rel), sr = std::min(1.0, cat[j].radius / dj);
        const double rad = craft::lambert_disc_radiance(cat[j].albedo, std::pow(bodies::kAu / norm(sj), 2), dot(normalize(sj), (-1.0 / dj) * rel));
        if (rad * sr * sr > best) { best = rad * sr * sr; shine_rad = rad; shine_sr = sr; shine_dir = (1.0 / dj) * rel; }
      }
      craft::Context ctx;
      ctx.r = c.pos; ctx.v = c.vel; ctx.sun = sunp;
      if (earth >= 0) { const kepler::State es = bodies::state(earth, epoch); ctx.earth = es.r; ctx.earth_v = es.v; }
      const craft::Axes att = craft::attitude(c.key, ctx);
      const std::vector<craft::Part> parts = craft::pose(*c.m, att.to_body(s));
      gfx::CraftParams& cp = p.craft.craft[nc];
      const Vec3 rel = c.pos - ob.pos;
      put(cp.pos, rel, c.m->bound);
      put(cp.sun, s, std::pow(bodies::kAu / ds, 2) * vis);
      put(cp.shine, shine_dir, shine_rad);
      cp.misc[0] = float(shine_sr); cp.misc[1] = float(used); cp.misc[2] = float(parts.size()); cp.misc[3] = float(kSunTemperature);
      cp.flags[0] = 0; cp.flags[1] = 1;
      for (const craft::Part& q : parts) {
        gfx::PartParams& pp = p.craft.parts[used++];
        put(pp.c, rel + att.to_icrf(q.centre), double(int(q.kind)));
        put(pp.ex, att.to_icrf(q.ex), q.half.x);
        put(pp.ey, att.to_icrf(q.ey), q.half.y);
        put(pp.ez, att.to_icrf(q.ez), q.half.z);
        const craft::Material& mm = craft::materials()[size_t(q.mat)];
        put(pp.mat, mm.albedo, q.sides);
        put(pp.spec, mm.spec, mm.shininess);
      }
      ++nc;
    }
  }
  struct Baseline { time::Epoch epoch; double rate = 1; bool paused = false; int body = 0; views::View view = views::View::Planet; std::vector<double> masses; };
  Baseline base_;
  int cooldown_ = 0;
  double cost_ema_ = 0;
  std::shared_ptr<nbody::Run> run_;
  // ---- views: the transition ----------------------------------------------------------------------------------------------------------------
  bool tr_active_ = false;
  double tr_from_ = 0, tr_to_ = 0, tr_t_ = 0;  // m, m, s
  int hop_dest_ = -1;                          // a hop waiting for the transition to finish
  double view_aspect_ = 16.0 / 9;
  // What cancels a pending hop (and the zoom-in it waits for): any user action that moves the camera or the focus (begin_drag, wheel, select, a new\n  // distance, another view request, another start_hop) and abort_hop. Nothing else does: time, pause and the camera orbit run on while it comes in.
  void cancel_transition() { tr_active_ = false; hop_dest_ = -1; }
  // The Moons and system views are fitted for the camera latitude of the moment go_to was called; dragging to another latitude changes the extent of the
  // orbits on the screen (pole-on is the widest vertically). Until the wheel, a new selection or a hop takes the distance over, the fit follows the latitude
  // (and the window shape, the bars and the field of view): the distance eases to the refit over about a quarter of a second.
  struct FramedKey { bool on = false; views::View v = views::View::Moons; int body = -1; double lat = 0, aspect = 0, inset = 0, fov = 0; };
  FramedKey framed_;
  void refit_framed_(double dt) {
    if (!framed_.on) return;
    if (framed_.body != body) { framed_.on = false; return; }
    if (zoom_goal_ > 0) { framed_.on = false; return; }  // the wheel has the distance now
    if (tr_active_) return;                              // a view change in progress aims at its own target
    const double aspect = view_aspect_;
    const bool moved = std::abs(cam.lat - framed_.lat) > 1e-9 || aspect != framed_.aspect || ui_inset != framed_.inset || fov_deg != framed_.fov;
    if (!moved && !framed_refit_) return;
    const double target = view_distance(framed_.v, aspect, cam.lat);
    framed_refit_ = true;
    const double k = 1.0 - std::exp(-dt / 0.25);
    cam.distance = std::exp(std::log(cam.distance) + k * (std::log(target) - std::log(cam.distance)));
    if (std::abs(std::log(target / cam.distance)) < 1e-6) { cam.distance = target; framed_refit_ = false; }
    framed_.lat = cam.lat; framed_.aspect = aspect; framed_.inset = ui_inset; framed_.fov = fov_deg;
  }
  bool framed_refit_ = false;
  std::vector<int> moons_of_(int planet) const {
    std::vector<int> m;
    const auto& cat = bodies::catalogue();
    if (planet > 0) for (int i = 0; i < int(cat.size()); ++i) if (cat[size_t(i)].parent == planet && shown(i)) m.push_back(i);
    return m;
  }
  void ease_to_(double target, bool instant) {
    target = std::clamp(target, min_distance(), max_distance());
    if (instant) { cam.distance = target; cam.log_off = 0; cam.q_off = quat::Q{}; tr_active_ = false; return; }
    tr_from_ = cam.distance; tr_to_ = target; tr_t_ = 0;
    tr_active_ = std::abs(std::log(tr_to_ / tr_from_)) > 1e-12;
    if (!tr_active_ && hop_dest_ >= 0) { const int d = hop_dest_; hop_dest_ = -1; begin_align_(d); }
  }
  void step_transition_(double dt) {
    if (!tr_active_) return;
    tr_t_ += dt;
    const double u = std::min(1.0, tr_t_ / views::kTransitionSeconds);
    cam.distance = u >= 1.0 ? tr_to_ : views::eased_distance(tr_from_, tr_to_, u);
    if (u < 1.0) return;
    tr_active_ = false;
    if (hop_dest_ >= 0) { const int d = hop_dest_; hop_dest_ = -1; begin_align_(d); }
  }
  bool dragging_ = false;
  orbitcam::Glide glide_;
  double orbit_hold_ = 0;   // s left of the pause of the orbit after a drag
  double zoom_goal_ = 0;    // m, the wheel's target distance (0 = none)
  double last_dt_ = 1.0 / 60.0;
  void begin_trip() {
    const double R_dest = bodies::catalogue()[size_t(trip_to)].radius;
    const orbitcam::Frame f = frame();
    const double d_radii = distance_radii();
    // the departure distance in radii, but never so far out that the arrival view would be the system view
    arrival_radius = d_radii * R_dest;
    if (trip_to != 0) arrival_radius = std::min(arrival_radius, 0.09 * norm(bodies::position(trip_to, epoch) - bodies::position(0, epoch)));
    arrival_radius = std::max(arrival_radius, orbitcam::kMinRadii * R_dest);
    const Vec3 start = camera_position();
    auto target = [&](const time::Epoch& e) { return bodies::position(trip_to, e); };
    // arrival point: on the sphere around the destination, where the straight track meets it, facing the origin
    const double T_est = norm(target(epoch) - start) / (trip::kC * hop_beta);  // rest-frame duration, to first order
    const Vec3 tc = target(time::advance(epoch, T_est)), back = normalize(start - tc);
    const Vec3 offset = arrival_radius * back;
    const bool clears = trip::segment_clears_sphere(start, tc + offset, tc, 1.02 * R_dest);
    plan = trip::make_plan(epoch, start, target, offset, hop_beta);
    trip_tau = 0; trip_t = 0;
    hop_look0 = normalize(bodies::position(trip_from, epoch) - start);
    hop_up0 = orbitcam::north(f, cam.lon, cam.lat);
    hop_up0 = normalize(hop_up0 - dot(hop_up0, hop_look0) * hop_look0);
    hop_axis = orbitcam::swing_axis(hop_look0, plan.dir, hop_up0);
    ship_rate = plan.ok ? std::max(1.0, plan.prof.total_tau() / std::max(1.0, hop_seconds)) : 1.0;
    mode = Mode::Trip;
    if (!plan.ok) { mode = Mode::Orbit; warning = "cannot plan this hop"; return; }
    if (!clears) warning = "no arrival point clears the destination: the track grazes it";
    arrival_offset = offset;
    // does the straight track pass through (or close to) anything else? then detour through a waypoint beside it
    int blk = -1;
    Vec3 where{0, 0, 0}, bpos{0, 0, 0};
    if (find_blocker(blk, where, bpos)) {
      const auto& cat = bodies::catalogue();
      const double keep = keep_out(blk);
      Vec3 u = where - bpos;
      if (norm(u) < 1e-3 * keep) u = cross(plan.dir, Vec3{0, 0, 1});
      via_point = bpos + (2.0 * keep / norm(u)) * u;
      const Vec3 w = via_point;
      plan = trip::make_plan(epoch, start, [w](const time::Epoch&) { return w; }, Vec3{0, 0, 0}, hop_beta);
      via_pending = plan.ok;
      warning = std::string("the straight track runs through ") + std::string(cat[size_t(blk)].name) + ": detour via a waypoint beside it";
      ship_rate = plan.ok ? std::max(1.0, plan.prof.total_tau() / std::max(1.0, hop_seconds * 0.5)) : 1.0;
      if (!plan.ok) { mode = Mode::Orbit; warning = "cannot plan the detour"; }
    }
  }

  double keep_out(int i) const { const auto& c = bodies::catalogue()[size_t(i)]; return (c.parent < 0 ? 10.0 : 3.0) * c.radius; }

  // the body (not the origin or the destination) that the current plan's track comes closest to inside its keep-out radius
  bool find_blocker(int& idx, Vec3& track_point, Vec3& body_point) const {
    const auto& cat = bodies::catalogue();
    double worst = 0;
    bool found = false;
    for (int i = 0; i < int(cat.size()); ++i) {
      if (i == trip_from || i == trip_to || !shown(i)) continue;
      const double keep = keep_out(i);
      for (int k = 0; k <= 800; ++k) {
        const trip::Pose px = trip::pose_at(plan, plan.prof.total_tau() * k / 800.0);
        const Vec3 bp = bodies::position(i, time::advance(plan.t0, px.t));
        const double margin = norm(bp - px.pos) - keep;
        if (margin < worst) { worst = margin; idx = i; track_point = px.pos; body_point = bp; found = true; }
      }
    }
    return found;
  }

  void begin_leg_two() {
    via_pending = false;
    via_leg2 = true;
    const Vec3 start = trip::pose_at(plan, plan.prof.total_tau()).pos;
    auto target = [&](const time::Epoch& e) { return bodies::position(trip_to, e); };
    plan = trip::make_plan(epoch, start, target, arrival_offset, hop_beta);
    trip_tau = 0; trip_t = 0;
    ship_rate = plan.ok ? std::max(1.0, plan.prof.total_tau() / std::max(1.0, hop_seconds * 0.5)) : 1.0;
    if (!plan.ok) { arrive(); return; }
    int blk = -1;
    Vec3 a, b;
    if (find_blocker(blk, a, b)) warning = std::string("the second leg also passes close to ") + std::string(bodies::catalogue()[size_t(blk)].name);
  }

  void arrive() {
    const Observer ob = observer();
    body = trip_to;
    cam.distance = arrival_radius;
    zoom_goal_ = 0;
    cam.yaw = 0; cam.pitch = 0;
    cam.log_off = 0;
    cam.q_off = quat::Q{};
    const orbitcam::Frame f = frame();
    orbitcam::set_direction(cam, f, arrival_offset);
    const cam::Basis t = orbitcam::target_basis(cam, f);
    const Vec3 e0[3] = {t.fwd, t.right, t.up}, e1[3] = {ob.basis.fwd, ob.basis.right, ob.basis.up};
    cam.q_off = quat::from_bases(e0, e1);  // the view eases from the cruise orientation to "looking at the planet"
    glide_.stop();
    mode = Mode::Orbit;
  }
};

inline std::string Session::merge_notice_(size_t from) const {
  const std::vector<nbody::Merge> m = whatif_merges();
  const auto& cat = bodies::catalogue();
  auto name = [&](int i) { std::string s = display_name(cat[size_t(i)].name); return (s == "Moon" || s == "Sun") ? "the " + s : s; };
  std::string out;
  for (size_t k = from; k < m.size();) {  // consecutive merges into the same body in one sentence: "Phobos and Deimos fell into Mars"
    size_t e = k + 1;
    while (e < m.size() && m[e].into == m[k].into) ++e;
    std::string who;
    for (size_t q = k; q < e; ++q) who += (q == k ? "" : (q + 1 == e ? " and " : ", ")) + name(m[q].body);
    who[0] = char(std::toupper(static_cast<unsigned char>(who[0])));
    out += (out.empty() ? "" : " ") + who + " fell into " + name(m[k].into) + ".";
    k = e;
  }
  return out + " With point masses " + (m.size() - from > 1 ? "they" : "it") + " would have passed through and been flung out, so the simulation merges them.";
}

// "YYYY-MM-DD" or "YYYY-MM-DD HH:MM[:SS]" (also with a 'T'); false if it does not parse
inline std::string Session::whatif_sentence() const {
  int idx; double m;
  if (!whatif_biggest(idx, m) || m < 1000.0) return "Nothing has moved yet: let time run with the time buttons below.";
  std::string who = display_name(bodies::catalogue()[size_t(idx)].name);
  if (who == "Moon" || who == "Sun") who = "The " + who;  // the only names that take an article
  std::string s = who + " is " + distance_text_m(m) + " from where it would really be";
  if (exp_host > 0) s += " around " + display_name(bodies::catalogue()[size_t(exp_host)].name);
  return s + ".";
}

// the system clock as an epoch (UTC; the ephemeris' TDB differs by about a minute, which no one will see)
inline time::Epoch current_utc_epoch() {
  const std::time_t now = std::time(nullptr);
  std::tm tm{};
  gmtime_r(&now, &tm);
  return time::from_calendar(tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
}

inline bool parse_date(const std::string& s, time::Epoch& out) {
  int y, mo, d, h = 0, mi = 0;
  double sec = 0;
  char sep = ' ';
  int n = std::sscanf(s.c_str(), "%d-%d-%d%c%d:%d:%lf", &y, &mo, &d, &sep, &h, &mi, &sec);
  if (n < 3 || mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || h > 23 || mi < 0 || mi > 59 || sec < 0 || sec >= 61) return false;
  out = time::from_calendar(y, mo, d, h, mi, sec);
  return true;
}

inline std::string format_date(const time::Epoch& e) {
  const auto c = time::to_calendar(e);
  char b[64];
  std::snprintf(b, sizeof b, "%04d-%02d-%02d %02d:%02d:%04.1f", c.year, c.month, c.day, c.hour, c.minute, c.second);
  return b;
}

}  // namespace ohop
