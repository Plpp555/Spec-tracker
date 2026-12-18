// Outbreak Bench - helpers for the post-processing passes
#ifndef OB_POST_COMMON_GLSL
#define OB_POST_COMMON_GLSL
layout(set = 1, binding = 0) uniform sampler2D uTex0;
layout(set = 1, binding = 1) uniform sampler2D uTex1;
layout(set = 1, binding = 2) uniform sampler2D uTex2;
layout(set = 1, binding = 3) uniform sampler2D uTex3;
layout(push_constant) uniform PC { vec4 p0; vec4 p1; vec4 p2; vec4 p3; } pc;

float linearDepth(float d) { return F.clusterZ.x / max(d, 1e-7); }
float lumaOf(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }
// circle of confusion in full-resolution pixels. p2.x = focus distance (m), p2.y = coefficient (px), p2.z = max radius (px)
float cocPx(float viewZ, float focus, float coef, float maxR) {
  float c = coef * abs(viewZ - focus) / max(viewZ, 0.01);
  return min(c, maxR);
}
#endif
