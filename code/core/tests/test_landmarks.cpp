#include <cmath>
#include <doctest/doctest.h>

#include "ohop/bodies.hpp"
#include "ohop/landmarks.hpp"
#include "ohop/orientation.hpp"

using namespace ohop;

namespace {
void check_ascii(std::string_view s) {
  for (unsigned char c : s) {
    CHECK(c >= 32);
    CHECK(c < 127);
  }
}

int find_landmark(std::string_view key) {
  const auto& cat = landmarks::catalogue();
  for (size_t i = 0; i < cat.size(); ++i) {
    if (cat[i].key == key) return int(i);
  }
  return -1;
}
}  // namespace

TEST_CASE("Landmark catalogue integrity and plain ASCII") {
  const auto& cat = landmarks::catalogue();
  REQUIRE(cat.size() == 14);
  for (size_t i = 0; i < cat.size(); ++i) {
    const landmarks::Landmark& lm = cat[i];
    CHECK(bodies::find(lm.body) >= 0);
    CHECK(orient::find(lm.body) >= 0);
    CHECK(lm.lat_deg >= -90.0);
    CHECK(lm.lat_deg <= 90.0);
    CHECK(lm.lon_east_deg >= -180.0);
    CHECK(lm.lon_east_deg <= 360.0);
    check_ascii(lm.key);
    check_ascii(lm.name);
    check_ascii(lm.body);
    check_ascii(lm.agency);
    check_ascii(lm.site);
    check_ascii(lm.purpose);
    for (const auto& f : lm.findings) check_ascii(f);
    for (const auto& c : lm.curiosities) check_ascii(c);
    check_ascii(lm.status);
  }
}

TEST_CASE("Landmark date filtering hides future missions before touchdown") {
  const int ap11 = find_landmark("apollo11");
  const int vik1 = find_landmark("viking1");
  const int path = find_landmark("pathfinder");
  const int huyg = find_landmark("huygens");
  const int cur = find_landmark("curiosity");
  const int ch4 = find_landmark("change4");
  const int pers = find_landmark("perseverance");
  const int chan3 = find_landmark("chandrayaan3");
  REQUIRE(ap11 >= 0);
  REQUIRE(vik1 >= 0);
  REQUIRE(path >= 0);
  REQUIRE(huyg >= 0);
  REQUIRE(cur >= 0);
  REQUIRE(ch4 >= 0);
  REQUIRE(pers >= 0);
  REQUIRE(chan3 >= 0);

  const time::Epoch y1977 = time::from_calendar(1977, 1, 1, 0, 0, 0.0);
  CHECK(landmarks::exists_at(ap11, y1977));
  CHECK(landmarks::exists_at(vik1, y1977));
  CHECK_FALSE(landmarks::exists_at(path, y1977));
  CHECK_FALSE(landmarks::exists_at(huyg, y1977));
  CHECK_FALSE(landmarks::exists_at(cur, y1977));
  CHECK_FALSE(landmarks::exists_at(ch4, y1977));
  CHECK_FALSE(landmarks::exists_at(pers, y1977));

  const time::Epoch y2020 = time::from_calendar(2020, 6, 1, 0, 0, 0.0);
  CHECK(landmarks::exists_at(cur, y2020));
  CHECK(landmarks::exists_at(ch4, y2020));
  CHECK_FALSE(landmarks::exists_at(pers, y2020));
  CHECK_FALSE(landmarks::exists_at(chan3, y2020));

  const time::Epoch y2026 = time::from_calendar(2026, 6, 1, 0, 0, 0.0);
  for (int i = 0; i < int(landmarks::catalogue().size()); ++i) {
    CHECK(landmarks::exists_at(i, y2026));
  }
}

TEST_CASE("Landmark geometry places Apollo 11 on lunar near side and Chang'e 4 on far side") {
  const time::Epoch e = time::from_calendar(2026, 1, 1, 12, 0, 0.0);
  for (int i = 0; i < int(landmarks::catalogue().size()); ++i) {
    const Vec3 nb = landmarks::surface_normal_body(i);
    CHECK(norm(nb) == doctest::Approx(1.0).epsilon(1e-12));
    Vec3 pos, ni;
    REQUIRE(landmarks::position_icrf(i, e, pos, ni));
    const int bi = bodies::find(landmarks::catalogue()[size_t(i)].body);
    const double R = bodies::catalogue()[size_t(bi)].radius;
    CHECK(norm(pos - bodies::position(bi, e)) == doctest::Approx(R).epsilon(1e-10));
  }

  const int ap11 = find_landmark("apollo11");
  const int ch4 = find_landmark("change4");
  const int moon = bodies::find("moon");
  const int earth = bodies::find("earth");
  const Vec3 moon_to_earth = normalize(bodies::position(earth, e) - bodies::position(moon, e));

  Vec3 n_ap11, n_ch4;
  REQUIRE(landmarks::surface_normal_icrf(ap11, e, n_ap11));
  REQUIRE(landmarks::surface_normal_icrf(ch4, e, n_ch4));
  CHECK(dot(n_ap11, moon_to_earth) > 0.5);
  CHECK(dot(n_ch4, moon_to_earth) < -0.5);
}
