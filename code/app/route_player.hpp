#pragma once
// The schedule of a route (initial orbit, then for each hop: set it up, wait until it is over, hold in orbit), independent of what is done with each frame
// (a video renders it, a test only counts it). A hop from beyond 10 radii (or the Moons / system view) first zooms in under Session::hop_pending() with the
// mode still Orbit, so "the hop is over" means: not pending and back in Orbit, and a hop that has not begun must be waited for, not skipped.
#include <algorithm>
#include <functional>

#include "ohop/route.hpp"
#include "session.hpp"

namespace ohop {

struct RoutePlay { int frames = 0, hops_done = 0, hops_failed = 0; bool hit_limit = false; };

// one_frame draws one frame AND ticks `ses` (and `classic` if the caller also ticks it there) by 1/fps. `classic`, if given, only has to catch up afterwards.
inline RoutePlay play_route(Session& ses, Session* classic, const route::Route& rt, int fps, const std::function<void()>& one_frame, int max_frames = 100000) {
  RoutePlay r;
  const double dt = 1.0 / fps;
  auto frame = [&] { one_frame(); ++r.frames; };
  auto hold = [&](double seconds) { for (int i = 0, n = int(seconds * fps); i < n && r.frames < max_frames; ++i) frame(); };
  hold(rt.initial_orbit_seconds);
  for (const route::Hop& hp : rt.hops) {
    const int dest = bodies::find(hp.to);
    ses.hop_beta = hp.beta;
    if (classic) classic->hop_beta = hp.beta;
    if (hp.playback_seconds > 0) { ses.hop_seconds = hp.playback_seconds; if (classic) classic->hop_seconds = hp.playback_seconds; }
    if (hp.fov > 0) { ses.fov_deg = hp.fov; if (classic) classic->fov_deg = hp.fov; }
    const bool ok = ses.start_hop(dest);
    if (classic) classic->start_hop(dest);
    if (!ok) { ++r.hops_failed; continue; }
    while ((ses.mode != Mode::Orbit || ses.hop_pending()) && r.frames < max_frames) frame();
    if (classic) while ((classic->mode != Mode::Orbit || classic->hop_pending()) && r.frames < 4 * max_frames) classic->tick(dt);  // the twin follows the same schedule
    if (r.frames >= max_frames) { r.hit_limit = true; break; }
    ++r.hops_done;
    hold(hp.orbit_seconds);
  }
  return r;
}

}  // namespace ohop
