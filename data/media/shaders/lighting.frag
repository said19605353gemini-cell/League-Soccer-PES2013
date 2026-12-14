#version 150

#pragma optimize(on)

uniform sampler2D map_albedo; // 0
uniform sampler2D map_normal; // 1
uniform sampler2D map_depth;  // was: 3, now: 2
//uniform sampler2D map_aux;    // was: 2, now: 3 (disabled though)
uniform sampler2DShadow map_shadow; // was: 7, now: 3

//uniform mat4 viewMatrix;
uniform mat4 projectionMatrix;
uniform mat4 inverseProjectionViewMatrix;
uniform mat4 lightViewProjectionMatrix;

uniform float contextWidth;
uniform float contextHeight;
uniform float contextX;
uniform float contextY;

//uniform vec2 cameraClip;

uniform bool has_shadow;

uniform vec3 cameraPosition;
uniform vec3 lightPosition;
uniform vec3 lightColor;
uniform float lightRadius;
uniform float pitchWetness;
uniform float nightFactor;
uniform float shadowsEnabled;
uniform int shadowPcfSamples;
uniform vec3 ringPos0;   // xy = player pos, z = active flag
uniform vec3 ringColor0;
uniform vec3 ringPos1;
uniform vec3 ringColor1;

out vec4 stdout0;
out vec4 stdout1;

vec3 GetWorldPosition(vec2 texCoord, float depth) {
  vec4 projectedPos = vec4(texCoord.x * 2 - 1, texCoord.y * 2 - 1, depth * 2 - 1, 1.0f);
  vec4 worldPosition = inverseProjectionViewMatrix * projectedPos;
  worldPosition.xyz /= worldPosition.w;
  return worldPosition.xyz;
}

const float PI = 3.14159265;

float DistributionGGX(vec3 N, vec3 H, float roughness) {
  float a = roughness * roughness;
  float a2 = a * a;
  float NdotH = max(dot(N, H), 0.0);
  float denom = (NdotH * NdotH * (a2 - 1.0) + 1.0);
  denom = PI * denom * denom;
  return a2 / max(denom, 1e-5);
}

float GeometrySchlickGGX(float NdotV, float roughness) {
  float r = roughness + 1.0;
  float k = (r * r) / 8.0;
  return NdotV / max(NdotV * (1.0 - k) + k, 1e-5);
}

float GeometrySmith(vec3 N, vec3 V, vec3 L, float roughness) {
  return GeometrySchlickGGX(max(dot(N, V), 0.0), roughness) *
         GeometrySchlickGGX(max(dot(N, L), 0.0), roughness);
}

vec3 FresnelSchlick(float cosTheta, vec3 F0) {
  return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

vec3 EvaluateGGXSpecular(vec3 N, vec3 V, vec3 L, float roughness, vec3 F0, float specAmount) {
  vec3 H = normalize(L + V);
  float NdotL = max(dot(N, L), 0.0);
  float NdotV = max(dot(N, V), 0.001);
  float D = DistributionGGX(N, H, roughness);
  float G = GeometrySmith(N, V, L, roughness);
  vec3 F = FresnelSchlick(max(dot(H, V), 0.0), F0);
  vec3 denom = vec3(max(4.0 * NdotV * NdotL, 0.001));
  vec3 brdf = (D * G * F) / denom;
  return brdf * NdotL * specAmount;
}

void main(void) {

  vec2 texCoord = gl_FragCoord.xy;
  texCoord.x -= contextX;
  texCoord.y -= contextY;
  texCoord.x /= contextWidth;
  texCoord.y /= contextHeight;

  float depth = texture2D(map_depth, texCoord).x;

  vec3 worldPosition = GetWorldPosition(texCoord, depth);

  float dist = distance(lightPosition, worldPosition.xyz);

  vec3 lightDir = normalize(lightPosition - worldPosition.xyz);

  vec4 normalshine = texture2D(map_normal, texCoord);
  vec3 normal = normalize(normalshine.xyz);

  float nDotLD = dot(lightDir, normal);

  // Soft wrap diffuse for outdoor football pitch & cloth kits
  float scatter_nDotLD = nDotLD * 0.5f + 0.5f;
  scatter_nDotLD = pow(scatter_nDotLD, 1.7f);
  nDotLD = max(nDotLD, 0.0f);

  float resulting_nDotLD = nDotLD * 0.65f + scatter_nDotLD * 0.35f;

  float shininess = clamp(normalshine.w, 0.02f, 0.98f);

  // Smooth quadratic+linear distance falloff
  float falloff = max(0.0, lightRadius - dist) / lightRadius;
  falloff = falloff * falloff;

  float brightness = mix(1.20f, 1.08f, nightFactor);

  vec3 viewDir = normalize(cameraPosition - worldPosition.xyz);

  vec4 base = texture2D(map_albedo, texCoord);
  vec3 albedo = base.rgb;

  // Procedural broadcast mowed pitch stripes, natural emerald balance, and wet-turf sheen
  bool isTurf = (worldPosition.z < 0.08 && normal.z > 0.92 && albedo.g > albedo.r * 1.04 && albedo.g > albedo.b * 1.04);
  if (isTurf) {
    float stripe = sin(worldPosition.x * 0.57);
    float turfGrain = fract(sin(dot(floor(worldPosition.xy * 18.0), vec2(12.9898, 78.233))) * 43758.5453) - 0.5;
    albedo *= vec3(0.76, 0.86, 0.78);
    albedo *= 1.0 + stripe * 0.065 + turfGrain * 0.028;
    albedo *= mix(1.0, 0.80, pitchWetness);
  }

  float spec = clamp(base.w, 0.0f, 1.0f);
  if (isTurf && pitchWetness > 0.01f) {
    spec = max(spec, 0.22f * pitchWetness);
    shininess = max(shininess, 0.52f * pitchWetness);
  }

  // Cook-Torrance GGX PBR parameters (matte cloth/turf vs wet grass/skin/metallic trim)
  float roughness = clamp(1.0f - shininess * 0.72f, 0.18f, 0.92f);
  if (isTurf) {
    roughness = mix(0.84f, 0.36f, pitchWetness);
  }
  vec3 F0 = mix(vec3(0.035), vec3(0.08), spec);
  vec3 Fview = FresnelSchlick(max(dot(normal, viewDir), 0.0), F0);
  vec3 kD = (vec3(1.0) - Fview) * mix(1.0f, 0.86f, spec);

  vec3 lighted = resulting_nDotLD * falloff * lightColor * brightness * kD;
  vec3 specular = EvaluateGGXSpecular(normal, viewDir, lightDir, roughness, F0, spec) *
                  falloff * lightColor * 0.85f;

  // Stadium 4-tower floodlight fill in night matches (GGX diffuse + subtle turf/jersey specular)
  if (nightFactor > 0.01f) {
    vec3 floodTint = vec3(0.84, 0.90, 1.05);
    vec3 towers[4];
    towers[0] = normalize(vec3( 62.0,  46.0, 38.0) - worldPosition);
    towers[1] = normalize(vec3(-62.0,  46.0, 38.0) - worldPosition);
    towers[2] = normalize(vec3( 62.0, -46.0, 38.0) - worldPosition);
    towers[3] = normalize(vec3(-62.0, -46.0, 38.0) - worldPosition);
    float fSum = 0.0;
    vec3 fSpec = vec3(0.0);
    for (int ti = 0; ti < 4; ti++) {
      fSum += max(dot(normal, towers[ti]), 0.0);
      fSpec += EvaluateGGXSpecular(normal, viewDir, towers[ti], roughness, F0, spec * 0.35f);
    }
    lighted += floodTint * ((fSum * 0.25f) * 0.42f * nightFactor) * kD;
    specular += floodTint * (fSpec * 0.25f * nightFactor);
  }

  // Stadium Fresnel rim highlight on players & 3D objects above the pitch
  vec3 rimLight = vec3(0.0);
  if (normal.z < 0.95 || worldPosition.z > 0.12) {
    float fresnel = pow(1.0 - max(dot(normal, viewDir), 0.0), 3.4);
    rimLight = fresnel * (0.14 + 0.12 * clamp(normal.z, 0.0, 1.0)) * lightColor * falloff * albedo;
  }

  float shaded = 1.0;
  if (has_shadow && shadowsEnabled > 0.5) {

    const int poisson_size = 16;
    vec2 poisson[poisson_size];
    poisson[0] = vec2( -0.94201624, -0.39906216 );
    poisson[1] = vec2( 0.94558609, -0.76890725 );
    poisson[2] = vec2( -0.094184101, -0.92938870 );
    poisson[3] = vec2( 0.34495938, 0.29387760 );
    poisson[4] = vec2( -0.91588581, 0.45771432 );
    poisson[5] = vec2( -0.81544232, -0.87912464 );
    poisson[6] = vec2( -0.38277543, 0.27676845 );
    poisson[7] = vec2( 0.97484398, 0.75648379 );
    poisson[8] = vec2( 0.44323325, -0.97511554 );
    poisson[9] = vec2( 0.53742981, -0.47373420 );
    poisson[10] = vec2( -0.26496911, -0.41893023 );
    poisson[11] = vec2( 0.79197514, 0.19090188 );
    poisson[12] = vec2( -0.24188840, 0.99706507 );
    poisson[13] = vec2( -0.81409955, 0.91437590 );
    poisson[14] = vec2( 0.19984126, 0.78641367 );
    poisson[15] = vec2( 0.14383161, -0.14100790 );

    // Interleaved gradient noise rotation for soft artifact-free PCF penumbra
    float random = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    float s = sin(random * 6.2831853);
    float c = cos(random * 6.2831853);
    mat2 rot = mat2(c, -s, s, c);

    int activePcf = clamp(shadowPcfSamples, 4, poisson_size);
    float invPcf = 1.0f / float(activePcf);
    float slopeBias = mix(0.00018f, 0.00008f, clamp(nDotLD, 0.0, 1.0));
    float offset = -slopeBias;
    vec4 projectedFrag = lightViewProjectionMatrix * vec4(worldPosition, 1.0f);
    for (int i = 0; i < activePcf; i++) {
      vec2 rotatedOffset = rot * poisson[i];
      float lightOccluderDist = textureProj(
          map_shadow, projectedFrag + (vec4(rotatedOffset, 0, 0) / 1850.0f) + vec4(0, 0, offset, 0));
      shaded -= (1.0f - lightOccluderDist) * invPcf;
    }

    shaded = mix(0.18f, 1.0f, shaded);
  }

  vec3 fragColor = (albedo * lighted + specular + rimLight) * shaded;

  // Active selected player ground ring (PES-style crisp turf ring under controlled players)
  bool isPitchPlane = (worldPosition.z < 0.08 && normal.z > 0.92);
  if (isPitchPlane) {
    vec3 rings[2];
    rings[0] = ringPos0;
    rings[1] = ringPos1;
    vec3 rCols[2];
    rCols[0] = ringColor0;
    rCols[1] = ringColor1;
    for (int ri = 0; ri < 2; ri++) {
      if (rings[ri].z > 0.5) {
        float d = length(worldPosition.xy - rings[ri].xy);
        float outerBand = smoothstep(0.62, 0.72, d) * (1.0 - smoothstep(0.88, 0.98, d));
        float coreLine = smoothstep(0.69, 0.74, d) * (1.0 - smoothstep(0.82, 0.87, d));
        float innerDisc = (1.0 - smoothstep(0.50, 0.75, d)) * 0.14;
        float ringAlpha = clamp(outerBand * 0.55 + coreLine * 0.95 + innerDisc, 0.0, 0.96);
        fragColor = mix(fragColor, rCols[ri] * (1.25 + coreLine * 0.35), ringAlpha);
      }
    }
  }

  // debug stuff
  //stdout0 = vec4(worldPosition.x * 0.01f + 0.05f, worldPosition.y * 0.01f + 0.05f, worldPosition.z * 0.01f, 0.0f);
  //stdout0 = vec4(worldPosition.xyz, 0.0f);
  //stdout0 = vec4(worldPosition.x * 0.005f, worldPosition.y * 0.005f, worldPosition.z * 0.05f - 5.0f, 0.0f);
  //gl_FragData[0] = vec4(vec3(fragDepth * 0.0025f), 0); //vec4(clamp(fragColor * brightness, 0.0, 1.0), 0.0) + vec4(lightColor.r, lightColor.g, lightColor.b, 0.0) * 0.1f;
  // position debug vec4(0.5 - base.r * 0.5, 0.5 - base.g * 0.5, 0.5 - base.b * 0.5, 0.0f);
  //gl_FragData[0] = vec4(vec3(inverseProjectionViewMatrix[3]) * 0.02f + 0.2f, 0.0f);
  stdout0 = vec4(fragColor, 0.0f);
  stdout1 = vec4(0);
}
