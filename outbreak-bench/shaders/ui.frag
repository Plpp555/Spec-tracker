#version 450
layout(set = 1, binding = 0) uniform sampler2D uFont;
layout(push_constant) uniform PC { vec4 p; } pc;
layout(location = 0) in vec2 vUV;
layout(location = 1) in vec4 vCol;
layout(location = 0) out vec4 outColor;
void main() {
  float a = texture(uFont, vUV).r * vCol.a;
  vec3 c = vCol.rgb;
  if (pc.p.z > 0.5) c = pow(c, vec3(2.2));
  outColor = vec4(c, a);
}
