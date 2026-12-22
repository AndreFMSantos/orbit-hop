#version 450
// The scene: up to 40 bodies (spheres, ray-cast analytically) and the sky, seen by an observer moving at beta through the rest frame.
//
// Rays are mapped from the observer's frame to the rest frame by the exact aberration (tan(theta/2) scales by e^eta; see core/include/ohop/
// relativity.hpp, which mirrors this and is what the selftest compares against). The bodies are placed where they were when the light that
// reaches the camera left them (the CPU solves the light time), so a ray cast in the rest frame hits the sphere as it was at emission.
// Doppler: the factor D = 1 / (gamma (1 - beta cos theta')) shifts blackbody temperatures T -> D T; the colour table (core/include/ohop/
// blackbody_colour.hpp) turns that into per-channel radiance ratios, bolometric D^4 and the Rayleigh-Jeans / Wien limits included.
// Bodies smaller than ~0.75 pixel are drawn as flux-conserving Gaussian points (solid angle pi alpha^2 / D^2).
// Object gain (S.gain.x, 1 = physical): the camera meters the object in focus, so reflected light, ring radiance, atmosphere in-scatter and unresolved
// reflective flux are multiplied by it. The Sun, the sky and the city lights are not, and the tone-map exposure stays 1.
struct Body {
  vec4 dir;    // xyz unit vector to the (retarded) centre in the rest frame, w distance
  vec4 phys;   // x radius, y albedo, z emitted radiance (0 = reflective), w blackbody temperature of the light, K
  vec4 sun;    // xyz unit vector from the body to the Sun, w irradiance relative to 1 au
  vec4 obs;    // xyz direction of the centre in the observer frame, w Doppler factor there
  vec4 occ[6]; // spheres that can shadow this body: xyz centre relative to its centre (m), w radius (m), 0 = unused
  vec4 atm0;   // Rayleigh scale height (m), Mie scale height (m), top above the surface (m; 0 = no atmosphere), Mie g
  vec4 atm1;   // Rayleigh scattering per metre (rgb)
  vec4 atm2;   // Mie scattering per metre (rgb)
  vec4 atm3;   // haze absorption per metre (rgb), Mie scale height: extinction only
  vec4 rot[3]; // rows of the ICRF -> body-fixed rotation (for the body's layer of the surface-map array)
  vec4 tex;    // x texel angle of the body's layer in rad (0 = none), y mean luminance of the map, z layer
  vec4 geo;    // x observed angular radius (rad), computed once per frame on the CPU; y 1 = set (0: computed here)
  vec4 atm4;   // ozone absorption per metre at the peak of its layer (rgb), w 1 + layer of the atmosphere LUTs (0 = no atmosphere)
  vec4 shape;  // semi-axes along body-fixed x y z in units of phys.x; w 1 = triaxial ellipsoid oriented by rot (Phobos, Deimos), 0 = sphere
};
struct Ring {
  vec4 pole;   // xyz unit normal of the ring plane (ICRF), w index of the body the rings belong to (-1 = unused)
  vec4 misc;   // x ring system (0 Saturn, 1 Uranus, 2 Neptune), y scattering albedo, z inner radius km, w outer radius km
};
layout(std140, binding = 0) uniform Scene {
  vec4 fwd;
  vec4 right;
  vec4 up;
  vec4 view;     // x tan(fov_y / 2), y width, z height
  vec4 skyp;     // x sky gain, y texel angle of the sky map in rad (0 = no sky), z flags: 1 aberration, 2 Doppler
  vec4 motion;   // xyz unit vector of the velocity, w rapidity eta
  vec4 motion2;  // x gamma, y 1 - beta, z beta, w number of bodies
  vec4 rot0;     // rows of the ICRF -> body-fixed rotation of the textured body
  vec4 rot1;
  vec4 rot2;
  vec4 surf;     // x texel angle of the surface texture in rad (0 = none), y index of the textured body, z mean luminance of the texture
  vec4 extra;    // x eclipses on, y night-lights radiance, z cloud strength, w Sun limb darkening on
  vec4 gain;     // x object gain: multiplies reflected light, ring and atmosphere radiance; never the Sun, the sky or city lights
  vec4 cull;     // x 1: loop over the listed bodies only (vis, motion2.w of them); 0: bodies 0..motion2.w-1
  ivec4 vis[10]; // indices of the bodies that can touch the screen (the CPU culls the rest: same image, bit for bit)
  Ring rings[4];
  Body bodies[40];
} S;
// v3 block 6: spacecraft models as analytic parts (core/include/ohop/craft.hpp; gfx/renderer.hpp CraftBlock). Own block: each stays under 16 KiB.
struct Craft {
  vec4 pos;    // xyz origin relative to the camera (m, rest frame), w bounding radius (m); 0 = unused
  vec4 sun;    // xyz unit vector to the Sun, w irradiance relative to 1 au times the visible fraction of the Sun (eclipses)
  vec4 shine;  // xyz unit vector to the planet that lights it, w that planet's mean radiance over its disc
  vec4 misc;   // x sin of the planet's angular radius (0 = none), y first part, z number of parts, w colour temperature of sunlight (K)
  vec4 flags;  // x 1 = flat value per part (index + 1, for the selftest), y 1 = shadows between parts
};
struct Part {
  vec4 c;      // xyz centre relative to the camera (m), w kind: 0 prism, 1 cylinder, 2 dish
  vec4 ex;     // xyz local axes (unit), w half extents (m)
  vec4 ey;
  vec4 ez;
  vec4 mat;    // rgb diffuse albedo, w sides of a prism
  vec4 spec;   // rgb specular reflectance at normal incidence, w Blinn-Phong exponent
};
layout(std140, binding = 11) uniform CraftBlock {
  Craft craft[2];
  Part parts[64];
} C;
layout(binding = 1) uniform sampler2D sky;
layout(binding = 2) uniform sampler2D surface;
layout(binding = 4) uniform sampler2D clouds;   // cloud cover (grey) of the textured body
layout(binding = 5) uniform sampler2D night;    // city lights of the textured body
layout(binding = 6) uniform sampler2DArray bodytex;  // surface maps of the bodies that are not in focus (2048 x 1024, one layer per catalogue index)
layout(binding = 7) uniform sampler2DArray surface_tiles;  // 4x2 tiled high-res focus surface (when (int(S.surf.w) & 1) != 0)
layout(binding = 8) uniform sampler2DArray night_tiles;    // 4x2 tiled 43K night lights (when (int(S.surf.w) & 2) != 0)
layout(binding = 9) uniform sampler2DArray atm_trans;  // per atmosphere: optical depth to the top, 256 x 64 (Bruneton 2017 parameterisation)
layout(binding = 10) uniform sampler2DArray atm_ms;    // per atmosphere: multiple-scattering luminance Psi(r, mu_s) for E = 1, 32 x 32 (Hillaire 2020)
layout(binding = 3) uniform sampler2D dop;   // 257 x 65 RGBA16F: log10 channel ratios by (D, T0), last row: log10 T0 from log2(R/B)

layout(location = 0) out vec4 outColor;

const float PI = 3.14159265358979;
const int kAberration = 1, kDoppler = 2;

bool flag(int f) { return (int(S.skyp.z + 0.5) & f) != 0; }
bool moving() { return S.motion.w != 0.0; }  // eta == 0: exactly the static pipeline (bit for bit), no aberration, Doppler 1
int body_at(int k) { return S.cull.x > 0.5 ? S.vis[k >> 2][k & 3] : k; }  // the k-th body to draw

// observer-frame direction -> rest-frame direction. tan(theta / 2) = s / (1 + c) is stable at both poles.
vec3 to_rest(vec3 d) {
  const vec3 b = S.motion.xyz;
  const float c = dot(d, b);
  const vec3 p = d - c * b;
  const float s = length(p);
  if (s < 1e-20) return c >= 0.0 ? b : -b;
  // tan(theta/2): s/(1+c) for the front hemisphere, (1-c)/s for the back (the other form loses all digits as theta -> pi)
  const float t = c >= 0.0 ? s / (1.0 + c) : (1.0 - c) / s;
  const float th = 2.0 * atan(exp(S.motion.w) * t);
  return cos(th) * b + sin(th) * (p / s);
}

// Doppler factor of a source seen in the observer-frame direction d: 1 / (gamma (1 - beta cos theta')), 1 - beta cos = (1 - beta) + 2 beta sin^2(theta'/2)
float doppler_of(vec3 d) {
  const float c = dot(d, S.motion.xyz);
  const float s2 = 0.5 * (1.0 - c);  // sin^2(theta'/2); fine away from theta' ~ 0 where the (1 - beta) term dominates anyway
  return 1.0 / (S.motion2.x * (S.motion2.y + 2.0 * S.motion2.z * s2));
}

// radiance with light of colour temperature T0 (K) Doppler-shifted by D
vec3 shift(vec3 rgb, float D, float T0) {
  if (!flag(kDoppler) || !moving()) return rgb;
  const float lD = clamp(log2(D) * 0.30102999566, -3.0, 3.0);  // log10
  const float lT = clamp(log2(T0) * 0.30102999566, 3.0, 4.69897);
  const vec2 uv = vec2(((lD + 3.0) / 6.0 * 256.0 + 0.5) / 257.0, ((lT - 3.0) / 1.69897 * 63.0 + 0.5) / 65.0);
  return rgb * pow(vec3(10.0), texture(dop, uv).rgb);
}

// the sky pixel's colour temperature from the map's R/B ratio (approximation: the real field is a mixture of spectra)
vec3 shift_sky(vec3 rgb, float D) {
  if (!flag(kDoppler) || !moving()) return rgb;
  const float q = clamp(log2((rgb.r + 1e-9) / (rgb.b + 1e-9)), -3.0, 3.0);
  const float lt = texture(dop, vec2(((q + 3.0) / 6.0 * 255.0 + 0.5) / 257.0, 64.5 / 65.0)).r;
  return shift(rgb, D, pow(10.0, lt));
}

// atan2 with one Newton correction: some GPUs (AMD RADV measured) return the builtin with ~1e-5 rad error, which is 0.013 texel of the 8k sky map
float atan2_refined(float y, float x) {
  const float th = atan(y, x);
  const float r = length(vec2(x, y));
  return r > 0.0 ? th + (y * cos(th) - x * sin(th)) / r : th;
}

// Equirectangular ICRF map: u = 0.5 - RA / 2pi (RA 0h at the centre), v = 0.5 - dec / pi. D: Doppler factor for the colour, Dgeo: the factor by which a
// pixel's angle (and the square root of its solid angle) grows in the rest frame (1 when aberration is off)
vec3 sky_color(vec3 d, float D, float Dgeo) {
  if (S.skyp.y <= 0.0) return vec3(0.0);
  const float u = 0.5 - atan2_refined(d.y, d.x) / (2.0 * PI);
  const float v = 0.5 - atan2_refined(d.z, length(d.xy)) / PI;   // declination = atan2(z, hypot(x, y)): better conditioned than asin near the poles
  const float pixel_angle = 2.0 * S.view.x / S.view.z * Dgeo;  // a pixel covers D times more rest-frame angle (solid angle scales by D^2)
  const float lod = max(log2(pixel_angle / S.skyp.y), 0.0);
  return shift_sky(S.skyp.x * textureLod(sky, vec2(u, v), lod).rgb, D);
}

// ---- eclipses (core/include/ohop/eclipse.hpp) --------------------------------------------------------------------------------------------------
const float kSunRadius = 6.957e8, kAu = 1.495978707e11;

float segment_area(float r, float s) {
  if (s >= r) return 0.0;
  if (s <= -r) return PI * r * r;
  return r * r * acos(s / r) - s * sqrt(r * r - s * s);
}

float overlap_area(float a, float b, float d) {
  if (d >= a + b) return 0.0;
  if (d <= abs(a - b)) return PI * min(a, b) * min(a, b);
  if (b > 20.0 * a) return segment_area(a, d - b);   // one disc much larger than the other: its edge is straight on the small disc's scale (the lens formula cancels)
  if (a > 20.0 * b) return segment_area(b, d - a);
  const float ca = clamp((d * d + a * a - b * b) / (2.0 * d * a), -1.0, 1.0), cb = clamp((d * d + b * b - a * a) / (2.0 * d * b), -1.0, 1.0);
  return a * a * acos(ca) + b * b * acos(cb) - 0.5 * sqrt(max(0.0, (-d + a + b) * (d + a - b) * (d - a + b) * (d + a + b)));
}

// fraction of the Sun's disc visible from P (relative to the body's centre, metres) given the sun direction/angular radius and one occluding sphere
float sun_visibility(vec3 P, vec3 sdir, float alpha_s, vec3 occ, float r_o) {
  const vec3 d = occ - P;
  const float dist = length(d);
  if (dist <= r_o) return 0.0;
  const vec3 u = d / dist;
  const float c = dot(u, sdir);
  if (c <= 0.0) return 1.0;
  const float alpha_o = asin(min(1.0, r_o / dist));
  const float delta = 2.0 * asin(clamp(0.5 * length(u - sdir), 0.0, 1.0));  // stable for small angles
  return 1.0 - overlap_area(alpha_s, alpha_o, delta) / (PI * alpha_s * alpha_s);
}

// all shadowing spheres of body i, and the rings' shadow, at the point P on (or near) it
float sun_visibility_all(int i, vec3 P, vec3 sdir, float irr) {
  if (S.extra.x < 0.5) return 1.0;
  const float d_sun = kAu / sqrt(max(irr, 1e-12));
  const float alpha_s = asin(min(1.0, kSunRadius / d_sun));
  float vis = 1.0;
  for (int j = 0; j < 6; ++j) {
    const vec4 o = S.bodies[i].occ[j];
    if (o.w <= 0.0) break;
    vis = min(vis, sun_visibility(P, sdir, alpha_s, o.xyz, o.w));
  }
  return vis;
}

// ---- rings (core/include/ohop/rings.hpp) --------------------------------------------------------------------------------------------------------
float box(float r, float lo, float hi) { return (r >= lo && r < hi) ? 1.0 : 0.0; }

float ring_tau(int id, float r) {
  if (id == 0) {
    float t = 0.02 * box(r, 66900.0, 74510.0) + 0.12 * box(r, 74510.0, 91975.0) + 1.5 * box(r, 91975.0, 117507.0) + 0.1 * box(r, 117507.0, 122053.0) +
              (0.6 - 0.58 * box(r, 133423.0, 133745.0)) * box(r, 122053.0, 136774.0) + 0.3 * box(r, 140080.0, 140280.0);
    const float ripple = 1.0 + 0.2 * sin(r / 80.0) * sin(r / 310.0);
    return t * (t > 0.2 ? ripple : 1.0);
  }
  if (id == 1) {
    return 0.3 * (box(r, 41836.0, 41838.0) + box(r, 42234.0, 42236.0) + box(r, 42569.75, 42572.25) + box(r, 44714.5, 44721.5) + box(r, 45657.5, 45664.5) +
                  box(r, 47175.25, 47176.75) + box(r, 47625.5, 47628.5) + box(r, 48297.5, 48302.5) + box(r, 50023.0, 50025.0)) + 1.0 * box(r, 51119.0, 51179.0);
  }
  return 0.0003 * box(r, 40900.0, 42900.0) + 0.005 * box(r, 53150.0, 53250.0) + 0.003 * box(r, 57150.0, 57250.0) + 0.04 * box(r, 62915.0, 62950.0);
}

// ---- atmospheres (core/include/ohop/atmosphere.hpp: integrate_lut, same algorithm, same steps) ----------------------------------------------------
// positions in planet radii, distances along the ray in radii; heights and coefficients in metres where densities are evaluated
vec3 atm_ext(int i, float hm) {  // extinction per metre at height hm
  const float oz = max(0.0, 1.0 - abs(hm - 25e3) / 15e3);
  return exp(-hm / S.bodies[i].atm0.x) * S.bodies[i].atm1.rgb + exp(-hm / S.bodies[i].atm0.y) * (S.bodies[i].atm2.rgb + S.bodies[i].atm3.rgb) + oz * S.bodies[i].atm4.rgb;
}
// transmittance from radius r (radii) along zenith cosine mu to the top of the atmosphere; 0 when the ray meets the planet
vec3 atm_trans_at(int i, float r, float mu) {
  if (r > 1.0 && mu < -sqrt(max(0.0, 1.0 - 1.0 / (r * r)))) return vec3(0.0);
  const float Rt = 1.0 + S.bodies[i].atm0.z / S.bodies[i].phys.x;
  r = min(r, Rt);
  const float H = sqrt(Rt * Rt - 1.0), rho = sqrt(max(r * r - 1.0, 0.0));
  const float d = max(0.0, -r * mu + sqrt(max(r * r * (mu * mu - 1.0) + Rt * Rt, 0.0)));
  const float dmin = Rt - r, dmax = rho + H;
  const float xmu = dmax > dmin ? (d - dmin) / (dmax - dmin) : 0.0, xr = rho / H;
  const vec2 uv = vec2(0.5 / 256.0 + xmu * (1.0 - 1.0 / 256.0), 0.5 / 64.0 + xr * (1.0 - 1.0 / 64.0));
  return exp(-textureLod(atm_trans, vec3(uv, S.bodies[i].atm4.w - 1.0), 0.0).rgb);
}
vec3 atm_ms_at(int i, float r, float mu_s) {
  const float Rt = 1.0 + S.bodies[i].atm0.z / S.bodies[i].phys.x;
  return textureLod(atm_ms, vec3(0.5 * mu_s + 0.5, (r - 1.0) / (Rt - 1.0), S.bodies[i].atm4.w - 1.0), 0.0).rgb;
}
vec3 seg_weight(vec3 ext, float dt) {  // integral of exp(-ext t) over a step of dt metres
  const vec3 x = ext * dt;
  return mix((1.0 - exp(-x)) / max(ext, vec3(1e-30)), dt * (1.0 - 0.5 * x), lessThan(x, vec3(1e-4)));
}

// ---- spacecraft (core/include/ohop/craft.hpp: hit, radiance, sphere_view_factor: the same steps) ------------------------------------------------
bool slab(vec3 k, vec3 q0, vec3 qd, inout float t0, inout float t1, inout vec3 g) {  // the half-space k . q <= 1
  const float num = 1.0 - dot(k, q0), den = dot(k, qd);
  if (den == 0.0) return num >= 0.0;
  const float tt = num / den;
  if (den < 0.0) { if (tt > t0) { t0 = tt; g = k; } }
  else t1 = min(t1, tt);
  return true;
}
// the first t > tmin where o + t d meets part k, and the unit normal there (a dish's facing the ray)
bool part_hit(int k, vec3 o_in, vec3 d, float tmin_in, out float t, out vec3 n) {
  t = 0.0;
  n = vec3(0.0, 0.0, 1.0);
  const vec3 ex = C.parts[k].ex.xyz, ey = C.parts[k].ey.xyz, ez = C.parts[k].ez.xyz;
  const vec3 h = vec3(C.parts[k].ex.w, C.parts[k].ey.w, C.parts[k].ez.w);
  const float tc = dot(C.parts[k].c.xyz - o_in, d);  // the ray's closest approach to the centre: small numbers from here on
  const vec3 rel = o_in + tc * d - C.parts[k].c.xyz;
  const float tmin = tmin_in - tc;
  const int kind = int(C.parts[k].c.w + 0.5);
  const float rb = length(h) * (kind == 0 ? 1.0 / cos(PI / C.parts[k].mat.w) : 1.0);  // a sphere about the centre that holds the part
  if (dot(rel, rel) > rb * rb) return false;  // the ray's line passes outside it
  const vec3 q0 = vec3(dot(rel, ex), dot(rel, ey), dot(rel, ez)) / h;
  const vec3 qd = vec3(dot(d, ex), dot(d, ey), dot(d, ez)) / h;
  if (kind == 2) {  // dish: x^2 + y^2 - z = 0, 0 <= z <= 1
    const float a = qd.x * qd.x + qd.y * qd.y, b = 2.0 * (q0.x * qd.x + q0.y * qd.y) - qd.z, c = q0.x * q0.x + q0.y * q0.y - q0.z;
    float r0 = -1e30, r1 = -1e30;
    if (abs(a) < 1e-15) {
      if (abs(b) > 1e-15) r0 = -c / b;
    } else {
      const float disc = b * b - 4.0 * a * c;
      if (disc < 0.0) return false;
      const float sq = sqrt(disc);
      const float qq = -0.5 * (b + (b >= 0.0 ? sq : -sq));
      r0 = qq / a;
      if (qq != 0.0) r1 = c / qq;
      if (r1 > -1e29 && r1 < r0) { const float tmp = r0; r0 = r1; r1 = tmp; }
    }
    for (int j = 0; j < 2; ++j) {
      const float r = j == 0 ? r0 : r1;
      if (r <= tmin) continue;
      const float z = q0.z + r * qd.z;
      if (z < 0.0 || z > 1.0) continue;
      const vec3 q = q0 + r * qd;
      t = r + tc;
      n = normalize((2.0 * q.x / h.x) * ex + (2.0 * q.y / h.y) * ey - (1.0 / h.z) * ez);
      if (dot(n, d) > 0.0) n = -n;
      return true;
    }
    return false;
  }
  float t0 = -1e30, t1 = 1e30;
  vec3 g = vec3(0.0);
  if (!slab(vec3(0.0, 0.0, 1.0), q0, qd, t0, t1, g) || !slab(vec3(0.0, 0.0, -1.0), q0, qd, t0, t1, g)) return false;
  if (kind == 0) {
    const int sides = int(C.parts[k].mat.w + 0.5);
    for (int j = 0; j < sides; ++j) {
      const float a = 2.0 * PI * float(j) / float(sides);
      if (!slab(vec3(cos(a), sin(a), 0.0), q0, qd, t0, t1, g)) return false;
    }
  } else {  // cylinder x^2 + y^2 <= 1
    const float a = qd.x * qd.x + qd.y * qd.y, b = q0.x * qd.x + q0.y * qd.y, c = q0.x * q0.x + q0.y * q0.y - 1.0;
    if (a < 1e-30) {
      if (c > 0.0) return false;
    } else {
      const float disc = b * b - a * c;
      if (disc <= 0.0) return false;
      const float sq = sqrt(disc);
      const float ta = (-b - sq) / a, tb = (-b + sq) / a;
      if (ta > t0) { t0 = ta; const vec3 q = q0 + ta * qd; g = vec3(q.xy, 0.0); }
      t1 = min(t1, tb);
    }
  }
  if (t0 >= t1 || t0 <= tmin) return false;
  t = t0 + tc;
  n = normalize((g.x / h.x) * ex + (g.y / h.y) * ey + (g.z / h.z) * ez);
  return true;
}
// view factor of a small surface to a sphere (Howell; see craft::sphere_view_factor)
float sphere_view_factor(float ct, float sr) {
  if (sr <= 0.0) return 0.0;
  sr = min(sr, 1.0);
  ct = clamp(ct, -1.0, 1.0);
  const float s2 = sr * sr, cr = sqrt(max(0.0, 1.0 - s2));
  if (ct >= sr) return ct * s2;
  if (ct <= -sr) return 0.0;
  const float st = sqrt(max(0.0, 1.0 - ct * ct));
  const float f = 0.5 - asin(clamp(cr / st, -1.0, 1.0)) / PI + (s2 * ct * acos(clamp(-(cr / sr) * (ct / st), -1.0, 1.0)) - cr * sqrt(max(0.0, s2 - ct * ct))) / PI;
  return max(f, 0.0);
}
// radiance of part k of craft c at P (camera-relative) with normal n facing the viewer, seen along d (shader units, before the object gain)
vec3 craft_radiance(int c, int k, vec3 P, vec3 n, vec3 d) {
  vec3 L = vec3(0.0);
  const vec3 s = C.craft[c].sun.xyz;
  const float E = C.craft[c].sun.w, cs = dot(n, s);
  if (cs > 0.0 && E > 0.0) {
    bool lit = true;
    if (C.craft[c].flags.y > 0.5) {
      const int first = int(C.craft[c].misc.y + 0.5), np = int(C.craft[c].misc.z + 0.5);
      const vec3 o = P + 1e-3 * n;
      for (int j = first; j < first + np && lit; ++j) {
        if (j == k && int(C.parts[j].c.w + 0.5) != 2) continue;
        float tt;
        vec3 nn;
        if (part_hit(j, o, s, 0.0, tt, nn)) lit = false;
      }
    }
    if (lit) {
      const vec3 hv = normalize(s - d);
      const float m = C.parts[k].spec.w;
      const float sp = (m + 8.0) / 8.0 * pow(max(dot(n, hv), 0.0), m);
      L += E * cs * (C.parts[k].mat.rgb + C.parts[k].spec.rgb * sp);
    }
  }
  if (C.craft[c].misc.x > 0.0 && C.craft[c].shine.w > 0.0) L += C.parts[k].mat.rgb * (C.craft[c].shine.w * sphere_view_factor(dot(n, C.craft[c].shine.xyz), C.craft[c].misc.x));
  return L;
}

void main() {
  const vec2 res = S.view.yz;
  const vec2 ndc = vec2(gl_FragCoord.x / res.x * 2.0 - 1.0, 1.0 - gl_FragCoord.y / res.y * 2.0);
  const vec3 dobs = normalize(S.fwd.xyz + ndc.x * S.view.x * (res.x / res.y) * S.right.xyz + ndc.y * S.view.x * S.up.xyz);
  const bool aber = flag(kAberration) && moving();
  const vec3 drest = aber ? to_rest(dobs) : dobs;
  const float D = moving() ? doppler_of(dobs) : 1.0;  // colour (used only when the Doppler flag is on)
  const float Dgeo = aber ? D : 1.0;
  const float pixel = 2.0 * S.view.x / S.view.z;  // angle of one pixel, rad

  vec3 col = sky_color(drest, D, Dgeo);
  float best_t = 1e30;
  int best_i = -1;
  vec3 splat = vec3(0.0);
  const int n = int(S.motion2.w + 0.5);
  for (int k = 0; k < n; ++k) {
    const int i = body_at(k);
    const vec3 c = S.bodies[i].dir.xyz;
    const float dist = S.bodies[i].dir.w, R = S.bodies[i].phys.x;
    const float sin_a = R / dist;
    // observed angular radius ~ alpha / Dgeo (obs.w is the geometric factor): the same for every pixel, so the CPU sends it (an asin per body per pixel was a
    // fifth of the scene pass on a small GPU)
    const float alpha_obs = S.bodies[i].geo.y > 0.5 ? S.bodies[i].geo.x : asin(min(sin_a, 1.0)) / max(S.bodies[i].obs.w, 1e-6);
    const float emit = S.bodies[i].phys.z, T0 = S.bodies[i].phys.w;

    if (alpha_obs < 0.75 * pixel) {
      // unresolved: a flux-conserving Gaussian. Flux = (mean radiance) x (observed solid angle pi alpha^2 / D^2)
      const vec3 dob = S.bodies[i].obs.xyz;
      const float Db = S.bodies[i].obs.w;             // geometric: solid angle scales by 1 / Db^2
      const float ang = length(cross(dobs, dob));
      const float sigma = 0.6 * pixel;
      // beyond 5 sigma (3 pixels) the Gaussian holds e^-12.5 = 3.7e-6 of the flux: skip it, so a pixel pays only for the points near it
      if (dot(dobs, dob) <= 0.0 || ang > 5.0 * sigma) continue;
      const float Dc = moving() ? doppler_of(dob) : 1.0;  // colour
      const float w = exp(-0.5 * ang * ang / (sigma * sigma)) / (2.0 * PI * sigma * sigma);
      const float omega = PI * sin_a * sin_a / (Db * Db);
      // mean radiance over the disc: self-luminous, or Lambert: (2/3) albedo E Phi(phase), Phi = (sin f + (pi - f) cos f) / pi
      float mean_rad = emit;
      if (emit <= 0.0) {
        const float cf = clamp(dot(S.bodies[i].sun.xyz, -c), -1.0, 1.0), f = acos(cf);
        mean_rad = S.gain.x * (2.0 / 3.0) * S.bodies[i].phys.y * S.bodies[i].sun.w * (sin(f) + (PI - f) * cf) / PI;
      }
      splat += shift(vec3(mean_rad), Dc, T0) * (omega * w);
      continue;
    }

    const float cos_t = dot(drest, c);
    if (cos_t <= 0.0) continue;
    const float sin_t = length(cross(drest, c));  // stable for small angles
    const vec4 shp = S.bodies[i].shape;
    const bool ell = shp.w > 0.5;
    if (sin_t >= (ell ? sin_a * max(shp.x, max(shp.y, shp.z)) : sin_a)) continue;  // outside the (bounding) sphere
    const vec3 pc = c - cos_t * drest;
    float t;
    vec3 nrm, spos, P;  // the normal, the direction of the surface point from the centre (what the map is looked up with), the point (m, from the centre)
    if (!ell) {
      const float s = sin_t / sin_a, root = sqrt(1.0 - s * s);
      t = dist * cos_t - R * root;
      // surface normal: n = (t d - dist c) / R = -(dist / R) (c - cos_t d) - root d
      nrm = normalize(-(dist / R) * pc - root * drest);
      spos = nrm;
      P = nrm * R;
    } else {
      // a triaxial ellipsoid: start at the ray's closest approach to the centre (P0, metres: small numbers, no cancellation), go to the body frame
      // (v * B = ICRF -> body, B * v = body -> ICRF) scaled by the semi-axes, and solve on the unit sphere
      const mat3 B = mat3(S.bodies[i].rot[0].xyz, S.bodies[i].rot[1].xyz, S.bodies[i].rot[2].xyz);
      const vec3 ax = R * shp.xyz;
      const vec3 P0 = -dist * pc;
      const vec3 q0 = (P0 * B) / ax, qd = (drest * B) / ax;
      const float qa = dot(qd, qd), qb = dot(q0, qd), disc = qb * qb - qa * (dot(q0, q0) - 1.0);
      if (disc <= 0.0) continue;
      const float sh = (-qb - sqrt(disc)) / qa;
      t = dist * cos_t + sh;
      P = P0 + sh * drest;
      const vec3 pb = P * B;
      nrm = normalize(B * (pb / (ax * ax)));  // the gradient of the quadric
      spos = normalize(P);
    }
    if (t <= 0.0 || t >= best_t) continue;
    best_t = t;
    best_i = i;
    vec3 rad;
    vec3 night_emit = vec3(0.0);
    if (emit > 0.0) {
      rad = vec3(emit);
      if (emit < 100.0 && S.surf.x > 0.0 && i == int(S.surf.y + 0.5)) {  // metered solar filter: sample the Sun's surface map when in focus
        const vec3 nb = vec3(dot(S.rot0.xyz, spos), dot(S.rot1.xyz, spos), dot(S.rot2.xyz, spos));
        const float u = 0.5 + atan(nb.y, nb.x) / (2.0 * PI);
        const float v = 0.5 - asin(clamp(nb.z, -1.0, 1.0)) / PI;
        const float footprint = pixel * Dgeo * t / (R * max(dot(nrm, -drest), 0.05));
        const float lod = max(log2(footprint / S.surf.x), 0.0);
        rad *= textureLod(surface, vec2(u, v), lod).rgb / S.surf.z;
      } else if (emit < 100.0 && S.bodies[i].tex.x > 0.0) {  // metered solar filter for Sun as a context body (e.g. Parker Solar Probe)
        const vec3 nb = vec3(dot(S.bodies[i].rot[0].xyz, spos), dot(S.bodies[i].rot[1].xyz, spos), dot(S.bodies[i].rot[2].xyz, spos));
        const float u = 0.5 + atan(nb.y, nb.x) / (2.0 * PI);
        const float v = 0.5 - asin(clamp(nb.z, -1.0, 1.0)) / PI;
        const float footprint = pixel * Dgeo * t / (R * max(dot(nrm, -drest), 0.05));
        const float lod = max(log2(footprint / S.bodies[i].tex.x), 0.0);
        rad *= textureLod(bodytex, vec3(u, v, S.bodies[i].tex.z), lod).rgb / S.bodies[i].tex.y;
      }
      if (S.extra.w > 0.5) {  // limb darkening of the Sun: L(mu) = L_mean (1 - u (1 - mu)) / (1 - u / 3), u = 0.6 (the disc-averaged radiance is unchanged)
        const float mu = max(dot(nrm, -drest), 0.0);
        rad *= (1.0 - 0.6 * (1.0 - mu)) / (1.0 - 0.2);
      }
    } else {
      vec3 albedo = vec3(S.bodies[i].phys.y);
      float spec_term = 0.0;
      if (S.surf.x > 0.0 && i == int(S.surf.y + 0.5)) {
        const vec3 nb = vec3(dot(S.rot0.xyz, spos), dot(S.rot1.xyz, spos), dot(S.rot2.xyz, spos));
        const float u = 0.5 + atan(nb.y, nb.x) / (2.0 * PI);
        const float v = 0.5 - asin(clamp(nb.z, -1.0, 1.0)) / PI;
        const float footprint = pixel * Dgeo * t / (R * max(dot(nrm, -drest), 0.05));  // surface arc (rad) under one pixel
        const float lod = max(log2(footprint / S.surf.x), 0.0);
        const int surf_flags = int(S.surf.w + 0.5);
        const float tx = clamp(floor(u * 4.0), 0.0, 3.0);
        const float ty = clamp(floor(v * 2.0), 0.0, 1.0);
        const float tile_layer = ty * 4.0 + tx;
        const vec2 tile_uv = vec2(u * 4.0 - tx, v * 2.0 - ty);
        vec3 tex_rgb;
        if ((surf_flags & 1) != 0) {
          tex_rgb = textureLod(surface_tiles, vec3(tile_uv, tile_layer), lod).rgb;
        } else {
          tex_rgb = textureLod(surface, vec2(u, v), lod).rgb;
        }
        albedo = S.bodies[i].phys.y * tex_rgb / S.surf.z;
        const float cloud_cov = (S.extra.z > 0.0 || S.extra.y > 0.0) ? clamp(textureLod(clouds, vec2(u, v), lod).r, 0.0, 1.0) : 0.0;
        if (S.extra.z > 0.0) albedo = mix(albedo, vec3(0.8), clamp(S.extra.z * cloud_cov, 0.0, 1.0));   // cloud cover raises the albedo
        const float dark = smoothstep(0.08, -0.08, dot(nrm, S.bodies[i].sun.xyz));
        if (S.extra.y > 0.0 && dark > 0.0) {  // city lights on the night side; the day side skips the 43K map (its weight is exactly 0 there)
          vec3 night_rgb;
          if ((surf_flags & 2) != 0) {
            night_rgb = textureLod(night_tiles, vec3(tile_uv, tile_layer), max(lod - 0.85, 0.0)).rgb;
          } else {
            night_rgb = textureLod(night, vec2(u, v), lod).rgb;
          }
          night_emit = S.extra.y * dark * night_rgb * (1.0 - 0.8 * cloud_cov);
        }
        if (i == int(S.gain.w + 0.5) && dot(nrm, S.bodies[i].sun.xyz) > 0.0) {  // ocean solar specular glint
          const float blue_dom = tex_rgb.b - max(tex_rgb.r, 0.92 * tex_rgb.g);
          const float water = smoothstep(0.004, 0.025, blue_dom) * (1.0 - smoothstep(0.12, 0.25, tex_rgb.r));
          if (water > 0.0) {
            const vec3 H = normalize(S.bodies[i].sun.xyz - drest);
            spec_term = pow(max(dot(nrm, H), 0.0), 48.0) * 0.35 * water * (1.0 - cloud_cov);
          }
        }
      } else if (S.bodies[i].tex.x > 0.0) {   // a textured body that is not in focus: its own layer and its own orientation
        const vec3 nb = vec3(dot(S.bodies[i].rot[0].xyz, spos), dot(S.bodies[i].rot[1].xyz, spos), dot(S.bodies[i].rot[2].xyz, spos));
        const float u = 0.5 + atan(nb.y, nb.x) / (2.0 * PI);
        const float v = 0.5 - asin(clamp(nb.z, -1.0, 1.0)) / PI;
        const float footprint = pixel * Dgeo * t / (R * max(dot(nrm, -drest), 0.05));
        const float lod = max(log2(footprint / S.bodies[i].tex.x), 0.0);
        albedo = S.bodies[i].phys.y * textureLod(bodytex, vec3(u, v, S.bodies[i].tex.z), lod).rgb / S.bodies[i].tex.y;
        if (S.bodies[i].tex.w > 0.5) {
          const float cloud_cov = (S.gain.z > 0.0 || S.gain.y > 0.0) ? clamp(textureLod(clouds, vec2(u, v), lod).r, 0.0, 1.0) : 0.0;
          if (S.gain.z > 0.0) albedo = mix(albedo, vec3(0.8), clamp(S.gain.z * cloud_cov, 0.0, 1.0));
          if (S.gain.y > 0.0) {
            const float dark = smoothstep(0.08, -0.08, dot(nrm, S.bodies[i].sun.xyz));
            night_emit = S.gain.y * dark * textureLod(night, vec2(u, v), lod).rgb * (1.0 - 0.8 * cloud_cov);
          }
        }
      }
      float vis = sun_visibility_all(i, P, S.bodies[i].sun.xyz, S.bodies[i].sun.w);
      // the rings' shadow on the planet: follow the sunlight from this point to the ring plane
      for (int k = 0; k < 4; ++k) {
        if (S.rings[k].pole.w < 0.0 || int(S.rings[k].pole.w + 0.5) != i) continue;
        const vec3 npl = S.rings[k].pole.xyz, sd = S.bodies[i].sun.xyz;
        const float den = dot(sd, npl);
        if (abs(den) < 1e-6) continue;
        const float u = -dot(nrm, npl) / den;  // distance (in radii) along the sun ray to the ring plane, from the surface point
        if (u <= 0.0) continue;
        const float rr = length(nrm + u * sd) * R * 1e-3;  // km
        if (rr >= S.rings[k].misc.z && rr <= S.rings[k].misc.w) vis *= exp(-ring_tau(int(S.rings[k].misc.x + 0.5), rr) / abs(den));
      }
      // sunlight reaching the ground through the atmosphere (reddened and dimmed towards the terminator)
      const vec3 t_sun = (S.bodies[i].atm0.z > 0.0 && S.bodies[i].atm4.w > 0.5) ? atm_trans_at(i, 1.0, dot(nrm, S.bodies[i].sun.xyz)) : vec3(1.0);
      rad = S.gain.x * (albedo * max(dot(nrm, S.bodies[i].sun.xyz), 0.0) + spec_term) * S.bodies[i].sun.w * vis * t_sun + night_emit;  // night lights are not metered
    }
    col = shift(rad, D, T0);
  }
  // spacecraft models: in front of whatever body the ray met beyond them
  for (int c = 0; c < 2; ++c) {
    const float Rb = C.craft[c].pos.w;
    if (Rb <= 0.0) continue;
    const vec3 cc = C.craft[c].pos.xyz;
    const float tc = dot(cc, drest);
    if (tc + Rb <= 0.0 || tc - Rb >= best_t) continue;
    const vec3 pc = cross(cc, drest);
    if (dot(pc, pc) >= Rb * Rb) continue;  // outside the bounding sphere
    const int first = int(C.craft[c].misc.y + 0.5), np = int(C.craft[c].misc.z + 0.5);
    float bt = best_t;
    int bk = -1;
    vec3 bn = vec3(0.0);
    for (int j = first; j < first + np; ++j) {
      float tt;
      vec3 nn;
      if (part_hit(j, vec3(0.0), drest, 0.0, tt, nn) && tt < bt) { bt = tt; bk = j; bn = nn; }
    }
    if (bk < 0) continue;
    best_t = bt;
    best_i = -2 - c;
    col = C.craft[c].flags.x > 0.5 ? vec3(float(bk - first + 1)) : shift(S.gain.x * craft_radiance(c, bk, bt * drest, bn, drest), D, C.craft[c].misc.w);
  }
  // rings: a thin slab in the equatorial plane. Seen in front of whatever lies behind (planet, sky), the background is attenuated by the slab and the
  // scattered sunlight added; the planet hides the rings behind it, and casts its shadow on them.
  for (int k = 0; k < 4; ++k) {
    const float bi = S.rings[k].pole.w;
    if (bi < 0.0) continue;
    const int i = int(bi + 0.5);
    const vec3 c = S.bodies[i].dir.xyz, npl = S.rings[k].pole.xyz;
    const float R = S.bodies[i].phys.x;
    const vec3 o = -(S.bodies[i].dir.w / R) * c;      // camera relative to the planet centre, in planet radii
    const float den = dot(drest, npl);
    if (abs(den) < 1e-7) continue;
    const float tr = -dot(o, npl) / den;              // in radii
    if (tr <= 0.0 || tr * R >= best_t) continue;
    const vec3 hit = o + tr * drest;
    const float rkm = length(hit) * R * 1e-3;
    if (rkm < S.rings[k].misc.z || rkm > S.rings[k].misc.w) continue;
    const float tau = ring_tau(int(S.rings[k].misc.x + 0.5), rkm);
    if (tau <= 0.0) continue;
    const vec3 sd = S.bodies[i].sun.xyz;
    const float mu_v = max(abs(den), 1e-4), mu_s = max(abs(dot(sd, npl)), 1e-4);
    const bool same = (dot(o, npl) >= 0.0) == (dot(sd, npl) >= 0.0);
    const float A = S.rings[k].misc.y, E = S.bodies[i].sun.w;
    float L;
    if (same) L = A * E * mu_s * (1.0 - exp(-tau * (1.0 / mu_s + 1.0 / mu_v)));
    else if (abs(mu_s - mu_v) < 0.02) { const float m = 0.5 * (mu_s + mu_v); L = A * E * mu_s * (tau / (m * m)) * exp(-tau / m); }
    else L = A * E * mu_s / (mu_s - mu_v) * (exp(-tau / mu_s) - exp(-tau / mu_v));
    L *= S.gain.x;
    L *= sun_visibility(hit * R, sd, asin(min(1.0, kSunRadius / (kAu / sqrt(max(E, 1e-12))))), vec3(0.0), R);  // the planet's shadow on the ring
    const vec3 tint = S.rings[k].misc.x < 0.5 ? vec3(1.0, 0.92, 0.80) : vec3(1.0);   // Saturn's rings are slightly warm; Uranus and Neptune's grey
    col = col * exp(-tau / mu_v) + shift(L * tint, D, S.bodies[i].phys.w);
  }
  // atmospheres (Hillaire 2020): single scattering with the Sun's transmittance from the LUT, plus sigma_s Psi for every higher order, each step integrated
  // analytically for its constant medium; the surface (or sky) behind attenuated by the view transmittance
  for (int k = 0; k < n; ++k) {
    const int i = body_at(k);
    if (S.bodies[i].atm0.z <= 0.0 || S.bodies[i].atm4.w < 0.5 || S.bodies[i].dir.w > 300.0 * S.bodies[i].phys.x) continue;
    const float R = S.bodies[i].phys.x, Ra = 1.0 + S.bodies[i].atm0.z / R;
    const vec3 c = S.bodies[i].dir.xyz;
    const vec3 o = -(S.bodies[i].dir.w / R) * c;
    const float b = dot(o, drest);
    const vec3 hv = o - b * drest;
    const float disc = Ra * Ra - dot(hv, hv);
    if (disc <= 0.0) continue;
    const float sq = sqrt(disc);
    float t0 = max(-b - sq, 0.0), t1 = -b + sq;
    if (t1 <= 0.0) continue;
    if (best_t < t0 * R && best_i != i) continue;                 // another body hides this atmosphere
    const bool ground = best_i == i;
    if (ground) t1 = min(t1, best_t / R);                         // the ray ends on the surface: steps shrink towards it
    const vec3 sd = S.bodies[i].sun.xyz;
    const float E = S.bodies[i].sun.w;
    const float cs = dot(drest, sd);
    const float g = S.bodies[i].atm0.w;
    const float pr = 3.0 / (16.0 * PI) * (1.0 + cs * cs);
    const float pm = 3.0 / (8.0 * PI) * ((1.0 - g * g) * (1.0 + cs * cs)) / ((2.0 + g * g) * pow(1.0 + g * g - 2.0 * g * cs, 1.5));
    vec3 T = vec3(1.0), ins = vec3(0.0);
    for (int k = 0; k < 16; ++k) {
      const float s0 = float(k) / 16.0, s1 = float(k + 1) / 16.0;
      const float a0 = t0 + (t1 - t0) * (ground ? 1.0 - (1.0 - s0) * (1.0 - s0) : s0), a1 = t0 + (t1 - t0) * (ground ? 1.0 - (1.0 - s1) * (1.0 - s1) : s1);
      const vec3 x = o + 0.5 * (a0 + a1) * drest;
      const float rx = length(x), hm = (rx - 1.0) * R, ds = (a1 - a0) * R;
      const float rr = exp(-hm / S.bodies[i].atm0.x), rm = exp(-hm / S.bodies[i].atm0.y);
      const vec3 ext = atm_ext(i, hm);
      const float mu_s = dot(x, sd) / rx;
      const vec3 sc = rr * S.bodies[i].atm1.rgb + rm * S.bodies[i].atm2.rgb;
      const vec3 src = PI * E * atm_trans_at(i, rx, mu_s) * (rr * pr * S.bodies[i].atm1.rgb + rm * pm * S.bodies[i].atm2.rgb) + E * sc * atm_ms_at(i, rx, mu_s);
      ins += T * seg_weight(ext, ds) * src;
      T *= exp(-ext * ds);
    }
    col = col * T + shift(S.gain.x * ins, D, S.bodies[i].phys.w);
  }
  if (best_i > -2) col += splat;  // a craft in front hides the unresolved points (it is metres from the camera)
  outColor = vec4(min(col, vec3(60000.0)), 1.0);
}
