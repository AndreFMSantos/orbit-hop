#include <doctest/doctest.h>

#include "ohop/route.hpp"

using namespace ohop;

TEST_CASE("route: a full file parses with all values") {
  const char* text = R"({"name":"tour","start":{"body":"earth","date":"2026-11-23 12:00:00","dist":2.5,"inc":10,"orbit_seconds":2},
    "video":{"w":1280,"h":720,"fps":24,"stops":1.5,"sky_gain":0.5},
    "hops":[{"to":"moon","beta":0.99,"orbit_seconds":5},{"to":"jupiter","orbit_seconds":8,"fov":50,"playback_seconds":60},{"to":"neptune"}]})";
  route::Route r;
  std::string err;
  REQUIRE_MESSAGE(route::parse(text, r, err), err);
  CHECK(r.name == "tour");
  CHECK(r.date == "2026-11-23 12:00:00");
  CHECK(r.dist == 2.5);
  CHECK(r.inc_deg == 10);
  CHECK(r.w == 1280); CHECK(r.fps == 24); CHECK(r.stops == 1.5); CHECK(r.sky_gain == 0.5);
  REQUIRE(r.hops.size() == 3);
  CHECK(r.hops[0].to == "moon"); CHECK(r.hops[0].beta == 0.99);
  CHECK(r.hops[1].beta == 0.9999);   // default
  CHECK(r.hops[1].fov == 50); CHECK(r.hops[1].playback_seconds == 60);
  CHECK(r.hops[2].orbit_seconds == 4);
}

TEST_CASE("route: errors name the offending hop") {
  route::Route r;
  std::string err;
  CHECK_FALSE(route::parse("{", r, err));
  CHECK_FALSE(route::parse(R"({"hops":[]})", r, err));
  CHECK_FALSE(route::parse(R"({"hops":[{"to":"vulcan"}]})", r, err));
  CHECK(err.find("hop 1") != std::string::npos);
  CHECK_FALSE(route::parse(R"({"hops":[{"to":"moon"},{"to":"moon"}]})", r, err));
  CHECK(err.find("hop 2") != std::string::npos);
  CHECK_FALSE(route::parse(R"({"hops":[{"to":"mars","beta":1.0}]})", r, err));       // exactly c is singular
  CHECK(err.find("singular") != std::string::npos);
  CHECK_FALSE(route::parse(R"({"hops":[{"to":"earth"}]})", r, err));                  // already at the start body
  CHECK_FALSE(route::parse(R"({"start":{"body":"nowhere"},"hops":[{"to":"mars"}]})", r, err));
}
