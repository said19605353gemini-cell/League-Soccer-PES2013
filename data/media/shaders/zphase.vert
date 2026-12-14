#version 150

#pragma optimize(on)

uniform mat4 modelMatrix;
uniform mat4 viewMatrix;
uniform mat4 projectionMatrix;
uniform int useSkinning;
uniform mat4 jointMatrices[32];

in vec4 position;
in vec4 joints_0;
in vec4 weights_0;

void main(void) {
  vec4 localPos = position;
  if (useSkinning != 0) {
    mat4 skinMat =
        weights_0.x * jointMatrices[clamp(int(joints_0.x + 0.5), 0, 31)] +
        weights_0.y * jointMatrices[clamp(int(joints_0.y + 0.5), 0, 31)] +
        weights_0.z * jointMatrices[clamp(int(joints_0.z + 0.5), 0, 31)] +
        weights_0.w * jointMatrices[clamp(int(joints_0.w + 0.5), 0, 31)];
    localPos = skinMat * position;
  }
  gl_Position = projectionMatrix * viewMatrix * modelMatrix * localPos;
}
