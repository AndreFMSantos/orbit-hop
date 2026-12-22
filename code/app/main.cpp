#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "ephemeris_loader.hpp"
#include "overlay.hpp"
#include "ohop/route.hpp"
#include "gfx/offscreen.hpp"
#include "ohop/png.hpp"
#include "route_player.hpp"
#include "selftest.hpp"
#include "start.hpp"
#include "sky_loader.hpp"
#include "surface_loader.hpp"
#include "view.hpp"
#include "window_app.hpp"

#ifndef OHOP_SHADER_DIR
#define OHOP_SHADER_DIR "shaders"
#endif

using namespace ohop;

static void usage() {
  std::puts(
      "orbit-hop (always in orbit, no roll)\n"
      "  --selftest                      headless GPU checks against CPU oracles (validation layers on)\n"
      "  (no arguments)                  interactive window: left drag = grab the planet, right drag = look around (F = re-centre), wheel = zoom, Space = pause, Esc = quit; [--validate]\n"
      "  --nosky / --sky-gain G          black sky / sky radiance multiplier (default 1)\n"
      "  --watch-shaders                 (window) recompile and reload shaders when their sources change\n"
      "  --mailbox                       present mode MAILBOX (no vsync wait); --window-shot implies it\n"
      "  --window-shot out.png           like the window, but save its contents (UI included) after 10 frames and exit\n"
      "  --selftest-window N             open a window and recreate the swapchain N times with random sizes (validation on)\n"
      "  --shot out.png [--w 1280 --h 720 --validate]\n"
      "                                  render one frame without a window\n"
      "  --bench N                       with --shot: then 60 warm-up and N measured frames, 1/60 s apart (camera orbit and time run), median and p95 of the GPU passes and of\n"
      "                                  the CPU work per frame (scene parameters, overlay); the PNG is the first frame\n"
      "      scene options (also for the window):\n"
      "        --body NAME               sun mercury venus earth moon mars jupiter saturn uranus neptune pluto (default earth)\n"
      "        --date 'YYYY-MM-DD[ HH:MM[:SS]]'   (TDB scale, no leap seconds)  --dist R (camera distance in body radii, default 3)\n"
      "  --ui NAME                       with --window-shot: open that panel first. NAME: advanced, keys (Advanced with the key list open), travel, hint, hop (a trip under way), hop-help (the same with its explanation), pending (a trip waiting for the camera to come in),\n"
      "                                  whatif (the card), whatif-run (Jupiter x100 running), whatif-sun (Sun x0.5 running), whatif-io (Io x100 running, Moons view); NAME,advanced also opens Advanced (e.g. hop,advanced)\n"
      "  --ui-size WxH                   with --window-shot: render at exactly this size (layout checks), --ui-scale S: pretend this monitor content scale\n"
      "  --window-shot is deterministic: the fixed date (like --shot) and physical lighting unless --date / --auto-exposure; only the interactive window starts at today's date\n"
      "                                  with automatic exposure. Esc closes the top-most panel (popup, explanation, date field, Travel / What if card, Advanced), then quits\n"
      "        --event 1..8                 jump to a probe flyby (1 Voyager 1 at Jupiter ... 6 Voyager 2 at Neptune ... 8 New Horizons at Pluto)\n"
      "        --view probes                frame every probe that exists at the date\n"
      "        --view planet|moons|system   frame the camera for a view (3 R / the moons' orbits / Neptune's orbit about the Sun) for the window's aspect\n"
      "        --ride iss|hubble            ride along with the satellite: the astronaut's view, looking ahead along the track (headless: physical exposure)\n"
      "        --craft NAME [--craft-dist F] [--craft-view lit|side|backlit]   a close look at a spacecraft model (iss, hubble, voyager1, voyager2,\n"
      "                                     newhorizons, parker, jwst), F framing radii away (3), from its sunlit side, beside it or with the Sun behind it\n"
      "        --yaw DEG --pitch DEG        free look away from the default view (+yaw left, +pitch up); with --ride, pitch 0 is the local horizontal\n"
      "        --lat DEG --lon DEG       camera position in the body's frame (latitude from its equator towards its north pole, longitude from the ICRF x axis projected on the equator, east positive)\n"
      "        --inc DEG --node DEG --phase DEG   the same position given as a point on a circle (inclination to the ICRF equator, node, phase along it; legacy)\n"
      "        --orbit-turn SECONDS      seconds per turn of the steady camera orbit (default 240, 0 = stopped)    --kepler   fly a real great-circle orbit instead\n"
      "        --hop FROM:TO [--beta 0.9999] [--at 0..1] [--hop-seconds 150]   a relativistic hop; with --shot, --at = fraction of the ship time (0 = start, 1 = arrived)\n"
      "        --route tour.json --video out.mp4   a whole tour (JSON, see routes/)       --split   left half = the same moment without relativity\n"
      "        --video out.mp4 [--fps 30]   with --hop: render the whole hop (2 s of orbit, the hop, 3 s of orbit) through ffmpeg, deterministic stepping, plus out.mp4.csv with the HUD values\n"
      "        --whatif [--mass BODY=FACTOR]   N-body \"what if\" mode from the chosen date (e.g. --mass jupiter=100)\n"
      "        --no-atmosphere / --no-rings / --no-eclipses   switch those off      --bloom 0..1 (aesthetic glare)      --hdr10 (with --video: 10-bit PQ BT.2020 HEVC; in the window: HDR10 output when the display offers it, --hdr-peak NITS its peak, default 1000)\n"
      "        --no-aberration / --no-doppler / --no-lighttime   switch one effect off (for comparison)\n"
      "        --over LAT,LON            park the camera above a surface point (body-fixed, east positive) at the chosen date\n"
      "        --no-textures             flat albedo instead of the surface texture\n"
"        --earth-quality 8k|16k|24k   Earth maps: 8K images, 16K day map, or 24K day + 43K night tiles (default; about 6.5 GB of GPU memory with mipmaps)\n"
      "        --no-ephemeris            mean-element orbits (P2) instead of the baked JPL Horizons ephemeris\n"
      "        --fov DEG (min 0.1)  --stops S (object brightness, 2^S: reflected light, rings, atmospheres; never the Sun or the sky)\n"
      "        --auto-exposure   meter the body in focus (aesthetic); on by default in the window, headless stays physical\n"
      "  --legacy-view [--dist R --az DEG --el DEG --unlit --exposure E]   P1 single-sphere view (the P1 tests use it)");
}

// tiny software overlay for videos (the window uses ImGui): lines and circles into an RGB buffer
static void put_px(std::vector<uint8_t>& rgb, int w, int h, int x, int y, const uint8_t c[3], float a) {
  if (x < 0 || y < 0 || x >= w || y >= h) return;
  uint8_t* p = &rgb[(size_t(y) * w + x) * 3];
  for (int k = 0; k < 3; ++k) p[k] = uint8_t(p[k] * (1 - a) + c[k] * a);
}
static void draw_line(std::vector<uint8_t>& rgb, int w, int h, float x0, float y0, float x1, float y1, const uint8_t c[3], float a) {
  const int n = int(std::max(std::abs(x1 - x0), std::abs(y1 - y0))) + 1;
  if (n > 4000) return;
  for (int i = 0; i <= n; ++i) put_px(rgb, w, h, int(x0 + (x1 - x0) * i / n), int(y0 + (y1 - y0) * i / n), c, a);
}
static void draw_overlay(std::vector<uint8_t>& rgb, int w, int h, const Session& s) {
  const Overlay ov = build_overlay(s, w, h, OverlayOptions{});
  for (const OverlayLine& l : ov.lines) {
    const bool moon = (l.rgba & 0xFF) == 0x60;  // the colours chosen in overlay.hpp: moon orbits are light blue (ABGR 0x..FFB060)
    const uint8_t c[3] = {uint8_t(moon ? 96 : 112), uint8_t(moon ? 176 : 208), uint8_t(moon ? 255 : 112)};
    for (size_t i = 1; i < l.pts.size(); ++i)
      if (l.pts[i - 1].ok && l.pts[i].ok) draw_line(rgb, w, h, l.pts[i - 1].x, l.pts[i - 1].y, l.pts[i].x, l.pts[i].y, c, 0.6f);
  }
  for (const OverlayLine& l : ov.paths) {
    const uint8_t c[3] = {255, 216, 96};
    for (size_t i = 1; i < l.pts.size(); ++i)
      if (l.pts[i - 1].ok && l.pts[i].ok) draw_line(rgb, w, h, l.pts[i - 1].x, l.pts[i - 1].y, l.pts[i].x, l.pts[i].y, c, float(l.rgba >> 24) / 255.0f);
  }
  for (const OverlayProbe& p : ov.probes) {
    if (p.resolved) continue;  // its 3D model is in the image
    const uint8_t c[3] = {255, 216, 96};
    const float r = 7;
    draw_line(rgb, w, h, p.x, p.y - r, p.x + r, p.y, c, 0.9f); draw_line(rgb, w, h, p.x + r, p.y, p.x, p.y + r, c, 0.9f);
    draw_line(rgb, w, h, p.x, p.y + r, p.x - r, p.y, c, 0.9f); draw_line(rgb, w, h, p.x - r, p.y, p.x, p.y - r, c, 0.9f);
  }
  for (const OverlayProbe& p : ov.sats) {
    if (p.resolved) continue;
    const uint8_t c[3] = {112, 224, 255};
    const float r = 7;
    draw_line(rgb, w, h, p.x, p.y - r, p.x + r, p.y, c, 0.9f); draw_line(rgb, w, h, p.x + r, p.y, p.x, p.y + r, c, 0.9f);
    draw_line(rgb, w, h, p.x, p.y + r, p.x - r, p.y, c, 0.9f); draw_line(rgb, w, h, p.x - r, p.y, p.x, p.y - r, c, 0.9f);
  }
  for (const OverlayProbe& p : ov.landmarks) {
    const uint8_t c[3] = {144, 240, 128};
    const float r = 5;
    for (int k = 0; k < 24; ++k) {
      const float a0 = 2 * 3.14159265f * k / 24, a1 = 2 * 3.14159265f * (k + 1) / 24;
      draw_line(rgb, w, h, p.x + r * std::cos(a0), p.y + r * std::sin(a0), p.x + r * std::cos(a1), p.y + r * std::sin(a1), c, 0.9f);
    }
  }
  for (const OverlayLabel& l : ov.labels) {
    if (!l.marker && !l.show_text) continue;
    const bool dest = l.text.rfind("->", 0) == 0;
    const uint8_t c[3] = {255, uint8_t(dest ? 230 : 200), uint8_t(dest ? 120 : 80)};
    const float r = std::max(8.0f, l.radius_px);
    for (int k = 0; k < 72; ++k) {
      const float a0 = 2 * 3.14159265f * k / 72, a1 = 2 * 3.14159265f * (k + 1) / 72;
      draw_line(rgb, w, h, l.x + r * std::cos(a0), l.y + r * std::sin(a0), l.x + r * std::cos(a1), l.y + r * std::sin(a1), c, 0.9f);
    }
  }
}

// Deterministic video of a route: some seconds in orbit, then each hop (played back in its own playback time) followed by some seconds in orbit around
// the destination. With `split`, the left half is the same moment WITHOUT relativity (no light time, aberration or Doppler: "what a game would show").
static int render_route(Session ses, gfx::Offscreen& off, const route::Route& rt, const std::string& path, bool textures, bool split, bool hdr10 = false) {
  const int w = rt.w, h = rt.h, fps = rt.fps;
  // HDR10: 16-bit PQ BT.2020 frames from the tone-map pass -> x265, 10-bit, ST 2084 / BT.2020 signalled (no burned-in HUD: it would need its own HDR text)
  const std::string cmd = hdr10 ? "ffmpeg -y -loglevel error -f rawvideo -pix_fmt rgb48le -s " + std::to_string(w) + "x" + std::to_string(h) + " -r " + std::to_string(fps) +
                                      " -i - -c:v libx265 -preset medium -crf 18 -pix_fmt yuv420p10le -x265-params colorprim=bt2020:transfer=smpte2084:colormatrix=bt2020nc -color_primaries bt2020 -color_trc smpte2084 -colorspace bt2020nc -tag:v hvc1 \"" + path + ".raw.mp4\""
                                : "ffmpeg -y -loglevel error -f rawvideo -pix_fmt rgb24 -s " + std::to_string(w) + "x" + std::to_string(h) + " -r " + std::to_string(fps) +
                                      " -i - -c:v libx264 -preset fast -crf 14 -pix_fmt yuv420p \"" + path + ".raw.mp4\"";
  FILE* pipe = popen(cmd.c_str(), "w");
  if (!pipe) { std::fprintf(stderr, "cannot start ffmpeg\n"); return 1; }
  FILE* csv = std::fopen((path + ".csv").c_str(), "w");
  FILE* ass = std::fopen((path + ".ass").c_str(), "w");
  if (csv) std::fprintf(csv, "frame,epoch_tdb,phase,coord_s,ship_s,beta,gamma,doppler_ahead,dist_to_dest_m,dest_light_age_s,origin_light_age_s\n");
  if (ass) std::fprintf(ass, "[Script Info]\nScriptType: v4.00+\nPlayResX: %d\nPlayResY: %d\n\n[V4+ Styles]\nFormat: Name,Fontname,Fontsize,PrimaryColour,SecondaryColour,OutlineColour,BackColour,Bold,Italic,Underline,StrikeOut,ScaleX,ScaleY,Spacing,Angle,BorderStyle,Outline,Shadow,Alignment,MarginL,MarginR,MarginV,Encoding\nStyle: Hud,DejaVu Sans Mono,%d,&H00FFE6B4,&H000000FF,&H00000000,&H80000000,0,0,0,0,100,100,0,0,1,2,0,7,24,24,20,1\nStyle: Tag,DejaVu Sans Mono,%d,&H00FFFFFF,&H000000FF,&H00000000,&H80000000,0,0,0,0,100,100,0,0,1,2,0,8,24,24,20,1\n\n[Events]\nFormat: Layer,Start,End,Style,Name,MarginL,MarginR,MarginV,Effect,Text\n", w, h, h / 36, h / 30);
  auto ts = [&](double sec) { char b[32]; std::snprintf(b, sizeof b, "0:%02d:%05.2f", int(sec / 60), std::fmod(sec, 60.0)); return std::string(b); };
  if (ass && split) std::fprintf(ass, "Dialogue: 0,%s,%s,Tag,,0,0,0,,classic view (no light time, aberration or Doppler)      |      physics on\n", ts(0).c_str(), ts(3600).c_str());
  ses.orbit_turn_seconds = 40;  // videos run seconds, not minutes: one camera turn in 40 s so the orbit shows
  Session classic = ses;
  const double dt = 1.0 / fps;
  std::vector<uint8_t> rgb(size_t(w) * h * (hdr10 ? 6 : 3)), left, right;
  int surf_body = -1, frame = 0;
  const auto t_start = std::chrono::steady_clock::now();
  auto set_classic = [&] { classic.aberration = classic.doppler = classic.light_time = false; };
  set_classic();
  auto render_one = [&](Session& s, int rw, std::vector<uint8_t>& dst) {
    const Scene sc = s.scene(rw, h);
    const gfx::Shot shot = off.render(sc.params, sc.exposure, rw, h);
    if (hdr10) {
      dst.resize(size_t(rw) * h * 6);
      for (size_t i = 0; i < size_t(rw) * h; ++i) std::memcpy(&dst[6 * i], &shot.ldr16[4 * i], 6);
      return;
    }
    dst.resize(size_t(rw) * h * 3);
    for (size_t i = 0; i < size_t(rw) * h; ++i) std::memcpy(&dst[3 * i], &shot.ldr[4 * i], 3);
  };
  auto one_frame = [&] {
    if (textures && surf_body != ses.surface_body()) {
      surf_body = ses.surface_body();
      apply_textures(bodies::catalogue()[size_t(surf_body)].name, off, ses);
      classic.surf_texel_angle = ses.surf_texel_angle; classic.surf_luma = ses.surf_luma; classic.night_gain = ses.night_gain; classic.cloud_strength = ses.cloud_strength;
    }
    if (textures) { apply_context_textures(off, ses, h, 0); classic.ctx_tex = ses.ctx_tex; }
    if (split && !hdr10) {
      const int hw = w / 2;
      render_one(classic, hw, left);
      render_one(ses, w - hw, right);
      for (int y = 0; y < h; ++y) {
        std::memcpy(&rgb[size_t(y) * w * 3], &left[size_t(y) * hw * 3], size_t(hw) * 3);
        std::memcpy(&rgb[(size_t(y) * w + hw) * 3], &right[size_t(y) * (w - hw) * 3], size_t(w - hw) * 3);
      }
      for (int y = 0; y < h; ++y) for (int k = 0; k < 3; ++k) rgb[(size_t(y) * w + hw) * 3 + size_t(k)] = 255;  // divider
    } else {
      render_one(ses, w, rgb);
    }
    if (!hdr10) draw_overlay(rgb, w, h, ses);
    std::fwrite(rgb.data(), 1, rgb.size(), pipe);
    const Hud hud = ses.hud();
    if (csv) std::fprintf(csv, "%d,%s,%s,%.3f,%.3f,%.9f,%.3f,%.3f,%.1f,%.3f,%.3f\n", frame, format_date(ses.epoch).c_str(), hud.phase, hud.coord_elapsed, hud.ship_elapsed, hud.beta, hud.gamma,
                          hud.doppler_forward, hud.dist_to_dest, hud.dest_light_age, hud.origin_light_age);
    if (ass && frame % std::max(1, fps / 4) == 0) {
      std::fprintf(ass, "Dialogue: 0,%s,%s,Hud,,0,0,0,,%s\\N%s\\Nbeta %.6f  gamma %.1f  Doppler ahead %.1f\\Nrest-frame %.1f s   ship %.1f s\\Nto destination %.3f au   destination seen %.1f s old   origin seen %.1f s old\n",
                   ts(frame / double(fps)).c_str(), ts((frame + std::max(1, fps / 4)) / double(fps)).c_str(), format_date(ses.epoch).c_str(), hud.phase, hud.beta, hud.gamma, hud.doppler_forward, hud.coord_elapsed,
                   hud.ship_elapsed, hud.dist_to_dest / bodies::kAu, hud.dest_light_age, hud.origin_light_age);
    }
    ses.tick(dt);
    classic.tick(dt);
    ++frame;
  };
  const RoutePlay played = play_route(ses, &classic, rt, fps, one_frame);
  if (played.hops_failed || played.hit_limit) std::fprintf(stderr, "route: %d of %zu hops done%s%s\n", played.hops_done, rt.hops.size(), played.hops_failed ? ", some could not start" : "", played.hit_limit ? ", frame limit reached" : "");
  pclose(pipe);
  if (csv) std::fclose(csv);
  if (ass) std::fclose(ass);
  const std::string burn = hdr10 ? "mv -f \"" + path + ".raw.mp4\" \"" + path + "\"" : "ffmpeg -y -loglevel error -i \"" + path + ".raw.mp4\" -vf \"subtitles=" + path + ".ass\" -c:v libx264 -preset medium -crf 17 -pix_fmt yuv420p \"" + path + "\" && rm -f \"" + path + ".raw.mp4\"";
  if (std::system(burn.c_str()) != 0) std::fprintf(stderr, "HUD burn-in failed; the raw video is %s.raw.mp4\n", path.c_str());
  std::printf("%s: %d frames (%.1f s at %d fps) in %.1f s wall time\n", path.c_str(), frame, frame / double(fps),
              fps, std::chrono::duration<double>(std::chrono::steady_clock::now() - t_start).count());
  return 0;
}

int main(int argc, char** argv) {
  std::string shader_dir = std::getenv("OHOP_SHADERS") ? std::getenv("OHOP_SHADERS") : OHOP_SHADER_DIR;
  std::string shot;
  bool selftest = false, validate = false;
  int stress = 0, bench = 0;
  std::string window_shot;
  bool mailbox = false, sky = true, watch = false;
  int w = 1280, h = 720;
  float exposure = 1.0f;
  ViewSettings v;
  Session ses;
  bool legacy = false, no_eph = false, textures = true;
  CameraArgs cam_args;
  std::string hop, video, route_file;
  bool whatif = false, split = false, hdr10 = false, over = false;
  float hdr_peak = 1000;
  double over_lat = 0, over_lon = 0;
  float bloom = 0;
  double at = -1, fps = 30;
  std::string body_name, date_str, view_name, ui_open, ride_name, craft_name, craft_view = "lit";
  double craft_dist = 0;
  double look_yaw = std::nan(""), look_pitch = std::nan("");
  int event_no = 0;
  int force_w = 0, force_h = 0;
  bool dist_given = false;
  double ui_content = 0;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto num = [&](double& d) { if (i + 1 >= argc) { usage(); std::exit(2); } d = std::atof(argv[++i]); };
    double t = 0;
    if (a == "--selftest") selftest = true;
    else if (a == "--shot" && i + 1 < argc) shot = argv[++i];
    else if (a == "--validate") validate = true;
    else if (a == "--bench" && i + 1 < argc) bench = std::max(1, std::atoi(argv[++i]));
    else if (a == "--earth-quality" && i + 1 < argc) {  // the Earth's day/night maps: 8k single images, 16k day map, 24k day tiles + 43k night tiles (default)
      const std::string q = argv[++i];
      if (q == "8k") ses.earth_quality = Session::EarthQuality::Q8K;
      else if (q == "16k") ses.earth_quality = Session::EarthQuality::Q16K;
      else if (q == "24k") ses.earth_quality = Session::EarthQuality::Q24K;
      else { usage(); return 2; }
    }
    else if (a == "--mailbox") mailbox = true;
    else if (a == "--nosky") sky = false;
    else if (a == "--watch-shaders") watch = true;
    else if (a == "--sky-gain") { num(v.sky_gain); ses.sky_gain = v.sky_gain; }
    else if (a == "--window-shot" && i + 1 < argc) window_shot = argv[++i];
    else if (a == "--selftest-window") { num(t); stress = int(t); }
    else if (a == "--unlit") v.unlit = true;
    else if (a == "--w") { num(t); w = int(t); }
    else if (a == "--h") { num(t); h = int(t); }
    else if (a == "--legacy-view") legacy = true;
    else if (a == "--no-ephemeris") no_eph = true;
    else if (a == "--no-textures") textures = false;
    else if (a == "--hop" && i + 1 < argc) hop = argv[++i];
    else if (a == "--video" && i + 1 < argc) video = argv[++i];
    else if (a == "--fps") num(fps);
    else if (a == "--route" && i + 1 < argc) route_file = argv[++i];
    else if (a == "--split") split = true;
    else if (a == "--beta") num(ses.hop_beta);
    else if (a == "--at") num(at);
    else if (a == "--hop-seconds") num(ses.hop_seconds);
    else if (a == "--over" && i + 1 < argc) {  // --over LAT,LON : park the camera (polar orbit) above a point of the body's surface at the chosen date
      if (std::sscanf(argv[++i], "%lf,%lf", &over_lat, &over_lon) != 2) { std::fprintf(stderr, "--over needs LAT,LON in degrees (east positive)\n"); return 2; }
      over = true;
    }
    else if (a == "--no-aberration") ses.aberration = false;
    else if (a == "--no-doppler") ses.doppler = false;
    else if (a == "--no-lighttime") ses.light_time = false;
    else if (a == "--no-eclipses") ses.eclipses = false;
    else if (a == "--whatif") whatif = true;
    else if (a == "--mass" && i + 1 < argc) {  // --mass jupiter=100
      const std::string kv = argv[++i];
      const size_t eq = kv.find('=');
      const int b = eq == std::string::npos ? -1 : bodies::find(kv.substr(0, eq));
      if (b < 0) { std::fprintf(stderr, "--mass needs BODY=FACTOR\n"); return 2; }
      ses.mass_scale[size_t(b)] = std::atof(kv.c_str() + eq + 1);
      whatif = true;
    }
    else if (a == "--no-rings") ses.show_rings = false;
    else if (a == "--no-atmosphere") ses.atmospheres = false;
    else if (a == "--bloom") { num(t); bloom = float(t); }
    else if (a == "--hdr10") hdr10 = true;
    else if (a == "--hdr-peak") { num(t); hdr_peak = float(t); }
    else if (a == "--body" && i + 1 < argc) body_name = argv[++i];
    else if (a == "--date" && i + 1 < argc) date_str = argv[++i];
    else if (a == "--inc") { num(t); cam_args.inc = t * M_PI / 180; cam_args.legacy = true; }
    else if (a == "--node") { num(t); cam_args.node = t * M_PI / 180; cam_args.legacy = true; }
    else if (a == "--phase") { num(t); cam_args.phase = t * M_PI / 180; cam_args.phase_given = true; cam_args.legacy = true; }
    else if (a == "--lat") { num(t); cam_args.lat = std::clamp(t, -90.0, 90.0) * M_PI / 180; cam_args.lat_given = true; }
    else if (a == "--lon") { num(t); cam_args.lon = t * M_PI / 180; cam_args.lon_given = true; }
    else if (a == "--view" && i + 1 < argc) view_name = argv[++i];
    else if (a == "--ride" && i + 1 < argc) ride_name = argv[++i];
    else if (a == "--craft" && i + 1 < argc) craft_name = argv[++i];
    else if (a == "--craft-dist") num(craft_dist);
    else if (a == "--craft-view" && i + 1 < argc) craft_view = argv[++i];
    else if (a == "--yaw") { num(t); look_yaw = t * M_PI / 180; }
    else if (a == "--pitch") { num(t); look_pitch = t * M_PI / 180; }
    else if (a == "--event" && i + 1 < argc) event_no = std::atoi(argv[++i]);
    else if (a == "--ui" && i + 1 < argc) ui_open = argv[++i];
    else if (a == "--ui-size" && i + 1 < argc) { if (std::sscanf(argv[++i], "%dx%d", &force_w, &force_h) != 2 || force_w < 200 || force_h < 200) { std::fprintf(stderr, "--ui-size needs WxH\n"); return 2; } }
    else if (a == "--ui-scale") num(ui_content);
    else if (a == "--orbit-turn") num(ses.orbit_turn_seconds);
    else if (a == "--kepler") ses.kepler_orbit = true;
    else if (a == "--stops") num(ses.exposure_stops);
    else if (a == "--auto-exposure") ses.auto_exposure = true;
    else if (a == "--dist") { num(v.dist); ses.set_distance_radii(v.dist); dist_given = true; }
    else if (a == "--az") num(v.az_deg);
    else if (a == "--el") num(v.el_deg);
    else if (a == "--fov") { num(v.fov_deg); ses.fov_deg = std::max(0.1, v.fov_deg); }
    else if (a == "--exposure") { num(t); exposure = float(t); }
    else { usage(); return a == "--help" ? 0 : 2; }
  }
  if (!body_name.empty()) {
    const int b = bodies::find(body_name);
    if (b < 0) { std::fprintf(stderr, "unknown body '%s'\n", body_name.c_str()); return 2; }
    const double d = ses.distance_radii();
    ses.body = b;
    ses.set_distance_radii(d);
  }
  if (!no_eph) try_load_ephemeris();
  // the window starts at today's date; every headless path, --window-shot included, keeps the fixed one unless --date says otherwise. Before anything that depends on it.
  const bool interactive = shot.empty() && window_shot.empty() && video.empty() && route_file.empty() && hop.empty() && !selftest && stress == 0;
  if (const int rc = apply_start_date(ses, date_str, interactive, current_utc_epoch())) return rc;
  cam_args.over = over; cam_args.over_lat = over_lat; cam_args.over_lon = over_lon;
  if (const int rc = place_camera(ses, cam_args)) return rc;
  if (event_no != 0) {
    if (event_no < 1 || event_no > int(events::all().size())) { std::fprintf(stderr, "--event needs 1..%zu\n", events::all().size()); return 2; }
    ses.set_aspect(double(w) / h);
    if (const std::string why = ses.jump_to(events::all()[size_t(event_no - 1)]); !why.empty()) { std::fprintf(stderr, "--event %d: %s\n", event_no, why.c_str()); return 2; }
  }
  if (view_name == "probes") {
    ses.set_aspect(double(w) / h);
    ses.frame_probes(double(w) / h);
  } else if (!view_name.empty()) {  // after the body, date and camera direction: only the distance changes
    const views::View v = view_name == "planet" ? views::View::Planet : view_name == "moons" ? views::View::Moons : view_name == "system" ? views::View::System : views::View(-1);
    if (int(v) < 0) { std::fprintf(stderr, "--view needs planet, moons or system\n"); return 2; }
    const std::string why = ses.go_to(v, double(w) / h, true);
    if (!why.empty()) { std::fprintf(stderr, "--view %s: %s\n", view_name.c_str(), why.c_str()); return 2; }
  }
  if (!ride_name.empty()) {
    const int k = satellites::find(ride_name);
    if (k < 0) { std::fprintf(stderr, "--ride needs iss or hubble\n"); return 2; }
    ses.start_ride(k);
    if (!ses.riding()) { std::fprintf(stderr, "--ride %s: the satellite has no orbit at this date\n", ride_name.c_str()); return 2; }
  }
  if (!craft_name.empty()) {
    const int k = satellites::find(craft_name);
    int pr = -1;
    for (int j = 0; j < int(probes::catalogue().size()); ++j)
      if (probes::catalogue()[size_t(j)].key == craft_name) pr = j;
    if (k < 0 && pr < 0) { std::fprintf(stderr, "--craft needs iss, hubble, voyager1, voyager2, newhorizons, parker or jwst\n"); return 2; }
    if (craft_view != "lit" && craft_view != "side" && craft_view != "backlit") { std::fprintf(stderr, "--craft-view needs lit, side or backlit\n"); return 2; }
    if (k >= 0) ses.select_sat(k);
    else ses.select_probe(pr);
    ses.close_up(true, craft_view == "side" ? Session::CloseUp::Side : craft_view == "backlit" ? Session::CloseUp::Backlit : Session::CloseUp::Lit);
    const craft::Model* m = ses.focus_model();
    if (!m || (ses.focus_sat < 0 && ses.focus_probe < 0)) { std::fprintf(stderr, "--craft %s: no position at this date\n", craft_name.c_str()); return 2; }
    if (craft_dist > 0) ses.cam.distance = std::clamp(craft_dist * m->view_radius(), ses.min_distance(), ses.max_distance());
    if (cam_args.lon_given) ses.cam.lon = cam_args.lon;
    if (cam_args.lat_given) ses.cam.lat = cam_args.lat;
  }
  if (!std::isnan(look_yaw)) ses.cam.yaw = look_yaw;
  if (!std::isnan(look_pitch)) ses.cam.pitch = std::clamp(look_pitch, -1.5, 1.5);
  if (!route_file.empty()) {
    if (video.empty()) { std::fprintf(stderr, "--route needs --video out.mp4\n"); return 2; }
    std::ifstream f(route_file);
    std::stringstream buf;
    buf << f.rdbuf();
    route::Route rt;
    std::string err;
    if (!f || !route::parse(buf.str(), rt, err)) { std::fprintf(stderr, "route %s: %s\n", route_file.c_str(), f ? err.c_str() : "cannot read"); return 2; }
    ses.body = bodies::find(rt.body);
    ses.set_distance_radii(rt.dist);
    if (!rt.date.empty()) { time::Epoch e; if (!parse_date(rt.date, e)) { std::fprintf(stderr, "route: cannot parse date\n"); return 2; } ses.set_epoch(e); }
    ses.exposure_stops = rt.stops; ses.sky_gain = rt.sky_gain;
    {
      CameraArgs ca;  // the route's "inc" is the legacy circle through the Sun-facing point
      if (rt.inc_deg > -999) { ca.inc = rt.inc_deg * M_PI / 180; ca.legacy = true; }
      place_camera(ses, ca);
    }
    if (whatif) ses.set_whatif(true);
    gfx::Context ctx({.validate = validate});
    gfx::Offscreen off(ctx, shader_dir);
    off.set_bloom(bloom);
    off.set_hdr10(hdr10);
    if (sky) { sky::Skymap map; if (try_load_sky(map)) { off.load_sky(map); ses.sky_texel_angle = off.sky_texel_angle(); } }
    return render_route(ses, off, rt, video, textures, split, hdr10);
  }
  if (whatif) ses.set_whatif(true);
  if (!hop.empty()) {
    const size_t colon = hop.find(':');
    const int from = colon == std::string::npos ? -1 : bodies::find(hop.substr(0, colon)), to = colon == std::string::npos ? -1 : bodies::find(hop.substr(colon + 1));
    if (from < 0 || to < 0 || from == to) { std::fprintf(stderr, "--hop needs FROM:TO with two different known bodies\n"); return 2; }
    const double d = ses.distance_radii();
    ses.body = from;
    ses.set_distance_radii(d);
    if (const int rc = place_camera(ses, cam_args)) return rc;
    ses.hop_beta = std::clamp(ses.hop_beta, 0.01, 0.999999);
    if (video.empty() && !ses.start_hop(to)) { std::fprintf(stderr, "cannot start the hop\n"); return 1; }
    if (!video.empty()) {
      gfx::Context ctx({.validate = validate});
      gfx::Offscreen off(ctx, shader_dir);
      off.set_bloom(bloom);
      off.set_hdr10(hdr10);
      if (sky) {
        sky::Skymap map;
        if (try_load_sky(map)) { off.load_sky(map); ses.sky_texel_angle = off.sky_texel_angle(); }
      }
      route::Route rt;
      rt.body = hop.substr(0, colon); rt.w = w; rt.h = h; rt.fps = int(fps); rt.initial_orbit_seconds = 2;
      route::Hop hp; hp.to = hop.substr(colon + 1); hp.beta = ses.hop_beta; hp.orbit_seconds = 3;
      rt.hops.push_back(hp);
      return render_route(ses, off, rt, video, textures, split, hdr10);
    }
    if (!shot.empty() || !window_shot.empty()) {  // a still from the hop: run the alignment, then jump to the requested fraction
      while (ses.mode == Mode::Align || ses.hop_pending()) ses.tick(0.05);
      if (ses.mode == Mode::Trip) {
        ses.trip_tau = std::clamp(at < 0 ? 0.5 : at, 0.0, 1.0) * ses.plan.prof.total_tau();  // --at is a fraction of the SHIP time
        ses.trip_t = ses.plan.prof.coord_time(ses.trip_tau);
        ses.epoch = time::advance(ses.plan.t0, ses.trip_t);
        ses.tick(0.0);
        const Hud hud = ses.hud();
        std::printf("hop %s -> %s: %s, coordinate %.1f s of %.1f s, ship %.2f s of %.2f s, beta %.6f, gamma %.1f, 1-beta %.3e, D(forward) %.1f\n", hop.substr(0, colon).c_str(), hop.substr(colon + 1).c_str(), hud.phase,
                    hud.coord_elapsed, hud.coord_total, hud.ship_elapsed, hud.ship_total, hud.beta, hud.gamma, hud.one_minus_beta, hud.doppler_forward);
        if (!ses.warning.empty()) std::printf("warning: %s\n", ses.warning.c_str());
      }
    }
  }
  try {
    if (selftest) {
      const int r = run_selftest(shader_dir);
      return r == kSelftestSkipped ? 77 : r ? 1 : 0;  // 77: ctest's SKIP_RETURN_CODE
    }
    if (!shot.empty()) {
      gfx::Context ctx({.validate = validate});
      gfx::Offscreen off(ctx, shader_dir);
      off.set_bloom(bloom);
      if (sky) {
        sky::Skymap map;
        if (try_load_sky(map)) { off.load_sky(map); v.sky_texel_angle = off.sky_texel_angle(); ses.sky_texel_angle = v.sky_texel_angle; }
      }
      if (textures && !legacy) apply_textures(bodies::catalogue()[size_t(ses.surface_body())].name, off, ses);
      if (textures && !legacy) apply_context_textures(off, ses, h, 0);
      gfx::SceneParams params;
      if (legacy) params = make_params(v, w, h);
      else { const Scene sc = ses.scene(w, h); params = sc.params; exposure = sc.exposure; }
      const gfx::Shot s = off.render(params, exposure, w, h);
      std::vector<uint8_t> rgb(size_t(w) * h * 3);
      for (size_t i = 0; i < size_t(w) * h; ++i) std::memcpy(&rgb[3 * i], &s.ldr[4 * i], 3);
      if (!png::write_file(shot, png::encode_rgb(uint32_t(w), uint32_t(h), rgb))) { std::fprintf(stderr, "cannot write %s\n", shot.c_str()); return 1; }
      std::printf("%s: %dx%d on %s, scene %.3f ms, tone-map %.3f ms\n", shot.c_str(), w, h, ctx.props.deviceName, s.timings.scene_ms, s.timings.tonemap_ms);
      if (bench > 0 && !legacy) {  // frame costs: the GPU passes from the timestamps, the CPU work timed around the calls the window makes every frame
        std::vector<double> gs, gt, cs, co;
        for (int k = 0; k < 60 + bench; ++k) {  // the first 60 frames only warm the GPU clocks up (a cold GPU measured 2-25x slower)
          ses.tick(1.0 / 60);
          const auto c0 = std::chrono::steady_clock::now();
          const Scene sc = ses.scene(w, h);
          const auto c1 = std::chrono::steady_clock::now();
          const Overlay ov = build_overlay(ses, w, h, OverlayOptions{});
          const auto c2 = std::chrono::steady_clock::now();
          (void)ov;
          const gfx::Shot f = off.render(sc.params, sc.exposure, w, h);
          if (k < 60) continue;
          gs.push_back(f.timings.scene_ms); gt.push_back(f.timings.tonemap_ms);
          cs.push_back(std::chrono::duration<double, std::milli>(c1 - c0).count()); co.push_back(std::chrono::duration<double, std::milli>(c2 - c1).count());
        }
        auto q = [](std::vector<double> x, double f) { std::sort(x.begin(), x.end()); return x[size_t(f * double(x.size() - 1) + 0.5)]; };
        std::printf("bench %d frames at %dx%d on %s: GPU scene %.3f ms (p95 %.3f), tone-map %.3f ms (p95 %.3f); CPU scene params %.3f ms (p95 %.3f), overlay %.3f ms (p95 %.3f)\n",
                    bench, w, h, ctx.props.deviceName, q(gs, 0.5), q(gs, 0.95), q(gt, 0.5), q(gt, 0.95), q(cs, 0.5), q(cs, 0.95), q(co, 0.5), q(co, 0.95));
      }
      return gfx::validation_errors() ? 1 : 0;
    }
    WindowOptions wo;
    wo.shader_dir = shader_dir;
    wo.session = ses;
    wo.fit_view = !dist_given && view_name.empty() && event_no == 0;
    if (window_shot.empty()) {
      wo.session.auto_exposure = true;  // the interactive window meters the object in focus (aesthetic, switchable in Advanced); --window-shot stays physical like --shot unless --auto-exposure
      wo.session.live_clouds = true;
    }
    wo.validate = validate || stress > 0;
    wo.width = w;
    wo.height = h;
    wo.stress_resizes = stress;
    wo.shot_path = window_shot;
    wo.mailbox = mailbox;
    wo.hdr10 = hdr10;
    wo.hdr_peak = hdr_peak;
    wo.sky = sky;
    wo.textures = textures;
    wo.watch_shaders = watch;
    wo.ui_open = ui_open;
    wo.force_w = force_w; wo.force_h = force_h;
    wo.content_scale = float(ui_content);
    return run_window(wo);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "error: %s\n", e.what());
    return 1;
  }
}
