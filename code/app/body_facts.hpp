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

inline constexpr std::array<BodyFacts, bodies::kCount> kBodyFacts = {{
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
     "16K/24K NASA Blue Marble day map and 43K NASA Black Marble city lights (Solar System Scope 8K fallback), plus optional near-real-time global satellite clouds within 3 days of today (static map offline or on other dates)."},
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
    {"phobos",
     {"The bigger of Mars' two moons: a lumpy rock about 22 km across, too small for its gravity to pull it round.",
      "It orbits only about 6,000 km above Mars, faster than Mars turns, so from the ground it rises in the west and sets in the east.",
      "Tides are slowly pulling it in. In some tens of millions of years it will break up into a ring or hit Mars.",
      "Stickney, its biggest crater, is 9 km wide, more than a third of the moon's width."},
     "A grey mosaic of Viking orbiter images by Phil Stooke, tied to a DLR control network (USGS). Phobos is drawn as a smooth ellipsoid of 26 x 23 x 18 km: its craters are in the map, its lumpy shape is not."},
    {"deimos",
     {"The smaller of Mars' moons, about 12 km across. Dust fills its craters, so it looks smoother than Phobos.",
      "It takes 30 hours to go round Mars, a little more than a Martian day, so it stays in the Martian sky for about two and a half days.",
      "From the surface of Mars it looks like a bright star, not a disc.", ""},
     "No map: the only global map in the USGS archive does not say where it comes from or how it may be used. Deimos is drawn as a plain grey ellipsoid of 16 x 12 x 10 km with one average brightness."},
    {"mimas",
     {"The smallest round moon of Saturn, about 400 km across.",
      "Herschel, a crater 139 km wide, covers a third of its width.",
      "Its pull keeps open the Cassini Division, the widest gap in Saturn's rings.", ""},
     "A grey Cassini mosaic (Cassini Imaging Team, through USGS). Like the other maps of Saturn's moons its brightness was evened out, so it shows shapes, not true light and dark areas."},
    {"enceladus",
     {"About 500 km across, and one of the most reflective bodies in the solar system: its fresh ice returns almost all the sunlight.",
      "Jets near its south pole spray water from an ocean under the ice. The spray feeds Saturn's faint E ring.",
      "The jets come from four long cracks called the tiger stripes.", ""},
     "A grey Cassini mosaic at 110 m per pixel (USGS), with its brightness evened out. The jets are not drawn."},
    {"tethys",
     {"About 1,060 km across and made almost entirely of water ice.",
      "Odysseus, a crater 445 km wide, spans two fifths of the moon.",
      "A canyon, Ithaca Chasma, is about 2,000 km long: more than half way around the moon.", ""},
     "A grey Cassini mosaic at 293 m per pixel (USGS), with its brightness evened out."},
    {"dione",
     {"About 1,120 km across, with more rock inside than its neighbours Tethys and Rhea.",
      "Bright streaks on the side that trails in its orbit are cliffs of ice hundreds of metres high, first seen by Voyager as wisps.",
      "It shares its orbit with two tiny moons, Helene and Polydeuces.", ""},
     "A grey Cassini and Voyager mosaic at 154 m per pixel (USGS), with its brightness evened out."},
    {"rhea",
     {"Saturn's second-largest moon, about 1,530 km across.",
      "A cold mix of ice and rock with an old surface packed with craters.",
      "Inktomi, a young crater with bright rays, stands out on the side that leads in its orbit.", ""},
     "A grey Cassini and Voyager mosaic at 417 m per pixel (USGS), with its brightness evened out."},
    {"iapetus",
     {"About 1,470 km across. The side that leads in its orbit is as dark as coal, the other side bright as snow.",
      "A ridge up to 20 km high runs along much of its equator, giving it the shape of a walnut.",
      "It orbits far from Saturn, 3.6 million km out, and takes 79 days to go round.", ""},
     "A grey Cassini and Voyager mosaic at 783 m per pixel (USGS). Its brightness was evened out, so the dark side is shown far less dark than it is: in reality the bright side reflects ten times as much light or more."},
    {"miranda",
     {"The smallest round moon of Uranus, about 470 km across.",
      "Its surface is a patchwork of old cratered plains and huge grooved regions, as if pieced together.",
      "Verona Rupes, a cliff on Miranda, is one of the tallest cliffs known in the solar system.", ""},
     "No map: Voyager 2, the only spacecraft to visit, saw only the southern half of Uranus' moons in 1986 and no global map exists. Miranda is drawn as a plain sphere with one average brightness."},
    {"ariel",
     {"About 1,160 km across, the brightest of Uranus' large moons.",
      "Its surface is young for a moon, crossed by long valleys with smooth floors.", "", ""},
     "No map: Voyager 2 saw only the southern half of Uranus' moons in 1986 and no global map exists. Ariel is drawn as a plain sphere with one average brightness."},
    {"umbriel",
     {"About 1,170 km across, the darkest of Uranus' large moons.",
      "Its old surface is covered in craters. A bright ring called Wunda, 131 km wide, lies on the floor of a crater near its equator.", "", ""},
     "No map: Voyager 2 saw only the southern half of Uranus' moons in 1986 and no global map exists. Umbriel is drawn as a plain sphere with one average brightness."},
    {"titania",
     {"Uranus' largest moon, about 1,580 km across.",
      "Faults and canyons up to 1,500 km long cross its surface.",
      "It is named after the queen of the fairies in Shakespeare's A Midsummer Night's Dream.", ""},
     "No map: Voyager 2 saw only the southern half of Uranus' moons in 1986 and no global map exists. Titania is drawn as a plain sphere with one average brightness."},
    {"oberon",
     {"The outermost of Uranus' large moons, about 1,520 km across.",
      "Its old surface is heavily cratered, and some craters have dark floors.",
      "It is named after the king of the fairies in Shakespeare's A Midsummer Night's Dream.", ""},
     "No map: Voyager 2 saw only the southern half of Uranus' moons in 1986 and no global map exists. Oberon is drawn as a plain sphere with one average brightness."},
}};

// nullptr for a name that has no entry
inline const BodyFacts* body_facts(std::string_view name) {
  for (const BodyFacts& f : kBodyFacts) if (f.name == name) return &f;
  return nullptr;
}

struct ProbeFacts {
  std::string_view key;
  std::string_view purpose;
  std::array<std::string_view, 3> findings;
  std::array<std::string_view, 2> curiosities;
  std::string_view status;
};

inline constexpr std::array<ProbeFacts, 7> kProbeFacts = {{
    {"voyager1",
     "Launched to study Jupiter and Saturn up close, then continue outward to explore the edge of the Sun's magnetic bubble (the heliosphere) and interstellar space.",
     {"Discovered active sulfur volcanoes on Jupiter's moon Io and a thin ring around Jupiter (1979).",
      "Revealed Saturn's complex ring structure and Titan's thick nitrogen haze (1980).",
      "Became the first human-made object to enter interstellar space (August 2012)."},
     {"In 1990 it turned its camera back from 6 billion km to capture the 'Pale Blue Dot' portrait of Earth.",
      "Carries the Golden Record, a gold-plated copper disc of Earth's sounds, music and greetings, and still phones home on ~20 W of radio power."},
     "Still operating on decaying plutonium-238 RTGs, more than 160 au from the Sun."},
    {"voyager2",
     "Took advantage of a rare 176-year alignment of the outer planets to perform the 'Grand Tour' of Jupiter, Saturn, Uranus and Neptune, before heading into interstellar space.",
     {"Still the only spacecraft ever to visit Uranus (1986) and Neptune (1989), discovering 11 moons at Uranus and 6 at Neptune.",
      "Observed active nitrogen geysers on Neptune's moon Triton and the Great Dark Spot storm.",
      "Crossed the heliopause into interstellar space in November 2018."},
     {"Launched 16 days before Voyager 1, but took a slower trajectory so it could visit all four giant planets.",
      "Like Voyager 1, it carries a Golden Record and communicates across more than 18 light-hours via NASA's Deep Space Network."},
     "Still operating in interstellar space, heading south of the ecliptic plane."},
    {"newhorizons",
     "Built to make the first close-up reconnaissance of the Pluto-Charon system and then explore an ancient icy world deeper in the Kuiper Belt.",
     {"Revealed Pluto's vast nitrogen-ice plain (Sputnik Planitia, the bright 'heart'), water-ice mountains and thin blue haze (July 2015).",
      "Discovered Charon's dark reddish north pole (Mordor Macula) and giant canyon system.",
      "Flew past the contact-binary Kuiper Belt object Arrokoth (2019), the most distant world ever visited."},
     {"Left Earth at 16.26 km/s, passing the Moon's orbit in just 9 hours and reaching Jupiter in 13 months.",
      "Carries a small portion of the ashes of Clyde Tombaugh, who discovered Pluto in 1930."},
     "Cruising through the outer Kuiper Belt, measuring the dust and plasma environment."},
    {"parker",
     "Designed to 'touch the Sun' by flying directly through the solar corona to uncover why it is hundreds of times hotter than the solar surface and how the solar wind is accelerated.",
     {"Became the first spacecraft to fly inside the Sun's Alfven critical surface (the true corona) in April 2021.",
      "Discovered magnetic 'switchbacks' (sudden S-shaped kinks in the solar magnetic field) that help energise the solar wind.",
      "Used seven Venus gravity assists to tighten its orbit to within 6.1 million km of the solar surface."},
     {"The fastest human-made object in history, peaking near 692,000 km/h (about 192 km/s) at perihelion.",
      "Protected by an 11.4 cm carbon-composite heat shield that faces ~1,400 C while keeping the instruments near room temperature."},
     "In its close solar science orbits; ephemeris in the app runs through 2030-01-01."},
    {"jwst",
     "The premier infrared space observatory, stationed in a halo orbit around the Sun-Earth L2 point (1.5 million km beyond Earth) to see the first galaxies, star nurseries and exoplanet atmospheres.",
     {"Detected the earliest and most distant galaxies ever observed, shining less than 300 million years after the Big Bang.",
      "Measured detailed chemical spectra (water, CO2, methane) in the atmospheres of distant exoplanets.",
      "Imaged star-forming dust pillars and planetary rings in sharp mid- and near-infrared detail."},
     {"Its 6.5 m primary mirror consists of 18 gold-coated beryllium hexagons that unfolded in space like origami.",
      "A five-layer tennis-court-sized sunshield keeps the telescope below -220 C (and MIRI at -266 C) while the sunlit side reaches ~85 C."},
     "Operating at Sun-Earth L2; ephemeris in the app runs through 2031-11-16."},
    {"iss",
     "A permanently crewed orbital laboratory ~420 km above Earth, built by five space agencies to study microgravity biology, materials, Earth observation and long-duration human spaceflight.",
     {"Continuously inhabited by rotating international crews since November 2000.",
      "Hosted thousands of microgravity experiments in medicine, fluid physics, combustion and Earth climate monitoring.",
      "Demonstrated closed-loop water recycling and life-support systems essential for future deep-space missions."},
     {"Orbits Earth roughly every 92 minutes (~7.66 km/s), so astronauts see 16 sunrises and 16 sunsets every day.",
      "Spans 109 metres end-to-end with a pressurised volume comparable to a six-bedroom house, assembled across more than 40 flights."},
     "In active Low Earth Orbit; tracked via CelesTrak TLEs and SGP4."},
    {"hubble",
     "A 2.4-metre optical and ultraviolet space telescope placed above Earth's blurring atmosphere to measure the expansion of the universe, galaxy evolution and planetary weather.",
     {"Pinned down the Hubble constant (cosmic expansion rate) and helped confirm that the expansion is accelerating under dark energy.",
      "Captured the Hubble Deep Field images, revealing thousands of infant galaxies in seemingly empty patches of sky.",
      "Confirmed supermassive black holes in galactic cores and tracked storms on Jupiter, Saturn and Pluto's moons."},
     {"Serviced five times in orbit by Space Shuttle astronauts (1993-2009), starting with corrective optics to fix its spherical mirror flaw.",
      "Has made well over 1.6 million observations since 1990 from Low Earth Orbit (~465 km altitude in 2026)."},
     "Still observing in Low Earth Orbit; tracked via CelesTrak TLEs and SGP4."},
}};

inline const ProbeFacts* probe_facts(std::string_view key) {
  for (const ProbeFacts& f : kProbeFacts) if (f.key == key) return &f;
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
