#version 450
layout(push_constant) uniform PC { vec4 rect; vec4 params; } pc;  // rect = x0,y0,x1,y1 in NDC; params.x = 1 when the swapchain is sRGB
layout(location = 0) out vec2 vUV;
const vec2 C[6] = vec2[](vec2(0, 0), vec2(1, 0), vec2(1, 1), vec2(0, 0), vec2(1, 1), vec2(0, 1));
void main() {
  vec2 c = C[gl_VertexIndex];
  vUV = c;
  gl_Position = vec4(mix(pc.rect.xy, pc.rect.zw, c), 0.0, 1.0);
}
