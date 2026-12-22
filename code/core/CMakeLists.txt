add_library(ohop_core INTERFACE)
target_include_directories(ohop_core INTERFACE include)
target_compile_features(ohop_core INTERFACE cxx_std_20)

# EXR reader: the heavy dependency stays out of the INTERFACE ohop_core; whoever reads EXR links ohop_exr
add_library(ohop_exr STATIC src/exr_loader.cpp ${tinyexr_SOURCE_DIR}/tinyexr.cc ${tinyexr_SOURCE_DIR}/deps/miniz/miniz.c)
target_include_directories(ohop_exr PUBLIC include PRIVATE ${tinyexr_SOURCE_DIR} ${tinyexr_SOURCE_DIR}/deps/miniz)
target_compile_features(ohop_exr PUBLIC cxx_std_20)
target_compile_options(ohop_exr PRIVATE -w)  # third-party code

# image decoding (stb_image), kept out of the header-only core
add_library(ohop_img STATIC src/surface.cpp)
target_include_directories(ohop_img PUBLIC include PRIVATE ${stb_SOURCE_DIR})
target_compile_features(ohop_img PUBLIC cxx_std_20)

add_executable(ohop_core_tests tests/main.cpp tests/test_camera.cpp tests/test_kepler.cpp tests/test_timebase.cpp tests/test_bodies.cpp tests/test_orbit_camera.cpp tests/test_lighttime.cpp tests/test_ephemeris.cpp tests/test_orientation.cpp tests/test_surface.cpp tests/test_textures.cpp tests/test_relativity.cpp tests/test_trip.cpp tests/test_blackbody.cpp tests/test_eclipse_rings.cpp tests/test_nbody.cpp tests/test_route.cpp tests/test_atmosphere.cpp tests/test_pq.cpp tests/test_orbit_line.cpp tests/test_views.cpp tests/test_orbit_conic.cpp tests/test_probes.cpp tests/test_events.cpp tests/test_satellites.cpp tests/test_landmarks.cpp tests/test_craft.cpp)
target_link_libraries(ohop_core_tests PRIVATE ohop_core ohop_img doctest::doctest)
target_compile_options(ohop_core_tests PRIVATE -Wall -Wextra -ffp-contract=off)
target_compile_definitions(ohop_core_tests PRIVATE OHOP_EPH_FILE="${CMAKE_SOURCE_DIR}/../data/ephemeris/orbit-hop.obe" OHOP_PROBES_FILE="${CMAKE_SOURCE_DIR}/../data/ephemeris/probes.obe" OHOP_MOONS_FILE="${CMAKE_SOURCE_DIR}/../data/ephemeris/moons.obe" OHOP_TEXTURE_DIR="${CMAKE_SOURCE_DIR}/../data/textures" OHOP_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
add_test(NAME core COMMAND ohop_core_tests)
set_tests_properties(core PROPERTIES LABELS "needs_data")
add_test(NAME core_offline COMMAND ohop_core_tests --source-file-exclude=*test_ephemeris.cpp,*test_textures.cpp,*test_nbody.cpp,*test_orbit_line.cpp,*test_orbit_conic.cpp,*test_orientation.cpp,*test_probes.cpp,*test_events.cpp)
