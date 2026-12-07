#pragma once
// The conic that an orbit line shows for a planet, built so that it does not wobble as time runs (pure geometry, no Vulkan).
//
// A line recomputed every frame from the instantaneous state is an osculating ellipse, and two things make the osculating ellipse of an outer planet
// jump about although its real orbit does not:
//   1. The body is not the centre of mass of its own system. Pluto's centre circles the Pluto-Charon barycentre (2035 km out) every 6.39 days at 23 m/s;
//      on Pluto's 5.4 km/s that is a 0.4 % error in speed, so the osculating semi-major axis jumps by +-0.34 au (+-8 px at the system view) from one
//      frame to the next at 1 month/s. Jupiter, Saturn, Neptune (Triton) and the Earth (Moon) do the same by smaller amounts.
//   2. The Sun is not at rest: it circles the barycentre of the Sun and the heavy planets (Jupiter: 12.5 m/s, 11.9 yr). Heliocentric elements of an outer
//      planet carry that reflex motion as an error in speed: Neptune's ellipse moved 10 px over 2020-2040, Uranus's 6.8, Saturn's 2.4.
// So the ellipse is that of the BARYCENTRE of the body's system (the body and its moons) about the barycentre of everything nearer to the Sun (the Sun and
// the inner planets with their moons: the Jacobi coordinates of the hierarchy), with the sum of both masses. Both are smooth, nearly Keplerian paths. The body
// itself is that barycentre plus the small offset `shift`, which is added to every point of the line, so the line still passes exactly through the body at this
// instant (the property the selected body needs at any zoom). `shift` is 2035 km for Pluto: invisible at the zooms where its line is drawn, and it turns
// with the moons, not with the orbit.
#include <vector>

#include "bodies.hpp"
#include "kepler.hpp"
#include "vec3.hpp"

namespace ohop::orbit_conic {

struct Member {
  kepler::State s;  // the member's own state, in any one inertial frame (all members the same)
  double gm = 0;    // m^3/s^2, the mass that is used (what-if: scaled)
};

struct Conic {
  bool valid = false;
  kepler::OrbitShape shape;  // relative to the focus
  Vec3 focus;                // the interior barycentre, in the frame of the states
  Vec3 anchor;               // the body's system barycentre relative to the focus: a point of the ellipse
  Vec3 shift;                // the body minus its system barycentre
  double gm_focus = 0, gm_system = 0;
  Vec3 body_rel() const { return anchor + shift; }  // the body relative to the focus
};

inline Member barycentre(const std::vector<Member>& m) {
  Member out;
  Vec3 r{0, 0, 0}, v{0, 0, 0};
  for (const Member& x : m) { r = r + x.gm * x.s.r; v = v + x.gm * x.s.v; out.gm += x.gm; }
  if (out.gm > 0) { out.s.r = (1.0 / out.gm) * r; out.s.v = (1.0 / out.gm) * v; }
  return out;
}

// `system`: the body and its moons. `interior`: the Sun and the planets nearer than the body, each with its moons. `body`: the body's own state.
// The line of a body that has neither moons nor interior planets (Mercury about the Sun, with the Sun alone) is the ordinary two-body ellipse.
inline Conic smoothed(const Member& body, const std::vector<Member>& system, const std::vector<Member>& interior) {
  Conic c;
  const Member sys = barycentre(system), foc = barycentre(interior);
  if (sys.gm <= 0 || foc.gm <= 0) return c;
  c.focus = foc.s.r;
  c.gm_focus = foc.gm; c.gm_system = sys.gm;
  c.anchor = sys.s.r - foc.s.r;
  c.shift = body.s.r - sys.s.r;
  c.shape = kepler::orbit_shape(c.anchor, sys.s.v - foc.s.v, foc.gm + sys.gm);
  c.valid = c.shape.valid;
  return c;
}


// The conic of catalogue planet `idx` (a body whose parent is the Sun) from any source of states: `state(j)` -> kepler::State, `gm(j)` -> the mass to use
// for body j (the catalogue's, or the scaled one in a what-if). The system is the planet and the moons the catalogue gives it; the interior is the Sun and
// every planet nearer than `idx` in the catalogue (which is in order of distance) with its moons.
template <class StateFn, class GmFn>
inline Conic for_planet(int idx, StateFn state, GmFn gm) {
  const auto& cat = bodies::catalogue();
  auto add_system = [&](int j, std::vector<Member>& out) {
    out.push_back({state(j), gm(j)});
    for (size_t k = 0; k < cat.size(); ++k) if (cat[k].parent == j && j > 0) out.push_back({state(int(k)), gm(int(k))});
  };
  std::vector<Member> sys, interior{{state(0), gm(0)}};
  add_system(idx, sys);
  for (int j = 1; j < idx; ++j) if (cat[size_t(j)].parent == 0) add_system(j, interior);
  return smoothed({state(idx), gm(idx)}, sys, interior);
}

}  // namespace ohop::orbit_conic
