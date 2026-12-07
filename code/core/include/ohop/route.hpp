#pragma once
// Hop routes: a JSON description of a tour (start, a list of hops with the time spent in orbit in between, and the video settings).
//   { "name": "inner to outer", "start": { "body": "earth", "date": "2026-11-23 12:00:00", "dist": 3.0, "inc": 23.0 },
//     "video": { "w": 1920, "h": 1080, "fps": 30, "stops": 1.0, "sky_gain": 1.0 },   (stops = object brightness, 2^stops on reflected light only; the sky is sky_gain)
//     "hops": [ { "to": "moon", "beta": 0.99, "orbit_seconds": 6 }, { "to": "jupiter", "beta": 0.9999, "orbit_seconds": 10, "fov": 50 } ] }
// Unknown keys are ignored, every value has a default, errors name the offending hop.
#include <string>
#include <vector>

#include "bodies.hpp"
#include "json.hpp"

namespace ohop::route {

struct Hop { std::string to; double beta = 0.9999, orbit_seconds = 4, fov = 0 /* 0 = keep */, playback_seconds = 0 /* 0 = default */; };
struct Route {
  std::string name = "route";
  std::string body = "earth", date;           // date empty = the default
  double dist = 3.0, inc_deg = -1000;          // inc_deg unset = default
  int w = 1920, h = 1080, fps = 30;
  double stops = 0, sky_gain = 1.0, initial_orbit_seconds = 3;
  std::vector<Hop> hops;
};

inline bool parse(const std::string& text, Route& out, std::string& err) {
  json::Value v;
  if (!json::parse(text, v, err)) return false;
  Route r;
  r.name = v.str("name", r.name);
  if (const json::Value* s = v.get("start")) {
    r.body = s->str("body", r.body);
    r.date = s->str("date", "");
    r.dist = s->num("dist", r.dist);
    r.inc_deg = s->num("inc", r.inc_deg);
    r.initial_orbit_seconds = s->num("orbit_seconds", r.initial_orbit_seconds);
  }
  if (const json::Value* o = v.get("video")) {
    r.w = int(o->num("w", r.w)); r.h = int(o->num("h", r.h)); r.fps = int(o->num("fps", r.fps));
    r.stops = o->num("stops", r.stops); r.sky_gain = o->num("sky_gain", r.sky_gain);
  }
  const json::Value* hs = v.get("hops");
  if (!hs || hs->type != json::Value::Arr || hs->a.empty()) { err = "route needs a non-empty \"hops\" array"; return false; }
  std::string prev = r.body;
  for (size_t i = 0; i < hs->a.size(); ++i) {
    const json::Value& h = hs->a[i];
    Hop hop;
    hop.to = h.str("to", "");
    hop.beta = h.num("beta", hop.beta);
    hop.orbit_seconds = h.num("orbit_seconds", hop.orbit_seconds);
    hop.fov = h.num("fov", 0);
    hop.playback_seconds = h.num("playback_seconds", 0);
    const std::string who = "hop " + std::to_string(i + 1);
    if (bodies::find(hop.to) < 0) { err = who + ": unknown body '" + hop.to + "'"; return false; }
    if (hop.to == prev) { err = who + ": already at '" + hop.to + "'"; return false; }
    if (!(hop.beta > 0 && hop.beta < 1)) { err = who + ": beta must be in (0, 1) (c itself is singular)"; return false; }
    if (hop.orbit_seconds < 0 || hop.playback_seconds < 0) { err = who + ": negative duration"; return false; }
    prev = hop.to;
    r.hops.push_back(hop);
  }
  if (bodies::find(r.body) < 0) { err = "unknown start body '" + r.body + "'"; return false; }
  if (r.w < 64 || r.h < 64 || r.fps < 1 || r.fps > 240) { err = "video size or fps out of range"; return false; }
  out = r;
  return true;
}

}  // namespace ohop::route
