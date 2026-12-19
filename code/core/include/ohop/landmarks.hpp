#pragma once
// Historic and active surface missions (Moon, Mars, Venus, Titan): planetocentric coordinates + IAU body orientation + date filtering.
// 100% offline C++20; all strings strictly plain ASCII for the embedded Latin font.
#include <array>
#include <cmath>
#include <string_view>

#include "bodies.hpp"
#include "orientation.hpp"
#include "timebase.hpp"

namespace ohop::landmarks {

struct Landmark {
  std::string_view key, name, body, agency, site;
  double lat_deg, lon_east_deg;  // planetocentric latitude, east-positive longitude
  int year, month, day;          // landing / touchdown date (UTC)
  std::string_view purpose;
  std::array<std::string_view, 3> findings;
  std::array<std::string_view, 2> curiosities;
  std::string_view status;
};

inline const std::array<Landmark, 14>& catalogue() {
  static constexpr std::array<Landmark, 14> c = {{
      {"apollo11", "Apollo 11", "moon", "NASA", "Mare Tranquillitatis", 0.6741, 23.4730, 1969, 7, 20,
       "First crewed mission to land on the Moon and return lunar samples to Earth.",
       {"Confirmed basaltic lava plains formed billions of years ago and measured moonquakes via a deployed seismometer.",
        "Returned 21.5 kg of lunar rock and soil that unlocked the Moon's formation history and early bombardment.",
        "Placed a laser retroreflector that Earth observatories still bounce pulses off today."},
       {"Neil Armstrong and Buzz Aldrin spent 21 hours 36 minutes on the lunar surface while Michael Collins orbited above.",
        "The Eagle lander touched down with less than 30 seconds of hover fuel remaining."},
       "Historic landing site (1969); Tranquility Base."},

      {"apollo15", "Apollo 15", "moon", "NASA", "Hadley-Apennine", 26.1322, 3.6339, 1971, 7, 30,
       "First extended Apollo 'J-mission' designed for deep geological fieldwork along a sinuous lunar rille and mountain front.",
       {"Found the 'Genesis Rock', a 4.1-billion-year-old anorthosite crust sample from the Moon's early magma ocean.",
        "Explored Hadley Rille, an ancient collapsed lava channel carving beside the Montes Apenninus range.",
        "Measured heat flow from the Moon's interior and orbital gamma-ray composition maps."},
       {"First mission to drive the electric Lunar Roving Vehicle (27.9 km driven across three EVAs).",
        "Commander Dave Scott famously dropped a falcon feather and a geological hammer together to confirm Galileo's free-fall law."},
       "Historic landing site (1971); Hadley-Apennine."},

      {"apollo17", "Apollo 17", "moon", "NASA", "Taurus-Littrow", 20.1908, 30.7717, 1972, 12, 11,
       "Final Apollo lunar landing and the first to include a trained professional geologist on the surface crew.",
       {"Discovered tiny orange glass beads formed in explosive volcanic fire fountains 3.64 billion years ago.",
        "Returned 110.5 kg of rocks, the largest sample haul of any Apollo flight.",
        "Sampled highland massifs and valley-floor basalts spanning nearly a billion years of lunar history."},
       {"Harrison Schmitt and Eugene Cernan drove 35.9 km in the rover and spent 75 hours on the Moon.",
        "Still the most recent time humans walked on another world."},
       "Historic landing site (1972); Taurus-Littrow valley."},

      {"change4", "Chang'e 4", "moon", "CNSA", "Von Karman Crater (far side)", -45.4446, 177.5991, 2019, 1, 3,
       "Humanity's first soft landing on the Moon's far side, probing deep lunar mantle material inside South Pole-Aitken Basin.",
       {"Yutu-2 rover identified subsurface minerals likely excavated from the Moon's lower crust and upper mantle.",
        "Mapped layered basalt and ejecta down to 40 metres depth with ground-penetrating radar.",
        "Measured daily cosmic radiation doses on the lunar surface to prepare future crewed habitats."},
       {"Communicates with Earth via the Queqiao relay satellite orbiting the Earth-Moon L2 point.",
        "Tested low-frequency radio astronomy shielded from Earth's radio noise by the entire Moon."},
       "Active/dormant surface mission on the lunar far side since January 2019."},

      {"chandrayaan3", "Chandrayaan-3", "moon", "ISRO", "Statio Shiv Shakti", -69.3730, 32.3190, 2023, 8, 23,
       "Demonstrated precision soft landing and roving in the high southern lunar latitudes near ancient highland terrain.",
       {"Measured elemental abundances including sulfur, aluminium, calcium and iron in south polar regolith.",
        "Recorded a sharp temperature drop within just 8 cm below the lunar soil, showing strong thermal insulation.",
        "Detected a faint lunar plasma environment and tentative seismic vibration near the landing site."},
       {"Made India the fourth country to soft-land on the Moon and the first to touch down so close to the lunar south pole (~69.4 S).",
        "The Vikram lander also performed a 40 cm surprise 'hop' test before entering lunar night."},
       "Completed primary lunar day science operations in September 2023."},

      {"viking1", "Viking 1", "mars", "NASA", "Chryse Planitia", 22.2700, -47.9500, 1976, 7, 20,
       "First US spacecraft to land successfully on Mars and search directly for signs of microbial life in the soil.",
       {"Transmitted the first clear panoramic photographs from the Martian surface and tracked seasonal weather and dust storms.",
        "Found oxidized iron-rich soil with sulfur and chlorine, but no detectable complex organic molecules.",
        "Showed dramatic daily pressure and temperature swings driven by polar CO2 condensation."},
       {"Viking 1 Lander operated for over six years (2,245 sols) until an accidental command ended communications in 1982.",
        "Its landing site was officially named the Thomas Mutch Memorial Station."},
       "Historic landing site (1976); first long-term Martian weather station."},

      {"pathfinder", "Pathfinder & Sojourner", "mars", "NASA", "Ares Vallis", 19.1300, -33.2200, 1997, 7, 4,
       "Proved low-cost airbag landing technology and deployed the first wheeled rover ever to drive on another planet.",
       {"Found rounded pebbles and layered rocks deposited by ancient catastrophic floods sweeping out of Ares Vallis.",
        "Measured dust devils crossing the plains and dust suspended constantly in the thin Martian sky.",
        "Analyzed basaltic-andesitic rocks nicknamed Barnacle Bill and Yogi with Sojourner's alpha proton X-ray spectrometer."},
       {"Sojourner was microwave-oven-sized (10.6 kg) and drove 100 metres over 83 sols.",
        "Bounced 16 times inside deflated airbags before coming to rest upright."},
       "Completed mission in September 1997."},

      {"spirit", "Spirit (MER-A)", "mars", "NASA", "Gusev Crater", -14.5700, 175.4700, 2004, 1, 4,
       "Scouted Gusev Crater for geological evidence of past liquid water and habitable ancient environments.",
       {"Found silica-rich soils and carbonate-bearing outcrops in the Columbia Hills formed by ancient hot springs.",
        "Imaged dozens of dust devils racing across Gusev plains and tracked seasonal frost.",
        "Showed that Gusev's floor was paved by basalt lava flows rather than lake sediments until it climbed into older hills."},
       {"Designed for a 90-sol mission, Spirit lasted over six years and drove 7.73 km.",
        "Continued operating as a stationary science platform until losing power in a soft sand trap in 2010."},
       "Historic rover mission (2004-2010); Gusev Crater."},

      {"opportunity", "Opportunity (MER-B)", "mars", "NASA", "Meridiani Planum", -1.9500, -5.5300, 2004, 1, 25,
       "Explored Meridiani Planum to read orbital hematite signatures and search for signs of ancient acidic and neutral groundwater.",
       {"Discovered tiny hematite spheres ('blueberries') and cross-bedded sulfates proving Meridiani was once soaked by liquid water.",
        "Found bright gypsum and clay veins along Endeavour Crater rim pointing to near-neutral, potentially habitable ancient water.",
        "Documented several iron-nickel meteorites resting undisturbed on the Martian plain."},
       {"Drove a marathon-plus off-world record of 45.16 km over 14.5 years from a 90-sol design.",
        "Fell silent during the planet-encircling 2018 global dust storm; NASA concluded its mission in February 2019."},
       "Historic rover mission (2004-2018); Endurance to Endeavour Crater."},

      {"curiosity", "Curiosity", "mars", "NASA", "Gale Crater", -4.5895, 137.4417, 2012, 8, 6,
       "Assessed whether ancient Mars ever offered persistent, habitable freshwater lakes and organic carbon chemistry.",
       {"Proved Gale Crater held freshwater lakes and streams for millions of years with all key chemical ingredients for life.",
        "Detected diverse organic carbon molecules in 3.5-billion-year-old mudstones and seasonal spikes of background methane.",
        "Climbing Mount Sharp revealed how Mars transitioned from wet clay-rich lakes to drier sulfate-dominated deserts."},
       {"Touchdown used the novel rocket-powered 'sky crane' tether because Curiosity's 899 kg mass was too heavy for airbags.",
        "Runs on a plutonium-238 radioisotope generator instead of solar panels, unaffected by dust storms."},
       "Active rover climbing Aeolis Mons (Mount Sharp) in Gale Crater."},

      {"insight", "InSight", "mars", "NASA", "Elysium Planitia", 4.5024, 135.6234, 2018, 11, 26,
       "First dedicated geophysical lander on Mars, listening to seismic waves to measure the planet's crust, mantle and core.",
       {"Detected over 1,300 marsquakes (including meteorite impacts), revealing a thick 40-70 km crust.",
        "Pinned down the radius of Mars's liquid iron-rich core (~1,830 km) enriched with lighter elements like sulfur and oxygen.",
        "Measured subtle wobbles in Mars's spin to confirm the core remains completely molten."},
       {"Carried a German-built burrowing heat probe ('the mole') that struggled against unusually crusty 'duricrust' soil.",
        "Ended operations in December 2022 after dust covered its solar arrays."},
       "Completed geophysical mission (2018-2022); Elysium Planitia."},

      {"perseverance", "Perseverance & Ingenuity", "mars", "NASA", "Jezero Crater", 18.4447, 77.4508, 2021, 2, 18,
       "Searching for ancient biosignatures in an ancient river delta and caching sealed core samples for future return to Earth.",
       {"Confirmed Jezero Crater hosted an ancient lake and delta fan that deposited fine-grained clays and carbonates.",
        "Ingenuity helicopter proved powered aerodynamic flight is possible in Mars's ultra-thin (~1% Earth) air across 72 flights.",
        "MOXIE instrument successfully generated breathable oxygen directly from Martian CO2 atmosphere."},
       {"Carries microphones that recorded the first real audio of Martian wind gusts, rover wheels and dust devils.",
        "Ingenuity was planned for 5 test flights over 30 days and flew 72 times across nearly three years."},
       "Active rover exploring Jezero Crater rim."},

      {"venera13", "Venera 13", "venus", "USSR", "Phoebe Regio", -7.5000, 303.0000, 1982, 3, 1,
       "Titanium pressure-vessel lander sent to photograph Venus's scorching ground and analyze surface basalt composition.",
       {"Captured the first colour panoramas of the surface of Venus under thick orange-filtered sunlight (~457 C, 89 atm).",
        "X-ray fluorescence analysis of drilled soil matched terrestrial alkaline basalt lavas.",
        "Microphones recorded wind and landing sounds in Venus's supercritical CO2 lower atmosphere."},
       {"Designed to survive 32 minutes in oven-crushing conditions, it lasted 127 minutes before electronics failed.",
        "Its lens cap famously popped off directly beneath its soil-sampling arm, spoiling the compressibility test."},
       "Historic lander (1982); survived 127 minutes on Venus."},

      {"huygens", "Huygens", "titan", "ESA / NASA", "Shangri-La (near Adiri)", -10.2000, 167.6000, 2005, 1, 14,
       "Detached from Cassini to parachute through Titan's orange smog and make the most distant landing in the outer Solar System.",
       {"Revealed dendritic drainage channels, riverbeds and pebble-strewn plains carved by liquid methane rain.",
        "Measured methane humidity near the surface and photographed rounded water-ice cobbles tinted orange by tholins.",
        "Tracked super-rotating upper winds reaching 120 m/s during its 2 h 27 min descent."},
       {"Transmitted data for 72 minutes from the -179 C surface after touchdown until Cassini dipped below the horizon.",
        "Still holds the record for the farthest landing from Earth (1.2 billion km, at Saturn)."},
       "Historic landing site (2005); most distant landing ever achieved."},
  }};
  return c;
}

inline time::Epoch landing_epoch(int idx) {
  const Landmark& lm = catalogue()[size_t(idx)];
  return time::from_calendar(lm.year, lm.month, lm.day, 0, 0, 0.0);
}

inline bool exists_at(int idx, const time::Epoch& t) {
  if (idx < 0 || idx >= int(catalogue().size())) return false;
  return time::diff(t, landing_epoch(idx)) >= 0.0;
}

inline Vec3 surface_normal_body(int idx) {
  const Landmark& lm = catalogue()[size_t(idx)];
  const double lat = lm.lat_deg * orient::kDeg;
  const double lon = lm.lon_east_deg * orient::kDeg;
  const double clat = std::cos(lat);
  return {clat * std::cos(lon), clat * std::sin(lon), std::sin(lat)};
}

inline bool surface_normal_icrf(int idx, const time::Epoch& t, Vec3& out) {
  if (idx < 0 || idx >= int(catalogue().size())) return false;
  const int oi = orient::find(catalogue()[size_t(idx)].body);
  if (oi < 0) return false;
  out = orient::body_to_icrf(oi, t).apply(surface_normal_body(idx));
  return true;
}

inline bool position_icrf(int idx, const time::Epoch& t, Vec3& out_pos, Vec3& out_normal) {
  if (!exists_at(idx, t)) return false;
  const Landmark& lm = catalogue()[size_t(idx)];
  const int bi = bodies::find(lm.body);
  if (bi < 0 || !surface_normal_icrf(idx, t, out_normal)) return false;
  const double R = bodies::catalogue()[size_t(bi)].radius;
  out_pos = bodies::position(bi, t) + R * out_normal;
  return true;
}

}  // namespace ohop::landmarks
