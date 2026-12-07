#include <cmath>
#include <doctest/doctest.h>

#include "ohop/pq.hpp"

using namespace ohop;

TEST_CASE("PQ: known code values and exact round trip") {
  CHECK(hdr10::pq_inverse_eotf(0) < 1e-6);  // the PQ curve has a non-zero code at 0 nits (7e-7): c1^m2
  CHECK(hdr10::pq_inverse_eotf(10000) == doctest::Approx(1.0).epsilon(1e-12));
  CHECK(hdr10::pq_inverse_eotf(100) == doctest::Approx(0.5081).epsilon(2e-3));    // ST 2084: 100 nits ~ 0.508
  CHECK(hdr10::pq_inverse_eotf(1000) == doctest::Approx(0.7518).epsilon(2e-3));   // 1000 nits ~ 0.752
  for (const double n : {0.01, 0.2, 5.0, 203.0, 1500.0, 9000.0}) CHECK(hdr10::pq_eotf(hdr10::pq_inverse_eotf(n)) == doctest::Approx(n).epsilon(1e-9));
}

TEST_CASE("BT.709 -> BT.2020: white stays white, rows sum to 1") {
  const Vec3 w = hdr10::bt709_to_bt2020({1, 1, 1});
  CHECK(w.x == doctest::Approx(1.0).epsilon(2e-4));
  CHECK(w.y == doctest::Approx(1.0).epsilon(2e-4));
  CHECK(w.z == doctest::Approx(1.0).epsilon(2e-4));
}
