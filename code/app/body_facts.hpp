#pragma once
// The text of the Info panel: a few plain facts per body, and an honest note about what the picture of that body in the app is made from (a real map, a
// processed one, a guess). Numbers that the program already knows (radius, mass, rotation) are NOT typed here: body_numbers() builds them from the catalogue
// and the IAU rotation rates, so they cannot disagree with what is drawn. Everything is plain ASCII (the embedded font is a Latin subset, a test checks it).
// Sources for the data notes: data/textures/CREDITS.md (what each map is), notes/physics/05 (rings, atmospheres), notes/decisions.md (Titan haze).
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

#include "ohop/bodies.hpp"
#include "ohop/orientation.hpp"

namespace ohop {

struct BodyFacts {
  std::string_view name;                 // catalogue name, lower case
  std::array<std::string_view, 4> fact;  // 2 to 4 short plain-English facts; the unused ones are empty
  std::string_view data_note;            // what the picture of this body in the app is, and how much of it is real data
};

inline constexpr std::array<BodyFacts, 18> kBodyFacts = {{
    {"sun",
     {"A star 109 times wider than Earth. It holds more than 99.8 % of all the mass of the solar system.",
      "The surface is about 5,500 C. It is a ball of gas, so it spins faster at the equator than near the poles.",
      "Its light takes about 8 minutes to reach Earth: you always see the Sun as it was 8 minutes ago.", ""},
     "A Solar System Scope map based on NASA data, drawn as a glowing disc with the real darkening towards the edge. Next to the Sun every planet looks dim, as it is in reality."},
    {"mercury",
     {"The smallest planet and the closest to the Sun. Its year is only 88 Earth days.",
      "It turns three times for every two laps round the Sun, so from one sunrise to the next takes 176 Earth days.",
      "With almost no air, the day side reaches about 430 C and the night side drops to about -180 C.", ""},
     "A Solar System Scope map based on NASA spacecraft data. The shades are approximate: real Mercury is a dull grey-brown and looks different under different light."},
    {"venus",
     {"Almost as big as Earth, but the air is so thick that the pressure on the ground is about 90 times Earth's.",
      "It spins backwards, very slowly: one turn takes longer than its own year (225 Earth days).",
      "The clouds and the carbon dioxide trap heat, so the ground is about 465 C, hotter than any place on Mercury.", ""},
     "The ground is hidden under clouds. This map shows the cloud tops, not the surface. A radar map from NASA's Magellan probe would show the real ground, and it is not used here."},
    {"earth",
     {"The only place known to have life. About 71 % of the surface is covered by water.",
      "Its axis is tilted by 23.4 degrees, which is what makes the seasons.",
      "The Moon's pull raises the tides, and slowly moves the Moon about 3.8 cm further away every year.", ""},
     "Day map, clouds and city lights (seen on the night side) from Solar System Scope, based on NASA data. The clouds are one fixed picture, not today's weather."},
    {"moon",
     {"Earth's only natural satellite, with a radius about 27 % of Earth's.",
      "It turns once for every lap round the Earth, so the same face always looks at us.",
      "The Moon's shape and slow wobble let us see about 59 % of its surface from Earth over time.", ""},
     "The map covers the whole Moon, far side included, and comes from Solar System Scope, based on NASA data. The far side can only be seen from the Moon's other side or from space."},
    {"mars",
     {"A little over half of Earth's width, with a day almost as long as ours.",
      "Iron-rich dust, a kind of rust, gives it the red colour.",
      "It has Olympus Mons, the tallest volcano known, about 22 km high, and Valles Marineris, a canyon about 4,000 km long.",
      "The air is mostly carbon dioxide and about 160 times thinner than Earth's."},
     "A Solar System Scope map based on NASA orbiter data. It is one fixed picture: the seasonal changes of the polar caps and the dust storms are not shown."},
    {"jupiter",
     {"The biggest planet: eleven Earths would fit across it. It has more than twice the mass of all other planets together.",
      "It is a gas giant with no ground to stand on. The bands are clouds pulled into stripes by its fast spin.",
      "The Great Red Spot is a storm wider than Earth that people have watched for well over a century.", ""},
     "A cloud-top map from Solar System Scope, based on NASA data. It is one fixed picture; the real storms keep changing."},
    {"saturn",
     {"A gas giant so light for its size that it would float on water.",
      "The rings are mostly water ice. They reach hundreds of thousands of km out, yet are typically only tens of metres thick.",
      "It spins quickly, so it is visibly flattened at the poles.", ""},
     "The planet is a Solar System Scope map based on NASA data. The rings are modelled from their published edges and gaps (the Cassini and Encke gaps), with their shadows, not photographed."},
    {"uranus",
     {"An ice giant, mostly water, ammonia and methane. Methane absorbs red light, which gives the cyan colour.",
      "Its axis is tilted by about 98 degrees: it rolls round the Sun on its side, and each pole has about 42 years of daylight, then 42 of night.",
      "It spins backwards compared with most planets, and its upper air is the coldest of any planet, about -224 C.", ""},
     "A low-resolution, artistic map from Solar System Scope, based on NASA data. Only Voyager 2 has visited, in 1986, and in visible light the planet is almost plain, so its few bands are not real detail."},
    {"neptune",
     {"The farthest planet, 30 times as far from the Sun as Earth. One year is about 165 Earth years.",
      "It has the fastest winds known on any planet, up to about 2,000 km/h.",
      "It was found with mathematics: its pull on Uranus was calculated first, then the planet was seen in 1846.", ""},
     "A low-resolution, artistic map from Solar System Scope, based on NASA data. Voyager 2 passed in 1989, the only close look; storms like the Great Dark Spot come and go and are not shown."},
    {"pluto",
     {"A dwarf planet, with a radius about two thirds of the Moon's. One of its years lasts 248 Earth years.",
      "The heart-shaped bright area is Tombaugh Regio. Its left half is a vast plain of nitrogen ice.",
      "Pluto and its moon Charon always show each other the same face, as if joined by an invisible rod.",
      "NASA's New Horizons flew past in July 2015."},
     "New Horizons imaged only one hemisphere sharply, the one with the heart. The rest comes from images of much lower resolution and is smoothed or filled in the map. The sharp part is real data, the blurry part is not. The map is also grey, while the real colours run from cream to red-brown."},
    {"io",
     {"The most volcanic body known, with more than 400 active volcanoes. Some throw material hundreds of km high.",
      "Jupiter's pull, together with Europa and Ganymede, flexes Io and heats it from inside.",
      "The yellow, orange and white colours come from sulphur and sulphur compounds.", ""},
     "A mosaic merged from Galileo and Voyager images in colour (USGS, 1 km). The colours are processed, not exactly what an eye would see, and it is one old snapshot: lava fields and plumes change all the time."},
    {"europa",
     {"A smooth shell of ice, probably over a salty ocean that holds more water than you would expect for its size.",
      "The cracks and ridges are young: the surface is only tens of millions of years old.",
      "NASA's Europa Clipper was launched in 2024 to study it.", ""},
     "A grey mosaic from Voyager and Galileo images (USGS, 500 m). The real colours are white ice with reddish-brown stripes, which are not shown."},
    {"ganymede",
     {"The biggest moon in the solar system: wider than Mercury, though with less than half its mass.",
      "The only moon known to have its own magnetic field.",
      "Old dark areas sit next to younger bright areas with grooves. A salty ocean may lie deep under the ice.", ""},
     "A grey mosaic from Voyager and Galileo images (USGS, 1 km). The real surface has brownish dark areas that are not shown."},
    {"callisto",
     {"Nearly as wide as Mercury, and one of the most heavily cratered surfaces known.",
      "It is the farthest of Jupiter's four big moons, with little tidal heating, so little has changed there for billions of years.",
      "It may hide a salty ocean deep under the ice.", ""},
     "A grey mosaic from Galileo and Voyager images (USGS, 1 km). The real colour is dark brown, not shown."},
    {"titan",
     {"Saturn's biggest moon, wider than Mercury.",
      "The only moon with a thick atmosphere, mostly nitrogen. The pressure on the ground is about 1.5 times Earth's.",
      "Near the poles there are lakes and seas of liquid methane and ethane, and it rains methane.", ""},
     "An orange haze hides the ground from ordinary cameras. The map is Cassini's infrared view at 938 nm, which sees the surface through the haze. It is grey and is darkened and tinted here by the app's model of the haze, so the colours are modelled, not photographed."},
    {"triton",
     {"Neptune's biggest moon. It orbits backwards, so it was probably captured from the Kuiper belt.",
      "At about -235 C its surface is one of the coldest ever measured.",
      "Voyager 2 saw dark plumes of nitrogen rising from it.", ""},
     "Only the hemisphere that Voyager 2 saw in 1989 is sharp: less than half of the surface was mapped. The rest of the map is smoothed or filled in, so the sharp part is real data and the blurry part is not."},
    {"charon",
     {"Pluto's biggest moon, about half its width. The pair orbit a point in the space between them.",
      "Charon and Pluto always keep the same faces towards each other.",
      "The dark red cap near its north pole is probably made of material that leaked from Pluto's air and froze.", ""},
     "Like Pluto, New Horizons imaged only one hemisphere sharply. The rest is smoothed or filled in, so the sharp part is real data and the blurry part is not. The map is grey: the red polar cap is not shown."},
}};

// nullptr for a name that has no entry
inline const BodyFacts* body_facts(std::string_view name) {
  for (const BodyFacts& f : kBodyFacts) if (f.name == name) return &f;
  return nullptr;
}

inline int body_fact_count(const BodyFacts& f) {
  int n = 0;
  for (const auto& s : f.fact) n += s.empty() ? 0 : 1;
  return n;
}

// "Radius 6371 km. Mass 5.97 x 10^24 kg. One turn in 23.9 hours." from the catalogue and the IAU rotation rate (the same numbers the renderer uses)
inline std::string body_numbers(int idx) {
  const auto& cat = bodies::catalogue();
  if (idx < 0 || idx >= int(cat.size())) return "";
  const bodies::Body& b = cat[size_t(idx)];
  char buf[160];
  const double mass = b.gm / bodies::kG;
  const int e = int(std::floor(std::log10(mass)));
  std::snprintf(buf, sizeof buf, "Radius %.0f km.  Mass %.3g x 10^%d kg.", b.radius / 1000.0, mass / std::pow(10.0, e), e);
  std::string s = buf;
  const int o = orient::find(b.name);
  if (o >= 0) {
    const double rate = orient::kElements[size_t(o)].w1;  // deg per day
    if (rate != 0) {
      const double days = 360.0 / std::abs(rate);
      if (days < 2.0) std::snprintf(buf, sizeof buf, "  One turn in %.1f hours%s.", days * 24.0, rate < 0 ? " (backwards)" : "");
      else std::snprintf(buf, sizeof buf, "  One turn in %.1f days%s.", days, rate < 0 ? " (backwards)" : "");
      s += buf;
    }
  }
  return s;
}

}  // namespace ohop
