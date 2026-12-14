#version 150

#pragma optimize(on)

uniform sampler2D map_accumulation; // 0
uniform sampler2D map_modifier;     // 1
uniform sampler2D map_depth;        // 2

uniform float contextWidth;
uniform float contextHeight;
uniform float contextX;
uniform float contextY;

uniform vec2 cameraClip;

uniform float fogScale;
uniform vec3 skyColor;
uniform float fogDensity;
uniform float exposure;
uniform float saturationBoost;
uniform float rainStrength;
uniform float timeSec;
uniform float ssaoStrength;
uniform float bloomStrength;
uniform int bloomQuality;
uniform float fxaaEnabled;
uniform float sharpenStrength;

out vec4 stdout;

// http://mouaif.wordpress.com/2009/01/05/photoshop-math-with-glsl-shaders/

#define GammaCorrection(color, gamma) pow(color, 1.0 / gamma)

// For all settings: 1.0 = 100% 0.5=50% 1.5 = 150%
vec3 ContrastSaturationBrightness(vec3 color, float brt, float con, float sat) {
  const vec3 LumCoeff = vec3(0.2125, 0.7154, 0.0721);
  // Increase or decrease these values to adjust r, g and b color channels seperately
  vec3 AvgLumin = vec3(0.5, 0.5, 0.5);
  vec3 brtColor = color * brt;
  vec3 intensity = vec3(dot(brtColor, LumCoeff));
  vec3 satColor = mix(intensity, brtColor, sat);
  vec3 conColor = mix(AvgLumin, satColor, con);

  return conColor;
}

vec3 AlternateContrast(vec3 color, float bias) {
  return color * (1.0f - bias) + (-cos(clamp(color, 0.0f, 1.0f) * 3.14159265f) * 0.5f + 0.5f) * bias;
}

vec3 Compress(vec3 color, float startThreshold, float endThreshold) {
  float range = endThreshold - startThreshold;
  float compressedRange = 1.0f - startThreshold;
  for (int c = 0; c < 3; c++) {
    if (color[c] > startThreshold) {
      color[c] = (color[c] - startThreshold) / range; // 0 to 1
      color[c] = pow(color[c], 0.5f);
      color[c] = startThreshold + color[c] * compressedRange;
    }
  }
  return color;
}


vec3 ACESFilm(vec3 x) {
  return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

float Luma(vec3 c) {
  return dot(c, vec3(0.299, 0.587, 0.114));
}

void main(void) {
  vec2 texCoord = gl_FragCoord.xy;
  texCoord.x -= contextX;
  texCoord.y -= contextY;
  texCoord.x /= contextWidth;
  texCoord.y /= contextHeight;

  vec2 invRes = vec2(1.0 / contextWidth, 1.0 / contextHeight);

  // FXAA-style luminance-directed edge anti-aliasing + CAS sharpening
  vec3 cM = texture2D(map_accumulation, texCoord).rgb;
  vec3 cN = texture2D(map_accumulation, texCoord + vec2(0.0, invRes.y)).rgb;
  vec3 cS = texture2D(map_accumulation, texCoord - vec2(0.0, invRes.y)).rgb;
  vec3 cE = texture2D(map_accumulation, texCoord + vec2(invRes.x, 0.0)).rgb;
  vec3 cW = texture2D(map_accumulation, texCoord - vec2(invRes.x, 0.0)).rgb;

  float lM = Luma(cM);
  float lN = Luma(cN);
  float lS = Luma(cS);
  float lE = Luma(cE);
  float lW = Luma(cW);
  float lMin = min(lM, min(min(lN, lS), min(lE, lW)));
  float lMax = max(lM, max(max(lN, lS), max(lE, lW)));
  float lRange = lMax - lMin;

  vec4 modifier = texture2D(map_modifier, texCoord);
  vec3 base = cM;

  if (fxaaEnabled > 0.5 && lRange > max(0.04, lMax * 0.125)) {
    vec3 cNW = texture2D(map_accumulation, texCoord + vec2(-invRes.x, invRes.y)).rgb;
    vec3 cNE = texture2D(map_accumulation, texCoord + vec2(invRes.x, invRes.y)).rgb;
    vec3 cSW = texture2D(map_accumulation, texCoord + vec2(-invRes.x, -invRes.y)).rgb;
    vec3 cSE = texture2D(map_accumulation, texCoord + vec2(invRes.x, -invRes.y)).rgb;

    float lNW = Luma(cNW);
    float lNE = Luma(cNE);
    float lSW = Luma(cSW);
    float lSE = Luma(cSE);

    vec2 dir;
    dir.x = -((lNW + lNE) - (lSW + lSE));
    dir.y = ((lNW + lSW) - (lNE + lSE));
    float dirReduce = max((lNW + lNE + lSW + lSE) * 0.03125, 0.0078125);
    float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
    dir = clamp(dir * rcpDirMin, vec2(-4.0), vec2(4.0)) * invRes;

    vec3 rgbA = 0.5 * (
      texture2D(map_accumulation, texCoord + dir * (1.0 / 3.0 - 0.5)).rgb +
      texture2D(map_accumulation, texCoord + dir * (2.0 / 3.0 - 0.5)).rgb
    );
    vec3 rgbB = rgbA * 0.5 + 0.25 * (
      texture2D(map_accumulation, texCoord + dir * -0.5).rgb +
      texture2D(map_accumulation, texCoord + dir * 0.5).rgb
    );
    float lB = Luma(rgbB);
    base = (lB < lMin || lB > lMax) ? rgbA : rgbB;
  } else if (modifier.r > 0.0) {
    vec3 smoothPixel = (cN + cS + cE + cW) * 0.25;
    base = mix(base, smoothPixel, modifier.r * 0.5);
  }

  // Contrast-Adaptive Sharpening (CAS) for crisp jerseys, faces, and pitch lines
  vec3 minRGB = min(cM, min(min(cN, cS), min(cE, cW)));
  vec3 maxRGB = max(cM, max(max(cN, cS), max(cE, cW)));
  vec3 amp = clamp(min(minRGB, 2.0 - maxRGB) / max(maxRGB, vec3(1e-4)), 0.0, 1.0);
  vec3 casW = sqrt(amp) * -0.14;
  vec3 sharpened = (base + (cN + cS + cE + cW) * casW) / (1.0 + 4.0 * casW);
  base = mix(base, clamp(sharpened, 0.0, 2.0), sharpenStrength);

  // Configurable high-threshold bloom: quality 1 = 4-tap diagonal, quality 2 = 8-tap dual-radius halo
  vec3 bloom = vec3(0.0);
  if (bloomStrength > 0.001 && bloomQuality > 0) {
    if (bloomQuality == 1) {
      for (int i = 0; i < 4; i++) {
        float ang = (float(i) + 0.5) * 1.5707963;
        vec2 dir = vec2(cos(ang), sin(ang)) * invRes * 3.5;
        vec3 sCol = texture2D(map_accumulation, texCoord + dir).rgb;
        bloom += sCol * max(Luma(sCol) - 1.14, 0.0);
      }
      base += (bloom / 4.0) * bloomStrength;
    } else {
      for (int i = 0; i < 8; i++) {
        float ang = float(i) * 0.78539816;
        vec2 dir = vec2(cos(ang), sin(ang)) * invRes;
        vec3 sInner = texture2D(map_accumulation, texCoord + dir * 2.5).rgb;
        vec3 sOuter = texture2D(map_accumulation, texCoord + dir * 6.0).rgb;
        bloom += sInner * max(Luma(sInner) - 1.12, 0.0) * 0.65;
        bloom += sOuter * max(Luma(sOuter) - 1.16, 0.0) * 0.35;
      }
      base += (bloom / 8.0) * bloomStrength;
    }
  }

  // SSAO blur

  float SSAO = 1.0f;
  if (ssaoStrength > 0.001) {
    SSAO = 0.0f;
    int SSAO_blurSize = 4;

    vec2 texelSize = 1.0f / vec2(textureSize(map_modifier, 0));
    vec2 hlim = vec2(float(-SSAO_blurSize) * 0.5f + 0.5f);
    for (int x = 0; x < SSAO_blurSize; ++x) {
      for (int y = 0; y < SSAO_blurSize; ++y) {
        vec2 offset = (hlim + vec2(float(x), float(y))) * texelSize;
        SSAO += texture(map_modifier, texCoord + offset).g;
      }
    }
    SSAO = SSAO / float(SSAO_blurSize * SSAO_blurSize);
  }

  vec3 fragColor = base * mix(1.0, SSAO, ssaoStrength);

  // Dynamic stadium sky horizon & atmospheric mist (Day / Sunset / Night / Weather)
  float depth = texture2D(map_depth, texCoord).x;
  float fragDepth = cameraClip.y / (depth - cameraClip.x);

  float pitchDist = max(fragDepth - 62.0f, 0.0f);
  float fogFactor = clamp(pitchDist * 0.0045f * (0.35f + fogDensity * 5.0f) * (1.0f - fogScale * 0.4f), 0.0f, fogDensity);

  fragColor = fragColor * (1.0f - fogFactor) + skyColor * fogFactor;
  if (depth > 0.999f) fragColor = skyColor;

  // Animated rain streaks in rainy weather (fine translucent diagonal droplets)
  if (rainStrength > 0.01f) {
    vec2 rainCoord = vec2(texCoord.x * 260.0 + texCoord.y * 42.0, texCoord.y * 14.0 + timeSec * 16.0);
    vec2 cell = floor(rainCoord);
    vec2 local = fract(rainCoord);
    float rnd = fract(sin(dot(cell, vec2(127.1, 311.7))) * 43758.5453);
    float streakMask = step(0.968, rnd) * (1.0 - smoothstep(0.0, 0.09, abs(local.x - 0.5))) *
                       smoothstep(0.0, 0.35, local.y) * (1.0 - smoothstep(0.55, 1.0, local.y));
    fragColor += vec3(0.60, 0.70, 0.84) * (streakMask * 0.16f * rainStrength);
  }

  // Calibrated ACES Filmic Tone Mapping (prevents blown-out turf & white kits under GL_FRAMEBUFFER_SRGB)
  fragColor = ACESFilm(fragColor * exposure);
  float saturation = saturationBoost * (0.65f + SSAO * 0.35f);
  fragColor = ContrastSaturationBrightness(fragColor, 1.00f, 1.02f, saturation);

  // Gentle broadcast vignette: keep touchlines and corner play readable.
  vec2 uv = texCoord * 2.0 - 1.0;
  float distSq = dot(uv, uv);
  float vignette = max(0.0, 1.0 - distSq * 0.05);
  fragColor *= vignette;

  // Subtle film grain / zero-mean dither
  float noise = fract(sin(dot(texCoord.xy, vec2(12.9898, 78.233))) * 43758.5453);
  fragColor += (noise - 0.5) / 255.0;

  fragColor = clamp(fragColor, 0.0, 1.0);

  stdout = vec4(fragColor, 0);
}
