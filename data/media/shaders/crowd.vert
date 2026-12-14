#version 150

#pragma optimize(on)

uniform mat4 projectionMatrix;
uniform mat4 viewMatrix;
uniform float timeSec;

in vec3 position;
in vec3 normal;
in float partId;
in vec4 instancePosScale;
in vec4 instanceColorPhase;

out vec3 frag_color;
out vec3 frag_normal;

void main(void) {
  float scale = instancePosScale.w;
  float phase = instanceColorPhase.w;

  // Orient each spectator toward the pitch center (0, 0, z)
  vec2 toCenter = normalize(-instancePosScale.xy + vec2(1e-4, 0.0));
  vec2 right = vec2(-toCenter.y, toCenter.x);

  vec3 localPos = position * scale;
  float wave = sin(timeSec * 4.2 + phase) * 0.055 + sin(timeSec * 1.9 + phase * 0.7) * 0.025;
  localPos.z += max(0.0, wave);

  // localPos.y is facing forward, localPos.x is shoulder width
  vec3 worldPos = instancePosScale.xyz;
  worldPos.xy += right * localPos.x + toCenter * localPos.y;
  worldPos.z += localPos.z;

  vec3 worldNormal;
  worldNormal.xy = right * normal.x + toCenter * normal.y;
  worldNormal.z = normal.z;

  if (partId < 0.5) {
    frag_color = instanceColorPhase.rgb;
  } else if (partId < 1.5) {
    frag_color = vec3(0.84, 0.67, 0.54);
  } else {
    frag_color = vec3(0.14, 0.12, 0.11);
  }

  frag_normal = normalize(worldNormal);
  gl_Position = projectionMatrix * viewMatrix * vec4(worldPos, 1.0);
}

