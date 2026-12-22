#version 450
// HDR (linear, scene-referred) -> display. LDR default: exposure, C1-continuous highlight roll-off above 0.65, then sRGB OETF.
// Optional (aesthetic, off by default): bloom = a share of a wide blur of the image (coarse mip levels), glare as in a camera or the eye.
// HDR10 mode (1, video): BT.709 -> BT.2020 primaries, value 1.0 (after exposure) = paper white nits, SMPTE ST 2084 (PQ) encoding, for a 16-bit target.
// HDR window mode (2): the same, then a shoulder to the display peak (identity below 0.75 peak) and the UI composited in linear light at its own white,
// for the A2B10G10R10 swapchain in HDR10_ST2084. CPU reference: core/include/ohop/pq.hpp (window_encode).
layout(binding = 0) uniform sampler2D hdr;
layout(binding = 1) uniform sampler2D ui;  // mode 2: the UI as ImGui left it (RGBA8 UNORM, sRGB-encoded, premultiplied); otherwise one transparent texel
layout(push_constant) uniform PC { float exposure; float bloom; float mode; float paper_white; float peak; float ui_white; float pad0; float pad1; } pc;
layout(location = 0) out vec4 outColor;

vec3 highlight_rolloff(vec3 c) {
  // C1-continuous soft shoulder above k=0.65: preserves shadows/midtones/oceans identically while compressing desert/cloud highlights >1.0 instead of hard-clipping.
  const float k = 0.65;
  const float span = 1.0 - k;
  vec3 t = max(c - k, 0.0);
  vec3 compressed = k + (span * t) / (span + t);
  return mix(max(c, 0.0), compressed, step(k, c));
}

vec3 srgb(vec3 c) {
  c = clamp(c, 0.0, 1.0);
  return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c));
}

float shoulder(float n, float peak) {  // identity up to 0.75 peak, then C1 towards the peak
  const float k = 0.75 * peak, span = peak - k;
  if (n <= k) return n;
  const float t = n - k;
  return k + span * t / (span + t);
}

vec3 srgb_to_linear(vec3 e) {
  e = clamp(e, 0.0, 1.0);
  return mix(e / 12.92, pow((e + 0.055) / 1.055, vec3(2.4)), step(0.04045, e));
}

vec3 pq(vec3 nits) {  // SMPTE ST 2084 inverse EOTF
  const float m1 = 0.1593017578125, m2 = 78.84375, c1 = 0.8359375, c2 = 18.8515625, c3 = 18.6875;
  const vec3 y = clamp(nits / 10000.0, 0.0, 1.0);
  const vec3 yp = pow(y, vec3(m1));
  return pow((c1 + c2 * yp) / (1.0 + c3 * yp), vec3(m2));
}

void main() {
  vec3 c = texelFetch(hdr, ivec2(gl_FragCoord.xy), 0).rgb;
  if (pc.bloom > 0.0) {
    const vec2 uv = gl_FragCoord.xy / vec2(textureSize(hdr, 0));
    vec3 b = vec3(0.0);
    float wsum = 0.0;
    for (int k = 3; k <= 8; ++k) {
      const float w = exp2(-0.5 * float(k - 3));
      b += w * textureLod(hdr, uv, float(k)).rgb;
      wsum += w;
    }
    c = mix(c, b / wsum, pc.bloom);
  }
  c *= pc.exposure;
  const mat3 to2020 = mat3(0.6274, 0.0691, 0.0164,  0.3293, 0.9195, 0.0880,  0.0433, 0.0114, 0.8956);  // columns of the BT.709 -> BT.2020 matrix
  if (pc.mode > 1.5) {
    vec3 n = to2020 * max(c, 0.0) * pc.paper_white;
    n = vec3(shoulder(n.r, pc.peak), shoulder(n.g, pc.peak), shoulder(n.b, pc.peak));
    const vec4 u = texelFetch(ui, ivec2(gl_FragCoord.xy), 0);
    if (u.a > 0.0) n = u.a * (to2020 * (srgb_to_linear(u.rgb / u.a) * pc.ui_white)) + (1.0 - u.a) * n;
    outColor = vec4(pq(n), 1.0);
  } else if (pc.mode > 0.5) {
    outColor = vec4(pq(to2020 * max(c, 0.0) * pc.paper_white), 1.0);
  } else {
    outColor = vec4(srgb(highlight_rolloff(c)), 1.0);
  }
}
