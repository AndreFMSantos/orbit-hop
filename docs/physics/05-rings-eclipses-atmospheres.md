# P5a: rings, eclipses, atmospheres, post-processing

Status: implemented 2026-11-23. GPU checks ran on the AMD iGPU (RADV, Vulkan 1.4) because the RTX 5080 had no free memory at the time (15.9 of 16.3 GB held by the desktop session); the RTX run of the full selftest is still to be repeated.

## Eclipses (`eclipse.hpp`, `scene.frag`)
The fraction of the Sun's disc left visible from a point is `1 - overlap(a_sun, a_occ, delta) / (pi a_sun^2)` with the two discs on the sky. The occluders of a body are its parent, its moons and the other moons of its planet (up to six per body, positions at the emission time of the light we see). The same function shadows rings (the planet casts its shadow on them) and the planet gets the rings' shadow (`exp(-tau/mu_s)` along the sun ray).
- **Oracles.** Disc overlap against brute-force integration (40 random cases, plus the huge-occluder regime); the umbra length from similar triangles (373,000 km, published 375,000); and the real thing: at 2026-08-12 17:47:05 TDT the centre of the Moon's umbra on the Earth is at **65.3 N, 25.7 W** (NASA: 65.2 N, 25.2 W; Earth turned with UT1 = TT - 71.4 s). GPU against the CPU function on 39,757 surface pixels (33 umbra, 16,468 penumbra): worst difference 2.5e-4.
- **Bug (float cancellation, third one).** The lens formula `a^2 acos(.) + b^2 acos(.) - sqrt(.)/2` subtracts huge nearly equal terms when one disc is much bigger than the other (a planet seen from its ring: 0.3-1.2 rad against the Sun's 0.0047 rad). In float the penumbra of the rings' shadow was 2.5x too bright. Fix: when one radius is > 20x the other the large disc's edge is straight on the small disc's scale, and the overlap is a circular segment. Tested against brute force at b/a = 64 to 255.

## Rings (`rings.hpp`)
Thin slabs in the equatorial plane with a radial optical-depth profile from the published boundaries: Saturn D/C/B/Cassini/A/F with the Encke gap and a procedural ripple; Uranus' ten narrow rings with the epsilon ring; Neptune's Galle, Le Verrier, Arago and Adams. Radiance: same side as the Sun `A E mu_s (1 - exp(-tau (1/mu_s + 1/mu_v)))` (thick limit: a Lambert surface of albedo A, directional albedo never above A, tested), opposite side the forward-scattered `A E mu_s / (mu_s - mu_v) (exp(-tau/mu_s) - exp(-tau/mu_v))` with a stable midpoint form near mu_s = mu_v. The slab attenuates what is behind it (planet, sky); the planet hides the rings behind it. Not a fit to Cassini phase curves.
- **Oracle.** Pixel by pixel against the same model in double (30,000 random pixels per case, skipping the limb and pixels within 1.5 px of an edge): face-on 0.1 %, oblique with the planet's shadow 6 %, unlit side 21 % in the penumbra only (all within the stated slack).
- On the unlit side the B ring is black and the thin rings glow: the opposite of the lit side, as in the Cassini images taken from the shadowed face.

## Atmospheres (`atmosphere.hpp`)
Single scattering (Rayleigh + Mie, 16 samples along the view ray, 6 along the sun ray, planet shadow included), Earth (Bruneton & Neyret / Nishita coefficients), Mars (thin CO2, dust optical depth ~0.5), and representative hazes for Venus and Titan. 
- **Oracles.** Vertical Rayleigh optical depth against `beta H` (0.108 for green at sea level), the blue zenith and red horizon sun, the limb glow falling off with the scale height, and the GPU against the CPU integrator on 9,214 pixels (worst 0.1 %).
- Earth's clouds raise the albedo (map from Solar System Scope), city lights appear on the night side (`--body earth --phase 90`).

## Post-processing
- **Sun limb darkening** `L(mu) = L_mean (1 - 0.6 (1 - mu)) / 0.8`: disc flux preserved to 0.04 %, centre 1.249, limb 0.69 (test with the Sun at 1000 radii; at finite distance the mean mu is not 2/3).
- **Bloom** (aesthetic, off by default): a share of a wide blur of the image from the mip chain. Uniform fields are untouched; a bright spot spreads.
- **HDR10**: BT.709 -> BT.2020, 203 nits paper white, PQ (ST 2084) into a 16-bit target; GPU against the CPU encoder within 7e-5 code values at five radiances; `--hdr10` writes 10-bit HEVC tagged bt2020/smpte2084.

## Findings
- An image view with all mip levels cannot be a colour attachment: the mip chain for the bloom needs a single-level view for rendering (found by the validation layers on the first run).
- The sky-map lookups failed their float tolerance on the AMD iGPU (6 checks) while the RTX had passed: RADV's `asin` is imprecise near the poles (the declination). The fix works everywhere: declination = `atan2(z, hypot(x, y))` with one Newton refinement of the builtin `atan` (also used for the right ascension). All GPU checks now pass on the iGPU (selftest: 0 failures).
- A track through a body: when Jupiter is behind the Sun (conjunction, 2026-07-29) the straight line from Earth misses the Sun by 1.3e9 m, inside its 10-radius keep-out; the hop detours through a waypoint beside the Sun (the ship stops there, a second leg follows), the closest approach is 1.35e10 m and the arrival is unchanged (selftest `hop detours around the Sun`).
