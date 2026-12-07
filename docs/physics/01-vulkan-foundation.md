# P1: Vulkan foundation (2026-11-23)

## Frame structure
1. **Scene pass** (`shaders/scene.frag`): full-screen triangle; each pixel builds a ray from the camera basis (`tan(fov/2)`, aspect), intersects the sphere analytically (stable root `t = c / (-b + sqrt(b^2 - c))`, no cancellation because `b < 0`), shades Lambert (albedo x irradiance x max(n.sun, 0)) and falls back to the sky map. Output RGBA16F, linear, scene-referred.
2. **Tone-map pass** (`shaders/tonemap.frag`): `texelFetch` of the HDR image, multiply by exposure, clip, sRGB OETF, into B8G8R8A8_UNORM. No aesthetic curve (physical default; aesthetic controls come later and are labelled).

Units: everything uploaded in sphere radii, camera position relative to the body (double on the CPU, float on the GPU). Image convention: x right, y down; basis `right x up = -fwd` (right-handed; it was mirrored until P3, see notes/physics/03-real-positions.md).

## Sky map
`data/sky/starmap_2020_8k.exr` (NASA SVS Deep Star Maps 2020, a symlink to the black-hole-sim copy; credit NASA/Goddard SVS, Gaia DR2 ESA/Gaia/DPAC). ICRF equirectangular: `u = 0.5 - RA/2pi` (RA 0h at the centre), `v = 0.5 - dec/pi`. RGBA16F texture with a full mip chain built by blits; sampler: linear, REPEAT in u, CLAMP in v. LOD = `log2(pixel_angle / texel_angle)` with the equatorial texel angle `2pi/w` (a simplification: near the poles texels are smaller in angle, so the sky is slightly over-blurred there). Sky gain default 30 is in **arbitrary units** until the P4 colour work.

## Run
```bash
./build/app/orbit-hop --selftest                       # headless checks, validation on
./build/app/orbit-hop --shot out.png --dist 3 --az 30 --el 20 --fov 40
./build/app/orbit-hop [--watch-shaders] [--mailbox]    # window: drag orbit, wheel zoom, Esc
./build/app/orbit-hop --window-shot out.png            # window contents incl. the UI, then exit
./build/app/orbit-hop --selftest-window 100            # opens a window briefly: 100 swapchain recreations
OHOP_VERBOSE=1 ...                                     # swapchain and frame diagnostics
```
`ctest` runs `core` and `gpu_selftest`; the window stress is `ctest -C window` (it opens a window).

## Gates (omarchy, RTX 5080)
| Gate | Result |
|---|---|
| sphere radius matches `f tan(asin(R/d))` to 0.5 px | 7 cases, `abs(diff) <= 0.039 px` |
| 100 resizes without validation errors | 100 recreations, 200 frames, 0 errors, 0 warnings |
| Mac build with MoltenVK | **open** (needs the Mac) |

## Gotchas
- `ptrace_scope=1`: attach with gdb is denied; start the program under gdb and send SIGINT.
- With FIFO presentation, a compositor that sends no frame callbacks starves `vkAcquireNextImageKHR` after the swapchain's images are all presented. All waits are bounded (250 ms); `--window-shot` uses MAILBOX.
- `-Wextra` flags the Vulkan `{sType}` init idiom: `-Wno-missing-field-initializers` for gfx and app only.
- `vk-bootstrap` takes `Vulkan::Headers` from `find_package(Vulkan)`; do not also set `VK_BOOTSTRAP_VULKAN_HEADER_DIR`.
- Dear ImGui 1.93: dynamic rendering through `InitInfo.PipelineInfoMain.PipelineRenderingCreateInfo`; volk through `IMGUI_IMPL_VULKAN_USE_VOLK`.
