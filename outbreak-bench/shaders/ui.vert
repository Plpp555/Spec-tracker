#version 450
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUV;
layout(location = 2) in vec4 aCol;
layout(push_constant) uniform PC { vec4 p; } pc;  // x = 2/w, y = 2/h, z = 1 if the target is sRGB
layout(location = 0) out vec2 vUV;
layout(location = 1) out vec4 vCol;
void main() {
  gl_Position = vec4(aPos.x * pc.p.x - 1.0, aPos.y * pc.p.y - 1.0, 0.0, 1.0);
  vUV = aUV;
  vCol = aCol;
}
