#pragma once
// How a run starts: the date (today in the window, a fixed one everywhere else, or --date) and the camera. The date must be set BEFORE anything that depends on
// it (the sun side, --over a surface point, a hop), so both live here and the order is tested.
#include <cstdio>
#include <string>

#include "ohop/orientation.hpp"
#include "session.hpp"

namespace ohop {

// Where the camera starts, from the CLI: --lat/--lon in the body's frame, the legacy --inc/--node/--phase circle, or --over a surface point; by
// default on the sunlit side at latitude 0.4 rad. Needs the body, date and distance to be set already (the frame depends on them).
struct CameraArgs {
  bool legacy = false, phase_given = false, lat_given = false, lon_given = false, over = false;
  double inc = 0.4, node = 0, phase = 0, lat = 0, lon = 0, over_lat = 0, over_lon = 0;  // rad, except over_*: degrees
};

inline int place_camera(Session& ses, const CameraArgs& a) {
  if (a.over) {  // straight above the point: the same camera position the old polar orbit through it had
    const int oi = orient::find(ses.current().name);
    if (oi < 0) { std::fprintf(stderr, "--over: no orientation known for this body\n"); return 2; }
    const double la = a.over_lat * M_PI / 180, lo = a.over_lon * M_PI / 180;
    ses.set_direction(orient::body_to_icrf(oi, ses.epoch).apply(Vec3{std::cos(la) * std::cos(lo), std::cos(la) * std::sin(lo), std::sin(la)}));
  } else if (a.legacy) {
    double ph = a.phase;
    if (!a.phase_given) {  // the old default: 0.7 rad before the sub-solar point along that circle
      const Vec3 s = ses.sun_direction();
      ph = std::atan2(dot(s, orbitcam::orbit_offset(1, a.inc, a.node, M_PI / 2)), dot(s, orbitcam::orbit_offset(1, a.inc, a.node, 0))) - 0.7;
    }
    ses.set_direction(orbitcam::orbit_offset(1, a.inc, a.node, ph));
  } else {
    ses.face_sun();
  }
  if (a.lat_given) ses.cam.lat = a.lat;
  if (a.lon_given) ses.cam.lon = orbitcam::wrap_lon(a.lon);
  ses.cam.great_circle = {0, 0, 0};
  return 0;
}

// The start date: --date wins; else today (UTC) in the interactive window only, so that headless runs and --window-shot stay deterministic (the fixed date of
// the Session). `today` is a parameter so that tests can set two different days. 0 = ok, 2 = unparsable date.
inline int apply_start_date(Session& ses, const std::string& date_str, bool interactive, const time::Epoch& today) {
  if (!date_str.empty()) {
    time::Epoch e;
    if (!parse_date(date_str, e)) { std::fprintf(stderr, "cannot parse date '%s'\n", date_str.c_str()); return 2; }
    ses.set_epoch(e);
    if (!ses.notice.empty()) std::fprintf(stderr, "warning: %s\n", ses.notice.c_str());
  } else {
    ses.set_epoch(interactive ? today : ses.epoch);
  }
  return 0;
}

}  // namespace ohop
