#version 450
// HDR (linear, scene-referred) -> display. LDR default: exposure, C1-continuous highlight roll-off above 0.65, then sRGB OETF.
// Optional (aesthetic, off by default): bloom = a share of a wide blur of the image (coarse mip levels), glare as in a camera or the eye.
// HDR10 mode: BT.709 -> BT.2020 primaries, value 1.0 (after exposure) = paper white nits, SMPTE ST 2084 (PQ) encoding, for a 16-bit target.
layout(binding = 0) uniform sampler2D hdr;
layout(push_constant) uniform PC { float exposure; float bloom; float mode; float paper_white; } pc;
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
  if (pc.mode > 0.5) {
    const mat3 to2020 = mat3(0.6274, 0.0691, 0.0164,  0.3293, 0.9195, 0.0880,  0.0433, 0.0114, 0.8956);  // columns of the BT.709 -> BT.2020 matrix
    outColor = vec4(pq(to2020 * max(c, 0.0) * pc.paper_white), 1.0);
  } else {
    outColor = vec4(srgb(highlight_rolloff(c)), 1.0);
  }
}
