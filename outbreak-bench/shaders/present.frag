#version 450
layout(set = 1, binding = 0) uniform sampler2D uTex0;
layout(push_constant) uniform PC { vec4 rect; vec4 params; } pc;
layout(location = 0) in vec2 vUV;
layout(location = 0) out vec4 outColor;
void main() {
  vec3 c = texture(uTex0, vUV).rgb;
  if (pc.params.x > 0.5) c = pow(c, vec3(2.2));
  outColor = vec4(c, 1.0);
}
