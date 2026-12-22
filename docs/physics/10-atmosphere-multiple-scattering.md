---
title: "v3 block 3: atmospheres with multiple scattering"
date: 2026-12-19
tags: [orbit-hop, atmosphere, rendering, physics]
---

# v3 block 3: atmospheres with multiple scattering

Status: implemented 2026-12-19 (task t-016c6e29). Supersedes the "Atmospheres" section of 05-rings-eclipses-atmospheres, which drew single scattering only.

## What changed
- **Two lookup tables per body with an atmosphere (Earth, Mars, Venus, Titan), built on the CPU at start-up** (four bodies in parallel, 261 ms):
  - Transmittance 256 x 64, in Bruneton's 2017 parameterisation. It stores the optical depth, so bilinear interpolation runs on the exponent. Storing T itself gave 2 % on Titan's thick haze; τ gives 0.25 % on Earth and 0.49 % on Titan.
  - Multiple scattering Ψ(r, μs) 32 x 32 (Hillaire 2020), built from 64 directions x 40 steps, with Ψ = L2 / (1 − f_ms).
- **The shader's view ray** takes 16 steps, each integrated analytically for its constant medium. Steps shrink towards the ground on rays that end there, because Earth's aerosols (1.2 km scale height) fell inside one 6 km step. Per step: the Sun's transmittance from the LUT, the true Rayleigh and Mie phases, and σs·Ψ for every order beyond the first. The direct sunlight on the surface is multiplied by T_sun from the same LUT.
- **Earth:**
  - Ozone: a tent layer 10–40 km, peaking at 25 km; Bruneton's cross-sections.
  - Aerosol absorption: extinction = scattering / 0.9.
- **One change to Hillaire's f_ms:** the series also counts the ground. A ray that meets the ground returns A·T of the isotropic unit field. Without it, every order that bounces off the ground was lost: Venus's white cloud deck returned 0.44 of the Monte Carlo's I/F, and 0.66–0.85 with the ground counted.
- **Similarity relation (δ-isotropic, van de Hulst) for Mars and Titan.** Hillaire's isotropic field sends back up the forward-scattered diffuse light, which really travels downwards:
  - Mars plain: 3x the Monte Carlo over a black ground. Over a bright ground it misses the ground's light that the dust scatters forward towards the sky.
  - With similarity, the forward fraction g of the Mie scattering counts as unscattered for the diffuse field.
  - The surface term keeps the true transmittances: scaling those too overshot by 30–67 %.
  - Venus, over a bright deck, is closer without similarity.
- **Ground albedo per channel.** Mars uses the mean of its drawn map (linear, scaled to 0.25 like the shader); Venus 1 (the cloud deck); Titan 0.2; Earth 0.3.

## Fitted and measured optical properties
| Body | What | Source | Result |
|---|---|---|---|
| Titan | haze absorption per channel, fitted to the full-disc albedo | Karkoschka 1994 (Icarus 111), PDS Atmospheres node file, means over 600–700 / 500–600 / 400–500 nm: 0.2735 / 0.2198 / 0.1295 | CPU within 0.02 %, GPU disc within 0.3 % of CPU. v2's hand-set haze gave R/B 16 once every order was counted |
| Venus | haze absorption in G and B, fitted to the colour ratios | Mallama, Krobusek & Pavlov 2017 (Icarus 282) Table 7: R 0.708, V 0.689, B 0.658 | ratios to 0.001; the absolute level, not fitted, is 0.953 of the published value |
| Mars | dust: τ 0.5 (red); ω 0.965 / 0.904 / 0.824; extinction 1 / 0.981 / 0.965 | Vincendon et al. 2015 (Icarus 251, arXiv 1407.2831) Fig. 2, from Wolff et al. 2009 refractive indices; mean of r_eff 1.2 and 1.8 µm | v2 had scattering only, falling from red to blue: a grey veil once every order was counted |

## Evidence (all in tests)
- **Monte Carlo oracle** (`core/tests/atmosphere_mc.hpp`): every order, a forced first collision, next-event estimation, exact phase sampling, Russian roulette, a Lambert ground. Fixed along the way: the HG inversion divided by g, so g = 0 lost every order after the first (only a test variant used g = 0).
- **Earth, in-scatter vs Monte Carlo with the renderer's 16 steps:** within 4 % (nadir and limb, Sun at 0/40/80°). In the Monte Carlo the total radiance at the disc centre is 81 % surface.
- **Total radiance at the disc centre vs Monte Carlo** (surface + in-scatter, worst channel):

  | Body | Error |
  |---|---|
  | Mars | −14.5 % (0°) to −1 % |
  | Titan | +7 % (40°), +18 % (70°) |
  | Venus | within 7.5 % |

  The other method (similarity on or off) misses by 39–45 %, and the test requires it to fail.
- **Limb e-fold on the GPU:** 7.80 km against 8.005 km = H(1 + H/2R). The Monte Carlo gives 7.976 ± 0.028 km. The −2.5 % comes from Ψ's dependence on height (the LUT is +2.4 % at 45 km and −3.2 % at 75 km).
- **GPU vs CPU:** Earth, 9214 pixels, worst 0.1 %. Titan's disc at full phase on the GPU equals the CPU geometric albedo within 0.3 %. Without absorption Titan's disc must be grey (R/B 0.99), so the test cannot pass on a grey disc.

## Cost (`tools/bench.sh`, scene pass, same session)
| Scene | AMD iGPU 1080p, before → after | RTX 5080 4K, before → after |
|---|---|---|
| earth-3R | 15.54 → 14.03 ms | 4.07 → 4.71 ms |
| earth-limb | 34.65 → 29.40 ms | 1.83 → 2.04 ms |

The iGPU gains 10–15 %. The RTX loses 0.2–0.6 ms at 4K: the old 16 x 6 exponentials suited its arithmetic, while the new loop does two texture fetches per step.

## Limitations (known, measured)
- **Hillaire's estimate is isotropic.** For Earth it is within a few % of the Monte Carlo. For the hazes, the per-body choice of method keeps the disc centre within 15 % (20 % at a 70° sun).
- **Mars looks hazy.** At τ 0.5 the Monte Carlo puts 56 % of the light at the disc centre (40° sun) in the in-scatter, so the surface's contrast is low. τ 0.5 is a moderately dusty sky; clear-season values are lower. A seasonal τ is a separate idea (tasksd inbox).
- **Mars's map is colour-enhanced.** The bare disc of `8k_mars.jpg` has R/G 3.2; Mallama's Mars has R/V 1.69. The disc's geometric albedo with the dust is 0.237 / 0.085 / 0.060, against 0.288 / 0.170 / 0.088 published. That is the map, not the atmosphere: a separate idea.
- **Venus's absolute level is 5 % low** (not fitted). Its structure (Mie 4 km scale height, g 0.6) is representative, not fitted.
- **The RTX scene pass is 0.2–0.6 ms slower at 4K** (see above).

## References
- S. Hillaire, "A Scalable and Production Ready Sky and Atmosphere Rendering Technique", EGSR 2020 (Computer Graphics Forum 39(4)).
- E. Bruneton, "A Qualitative and Quantitative Evaluation of 8 Clear Sky Models", IEEE TVCG 2017 (parameterisation and Earth constants).
- E. Karkoschka, "Spectrophotometry of the Jovian Planets and Titan at 300- to 1000-nm Wavelength", Icarus 111 (1994) 174–192.
- A. Mallama, B. Krobusek, H. Pavlov, "Comprehensive wide-band magnitudes and albedos for the planets", Icarus 282 (2017) 19–33.
- M. Vincendon et al., "Mars Express measurements of surface albedo changes over 2004–2010", Icarus 251 (2015), arXiv:1407.2831; M. J. Wolff et al., JGR 114 (2009) E00D04.
- H. C. van de Hulst, *Multiple Light Scattering* (1980): the similarity relations.
