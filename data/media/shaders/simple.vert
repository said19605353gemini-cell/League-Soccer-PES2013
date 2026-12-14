#version 150

/* matrix spaces primer :

  http://stackoverflow.com/questions/8207420/desktop-glsl-without-ftransform

    A model matrix transforms an object from object coordinates to world coordinates.
    A view matrix transforms the world coordinates to eye coordinates.
    A projection matrix converts eye coordinates to clip coordinates.

  Based on standard naming conventions, the mvpMatrix is projection * view * model, in that order.
  There is no other matrices that you need to multiply by.

  Projection is your projection matrix (either ortho or perspective),
  view is the camera transform matrix (NOT the modelview), and
  model is the position, scale, and rotation of your object.
*/

#pragma optimize(on)

uniform mat4 modelMatrix;
uniform mat4 viewMatrix;
uniform mat4 projectionMatrix;
uniform int useSkinning;
uniform mat4 jointMatrices[32];

in vec4 position;
in vec3 normal;
in vec3 texcoord;
in vec3 tangent;
in vec3 bitangent;
in vec4 joints_0;
in vec4 weights_0;

// view space
out vec4 frag_position;
out vec3 frag_normal;
out vec3 frag_texcoord;
out vec3 frag_tangent;
out vec3 frag_bitangent;

vec3 safeNormalize(vec3 v) {
  float len = length(v);
  return len > 1e-6 ? v / len : v;
}

void main(void) {
  vec4 localPos = position;
  vec3 localNormal = normal;
  vec3 localTangent = tangent;
  vec3 localBitangent = bitangent;

  if (useSkinning != 0) {
    mat4 skinMat =
        weights_0.x * jointMatrices[clamp(int(joints_0.x + 0.5), 0, 31)] +
        weights_0.y * jointMatrices[clamp(int(joints_0.y + 0.5), 0, 31)] +
        weights_0.z * jointMatrices[clamp(int(joints_0.z + 0.5), 0, 31)] +
        weights_0.w * jointMatrices[clamp(int(joints_0.w + 0.5), 0, 31)];
    localPos = skinMat * position;
    mat3 skinMat3 = mat3(skinMat);
    localNormal = safeNormalize(skinMat3 * normal);
    localTangent = safeNormalize(skinMat3 * tangent);
    localBitangent = safeNormalize(skinMat3 * bitangent);
  }

  mat4 modelViewMatrix = viewMatrix * modelMatrix;
  frag_position = modelViewMatrix * localPos;

  mat3 normalMatrix = transpose(inverse(mat3(modelMatrix)));
	frag_normal = normalMatrix * localNormal;
	frag_tangent = normalMatrix * localTangent;
	frag_bitangent = normalMatrix * localBitangent;
  frag_texcoord.st = texcoord.st;

  gl_Position = projectionMatrix * frag_position;
}
