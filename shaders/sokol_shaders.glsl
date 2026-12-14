// Unified sokol-shdc shader source targeting D3D11 (hlsl5), Metal (metal_macos),
// OpenGL Core (glsl410), OpenGL ES 3.0 / WebGL 2 (glsl300es).
//
// Generate C header with sokol-shdc:
//   sokol-shdc -i shaders/sokol_shaders.glsl -o src/systems/graphics/rendering/sokol_shaders.h -l glsl410:glsl300es:hlsl5:metal_macos
//

@vs vs_overlay2d
layout(binding=0) uniform vs_overlay_params {
    mat4 mvp;
};

in vec4 vertex;
out vec2 TexCoords;

void main() {
    TexCoords = vertex.xy;
    gl_Position = mvp * vertex;
}
@end

@fs fs_overlay2d
layout(binding=0) uniform texture2D ourTexture;
layout(binding=0) uniform sampler ourSampler;

in vec2 TexCoords;
out vec4 fragColor;

void main() {
    fragColor = texture(sampler2D(ourTexture, ourSampler), TexCoords);
}
@end

@program overlay2d vs_overlay2d fs_overlay2d

@vs vs_scene3d
layout(binding=0) uniform vs_scene_params {
    mat4 modelMatrix;
    mat4 viewMatrix;
    mat4 projectionMatrix;
    float useSkinning;
};

layout(binding=1) uniform vs_skin_params {
    mat4 jointMatrices[32];
};

in vec3 position;
in vec3 normal;
in vec3 texcoord;
in vec3 tangent;
in vec3 bitangent;
in vec4 joints_0;
in vec4 weights_0;

out vec3 v_worldPos;
out vec3 v_worldNormal;
out vec2 v_texcoord;

vec3 safeNorm(vec3 v) {
    float l = length(v);
    return l > 1e-6 ? v / l : vec3(0.0, 0.0, 1.0);
}

void main() {
    vec4 localPos = vec4(position, 1.0);
    vec3 localNorm = normal;

    if (useSkinning > 0.5) {
        mat4 skinMat =
            weights_0.x * jointMatrices[clamp(int(joints_0.x + 0.5), 0, 31)] +
            weights_0.y * jointMatrices[clamp(int(joints_0.y + 0.5), 0, 31)] +
            weights_0.z * jointMatrices[clamp(int(joints_0.z + 0.5), 0, 31)] +
            weights_0.w * jointMatrices[clamp(int(joints_0.w + 0.5), 0, 31)];
        localPos = skinMat * localPos;
        localNorm = safeNorm(mat3(skinMat) * localNorm);
    }

    vec4 wp = modelMatrix * localPos;
    v_worldPos = wp.xyz;
    mat3 normMat = transpose(inverse(mat3(modelMatrix)));
    v_worldNormal = safeNorm(normMat * localNorm);
    v_texcoord = texcoord.xy;
    gl_Position = projectionMatrix * viewMatrix * wp;
}
@end

@fs fs_scene3d
layout(binding=2) uniform fs_scene_params {
    vec4 lightDirAndNight;
    vec4 lightColorAndWet;
    vec4 skyAmbientAndInt;
    vec4 groundAmbientAndSpec;
    vec4 materialParams;
    vec4 skyColorAndFog;
    vec4 cameraPosAndFogScale;
    vec4 ringPos0;
    vec4 ringColor0;
    vec4 ringPos1;
    vec4 ringColor1;
    vec4 netHomeColor1;
    vec4 netHomeColor2;
    vec4 netAwayColor1;
    vec4 netAwayColor2;
};

layout(binding=0) uniform texture2D map_albedo;
layout(binding=0) uniform sampler smp_albedo;

in vec3 v_worldPos;
in vec3 v_worldNormal;
in vec2 v_texcoord;

out vec4 fragColor;

void main() {
    vec4 base = texture(sampler2D(map_albedo, smp_albedo), v_texcoord);
    if (base.a < 0.12) discard;

    if (ringColor1.w > 0.5) {
        fragColor = vec4(base.rgb, 1.0);
        return;
    }

    vec3 N = normalize(v_worldNormal);
    vec3 L = normalize(lightDirAndNight.xyz);
    vec3 V = normalize(cameraPosAndFogScale.xyz - v_worldPos);
    float nightFactor = lightDirAndNight.w;
    float pitchWetness = lightColorAndWet.w;

    vec3 albedo = base.rgb;
    if (ringPos0.w > 0.5) {
        vec2 netProj = (abs(N.x) > 0.6)
                           ? v_worldPos.yz
                           : ((abs(N.y) > 0.6) ? v_worldPos.xz : v_worldPos.xy);
        vec2 netUv = netProj * 7.8;
        float d1 = abs(fract(netUv.x + netUv.y) - 0.5);
        float d2 = abs(fract(netUv.x - netUv.y) - 0.5);
        float cordDist = min(d1, d2);
        if (cordDist > 0.135) discard;
        float cordShade = smoothstep(0.145, 0.03, cordDist);
        float stripePat = step(0.5, fract((v_worldPos.y + v_worldPos.z) * 1.15));
        vec3 nc = (v_worldPos.x < 0.0)
                      ? mix(netHomeColor1.rgb, netHomeColor2.rgb, stripePat)
                      : mix(netAwayColor1.rgb, netAwayColor2.rgb, stripePat);
        albedo = clamp(nc * (0.72 + 0.48 * cordShade), 0.0, 1.0);
    }
    bool isTurf = (v_worldPos.z < 0.08 && N.z > 0.92 &&
                   albedo.g > albedo.r * 1.04 && albedo.g > albedo.b * 1.04);
    if (isTurf) {
        float stripe = sin(v_worldPos.x * 0.57);
        float grain = fract(sin(dot(floor(v_worldPos.xy * 18.0), vec2(12.9898, 78.233))) * 43758.5453) - 0.5;
        albedo *= vec3(0.76, 0.86, 0.78);
        albedo *= 1.0 + stripe * 0.065 + grain * 0.028;
        albedo *= mix(1.0, 0.80, pitchWetness);
    }

    float hemi = N.z * 0.5 + 0.5;
    vec3 ambient = mix(groundAmbientAndSpec.xyz, skyAmbientAndInt.xyz, hemi) * skyAmbientAndInt.w;
    float nDotL = max(dot(N, L), 0.0);
    float wrap = pow(clamp(dot(N, L) * 0.5 + 0.5, 0.0, 1.0), 1.7);
    float diffTerm = nDotL * 0.65 + wrap * 0.35;

    float shininess = clamp(materialParams.x, 0.02, 0.98);
    float specAmt = groundAmbientAndSpec.w;
    if (isTurf && pitchWetness > 0.01) {
        specAmt = max(specAmt, 0.22 * pitchWetness);
        shininess = max(shininess, 0.52 * pitchWetness);
    }
    vec3 H = normalize(L + V);
    float specPow = mix(12.0, 96.0, shininess);
    float spec = pow(max(dot(N, H), 0.0), specPow) * specAmt * nDotL * 0.45;

    vec3 sunContrib = lightColorAndWet.xyz * mix(1.20, 1.08, nightFactor) * diffTerm;
    if (nightFactor > 0.01) {
        vec3 floodTint = vec3(0.84, 0.90, 1.05);
        float fSum = 0.0;
        fSum += max(dot(N, normalize(vec3( 62.0,  46.0, 38.0) - v_worldPos)), 0.0);
        fSum += max(dot(N, normalize(vec3(-62.0,  46.0, 38.0) - v_worldPos)), 0.0);
        fSum += max(dot(N, normalize(vec3( 62.0, -46.0, 38.0) - v_worldPos)), 0.0);
        fSum += max(dot(N, normalize(vec3(-62.0, -46.0, 38.0) - v_worldPos)), 0.0);
        sunContrib += floodTint * ((fSum * 0.25) * 0.42 * nightFactor);
    }

    vec3 lit = albedo * (ambient + sunContrib + materialParams.y * 0.4) + vec3(spec) * lightColorAndWet.xyz;

    if (v_worldPos.z < 0.08 && N.z > 0.92) {
        if (ringPos0.z > 0.5) {
            float d = length(v_worldPos.xy - ringPos0.xy);
            float outerBand = smoothstep(0.62, 0.72, d) * (1.0 - smoothstep(0.88, 0.98, d));
            float coreLine = smoothstep(0.69, 0.74, d) * (1.0 - smoothstep(0.82, 0.87, d));
            float innerDisc = (1.0 - smoothstep(0.50, 0.75, d)) * 0.14;
            float alpha = clamp(outerBand * 0.55 + coreLine * 0.95 + innerDisc, 0.0, 0.96);
            lit = mix(lit, ringColor0.xyz * (1.25 + coreLine * 0.35), alpha);
        }
        if (ringPos1.z > 0.5) {
            float d = length(v_worldPos.xy - ringPos1.xy);
            float outerBand = smoothstep(0.62, 0.72, d) * (1.0 - smoothstep(0.88, 0.98, d));
            float coreLine = smoothstep(0.69, 0.74, d) * (1.0 - smoothstep(0.82, 0.87, d));
            float innerDisc = (1.0 - smoothstep(0.50, 0.75, d)) * 0.14;
            float alpha = clamp(outerBand * 0.55 + coreLine * 0.95 + innerDisc, 0.0, 0.96);
            lit = mix(lit, ringColor1.xyz * (1.25 + coreLine * 0.35), alpha);
        }
    }

    float dist = length(cameraPosAndFogScale.xyz - v_worldPos);
    float fogAmt = clamp(1.0 - exp(-pow(dist * skyColorAndFog.w * cameraPosAndFogScale.w * 0.0085, 1.35)), 0.0, 0.55);
    lit = mix(lit, skyColorAndFog.xyz, fogAmt);

    lit *= materialParams.z;
    vec3 graded = (lit * (2.51 * lit + 0.03)) / (lit * (2.43 * lit + 0.59) + 0.14);
    float lum = dot(graded, vec3(0.2126, 0.7152, 0.0722));
    graded = mix(vec3(lum), graded, materialParams.w);

    fragColor = vec4(clamp(graded, 0.0, 1.0), 1.0);
}
@end

@program scene3d vs_scene3d fs_scene3d

@vs vs_crowd
layout(binding=0) uniform vs_crowd_params {
    mat4 viewMatrix;
    mat4 projectionMatrix;
    float timeSec;
    vec4 homeColor1;
    vec4 homeColor2;
};

in vec3 position;
in vec3 normal;
in float partId;
in vec4 instancePosScale;
in vec4 instanceColorPhase;

out vec3 v_color;
out vec3 v_normal;
out vec3 v_worldPos;

void main() {
    float scale = instancePosScale.w;
    float phase = instanceColorPhase.w;
    float choreo = clamp(homeColor1.w, 0.0, 1.0);
    vec2 toCenter = normalize(-instancePosScale.xy + vec2(1e-4, 0.0));
    vec2 right = vec2(-toCenter.y, toCenter.x);

    vec3 localPos = position * scale;
    float waveAmp = mix(0.055, 0.15, choreo);
    float wave = sin(timeSec * mix(4.2, 6.8, choreo) + phase) * waveAmp +
                 sin(timeSec * 1.9 + phase * 0.7) * 0.025;
    localPos.z += max(0.0, wave);

    vec3 worldPos = instancePosScale.xyz;
    worldPos.xy += right * localPos.x + toCenter * localPos.y;
    worldPos.z += localPos.z;

    vec3 worldNormal;
    worldNormal.xy = right * normal.x + toCenter * normal.y;
    worldNormal.z = normal.z;

    if (partId < 0.5) {
        float cardBand = step(0.5, fract((instancePosScale.x + instancePosScale.y) * 0.12 + timeSec * 0.35));
        vec3 choreoCard = mix(homeColor1.rgb, homeColor2.rgb, cardBand);
        v_color = mix(instanceColorPhase.rgb, choreoCard, choreo * 0.88);
    } else if (partId < 1.5) {
        v_color = vec3(0.84, 0.67, 0.54);
    } else {
        v_color = vec3(0.14, 0.12, 0.11);
    }
    v_normal = normalize(worldNormal);
    v_worldPos = worldPos;
    gl_Position = projectionMatrix * viewMatrix * vec4(worldPos, 1.0);
}
@end

@fs fs_crowd
layout(binding=1) uniform fs_crowd_params {
    vec4 lightColorAndExp;
    vec4 skyAmbientAndNight;
    vec4 skyColorAndFog;
    vec4 cameraPosAndSat;
};

in vec3 v_color;
in vec3 v_normal;
in vec3 v_worldPos;
out vec4 fragColor;

void main() {
    vec3 N = normalize(v_normal);
    float hemi = N.z * 0.5 + 0.5;
    vec3 col = v_color * (skyAmbientAndNight.xyz * mix(0.45, 0.25, skyAmbientAndNight.w) +
                          lightColorAndExp.xyz * (0.45 + 0.55 * hemi));
    float dist = length(cameraPosAndSat.xyz - v_worldPos);
    float fogAmt = clamp(1.0 - exp(-pow(dist * skyColorAndFog.w * 0.0085, 1.35)), 0.0, 0.55);
    col = mix(col, skyColorAndFog.xyz, fogAmt) * lightColorAndExp.w;
    col = (col * (2.51 * col + 0.03)) / (col * (2.43 * col + 0.59) + 0.14);
    fragColor = vec4(clamp(col, 0.0, 1.0), 1.0);
}
@end

@program crowd vs_crowd fs_crowd
