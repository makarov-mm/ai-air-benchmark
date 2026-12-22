// Rolling volumes from the shared three-dimensional noise, blackbody flames and glowing streaks.
// Output is premultiplied, so smoke covers and light adds within one sorted batch.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "lighting.glsl"
#include "particle_common.glsl"
layout(push_constant, scalar) uniform Push { FrameData frame; Particles particles; uint depth; } pc;
layout(location = 0) in vec3 inRelative;
layout(location = 1) in vec2 inCorner;
layout(location = 2) flat in uint inIndex;
layout(location = 3) in vec3 inSun;
layout(location = 4) in vec3 inAmbient;
layout(location = 5) in float inVisible;
layout(location = 0) out vec4 outColor;

vec3 blackbody(float t) {
    // Deep orange through amber to pale yellow
    return vec3(1.0, 0.19, 0.016) * smoothstep(0.0, 0.40, t) * 1.2 + vec3(0.0, 0.34, 0.035) * smoothstep(0.18, 0.80, t) * 1.5 + vec3(0.0, 0.05, 0.30) * smoothstep(0.62, 1.15, t);
}

void main() {
    FrameData f = pc.frame;
    Particle p = pc.particles.v[inIndex];
    vec3 haze = hazeTransmittance(f, inRelative);
    float distance_ = length(inRelative);
    // Soft contact with solid surfaces and with the camera
    float raw = texelFetch(gTextures[pc.depth], ivec2(gl_FragCoord.xy), 0).r;
    float behind = (raw > 0.0 ? linearDepth(f, raw) : 1e7) - linearDepth(f, gl_FragCoord.z);
    float soft = saturate(behind / max(p.softness, 0.02)) * smoothstep(0.6, 3.0, distance_);

    if (p.kind == KIND_STREAK) {
        float half_ = length(p.stretch), total = half_ + p.size;
        // Capsule profile with a hot core and a faint glow
        float along = max(abs(inCorner.y) * total - half_, 0.0) / p.size;
        float d = length(vec2(inCorner.x, along));
        float core = smoothstep(0.52, 0.16, d), glow = square(saturate(1.0 - d));
        float head = mix(1.0, 0.25 + 0.75 * smoothstep(-1.0, 0.9, inCorner.y), p.heat);
        vec3 light = p.color * (core + glow * 0.22) * head * p.alpha;
        outColor = vec4(light * haze * inVisible * soft, core * p.alpha * 0.25 * inVisible);
        return;
    }
    float r2 = dot(inCorner, inCorner);
    if (r2 >= 1.0) discard;
    if (p.kind == KIND_FLASH) {
        float angle = atan(inCorner.y, inCorner.x), rays = 0.6 + 0.4 * sin(angle * 5.0 + p.seed * 40.0) * sin(angle * 3.0 + p.seed * 17.0);
        float g = square(1.0 - sqrt(r2)), core = exp(-r2 * 22.0);
        outColor = vec4(p.color * (core * 1.6 + g * rays * 0.55) * p.alpha * haze * inVisible * soft, 0.0);
        return;
    }

    float z = sqrt(1.0 - r2);
    vec3 local = vec3(inCorner, z);
    // Every puff samples its own region of the volume and drifts through it while it ages.
    vec3 origin = fract(vec3(p.seed * 7.13, p.seed * 3.71, p.seed * 11.9)) + vec3(0.0, p.heat * 0.02 - p.rotation * 0.05, p.rotation * 0.03);
    vec4 n0 = VOL_LOD(f.textures.cloudNoise, LINEAR_REPEAT, origin + local * 0.105, 0.0);
    vec4 n1 = VOL_LOD(f.textures.cloudDetail, LINEAR_REPEAT, origin * 1.7 + local * 0.33, 0.0);
    float billow = n0.g * 0.40 + n1.r * 0.60;
    // Close puffs cover many pixels and need finer curls.
    float close = smoothstep(0.018, 0.07, p.size / distance_);
    if (close > 0.0) {
        vec4 n2 = VOL_LOD(f.textures.cloudDetail, LINEAR_REPEAT, origin * 2.3 + local * 0.95 + n1.xyz * 0.06, 0.0);
        billow += (n2.r - 0.55) * 0.34 * close;
        n1.g += (n2.g - 0.5) * 0.6 * close;
    }
    // The noise eats into a soft core, so neighboring puffs merge into one ragged volume instead of showing round outlines.
    float core = 1.0 - sqrt(r2);
    float body = core * 1.55 + (billow - 0.60) * 1.45;
    float edge = p.kind == KIND_FLAME ? 0.55 : (p.kind == KIND_SPRAY ? 0.62 : 0.80);
    float density = smoothstep(0.0, edge, body) * smoothstep(0.0, 0.34, core);
    if (p.kind == KIND_VAPOR) density = square(1.0 - r2);

    vec3 toward = normalize(-inRelative);
    vec3 right = normalize(cross(f.cameraUp, toward)), up = cross(toward, right);
    float s = sin(p.rotation), k = cos(p.rotation);
    vec3 axisX = right * k + up * s, axisY = up * k - right * s;
    vec3 bump = (vec3(n0.g, n0.b, n1.g) - 0.55) * 1.5;
    vec3 normal = normalize(axisX * (local.x * 0.75 + bump.x) + axisY * (local.y * 0.75 + bump.y) + toward * (0.55 + local.z * 0.5 + bump.z * 0.5));

    float cosine = dot(-toward, f.sunDirection);
    float wrap = saturate(dot(normal, f.sunDirection) * 0.62 + 0.38);
    // Thin edges glow against the sun.
    float forward = pow(saturate(cosine), 6.0) * (1.0 - density) * 1.6;
    float occlusion = mix(0.55, 1.0, saturate(billow * 1.25 - 0.1));
    vec3 color = p.color * (inSun / PI * (wrap * occlusion + forward) + inAmbient * occlusion);
    if (p.kind == KIND_SPRAY) color += p.color * inSun / PI * (0.25 + forward);
    float alpha = density * p.alpha;

    vec3 emission = vec3(0.0);
    if (p.kind == KIND_FLAME || p.heat > 0.0) {
        float hot = saturate(p.heat * (0.45 + 1.1 * (billow - 0.32)) + (1.0 - r2) * p.heat * 0.35);
        emission = blackbody(hot) * hot * hot * 26.0;
        color *= 1.0 - 0.8 * saturate(hot * 1.6);
        if (p.kind == KIND_FLAME) {
            alpha *= mix(1.0, 0.35, smoothstep(0.35, 0.95, hot));
            color = p.color * (inSun / PI * wrap + inAmbient) * 0.6;
        }
    }
    // Dense smoke hides the disk of the sun, whose brightness would otherwise shine through the remaining gaps.
    float disk = smoothstep(cos(f.sunAngularRadius * 2.4), cos(f.sunAngularRadius * 0.8), cosine);
    alpha = 1.0 - pow(1.0 - alpha, 1.0 + 3.0 * disk);
    vec3 lit = (color * alpha + emission * density * p.alpha) * haze + hazeColor(f, -toward) * (1.0 - haze) * alpha;
    float fade = soft * inVisible;
    outColor = vec4(lit * fade, alpha * fade);
}
